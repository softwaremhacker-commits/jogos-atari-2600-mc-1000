/*
 * TURMOIL MC-1000 - conversao homebrew para o CCE MC-1000
 * -------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da nave no corredor central
 * vertical atirando para a esquerda e para a direita nas 7
 * pistas horizontais por onde os inimigos avancam dos dois
 * lados (Turmoil, Atari 2600). Alguns inimigos mudam de pista
 * no meio da travessia, um premio aparece no corredor valendo
 * pontos se a nave encostar nele e as ondas crescem em numero,
 * velocidade e cota. Nenhum codigo, grafico ou som do cartucho
 * original foi copiado; desenhos e sons sao originais, feitos
 * para o hardware do MC-1000. Credito: Marcelo Coelho Silva.
 * Conjunto MC 1000 Software (conversoes do Atari 2600, pedido
 * de 2026-12-18).
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Galaxian/Beamrider MC-1000, provados no MAME4droid):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado
 *    em MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e
 *    nao RG6/HGR porque a leitura do jogo e por cor: seta
 *    vermelha, tanque verde, trocador amarelo, fantasma que
 *    pisca e premio amarelo no corredor precisam se distinguir
 *    num relance da nave verde; 128 px comportam as 7 pistas
 *    com campo de 52 px de cada lado do corredor. O RG6 daria
 *    pistas mais longas, mas tudo numa cor so: o premio (pegar)
 *    ficaria igual ao inimigo (atirar/evitar), justamente a
 *    decisao central. Custo declarado: travessia mais curta.
 *  - Desenho incremental: pistas e corredor desenhados uma vez
 *    por onda; cada entidade apaga so a caixa anterior
 *    repintando o fundo procedural (azul, separadores, paredes
 *    do corredor, tracejado das pistas) e redesenha.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o
 *    modo: fogo = joystick (cima/baixo do manche); M/espaco =
 *    teclado (Q sobe, A desce, M/espaco atira dos dois lados).
 *    Sem isso Q geraria sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

#define COL_GREEN   0
#define COL_YELLOW  1
#define COL_BLUE    2
#define COL_RED     3

#define NLANE       7
#define NENEMY      12
#define PLAYER_X    58          /* nave de 12 px no corredor */
#define CORR_L      52          /* parede esquerda do corredor */
#define CORR_R      75          /* parede direita do corredor */

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);
static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* plot/rect/rect_fast em assembly, reaproveitados do Freeway v2 */
#asm
_plot:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    and 3
    ld (plot_c),a
    ld l,(ix+6)         ; y
    ld h,(ix+7)
    ld (plot_y),hl
    ld l,(ix+8)         ; x
    ld h,(ix+9)
    ld (plot_x),hl
    pop ix
plot_core:
    ld hl,(plot_x)
    ld a,h
    or a
    ret nz
    ld a,l
    cp 128
    ret nc
    ld hl,(plot_y)
    ld a,h
    or a
    ret nz
    ld a,l
    cp 192
    ret nc
    ; p = $8000 + y*32 + x/4
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(plot_x)
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ; shift = 6 - (x&3)*2 ; mascara = 3<<shift ; padrao = cor<<shift
    ld a,(plot_x)
    and 3
    add a,a
    ld b,a
    ld a,6
    sub b
    ld b,a
    ld a,3
    ld c,a
    ld a,(plot_c)
    inc b
plot_shift:
    dec b
    jr z,plot_done
    sla c
    sla a
    jr plot_shift
plot_done:
    ld b,a              ; padrao
    ld a,c
    cpl
    and (hl)
    or b
    ld (hl),a
    ret
plot_x: dw 0
plot_y: dw 0
plot_c: db 0

rect_set_pat:
    and 3
    ld b,a
    rlca
    rlca
    or b
    rlca
    rlca
    or b
    rlca
    rlca
    or b
    ld (rect_pat),a
    ret

; span_small: retangulo pequeno com y/h ja validos; recorta so x.
; Entrada: span_x (dw, com sinal), span_y/w/h (db), rect_pat.
span_small:
    ld hl,(span_x)
    bit 7,h
    jr z,span_xok
    ld a,(span_w)
    ld e,a
    ld d,0
    add hl,de
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ld a,l
    ld (span_w),a
    ld hl,0
    ld (span_x),hl
span_xok:
    ld a,(span_x)
    cp 128
    ret nc
    ld b,a
    ld a,(span_w)
    or a
    ret z
    add a,b
    cp 129
    jr c,span_wok
    ld a,128
    sub b
    ld (span_w),a
span_wok:
    ld a,(span_x)
    ld b,a
    ld a,(span_w)
    add a,b
    dec a
    ld (span_x2),a
    ld a,b
    srl a
    srl a
    ld (span_bx),a
    ld a,(span_x2)
    srl a
    srl a
    ld c,a
    ld a,(span_bx)
    ld b,a
    ld a,c
    sub b
    ld (span_n),a
    ld a,(span_x)
    and 3
    ld e,a
    ld d,0
    ld hl,span_m1tab
    add hl,de
    ld a,(hl)
    ld (rect_m1v),a
    ld a,(span_x2)
    and 3
    ld e,a
    ld d,0
    ld hl,span_m2tab
    add hl,de
    ld a,(hl)
    ld (rect_m2v),a
    ld a,(rect_m1v)
    ld b,a
    cpl
    ld (rect_nm1),a
    ld a,(rect_pat)
    and b
    ld (rect_pat1),a
    ld a,(rect_m2v)
    ld b,a
    cpl
    ld (rect_nm2),a
    ld a,(rect_pat)
    and b
    ld (rect_pat2),a
    ld a,(rect_m1v)
    ld b,a
    ld a,(rect_m2v)
    and b
    ld b,a
    cpl
    ld (rect_nm),a
    ld a,(rect_pat)
    and b
    ld (rect_patm),a
    ld a,(span_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(span_bx)
    ld e,a
    ld d,0
    add hl,de
    ld a,(span_h)
    ld (span_rows),a
span_row:
    push hl
    ld a,(span_n)
    or a
    jr z,span_single
    ld a,(rect_nm1)
    and (hl)
    ld b,a
    ld a,(rect_pat1)
    or b
    ld (hl),a
    inc hl
    ld a,(span_n)
    dec a
    jr z,span_last
    ld b,a
    ld a,(rect_pat)
span_mid:
    ld (hl),a
    inc hl
    djnz span_mid
span_last:
    ld a,(rect_nm2)
    and (hl)
    ld b,a
    ld a,(rect_pat2)
    or b
    ld (hl),a
    jr span_next
span_single:
    ld a,(rect_nm)
    and (hl)
    ld b,a
    ld a,(rect_patm)
    or b
    ld (hl),a
span_next:
    pop hl
    ld de,32
    add hl,de
    ld a,(span_rows)
    dec a
    ld (span_rows),a
    jr nz,span_row
    ret
rect_pat: db 0
rect_pat1: db 0
rect_pat2: db 0
rect_patm: db 0
rect_m1v: db 0
rect_m2v: db 0
rect_nm1: db 0
rect_nm2: db 0
rect_nm: db 0
span_m1tab: db $FF,$3F,$0F,$03
span_m2tab: db $C0,$F0,$FC,$FF
span_x: dw 0
span_y: db 0
span_w: db 0
span_h: db 0
span_bx: db 0
span_x2: db 0
span_n: db 0
span_rows: db 0

_rect_fast:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)
    call rect_set_pat
    ld a,(ix+6)
    ld (span_h),a
    ld a,(ix+8)
    ld (span_w),a
    ld a,(ix+10)
    ld (span_y),a
    ld l,(ix+12)
    ld h,(ix+13)
    ld (span_x),hl
    pop ix
    jp span_small
#endasm
/* ---------------- fonte 3x5 original ---------------- */

struct glyph { char ch; unsigned char rows[5]; };
static const struct glyph font[] = {
    {' ', {0,0,0,0,0}},
    {'0', {7,5,5,5,7}}, {'1', {2,6,2,2,7}}, {'2', {7,1,7,4,7}},
    {'3', {7,1,3,1,7}}, {'4', {5,5,7,1,1}}, {'5', {7,4,7,1,7}},
    {'6', {7,4,7,5,7}}, {'7', {7,1,2,2,2}}, {'8', {7,5,7,5,7}},
    {'9', {7,5,7,1,7}},
    {'A', {2,5,7,5,5}}, {'B', {6,5,6,5,6}}, {'J', {7,1,1,5,2}},
    {'K', {5,5,6,5,5}}, {'W', {5,5,5,7,5}}, {'X', {5,5,2,5,5}},
    {'Z', {7,1,2,4,7}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}}, {':', {0,2,0,2,0}},
    {0, {0,0,0,0,0}}
};

static void draw_text(int x, int y, const char *s, unsigned char c, int scale)
{
    int r, col;
    const struct glyph *g;
    for (; *s; s++) {
        g = font;
        while (g->ch && g->ch != *s) g++;
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++)
                if (g->rows[r] & (4 >> col)) {
                    if (scale == 1)
                        plot(x + col, y + r, c);
                    else
                        rect_fast(x + col * scale, y + r * scale,
                             scale, scale, c);
                }
        x += 4 * scale;
    }
}

static int text_w(const char *s, int scale)
{
    return (int)strlen(s) * 4 * scale - scale;
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((128 - text_w(s, scale)) / 2, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits, unsigned char c)
{
    char buf[8];
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

#define AY_MIXER 0x5C
/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08 */
static unsigned char scan_line(unsigned char latch)
{
    z80_outp(0x20, 7);
    z80_outp(0x60, AY_MIXER);
    z80_outp(0x20, 14);
    z80_outp(0x60, latch);
    z80_outp(0x20, 15);
    return (unsigned char)~z80_inp(0x40);
}

int control_joystick_mode;
static int input_fire_joy;
static int input_fire_key;

static int read_input(void)
{
    int input = 0;
    unsigned char y1 = scan_line(0xFD);
    if (y1 & 0x02) input |= MOVE_UP;      /* joystick sobe ou I */
    if (y1 & 0x04)                        /* Q = desce do joystick */
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;    /* A */
    if (y1 & 0x08) input |= MOVE_LEFT;    /* joystick esq ou Y */
    if (y1 & 0x10) input |= MOVE_RIGHT;   /* joystick dir ou 1 */
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou 9 */
    if (input_fire_joy) input |= MOVE_FIRE;
    {
        static const unsigned char keys[2][3] = {
            {0xDF, 0x02, MOVE_FIRE},   /* M */
            {0xEF, 0x08, MOVE_FIRE}    /* espaco */
        };
        int i;
        input_fire_key = 0;
        for (i = 0; i < 2; i++)
            if (scan_line(keys[i][0]) & keys[i][1]) {
                input |= keys[i][2];
                if (keys[i][2] == MOVE_FIRE)
                    input_fire_key = 1;
            }
    }
    if (input_fire_key) input |= MOVE_FIRE;
    return input;
}

/* IRQ propria de 368 Hz, sem encadear a da ROM */
volatile unsigned int ticks;
static unsigned int next_frame;

extern void tick_isr(void);
#asm
_tick_isr:
    push    hl
    ld      hl, (_ticks)
    inc     hl
    ld      (_ticks), hl
    pop     hl
    ei
    reti
#endasm

static void frame_wait(void)
{
    unsigned int guard = 0;
    next_frame += 12;                   /* ~30 fps */
    if ((int)(ticks - next_frame) > 12)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0) {
        if (++guard > 20000U) {
            next_frame = ticks;
            break;
        }
    }
}




static void ay_write(unsigned char reg, unsigned char val)
{
    z80_outp(0x20, reg);
    z80_outp(0x60, val);
}

static void ay_tone(int chan, int period, int vol)
{
    ay_write((unsigned char)(chan * 2), (unsigned char)(period & 0xFF));
    ay_write((unsigned char)(chan * 2 + 1),
             (unsigned char)((period >> 8) & 0x0F));
    ay_write((unsigned char)(8 + chan), (unsigned char)vol);
}

static void ay_noise(int period, int vol)
{
    ay_write(6, (unsigned char)(period & 0x1F));
    ay_write(10, (unsigned char)vol);
}

static void ay_init(void)
{
    ay_write(7, AY_MIXER);
    ay_tone(0, 0, 0);
    ay_tone(1, 0, 0);
    ay_tone(2, 0, 0);
    ay_noise(16, 0);
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_noise(16, 0);
}


int game_state;
static int frame_no;



/* ---------------- som: efeitos originais no AY ----------------
 * Canal A: tiro/acerto/fanfarra. Ruido no canal C: explosao. */
static int frame_no;
static int sfx_frames;
static int sfx_kind; /*1 tiro 2 acerto 3 morte 4 premio 5 vida
                        6 blindagem 7 onda*/

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 7 : (kind == 2) ? 12 :
                 (kind == 3) ? 42 : (kind == 4) ? 36 :
                 (kind == 5) ? 60 : (kind == 6) ? 6 : 40;
}

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
    } else if (sfx_kind == 1) {
        ay_tone(0, 120 + (7 - sfx_frames) * 60, 10);  /* tiro */
    } else if (sfx_kind == 2) {
        ay_tone(0, 300 - sfx_frames * 16, 11);        /* acerto */
        ay_noise(10, 7);
    } else if (sfx_kind == 3) {
        ay_noise(6 + (42 - sfx_frames) / 3, 13);      /* morte */
        ay_tone(0, 150 + (42 - sfx_frames) * 9, 9);
    } else if (sfx_kind == 4) {
        ay_tone(0, 255 - ((36 - sfx_frames) / 9) * 42, 11);
    } else if (sfx_kind == 5) {
        ay_tone(0, 191 - ((60 - sfx_frames) / 10) * 24, 11);
    } else if (sfx_kind == 6) {
        ay_tone(0, 90, 12);                           /* clang */
    } else {
        ay_tone(0, 340 - ((40 - sfx_frames) / 10) * 55, 11);
    }
}

/* ---------------- estado exposto (smoke le pelo .map) -------- */
unsigned int score;
int lives;
int wave;
int player_y;
int shot_l_active, shot_r_active;
int kills;
int quota_left;
int enemies_active;
int prize_active;
int prize_y;
int prizes_collected;
int player_deaths;
int lane_changes;

unsigned char enemy_state[NENEMY]; /*0 livre 1 ativo*/
unsigned char enemy_type[NENEMY];  /*0 seta 1 tanque 2 trocador
                                     3 fantasma*/
unsigned char enemy_lane[NENEMY];
int enemy_x[NENEMY];
int enemy_y[NENEMY];               /* topo da caixa de 10 px */

static unsigned int hi_score;
static int player_dead_t;
static int invuln;
static int fire_cool;
static int banner_t;
static int spawn_t;
int prize_t;                /* conta ate o proximo premio */
int prize_life;
static int prize_dir;
static unsigned int next_extra;
static unsigned int rng_state;
signed char enemy_dir[NENEMY];
unsigned char enemy_hp[NENEMY];
static unsigned char enemy_changing[NENEMY];
static int enemy_acc[NENEMY];
int enemy_change_t[NENEMY];
static int enemy_flash[NENEMY];
static int shot_l_x, shot_l_y, shot_r_x, shot_r_y;
#define NEXPL 4
static int ex_x[NEXPL], ex_y[NEXPL], ex_t[NEXPL];
/* posicoes desenhadas no quadro anterior (apagar incremental) */
static int prev_player_y;
static int prev_shot_l_on, prev_shot_l_x, prev_shot_l_y;
static int prev_shot_r_on, prev_shot_r_x, prev_shot_r_y;
static int prev_enemy_on[NENEMY];
static int prev_enemy_x[NENEMY], prev_enemy_y[NENEMY];
static int prev_prize_on, prev_prize_y;
static unsigned char prev_ex_on[NEXPL];

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static int lane_cy(int lane)
{
    return 24 + lane * 24;
}

static int boxes_overlap(int x1, int y1, int w1, int h1,
                         int x2, int y2, int w2, int h2)
{
    return x1 < x2 + w2 && x2 < x1 + w1 &&
           y1 < y2 + h2 && y2 < y1 + h1;
}

/* fundo procedural: azul, separadores verdes entre as pistas,
 * paredes do corredor e tracejado amarelo no centro de cada
 * pista (so nos campos laterais). */
static void erase_box(int x, int y, int w, int h)
{
    int lane, px;
    if (y < 12) { h -= 12 - y; y = 12; }
    if (y + h > 181) h = 181 - y;
    if (h <= 0 || w <= 0 || x >= 128 || x + w <= 0)
        return;
    if (x < 0) { w += x; x = 0; }
    if (x + w > 128) w = 128 - x;
    rect_fast(x, y, w, h, COL_BLUE);
    for (lane = 0; lane < NLANE; lane++) {
        int cy = lane_cy(lane);
        int sep = cy + 12;
        if (sep >= y && sep < y + h)
            rect_fast(x, sep, w, 1, COL_GREEN);
        if (cy >= y && cy < y + h)
            for (px = x; px < x + w; px++)
                if ((px < 48 || px > 80) && ((px - 4) & 7) < 3)
                    plot(px, cy, COL_YELLOW);
    }
    if (12 >= y && 12 < y + h)
        rect_fast(x, 12, w, 1, COL_GREEN);
    if (180 >= y && 180 < y + h)
        rect_fast(x, 180, w, 1, COL_GREEN);
    if (CORR_L >= x && CORR_L < x + w)
        rect_fast(CORR_L, y, 1, h, COL_GREEN);
    if (CORR_R >= x && CORR_R < x + w)
        rect_fast(CORR_R, y, 1, h, COL_GREEN);
}

static void draw_bg(void)
{
    int lane, px;
    rect_fast(0, 12, 128, 169, COL_BLUE);
    for (lane = 0; lane < NLANE; lane++) {
        int cy = lane_cy(lane);
        rect_fast(0, cy + 12, 128, 1, COL_GREEN);
        for (px = 4; px < 128; px += 8)
            if (px < 48 || px > 80)
                rect_fast(px, cy, 3, 1, COL_YELLOW);
    }
    rect_fast(0, 12, 128, 1, COL_GREEN);
    rect_fast(CORR_L, 12, 1, 169, COL_GREEN);
    rect_fast(CORR_R, 12, 1, 169, COL_GREEN);
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static int hud_score, hud_lives, hud_wave, hud_quota;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, 12, COL_BLUE);
        draw_text(2, 3, "PONTOS", COL_GREEN, 1);
        draw_text(56, 3, "ONDA", COL_GREEN, 1);
        draw_text(92, 3, "VIDAS", COL_GREEN, 1);
        rect_fast(0, 181, 128, 11, COL_BLUE);
        draw_text(14, 184, "FALTAM", COL_GREEN, 1);
        draw_text(52, 184, "PARA A PROXIMA ONDA", COL_GREEN, 1);
        hud_score = hud_lives = hud_wave = hud_quota = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 3, 24, 5, COL_BLUE);
        draw_num(28, 3, score, 6, COL_YELLOW);
        mirror_score();
    }
    if (wave != hud_wave) {
        hud_wave = wave;
        rect_fast(74, 3, 12, 5, COL_BLUE);
        draw_num(74, 3, (unsigned int)wave, 2, COL_YELLOW);
    }
    if (quota_left != hud_quota) {
        hud_quota = quota_left;
        rect_fast(40, 184, 8, 5, COL_BLUE);
        draw_num(40, 184, (unsigned int)(quota_left < 0 ? 0 :
                 quota_left), 2, COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(114, 2, 14, 8, COL_BLUE);
        for (i = 0; i < lives - 1 && i < 3; i++) {
            rect_fast(115 + i * 5, 4, 3, 2, COL_YELLOW);
            rect_fast(115 + i * 5, 6, 3, 2, COL_GREEN);
        }
    }
}

static void add_score(int points)
{
    score += (unsigned int)points;
    if (score > 60000U)
        score = 60000U;
    if (score >= next_extra) {
        next_extra += 5000U;
        lives++;
        sfx_start(5);
    }
}

static void spawn_explosion(int x, int y)
{
    int i;
    for (i = 0; i < NEXPL; i++)
        if (ex_t[i] <= 0) {
            ex_x[i] = x; ex_y[i] = y; ex_t[i] = 12;
            return;
        }
}

static void clear_entities(void)
{
    int i;
    for (i = 0; i < NENEMY; i++) {
        enemy_state[i] = 0;
        prev_enemy_on[i] = 0;
    }
    enemies_active = 0;
    shot_l_active = shot_r_active = 0;
    prev_shot_l_on = prev_shot_r_on = 0;
    prize_active = 0;
    prev_prize_on = 0;
    for (i = 0; i < NEXPL; i++) {
        ex_t[i] = 0;
        prev_ex_on[i] = 0;
    }
}

static void setup_wave(void)
{
    quota_left = 14 + (wave - 1) * 4;
    if (quota_left > 38)
        quota_left = 38;
    banner_t = 50;
    spawn_t = 10;
    prize_t = 280;
    player_y = lane_cy(3) - 5;
    player_dead_t = 0;
    invuln = 0;
    fire_cool = 0;
    clear_entities();
    prev_player_y = player_y;
    draw_bg();
    draw_hud(1);
    draw_text_c(84, "ONDA", COL_YELLOW, 2);
    draw_num(76, 84, (unsigned int)wave, 2, COL_YELLOW);
    sfx_start(7);
}

static int enemy_speed(int i)
{
    static const unsigned char base[4] = { 3, 2, 2, 3 };
    int s = base[enemy_type[i]] + (wave - 1) / 2;
    if (s > 6)
        s = 6;
    return s;                   /* meios-pixels por passo */
}

static void spawn_enemy(void)
{
    int i, r, type;
    for (i = 0; i < NENEMY; i++)
        if (!enemy_state[i])
            break;
    if (i >= NENEMY)
        return;
    r = (int)rnd() % 100;
    if (wave >= 3 && r < 18)
        type = 3;               /* fantasma */
    else if (r < 42)
        type = 2;               /* trocador */
    else if (r < 68)
        type = 1;               /* tanque */
    else
        type = 0;               /* seta */
    enemy_state[i] = 1;
    enemy_type[i] = (unsigned char)type;
    enemy_lane[i] = (unsigned char)(rnd() % NLANE);
    enemy_dir[i] = (rnd() & 1) ? 1 : -1;
    enemy_x[i] = enemy_dir[i] > 0 ? 0 : 116;
    enemy_y[i] = lane_cy(enemy_lane[i]) - 5;
    enemy_hp[i] = (unsigned char)(type == 1 ? 2 : 1);
    enemy_changing[i] = 0;
    enemy_acc[i] = 0;
    enemy_flash[i] = 0;
    enemy_change_t[i] = 50 + (int)(rnd() % 90);
    enemies_active++;
}

static void kill_enemy(int i)
{
    static const int pts[4] = { 40, 90, 80, 120 };
    enemy_state[i] = 0;
    enemies_active--;
    kills++;
    if (quota_left > 0)
        quota_left--;
    spawn_explosion(enemy_x[i], enemy_y[i]);
    sfx_start(2);
    add_score(pts[enemy_type[i]]);
}

static void player_die(void)
{
    lives--;
    player_deaths++;
    player_dead_t = 55;
    shot_l_active = shot_r_active = 0;
    spawn_explosion(PLAYER_X, player_y);
    sfx_start(3);
    draw_hud(0);
}

/* tiro horizontal: avanca em 2 subpassos com colisao */
static void move_shot(int *active, int *sx, int sy, int dir)
{
    int sub, i;
    for (sub = 0; sub < 2 && *active; sub++) {
        *sx += dir * (sub == 0 ? 2 : 3);
        if (*sx < 0 || *sx > 122) {
            *active = 0;
            break;
        }
        for (i = 0; i < NENEMY; i++) {
            if (!enemy_state[i])
                continue;
            if (boxes_overlap(*sx, sy, 6, 2,
                              enemy_x[i], enemy_y[i], 12, 10)) {
                *active = 0;
                if (--enemy_hp[i] > 0) {
                    enemy_flash[i] = 6;   /* tanque blindado */
                    sfx_start(6);
                } else {
                    kill_enemy(i);
                }
                break;
            }
        }
    }
}

static void update_step(int input)
{
    int i;
    frame_no++;
    if (banner_t > 0 && --banner_t == 0)
        erase_box(40, 84, 52, 10);

    /* jogador: sobe/desce no corredor, atira dos dois lados */
    if (player_dead_t > 0) {
        if (--player_dead_t == 0 && lives > 0) {
            clear_entities();
            draw_bg();
            draw_hud(1);
            player_y = lane_cy(3) - 5;
            prev_player_y = player_y;
            invuln = 90;
            spawn_t = 40;
            prize_t = 300;
        }
    } else {
        if (input & MOVE_UP)
            player_y -= 2;
        if (input & MOVE_DOWN)
            player_y += 2;
        if (player_y < 14) player_y = 14;
        if (player_y > 170) player_y = 170;
        if (fire_cool > 0)
            fire_cool--;
        if ((input & MOVE_FIRE) && banner_t == 0 && fire_cool == 0 &&
            (!shot_l_active || !shot_r_active)) {
            if (!shot_l_active) {
                shot_l_active = 1;
                shot_l_x = 46;
                shot_l_y = player_y + 4;
            }
            if (!shot_r_active) {
                shot_r_active = 1;
                shot_r_x = 70;
                shot_r_y = player_y + 4;
            }
            fire_cool = 6;
            sfx_start(1);
        }
        if (invuln > 0)
            invuln--;
    }

    if (shot_l_active)
        move_shot(&shot_l_active, &shot_l_x, shot_l_y, -1);
    if (shot_r_active)
        move_shot(&shot_r_active, &shot_r_x, shot_r_y, 1);

    /* nascimento dos inimigos */
    if (banner_t == 0 && player_dead_t == 0) {
        int maxact = 4 + wave;
        if (maxact > 9)
            maxact = 9;
        if (--spawn_t <= 0) {
            int interval = 52 - wave * 5;
            if (interval < 24)
                interval = 24;
            spawn_t = interval;
            if (enemies_active < maxact)
                spawn_enemy();
        }
    }

    /* inimigos atravessam as pistas dos dois lados */
    for (i = 0; i < NENEMY; i++) {
        if (!enemy_state[i])
            continue;
        if (enemy_flash[i] > 0)
            enemy_flash[i]--;
        if (banner_t > 0 || player_dead_t > 0)
            continue;
        enemy_acc[i] += enemy_speed(i);
        while (enemy_acc[i] >= 2) {
            enemy_acc[i] -= 2;
            enemy_x[i] += enemy_dir[i];
        }
        /* chegou ao outro lado: vira e volta (pressao crescente) */
        if (enemy_x[i] <= 0) {
            enemy_x[i] = 0;
            enemy_dir[i] = 1;
        } else if (enemy_x[i] >= 116) {
            enemy_x[i] = 116;
            enemy_dir[i] = -1;
        }
        /* trocador: muda de pista fora do corredor */
        if (enemy_type[i] == 2) {
            if (enemy_changing[i]) {
                int ty = lane_cy(enemy_lane[i]) - 5;
                if (enemy_y[i] < ty) enemy_y[i]++;
                else if (enemy_y[i] > ty) enemy_y[i]--;
                if (enemy_y[i] == ty) {
                    enemy_changing[i] = 0;
                    enemy_change_t[i] = 90 + (int)(rnd() % 110);
                }
            } else if (--enemy_change_t[i] <= 0) {
                if (enemy_x[i] + 12 < 50 || enemy_x[i] > 78) {
                    int nl = enemy_lane[i];
                    if (nl == 0) nl = 1;
                    else if (nl == NLANE - 1) nl = NLANE - 2;
                    else nl += (rnd() & 1) ? 1 : -1;
                    enemy_lane[i] = (unsigned char)nl;
                    enemy_changing[i] = 1;
                    lane_changes++;
                } else {
                    enemy_change_t[i] = 12;  /* espera sair do centro */
                }
            }
        }
        /* colisao com a nave no corredor */
        if (player_dead_t == 0 && invuln == 0 && lives > 0 &&
            boxes_overlap(enemy_x[i] + 1, enemy_y[i] + 1, 10, 8,
                          PLAYER_X + 1, player_y + 1, 10, 8)) {
            enemy_state[i] = 0;
            enemies_active--;
            player_die();
        }
    }

    /* premio no corredor: vale pontos se a nave encostar */
    if (!prize_active && banner_t == 0 && player_dead_t == 0) {
        if (--prize_t <= 0) {
            prize_active = 1;
            prize_y = lane_cy((int)(rnd() % NLANE)) - 4;
            prize_dir = (rnd() & 1) ? 1 : -1;
            prize_life = 260;
        }
    } else if (prize_active) {
        if (--prize_life <= 0) {
            prize_active = 0;
            prize_t = 420 + (int)(rnd() % 300);
        } else {
            if ((frame_no & 1) == 0)
                prize_y += prize_dir;
            if (prize_y < 16) { prize_y = 16; prize_dir = 1; }
            if (prize_y > 168) { prize_y = 168; prize_dir = -1; }
            if (player_dead_t == 0 &&
                boxes_overlap(60, prize_y, 8, 8,
                              PLAYER_X, player_y, 12, 10)) {
                int value = 150 + 50 * wave;
                if (value > 500)
                    value = 500;
                prize_active = 0;
                prizes_collected++;
                prize_t = 420 + (int)(rnd() % 300);
                sfx_start(4);
                add_score(value);
            }
        }
    }

    for (i = 0; i < NEXPL; i++)
        if (ex_t[i] > 0)
            ex_t[i]--;
}

/* ---------------- desenhos originais ---------------- */
static void draw_player(int x, int y)
{
    rect_fast(x + 3, y + 2, 6, 6, COL_GREEN);
    rect_fast(x + 5, y, 2, 2, COL_GREEN);
    rect_fast(x + 5, y + 8, 2, 2, COL_GREEN);
    rect_fast(x, y + 4, 3, 2, COL_YELLOW);      /* canhao esq. */
    rect_fast(x + 9, y + 4, 3, 2, COL_YELLOW);  /* canhao dir. */
    rect_fast(x + 5, y + 4, 2, 2, COL_RED);
}

static void draw_enemy(int i)
{
    int x = enemy_x[i], y = enemy_y[i];
    int dir = enemy_dir[i];
    if (enemy_type[i] == 0) {                   /* seta vermelha */
        rect_fast(x + 2, y + 3, 8, 4, COL_RED);
        rect_fast(dir > 0 ? x + 10 : x, y + 4, 2, 2, COL_RED);
        rect_fast(dir > 0 ? x : x + 10, y + 1, 2, 2, COL_YELLOW);
        rect_fast(dir > 0 ? x : x + 10, y + 7, 2, 2, COL_YELLOW);
        plot(x + 5, y + 4, COL_YELLOW);
    } else if (enemy_type[i] == 1) {            /* tanque verde */
        unsigned char body = enemy_flash[i] > 0 ? COL_YELLOW :
                             COL_GREEN;
        rect_fast(x + 1, y + 3, 10, 5, body);
        rect_fast(x + 4, y + 1, 4, 2, body);
        rect_fast(dir > 0 ? x + 8 : x, y + 2, 4, 1, COL_YELLOW);
        rect_fast(x, y + 8, 12, 2, COL_RED);
        plot(x + 2, y + 8, COL_YELLOW);
        plot(x + 6, y + 8, COL_YELLOW);
        plot(x + 10, y + 8, COL_YELLOW);
    } else if (enemy_type[i] == 2) {            /* trocador */
        rect_fast(x + 5, y, 2, 2, COL_YELLOW);
        rect_fast(x + 3, y + 2, 6, 2, COL_YELLOW);
        rect_fast(x + 1, y + 4, 10, 2, COL_YELLOW);
        rect_fast(x + 3, y + 6, 6, 2, COL_YELLOW);
        rect_fast(x + 5, y + 8, 2, 2, COL_YELLOW);
        rect_fast(x + 5, y + 4, 2, 2, COL_RED);
    } else {                                    /* fantasma */
        if (((frame_no / 10) & 1) && enemy_flash[i] == 0)
            return;                             /* invisivel */
        rect_fast(x + 2, y + 1, 8, 7, COL_GREEN);
        rect_fast(x + 4, y, 4, 1, COL_GREEN);
        rect_fast(x + 2, y + 8, 2, 2, COL_GREEN);
        rect_fast(x + 5, y + 8, 2, 2, COL_GREEN);
        rect_fast(x + 8, y + 8, 2, 2, COL_GREEN);
        plot(x + 4, y + 3, COL_YELLOW);
        plot(x + 7, y + 3, COL_YELLOW);
        rect_fast(x + 4, y + 6, 4, 1, COL_RED);
    }
}

static void draw_prize(int y)
{
    rect_fast(63, y, 2, 2, COL_YELLOW);
    rect_fast(61, y + 2, 6, 2, COL_YELLOW);
    rect_fast(60, y + 4, 8, 2, COL_YELLOW);
    rect_fast(62, y + 6, 4, 2, COL_YELLOW);
    rect_fast(63, y + 3, 2, 2, COL_RED);
}

static void erase_dynamic(void)
{
    int i;
    for (i = 0; i < NENEMY; i++)
        if (prev_enemy_on[i]) {
            erase_box(prev_enemy_x[i], prev_enemy_y[i], 12, 10);
            prev_enemy_on[i] = 0;
        }
    if (prev_shot_l_on)
        erase_box(prev_shot_l_x, prev_shot_l_y, 6, 2);
    prev_shot_l_on = 0;
    if (prev_shot_r_on)
        erase_box(prev_shot_r_x, prev_shot_r_y, 6, 2);
    prev_shot_r_on = 0;
    if (prev_prize_on)
        erase_box(60, prev_prize_y, 8, 8);
    prev_prize_on = 0;
    for (i = 0; i < NEXPL; i++)
        if (prev_ex_on[i]) {
            erase_box(ex_x[i], ex_y[i], 12, 10);
            prev_ex_on[i] = 0;
        }
    erase_box(PLAYER_X, prev_player_y, 12, 10);
}

static void draw_dynamic(void)
{
    int i;
    if (prize_active) {
        draw_prize(prize_y);
        prev_prize_on = 1;
        prev_prize_y = prize_y;
    }
    for (i = 0; i < NENEMY; i++)
        if (enemy_state[i]) {
            draw_enemy(i);
            prev_enemy_x[i] = enemy_x[i];
            prev_enemy_y[i] = enemy_y[i];
            prev_enemy_on[i] = 1;
        }
    for (i = 0; i < NEXPL; i++)
        if (ex_t[i] > 0) {
            unsigned char c = (ex_t[i] & 2) ? COL_YELLOW : COL_RED;
            rect_fast(ex_x[i] + 5, ex_y[i], 2, 10, c);
            rect_fast(ex_x[i], ex_y[i] + 4, 12, 2, c);
            plot(ex_x[i] + 1, ex_y[i] + 1, c);
            plot(ex_x[i] + 10, ex_y[i] + 1, c);
            plot(ex_x[i] + 1, ex_y[i] + 8, c);
            plot(ex_x[i] + 10, ex_y[i] + 8, c);
            prev_ex_on[i] = 1;
        }
    if (shot_l_active) {
        rect_fast(shot_l_x, shot_l_y, 6, 2, COL_YELLOW);
        prev_shot_l_on = 1;
        prev_shot_l_x = shot_l_x;
        prev_shot_l_y = shot_l_y;
    }
    if (shot_r_active) {
        rect_fast(shot_r_x, shot_r_y, 6, 2, COL_YELLOW);
        prev_shot_r_on = 1;
        prev_shot_r_x = shot_r_x;
        prev_shot_r_y = shot_r_y;
    }
    if (player_dead_t == 0 &&
        !(invuln > 0 && ((frame_no >> 2) & 1)))
        draw_player(PLAYER_X, player_y);
    prev_player_y = player_y;
    if (banner_t > 0) {
        draw_text_c(84, "ONDA", COL_YELLOW, 2);
        draw_num(76, 84, (unsigned int)wave, 2, COL_YELLOW);
    }
}

static void play_game(void)
{
    unsigned int last_ticks = ticks;
    score = 0;
    lives = 3;
    wave = 1;
    kills = 0;
    player_deaths = 0;
    prizes_collected = 0;
    lane_changes = 0;
    next_extra = 5000U;
    rng_state = (unsigned int)(ticks | 1);
    game_state = 1;
    setup_wave();
    draw_dynamic();

    while (lives > 0 || player_dead_t > 0) {
        int input, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        input = read_input();
        erase_dynamic();
        for (step = 0; step < dt; step++) {
            update_step(input);
            if (quota_left <= 0 && player_dead_t == 0) {
                wave++;
                setup_wave();
                break;
            }
        }
        draw_dynamic();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    sound_off();
    if (score > hi_score)
        hi_score = score;
    mirror_score();
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    game_state = 0;
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_text_c(12, "TURMOIL", COL_RED, 3);
    draw_text_c(10, "TURMOIL", COL_YELLOW, 3);
    draw_text_c(30, "MC-1000", COL_GREEN, 2);
    /* miniatura do corredor com as pistas */
    rect_fast(CORR_L, 44, 1, 44, COL_GREEN);
    rect_fast(CORR_R, 44, 1, 44, COL_GREEN);
    rect_fast(0, 58, 128, 1, COL_GREEN);
    rect_fast(0, 74, 128, 1, COL_GREEN);
    draw_player(PLAYER_X, 61);
    enemy_x[0] = 14; enemy_y[0] = 45; enemy_type[0] = 0;
    enemy_dir[0] = 1; enemy_flash[0] = 0;
    draw_enemy(0);
    enemy_x[0] = 100; enemy_y[0] = 75; enemy_type[0] = 2;
    enemy_dir[0] = -1;
    draw_enemy(0);
    draw_prize(45);
    draw_text(8, 94, "SETA 40   TANQUE 90", COL_RED, 1);
    draw_text(8, 104, "TROCADOR 80 MUDA DE PISTA", COL_YELLOW, 1);
    draw_text(8, 114, "FANTASMA 120 PISCA", COL_GREEN, 1);
    draw_text(8, 124, "PREMIO NO CORREDOR: PEGUE", COL_YELLOW, 1);
    draw_text_c(136, "Q SOBE  A DESCE  M ATIRA", COL_YELLOW, 1);
    draw_text_c(146, "ATIRA DOS DOIS LADOS", COL_GREEN, 1);
    draw_text_c(158, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(34, 168, "RECORDE", COL_GREEN, 1);
        draw_num(66, 168, hi_score, 6, COL_YELLOW);
    }
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    draw_title();
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return;
        }
        prev = input;
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(8, 178, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(179, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    game_state = 2;
    rect_fast(14, 62, 100, 68, COL_GREEN);
    rect_fast(16, 64, 96, 64, COL_BLUE);
    draw_text_c(74, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(72, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 94, "PONTOS", COL_GREEN, 1);
    draw_num(58, 94, score, 6, COL_YELLOW);
    draw_text(30, 104, "ONDA", COL_GREEN, 1);
    draw_num(52, 104, (unsigned int)wave, 2, COL_YELLOW);
    draw_text(30, 114, "RECORDE", COL_GREEN, 1);
    draw_num(62, 114, hi_score, 6, COL_YELLOW);
    draw_text_c(122, "FOGO VOLTA", COL_GREEN, 1);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        frame_no++;
    }
}
/* ---------------- modo de jogo e partida ---------------- */

#define MC_PLAY    ((volatile unsigned char *)0x0104)
#define MC_PLAYMX  ((volatile unsigned char *)0x0105)
#define MC_HEAD    ((volatile unsigned char *)0x0106)
#define MC_RCRDPT  ((volatile unsigned int *)0x0109)
#define MC_RECORD  ((volatile unsigned char *)0x010B)
#define MC_KEY0    ((volatile unsigned char *)0x011B)
#define MC_JOB     ((volatile unsigned char *)0x0120)
#define MC_SCOREA  ((volatile unsigned char *)0x0123)
#define MC_SCOREB  ((volatile unsigned char *)0x0124)
#define MC_SHAPE0  ((volatile unsigned char *)0x0125)
#define MC_JOBM    ((volatile unsigned char *)0x0130)
#define MC_DSNAM   ((volatile unsigned int *)0x0163)
#define MC_DENAM   ((volatile unsigned int *)0x0165)

static void gaming_mode_init(void)
{
    int i;
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    for (i = 0; i < 256; i++)
        page[i] = 0xFF;             /* musica/shape/etc. desligados */
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    for (i = 0; i < 16; i++)
        MC_RECORD[i] = 0;
    for (i = 0; i < 4; i++)
        MC_KEY0[i] = 0xFF;
    *MC_JOB = 0xC9;                 /* RET */
    *MC_SCOREA = 0;
    *MC_SCOREB = 0;
    *MC_SHAPE0 = 0xFF;
    *MC_JOBM = 0xC9;                /* RET */
    page[0x39] = 0;
    page[0x42] = 0;
    page[0x4B] = 0;
    page[0x5E] = 0;
    *MC_DSNAM = 0x8000;
    *MC_DENAM = 0x8200;
}

int main(void)
{
    hi_score = 0;
    frame_no = 0;
    game_state = 0;
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, 0x98);           /* MC6847 CG6, CSS=0 */
    ay_init();
    *(unsigned char *)0x0038 = 0xC3;
    *(unsigned int *)0x0039 = (unsigned int)tick_isr;
    ticks = 0;
    next_frame = 0;
    __asm__("\tei\n");
    for (;;) {
        title_screen();
        play_game();
        game_over_screen();
    }
    return 0;
}

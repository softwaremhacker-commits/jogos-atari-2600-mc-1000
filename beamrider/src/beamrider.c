/*
 * BEAMRIDER MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do piloto sobre a grade de
 * feixes: a nave desliza na base de 5 feixes em perspectiva,
 * inimigos descem pelos feixes crescendo e atirando, detritos
 * indestrutiveis precisam ser evitados, cada setor tem uma cota
 * de inimigos e, cumprida a cota, a nave capitania cruza o
 * horizonte e so cai com torpedo (3 por setor). Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos,
 * regras numericas e sons sao originais, feitos para o hardware
 * do MC-1000. Credito: Marcelo Coelho Silva.
 *
 * No 35 do catalogo Top 100 do conjunto MC 1000 Software
 * (conversoes dos 100 principais jogos do Atari 2600).
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall! MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6 porque a leitura do jogo e por cor: fundo azul, feixes
 *    e detritos amarelos, inimigos e capitania vermelhos, nave e
 *    tiros verdes. Os 5 feixes sao posicoes discretas e os
 *    sprites crescem de 4 a 16 px, o que cabe nos 128 px; o RG6
 *    daria linhas mais finas, mas tudo branco sobre preto e o
 *    detrito (evitar) ficaria igual ao inimigo (atirar).
 *  - Desenho incremental: grade desenhada uma vez; cada entidade
 *    apaga so a sua caixa anterior, repintando o fundo procedural
 *    (azul + feixes + transversais + estrelas) na caixa.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q e o baixo); M/espaco = teclado (Q lanca
 *    torpedo, O/P lados, M/espaco tiro). Sem isso Q geraria
 *    sobe+desce e cancelaria. No joystick, cima lanca o torpedo.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: esquerda/direita deslizar; fogo = tiro normal
 * (ilimitado); cima = torpedo (3 por setor, so ele derruba a
 * nave capitania).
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

#define HUD_H       14
#define HORIZON     36
#define ARRIVE_Y    168
#define SHIP_Y      172
#define NEN         6
#define NDEB        3
#define NSHOT       4
#define NESHOT      4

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
    {'A', {2,5,7,5,5}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}}, {':', {0,2,0,2,0}},
    {'B', {6,5,6,5,6}}, {'J', {1,1,1,5,2}}, {'K', {5,5,6,5,5}},
    {'W', {5,5,5,7,5}}, {'X', {5,5,2,5,5}}, {'Z', {7,1,2,4,7}},
    {'+', {0,2,7,2,0}}, {'.', {0,0,0,0,2}},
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
    char buf[6];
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
        static const unsigned char keys[4][3] = {
            {0x7F, 0x02, MOVE_LEFT},   /* O */
            {0xFE, 0x04, MOVE_RIGHT},  /* P */
            {0xDF, 0x02, MOVE_FIRE},   /* M */
            {0xEF, 0x08, MOVE_FIRE}    /* espaco */
        };
        int i;
        input_fire_key = 0;
        for (i = 0; i < 4; i++)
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


/* ---------------- som: efeitos originais no AY ----------------
 * Canal A: tons. Ruido no canal C: explosoes.
 * 1 tiro 2 explosao 3 torpedo 4 morte 5 setor 6 capitania
 * 7 vida extra 8 impacto sem dano */
static int sfx_frames;
static int sfx_kind;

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
    sfx_frames = 0;
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}


static void sfx_start(int kind)
{
    static const unsigned char dur[9] =
        {0, 7, 20, 26, 44, 54, 60, 48, 6};
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static const int sfx_base[9] =
    {0, 480, 680, 130, 790, 300, 720, 220, 900};
static const signed char sfx_slope[9] =
    {0, -55, -22, 19, -15, -5, -9, -4, 0};

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    ay_tone(0, sfx_base[sfx_kind] + sfx_slope[sfx_kind] * sfx_frames,
            11);
    if (sfx_kind == 2)
        ay_noise(16 - sfx_frames / 2, 13);
    else if (sfx_kind == 4 || sfx_kind == 6)
        ay_noise(sfx_kind == 4 ? 9 : 5, 13);
    else if (sfx_kind == 3)
        ay_noise(20, 5);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int ship_x;
unsigned int score;
int lives;
int sector;
int phase;                  /* 0 cota de inimigos, 1 capitania */
int quota_left;
int torpedoes;
int kills;
int shots_fired;
int torpedoes_fired;
int mothership_x;
int mothership_hits;
int enemy_count;
int debris_count;
int escapes;
int enemy0_x, enemy0_z, enemy0_beam;

static unsigned int hi_score;
static unsigned int rng;
static int frame_no;
static unsigned char invuln;
static unsigned char banner;          /* passos restantes do aviso */
static unsigned char banner_kind;
static unsigned char banner_drawn;     /* 0 setor, 1 capitania, 2 setor limpo */
static unsigned char spawn_timer;
static int debris_timer;
static unsigned char fire_cooldown;
static unsigned int next_extra;
static unsigned char sector_end_timer; /* >0: contando p/ proximo setor */

struct ent {
    unsigned char on, beam, kind, timer, swapped;
    unsigned char x, y, w, h, px, py, pw, ph, drawn;
    int z;                  /* 0..1600 (fixo /16), 1600 = base */
};
static struct ent enemies[NEN];
static struct ent debris[NDEB];

struct shot {
    unsigned char on, x, y, px, py, drawn;
    signed char dx, acc;    /* convergencia p/ o centro, /8 px */
};
static struct shot shots[NSHOT];
static struct shot eshots[NESHOT];
static unsigned char eshot_beam[NESHOT];
static struct shot torp;

static unsigned char mother_on, mother_drawn;
static signed char mother_dir;
static int mother_px;
static int ship_px;
static unsigned char ship_drawn;
static unsigned char expl_on, expl_t;
static int expl_x, expl_y;
static int expl_px, expl_py, expl_pw;
static unsigned char expl_drawn;

static int rnd(int n)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)(rng % (unsigned int)n);
}

/* x do feixe (0..4) na altura y: reta do horizonte a base.
 * Espacamento entre feixes: 10 px no horizonte, 26 px na base. */
static int beam_x(int beam, int y)
{
    return 64 + (beam - 2) * (10 + (y - HORIZON) * 16 / 132);
}

/* posicao/tamanho em perspectiva a partir de z (0..1600) */
static void ent_geom(struct ent *e)
{
    int zz = e->z / 16;                     /* 0..100 */
    e->y = HORIZON + (zz * zz / 100) * 33 / 25;
    e->x = beam_x(e->beam, e->y);
    e->w = 4 + zz / 8;                      /* 4..16 */
    e->h = 3 + zz / 12;                     /* 3..11 */
    if (e->kind == 1) {                     /* dardo: menor */
        e->w = 3 + zz / 11;
        e->h = 4 + zz / 9;
    }
}

static const unsigned char cross_ys[5] = { 48, 66, 90, 120, 152 };
static const unsigned char star_x[28] = {
    6,18,30,41,52,63,74,85,96,107,118,12,24,36,
    48,58,70,80,92,103,114,9,21,33,45,88,99,121
};
static const unsigned char star_y[28] = {
    17,22,16,26,19,30,17,24,16,28,20,31,18,33,
    22,16,32,19,27,17,31,25,29,20,33,23,18,26
};

/* apaga uma caixa repintando o fundo procedural (incremental) */
static void erase_box(int x, int y, int w, int h)
{
    int py, b, i;
    if (x < 0) { w += x; x = 0; }
    if (y < HUD_H) { h -= HUD_H - y; y = HUD_H; }
    if (x + w > 128) w = 128 - x;
    if (y + h > 192) h = 192 - y;
    if (w <= 0 || h <= 0)
        return;
    rect_fast(x, y, w, h, COL_BLUE);
    for (py = y; py < y + h; py++) {
        if (py >= HORIZON && py <= ARRIVE_Y + 8) {
            int sp = 10 + (py - HORIZON) * 16 / 132;
            for (b = -2; b <= 2; b++) {
                int px = 64 + b * sp;
                if (px >= x && px < x + w)
                    plot(px, py, COL_YELLOW);
            }
            if (py == 48 || py == 66 || py == 90 || py == 120 ||
                py == 152) {
                int x0 = 64 - 2 * sp, x1 = 64 + 2 * sp;
            if (x0 < x) x0 = x;
            if (x1 >= x + w) x1 = x + w - 1;
                if (x1 >= x0)
                    rect_fast(x0, py, x1 - x0 + 1, 1, COL_GREEN);
            }
        }
        if (py == HORIZON)
            rect_fast(x, py, w, 1, COL_YELLOW);
    }
    if (y < HORIZON)
        for (i = 0; i < 28; i++)
            if (star_x[i] >= x && star_x[i] < x + w &&
                star_y[i] >= y && star_y[i] < y + h)
                plot(star_x[i], star_y[i], COL_YELLOW);
}

static void draw_grid(void)
{
    int y, b, i;
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    for (i = 0; i < 28; i++)
        plot(star_x[i], star_y[i], COL_YELLOW);
    for (i = 0; i < 5; i++) {
        int sp = 10 + (cross_ys[i] - HORIZON) * 16 / 132;
        rect_fast(64 - 2 * sp, cross_ys[i], 4 * sp + 1, 1, COL_GREEN);
    }
    for (y = HORIZON; y <= ARRIVE_Y + 8; y++) {
        int sp = 10 + (y - HORIZON) * 16 / 132;
        for (b = -2; b <= 2; b++)
            plot(64 + b * sp, y, COL_YELLOW);
    }
    rect_fast(0, HORIZON, 128, 1, COL_YELLOW);
    rect_fast(0, 186, 128, 2, COL_GREEN);
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static int hud_score, hud_lives, hud_sector, hud_quota, hud_torp;

static void hud_val(int x, int y, int w, unsigned int v, int digits)
{
    rect_fast(x, y, w, 5, COL_BLUE);
    draw_num(x, y, v, digits, COL_YELLOW);
}

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(62, 2, "SETOR", COL_GREEN, 1);
        draw_text(2, 8, "FALTAM", COL_GREEN, 1);
        draw_text(50, 8, "TORP", COL_GREEN, 1);
        draw_text(92, 8, "VIDAS", COL_GREEN, 1);
        hud_score = hud_lives = hud_sector = hud_quota = hud_torp = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        hud_val(28, 2, 24, score, 6);
        mirror_score();
    }
    if (sector != hud_sector) {
        hud_sector = sector;
        hud_val(86, 2, 12, (unsigned int)sector, 2);
    }
    if (quota_left != hud_quota) {
        hud_quota = quota_left;
        hud_val(28, 8, 12,
                (unsigned int)(quota_left < 0 ? 0 : quota_left), 2);
    }
    if (torpedoes != hud_torp) {
        hud_torp = torpedoes;
        rect_fast(68, 8, 20, 5, COL_BLUE);
        for (i = 0; i < torpedoes && i < 3; i++) {
            rect_fast(69 + i * 7, 8, 2, 3, COL_YELLOW);
            rect_fast(68 + i * 7, 11, 4, 2, COL_RED);
        }
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(114, 8, 14, 5, COL_BLUE);
        for (i = 0; i < lives && i < 3; i++) {
            rect_fast(115 + i * 5, 9, 3, 2, COL_GREEN);
            rect_fast(116 + i * 5, 8, 1, 1, COL_YELLOW);
        }
    }
}

/* ---------------- desenho das entidades (formas originais) ------- */
static void draw_ship_at(int cx, int cy)
{
    rect_fast(cx - 1, cy - 6, 3, 4, COL_YELLOW);       /* nariz */
    rect_fast(cx - 3, cy - 3, 7, 4, COL_GREEN);        /* fuselagem */
    rect_fast(cx - 8, cy + 1, 17, 3, COL_GREEN);       /* asas */
    rect_fast(cx - 8, cy + 4, 4, 2, COL_RED);
    rect_fast(cx + 5, cy + 4, 4, 2, COL_RED);
    if ((frame_no & 2) == 0)
        rect_fast(cx - 1, cy + 6, 3, 3, COL_YELLOW);   /* chama */
}

static void draw_enemy(struct ent *e)
{
    int w = e->w, h = e->h, cx = e->x;
    int x = cx - w / 2, y = e->y - h / 2;
    if (e->kind == 1) {                                /* dardo */
        rect_fast(cx - 1, y, 3, h, COL_RED);
        rect_fast(x, y + h / 3, w, 2, COL_YELLOW);
        rect_fast(cx - 1, y + h - 2, 3, 2, COL_GREEN);
    } else if (e->kind == 2) {                         /* tecelao */
        rect_fast(x, y + h / 3, w, h / 3 + 1, COL_RED);
        rect_fast(cx - w / 4, y, w / 2, h / 3, COL_YELLOW);
        rect_fast(x, y + h - 2, 3, 2, COL_GREEN);
        rect_fast(x + w - 3, y + h - 2, 3, 2, COL_GREEN);
    } else {                                           /* disco */
        rect_fast(x, y + h / 2, w, h / 2, COL_RED);
        rect_fast(cx - w / 4, y, w / 2, h / 2, COL_YELLOW);
        if (w >= 10) {
            plot(x + 2, y + h - 2, COL_GREEN);
            plot(cx, y + h - 2, COL_GREEN);
            plot(x + w - 3, y + h - 2, COL_GREEN);
        }
    }
}

static void draw_debris(struct ent *e)
{
    int x = e->x - e->w / 2, y = e->y - e->h / 2;
    rect_fast(x, y, e->w, e->h, COL_YELLOW);
    if (e->w >= 7) {                                   /* X de aviso */
        int i;
        for (i = 0; i < e->w && i < e->h; i++) {
            plot(x + i, y + i, COL_RED);
            plot(x + e->w - 1 - i, y + i, COL_RED);
        }
    }
}

static void draw_mother(void)
{
    int x = mothership_x - 18;
    rect_fast(x + 4, 22, 28, 4, COL_RED);
    rect_fast(x, 26, 36, 5, COL_RED);
    rect_fast(x + 12, 18, 12, 4, COL_YELLOW);          /* cupula */
    rect_fast(x + 16, 31, 4, 3, COL_GREEN);
    plot(x + 4, 28, COL_YELLOW);
    plot(x + 12, 28, COL_GREEN);
    plot(x + 24, 28, COL_GREEN);
    plot(x + 32, 28, COL_YELLOW);
}

static void erase_ents(struct ent *e, int n)
{
    for (; n > 0; n--, e++)
        if (e->drawn) {
            erase_box(e->px, e->py, e->pw, e->ph);
            e->drawn = 0;
        }
}

static void erase_shots(struct shot *sh, int n, int w, int h)
{
    for (; n > 0; n--, sh++)
        if (sh->drawn) {
            erase_box(sh->px - 1, sh->py, w, h);
            sh->drawn = 0;
        }
}

static void erase_entities(void)
{
    if (ship_drawn) {
        erase_box(ship_px - 9, SHIP_Y - 7, 19, 17);
        ship_drawn = 0;
    }
    erase_ents(enemies, NEN);
    erase_ents(debris, NDEB);
    erase_shots(shots, NSHOT, 4, 8);
    erase_shots(eshots, NESHOT, 4, 7);
    if (torp.drawn) {
        erase_box(torp.px - 3, torp.py, 7, 11);
        torp.drawn = 0;
    }
    if (mother_drawn) {
        erase_box(mother_px - 19, 17, 38, 18);
        mother_drawn = 0;
    }
    if (expl_drawn) {
        erase_box(expl_px, expl_py, expl_pw, expl_pw);
        expl_drawn = 0;
    }
}

static void draw_ents(struct ent *e, int n, int is_debris)
{
    for (; n > 0; n--, e++)
        if (e->on) {
            ent_geom(e);
            if (is_debris)
                draw_debris(e);
            else
                draw_enemy(e);
            e->px = e->x - e->w / 2 - 1;
            e->py = e->y - e->h / 2 - 1;
            e->pw = e->w + 2;
            e->ph = e->h + 2;
            e->drawn = 1;
        }
}

static void draw_entities(void)
{
    int i;
    draw_ents(debris, NDEB, 1);
    draw_ents(enemies, NEN, 0);
    for (i = 0; i < NESHOT; i++)
        if (eshots[i].on) {
            rect_fast(eshots[i].x - 1, eshots[i].y, 2, 5, COL_RED);
            eshots[i].px = eshots[i].x;
            eshots[i].py = eshots[i].y;
            eshots[i].drawn = 1;
        }
    for (i = 0; i < NSHOT; i++)
        if (shots[i].on) {
            rect_fast(shots[i].x - 1, shots[i].y, 2, 6, COL_GREEN);
            plot(shots[i].x, shots[i].y - 1, COL_YELLOW);
            shots[i].px = shots[i].x;
            shots[i].py = shots[i].y - 1;
            shots[i].drawn = 1;
        }
    if (torp.on) {
        rect_fast(torp.x - 1, torp.y, 3, 7, COL_YELLOW);
        rect_fast(torp.x - 3, torp.y + 7, 7, 2, COL_RED);
        torp.px = torp.x;
        torp.py = torp.y;
        torp.drawn = 1;
    }
    if (mother_on) {
        draw_mother();
        mother_px = mothership_x;
        mother_drawn = 1;
    }
    if (expl_on) {
        int r = 3 + expl_t / 2;
        rect_fast(expl_x - r, expl_y - r / 2, r * 2, r, COL_RED);
        rect_fast(expl_x - r / 2, expl_y - r / 4, r, r / 2, COL_YELLOW);
        expl_px = expl_x - r - 1;
        expl_py = expl_y - r / 2 - 1;
        expl_pw = r * 2 + 2;
        expl_drawn = 1;
    }
    if (invuln == 0 || (frame_no & 4)) {
        draw_ship_at(ship_x, SHIP_Y);
        ship_px = ship_x;
        ship_drawn = 1;
    }
}

static void start_explosion(int x, int y)
{
    expl_on = 1;
    expl_x = x;
    expl_y = y;
    expl_t = 0;
}

static void add_score(unsigned int pts)
{
    score += pts;
    if (score >= next_extra) {
        next_extra += 10000U;
        if (lives < 5) {
            lives++;
            sfx_start(7);
        }
    }
}

static void clear_entities(void)
{
    memset(enemies, 0, sizeof(enemies));
    memset(debris, 0, sizeof(debris));
    memset(shots, 0, sizeof(shots));
    memset(eshots, 0, sizeof(eshots));
    torp.on = 0;
    mother_on = 0;
    expl_on = 0;
    enemy_count = 0;
    debris_count = 0;
}

static void setup_sector(void)
{
    clear_entities();
    phase = 0;
    quota_left = 10 + sector * 2;
    if (quota_left > 30)
        quota_left = 30;
    torpedoes = 3;
    ship_x = 64;
    invuln = 60;
    spawn_timer = 20;
    debris_timer = 150;
    fire_cooldown = 0;
    sector_end_timer = 0;
    banner = 50;
    banner_kind = 0;
    banner_drawn = 0;
    draw_grid();
    draw_hud(1);
}

static void start_mothership(void)
{
    int i;
    for (i = 0; i < NEN; i++) enemies[i].on = 0;
    for (i = 0; i < NDEB; i++) debris[i].on = 0;
    for (i = 0; i < NESHOT; i++) eshots[i].on = 0;
    phase = 1;
    quota_left = 0;
    mother_on = 1;
    mother_dir = (sector & 1) ? 1 : -1;
    mothership_x = mother_dir > 0 ? -16 : 144;
    banner = 70;
    banner_kind = 1;
    banner_drawn = 0;
    sfx_start(5);
}

static void draw_banner(void)
{
    if (banner_kind == 0) {
        draw_text_c(58, "SETOR", COL_RED, 2);
        draw_text_c(56, "SETOR", COL_YELLOW, 2);
        draw_num(58, 70, (unsigned int)sector, 2, COL_GREEN);
    } else if (banner_kind == 1) {
        draw_text_c(52, "NAVE CAPITANIA", COL_RED, 1);
        draw_text_c(60, "SO O TORPEDO DERRUBA", COL_YELLOW, 1);
    } else {
        draw_text_c(56, "SETOR LIMPO!", COL_YELLOW, 1);
    }
}

static int shot_hits(struct shot *sh, struct ent *e)
{
    return sh->x > e->x - e->w / 2 - 2 &&
           sh->x < e->x + e->w / 2 + 2 &&
           sh->y < e->y + e->h / 2 + 3 &&
           sh->y > e->y - e->h / 2 - 8;
}

/* um passo de jogo (~1/30 s); devolve 1 se a nave morreu */
static int update_step(int input, int up_edge)
{
    struct ent *e;
    struct shot *sh;
    int i, max_en;
    if (sector_end_timer > 0) {
        if (--sector_end_timer == 0) {
            sector++;
            setup_sector();
        }
        return 0;
    }
    if (phase == 0 && quota_left <= 0) {
        start_mothership();
        return 0;
    }
    /* nave desliza na base */
    if (input & MOVE_LEFT) ship_x -= 2;
    if (input & MOVE_RIGHT) ship_x += 2;
    if (ship_x < 10) ship_x = 10;
    if (ship_x > 118) ship_x = 118;
    if (fire_cooldown > 0)
        fire_cooldown--;
    if ((input & MOVE_FIRE) && fire_cooldown == 0)
        for (sh = shots, i = NSHOT; i > 0; i--, sh++)
            if (!sh->on) {
                sh->on = 1;
                sh->x = ship_x;
                sh->y = SHIP_Y - 12;
                sh->dx = (64 - ship_x) * 3 / 16;
                sh->acc = 0;
                shots_fired++;
                fire_cooldown = 7;
                sfx_start(1);
                break;
            }
    if (up_edge && torpedoes > 0 && !torp.on) {
        torpedoes--;
        torpedoes_fired++;
        torp.on = 1;
        torp.x = ship_x;
        torp.y = SHIP_Y - 14;
        sfx_start(3);
    }
    /* tiros normais sobem convergindo p/ o centro da grade */
    for (sh = shots, i = NSHOT; i > 0; i--, sh++)
        if (sh->on) {
            sh->y -= 5;
            sh->acc += sh->dx;
            while (sh->acc >= 8) { sh->x++; sh->acc -= 8; }
            while (sh->acc <= -8) { sh->x--; sh->acc += 8; }
            if (sh->y < HORIZON - 4)
                sh->on = 0;
        }
    if (torp.on) {
        torp.y -= 4;
        if (torp.y < 14)
            torp.on = 0;
    }
    /* surgimento de inimigos e detritos (so na fase da cota) */
    if (phase == 0) {
        max_en = 2 + sector;
        if (max_en > NEN) max_en = NEN;
        if (spawn_timer > 0)
            spawn_timer--;
        else if (enemy_count < max_en)
            for (e = enemies, i = NEN; i > 0; i--, e++)
                if (!e->on) {
                    e->on = 1;
                    e->beam = rnd(5);
                    e->z = 0;
                    e->swapped = 0;
                    e->timer = 50 + rnd(70);
                    e->kind = 0;
                    if (sector >= 2 && rnd(4) == 0)
                        e->kind = 1;
                    if (sector >= 3 && rnd(4) == 0)
                        e->kind = 2;
                    spawn_timer = 46 - sector * 3;
                    if (spawn_timer < 16)
                        spawn_timer = 16;
                    spawn_timer += rnd(24);
                    break;
                }
        if (debris_timer > 0)
            debris_timer--;
        else if (debris_count < NDEB)
            for (e = debris, i = NDEB; i > 0; i--, e++)
                if (!e->on) {
                    e->on = 1;
                    e->beam = rnd(5);
                    e->z = 0;
                    e->kind = 0;
                    debris_timer = 170 + rnd(140) - sector * 8;
                    if (debris_timer < 80)
                        debris_timer = 80;
                    break;
                }
    }
    /* inimigos descem crescendo; tecelao troca de feixe uma vez */
    enemy_count = 0;
    enemy0_x = -1;
    for (e = enemies, i = NEN; i > 0; i--, e++)
        if (e->on) {
            int spd = 5 + sector + (e->kind == 1 ? 3 : 0);
            if (spd > 15) spd = 15;
            e->z += spd;
            ent_geom(e);
            enemy_count++;
            if (enemy0_x < 0) {
                enemy0_x = e->x;
                enemy0_z = e->z;
                enemy0_beam = e->beam;
            }
            if (e->kind == 2 && !e->swapped && e->z > 750) {
                e->swapped = 1;
                if (e->beam == 0)
                    e->beam = 1;
                else if (e->beam == 4)
                    e->beam = 3;
                else
                    e->beam += rnd(2) ? 1 : -1;
            }
            if (e->timer > 0)
                e->timer--;
            else if (e->z > 420 && e->z < 1250) {
                int j;
                e->timer = 90 + rnd(90) - sector * 5;
                if (e->timer < 45)
                    e->timer = 45;
                for (sh = eshots, j = 0; j < NESHOT; j++, sh++)
                    if (!sh->on) {
                        sh->on = 1;
                        eshot_beam[j] = e->beam;
                        sh->y = e->y + 4;
                        sh->x = beam_x(e->beam, sh->y);
                        break;
                    }
            }
            if (e->z >= 1568) {
                e->on = 0;
                enemy_count--;
                if (invuln == 0 && e->x > ship_x - 15 &&
                    e->x < ship_x + 15)
                    return 1;
                escapes++;
            }
        }
    debris_count = 0;
    for (e = debris, i = NDEB; i > 0; i--, e++)
        if (e->on) {
            e->z += 4 + sector / 2;
            ent_geom(e);
            debris_count++;
            if (e->z >= 1568) {
                e->on = 0;
                debris_count--;
                if (invuln == 0 && e->x > ship_x - 14 &&
                    e->x < ship_x + 14)
                    return 1;
            }
        }
    /* tiros inimigos descem pelo feixe */
    for (sh = eshots, i = 0; i < NESHOT; i++, sh++)
        if (sh->on) {
            sh->y += 4;
            sh->x = beam_x(eshot_beam[i], sh->y);
            if (sh->y >= SHIP_Y - 4) {
                sh->on = 0;
                if (invuln == 0 && sh->x > ship_x - 9 &&
                    sh->x < ship_x + 9)
                    return 1;
            }
        }
    /* tiro normal x inimigo / detrito / capitania */
    for (sh = shots, i = NSHOT; i > 0; i--, sh++)
        if (sh->on) {
            int j;
            for (e = enemies, j = NEN; j > 0; j--, e++)
                if (e->on && shot_hits(sh, e)) {
                    static const unsigned int pts[3] = {50, 80, 120};
                    e->on = 0;
                    sh->on = 0;
                    kills++;
                    if (quota_left > 0)
                        quota_left--;
                    add_score(pts[e->kind]);
                    start_explosion(e->x, e->y);
                    sfx_start(2);
                    break;
                }
            if (!sh->on)
                continue;
            for (e = debris, j = NDEB; j > 0; j--, e++)
                if (e->on && shot_hits(sh, e)) {
                    sh->on = 0;    /* detrito e indestrutivel */
                    sfx_start(8);
                    break;
                }
            if (sh->on && mother_on && sh->y < 36 &&
                sh->x > mothership_x - 19 &&
                sh->x < mothership_x + 19) {
                sh->on = 0;        /* capitania ignora o tiro */
                sfx_start(8);
            }
        }
    /* capitania cruza o horizonte */
    if (phase == 1 && mother_on) {
        if ((frame_no & 1) == 0)
            mothership_x += mother_dir * (1 + sector / 4);
        if (torp.on && torp.y < 38 &&
            torp.x > mothership_x - 20 &&
            torp.x < mothership_x + 20) {
            torp.on = 0;
            mother_on = 0;
            mothership_hits++;
            add_score(1000U + (unsigned int)torpedoes * 250U);
            start_explosion(mothership_x, 26);
            sfx_start(6);
            banner = 60;
            banner_kind = 2;
            banner_drawn = 0;
            sector_end_timer = 75;
        } else if (mothership_x < -24 || mothership_x > 152) {
            if (torpedoes > 0 || torp.on) {
                mother_dir = -mother_dir;   /* volta pelo outro lado */
                mothership_x = mother_dir > 0 ? -20 : 148;
            } else {
                mother_on = 0;              /* escapou: sem bonus */
                banner = 60;
                banner_kind = 2;
                banner_drawn = 0;
                sector_end_timer = 60;
            }
        }
    }
    if (expl_on && ++expl_t > 14)
        expl_on = 0;
    if (invuln > 0)
        invuln--;
    return 0;
}

static void death_animation(void)
{
    int i;
    start_explosion(ship_x, SHIP_Y);
    sfx_start(4);
    for (i = 0; i < 42; i++) {
        erase_entities();
        if (expl_on) {
            expl_t++;
            if (expl_t > 20)
                expl_on = 0;
        }
        draw_entities();
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;

    score = 0;
    lives = 3;
    sector = 1;
    kills = 0;
    shots_fired = 0;
    torpedoes_fired = 0;
    mothership_hits = 0;
    escapes = 0;
    next_extra = 10000U;
    rng ^= ticks | 1U;
    setup_sector();

    while (lives > 0) {
        int input, dt, step, died = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        erase_entities();
        for (step = 0; step < dt && !died; step++) {
            int up_edge = step == 0 &&
                (input & MOVE_UP) && !(prev_input & MOVE_UP);
            died = update_step(input, up_edge);
        }
        prev_input = input;
        if (died) {
            lives--;
            draw_hud(0);
            death_animation();
            if (lives <= 0)
                return 0;
            clear_entities();
            ship_x = 64;
            invuln = 90;
            spawn_timer = 40;
            if (phase == 1) {
                mother_on = 1;
                mothership_x = mother_dir > 0 ? -16 : 144;
            }
            draw_grid();
            draw_hud(1);
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        draw_entities();
        if (banner > 0) {
            if (!banner_drawn) {
                draw_banner();
                banner_drawn = 1;
            }
            banner -= dt;
            if (banner <= 0) {
                banner_drawn = 0;
                erase_entities();
                draw_grid();
                draw_hud(1);
                draw_entities();
            }
        }
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    return 0;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void shadow_text(int y, const char *txt, int scale)
{
    draw_text_c(y + 2, txt, COL_RED, scale);
    draw_text_c(y, txt, COL_YELLOW, scale);
}

static void demo_ent(int beam, int z, int kind, int is_debris)
{
    struct ent demo;
    demo.beam = beam;
    demo.z = z;
    demo.kind = kind;
    ent_geom(&demo);
    if (is_debris)
        draw_debris(&demo);
    else
        draw_enemy(&demo);
}

static void draw_title(void)
{
    score = 0; lives = 3; sector = 1; quota_left = 12; torpedoes = 3;
    draw_grid();
    draw_hud(1);
    shadow_text(38, "BEAMRIDER", 2);
    demo_ent(1, 900, 0, 0);
    demo_ent(3, 1250, 2, 0);
    demo_ent(2, 600, 1, 0);
    demo_ent(4, 1050, 0, 1);
    draw_ship_at(64, SHIP_Y);
    rect_fast(0, 118, 128, 44, COL_BLUE);
    draw_text_c(120, "DESTRUA A COTA", COL_YELLOW, 1);
    draw_text_c(128, "CAPITANIA: SO TORPEDO", COL_GREEN, 1);
    draw_text_c(138, "O P MOVE  M TIRO  Q TORPEDO", COL_GREEN, 1);
    draw_text_c(148, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(30, 158, "RECORDE", COL_GREEN, 1);
        draw_num(62, 158, hi_score, 6, COL_YELLOW);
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
            erase_box(8, 180, 112, 8);
            if ((frame_no >> 4) & 1)
                draw_text_c(181, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void over_row(int y, const char *label, unsigned int v,
                     int digits)
{
    draw_text(26, y, label, COL_GREEN, 1);
    draw_num(56, y, v, digits, COL_YELLOW);
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 56, 100, 76, COL_GREEN);
    rect_fast(16, 58, 96, 72, COL_BLUE);
    shadow_text(64, "FIM DE JOGO", 2);
    over_row(90, "PONTOS", score, 6);
    over_row(100, "SETOR", (unsigned int)sector, 2);
    over_row(110, "RECORDE", hi_score, 6);
    if (score >= hi_score && score > 0)
        draw_text_c(120, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(130, "FOGO VOLTA", COL_GREEN, 1);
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
    rng = 0xACE1U;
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
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

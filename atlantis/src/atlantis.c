/*
 * ATLANTIS MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica de defesa da cidade submersa:
 * tres canhoes (central vertical, laterais diagonais, escolhidos
 * pela direcao) contra esquadrilhas gorgonianas que cruzam em
 * alturas e sentidos variados; o raio da morte desce em diagonal
 * rumo a uma instalacao e precisa ser interrompido a tiro; bonus
 * pelas instalacoes sobreviventes ao fim do dia; dias crescentes
 * ate o posto de comando cair. Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos, regras numericas e
 * sons sao originais. Credito: Marcelo Coelho Silva.
 *
 * Conjunto MC 1000 Software (conversoes dos 100 principais jogos
 * do Atari 2600, pedido de 2026-12-18).
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Beamrider MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo: fita principal -subtype=gaming (TLOAD, origem
 *    0x0100, entrada 0x0200), pagina 0x0100-0x01FF reinicializada,
 *    placar espelhado em MC_SCOREA/MC_SCOREB, IRQ da ROM nao
 *    encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6 porque a cena se le por cor: mar e ceu azuis, cupulas e
 *    leito verdes, canhoes e janelas amarelos, naves e raio da
 *    morte vermelhos. As trajetorias sao diagonais curtas e os
 *    alvos largos (naves de 12 px, instalacoes de 14 px), o que
 *    cabe nos 128 px; o RG6 daria diagonais mais finas, mas tudo
 *    branco sobre preto e o raio se confundiria com os tiros.
 *  - Desenho incremental: cena desenhada uma vez por dia; cada
 *    entidade apaga so a sua caixa, repintando o fundo procedural
 *    (ceu/mar/cupulas) na caixa.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q e o baixo); M/espaco = teclado (O/P
 *    escolhem o canhao lateral, Q o central, M/espaco atira).
 *  - IRQ propria de 368 Hz so contando ticks; dt compensado.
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

#define HUD_H 14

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
    char buf[7]; /* 6 digitos + terminador */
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
 * 1 tiro 2 explosao 3 raio 4 instalacao 5 dia/bonus 6 comando
 * 7 bonus 8 clique sem canhao */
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
unsigned int score;
int day;
int phase;                  /* 0 defesa, 1 bonus do dia, 2 cidade caiu */
int installations_alive;
int command_alive;
int cannons_alive;
int selected_cannon;        /* 0 esquerdo, 1 central, 2 direito */
int ships_left;             /* por surgir + em tela, no dia */
int ship_count;
int kills;
int shots_fired;
int rays_destroyed;
int installations_lost;
int ray_active;
int ray_target;
int enemy0_x, enemy0_y;

static unsigned int hi_score;
static unsigned int rng;
static int frame_no;

#define SURFACE_Y 64
#define CITY_TOP  152
#define NINST 7
#define NSHIP 8
static const unsigned char inst_x[NINST] = {12, 30, 46, 64, 82, 98, 116};
/* canhoes: instalacoes 0 (esq), 3 (comando), 6 (dir) */
static const unsigned char cannon_inst[3] = {0, 3, 6};
static unsigned char inst_alive[NINST];

struct ship {
    unsigned char on, kind, drawn;
    signed char dir;
    int x;                  /* centro, fixo /4 */
    unsigned char y;
    int px, py;
    signed char speed;      /* /4 px por passo */
};
static struct ship ships[NSHIP];

struct shot {
    unsigned char on, drawn, px, py;
    int x, y;
    signed char dx;
};
static struct shot shots[3];        /* um tiro por canhao */

static int to_spawn;
static int squad_left;
static unsigned char squad_lane, squad_kind, squad_timer;
static signed char squad_dir, squad_speed;
static int spawn_timer;
static int ray_timer;
static int ray_x0, ray_y0, ray_x1, ray_y1, ray_t, ray_dur;
static int ray_px, ray_py, ray_pw, ray_ph;
static unsigned char ray_drawn;
static unsigned char fire_cooldown;
static unsigned char banner, banner_kind, banner_drawn;
static int bonus_idx, bonus_timer;
static unsigned char expl_on, expl_t, expl_drawn;
static int expl_x, expl_y, expl_px, expl_py, expl_pw;
static int sel_px;
static unsigned char sel_drawn;

static int rnd(int n)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)(rng % (unsigned int)n);
}

static const unsigned char star_x[20] = {
    5,17,29,41,53,70,82,94,106,118,11,35,59,76,100,23,47,88,112,64
};
static const unsigned char star_y[20] = {
    18,26,20,32,17,24,30,19,27,21,40,44,38,42,36,52,56,50,54,46
};
static const unsigned char bub_x[16] = {
    8,24,40,56,72,88,104,120,16,48,80,112,32,64,96,6
};
static const unsigned char bub_y[16] = {
    84,102,76,120,90,132,80,112,140,96,124,86,116,138,104,128
};

static void draw_installation(int i)
{
    int cx = inst_x[i];
    int is_cannon = (i == 0 || i == 3 || i == 6);
    if (!inst_alive[i]) {                       /* escombro */
        rect_fast(cx - 7, 180, 15, 6, COL_RED);
        rect_fast(cx - 4, 176, 5, 4, COL_YELLOW);
        rect_fast(cx + 2, 178, 4, 2, COL_RED);
        return;
    }
    if (i == 3) {                               /* posto de comando */
        rect_fast(cx - 8, 170, 17, 16, COL_GREEN);
        rect_fast(cx - 6, 164, 13, 6, COL_GREEN);
        rect_fast(cx - 3, 158, 7, 6, COL_YELLOW);   /* cupula */
        rect_fast(cx - 1, 146, 3, 12, COL_RED);     /* cano vertical */
        plot(cx - 5, 174, COL_YELLOW);
        plot(cx + 5, 174, COL_YELLOW);
        plot(cx, 180, COL_YELLOW);
        plot(cx - 5, 181, COL_BLUE);
        plot(cx + 5, 181, COL_BLUE);
    } else if (is_cannon) {
        int d = (i == 0) ? 1 : -1;              /* diagonal p/ centro */
        int k;
        rect_fast(cx - 7, 174, 15, 12, COL_GREEN);
        rect_fast(cx - 5, 168, 11, 6, COL_YELLOW);
        for (k = 0; k < 9; k++)                 /* cano diagonal */
            rect_fast(cx + d * k - 1, 166 - k, 3, 2, COL_RED);
        plot(cx - 3, 179, COL_YELLOW);
        plot(cx + 3, 179, COL_YELLOW);
    } else {                                    /* cupula da cidade */
        rect_fast(cx - 7, 172, 15, 14, COL_GREEN);
        rect_fast(cx - 5, 166, 11, 6, COL_GREEN);
        rect_fast(cx - 2, 162, 5, 4, COL_YELLOW);
        plot(cx - 4, 176, COL_YELLOW);
        plot(cx, 176, COL_YELLOW);
        plot(cx + 4, 176, COL_YELLOW);
        plot(cx - 4, 181, COL_BLUE);
        plot(cx + 4, 181, COL_BLUE);
    }
}

/* apaga uma caixa repintando o fundo procedural (incremental) */
static void erase_box(int x, int y, int w, int h)
{
    int i;
    if (x < 0) { w += x; x = 0; }
    if (y < HUD_H) { h -= HUD_H - y; y = HUD_H; }
    if (x + w > 128) w = 128 - x;
    if (y + h > 192) h = 192 - y;
    if (w <= 0 || h <= 0)
        return;
    rect_fast(x, y, w, h, COL_BLUE);
    for (i = 0; i < 20; i++)
        if (star_x[i] >= x && star_x[i] < x + w &&
            star_y[i] >= y && star_y[i] < y + h)
            plot(star_x[i], star_y[i], COL_YELLOW);
    for (i = 0; i < 16; i++)
        if (bub_x[i] >= x && bub_x[i] < x + w &&
            bub_y[i] >= y && bub_y[i] < y + h)
            plot(bub_x[i], bub_y[i], COL_GREEN);
    if (y <= SURFACE_Y + 1 && y + h > SURFACE_Y - 1) {
        int px;
        for (px = x; px < x + w; px++)
            plot(px, SURFACE_Y + ((px >> 2) & 1), COL_GREEN);
    }
    if (y + h > 186)
        rect_fast(x, y > 186 ? y : 186, w,
                  y + h - (y > 186 ? y : 186), COL_GREEN);
    if (y + h > CITY_TOP)
        for (i = 0; i < NINST; i++)
            if (inst_x[i] + 9 >= x && inst_x[i] - 9 < x + w)
                draw_installation(i);
}

static void draw_scene(void)
{
    int i, px;
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    for (i = 0; i < 20; i++)
        plot(star_x[i], star_y[i], COL_YELLOW);
    for (i = 0; i < 16; i++)
        plot(bub_x[i], bub_y[i], COL_GREEN);
    for (px = 0; px < 128; px++)
        plot(px, SURFACE_Y + ((px >> 2) & 1), COL_GREEN);
    rect_fast(0, 186, 128, 6, COL_GREEN);        /* leito do mar */
    for (px = 2; px < 128; px += 7)
        plot(px, 189, COL_YELLOW);
    for (i = 0; i < NINST; i++)
        draw_installation(i);
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static int hud_score, hud_day, hud_left, hud_inst;

static void draw_hud(int force)
{
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(62, 2, "DIA", COL_GREEN, 1);
        draw_text(2, 8, "NAVES", COL_GREEN, 1);
        draw_text(50, 8, "INST", COL_GREEN, 1);
        hud_score = hud_day = hud_left = hud_inst = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 24, 5, COL_BLUE);
        draw_num(28, 2, score, 6, COL_YELLOW);
        mirror_score();
    }
    if (day != hud_day) {
        hud_day = day;
        rect_fast(76, 2, 12, 5, COL_BLUE);
        draw_num(76, 2, (unsigned int)day, 2, COL_YELLOW);
    }
    if (ships_left != hud_left) {
        hud_left = ships_left;
        rect_fast(26, 8, 12, 5, COL_BLUE);
        draw_num(26, 8, (unsigned int)(ships_left < 0 ? 0 : ships_left),
                 2, COL_YELLOW);
    }
    if (installations_alive != hud_inst) {
        int i;
        hud_inst = installations_alive;
        rect_fast(68, 8, 30, 5, COL_BLUE);
        for (i = 0; i < installations_alive && i < 7; i++)
            rect_fast(69 + i * 4, 9, 3, 3,
                      i == 3 ? COL_RED : COL_GREEN);
    }
}

/* ---------------- desenho das entidades (formas originais) ------- */
static void draw_ship(struct ship *s)
{
    int cx = s->x / 4, y = s->y, d = s->dir;
    if (s->kind == 0) {                         /* batedor vermelho */
        rect_fast(cx - 6, y, 13, 3, COL_RED);
        rect_fast(cx - 3, y - 3, 7, 3, COL_YELLOW);
        rect_fast(cx + d * 6 - 1, y + 3, 3, 2, COL_RED);
        plot(cx, y + 1, COL_GREEN);
    } else if (s->kind == 1) {                  /* cruzador amarelo */
        rect_fast(cx - 7, y, 15, 4, COL_YELLOW);
        rect_fast(cx - 4, y - 3, 9, 3, COL_RED);
        rect_fast(cx - d * 7 - 1, y - 4, 3, 4, COL_RED);
        plot(cx - 3, y + 1, COL_BLUE);
        plot(cx + 3, y + 1, COL_BLUE);
    } else {                                    /* bombardeiro verde */
        rect_fast(cx - 6, y - 1, 13, 5, COL_GREEN);
        rect_fast(cx - 2, y - 4, 5, 3, COL_RED);
        rect_fast(cx + d * 5 - 1, y + 4, 4, 2, COL_YELLOW);
        rect_fast(cx - d * 6 - 1, y + 4, 3, 2, COL_YELLOW);
    }
}

static void erase_entities(void)
{
    int i;
    for (i = 0; i < NSHIP; i++)
        if (ships[i].drawn) {
            erase_box(ships[i].px, ships[i].py, 18, 11);
            ships[i].drawn = 0;
        }
    for (i = 0; i < 3; i++)
        if (shots[i].drawn) {
            erase_box(shots[i].px - 1, shots[i].py, 4, 7);
            shots[i].drawn = 0;
        }
    if (ray_drawn) {
        erase_box(ray_px, ray_py, ray_pw, ray_ph);
        ray_drawn = 0;
    }
    if (expl_drawn) {
        erase_box(expl_px, expl_py, expl_pw, expl_pw);
        expl_drawn = 0;
    }
    if (sel_drawn) {
        erase_box(sel_px - 3, 138, 7, 6);
        sel_drawn = 0;
    }
}

static void draw_entities(void)
{
    int i, k;
    for (i = 0; i < NSHIP; i++)
        if (ships[i].on) {
            draw_ship(&ships[i]);
            ships[i].px = ships[i].x / 4 - 9;
            ships[i].py = ships[i].y - 5;
            ships[i].drawn = 1;
        }
    if (ray_active) {
        /* raio da morte: linha grossa da origem a ponta, piscando */
        int tx = ray_x0 + (ray_x1 - ray_x0) * ray_t / ray_dur;
        int ty = ray_y0 + (ray_y1 - ray_y0) * ray_t / ray_dur;
        unsigned char c = (frame_no & 2) ? COL_RED : COL_YELLOW;
        for (k = 0; k <= 24; k++) {
            int px = ray_x0 + (tx - ray_x0) * k / 24;
            int py = ray_y0 + (ty - ray_y0) * k / 24;
            rect_fast(px - 1, py - 1, 3, 3, c);
        }
        rect_fast(tx - 2, ty - 2, 5, 5, COL_YELLOW);
        ray_px = (ray_x0 < tx ? ray_x0 : tx) - 3;
        ray_py = (ray_y0 < ty ? ray_y0 : ty) - 3;
        ray_pw = (ray_x0 < tx ? tx - ray_x0 : ray_x0 - tx) + 7;
        ray_ph = (ray_y0 < ty ? ty - ray_y0 : ray_y0 - ty) + 7;
        ray_drawn = 1;
    }
    for (i = 0; i < 3; i++)
        if (shots[i].on) {
            rect_fast(shots[i].x - 1, shots[i].y, 3, 5, COL_YELLOW);
            plot(shots[i].x, shots[i].y - 1, COL_RED);
            shots[i].px = shots[i].x;
            shots[i].py = shots[i].y - 1;
            shots[i].drawn = 1;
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
    if (phase == 0 && inst_alive[cannon_inst[selected_cannon]] &&
        (frame_no & 4)) {                       /* canhao escolhido */
        int cx = inst_x[cannon_inst[selected_cannon]];
        rect_fast(cx - 2, 139, 5, 2, COL_YELLOW);
        plot(cx, 142, COL_YELLOW);
        sel_px = cx;
        sel_drawn = 1;
    }
}

static void start_explosion(int x, int y)
{
    expl_on = 1;
    expl_x = x;
    expl_y = y;
    expl_t = 0;
}

static void recount(void)
{
    int i;
    installations_alive = 0;
    cannons_alive = 0;
    for (i = 0; i < NINST; i++)
        if (inst_alive[i])
            installations_alive++;
    for (i = 0; i < 3; i++)
        if (inst_alive[cannon_inst[i]])
            cannons_alive++;
    command_alive = inst_alive[3];
}

static void clear_entities(void)
{
    memset(ships, 0, sizeof(ships));
    memset(shots, 0, sizeof(shots));
    ray_active = 0;
    expl_on = 0;
    ship_count = 0;
    squad_left = 0;
}

static void setup_day(void)
{
    clear_entities();
    phase = 0;
    to_spawn = 18 + day * 4;
    if (to_spawn > 44)
        to_spawn = 44;
    ships_left = to_spawn;
    spawn_timer = 30;
    ray_timer = 420 - day * 30;
    if (ray_timer < 180)
        ray_timer = 180;
    fire_cooldown = 0;
    banner = 55;
    banner_kind = 0;
    banner_drawn = 0;
    draw_scene();
    draw_hud(1);
}

static void start_bonus(void)
{
    phase = 1;
    bonus_idx = 0;
    bonus_timer = 25;
    banner = 0;
    draw_scene();
    draw_hud(1);
    draw_text_c(84, "FIM DO DIA", COL_YELLOW, 1);
    draw_text_c(94, "BONUS DAS INSTALACOES", COL_GREEN, 1);
    sfx_start(5);
}

static const unsigned char lane_y[7] = {24, 36, 48, 78, 94, 110, 126};

static void spawn_ship(void)
{
    int i;
    for (i = 0; i < NSHIP; i++)
        if (!ships[i].on) {
            ships[i].on = 1;
            ships[i].kind = squad_kind;
            ships[i].dir = squad_dir;
            ships[i].speed = squad_speed;
            ships[i].y = lane_y[squad_lane];
            ships[i].x = squad_dir > 0 ? -10 * 4 : 138 * 4;
            to_spawn--;
            return;
        }
}

static void start_ray(void)
{
    int tries, target = -1;
    for (tries = 0; tries < 12; tries++) {
        int t = rnd(NINST);
        if (inst_alive[t]) {
            target = t;
            break;
        }
    }
    if (target < 0)
        return;
    ray_target = target;
    ray_x1 = inst_x[target];
    ray_y1 = 168;
    ray_x0 = ray_x1 + (rnd(2) ? 44 : -44);
    if (ray_x0 < 6) ray_x0 = 6;
    if (ray_x0 > 122) ray_x0 = 122;
    ray_y0 = 26 + rnd(30);
    ray_t = 0;
    ray_dur = 190 - day * 12;
    if (ray_dur < 95)
        ray_dur = 95;
    ray_active = 1;
    sfx_start(3);
}

static void destroy_installation(int i)
{
    inst_alive[i] = 0;
    installations_lost++;
    recount();
    start_explosion(inst_x[i], 172);
    draw_installation(i);
    if (i == 3) {
        phase = 2;
        sfx_start(6);
    } else {
        sfx_start(4);
    }
}

/* tiro toca o raio? amostra pontos do segmento origem->ponta */
static int shot_hits_ray(struct shot *sh)
{
    int k;
    int tx = ray_x0 + (ray_x1 - ray_x0) * ray_t / ray_dur;
    int ty = ray_y0 + (ray_y1 - ray_y0) * ray_t / ray_dur;
    for (k = 0; k <= 16; k++) {
        int px = ray_x0 + (tx - ray_x0) * k / 16;
        int py = ray_y0 + (ty - ray_y0) * k / 16;
        if (sh->x > px - 4 && sh->x < px + 4 &&
            sh->y > py - 6 && sh->y < py + 4)
            return 1;
    }
    return 0;
}

/* um passo de jogo (~1/30 s) */
static void update_step(int input)
{
    int i, j;
    if (phase == 1) {                           /* contagem do bonus */
        if (--bonus_timer <= 0) {
            bonus_timer = 22;
            while (bonus_idx < NINST && !inst_alive[bonus_idx])
                bonus_idx++;
            if (bonus_idx < NINST) {
                score += 500U;
                draw_installation(bonus_idx);
                rect_fast(inst_x[bonus_idx] - 8, 140, 17, 7, COL_BLUE);
                draw_num(inst_x[bonus_idx] - 8, 141, 500, 3, COL_YELLOW);
                sfx_start(7);
                bonus_idx++;
                draw_hud(0);
            } else {
                day++;
                setup_day();
            }
        }
        return;
    }
    if (phase != 0)
        return;

    /* direcao escolhe o canhao; fogo atira com ele */
    if (input & MOVE_LEFT)
        selected_cannon = 0;
    else if (input & MOVE_RIGHT)
        selected_cannon = 2;
    else if (input & MOVE_UP)
        selected_cannon = 1;
    if (!inst_alive[cannon_inst[selected_cannon]]) {
        if (inst_alive[3])
            selected_cannon = 1;
        else if (inst_alive[0])
            selected_cannon = 0;
        else if (inst_alive[6])
            selected_cannon = 2;
    }
    if (fire_cooldown > 0)
        fire_cooldown--;
    if ((input & MOVE_FIRE) && fire_cooldown == 0 &&
        inst_alive[cannon_inst[selected_cannon]] &&
        !shots[selected_cannon].on) {
        struct shot *sh = &shots[selected_cannon];
        int cx = inst_x[cannon_inst[selected_cannon]];
        sh->on = 1;
        sh->dx = selected_cannon == 0 ? 2 :
                 selected_cannon == 2 ? -2 : 0;
        sh->x = cx + sh->dx * 5;
        sh->y = selected_cannon == 1 ? 142 : 154;
        shots_fired++;
        fire_cooldown = 9;
        sfx_start(1);
    }

    for (i = 0; i < 3; i++)
        if (shots[i].on) {
            shots[i].x += shots[i].dx;
            shots[i].y -= shots[i].dx ? 4 : 5;
            if (shots[i].y < HUD_H + 2 || shots[i].x < 2 ||
                shots[i].x > 126)
                shots[i].on = 0;
        }

    /* esquadrilhas: grupos na mesma altura, sentido e tipo */
    if (to_spawn > 0) {
        if (squad_left > 0) {
            if (--squad_timer <= 0) {
                squad_timer = 20;
                squad_left--;
                spawn_ship();
            }
        } else if (--spawn_timer <= 0) {
            squad_left = 2 + rnd(3);            /* 3 a 5 naves */
            if (squad_left > to_spawn)
                squad_left = to_spawn;
            squad_lane = rnd(7);
            squad_kind = rnd(3);
            squad_dir = rnd(2) ? 1 : -1;
            squad_speed = (signed char)(3 + rnd(3) + day / 2);
            if (squad_speed > 8)
                squad_speed = 8;
            squad_timer = 0;
            spawn_timer = 90 - day * 6;
            if (spawn_timer < 35)
                spawn_timer = 35;
            spawn_timer += rnd(50);
        }
    }

    ship_count = 0;
    enemy0_x = -1;
    enemy0_y = -1;
    for (i = 0; i < NSHIP; i++)
        if (ships[i].on) {
            ships[i].x += ships[i].dir * ships[i].speed;
            if (ships[i].x < -16 * 4 || ships[i].x > 144 * 4) {
                ships[i].on = 0;                /* escapou */
                continue;
            }
            ship_count++;
            if (enemy0_x < 0) {
                enemy0_x = ships[i].x / 4;
                enemy0_y = ships[i].y;
            }
        }
    ships_left = to_spawn + ship_count;

    /* raio da morte */
    if (!ray_active && to_spawn > 0) {
        if (--ray_timer <= 0) {
            start_ray();
            ray_timer = 330 - day * 25;
            if (ray_timer < 140)
                ray_timer = 140;
            ray_timer += rnd(120);
        }
    }
    if (ray_active && ++ray_t >= ray_dur) {
        ray_active = 0;
        destroy_installation(ray_target);
        if (phase == 2)
            return;
    }

    /* tiros x naves e x raio */
    for (i = 0; i < 3; i++)
        if (shots[i].on) {
            static const unsigned int pts[3] = {100, 150, 200};
            for (j = 0; j < NSHIP; j++)
                if (ships[j].on &&
                    shots[i].x > ships[j].x / 4 - 8 &&
                    shots[i].x < ships[j].x / 4 + 8 &&
                    shots[i].y < ships[j].y + 6 &&
                    shots[i].y > ships[j].y - 9) {
                    ships[j].on = 0;
                    shots[i].on = 0;
                    kills++;
                    score += pts[ships[j].kind];
                    start_explosion(ships[j].x / 4, ships[j].y);
                    sfx_start(2);
                    break;
                }
            if (shots[i].on && ray_active && shot_hits_ray(&shots[i])) {
                shots[i].on = 0;
                ray_active = 0;
                rays_destroyed++;
                score += 250U;
                start_explosion(shots[i].x, shots[i].y);
                sfx_start(2);
            }
        }
    ship_count = 0;
    for (i = 0; i < NSHIP; i++)
        if (ships[i].on)
            ship_count++;
    ships_left = to_spawn + ship_count;

    if (expl_on && ++expl_t > 14)
        expl_on = 0;
    if (to_spawn == 0 && ship_count == 0 && !ray_active && phase == 0)
        start_bonus();
}

static void draw_banner(void)
{
    if (banner_kind == 0) {
        draw_text_c(86, "DIA", COL_RED, 2);
        draw_text_c(84, "DIA", COL_YELLOW, 2);
        draw_num(60, 96, (unsigned int)day, 2, COL_GREEN);
    }
}

static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    int over_timer = 0;

    score = 0;
    day = 1;
    kills = 0;
    shots_fired = 0;
    rays_destroyed = 0;
    installations_lost = 0;
    selected_cannon = 1;
    memset(inst_alive, 1, sizeof(inst_alive));
    recount();
    rng ^= ticks | 1U;
    setup_day();

    while (1) {
        int input, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        erase_entities();
        for (step = 0; step < dt; step++)
            update_step(input);
        prev_input = input;
        (void)prev_input;
        draw_entities();
        if (banner > 0 && phase == 0) {
            if (!banner_drawn) {
                draw_banner();
                banner_drawn = 1;
            }
            banner -= dt;
            if (banner <= 0) {
                banner_drawn = 0;
                erase_entities();
                erase_box(36, 80, 56, 30);  /* so a caixa do aviso */
                draw_entities();
            }
        }
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
        if (phase == 2 && ++over_timer > 75)
            return 0;
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void shadow_text(int y, const char *txt, int scale)
{
    draw_text_c(y + 2, txt, COL_RED, scale);
    draw_text_c(y, txt, COL_YELLOW, scale);
}

static void draw_title(void)
{
    struct ship demo;
    score = 0; day = 1; ships_left = 22;
    memset(inst_alive, 1, sizeof(inst_alive));
    recount();
    draw_scene();
    draw_hud(1);
    shadow_text(20, "ATLANTIS", 2);
    memset(&demo, 0, sizeof(demo));
    demo.on = 1; demo.kind = 0; demo.dir = 1; demo.x = 34 * 4; demo.y = 44;
    draw_ship(&demo);
    demo.kind = 1; demo.dir = -1; demo.x = 92 * 4; demo.y = 56;
    draw_ship(&demo);
    demo.kind = 2; demo.dir = 1; demo.x = 62 * 4; demo.y = 96;
    draw_ship(&demo);
    rect_fast(0, 116, 128, 34, COL_BLUE);
    draw_text_c(118, "DEFENDA A CIDADE SUBMERSA", COL_YELLOW, 1);
    draw_text_c(127, "O Q P ESCOLHEM O CANHAO", COL_GREEN, 1);
    draw_text_c(136, "M ATIRA - DESTRUA O RAIO", COL_GREEN, 1);
    draw_text_c(145, "MARCELO COELHO SILVA", COL_YELLOW, 1);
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
            erase_box(8, 107, 112, 7);
            if ((frame_no >> 4) & 1)
                draw_text_c(108, "M TECLADO - FOGO JOYSTICK",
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
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    shadow_text(60, "A CIDADE CAIU", 1);
    over_row(76, "PONTOS", score, 6);
    over_row(86, "DIA", (unsigned int)day, 2);
    over_row(96, "NAVES", (unsigned int)kills, 3);
    over_row(106, "RAIOS", (unsigned int)rays_destroyed, 2);
    over_row(116, "RECORDE", hi_score, 6);
    if (score >= hi_score && score > 0)
        draw_text_c(126, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(132, "FOGO VOLTA", COL_GREEN, 1);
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
        sound_off();
        game_over_screen();
    }
    return 0;
}

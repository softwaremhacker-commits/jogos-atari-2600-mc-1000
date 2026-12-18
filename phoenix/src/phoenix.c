/*
 * PHOENIX MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do Phoenix (Atari 2600, no 18 do
 * catalogo Top 100): nave na base atirando e com escudo temporario,
 * fases em ciclo de passaros pequenos em formacao que mergulham,
 * passaros grandes que perdem as asas com tiros (e as asas
 * renascem) e a nave-mae alienigena protegida por um escudo
 * rotativo de blocos, com o alien no centro. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos e
 * sons sao originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores):
 *    nave, passaros, asas, blocos do escudo e nave-mae precisam
 *    se distinguir pela cor num relance, e 128 px de largura
 *    bastam para sprites de 12-24 px e tiros verticais. O azul
 *    e o espaco, o amarelo e a nave e os blocos, o vermelho e o
 *    verde sao os passaros e a nave-mae. O CSS=1 (buff/ciano/
 *    magenta/laranja) daria ceu magenta e tiraria o azul.
 *  - Desenho incremental: fundo (espaco, estrelas, chao) desenhado
 *    uma vez por fase; a cada quadro so as caixas das entidades
 *    sao apagadas (com as estrelas/chao redesenhados dentro da
 *    caixa) e redesenhadas - nada de apagar a tela toda.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q/baixos = escudo); M/espaco = teclado
 *    (O/P lados, M/espaco atira, A escudo). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: esquerda/direita move a nave; fogo atira; baixo
 * levanta o escudo (imune por ~2,5 s, recarga de ~5 s; com o
 * escudo levantado a nave nao atira, mas pode se mover).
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
#define SHIP_Y      168
#define SHIP_W      12
#define GROUND_Y    182
#define NSMALL      8
#define NBIG        4
#define NSHOT       3
#define NBOMB       6
#define SHIELD_TIME 75          /* ~2,5 s a 30 fps */
#define SHIELD_COOL 150         /* ~5 s de recarga */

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
    {'P', {6,5,6,4,4}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}}, {':', {0,2,0,2,0}},
    {'J', {7,1,1,5,2}}, {'K', {5,5,6,5,5}},
    {'X', {5,5,2,5,5}}, {0, {0,0,0,0,0}}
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

static const unsigned char spr_hero_run1[] = { 0x0F,0x05,0xFF,0x55,0x00,0x00,0x3F,0x15,0xFF,0x55,0xC0,0x40,0x03,0x01,0xFC,0x54,0x00,0x00,0x03,0x01,0xFC,0xF4,0x00,0x00,0x00,0x00,0xF0,0x50,0x00,0x00,0x0F,0x00,0xFF,0x00,0x00,0x00,0x3F,0x00,0xFF,0x00,0xC0,0x00,0x3F,0x10,0xFF,0x00,0xC0,0x40,0x0F,0x00,0xFF,0x00,0x00,0x00,0x03,0x03,0xFC,0xFC,0x00,0x00,0x0F,0x0F,0x0F,0x0F,0x00,0x00,0x3C,0x3C,0x03,0x03,0xC0,0xC0,0x3C,0x3C,0x00,0x00,0xF0,0xF0,0xF0,0xF0,0x00,0x00,0x30,0x30,0xF0,0x50,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 12x16 wb=3 */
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

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: explosoes.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 tiro 2 passaro 3 asa 4 explosao 5 escudo
                        6 morte 7 fase 8 bloco 9 alien*/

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

static const unsigned char sfx_dur[10] = {
    0, 7, 14, 16, 30, 22, 44, 54, 9, 18
};
static const int sfx_base[10] = {
    0, 90, 124, 210, 130, 150, 110, 255, 520, 170
};
static const signed char sfx_slope[10] = {
    0, 42, 14, 26, 9, 6, 11, -3, 0, 18
};

static void sfx_start(int kind)
{
    if (sfx_frames > 12 && kind == 1)
        return;                     /* tiro nao corta explosao */
    sfx_kind = kind;
    sfx_frames = sfx_dur[kind];
}

static void sfx_tick(int dt)
{
    int elapsed;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    elapsed = sfx_dur[sfx_kind] - sfx_frames;
    ay_tone(0, sfx_base[sfx_kind] + elapsed * sfx_slope[sfx_kind],
            sfx_kind == 1 ? 9 : 11);
    if (sfx_kind == 4 || sfx_kind == 6)
        ay_noise(sfx_kind == 4 ? 10 : 14, 13);  /* explosoes */
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int ship_x;
unsigned int score;
int lives;
int stage;                      /* 1 pequenos 2 grandes 3 nave-mae */
int cycle_no;                   /* 1, 2, 3... dificuldade crescente */
int shield_timer;               /* >0: escudo levantado (imune) */
int shield_cooldown;            /* >0: recarregando */
int shots_fired;
int small_killed;
int big_killed;
int wings_lost;
int alien_hp;
unsigned int shield_mask;       /* 16 blocos do escudo rotativo */
int mother_x;
int deaths;
int birds_alive;
unsigned char bird_x[NSMALL], bird_y[NSMALL], bird_on[NSMALL];
unsigned char big_x[NBIG], big_y[NBIG], big_on[NBIG];
unsigned char big_wing_l[NBIG], big_wing_r[NBIG];
unsigned char bomb_x[NBOMB], bomb_y[NBOMB], bomb_on[NBOMB];

static unsigned int hi_score;
static unsigned char frame_no;
static int drawn_stage;
static unsigned char banner_timer;
static unsigned char invuln;
static unsigned char dying_timer;
static unsigned char fire_cool;
static int next_extra;
static unsigned int rng_state;
static signed char form_off, form_dir;          /* balanco da formacao */
static unsigned char bird_state[NSMALL];          /* 0 formacao 1 mergulho 2 volta */
static signed char bird_vx[NSMALL];
static unsigned char dive_timer;
static unsigned char big_phase[NBIG];
static unsigned char big_wing_tl[NBIG], big_wing_tr[NBIG];
static unsigned char big_falling[NBIG];
static unsigned char big_respawn[NBIG];
static unsigned char big_quota;
static signed char mother_dir;
static unsigned char mother_rot, mother_rot_t;
static unsigned char shot_x[NSHOT], shot_y[NSHOT], shot_on[NSHOT];
static unsigned char bomb_timer;

static int rnd(int n)
{
    rng_state = rng_state * 25173U + 13849U;
    return (int)((rng_state >> 8) % (unsigned int)n);
}

static int boxes_overlap(unsigned char x1, unsigned char y1,
                         unsigned char w1, unsigned char h1,
                         unsigned char x2, unsigned char y2,
                         unsigned char w2, unsigned char h2)
{
    return x1 < x2 + w2 && x2 < x1 + w1 &&
           y1 < y2 + h2 && y2 < y1 + h1;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 10 > 255 ? 255 : score / 10);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 10 > 255 ? 255 : hi_score / 10);
}

static void add_score(int points)
{
    score = (unsigned int)((int)score + points);
    if (score > 60000U)
        score = 60000U;
    if ((int)score >= next_extra) {     /* vida extra a cada 5000 */
        next_extra += 5000;
        if (lives < 6)
            lives++;
        sfx_start(7);
    }
    mirror_score();
}

/* ---------------- fundo: espaco, estrelas e chao ---------------- */
#define NSTARS 36
static const unsigned char star_xs[NSTARS] = {11,48,85,122,31,68,105,14,51,88,125,34,71,108,17,54,91,0,37,74,111,20,57,94,3,40,77,114,23,60,97,6,43,80,117,26};
static const unsigned char star_ys[NSTARS] = {16,69,122,175,66,119,172,63,116,169,60,113,166,57,110,163,54,107,160,51,104,157,48,101,154,45,98,151,42,95,148,39,92,145,36,89};

static void draw_ground_seg(int x, int w)
{
    rect_fast(x, GROUND_Y, w, 192 - GROUND_Y, COL_GREEN);
    rect_fast(x, GROUND_Y + 3, w, 2, COL_RED);
}

/* apaga uma caixa repintando o fundo (azul + estrelas + chao) */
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
    for (i = 0; i < NSTARS; i++) {
        int sx = star_xs[i], sy = star_ys[i];
        if (sx >= x && sx < x + w && sy >= y && sy < y + h)
            plot(sx, sy, (i & 1) ? COL_YELLOW : COL_GREEN);
    }
    if (y + h > GROUND_Y)
        draw_ground_seg(x, w);
}

/* apaga caixa pequena sem redesenhar estrelas (rapido; as
 * estrelas voltam no redesenho periodico do fundo) */
static void erase_fast(int x, int y, int w, int h)
{
    if (x < 0) { w += x; x = 0; }
    if (x + w > 128) w = 128 - x;
    if (w > 0 && h > 0)
        rect_fast(x, y, w, h, COL_BLUE);
}

static void draw_bg(void)
{
    int i;
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    for (i = 0; i < NSTARS; i++)
        plot(star_xs[i], star_ys[i], (i & 1) ? COL_YELLOW : COL_GREEN);
    draw_ground_seg(0, 128);
}

/* ---------------- HUD ---------------- */
static int hud_score, hud_lives, hud_stage, hud_shield;

static void draw_hud(int force)
{
    int i, bar;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 1, "PONTOS", COL_GREEN, 1);
        draw_text(66, 1, "VIDAS", COL_GREEN, 1);
        draw_text(2, 8, "FASE", COL_GREEN, 1);
        draw_text(46, 8, "ESCUDO", COL_GREEN, 1);
        hud_score = hud_lives = hud_stage = -1;
        hud_shield = -99;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 1, 22, 5, COL_BLUE);
        draw_num(28, 1, score, 5, COL_YELLOW);
        mirror_score();
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(90, 1, 36, 6, COL_BLUE);
        for (i = 0; i < lives && i < 6; i++) {
            rect_fast(90 + i * 6, 2, 4, 2, COL_YELLOW);
            rect_fast(90 + i * 6, 4, 4, 2, COL_RED);
        }
    }
    if (stage + cycle_no * 4 != hud_stage) {
        hud_stage = stage + cycle_no * 4;
        rect_fast(20, 8, 22, 5, COL_BLUE);
        draw_num(20, 8, (unsigned int)cycle_no, 1, COL_YELLOW);
        draw_text(24, 8, "-", COL_YELLOW, 1);
        draw_num(28, 8, (unsigned int)stage, 1, COL_YELLOW);
    }
    /* barra do escudo: cheia = pronto, verde = ativo, vermelha =
     * recarregando (quantizada p/ nao redesenhar todo quadro) */
    if (shield_timer > 0)
        bar = 20 + shield_timer * 20 / SHIELD_TIME;
    else if (shield_cooldown > 0)
        bar = -(20 - shield_cooldown * 20 / SHIELD_COOL);
    else
        bar = 99;
    if (bar != hud_shield) {
        hud_shield = bar;
        rect_fast(72, 8, 22, 5, COL_BLUE);
        rect_fast(72, 9, 22, 3, COL_RED);
        if (bar == 99)
            rect_fast(72, 9, 22, 3, COL_YELLOW);
        else if (bar > 0)
            rect_fast(72, 9, bar, 3, COL_GREEN);
        else if (bar < 0)
            rect_fast(72, 9, -bar, 3, COL_YELLOW);
    }
}

/* ---------------- desenho das entidades (original) ------------- */
static void draw_ship_at(int x, int y)
{
    rect_fast(x + 5, y, 2, 4, COL_YELLOW);          /* nariz */
    rect_fast(x + 3, y + 3, 6, 4, COL_YELLOW);      /* fuselagem */
    rect_fast(x + 5, y + 4, 2, 1, COL_BLUE);        /* cabine */
    rect_fast(x, y + 6, 12, 3, COL_RED);            /* asas */
    rect_fast(x + 1, y + 9, 10, 2, COL_GREEN);      /* base */
    if ((frame_no & 2) == 0)
        rect_fast(x + 5, y + 11, 2, 2, COL_YELLOW); /* chama */
}

static void draw_small_at(int x, int y, int flap)
{
    rect_fast(x, y + (flap ? 0 : 5), 12, 2, COL_GREEN); /* asas */
    rect_fast(x + 3, y + 2, 6, 4, COL_RED);             /* corpo */
    rect_fast(x + 5, y, 2, 2, COL_YELLOW);              /* cabeca */
}

static void draw_big_at(int x, int y, int wing_l, int wing_r, int flap)
{
    int wy = y + (flap ? 1 : 4);
    if (wing_l && wing_r)
        rect_fast(x, wy, 24, 3, COL_GREEN);         /* asas */
    else if (wing_l)
        rect_fast(x, wy, 12, 3, COL_GREEN);
    else if (wing_r)
        rect_fast(x + 12, wy, 12, 3, COL_GREEN);
    if (!wing_l)
        rect_fast(x + 6, y + 4, 2, 2, COL_RED);     /* cotoco */
    if (!wing_r)
        rect_fast(x + 16, y + 4, 2, 2, COL_RED);
    rect_fast(x + 8, y + 3, 8, 7, COL_RED);         /* corpo */
    rect_fast(x + 10, y, 4, 3, COL_YELLOW);         /* cabeca */
}

/* deslocamentos dos 16 blocos do escudo rotativo (elipse) */
static const signed char ring_dx[16] = {
    26, 24, 18, 10, 0, -10, -18, -24,
    -26, -24, -18, -10, 0, 10, 18, 24
};
static const signed char ring_dy[16] = {
    0, 7, 12, 16, 17, 16, 12, 7,
    0, -7, -12, -16, -17, -16, -12, -7
};

static void block_pos(int i, int *bx, int *by)
{
    int a = (i + mother_rot) & 15;
    *bx = mother_x + 32 + ring_dx[a] - 3;
    *by = 56 + ring_dy[a] - 2;
}

static void draw_mother(void)
{
    int i, cx = mother_x + 32;
    rect_fast(mother_x + 22, 22, 20, 7, COL_YELLOW);    /* cupula */
    rect_fast(mother_x + 4, 29, 56, 8, COL_GREEN);      /* casco */
    rect_fast(mother_x, 33, 64, 4, COL_GREEN);
    rect_fast(mother_x + 10, 37, 44, 3, COL_RED);       /* base */
    for (i = 0; i < 6; i++)
        rect_fast(mother_x + 8 + i * 9, 31, 3, 2, COL_BLUE);
    rect_fast(cx - 1, 40, 2, 10, COL_YELLOW);           /* haste */
    /* alien no centro do anel */
    rect_fast(cx - 5, 50, 10, 7, COL_GREEN);            /* cabeca */
    rect_fast(cx - 3, 57, 6, 5, COL_YELLOW);            /* corpo */
    plot(cx - 3, 52, COL_RED);
    plot(cx + 2, 52, COL_RED);                          /* olhos */
    plot(cx - 1, 55, COL_BLUE);
    plot(cx, 55, COL_BLUE);
    /* blocos do escudo rotativo */
    for (i = 0; i < 16; i++)
        if (shield_mask & (1U << i)) {
            int bx, by;
            block_pos(i, &bx, &by);
            rect_fast(bx, by, 6, 4, (i & 1) ? COL_RED : COL_YELLOW);
        }
}

static int drawn_mx, drawn_rot;
static unsigned int drawn_mask;
static int mother_dirty;

static void erase_entities(void)
{
    int i;
    for (i = 0; i < NSHOT; i++)
        if (shot_on[i])
            erase_fast(shot_x[i] - 1, shot_y[i] - 1, 4, 8);
    for (i = 0; i < NBOMB; i++)
        if (bomb_on[i])
            erase_fast(bomb_x[i] - 1, bomb_y[i] - 1, 5, 7);
    if (stage == 1) {
        for (i = 0; i < NSMALL; i++)
            if (bird_on[i])
                erase_fast(bird_x[i], bird_y[i], 12, 8);
    } else if (stage == 2) {
        for (i = 0; i < NBIG; i++)
            if (big_on[i])
                erase_fast(big_x[i], big_y[i], 24, 12);
    } else if (mother_x != drawn_mx || mother_rot != drawn_rot ||
               shield_mask != drawn_mask) {
        erase_box(drawn_mx - 4, 20, 72, 58);
        mother_dirty = 1;
    }
    erase_fast(ship_x - 3, SHIP_Y - 5, 18, 19);
}

static void draw_entities(void)
{
    int i, flap = (frame_no >> 2) & 1;
    for (i = 0; i < NBOMB; i++)
        if (bomb_on[i]) {                           /* ovo/bomba */
            rect_fast(bomb_x[i], bomb_y[i], 3, 4, COL_YELLOW);
            plot(bomb_x[i] + 1, bomb_y[i] + 1, COL_RED);
        }
    for (i = 0; i < NSHOT; i++)
        if (shot_on[i])
            rect_fast(shot_x[i], shot_y[i], 2, 5, COL_YELLOW);
    if (stage == 1) {
        for (i = 0; i < NSMALL; i++)
            if (bird_on[i])
                draw_small_at(bird_x[i], bird_y[i], flap ^ (i & 1));
    } else if (stage == 2) {
        for (i = 0; i < NBIG; i++)
            if (big_on[i])
                draw_big_at(big_x[i], big_y[i], big_wing_l[i],
                            big_wing_r[i], flap ^ (i & 1));
    } else if (mother_dirty) {
        draw_mother();
        drawn_mx = mother_x;
        drawn_rot = mother_rot;
        drawn_mask = shield_mask;
        mother_dirty = 0;
    }
    if (dying_timer > 0) {                          /* explosao */
        int r = (30 - dying_timer) / 3;
        rect_fast(ship_x + 4 - r, SHIP_Y + 4 - r, 4 + r * 2, 3,
                  COL_RED);
        rect_fast(ship_x + 5, SHIP_Y + 2 - r, 2, 6 + r * 2,
                  COL_YELLOW);
        return;
    }
    if (invuln > 0 && ((frame_no >> 2) & 1))
        return;                                     /* piscada */
    draw_ship_at(ship_x, SHIP_Y);
    if (shield_timer > 0) {                         /* escudo */
        unsigned char c = (frame_no & 2) ? COL_YELLOW : COL_GREEN;
        rect_fast(ship_x - 3, SHIP_Y - 4, 18, 2, c);
        rect_fast(ship_x - 3, SHIP_Y + 12, 18, 2, c);
        rect_fast(ship_x - 3, SHIP_Y - 4, 2, 18, c);
        rect_fast(ship_x + 13, SHIP_Y - 4, 2, 18, c);
    }
}

/* ---------------- fases ---------------- */
static void init_big(int i, int x, int y)
{
    big_on[i] = 1;
    big_wing_l[i] = big_wing_r[i] = 1;
    big_wing_tl[i] = big_wing_tr[i] = 0;
    big_falling[i] = 0;
    big_respawn[i] = 0;
    big_x[i] = x;
    big_y[i] = y;
}

static void setup_stage(void)
{
    int i;
    for (i = 0; i < NSHOT; i++) shot_on[i] = 0;
    for (i = 0; i < NBOMB; i++) bomb_on[i] = 0;
    bomb_timer = 50;
    ship_x = 58;
    fire_cool = 0;
    if (stage == 1) {
        form_off = 0;
        form_dir = 1;
        dive_timer = 110;
        birds_alive = NSMALL;
        for (i = 0; i < NSMALL; i++) {
            bird_on[i] = 1;
            bird_state[i] = 0;
            bird_x[i] = 10 + (i & 3) * 30;
            bird_y[i] = 30 + (i >> 2) * 22;
        }
    } else if (stage == 2) {
        big_quota = 6;
        big_killed = 0;
        birds_alive = NBIG;
        for (i = 0; i < NBIG; i++) {
            init_big(i, 6 + (i & 1) * 62, 28 + (i >> 1) * 34);
            big_phase[i] = i * 16;
        }
    } else {
        mother_x = 32;
        mother_dir = 1;
        mother_rot = 0;
        mother_rot_t = 0;
        alien_hp = 3 + cycle_no;
        shield_mask = 0xFFFFU;
        birds_alive = 1;
    }
    drawn_stage = stage;
    drawn_mx = -100;
    mother_dirty = 1;
    draw_bg();
    draw_hud(1);
    draw_entities();
    /* faixa da fase (some sozinha; o jogo espera ela sair) */
    rect_fast(14, 92, 100, 26, COL_GREEN);
    rect_fast(16, 94, 96, 22, COL_BLUE);
    draw_text(38, 97, "FASE", COL_GREEN, 2);
    draw_num(74, 97, (unsigned int)cycle_no, 1, COL_YELLOW);
    draw_text(82, 97, "-", COL_YELLOW, 2);
    draw_num(90, 97, (unsigned int)stage, 1, COL_YELLOW);
    draw_text_c(108, stage == 1 ? "PASSAROS PEQUENOS" :
                stage == 2 ? "PASSAROS GRANDES" : "NAVE MAE",
                COL_YELLOW, 1);
    banner_timer = 36;
}

static void advance_stage(void)
{
    sfx_start(7);
    stage++;
    if (stage > 3) {
        stage = 1;
        cycle_no++;                 /* ciclo novo, mais dificil */
    }
    setup_stage();
}

static void spawn_bomb(unsigned char x, unsigned char y)
{
    int i;
    for (i = 0; i < NBOMB; i++)
        if (!bomb_on[i]) {
            bomb_on[i] = 1;
            bomb_x[i] = x;
            bomb_y[i] = y;
            return;
        }
}

static void kill_ship(void)
{
    if (shield_timer > 0 || invuln > 0 || dying_timer > 0)
        return;                     /* escudo/invulneravel: imune */
    lives--;
    deaths++;
    dying_timer = 30;
    shield_timer = 0;
    sfx_start(6);
}

/* tiro do jogador contra a fase atual; consome o tiro se acertar */
static void shot_hits(int s)
{
    unsigned char i, x = shot_x[s], y = shot_y[s];
    if (stage == 1) {
        for (i = 0; i < NSMALL; i++)
            if (bird_on[i] &&
                boxes_overlap(x, y, 2, 5, bird_x[i] + 1,
                              bird_y[i], 10, 8)) {
                int diving = bird_state[i] == 1;
                bird_on[i] = 0;
                birds_alive--;
                small_killed++;
                shot_on[s] = 0;
                add_score(diving ? 40 : 20);
                sfx_start(2);
                return;
            }
    } else if (stage == 2) {
        for (i = 0; i < NBIG; i++) {
            if (!big_on[i] || big_falling[i])
                continue;
            if (boxes_overlap(x, y, 2, 5, big_x[i] + 8,
                              big_y[i], 8, 11)) {   /* corpo */
                big_on[i] = 0;
                big_killed++;
                birds_alive--;
                big_respawn[i] = 70;
                shot_on[s] = 0;
                add_score(100);
                sfx_start(4);
                return;
            }
            if (big_wing_l[i] &&
                boxes_overlap(x, y, 2, 5, big_x[i], big_y[i],
                              8, 10)) {             /* asa esquerda */
                big_wing_l[i] = 0;
                big_wing_tl[i] = 150;       /* renasce em ~5 s */
                wings_lost++;
                shot_on[s] = 0;
                add_score(50);
                sfx_start(3);
                if (!big_wing_r[i])
                    big_falling[i] = 1;     /* sem asas: cai */
                return;
            }
            if (big_wing_r[i] &&
                boxes_overlap(x, y, 2, 5, big_x[i] + 16,
                              big_y[i], 8, 10)) {   /* asa direita */
                big_wing_r[i] = 0;
                big_wing_tr[i] = 150;
                wings_lost++;
                shot_on[s] = 0;
                add_score(50);
                sfx_start(3);
                if (!big_wing_l[i])
                    big_falling[i] = 1;
                return;
            }
        }
    } else {
        int cx = mother_x + 32;
        for (i = 0; i < 16; i++)            /* blocos do escudo */
            if (shield_mask & (1U << i)) {
                int bx, by;
                block_pos(i, &bx, &by);
                if (boxes_overlap(x, y, 2, 6, bx, by, 6, 4)) {
                    shield_mask &= ~(1U << i);
                    shot_on[s] = 0;
                    add_score(10);
                    sfx_start(8);
                    return;
                }
            }
        if (boxes_overlap(x, y, 2, 5, cx - 5, 50, 10, 12)) {
            alien_hp--;                     /* alien no centro */
            shot_on[s] = 0;
            add_score(100);
            sfx_start(9);
            return;
        }
        if (boxes_overlap(x, y, 2, 5, mother_x, 22, 64, 18))
            shot_on[s] = 0;                 /* casco: so bloqueia */
    }
}

/* um passo de jogo (1/30 s); dt compensa quadros lentos */
static void update_step(int input, int shield_edge)
{
    int i;
    if (banner_timer > 0) {
        banner_timer--;
        if (banner_timer == 0)
            erase_box(14, 92, 100, 26);
        return;
    }
    if (dying_timer > 0) {
        dying_timer--;
        if (dying_timer == 0 && lives > 0) {
            ship_x = 58;
            invuln = 90;
            shield_timer = 0;
            shield_cooldown = 0;
            for (i = 0; i < NBOMB; i++) bomb_on[i] = 0;
            for (i = 0; i < NSHOT; i++) shot_on[i] = 0;
        }
        return;
    }
    if (invuln > 0)
        invuln--;
    if (shield_timer > 0) {
        shield_timer--;
        if (shield_timer == 0)
            shield_cooldown = SHIELD_COOL;
    } else if (shield_cooldown > 0) {
        shield_cooldown--;
    }
    if (fire_cool > 0)
        fire_cool--;

    /* nave */
    if (input & MOVE_LEFT)
        ship_x -= 2;
    if (input & MOVE_RIGHT)
        ship_x += 2;
    if (ship_x < 0) ship_x = 0;
    if (ship_x > 128 - SHIP_W) ship_x = 128 - SHIP_W;

    if (shield_edge && shield_timer == 0 && shield_cooldown == 0) {
        shield_timer = SHIELD_TIME;
        sfx_start(5);
    }
    if ((input & MOVE_FIRE) && shield_timer == 0 && fire_cool == 0) {
        for (i = 0; i < NSHOT; i++)
            if (!shot_on[i]) {
                shot_on[i] = 1;
                shot_x[i] = ship_x + 5;
                shot_y[i] = SHIP_Y - 6;
                shots_fired++;
                fire_cool = 9;
                sfx_start(1);
                break;
            }
    }

    /* tiros do jogador */
    for (i = 0; i < NSHOT; i++)
        if (shot_on[i]) {
            shot_y[i] -= 5;
            if (shot_y[i] < HUD_H)
                shot_on[i] = 0;
            else
                shot_hits(i);
        }

    /* bombas/ovos inimigos */
    for (i = 0; i < NBOMB; i++)
        if (bomb_on[i]) {
            bomb_y[i] += 2 + (cycle_no > 2 ? 1 : 0);
            if (bomb_y[i] > GROUND_Y - 4)
                bomb_on[i] = 0;
            else if (boxes_overlap(bomb_x[i], bomb_y[i], 3, 4,
                                   ship_x + 1, SHIP_Y + 2, 10, 9)) {
                bomb_on[i] = 0;
                kill_ship();
            }
        }

    /* bombas periodicas, mais frequentes a cada ciclo */
    if (--bomb_timer <= 0) {
        int interval = 64 - cycle_no * 8;
        bomb_timer = (interval < 22 ? 22 : interval) + rnd(24);
        if (stage == 1) {
            for (i = 0; i < 8; i++) {
                int b = rnd(NSMALL);
                if (bird_on[b]) {
                    spawn_bomb(bird_x[b] + 4, bird_y[b] + 8);
                    break;
                }
            }
        } else if (stage == 2) {
            for (i = 0; i < 8; i++) {
                int b = rnd(NBIG);
                if (big_on[b] && !big_falling[b]) {
                    spawn_bomb(big_x[b] + 11, big_y[b] + 12);
                    break;
                }
            }
        } else {
            spawn_bomb(mother_x + 30 + rnd(5), 64);
        }
    }

    if (stage == 1) {
        /* formacao balanca; de tempos em tempos um mergulha */
        if ((frame_no & 1) == 0) {
            form_off += form_dir;
            if (form_off > 6 || form_off < -6)
                form_dir = -form_dir;
        }
        if (--dive_timer <= 0) {
            int interval = 120 - cycle_no * 16;
            dive_timer = (interval < 44 ? 44 : interval) + rnd(50);
            for (i = 0; i < 8; i++) {
                int b = rnd(NSMALL);
                if (bird_on[b] && bird_state[b] == 0) {
                    bird_state[b] = 1;
                    bird_vx[b] = ship_x > bird_x[b] ? 1 : -1;
                    break;
                }
            }
        }
        for (i = 0; i < NSMALL; i++) {
            int hx, hy;
            if (!bird_on[i])
                continue;
            hx = 10 + (i & 3) * 30 + form_off;
            hy = 30 + (i >> 2) * 22;
            if (bird_state[i] == 0) {
                bird_x[i] = hx;
                bird_y[i] = hy + ((frame_no >> 3) + i) % 3 - 1;
            } else if (bird_state[i] == 1) {        /* mergulho */
                bird_y[i] += 2 + (cycle_no > 3 ? 1 : 0);
                if (bird_vx[i] > 0 && bird_x[i] < 116)
                    bird_x[i]++;
                if (bird_vx[i] < 0 && bird_x[i] > 0)
                    bird_x[i]--;
                if ((frame_no & 7) == 0)
                    bird_vx[i] = ship_x + 6 > bird_x[i] + 6 ? 1 : -1;
                if (bird_y[i] > 152)
                    bird_state[i] = 2;
                if (boxes_overlap(bird_x[i] + 1, bird_y[i], 10, 8,
                                  ship_x + 1, SHIP_Y + 2, 10, 9)) {
                    bird_on[i] = 0;
                    birds_alive--;
                    kill_ship();
                }
            } else {                                /* volta */
                if (bird_x[i] < hx) bird_x[i] += 2;
                if (bird_x[i] > hx) bird_x[i] -= 2;
                if (bird_y[i] > hy) bird_y[i] -= 3;
                if (bird_y[i] <= hy + 2 &&
                    bird_x[i] >= hx - 2 && bird_x[i] <= hx + 2)
                    bird_state[i] = 0;
            }
        }
        if (birds_alive <= 0)
            advance_stage();
    } else if (stage == 2) {
        for (i = 0; i < NBIG; i++) {
            if (!big_on[i]) {
                /* reposicao ate cumprir a cota da fase */
                if (big_respawn[i] > 0)
                    big_respawn[i]--;
                if (big_respawn[i] == 0 &&
                    big_killed + birds_alive < big_quota) {
                    birds_alive++;
                    init_big(i, 6 + rnd(92), 24);
                }
                continue;
            }
            if (big_falling[i]) {           /* sem asas: cai */
                big_y[i] += 3;
                if (big_y[i] > GROUND_Y - 14) {
                    big_on[i] = 0;
                    big_killed++;
                    birds_alive--;
                    big_respawn[i] = 70;
                    add_score(100);
                    sfx_start(4);
                }
                continue;
            }
            /* asas renascem */
            if (!big_wing_l[i] && --big_wing_tl[i] <= 0)
                big_wing_l[i] = 1;
            if (!big_wing_r[i] && --big_wing_tr[i] <= 0)
                big_wing_r[i] = 1;
            /* voo: balanco lateral e sobe/desce lento */
            big_phase[i] = (big_phase[i] + 1) & 63;
            if ((frame_no & 1) == 0) {
                if ((big_phase[i] >> 4) & 1) {
                    if (big_x[i] < 104) big_x[i]++;
                } else if (big_x[i] > 0)
                    big_x[i]--;
            }
            if ((frame_no & 3) == 0)
                big_y[i] += ((big_phase[i] >> 5) & 1) ? 1 : -1;
            if (big_y[i] < 22) big_y[i] = 22;
            if (big_y[i] > 84) big_y[i] = 84;
        }
        if (big_killed >= big_quota)
            advance_stage();
    } else {
        /* nave-mae desliza; o anel de blocos gira */
        if ((frame_no & 1) == 0 ||
            (cycle_no > 2 && (frame_no & 3) == 0)) {
            mother_x += mother_dir;
            if (mother_x < 2 || mother_x > 62)
                mother_dir = -mother_dir;
        }
        if (++mother_rot_t >= (cycle_no > 2 ? 4 : 6)) {
            mother_rot_t = 0;
            mother_rot = (mother_rot + 1) & 15;
        }
        if (alien_hp <= 0) {
            add_score(500);
            advance_stage();
        }
    }
}

static void play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;

    score = 0;
    lives = 3;
    stage = 1;
    cycle_no = 1;
    small_killed = 0;
    big_killed = 0;
    wings_lost = 0;
    shots_fired = 0;
    deaths = 0;
    shield_timer = 0;
    shield_cooldown = 0;
    invuln = 0;
    dying_timer = 0;
    next_extra = 5000;
    rng_state = (unsigned int)(ticks * 2654435761U >> 8) | 1U;
    setup_stage();

    while (lives > 0 || dying_timer > 0) {
        int input, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 5) dt = 5;
        frame_no++;

        if (stage != drawn_stage)   /* transicao externa (poke) */
            setup_stage();
        input = read_input();
        erase_entities();
        for (step = 0; step < dt; step++) {
            int shield_edge = step == 0 &&
                (input & MOVE_DOWN) && !(prev_input & MOVE_DOWN);
            update_step(input, shield_edge);
            if (stage != drawn_stage)
                break;
        }
        prev_input = input;
        draw_entities();
        if (frame_no == 0) {
            int i;
            for (i = 0; i < NSTARS; i++)
                plot(star_xs[i], star_ys[i],
                     (i & 1) ? COL_YELLOW : COL_GREEN);
        }
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    sound_off();
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    int i;
    stage = 1;
    cycle_no = 1;
    score = 0;
    lives = 3;
    shield_timer = 0;
    shield_cooldown = 0;
    dying_timer = 0;
    invuln = 0;
    draw_bg();
    draw_hud(1);
    mother_x = 32;
    mother_rot = 0;
    shield_mask = 0xFFFFU;
    draw_mother();
    draw_text_c(86, "PHOENIX", COL_RED, 3);
    draw_text_c(84, "PHOENIX", COL_YELLOW, 3);
    draw_text_c(104, "MC-1000", COL_YELLOW, 2);
    for (i = 0; i < 4; i++)
        draw_small_at(14 + i * 28, 122, i & 1);
    draw_big_at(20, 140, 1, 1, 0);
    draw_big_at(84, 140, 1, 0, 1);
    ship_x = 58;
    draw_ship_at(ship_x, SHIP_Y);
    draw_text_c(158, "O P MOVE  M ATIRA  A ESCUDO", COL_GREEN, 1);
    if (hi_score > 0) {
        draw_text(30, 170, "RECORDE", COL_GREEN, 1);
        draw_num(62, 170, hi_score, 5, COL_YELLOW);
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
        if ((frame_no & 7) == 0) {  /* anel gira e passaros batem */
            erase_box(28, 20, 72, 58);
            mother_rot = (mother_rot + 1) & 15;
            draw_mother();
            erase_box(10, 120, 108, 12);
            {
                int i;
                for (i = 0; i < 4; i++)
                    draw_small_at(14 + i * 28, 122,
                                  ((frame_no >> 3) + i) & 1);
            }
        }
        if ((frame_no & 15) == 0) {
            erase_box(4, 184, 120, 7);
            rect_fast(0, GROUND_Y, 128, 10, COL_GREEN);
            if ((frame_no >> 4) & 1)
                draw_text_c(185, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
            else
                draw_text_c(185, "MARCELO COELHO SILVA",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 62, 100, 72, COL_GREEN);
    rect_fast(16, 64, 96, 68, COL_BLUE);
    draw_text_c(74, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(72, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 94, "PONTOS", COL_GREEN, 1);
    draw_num(58, 94, score, 5, COL_YELLOW);
    draw_text(30, 104, "RECORDE", COL_GREEN, 1);
    draw_num(62, 104, hi_score, 5, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(114, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(124, "FOGO VOLTA", COL_GREEN, 1);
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
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, 0x98);           /* MC6847 CG6, CSS=0 */
    ay_init();
    *(unsigned char *)0x0038 = 0xC3;
    *(unsigned int *)0x0039 = (unsigned int)tick_isr;
    ticks = 0;
    next_frame = 0;
    frame_no = 0;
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

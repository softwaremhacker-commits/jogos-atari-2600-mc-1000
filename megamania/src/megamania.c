/*
 * MEGAMANIA MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do Megamania (Atari 2600, no 23
 * do catalogo Top 100): nave na base com um missil guiavel por
 * vez, ondas de objetos absurdos em formacao descendo com padrao
 * de movimento proprio (hamburgueres em zigue-zague, biscoitos em
 * onda senoidal, insetos em espiral, dados em cascata, ferros de
 * passar varrendo e balancando, diamantes expandindo, pneus em
 * orbita e gravatas-borboleta em oito), barra de energia caindo -
 * destruir a onda inteira antes de a energia acabar rende bonus
 * pela energia restante - e colisao com objeto mata. Nenhum
 * codigo, grafico ou som do cartucho original foi copiado;
 * desenhos e sons sao originais, feitos para o MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall/Phoenix MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores):
 *    o graca do jogo e reconhecer o objeto absurdo num relance -
 *    hamburguer, biscoito, ferro, diamante - e isso pede cor,
 *    nao resolucao; 128 px bastam para 5 colunas de objetos de
 *    14 px, a nave e o missil guiavel. Azul e o espaco, amarelo
 *    a nave/missil, verde e vermelho os objetos e a energia.
 *  - Desenho incremental: fundo desenhado uma vez por onda; a
 *    cada quadro so entidades que mudaram de posicao (ou ligaram/
 *    desligaram) sao apagadas e redesenhadas - nada de apagar a
 *    tela toda. Movimento compensado por dt (passos por quadro).
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (O/P lados, M/espaco
 *    atira). Sem isso Q geraria sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks.
 *
 * Controles: esquerda/direita move a nave; fogo lanca o missil
 * (um por vez); com o missil no ar, esquerda/direita GUIA o
 * missil (ele desvia mais que a nave, que anda devagar).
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
#define SHIP_Y      164
#define SHIP_W      14
#define GROUND_Y    182
#define NOBJ        15          /* formacao 3 fileiras x 5 colunas */
#define OBJ_W       14
#define OBJ_H       10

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
    {'X', {5,5,2,5,5}}, {'B', {6,5,6,5,6}}, {'Q', {2,5,5,6,3}},
    {'W', {5,5,7,7,5}}, {'Z', {7,1,2,4,7}}, {0, {0,0,0,0,0}}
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

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: explosoes.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 tiro 2 objeto 4 explosao 6 morte
                        7 bonus/onda 8 alerta energia 9 vida extra*/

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
    0, 10, 14, 10, 30, 10, 44, 54, 8, 30
};
static const int sfx_base[10] = {
    0, 220, 150, 300, 130, 300, 110, 320, 640, 180
};
static const signed char sfx_slope[10] = {
    0, -16, 22, 0, 9, 0, 11, -5, 0, -4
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
int wave;                       /* 1, 2, 3... sem fim */
int wave_type;                  /* 0..7: objeto da onda atual */
int energy;                     /* 100..0; zero = perde a nave */
int obj_alive;
int killed;                     /* objetos destruidos na partida */
int shots_fired;
int missile_on;
int missile_x;
int missile_y;
int missile_vx;                 /* desvio lateral do tiro guiavel */
int deaths;
int bonus_last;                 /* bonus da ultima onda fechada */
int obj_descend;                /* quanto a formacao ja desceu (px) */
unsigned char obj_x[NOBJ], obj_y[NOBJ], obj_on[NOBJ];

static unsigned int hi_score;
static unsigned char frame_no;
static int drawn_wave;
static unsigned char banner_timer;
static unsigned char invuln;
static unsigned char dying_timer;
static unsigned char fire_cool;
static int next_extra;
static unsigned int rng_state;
static int form_t;              /* fase do padrao de movimento */
static int descend_acc;
static int energy_acc;
static int steer_acc;
static unsigned char drawn_x[NOBJ], drawn_y[NOBJ], drawn_on[NOBJ];
static unsigned char boom_x[4], boom_y[4], boom_t[4];

static const char *wave_names[8] = {
    "HAMBURGUERES", "BISCOITOS", "INSETOS", "DADOS",
    "FERROS", "DIAMANTES", "PNEUS", "GRAVATAS"
};
/* seno de 16 fases, amplitude 8 (padroes de movimento) */
static const signed char sin16[16] = {
    0, 3, 6, 7, 8, 7, 6, 3, 0, -3, -6, -7, -8, -7, -6, -3
};

static int rnd(int n)
{
    rng_state = rng_state * 25173U + 13849U;
    return (int)((rng_state >> 8) % (unsigned int)n);
}

static int boxes_overlap(int x1, int y1, int w1, int h1,
                         int x2, int y2, int w2, int h2)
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
    if ((int)score >= next_extra) {     /* vida extra a cada 10000 */
        next_extra += 10000;
        if (lives < 6)
            lives++;
        sfx_start(9);
    }
    mirror_score();
}

/* pontos por objeto: crescem com a onda (10, 15, 20... teto 90) */
static int obj_points(void)
{
    int p = 10 + (wave - 1) * 5;
    return p > 90 ? 90 : p;
}

/* duracao da energia da onda, em passos de 1/30 s:
 * 30 s na onda 1, caindo ate 18 s da onda 9 em diante */
static int energy_frames(void)
{
    int f = 900 - (wave - 1) * 45;
    return f < 540 ? 540 : f;
}

/* ---------------- fundo: espaco e estrelas ---------------- */
#define NSTARS 36
static const unsigned char star_xs[NSTARS] = {11,48,85,122,31,68,105,14,51,88,125,34,71,108,17,54,91,0,37,74,111,20,57,94,3,40,77,114,23,60,97,6,43,80,117,26};
static const unsigned char star_ys[NSTARS] = {16,69,122,175,66,119,172,63,116,169,60,113,166,57,110,163,54,107,160,51,104,157,48,101,154,45,98,151,42,95,148,39,92,145,36,89};

static void erase_box(int x, int y, int w, int h)
{
    int i;
    if (x < 0) { w += x; x = 0; }
    if (y < HUD_H) { h -= HUD_H - y; y = HUD_H; }
    if (x + w > 128) w = 128 - x;
    if (y + h > GROUND_Y) h = GROUND_Y - y;
    if (w <= 0 || h <= 0)
        return;
    rect_fast(x, y, w, h, COL_BLUE);
    for (i = 0; i < NSTARS; i++) {
        int sx = star_xs[i], sy = star_ys[i];
        if (sx >= x && sx < x + w && sy >= y && sy < y + h)
            plot(sx, sy, (i & 1) ? COL_YELLOW : COL_GREEN);
    }
}

/* apaga caixa pequena sem redesenhar estrelas (rapido) */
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
    rect_fast(0, HUD_H, 128, GROUND_Y - HUD_H, COL_BLUE);
    for (i = 0; i < NSTARS; i++)
        plot(star_xs[i], star_ys[i], (i & 1) ? COL_YELLOW : COL_GREEN);
    rect_fast(0, GROUND_Y, 128, 2, COL_GREEN);      /* linha do chao */
    rect_fast(0, GROUND_Y + 2, 128, 192 - GROUND_Y - 2, COL_BLUE);
    draw_text(2, 185, "ENERGIA", COL_GREEN, 1);
}

/* ---------------- HUD e barra de energia ---------------- */
static int hud_score, hud_lives, hud_wave, hud_energy;

static void draw_hud(int force)
{
    int i, bar;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 1, "PONTOS", COL_GREEN, 1);
        draw_text(66, 1, "VIDAS", COL_GREEN, 1);
        draw_text(2, 8, "ONDA", COL_GREEN, 1);
        hud_score = hud_lives = hud_wave = -1;
        hud_energy = -1;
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
    if (wave != hud_wave) {
        hud_wave = wave;
        rect_fast(20, 8, 100, 5, COL_BLUE);
        draw_num(20, 8, (unsigned int)wave, 2, COL_YELLOW);
        draw_text(32, 8, wave_names[wave_type], COL_YELLOW, 1);
    }
    /* barra de energia no rodape, quantizada p/ redesenhar pouco */
    bar = energy * 88 / 100;
    if (bar != hud_energy) {
        unsigned char c = energy > 30 ? COL_GREEN :
                          energy > 15 ? COL_YELLOW : COL_RED;
        hud_energy = bar;
        rect_fast(34, 184, 90, 7, COL_BLUE);
        rect_fast(34, 184, 90, 1, COL_GREEN);
        rect_fast(34, 190, 90, 1, COL_GREEN);
        if (bar > 0)
            rect_fast(35, 185, bar, 5, c);
    }
}

/* ---------------- desenhos originais dos objetos ---------------- */
static void draw_ship_at(int x, int y)
{
    rect_fast(x + 6, y, 2, 4, COL_YELLOW);          /* nariz */
    rect_fast(x + 4, y + 3, 6, 4, COL_GREEN);       /* fuselagem */
    rect_fast(x + 6, y + 4, 2, 1, COL_BLUE);        /* cabine */
    rect_fast(x, y + 6, 14, 3, COL_RED);            /* asas */
    rect_fast(x + 2, y + 9, 10, 2, COL_YELLOW);     /* base */
    if ((frame_no & 2) == 0)
        rect_fast(x + 6, y + 11, 2, 2, COL_YELLOW); /* chama */
}

static void draw_obj_at(int x, int y, int type, int frame)
{
    switch (type) {
    case 0:                                     /* hamburguer */
        rect_fast(x + 1, y + 1, 12, 3, COL_YELLOW); /* pao de cima */
        plot(x + 4, y + 1, COL_GREEN);              /* gergelim */
        plot(x + 9, y + 2, COL_GREEN);
        rect_fast(x, y + 4, 14, 2, COL_GREEN);      /* alface */
        rect_fast(x + 1, y + 6, 12, 2, COL_RED);    /* carne */
        rect_fast(x + 1, y + 8, 12, 2, COL_YELLOW); /* pao de baixo */
        break;
    case 1:                                     /* biscoito */
        rect_fast(x + 2, y, 10, 10, COL_YELLOW);
        plot(x + 2, y, COL_BLUE);
        plot(x + 11, y, COL_BLUE);
        plot(x + 2, y + 9, COL_BLUE);
        plot(x + 11, y + 9, COL_BLUE);
        plot(x + 4, y + 2, COL_RED);                /* gotas */
        plot(x + 9, y + 3, COL_RED);
        plot(x + 6, y + 5, COL_RED);
        plot(x + 4, y + 7, COL_RED);
        plot(x + 9, y + 8, COL_RED);
        break;
    case 2: {                                   /* inseto */
        int leg = frame ? 0 : 2;
        rect_fast(x, y + 3 + leg, 4, 1, COL_GREEN); /* patas */
        rect_fast(x + 10, y + 3 + leg, 4, 1, COL_GREEN);
        rect_fast(x, y + 7 - leg, 4, 1, COL_GREEN);
        rect_fast(x + 10, y + 7 - leg, 4, 1, COL_GREEN);
        rect_fast(x + 4, y + 2, 6, 8, COL_RED);     /* corpo */
        rect_fast(x + 5, y, 4, 3, COL_YELLOW);      /* cabeca */
        plot(x + 5, y + 1, COL_BLUE);               /* olhos */
        plot(x + 8, y + 1, COL_BLUE);
        plot(x + 4, y - 1 + 1, COL_GREEN);          /* antenas */
        plot(x + 9, y, COL_GREEN);
        break;
    }
    case 3:                                     /* dado */
        rect_fast(x + 2, y, 10, 10, COL_YELLOW);
        rect_fast(x + 2, y + 9, 10, 1, COL_GREEN);
        plot(x + 4, y + 2, COL_RED);                /* pintas */
        plot(x + 9, y + 2, COL_RED);
        plot(x + 6, y + 4, COL_RED);
        plot(x + 7, y + 5, COL_RED);
        plot(x + 4, y + 7, COL_RED);
        plot(x + 9, y + 7, COL_RED);
        break;
    case 4:                                     /* ferro de passar */
        rect_fast(x + 4, y + 1, 6, 2, COL_YELLOW);  /* alca */
        rect_fast(x + 4, y + 3, 2, 3, COL_YELLOW);
        rect_fast(x + 8, y + 3, 2, 3, COL_YELLOW);
        rect_fast(x + 1, y + 5, 10, 4, COL_GREEN);  /* corpo */
        rect_fast(x + 11, y + 6, 3, 3, COL_GREEN);  /* bico */
        rect_fast(x, y + 9, 14, 1, COL_RED);        /* sola */
        if (frame) {                                /* vapor */
            plot(x + 12, y + 2, COL_YELLOW);
            plot(x + 13, y, COL_YELLOW);
        }
        break;
    case 5:                                     /* diamante */
        rect_fast(x + 2, y + 1, 10, 3, COL_YELLOW); /* mesa */
        rect_fast(x + 3, y + 4, 8, 2, COL_GREEN);   /* facetas */
        rect_fast(x + 5, y + 6, 4, 2, COL_GREEN);
        rect_fast(x + 6, y + 8, 2, 2, COL_GREEN);   /* ponta */
        plot(x + 4, y + 2, COL_RED);
        if (frame)
            plot(x + 10, y, COL_RED);               /* brilho */
        break;
    case 6:                                     /* pneu */
        rect_fast(x + 2, y, 10, 10, COL_GREEN);     /* banda */
        rect_fast(x + 4, y + 2, 6, 6, COL_BLUE);    /* miolo */
        rect_fast(x + 6, y + 4, 2, 2, COL_YELLOW);  /* cubo */
        if (frame) {                                /* raios girando */
            plot(x + 6, y + 2, COL_YELLOW);
            plot(x + 7, y + 7, COL_YELLOW);
            plot(x + 4, y + 4, COL_YELLOW);
            plot(x + 9, y + 5, COL_YELLOW);
        } else {
            plot(x + 4, y + 2, COL_YELLOW);
            plot(x + 9, y + 7, COL_YELLOW);
            plot(x + 9, y + 2, COL_YELLOW);
            plot(x + 4, y + 7, COL_YELLOW);
        }
        break;
    default:                                    /* gravata-borboleta */
        rect_fast(x, y + 1, 5, 8, COL_RED);         /* asa esquerda */
        rect_fast(x + 9, y + 1, 5, 8, COL_RED);     /* asa direita */
        rect_fast(x + 4, y + 3, 2, 4, COL_RED);
        rect_fast(x + 8, y + 3, 2, 4, COL_RED);
        rect_fast(x + 6, y + 3, 2, 4, COL_YELLOW);  /* no */
        plot(x + 1, y + 2, COL_YELLOW);
        plot(x + 12, y + 7, COL_YELLOW);
        break;
    }
}

static void erase_entities(void)
{
    int i;
    if (missile_on)
        erase_fast(missile_x - 1, missile_y - 1, 4, 8);
    for (i = 0; i < 4; i++)
        if (boom_t[i])
            erase_fast(boom_x[i] - 4, boom_y[i] - 4, 14, 14);
    /* apaga toda entidade desenhada: a posicao nova so e calculada
     * depois do erase neste quadro, entao erase condicional por
     * mudanca de posicao deixaria residuo (padrao do molde) */
    for (i = 0; i < NOBJ; i++)
        if (drawn_on[i])
            erase_fast(drawn_x[i], drawn_y[i], OBJ_W, OBJ_H);
    erase_fast(ship_x - 2, SHIP_Y - 2, SHIP_W + 4, 16);
}

static void draw_entities(void)
{
    int i, frame = (frame_no >> 3) & 1;
    for (i = 0; i < NOBJ; i++) {
        if (obj_on[i]) {
            draw_obj_at(obj_x[i], obj_y[i], wave_type, frame ^ (i & 1));
            drawn_x[i] = obj_x[i];
            drawn_y[i] = obj_y[i];
            drawn_on[i] = 1;
        } else if (!obj_on[i]) {
            drawn_on[i] = 0;
        }
    }
    for (i = 0; i < 4; i++)
        if (boom_t[i]) {                        /* explosao em estrela */
            int r = (9 - boom_t[i]) / 2;
            rect_fast(boom_x[i] + 5 - r, boom_y[i] + 4, 4 + r * 2, 2,
                      COL_RED);
            rect_fast(boom_x[i] + 6, boom_y[i] + 3 - r, 2, 4 + r * 2,
                      COL_YELLOW);
        }
    if (missile_on) {
        rect_fast(missile_x, missile_y, 2, 6, COL_YELLOW);
        plot(missile_x, missile_y - 1, COL_RED);    /* ponta */
        plot(missile_x + 1, missile_y - 1, COL_RED);
    }
    if (dying_timer > 0) {
        int r = (30 - dying_timer) / 3;
        rect_fast(ship_x + 5 - r, SHIP_Y + 4, 4 + r * 2, 3, COL_RED);
        rect_fast(ship_x + 6, SHIP_Y + 2 - r, 2, 6 + r * 2, COL_YELLOW);
        return;
    }
    if (invuln > 0 && ((frame_no >> 2) & 1))
        return;                                     /* piscada */
    draw_ship_at(ship_x, SHIP_Y);
}

/* ---------------- ondas e padroes de movimento ---------------- */
/* posicao de cada objeto: vaga na formacao + padrao da onda.
 * Cada tipo tem o seu padrao, todos descendo com obj_descend. */
static void compute_positions(void)
{
    int i = 0, row, col, p = (form_t >> 2) & 15;
    for (row = 0; row < 3; row++)
        for (col = 0; col < 5; col++, i++) {
            int x = 7 + col * 24;
            int y = 22 + row * 17 + obj_descend;
            int dx = 0, dy = 0, ph;
            switch (wave_type) {
            case 0:                 /* hamburguer: zigue-zague */
                ph = (form_t >> 2) & 15;
                dx = (ph < 8 ? ph - 4 : 12 - ph) + (row - 1) * 2;
                break;
            case 1:                 /* biscoito: onda senoidal */
                dx = sin16[(p + row * 4) & 15];
                dy = sin16[(p + col * 2) & 15] / 2;
                break;
            case 2:                 /* inseto: espiral em volta da vaga */
                dx = sin16[(p + i * 5) & 15];
                dy = sin16[(p + i * 5 + 4) & 15] / 2;
                break;
            case 3:                 /* dado: cascata em escada */
                ph = ((form_t >> 2) + row * 5 + col * 2) & 15;
                dx = ph < 8 ? ph - 4 : 12 - ph;
                dy = (col & 1) ? 3 : -3;
                break;
            case 4:                 /* ferro: varre e balanca colunas */
                dx = sin16[p];
                dy = sin16[(p + ((col & 1) ? 8 : 0)) & 15] / 2;
                break;
            case 5: {               /* diamante: expande e contrai */
                int e = (sin16[p] + 8) / 3;     /* 0..5 */
                dx = (col - 2) * e;
                dy = (row - 1) * e / 2;
                break;
            }
            case 6:                 /* pneu: orbita por coluna */
                dx = sin16[(p + col * 3) & 15];
                dy = sin16[(p + col * 3 + 4) & 15] / 2;
                break;
            default:                /* gravata: figura em oito */
                dx = sin16[(p + row * 5) & 15];
                dy = sin16[((p + row * 5) * 2) & 15] / 2;
                break;
            }
            x += dx;
            y += dy;
            if (x < 1) x = 1;
            if (x > 128 - OBJ_W - 1) x = 128 - OBJ_W - 1;
            if (y < HUD_H + 2) y = HUD_H + 2;
            if (y > GROUND_Y - OBJ_H) y = GROUND_Y - OBJ_H;
            obj_x[i] = (unsigned char)x;
            obj_y[i] = (unsigned char)y;
        }
}

static void setup_wave(void)
{
    int i;
    wave_type = (wave - 1) % 8;
    for (i = 0; i < NOBJ; i++) {
        obj_on[i] = 1;
        drawn_on[i] = 0;
    }
    for (i = 0; i < 4; i++)
        boom_t[i] = 0;
    obj_alive = NOBJ;
    obj_descend = 0;
    descend_acc = 0;
    energy = 100;
    energy_acc = 0;
    form_t = 0;
    missile_on = 0;
    missile_vx = 0;
    fire_cool = 0;
    ship_x = 57;
    drawn_wave = wave;
    compute_positions();
    draw_bg();
    draw_hud(1);
    draw_entities();
    /* faixa da onda (o jogo espera ela sair; energia nao cai) */
    draw_text_c(136, "ONDA", COL_GREEN, 2);
    draw_num(84, 136, (unsigned int)wave, 2, COL_YELLOW);
    draw_text_c(148, wave_names[wave_type], COL_YELLOW, 1);
    if (bonus_last > 0) {
        draw_text(34, 156, "BONUS", COL_GREEN, 1);
        draw_num(58, 156, (unsigned int)bonus_last, 4, COL_YELLOW);
    }
    banner_timer = 45;
}

static void kill_ship(void)
{
    if (invuln > 0 || dying_timer > 0 || banner_timer > 0)
        return;
    lives--;
    deaths++;
    dying_timer = 30;
    missile_on = 0;
    sfx_start(6);
}

static void spawn_boom(int x, int y)
{
    int i;
    for (i = 0; i < 4; i++)
        if (!boom_t[i]) {
            boom_x[i] = (unsigned char)x;
            boom_y[i] = (unsigned char)y;
            boom_t[i] = 8;
            return;
        }
}

/* um passo de jogo (1/30 s); dt compensa quadros lentos */
static void update_step(int input)
{
    int i;
    if (banner_timer > 0) {
        banner_timer--;
        if (banner_timer == 0) {
            erase_box(0, 132, 128, 32);
            bonus_last = 0;
        }
        return;
    }
    if (lives <= 0 && dying_timer == 0)
        return;                     /* fim de jogo: nao mata de novo */
    if (dying_timer > 0) {
        dying_timer--;
        if (dying_timer == 0 && lives > 0) {
            setup_wave();           /* mesma onda, energia cheia */
            invuln = 60;
        }
        return;
    }
    if (invuln > 0)
        invuln--;
    if (fire_cool > 0)
        fire_cool--;
    for (i = 0; i < 4; i++)
        if (boom_t[i])
            boom_t[i]--;

    /* nave: anda 2 px/passo; com o missil no ar anda 1 e o
     * esquerda/direita guia o missil (desvio ate 3 px/passo) */
    if (input & MOVE_LEFT)
        ship_x -= missile_on ? 1 : 2;
    if (input & MOVE_RIGHT)
        ship_x += missile_on ? 1 : 2;
    if (ship_x < 0) ship_x = 0;
    if (ship_x > 128 - SHIP_W) ship_x = 128 - SHIP_W;

    if ((input & MOVE_FIRE) && !missile_on && fire_cool == 0) {
        missile_on = 1;
        missile_x = ship_x + 6;
        missile_y = SHIP_Y - 7;
        missile_vx = 0;
        steer_acc = 0;
        shots_fired++;
        sfx_start(1);
    }

    /* missil guiavel */
    if (missile_on) {
        if (++steer_acc >= 2) {         /* leme responde a cada 2 passos */
            steer_acc = 0;
            if ((input & MOVE_LEFT) && missile_vx > -3)
                missile_vx--;
            if ((input & MOVE_RIGHT) && missile_vx < 3)
                missile_vx++;
        }
        missile_x += missile_vx;
        missile_y -= 5;
        if (missile_x < 0) { missile_x = 0; missile_vx = 0; }
        if (missile_x > 126) { missile_x = 126; missile_vx = 0; }
        if (missile_y < HUD_H + 1) {
            missile_on = 0;
            fire_cool = 5;
        } else {
            for (i = 0; i < NOBJ; i++)
                if (obj_on[i] &&
                    boxes_overlap(missile_x, missile_y, 2, 6,
                                  obj_x[i] + 1, obj_y[i],
                                  OBJ_W - 2, OBJ_H)) {
                    obj_on[i] = 0;
                    obj_alive--;
                    killed++;
                    missile_on = 0;
                    fire_cool = 5;
                    spawn_boom(obj_x[i], obj_y[i]);
                    add_score(obj_points());
                    sfx_start(2);
                    break;
                }
        }
    }

    /* onda limpa: bonus pela energia restante e proxima onda */
    if (obj_alive <= 0) {
        bonus_last = energy * (2 + wave_type);
        add_score(bonus_last);
        sfx_start(7);
        wave++;
        setup_wave();
        return;
    }

    /* energia caindo; zero = perde a nave */
    energy_acc += 100;
    while (energy_acc >= energy_frames()) {
        energy_acc -= energy_frames();
        if (energy > 0)
            energy--;
    }
    if (energy <= 20 && energy > 0 && (form_t % 30) == 0)
        sfx_start(8);                       /* alerta de energia */
    if (energy <= 0) {
        kill_ship();
        return;
    }

    /* formacao: padrao + descida, mais rapidos a cada ciclo */
    form_t += 1 + (wave - 1) / 8;
    {
        int interval = 12 - (wave - 1) / 2;
        if (interval < 6)
            interval = 6;
        if (++descend_acc >= interval) {
            descend_acc = 0;
            obj_descend++;
        }
    }
    /* posicoes recalculadas no laco principal, 1x por quadro;
     * a colisao usa as posicoes do quadro anterior (1 quadro) */

    /* colisao objeto x nave (ou objeto que passou da nave) mata */
    for (i = 0; i < NOBJ; i++)
        if (obj_on[i] &&
            (obj_y[i] + OBJ_H >= GROUND_Y - 2 ||
             boxes_overlap(obj_x[i] + 1, obj_y[i], OBJ_W - 2, OBJ_H,
                           ship_x + 1, SHIP_Y + 2, SHIP_W - 2, 9))) {
            spawn_boom(obj_x[i], obj_y[i]);
            obj_on[i] = 0;
            obj_alive--;
            kill_ship();
            break;
        }
}

static void play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;

    score = 0;
    lives = 3;
    wave = 1;
    killed = 0;
    shots_fired = 0;
    deaths = 0;
    bonus_last = 0;
    invuln = 0;
    dying_timer = 0;
    next_extra = 10000;
    rng_state = (unsigned int)(ticks * 2654435761U >> 8) | 1U;
    setup_wave();

    while (lives > 0 || dying_timer > 0) {
        int input, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 5) dt = 5;
        frame_no++;

        if (wave != drawn_wave)     /* transicao externa (poke) */
            setup_wave();
        input = read_input();
        erase_entities();
        for (step = 0; step < dt; step++) {
            update_step(input);
            if (wave != drawn_wave)
                break;
        }
        prev_input = input;
        (void)prev_input;
        compute_positions();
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
    wave = 1;
    wave_type = 0;
    score = 0;
    lives = 3;
    energy = 100;
    dying_timer = 0;
    invuln = 0;
    missile_on = 0;
    for (i = 0; i < NOBJ; i++)
        obj_on[i] = 0;
    for (i = 0; i < 4; i++)
        boom_t[i] = 0;
    draw_bg();
    draw_hud(1);
    draw_text_c(24, "MEGAMANIA", COL_RED, 3);
    draw_text_c(22, "MEGAMANIA", COL_YELLOW, 3);
    draw_text_c(42, "MC-1000", COL_YELLOW, 2);
    /* os oito objetos absurdos, em duas fileiras */
    for (i = 0; i < 4; i++)
        draw_obj_at(10 + i * 30, 62, i, i & 1);
    for (i = 0; i < 4; i++)
        draw_obj_at(10 + i * 30, 80, i + 4, i & 1);
    ship_x = 57;
    draw_ship_at(ship_x, SHIP_Y);
    rect_fast(ship_x + 6, SHIP_Y - 22, 2, 12, COL_YELLOW); /* tiro */
    draw_text_c(104, "O P MOVE  M ATIRA", COL_GREEN, 1);
    draw_text_c(114, "GUIE O TIRO COM O P", COL_GREEN, 1);
    draw_text_c(124, "LIMPE A ONDA ANTES", COL_RED, 1);
    draw_text_c(132, "DE A ENERGIA ACABAR", COL_RED, 1);
    if (hi_score > 0) {
        draw_text(30, 148, "RECORDE", COL_GREEN, 1);
        draw_num(62, 148, hi_score, 5, COL_YELLOW);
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
            erase_box(4, GROUND_Y - 8, 120, 8);
            rect_fast(0, GROUND_Y, 128, 2, COL_GREEN);
            if ((frame_no >> 4) & 1)
                draw_text_c(GROUND_Y - 7, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
            else
                draw_text_c(GROUND_Y - 7, "MARCELO COELHO SILVA",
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

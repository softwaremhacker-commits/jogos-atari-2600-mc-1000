/*
 * STAMPEDE MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica do vaqueiro a
 * cavalo em 4 pistas perseguindo o rebanho que foge para a
 * esquerda: lacar o boi alinhado atras dele, com alcance
 * limitado; boi que escapa pela esquerda conta como perdido
 * (3 perdidos encerram); caveiras no chao derrubam o cavalo
 * e, caido, o rebanho foge em dobro; pontos por boi conforme
 * a fileira e velocidade crescente por nivel. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos,
 * regras numericas e sons sao originais, feitos para o
 * hardware do MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Conjunto MC 1000 Software (conversoes dos principais jogos
 * do Atari 2600).
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall!/Beamrider MC-1000, provados no MAME4droid do
 * Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de
 *    variaveis 0x0100-0x01FF reinicializada na partida, placar
 *    espelhado em MC_SCOREA/MC_SCOREB e IRQ da ROM NAO
 *    encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e
 *    nao RG6 porque a leitura do jogo e por cor: pasto verde,
 *    ceu azul, bois vermelhos (o rapido azul), cavalo e
 *    caveiras amarelos, vaqueiro de camisa vermelha. As 4
 *    pistas sao faixas horizontais largas e os sprites tem
 *    20-26 px, o que cabe nos 128 px; o RG6 daria contorno
 *    mais fino, mas tudo branco sobre preto e a caveira
 *    (evitar) ficaria da mesma cor do boi (lacar).
 *  - Desenho incremental: pasto desenhado uma vez; cada
 *    entidade apaga so a sua caixa anterior, repintando o
 *    fundo procedural (ceu/montanhas/faixas/cerca) na caixa.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o
 *    modo: fogo = joystick (Q e o baixo); M/espaco = teclado
 *    (Q sobe de pista, A desce, O/P lados, M/espaco laco).
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: cima/baixo troca de pista, esquerda/direita
 * acelera/freia o cavalo, fogo joga o laco para a esquerda.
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
    char buf[7];   /* 6 digitos + terminador */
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
    if (y1 & 0x04)                        /* Q: baixo do joy / sobe no teclado */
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
 * Canal A: tons. Ruido no canal C: queda e galope.
 * 1 laco 2 boi lacado 3 boi escapou 4 queda 5 nivel novo
 * 6 fim 7 perdido recuperado 8 erro */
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
        {0, 8, 22, 30, 44, 54, 60, 48, 6};
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static const int sfx_base[9] =
    {0, 300, 520, 240, 790, 300, 720, 220, 900};
static const signed char sfx_slope[9] =
    {0, 35, -18, 22, -15, -5, -9, -4, 0};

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
int horse_x;
int horse_lane;
unsigned int score;
int lost;                   /* bois perdidos (3 encerram) */
int level;
int caught;
int lasso_thrown;
int falls;
int steer_count;
int steer0_x, steer0_lane;
int skull_count;
int skull0_x, skull0_lane;

static unsigned int hi_score;
static unsigned int rng;
static int frame_no;
static int horse_y;
static unsigned char fall_timer;    /* >0: cavalo caido */
static unsigned char invuln;
static unsigned char banner;
static unsigned char banner_drawn;
static int spawn_timer;
static int skull_timer;
static unsigned char lasso_state;   /* 0 guardado 1 estende 2 volta */
static unsigned char lasso_len;     /* alcance atual em px */
static unsigned char lasso_cool;
static unsigned int next_recover;
static unsigned char over_timer;    /* >0: encerrando (3 perdidos) */

#define NSTEER 8
#define NSKULL 4
#define LASSO_MAX 38

static const unsigned char lane_y[4] = { 60, 92, 124, 156 };
static const unsigned char lane_pts[4] = { 100, 75, 50, 25 };

struct steer {
    unsigned char on, lane, kind, drawn;
    int x8;                 /* x em oitavos de pixel */
    unsigned char spd;      /* oitavos por passo */
    int px, py;
};
static struct steer steers[NSTEER];

struct skull {
    unsigned char on, lane, drawn;
    int x8;
    int px, py;
};
static struct skull skulls[NSKULL];

static int horse_px, horse_py;
static unsigned char horse_drawn;
static int lasso_px, lasso_py, lasso_pw;
static unsigned char lasso_drawn;
static unsigned char puff_on, puff_t;
static int puff_x, puff_y, puff_px, puff_py;
static unsigned char puff_drawn;
static int popup_x, popup_y;
static unsigned int popup_pts;
static unsigned char popup_t, popup_drawn;

static int rnd(int n)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)(rng % (unsigned int)n);
}

/* ---------------- fundo procedural (pasto) ----------------
 * Ceu azul com sol e montanhas verdes ate y=42, campo verde,
 * 4 pistas separadas por faixas tracejadas amarelas, cerca em
 * baixo. erase_box repinta so a caixa, sem apagar a tela. */
static void paint_span(int x, int y, int w, int x0, int x1,
                       unsigned char c)
{
    if (x0 < x) x0 = x;
    if (x1 >= x + w) x1 = x + w - 1;
    if (x1 >= x0)
        rect_fast(x0, y, x1 - x0 + 1, 1, c);
}

/* pinta uma linha do fundo procedural no trecho [x, x+w).
 * Caminho rapido primeiro e sem modulo (divisao do sccz80 e
 * cara): apagar as caixas das entidades chama isto por linha. */
static void paint_bg_row(int x, int y, int w)
{
    static const unsigned char sun_half[7] = {6,5,5,5,4,3,0};
    int px;
    if (y > 44 && y < 178 && y != 76 && y != 108 && y != 140) {
        rect_fast(x, y, w, 1, COL_GREEN);
        if ((y & 3) == 1) {                /* tufos de capim */
            int off = x + y;
            while (off >= 23) off -= 23;
            for (px = x + ((23 - off) % 23); px < x + w; px += 23)
                plot(px, y, COL_YELLOW);
        }
        return;
    }
    rect_fast(x, y, w, 1, y < 42 ? COL_BLUE : COL_GREEN);
    if (y < 42) {
        int need = 42 - y;
        if (need < 18) {                    /* montanhas */
            int half = (18 - need) * 2;
            paint_span(x, y, w, 20 - half, 20 + half, COL_GREEN);
            paint_span(x, y, w, 64 - half, 64 + half, COL_GREEN);
            paint_span(x, y, w, 108 - half, 108 + half, COL_GREEN);
        }
        if (y >= 19 && y <= 31) {           /* sol */
            int half = sun_half[y > 25 ? y - 25 : 25 - y];
            paint_span(x, y, w, 112 - half, 112 + half, COL_YELLOW);
        }
        return;
    }
    if (y == 42)                            /* horizonte */
        rect_fast(x, y, w, 1, COL_YELLOW);
    else if (y == 76 || y == 108 || y == 140) {
        int sx = x;                         /* faixa da pista */
        while (sx >= 12) sx -= 12;
        for (sx = x - sx; sx < x + w; sx += 12)
            paint_span(x, y, w, sx, sx + 6, COL_YELLOW);
    } else if (y >= 178) {                  /* cerca */
        if (y == 180 || y == 186)
            rect_fast(x, y, w, 1, COL_YELLOW);
        else
            for (px = x + ((16 - (x & 15)) & 15); px < x + w;
                 px += 16)
                plot(px, y, COL_YELLOW);
    }
}

static void erase_box(int x, int y, int w, int h)
{
    int py;
    if (x < 0) { w += x; x = 0; }
    if (y < HUD_H) { h -= HUD_H - y; y = HUD_H; }
    if (x + w > 128) w = 128 - x;
    if (y + h > 192) h = 192 - y;
    if (w <= 0 || h <= 0)
        return;
    for (py = y; py < y + h; py++)
        paint_bg_row(x, py, w);
}

static void draw_field(void)
{
    int y;
    rect_fast(0, HUD_H, 128, 42 - HUD_H, COL_BLUE);
    rect_fast(0, 42, 128, 192 - 42, COL_GREEN);
    for (y = HUD_H; y < 42; y++)            /* montanhas e sol */
        paint_bg_row(0, y, 128);
    paint_bg_row(0, 42, 128);               /* horizonte */
    paint_bg_row(0, 76, 128);               /* faixas das pistas */
    paint_bg_row(0, 108, 128);
    paint_bg_row(0, 140, 128);
    for (y = 45; y < 178; y += 4)           /* tufos */
        paint_bg_row(0, y, 128);
    for (y = 178; y < 192; y++)             /* cerca */
        paint_bg_row(0, y, 128);
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static int hud_score, hud_lost, hud_level, hud_caught;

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
        draw_text(66, 2, "NIVEL", COL_GREEN, 1);
        draw_text(2, 8, "LACADOS", COL_GREEN, 1);
        draw_text(66, 8, "PERDIDOS", COL_GREEN, 1);
        hud_score = hud_lost = hud_level = hud_caught = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        hud_val(28, 2, 24, score, 6);
        mirror_score();
    }
    if (level != hud_level) {
        hud_level = level;
        hud_val(90, 2, 12, (unsigned int)level, 2);
    }
    if (caught != hud_caught) {
        hud_caught = caught;
        hud_val(34, 8, 16, (unsigned int)caught, 3);
    }
    if (lost != hud_lost) {
        hud_lost = lost;
        rect_fast(102, 8, 24, 5, COL_BLUE);
        for (i = 0; i < lost && i < 3; i++) {
            /* cabeca de boi perdido: chifres + focinho */
            plot(103 + i * 8, 8, COL_RED);
            plot(107 + i * 8, 8, COL_RED);
            rect_fast(104 + i * 8, 9, 3, 3, COL_RED);
        }
        for (i = lost; i < 3; i++)
            rect_fast(104 + i * 8, 10, 3, 1, COL_GREEN);
    }
}

/* ---------------- desenho (formas originais) ----------------
 * Todos olham para a esquerda: o rebanho foge para a esquerda
 * e o vaqueiro persegue atras dele (a direita do boi). */
static void draw_steer_at(int cx, int cy, int kind, int anim)
{
    unsigned char body = kind ? COL_BLUE : COL_RED;
    rect_fast(cx - 6, cy - 6, 16, 7, body);          /* corpo */
    rect_fast(cx - 11, cy - 4, 6, 6, body);          /* cabeca */
    rect_fast(cx - 12, cy - 7, 3, 2, COL_YELLOW);    /* chifre */
    rect_fast(cx - 6, cy - 8, 3, 2, COL_YELLOW);     /* chifre */
    plot(cx - 10, cy - 2, COL_YELLOW);               /* olho */
    rect_fast(cx - 12, cy + 1, 4, 2, COL_YELLOW);    /* focinho */
    rect_fast(cx + 10, cy - 7, 2, 6, body);          /* rabo */
    if (anim & 2) {                                  /* pernas */
        rect_fast(cx - 5, cy + 1, 2, 6, body);
        rect_fast(cx + 6, cy + 1, 2, 6, body);
        rect_fast(cx + 1, cy + 1, 2, 5, body);
    } else {
        rect_fast(cx - 3, cy + 1, 2, 6, body);
        rect_fast(cx + 3, cy + 1, 2, 6, body);
        rect_fast(cx + 8, cy + 1, 2, 5, body);
    }
    if (kind)
        rect_fast(cx - 1, cy - 6, 3, 3, COL_YELLOW); /* marca */
}

static void draw_horse_at(int cx, int cy, int anim)
{
    if (fall_timer > 0) {                            /* caido */
        rect_fast(cx - 12, cy + 2, 24, 6, COL_YELLOW);
        rect_fast(cx - 16, cy + 4, 6, 4, COL_YELLOW);
        rect_fast(cx - 8, cy - 4, 2, 6, COL_YELLOW); /* pernas p/ cima */
        rect_fast(cx + 4, cy - 5, 2, 7, COL_YELLOW);
        rect_fast(cx + 12, cy + 0, 4, 3, COL_RED);   /* rabo */
        rect_fast(cx + 2, cy - 2, 5, 4, COL_RED);    /* vaqueiro */
        plot(cx - 14, cy - 2, COL_RED);              /* estrelas */
        plot(cx - 4, cy - 8, COL_RED);
        plot(cx + 8, cy - 9, COL_YELLOW);
        return;
    }
    rect_fast(cx - 8, cy - 4, 18, 7, COL_YELLOW);    /* corpo */
    rect_fast(cx - 13, cy - 9, 6, 7, COL_YELLOW);    /* pescoco */
    rect_fast(cx - 17, cy - 8, 6, 4, COL_YELLOW);    /* cabeca */
    plot(cx - 15, cy - 7, COL_BLUE);                 /* olho */
    rect_fast(cx - 8, cy - 11, 3, 7, COL_RED);       /* crina */
    rect_fast(cx + 10, cy - 5, 3, 8, COL_RED);       /* rabo */
    if (anim & 2) {                                  /* galope */
        rect_fast(cx - 7, cy + 3, 2, 7, COL_YELLOW);
        rect_fast(cx + 7, cy + 3, 2, 7, COL_YELLOW);
        rect_fast(cx - 1, cy + 3, 2, 6, COL_YELLOW);
    } else {
        rect_fast(cx - 4, cy + 3, 2, 7, COL_YELLOW);
        rect_fast(cx + 3, cy + 3, 2, 7, COL_YELLOW);
        rect_fast(cx + 9, cy + 3, 2, 6, COL_YELLOW);
    }
    /* vaqueiro */
    rect_fast(cx - 2, cy - 13, 5, 7, COL_RED);       /* camisa */
    rect_fast(cx - 2, cy - 6, 3, 6, COL_BLUE);       /* calca */
    rect_fast(cx - 3, cy - 17, 5, 4, COL_YELLOW);    /* rosto */
    rect_fast(cx - 5, cy - 18, 9, 2, COL_RED);       /* chapeu */
    rect_fast(cx - 7, cy - 11, 6, 2, COL_RED);       /* braco */
}

static void draw_skull_at(int cx, int cy)
{
    rect_fast(cx - 5, cy + 2, 11, 7, COL_YELLOW);    /* cranio */
    rect_fast(cx - 3, cy + 9, 7, 3, COL_YELLOW);     /* focinho */
    rect_fast(cx - 9, cy + 0, 4, 2, COL_YELLOW);     /* chifre */
    rect_fast(cx + 6, cy + 0, 4, 2, COL_YELLOW);     /* chifre */
    rect_fast(cx - 3, cy + 4, 2, 3, COL_BLUE);       /* olho */
    rect_fast(cx + 2, cy + 4, 2, 3, COL_BLUE);       /* olho */
    plot(cx, cy + 10, COL_BLUE);
}

static void draw_lasso(void)
{
    int hx = horse_x - 7, hy = horse_y - 11;
    int lx = horse_x - 10 - lasso_len, i;
    for (i = lx + 4; i < hx; i += 2)                /* corda */
        plot(i, hy + (i - lx) / 8, COL_YELLOW);
    /* argola aberta na ponta */
    rect_fast(lx - 4, hy - 5, 9, 2, COL_YELLOW);
    rect_fast(lx - 4, hy + 4, 9, 2, COL_YELLOW);
    rect_fast(lx - 5, hy - 3, 2, 7, COL_YELLOW);
    rect_fast(lx + 4, hy - 3, 2, 7, COL_YELLOW);
    lasso_px = lx - 6;
    lasso_py = hy - 6;
    lasso_pw = horse_x - lasso_px;
    lasso_drawn = 1;
}

static void erase_entities(void)
{
    int i;
    if (lasso_drawn) {
        erase_box(lasso_px, lasso_py, lasso_pw, 14);
        lasso_drawn = 0;
    }
    if (popup_drawn) {
        erase_box(popup_x, popup_y, 20, 6);
        popup_drawn = 0;
    }
    if (puff_drawn) {
        erase_box(puff_px, puff_py, 18, 12);
        puff_drawn = 0;
    }
    if (horse_drawn) {
        erase_box(horse_px - 17, horse_py - 18, 32, 29);
        horse_drawn = 0;
    }
    for (i = 0; i < NSTEER; i++)
        if (steers[i].drawn) {
            erase_box(steers[i].px, steers[i].py, 26, 17);
            steers[i].drawn = 0;
        }
    for (i = 0; i < NSKULL; i++)
        if (skulls[i].drawn) {
            erase_box(skulls[i].px, skulls[i].py, 22, 14);
            skulls[i].drawn = 0;
        }
}

static void draw_entities(void)
{
    int i;
    for (i = 0; i < NSKULL; i++)
        if (skulls[i].on) {
            int cx = skulls[i].x8 / 8, cy = lane_y[skulls[i].lane];
            draw_skull_at(cx, cy);
            skulls[i].px = cx - 10;
            skulls[i].py = cy - 1;
            skulls[i].drawn = 1;
        }
    for (i = 0; i < NSTEER; i++)
        if (steers[i].on) {
            int cx = steers[i].x8 / 8, cy = lane_y[steers[i].lane];
            draw_steer_at(cx, cy, steers[i].kind,
                          frame_no + i * 2);
            steers[i].px = cx - 13;
            steers[i].py = cy - 9;
            steers[i].drawn = 1;
        }
    if (puff_on) {
        int r = 3 + puff_t;
        rect_fast(puff_x - r, puff_y - 4, r * 2, 8, COL_YELLOW);
        rect_fast(puff_x - r / 2, puff_y - 7, r, 4, COL_RED);
        puff_px = puff_x - 9;
        puff_py = puff_y - 8;
        puff_drawn = 1;
    }
    if (invuln == 0 || fall_timer > 0 || (frame_no & 4)) {
        draw_horse_at(horse_x, horse_y, frame_no);
        horse_px = horse_x;
        horse_py = horse_y;
        horse_drawn = 1;
    }
    if (lasso_state != 0)
        draw_lasso();
    if (popup_t > 0) {
        draw_text(popup_x, popup_y, "+", COL_RED, 1);
        draw_num(popup_x + 4, popup_y, popup_pts, 3, COL_RED);
        popup_drawn = 1;
    }
}

static void add_score(unsigned int pts)
{
    score += pts;
    mirror_score();
    if (score >= next_recover) {
        next_recover += 1500U;
        if (lost > 0) {
            lost--;
            sfx_start(7);
        }
    }
}

static void clear_entities(void)
{
    memset(steers, 0, sizeof(steers));
    memset(skulls, 0, sizeof(skulls));
    steer_count = 0;
    skull_count = 0;
    lasso_state = 0;
    puff_on = 0;
    popup_t = 0;
}

static void setup_run(void)
{
    clear_entities();
    horse_x = 88;
    horse_lane = 1;
    horse_y = lane_y[1];
    fall_timer = 0;
    invuln = 30;
    spawn_timer = 15;
    skull_timer = 260;
    lasso_cool = 0;
    over_timer = 0;
    banner = 55;
    banner_drawn = 0;
    draw_field();
    draw_hud(1);
}

/* um passo de jogo (~1/30 s) */
static void update_step(int input, int fire_edge)
{
    int i, max_steer, target_y;
    if (over_timer > 0) {
        over_timer--;
        /* rebanho continua fugindo atras do aviso */
    }
    /* vaqueiro: pistas com subida/descida suave */
    if (fall_timer > 0) {
        fall_timer--;
        if (fall_timer == 0)
            invuln = 70;
    } else if (over_timer == 0) {
        if ((input & MOVE_UP) && horse_lane > 0 &&
            horse_y <= lane_y[horse_lane] + 2)
            horse_lane--;
        if ((input & MOVE_DOWN) && horse_lane < 3 &&
            horse_y >= lane_y[horse_lane] - 2)
            horse_lane++;
        if (input & MOVE_LEFT) horse_x -= 2;
        if (input & MOVE_RIGHT) horse_x += 2;
        if (horse_x < 34) horse_x = 34;
        if (horse_x > 108) horse_x = 108;
        if (fire_edge && lasso_state == 0 && lasso_cool == 0) {
            lasso_state = 1;
            lasso_len = 4;
            lasso_thrown++;
            sfx_start(1);
        }
    }
    target_y = lane_y[horse_lane];
    if (horse_y < target_y) {
        horse_y += 4;
        if (horse_y > target_y) horse_y = target_y;
    } else if (horse_y > target_y) {
        horse_y -= 4;
        if (horse_y < target_y) horse_y = target_y;
    }
    if (lasso_cool > 0)
        lasso_cool--;
    if (invuln > 0)
        invuln--;

    /* laco: estende ate LASSO_MAX, depois volta; pega o boi
     * alinhado na mesma pista, a frente (esquerda) do cavalo */
    if (lasso_state == 1) {
        int loop_x;
        lasso_len += 7;
        if (lasso_len >= LASSO_MAX) {
            lasso_len = LASSO_MAX;
            lasso_state = 2;
        }
        loop_x = horse_x - 10 - lasso_len;
        if (horse_y == lane_y[horse_lane])
            for (i = 0; i < NSTEER; i++)
                if (steers[i].on && steers[i].lane == horse_lane) {
                    int sx = steers[i].x8 / 8;
                    if (sx < horse_x - 8 && sx + 12 >= loop_x &&
                        sx - 12 <= loop_x + 6) {
                        unsigned int pts =
                            lane_pts[steers[i].lane] *
                            (steers[i].kind ? 2 : 1);
                        steers[i].on = 0;
                        caught++;
                        add_score(pts);
                        popup_x = sx - 8;
                        if (popup_x < 0) popup_x = 0;
                        popup_y = lane_y[steers[i].lane] - 18;
                        popup_pts = pts;
                        popup_t = 34;
                        puff_on = 1;
                        puff_t = 0;
                        puff_x = sx;
                        puff_y = lane_y[steers[i].lane];
                        lasso_state = 2;
                        lasso_cool = 12;
                        sfx_start(2);
                        if (caught % 8 == 0) {
                            level++;
                            banner = 55;
                            banner_drawn = 0;
                            sfx_start(5);
                        }
                        break;
                    }
                }
    } else if (lasso_state == 2) {
        if (lasso_len > 8)
            lasso_len -= 9;
        else {
            lasso_state = 0;
            if (lasso_cool == 0)
                lasso_cool = 16;    /* errou: recolher demora */
        }
    }

    /* surgimento do rebanho pela direita */
    max_steer = 3 + level;
    if (max_steer > NSTEER) max_steer = NSTEER;
    if (over_timer == 0) {
        if (spawn_timer > 0)
            spawn_timer--;
        else if (steer_count < max_steer) {
            int lane = rnd(4), ok = 1;
            for (i = 0; i < NSTEER; i++)
                if (steers[i].on && steers[i].lane == lane &&
                    steers[i].x8 > 92 * 8)
                    ok = 0;
            if (ok)
                for (i = 0; i < NSTEER; i++)
                    if (!steers[i].on) {
                        int spd = 5 + level + rnd(4);
                        steers[i].on = 1;
                        steers[i].lane = lane;
                        steers[i].kind =
                            (level >= 2 && rnd(5) == 0) ? 1 : 0;
                        if (steers[i].kind)
                            spd += 3;
                        if (spd > 16) spd = 16;
                        steers[i].spd = spd;
                        steers[i].x8 = 124 * 8;
                        spawn_timer = 62 - level * 5;
                        if (spawn_timer < 22) spawn_timer = 22;
                        spawn_timer += rnd(30);
                        break;
                    }
            if (spawn_timer <= 0)
                spawn_timer = 10;
        }
        /* caveiras no chao, tambem vindo da direita */
        if (skull_timer > 0)
            skull_timer--;
        else if (skull_count < NSKULL)
            for (i = 0; i < NSKULL; i++)
                if (!skulls[i].on) {
                    skulls[i].on = 1;
                    skulls[i].lane = rnd(4);
                    skulls[i].x8 = 126 * 8;
                    skull_timer = 300 - level * 22;
                    if (skull_timer < 110) skull_timer = 110;
                    skull_timer += rnd(140);
                    break;
                }
    }

    /* rebanho foge para a esquerda; caido, foge em dobro */
    steer_count = 0;
    steer0_x = -999;
    for (i = 0; i < NSTEER; i++)
        if (steers[i].on) {
            int spd = steers[i].spd;
            if (fall_timer > 0)
                spd *= 2;
            steers[i].x8 -= spd;
            steer_count++;
            if (steer0_x == -999) {
                steer0_x = steers[i].x8 / 8;
                steer0_lane = steers[i].lane;
            }
            if (steers[i].x8 < -14 * 8) {
                steers[i].on = 0;
                steer_count--;
                if (over_timer == 0) {
                    lost++;
                    sfx_start(3);
                    if (lost >= 3)
                        over_timer = 70;
                }
            }
        }
    skull_count = 0;
    skull0_x = -999;
    for (i = 0; i < NSKULL; i++)
        if (skulls[i].on) {
            skulls[i].x8 -= 7 + level / 2;
            skull_count++;
            if (skull0_x == -999) {
                skull0_x = skulls[i].x8 / 8;
                skull0_lane = skulls[i].lane;
            }
            if (skulls[i].x8 < -14 * 8) {
                skulls[i].on = 0;
                skull_count--;
            } else if (fall_timer == 0 && invuln == 0 &&
                       over_timer == 0 &&
                       skulls[i].lane == horse_lane &&
                       horse_y == lane_y[horse_lane]) {
                int sx = skulls[i].x8 / 8;
                if (sx > horse_x - 14 && sx < horse_x + 12) {
                    fall_timer = 75;    /* derrubou o cavalo */
                    falls++;
                    lasso_state = 0;
                    sfx_start(4);
                }
            }
        }
    if (puff_on && ++puff_t > 9)
        puff_on = 0;
    if (popup_t > 0)
        popup_t--;
}

static void draw_banner(void)
{
    draw_text_c(18, "NIVEL", COL_RED, 2);
    draw_text_c(16, "NIVEL", COL_YELLOW, 2);
    draw_num(60, 30, (unsigned int)level, 2, COL_RED);
}

static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;

    score = 0;
    lost = 0;
    level = 1;
    caught = 0;
    lasso_thrown = 0;
    falls = 0;
    next_recover = 1500U;
    rng ^= ticks | 1U;
    setup_run();

    for (;;) {
        int input, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        erase_entities();
        for (step = 0; step < dt; step++) {
            int fire_edge = step == 0 &&
                (input & MOVE_FIRE) && !(prev_input & MOVE_FIRE);
            update_step(input, fire_edge);
        }
        prev_input = input;
        draw_entities();
        if (over_timer > 0 && over_timer <= 40) {
            draw_text_c(84, "O REBANHO ESCAPOU!", COL_RED, 1);
        }
        if (banner > 0) {
            if (!banner_drawn) {
                draw_banner();
                banner_drawn = 1;
            }
            banner -= dt;
            if (banner <= 0) {
                banner_drawn = 0;
                erase_box(28, HUD_H, 72, 28);
            }
        }
        draw_hud(0);
        sfx_tick(dt);
        if (sfx_frames <= 0 && fall_timer == 0 &&
            over_timer == 0) {
            /* galope: clique de casco no canal de ruido */
            if ((frame_no & 7) == 0)
                ay_noise(4, 3);
            else if ((frame_no & 7) == 2)
                ay_noise(4, 0);
        }
        frame_wait();
        if (lost >= 3 && over_timer == 0)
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
    int i;
    score = 0; lost = 0; level = 1; caught = 0;
    fall_timer = 0;
    horse_x = 92; horse_lane = 2; horse_y = lane_y[2];
    draw_field();
    draw_hud(1);
    shadow_text(20, "STAMPEDE", 2);
    /* rebanho de apresentacao fugindo para a esquerda */
    draw_steer_at(34, lane_y[0], 0, 0);
    draw_steer_at(58, lane_y[1], 1, 2);
    draw_steer_at(30, lane_y[2], 0, 2);
    draw_steer_at(66, lane_y[3], 0, 0);
    draw_skull_at(104, lane_y[3]);
    draw_horse_at(horse_x, horse_y, 0);
    /* laco de apresentacao sobre o boi da pista 2 */
    lasso_state = 1;
    lasso_len = 40;
    draw_lasso();
    lasso_state = 0;
    lasso_drawn = 0;
    rect_fast(0, 168, 128, 24, COL_GREEN);
    draw_text_c(169, "LACE O REBANHO", COL_YELLOW, 1);
    draw_text_c(177, "3 PERDIDOS ACABAM", COL_RED, 1);
    draw_text_c(185, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(30, 46, "RECORDE", COL_RED, 1);
        draw_num(62, 46, hi_score, 6, COL_RED);
    }
    (void)i;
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
            erase_box(8, 34, 112, 8);
            if ((frame_no >> 4) & 1)
                draw_text_c(35, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void over_row(int y, const char *label, unsigned int v,
                     int digits)
{
    draw_text(24, y, label, COL_GREEN, 1);
    draw_num(62, y, v, digits, COL_YELLOW);
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    shadow_text(60, "FIM DE JOGO", 2);
    over_row(84, "PONTOS", score, 6);
    over_row(94, "LACADOS", (unsigned int)caught, 3);
    over_row(104, "NIVEL", (unsigned int)level, 2);
    over_row(114, "RECORDE", hi_score, 6);
    if (score >= hi_score && score > 0)
        draw_text_c(124, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(134, "FOGO VOLTA", COL_GREEN, 1);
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

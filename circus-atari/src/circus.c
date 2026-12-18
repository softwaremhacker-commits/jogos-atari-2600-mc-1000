/*
 * CIRCUS ATARI MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do circo: dois palhacos numa
 * gangorra; o que cai num lado lanca o outro para o alto para
 * estourar fileiras de baloes coloridos no topo. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos,
 * fisica e sons sao originais, feitos para o hardware do
 * MC-1000. No 26 do catalogo Top 100 do Atari 2600, conjunto
 * MC 1000 Software, pedido de Marcelo Coelho Silva.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall! MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores):
 *    os baloes valem pontos PELA COR, entao cor e mecanica, nao
 *    enfeite; em 2 cores as fileiras ficariam indistinguiveis.
 *    CSS=0 da fundo azul de picadeiro e baloes vermelho (30),
 *    amarelo (20) e verde (10). O CSS=1 (buff/ciano/magenta/
 *    laranja) nao tem azul nem verde e o fundo ficaria claro.
 *  - Desenho incremental: cena desenhada uma vez; por quadro so
 *    o palhaco que voa, a gangorra (quando move/inclina) e a
 *    fileira de baloes que derivou sao apagados e redesenhados.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (O/P lados). Sem isso
 *    Q geraria sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; fisica compensada
 *    por dt (passos por quadro).
 *
 * Fisica (o coracao do jogo), em ponto fixo 1/16 de pixel por
 * passo de 1/30 s: gravidade constante, impulso e angulo do
 * lancamento pelo ponto de queda na gangorra - cair perto da
 * ponta lanca alto e quase vertical; cair perto do eixo lanca
 * mais baixo e na diagonal para fora. No ar, esquerda/direita
 * guiam o palhaco levemente (e movem a gangorra ao mesmo tempo).
 * Cair no chao (errar a gangorra) perde um palhaco. Cair no
 * lado ocupado ou bem no eixo nao lanca: o palhaco quica na
 * tabua e o jogador tenta de novo.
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
#define GROUND_Y    180
#define BOARD_Y     166         /* altura do eixo da gangorra */
#define BOARD_HALF  30          /* metade do comprimento da tabua */
#define STAND_OFF   24          /* onde o palhaco espera, do eixo */
#define TILT_MAX    11          /* inclinacao maxima, em pixels */
#define CLOWN_W     10
#define CLOWN_H     16
#define NROW        4
#define NCOL        8
#define GRAVITY     6           /* 6/16 px por passo^2 */
#define ST_SERVE    0
#define ST_FLY      1
#define ST_SPLAT    2
#define ST_DONE     3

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
    {'A', {2,5,7,5,5}}, {'B', {6,5,6,5,6}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'J', {1,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'W', {5,5,7,7,5}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}},
    {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {':', {0,2,0,2,0}},
    {'+', {0,2,7,2,0}}, {'.', {0,0,0,0,2}},
    {0, {0,0,0,0,0}}
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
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

static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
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

/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08 */
#define AY_MIXER 0x5C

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

/* ---------------- som (AY-3-8910), efeitos originais -------------
 * Canal A: tom. Ruido no canal C: estouro e tombo.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 lanca 2 estoura 3 quica 4 tombo 5 fileira
                        6 vida extra 7 fim 8 parede*/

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
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 14 : (kind == 2) ? 7 :
                 (kind == 3) ? 10 : (kind == 4) ? 30 :
                 (kind == 5) ? 45 : (kind == 6) ? 40 :
                 (kind == 7) ? 60 : 6;
}

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
    } else if (sfx_kind == 1) {                 /* lancamento: sobe */
        ay_tone(0, 90 + sfx_frames * 22, 11);
    } else if (sfx_kind == 2) {                 /* estouro */
        ay_noise(4, 13);
        ay_tone(0, 140, 8);
    } else if (sfx_kind == 3) {                 /* quique na tabua */
        ay_tone(0, 200 + sfx_frames * 30, 10);
    } else if (sfx_kind == 4) {                 /* tombo no chao */
        ay_noise(14, 12);
        ay_tone(0, 500 - sfx_frames * 6, 9);
    } else if (sfx_kind == 5) {                 /* fileira limpa */
        ay_tone(0, 255 - ((45 - sfx_frames) / 9) * 36, 11);
    } else if (sfx_kind == 6) {                 /* vida extra */
        ay_tone(0, 220 - ((40 - sfx_frames) / 8) * 30, 11);
    } else if (sfx_kind == 7) {                 /* fim de jogo */
        ay_tone(0, 120 + (60 - sfx_frames) * 7, 11);
    } else {                                    /* parede */
        ay_tone(0, 320, 9);
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
unsigned int score;
int lives;
int level;
int game_state;                 /* 0 titulo 1 jogando 2 fim */
int clown_state;                /* ST_SERVE/ST_FLY/ST_SPLAT/ST_DONE */
int board_x;                    /* centro da gangorra, em pixels */
int tilt;                       /* inclinacao atual, -11..11 */
int wait_side;                  /* lado do palhaco que espera */
int fly_x, fly_y;               /* palhaco no ar: centro e topo */
int fly_vx, fly_vy;             /* velocidade, 1/16 px por passo */
int fly_fx, fly_fy;             /* posicao em 1/16 px (pokeavel) */
int pops_count;
int launches_count;
int misses_count;
int bounces_count;
int rows_cleared;
int balloons_alive;
unsigned char row_mask[NROW];   /* bit por balao da fileira */

static unsigned int hi_score;
static int board_fx;            /* centro da gangorra, 1/16 px */
static int tilt_target;
static int state_timer;
static int flight_pops;         /* estouros no voo atual */
static unsigned int next_extra;
static int frame_no;

static unsigned char row_color[NROW];
static int row_off[NROW];       /* deriva horizontal, em pixels */
static int row_dir[NROW];
static int row_acc[NROW];
static int row_dirty[NROW];
static int field_dirty;
static int field_dy;            /* descida das fileiras, 0..20 */
static int descend_timer;
static int color_cycle;
static int title_mode;

static int burst_x[4], burst_y[4], burst_t[4];

/* desenho incremental: o que esta na tela e onde */
static int board_drawn, fly_drawn, serve_text_drawn;
static int prev_board_x, prev_tilt, prev_wait_side, prev_state;
static int prev_fly_cx, prev_fly_top, prev_fly_wide;
static int board_dirty;

static int row_y(int r)
{
    return 18 + r * 18 + field_dy;
}

static int balloon_x(int r, int c)
{
    return (c * 16 + row_off[r] + 2) & 127;
}

static int color_points(unsigned char c)
{
    return c == COL_RED ? 30 : c == COL_YELLOW ? 20 : 10;
}

static void count_balloons(void)
{
    int r, c, n = 0;
    for (r = 0; r < NROW; r++)
        for (c = 0; c < NCOL; c++)
            if (row_mask[r] & (1 << c))
                n++;
    balloons_alive = n;
}

static void setup_balloons(void)
{
    static const unsigned char colors[NROW] = {
        COL_RED, COL_YELLOW, COL_GREEN, COL_RED
    };
    int r;
    for (r = 0; r < NROW; r++) {
        row_mask[r] = 0xFF;
        row_color[r] = colors[r];
        row_off[r] = 0;
        row_dir[r] = (r & 1) ? -1 : 1;
        row_acc[r] = 0;
        row_dirty[r] = 0;
    }
    field_dy = 0;
    descend_timer = 0;
    color_cycle = 0;
    field_dirty = 0;
    count_balloons();
}

/* ---------------- cenario ---------------- */

static const unsigned char stars[][2] = {
    {12,101},{37,97},{58,104},{83,99},{109,102},{23,112},{47,108},
    {71,114},{96,109},{118,115},{8,124},{31,120},{55,127},{79,121},
    {102,126},{16,134},{42,131},{66,136},{90,132},{114,137},
    {27,99},{64,97},{88,106},{120,100},{5,110},{52,116},{76,118},
    {99,119},{20,128},{45,124},{69,129},{93,125},{117,130},
    {34,137},{59,133},{84,138},{108,134},{14,118},{121,122}
};
#define NSTARS (sizeof(stars) / sizeof(stars[0]))

static void draw_stars(void)
{
    unsigned int i;
    for (i = 0; i < NSTARS; i++)
        plot(stars[i][0], stars[i][1], COL_YELLOW);
}

static void draw_curtain_span(int y0, int y1)
{
    int y = y0;
    while (y < y1) {
        int h = 8 - (y & 7);
        unsigned char c = (y & 8) ? COL_YELLOW : COL_RED;
        if (y + h > y1)
            h = y1 - y;
        rect_fast(0, y, 4, h, c);
        rect_fast(124, y, 4, h, c);
        y += h;
    }
}

static void draw_ground_span(int x0, int x1)
{
    int x;
    if (x0 < 0) x0 = 0;
    if (x1 > 128) x1 = 128;
    if (x1 <= x0)
        return;
    rect_fast(x0, GROUND_Y, x1 - x0, 1, COL_YELLOW);
    rect_fast(x0, GROUND_Y + 1, x1 - x0, 192 - GROUND_Y - 1, COL_GREEN);
    for (x = x0; x < x1; x++)
        if ((x & 15) == 4)
            plot(x, GROUND_Y + 5, COL_RED);
}

static void draw_balloon(int bx, int by, unsigned char c)
{
    unsigned char hi = c == COL_YELLOW ? COL_RED : COL_YELLOW;
    int k, copies = bx > 116 ? 2 : 1;
    for (k = 0; k < copies; k++, bx -= 128) {
        rect_fast(bx + 2, by, 8, 2, c);
        rect_fast(bx, by + 2, 12, 8, c);
        rect_fast(bx + 2, by + 10, 8, 2, c);
        rect_fast(bx + 5, by + 12, 2, 1, COL_YELLOW);   /* no */
        plot(bx + 6, by + 13, COL_YELLOW);              /* cordao */
        plot(bx + 5, by + 14, COL_YELLOW);
        rect_fast(bx + 2, by + 3, 2, 3, hi);            /* brilho */
    }
}

static void draw_row(int r)
{
    int c, by = row_y(r);
    for (c = 0; c < NCOL; c++)
        if (row_mask[r] & (1 << c))
            draw_balloon(balloon_x(r, c), by, row_color[r]);
}

static void erase_row_band(int r)
{
    int by = row_y(r);
    rect_fast(0, by, 128, 16, COL_BLUE);
    draw_curtain_span(by, by + 16);
}

static void draw_field(void)
{
    int r;
    rect_fast(0, HUD_H, 128, 118 - HUD_H, COL_BLUE);
    draw_curtain_span(HUD_H, 118);
    for (r = 0; r < NROW; r++) {
        draw_row(r);
        row_dirty[r] = 0;
    }
    field_dirty = 0;
}

/* palhaco original desenhado com retangulos: pose 0 em pe na
 * tabua (bracos abertos), 1 voando (bracos para cima) */
static void draw_clown(int cx, int top, int pose)
{
    int x = cx - 5;
    rect_fast(x + 2, top, 6, 2, COL_RED);               /* chapeu */
    rect_fast(x + 4, top, 2, 1, COL_YELLOW);            /* pompom */
    rect_fast(x + 1, top + 2, 8, 1, COL_YELLOW);        /* aba */
    rect_fast(x + 2, top + 3, 6, 4, COL_YELLOW);        /* rosto */
    plot(x + 3, top + 4, COL_BLUE);
    plot(x + 6, top + 4, COL_BLUE);
    rect_fast(x + 4, top + 5, 2, 2, COL_RED);           /* nariz */
    rect_fast(x + 1, top + 7, 8, 1, COL_GREEN);         /* gola */
    rect_fast(x + 2, top + 8, 6, 4, COL_RED);           /* casaco */
    plot(x + 4, top + 9, COL_YELLOW);
    plot(x + 4, top + 11, COL_YELLOW);
    rect_fast(x + 2, top + 12, 6, 1, COL_YELLOW);       /* cinto */
    if (pose == 1) {                                    /* bracos p/ cima */
        rect_fast(x, top + 4, 2, 4, COL_GREEN);
        rect_fast(x + 8, top + 4, 2, 4, COL_GREEN);
        plot(x, top + 3, COL_YELLOW);
        plot(x + 9, top + 3, COL_YELLOW);
        rect_fast(x + 1, top + 13, 2, 2, COL_GREEN);    /* pernas abertas */
        rect_fast(x + 7, top + 13, 2, 2, COL_GREEN);
        rect_fast(x, top + 15, 3, 1, COL_RED);          /* sapatos */
        rect_fast(x + 7, top + 15, 3, 1, COL_RED);
    } else {
        rect_fast(x, top + 8, 2, 2, COL_GREEN);         /* bracos abertos */
        rect_fast(x + 8, top + 8, 2, 2, COL_GREEN);
        plot(x, top + 10, COL_YELLOW);
        plot(x + 9, top + 10, COL_YELLOW);
        rect_fast(x + 2, top + 13, 2, 2, COL_GREEN);
        rect_fast(x + 6, top + 13, 2, 2, COL_GREEN);
        rect_fast(x + 1, top + 15, 3, 1, COL_RED);
        rect_fast(x + 6, top + 15, 3, 1, COL_RED);
    }
}

/* palhaco esborrachado no chao depois da queda */
static void draw_splat(int cx)
{
    int x = cx - 9;
    rect_fast(x, GROUND_Y - 4, 18, 3, COL_RED);
    rect_fast(x + 2, GROUND_Y - 6, 5, 2, COL_YELLOW);
    rect_fast(x + 12, GROUND_Y - 6, 5, 2, COL_GREEN);
    rect_fast(x + 7, GROUND_Y - 7, 4, 3, COL_YELLOW);
    plot(x + 8, GROUND_Y - 6, COL_RED);
    plot(x - 1, GROUND_Y - 10, COL_YELLOW);             /* estrelinhas */
    plot(x + 19, GROUND_Y - 10, COL_YELLOW);
    plot(x + 9, GROUND_Y - 12, COL_YELLOW);
}

static int board_surface_y(int sx, int tl, int x)
{
    return BOARD_Y + tl * (x - sx) / BOARD_HALF - 1;
}

static void draw_board_shape(int sx, int tl, int erase)
{
    int i, dy;
    unsigned char pivot = erase ? COL_BLUE : COL_GREEN;
    unsigned char stripe = erase ? COL_BLUE : COL_RED;
    unsigned char plank = erase ? COL_BLUE : COL_YELLOW;
    unsigned char edge = erase ? COL_BLUE : COL_RED;
    for (dy = 0; dy <= 10; dy += 2)                     /* cavalete */
        rect_fast(sx - 3 - dy / 2, BOARD_Y + 2 + dy, 6 + dy, 2, pivot);
    rect_fast(sx - 1, BOARD_Y + 2, 2, 11, stripe);
    for (i = -BOARD_HALF; i < BOARD_HALF; i += 6) {     /* tabua */
        int y = BOARD_Y + tl * i / BOARD_HALF;
        rect_fast(sx + i, y - 1, 7, 3, plank);
    }
    rect_fast(sx - BOARD_HALF, BOARD_Y - tl - 1, 4, 3, edge);
    rect_fast(sx + BOARD_HALF - 3, BOARD_Y + tl - 1, 4, 3, edge);
}

static void draw_board_and_clowns(void)
{
    int sx = board_x;
    int feet;
    draw_board_shape(sx, tilt, 0);
    feet = board_surface_y(sx, tilt, sx + wait_side * STAND_OFF);
    draw_clown(sx + wait_side * STAND_OFF, feet - CLOWN_H, 0);
    if (clown_state == ST_SERVE) {
        feet = board_surface_y(sx, tilt, sx - wait_side * STAND_OFF);
        draw_clown(sx - wait_side * STAND_OFF, feet - CLOWN_H, 0);
    }
    board_drawn = 1;
    prev_board_x = sx;
    prev_tilt = tilt;
    prev_wait_side = wait_side;
    prev_state = clown_state;
}

static void erase_clown_box(int cx, int top, int wide)
{
    int x0 = cx - (wide ? 11 : 6);
    int w = wide ? 22 : 13;
    int r, c;
    rect_fast(x0, top - 1, w, CLOWN_H + 3, COL_BLUE);
    if (x0 < 4 || x0 + w > 124)
        draw_curtain_span(top - 1, top + CLOWN_H + 2);
    if (top + CLOWN_H + 2 > GROUND_Y)
        draw_ground_span(x0, x0 + w);
    if (top + CLOWN_H + 2 >= 96 && top - 1 <= 138) {
        unsigned int i;
        for (i = 0; i < NSTARS; i++)                    /* estrelas */
            if (stars[i][0] >= x0 && stars[i][0] < x0 + w &&
                stars[i][1] >= top - 1 &&
                stars[i][1] < top + CLOWN_H + 2)
                plot(stars[i][0], stars[i][1], COL_YELLOW);
    }
    for (r = 0; r < NROW; r++) {                        /* baloes sob ele */
        int by;
        if (row_dirty[r] || field_dirty)
            continue;
        by = row_y(r);
        if (by + 15 < top - 1 || by > top + CLOWN_H + 2)
            continue;
        for (c = 0; c < NCOL; c++) {
            int bx;
            if (!(row_mask[r] & (1 << c)))
                continue;
            bx = balloon_x(r, c);
            if ((bx + 12 >= x0 && bx <= x0 + w) ||
                (bx - 128 + 12 >= x0 && bx - 128 <= x0 + w))
                draw_balloon(bx, by, row_color[r]);
        }
    }
    if (top + CLOWN_H >= BOARD_Y - TILT_MAX - 4)        /* sobre a tabua */
        board_dirty = 1;
}

static void erase_board(void)
{
    int feet;
    draw_board_shape(prev_board_x, prev_tilt, 1);
    feet = board_surface_y(prev_board_x, prev_tilt,
                           prev_board_x + prev_wait_side * STAND_OFF);
    erase_clown_box(prev_board_x + prev_wait_side * STAND_OFF,
                    feet - CLOWN_H, 0);
    if (prev_state == ST_SERVE) {
        feet = board_surface_y(prev_board_x, prev_tilt,
                               prev_board_x - prev_wait_side * STAND_OFF);
        erase_clown_box(prev_board_x - prev_wait_side * STAND_OFF,
                        feet - CLOWN_H, 0);
    }
    if (prev_board_x - BOARD_HALF < 4 ||
        prev_board_x + BOARD_HALF + 4 > 124)
        draw_curtain_span(140, GROUND_Y);
    board_drawn = 0;
    board_dirty = 0;
}

static void draw_burst(int cx, int cy)
{
    plot(cx, cy, COL_YELLOW);
    plot(cx - 3, cy, COL_RED);
    plot(cx + 3, cy, COL_RED);
    plot(cx, cy - 3, COL_YELLOW);
    plot(cx, cy + 3, COL_YELLOW);
    plot(cx - 2, cy - 2, COL_YELLOW);
    plot(cx + 2, cy - 2, COL_YELLOW);
    plot(cx - 2, cy + 2, COL_RED);
    plot(cx + 2, cy + 2, COL_RED);
}

static void mirror_score(void)
{
    unsigned int a = score / 10, b = hi_score / 10;
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(a > 255 ? 255 : a);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(b > 255 ? 255 : b);
}

static int hud_score, hud_lives, hud_level;
static unsigned int hud_hi;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_RED);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(2, 8, "NIVEL", COL_GREEN, 1);
        draw_text(64, 2, "VIDAS", COL_GREEN, 1);
        draw_text(64, 8, "RECORDE", COL_GREEN, 1);
        hud_score = hud_lives = hud_level = -1;
        hud_hi = 0xFFFF;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 24, 5, COL_BLUE);
        draw_num(28, 2, score, 5, COL_YELLOW);
        mirror_score();
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(28, 8, 12, 5, COL_BLUE);
        draw_num(28, 8, (unsigned int)level, 2, COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(88, 1, 38, 6, COL_BLUE);
        for (i = 0; i < lives && i < 6; i++) {          /* chapeuzinhos */
            rect_fast(88 + i * 6, 2, 4, 2, COL_RED);
            rect_fast(88 + i * 6, 4, 4, 2, COL_YELLOW);
        }
    }
    if (hi_score != hud_hi) {
        hud_hi = hi_score;
        rect_fast(96, 8, 24, 5, COL_BLUE);
        draw_num(96, 8, hi_score, 5, COL_YELLOW);
    }
}

static void draw_scene(void)
{
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_curtain_span(HUD_H, GROUND_Y);
    draw_stars();
    draw_ground_span(0, 128);
    draw_field();
    draw_hud(1);
    board_drawn = 0;
    fly_drawn = 0;
    serve_text_drawn = 0;
    draw_board_and_clowns();
}

/* ---------------- regras e fisica ---------------- */

static void mirror_score(void);

static void add_score(int points)
{
    score += (unsigned int)points;
    mirror_score();
    if (score >= next_extra) {                          /* vida extra */
        next_extra += 2000;
        if (lives < 9)
            lives++;
        sfx_start(6);
    }
}

static void start_burst(int cx, int cy)
{
    int i;
    for (i = 0; i < 4; i++)
        if (burst_t[i] <= 0) {
            burst_x[i] = cx;
            burst_y[i] = cy;
            burst_t[i] = 8;
            return;
        }
}

static void setup_serve(void)
{
    wait_side = 1;                      /* espera a direita, abaixado */
    tilt = tilt_target = TILT_MAX;
    board_fx = 64 * 16;
    board_x = 64;
    clown_state = ST_SERVE;
    state_timer = 50;
    flight_pops = 0;
    fly_fx = (64 - STAND_OFF) * 16;     /* o outro, na ponta erguida */
    fly_fy = (board_surface_y(64, tilt, 64 - STAND_OFF) - CLOWN_H) * 16;
    fly_vx = fly_vy = 0;
    fly_x = fly_fx >> 4;
    fly_y = fly_fy >> 4;
}

static void launch_serve(void)
{
    int cx = board_x - wait_side * STAND_OFF;
    int feet = board_surface_y(board_x, tilt, cx);
    fly_fx = cx * 16;
    fly_fy = (feet - CLOWN_H) * 16;
    fly_vy = -148;
    fly_vx = wait_side * 4;             /* leve deriva p/ o centro */
    clown_state = ST_FLY;
    flight_pops = 0;
    launches_count++;
    sfx_start(1);
}

/* o palhaco que caiu a distancia d do eixo lanca o que esperava:
 * perto da ponta, alto e quase vertical; perto do eixo, mais
 * baixo e na diagonal para fora */
static void launch_waiting(int d)
{
    int old_wait = wait_side;
    int ad = d < 0 ? -d : d;
    int t = (ad - 7) * 100 / (BOARD_HALF - 7);          /* 0..100 */
    int cx = board_x + old_wait * STAND_OFF;
    int feet = board_surface_y(board_x, tilt, cx);
    int inherit = fly_vx / 5;
    fly_fx = cx * 16;
    fly_fy = (feet - CLOWN_H) * 16;
    fly_vy = -(112 + t * 46 / 100);
    fly_vx = old_wait * (18 - t * 14 / 100) + inherit;
    wait_side = d < 0 ? -1 : 1;         /* quem caiu fica esperando */
    tilt_target = wait_side * TILT_MAX;
    clown_state = ST_FLY;
    flight_pops = 0;
    launches_count++;
    sfx_start(1);
}

static void pop_balloons(void)
{
    int r, c, popped = 0;
    int cx = fly_fx >> 4, top = fly_fy >> 4;
    for (r = 0; r < NROW; r++) {
        int by = row_y(r);
        if (by + 13 < top || by > top + CLOWN_H)
            continue;
        for (c = 0; c < NCOL; c++) {
            int bx, hit = 0;
            if (!(row_mask[r] & (1 << c)))
                continue;
            bx = balloon_x(r, c);
            if (bx + 11 >= cx - 5 && bx <= cx + 4)
                hit = 1;
            if (bx - 128 + 11 >= cx - 5 && bx - 128 <= cx + 4)
                hit = 1;
            if (!hit)
                continue;
            row_mask[r] &= (unsigned char)~(1 << c);
            row_dirty[r] = 1;
            popped = 1;
            pops_count++;
            add_score(color_points(row_color[r]) + flight_pops * 5);
            flight_pops++;
            start_burst(bx + 6 > 127 ? bx - 122 : bx + 6, by + 6);
            if (sfx_frames <= 0 || sfx_kind == 2)
                sfx_start(2);
        }
    }
    if (popped)
        count_balloons();
}

/* fileira limpa: bonus, as de cima descem um degrau e uma nova
 * fileira entra no topo; nivel sobe (deriva e descida aceleram) */
static void check_row_clear(void)
{
    static const unsigned char cycle[3] = {
        COL_YELLOW, COL_GREEN, COL_RED
    };
    int r, i;
    for (r = 0; r < NROW; r++) {
        if (row_mask[r] != 0)
            continue;
        rows_cleared++;
        level = 1 + rows_cleared;
        if (level > 9)
            level = 9;
        add_score(100);
        for (i = r; i > 0; i--) {
            row_mask[i] = row_mask[i - 1];
            row_color[i] = row_color[i - 1];
            row_off[i] = row_off[i - 1];
            row_dir[i] = row_dir[i - 1];
            row_acc[i] = row_acc[i - 1];
        }
        row_mask[0] = 0xFF;
        row_color[0] = cycle[color_cycle % 3];
        color_cycle++;
        row_off[0] = 0;
        row_dir[0] = -row_dir[1];
        row_acc[0] = 0;
        field_dirty = 1;
        count_balloons();
        sfx_start(5);
        return;
    }
}

static void update_balloons(void)
{
    int r, interval;
    for (r = 0; r < NROW; r++) {                        /* deriva */
        int rate = 2 + r + level;
        if (rate > 12)
            rate = 12;
        row_acc[r] += row_dir[r] * rate;
        while (row_acc[r] >= 32) {
            row_acc[r] -= 32;
            row_off[r] = (row_off[r] + 2) & 127;
            row_dirty[r] = 1;
        }
        while (row_acc[r] <= -32) {
            row_acc[r] += 32;
            row_off[r] = (row_off[r] - 2) & 127;
            row_dirty[r] = 1;
        }
    }
    if (title_mode)
        return;
    interval = 110 - level * 8;                         /* descida */
    if (interval < 45)
        interval = 45;
    if (++descend_timer >= interval) {
        descend_timer = 0;
        field_dy++;
        if (field_dy > 20) {                            /* nova onda */
            field_dy = 0;
            sfx_start(5);
        }
        field_dirty = 1;
    }
    check_row_clear();
}

static void step_game(int input)
{
    int cx, top, prev_feet, feet, d, surf;

    if (input & MOVE_LEFT)                              /* gangorra */
        board_fx -= 26;
    if (input & MOVE_RIGHT)
        board_fx += 26;
    if (board_fx < 34 * 16)
        board_fx = 34 * 16;
    if (board_fx > 94 * 16)
        board_fx = 94 * 16;
    board_x = board_fx >> 4;

    if (tilt < tilt_target) {                           /* tabua gira */
        tilt += 2;
        if (tilt > tilt_target)
            tilt = tilt_target;
    } else if (tilt > tilt_target) {
        tilt -= 2;
        if (tilt < tilt_target)
            tilt = tilt_target;
    }

    update_balloons();

    if (clown_state == ST_SERVE) {
        if (--state_timer <= 0)
            launch_serve();
        return;
    }
    if (clown_state == ST_SPLAT) {
        if (--state_timer <= 0) {
            if (lives > 0)
                setup_serve();
            else
                clown_state = ST_DONE;
        }
        return;
    }
    if (clown_state != ST_FLY)
        return;

    if (input & MOVE_LEFT)                              /* guia leve */
        fly_vx -= 1;
    if (input & MOVE_RIGHT)
        fly_vx += 1;
    if (fly_vx > 56)
        fly_vx = 56;
    if (fly_vx < -56)
        fly_vx = -56;

    prev_feet = (fly_fy >> 4) + CLOWN_H;
    fly_vy += GRAVITY;
    fly_fx += fly_vx;
    fly_fy += fly_vy;
    cx = fly_fx >> 4;
    top = fly_fy >> 4;
    feet = top + CLOWN_H;

    if (cx < 9) {                                       /* cortinas */
        fly_fx = 9 * 16;
        fly_vx = -fly_vx * 4 / 5;
        cx = 9;
        sfx_start(8);
    } else if (cx > 119) {
        fly_fx = 119 * 16;
        fly_vx = -fly_vx * 4 / 5;
        cx = 119;
        sfx_start(8);
    }
    if (top < HUD_H + 1) {                              /* teto */
        fly_fy = (HUD_H + 1) * 16;
        if (fly_vy < 0)
            fly_vy = -fly_vy / 2;
        top = HUD_H + 1;
        feet = top + CLOWN_H;
    }

    pop_balloons();

    d = cx - board_x;
    surf = board_surface_y(board_x, tilt, cx);
    if (fly_vy > 0 && d >= -BOARD_HALF && d <= BOARD_HALF &&
        prev_feet <= surf + 4 && feet >= surf) {
        if ((d < 0 ? -1 : 1) == -wait_side && (d < 0 ? -d : d) >= 7) {
            launch_waiting(d);                          /* lanca o outro */
        } else {                                        /* quica na tabua */
            fly_fy = (surf - CLOWN_H) * 16;
            fly_vy = -fly_vy * 3 / 5;
            if (fly_vy > -52)
                fly_vy = -52;
            fly_vx += d >= 0 ? 12 : -12;
            bounces_count++;
            sfx_start(3);
        }
    } else if (feet >= GROUND_Y) {                      /* errou: chao */
        fly_fy = (GROUND_Y - CLOWN_H) * 16;
        fly_vx = fly_vy = 0;
        clown_state = ST_SPLAT;
        state_timer = 55;
        misses_count++;
        lives--;
        sfx_start(4);
    }
    fly_x = fly_fx >> 4;
    fly_y = fly_fy >> 4;
}

static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    int i;

    score = 0;
    lives = 3;
    level = 1;
    pops_count = 0;
    launches_count = 0;
    misses_count = 0;
    bounces_count = 0;
    rows_cleared = 0;
    next_extra = 2000;
    for (i = 0; i < 4; i++)
        burst_t[i] = 0;
    setup_balloons();
    title_mode = 0;
    setup_serve();
    game_state = 1;
    draw_scene();

    while (clown_state != ST_DONE) {
        int input, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 4) dt = 4;
        frame_no++;
        input = read_input();
        for (step = 0; step < dt; step++)
            step_game(input);
        prev_input = input;
        (void)prev_input;

        /* apagar o que mudou (desenho incremental) */
        for (i = 0; i < 4; i++)
            if (burst_t[i] > 0) {
                burst_t[i] -= dt;
                if (burst_t[i] <= 0)
                    erase_clown_box(burst_x[i], burst_y[i] - 8, 0);
            }
        if (fly_drawn) {
            erase_clown_box(prev_fly_cx, prev_fly_top, prev_fly_wide);
            fly_drawn = 0;
        }
        if (board_drawn &&
            (board_x != prev_board_x || tilt != prev_tilt ||
             wait_side != prev_wait_side || clown_state != prev_state))
            erase_board();

        /* redesenhar: baloes, gangorra, palhaco, estouros */
        if (field_dirty)
            draw_field();
        else
            for (i = 0; i < NROW; i++)
                if (row_dirty[i]) {
                    erase_row_band(i);
                    draw_row(i);
                    row_dirty[i] = 0;
                }
        if (!board_drawn || board_dirty) {
            draw_board_and_clowns();
            board_dirty = 0;
        }
        if (serve_text_drawn && clown_state != ST_SERVE) {
            rect_fast(42, 116, 44, 8, COL_BLUE);
            serve_text_drawn = 0;
        }
        if (clown_state == ST_SERVE) {
            if (!serve_text_drawn) {
                draw_text_c(117, "PREPARE", COL_YELLOW, 1);
                serve_text_drawn = 1;
            }
        } else if (clown_state == ST_FLY) {
            draw_clown(fly_x, fly_y, 1);
            prev_fly_cx = fly_x;
            prev_fly_top = fly_y;
            prev_fly_wide = 0;
            fly_drawn = 1;
        } else if (clown_state == ST_SPLAT) {
            draw_splat(fly_x);
            prev_fly_cx = fly_x;
            prev_fly_top = GROUND_Y - CLOWN_H;
            prev_fly_wide = 1;
            fly_drawn = 1;
        }
        for (i = 0; i < 4; i++)
            if (burst_t[i] > 0)
                draw_burst(burst_x[i], burst_y[i]);
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    sound_off();
    return 0;
}

/* ---------------- titulo e fim de jogo -------------------------- */

static void draw_title(void)
{
    setup_balloons();
    title_mode = 1;
    field_dy = 28;                      /* baloes mais baixos no titulo */
    setup_serve();
    score = 0;
    lives = 3;
    level = 1;
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_curtain_span(HUD_H, GROUND_Y);
    draw_stars();
    draw_ground_span(0, 128);
    draw_field();
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    rect_fast(0, HUD_H - 1, 128, 1, COL_RED);
    draw_text_c(4, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    draw_text_c(18, "CIRCUS", COL_RED, 3);
    draw_text_c(16, "CIRCUS", COL_YELLOW, 3);
    draw_text_c(34, "MC-1000", COL_GREEN, 2);
    draw_text_c(118, "O P MOVE A GANGORRA", COL_GREEN, 1);
    draw_text_c(126, "ESTOURE OS BALOES", COL_GREEN, 1);
    if (hi_score > 0) {
        draw_text(34, 183, "RECORDE", COL_BLUE, 1);
        draw_num(66, 183, hi_score, 5, COL_YELLOW);
    }
    board_drawn = 0;
    fly_drawn = 0;
    serve_text_drawn = 0;
    draw_board_and_clowns();
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    int i;
    game_state = 0;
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
        update_balloons();              /* baloes derivam no titulo */
        if (field_dirty) {
            /* descida no titulo so redesenha as fileiras, sem
             * apagar titulo nem instrucoes */
            field_dirty = 0;
            for (i = 0; i < NROW; i++)
                row_dirty[i] = 1;
        }
        for (i = 0; i < NROW; i++)
            if (row_dirty[i]) {
                erase_row_band(i);
                draw_row(i);
                row_dirty[i] = 0;
            }
        if ((frame_no & 15) == 0) {
            unsigned int i;
            rect_fast(8, 133, 112, 7, COL_BLUE);
            for (i = 0; i < NSTARS; i++)
                if (stars[i][1] >= 133 && stars[i][1] <= 139)
                    plot(stars[i][0], stars[i][1], COL_YELLOW);
            if ((frame_no >> 4) & 1)
                draw_text_c(134, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    game_state = 2;
    sfx_start(7);
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 86, "PONTOS", COL_GREEN, 1);
    draw_num(58, 86, score, 5, COL_YELLOW);
    draw_text(30, 96, "BALOES", COL_GREEN, 1);
    draw_num(58, 96, (unsigned int)pops_count, 3, COL_YELLOW);
    draw_text(30, 106, "RECORDE", COL_GREEN, 1);
    draw_num(62, 106, hi_score, 5, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(118, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(126, "FOGO VOLTA", COL_GREEN, 1);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        frame_no++;
        sfx_tick(1);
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

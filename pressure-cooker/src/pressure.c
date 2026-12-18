/*
 * PRESSURE COOKER MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da lanchonete sob pressao: quatro
 * esteiras trazem ingredientes, o cozinheiro pega o ingrediente
 * certo e monta os hamburgueres na ordem dos pedidos dos balcoes,
 * entregando antes do prazo (gorjeta cai com o tempo); ingrediente
 * errado ou estragado vai para a lixeira. Nenhum codigo, grafico
 * ou som do cartucho original foi copiado; desenhos e sons sao
 * originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva. No. 39 do catalogo Top 100 do
 * conjunto MC 1000 Software.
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
 *    ingrediente se reconhece pela cor - alface verde, tomate e
 *    carne vermelhos, pao e queijo amarelos; em 2 cores os
 *    pedidos virariam adivinhacao. CSS=0 mantem verde e vermelho
 *    ao mesmo tempo; o CSS=1 (buff/ciano/magenta/laranja) tiraria
 *    os dois. Parede azul, esteiras verdes, balcoes vermelhos.
 *  - Desenho incremental: cozinha desenhada uma vez; ingrediente
 *    so e apagado/redesenhado quando muda de pixel, cozinheiro
 *    com save-under, HUD/pedidos so quando mudam.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco fogo).
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: esquerda/direita anda; cima/baixo troca de esteira
 * (a fileira de baixo e a dos balcoes); fogo pega o ingrediente
 * da esteira, coloca no balcao ou joga na lixeira.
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
#define NBELT       4
#define NCOUNTER    3
#define MAXING      16
#define MAXRECIPE   7
#define TRASH_X     114

/* tipos de ingrediente */
#define ING_BUNB    0   /* pao de baixo */
#define ING_MEAT    1   /* carne */
#define ING_CHEESE  2   /* queijo */
#define ING_LETTUCE 3   /* alface */
#define ING_TOMATO  4   /* tomate */
#define ING_ONION   5   /* cebola */
#define ING_BUNT    6   /* pao de cima */

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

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
    {'J', {3,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'W', {5,5,7,7,5}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}},
    {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {':', {0,2,0,2,0}},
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

static void draw_text_c(int y, const char *s, unsigned char c,
                        int scale)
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

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: lixeira/queda.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 pega 2 coloca 3 entrega 4 erro 5 lixo
                        6 expira 7 fase 8 fim*/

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
    sfx_frames = (kind == 1) ? 8 : (kind == 2) ? 10 :
                 (kind == 3) ? 36 : (kind == 4) ? 14 :
                 (kind == 5) ? 12 : (kind == 6) ? 30 :
                 (kind == 7) ? 48 : 60;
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
        ay_tone(0, 120 + sfx_frames * 22, 10);        /* pega */
    } else if (sfx_kind == 2) {
        ay_tone(0, 95, 11);                           /* coloca */
    } else if (sfx_kind == 3) {
        ay_tone(0, 191 - ((36 - sfx_frames) / 9) * 36, 11);
    } else if (sfx_kind == 4) {
        ay_tone(0, 620, 12);                          /* erro */
    } else if (sfx_kind == 5) {
        ay_noise(10, 12);                             /* lixeira */
        ay_tone(0, 500, 6);
    } else if (sfx_kind == 6) {
        ay_tone(0, 140 + (30 - sfx_frames) * 16, 12); /* expira */
    } else if (sfx_kind == 7) {
        ay_tone(0, 255 - ((48 - sfx_frames) / 12) * 45, 11);
    } else {
        ay_tone(0, 120 + (60 - sfx_frames) * 9, 11);  /* fim */
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
unsigned int score;
int lives;                      /* faltas restantes */
int level;
int delivered;
int chef_x, chef_y, chef_row;   /* fileira 0..3 esteiras, 4 balcoes */
int carrying;                   /* -1 maos vazias, senao ING_* */
int carrying_spoiled;
int grab_count, place_count, trash_count, expired_count;
int ingredient_count;
/* pedidos dos 3 balcoes (o smoke le/pokeia pelos simbolos) */
unsigned char recipe[NCOUNTER][MAXRECIPE];
unsigned char order_len[NCOUNTER];
unsigned char order_built[NCOUNTER];
int order_time[NCOUNTER];       /* quadros restantes do prazo */
int order_total[NCOUNTER];
/* ingredientes nas esteiras: ing_x em subpixels (x*16) */
unsigned char ing_on[MAXING];
unsigned char ing_type[MAXING];
unsigned char ing_spoiled[MAXING];
unsigned char ing_belt[MAXING];
int ing_x[MAXING];

static unsigned int hi_score;
static int frame_no;
static unsigned int rng_state;
static int spawn_timer;
static int row_cooldown;
static int next_extra_life;
static const char *msg_text;
static int msg_timer;
static int msg_dirty;
static unsigned char counter_dirty[NCOUNTER];
static int hud_dirty;
static int ing_px[MAXING];      /* pixel desenhado, -999 = nao */
static int chef_drawn_x, chef_drawn_y, chef_drawn_on;
static unsigned char chef_under[4 * 26];

static const int belt_ing_y[NBELT] = { 26, 50, 74, 98 };
static const int row_y[5] = { 24, 48, 72, 96, 152 };
static const int counter_cx[NCOUNTER] = { 18, 52, 86 };

static int rnd(int n)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    rng_state ^= rng_state << 8;
    return (int)(rng_state % (unsigned int)n);
}

static void set_msg(const char *s)
{
    msg_text = s;
    msg_timer = 90;
    msg_dirty = 1;
}

/* ---------------- desenhos originais ---------------- */

/* ingrediente 12x8 em (x,y); estragado ganha X azul e manchas */
static void draw_ingredient(int x, int y, int type, int spoiled)
{
    int i;
    if (type == ING_BUNB) {
        rect_fast(x + 1, y + 3, 10, 4, COL_YELLOW);
        rect_fast(x + 2, y + 2, 8, 1, COL_YELLOW);
        plot(x + 3, y + 4, COL_RED);
        plot(x + 6, y + 5, COL_RED);
        plot(x + 8, y + 4, COL_RED);
    } else if (type == ING_BUNT) {
        rect_fast(x + 3, y + 1, 6, 1, COL_YELLOW);
        rect_fast(x + 1, y + 2, 10, 2, COL_YELLOW);
        rect_fast(x, y + 4, 12, 3, COL_YELLOW);
        plot(x + 3, y + 3, COL_BLUE);
        plot(x + 6, y + 2, COL_BLUE);
        plot(x + 8, y + 4, COL_BLUE);
    } else if (type == ING_MEAT) {
        rect_fast(x, y + 2, 12, 4, COL_RED);
        rect_fast(x + 1, y + 1, 10, 1, COL_RED);
        rect_fast(x + 1, y + 6, 10, 1, COL_RED);
        for (i = 0; i < 4; i++)
            plot(x + 2 + i * 3, y + 3 + (i & 1), COL_BLUE);
    } else if (type == ING_CHEESE) {
        rect_fast(x, y + 2, 12, 3, COL_YELLOW);
        rect_fast(x + 1, y + 5, 2, 2, COL_YELLOW);
        rect_fast(x + 5, y + 5, 2, 3, COL_YELLOW);
        rect_fast(x + 9, y + 5, 2, 2, COL_YELLOW);
        plot(x + 4, y + 3, COL_RED);
        plot(x + 8, y + 3, COL_RED);
    } else if (type == ING_LETTUCE) {
        for (i = 0; i < 6; i++)
            rect_fast(x + i * 2, y + 2 + (i & 1), 2, 3, COL_GREEN);
        rect_fast(x, y + 5, 12, 1, COL_GREEN);
        plot(x + 3, y + 3, COL_YELLOW);
        plot(x + 8, y + 4, COL_YELLOW);
    } else if (type == ING_TOMATO) {
        rect_fast(x + 2, y + 2, 8, 1, COL_RED);
        rect_fast(x + 1, y + 3, 10, 3, COL_RED);
        rect_fast(x + 2, y + 6, 8, 1, COL_RED);
        rect_fast(x + 5, y + 1, 2, 1, COL_GREEN);
        plot(x + 4, y + 4, COL_YELLOW);
        plot(x + 7, y + 4, COL_YELLOW);
    } else {                            /* cebola: aneis amarelos */
        rect_fast(x + 2, y + 1, 8, 1, COL_YELLOW);
        rect_fast(x + 1, y + 2, 1, 4, COL_YELLOW);
        rect_fast(x + 10, y + 2, 1, 4, COL_YELLOW);
        rect_fast(x + 2, y + 6, 8, 1, COL_YELLOW);
        rect_fast(x + 4, y + 3, 4, 1, COL_YELLOW);
        rect_fast(x + 4, y + 4, 1, 1, COL_YELLOW);
        rect_fast(x + 7, y + 4, 1, 1, COL_YELLOW);
        plot(x + 5, y + 5, COL_BLUE);
        plot(x + 6, y + 5, COL_BLUE);
    }
    if (spoiled) {
        for (i = 0; i < 6; i++) {
            plot(x + 2 + i, y + 1 + i, COL_BLUE);
            plot(x + 9 - i, y + 1 + i, COL_BLUE);
        }
        plot(x + 1, y + 7, COL_GREEN);
        plot(x + 10, y + 0, COL_GREEN);
    }
}

/* mini icone 3x5 do pedido; built = ja colocado (apagado),
 * next = proximo da ordem (moldura piscando) */
static void draw_mini(int x, int y, int type, int built, int next)
{
    unsigned char c = COL_YELLOW;
    if (type == ING_MEAT || type == ING_TOMATO)
        c = COL_RED;
    else if (type == ING_LETTUCE)
        c = COL_GREEN;
    if (built)
        c = COL_BLUE;
    if (type == ING_BUNT) {
        rect_fast(x, y + 1, 3, 2, c);
        rect_fast(x, y + 3, 3, 1, c);
    } else if (type == ING_BUNB) {
        rect_fast(x, y + 2, 3, 2, c);
    } else if (type == ING_CHEESE) {
        rect_fast(x, y + 1, 3, 2, c);
        plot(x + 1, y + 3, built ? COL_BLUE : COL_RED);
    } else if (type == ING_TOMATO) {
        rect_fast(x, y + 1, 3, 3, c);
        if (!built)
            plot(x + 1, y, COL_GREEN);
    } else if (type == ING_ONION) {
        plot(x + 1, y + 1, c);
        plot(x, y + 2, c);
        plot(x + 2, y + 2, c);
        plot(x + 1, y + 3, c);
    } else {
        rect_fast(x, y + 1, 3, 3, c);
    }
    if (next && (frame_no & 16)) {
        rect_fast(x - 1, y - 1, 5, 1, COL_YELLOW);
        rect_fast(x - 1, y + 5, 5, 1, COL_YELLOW);
    }
}

/* cozinheiro 12x16; o ingrediente carregado vai sobre a cabeca */
static void draw_chef(int x, int y)
{
    if (carrying >= 0)
        draw_ingredient(x, y - 9, carrying, carrying_spoiled);
    rect_fast(x + 2, y, 8, 3, COL_YELLOW);      /* chapeu */
    rect_fast(x + 1, y + 3, 10, 2, COL_YELLOW);
    rect_fast(x + 1, y + 5, 10, 1, COL_BLUE);   /* faixa */
    rect_fast(x + 3, y + 6, 6, 4, COL_YELLOW);  /* rosto */
    plot(x + 4, y + 7, COL_BLUE);
    plot(x + 7, y + 7, COL_BLUE);
    rect_fast(x + 4, y + 9, 4, 1, COL_RED);     /* bigode */
    rect_fast(x + 2, y + 10, 8, 4, COL_RED);    /* camisa */
    rect_fast(x + 4, y + 10, 4, 4, COL_YELLOW); /* avental */
    rect_fast(x, y + 10, 2, 3, COL_RED);        /* bracos */
    rect_fast(x + 10, y + 10, 2, 3, COL_RED);
    plot(x, y + 13, COL_YELLOW);
    plot(x + 11, y + 13, COL_YELLOW);
    rect_fast(x + 3, y + 14, 2, 2, COL_BLUE);   /* calca */
    rect_fast(x + 7, y + 14, 2, 2, COL_GREEN);
    rect_fast(x + 2, y + 15, 3, 1, COL_YELLOW); /* sapatos */
    rect_fast(x + 7, y + 15, 3, 1, COL_YELLOW);
}

static void chef_save_under(int x, int y)
{
    int bx = x >> 2, r;
    unsigned char *dst = chef_under;
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx > 28) bx = 28;
    chef_drawn_x = bx;
    chef_drawn_y = y - 9;
    chef_drawn_on = 1;
    src = (const unsigned char *)(0x8000 + (y - 9) * 32 + bx);
    for (r = 0; r < 26; r++, src += 32, dst += 4)
        memcpy(dst, src, 4);
}

static void chef_erase(void)
{
    int r;
    unsigned char *dst;
    const unsigned char *src = chef_under;
    if (!chef_drawn_on)
        return;
    chef_drawn_on = 0;
    dst = (unsigned char *)(0x8000 + chef_drawn_y * 32 + chef_drawn_x);
    for (r = 0; r < 26; r++, dst += 32, src += 4)
        memcpy(dst, src, 4);
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 4, "PONTOS", COL_GREEN, 1);
        draw_text(58, 4, "FALTAS", COL_GREEN, 1);
        draw_text(96, 4, "FASE", COL_GREEN, 1);
    }
    rect_fast(28, 4, 24, 5, COL_BLUE);
    draw_num(28, 4, score, 5, COL_YELLOW);
    rect_fast(84, 3, 12, 7, COL_BLUE);
    for (i = 0; i < lives && i < 3; i++) {
        rect_fast(84 + i * 4, 3, 3, 2, COL_YELLOW);
        rect_fast(84 + i * 4, 5, 3, 2, COL_RED);
    }
    rect_fast(114, 4, 12, 5, COL_BLUE);
    draw_num(114, 4, (unsigned int)level, 2, COL_YELLOW);
    mirror_score();
    hud_dirty = 0;
}

/* balcao: pedido (mini icones), barra de prazo/gorjeta, pilha
 * montada sobre o prato e a mesa; seta pisca no balcao que pede
 * o ingrediente carregado */
static void draw_counter(int c)
{
    int cx = counter_cx[c];
    int i, w;
    rect_fast(cx - 16, 120, 32, 52, COL_BLUE);
    for (i = 0; i < order_len[c]; i++)
        draw_mini(cx - 14 + i * 4, 124, recipe[c][i],
                  i < order_built[c], i == order_built[c]);
    /* barra do prazo: cheia = gorjeta cheia */
    rect_fast(cx - 14, 131, 28, 3, COL_GREEN);
    w = order_total[c] > 0 ?
        (int)((long)order_time[c] * 28 / order_total[c]) : 0;
    if (w < 0) w = 0;
    if (w > 28) w = 28;
    if (w > 0)
        rect_fast(cx - 14, 131, w, 3,
                  order_time[c] < 300 ? COL_RED : COL_YELLOW);
    if (carrying >= 0 && !carrying_spoiled &&
        order_built[c] < order_len[c] &&
        recipe[c][order_built[c]] == carrying && (frame_no & 8)) {
        plot(cx, 136, COL_YELLOW);
        rect_fast(cx - 2, 137, 5, 1, COL_YELLOW);
        rect_fast(cx - 1, 138, 3, 1, COL_YELLOW);
    }
    /* pilha montada, de baixo para cima */
    for (i = 0; i < order_built[c]; i++) {
        unsigned char col = COL_YELLOW;
        int t = recipe[c][i];
        if (t == ING_MEAT || t == ING_TOMATO)
            col = COL_RED;
        else if (t == ING_LETTUCE)
            col = COL_GREEN;
        rect_fast(cx - 8, 150 - i * 2, 16, 2, col);
    }
    rect_fast(cx - 10, 152, 20, 2, COL_YELLOW); /* prato */
    rect_fast(cx - 16, 154, 32, 14, COL_RED);   /* mesa */
    rect_fast(cx - 16, 154, 32, 2, COL_YELLOW);
    counter_dirty[c] = 0;
}

static void draw_trash(void)
{
    rect_fast(TRASH_X - 8, 138, 16, 3, COL_YELLOW);  /* tampa */
    rect_fast(TRASH_X - 7, 141, 14, 27, COL_GREEN);  /* lata */
    rect_fast(TRASH_X - 7, 141, 14, 2, COL_BLUE);
    draw_text(TRASH_X - 6, 148, "X", COL_RED, 2);
}

static void draw_msg(void)
{
    rect_fast(0, 174, 128, 18, COL_GREEN);
    if (msg_text)
        draw_text_c(180, msg_text, COL_BLUE, 1);
    msg_dirty = 0;
}

/* cozinha inteira: so no comeco da partida/fase (transicao) */
static void draw_kitchen(void)
{
    int b, x, c;
    draw_hud(1);
    rect_fast(0, HUD_H, 128, 178 - HUD_H, COL_BLUE);
    for (b = 0; b < NBELT; b++) {
        int y = belt_ing_y[b] + 8;
        rect_fast(0, y, 128, 6, COL_GREEN);          /* esteira */
        rect_fast(0, y, 128, 1, COL_YELLOW);
        for (x = 4; x < 128; x += 12)               /* roletes */
            plot(x, y + 3, COL_BLUE);
        /* seta do sentido da esteira */
        if ((b & 1) == 0) {
            plot(122, belt_ing_y[b] + 1, COL_GREEN);
            plot(123, belt_ing_y[b] + 2, COL_GREEN);
            plot(124, belt_ing_y[b] + 3, COL_GREEN);
            plot(123, belt_ing_y[b] + 4, COL_GREEN);
            plot(122, belt_ing_y[b] + 5, COL_GREEN);
        } else {
            plot(5, belt_ing_y[b] + 1, COL_GREEN);
            plot(4, belt_ing_y[b] + 2, COL_GREEN);
            plot(3, belt_ing_y[b] + 3, COL_GREEN);
            plot(4, belt_ing_y[b] + 4, COL_GREEN);
            plot(5, belt_ing_y[b] + 5, COL_GREEN);
        }
    }
    rect_fast(0, 118, 128, 2, COL_YELLOW);           /* divisoria */
    for (c = 0; c < NCOUNTER; c++)
        draw_counter(c);
    draw_trash();
    draw_msg();
    chef_drawn_on = 0;
}

/* ---------------- pedidos e esteiras ---------------- */

static void new_order(int c)
{
    int i, len, fillings;
    fillings = 2 + rnd(2) + (level > 2 ? 1 : 0) + (level > 5 ? 1 : 0);
    if (fillings > 5) fillings = 5;
    len = fillings + 2;
    recipe[c][0] = ING_BUNB;
    recipe[c][1] = ING_MEAT;            /* todo lanche tem carne */
    for (i = 2; i < len - 1; i++)
        recipe[c][i] = (unsigned char)(ING_MEAT + rnd(5));
    recipe[c][len - 1] = ING_BUNT;
    order_len[c] = (unsigned char)len;
    order_built[c] = 0;
    order_total[c] = (70 - level * 4) * 30;
    if (order_total[c] < 40 * 30)
        order_total[c] = 40 * 30;
    order_time[c] = order_total[c];
    counter_dirty[c] = 1;
}

static int belt_speed16(void)
{
    int s = 5 + level;                  /* subpixels por passo */
    if (s > 14) s = 14;
    return s;
}

static void spawn_ingredient(void)
{
    int slot = -1, belt, i, type, x16;
    for (i = 0; i < MAXING; i++)
        if (!ing_on[i]) { slot = i; break; }
    if (slot < 0)
        return;
    belt = rnd(NBELT);
    x16 = ((belt & 1) == 0) ? -12 * 16 : 128 * 16;
    for (i = 0; i < MAXING; i++)        /* entrada livre? */
        if (ing_on[i] && ing_belt[i] == belt &&
            ing_x[i] > x16 - 18 * 16 && ing_x[i] < x16 + 18 * 16)
            return;
    if (rnd(100) < 55) {
        /* maioria: um ingrediente ainda faltante de algum pedido
         * (nao so o proximo, senao a esteira enche de pao) */
        int c = rnd(NCOUNTER);
        int rest = order_len[c] - order_built[c];
        type = recipe[c][order_built[c] + rnd(rest)];
    } else {
        type = rnd(7);
    }
    ing_on[slot] = 1;
    ing_type[slot] = (unsigned char)type;
    ing_belt[slot] = (unsigned char)belt;
    ing_spoiled[slot] = rnd(100) < 8 + level * 2;
    ing_x[slot] = x16;
    ing_px[slot] = -999;
    ingredient_count++;
}

static void erase_ingredient(int i)
{
    if (ing_px[i] != -999)
        rect_fast(ing_px[i], belt_ing_y[ing_belt[i]], 12, 8, COL_BLUE);
    ing_px[i] = -999;
}

static void update_ingredients(int dt)
{
    int i, step;
    for (step = 0; step < dt; step++) {
        spawn_timer--;
        if (spawn_timer <= 0) {
            spawn_ingredient();
            spawn_timer = 46 - level * 3;
            if (spawn_timer < 22)
                spawn_timer = 22;
        }
        for (i = 0; i < MAXING; i++) {
            int px;
            if (!ing_on[i])
                continue;
            ing_x[i] += ((ing_belt[i] & 1) == 0) ?
                        belt_speed16() : -belt_speed16();
            px = ing_x[i] >> 4;
            if (px < -12 || px > 128) {         /* caiu da esteira */
                erase_ingredient(i);
                ing_on[i] = 0;
                ingredient_count--;
                if (ing_spoiled[i]) {
                    if (score >= 25) score -= 25;
                    else score = 0;
                    hud_dirty = 1;
                    set_msg("ESTRAGADO CAIU -25");
                }
                continue;
            }
            if (px != ing_px[i]) {              /* desenho incremental */
                erase_ingredient(i);
                if (px > -12 && px < 128)
                    draw_ingredient(px, belt_ing_y[ing_belt[i]],
                                    ing_type[i], ing_spoiled[i]);
                ing_px[i] = px;
            }
        }
    }
}

/* ---------------- acoes do cozinheiro ---------------- */

static void add_score(int pts)
{
    if (pts < 0 && score < (unsigned int)(-pts))
        score = 0;
    else
        score = (unsigned int)((int)score + pts);
    hud_dirty = 1;
    if ((int)score >= next_extra_life) {
        next_extra_life += 4000;
        if (lives < 3) {
            lives++;
            set_msg("FALTA EXTRA!");
            sfx_start(7);
        }
    }
}

static void deliver(int c)
{
    int tip = order_time[c] / 15;       /* gorjeta cai com o prazo */
    int pts = 100 + order_len[c] * 20 + tip;
    delivered++;
    add_score(pts);
    sfx_start(3);
    set_msg("PEDIDO PRONTO!");
    new_order(c);
    if (delivered % 4 == 0) {
        level++;
        hud_dirty = 1;
        sfx_start(7);
        set_msg("FASE NOVA - ESTEIRA RAPIDA");
    }
}

static void fire_action(void)
{
    int i, c, best;
    if (chef_row < NBELT) {             /* pegar da esteira */
        if (carrying >= 0) {
            sfx_start(4);
            set_msg("MAOS CHEIAS");
            return;
        }
        best = -1;
        for (i = 0; i < MAXING; i++) {
            int dx;
            if (!ing_on[i] || ing_belt[i] != chef_row)
                continue;
            dx = (ing_x[i] >> 4) - chef_x;
            if (dx < 0) dx = -dx;
            if (dx <= 10 && (best < 0 || dx < best)) {
                best = dx;
                c = i;
            }
        }
        if (best < 0) {
            sfx_start(4);
            return;
        }
        carrying = ing_type[c];
        carrying_spoiled = ing_spoiled[c];
        erase_ingredient(c);
        ing_on[c] = 0;
        ingredient_count--;
        grab_count++;
        sfx_start(1);
        for (i = 0; i < NCOUNTER; i++)
            counter_dirty[i] = 1;       /* setas de destino */
        return;
    }
    /* fileira dos balcoes */
    if (carrying < 0) {
        sfx_start(4);
        return;
    }
    if (chef_x > TRASH_X - 14) {        /* lixeira */
        trash_count++;
        if (carrying_spoiled) {
            add_score(5);
            set_msg("LIXO CERTO +5");
        } else {
            set_msg("JOGOU FORA");
        }
        carrying = -1;
        carrying_spoiled = 0;
        sfx_start(5);
        for (i = 0; i < NCOUNTER; i++)
            counter_dirty[i] = 1;
        return;
    }
    c = -1;
    for (i = 0; i < NCOUNTER; i++) {
        int dx = chef_x - counter_cx[i];
        if (dx < 0) dx = -dx;
        if (dx <= 16)
            c = i;
    }
    if (c < 0) {
        sfx_start(4);
        return;
    }
    if (carrying_spoiled) {
        sfx_start(4);
        set_msg("ESTRAGADO - LIXEIRA!");
        return;
    }
    if (recipe[c][order_built[c]] != carrying) {
        sfx_start(4);
        set_msg("ERRADO - OUTRO BALCAO");
        return;
    }
    order_built[c]++;
    place_count++;
    carrying = -1;
    add_score(10);
    sfx_start(2);
    counter_dirty[c] = 1;
    if (order_built[c] >= order_len[c])
        deliver(c);
    for (i = 0; i < NCOUNTER; i++)
        counter_dirty[i] = 1;
}

/* devolve 1 se o jogo acabou (faltas esgotadas) */
static int update_orders(int dt)
{
    int c;
    for (c = 0; c < NCOUNTER; c++) {
        order_time[c] -= dt;
        if ((frame_no & 15) == 0)
            counter_dirty[c] = 1;       /* barra/gorjeta e piscadas */
        if (order_time[c] <= 0) {
            expired_count++;
            lives--;
            hud_dirty = 1;
            sfx_start(6);
            set_msg("TEMPO ESGOTADO - FALTA");
            new_order(c);
            if (lives <= 0)
                return 1;
        }
    }
    return 0;
}

static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    int c, i;

    score = 0;
    lives = 3;
    level = 1;
    delivered = 0;
    grab_count = place_count = trash_count = expired_count = 0;
    carrying = -1;
    carrying_spoiled = 0;
    chef_x = 58;
    chef_row = 4;
    chef_y = row_y[4];
    ingredient_count = 0;
    spawn_timer = 10;
    row_cooldown = 0;
    next_extra_life = 4000;
    rng_state = (unsigned int)(ticks * 251U + 0xACE1U);
    if (!rng_state) rng_state = 0xACE1U;
    for (i = 0; i < MAXING; i++) {
        ing_on[i] = 0;
        ing_px[i] = -999;
    }
    for (c = 0; c < NCOUNTER; c++)
        new_order(c);
    set_msg("MONTE OS PEDIDOS!");
    draw_kitchen();
    for (i = 0; i < 6; i++)             /* esteiras ja comecam cheias */
        spawn_ingredient();

    for (;;) {
        int input, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;

        input = read_input();
        chef_erase();
        for (step = 0; step < dt; step++) {
            if (input & MOVE_LEFT)
                chef_x -= 2;
            if (input & MOVE_RIGHT)
                chef_x += 2;
            if (chef_x < 2) chef_x = 2;
            if (chef_x > 114) chef_x = 114;
            if (row_cooldown > 0)
                row_cooldown--;
            if (chef_y == row_y[chef_row] && row_cooldown == 0) {
                if ((input & MOVE_UP) && chef_row > 0) {
                    chef_row--;
                    row_cooldown = 7;
                } else if ((input & MOVE_DOWN) && chef_row < 4) {
                    chef_row++;
                    row_cooldown = 7;
                }
            }
            if (chef_y < row_y[chef_row]) {
                chef_y += 4;
                if (chef_y > row_y[chef_row])
                    chef_y = row_y[chef_row];
            } else if (chef_y > row_y[chef_row]) {
                chef_y -= 4;
                if (chef_y < row_y[chef_row])
                    chef_y = row_y[chef_row];
            }
        }
        if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE) &&
            chef_y == row_y[chef_row])
            fire_action();
        prev_input = input;

        update_ingredients(dt);
        if (update_orders(dt)) {
            /* fim: desenha o estado final antes de sair */
            for (c = 0; c < NCOUNTER; c++)
                if (counter_dirty[c])
                    draw_counter(c);
            if (hud_dirty)
                draw_hud(0);
            chef_save_under(chef_x, chef_y);
            draw_chef(chef_x, chef_y);
            return 0;
        }
        if (msg_timer > 0) {
            msg_timer -= dt;
            if (msg_timer <= 0) {
                msg_text = 0;
                msg_dirty = 1;
            }
        }
        for (c = 0; c < NCOUNTER; c++)
            if (counter_dirty[c])
                draw_counter(c);
        if (hud_dirty)
            draw_hud(0);
        if (msg_dirty)
            draw_msg();
        chef_save_under(chef_x, chef_y);
        draw_chef(chef_x, chef_y);
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */

static void draw_title(void)
{
    int c, i;
    score = 0; lives = 3; level = 1; delivered = 0;
    carrying = -1;
    rng_state = 0xACE1U;
    for (i = 0; i < MAXING; i++) {
        ing_on[i] = 0;
        ing_px[i] = -999;
    }
    ingredient_count = 0;
    for (c = 0; c < NCOUNTER; c++)
        new_order(c);
    msg_text = 0;
    draw_kitchen();
    /* ingredientes de vitrine nas esteiras */
    draw_ingredient(14, belt_ing_y[0], ING_BUNT, 0);
    draw_ingredient(52, belt_ing_y[0], ING_TOMATO, 0);
    draw_ingredient(92, belt_ing_y[0], ING_CHEESE, 0);
    draw_ingredient(30, belt_ing_y[1], ING_LETTUCE, 0);
    draw_ingredient(74, belt_ing_y[1], ING_MEAT, 0);
    draw_ingredient(104, belt_ing_y[1], ING_ONION, 1);
    chef_x = 58; chef_row = 4; chef_y = row_y[4];
    carrying = ING_BUNT;
    chef_save_under(chef_x, chef_y);
    draw_chef(chef_x, chef_y);
    carrying = -1;
    rect_fast(4, 62, 120, 52, COL_GREEN);
    rect_fast(6, 64, 116, 48, COL_BLUE);
    draw_text_c(68, "PRESSURE", COL_RED, 2);
    draw_text_c(66, "PRESSURE", COL_YELLOW, 2);
    draw_text_c(82, "COOKER", COL_RED, 2);
    draw_text_c(80, "COOKER", COL_YELLOW, 2);
    draw_text_c(96, "MC-1000", COL_GREEN, 1);
    draw_text_c(104, "MONTE O LANCHE DO PEDIDO", COL_YELLOW, 1);
    rect_fast(0, 174, 128, 18, COL_GREEN);
    draw_text_c(176, "O P LADOS  Q A FILEIRA", COL_BLUE, 1);
    draw_text_c(183, "MARCELO COELHO SILVA", COL_BLUE, 1);
    if (hi_score > 0) {
        draw_text(34, 158, "RECORDE", COL_GREEN, 1);
        draw_num(64, 158, hi_score, 5, COL_YELLOW);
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
            rect_fast(8, 160, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(161, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    sfx_start(8);
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 86, "PONTOS", COL_GREEN, 1);
    draw_num(58, 86, score, 5, COL_YELLOW);
    draw_text(30, 96, "ENTREGUES", COL_GREEN, 1);
    draw_num(70, 96, (unsigned int)delivered, 2, COL_YELLOW);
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
        sfx_tick(1);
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

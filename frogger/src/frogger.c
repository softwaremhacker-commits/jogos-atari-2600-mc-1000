/*
 * FROGGER MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do sapo que atravessa a rua e o
 * rio: 5 faixas de transito (carros e caminhoes em velocidades e
 * sentidos alternados), faixa central segura, rio com troncos e
 * tartarugas que carregam o sapo (um grupo mergulha - cair na
 * agua ou ser levado para fora da tela mata) e 5 casas no topo
 * para preencher, com mosca bonus e jacare ocasional numa casa.
 * Nenhum codigo, grafico ou som do cartucho original foi copiado;
 * desenhos e sons sao originais, feitos para o MC-1000.
 * Preparado pelo Dr. Marcelo Coelho Silva, advogado OAB-ES 28266.
 * Sequencia 02 do conjunto Jogos PC 6001 - MC 1000 (inspirado no
 * Frogger da Konami para o NEC PC-6001, de descricoes publicas).
 *
 * Motor reaproveitado dos portes anteriores (Freeway, H.E.R.O.,
 * Pitfall! MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB (16 bits: A = byte baixo, B = alto) e
 *    IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores):
 *    o jogo vive de distinguir de relance rio (azul), margens e
 *    faixa central (verde), pista (vermelho, zona de perigo) e
 *    veiculos/troncos (amarelo e cores variadas); em 2 cores o
 *    rio e a pista virariam a mesma mancha. CSS=0 da o verde do
 *    sapo e das margens e o azul do rio; o CSS=1 (buff/ciano/
 *    magenta/laranja) tiraria justamente essas duas cores.
 *  - Desenho incremental: a cena e desenhada uma vez; depois so
 *    a faixa que mudou (entidades andaram um pixel, sapo entrou
 *    ou pulou, tartaruga mergulhou) e repintada - nunca a tela
 *    toda a cada quadro. HUD e barra de tempo so quando mudam.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados). Sem isso Q geraria sobe+desce.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: quatro direcoes fazem o sapo pular uma casa/faixa.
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

/* Linhas do tabuleiro: 0 casas, 1-5 rio, 6 faixa central,
 * 7-11 pista, 12 margem de partida. Cada faixa tem 13 px. */
#define NROWS       13
#define LANE_H      13
#define BOARD_Y     10
#define ROW_HOME    0
#define ROW_MEDIAN  6
#define ROW_START   12
#define FROG_W      10
#define FROG_H      10
#define START_X     59
#define TIME_FRAMES (45 * 30)   /* 45 s por sapo, a ~30 fps */

#define KIND_LOG    0
#define KIND_TURTLE 1
#define KIND_DIVE   2           /* tartarugas que mergulham */
#define KIND_CAR    3
#define KIND_TRUCK  4

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);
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
    {'J', {3,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'W', {5,5,7,7,5}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}}, {':', {0,2,0,2,0}},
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

/* Bordas pendentes: a matriz e amostrada tambem entre as faixas
 * do redesenho e durante a espera do quadro, e o que foi apertado
 * (mesmo ja solto) fica guardado para o proximo loop consumir. */
int input_pending;
int pending_fire_joy;
int pending_fire_key;

static void sample_input(void)
{
    input_pending |= read_input();
    if (input_fire_joy)
        pending_fire_joy = 1;
    if (input_fire_key)
        pending_fire_key = 1;
}

int last_current_input;

static int consume_input(void)
{
    last_current_input = read_input();
    int input = last_current_input | input_pending;
    input_pending = 0;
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
        if ((guard & 127) == 0)
            sample_input();
        if (++guard > 20000U) {
            next_frame = ticks;
            break;
        }
    }
}


/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: respingo/queda.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */

/* ---------------- som (AY-3-8910), efeitos originais ----------
 * Canal A: efeitos tonais. Ruido no canal C: respingo/atropelo.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 pulo 2 casa 3 mosca 4 morte 5 respingo
                        6 fase completa 7 jacare 8 vida extra*/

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
    sfx_frames = (kind == 1) ? 6 : (kind == 2) ? 30 :
                 (kind == 3) ? 36 : (kind == 4) ? 36 :
                 (kind == 5) ? 24 : (kind == 6) ? 72 :
                 (kind == 7) ? 30 : 48;
}

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
    } else if (sfx_kind == 1) {                 /* pulo: "boing" curto */
        ay_tone(0, 140 + sfx_frames * 22, 9);
    } else if (sfx_kind == 2) {                 /* casa: arpejo sobe */
        ay_tone(0, 286 - ((30 - sfx_frames) / 6) * 36, 11);
    } else if (sfx_kind == 3) {                 /* mosca: zumbido agudo */
        ay_tone(0, 60 + ((sfx_frames >> 1) & 3) * 14, 10);
    } else if (sfx_kind == 4) {                 /* morte: desce + ruido */
        ay_tone(0, 120 + (36 - sfx_frames) * 16, 12);
        ay_noise(10, 8);
    } else if (sfx_kind == 5) {                 /* respingo */
        ay_noise(6, 12);
        ay_tone(0, 500, 5);
    } else if (sfx_kind == 6) {                 /* fase: fanfarra */
        ay_tone(0, 255 - ((72 - sfx_frames) / 12) * 30, 11);
    } else if (sfx_kind == 7) {                 /* jacare: mordida grave */
        ay_tone(0, 640 - ((30 - sfx_frames) & 8) * 30, 12);
        ay_noise(20, 7);
    } else {                                    /* vida extra */
        ay_tone(0, 191 - ((48 - sfx_frames) / 8) * 20, 11);
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) --- */
int frog_x;                 /* pixel do canto esquerdo do sapo */
int frog_x16;               /* idem em 1/16 de pixel (carregado) */
int frog_row;               /* 0 casas ... 12 partida */
unsigned int score;
int lives;
int level;
int homes_mask;             /* bit por casa preenchida */
int homes_filled;
int time_left;              /* quadros restantes do sapo */
int deaths;
int hops_count;
int frog_state;             /* 0 jogando 1 animacao de morte */
int fly_home;               /* casa da mosca, -1 = nenhuma */
int gator_home;             /* casa do jacare, -1 = nenhum */
int turtle_submerged;       /* grupos de tartaruga submersos */
int lane_off[NROWS];        /* deslocamento das faixas (1/16 px) */

static unsigned int hi_score;
static int facing;          /* 0 cima 1 baixo 2 esquerda 3 direita */
static int frame_no;
static int max_row;         /* linha mais alta deste sapo */
static int hop_t;           /* quadros restantes do pulo */
static int hop_from_x, hop_from_y;
static int death_t;
static int death_kind;      /* 0 atropelo 1 agua 2 jacare/parede */
static int fly_timer, gator_timer;
static int next_bonus_at;
static unsigned int rng_state;
static unsigned char lane_dirty[NROWS];
static int lane_drawn_off[NROWS];
static int hud_dirty, time_dirty;
static int title_mode;      /* desenhando faixas sob o titulo */
static int frog_drawn_on;
static int frog_box_x, frog_box_y;   /* caixa do sapo na tela */
static int frog_snap_x, frog_snap_row, frog_snap_hop;
static int frog_snap_state, frog_snap_facing;
static unsigned char prev_dive[NROWS];

/* ---------------- faixas --------------------------------------
 * kind, comprimento, quantidade, espacamento (ciclo =
 * quantidade*espacamento, sempre >= 160 para entrar/sair sem
 * salto), sentido e velocidade base em 1/16 px por quadro
 * (~30 fps). Rio em cima, pista embaixo, sentidos alternados. */
struct lane_def {
    unsigned char kind, len, count, spacing;
    signed char dir;
    unsigned char speed;
};
static const struct lane_def lanes[NROWS] = {
    {0, 0, 0, 0, 0, 0},                    /* 0 casas */
    {KIND_LOG,    44, 2, 80,  1, 10},      /* 1 rio: troncos longos */
    {KIND_DIVE,   24, 3, 56, -1,  8},      /* 2 rio: tartarugas que mergulham */
    {KIND_LOG,    32, 3, 56,  1, 13},      /* 3 rio: troncos medios, rapidos */
    {KIND_TURTLE, 24, 3, 56, -1, 11},      /* 4 rio: tartarugas */
    {KIND_LOG,    28, 3, 56,  1,  8},      /* 5 rio: troncos curtos */
    {0, 0, 0, 0, 0, 0},                    /* 6 faixa central segura */
    {KIND_TRUCK,  28, 2, 80, -1, 12},      /* 7 pista: caminhoes */
    {KIND_CAR,    14, 3, 56,  1, 16},      /* 8 pista: carros rapidos */
    {KIND_CAR,    14, 3, 56, -1,  9},      /* 9 pista: carros */
    {KIND_CAR,    16, 3, 56,  1, 11},      /* 10 pista: carros */
    {KIND_CAR,    14, 4, 42, -1,  7}       /* 11 pista: carros lentos */
    /* 12 margem de partida (sem faixa) */
};

static const unsigned char lane_cycles[NROWS] = {
    0, 160, 168, 168, 168, 168, 0, 160, 168, 168, 168, 168, 0
};

static int lane_cycle(int row)
{
    return lane_cycles[row];
}

static int lane_speed(int row)
{
    int s = lanes[row].speed + (level - 1) * 2;
    if (s > lanes[row].speed + 10)
        s = lanes[row].speed + 10;
    return s;
}

/* canto esquerdo (pixel) da primeira entidade; as seguintes
 * somam spacing, subtraindo o ciclo ao passar do fim (sem
 * divisao: lane_off e mantido dentro do ciclo) */
static int first_entity_x(int row)
{
    return (lane_off[row] >> 4) - 32;
}

/* estado de mergulho do grupo i: 0 superficie, 1 afundando,
 * 2 submerso (mata), 3 emergindo. Ciclo de 9 s desencontrado. */
static int dive_state(int row, int i)
{
    int phase;
    if (lanes[row].kind != KIND_DIVE)
        return 0;
    phase = ((frame_no / 30) + i * 3 + row) % 9;
    if (phase <= 4)
        return 0;
    if (phase == 5)
        return 1;
    if (phase <= 7)
        return 2;
    return 3;
}

static int home_x(int h)            /* canto esquerdo da casa h */
{
    return 9 + h * 24;
}

static int row_y(int row)
{
    return BOARD_Y + (row << 3) + (row << 2) + row;
}

/* ---------------- desenho -------------------------------------
 * Tudo com retangulos/plots originais. So a faixa suja e
 * repintada (fundo + entidades + sapo se estiver nela). */

static void draw_frog_at(int x, int y, int big)
{
    int w = big ? 12 : FROG_W;
    int h = big ? 12 : FROG_H;
    int ex = x + 1, ey = y + 1;             /* olhos */
    if (facing == 1) ey = y + h - 4;
    if (facing == 2) { ex = x; ey = y + 3; }
    if (facing == 3) { ex = x + w - 4; ey = y + 3; }
    /* pernas abertas dos lados */
    rect_fast(x - 1, y + 1, 3, h - 2, COL_GREEN);
    rect_fast(x + w - 2, y + 1, 3, h - 2, COL_GREEN);
    /* corpo verde com contorno amarelo (le na margem verde e
     * no tronco amarelo) e barriga amarela */
    rect_fast(x, y, w, h, COL_YELLOW);
    rect_fast(x + 1, y + 1, w - 2, h - 2, COL_GREEN);
    rect_fast(x + 3, y + 4, w - 6, h - 7, COL_YELLOW);
    /* olhos amarelos com pupila vermelha */
    if (facing == 2 || facing == 3) {
        rect_fast(ex, ey, 3, 3, COL_YELLOW);
        plot(ex + 1, ey + 1, COL_RED);
        rect_fast(ex, ey + 4, 3, 3, COL_YELLOW);
        plot(ex + 1, ey + 5, COL_RED);
    } else {
        rect_fast(ex, ey, 3, 3, COL_YELLOW);
        plot(ex + 1, ey + 1, COL_RED);
        rect_fast(ex + w - 5, ey, 3, 3, COL_YELLOW);
        plot(ex + w - 4, ey + 1, COL_RED);
    }
}

static void draw_car(int x, int y, int len, int row, int i)
{
    static const unsigned char car_col[3] = {
        COL_YELLOW, COL_GREEN, COL_BLUE
    };
    unsigned char c = car_col[(row + i) % 3];
    int dir = lanes[row].dir;
    rect_fast(x, y + 3, len, 7, c);                 /* carroceria */
    rect_fast(x + (dir > 0 ? len - 9 : 3), y + 1, 6, 3, COL_YELLOW);
}

static void draw_truck(int x, int y, int len, int row, int i)
{
    int dir = lanes[row].dir;
    int cab_x = dir > 0 ? x + len - 8 : x;
    int box_x = dir > 0 ? x : x + 8;
    rect_fast(box_x, y + 1, len - 8, 9, COL_YELLOW);    /* bau */
    rect_fast(cab_x, y + 3, 8, 7, (row + i) & 1 ? COL_GREEN : COL_BLUE);
}

static void draw_log(int x, int y, int len)
{
    rect_fast(x, y + 2, len, 9, COL_YELLOW);
    rect_fast(x + 3, y + 6, len - 6, 1, COL_RED);       /* casca */
}

static void draw_turtles(int x, int y, int row, int i)
{
    int st = dive_state(row, i);
    int t, tx, ty;
    if (st == 2) {                      /* submersas: so ondulacao */
        for (t = 0; t < 3; t++) {
            tx = x + t * 8;
            rect_fast(tx + 1, y + 6, 5, 1, COL_YELLOW);
            rect_fast(tx + 2, y + 8, 3, 1, COL_GREEN);
        }
        return;
    }
    ty = y + (st == 0 ? 2 : 5);         /* afundando/emergindo: baixas */
    rect_fast(x, ty, 24, 8, COL_GREEN);                 /* cascos */
    for (t = 0; t < 3; t++)
        rect_fast(x + t * 8 + 2, ty + 1, 4, 5, COL_YELLOW);
}

static void draw_home_slot(int h)
{
    int x = home_x(h);
    int y = row_y(ROW_HOME);
    rect_fast(x, y + 1, 14, 11, COL_BLUE);              /* reentrancia */
    rect_fast(x, y + 1, 14, 1, COL_YELLOW);
    if (homes_mask & (1 << h)) {                        /* sapo em casa */
        rect_fast(x + 3, y + 3, 8, 7, COL_YELLOW);
        rect_fast(x + 4, y + 4, 6, 5, COL_GREEN);
        plot(x + 5, y + 5, COL_RED);
        plot(x + 8, y + 5, COL_RED);
    } else if (gator_home == h) {                       /* jacare */
        rect_fast(x + 1, y + 4, 12, 5, COL_GREEN);
        rect_fast(x + 9, y + 5, 4, 2, COL_RED);         /* boca aberta */
        plot(x + 4, y + 3, COL_YELLOW);
        plot(x + 6, y + 3, COL_YELLOW);
        plot(x + 2, y + 6, COL_YELLOW);
    } else if (fly_home == h) {                         /* mosca bonus */
        rect_fast(x + 5, y + 5, 4, 3, COL_RED);
        rect_fast(x + 3, y + 3, 3, 2, COL_YELLOW);      /* asas */
        rect_fast(x + 8, y + 3, 3, 2, COL_YELLOW);
        plot(x + 6, y + 6, COL_YELLOW);
    }
}

static void draw_lane_bg(int row)
{
    int y = row_y(row);
    int i;
    if (row == ROW_HOME || row == ROW_MEDIAN || row == ROW_START) {
        rect_fast(0, y, 128, LANE_H, COL_GREEN);
        for (i = 0; i < 10; i++)                        /* tufos de grama */
            plot((i * 13 + row * 7) % 128, y + 2 + (i % 3) * 4,
                 COL_YELLOW);
        if (row == ROW_HOME) {
            for (i = 0; i < 5; i++)
                draw_home_slot(i);
        }
        if (row == ROW_MEDIAN) {
            for (i = 0; i < 8; i++)                     /* flores */
                plot(8 + i * 16, y + 6, COL_RED);
        }
    } else if (row < ROW_MEDIAN) {                      /* rio */
        rect_fast(0, y, 128, LANE_H, COL_BLUE);
    } else {                                            /* pista */
        rect_fast(0, y, 128, LANE_H, COL_RED);
        for (i = 0; i < 8; i++)                         /* faixa tracejada */
            rect_fast(i * 16 + (row & 1) * 8, y, 8, 1, COL_YELLOW);
    }
}

static void draw_frog(void)
{
    int x = frog_x, y = row_y(frog_row) + 1;
    frog_drawn_on = 1;
    frog_snap_x = frog_x;
    frog_snap_row = frog_row;
    frog_snap_hop = hop_t;
    frog_snap_state = frog_state;
    frog_snap_facing = facing;
    frog_box_x = x - 2;
    frog_box_y = y - 1;
    if (frog_state == 1) {              /* morte: X ou respingo */
        if (death_kind == 1) {
            rect_fast(x, y + 4, 10, 2, COL_YELLOW);
            rect_fast(x + 2, y + 2, 6, 1, COL_YELLOW);
            rect_fast(x + 3, y + 7, 4, 1, COL_GREEN);
        } else {
            int i;
            for (i = 0; i < 9; i++) {
                plot(x + i, y + i, COL_YELLOW);
                plot(x + 8 - i, y + i, COL_YELLOW);
            }
        }
        return;
    }
    if (hop_t > 0) {                    /* interpola o pulo */
        int t = 4 - hop_t;              /* 0..3 */
        x = hop_from_x + (frog_x - hop_from_x) * t / 4;
        y = hop_from_y + (y - hop_from_y) * t / 4;
        frog_box_x = x - 2;
        frog_box_y = y - 2;
        draw_frog_at(x - 1, y - 1, 1);
    } else {
        frog_box_x = x - 2;
        frog_box_y = y - 1;
        draw_frog_at(x, y, 0);
    }
}

static unsigned char lane_bg_color(int row)
{
    if (row == ROW_HOME || row == ROW_MEDIAN || row == ROW_START)
        return COL_GREEN;
    return row < ROW_MEDIAN ? COL_BLUE : COL_RED;
}

static void draw_entities(int row)
{
    int y = row_y(row);
    int i, x = first_entity_x(row);
    int wrap_x = lane_cycle(row) - 32;
    for (i = 0; i < lanes[row].count; i++, x += lanes[row].spacing) {
        if (x >= wrap_x)
            x -= lane_cycle(row);
        if (x + lanes[row].len < 0 || x >= 128)
            continue;
        switch (lanes[row].kind) {
        case KIND_LOG:   draw_log(x, y, lanes[row].len); break;
        case KIND_CAR:   draw_car(x, y, lanes[row].len, row, i); break;
        case KIND_TRUCK: draw_truck(x, y, lanes[row].len, row, i); break;
        default:         draw_turtles(x, y, row, i); break;
        }
    }
}

/* cena completa: uma vez por partida/fase/titulo */
static void draw_scene(void)
{
    int r;
    frog_drawn_on = 0;
    for (r = 0; r < NROWS; r++) {
        draw_lane_bg(r);
        if (lanes[r].count)
            draw_entities(r);
        lane_dirty[r] = 0;
        lane_drawn_off[r] = lane_off[r] >> 4;
    }
    if (!title_mode)
        draw_frog();
}

/* Repinta so o que mudou numa faixa. Movimento comum: desenha as
 * entidades na posicao nova e apaga so a faixa exposta atras de
 * cada uma (como no Freeway). lane_dirty=2 (sapo apagado por cima,
 * mergulho de tartaruga): apaga as caixas antigas inteiras. */
static void redraw_lane(int row)
{
    int y = row_y(row);
    int i, x, dx;
    if (!lanes[row].count) {
        draw_lane_bg(row);
    } else {
        dx = (lane_off[row] >> 4) - lane_drawn_off[row];
        if (dx > lane_cycle(row) / 2)
            dx -= lane_cycle(row);
        if (dx < -lane_cycle(row) / 2)
            dx += lane_cycle(row);
        if (lane_dirty[row] == 1 && dx != 0 && dx <= 8 && dx >= -8) {
            draw_entities(row);
            x = first_entity_x(row);
            for (i = 0; i < lanes[row].count;
                 i++, x += lanes[row].spacing) {
                int nx = x;
                if (nx >= lane_cycle(row) - 32)
                    nx -= lane_cycle(row);
                if (dx > 0)
                    rect_fast(nx - dx, y + 1, dx, LANE_H - 1,
                              lane_bg_color(row));
                else
                    rect_fast(nx + lanes[row].len, y + 1, -dx,
                              LANE_H - 1, lane_bg_color(row));
            }
        } else {
            x = lane_drawn_off[row] - 32;
            for (i = 0; i < lanes[row].count;
                 i++, x += lanes[row].spacing) {
                int ox = x;
                if (ox >= lane_cycle(row) - 32)
                    ox -= lane_cycle(row);
                if (ox + lanes[row].len >= 0 && ox < 128)
                    rect_fast(ox, y + 1, lanes[row].len, LANE_H - 1,
                              lane_bg_color(row));
            }
            draw_entities(row);
        }
    }
    lane_dirty[row] = 0;
    lane_drawn_off[row] = lane_off[row] >> 4;
}

/* apaga a caixa do sapo em tiras por faixa e marca as faixas
 * atingidas para repintar entidades/decoracao por cima */
static void erase_frog(void)
{
    int r, y0, y1;
    if (!frog_drawn_on)
        return;
    frog_drawn_on = 0;
    for (r = 0; r < NROWS; r++) {
        y0 = row_y(r);
        y1 = y0 + LANE_H;
        if (frog_box_y + 14 <= y0 || frog_box_y >= y1)
            continue;
        if (frog_box_y > y0)
            y0 = frog_box_y;
        if (frog_box_y + 14 < y1)
            y1 = frog_box_y + 14;
        rect_fast(frog_box_x, y0, 16, y1 - y0, lane_bg_color(r));
        lane_dirty[r] = 2;
    }
}

static void refresh_screen(void)
{
    int r, frog_redraw = 0;
    if (!title_mode && frog_drawn_on &&
        (frog_snap_x != frog_x || frog_snap_row != frog_row ||
         frog_snap_hop != hop_t || frog_snap_state != frog_state ||
         frog_snap_facing != facing || lane_dirty[frog_row]))
        frog_redraw = 1;
    if (frog_redraw)
        erase_frog();
    for (r = 0; r < NROWS; r++) {
        if (lane_dirty[r])
            redraw_lane(r);
        sample_input();
    }
    if (!title_mode && (frog_redraw || !frog_drawn_on))
        draw_frog();
}

static void draw_hud(void)
{
    int i;
    rect_fast(0, 0, 128, BOARD_Y, COL_GREEN);
    draw_text(2, 2, "PONTOS", COL_YELLOW, 1);
    draw_num(28, 2, score, 5, COL_YELLOW);
    draw_text(56, 2, "FASE", COL_YELLOW, 1);
    draw_num(74, 2, (unsigned int)level, 2, COL_YELLOW);
    draw_text(88, 2, "VIDAS", COL_YELLOW, 1);
    for (i = 0; i < lives && i < 5; i++) {
        rect_fast(110 + i * 4, 2, 3, 5, COL_YELLOW);
        plot(111 + i * 4, 3, COL_RED);
    }
    hud_dirty = 0;
}

static void draw_bottom(void)
{
    rect_fast(0, 179, 128, 13, COL_BLUE);
    draw_text(2, 183, "TEMPO", COL_YELLOW, 1);
    rect_fast(26, 182, 98, 7, COL_YELLOW);
}

static void draw_time_bar(void)
{
    int w = time_left / 14;             /* sem estourar int 16 bits */
    if (w > 96)
        w = 96;
    unsigned char c = time_left > TIME_FRAMES / 2 ? COL_GREEN :
                      time_left > TIME_FRAMES / 5 ? COL_YELLOW : COL_RED;
    rect_fast(27, 183, 96, 5, COL_BLUE);
    if (w > 0)
        rect_fast(27, 183, w, 5, c);
    time_dirty = 0;
}

static void mirror_score(void);

/* ---------------- jogo ---------------------------------------- */

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 = (unsigned char)(score & 0xFF);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)((score >> 8) & 0xFF);
}

static unsigned int rng_next(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static void add_score(int points)
{
    score += (unsigned int)points;
    hud_dirty = 1;
    mirror_score();
    if (score >= (unsigned int)next_bonus_at) {
        next_bonus_at += 5000;
        if (lives < 5)
            lives++;
        sfx_start(8);
    }
}

static void reset_frog(void)
{
    frog_x16 = START_X * 16;
    frog_x = START_X;
    frog_row = ROW_START;
    facing = 0;
    hop_t = 0;
    frog_state = 0;
    max_row = ROW_START;
    time_left = TIME_FRAMES;
    lane_dirty[ROW_START] = 1;
    time_dirty = 1;
    hud_dirty = 1;
}

static void reset_level(int keep_homes)
{
    int r;
    if (!keep_homes) {
        homes_mask = 0;
        homes_filled = 0;
        fly_home = -1;
        gator_home = -1;
        fly_timer = 30 * 8;
        gator_timer = 30 * 14;
    }
    for (r = 0; r < NROWS; r++) {
        if (lanes[r].count)
            lane_off[r] = ((r * 53 + level * 29) % lane_cycle(r)) * 16;
        lane_dirty[r] = 1;
    }
    reset_frog();
}

static void start_death(int kind)
{
    if (frog_state == 1)
        return;
    frog_state = 1;
    death_kind = kind;
    death_t = 36;
    deaths++;
    lane_dirty[frog_row] = 1;
    sfx_start(kind == 1 ? 5 : kind == 2 ? 7 : 4);
}

/* plataforma sob o sapo na faixa do rio? */
static int river_support(int row)
{
    int cx = frog_x + FROG_W / 2;
    int i, x = first_entity_x(row);
    int wrap_x = lane_cycle(row) - 32;
    for (i = 0; i < lanes[row].count; i++, x += lanes[row].spacing) {
        if (x >= wrap_x)
            x -= lane_cycle(row);
        if (dive_state(row, i) == 2)
            continue;
        if (cx >= x + 1 && cx <= x + lanes[row].len - 2)
            return 1;
    }
    return 0;
}

static int road_hit(int row)
{
    int i, x = first_entity_x(row);
    int wrap_x = lane_cycle(row) - 32;
    for (i = 0; i < lanes[row].count; i++, x += lanes[row].spacing) {
        if (x >= wrap_x)
            x -= lane_cycle(row);
        if (frog_x + FROG_W - 2 > x + 1 &&
            frog_x + 2 < x + lanes[row].len - 1)
            return 1;
    }
    return 0;
}

static void home_reached(int h)
{
    int bonus = time_left / 30 * 2;     /* bonus de tempo */
    homes_mask |= (1 << h);
    homes_filled++;
    if (fly_home == h) {
        bonus += 200;
        fly_home = -1;
        sfx_start(3);
    } else {
        sfx_start(2);
    }
    if (gator_home == h)
        gator_home = -1;
    add_score(50 + bonus);
    lane_dirty[ROW_HOME] = 1;
    if (homes_filled >= 5) {            /* fase completa */
        add_score(1000);
        level++;
        sfx_start(6);
        reset_level(0);
        draw_scene();
        draw_hud();
        draw_time_bar();
    } else {
        reset_frog();
    }
}

static void try_hop(int dir)
{
    int nx = frog_x, nrow = frog_row;
    hop_from_x = frog_x;
    hop_from_y = row_y(frog_row) + 1;
    if (dir == MOVE_UP) {
        facing = 0;
        nrow--;
    } else if (dir == MOVE_DOWN) {
        facing = 1;
        nrow++;
    } else if (dir == MOVE_LEFT) {
        facing = 2;
        nx -= 8;
    } else {
        facing = 3;
        nx += 8;
    }
    if (nrow < ROW_HOME || nrow > ROW_START)
        return;
    if (nx < 0)
        nx = 0;
    if (nx > 128 - FROG_W)
        nx = 128 - FROG_W;
    if (nx == frog_x && nrow == frog_row)
        return;
    lane_dirty[frog_row] = 1;
    frog_x = nx;
    frog_x16 = nx * 16;
    frog_row = nrow;
    hop_t = 4;
    hops_count++;
    lane_dirty[frog_row] = 1;
    sfx_start(1);
    if (frog_row < max_row) {           /* avanco pontua */
        max_row = frog_row;
        if (frog_row > ROW_HOME)
            add_score(10);
    }
    if (frog_row == ROW_HOME) {         /* chegou as casas */
        int cx = frog_x + FROG_W / 2;
        int h;
        for (h = 0; h < 5; h++) {
            if (cx >= home_x(h) && cx < home_x(h) + 14) {
                if (homes_mask & (1 << h)) {
                    start_death(2);     /* casa ocupada */
                } else if (gator_home == h) {
                    start_death(2);     /* jacare na casa */
                } else {
                    home_reached(h);
                }
                return;
            }
        }
        start_death(2);                 /* bateu na margem entre casas */
    }
}

static void update_entities(int dt)
{
    int r;
    turtle_submerged = 0;
    for (r = 0; r < NROWS; r++) {
        int cycle16, before;
        if (!lanes[r].count)
            continue;
        before = lane_off[r] >> 4;
        lane_off[r] += lanes[r].dir * lane_speed(r) * dt;
        cycle16 = lane_cycle(r) << 4;
        if (lane_off[r] >= cycle16)
            lane_off[r] -= cycle16;
        if (lane_off[r] < 0)
            lane_off[r] += cycle16;
        if ((lane_off[r] >> 4) != before)
            lane_dirty[r] = 1;
        if (lanes[r].kind == KIND_DIVE) {
            int i, packed = 0;
            for (i = 0; i < lanes[r].count; i++) {
                int st = dive_state(r, i);
                packed |= st << (i * 2);
                if (st == 2)
                    turtle_submerged++;
            }
            if (packed != prev_dive[r]) {
                prev_dive[r] = (unsigned char)packed;
                lane_dirty[r] = 2;      /* redesenho completo */
            }
        }
    }
}

static void update_bonus(int dt)
{
    int h, tries;
    if (fly_home >= 0) {
        fly_timer -= dt;
        if ((frame_no & 7) == 0)
            lane_dirty[ROW_HOME] = 1;   /* mosca tremula */
        if (fly_timer <= 0) {
            fly_home = -1;
            fly_timer = 30 * (8 + (rng_next() & 7));
            lane_dirty[ROW_HOME] = 1;
        }
    } else {
        fly_timer -= dt;
        if (fly_timer <= 0) {
            fly_timer = 30 * 8;
            for (tries = 0; tries < 5; tries++) {
                h = rng_next() % 5;
                if (!(homes_mask & (1 << h)) && gator_home != h) {
                    fly_home = h;
                    fly_timer = 30 * 8;
                    lane_dirty[ROW_HOME] = 1;
                    break;
                }
            }
        }
    }
    if (gator_home >= 0) {
        gator_timer -= dt;
        if (gator_timer <= 0) {
            gator_home = -1;
            gator_timer = 30 * (16 + (rng_next() & 15)) -
                          (level - 1) * 60;
            if (gator_timer < 30 * 8)
                gator_timer = 30 * 8;
            lane_dirty[ROW_HOME] = 1;
        }
    } else {
        gator_timer -= dt;
        if (gator_timer <= 0) {
            gator_timer = 30 * 12;
            for (tries = 0; tries < 5; tries++) {
                h = rng_next() % 5;
                if (!(homes_mask & (1 << h)) && fly_home != h) {
                    gator_home = h;
                    gator_timer = 30 * 6;
                    lane_dirty[ROW_HOME] = 1;
                    sfx_start(7);
                    break;
                }
            }
        }
    }
}

static int play_game(void)
{
    unsigned int last_ticks = ticks;
    int prev_input = 0xFFFF;
    int held_frames = 0;
    int r;

    score = 0;
    lives = 3;
    level = 1;
    deaths = 0;
    hops_count = 0;
    next_bonus_at = 5000;
    rng_state = (unsigned int)(ticks * 25173U) | 1;
    title_mode = 0;
    reset_level(0);
    mirror_score();
    draw_scene();
    draw_hud();
    draw_bottom();
    draw_time_bar();

    for (;;) {
        unsigned int now = ticks;
        int dt = (int)((now - last_ticks) / 12U);
        int input;
        last_ticks = now;
        if (dt < 1)
            dt = 1;
        if (dt > 5)
            dt = 5;
        frame_no += dt;
        input = consume_input();

        update_entities(dt);
        update_bonus(dt);

        if (frog_state == 1) {          /* animacao de morte */
            death_t -= dt;
            if (death_t <= 0) {
                lives--;
                hud_dirty = 1;
                if (lives <= 0)
                    return 0;
                reset_frog();
            }
        } else {
            int dir = 0;
            int edge = input & ~prev_input;
            if (edge & MOVE_UP) dir = MOVE_UP;
            else if (edge & MOVE_DOWN) dir = MOVE_DOWN;
            else if (edge & MOVE_LEFT) dir = MOVE_LEFT;
            else if (edge & MOVE_RIGHT) dir = MOVE_RIGHT;
            if (last_current_input &
                (MOVE_UP | MOVE_DOWN | MOVE_LEFT | MOVE_RIGHT))
                held_frames += dt;
            else
                held_frames = 0;
            if (!dir && held_frames > 18) {     /* segurar repete */
                held_frames = 9;
                if (input & MOVE_UP) dir = MOVE_UP;
                else if (input & MOVE_DOWN) dir = MOVE_DOWN;
                else if (input & MOVE_LEFT) dir = MOVE_LEFT;
                else if (input & MOVE_RIGHT) dir = MOVE_RIGHT;
            }
            if (dir && hop_t <= 0)
                try_hop(dir);
            if (hop_t > 0) {
                hop_t -= dt;
                lane_dirty[frog_row] = 1;
                if (hop_t < 0)
                    hop_t = 0;
            } else if (frog_row >= 1 && frog_row < ROW_MEDIAN) {
                /* rio: precisa de tronco/tartaruga e e carregado */
                if (!river_support(frog_row)) {
                    start_death(1);
                } else {
                    frog_x16 += lanes[frog_row].dir *
                                lane_speed(frog_row) * dt;
                    frog_x = frog_x16 >> 4;
                    lane_dirty[frog_row] = 1;
                    if (frog_x + FROG_W / 2 < 0 ||
                        frog_x + FROG_W / 2 >= 128)
                        start_death(1);         /* levado para fora */
                }
            } else if (frog_row > ROW_MEDIAN && frog_row < ROW_START) {
                if (road_hit(frog_row))
                    start_death(0);
            }
            if (frog_state == 0) {
                time_left -= dt;
                if ((frame_no & 7) == 0)
                    time_dirty = 1;
                if (time_left <= 0) {
                    time_left = 0;
                    start_death(0);
                }
            }
        }
        prev_input = input;

        (void)r;
        refresh_screen();
        if (hud_dirty)
            draw_hud();
        if (time_dirty)
            draw_time_bar();
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo ------------------------ */

static void draw_title(void)
{
    title_mode = 1;
    level = 1;
    homes_mask = 0;
    homes_filled = 0;
    fly_home = 2;
    gator_home = 4;
    score = 0;
    lives = 3;
    time_left = TIME_FRAMES;
    reset_level(1);
    fly_home = 2;                       /* vitrine: mosca e jacare */
    gator_home = 4;
    draw_scene();
    draw_hud();
    draw_bottom();
    draw_time_bar();
    rect_fast(0, 48, 128, 84, COL_BLUE);
    rect_fast(0, 48, 128, 2, COL_YELLOW);
    rect_fast(0, 130, 128, 2, COL_YELLOW);
    draw_text_c(56, "FROGGER", COL_RED, 3);
    draw_text_c(54, "FROGGER", COL_YELLOW, 3);
    draw_text_c(74, "MC-1000", COL_GREEN, 2);
    draw_text_c(88, "ATRAVESSE A RUA E O RIO", COL_YELLOW, 1);
    draw_text_c(95, "5 CASAS - MOSCA E BONUS", COL_GREEN, 1);
    draw_text_c(102, "CUIDADO COM O JACARE", COL_GREEN, 1);
    draw_text_c(109, "O P LADOS  Q SOBE  A DESCE", COL_YELLOW, 1);
    draw_text_c(116, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(34, 123, "RECORDE", COL_YELLOW, 1);
        draw_num(66, 123, hi_score, 5, COL_YELLOW);
    }
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    unsigned int last_ticks = ticks;
    draw_title();
    for (;;) {
        unsigned int now = ticks;
        int dt = (int)((now - last_ticks) / 12U);
        int r;
        last_ticks = now;
        if (dt < 1)
            dt = 1;
        if (dt > 5)
            dt = 5;
        frame_no += dt;
        input = consume_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode =
                (input_fire_joy || pending_fire_joy) &&
                !(input_fire_key || pending_fire_key);
            pending_fire_joy = 0;
            pending_fire_key = 0;
            title_mode = 0;
            return;
        }
        prev = input;
        update_entities(dt);
        for (r = 0; r < NROWS; r++) {
            int y = row_y(r);
            if (y + LANE_H <= 48 || y >= 132) {
                if (lane_dirty[r])
                    redraw_lane(r);
            } else {
                lane_dirty[r] = 0;      /* sob a faixa do titulo */
                lane_drawn_off[r] = lane_off[r] >> 4;
            }
            sample_input();
        }
        if ((frame_no & 15) == 0) {
            rect_fast(8, 168, 112, 7, COL_GREEN);
            if ((frame_no >> 4) & 1)
                draw_text_c(169, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
        sfx_tick(dt);
        frame_wait();
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 58, 100, 76, COL_GREEN);
    rect_fast(16, 60, 96, 72, COL_BLUE);
    draw_text_c(70, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(68, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(34, 90, "PONTOS", COL_GREEN, 1);
    draw_num(62, 90, score, 5, COL_YELLOW);
    draw_text(34, 100, "FASE", COL_GREEN, 1);
    draw_num(54, 100, (unsigned int)level, 2, COL_YELLOW);
    draw_text(34, 110, "RECORDE", COL_GREEN, 1);
    draw_num(66, 110, hi_score, 5, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(120, "NOVO RECORDE!", COL_RED, 1);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_no++;
        frame_wait();
    }
}

/* ---------------- modo de jogo e partida ---------------------- */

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
        sound_off();
        game_over_screen();
    }
    return 0;
}

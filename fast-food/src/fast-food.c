/*
 * FAST FOOD MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da boca gigante: comidas voam
 * da direita em varias alturas e o jogador move a boca para
 * engoli-las com a boca aberta; de boca fechada, a comida rebate
 * nos labios. Os picles roxos sao venenosos: cada um engolido
 * enche um segmento do medidor de indigestao (BURP) e o sexto
 * encerra o jogo. Nenhum codigo, grafico ou som do cartucho
 * original foi copiado; desenhos e sons sao originais, feitos
 * para o hardware do MC-1000. Conjunto MC 1000 Software, pedido
 * de Marcelo Coelho Silva em 2026-12-18.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Kaboom! MC-1000):
 *  - Modo de jogo do MC-1000 (regra do Marcelo): fita principal
 *    com -subtype=gaming (TLOAD, origem 0x0100, entrada 0x0200),
 *    pagina de variaveis 0x0100-0x01FF reinicializada na partida
 *    (musica/shape desligados com 0xFF, MC_JOB/MC_JOBM = RET,
 *    placar espelhado em MC_SCOREA/MC_SCOREB) e IRQ da ROM NAO
 *    encadeada. IRQ propria de 368 Hz so contando ticks.
 *  - AY-3-8910 direto (0x20 endereco, 0x40 leitura, 0x60
 *    escrita), reg7 reescrito a cada varredura da matriz
 *    (IOA saida = seletor de linha, IOB entrada = dados, tons
 *    e ruido preservados no mesmo valor do mixer).
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o
 *    modo: fogo do joystick = modo joystick; M/espaco = modo
 *    teclado (Q/A sobe/desce, O/P lados). No modo joystick
 *    O/P/M/espaco sao ignorados durante a partida (a tecla Q,
 *    que no teclado sobe, no joystick e o bit de descer).
 *  - Desenho incremental: cenario desenhado uma vez; a cada
 *    quadro so os retangulos das entidades que mudaram (boca e
 *    comidas) sao apagados com a cor do fundo e redesenhados.
 *  - Temporizacao compensada por dt (passos de ~1/30 s).
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, 2 bits por pixel,
 * VRAM direta em 0x8000 (32 bytes por linha, 6 KB). Porta
 * 0x80 = 0x9A: bit7 A/G=1 (grafico), bit6 A/S=0, bit5 INT/EXT=0,
 * bits4-2 GM2/GM1/GM0=110 (CG6), bit1 CSS=1, bit0=0 (acesso da
 * CPU a VRAM, como nos portes testados no aparelho).
 * CG6 e o modo certo aqui (e nao o RG6/HGR de 256x192 em
 * 2 cores): o jogo se le pela cor - o picles venenoso tem de se
 * distinguir da comida boa de relance, e em 2 cores ele seria so
 * mais um vulto; nao ha mira nem trajetoria fina que peca os 256
 * pixels horizontais, e a boca grande com comidas de 15 pixels
 * cabe folgada nas 128 colunas. CSS=1 (buff, ciano, magenta,
 * laranja) foi escolhido deliberadamente: magenta e o roxo do
 * picles (e o interior da boca), laranja sao os labios e as
 * comidas quentes, ciano e o fundo da lanchonete e buff sao os
 * dentes, o queijo e os textos. O CSS=0 (verde, amarelo, azul,
 * vermelho) foi descartado: nao tem roxo para o picles.
 *
 * Controles: Q/A ou joystick sobe/desce a boca, O/P ou
 * joystick move um pouco para os lados. A boca abre e fecha
 * sozinha, cada vez mais rapido conforme a fase.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

#define COL_BUFF    0
#define COL_CYAN    1
#define COL_MAGENTA 2
#define COL_ORANGE  3
#define COL_BG      COL_CYAN

#define SCR_W       128
#define HUD_H       14
#define FLOOR_Y     184
#define MOUTH_W     32
#define MOUTH_H     28
#define MAX_FOODS   8
#define FOOD_W      15
#define FOOD_H      11
#define TYPE_PICKLE 6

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
    {'M', {5,7,5,5,5}}, {'N', {5,6,7,3,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'W', {5,5,7,7,5}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}},
    {'+', {0,2,7,2,0}}, {'-', {0,0,7,0,0}}, {'.', {0,0,0,0,2}},
    {'!', {2,2,2,0,2}}, {':', {0,2,0,2,0}}, {'/', {1,1,2,4,4}},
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

static void draw_num(int x, int y, long value, int digits, unsigned char c)
{
    char buf[10];
    int i;
    if (value < 0) value = 0;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + (int)(value % 10));
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}



static void clear_screen(void)
{
    memset((void *)0x8000, 0x55, 6144);   /* tudo ciano (cor 1) */
}

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: arrotos. Mixer 0x5C:
 * IOA saida (bit6=1), IOB entrada (bit7=0), tons A/B ligados,
 * tom C desligado, ruido so no C. A varredura da matriz
 * reescreve este mesmo valor no reg7, entao som e entrada nao
 * brigam. Sons originais. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 engole 2 rebate 3 picles/arroto
                           4 fase completa 5 fim de jogo */
static int sfx_pitch;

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
    ay_tone(1, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 8 : (kind == 2) ? 10 :
                 (kind == 3) ? 18 : (kind == 4) ? 36 : 60;
}

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0) {
        ay_noise(16, 0);
        return;
    }
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
    } else if (sfx_kind == 1) {          /* engole: gulp descendo */
        ay_tone(0, sfx_pitch + (8 - sfx_frames) * 28, 11);
        ay_noise(16, 0);
    } else if (sfx_kind == 2) {          /* rebate: boing subindo */
        ay_tone(0, 420 - (10 - sfx_frames) * 26, 10);
        ay_noise(16, 0);
    } else if (sfx_kind == 3) {          /* picles: arroto curto */
        ay_tone(0, 190 + (18 - sfx_frames) * 9, 10);
        ay_noise(9, 11);
    } else if (sfx_kind == 4) {          /* fase completa */
        static const int notes_fase[4] = { 191, 152, 127, 95 };
        ay_tone(0, notes_fase[(36 - sfx_frames) / 9], 11);
        ay_noise(16, 0);
    } else {                             /* fim: o arroto final */
        ay_tone(0, 150 + (60 - sfx_frames) * 5, 12);
        ay_noise(12, 13);
    }
}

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
static int input_dir_joy;   /* esquerda/direita da linha Y1 */

static int read_input(void)
{
    int input = 0;
    unsigned char y1 = scan_line(0xFD);
    if (y1 & 0x02) input |= MOVE_UP;      /* joystick sobe ou I */
    if (y1 & 0x04)                        /* Q = desce do joystick */
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;    /* A */
    input_dir_joy = 0;
    if (y1 & 0x08) input_dir_joy |= MOVE_LEFT;   /* joy esq ou Y */
    if (y1 & 0x10) input_dir_joy |= MOVE_RIGHT;  /* joy dir ou 1 */
    input |= input_dir_joy;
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


/* ---------------- estado do jogo ----------------
 * Posicoes em ponto fixo de 4 bits (1/16 de pixel por passo
 * de ~1/30 s) para a boca e as comidas; velocidades idem. */

long score, hi_score;
int level, pickles, eaten, bounced, missed, foods_active;
int mouth_x, mouth_y, mouth_open, mouth_timer;
int quota, eaten_level, last_bonus, bonus_total;
int game_state;                 /* 0 titulo 1 jogando
                                   3 fase completa 4 fim de jogo */
int dbg_food_x, dbg_food_y, dbg_food_type;
int dbg_pickle_x, dbg_pickle_y; /* picles ativo (smoke) */

struct food {
    char active;
    char type;                  /* 0..5 comidas, 6 picles roxo */
    char bounced;               /* ja rebateu nos labios */
    int x16, y16, vx16, vy16;
    int px, py;                 /* ultimo desenho (-100 = nada) */
};
static struct food foods[MAX_FOODS];

static const int food_points[7] = { 10, 20, 30, 20, 40, 30, 0 };

static int mouth_x16, mouth_y16, mouth_dir;
static int spawn_timer, spawn_count, frame_no;
static int state_timer, hud_dirty;
static int drawn_mouth_x, drawn_mouth_y, drawn_mouth_open;
static int mouth_dirty;
static unsigned int rng_state;

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static int level_cap(void)
{
    return level > 12 ? 12 : level;
}

static int food_speed16(void)   /* voo acelera com a fase */
{
    return 16 + level_cap() * 3;
}

static int spawn_interval(void) /* comidas cada vez mais densas */
{
    int v = 42 - level_cap() * 2;
    return v < 18 ? 18 : v;
}

static int mouth_step_frames(void) /* abre/fecha mais rapido */
{
    int v = 10 - level_cap() / 2;
    return v < 4 ? 4 : v;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)((score / 10) & 0xFF);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)((hi_score / 10) & 0xFF);
}

static void add_score(long points)
{
    score += points;
    hud_dirty = 1;
    mirror_score();
}

/* ---------------- desenho ---------------- */

static void draw_frame(void)    /* linha do HUD e chao */
{
    rect_fast(0, HUD_H - 1, SCR_W, 1, COL_MAGENTA);
    rect_fast(0, FLOOR_Y, SCR_W, 2, COL_MAGENTA);
    rect_fast(0, FLOOR_Y + 2, SCR_W, 192 - FLOOR_Y - 2, COL_ORANGE);
}

static void draw_hud(void)
{
    int i;
    rect_fast(0, 0, SCR_W, HUD_H, COL_BG);
    draw_text(2, 1, "PONTOS", COL_MAGENTA, 1);
    draw_num(28, 1, score, 6, COL_BUFF);
    draw_text(56, 1, "FASE", COL_MAGENTA, 1);
    draw_num(74, 1, level, 2, COL_BUFF);
    draw_text(86, 1, "FALTA", COL_MAGENTA, 1);
    draw_num(108, 1, quota - eaten_level, 2, COL_BUFF);
    draw_text(2, 7, "RECORDE", COL_MAGENTA, 1);
    draw_num(32, 7, hi_score, 6, COL_BUFF);
    draw_text(62, 7, "BURP", COL_MAGENTA, 1);
    for (i = 0; i < 6; i++) {   /* medidor de indigestao */
        rect_fast(82 + i * 7, 7, 6, 5, COL_MAGENTA);
        if (i >= pickles)
            rect_fast(83 + i * 7, 8, 4, 3, COL_BUFF);
    }
    draw_frame();
    hud_dirty = 0;
}

/* Boca de perfil abrindo para a direita: labios laranja,
 * interior magenta em cunha e dentes buff. mouth_open vai de
 * 0 (fechada, so a linha dos labios) a 4 (bem aberta). */
static void draw_mouth(int x, int y, int open)
{
    int cy = y + MOUTH_H / 2;
    int half = open * 2;
    int dy;
    for (dy = -13; dy <= 13; dy++) {
        int ady = dy < 0 ? -dy : dy;
        int inset = (dy * dy) / 16;
        int rend = MOUTH_W - (dy * dy) / 28;
        if (inset > 10) inset = 10;
        if (rend > inset)
            rect_fast(x + inset, cy + dy, rend - inset, 1,
                      COL_ORANGE);
        if (open > 0) {
            if (ady < half) {
                int start = 6 + (ady * 26) / half;
                if (start < rend)
                    rect_fast(x + start, cy + dy, rend - start, 1,
                              COL_MAGENTA);
            }
        } else if (dy == 0) {
            rect_fast(x + 6, cy, MOUTH_W - 6, 1, COL_MAGENTA);
        }
    }
    if (half >= 4) {            /* dentes de cima e de baixo */
        rect_fast(x + 24, cy - half + 1, 4, 2, COL_BUFF);
        rect_fast(x + 24, cy + half - 2, 4, 2, COL_BUFF);
        plot(x + 29, cy - half + 1, COL_BUFF);
        plot(x + 29, cy + half - 1, COL_BUFF);
    }
    /* brilho no labio de cima */
    plot(x + 10, cy - 11, COL_BUFF);
    plot(x + 11, cy - 11, COL_BUFF);
    plot(x + 12, cy - 10, COL_BUFF);
}

/* Comidas originais de 15x11: 0 hamburguer, 1 pizza,
 * 2 cachorro-quente, 3 queijo, 4 milkshake, 5 fritas,
 * 6 picles roxo venenoso. */
static void draw_food(int x, int y, int type)
{
    int r;
    if (type == 0) {                    /* hamburguer */
        rect_fast(x + 1, y, 13, 3, COL_ORANGE);
        rect_fast(x + 3, y - 1, 9, 1, COL_ORANGE);
        plot(x + 5, y + 1, COL_BUFF);
        plot(x + 9, y + 1, COL_BUFF);
        rect_fast(x, y + 3, 15, 2, COL_BUFF);
        rect_fast(x + 1, y + 5, 13, 3, COL_MAGENTA);
        rect_fast(x + 1, y + 8, 13, 3, COL_ORANGE);
    } else if (type == 1) {             /* pizza (ponta p/ esquerda) */
        for (r = -5; r <= 5; r++) {
            int ar = r < 0 ? -r : r;
            rect_fast(x + ar, y + 5 + r, 12 - ar, 1, COL_BUFF);
        }
        rect_fast(x + 12, y, 3, 11, COL_ORANGE);
        plot(x + 8, y + 3, COL_MAGENTA);
        plot(x + 9, y + 4, COL_MAGENTA);
        plot(x + 7, y + 7, COL_MAGENTA);
        plot(x + 10, y + 8, COL_MAGENTA);
    } else if (type == 2) {             /* cachorro-quente */
        rect_fast(x, y + 2, 15, 7, COL_BUFF);
        rect_fast(x + 1, y + 4, 13, 3, COL_MAGENTA);
        plot(x + 2, y + 3, COL_ORANGE);
        plot(x + 5, y + 7, COL_ORANGE);
        plot(x + 8, y + 3, COL_ORANGE);
        plot(x + 11, y + 7, COL_ORANGE);
    } else if (type == 3) {             /* queijo (cunha) */
        for (r = -5; r <= 5; r++) {
            int ar = r < 0 ? -r : r;
            rect_fast(x + ar, y + 5 + r, 13 - ar, 1, COL_ORANGE);
        }
        rect_fast(x + 13, y, 2, 11, COL_MAGENTA);
        plot(x + 8, y + 3, COL_BUFF);
        plot(x + 10, y + 6, COL_BUFF);
        plot(x + 6, y + 7, COL_BUFF);
    } else if (type == 4) {             /* milkshake */
        plot(x + 11, y, COL_MAGENTA);
        plot(x + 10, y + 1, COL_MAGENTA);
        rect_fast(x + 9, y + 2, 2, 4, COL_MAGENTA);
        plot(x + 7, y + 1, COL_MAGENTA);        /* cereja */
        rect_fast(x + 3, y + 3, 9, 3, COL_BUFF);
        rect_fast(x + 4, y + 6, 7, 5, COL_BUFF);
        rect_fast(x + 4, y + 8, 7, 1, COL_ORANGE);
        plot(x + 4, y + 6, COL_MAGENTA);
        plot(x + 10, y + 6, COL_MAGENTA);
    } else if (type == 5) {             /* fritas */
        rect_fast(x + 1, y, 2, 6, COL_ORANGE);
        rect_fast(x + 4, y - 1, 2, 7, COL_ORANGE);
        rect_fast(x + 7, y, 2, 6, COL_ORANGE);
        rect_fast(x + 10, y - 1, 2, 7, COL_ORANGE);
        rect_fast(x, y + 5, 15, 3, COL_MAGENTA);
        rect_fast(x + 1, y + 8, 13, 3, COL_MAGENTA);
        rect_fast(x + 5, y + 6, 5, 2, COL_BUFF);
    } else {                            /* picles roxo */
        rect_fast(x + 3, y + 1, 9, 1, COL_MAGENTA);
        rect_fast(x + 1, y + 2, 13, 7, COL_MAGENTA);
        rect_fast(x + 3, y + 9, 9, 1, COL_MAGENTA);
        plot(x + 4, y + 4, COL_BUFF);
        plot(x + 8, y + 3, COL_BUFF);
        plot(x + 11, y + 6, COL_BUFF);
        plot(x + 6, y + 7, COL_BUFF);
        rect_fast(x + 14, y + 4, 1, 3, COL_ORANGE);
    }
}

static void erase_entities(void)
{
    int i;
    /* a boca so e apagada/redesenhada se mudou de lugar ou de
     * abertura, ou se o apagamento de uma comida a sobrepos;
     * as entidades nunca alcancam a linha do HUD nem o chao,
     * entao o cenario nao precisa ser reposto por quadro */
    mouth_dirty = 0;
    if (drawn_mouth_x != mouth_x) mouth_dirty = 1;
    if (drawn_mouth_y != mouth_y) mouth_dirty = 1;
    if (drawn_mouth_open != mouth_open) mouth_dirty = 1;
    for (i = 0; i < MAX_FOODS; i++)
        if (foods[i].px > -50) {
            if (foods[i].px + FOOD_W >= drawn_mouth_x) {
                if (foods[i].px - 1 <= drawn_mouth_x + MOUTH_W) {
                    if (foods[i].py + FOOD_H >= drawn_mouth_y) {
                        if (foods[i].py - 2 <=
                            drawn_mouth_y + MOUTH_H)
                            mouth_dirty = 1;
                    }
                }
            }
            rect_fast(foods[i].px - 1, foods[i].py - 2,
                      FOOD_W + 2, FOOD_H + 3, COL_BG);
        }
    if (mouth_dirty) {
        if (drawn_mouth_x >= 0)
            rect_fast(drawn_mouth_x, drawn_mouth_y,
                      MOUTH_W, MOUTH_H, COL_BG);
    }
}

static void draw_entities(void)
{
    int i;
    for (i = 0; i < MAX_FOODS; i++)
        if (foods[i].active) {
            foods[i].px = foods[i].x16 >> 4;
            foods[i].py = foods[i].y16 >> 4;
            draw_food(foods[i].px, foods[i].py, foods[i].type);
        } else {
            foods[i].px = -100;
        }
    if (mouth_dirty) {
        draw_mouth(mouth_x, mouth_y, mouth_open);
        drawn_mouth_x = mouth_x;
        drawn_mouth_y = mouth_y;
        drawn_mouth_open = mouth_open;
    }
}

static void draw_scene(void)
{
    clear_screen();
    draw_frame();
    draw_hud();
    drawn_mouth_x = -1;
    drawn_mouth_y = -1;
    drawn_mouth_open = -1;
    draw_entities();
}

/* ---------------- mecanica ---------------- */

static void setup_level(void)
{
    int i;
    quota = 10 + level * 2;
    if (quota > 30) quota = 30;
    eaten_level = 0;
    foods_active = 0;
    spawn_timer = 20;
    for (i = 0; i < MAX_FOODS; i++) {
        foods[i].active = 0;
        foods[i].px = -100;
    }
    hud_dirty = 1;
}

static void spawn_food(void)
{
    int i;
    for (i = 0; i < MAX_FOODS; i++)
        if (!foods[i].active) {
            spawn_count++;
            foods[i].active = 1;
            foods[i].bounced = 0;
            /* um picles roxo a cada seis comidas */
            if (spawn_count % 6 == 0)
                foods[i].type = TYPE_PICKLE;
            else
                foods[i].type = (char)(rnd() % 6);
            foods[i].x16 = SCR_W << 4;
            foods[i].y16 = (20 + (rnd() % 148)) << 4;
            foods[i].vx16 = -(food_speed16() + (rnd() % 5));
            foods[i].vy16 = (int)(rnd() % 9) - 4;
            foods[i].px = -100;
            foods_active++;
            return;
        }
}

static void eat_food(int i)
{
    int type = foods[i].type;
    foods[i].active = 0;
    foods_active--;
    if (type == TYPE_PICKLE) {
        pickles++;
        hud_dirty = 1;
        if (pickles >= 6) {     /* sexto picles: fim de jogo */
            game_state = 4;
            sfx_start(5);
        } else {
            sfx_start(3);
        }
        return;
    }
    eaten++;
    eaten_level++;
    sfx_pitch = 300 - type * 30;
    sfx_start(1);
    add_score(food_points[type]);
    if (eaten_level >= quota) { /* cota da fase: bonus */
        last_bonus = 50 * level;
        bonus_total += last_bonus;
        add_score(last_bonus);
        game_state = 3;
        state_timer = 55;
        sfx_start(4);
    }
}

static void bounce_food(int i, int offset)
{
    foods[i].bounced = 1;
    foods[i].vx16 = food_speed16();
    if (offset < 0)
        foods[i].vy16 = -10;
    else if (offset > 0)
        foods[i].vy16 = 10;
    else
        foods[i].vy16 = -10;
    bounced++;
    sfx_start(2);
}

static void update_mouth_anim(void)
{
    if (--mouth_timer > 0)
        return;
    mouth_timer = mouth_step_frames();
    mouth_open += mouth_dir;
    if (mouth_open >= 4) {
        mouth_open = 4;
        mouth_dir = -1;
    }
    if (mouth_open <= 0) {
        mouth_open = 0;
        mouth_dir = 1;
    }
}

static void update_foods(void)
{
    int i;
    int mcy = mouth_y + MOUTH_H / 2;
    for (i = 0; i < MAX_FOODS; i++) {
        int fx, fy, fcx, fcy, offset, aoffset;
        if (!foods[i].active)
            continue;
        foods[i].x16 += foods[i].vx16;
        foods[i].y16 += foods[i].vy16;
        if (foods[i].y16 < (16 << 4)) {
            foods[i].y16 = 16 << 4;
            foods[i].vy16 = -foods[i].vy16;
        }
        if (foods[i].y16 > (170 << 4)) {
            foods[i].y16 = 170 << 4;
            foods[i].vy16 = -foods[i].vy16;
        }
        fx = foods[i].x16 >> 4;
        fy = foods[i].y16 >> 4;
        if (foods[i].vx16 < 0) {
            if (fx + FOOD_W < 0) {      /* passou da boca */
                foods[i].active = 0;
                foods_active--;
                missed++;
                continue;
            }
            fcx = fx + 7;
            fcy = fy + 5;
            offset = fcy - mcy;
            aoffset = offset < 0 ? -offset : offset;
            if (!foods[i].bounced &&
                fcx >= mouth_x + 18 &&
                fx <= mouth_x + MOUTH_W - 2 &&
                aoffset <= 12) {
                if (mouth_open >= 2)
                    eat_food(i);
                else
                    bounce_food(i, offset);
                if (game_state != 1)
                    return;
            }
        } else if (fx > SCR_W) {        /* rebateu e saiu */
            foods[i].active = 0;
            foods_active--;
        }
    }
}

static void update_dbg(void)
{
    int i;
    dbg_food_x = -1;
    dbg_food_y = -1;
    dbg_food_type = -1;
    dbg_pickle_x = -1;
    dbg_pickle_y = -1;
    for (i = 0; i < MAX_FOODS; i++)
        if (foods[i].active && !foods[i].bounced &&
            foods[i].vx16 < 0) {
            int fx = foods[i].x16 >> 4;
            int fy = foods[i].y16 >> 4;
            if (dbg_food_x < 0) {
                if (fx < 200) {
                    dbg_food_x = fx;
                    dbg_food_y = fy;
                    dbg_food_type = foods[i].type;
                }
            } else if (fx < dbg_food_x) {
                dbg_food_x = fx;
                dbg_food_y = fy;
                dbg_food_type = foods[i].type;
            }
            if (foods[i].type == TYPE_PICKLE) {
                if (dbg_pickle_x < 0) {
                    dbg_pickle_x = fx;
                    dbg_pickle_y = fy;
                } else if (fx < dbg_pickle_x) {
                    dbg_pickle_x = fx;
                    dbg_pickle_y = fy;
                }
            }
        }
}

static void play_game(void)
{
    unsigned int last_ticks = ticks;
    score = 0;
    level = 1;
    pickles = 0;
    eaten = 0;
    bounced = 0;
    missed = 0;
    bonus_total = 0;
    last_bonus = 0;
    spawn_count = 0;
    mouth_x16 = 8 << 4;
    mouth_x = 8;
    mouth_y16 = 80 << 4;
    mouth_y = 80;
    mouth_open = 2;
    mouth_dir = 1;
    mouth_timer = mouth_step_frames();
    game_state = 1;
    setup_level();
    mirror_score();
    draw_scene();
    for (;;) {
        int input, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        if (control_joystick_mode) {
            /* O/P ignorados: so a linha Y1 (joystick ou Y/1) */
            input &= ~(MOVE_LEFT | MOVE_RIGHT);
            input |= input_dir_joy;
        }
        erase_entities();
        for (step = 0; step < dt; step++) {
            if (input & MOVE_UP)
                mouth_y16 -= 54;
            if (input & MOVE_DOWN)
                mouth_y16 += 54;
            if (input & MOVE_LEFT)
                mouth_x16 -= 40;
            if (input & MOVE_RIGHT)
                mouth_x16 += 40;
            if (mouth_y16 < (16 << 4)) mouth_y16 = 16 << 4;
            if (mouth_y16 > (154 << 4)) mouth_y16 = 154 << 4;
            if (mouth_x16 < (2 << 4)) mouth_x16 = 2 << 4;
            if (mouth_x16 > (40 << 4)) mouth_x16 = 40 << 4;
            mouth_x = mouth_x16 >> 4;
            mouth_y = mouth_y16 >> 4;
            update_mouth_anim();
            if (game_state == 1) {
                if (foods_active < MAX_FOODS &&
                    --spawn_timer <= 0) {
                    spawn_food();
                    spawn_timer = spawn_interval();
                }
                update_foods();
            } else if (game_state == 3) {
                if (--state_timer <= 0) {
                    level++;
                    if (level > 99) level = 99;
                    game_state = 1;
                    setup_level();
                    draw_scene();
                }
            }
            if (game_state == 4)
                break;
        }
        draw_entities();
        if (game_state == 3) {
            rect_fast(14, 84, 100, 22, COL_MAGENTA);
            draw_text_c(88, "FASE COMPLETA", COL_BUFF, 1);
            draw_text(44, 96, "BONUS", COL_BUFF, 1);
            draw_num(66, 96, last_bonus, 4, COL_BUFF);
        }
        update_dbg();
        if (hud_dirty)
            draw_hud();
        sfx_tick(dt);
        if (game_state == 4)
            return;
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo ---------------- */

static void draw_title(void)
{
    int i;
    level = 1;
    pickles = 0;
    quota = 12;
    eaten_level = 0;
    score = 0;
    mouth_x = 4;
    mouth_y = 66;
    mouth_open = 4;
    game_state = 0;
    for (i = 0; i < MAX_FOODS; i++) {
        foods[i].active = 0;
        foods[i].px = -100;
    }
    clear_screen();
    draw_frame();
    draw_hud();
    draw_text_c(21, "FAST FOOD", COL_MAGENTA, 3);
    draw_text_c(20, "FAST FOOD", COL_ORANGE, 3);
    draw_text_c(40, "COMA SEM PASSAR MAL", COL_MAGENTA, 1);
    draw_mouth(mouth_x, mouth_y, 4);
    draw_food(84, 60, 0);
    draw_food(104, 78, 1);
    draw_food(84, 96, TYPE_PICKLE);
    draw_text(52, 100, "PICLES", COL_MAGENTA, 1);
    draw_text_c(112, "BOCA ABERTA ENGOLE", COL_BUFF, 1);
    draw_text_c(120, "FECHADA REBATE", COL_BUFF, 1);
    draw_text_c(128, "6 PICLES ACABA O JOGO", COL_MAGENTA, 1);
    draw_text_c(140, "Q/A SOBE DESCE O/P LADOS", COL_BUFF, 1);
    draw_text_c(148, "M COMECA TECLADO", COL_BUFF, 1);
    draw_text_c(156, "FOGO COMECA JOYSTICK", COL_BUFF, 1);
    draw_text_c(176, "MARCELO COELHO SILVA", COL_MAGENTA, 1);
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    draw_title();
    for (;;) {
        frame_wait();
        frame_no++;
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            rng_state ^= (unsigned int)ticks;
            sound_off();
            return;
        }
        prev = input;
        if ((frame_no & 15) == 0) {     /* prompt piscando */
            rect_fast(24, 166, 80, 7, COL_BG);
            if ((frame_no >> 4) & 1)
                draw_text_c(166, "APERTE PARA JOGAR",
                            COL_BUFF, 1);
        }
        sfx_tick(1);
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF, i;
    draw_scene();
    rect_fast(14, 62, 100, 56, COL_MAGENTA);
    draw_text_c(68, "FIM DE JOGO", COL_BUFF, 2);
    draw_text_c(84, "ARROTO FINAL!", COL_BUFF, 1);
    draw_text_c(94, "PONTOS", COL_BUFF, 1);
    draw_num(52, 102, score, 6, COL_BUFF);
    if (score >= hi_score) {
        if (score > 0)
            draw_text_c(110, "NOVO RECORDE!", COL_BUFF, 1);
    }
    for (i = 0; i < 40; i++) {         /* deixa o arroto tocar */
        frame_wait();
        frame_no++;
        sfx_tick(1);
    }
    for (;;) {
        frame_wait();
        frame_no++;
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            sound_off();
            return;
        }
        prev = input;
        if ((frame_no & 15) == 0) {
            rect_fast(24, 128, 80, 7, COL_BG);
            if ((frame_no >> 4) & 1)
                draw_text_c(128, "FOGO VOLTA", COL_BUFF, 1);
        }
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
    rng_state = 0xACE1;
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, 0x9A);           /* MC6847 CG6, CSS=1 */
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

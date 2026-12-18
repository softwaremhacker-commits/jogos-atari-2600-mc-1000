/*
 * KABOOM! MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do bombardeiro maluco: ele corre
 * de um lado a outro no topo soltando bombas em sequencia cada vez
 * mais rapida, e o jogador move uma pilha de baldes de agua para
 * aparar todas. Bomba que explode no chao faz a sequencia explodir
 * e custa um balde. Nenhum codigo, grafico ou som do cartucho
 * original foi copiado; desenhos e sons sao originais, feitos para
 * o hardware do MC-1000. No 11 do catalogo Top 100 do conjunto
 * MC 1000 Software, pedido de Marcelo Coelho Silva em 2026-12-18.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall!/Missile Command MC-1000):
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
 *    teclado (O/P lados). No modo joystick O/P/M/espaco sao
 *    ignorados durante a partida.
 *  - Desenho incremental: cenario desenhado uma vez; a cada
 *    quadro so os retangulos das entidades que mudaram
 *    (bombardeiro, bombas, baldes) sao apagados com a cor do
 *    fundo e redesenhados. Nada de apagar a tela por quadro.
 *  - Temporizacao compensada por dt (passos de ~1/30 s).
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, 2 bits por pixel,
 * VRAM direta em 0x8000 (32 bytes por linha, 6 KB). Porta
 * 0x80 = 0x98: bit7 A/G=1 (grafico), bit6 A/S=0, bit5 INT/EXT=0,
 * bits4-2 GM2/GM1/GM0=110 (CG6), bit1 CSS=0, bit0=0 (acesso da
 * CPU a VRAM, como nos portes testados no aparelho).
 * CG6 e o modo certo aqui (e nao o RG6/HGR de 256x192 em
 * 2 cores): a cena e de objetos grandes e precisa de cor para
 * se ler de relance - bombardeiro, bombas e baldes tem de se
 * distinguir na hora, e nao ha trajetorias finas nem mira que
 * pecam os 256 pixels horizontais; com balde de 20 pixels e
 * passos de movimento compensados, 128 colunas bastam para o
 * vai-e-vem. CSS=0 (verde, amarelo, azul, vermelho) foi
 * escolhido deliberadamente: azul e o fundo/ceu, vermelho sao
 * o casaco do bombardeiro e as bombas, amarelo sao o rosto,
 * os baldes e o placar, verde e a agua, a plataforma e o chao.
 * O CSS=1 (buff, ciano, magenta, laranja) foi descartado: nao
 * ha vermelho para as bombas nem azul de fundo.
 *
 * Controles: esquerda/direita move os baldes.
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
#define COL_BG      COL_BLUE

#define SCR_W       128
#define HUD_H       14
#define LEDGE_Y     40          /* plataforma do bombardeiro */
#define BOMBER_Y    18          /* topo do bombardeiro */
#define BOMBER_W    16
#define BOMBER_H    22
#define GROUND_Y    182         /* chao onde a bomba explode */
#define BUCKET_W    20
#define BUCKET_H    10
#define BUCKET_STEP 11          /* altura de cada balde na pilha */
#define MAX_BUCKETS 6
#define MAX_BOMBS   14
#define BOMB_W      6
#define BOMB_H      9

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
    char buf[8];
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
    memset((void *)0x8000, 0xAA, 6144);   /* tudo azul (cor 2) */
}

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: respingo e explosoes.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tons
 * A/B ligados, tom C desligado, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7, entao som e
 * entrada nao brigam. Sons originais. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 respingo 2 solta bomba 3 explosao
                           4 balde extra 5 fase completa
                           6 fim de jogo */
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
    sfx_frames = (kind == 1) ? 7 : (kind == 2) ? 4 :
                 (kind == 3) ? 16 : (kind == 4) ? 40 :
                 (kind == 5) ? 36 : 48;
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
    } else if (sfx_kind == 1) {          /* respingo: blip + ruido */
        ay_tone(0, sfx_pitch, 10);
        ay_noise(3, 7);
    } else if (sfx_kind == 2) {          /* clique ao soltar */
        ay_tone(0, 620, 6);
        ay_noise(16, 0);
    } else if (sfx_kind == 3) {          /* explosao */
        ay_tone(0, 140 + (16 - sfx_frames) * 22, 12);
        ay_noise(11, 13);
    } else if (sfx_kind == 4) {          /* balde extra: fanfarra */
        static const int notes_extra[5] = { 255, 191, 152, 127, 95 };
        ay_tone(0, notes_extra[(40 - sfx_frames) / 8], 11);
        ay_noise(16, 0);
    } else if (sfx_kind == 5) {          /* fase completa */
        static const int notes_fase[4] = { 191, 152, 127, 95 };
        ay_tone(0, notes_fase[(36 - sfx_frames) / 9], 11);
        ay_noise(16, 0);
    } else {                             /* fim de jogo: desce */
        static const int notes_fim[4] = { 152, 191, 255, 340 };
        ay_tone(0, notes_fim[(48 - sfx_frames) / 12], 11);
        ay_noise(16, 0);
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
 * de ~1/30 s) para o bombardeiro, os baldes e a queda das
 * bombas; velocidades idem. */

long score, hi_score;
int level, buckets, bucket_x, bomber_x;
int bombs_active, bombs_caught, bombs_dropped, bombs_exploded;
int extra_buckets, game_state;  /* 0 titulo 1 jogando
                                   2 explodindo 3 fase completa
                                   4 fim de jogo */
int dbg_bomb_x, dbg_bomb_y;     /* bomba mais baixa (smoke) */

struct bomb {
    char active;
    int x;                      /* pixel (nao muda na queda) */
    int y16;                    /* ponto fixo 1/16 */
    int py;                     /* ultimo y desenhado */
};
static struct bomb bombs[MAX_BOMBS];

static int bucket_x16, bomber_x16, bomber_dir, bomber_target;
static int quota, caught_level, drop_timer, frame_no;
static int state_timer, splash_timer, splash_x, hud_dirty;
static int drawn_bomber_x, drawn_bomber_frame, drawn_bucket_x;
static int drawn_splash_x, drawn_splash_y;
static int drawn_buckets;
static long next_extra;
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

static int bomb_vy16(void)      /* queda: acelera com a fase */
{
    return 22 + level_cap() * 5;
}

static int drop_interval(void)  /* sequencia cada vez mais densa */
{
    int v = 26 - level_cap() * 2;
    return v < 7 ? 7 : v;
}

static int bomber_speed16(void)
{
    return 20 + level_cap() * 4;
}

static int bucket_speed16(void)
{
    return 52 + (level > 10 ? 10 : level) * 2;
}

static int rim_y(void)          /* borda do balde do topo */
{
    return GROUND_Y - buckets * BUCKET_STEP;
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
    while (score >= next_extra) {
        next_extra += 1000L;
        if (buckets < MAX_BUCKETS) {
            buckets++;                  /* balde extra */
            extra_buckets++;
            sfx_start(4);
        }
    }
}

/* ---------------- desenho ---------------- */

static void draw_frame(void)    /* plataforma, paredes e chao */
{
    rect_fast(0, LEDGE_Y, SCR_W, 4, COL_GREEN);
    rect_fast(0, LEDGE_Y + 4, SCR_W, 2, COL_RED);
    rect_fast(0, HUD_H, 2, GROUND_Y - HUD_H, COL_GREEN);
    rect_fast(SCR_W - 2, HUD_H, 2, GROUND_Y - HUD_H, COL_GREEN);
    rect_fast(0, GROUND_Y, SCR_W, 4, COL_GREEN);
    rect_fast(0, GROUND_Y + 4, SCR_W, 192 - GROUND_Y - 4, COL_RED);
}

static void draw_hud(void)
{
    rect_fast(0, 0, SCR_W, HUD_H, COL_BG);
    draw_text(2, 1, "PONTOS", COL_GREEN, 1);
    draw_num(28, 1, score, 6, COL_YELLOW);
    draw_text(66, 1, "FASE", COL_GREEN, 1);
    draw_num(84, 1, level, 2, COL_YELLOW);
    draw_text(98, 1, "BALDE", COL_GREEN, 1);
    draw_num(120, 1, buckets, 1, COL_YELLOW);
    draw_text(2, 7, "RECORDE", COL_GREEN, 1);
    draw_num(32, 7, hi_score, 6, COL_YELLOW);
    draw_text(66, 7, "RESTAM", COL_GREEN, 1);
    draw_num(92, 7, quota - caught_level, 2, COL_YELLOW);
    rect_fast(0, HUD_H - 1, SCR_W, 1, COL_GREEN);
    hud_dirty = 0;
}

static void draw_bomber(int x, int frame)
{
    int face = bomber_dir > 0 ? 1 : -1;
    /* chapeu */
    rect_fast(x + 3, BOMBER_Y, 10, 3, COL_GREEN);
    rect_fast(x + 1, BOMBER_Y + 3, 14, 2, COL_GREEN);
    /* rosto amarelo com sorriso */
    rect_fast(x + 4, BOMBER_Y + 5, 8, 7, COL_YELLOW);
    plot(x + 6 + face, BOMBER_Y + 7, COL_BLUE);
    plot(x + 9 + face, BOMBER_Y + 7, COL_BLUE);
    plot(x + 5, BOMBER_Y + 10, COL_BLUE);
    plot(x + 6, BOMBER_Y + 11, COL_BLUE);
    plot(x + 8, BOMBER_Y + 11, COL_BLUE);
    plot(x + 10, BOMBER_Y + 10, COL_BLUE);
    /* casaco vermelho */
    rect_fast(x + 3, BOMBER_Y + 12, 10, 6, COL_RED);
    plot(x + 7, BOMBER_Y + 13, COL_YELLOW);
    plot(x + 7, BOMBER_Y + 15, COL_YELLOW);
    /* braco estendido no sentido da corrida */
    if (face > 0)
        rect_fast(x + 13, BOMBER_Y + 13, 3, 2, COL_RED);
    else
        rect_fast(x, BOMBER_Y + 13, 3, 2, COL_RED);
    /* pernas correndo (2 quadros) */
    if (frame) {
        rect_fast(x + 4, BOMBER_Y + 18, 3, 4, COL_GREEN);
        rect_fast(x + 10, BOMBER_Y + 18, 3, 3, COL_GREEN);
        plot(x + 11, BOMBER_Y + 21, COL_YELLOW);
    } else {
        rect_fast(x + 10, BOMBER_Y + 18, 3, 4, COL_GREEN);
        rect_fast(x + 4, BOMBER_Y + 18, 3, 3, COL_GREEN);
        plot(x + 4, BOMBER_Y + 21, COL_YELLOW);
    }
}

static void draw_bucket(int x, int top_y)
{
    rect_fast(x, top_y, BUCKET_W, 2, COL_RED);          /* borda */
    rect_fast(x + 2, top_y + 2, BUCKET_W - 4, 2, COL_GREEN);
    rect_fast(x + 1, top_y + 4, BUCKET_W - 2, 2, COL_YELLOW);
    rect_fast(x + 2, top_y + 6, BUCKET_W - 4, 2, COL_YELLOW);
    rect_fast(x + 3, top_y + 8, BUCKET_W - 6, 2, COL_YELLOW);
}

static void draw_buckets(void)
{
    int i;
    for (i = 0; i < buckets; i++)
        draw_bucket(bucket_x, GROUND_Y - (i + 1) * BUCKET_STEP);
    if (splash_timer > 0 && buckets > 0) {
        int y = rim_y();
        plot(splash_x - 3, y - 3, COL_GREEN);
        plot(splash_x, y - 5, COL_YELLOW);
        plot(splash_x + 3, y - 3, COL_GREEN);
        plot(splash_x - 1, y - 2, COL_YELLOW);
        plot(splash_x + 2, y - 2, COL_GREEN);
        drawn_splash_x = splash_x;
        drawn_splash_y = y;
    }
}

static void draw_bomb(int x, int y)
{
    /* pavio com faisca */
    plot(x + 3, y, (frame_no & 2) ? COL_YELLOW : COL_RED);
    plot(x + 2, y + 1, COL_YELLOW);
    rect_fast(x + 2, y + 2, 2, 1, COL_YELLOW);
    /* corpo vermelho arredondado */
    rect_fast(x + 1, y + 3, 4, 1, COL_RED);
    rect_fast(x, y + 4, BOMB_W, 2, COL_RED);
    rect_fast(x, y + 6, BOMB_W, 1, COL_YELLOW);
    rect_fast(x + 1, y + 7, 4, 2, COL_RED);
    plot(x + 1, y + 4, COL_YELLOW);     /* brilho */
}

static void draw_explosion(int cx, int cy, int big)
{
    int r = big ? 9 : 6;
    rect_fast(cx - r, cy - 1, 2 * r + 1, 3, COL_YELLOW);
    rect_fast(cx - 1, cy - r, 3, 2 * r + 1, COL_YELLOW);
    rect_fast(cx - r + 2, cy - r + 2, 3, 3, COL_RED);
    rect_fast(cx + r - 4, cy - r + 2, 3, 3, COL_RED);
    rect_fast(cx - r + 2, cy + r - 4, 3, 3, COL_RED);
    rect_fast(cx + r - 4, cy + r - 4, 3, 3, COL_RED);
    rect_fast(cx - 2, cy - 2, 5, 5, COL_RED);
}

static void erase_entities(void)
{
    int i;
    if (drawn_bomber_x >= 0)
        rect_fast(drawn_bomber_x, BOMBER_Y, BOMBER_W, BOMBER_H,
                  COL_BG);
    for (i = 0; i < MAX_BOMBS; i++)
        if (bombs[i].active && bombs[i].py >= 0)
            rect_fast(bombs[i].x - 1, bombs[i].py - 1,
                      BOMB_W + 2, BOMB_H + 2, COL_BG);
    if (drawn_bucket_x >= 0 && drawn_buckets > 0)
        rect_fast(drawn_bucket_x - 1,
                  GROUND_Y - drawn_buckets * BUCKET_STEP - 6,
                  BUCKET_W + 2,
                  drawn_buckets * BUCKET_STEP + 6, COL_BG);
    if (drawn_splash_x >= 0) {
        rect_fast(drawn_splash_x - 4, drawn_splash_y - 6, 9, 6,
                  COL_BG);
        drawn_splash_x = -1;
    }
    draw_frame();               /* repoe plataforma/paredes/chao */
}

static void draw_entities(void)
{
    int i, frame = (frame_no >> 2) & 1;
    draw_bomber(bomber_x, frame);
    drawn_bomber_x = bomber_x;
    drawn_bomber_frame = frame;
    for (i = 0; i < MAX_BOMBS; i++)
        if (bombs[i].active) {
            bombs[i].py = bombs[i].y16 >> 4;
            draw_bomb(bombs[i].x, bombs[i].py);
        }
    draw_buckets();
    drawn_bucket_x = bucket_x;
    drawn_buckets = buckets;
}

static void draw_scene(void)
{
    clear_screen();
    draw_frame();
    draw_hud();
    drawn_bomber_x = -1;
    drawn_bucket_x = -1;
    drawn_splash_x = -1;
    drawn_buckets = 0;
    draw_entities();
}


/* ---------------- mecanica ---------------- */

static void setup_level(void)
{
    int i;
    quota = 8 + level * 2;
    if (quota > 40) quota = 40;
    caught_level = 0;
    bombs_dropped = 0;
    bombs_active = 0;
    drop_timer = 24;
    for (i = 0; i < MAX_BOMBS; i++) {
        bombs[i].active = 0;
        bombs[i].py = -1;
    }
    hud_dirty = 1;
}

static void drop_bomb(void)
{
    int i;
    for (i = 0; i < MAX_BOMBS; i++)
        if (!bombs[i].active) {
            bombs[i].active = 1;
            bombs[i].x = bomber_x + 5;
            bombs[i].y16 = (LEDGE_Y + 2) << 4;
            bombs[i].py = -1;
            bombs_active++;
            bombs_dropped++;
            sfx_start(2);
            return;
        }
}

static void start_explosions(int miss_x)
{
    /* bomba no chao: a sequencia inteira explode, um balde a
     * menos ao fim da cadeia */
    game_state = 2;
    state_timer = 10;
    bombs_exploded++;
    draw_explosion(miss_x + 3, GROUND_Y - 4, 1);
    sfx_start(3);
}

static void update_bomber(void)
{
    int speed = bomber_speed16();
    if (bomber_x < bomber_target) {
        bomber_dir = 1;
        bomber_x16 += speed;
        if ((bomber_x16 >> 4) >= bomber_target)
            bomber_target = 4 + (rnd() % 100);
    } else if (bomber_x > bomber_target) {
        bomber_dir = -1;
        bomber_x16 -= speed;
        if ((bomber_x16 >> 4) <= bomber_target)
            bomber_target = 4 + (rnd() % 100);
    } else {
        bomber_target = 4 + (rnd() % 100);
    }
    if (bomber_x16 < (2 << 4)) bomber_x16 = 2 << 4;
    if (bomber_x16 > (110 << 4)) bomber_x16 = 110 << 4;
    bomber_x = bomber_x16 >> 4;
}

static void update_bombs(void)
{
    int i, vy = bomb_vy16(), rim = rim_y();
    for (i = 0; i < MAX_BOMBS; i++) {
        int y, cx;
        if (!bombs[i].active)
            continue;
        bombs[i].y16 += vy;
        y = bombs[i].y16 >> 4;
        cx = bombs[i].x + 3;
        /* aparada: cruza a borda do balde do topo sobre a pilha */
        if (buckets > 0 && y + BOMB_H >= rim &&
            y < rim + BUCKET_H &&
            cx >= bucket_x + 1 && cx <= bucket_x + BUCKET_W - 2) {
            bombs[i].active = 0;
            bombs_active--;
            bombs_caught++;
            caught_level++;
            splash_timer = 6;
            splash_x = cx;
            sfx_pitch = 320 - caught_level * 6;
            if (sfx_pitch < 110) sfx_pitch = 110;
            sfx_start(1);
            add_score(10L * level);   /* vale mais na fase rapida */
            hud_dirty = 1;
            continue;
        }
        if (y + BOMB_H >= GROUND_Y) {
            bombs[i].active = 0;
            bombs_active--;
            start_explosions(bombs[i].x);
            return;
        }
    }
}

static void update_explosions(void)
{
    int i, lowest = -1, lowest_y = -1;
    if (--state_timer > 0)
        return;
    /* explode a bomba ativa mais baixa, uma por vez */
    for (i = 0; i < MAX_BOMBS; i++)
        if (bombs[i].active && (bombs[i].y16 >> 4) > lowest_y) {
            lowest_y = bombs[i].y16 >> 4;
            lowest = i;
        }
    if (lowest >= 0) {
        draw_explosion(bombs[lowest].x + 3, lowest_y + 4, 0);
        bombs[lowest].active = 0;
        bombs[lowest].py = -1;
        bombs_active--;
        bombs_exploded++;
        sfx_start(3);
        state_timer = 9;
        return;
    }
    /* cadeia acabou: perde o balde e recomeca a fase */
    buckets--;
    hud_dirty = 1;
    if (buckets <= 0) {
        buckets = 0;
        game_state = 4;
        sfx_start(6);
    } else {
        game_state = 1;
        setup_level();
        drop_timer = 36;
    }
    draw_scene();
}

static void play_game(void)
{
    unsigned int last_ticks = ticks;
    score = 0;
    level = 1;
    buckets = 3;
    bombs_caught = 0;
    bombs_exploded = 0;
    extra_buckets = 0;
    next_extra = 1000L;
    bucket_x16 = 54 << 4;
    bucket_x = 54;
    bomber_x16 = 56 << 4;
    bomber_x = 56;
    bomber_dir = 1;
    bomber_target = 100;
    splash_timer = 0;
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
            /* baldes: esquerda/direita (O/P ou joystick/Y/1) */
            if (input & MOVE_LEFT)
                bucket_x16 -= bucket_speed16();
            if (input & MOVE_RIGHT)
                bucket_x16 += bucket_speed16();
            if (bucket_x16 < (2 << 4)) bucket_x16 = 2 << 4;
            if (bucket_x16 > ((SCR_W - 2 - BUCKET_W) << 4))
                bucket_x16 = (SCR_W - 2 - BUCKET_W) << 4;
            bucket_x = bucket_x16 >> 4;
            if (splash_timer > 0) splash_timer--;
            update_bomber();
            if (game_state == 1) {
                if (bombs_dropped < quota &&
                    bombs_active < MAX_BOMBS &&
                    --drop_timer <= 0) {
                    drop_bomb();
                    drop_timer = drop_interval();
                }
                update_bombs();
                if (game_state == 1 &&
                    bombs_dropped >= quota && bombs_active == 0) {
                    game_state = 3;     /* fase completa */
                    state_timer = 55;
                    sfx_start(5);
                }
            } else if (game_state == 2) {
                update_explosions();
                if (game_state == 4)
                    break;
            } else if (game_state == 3) {
                if (--state_timer <= 0) {
                    level++;
                    if (level > 99) level = 99;
                    game_state = 1;
                    setup_level();
                    draw_scene();
                }
            }
        }
        draw_entities();
        if (game_state == 3) {
            rect_fast(14, 84, 100, 22, COL_RED);
            draw_text_c(88, "FASE COMPLETA", COL_YELLOW, 1);
            draw_text_c(96, "PREPARE-SE", COL_YELLOW, 1);
        }
        dbg_bomb_x = -1;
        dbg_bomb_y = -1;
        {
            int i;
            for (i = 0; i < MAX_BOMBS; i++)
                if (bombs[i].active &&
                    (bombs[i].y16 >> 4) > dbg_bomb_y) {
                    dbg_bomb_x = bombs[i].x;
                    dbg_bomb_y = bombs[i].y16 >> 4;
                }
        }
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
    level = 1;
    buckets = 3;
    quota = 10;
    caught_level = 0;
    bucket_x = 2;
    bomber_x = 56;
    bomber_dir = 1;
    score = 0;
    game_state = 0;
    clear_screen();
    draw_frame();
    draw_hud();
    draw_bomber(bomber_x, 1);
    draw_buckets();
    draw_bomb(30, 70);
    draw_bomb(88, 96);
    draw_bomb(58, 118);
    draw_text_c(52, "KABOOM!", COL_YELLOW, 3);
    draw_text_c(78, "APARE AS BOMBAS", COL_YELLOW, 1);
    draw_text_c(88, "NAO DEIXE EXPLODIR", COL_GREEN, 1);
    if (hi_score > 0) {
        draw_text_c(104, "RECORDE", COL_GREEN, 1);
        draw_num(52, 112, hi_score, 6, COL_YELLOW);
    }
    draw_text_c(128, "O/P MOVE OS BALDES", COL_YELLOW, 1);
    draw_text_c(138, "M COMECA TECLADO", COL_YELLOW, 1);
    draw_text_c(148, "FOGO COMECA JOYSTICK", COL_YELLOW, 1);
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
            rect_fast(24, 160, 80, 7, COL_BG);
            if ((frame_no >> 4) & 1)
                draw_text_c(160, "APERTE PARA JOGAR",
                            COL_YELLOW, 1);
        }
        sfx_tick(1);
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF, i;
    draw_scene();
    rect_fast(14, 66, 100, 52, COL_RED);
    draw_text_c(72, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text_c(90, "PONTOS", COL_YELLOW, 1);
    draw_num(52, 98, score, 6, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(106, "NOVO RECORDE!", COL_YELLOW, 1);
    for (i = 0; i < 40; i++) {         /* deixa a fanfarra tocar */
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
                draw_text_c(128, "FOGO VOLTA", COL_YELLOW, 1);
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

/*
 * DRAGONFIRE MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do principe que atravessa a ponte
 * do fosso desviando das bolas de fogo do dragao (pulando as baixas
 * e abaixando sob as altas), entra no castelo e saqueia os tesouros
 * da sala desviando das chamas do dragao guardiao; sair pela porta
 * com todos os tesouros avanca o nivel (dragao mais rapido, mais
 * bolas). Nenhum codigo, grafico ou som do cartucho original foi
 * copiado; desenhos, regras numericas e sons sao originais, feitos
 * para o hardware do MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Conjunto MC 1000 Software (conversoes dos principais jogos do
 * Atari 2600). Motor reaproveitado dos portes anteriores
 * (Freeway/H.E.R.O./Pitfall!/Beamrider MC-1000, provados no
 * MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6 porque a leitura do jogo e por cor: dragao e telhados
 *    vermelhos, fogo e tesouros amarelos, principe e margens
 *    verdes, ceu e fosso azuis. Em RG6 (256x192, 2 cores) a bola
 *    de fogo (desviar), o tesouro (pegar) e o dragao (evitar)
 *    seriam todos brancos sobre preto, distinguiveis so pela
 *    forma; e a ponte e a sala sao cenas largas de posicoes
 *    discretas que cabem nos 128 px. Custo declarado do CG6:
 *    sprites mais grossos e castelo menos detalhado que no RG6.
 *  - Desenho incremental: cenario desenhado uma vez por fase;
 *    cada entidade apaga so a sua caixa anterior, repintando o
 *    cenario procedural recortado naquela caixa.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q e o baixo/abaixar); M/espaco = teclado
 *    (Q pula, A abaixa, O/P lados, M/espaco tambem pula). Sem
 *    isso Q geraria sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: esquerda/direita andar; cima ou fogo = pular (ponte)
 * e subir (sala); baixo = abaixar (ponte) e descer (sala).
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
#define BRIDGE_Y    150     /* topo do tabuleiro da ponte */
#define GROUND_Y    136     /* principe em pe na ponte (14 px) */
#define FLOOR_Y     168     /* piso da sala do tesouro */
#define NBALL       6
#define NTREAS      8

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
    char buf[8];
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
 * Canal A: tons. Ruido no canal C: cuspe e morte.
 * 1 pulo 2 cuspe de fogo 3 tesouro 4 morte 5 porta/castelo
 * 6 nivel 7 vida extra 8 clique */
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
        {0, 8, 10, 12, 44, 54, 60, 48, 6};
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static const int sfx_base[9] =
    {0, 700, 500, 300, 790, 300, 720, 220, 900};
static const signed char sfx_slope[9] =
    {0, -60, 30, -18, -15, -5, -9, -4, 0};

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
        ay_noise(10, 9);
    else if (sfx_kind == 4 || sfx_kind == 6)
        ay_noise(sfx_kind == 4 ? 9 : 5, 13);
    else if (sfx_kind == 3)
        ay_noise(20, 5);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int prince_x, prince_y;
unsigned int score;
int lives;
int level;
int phase;                  /* 0 ponte, 1 sala do tesouro */
int treasures_left;
int collected;
int balls_count;
int balls_spawned;
int ball0_x, ball0_y;
int ducking;
int jumping;
int door_open;
int dragon_x, dragon_y;

static unsigned int hi_score;
static unsigned int rng;
static int frame_no;
static unsigned char invuln;
static unsigned char banner;
static unsigned char banner_kind;   /* 0 ponte 1 sala 2 porta 3 nivel */
static unsigned char banner_drawn;
static int spawn_timer;
static unsigned int next_extra;
static signed char prince_vy;
static signed char prince_dir;
static signed char dragon_dir;
static unsigned char dragon_timer;
static unsigned char expl_on, expl_t;
static int expl_x, expl_y;
static int expl_px, expl_py, expl_pw;
static unsigned char expl_drawn;

struct ball {
    unsigned char on, drawn;
    int x, y, px, py, lane;
    signed char vx, vy;
};
static struct ball balls[NBALL];

static const unsigned char treas_x[NTREAS] =
    { 20, 52, 84, 28, 60, 92, 14, 106 };
static const unsigned char treas_y[NTREAS] =
    { 50, 50, 50, 94, 94, 94, 156, 156 };
static unsigned char treas_taken[NTREAS];

static int ppx, ppy, ppw, pph;
static unsigned char pdrawn;
static int dpx, dpy, dpw, dph;
static unsigned char ddrawn;

static int rnd(int n)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)(rng % (unsigned int)n);
}

/* ---------------- cenario procedural recortado -------------------
 * draw_static desenha com recorte (clip): tela inteira na troca de
 * fase, ou so a caixa apagada de uma entidade (incremental). */
static int clip_x0, clip_y0, clip_x1, clip_y1;

static void crect(int x, int y, int w, int h, unsigned char c)
{
    if (x < clip_x0) { w -= clip_x0 - x; x = clip_x0; }
    if (y < clip_y0) { h -= clip_y0 - y; y = clip_y0; }
    if (x + w > clip_x1) w = clip_x1 - x;
    if (y + h > clip_y1) h = clip_y1 - y;
    if (w > 0 && h > 0)
        rect_fast(x, y, w, h, c);
}

static int clip_hit(int x, int y, int w, int h)
{
    return x < clip_x1 && x + w > clip_x0 &&
           y < clip_y1 && y + h > clip_y0;
}

static void cplot(int x, int y, unsigned char c)
{
    if (x >= clip_x0 && x < clip_x1 && y >= clip_y0 && y < clip_y1)
        plot(x, y, c);
}

static void draw_treasure(int i)
{
    int x = treas_x[i], y = treas_y[i];
    unsigned char c = (i & 1) ? COL_RED : COL_YELLOW;
    crect(x + 2, y, 4, 2, c);                   /* fecho / ponta */
    crect(x, y + 2, 8, 6, c);                   /* saco / gema */
    crect(x + 2, y + 4, 4, 2,
          (i & 1) ? COL_YELLOW : COL_RED);      /* brilho */
}

static void draw_bridge_scene(void)
{
    int x, y, i;
    crect(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);        /* ceu */
    if (clip_y0 < 50) {
        crect(4, 20, 12, 12, COL_YELLOW);               /* sol */
        crect(6, 18, 8, 16, COL_YELLOW);
        for (i = 0; i < 6; i++) {                       /* nuvens */
            x = 26 + i * 17;
            y = 22 + (i & 1) * 12;
            if (clip_hit(x, y - 3, 12, 7)) {
                crect(x, y, 12, 4, COL_GREEN);
                crect(x + 3, y - 3, 6, 3, COL_GREEN);
            }
        }
        if (clip_y1 <= 110)
            return;                 /* caixa so de ceu */
    }
    if (clip_x1 > 99 && clip_y0 < 150) {                /* castelo */
    crect(100, 150, 28, 42, COL_GREEN);                 /* margem dir */
    /* castelo a direita */
    crect(102, 66, 26, 84, COL_YELLOW);
    crect(100, 48, 12, 102, COL_YELLOW);                /* torre esq */
    crect(118, 40, 10, 110, COL_YELLOW);                /* torre dir */
    crect(99, 44, 14, 3, COL_RED);                      /* telhados */
    crect(102, 41, 8, 3, COL_RED);
    crect(117, 36, 12, 3, COL_RED);
    crect(120, 33, 6, 3, COL_RED);
    crect(104, 38, 4, 8, COL_RED);
    crect(121, 30, 4, 8, COL_RED);
    for (x = 102; x < 128; x += 6)                      /* ameias */
        crect(x, 62, 3, 4, COL_YELLOW);
    crect(104, 58, 4, 7, COL_BLUE);                     /* janelas */
    crect(121, 50, 4, 7, COL_BLUE);
    crect(112, 82, 5, 8, COL_RED);
    crect(104, 96, 4, 7, COL_BLUE);
    crect(108, 124, 14, 26, COL_BLUE);                  /* porta */
    crect(110, 122, 10, 4, COL_BLUE);
    crect(111, 128, 3, 22, COL_GREEN);
    crect(116, 128, 3, 22, COL_GREEN);
    cplot(115, 140, COL_YELLOW);
    }
    if (clip_x1 > 100 && clip_y1 > 150)
        crect(100, 150, 28, 42, COL_GREEN);             /* margem dir */
    if (clip_x0 < 16) {
        crect(0, 118, 16, 32, COL_GREEN);               /* margem esq */
        crect(0, 112, 10, 8, COL_GREEN);
        crect(0, 150, 14, 42, COL_GREEN);
    }
    if (clip_y1 <= 140)
        return;
    /* fosso */
    if (clip_y1 > 158 && clip_x0 < 102) {
        crect(14, 158, 88, 34, COL_GREEN);
        for (y = 163; y < 190; y += 7) {
            if (y + 2 <= clip_y0 || y >= clip_y1)
                continue;
            for (x = 16 + ((y / 7) & 1) * 6; x < 100; x += 12)
                if (x + 6 > clip_x0 && x < clip_x1)
                    crect(x, y, 6, 2, COL_BLUE);
        }
    }
    /* ponte */
    crect(8, BRIDGE_Y, 96, 5, COL_YELLOW);
    for (x = 10; x < 104; x += 8)
        if (x + 2 > clip_x0 && x < clip_x1)
            crect(x, BRIDGE_Y, 2, 5, COL_RED);
    crect(8, BRIDGE_Y + 5, 96, 2, COL_RED);
    for (x = 16; x < 104; x += 16)
        if (x + 3 > clip_x0 && x < clip_x1)
            crect(x, BRIDGE_Y + 7, 3, 18, COL_YELLOW);  /* pilares */
    crect(8, 140, 96, 2, COL_RED);                      /* corda */
    for (x = 12; x < 104; x += 16)
        if (x + 2 > clip_x0 && x < clip_x1)
            crect(x, 140, 2, 10, COL_YELLOW);
}

static void draw_room_scene(void)
{
    int x, y, i;
    crect(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);        /* parede */
    for (y = 24; y < 168; y += 14) {                    /* tijolos */
        if (y < clip_y0 || y >= clip_y1)
            continue;
        for (x = 8; x < 124; x += 12)
            if (x + 6 >= clip_x0 && x < clip_x1)
                cplot(x + ((y / 14) & 1) * 6, y, COL_GREEN);
    }
    crect(0, HUD_H, 128, 4, COL_GREEN);
    crect(0, HUD_H, 5, 178, COL_GREEN);
    crect(123, HUD_H, 5, 178, COL_GREEN);
    /* porta de saida no alto a direita */
    if (clip_hit(104, 30, 18, 30)) {
    crect(104, 30, 18, 30, COL_YELLOW);
    crect(107, 33, 12, 27, door_open ? COL_GREEN : COL_BLUE);
    if (!door_open)
        for (x = 109; x < 119; x += 4)
            crect(x, 33, 2, 27, COL_RED);               /* grades */
    else
        crect(111, 40, 4, 12, COL_YELLOW);              /* luz da saida */
    }
    /* plataformas e escadas */
    crect(6, 60, 116, 4, COL_YELLOW);
    crect(6, 104, 116, 4, COL_YELLOW);
    for (i = 0; i < 3; i++) {
        x = 14 + i * 48;
        if (!clip_hit(x, 64, 8, 104))
            continue;
        crect(x, 64, 2, 104, COL_GREEN);
        crect(x + 6, 64, 2, 104, COL_GREEN);
        for (y = 70; y < 166; y += 9)
            if (y + 2 > clip_y0 && y < clip_y1)
                crect(x, y, 8, 2, COL_GREEN);
    }
    if (clip_y1 > FLOOR_Y) {
    crect(0, FLOOR_Y, 128, 24, COL_YELLOW);             /* piso */
    for (x = 4; x < 128; x += 12)
        if (x + 2 > clip_x0 && x < clip_x1)
            crect(x, FLOOR_Y, 2, 24, COL_RED);
    crect(34, 178, 60, 10, COL_RED);                    /* tapete */
    crect(38, 181, 52, 4, COL_GREEN);
    }
    for (i = 0; i < NTREAS; i++)
        if (!treas_taken[i] &&
            clip_hit(treas_x[i], treas_y[i], 8, 8))
            draw_treasure(i);
}

static void draw_static(void)
{
    if (phase == 0)
        draw_bridge_scene();
    else
        draw_room_scene();
}

static void draw_static_full(void)
{
    clip_x0 = 0; clip_y0 = HUD_H; clip_x1 = 128; clip_y1 = 192;
    draw_static();
}

static void erase_box(int x, int y, int w, int h)
{
    clip_x0 = x; clip_y0 = y; clip_x1 = x + w; clip_y1 = y + h;
    if (clip_x0 < 0) clip_x0 = 0;
    if (clip_y0 < HUD_H) clip_y0 = HUD_H;
    if (clip_x1 > 128) clip_x1 = 128;
    if (clip_y1 > 192) clip_y1 = 192;
    if (clip_x1 > clip_x0 && clip_y1 > clip_y0)
        draw_static();
}

/* ---------------- HUD e placar do modo de jogo ------------------- */
static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static int hud_score, hud_lives, hud_level, hud_treas, hud_phase;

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
        draw_text(2, 1, "PONTOS", COL_GREEN, 1);
        draw_text(82, 1, "NIVEL", COL_GREEN, 1);
        draw_text(2, 7, "FALTAM", COL_GREEN, 1);
        draw_text(92, 7, "VIDAS", COL_GREEN, 1);
        hud_score = hud_lives = hud_level = hud_treas = hud_phase = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        hud_val(28, 1, 24, score, 6);
        mirror_score();
    }
    if (level != hud_level) {
        hud_level = level;
        hud_val(106, 1, 12, (unsigned int)level, 2);
    }
    if (treasures_left != hud_treas) {
        hud_treas = treasures_left;
        hud_val(28, 7, 8, (unsigned int)treasures_left, 1);
    }
    if (phase != hud_phase) {
        hud_phase = phase;
        rect_fast(44, 7, 44, 5, COL_BLUE);
        draw_text(44, 7, phase ? "SALA" : "PONTE", COL_YELLOW, 1);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(114, 7, 14, 5, COL_BLUE);
        for (i = 0; i < lives && i < 3; i++) {
            rect_fast(115 + i * 5, 9, 3, 3, COL_GREEN);
            rect_fast(116 + i * 5, 7, 1, 2, COL_YELLOW);
        }
    }
}

/* ---------------- desenho das entidades (formas originais) ------- */
static void draw_prince(void)
{
    int x = prince_x, y = prince_y;
    if (ducking) {
        rect_fast(x + 1, y + 6, 8, 5, COL_GREEN);       /* corpo baixo */
        rect_fast(x + 7, y + 4, 4, 4, COL_YELLOW);      /* cabeca */
        rect_fast(x + 7, y + 3, 4, 2, COL_RED);         /* chapeu */
        rect_fast(x + 1, y + 11, 4, 3, COL_RED);        /* pernas */
        rect_fast(x + 6, y + 11, 4, 3, COL_RED);
        return;
    }
    rect_fast(x + 2, y, 5, 2, COL_RED);                 /* chapeu */
    rect_fast(x + 2, y + 2, 5, 4, COL_YELLOW);          /* rosto */
    rect_fast(x + 1, y + 6, 7, 5, COL_GREEN);           /* tunica */
    rect_fast(x + 3, y + 6, 3, 5, COL_YELLOW);          /* peito */
    if (prince_dir > 0)
        rect_fast(x + 8, y + 6, 3, 6, COL_RED);         /* escudo */
    else
        rect_fast(x - 2, y + 6, 3, 6, COL_RED);
    if (jumping) {
        rect_fast(x + 1, y + 11, 3, 3, COL_RED);
        rect_fast(x + 5, y + 11, 3, 2, COL_RED);
    } else if ((frame_no >> 2) & 1) {
        rect_fast(x + 1, y + 11, 3, 3, COL_RED);        /* passo */
        rect_fast(x + 6, y + 11, 3, 3, COL_RED);
    } else {
        rect_fast(x + 3, y + 11, 3, 3, COL_RED);
    }
}

static void draw_dragon(void)
{
    int x = dragon_x, y = dragon_y;
    int flap = (frame_no >> 3) & 1;
    if (phase == 0) {                                   /* voando */
        rect_fast(x - 6, y + 8, 22, 8, COL_RED);        /* corpo */
        rect_fast(x - 16, y + 6, 11, 7, COL_RED);       /* cabeca */
        rect_fast(x - 19, y + 9, 4, 3, COL_YELLOW);     /* focinho */
        plot(x - 13, y + 8, COL_YELLOW);                /* olho */
        rect_fast(x - 12, y + 3, 3, 4, COL_YELLOW);     /* chifre */
        rect_fast(x - 2, y + 13, 14, 3, COL_YELLOW);    /* barriga */
        if (flap) {                                     /* asa p/ cima */
            rect_fast(x + 2, y - 4, 12, 12, COL_YELLOW);
            rect_fast(x + 8, y - 8, 7, 5, COL_YELLOW);
        } else {                                        /* asa p/ baixo */
            rect_fast(x + 2, y + 12, 12, 6, COL_YELLOW);
        }
        rect_fast(x + 16, y + 6, 10, 4, COL_RED);       /* cauda */
        rect_fast(x + 24, y + 3, 4, 5, COL_YELLOW);
        rect_fast(x + 2, y + 16, 10, 3, COL_RED);       /* patas */
    } else {                                            /* guardiao */
        rect_fast(x - 14, y + 10, 28, 14, COL_RED);     /* corpo */
        rect_fast(x - 8, y + 14, 16, 10, COL_YELLOW);   /* barriga */
        rect_fast(x - 10, y, 14, 11, COL_RED);          /* cabeca */
        rect_fast(x - 14, y + 6, 6, 4, COL_YELLOW);     /* focinho */
        plot(x - 6, y + 4, COL_YELLOW);
        plot(x + 1, y + 4, COL_YELLOW);
        rect_fast(x - 8, y - 4, 3, 5, COL_YELLOW);      /* chifres */
        rect_fast(x + 1, y - 4, 3, 5, COL_YELLOW);
        if (flap) {
            rect_fast(x + 12, y - 2, 12, 10, COL_YELLOW);
            rect_fast(x - 24, y - 2, 12, 10, COL_YELLOW);
        } else {
            rect_fast(x + 12, y + 4, 12, 9, COL_YELLOW);
            rect_fast(x - 24, y + 4, 12, 9, COL_YELLOW);
        }
        rect_fast(x - 16, y + 22, 8, 4, COL_RED);       /* patas */
        rect_fast(x + 8, y + 22, 8, 4, COL_RED);
        rect_fast(x + 14, y + 18, 12, 4, COL_RED);      /* cauda */
    }
}

static void draw_ball(struct ball *b)
{
    rect_fast(b->x, b->y, 6, 6, COL_RED);
    rect_fast(b->x + 1, b->y + 1, 4, 4, COL_YELLOW);
    if ((frame_no & 2) == 0)
        plot(b->x + 2, b->y + 2, COL_RED);
    rect_fast(b->x + 6, b->y + 2, 3, 2, COL_YELLOW);    /* rastro */
}

static void erase_entities(void)
{
    int i;
    if (pdrawn) { erase_box(ppx, ppy, ppw, pph); pdrawn = 0; }
    if (ddrawn) { erase_box(dpx, dpy, dpw, dph); ddrawn = 0; }
    for (i = 0; i < NBALL; i++)
        if (balls[i].drawn) {
            erase_box(balls[i].px, balls[i].py, 10, 7);
            balls[i].drawn = 0;
        }
    if (expl_drawn) {
        erase_box(expl_px, expl_py, expl_pw, expl_pw);
        expl_drawn = 0;
    }
}

static void draw_entities(void)
{
    int i;
    draw_dragon();
    if (phase == 0) {
        dpx = dragon_x - 20; dpy = dragon_y - 10;
        dpw = 49; dph = 31;
    } else {
        dpx = dragon_x - 25; dpy = dragon_y - 5;
        dpw = 52; dph = 32;
    }
    ddrawn = 1;
    for (i = 0; i < NBALL; i++)
        if (balls[i].on) {
            draw_ball(&balls[i]);
            balls[i].px = balls[i].x;
            balls[i].py = balls[i].y;
            balls[i].drawn = 1;
        }
    if (expl_on) {
        int r = 3 + expl_t / 2;
        rect_fast(expl_x - r, expl_y - r / 2, r * 2, r, COL_RED);
        rect_fast(expl_x - r / 2, expl_y - r / 4, r, r / 2,
                  COL_YELLOW);
        expl_px = expl_x - r - 1;
        expl_py = expl_y - r / 2 - 1;
        expl_pw = r * 2 + 2;
        expl_drawn = 1;
    }
    if (invuln == 0 || (frame_no & 4)) {
        draw_prince();
        ppx = prince_x - 3; ppy = prince_y - 3;
        ppw = 15; pph = 18; pdrawn = 1;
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
        next_extra += 5000U;
        if (lives < 5) {
            lives++;
            sfx_start(7);
        }
    }
}

static void clear_balls(void)
{
    memset(balls, 0, sizeof(balls));
    balls_count = 0;
    ball0_x = -1;
    ball0_y = -1;
}

static void setup_phase(int new_phase)
{
    int i;
    phase = new_phase;
    clear_balls();
    expl_on = 0;
    ducking = 0;
    jumping = 0;
    prince_vy = 0;
    prince_dir = 1;
    invuln = 60;
    spawn_timer = 55;
    dragon_timer = 0;
    if (phase == 0) {
        prince_x = 10;
        prince_y = GROUND_Y;
        dragon_x = 78;
        dragon_y = 34;
        dragon_dir = 1;
        treasures_left = NTREAS;
        collected = 0;
        door_open = 0;
        for (i = 0; i < NTREAS; i++)
            treas_taken[i] = 0;
        banner_kind = 0;
    } else {
        prince_x = 10;
        prince_y = FLOOR_Y - 14;
        dragon_x = 64;
        dragon_y = FLOOR_Y - 26;
        dragon_dir = 1;
        banner_kind = 1;
    }
    banner = 55;
    banner_drawn = 0;
    pdrawn = ddrawn = expl_drawn = 0;
    draw_static_full();
    draw_hud(1);
}

static void draw_banner(void)
{
    if (banner_kind == 0) {
        draw_text_c(56, "ATRAVESSE A PONTE", COL_RED, 1);
        draw_text_c(65, "PULE OU ABAIXE DO FOGO", COL_YELLOW, 1);
    } else if (banner_kind == 1) {
        draw_text_c(20, "SALA DO TESOURO", COL_YELLOW, 1);
    } else if (banner_kind == 2) {
        draw_text_c(20, "PORTA ABERTA!", COL_YELLOW, 1);
    } else {
        draw_text_c(56, "NIVEL", COL_YELLOW, 2);
        draw_num(58, 70, (unsigned int)level, 2, COL_GREEN);
    }
}

static int max_balls(void)
{
    int m = 2 + level;
    return m > NBALL ? NBALL : m;
}

static void spawn_ball(void)
{
    int i;
    for (i = 0; i < NBALL; i++)
        if (!balls[i].on) {
            struct ball *b = &balls[i];
            b->on = 1;
            b->drawn = 0;
            balls_spawned++;
            if (phase == 0) {
                /* sai da boca do dragao e desce ate a faixa:
                 * alta (abaixar) ou baixa (pular) */
                b->x = dragon_x - 22;
                b->y = dragon_y + 9;
                b->lane = rnd(2) ? 136 : 145;
                b->vx = (signed char)-(2 + (level > 2) +
                                       (level > 4));
                b->vy = 2;
            } else {
                b->x = dragon_x - 8;
                b->y = dragon_y + 2;
                b->lane = 0;
                b->vx = (signed char)(prince_x + 4 > dragon_x ? 1 :
                        (prince_x + 4 < dragon_x - 16 ? -1 : 0));
                if (rnd(3) == 0)
                    b->vx = (signed char)(rnd(3) - 1);
                b->vy = (signed char)-(2 + (level > 2));
            }
            sfx_start(2);
            return;
        }
}

static int prince_hit_ball(struct ball *b)
{
    int top = ducking ? prince_y + 6 : prince_y;
    return b->x + 5 > prince_x + 1 && b->x < prince_x + 8 &&
           b->y + 5 > top && b->y < prince_y + 13;
}

/* um passo de jogo (~1/30 s); devolve 1 se o principe morreu */
static int update_step(int input, int jump_edge)
{
    int i;
    /* dragao patrulha */
    if (++dragon_timer >= (level >= 3 ? 1 : 2)) {
        dragon_timer = 0;
        dragon_x += dragon_dir;
        if (phase == 0) {
            if (dragon_x > 94) dragon_dir = -1;
            if (dragon_x < 62) dragon_dir = 1;
            dragon_y = 32 + ((frame_no >> 4) & 3);
        } else {
            if (dragon_x > 90) dragon_dir = -1;
            if (dragon_x < 38) dragon_dir = 1;
        }
    }
    if (phase == 0) {
        ducking = (input & MOVE_DOWN) && !jumping;
        if (!ducking) {
            if (input & MOVE_LEFT)  { prince_x -= 2; prince_dir = -1; }
            if (input & MOVE_RIGHT) { prince_x += 2; prince_dir = 1; }
        }
        if (prince_x < 2) prince_x = 2;
        if (jump_edge && !jumping && !ducking) {
            jumping = 1;
            prince_vy = -6;
            sfx_start(1);
        }
        if (jumping) {
            prince_y += prince_vy;
            prince_vy++;
            if (prince_y >= GROUND_Y) {
                prince_y = GROUND_Y;
                jumping = 0;
            }
        }
        if (prince_x >= 102) {                  /* entrou no castelo */
            add_score(200);
            sfx_start(5);
            setup_phase(1);
            return 0;
        }
    } else {
        ducking = 0;
        if (input & MOVE_LEFT)  { prince_x -= 2; prince_dir = -1; }
        if (input & MOVE_RIGHT) { prince_x += 2; prince_dir = 1; }
        if (input & MOVE_UP)    prince_y -= 2;
        if (input & MOVE_DOWN)  prince_y += 2;
        if (prince_x < 6) prince_x = 6;
        if (prince_x > 112) prince_x = 112;
        if (prince_y < 26) prince_y = 26;
        if (prince_y > FLOOR_Y - 14) prince_y = FLOOR_Y - 14;
        /* tesouros */
        for (i = 0; i < NTREAS; i++)
            if (!treas_taken[i] &&
                prince_x + 8 > treas_x[i] &&
                prince_x < treas_x[i] + 8 &&
                prince_y + 13 > treas_y[i] &&
                prince_y < treas_y[i] + 8) {
                treas_taken[i] = 1;
                treasures_left--;
                collected++;
                add_score(100);
                sfx_start(3);
                erase_box(treas_x[i] - 1, treas_y[i] - 1, 10, 10);
                if (treasures_left == 0) {
                    door_open = 1;
                    banner = 55;
                    banner_kind = 2;
                    banner_drawn = 0;
                    erase_box(103, 29, 20, 32);
                    sfx_start(5);
                }
            }
        /* porta de saida */
        if (door_open && prince_x + 8 > 107 && prince_x < 119 &&
            prince_y + 13 > 33 && prince_y < 60) {
            add_score(500);
            sfx_start(6);
            level++;
            setup_phase(0);
            banner_kind = 3;
            return 0;
        }
        /* encostar no guardiao tambem mata */
        if (invuln == 0 && prince_y + 13 > dragon_y + 8 &&
            prince_x + 8 > dragon_x - 20 &&
            prince_x < dragon_x + 20)
            return 1;
    }
    /* bolas de fogo */
    if (spawn_timer > 0)
        spawn_timer--;
    else if (balls_count < max_balls()) {
        spawn_ball();
        spawn_timer = 32 - level * 3;
        if (spawn_timer < 15)
            spawn_timer = 15;
        spawn_timer += rnd(16);
    }
    balls_count = 0;
    ball0_x = -1;
    for (i = 0; i < NBALL; i++)
        if (balls[i].on) {
            struct ball *b = &balls[i];
            b->x += b->vx;
            if (phase == 0 && b->y < b->lane) {
                b->y += b->vy;
                if (b->y > b->lane)
                    b->y = b->lane;
            } else if (phase == 1) {
                b->y += b->vy;
            }
            if (b->x < -8 || b->x > 130 || b->y < HUD_H) {
                b->on = 0;
                continue;
            }
            balls_count++;
            if (ball0_x < 0) {
                ball0_x = b->x;
                ball0_y = b->y;
            }
            if (invuln == 0 && prince_hit_ball(b))
                return 1;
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
    start_explosion(prince_x + 4, prince_y + 7);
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
    level = 1;
    balls_spawned = 0;
    next_extra = 5000U;
    rng ^= ticks | 1U;
    setup_phase(0);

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
            int jump_edge = step == 0 &&
                ((input & (MOVE_UP | MOVE_FIRE)) &&
                 !(prev_input & (MOVE_UP | MOVE_FIRE)));
            died = update_step(input, jump_edge);
        }
        prev_input = input;
        if (died) {
            lives--;
            draw_hud(0);
            death_animation();
            if (lives <= 0)
                return 0;
            /* renasce na mesma fase; tesouros pegos ficam pegos */
            clear_balls();
            ducking = 0;
            jumping = 0;
            prince_vy = 0;
            invuln = 90;
            spawn_timer = 60;
            if (phase == 0) {
                prince_x = 10;
                prince_y = GROUND_Y;
            } else {
                prince_x = 10;
                prince_y = FLOOR_Y - 14;
            }
            pdrawn = ddrawn = expl_drawn = 0;
            draw_static_full();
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
                draw_static_full();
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

static void draw_title(void)
{
    int i;
    score = 0; lives = 3; level = 1; phase = 0;
    treasures_left = NTREAS; collected = 0; door_open = 0;
    ducking = 0; jumping = 0; invuln = 0;
    for (i = 0; i < NTREAS; i++)
        treas_taken[i] = 0;
    clear_balls();
    prince_x = 34; prince_y = GROUND_Y; prince_dir = 1;
    dragon_x = 80; dragon_y = 34;
    draw_static_full();
    draw_hud(1);
    shadow_text(20, "DRAGONFIRE", 2);
    draw_dragon();
    {
        struct ball demo;
        demo.x = 52; demo.y = 136;
        draw_ball(&demo);
        demo.x = 64; demo.y = 145;
        draw_ball(&demo);
    }
    draw_prince();
    rect_fast(0, 92, 128, 40, COL_BLUE);
    draw_text_c(94, "ATRAVESSE A PONTE", COL_YELLOW, 1);
    draw_text_c(103, "SAQUEIE OS TESOUROS", COL_GREEN, 1);
    draw_text_c(112, "Q PULA  A ABAIXA  O P ANDA", COL_GREEN, 1);
    draw_text_c(121, "MARCELO COELHO SILVA", COL_YELLOW, 1);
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
    over_row(100, "NIVEL", (unsigned int)level, 2);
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

/*
 * BMX AIRMASTER MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada no classico de bicicleta no half-pipe do Atari 2600:
 * bombear nas paredes para ganhar altura, manobras aereas com
 * giros e combinacoes de direcao/botao pontuando conforme a
 * altura e a dificuldade, aterrissagem limpa ou queda e tempo
 * limitado por rodada. Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos, regras numericas e
 * sons sao originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva. Conjunto MC 1000 Software
 * (conversoes dos principais jogos do Atari 2600).
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * California Games/Beamrider MC-1000, provados no MAME4droid):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado
 *    em MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e
 *    nao RG6/HGR porque a cena se le por cor: ceu azul,
 *    arquibancada e chao verdes, parede do half-pipe amarela,
 *    coping, bicicleta e detalhes vermelhos. O RG6 (256x192,
 *    2 cores) daria rodas e raios mais finos, mas parede, ceu
 *    e bicicleta virariam tudo branco sobre preto e a altura
 *    do aereo perderia a referencia de cor da borda.
 *  - Desenho incremental: fundo desenhado uma vez; a bicicleta
 *    apaga so a sua caixa anterior, repintando o fundo
 *    procedural do half-pipe na caixa.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q e o baixo); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco fogo). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 */
#include <stdint.h>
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
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}},
    {'B', {6,5,6,5,6}}, {'J', {1,1,1,5,2}},
    {'K', {5,5,6,5,5}}, 
    {'X', {5,5,2,5,5}}, 
    {'+', {0,2,7,2,0}},
    {'>', {4,2,1,2,4}}, {'/', {1,1,2,4,4}},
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
    int n = 0;
    while (s[n]) n++;
    return n * 4 * scale - scale;
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((128 - text_w(s, scale)) / 2, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits, unsigned char c)
{
    char buf[8];   /* 6 digitos + NUL (buf[6] estourava) */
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
    next_frame += 12;                   /* ~30 fps */
    if ((int)(ticks - next_frame) > 12)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0)
        ;
}


/* ---------------- som: efeitos originais no AY ----------------
 * Canal A: tons. Ruido no canal C: quedas.
 * 1 blip 2 queda 3 subida 4 fanfarra 5 clique */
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

static void ay_init(void)
{
    ay_write(7, AY_MIXER);
    ay_tone(0, 0, 0);
    ay_tone(1, 0, 0);
    ay_tone(2, 0, 0);
    sfx_frames = 0;
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_tone(2, 0, 0);
    sfx_frames = 0;
}

/* 1 blip 2 queda (ruido) 3 subida 4 fanfarra 5 clique */
static void sfx_start(int kind)
{
    static const unsigned char dur[6] = {0, 7, 20, 26, 54, 6};
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static const int sfx_base[6] = {0, 480, 680, 130, 300, 900};
static const signed char sfx_slope[6] = {0, -55, -22, 19, -5, 0};

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        sound_off();
        return;
    }
    ay_tone(0, sfx_base[sfx_kind] + sfx_slope[sfx_kind] * sfx_frames,
            11);
    if (sfx_kind == 2) {
        ay_write(6, 16 - sfx_frames / 2);
        ay_write(10, 13);
    }
}


/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int game_state;             /* 0 titulo, 1 rodada, 2 fim de rodada */
unsigned int score;         /* pontos da rodada */
unsigned int best_score;    /* recorde enquanto ligado */
int time_left;              /* passos restantes da rodada */
int player_x, player_y;     /* bicicleta (rodas) */
int tricks;                 /* manobras da rodada */
int falls;                  /* quedas da rodada */
int air_state;              /* 0 no U, 1 no ar, 2 caido */
int speed_v;                /* velocidade ao longo do U */
int height_v;               /* altura atual acima da borda */
int spin_v;                 /* giro acumulado no aereo (graus) */
int combo_v;                /* manobras no aereo atual */
int last_trick_pts;         /* pontos da ultima manobra */

static unsigned int rng;
static int frame_no;
static unsigned int last_ticks_g;
static int prev_input_g;

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int absi(int v) { return v < 0 ? -v : v; }

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(best_score / 100 > 255 ? 255
                                               : best_score / 100);
}

static void add_pts(int pts)
{
    score += (unsigned int)pts;
    mirror_score();
}
/* ---------------- atleta original por tabelas de retangulos ----
 * (x,y) = pes. pose: 0 em pe, 1 perna a frente, 2 agachado,
 * 3 bracos para cima, 4 bracos abertos. dir: -1/1 (olhar). */
struct rct { signed char x, y; unsigned char w, h, c; };
static void draw_rcts(int bx, int by, const struct rct *t,
                      unsigned char n)
{
    for (; n > 0; n--, t++)
        rect_fast(bx + t->x, by + t->y, t->w, t->h, t->c);
}
static const struct rct ath_base[3] = {
    {-2,-15,5,4,COL_YELLOW}, {-2,-15,5,2,COL_RED},
    {-3,-11,6,5,COL_RED}
};
static const struct rct ath_arms_n[2] = {
    {-5,-11,2,5,COL_YELLOW}, {3,-11,2,5,COL_YELLOW}
};
static const struct rct ath_arms_u[2] = {
    {-6,-17,2,6,COL_YELLOW}, {4,-17,2,6,COL_YELLOW}
};
static const struct rct ath_arms_o[2] = {
    {-7,-10,4,2,COL_YELLOW}, {3,-10,4,2,COL_YELLOW}
};
static const struct rct *ath_arms[5] = {
    ath_arms_n, ath_arms_n, ath_arms_n, ath_arms_u, ath_arms_o
};
static const struct rct ath_legs_n[4] = {
    {-3,-6,3,6,COL_RED}, {1,-6,3,6,COL_RED},
    {-3,-1,3,1,COL_YELLOW}, {1,-1,3,1,COL_YELLOW}
};
static const struct rct ath_legs_k[4] = {
    {-3,-6,3,6,COL_RED}, {0,-6,6,2,COL_RED},
    {5,-6,2,2,COL_YELLOW}, {-3,-1,3,1,COL_YELLOW}
};
static const struct rct ath_legs_c[4] = {
    {-4,-3,3,3,COL_RED}, {1,-3,3,3,COL_RED},
    {-4,-1,3,1,COL_YELLOW}, {1,-1,3,1,COL_YELLOW}
};
static const struct rct *ath_legs[5] = {
    ath_legs_n, ath_legs_k, ath_legs_c, ath_legs_n, ath_legs_n
};

static void draw_athlete(int x, int y, unsigned char pose, int dir)
{
    int oy = pose == 2 ? y + 3 : y;
    draw_rcts(x, oy, ath_base, 3);
    rect_fast(x + (dir > 0 ? 2 : -4), oy - 14, 2, 1, COL_RED);
    draw_rcts(x, oy, ath_arms[pose], 2);
    draw_rcts(x, y, ath_legs[pose], 4);
}

static void draw_sun(int x, int y)
{
    rect_fast(x - 4, y - 2, 9, 5, COL_YELLOW);
    rect_fast(x - 2, y - 4, 5, 9, COL_YELLOW);
}

static const struct rct palm_top[5] = {
    {-8,-26,9,2,COL_GREEN}, {3,-26,9,2,COL_GREEN},
    {-5,-29,7,2,COL_GREEN}, {3,-29,7,2,COL_GREEN},
    {1,-24,3,3,COL_YELLOW}
};
static void draw_palm(int x, int y)         /* base em (x,y) */
{
    unsigned char i;
    for (i = 0; i < 22; i++)
        rect_fast(x + i / 6, y - i, 2, 1, COL_RED);
    draw_rcts(x, y, palm_top, 5);
}

/* y da superficie do half-pipe na coluna x: fundo plano entre
 * 40 e 88 (y=164), paredes curvas ate a borda (y=77) */
#define LIP_Y 77
static int ramp_y(int x)
{
    int d = x < 40 ? 40 - x : x > 88 ? x - 88 : 0;
    if (d > 28) d = 28;
    return 164 - d * d / 9;
}

/* apaga uma caixa repintando o fundo procedural do half-pipe
 * (desenho incremental, segmentos verticais por coluna) */
static int eb_x, eb_y, eb_w, eb_y1, eb_px;
static void seg(int top, int bot, unsigned char c)
{
    if (top < eb_y) top = eb_y;
    if (bot > eb_y1) bot = eb_y1;
    if (bot > top)
        rect_fast(eb_px, top, 1, bot - top, c);
}

static void erase_box(int x, int y, int w, int h)
{
    int px, py;
    if (x < 0) { w += x; x = 0; }
    if (y < HUD_H) { h -= HUD_H - y; y = HUD_H; }
    if (x + w > 128) w = 128 - x;
    if (y + h > 192) h = 192 - y;
    if (w <= 0 || h <= 0)
        return;
    eb_x = x; eb_y = y; eb_w = w; eb_y1 = y + h;
    for (px = x; px < x + w; px++) {
        int ry = (px >= 8 && px <= 120) ? ramp_y(px) : 164;
        eb_px = px;
        seg(y, 32, COL_BLUE);               /* ceu */
        seg(32, 46, COL_GREEN);             /* arquibancada */
        seg(46, ry, COL_BLUE);
        if (px >= 8 && px <= 120)
            seg(ry, ry + 10, COL_YELLOW);   /* parede */
        seg(ry + 10, 192, COL_GREEN);
        if (px >= 9 && px <= 13)
            seg(72, 77, COL_RED);           /* coping esquerdo */
        if (px >= 114 && px <= 118)
            seg(72, 77, COL_RED);           /* coping direito */
        if (y < 46)
            for (py = 34; py < 44; py += 4)
                if (py >= y && py < eb_y1 && ((px + py) & 3) == 0)
                    plot(px, py, (px & 4) ? COL_YELLOW : COL_RED);
    }
    if (x < 24 && x + w > 8 && y < 32 && eb_y1 > 16)
        draw_sun(16, 24);
}

/* ---------------- HUD, aviso e bicicleta ---------------- */
static int hud_pts, hud_time;

static void hud_val(int x, int w, unsigned int v, int digits)
{
    rect_fast(x, 4, w, 5, COL_BLUE);
    draw_num(x, 4, v, digits, COL_YELLOW);
}

static void hud_draw(int force)
{
    int secs = (time_left + 29) / 30;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 4, "BMX", COL_GREEN, 1);
        draw_text(22, 4, "PTS", COL_GREEN, 1);
        draw_text(66, 4, "TEMPO", COL_GREEN, 1);
        hud_pts = hud_time = -1;
    }
    if ((int)score != hud_pts) {
        hud_pts = (int)score;
        hud_val(38, 24, score, 6);
    }
    if (secs != hud_time) {
        hud_time = secs;
        hud_val(90, 12, (unsigned int)secs, 2);
    }
    /* altura do aereo, a direita do relogio */
    rect_fast(106, 4, 20, 5, COL_BLUE);
    if (air_state == 1 && height_v > 0)
        draw_num(106, 4, (unsigned int)height_v, 2, COL_RED);
}

static void shadow_text(int y, const char *txt, int scale)
{
    draw_text_c(y + 2, txt, COL_RED, scale);
    draw_text_c(y, txt, COL_YELLOW, scale);
}

static void banner_show(const char *txt, int pts)
{
    rect_fast(14, 74, 100, pts >= 0 ? 34 : 24, COL_GREEN);
    rect_fast(16, 76, 96, pts >= 0 ? 30 : 20, COL_BLUE);
    draw_text_c(82, txt, COL_YELLOW, 1);
    if (pts >= 0) {
        draw_text(40, 92, "PTS", COL_GREEN, 1);
        draw_num(56, 92, (unsigned int)pts, 6, COL_YELLOW);
    }
}

static void banner_wait(unsigned char steps)
{
    while (steps > 0) {
        steps--;
        sfx_tick(1);
        frame_wait();
        frame_no++;
        (void)read_input();
    }
}

/* bicicleta original: rodas azuis com cubo amarelo, quadro
 * vermelho; o angulo do giro (0..7, passos de 45 graus) move
 * as rodas ao redor do centro */
static const signed char wheel_dx[8] = {7, 5, 0, -5, -7, -5, 0, 5};
static const signed char wheel_dy[8] = {0, 5, 7, 5, 0, -5, -7, -5};

static void draw_wheel(int x, int y)
{
    rect_fast(x - 3, y - 3, 7, 7, COL_RED);
    rect_fast(x - 2, y - 2, 5, 5, COL_YELLOW);
    plot(x, y, COL_BLUE);
    plot(x - 2, y, COL_RED);
    plot(x + 2, y, COL_RED);
    plot(x, y - 2, COL_RED);
    plot(x, y + 2, COL_RED);
}

static void draw_bike(int x, int y, unsigned char pose, int dir,
                      int angle)
{
    int dx = wheel_dx[angle & 7] * (dir < 0 && (angle & 7) == 0
                                    ? -1 : 1);
    int dy = wheel_dy[angle & 7];
    int i;
    draw_wheel(x - dx, y - dy);
    draw_wheel(x + dx, y + dy);
    for (i = -6; i <= 6; i += 2)            /* quadro */
        plot(x + dx * i / 7, y + dy * i / 7 - 3, COL_YELLOW);
    rect_fast(x - 2, y - 6, 5, 2, COL_RED); /* selim/guidom */
    draw_athlete(x, y - 2, pose, dir);
}

/* ================================================================
 * A RODADA (60 s)
 * A bicicleta vai e volta no U. Segurar o fogo subindo a parede
 * bombeia (ganha velocidade e altura); chegar a borda com o
 * fogo SEGURADO faz stall no coping (150 pts) e volta; SOLTAR
 * o fogo antes da borda lanca o aereo.
 * No ar:
 *  - direcao sozinha: manobra basica (100..250 pts);
 *  - direcao + fogo juntos: combinacao (300..500 pts), mais
 *    dificil e mais demorada;
 *  - fogo sozinho: pegada (200 pts);
 *  - segurar esquerda/direita: gira a bicicleta (45 graus por
 *    passo); cada 360 graus completos valem 300 pts.
 * Os pontos da manobra sao multiplicados pela altura acima da
 * borda (x1, x2 ou x3). Cada manobra vale uma vez por aereo e
 * precisa TERMINAR antes da aterrissagem. Pouso limpo (giro
 * alinhado em multiplo de 180 graus, sem manobra em curso, na
 * parede) paga bonus pela altura; giro torto, manobra em curso
 * ou pouso no fundo plano vindo de alto e QUEDA, que custa
 * tempo parado. Esquerda/direita no U inclinam o vai-e-vem.
 * ================================================================ */
static int bk_p16, bk_vp;       /* posicao/velocidade ao longo do U */
static int bk_x16, bk_y16, bk_vx, bk_vy, bk_peak;
static int bk_px, bk_py, bk_angle, bk_spin_acc, bk_spin_t;
static int trk_t, trk_used, flash_t;
static unsigned char bk_pose, bk_fall_t, bk_drawn;
static signed char bk_dir;

static const unsigned char trk_base[9] = {
    3, 3, 5, 2, 4, 8, 8, 10, 6          /* x50 pts */
};
static const unsigned char trk_dur[9] = {
    12, 12, 14, 10, 12, 18, 18, 20, 16
};
static const unsigned char trk_pose[9] = {4, 4, 3, 2, 2, 3, 3, 3, 4};
static const char *trk_name[9] = {
    "CRUZADO", "CRUZADO", "TABLETOP", "LEVANTADO", "PEGADA",
    "CRUZADO+FOGO", "CRUZADO+FOGO", "SEM MAOS", "DEITADO+FOGO"
};

static void flash_trick(int slot, int pts)
{
    erase_box(24, 16, 80, 7);
    draw_text_c(17, trk_name[slot], COL_RED, 1);
    flash_t = 36;
    last_trick_pts = pts;
}

static void do_trick(int slot)
{
    int mult = 1 + height_v / 22;
    int pts;
    if (mult > 3) mult = 3;
    if (trk_used & (1 << slot))
        return;
    trk_used |= 1 << slot;
    trk_t = trk_dur[slot];
    pts = trk_base[slot] * 50 * mult;
    add_pts(pts);
    tricks++;
    combo_v++;
    bk_pose = trk_pose[slot];
    flash_trick(slot, pts);
    sfx_start(slot >= 5 ? 3 : 1);
}

static void bg_draw(void)
{
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    draw_sun(16, 24);
    erase_box(0, 32, 128, 160);
    bk_drawn = 0;
}

static void bike_draw(void)
{
    int x = bk_x16 >> 4, y = bk_y16 >> 4;
    if (flash_t > 0 && --flash_t == 0)
        erase_box(24, 16, 80, 7);
    if (bk_drawn)
        erase_box(bk_px - 13, bk_py - 26, 27, 34);
    draw_bike(x, y, bk_pose, bk_dir, bk_angle);
    player_x = x;
    player_y = y;
    bk_px = x;
    bk_py = y;
    bk_drawn = 1;
}

static void fall(void)
{
    falls++;
    bk_fall_t = 50;
    air_state = 2;
    bk_pose = 2;
    sfx_start(2);
}

static void bike_step(int input, int edge)
{
    int x = bk_x16 >> 4;
    speed_v = bk_vp;
    if (bk_fall_t > 0) {
        if (--bk_fall_t == 0) {             /* drop-in de novo */
            bk_p16 = (x < 64 ? -80 : 80) << 4;
            bk_vp = 0;
            bk_angle = 0;
            air_state = 0;
            bk_pose = 0;
        }
        return;
    }
    if (air_state == 1) {                   /* aereo */
        bk_vy += 3;                         /* gravidade */
        bk_x16 += bk_vx;
        bk_y16 += bk_vy;
        x = bk_x16 >> 4;
        if ((bk_y16 >> 4) < bk_peak)
            bk_peak = bk_y16 >> 4;
        height_v = LIP_Y - (bk_y16 >> 4);
        if (height_v < 0) height_v = 0;
        if (trk_t > 0)
            trk_t--;
        /* manobras: direcao+fogo = combinacao */
        if (edge & (MOVE_LEFT | MOVE_RIGHT | MOVE_UP | MOVE_DOWN)) {
            int slot = (edge & MOVE_LEFT) ? 0 :
                       (edge & MOVE_RIGHT) ? 1 :
                       (edge & MOVE_UP) ? 2 : 3;
            do_trick((input & MOVE_FIRE) ? slot + 5 : slot);
        } else if (edge & MOVE_FIRE) {
            if (input & (MOVE_LEFT | MOVE_RIGHT | MOVE_UP |
                         MOVE_DOWN)) {
                int slot = (input & MOVE_LEFT) ? 0 :
                           (input & MOVE_RIGHT) ? 1 :
                           (input & MOVE_UP) ? 2 : 3;
                do_trick(slot + 5);
            } else
                do_trick(4);                /* pegada */
        }
        /* giro: segurar esquerda/direita */
        if (input & (MOVE_LEFT | MOVE_RIGHT)) {
            if (++bk_spin_t >= 3) {
                bk_spin_t = 0;
                bk_angle = (bk_angle +
                    ((input & MOVE_RIGHT) ? 1 : 7)) & 7;
                spin_v += 45;
                bk_spin_acc += 45;
                if (bk_spin_acc >= 360) {   /* giro completo */
                    int mult = 1 + height_v / 22;
                    if (mult > 3) mult = 3;
                    bk_spin_acc -= 360;
                    add_pts(300 * mult);
                    tricks++;
                    combo_v++;
                    last_trick_pts = 300 * mult;
                    sfx_start(3);
                }
            }
        } else
            bk_spin_t = 0;
        if (x < 10) { bk_x16 = 10 << 4; bk_vx = -bk_vx / 2; }
        if (x > 118) { bk_x16 = 118 << 4; bk_vx = -bk_vx / 2; }
        x = bk_x16 >> 4;
        if (bk_vy > 0 && (bk_y16 >> 4) >= ramp_y(x)) {
            int peak_h = LIP_Y - bk_peak;
            bk_y16 = ramp_y(x) << 4;
            height_v = 0;
            if (trk_t > 0 || (bk_angle & 3) != 0 ||
                (x > 44 && x < 84 && peak_h > 30)) {
                fall();                     /* pouso torto */
            } else {                        /* pouso limpo */
                int mag = 55 + peak_h / 2;
                if (peak_h > 0)
                    add_pts(peak_h * 4);
                if (combo_v >= 2)
                    add_pts(combo_v * 50);
                air_state = 0;
                bk_angle = 0;
                bk_pose = 0;
                sfx_start(5);
                bk_p16 = ((x - 64) * 100 / 52) << 4;
                if (mag > 110) mag = 110;
                bk_vp = x > 64 ? -mag : mag;
            }
        }
        return;
    }
    /* no U: pendulo; fogo subindo a parede bombeia */
    bk_vp -= bk_p16 / 220;
    bk_vp -= bk_vp / 96;                    /* atrito leve */
    if (input & MOVE_LEFT) bk_vp -= 2;
    if (input & MOVE_RIGHT) bk_vp += 2;
    if ((input & MOVE_FIRE) && absi(bk_p16) > 35 << 4 &&
        (bk_vp > 0) == (bk_p16 > 0))
        bk_vp += bk_vp > 0 ? 9 : -9;        /* bombear */
    bk_vp = clampi(bk_vp, -150, 150);
    bk_p16 += bk_vp;
    bk_dir = bk_vp >= 0 ? 1 : -1;
    bk_pose = (input & MOVE_FIRE) ? 2 : 0;
    height_v = 0;
    if (absi(bk_p16) >= 96 << 4 && absi(bk_vp) >= 30) {
        if (input & MOVE_FIRE) {            /* stall no coping */
            add_pts(150);
            tricks++;
            last_trick_pts = 150;
            bk_vp = -bk_vp + bk_vp / 4;
            bk_p16 = (bk_p16 > 0 ? 90 : -90) << 4;
            bk_pose = 3;
            sfx_start(3);
        } else {                            /* lanca o aereo */
            air_state = 1;
            bk_vy = -absi(bk_vp) / 2 - 34;
            bk_vx = -bk_vp / 16;
            trk_used = 0;
            trk_t = 0;
            combo_v = 0;
            spin_v = 0;
            bk_spin_acc = 0;
            bk_spin_t = 0;
            bk_angle = 0;
            bk_peak = bk_y16 >> 4;
            bk_pose = 4;
            sfx_start(3);
        }
    }
    if (bk_p16 > 100 << 4) bk_p16 = 100 << 4;
    if (bk_p16 < -100 << 4) bk_p16 = -100 << 4;
    bk_x16 = (64 + (bk_p16 >> 4) * 52 / 100) << 4;
    bk_y16 = ramp_y(bk_x16 >> 4) << 4;
}

static void play_round(void)
{
    game_state = 1;
    score = 0;
    tricks = 0;
    falls = 0;
    combo_v = 0;
    height_v = 0;
    spin_v = 0;
    last_trick_pts = 0;
    time_left = 60 * 30;
    air_state = 0;
    bk_p16 = -80 << 4;                      /* drop-in */
    bk_vp = 0;
    bk_x16 = (64 + (bk_p16 >> 4) * 52 / 100) << 4;
    bk_y16 = ramp_y(bk_x16 >> 4) << 4;
    bk_vx = bk_vy = 0;
    bk_pose = 0; bk_dir = 1; bk_angle = 0;
    bk_fall_t = 0;
    flash_t = 0;
    mirror_score();
    bg_draw();
    hud_draw(1);
    bike_draw();
    banner_show("RODADA 60S", -1);
    banner_wait(45);
    erase_box(14, 74, 100, 24);
    bk_drawn = 0;
    last_ticks_g = ticks;
    prev_input_g = 0xFFFF;
    while (time_left > 0) {
        int input = read_input();
        int edge = input & ~prev_input_g;
        unsigned int now = ticks;
        int dt = (int)((now - last_ticks_g) / 12U), s;
        last_ticks_g = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        prev_input_g = input;
        for (s = 0; s < dt && time_left > 0; s++) {
            bike_step(input, s == 0 ? edge : 0);
            time_left--;
        }
        bike_draw();
        hud_draw(0);
        sfx_tick(dt);
        frame_wait();
        frame_no++;
    }
    sound_off();
    game_state = 2;
    if (score > best_score)
        best_score = score;
    mirror_score();
    banner_show("FIM DA RODADA", (int)score);
    draw_text_c(112, "RECORDE", COL_RED, 1);
    draw_num(52, 120, best_score, 6, COL_RED);
    sfx_start(4);
    banner_wait(90);
}

/* ---------------- titulo e partida ----------------
 * Quem comeca no titulo escolhe o modo de entrada (M/espaco =
 * teclado, fogo = joystick). */
static void title_screen(void)
{
    int input, prev = 0xFFFF;
    game_state = 0;
    air_state = 0;
    height_v = 0;
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_sun(16, 24);
    erase_box(0, 32, 128, 160);
    shadow_text(6, "BMX", 3);
    shadow_text(24, "AIRMASTER", 2);
    draw_bike(64, 108, 3, 1, 0);            /* aereo no titulo */
    draw_text_c(140, "BOMBEIE E SOLTE NA BORDA", COL_RED, 1);
    draw_text_c(150, "DIRECAO+FOGO MANOBRA", COL_RED, 1);
    draw_text_c(182, "MARCELO COELHO SILVA", COL_BLUE, 1);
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
            rect_fast(8, 162, 112, 8, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(163, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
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
    unsigned char i;
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    for (i = 0; i < 255; i++)
        page[i] = 0xFF;             /* musica/shape/etc. desligados */
    page[255] = 0xFF;
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    for (i = 0; i < 16; i++)
        MC_RECORD[i] = 0;
    *MC_JOB = 0xC9;                 /* RET */
    *MC_SCOREA = 0;
    *MC_SCOREB = 0;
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
    rng = 0xACE1U;                 /* BSS zerada pelo crt0 */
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
        rng ^= ticks | 1U;
        play_round();
    }
    return 0;
}

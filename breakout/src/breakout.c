/*
 * BREAKOUT MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * do Breakout classico de 1978 (Atari 2600): parede de 6 fileiras
 * x 18 tijolos em pares de cor (vermelho 7 pts, amarelo 4, verde
 * 1), raquete, bola que acelera apos 4 e 12 rebotes na raquete e
 * ao atingir as fileiras amarela e vermelha, raquete que encolhe
 * pela metade quando a bola toca o teto atras da parede, 5 bolas
 * e so DUAS paredes por partida (limpar a segunda encerra o jogo:
 * placar maximo 864). Nenhum codigo, grafico ou som do cartucho
 * original foi copiado; desenhos e sons sao originais, feitos
 * para o MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Diferenca para o SUPER BREAKOUT ja no conjunto MC 1000
 * Software: aqui nao ha modos extras (nada de progressivo, duplo
 * ou cavidade) - e o jogo unico de 1978, com 5 bolas, 2 paredes
 * e a pontuacao 7/4/1 do original.
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * MC 1000 Software (Freeway/Pitfall/Super Breakout MC-1000):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6/HGR porque a cor da fileira E a regra (pontos por cor):
 *    o RG6 de 2 cores apagaria a identidade das fileiras e o
 *    jogador nao saberia quanto vale cada tijolo nem por que a
 *    bola acelerou. Fundo azul; tijolos de 5x6 em grade de 6x7,
 *    raquete de 20x4 (10 encolhida) e bola de 3x3 leem bem em
 *    128x192, com fisica em ponto fixo de 1/16 de pixel.
 *  - Desenho incremental: parede desenhada uma vez; tijolo
 *    quebrado apaga so a sua celula; bola e raquete apagam so o
 *    retangulo anterior (a bola redesenha os tijolos que o seu
 *    retangulo tocava). Nada de apagar a tela a cada quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (O/P lados, M/espaco
 *    lanca a bola). Nao misturar no meio da partida.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: esquerda/direita move a raquete; fogo/M/espaco
 * lanca a bola da raquete.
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

#define COLS        18
#define ROWS        6
#define BRICK_X0    10
#define BRICK_W     6
#define BRICK_Y0    40
#define BRICK_PITCH 7
#define BRICK_H     6
#define WALL_L      4
#define WALL_R      124         /* borda direita exclusiva */
#define CEIL_Y      17
#define PADDLE_Y    176
#define PADDLE_H    4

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
    {'J', {7,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'W', {5,5,7,7,5}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}},
    {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {':', {0,2,0,2,0}},
    {'/', {1,1,2,4,4}}, {'+', {0,2,7,2,0}}, {'.', {0,0,0,0,2}},
    {'>', {4,2,1,2,4}},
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
 * Canal A: efeitos. Ruido no canal C: perda da bola.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 raquete 2 tijolo 3 parede 4 perda
                        5 lanca 6 encolhe 7 nova parede
                        8/9 nao usados*/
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
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = (kind == 4) ? 36 : (kind == 7) ? 54 :
                 (kind == 8) ? 36 : (kind == 6) ? 24 : 7;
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
        ay_tone(0, 320, 11);                    /* raquete */
    } else if (sfx_kind == 2) {
        ay_tone(0, sfx_pitch, 12);              /* tijolo */
    } else if (sfx_kind == 3) {
        ay_tone(0, 480, 10);                    /* parede/teto */
    } else if (sfx_kind == 4) {
        ay_tone(0, 140 + (36 - sfx_frames) * 16, 12);
        ay_noise(10, 10);                       /* bola perdida */
    } else if (sfx_kind == 5) {
        ay_tone(0, 420 - sfx_frames * 30, 11);  /* lancamento */
    } else if (sfx_kind == 6) {
        ay_tone(0, 200 + (24 - sfx_frames) * 18, 11);
    } else if (sfx_kind == 7) {
        ay_tone(0, 255 - ((54 - sfx_frames) / 14) * 42, 11);
    } else if (sfx_kind == 8) {
        ay_tone(0, 340 - ((36 - sfx_frames) / 9) * 55, 12);
    } else {
        ay_tone(0, 260, 9);                     /* nao usado */
    }
}


/* ---------------- estado exposto (smoke test le pelo .map) ------- */
unsigned int score;
int lives;                      /* bolas restantes, com a atual */
int paddle_x, paddle_w;
int ball_x16, ball_y16;         /* posicao em 1/16 de pixel */
int ball_vx, ball_vy;
int bricks_left;
int wall_level;                 /* parede atual: 1 ou 2 */
int walls_cleared;              /* paredes limpas nesta partida */
int speed_level;                /* degraus de velocidade ativos */
int hits_count;                 /* rebotes na raquete nesta bola */
int shrunk;                     /* raquete encolhida (teto) */
int state_serve;                /* 1 = bola na raquete, esperando */
int won;                        /* 1 = limpou as duas paredes */

static unsigned int hi_score;
static unsigned char bricks[ROWS][COLS];
static int touched_yellow;      /* quebrou fileira amarela */
static int touched_red;         /* quebrou fileira vermelha */
static int cur_speed;           /* subpixels por passo */
static int last_dir;
static int frame_no;
static int drawn_paddle_x, drawn_paddle_w, drawn_paddle;
static int drawn_bx, drawn_by, drawn_bon;
static int hud_score, hud_lives, hud_wall;

static const unsigned char tier_color[3] = {
    COL_RED, COL_YELLOW, COL_GREEN
};
static const unsigned char tier_points[3] = { 7, 4, 1 };
static const int tier_pitch[3] = { 150, 240, 360 };
/* angulo do rebote por zona de contato (-4..4): seno/cosseno x16 */
static const unsigned char zone_sin[5] = { 0, 5, 9, 12, 14 };
static const unsigned char zone_cos[5] = { 16, 15, 13, 10, 7 };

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
    if (score > 864U)
        score = 864U;           /* teto das duas paredes */
}

/* ---------------- desenho ---------------- */

static void draw_brick(int r, int c)
{
    int tier = bricks[r][c] - 1;
    if (tier < 0 || tier > 2)
        return;
    rect_fast(BRICK_X0 + c * BRICK_W, BRICK_Y0 + r * BRICK_PITCH,
              BRICK_W - 1, BRICK_H, tier_color[tier]);
}

static void erase_brick_cell(int r, int c)
{
    rect_fast(BRICK_X0 + c * BRICK_W, BRICK_Y0 + r * BRICK_PITCH,
              BRICK_W - 1, BRICK_H, COL_BG);
}

static void draw_wall(void)
{
    int r, c;
    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++)
            if (bricks[r][c])
                draw_brick(r, c);
}

static void draw_hud(int force)
{
    int i;
    if (force || (int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(4, 3, 20, 5, COL_BG);
        draw_num(4, 3, score, 5, COL_YELLOW);
        mirror_score();
    }
    if (force || wall_level != hud_wall) {
        hud_wall = wall_level;
        rect_fast(36, 3, 52, 5, COL_BG);
        draw_text(36, 3, "PAREDE", COL_GREEN, 1);
        draw_num(64, 3, (unsigned int)wall_level, 1, COL_YELLOW);
        draw_text(68, 3, "/2", COL_GREEN, 1);
    }
    if (force || lives != hud_lives) {
        hud_lives = lives;
        rect_fast(94, 2, 30, 7, COL_BG);
        for (i = 0; i < lives && i < 5; i++)
            rect_fast(95 + i * 6, 3, 3, 3, COL_RED);
    }
}

static void draw_scene(void)
{
    rect_fast(0, 0, 128, 192, COL_BG);
    rect_fast(2, 14, 2, 178, COL_GREEN);        /* paredes */
    rect_fast(124, 14, 2, 178, COL_GREEN);
    rect_fast(2, 14, 124, 3, COL_GREEN);        /* teto */
    draw_wall();
    hud_score = hud_lives = hud_wall = -1;
    draw_hud(1);
    drawn_paddle = 0;
    drawn_bon = 0;
}

static void erase_paddle(void)
{
    if (!drawn_paddle)
        return;
    rect_fast(drawn_paddle_x, PADDLE_Y, drawn_paddle_w, PADDLE_H,
              COL_BG);
    drawn_paddle = 0;
}

static void draw_paddle(void)
{
    rect_fast(paddle_x, PADDLE_Y, paddle_w, PADDLE_H, COL_YELLOW);
    rect_fast(paddle_x, PADDLE_Y, paddle_w, 1, COL_RED);
    drawn_paddle_x = paddle_x;
    drawn_paddle_w = paddle_w;
    drawn_paddle = 1;
}

static void erase_ball(void)
{
    int r, c;
    if (!drawn_bon)
        return;
    drawn_bon = 0;
    rect_fast(drawn_bx, drawn_by, 3, 3, COL_BG);
    /* redesenha so os tijolos que o retangulo da bola tocava */
    if (drawn_by + 3 > BRICK_Y0 &&
        drawn_by < BRICK_Y0 + ROWS * BRICK_PITCH &&
        drawn_bx + 3 > BRICK_X0 &&
        drawn_bx < BRICK_X0 + COLS * BRICK_W) {
        int r0 = (drawn_by - BRICK_Y0) / BRICK_PITCH;
        int r1 = (drawn_by + 2 - BRICK_Y0) / BRICK_PITCH;
        int c0 = (drawn_bx - BRICK_X0) / BRICK_W;
        int c1 = (drawn_bx + 2 - BRICK_X0) / BRICK_W;
        if (r0 < 0) r0 = 0;
        if (c0 < 0) c0 = 0;
        if (r1 >= ROWS) r1 = ROWS - 1;
        if (c1 >= COLS) c1 = COLS - 1;
        for (r = r0; r <= r1; r++)
            for (c = c0; c <= c1; c++)
                if (bricks[r][c])
                    draw_brick(r, c);
    }
}

static void draw_ball(void)
{
    int px = ball_x16 >> 4;
    int py = ball_y16 >> 4;
    rect_fast(px, py, 3, 3, COL_RED);
    plot(px + 1, py + 1, COL_YELLOW);
    drawn_bx = px;
    drawn_by = py;
    drawn_bon = 1;
}

static void erase_entities(void)
{
    erase_ball();
    erase_paddle();
}

static void draw_entities(void)
{
    draw_paddle();
    if (lives > 0)
        draw_ball();
}

/* ---------------- parede e velocidade ----------------
 * Aceleracoes do classico, uma por gatilho, por bola:
 * 4 rebotes na raquete, 12 rebotes, primeira fileira amarela,
 * primeira fileira vermelha. A segunda parede comeca um degrau
 * mais rapida. Contadores zeram a cada saque. */

static void build_wall(void)
{
    int r, c;
    bricks_left = 0;
    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++) {
            bricks[r][c] = (unsigned char)((r >> 1) + 1);
            bricks_left++;
        }
}

static int compute_speed(void)
{
    int s = 24 + (wall_level - 1) * 4;
    speed_level = wall_level - 1;
    if (hits_count >= 4)  { s += 4; speed_level++; }
    if (hits_count >= 12) { s += 4; speed_level++; }
    if (touched_yellow)   { s += 4; speed_level++; }
    if (touched_red)      { s += 4; speed_level++; }
    return s;                   /* maximo 44 subpixels/passo */
}

static void update_speed(void)
{
    int ns = compute_speed();
    if (ns != cur_speed && cur_speed > 0 && !state_serve) {
        ball_vx = ball_vx * ns / cur_speed;
        ball_vy = ball_vy * ns / cur_speed;
        if (ball_vy > -8 && ball_vy < 8)
            ball_vy = ball_vy < 0 ? -8 : 8;
    }
    cur_speed = ns;
}

static void reset_ball_speed(void)
{
    hits_count = 0;
    touched_yellow = 0;
    touched_red = 0;
    cur_speed = 0;
    update_speed();
}

/* ---------------- saque / lancamento ---------------- */

static void place_serve_ball(void)
{
    ball_x16 = (paddle_x + paddle_w / 2 - 1) << 4;
    ball_y16 = (PADDLE_Y - 3) << 4;
    ball_vx = ball_vy = 0;
}

static void serve_setup(void)
{
    paddle_w = 20;
    shrunk = 0;
    paddle_x = 54;
    reset_ball_speed();
    place_serve_ball();
    state_serve = 1;
    draw_text_c(140, "FOGO LANCA A BOLA", COL_GREEN, 1);
}

static void launch_ball(void)
{
    state_serve = 0;
    rect_fast(20, 140, 88, 5, COL_BG);
    ball_vx = last_dir * cur_speed * zone_sin[2] / 16;
    ball_vy = -cur_speed * zone_cos[2] / 16;
    sfx_start(5);
}

/* ---------------- fisica ---------------- */

static int brick_cell_at(int px, int py, int *out_r, int *out_c)
{
    int r, c;
    if (px < BRICK_X0 || px >= BRICK_X0 + COLS * BRICK_W)
        return 0;
    if (py < BRICK_Y0)
        return 0;
    c = (px - BRICK_X0) / BRICK_W;
    r = (py - BRICK_Y0) / BRICK_PITCH;
    if (r >= ROWS)
        return 0;
    if (py >= BRICK_Y0 + r * BRICK_PITCH + BRICK_H)
        return 0;                       /* vao entre fileiras */
    if (!bricks[r][c])
        return 0;
    *out_r = r;
    *out_c = c;
    return 1;
}

static void break_brick(int r, int c)
{
    int tier = bricks[r][c] - 1;
    bricks[r][c] = 0;
    bricks_left--;
    erase_brick_cell(r, c);
    add_score(tier_points[tier]);
    sfx_pitch = tier_pitch[tier];
    sfx_start(2);
    if (tier == 1 && !touched_yellow) {
        touched_yellow = 1;
        update_speed();
    }
    if (tier == 0 && !touched_red) {
        touched_red = 1;
        update_speed();
    }
}

static void shrink_paddle(void)
{
    if (shrunk)
        return;
    shrunk = 1;
    paddle_x += (paddle_w - 10) / 2;
    paddle_w = 10;
    sfx_start(6);
}

static void paddle_bounce(void)
{
    int cx = (ball_x16 >> 4) + 1;
    int zone = (cx - paddle_x) * 9 / paddle_w - 4;
    if (zone < -4) zone = -4;
    if (zone > 4) zone = 4;
    ball_vx = (zone < 0 ? -1 : 1) * cur_speed *
              zone_sin[zone < 0 ? -zone : zone] / 16;
    ball_vy = -cur_speed *
              zone_cos[zone < 0 ? -zone : zone] / 16;
    hits_count++;
    sfx_start(1);
    update_speed();
}

/* devolve 1 se a bola caiu */
static int move_ball(void)
{
    int px, py, r, c;
    /* eixo X */
    ball_x16 += ball_vx;
    px = ball_x16 >> 4;
    py = ball_y16 >> 4;
    if (px < WALL_L) {
        ball_x16 = WALL_L << 4;
        ball_vx = -ball_vx;
        sfx_start(3);
        px = WALL_L;
    } else if (px + 3 > WALL_R) {
        ball_x16 = (WALL_R - 3) << 4;
        ball_vx = -ball_vx;
        sfx_start(3);
        px = WALL_R - 3;
    }
    if (ball_vx != 0 &&
        brick_cell_at(ball_vx > 0 ? px + 2 : px, py + 1, &r, &c)) {
        ball_x16 -= ball_vx;
        ball_vx = -ball_vx;
        break_brick(r, c);
        px = ball_x16 >> 4;
    }
    /* eixo Y */
    ball_y16 += ball_vy;
    py = ball_y16 >> 4;
    if (py < CEIL_Y) {
        ball_y16 = CEIL_Y << 4;
        ball_vy = -ball_vy;
        py = CEIL_Y;
        shrink_paddle();        /* teto atras da parede encolhe */
        if (!shrunk || sfx_kind != 6)
            sfx_start(3);
    }
    /* raquete */
    if (px + 2 >= paddle_x && px < paddle_x + paddle_w &&
        py + 3 >= PADDLE_Y && py < PADDLE_Y + PADDLE_H) {
        if (ball_vy > 0 && py + 1 < PADDLE_Y + PADDLE_H) {
            ball_y16 = (PADDLE_Y - 3) << 4;
            paddle_bounce();
            py = PADDLE_Y - 3;
        } else if (ball_vy < 0) {
            ball_y16 = (PADDLE_Y + PADDLE_H) << 4;
            ball_vy = -ball_vy;
            py = PADDLE_Y + PADDLE_H;
            sfx_start(3);
        }
    }
    if (brick_cell_at(px + 1, ball_vy < 0 ? py : py + 2, &r, &c) ||
        brick_cell_at(px, ball_vy < 0 ? py : py + 2, &r, &c) ||
        brick_cell_at(px + 2, ball_vy < 0 ? py : py + 2, &r, &c)) {
        ball_y16 -= ball_vy;
        ball_vy = -ball_vy;
        break_brick(r, c);
    }
    return (ball_y16 >> 4) > 191;
}

/* ---------------- partida: 5 bolas, 2 paredes ---------------- */

static void play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;

    score = 0;
    lives = 5;
    wall_level = 1;
    walls_cleared = 0;
    won = 0;
    last_dir = 1;
    build_wall();
    draw_scene();
    serve_setup();

    while (lives > 0 && !won) {
        int input, dt, step, lost = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;

        input = read_input();
        erase_entities();
        for (step = 0; step < dt; step++) {
            if (input & MOVE_LEFT) {
                paddle_x -= 3;
                last_dir = -1;
            }
            if (input & MOVE_RIGHT) {
                paddle_x += 3;
                last_dir = 1;
            }
            if (paddle_x < WALL_L)
                paddle_x = WALL_L;
            if (paddle_x > WALL_R - paddle_w)
                paddle_x = WALL_R - paddle_w;

            if (state_serve)
                place_serve_ball();
            else if (move_ball())
                lost = 1;
        }
        if (state_serve && (input & MOVE_FIRE) &&
            !(prev_input & MOVE_FIRE))
            launch_ball();
        prev_input = input;

        /* parede limpa: a segunda entra; limpar a segunda vence */
        if (!state_serve && bricks_left <= 0) {
            walls_cleared++;
            if (wall_level >= 2) {
                won = 1;
                draw_entities();
                draw_hud(0);
                sfx_start(7);
                {
                    int k;
                    for (k = 0; k < 54; k++) {
                        sfx_tick(1);
                        frame_wait();
                        frame_no++;
                    }
                }
                sound_off();
                return;
            }
            wall_level = 2;
            build_wall();
            draw_scene();
            serve_setup();
            draw_text_c(128, "SEGUNDA PAREDE", COL_YELLOW, 1);
            sfx_start(7);
            draw_entities();
            draw_hud(0);
            sfx_tick(dt);
            frame_wait();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }

        /* bola perdida */
        if (!state_serve && lost) {
            lives--;
            draw_hud(0);
            sfx_start(4);
            draw_entities();
            {
                int k;
                for (k = 0; k < 30; k++) {
                    sfx_tick(1);
                    frame_wait();
                    frame_no++;
                }
            }
            sound_off();
            if (lives <= 0)
                return;
            serve_setup();      /* raquete e velocidade restauradas */
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }

        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */

static void draw_title(void)
{
    int r, c;
    rect_fast(0, 0, 128, 192, COL_BG);
    draw_text_c(8, "BREAKOUT", COL_RED, 3);
    draw_text_c(7, "BREAKOUT", COL_YELLOW, 3);
    draw_text_c(26, "O CLASSICO DE 1978", COL_GREEN, 1);
    /* parede decorativa: as 6 fileiras do jogo */
    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++)
            rect_fast(BRICK_X0 + c * BRICK_W, 40 + r * BRICK_PITCH,
                      BRICK_W - 1, BRICK_H, tier_color[r >> 1]);
    /* raquete e bola decorativas */
    rect_fast(54, 92, 20, PADDLE_H, COL_YELLOW);
    rect_fast(54, 92, 20, 1, COL_RED);
    rect_fast(62, 87, 3, 3, COL_RED);
    plot(63, 88, COL_YELLOW);
    draw_text_c(108, "5 BOLAS - 2 PAREDES", COL_YELLOW, 1);
    draw_text_c(118, "VERMELHO 7 AMARELO 4 VERDE 1",
                COL_GREEN, 1);
    draw_text_c(128, "TETO ENCOLHE A RAQUETE", COL_GREEN, 1);
    draw_text_c(146, "M TECLADO - FOGO JOYSTICK", COL_YELLOW, 1);
    draw_text_c(158, "O P MOVE A RAQUETE", COL_GREEN, 1);
    draw_text_c(172, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(34, 182, "RECORDE", COL_GREEN, 1);
        draw_num(66, 182, hi_score, 5, COL_YELLOW);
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
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BG);
    if (won) {
        draw_text_c(64, "VOCE VENCEU!", COL_RED, 2);
        draw_text_c(62, "VOCE VENCEU!", COL_YELLOW, 2);
        draw_text_c(80, "DUAS PAREDES LIMPAS", COL_GREEN, 1);
    } else {
        draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
        draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    }
    draw_text(28, 96, "PONTOS", COL_GREEN, 1);
    draw_num(56, 96, score, 5, COL_YELLOW);
    draw_text(28, 106, "RECORDE", COL_GREEN, 1);
    draw_num(60, 106, hi_score, 5, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(116, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(126, "FOGO VOLTA", COL_GREEN, 1);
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

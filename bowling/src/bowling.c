/*
 * BOWLING MC-1000 - conversao homebrew para o CCE MC-1000
 * -------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do boliche de 10 pinos
 * (Bowling, Atari 2600, conjunto MC 1000 Software): posicionar
 * o jogador, lancar a bola e guia-la com efeito/curva durante
 * o rolamento, pinos caindo em cadeia, contagem oficial com
 * strikes, spares e o 10o frame com bolas extras. Nenhum
 * codigo, grafico ou som do cartucho original foi copiado;
 * desenhos e sons sao originais. Aqui e 1 jogador contra a IA,
 * alternando frame a frame (declarado no README).
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/Combat/
 * Ice Hockey MC-1000): modo de jogo (gaming mode, TLOAD,
 * pagina 0x0100 reinicializada, placar espelhado, IRQ da ROM
 * nao encadeada, IRQ propria de 368 Hz, dt compensado),
 * desenho incremental, matriz direta pelo AY-3-8910 (reg7
 * reescrito a cada varredura) e modo de entrada por quem
 * comeca (fogo = joystick, M/espaco = teclado; Q e o "baixo"
 * do joystick 1).
 *
 * VIDEO: CG6 do MC6847, 128x192, 4 cores, VRAM em 0x8000,
 * porta 0x80 = 0x9A (CSS=1: buff/ciano/magenta/laranja).
 * Pista buff (madeira), pinos ciano com faixa laranja, bola e
 * IA magenta, voce ciano, calhas/linhas laranja. CG6 e nao
 * RG6 porque o jogo vive de distinguir pista, calha, pinos,
 * bola e os dois jogadores na sumula; em RG6 (2 cores) pinos
 * e bola seriam todos brancos sobre preto e a sumula perderia
 * a cor de cada jogador. A pista e vertical (pinos em cima)
 * para aproveitar os 192 px de altura. Custo declarado:
 * metade da resolucao horizontal.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

/* cores CG6 CSS=1: 0 buff (pista) 1 ciano (pinos/voce)
 *                  2 magenta (bola/IA) 3 laranja (calhas) */
#define C_LANE 0
#define C_CYN  1
#define C_MAG  2
#define C_ORG  3

#define SCR_W 128
#define SCR_H 192

/* pista: superficie x 28..99, calhas x 20..27 e 100..107,
 * linha de falta y=150, pinos com o pino 1 em (64,72) */
#define LANE_L 28
#define LANE_R 99
#define GUT_L 24            /* centro da calha esquerda */
#define GUT_R 103           /* centro da calha direita */
#define FOUL_Y 150
#define BALL_Y0 146         /* y do lancamento */

static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* rect_fast em assembly CG6, reaproveitado do Freeway v2 */
#asm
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
    ld de,08000h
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
span_m1tab: db 0FFh,03Fh,00Fh,003h
span_m2tab: db 0C0h,0F0h,0FCh,0FFh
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

static int iabs(int v) { return v < 0 ? -v : v; }

static void plot(int x, int y, unsigned char c)
{
    unsigned char *p;
    int sh;
    if (x < 0 || x >= SCR_W || y < 0 || y >= SCR_H)
        return;
    p = (unsigned char *)0x8000 + y * 32 + (x >> 2);
    sh = 6 - (x & 3) * 2;
    *p = (unsigned char)((*p & ~(3 << sh)) | (c << sh));
}

static void clear_screen(unsigned char c)
{
    memset((void *)0x8000, c * 0x55, 6144);
}




/* ---------------- fonte 3x5 original ----------------
 * Linhas por glifo, indexadas: A-Z, 0-9 e pontuacao. */
static const unsigned char font_rows[][5] = {
    {2,5,7,5,5},{6,5,6,5,6},{3,4,4,4,3},{6,5,5,5,6},{7,4,6,4,7},
    {7,4,6,4,4},{3,4,5,5,3},{5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,2},
    {5,5,6,5,5},{4,4,4,4,7},{5,7,5,5,5},{5,6,7,3,5},{2,5,5,5,2},
    {6,5,6,4,4},{2,5,5,6,3},{6,5,6,5,5},{3,4,2,1,6},{7,2,2,2,2},
    {5,5,5,5,7},{5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5},{5,5,2,2,2},
    {7,1,2,4,7},
    {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,3,1,7},{5,5,7,1,1},
    {7,4,7,1,1},{7,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,7},
    {0,0,7,0,0},{0,2,0,2,0},{1,1,2,4,4},{2,2,2,0,2},
    {1,2,4,2,1},{4,2,1,2,4},{0,0,0,0,2},{0,2,7,2,0}
};
static const char font_punct[] = "-:/!<>.+";

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    int r, col, idx;
    const unsigned char *rows;
    for (; *s; s++) {
        if (*s >= 'A' && *s <= 'Z')
            idx = *s - 'A';
        else if (*s >= '0' && *s <= '9')
            idx = 26 + *s - '0';
        else {
            idx = -1;
            for (r = 0; font_punct[r]; r++)
                if (font_punct[r] == *s)
                    idx = 36 + r;
        }
        if (idx >= 0) {
            rows = font_rows[idx];
            for (r = 0; r < 5; r++)
                for (col = 0; col < 3; col++)
                    if (rows[r] & (4 >> col)) {
                        if (scale == 1)
                            plot(x + col, y + r, c);
                        else
                            rect_fast(x + col * scale,
                                      y + r * scale,
                                      scale, scale, c);
                    }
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
    draw_text((SCR_W - text_w(s, scale)) >> 1, y, s, c, scale);
}


/* numero sem zeros a esquerda; buffer folgado (o defeito
 * herdado de buf[6] p/ placar de 6 digitos nao se repete) */
static void draw_num(int x, int y, int value, unsigned char c)
{
    char buf[8];
    int i = 0, j;
    char tmp[8];
    if (value < 0) value = 0;
    if (value == 0)
        tmp[i++] = '0';
    while (value > 0) {
        tmp[i++] = (char)('0' + value % 10);
        value /= 10;
    }
    for (j = 0; j < i; j++)
        buf[j] = tmp[i - 1 - j];
    buf[i] = 0;
    draw_text(x, y, buf, c, 1);
}

/* numero alinhado a direita (x = borda direita exclusiva) */
static void draw_num_r(int x, int y, int value, unsigned char c)
{
    int w = 3, v = value;
    while (v >= 10) {
        w += 4;
        v /= 10;
    }
    draw_num(x - w, y, value, c);
}

static void panel(int x, int y, int w, int h,
                  unsigned char bg, unsigned char bd)
{
    rect_fast(x, y, w, h, bg);
    rect_fast(x, y, w, 1, bd);
    rect_fast(x, y + h - 1, w, 1, bd);
    rect_fast(x, y, 1, h, bd);
    rect_fast(x + w - 1, y, 1, h, bd);
}

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos.
 * Ruido no canal C: body-check/apito/gol. Mixer 0x5C: IOA
 * saida, IOB entrada, tons A/B ligados, tom C desligado,
 * ruido so no C; a varredura da matriz reescreve o mesmo
 * valor, som e entrada nao brigam. Sons originais. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 lancamento 2 estrondo 3 strike
                           4 spare 5 calha 6 selecao 7 apito
                           8 vitoria 9 derrota */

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

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_tone(1, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void ay_init(void)
{
    ay_write(7, AY_MIXER);
    ay_tone(2, 0, 0);
    sound_off();
}

static void sfx_start(int kind)
{
    static const unsigned char dur[10] = {
        0, 8, 14, 55, 35, 25, 5, 22, 60, 45
    };
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static void sfx_tick(int dt)
{
    static const int base[10] = {
        0, 500, 400, 0, 190, 620, 160, 72, 0, 740
    };
    static const signed char slope[10] = {
        0, 30, 0, 0, -3, 12, 0, 0, 0, -12
    };
    static const unsigned char noise_t[10] = {
        0, 9, 13, 0, 0, 0, 0, 8, 0, 0
    };
    int noise = 0;
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else {
            int period = base[sfx_kind] +
                         slope[sfx_kind] * sfx_frames;
            if (sfx_kind == 3 || sfx_kind == 8) {
                static const int notes[8] = {
                    255, 191, 152, 127, 95, 76, 64, 57
                };
                period = notes[((sfx_kind == 3 ? 55 : 60) -
                                sfx_frames) >> 3];
            }
            ay_tone(0, period, 11);
            noise = noise_t[sfx_kind];
        }
    }
    ay_noise(7, noise);
}

/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08
 * No modo teclado Q sobe e A desce; no modo joystick o mesmo
 * ponto eletrico do Q e o "baixo" do joystick 1. */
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
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;    /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;   /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||       /* M */
                     (scan_line(0xEF) & 0x08);         /* espaco */
    if (input_fire_joy || input_fire_key)
        input |= MOVE_FIRE;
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
 * Posicoes/velocidades da bola e dos pinos em ponto fixo de
 * 4 bits (1/16 de pixel por passo de ~1/30 s).
 * Fases: 0 mira, 1 corrida/lancamento, 2 rolamento+pinos,
 * 3 resultado. Turno: 0 voce, 1 IA. */

#define PH_AIM 0
#define PH_APPROACH 1
#define PH_ROLL 2
#define PH_RESULT 3

struct pin {
    int fx, fy, vx, vy;         /* queda, ponto fixo */
    signed char state;          /* 0 fora 1 de pe 2 caindo 3 deitado */
    signed char t;
};
struct pin pins[10];

static const unsigned char pin_home[10][2] = {
    {64, 72},                   /* pino 1 */
    {57, 63}, {71, 63},         /* pinos 2 e 3 */
    {50, 54}, {64, 54}, {78, 54},
    {43, 45}, {57, 45}, {71, 45}, {85, 45}
};

int game_state;                 /* 0 titulo, 1 partida, 2 fim */
int phase;
int turn;                       /* 0 voce, 1 IA */
int frame_no;                   /* 1..10 */
int ball_no;                    /* 1..3 */
int aim_x;                      /* posicao do jogador (px) */
int efeito;                     /* -3..+3, curva da bola */
int ball_x, ball_y, ball_vx;    /* espelhos em px (vx em 1/16) */
int pins_standing;
int last_knocked;
int gutter_flag;
unsigned char rolls_p[21], rolls_e[21];
int nrolls_p, nrolls_e;
int score_p, score_e;
unsigned char stats[6];         /* strikes/spares seus e da IA,
                                   calhas suas */
int difficulty, wins;
int score_dirty;

int aim_fx;                     /* mira em ponto fixo */
static unsigned char aim_saved[2];
static signed char efeito_saved[2];
static int bowler_y;
static int phase_t;
static int ball_fx, ball_fy, ball_vy;
static unsigned char ball_done, ball_hidden;
static unsigned char hook_acc;
static int pins_before;         /* mascara de pe no lancamento */
static unsigned char cur_first; /* 1a bola do frame */
static unsigned char f10_balls[3];
static unsigned char msg_kind;  /* 0 nada 1 strike 2 spare
                                   3 calha 4 pinos 5 nada caiu */
static unsigned char msg_drawn, need_scene, hud_dirty;
static unsigned char ai_aim_x, ai_pocket;
static unsigned char efeito_rep; /* repeticao do efeito */
static unsigned int rng_state;

/* ultimo desenho (p/ apagar so o que mudou) */
static unsigned char drawn_bx, drawn_by;
static unsigned char drawn_ball_x, drawn_ball_y, drawn_valid;

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static void mirror_score(void)
{
    /* placar pode passar de 255: espelha o byte baixo */
    *(volatile unsigned char *)0x0123 = (unsigned char)score_p;
    *(volatile unsigned char *)0x0124 = (unsigned char)score_e;
}

static int standing_mask(void)
{
    int i, m = 0;
    for (i = 0; i < 10; i++)
        if (pins[i].state == 1)
            m |= 1 << i;
    return m;
}

static int popcount10(int m)
{
    int i, n = 0;
    for (i = 0; i < 10; i++)
        if (m & (1 << i))
            n++;
    return n;
}

/* ---------------- contagem oficial ----------------
 * Devolve o total determinavel e preenche cum[10] com o
 * acumulado de cada frame (-1 = ainda nao da p/ fechar). */
static int compute_score(const unsigned char *rolls, int n,
                         int *cum)
{
    int f, idx = 0, total = 0;
    for (f = 0; f < 10; f++)
        cum[f] = -1;
    for (f = 0; f < 9; f++) {
        if (idx >= n)
            return total;
        if (rolls[idx] == 10) {             /* strike */
            if (idx + 2 >= n)
                return total;
            total += 10 + rolls[idx + 1] + rolls[idx + 2];
            idx += 1;
        } else if (idx + 1 < n) {
            if (rolls[idx] + rolls[idx + 1] == 10) {  /* spare */
                if (idx + 2 >= n)
                    return total;
                total += 10 + rolls[idx + 2];
            } else
                total += rolls[idx] + rolls[idx + 1];
            idx += 2;
        } else
            return total;
        cum[f] = total;
    }
    if (idx < n) {                          /* 10o frame */
        int i;
        for (i = idx; i < n; i++)
            total += rolls[i];
        cum[9] = total;
    }
    return total;
}

static void refresh_scores(void)
{
    int cum[10];
    score_p = compute_score(rolls_p, nrolls_p, cum);
    score_e = compute_score(rolls_e, nrolls_e, cum);
    mirror_score();
    score_dirty = 1;
}

/* ---------------- desenho: pista, pinos, jogador ---------------- */

/* marcas da pista por tabela {x,y,w,h,cor} */
static const unsigned char lane_marks[][5] = {
    {20,34,8,118,C_ORG}, {100,34,8,118,C_ORG},
    {22,34,4,118,C_MAG}, {102,34,4,118,C_MAG},
    {LANE_L,34,1,118,C_ORG}, {LANE_R,34,1,118,C_ORG},
    {40,112,1,7,C_CYN}, {39,117,3,1,C_CYN}, {38,119,5,1,C_CYN},
    {52,112,1,7,C_CYN}, {51,117,3,1,C_CYN}, {50,119,5,1,C_CYN},
    {64,112,1,7,C_CYN}, {63,117,3,1,C_CYN}, {62,119,5,1,C_CYN},
    {76,112,1,7,C_CYN}, {75,117,3,1,C_CYN}, {74,119,5,1,C_CYN},
    {88,112,1,7,C_CYN}, {87,117,3,1,C_CYN}, {86,119,5,1,C_CYN},
    {40,132,2,2,C_ORG}, {52,132,2,2,C_ORG}, {64,132,2,2,C_ORG},
    {76,132,2,2,C_ORG}, {88,132,2,2,C_ORG},
    {40,164,2,2,C_ORG}, {52,164,2,2,C_ORG}, {64,164,2,2,C_ORG},
    {76,164,2,2,C_ORG}, {88,164,2,2,C_ORG},
    {20,FOUL_Y,88,2,C_ORG}
};

static void draw_lane_marks(void)
{
    int i;
    for (i = 0; i < 32; i++)
        rect_fast(lane_marks[i][0], lane_marks[i][1],
                  lane_marks[i][2], lane_marks[i][3],
                  lane_marks[i][4]);
}

static void draw_back_band(void)
{
    rect_fast(18, 34, 92, 8, C_MAG);
    rect_fast(18, 34, 92, 1, C_ORG);
    rect_fast(18, 41, 92, 1, C_ORG);
    rect_fast(26, 37, 76, 2, C_ORG);
}

static void draw_pin_at(int cx, int cy, int lying, int squash)
{
    if (lying) {
        rect_fast(cx - 5, cy - 1, 10, 3, C_CYN);
        rect_fast(cx - 1, cy - 1, 2, 3, C_ORG);
        rect_fast(cx + 4, cy - 2, 2, 5, C_CYN);
        return;
    }
    /* sombra, corpo, faixa do pescoco e cabeca (original) */
    rect_fast(cx - 3, cy + 2, 7, 1, C_MAG);
    rect_fast(cx - 3, cy - 4, 7, 6, C_CYN);
    rect_fast(cx - 2, cy - 5, 5, 2, C_CYN);
    if (squash < 6) {
        rect_fast(cx - 1, cy - 7, 3, 2, C_ORG);
        rect_fast(cx - 1, cy - 10 + squash, 3, 3, C_CYN);
    }
}

static void draw_deck(void)
{
    int i;
    rect_fast(LANE_L, 34, LANE_R - LANE_L + 1, 49, C_LANE);
    draw_back_band();
    for (i = 0; i < 10; i++) {
        if (pins[i].state == 1)
            draw_pin_at(pin_home[i][0], pin_home[i][1], 0, 0);
        else if (pins[i].state == 2)
            draw_pin_at(pins[i].fx >> 4, pins[i].fy >> 4, 0,
                        pins[i].t >> 1);
        else if (pins[i].state == 3)
            draw_pin_at(pins[i].fx >> 4, pins[i].fy >> 4, 1, 0);
    }
}

static int ball_radius(int y)
{
    return 4 + (y > 60 ? (y - 60) / 36 : 0);
}

static void draw_ball_at(int cx, int cy)
{
    int r = ball_radius(cy);
    rect_fast(cx - r, cy - r + 2, r * 2 + 1, r * 2 - 3, C_MAG);
    rect_fast(cx - r + 2, cy - r, r * 2 - 3, 2, C_MAG);
    rect_fast(cx - r + 2, cy + r - 1, r * 2 - 3, 2, C_MAG);
    /* furos e brilho */
    rect_fast(cx - 1, cy - 2, 3, 1, C_CYN);
    rect_fast(cx, cy + 1, 1, 1, C_CYN);
    rect_fast(cx - r + 2, cy - r + 2, 1, 1, C_LANE);
}

/* jogador original por blocos {dx,dy,w,h,cor}: cor 0 camisa,
 * 2 magenta, 3 laranja, 4 pista. swing -1..1 = braco da bola */
static const signed char bowler_blks[][5] = {
    {-4,10,9,1,2},                      /* sombra */
    {-4,4,3,7,3}, {2,4,3,7,3},          /* pernas */
    {-5,10,4,2,2}, {2,10,4,2,2},        /* sapatos */
    {-5,-4,11,9,0},                     /* tronco */
    {-5,1,11,1,4},                      /* faixa */
    {-3,-10,7,6,3},                     /* cabeca */
    {-3,-10,7,2,2},                     /* cabelo */
    {-8,-3,3,7,0},                      /* braco livre */
    {127,0,0,0,0}
};

static void draw_bowler_at(int cx, int cy, unsigned char shirt,
                           int swing)
{
    const signed char *b;
    for (b = bowler_blks[0]; b[0] != 127; b += 5)
        rect_fast(cx + b[0], cy + b[1], b[2], b[3],
                  b[4] == 0 ? shirt : b[4] == 4 ? C_LANE : b[4]);
    /* braco da bola: tras / segurando / lancando */
    rect_fast(cx + 6, cy + (swing < 0 ? 2 : swing == 0 ? -2 : -9),
              3, 7, shirt);
}

static void draw_scene(void)
{
    clear_screen(C_LANE);
    draw_deck();
    draw_lane_marks();
    drawn_valid = 0;
}

/* save-under (motor dos portes anteriores): captura o fundo
 * antes de desenhar jogador/bola e restaura ao apagar, sem
 * redesenhar marcas nem piscar. Caixa de 5 bytes de largura,
 * ate 26 linhas. Captura/restaura em assembly. */
struct under {
    int bx, y, h, drawn;
    unsigned char data[5 * 25];
};
struct under_ball_st {
    int bx, y, h, drawn;
    unsigned char data[5 * 17];
};
static struct under under_bowler;
static struct under_ball_st under_ball;

static void under_capture(struct under *u, int cx, int cy,
                          int hw, int up, int down);
static void under_restore(struct under *u);
#asm
_under_capture:
    push ix
    ld ix,0
    add ix,sp
    ld l,(ix+14)
    ld h,(ix+15)
    ld (uc_u),hl
    ld l,(ix+12)
    ld h,(ix+13)
    ld e,(ix+8)
    ld d,(ix+9)
    or a
    sbc hl,de
    sra h
    rr l
    sra h
    rr l
    bit 7,h
    jr z,uc_bx1
    ld hl,0
uc_bx1:
    ld a,l
    cp 28
    jr c,uc_bx2
    ld a,27
uc_bx2:
    ld (uc_bx),a
    ld l,(ix+10)
    ld h,(ix+11)
    ld e,(ix+6)
    ld d,(ix+7)
    or a
    sbc hl,de
    bit 7,h
    jr z,uc_y1
    ld hl,0
uc_y1:
    ld a,l
    ld (uc_y),a
    ld a,(ix+6)
    add a,(ix+4)
    inc a
    ld (uc_h),a
    ld b,a
    ld a,(uc_y)
    add a,b
    cp 193
    jr c,uc_h1
    ld a,192
    ld b,a
    ld a,(uc_y)
    ld c,a
    ld a,b
    sub c
    ld (uc_h),a
uc_h1:
    pop ix
    ld hl,(uc_u)
    ld a,(uc_bx)
    ld (hl),a
    inc hl
    ld (hl),0
    inc hl
    ld a,(uc_y)
    ld (hl),a
    inc hl
    ld (hl),0
    inc hl
    ld a,(uc_h)
    ld (hl),a
    inc hl
    ld (hl),0
    inc hl
    ld (hl),1
    inc hl
    ld (hl),0
    inc hl
    ex de,hl
    ld a,(uc_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld bc,08000h
    add hl,bc
    ld a,(uc_bx)
    ld c,a
    ld b,0
    add hl,bc
    ld a,(uc_h)
    ld (uc_rows),a
uc_row:
    push hl
    ld bc,5
    ldir
    pop hl
    ld bc,32
    add hl,bc
    ld a,(uc_rows)
    dec a
    ld (uc_rows),a
    jr nz,uc_row
    ret

_under_restore:
    push ix
    ld ix,0
    add ix,sp
    ld l,(ix+4)
    ld h,(ix+5)
    pop ix
    ld a,(hl)
    ld (uc_bx),a
    inc hl
    inc hl
    ld a,(hl)
    ld (uc_y),a
    inc hl
    inc hl
    ld a,(hl)
    ld (uc_h),a
    inc hl
    inc hl
    ld a,(hl)
    or a
    ret z
    ld (hl),0
    inc hl
    inc hl
    push hl
    ld a,(uc_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld bc,08000h
    add hl,bc
    ld a,(uc_bx)
    ld c,a
    ld b,0
    add hl,bc
    ex de,hl
    pop hl
    ld a,(uc_h)
    ld (uc_rows),a
ur_row:
    push de
    ld bc,5
    ldir
    pop de
    ex de,hl
    ld bc,32
    add hl,bc
    ex de,hl
    ld a,(uc_rows)
    dec a
    ld (uc_rows),a
    jr nz,ur_row
    ret
uc_u: dw 0
uc_bx: db 0
uc_y: db 0
uc_h: db 0
uc_rows: db 0
#endasm

static void draw_mark(int x, int y, char mc, unsigned char col)
{
    char s[2];
    s[0] = mc;
    s[1] = 0;
    draw_text(x, y, s, col, 1);
}

static void draw_scorecard(void)
{
    int side, f, i;
    for (side = 0; side < 2; side++) {
        const unsigned char *rolls = side ? rolls_e : rolls_p;
        int n = side ? nrolls_e : nrolls_p;
        int cum[10];
        int y = side ? 13 : 1;
        unsigned char col = side ? C_MAG : C_CYN;
        int idx = 0;
        compute_score(rolls, n, cum);
        rect_fast(0, y - 1, SCR_W, 13, C_LANE);
        if (turn == side && game_state == 1)
            rect_fast(0, y + 3, 3, 5, C_ORG);   /* vez de quem */
        for (f = 0; f < 10; f++) {
            int x = 4 + f * 12;
            rect_fast(x, y - 1, 1, 13, C_ORG);
            rect_fast(x, y - 1, 12, 1, C_ORG);
            rect_fast(x, y + 11, 12, 1, C_ORG);
            if (f == 9)
                rect_fast(x + 12, y - 1, 1, 13, C_ORG);
            if (cum[f] >= 0)
                draw_num_r(x + 11, y + 6, cum[f], C_ORG);
            /* marcas das bolas */
            if (f < 9) {
                char m1 = 0, m2 = 0;
                if (idx < n) {
                    if (rolls[idx] == 10) {
                        m2 = 'X';
                        idx += 1;
                    } else {
                        m1 = rolls[idx] ? '0' + rolls[idx] : '-';
                        if (idx + 1 < n) {
                            m2 = rolls[idx] + rolls[idx + 1] == 10
                                 ? '/' : rolls[idx + 1]
                                   ? '0' + rolls[idx + 1] : '-';
                            idx += 2;
                        } else
                            idx += 1;
                    }
                }
                if (m1)
                    draw_mark(x + 4, y + 1, m1, col);
                if (m2)
                    draw_mark(x + 8, y + 1, m2, col);
            } else {
                for (i = 0; i < 3 && idx + i < n; i++) {
                    int v = rolls[idx + i];
                    char mc;
                    if (v == 10)
                        mc = 'X';
                    else if (i == 1 && rolls[idx] < 10 &&
                             rolls[idx] + v == 10)
                        mc = '/';
                    else if (i == 2 && rolls[idx] == 10 &&
                             rolls[idx + 1] < 10 &&
                             rolls[idx + 1] + v == 10)
                        mc = '/';
                    else
                        mc = v ? '0' + v : '-';
                    draw_mark(x + i * 4, y + 1, mc, col);
                }
            }
        }
    }
    score_dirty = 0;
}

static void draw_hud(void)
{
    rect_fast(0, 26, SCR_W, 8, C_LANE);
    draw_text(4, 27, turn ? "IA" : "VOCE", turn ? C_MAG : C_CYN, 1);
    draw_text(34, 27, "FRAME", C_ORG, 1);
    draw_num(56, 27, frame_no, C_ORG);
    draw_text(66, 27, "BOLA", C_ORG, 1);
    draw_num(84, 27, ball_no, C_ORG);
    if (phase == PH_AIM && turn == 0) {
        draw_text(94, 27, "EF", C_ORG, 1);
        if (efeito > 0) {
            draw_text(103, 27, "+", C_MAG, 1);
            draw_num(107, 27, efeito, C_MAG);
        } else if (efeito < 0) {
            draw_text(103, 27, "-", C_MAG, 1);
            draw_num(107, 27, -efeito, C_MAG);
        } else
            draw_num(103, 27, 0, C_MAG);
    } else if (phase == PH_ROLL && turn == 0)
        draw_text(94, 27, "GUIE", C_MAG, 1);
    hud_dirty = 0;
}

static void draw_msg(void)
{
    const char *s;
    unsigned char col;
    char buf[12];
    int i;
    if (msg_kind == 1) {
        s = "STRIKE!";
        col = C_MAG;
    } else if (msg_kind == 2) {
        s = "SPARE!";
        col = C_CYN;
    } else if (msg_kind == 3) {
        s = "CALHA!";
        col = C_ORG;
    } else if (msg_kind == 5) {
        s = "NADA CAIU";
        col = C_ORG;
    } else {
        /* "N PINO" / "N PINOS" montado a mao */
        buf[0] = (char)('0' + last_knocked);
        buf[1] = ' ';
        buf[2] = 'P'; buf[3] = 'I'; buf[4] = 'N'; buf[5] = 'O';
        i = 6;
        if (last_knocked != 1)
            buf[i++] = 'S';
        buf[i] = 0;
        s = buf;
        col = turn ? C_MAG : C_CYN;
    }
    panel(29, 92, 70, 20, C_LANE, col);
    draw_text_c(98, s, col, 2);
}

/* ---------------- mecanica ---------------- */

static void reset_pins(void)
{
    int i;
    for (i = 0; i < 10; i++) {
        pins[i].fx = pin_home[i][0] << 4;
        pins[i].fy = pin_home[i][1] << 4;
        pins[i].vx = pins[i].vy = 0;
        pins[i].state = 1;
        pins[i].t = 0;
    }
    pins_standing = 10;
}

static void clear_dead_wood(void)
{
    int i, n = 0;
    for (i = 0; i < 10; i++) {
        if (pins[i].state != 1)
            pins[i].state = 0;
        else
            n++;
    }
    pins_standing = n;
}

static void ai_plan(void)
{
    int err = (int)(rnd() % (unsigned int)(17 - difficulty * 2))
              - (8 - difficulty);
    if (rnd() & 1) {            /* sai da direita, curva p/ esquerda */
        ai_aim_x = 84 + err;
        efeito = -(2 + (int)(rnd() & 1));
        ai_pocket = 68;
    } else {                    /* sai da esquerda, curva p/ direita */
        ai_aim_x = 44 + err;
        efeito = 2 + (int)(rnd() & 1);
        ai_pocket = 60;
    }
    ai_aim_x = clampi(ai_aim_x, 30, 98);
}

static void setup_throw(void)
{
    phase = PH_AIM;
    phase_t = 0;
    bowler_y = 172;
    gutter_flag = 0;
    ball_done = 0;
    ball_hidden = 1;
    msg_kind = 0;
    msg_drawn = 0;
    if (turn == 0) {
        aim_x = aim_saved[0];
        efeito = efeito_saved[0];
    } else {
        ai_plan();
        aim_x = 64;             /* IA caminha ate a posicao */
    }
    aim_fx = aim_x << 4;
    ball_x = aim_x + 9;
    ball_y = bowler_y + 4;
    ball_vx = 0;
    pins_standing = popcount10(standing_mask());
    need_scene = 1;
    score_dirty = 1;
    hud_dirty = 1;
}

static void release_ball(void)
{
    phase_t = 0;
    ball_fx = aim_x << 4;
    ball_fy = BALL_Y0 << 4;
    ball_vx = (int)(rnd() & 3) - 1;  /* leve variacao da mao */
    ball_vy = -42;
    ball_done = 0;
    ball_hidden = 0;
    hook_acc = 0;
    pins_before = standing_mask();
    if (aim_x <= 29 || aim_x >= 99)
        gutter_flag = 1;
    hud_dirty = 1;
    ball_x = aim_x;
    ball_y = BALL_Y0;
    phase = PH_ROLL;            /* por ultimo: mascara ja capturada */
    sfx_start(1);               /* quem lancou */
}

static void knock_pin(int i, int vx, int vy)
{
    pins[i].state = 2;
    pins[i].t = 0;
    pins[i].fx = pin_home[i][0] << 4;
    pins[i].fy = pin_home[i][1] << 4;
    pins[i].vx = vx;
    pins[i].vy = vy;
}

static void roll_step(int input)
{
    int i, j, bx, by;
    phase_t++;
    /* guia e efeito: so fora da calha */
    if (!gutter_flag) {
        if (turn == 0) {
            if (input & MOVE_LEFT)
                ball_vx -= 3;
            if (input & MOVE_RIGHT)
                ball_vx += 3;
        } else if ((phase_t & 1) == 0) {
            /* IA corrige rumo ao bolso, com ruido */
            int want = aim_x + (ai_pocket - aim_x) *
                       (BALL_Y0 - ball_y) / 74;
            if ((rnd() & 7) != 0) {
                if (ball_x < want - 2)
                    ball_vx += 2;
                else if (ball_x > want + 2)
                    ball_vx -= 2;
            }
        }
        if (ball_y < 122) {     /* o efeito morde no fim da pista */
            hook_acc ^= 1;
            if (hook_acc)
                ball_vx += efeito;
        }
        ball_vx = clampi(ball_vx, -34, 34);
        ball_vx -= ball_vx >> 5;
    }
    ball_fx += ball_vx;
    ball_fy += ball_vy;
    bx = ball_fx >> 4;
    by = ball_fy >> 4;
    if (!gutter_flag && ball_y > 84 && (bx <= 29 || bx >= 99)) {
        gutter_flag = 1;        /* caiu na calha: nao volta */
        ball_fx = (bx <= 29 ? GUT_L : GUT_R) << 4;
        ball_vx = 0;
        sfx_start(5);
    }
    if (gutter_flag)
        ball_fx = (bx < 64 ? GUT_L : GUT_R) << 4;
    ball_x = ball_fx >> 4;
    ball_y = by;
    if (ball_y <= 42 || ball_vy > -8)
        ball_done = 1;

    /* bola x pinos */
    if (!gutter_flag && !ball_done)
        for (i = 0; i < 10; i++) {
            int dx, dy;
            if (pins[i].state != 1)
                continue;
            dx = pin_home[i][0] - ball_x;
            dy = pin_home[i][1] - ball_y;
            if (dx * dx + dy * dy < 64) {
                knock_pin(i, ball_vx / 2 + dx * 6,
                          ball_vy / 3 - 5);
                ball_vx += (ball_x - pin_home[i][0]) * 3;
                ball_vy -= ball_vy >> 2;    /* perde forca */
                if (sfx_frames <= 0)
                    sfx_start(2);           /* estrondo */
            }
        }

    /* pinos caindo: movimento e cadeia */
    for (i = 0; i < 10; i++) {
        struct pin *p = &pins[i];
        if (p->state != 2)
            continue;
        p->t++;
        p->fx += p->vx;
        p->fy += p->vy;
        p->vx -= p->vx >> 3;
        p->vy -= p->vy >> 3;
        if (p->fx < 24 << 4 || p->fx > 104 << 4)
            p->vx = -(p->vx >> 1);
        if (p->fy < 40 << 4 || p->fy > 84 << 4)
            p->vy = -(p->vy >> 1);
        p->fx = clampi(p->fx, 22 << 4, 106 << 4);
        p->fy = clampi(p->fy, 38 << 4, 86 << 4);
        for (j = 0; j < 10; j++) {
            int dx, dy;
            if (pins[j].state != 1)
                continue;
            dx = pin_home[j][0] - (p->fx >> 4);
            dy = pin_home[j][1] - (p->fy >> 4);
            if (dx * dx + dy * dy < 100 &&
                (iabs(p->vx) > 6 || iabs(p->vy) > 6)) {
                knock_pin(j, p->vx * 3 / 4 + dx * 5,
                          p->vy * 3 / 4 - 4);
                p->vx >>= 1;
                p->vy >>= 1;
                if (sfx_frames <= 0)
                    sfx_start(2);
            }
        }
        if (p->t > 20 || (iabs(p->vx) < 3 && iabs(p->vy) < 3 &&
                          p->t > 8))
            p->state = 3;
    }
    pins_standing = popcount10(standing_mask());
}

static int any_falling(void)
{
    int i;
    for (i = 0; i < 10; i++)
        if (pins[i].state == 2)
            return 1;
    return 0;
}

static void resolve_throw(void)
{
    int knocked = popcount10(pins_before) -
                  popcount10(standing_mask());
    int spare = 0;
    if (knocked < 0)
        knocked = 0;
    last_knocked = knocked;
    if (turn == 0) {
        rolls_p[nrolls_p++] = (unsigned char)knocked;
        if (gutter_flag)
            stats[4]++;
    } else
        rolls_e[nrolls_e++] = (unsigned char)knocked;
    if (frame_no < 10) {
        if (ball_no == 1)
            cur_first = knocked;
        else if (cur_first + knocked == 10 && cur_first < 10)
            spare = 1;
    } else {
        f10_balls[ball_no - 1] = knocked;
        if (ball_no == 2 && f10_balls[0] < 10 &&
            f10_balls[0] + knocked == 10)
            spare = 1;
    }
    if (knocked == 10 && popcount10(pins_before) == 10 &&
        (ball_no == 1 || frame_no == 10)) {
        msg_kind = 1;           /* strike */
        stats[turn ? 2 : 0]++;
        sfx_start(3);
    } else if (spare) {
        msg_kind = 2;
        stats[turn ? 3 : 1]++;
        sfx_start(4);
    } else if (gutter_flag)
        msg_kind = 3;
    else if (knocked == 0)
        msg_kind = 5;
    else
        msg_kind = 4;
    refresh_scores();
    phase = PH_RESULT;
    phase_t = 0;
    msg_drawn = 0;
}

/* depois do resultado: proxima bola, proximo frame ou fim.
 * Devolve 0 quando a partida acaba. */
static int advance_after_throw(void)
{
    int frame_done = 0;
    if (frame_no < 10) {
        if (ball_no == 1 && last_knocked < 10) {
            ball_no = 2;
            clear_dead_wood();
            setup_throw();
            return 1;
        }
        frame_done = 1;
    } else {
        if (ball_no == 1) {
            ball_no = 2;
            if (f10_balls[0] == 10)
                reset_pins();
            else
                clear_dead_wood();
            setup_throw();
            return 1;
        }
        if (ball_no == 2 &&
            (f10_balls[0] == 10 ||
             f10_balls[0] + f10_balls[1] == 10)) {
            ball_no = 3;
            if (f10_balls[1] == 10 ||
                (f10_balls[0] < 10 &&
                 f10_balls[0] + f10_balls[1] == 10))
                reset_pins();
            else
                clear_dead_wood();
            setup_throw();
            return 1;
        }
        frame_done = 1;
    }
    if (frame_done) {
        ball_no = 1;
        cur_first = 0;
        f10_balls[0] = f10_balls[1] = f10_balls[2] = 0;
        if (turn == 0) {
            turn = 1;
        } else {
            turn = 0;
            frame_no++;
            if (frame_no > 10)
                return 0;
        }
        reset_pins();
        setup_throw();
    }
    return 1;
}

static void aim_step(int input, int prev_input)
{
    if (turn == 0) {
        if (input & MOVE_LEFT)
            aim_fx -= 20;
        if (input & MOVE_RIGHT)
            aim_fx += 20;
        aim_fx = clampi(aim_fx, 24 << 4, 104 << 4);
        aim_x = aim_fx >> 4;
        /* efeito: cima/baixo, com repeticao lenta */
        if ((input & (MOVE_UP | MOVE_DOWN)) &&
            (!(prev_input & (MOVE_UP | MOVE_DOWN)) ||
             ++efeito_rep > 12)) {
            efeito_rep = 0;
            efeito += (input & MOVE_UP) ? 1 : -1;
            efeito = clampi(efeito, -3, 3);
            hud_dirty = 1;
            sfx_start(6);
        }
        if (!(input & (MOVE_UP | MOVE_DOWN)))
            efeito_rep = 0;
        aim_saved[0] = aim_x;
        efeito_saved[0] = efeito;
        if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE)) {
            phase = PH_APPROACH;
            phase_t = 0;
            hud_dirty = 1;
        }
    } else {
        /* IA caminha ate a posicao e lanca */
        if (aim_x < ai_aim_x)
            aim_x++;
        else if (aim_x > ai_aim_x)
            aim_x--;
        aim_fx = aim_x << 4;
        if (++phase_t > 26 && aim_x == ai_aim_x) {
            phase = PH_APPROACH;
            phase_t = 0;
        }
    }
    ball_x = aim_x + 9;
    ball_y = bowler_y + 4;
}

static int match_step(int input, int prev_input)
{
    if (phase == PH_AIM) {
        aim_step(input, prev_input);
    } else if (phase == PH_APPROACH) {
        phase_t++;
        bowler_y = 172 - phase_t;       /* corrida curta */
        if (phase_t >= 13) {
            bowler_y = 159;
            release_ball();
        } else {
            ball_x = aim_x + 9;
            ball_y = bowler_y + (phase_t < 7 ? 7 : -2);
        }
    } else if (phase == PH_ROLL) {
        roll_step(input);
        if (ball_done && !any_falling() && phase_t > 24)
            resolve_throw();
    } else {                            /* PH_RESULT */
        phase_t++;
        if (phase_t > (turn ? 20 : 32))
            return advance_after_throw();
    }
    return 1;
}

/* desenho incremental do quadro: save-under do jogador e da
 * bola, salto quando nada mudou (mira parada) */
static signed char drawn_swing;
static unsigned char drawn_watch;

static void draw_frame(void)
{
    int swing = 0;
    if (need_scene) {
        draw_scene();
        draw_scorecard();
        draw_hud();
        need_scene = 0;
        drawn_watch = 0;
        drawn_valid = 0;
        under_bowler.drawn = 0;
        under_ball.drawn = 0;
    }
    if (score_dirty)
        draw_scorecard();
    if (hud_dirty)
        draw_hud();

    if (phase == PH_AIM || phase == PH_APPROACH) {
        if (phase == PH_APPROACH)
            swing = phase_t < 7 ? -1 : 1;
        if (drawn_valid && aim_x == drawn_bx &&
            bowler_y == drawn_by && ball_x == drawn_ball_x &&
            ball_y == drawn_ball_y && swing == drawn_swing)
            return;
        under_restore((struct under *)&under_ball);
        under_restore(&under_bowler);
        under_capture(&under_bowler, aim_x, bowler_y, 10, 11, 13);
        under_capture((struct under *)&under_ball,
                          ball_x, ball_y, 8, 8, 8);
        draw_bowler_at(aim_x, bowler_y,
                       turn ? C_MAG : C_CYN, swing);
        draw_ball_at(ball_x, ball_y);
        drawn_bx = aim_x;
        drawn_by = bowler_y;
        drawn_ball_x = ball_x;
        drawn_ball_y = ball_y;
        drawn_swing = swing;
        drawn_valid = 1;
    } else if (phase == PH_ROLL) {
        int watch_x = clampi(aim_x - 19, 14, 112);
        under_restore((struct under *)&under_ball);
        under_restore(&under_bowler);
        if (any_falling())
            draw_deck();
        if (!drawn_watch) {
            draw_bowler_at(watch_x, 166,
                           turn ? C_MAG : C_CYN, 1);
            drawn_watch = 1;
        }
        under_capture((struct under *)&under_ball,
                          ball_x, ball_y, 8, 8, 8);
        if (!ball_done || ball_y > 44)
            draw_ball_at(ball_x, ball_y);
        drawn_ball_x = ball_x;
        drawn_ball_y = ball_y;
        drawn_valid = 1;
    } else {                            /* resultado */
        if (!msg_drawn) {
            draw_deck();
            draw_lane_marks();
            draw_bowler_at(clampi(aim_x - 19, 14, 112), 166,
                           turn ? C_MAG : C_CYN, 1);
            draw_msg();
            msg_drawn = 1;
            drawn_valid = 0;
            under_bowler.drawn = 0;
            under_ball.drawn = 0;
        }
    }
}

static void setup_match(void)
{
    z80_outp(0x80, 0x9A);               /* CG6 CSS=1 */
    memset(rolls_p, 0, sizeof rolls_p);
    memset(rolls_e, 0, sizeof rolls_e);
    memset(stats, 0, sizeof stats);
    nrolls_p = nrolls_e = 0;
    score_p = score_e = 0;
    turn = 0;
    frame_no = 1;
    ball_no = 1;
    cur_first = 0;
    f10_balls[0] = f10_balls[1] = f10_balls[2] = 0;
    aim_saved[0] = 64;
    efeito_saved[0] = 0;
    reset_pins();
    mirror_score();
    setup_throw();
    game_state = 1;
}

static void play_match(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    int tick_acc = 0;
    setup_match();
    for (;;) {
        int input, dt, step, alive = 1;
        unsigned int now = ticks;
        tick_acc += (int)(now - last_ticks);
        last_ticks = now;
        dt = tick_acc / 12;
        tick_acc -= dt * 12;
        if (dt < 1) dt = 1;
        if (dt > 3) {
            dt = 3;
            tick_acc = 0;
        }
        input = read_input();
        for (step = 0; step < dt; step++) {
            if (!match_step(input, prev_input)) {
                alive = 0;
                break;
            }
            prev_input = input;
        }
        prev_input = input;
        draw_frame();
        sfx_tick(dt);
        if (phase == PH_ROLL && sfx_frames <= 0)
            ay_noise(11, 4);            /* rolamento */
        if (!alive)
            return;
        frame_wait();
    }
}

/* ---------------- titulo e fim de partida ---------------- */

static void draw_title(void)
{
    int i;
    game_state = 0;
    z80_outp(0x80, 0x9A);               /* CG6 CSS=1 */
    turn = 0;
    frame_no = 1;
    ball_no = 1;
    reset_pins();
    draw_scene();
    rect_fast(0, 0, SCR_W, 3, C_ORG);
    draw_text_c(6, "BOLICHE", C_MAG, 3);
    draw_text_c(24, "10 PINOS CONTRA A IA", C_ORG, 1);
    draw_bowler_at(52, 158, C_CYN, 1);
    draw_ball_at(70, 118);
    for (i = 0; i < 3; i++)
        rect_fast(66 + i * 4, 104 - i * 5, 2, 2, C_MAG);
    draw_text_c(180, "O/P POSICIONA Q/A EFEITO", C_ORG, 1);
    /* faixa inferior com credito (sobre a area de corrida) */
    rect_fast(0, 186, SCR_W, 6, C_MAG);
    draw_text_c(186, "MARCELO COELHO SILVA", C_LANE, 1);
    drawn_valid = 0;
}

static void wait_fire(int y, const char *msg)
{
    int input, prev = 0xFFFF;
    int frame_no_w = 0;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            sound_off();
            return;
        }
        prev = input;
        sfx_tick(1);
        if (game_state == 2 && sfx_frames == 0 && sfx_kind == 7 &&
            score_p != score_e)
            sfx_start(score_p > score_e ? 8 : 9);
        frame_wait();
        frame_no_w++;
        if ((frame_no_w & 15) == 0) {
            rect_fast(9, y, 110, 7, C_LANE);
            if ((frame_no_w >> 4) & 1)
                draw_text_c(y, msg, C_ORG, 1);
        }
    }
}

static void title_screen(void)
{
    draw_title();
    wait_fire(172, "M TECLADO - FOGO JOYSTICK");
    control_joystick_mode = input_fire_joy && !input_fire_key;
    rng_state ^= (unsigned int)ticks;
}

static void game_over_screen(void)
{
    game_state = 2;
    refresh_scores();
    sfx_start(7);                       /* apito final */
    if (score_p > score_e) {
        wins++;
        difficulty = wins > 5 ? 5 : wins;
    }
    panel(14, 52, 100, 86, C_LANE, C_ORG);
    if (score_p > score_e)
        draw_text_c(58, "VOCE VENCEU!", C_CYN, 2);
    else if (score_e > score_p)
        draw_text_c(58, "IA VENCEU", C_MAG, 2);
    else
        draw_text_c(58, "EMPATE", C_ORG, 2);
    draw_text(30, 82, "VOCE", C_CYN, 1);
    draw_num(50, 82, score_p, C_CYN);
    draw_text(72, 82, "IA", C_MAG, 1);
    draw_num(82, 82, score_e, C_MAG);
    draw_text(24, 96, "STRIKES", C_ORG, 1);
    draw_num(56, 96, stats[0], C_CYN);
    draw_num(82, 96, stats[2], C_MAG);
    draw_text(24, 106, "SPARES", C_ORG, 1);
    draw_num(56, 106, stats[1], C_CYN);
    draw_num(82, 106, stats[3], C_MAG);
    if (score_p > score_e) {
        draw_text_c(120, "IA MAIS DIFICIL", C_MAG, 1);
        draw_text(42, 128, "NIVEL", C_ORG, 1);
        draw_num(66, 128, difficulty + 1, C_MAG);
    }
    draw_scorecard();
    wait_fire(142, "FOGO VOLTA");
}

/* ---------------- modo de jogo e partida ---------------- */

#define MC_KEY0    ((volatile unsigned char *)0x011B)
#define MC_JOB     ((volatile unsigned char *)0x0120)
#define MC_SHAPE0  ((volatile unsigned char *)0x0125)
#define MC_JOBM    ((volatile unsigned char *)0x0130)
#define MC_RECORD  ((volatile unsigned char *)0x010B)

static void gaming_mode_init(void)
{
    static const unsigned char init_tab[][2] = {
        {0x04, 0x01}, {0x05, 0x01}, {0x06, 0x00},
        {0x09, 0x0B}, {0x0A, 0x01},
        {0x20, 0xC9}, {0x23, 0x00}, {0x24, 0x00},
        {0x30, 0xC9}, {0x39, 0x00}, {0x42, 0x00},
        {0x4B, 0x00}, {0x5E, 0x00},
        {0x63, 0x00}, {0x64, 0x80}, {0x65, 0x00}, {0x66, 0x82}
    };
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    int i;
    memset((void *)page, 0xFF, 256);    /* servicos desligados */
    memset((void *)MC_RECORD, 0, 16);
    for (i = 0; i < 17; i++)
        page[init_tab[i][0]] = init_tab[i][1];
}

int main(void)
{
    rng_state = 0xACE1;
    difficulty = 0;
    wins = 0;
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
        play_match();
        game_over_screen();
    }
    return 0;
}

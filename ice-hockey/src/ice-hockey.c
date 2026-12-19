/*
 * ICE HOCKEY MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do hoquei 2 contra 2 (Ice
 * Hockey, Atari 2600, conjunto MC 1000 Software): patinar com
 * inercia no gelo, pegar o disco, passar, chutar, roubar com
 * body-check, relogio de partida e placar. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos e
 * sons sao originais. O original e para 2 jogadores; aqui e
 * 1 jogador contra a IA (declarado no README).
 * Credito: Marcelo Coelho Silva.
 *
 * Times de 2: atacante + goleiro. Voce controla um dos ciano e
 * o outro age sozinho (goleiro guarda a area; atacante cobre/
 * apoia). O controle ALTERNA: quem pega o disco passa a ser
 * controlado, e o fogo sem disco (longe do portador) alterna
 * manualmente; perto do portador adversario, o fogo e o
 * body-check. Com disco: toque no fogo passa ao companheiro,
 * segurar e soltar chuta (forca pelo tempo segurado).
 *
 * Motor reaproveitado dos portes anteriores (Freeway/Combat/
 * Beamrider MC-1000): modo de jogo (gaming mode, TLOAD, pagina
 * 0x0100 reinicializada, placar espelhado, IRQ da ROM nao
 * encadeada, IRQ propria de 368 Hz, dt compensado), desenho
 * incremental com save-under, matriz direta pelo AY-3-8910
 * (reg7 reescrito a cada varredura) e modo de entrada por quem
 * comeca (fogo = joystick, M/espaco = teclado; Q e o "baixo"
 * do joystick 1).
 *
 * VIDEO: CG6 do MC6847, 128x192, 4 cores, VRAM em 0x8000,
 * porta 0x80 = 0x9A (CSS=1: buff/ciano/magenta/laranja). Gelo
 * buff, voce ciano, IA magenta, tabelas/linhas/disco laranja.
 * CG6 e nao RG6 porque o jogo vive de distinguir os dois
 * times e o disco sobre o gelo; em RG6 (2 cores) os quatro
 * patinadores seriam todos brancos. A quadra e vertical
 * (gols em cima/embaixo) para aproveitar os 192 px de altura.
 * Custo declarado: metade da resolucao horizontal.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

/* cores CG6 CSS=1: 0 buff (gelo) 1 ciano (voce)
 *                  2 magenta (IA) 3 laranja (linhas/disco) */
#define C_ICE 0
#define C_YOU 1
#define C_AI  2
#define C_ORG 3

#define SCR_W 128
#define SCR_H 192

/* quadra (centros em px): tabelas x 4..123, y 18..189 */
#define RINK_L 12
#define RINK_R 115
#define RINK_T 34
#define RINK_B 173
#define GOAL_CX 64
#define GOAL_L 53
#define GOAL_R 75
#define GOAL_TY 30          /* linha do gol da IA (cima) */
#define GOAL_BY 177         /* linha do seu gol (baixo) */
#define CENTER_Y 103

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

static void draw_num(int x, int y, int value, int digits,
                     unsigned char c)
{
    char buf[3];
    if (value < 0) value = 0;
    if (digits == 2) {
        buf[0] = (char)('0' + value / 10);
        buf[1] = (char)('0' + value % 10);
        buf[2] = 0;
    } else {
        buf[0] = (char)('0' + value);
        buf[1] = 0;
    }
    draw_text(x, y, buf, c, 1);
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
static int sfx_kind;    /* 1 passe 2 chute 3 body-check 4 trave
                           5 gol 6 apito 7 defesa 8 selecao
                           9 vitoria 10 derrota 11 alterna */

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
    static const unsigned char dur[12] = {
        0, 5, 9, 14, 16, 70, 22, 10, 6, 60, 45, 5
    };
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static void sfx_tick(int dt)
{
    static const int base[12] = {
        0, 300, 450, 500, 64, 112, 72, 220, 160, 0, 740, 160
    };
    static const signed char slope[12] = {
        0, 0, -40, 0, 0, 0, 0, -8, 0, 0, -12, 0
    };
    static const unsigned char noise_t[12] = {
        0, 0, 0, 11, 0, 6, 8, 0, 0, 0, 0, 0
    };
    int noise = 0;
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else {
            int period = base[sfx_kind] +
                         slope[sfx_kind] * sfx_frames;
            if (sfx_kind == 5)
                period = sfx_frames > 35 ? 128 : 96;
            else if (sfx_kind == 9) {
                static const int notes[8] = {
                    255, 191, 152, 127, 95, 76, 64, 57
                };
                period = notes[(60 - sfx_frames) >> 3];
            }
            ay_tone(0, period, sfx_kind == 5 ? 12 : 10);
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
 * Posicoes/velocidades em ponto fixo de 4 bits (1/16 de pixel
 * por passo de ~1/30 s). Direcoes em 8 rumos (0 = leste,
 * cresce no sentido horario, y para baixo).
 * Patinadores: 0 seu atacante, 1 seu goleiro, 2 atacante da
 * IA, 3 goleiro da IA. Voce ataca o gol de cima. */

static const signed char dir8_x[8] = { 16, 11, 0, -11, -16, -11, 0, 11 };
static const signed char dir8_y[8] = { 0, 11, 16, 11, 0, -11, -16, -11 };

struct skater {
    int x, y, vx, vy;
    signed char face, stumble, lunge, cool;
};
struct skater sk[4];

struct puckst {
    int x, y, vx, vy, owner, pass_target, shot_by;
    int no_pickup, last_owner;
};
struct puckst puck;

int game_state;         /* 0 titulo, 1 partida, 2 fim */
int phase;              /* 0 saida, 1 jogo, 2 gol */
int score_p, score_e;
int time_left_steps;
int clock_min, clock_sec;
int ctrl_idx;           /* patinador ciano controlado: 0 ou 1 */
int puck_owner;         /* espelho de puck.owner p/ o smoke */
int puck_x, puck_y;     /* espelhos em px */
int player_x, player_y; /* controlado, em px */
int ai_x, ai_y;         /* atacante da IA, em px */
int pos_x[4], pos_y[4]; /* posicoes em px, p/ decisoes */
int stats[7];
#define shots_p stats[0]
#define shots_e stats[1]
#define saves_p stats[2]
#define saves_e stats[3]
#define checks_p stats[4]
#define checks_e stats[5]
#define passes_p stats[6]
int difficulty, wins;   /* sobe a cada partida vencida */

static int g_i, g_j, g_s, g_px, g_py, g_spd;
static int g_ax, g_ay, g_tx, g_ty, g_maxv, g_home;
static struct skater *g_a, *g_b;
static int phase_t;
static int charge_t, charging;
static int switch_cd;
static int ai_hold_t, ai_t;
static int clear_t;             /* goleiro automatico com disco */
static int hud_dirty, hud_t, frame_no;
static int msg_kind, msg_drawn, need_rink;            /* 0 nada 1 saida 2 seu gol 3 gol IA */
static unsigned int rng_state;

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
    *(volatile unsigned char *)0x0123 = (unsigned char)score_p;
    *(volatile unsigned char *)0x0124 = (unsigned char)score_e;
}

#define sk_px(i) (sk[i].x >> 4)
#define sk_py(i) (sk[i].y >> 4)

/* perto? raio pequeno (sem overflow de 16 bits) */
static int near_px(int ax, int ay, int bx, int by, int r)
{
    int dx = ax - bx, dy = ay - by;
    if (iabs(dx) > r || iabs(dy) > r)
        return 0;
    return dx * dx + dy * dy <= r * r;
}

static int dir_from_delta(int dx, int dy)
{
    static const signed char oct[9] = { 5, 6, 7, 4, 0, 0, 3, 2, 1 };
    int ax = iabs(dx), ay = iabs(dy);
    int sx = dx > 0 ? 1 : dx < 0 ? -1 : 0;
    int sy = dy > 0 ? 1 : dy < 0 ? -1 : 0;
    if (ax > ay * 2)
        sy = 0;
    else if (ay > ax * 2)
        sx = 0;
    return oct[(sy + 1) * 3 + sx + 1];
}

/* ---------------- desenho: quadra, HUD, patinadores ---------------- */

static void draw_hud(void)
{
    rect_fast(0, 0, SCR_W, 16, C_ICE);
    draw_text(2, 5, "VOCE", C_YOU, 1);
    draw_num(20, 5, score_p, 2, C_YOU);
    draw_num(52, 5, clock_min, 1, C_ORG);
    draw_text(56, 5, ":", C_ORG, 1);
    draw_num(60, 5, clock_sec, 2, C_ORG);
    draw_text(98, 5, "IA", C_AI, 1);
    draw_num(108, 5, score_e, 2, C_AI);
    hud_dirty = 0;
}

/* blocos {dx, dy, w, h, cor}: 0 time, 1 laranja, 2 gelo,
 * 3 protecao do goleiro (so p/ goleiro, cor do time) */
static void draw_blks(const signed char *b, int cx, int cy,
                      unsigned char tc, int goalie)
{
    for (; b[0] != 127; b += 5) {
        if (b[4] == 3 && goalie != 1 && goalie != -2)
            continue;
        rect_fast(cx + (goalie < 0 ? -b[0] - b[2] + 1 : b[0]),
                  cy + b[1], b[2], b[3],
                  b[4] == 1 ? C_ORG : b[4] == 2 ? C_ICE : tc);
    }
}

static const signed char circle12[] = {
    -6,-12,13,1,1, -6,12,13,1,1, -12,-6,1,13,1, 12,-6,1,13,1,
    -10,-10,6,1,1, 5,-10,6,1,1, -10,10,6,1,1, 5,10,6,1,1, 127
};
static const signed char circle7[] = {
    -3,-7,7,1,1, -3,7,7,1,1, -7,-3,1,7,1, 7,-3,1,7,1,
    -5,-5,3,1,1, 3,-5,3,1,1, -5,5,3,1,1, 3,5,3,1,1, 127
};

/* quadra por tabela: {x, y, w, h, cor} */
static const unsigned char rink_rects[][5] = {
    {4,18,120,172,C_ORG}, {7,21,114,166,C_ICE},
    {7,21,114,2,C_AI}, {7,184,114,3,C_YOU},
    {52,21,25,9,C_AI}, {52,177,25,10,C_YOU},
    {52,30,25,1,C_ORG}, {52,176,25,1,C_ORG},
    {51,29,3,3,C_ORG}, {75,29,3,3,C_ORG},
    {51,175,3,3,C_ORG}, {75,175,3,3,C_ORG},
    {47,31,1,13,C_AI}, {80,31,1,13,C_AI}, {47,43,34,1,C_AI},
    {47,163,1,13,C_YOU}, {80,163,1,13,C_YOU}, {47,163,34,1,C_YOU},
    {7,62,114,2,C_YOU}, {7,143,114,2,C_AI}, {7,103,114,2,C_ORG}
};

static void draw_rink(void)
{
    int i;
    clear_screen(C_ICE);
    draw_hud();
    for (i = 0; i < 21; i++)
        rect_fast(rink_rects[i][0], rink_rects[i][1],
                  rink_rects[i][2], rink_rects[i][3],
                  rink_rects[i][4]);
    for (i = 0; i < 6; i++) {           /* malha das redes */
        rect_fast(54 + i * 4, 21, 1, 9, C_ICE);
        rect_fast(54 + i * 4, 177, 1, 10, C_ICE);
    }
    draw_blks(circle12, GOAL_CX, CENTER_Y + 1, C_ORG, 0);
    plot(GOAL_CX, CENTER_Y + 1, C_ORG);
    for (i = 0; i < 4; i++)
        draw_blks(circle7, i & 1 ? 94 : 34, i & 2 ? 160 : 47,
                  C_ORG, 0);
    draw_text(58, 24, "IA", C_ICE, 1);
}

/* patinador original por blocos (ver draw_blks) */
static const signed char skater_blks[][5] = {
    {-5,-2,11,5,0},                    /* ombros/bracos */
    {-4,-3,9,7,0}, {-4,0,9,1,2},       /* tronco e faixa */
    {-3,3,3,5,1}, {1,3,3,5,1},         /* pernas e patins */
    {-6,2,4,6,3}, {3,2,4,6,3},         /* protecoes */
    {-2,-8,5,5,0}, {-2,-6,5,1,2},      /* capacete e viseira */
    {5,1,2,3,1}, {6,4,2,3,1}, {6,7,3,1,1}, /* taco e lamina */
    {127,0,0,0,0}
};

static void draw_skater_at(int cx, int cy, unsigned char tc,
                           int goalie, int face, int stumble,
                           int marker)
{
    if (marker)                 /* anel laranja nos pes */
        rect_fast(cx - 6, cy + 8, 13, 2, C_ORG);
    /* goalie<0 espelha os blocos (taco p/ a esquerda) */
    draw_blks(skater_blks[0], cx + (stumble ? 1 : 0), cy, tc,
              dir8_x[face] < 0 ? (goalie ? -2 : -1) : goalie);
    if (stumble)                /* estrela da batida */
        rect_fast(cx, cy - 10, 1, 1, C_ORG);
}

/* save-under: captura o fundo de todos antes de desenhar
 * qualquer um, restaura todos ao apagar (sem piscada).
 * Captura/restaura em assembly: memcpy linha a linha em C
 * derrubava o ritmo do quadro. Caixa de 5 bytes de largura.
 * struct under: bx,y,h,drawn (int), data[5*21] */
struct under {
    int bx, y, h, drawn;
    unsigned char data[5 * 21];
};
static struct under under_sk[4];
static struct under under_puck;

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

static void erase_entities(void)
{
    int i;
    under_restore(&under_puck);
    for (i = 3; i >= 0; i--)
        under_restore(&under_sk[i]);
}

static void draw_entities(void)
{
    g_px = puck.x >> 4;
    g_py = puck.y >> 4;
    for (g_i = 0; g_i < 4; g_i++)
        under_capture(&under_sk[g_i], pos_x[g_i], pos_y[g_i],
                      8, 11, 9);
    under_capture(&under_puck, g_px, g_py, 3, 3, 3);
    /* disco laranja com miolo magenta (visivel sobre as linhas) */
    rect_fast(g_px - 1, g_py - 1, 3, 3, C_ORG);
    rect_fast(g_px, g_py, 1, 1, C_AI);
    for (g_i = 0; g_i < 4; g_i++)
        draw_skater_at(pos_x[g_i], pos_y[g_i],
                       g_i < 2 ? C_YOU : C_AI, g_i & 1,
                       sk[g_i].face, sk[g_i].stumble > 0,
                       g_i == ctrl_idx && phase == 1);
    if (charging && puck.owner == ctrl_idx)
        rect_fast(pos_x[ctrl_idx] - 6, pos_y[ctrl_idx] + 8,
                  charge_t > 24 ? 12 : charge_t >> 1, 2, C_ORG);
}

static void draw_msg(void)
{
    static const char *msgs[4] = { "", "SAIDA", "GOL!", "GOL DA IA" };
    static const unsigned char cols[4] = { 0, C_ORG, C_YOU, C_AI };
    int scale = msg_kind == 1 ? 1 : 2;
    panel(24, 82, 80, 18, C_ICE, cols[msg_kind]);
    draw_text_c(87, msgs[msg_kind], cols[msg_kind], scale);
}

/* ---------------- mecanica ---------------- */

static void faceoff(void)
{
    static const struct skater start[4] = {
        {52 << 4, 118 << 4, 0, 0, 6, 0, 0, 0},
        {GOAL_CX << 4, 169 << 4, 0, 0, 6, 0, 0, 0},
        {76 << 4, 88 << 4, 0, 0, 2, 0, 0, 0},
        {GOAL_CX << 4, 38 << 4, 0, 0, 2, 0, 0, 0}
    };
    memcpy(sk, start, sizeof sk);
    memset(&puck, 0, sizeof puck);
    puck.x = GOAL_CX << 4;
    puck.y = (CENTER_Y + 1) << 4;
    puck.owner = -1;
    puck.pass_target = -1;
    puck.shot_by = -1;
    puck.last_owner = -1;
    ctrl_idx = 0;
    charging = 0;
    ai_hold_t = 0;
    clear_t = 0;
    phase = 0;
    phase_t = 45;
    msg_kind = 1;
}

/* velocidade do disco rumo a (tx,ty) com a forca dada */
static void puck_launch(int tx, int ty, int power)
{
    int dx = tx - (puck.x >> 4);
    int dy = ty - (puck.y >> 4);
    int ax = iabs(dx), ay = iabs(dy);
    if (ax == 0 && ay == 0) {
        puck.vx = 0;
        puck.vy = -power;
        return;
    }
    if (ay >= ax) {
        puck.vy = dy > 0 ? power : -power;
        puck.vx = (dx * power) / ay;
    } else {
        puck.vx = dx > 0 ? power : -power;
        puck.vy = (dy * power) / ax;
    }
}

static void launch(int from, int tx, int ty, int power, int target)
{
    puck_launch(tx, ty, power);
    puck.owner = -1;
    puck.pass_target = target;
    puck.shot_by = target < 0 ? from : -1;
    puck.last_owner = from;
    puck.no_pickup = 18;
}

static void do_pass(int from)
{
    int to = from ^ 1;
    launch(from, pos_x[to] + (sk[to].vx >> 2),
           pos_y[to] + (sk[to].vy >> 2), 62, to);
    if (from < 2)
        passes_p++;
    sfx_start(1);
}

static void do_shoot(int from, int tx, int ty, int power)
{
    launch(from, tx, ty, power, -1);
    if (from < 2)
        shots_p++;
    else
        shots_e++;
    sfx_start(2);
}

static void do_check(int attacker)
{
    int victim = puck.owner;
    struct skater *a = &sk[attacker], *v = &sk[victim];
    if (victim < 0)
        return;
    puck.owner = -1;
    puck.pass_target = -1;
    puck.shot_by = -1;
    puck.vx = a->vx + (v->x > a->x ? 26 : -26);
    puck.vy = a->vy + (v->y > a->y ? 18 : -18);
    puck.last_owner = victim;
    puck.no_pickup = 22;
    v->stumble = 50;
    v->vx = a->vx >> 1;
    v->vy = a->vy >> 1;
    a->lunge = 0;
    a->cool = attacker < 2 ? 45 : 75 - difficulty * 6;
    if (a->cool < 40)
        a->cool = 40;
    if (attacker < 2)
        checks_p++;
    else
        checks_e++;
    if (victim == ctrl_idx)
        charging = 0;
    sfx_start(3);
}

static void goal_scored(int player_goal)
{
    if (player_goal)
        score_p++;
    else
        score_e++;
    hud_dirty = 1;
    mirror_score();
    phase = 2;
    phase_t = 90;
    msg_kind = player_goal ? 2 : 3;
    charging = 0;
    sfx_start(5);
}

/* patinar rumo a um alvo: velocidade desejada proporcional a
 * distancia, aceleracao limitada (inercia do gelo) */
static void skate_to(struct skater *s, int tx, int ty, int maxv)
{
    g_ax = clampi((tx - (s->x >> 4)) * 2, -maxv, maxv);
    g_ay = clampi((ty - (s->y >> 4)) * 2, -maxv, maxv);
    s->vx += clampi(g_ax - s->vx, -3, 3);
    s->vy += clampi(g_ay - s->vy, -3, 3);
}

static void goalie_auto(int i)
{
    g_home = i == 1 ? 169 : 38;
    g_tx = clampi(puck_x + (puck.vx >> 2), 47, 81);
    g_ty = g_home;
    if (puck.owner == i)
        return;                 /* com disco: quem decide e outro */
    /* disco solto e lento na frente: sai para pegar */
    if (puck.owner < 0 && iabs(puck_y - g_home) < 20 &&
        iabs(puck.vx) < 40 && iabs(puck.vy) < 40) {
        g_tx = puck_x;
        g_ty = clampi(puck_y, RINK_T + 4, RINK_B - 4);
    }
    skate_to(&sk[i], g_tx, g_ty, i == 1 ? 32 : 27 + difficulty * 2);
}

static void forward_auto(void)
{
    /* seu atacante quando voce controla o goleiro */
    g_tx = GOAL_CX;
    g_ty = 116;
    if (puck.owner == 1) {              /* apoio p/ receber o passe */
        g_tx = pos_x[0] < GOAL_CX ? 38 : 90;
        g_ty = 118;
    } else if (puck.owner >= 2) {       /* volta marcando */
        g_tx = pos_x[puck.owner];
        g_ty = clampi(pos_y[puck.owner] + 26, 60, 158);
        if (sk[0].cool == 0 && (rnd() & 3) == 0 &&
            near_px(pos_x[0], pos_y[0], g_tx, pos_y[puck.owner], 18)) {
            sk[0].lunge = 10;
            sk[0].vx += clampi(sk[puck.owner].x - sk[0].x, -26, 26);
            sk[0].vy += clampi(sk[puck.owner].y - sk[0].y, -26, 26);
        }
    } else if (puck.owner < 0 && puck_y > 108) {
        g_tx = puck_x;             /* disco solto no seu campo */
        g_ty = puck_y;
    }
    skate_to(&sk[0], g_tx, g_ty, 40);
}

static void ai_step(void)
{
    g_maxv = 38 + difficulty * 2;
    if (g_maxv > 48)
        g_maxv = 48;
    if (puck.owner == 2) {
        ai_hold_t++;
        if (pos_y[2] > 136 && iabs(pos_x[2] - GOAL_CX) < 36 &&
            ai_hold_t > 18) {
            do_shoot(2, GOAL_CX + (int)(rnd() & 15) - 8,
                     GOAL_BY, 82 + difficulty * 5);
            ai_hold_t = 0;
            return;
        }
        if (ai_hold_t > 55 && (rnd() & 15) == 0 &&
            near_px(pos_x[2], pos_y[2], player_x, player_y, 22)) {
            do_pass(2);                     /* recua p/ o goleiro */
            ai_hold_t = 0;
            return;
        }
        g_tx = pos_x[2] < GOAL_CX ? 44 : 84; /* corredor livre */
        g_ty = 152;
    } else if (puck.owner == 3) {
        if (++clear_t > 18) {               /* goleiro da IA repassa */
            clear_t = 0;
            do_pass(3);
        }
        g_tx = GOAL_CX;
        g_ty = 84;
    } else if (puck.owner >= 0) {           /* voce com o disco */
        ai_hold_t = 0;
        g_tx = pos_x[puck.owner];
        g_ty = pos_y[puck.owner];
        if (sk[2].cool == 0 && (rnd() & 3) == 0 &&
            near_px(pos_x[2], pos_y[2], g_tx, g_ty, 17)) {
            sk[2].lunge = 10;
            sk[2].vx += clampi(sk[puck.owner].x - sk[2].x, -28, 28);
            sk[2].vy += clampi(sk[puck.owner].y - sk[2].y, -28, 28);
        }
    } else {                                /* disco solto */
        ai_hold_t = 0;
        g_tx = puck_x + (puck.vx >> 3);
        g_ty = puck_y + (puck.vy >> 3);
    }
    skate_to(&sk[2], g_tx, g_ty, g_maxv);
}

static void skater_physics(void)
{
    for (g_a = sk; g_a < sk + 4; g_a++) {
        g_maxv = g_a->stumble ? 14 : 52;
        if (g_a->stumble) g_a->stumble--;
        if (g_a->cool) g_a->cool--;
        if (g_a->lunge) g_a->lunge--;
        /* atrito do gelo: desliza longe, para devagar */
        g_a->vx = clampi(g_a->vx - (g_a->vx >> 4), -g_maxv, g_maxv);
        g_a->vy = clampi(g_a->vy - (g_a->vy >> 4), -g_maxv, g_maxv);
        g_a->x += g_a->vx;
        g_a->y += g_a->vy;
        if (g_a->x < RINK_L * 16 || g_a->x > RINK_R * 16) {
            g_a->x = clampi(g_a->x, RINK_L * 16, RINK_R * 16);
            g_a->vx = -(g_a->vx >> 1);
        }
        if (g_a->y < RINK_T * 16 || g_a->y > RINK_B * 16) {
            g_a->y = clampi(g_a->y, RINK_T * 16, RINK_B * 16);
            g_a->vy = -(g_a->vy >> 1);
        }
        if (iabs(g_a->vx) > 8 || iabs(g_a->vy) > 8)
            g_a->face = dir_from_delta(g_a->vx, g_a->vy);
    }
    /* separacao dos corpos (sem atravessar um ao outro) */
    for (g_a = sk; g_a < sk + 4; g_a++)
        for (g_b = g_a + 1; g_b < sk + 4; g_b++) {
            g_ax = (g_b->x - g_a->x) >> 4;
            g_ay = (g_b->y - g_a->y) >> 4;
            if (iabs(g_ax) < 9 && iabs(g_ay) < 11 && (g_ax || g_ay)) {
                if (iabs(g_ax) >= iabs(g_ay)) {
                    g_a->x -= g_ax >= 0 ? 6 : -6;
                    g_b->x += g_ax >= 0 ? 6 : -6;
                } else {
                    g_a->y -= g_ay >= 0 ? 6 : -6;
                    g_b->y += g_ay >= 0 ? 6 : -6;
                }
            }
        }
    /* body-check: contato durante o avanco rouba o disco */
    if (puck.owner >= 0)
        for (g_i = 0; g_i < 4; g_i++)
            if (g_i != puck.owner && sk[g_i].lunge > 0 &&
                (g_i < 2) != (puck.owner < 2) &&
                near_px(sk_px(g_i), sk_py(g_i), sk_px(puck.owner),
                        sk_py(puck.owner), 12)) {
                do_check(g_i);
                break;
            }
}

static int puck_speed(void)
{
    int ax = iabs(puck.vx), ay = iabs(puck.vy);
    return (ax > ay ? ax : ay) + ((ax < ay ? ax : ay) >> 1);
}

static void puck_physics(void)
{
    if (puck.owner >= 0) {
        struct skater *o = &sk[puck.owner];
        puck.x = o->x + dir8_x[o->face] * 8;
        puck.y = o->y + dir8_y[o->face] * 8;
        puck.vx = o->vx;
        puck.vy = o->vy;
        return;
    }
    if (puck.no_pickup > 0)
        puck.no_pickup--;
    puck.vx -= puck.vx >> 6;            /* gelo liso p/ o disco */
    puck.vy -= puck.vy >> 6;
    g_spd = puck_speed();
    for (g_s = 0; g_s < 2; g_s++) {
        puck.x += puck.vx >> 1;
        puck.y += puck.vy >> 1;
        g_px = puck.x >> 4;
        g_py = puck.y >> 4;
        if (g_px < 9 || g_px > 118) {
            puck.x = clampi(g_px, 9, 118) << 4;
            puck.vx = -(puck.vx * 3) >> 2;
            g_px = puck.x >> 4;
        }
        /* traves */
        if ((g_py < 34 || g_py > 173) && g_spd > 30 &&
            (iabs(g_px - 52) < 3 || iabs(g_px - 76) < 3)) {
            puck.vx = -puck.vx;
            puck.vy = -(puck.vy >> 1);
            sfx_start(4);
        }
        if (g_py <= GOAL_TY) {
            if (g_px >= GOAL_L && g_px <= GOAL_R) {
                goal_scored(1);
                return;
            }
            puck.y = (GOAL_TY + 1) << 4;
            puck.vy = iabs(puck.vy * 3) >> 2;
        } else if (g_py >= GOAL_BY) {
            if (g_px >= GOAL_L && g_px <= GOAL_R) {
                goal_scored(0);
                return;
            }
            puck.y = (GOAL_BY - 1) << 4;
            puck.vy = -(iabs(puck.vy * 3) >> 2);
        }
        /* bloqueio/defesa: disco rapido bate no corpo */
        if (g_spd > 62)
            for (g_i = 0; g_i < 4; g_i++) {
                g_ax = sk_px(g_i);
                g_ay = sk_py(g_i);
                if (sk[g_i].stumble || puck.pass_target == g_i ||
                    (g_i == puck.last_owner && puck.no_pickup > 0) ||
                    !near_px(g_px, g_py, g_ax, g_ay, g_i & 1 ? 8 : 7))
                    continue;
                if ((g_i & 1) && puck.shot_by >= 0 &&
                    (puck.shot_by < 2) != (g_i < 2)) {
                    if (g_i == 1) saves_p++; else saves_e++;
                    sfx_start(7);
                } else
                    sfx_start(1);
                puck.vy = (g_i == 1 ? -1 : g_i == 3 ? 1 :
                           g_py < CENTER_Y ? 1 : -1) *
                          ((iabs(puck.vy) >> 1) + 18);
                puck.vx = (g_px < g_ax ? -1 : 1) *
                          (20 + (int)(rnd() & 15));
                puck.shot_by = -1;
                puck.pass_target = -1;
                g_spd = puck_speed();
                break;
            }
    }
    /* pegar o disco */
    g_px = puck.x >> 4;
    g_py = puck.y >> 4;
    for (g_i = 0; g_i < 4; g_i++) {
        if (sk[g_i].stumble ||
            (g_i == puck.last_owner && puck.no_pickup > 0) ||
            (g_spd > 62 && puck.pass_target != g_i) ||
            !near_px(g_px, g_py, sk_px(g_i), sk_py(g_i),
                     puck.pass_target == g_i ? 10 : 8))
            continue;
        puck.owner = g_i;
        puck.pass_target = -1;
        puck.shot_by = -1;
        clear_t = 0;
        ai_hold_t = 0;
        if (g_i < 2 && ctrl_idx != g_i) {
            ctrl_idx = g_i;       /* controle alterna p/ quem pegou */
            charging = 0;
            sfx_start(11);
        }
        break;
    }
}

static void update_mirrors(void);

static void player_step(int input, int prev_input)
{
    int c = ctrl_idx;
    struct skater *me = &sk[c];
    int ax = 0, ay = 0;
    if (switch_cd > 0)
        switch_cd--;
    if (input & MOVE_LEFT)  ax = -3;
    if (input & MOVE_RIGHT) ax = 3;
    if (input & MOVE_UP)    ay = -3;
    if (input & MOVE_DOWN)  ay = 3;
    if (ax && ay) {                     /* diagonal sem ganhar velocidade */
        ax = ax > 0 ? 2 : -2;
        ay = ay > 0 ? 2 : -2;
    }
    if (charging) {                     /* plantado armando o chute */
        ax = 0;
        ay = 0;
        charge_t++;
    }
    if (!me->stumble) {
        me->vx += ax;
        me->vy += ay;
        if (ax || ay)
            me->face = dir_from_delta(ax, ay);
    }
    /* fogo: toque passa, segurar e soltar chuta; sem disco,
     * perto do portador e body-check, longe alterna o controle */
    if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE)) {
        if (puck.owner == c) {
            charging = 1;
            charge_t = 0;
        } else if (puck.owner >= 2 && !me->cool &&
                   near_px(player_x, player_y, pos_x[puck.owner],
                           pos_y[puck.owner], 30)) {
            me->lunge = 12;
            me->vx += clampi(sk[puck.owner].x - me->x, -30, 30);
            me->vy += clampi(sk[puck.owner].y - me->y, -30, 30);
        } else if (switch_cd == 0) {
            ctrl_idx = (puck.owner >= 0 && puck.owner < 2)
                       ? puck.owner : c ^ 1;
            charging = 0;
            switch_cd = 15;
            sfx_start(11);
        }
    }
    if (!(input & MOVE_FIRE) && (prev_input & MOVE_FIRE) && charging) {
        charging = 0;
        if (puck.owner == c) {
            if (charge_t < 8) {
                do_pass(c);
            } else {
                int power = 66 + charge_t * 2;
                int tx = GOAL_CX, ty = GOAL_TY;
                if (power > 118)
                    power = 118;
                if (input & MOVE_LEFT)
                    tx = GOAL_L + 3;
                else if (input & MOVE_RIGHT)
                    tx = GOAL_R - 3;
                if (input & MOVE_DOWN)
                    ty = player_y + 60;     /* chuta p/ tras/campo */
                do_shoot(c, tx, ty, power);
            }
        }
    }
    if (puck.owner != c)
        charging = 0;
}

/* um passo de ~1/30 s; retorna 0 quando o relogio acaba */
static int match_step(int input, int prev_input)
{
    if (phase == 0) {                   /* saida: relogio parado */
        if (--phase_t <= 0) {
            phase = 1;
            msg_kind = 0;
            need_rink = 1;
            sfx_start(6);
        }
        return 1;
    }
    if (phase == 2) {                   /* gol: deslizam e reposiciona */
        skater_physics();
        if (--phase_t <= 0) {
            faceoff();
            update_mirrors();
            draw_rink();
            draw_entities();
        }
        return 1;
    }
    if (--time_left_steps <= 0) {
        time_left_steps = 0;
        return 0;
    }
    update_mirrors();
    if (--hud_t <= 0) {
        hud_t = 30;
        hud_dirty = 1;
        if (--clock_sec < 0) {
            clock_sec = 59;
            clock_min--;
        }
    }
    player_step(input, prev_input);
    if (++ai_t & 1) {
        ai_step();
        if (ctrl_idx != 1)
            goalie_auto(1);
        else
            forward_auto();
        goalie_auto(3);
    }
    if (puck.owner == 1 && ctrl_idx != 1) {
        if (++clear_t > 40) {           /* goleiro seu repassa sozinho */
            clear_t = 0;
            do_pass(1);
        }
    }
    skater_physics();
    puck_physics();
    return 1;
}

static void update_mirrors(void)
{
    for (g_i = 0; g_i < 4; g_i++) {
        pos_x[g_i] = sk[g_i].x >> 4;
        pos_y[g_i] = sk[g_i].y >> 4;
    }
    puck_owner = puck.owner;
    puck_x = puck.x >> 4;
    puck_y = puck.y >> 4;
    player_x = pos_x[ctrl_idx];
    player_y = pos_y[ctrl_idx];
    ai_x = pos_x[2];
    ai_y = pos_y[2];
}

static void setup_match(void)
{
    z80_outp(0x80, 0x9A);               /* CG6 CSS=1 */
    score_p = 0;
    score_e = 0;
    memset(stats, 0, sizeof stats);
    time_left_steps = 180 * 30;     /* partida de 3 minutos */
    clock_min = 3;
    clock_sec = 0;
    hud_t = 30;
    switch_cd = 0;
    memset(under_sk, 0, sizeof under_sk);
    memset(&under_puck, 0, sizeof under_puck);
    mirror_score();
    faceoff();
    update_mirrors();
    draw_rink();
    draw_entities();
    draw_msg();
    msg_drawn = msg_kind;
    need_rink = 0;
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
        /* acumulador: taxa media exata de 30 passos/s mesmo
         * quando desenhar o quadro passa de 12 ticks */
        tick_acc += (int)(now - last_ticks);
        last_ticks = now;
        dt = tick_acc / 12;
        tick_acc -= dt * 12;
        if (dt < 1) dt = 1;
        if (dt > 3) {
            dt = 3;
            tick_acc = 0;
        }
        frame_no++;
        input = read_input();
        erase_entities();
        for (step = 0; step < dt; step++) {
            if (!match_step(input, prev_input)) {
                alive = 0;
                break;
            }
            prev_input = input;
        }
        prev_input = input;
        if (need_rink) {
            draw_rink();
            need_rink = 0;
            msg_drawn = 0;
        }
        draw_entities();
        if (msg_kind != msg_drawn) {
            if (msg_kind)
                draw_msg();
            msg_drawn = msg_kind;
        }
        if (hud_dirty)
            draw_hud();
        sfx_tick(dt);
        if (!alive)
            return;
        frame_wait();
    }
}

/* ---------------- titulo e fim de partida ---------------- */

static void draw_title(void)
{
    game_state = 0;
    z80_outp(0x80, 0x9A);               /* CG6 CSS=1 */
    clear_screen(C_ICE);
    rect_fast(0, 0, SCR_W, 3, C_ORG);
    rect_fast(0, 189, SCR_W, 3, C_ORG);
    draw_text_c(10, "ICE", C_AI, 3);
    draw_text_c(30, "HOCKEY", C_YOU, 3);
    draw_text_c(54, "HOQUEI 2 CONTRA 2", C_ORG, 1);
    draw_text_c(142, "O/P/Q/A OU JOYSTICK PATINAM", C_ORG, 1);
    draw_text_c(152, "FOGO PASSA/CHUTA/BATE/ALTERNA", C_ORG, 1);
    draw_text_c(176, "MARCELO COELHO SILVA", C_ORG, 1);
    /* cena: voce ciano com o disco, IA magenta vindo p/ a batida */
    draw_blks(circle12, GOAL_CX, 92, C_ORG, 0);
    rect_fast(14, 92, 100, 2, C_ORG);
    draw_skater_at(44, 92, C_YOU, 0, 0, 0, 1);
    draw_skater_at(86, 92, C_AI, 0, 4, 0, 0);
    rect_fast(61, 91, 3, 3, C_ORG);
    plot(62, 92, C_AI);
    panel(34, 118, 60, 18, C_ICE, C_ORG);
    draw_text_c(123, "3 MIN", C_ORG, 2);
}

static void wait_fire(int y, const char *msg)
{
    int input, prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            sound_off();
            return;
        }
        prev = input;
        sfx_tick(1);
        if (game_state == 2 && sfx_frames == 0 && sfx_kind == 6 &&
            score_p != score_e)
            sfx_start(score_p > score_e ? 9 : 10);
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(9, y, 110, 7, C_ICE);
            if ((frame_no >> 4) & 1)
                draw_text_c(y, msg, C_ORG, 1);
        }
    }
}

static void title_screen(void)
{
    draw_title();
    wait_fire(166, "M TECLADO - FOGO JOYSTICK");
    control_joystick_mode = input_fire_joy && !input_fire_key;
    rng_state ^= (unsigned int)ticks;
}

static void game_over_screen(void)
{
    game_state = 2;
    erase_entities();
    sfx_start(6);                       /* apito final */
    if (score_p > score_e) {
        wins++;
        difficulty = wins > 5 ? 5 : wins;
    }
    panel(14, 52, 100, 88, C_ICE, C_ORG);
    if (score_p > score_e)
        draw_text_c(56, "VOCE VENCEU!", C_YOU, 2);
    else if (score_e > score_p)
        draw_text_c(56, "IA VENCEU", C_AI, 2);
    else
        draw_text_c(56, "EMPATE", C_ORG, 2);
    draw_text(34, 78, "VOCE", C_YOU, 1);
    draw_num(52, 78, score_p, 2, C_YOU);
    draw_text(70, 78, "IA", C_AI, 1);
    draw_num(80, 78, score_e, 2, C_AI);
    if (score_p > score_e) {
        draw_text_c(126, "IA MAIS DIFICIL", C_AI, 1);
        draw_text(40, 134, "NIVEL", C_ORG, 1);
        draw_num(62, 134, difficulty + 1, 1, C_AI);
    }
    draw_hud();
    wait_fire(140, "FOGO VOLTA");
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

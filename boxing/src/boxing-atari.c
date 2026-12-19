/*
 * BOXING MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica do boxe visto de
 * cima (Boxing, Atari 2600/Activision, conjunto MC 1000
 * Software): round unico de 2 minutos, jab longo vale 1
 * ponto, soco de potencia de perto vale 2, 100 pontos e
 * nocaute, senao decide o placar ao fim do tempo. Cada soco
 * que acerta empurra o adversario; encurralado nas cordas,
 * ele nao recua e vira alvo de sequencia. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos
 * e sons sao originais. 1 jogador contra a IA (o original
 * tambem tinha modo de 2 jogadores; declarado no README).
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * (Freeway/Combat/Ice Hockey MC-1000): modo de jogo (gaming
 * mode, TLOAD, pagina 0x0100 reinicializada, placar
 * espelhado, IRQ da ROM nao encadeada, IRQ propria de
 * 368 Hz, dt compensado), desenho incremental com
 * save-under, matriz direta pelo AY-3-8910 (reg7 reescrito
 * a cada varredura) e modo de entrada por quem comeca
 * (fogo = joystick, M/espaco = teclado; Q e o "baixo" do
 * joystick 1).
 *
 * VIDEO: CG6 do MC6847, 128x192, 4 cores, VRAM em 0x8000,
 * porta 0x80 = 0x9A (CSS=1: buff/ciano/magenta/laranja).
 * Lona buff, voce ciano, IA magenta, cordas, luvas e
 * detalhes laranja. CG6 e nao RG6 porque a leitura do jogo
 * e distinguir os dois lutadores e as luvas sobre a lona;
 * em RG6 (2 cores) os dois seriam brancos e so a posicao
 * diria quem e quem. O ringue e mais alto que largo
 * (adaptacao declarada) para aproveitar os 192 px de
 * altura e dar espaco de recuo.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

/* cores CG6 CSS=1: 0 buff (lona) 1 ciano (voce)
 *                  2 magenta (IA) 3 laranja (cordas/luvas) */
#define C_CANVAS 0
#define C_YOU    1
#define C_AI     2
#define C_ORG    3

#define SCR_W 128
#define SCR_H 192

/* ringue: lona x 8..119, y 22..185; centros dos lutadores
 * presos em x 22..105, y 36..171 (as cordas seguram) */
#define RING_L 22
#define RING_R 105
#define RING_T 36
#define RING_B 171
#define CENTER_X 64
#define CENTER_Y 104

/* alcance do soco (distancia entre centros, em px) */
#define REACH_LONG  36      /* jab longo: 1 ponto */
#define REACH_CLOSE 25      /* potencia de perto: 2 pontos */
#define MIN_SEP     18      /* corpos nao se atravessam */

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

/* placar vai ate 100+: buffer folgado, digitos genericos */
static void draw_num(int x, int y, int value, int digits,
                     unsigned char c)
{
    char buf[8];
    int i;
    if (value < 0) value = 0;
    if (digits > 6) digits = 6;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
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
 * Canal A: efeitos. Ruido no canal C: impacto/vento do soco.
 * Mixer 0x5C: IOA saida, IOB entrada, tons A/B ligados, tom
 * C desligado, ruido so no C; a varredura da matriz
 * reescreve o mesmo valor, som e entrada nao brigam.
 * Sons originais. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 jab 2 potencia 3 vento 4 sino
                           5 vitoria 6 derrota 7 soco sofrido */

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
    static const unsigned char dur[8] = {
        0, 7, 11, 6, 36, 60, 45, 9
    };
    int k = kind;
    sfx_kind = k;
    sfx_frames = dur[k];
}

static void sfx_tick(int dt)
{
    static const int base[8] = {
        0, 190, 130, 0, 57, 0, 740, 240
    };
    static const signed char slope[8] = {
        0, 14, 18, 0, 0, 0, -12, 12
    };
    static const unsigned char noise_t[8] = {
        0, 9, 12, 5, 0, 0, 0, 10
    };
    int noise = 0;
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else {
            int period = base[sfx_kind] +
                         slope[sfx_kind] * sfx_frames;
            if (sfx_kind == 4)          /* sino: duas batidas */
                period = (sfx_frames % 18) < 9 ? 57 : 0;
            else if (sfx_kind == 5) {
                static const int notes[8] = {
                    255, 191, 152, 127, 95, 76, 64, 57
                };
                int ni = (60 - sfx_frames) >> 3;
                if (ni > 7) ni = 7;
                period = notes[ni];
            }
            ay_tone(0, period, period ? 11 : 0);
            noise = noise_t[sfx_kind];
        }
    }
    ay_noise(9, noise);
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
 * Posicoes/velocidades em ponto fixo de 4 bits (1/16 de
 * pixel por passo de ~1/30 s). Direcoes em 8 rumos
 * (0 = leste, cresce no sentido horario, y para baixo).
 * Lutadores: 0 voce (ciano, embaixo), 1 IA (magenta, em
 * cima). Os dois sempre encaram um ao outro. */

static const signed char dir8_x[8] = { 16, 11, 0, -11, -16, -11, 0, 11 };
static const signed char dir8_y[8] = { 0, 11, 16, 11, 0, -11, -16, -11 };

struct boxer {
    int x, y, vx, vy;       /* posicao e velocidade (1/16 px) */
    int kbx, kby;           /* empurrao do soco, decai sozinho */
    int face;               /* rumo encarado, 0..7 */
    int punch_t;            /* animacao do soco, 8..0 */
    int punch_arm;          /* braco do soco: 0 esq, 1 dir */
    int stun;               /* atordoado pelo soco recebido */
    int cool;               /* espera ate o proximo soco */
    int flash;              /* cabeca pisca ao apanhar */
};
struct boxer bx[2];

int game_state;         /* 0 titulo, 1 luta, 2 fim */
int phase;              /* 0 anuncio, 1 lutando, 2 nocaute */
int score_p, score_e;
int time_left_steps;
int player_x, player_y; /* espelhos em px, p/ decisoes/smoke */
int ai_x, ai_y;
int ai_mode;            /* 0 avanca 1 circula 2 recua
                           3 contra-ataca 4 escapa das cordas */
int ko_winner;          /* -1 ninguem, 0 voce, 1 IA */
int last_pts;           /* pontos do ultimo soco que acertou */
int stats[8];
#define punches_p stats[0]
#define hits_p    stats[1]
#define power_p   stats[2]
#define punches_e stats[3]
#define hits_e    stats[4]
#define power_e   stats[5]
#define rope_hits stats[6]  /* socos seus com a IA nas cordas */
#define counters_e stats[7] /* contra-ataques da IA */
int difficulty, wins;   /* sobe a cada luta vencida (revanche) */

static int phase_t;
static int hud_dirty, hud_t;
int frame_no;
static int msg_kind, msg_drawn, need_ring; /* 0 nada 1 round 2 KO seu 3 KO IA */
static int ai_strafe;       /* sentido de circulacao: -1/+1 */
static int ai_retreat_t, ai_counter_t, ai_escape_t, ai_decide_t;
static int trapped_e;       /* socos seguidos com a IA nas cordas */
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

#define bx_px(i) (bx[i].x >> 4)
#define bx_py(i) (bx[i].y >> 4)

/* distancia aproximada em px (sem raiz, sem overflow) */
static int dist_px(int ax, int ay, int bx2, int by2)
{
    int dx = iabs(ax - bx2), dy = iabs(ay - by2);
    if (dx > dy)
        return dx + (dy >> 1);
    return dy + (dx >> 1);
}

static int dir_from_delta(int dx, int dy)
{
    static const signed char oct[9] = { 5, 6, 7, 4, 0, 0, 3, 2, 1 };
    int ax = iabs(dx), ay = iabs(dy);
    int sx = dx > 0 ? 1 : dx < 0 ? -1 : 0;
    int sy = dy > 0 ? 1 : dy < 0 ? -1 : 0;
    int oi;
    if (ax > ay * 2)
        sy = 0;
    else if (ay > ax * 2)
        sx = 0;
    oi = (sy + 1) * 3 + sx + 1;
    return oct[oi];
}

/* encostado nas cordas? (centro a 4 px do limite) */
static int at_ropes(int i)
{
    int px = bx_px(i), py = bx_py(i);
    if (px <= RING_L + 4) return 1;
    if (px >= RING_R - 4) return 1;
    if (py <= RING_T + 4) return 1;
    if (py >= RING_B - 4) return 1;
    return 0;
}

/* ---------------- desenho: HUD, ringue, lutadores ---------------- */

static void draw_hud(void)
{
    int total = (time_left_steps + 29) / 30;
    rect_fast(0, 0, SCR_W, 16, C_CANVAS);
    draw_text(2, 5, "VOCE", C_YOU, 1);
    draw_num(20, 5, score_p, 3, C_YOU);
    draw_num(54, 5, total / 60, 1, C_ORG);
    draw_text(58, 5, ":", C_ORG, 1);
    draw_num(62, 5, total % 60, 2, C_ORG);
    draw_text(96, 5, "IA", C_AI, 1);
    draw_num(106, 5, score_e, 3, C_AI);
    hud_dirty = 0;
}

static void rope_outline(int x, int y, int w, int h)
{
    rect_fast(x, y, w, 1, C_ORG);
    rect_fast(x, y + h - 1, w, 1, C_ORG);
    rect_fast(x, y, 1, h, C_ORG);
    rect_fast(x + w - 1, y, 1, h, C_ORG);
}

static void draw_ring(void)
{
    clear_screen(C_ORG);                    /* avental laranja */
    rect_fast(8, 22, 112, 164, C_CANVAS);   /* lona */
    draw_hud();
    rope_outline(8, 22, 112, 164);          /* cordas */
    rope_outline(11, 25, 106, 158);
    rope_outline(14, 28, 100, 152);
    /* postes dos cantos */
    rect_fast(5, 19, 7, 7, C_AI);
    rect_fast(116, 19, 7, 7, C_ORG);
    rect_fast(5, 182, 7, 7, C_ORG);
    rect_fast(116, 182, 7, 7, C_YOU);
    /* nome na lona */
    draw_text_c(CENTER_Y - 2, "BOXE", C_ORG, 1);
}

/* ponto deslocado: a p/ a frente, b p/ o lado (perp).
 * Centro e rumo ficam em globais e a conta e por shifts
 * (11/16 = 1/2+1/8+1/16), sem multiplicacao de biblioteca:
 * o quadro precisa caber nos 12 ticks. */
static int d_cx, d_cy, d_fx, d_fy;
static int comp(int dir, int v)
{
    if (dir == 16) return v;
    if (dir == 11) return (v >> 1) + (v >> 3) + (v >> 4);
    if (dir == -11) return -((v >> 1) + (v >> 3) + (v >> 4));
    if (dir == -16) return -v;
    return 0;
}
static int p_x, p_y;
static void pt(int a, int b)
{
    p_x = d_cx + comp(d_fx, a) - comp(d_fy, b);
    p_y = d_cy + comp(d_fy, a) + comp(d_fx, b);
}

/* lutador visto de cima, desenho original por blocos.
 * Parametros em globais (codigo menor e quadro mais leve):
 * d_team, d_face, d_ext (9 = guarda), d_arm, d_stun,
 * d_flash, d_fallen. Cabeca e bracos laranja, tronco e
 * luvas da cor do time, calcao buff: le-se sobre a lona. */
static unsigned char d_team;
static int d_face, d_ext, d_arm, d_stun, d_flash, d_fallen;
static void draw_boxer(int cx, int cy)
{
    int tw, th, a, side, gx, gy, sx, sy;
    d_cx = cx;
    d_cy = cy;
    d_fx = dir8_x[d_face];
    d_fy = dir8_y[d_face];
    /* pes atras do corpo (dentro da caixa de save-under) */
    pt(-8, -5);
    rect_fast(p_x - 2, p_y - 2, 4, 4, d_team);
    pt(-8, 5);
    rect_fast(p_x - 2, p_y - 2, 4, 4, d_team);
    /* tronco: largo de ombro a ombro, perpendicular ao rumo */
    if (d_face == 2 || d_face == 6) { tw = 16; th = 12; }
    else if (d_face == 0 || d_face == 4) { tw = 12; th = 16; }
    else { tw = 14; th = 14; }
    if (d_fallen) { tw += 4; th += 2; }
    rect_fast(cx - tw / 2, cy - th / 2, tw, th, d_team);
    /* faixa do calcao atras */
    pt(-5, 0);
    rect_fast(p_x - 4, p_y - 2, 9, 5, C_CANVAS);
    /* bracos e luvas: primeiro o da guarda, depois o do soco */
    for (a = 0; a < 2; a++) {
        int which = (a == 0) ? (d_arm ^ 1) : d_arm;
        int fwd, lat;
        side = which ? 7 : -7;
        if (d_fallen) {
            fwd = 2;
            lat = which ? 13 : -13;
        } else if (which == d_arm && d_ext > 9) {
            fwd = d_ext;
            lat = which ? 2 : -2;
        } else {
            fwd = 10;
            lat = side;
        }
        pt(4, side);
        sx = p_x;
        sy = p_y;
        pt(fwd, lat);
        gx = p_x;
        gy = p_y;
        /* braco: dois quadrados do ombro a luva */
        rect_fast(((sx + gx) >> 1) - 2, ((sy + gy) >> 1) - 2,
                  4, 4, C_ORG);
        rect_fast(gx - 1, gy - 1, 3, 3, C_ORG);
        /* luva do time, punho laranja */
        rect_fast(gx - 3, gy - 3, 7, 7, d_team);
        rect_fast(gx - 3, gy - 3, 7, 2, C_ORG);
    }
    /* cabeca a frente do tronco, faixa do time */
    pt(3, 0);
    sx = p_x;
    sy = p_y;
    rect_fast(sx - 4, sy - 4, 9, 9, d_flash ? C_CANVAS : C_ORG);
    rect_fast(sx - 4, sy - 4, 9, 2, d_team);
    pt(6, -2);
    plot(p_x, p_y, C_CANVAS);
    pt(6, 2);
    plot(p_x, p_y, C_CANVAS);
    if (d_stun || d_fallen) {           /* estrelas do impacto */
        plot(sx - 6, sy - 6, C_ORG);
        plot(sx + 6, sy - 5, C_ORG);
        plot(sx, sy - 8, C_ORG);
        plot(sx - 7, sy + 2, C_ORG);
        plot(sx + 7, sy + 3, C_ORG);
    }
}

/* save-under: captura o fundo dos dois antes de desenhar
 * qualquer um, restaura ao apagar (sem piscada). Caixa de
 * 10 bytes de largura (40 px, caixa deslocada p/ o rumo
 * do soco) por 37 linhas; captura/restaura em assembly. */
struct under {
    int bx, y, h, drawn;
    unsigned char data[10 * 37];
};
static struct under under_bx[2];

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
    cp 23
    jr c,uc_bx2
    ld a,22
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
    ld bc,10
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
    ld bc,10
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
    under_restore(&under_bx[1]);
    under_restore(&under_bx[0]);
}

/* extensao visual da luva conforme a animacao e a distancia */
static int punch_ext(int i)
{
    int t = bx[i].punch_t;
    int d, target, curve;
    if (t <= 0)
        return 9;
    d = dist_px(player_x, player_y, ai_x, ai_y);
    target = clampi(d - 7, 14, 19);
    /* sobe em 3 passos, segura, volta em 3 */
    {
        static const unsigned char curve_t[9] = {
            0, 1, 2, 3, 3, 3, 2, 1, 0
        };
        curve = curve_t[t];
    }
    return 9 + (target - 9) * curve / 3;
}

static unsigned char last_px[2], last_py[2], last_face[2];
static unsigned char last_ext[2], last_flags[2];
static int entity_flags(int i)
{
    int f = bx[i].punch_arm;
    if (bx[i].stun > 0) f |= 2;
    if (bx[i].flash > 0) f |= 4;
    if (phase == 2 && ko_winner == (i ^ 1)) f |= 8;
    return f;
}
static int entities_changed(void)
{
    int i;
    for (i = 0; i < 2; i++) {
        if (last_px[i] != bx_px(i)) return 1;
        if (last_py[i] != bx_py(i)) return 1;
        if (last_face[i] != bx[i].face) return 1;
        if (last_ext[i] != punch_ext(i)) return 1;
        if (last_flags[i] != entity_flags(i)) return 1;
    }
    return 0;
}

static void draw_entities(void)
{
    int i;
    for (i = 0; i < 2; i++) {
        int f = bx[i].face;
        under_capture(&under_bx[i],
                      bx_px(i) + (dir8_x[f] * 5 >> 4),
                      bx_py(i) + (dir8_y[f] * 5 >> 4), 18, 18, 18);
    }
    for (i = 0; i < 2; i++) {
        d_team = i ? C_AI : C_YOU;
        d_face = bx[i].face;
        d_ext = punch_ext(i);
        d_arm = bx[i].punch_arm;
        d_stun = bx[i].stun > 0;
        d_flash = bx[i].flash > 0;
        d_fallen = phase == 2 && ko_winner == (i ^ 1);
        draw_boxer(bx_px(i), bx_py(i));
        last_px[i] = bx_px(i);
        last_py[i] = bx_py(i);
        last_face[i] = bx[i].face;
        last_ext[i] = d_ext;
        last_flags[i] = entity_flags(i);
    }
}

static void draw_msg(void)
{
    static const char *msgs[4] = {
        "", "ROUND 1", "NOCAUTE!", "NOCAUTE DA IA"
    };
    static const unsigned char cols[4] = { 0, C_ORG, C_YOU, C_AI };
    int k = msg_kind;
    panel(29, 17, 70, 13, C_CANVAS, cols[k]);
    draw_text_c(21, msgs[k], cols[k], 1);
}

/* ---------------- mecanica ---------------- */

static void update_mirrors(void)
{
    player_x = bx_px(0);
    player_y = bx_py(0);
    ai_x = bx_px(1);
    ai_y = bx_py(1);
}

static void start_punch(int i)
{
    struct boxer *b = &bx[i];
    if (b->cool > 0 || b->stun > 0 || phase != 1)
        return;
    b->punch_t = 8;
    b->punch_arm ^= 1;                  /* alterna os bracos */
    if (i == 0) {
        b->cool = 14;                   /* segurar = sequencia */
        punches_p++;
    } else {
        int c = 26 - difficulty * 2 - (int)(rnd() & 7);
        if (score_e < score_p - 9)
            c -= 6;                     /* atras no placar: aperta */
        if (ai_counter_t > 0)
            c = 16;
        if (c < 14) c = 14;
        b->cool = c;
        punches_e++;
    }
}

/* resolve o soco no auge da extensao (punch_t == 5) */
static void resolve_punch(int i)
{
    int j = i ^ 1;
    struct boxer *a = &bx[i];
    struct boxer *v = &bx[j];
    int dx = bx_px(j) - bx_px(i);
    int dy = bx_py(j) - bx_py(i);
    int d = dist_px(bx_px(i), bx_py(i), bx_px(j), bx_py(j));
    int eff = d;
    int closing, pts, imp;
    if (phase != 1)
        return;
    if (d < 1) d = 1;
    /* movimento conta: avancar encurta, recuar alonga */
    closing = a->vx * dx + a->vy * dy;
    if (closing > 300)
        eff -= 5;
    else if (closing < -300)
        eff += 3;
    if (eff > REACH_LONG) {
        /* soco no vento */
        if (i == 0) {
            sfx_start(3);
            if (d < 56) {               /* IA fareja o contra-ataque */
                ai_counter_t = 22;
                counters_e++;
            }
        }
        return;
    }
    pts = eff <= REACH_CLOSE ? 2 : 1;
    last_pts = pts;
    if (i == 0) {
        score_p += pts;
        hits_p++;
        if (pts == 2) power_p++;
        sfx_start(pts == 2 ? 2 : 1);
    } else {
        score_e += pts;
        hits_e++;
        if (pts == 2) power_e++;
        sfx_start(7);
    }
    hud_dirty = 1;
    mirror_score();
    /* empurrao p/ longe do soco; nas cordas nao tem p/ onde ir */
    imp = pts == 2 ? 44 : 32;
    v->kbx += dx * imp / d;
    v->kby += dy * imp / d;
    v->stun = pts == 2 ? 9 : 6;
    v->flash = 6;
    v->punch_t = 0;
    if (at_ropes(j)) {
        v->stun += 4;                   /* preso nas cordas */
        if (i == 0) {
            rope_hits++;
            if (++trapped_e >= 2) {
                trapped_e = 0;
                ai_escape_t = 20;       /* IA escapa de lado */
                ai_mode = 4;
            }
        }
    } else if (j == 1) {
        trapped_e = 0;
        if ((rnd() & 1) == 0)
            ai_retreat_t = 14 + (int)(rnd() & 15);
    }
    if (i == 1 && (rnd() & 3) == 0 && !at_ropes(0))
        ai_retreat_t = 12;              /* bate e sai */
    if (score_p >= 100 || score_e >= 100) {
        ko_winner = score_p >= 100 ? 0 : 1;
        phase = 2;
        phase_t = 110;
        msg_kind = ko_winner == 0 ? 2 : 3;
        sfx_start(4);                   /* sino do nocaute */
    }
}

/* velocidade rumo a um alvo, proporcional a distancia e com
 * aceleracao limitada (sem divisao) */
static void move_toward(int i, int tx, int ty, int speed, int accel)
{
    struct boxer *b = &bx[i];
    int tvx = clampi((tx - bx_px(i)) * 2, -speed, speed);
    int tvy = clampi((ty - bx_py(i)) * 2, -speed, speed);
    b->vx += clampi(tvx - b->vx, -accel, accel);
    b->vy += clampi(tvy - b->vy, -accel, accel);
}

static void player_step(int input)
{
    struct boxer *me = &bx[0];
    int tvx = 0, tvy = 0;
    int speed = me->punch_t > 0 ? 22 : 37;
    if (me->stun == 0) {
        if (input & MOVE_LEFT)  tvx = -speed;
        if (input & MOVE_RIGHT) tvx = speed;
        if (input & MOVE_UP)    tvy = -speed;
        if (input & MOVE_DOWN)  tvy = speed;
        if (tvx && tvy) {               /* diagonal sem ganhar */
            tvx = tvx > 0 ? 26 : -26;
            tvy = tvy > 0 ? 26 : -26;
        }
    }
    me->vx += clampi(tvx - me->vx, -7, 7);
    me->vy += clampi(tvy - me->vy, -7, 7);
    if (input & MOVE_FIRE)
        start_punch(0);                 /* segurar = combinacao */
}

static void ai_step(void)
{
    struct boxer *me = &bx[1];
    int d = dist_px(ai_x, ai_y, player_x, player_y);
    int dx = player_x - ai_x, dy = player_y - ai_y;
    int speed = 30 + difficulty * 2;
    int desired = 30;
    int tx, ty;
    if (speed > 40) speed = 40;
    if (time_left_steps < 1800 && difficulty < 3)
        speed -= 4;                     /* cansa no 2o minuto */
    if (score_e < score_p - 9)
        speed += 4;                     /* atras: vem p/ cima */
    if (difficulty >= 2 || score_e < score_p - 9)
        desired = 25;                   /* cola p/ soco de potencia */
    if (me->stun > 0) {
        move_toward(1, ai_x, ai_y, 0, 5);
        return;
    }
    if (--ai_decide_t <= 0) {
        ai_decide_t = 20 + (int)(rnd() & 31);
        if ((rnd() & 1) == 0)
            ai_strafe = -ai_strafe;
    }
    if (ai_escape_t > 0) {
        ai_escape_t--;
        ai_mode = 4;
        /* escapa de lado das cordas, p/ o centro */
        tx = ai_x + (ai_x < CENTER_X ? 40 : -40);
        ty = ai_y + (ai_y < CENTER_Y ? 26 : -26);
        move_toward(1, tx, ty, speed + 8, 8);
        return;
    }
    if (ai_counter_t > 0) {
        ai_counter_t--;
        ai_mode = 3;
        move_toward(1, player_x, player_y, speed + 6, 8);
        if (d <= REACH_LONG)
            start_punch(1);
        return;
    }
    if (ai_retreat_t > 0) {
        ai_retreat_t--;
        ai_mode = 2;
        tx = ai_x - dx - dy * ai_strafe / 2;
        ty = ai_y - dy + dx * ai_strafe / 2;
        move_toward(1, clampi(tx, RING_L, RING_R),
                    clampi(ty, RING_T, RING_B), speed, 6);
        return;
    }
    if (d > desired + 7) {
        ai_mode = 0;                    /* avanca, fechando o angulo */
        tx = player_x - dy * ai_strafe / 3;
        ty = player_y + dx * ai_strafe / 3;
        move_toward(1, tx, ty, speed, 5);
    } else if (d < 20 && (rnd() & 7) == 0 && me->cool > 8) {
        ai_retreat_t = 12;              /* colado demais: sai */
        ai_mode = 2;
    } else {
        ai_mode = 1;                    /* circula na distancia */
        tx = ai_x - dy * ai_strafe;
        ty = ai_y + dx * ai_strafe;
        if (d > desired)
            move_toward(1, tx + dx / 2, ty + dy / 2, speed - 4, 5);
        else
            move_toward(1, tx - dx / 3, ty - dy / 3, speed - 4, 5);
    }
    /* soca quando alcanca: de perto quase sempre, de longe
     * as vezes (jab); na frente no placar, mais cautelosa */
    if (d <= REACH_LONG && me->cool == 0) {
        int chance = d <= REACH_CLOSE ? 3 : 1;
        if (score_e > score_p + 14)
            chance = 1;
        if ((int)(rnd() & 3) < chance + difficulty / 2)
            start_punch(1);
    }
}

static void boxer_physics(void)
{
    int i, dx, dy, d;
    for (i = 0; i < 2; i++) {
        struct boxer *b = &bx[i];
        if (b->stun > 0) b->stun--;
        if (b->cool > 0) b->cool--;
        if (b->flash > 0) b->flash--;
        if (b->punch_t > 0) {
            b->punch_t--;
            if (b->punch_t == 5)
                resolve_punch(i);
        }
        b->x += b->vx + b->kbx;
        b->y += b->vy + b->kby;
        b->kbx = b->kbx * 3 / 4;
        b->kby = b->kby * 3 / 4;
        if (b->x < RING_L * 16 || b->x > RING_R * 16) {
            b->x = clampi(b->x, RING_L * 16, RING_R * 16);
            b->kbx = -(b->kbx >> 2);    /* cordas seguram */
        }
        if (b->y < RING_T * 16 || b->y > RING_B * 16) {
            b->y = clampi(b->y, RING_T * 16, RING_B * 16);
            b->kby = -(b->kby >> 2);
        }
    }
    /* separacao dos corpos */
    dx = bx_px(1) - bx_px(0);
    dy = bx_py(1) - bx_py(0);
    d = dist_px(bx_px(0), bx_py(0), bx_px(1), bx_py(1));
    if (d < MIN_SEP && d > 0) {
        int push = (MIN_SEP - d) * 8;
        bx[0].x -= dx * push / d;
        bx[0].y -= dy * push / d;
        bx[1].x += dx * push / d;
        bx[1].y += dy * push / d;
        for (i = 0; i < 2; i++) {
            bx[i].x = clampi(bx[i].x, RING_L * 16, RING_R * 16);
            bx[i].y = clampi(bx[i].y, RING_T * 16, RING_B * 16);
        }
    }
    /* encaram um ao outro (menos no meio do soco) */
    update_mirrors();
    if (time_left_steps & 1)
        return;
    dx = ai_x - player_x;
    dy = ai_y - player_y;
    if (bx[0].punch_t == 0)
        bx[0].face = dir_from_delta(dx, dy);
    if (bx[1].punch_t == 0)
        bx[1].face = dir_from_delta(-dx, -dy);
}

/* um passo de ~1/30 s; retorna 0 quando a luta acaba */
static int match_step(int input)
{
    if (phase == 0) {                   /* anuncio: relogio parado */
        if (--phase_t <= 0) {
            phase = 1;
            msg_kind = 0;
            need_ring = 1;
            sfx_start(4);               /* sino: lutem! */
        }
        return 1;
    }
    if (phase == 2) {                   /* nocaute: caido no ringue */
        boxer_physics();
        if (--phase_t <= 0)
            return 0;
        return 1;
    }
    if (--time_left_steps <= 0) {
        time_left_steps = 0;
        return 0;                       /* decisao pelo placar */
    }
    if (--hud_t <= 0) {
        hud_t = 30;
        hud_dirty = 1;
    }
    update_mirrors();
    player_step(input);
    if (time_left_steps & 1)
        ai_step();
    boxer_physics();
    return 1;
}

static void setup_match(void)
{
    static const struct boxer start[2] = {
        {CENTER_X << 4, 140 << 4, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0},
        {CENTER_X << 4, 68 << 4, 0, 0, 0, 0, 2, 0, 0, 0, 20, 0}
    };
    z80_outp(0x80, 0x9A);               /* CG6 CSS=1 */
    memcpy(bx, start, sizeof bx);
    score_p = 0;
    score_e = 0;
    memset(stats, 0, sizeof stats);
    time_left_steps = 120 * 30;         /* round de 2 minutos */
    hud_t = 30;
    ko_winner = -1;
    last_pts = 0;
    ai_mode = 0;
    ai_strafe = 1;
    ai_retreat_t = 0;
    ai_counter_t = 0;
    ai_escape_t = 0;
    ai_decide_t = 30;
    trapped_e = 0;
    memset(under_bx, 0, sizeof under_bx);
    last_px[0] = 255;
    last_px[1] = 255;
    mirror_score();
    update_mirrors();
    draw_ring();
    draw_entities();
    phase = 0;
    phase_t = 50;
    msg_kind = 1;
    draw_msg();
    msg_drawn = msg_kind;
    need_ring = 0;
    game_state = 1;
}

static void play_match(void)
{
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
        for (step = 0; step < dt; step++) {
            if (!match_step(input)) {
                alive = 0;
                break;
            }
        }
        if (need_ring) {
            draw_ring();
            need_ring = 0;
            msg_drawn = 0;
            last_px[0] = 255;
            last_px[1] = 255;
        }
        if (last_px[0] == 255 || entities_changed()) {
            erase_entities();
            draw_entities();
        }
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

/* ---------------- titulo e fim de luta ---------------- */

static void draw_title(void)
{
    game_state = 0;
    z80_outp(0x80, 0x9A);               /* CG6 CSS=1 */
    clear_screen(C_CANVAS);
    rect_fast(0, 0, SCR_W, 3, C_ORG);
    rect_fast(0, 189, SCR_W, 3, C_ORG);
    draw_text_c(10, "BOXING", C_AI, 3);
    draw_text_c(32, "BOXE VISTO DE CIMA", C_ORG, 1);
    /* cena: voce ciano socando, IA magenta recuando p/ as cordas */
    rope_outline(14, 46, 100, 62);
    rope_outline(17, 49, 94, 56);
    d_team = C_YOU; d_face = 0; d_ext = 19; d_arm = 1;
    d_stun = 0; d_flash = 0; d_fallen = 0;
    draw_boxer(46, 78);
    d_team = C_AI; d_face = 4; d_ext = 9; d_arm = 0;
    d_stun = 1; d_flash = 1;
    draw_boxer(84, 76);
    draw_text_c(116, "JAB 1 PONTO - PERTO 2", C_ORG, 1);
    draw_text_c(128, "100 PONTOS = NOCAUTE", C_AI, 1);
    panel(34, 147, 60, 16, C_CANVAS, C_ORG);
    draw_text_c(150, "2 MIN", C_ORG, 2);
    draw_text_c(178, "MARCELO COELHO SILVA", C_ORG, 1);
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
        if (game_state == 2 && sfx_frames == 0 && sfx_kind == 4 &&
            score_p != score_e)
            sfx_start(score_p > score_e ? 5 : 6);
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(9, y, 110, 7, C_CANVAS);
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
    sfx_start(4);                       /* sino final */
    if (score_p > score_e) {
        wins++;
        difficulty = wins > 5 ? 5 : wins;
    }
    panel(14, 46, 100, 100, C_CANVAS, C_ORG);
    {
        const char *head;
        unsigned char hc;
        if (ko_winner >= 0) {
            head = "NOCAUTE!";
            hc = ko_winner == 0 ? C_YOU : C_AI;
        } else if (score_p > score_e) {
            head = "DECISAO SUA";
            hc = C_YOU;
        } else if (score_e > score_p) {
            head = "DECISAO DA IA";
            hc = C_AI;
        } else {
            head = "EMPATE";
            hc = C_ORG;
        }
        draw_text_c(52, head, hc, 2);
    }
    if (score_p != score_e)
        draw_text_c(68, score_p > score_e ? "VOCE VENCEU"
                                          : "IA VENCEU",
                    score_p > score_e ? C_YOU : C_AI, 1);
    draw_text(30, 82, "VOCE", C_YOU, 1);
    draw_num(48, 82, score_p, 3, C_YOU);
    draw_text(68, 82, "IA", C_AI, 1);
    draw_num(78, 82, score_e, 3, C_AI);
    draw_text(24, 94, "POTENCIA", C_ORG, 1);
    draw_num(58, 94, power_p, 2, C_YOU);
    draw_text(70, 94, "X", C_ORG, 1);
    draw_num(78, 94, power_e, 2, C_AI);
    if (score_p > score_e) {
        draw_text_c(108, "REVANCHE DIFICIL", C_AI, 1);
        draw_text(40, 118, "NIVEL", C_ORG, 1);
        draw_num(62, 118, difficulty + 1, 1, C_AI);
    }
    draw_hud();
    wait_fire(130, "FOGO VOLTA");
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

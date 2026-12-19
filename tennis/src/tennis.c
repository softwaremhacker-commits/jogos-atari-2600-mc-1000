/*
 * TENNIS MC-1000 - conversao homebrew para o CCE MC-1000
 * -----------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica do tenis em
 * perspectiva contra a IA (Tennis, Atari 2600, conjunto
 * MC 1000 Software): quadra em perspectiva com rede, saque
 * alternado a cada game, rebatida automatica ao encostar na
 * bola com direcao conforme o movimento, bola fora/rede e
 * contagem oficial (15/30/40, vantagem, set de 6 games com
 * diferenca de 2). Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos e sons sao
 * originais. Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/Ice
 * Hockey MC-1000): modo de jogo (gaming mode, TLOAD, pagina
 * 0x0100 reinicializada, placar espelhado, IRQ da ROM nao
 * encadeada, IRQ propria de 368 Hz, dt compensado), desenho
 * incremental com save-under, matriz direta pelo AY-3-8910
 * (reg7 reescrito a cada varredura) e modo de entrada por
 * quem comeca (fogo = joystick, M/espaco = teclado; Q e o
 * "baixo" do joystick 1).
 *
 * VIDEO: CG6 do MC6847, 128x192, 4 cores, VRAM em 0x8000,
 * porta 0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho).
 * Entorno verde, quadra azul em perspectiva, linhas e IA
 * amarelas, voce e a bola vermelhos (bola com miolo
 * amarelo). CG6 e nao RG6 porque neste jogo a leitura e por
 * cor: voce, a IA e a bola precisam se distinguir num
 * relance sobre a quadra; em RG6 (256x192, 2 cores) os dois
 * jogadores, a rede e a bola seriam todos brancos e a
 * perspectiva ganharia linhas mais finas ao custo de perder
 * quem e quem. Custo declarado: metade da resolucao
 * horizontal e linhas da quadra mais grossas.
 *
 * Coordenadas logicas da quadra: x -60..60 (simples +-40,
 * duplas +-50), y -115..115 (linhas de fundo +-100, rede
 * y=0, linhas de saque +-55); voce defende y>0 (embaixo),
 * a IA y<0 (em cima). A projecao estreita a quadra para o
 * fundo e encolhe jogador/bola com a distancia. A bola tem
 * altura z (rede z=20) e sombra no chao: e pela sombra que
 * se le onde ela vai cair.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

/* cores CG6 CSS=0: 0 verde 1 amarelo 2 azul 3 vermelho */
#define C_GRN 0
#define C_YEL 1
#define C_BLU 2
#define C_RED 3

#define SCR_W 128
#define SCR_H 192

#define NET_Y   108     /* linha da rede na tela */
#define NET_Z   20      /* altura logica da rede */
#define GRAV    4       /* gravidade (1/16 de unid./passo^2) */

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

/* ---------------- fonte 3x5 original ---------------- */
static const unsigned int font_bits[44] = {
    0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396B, 0x5BED,
    0x7497, 0x126A, 0x5BAD, 0x4927, 0x5F6D, 0x5DDD, 0x2B6A, 0x6BA4,
    0x2B73, 0x6BAD, 0x388E, 0x7492, 0x5B6F, 0x5B6A, 0x5BFD, 0x5AAD,
    0x5A92, 0x72A7, 0x7B6F, 0x2C97, 0x73E7, 0x72CF, 0x5BC9, 0x79C9,
    0x79EF, 0x7292, 0x7BEF, 0x7BCF, 0x01C0, 0x0410, 0x12A4, 0x2482,
    0x1511, 0x4454, 0x0002, 0x05D0
};
static const char font_punct[] = "-:/!<>.+";

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    int r, col, idx;
    unsigned int bits;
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
            bits = font_bits[idx];
            for (r = 0; r < 5; r++, bits <<= 3)
                for (col = 0; col < 3; col++)
                    if ((bits >> 12) & (4 >> col)) {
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
    int n = 0;
    while (s[n])
        n++;
    return n * 4 * scale - scale;
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((SCR_W - text_w(s, scale)) >> 1, y, s, c, scale);
}

/* buffer folgado: placar nunca escreve fora dele */
static void draw_num(int x, int y, int value, int digits,
                     unsigned char c)
{
    char buf[8];
    int tens = 0;
    if (value < 0) value = 0;
    while (value >= 10) {
        value -= 10;
        tens++;
    }
    if (digits == 2) {
        buf[0] = (char)('0' + tens);
        buf[1] = (char)('0' + value);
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
 * Canal A: efeitos. Ruido no canal C: rede/apito.
 * Mixer 0x5C: IOA saida, IOB entrada, tons A/B ligados,
 * tom C desligado, ruido so no C; a varredura da matriz
 * reescreve o mesmo valor. Sons originais. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 rebatida 2 quique 3 rede 4 falta
                           5 ponto 6 game/set 7 ace 8 selecao
                           9 vitoria 10 derrota 11 saque */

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
        0, 5, 4, 16, 20, 30, 70, 40, 6, 60, 45, 7
    };
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static void sfx_tick(int dt)
{
    static const int base[12] = {
        0, 190, 420, 90, 72, 160, 0, 128, 160, 0, 740, 140
    };
    int noise = 0;
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else {
            int period = base[sfx_kind];
            if (sfx_kind == 5)
                period -= 3 * sfx_frames;
            else if (sfx_kind == 7)
                period -= 2 * sfx_frames;
            else if (sfx_kind == 10)
                period -= 12 * sfx_frames;
            if (sfx_kind == 6) {
                static const int notes6[9] = {
                    191, 152, 127, 95, 127, 95, 76, 64, 64
                };
                period = notes6[(70 - sfx_frames) >> 3];
            } else if (sfx_kind == 9) {
                static const int notes9[8] = {
                    255, 191, 152, 127, 95, 76, 64, 57
                };
                period = notes9[(60 - sfx_frames) >> 3];
            }
            if (period < 20) period = 20;
            ay_tone(0, period, 11);
            if (sfx_kind == 3)
                noise = 9;
            else if (sfx_kind == 4)
                noise = 7;
        }
    }
    ay_noise(7, noise);
}

/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08
 * No modo teclado Q sobe e A desce; no modo joystick o
 * mesmo ponto eletrico do Q e o "baixo" do joystick 1. */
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
    if (y1 & 0x02) input |= MOVE_UP;
    if (y1 & 0x04)
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;
    if (y1 & 0x08) input |= MOVE_LEFT;
    if (y1 & 0x10) input |= MOVE_RIGHT;
    input_fire_joy = (y1 & 0x20) != 0;
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;
    input_fire_key = (scan_line(0xDF) & 0x02) ||
                     (scan_line(0xEF) & 0x08);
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
 * Posicoes em ponto fixo de 4 bits (1/16 de unidade logica).
 * Jogadores: 0 voce (embaixo), 1 IA (em cima). */

struct actor {
    int x, y, vx, vy;
    signed char swing, racket;
};
struct actor pl[2];

struct ballst {
    int x, y, z, vx, vy, vz;
    int last_hitter, bounces, is_serve, touched;
};
struct ballst ball;

signed char game_state; /* 0 titulo, 1 partida, 2 fim */
signed char phase;      /* 0 saque, 1 rally, 2 fim do ponto */
int points_p, points_e; /* pontos crus do game */
int games_p, games_e;   /* games do set */
int sets_p, sets_e;     /* sets da partida (melhor de 3) */
signed char server;     /* 0 voce saca, 1 IA saca */
signed char serve_no;   /* 1 primeiro saque, 2 segundo */
signed char difficulty; /* nivel da IA: base + sets jogados */
signed char base_difficulty; /* sobe vencendo partidas */
signed char msg_kind;   /* ver draw_msg */
int stats[8];
#define hits_p   stats[0]
#define hits_e   stats[1]
#define aces_p   stats[2]
#define aces_e   stats[3]
#define faults   stats[4]
#define outs     stats[5]
#define nets     stats[6]
#define points_won_p stats[7]

/* espelhos em unidades logicas, p/ decisoes e p/ o smoke */
int player_x, player_y, ai_x, ai_y;
int ball_x, ball_y, ball_z;

static unsigned char phase_t;
static signed char serve_t;             /* espera do saque da IA */
static signed char hit_cool;    /* sem rebatida dupla */
static signed char ai_react;            /* atraso de reacao da IA */
static int ai_err_x, ai_err_y;  /* erro de leitura da IA */
static int land_x, land_y;      /* onde a bola vai cair */
static int cur_input;
static signed char hud_dirty, need_court, match_over;
static unsigned char frame_no;
static unsigned int rng_state;

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

/* inteiro em -amp..amp */
static int rnd_amp(int amp)
{
    int mask = amp <= 2 ? 3 : amp <= 4 ? 7 : amp <= 8 ? 15 : 31;
    int v;
    if (amp <= 0)
        return 0;
    v = (int)(rnd() & (unsigned int)mask) - amp;
    return v > amp ? amp : v;
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 = (unsigned char)games_p;
    *(volatile unsigned char *)0x0124 = (unsigned char)games_e;
}

/* ---------------- projecao em perspectiva ---------------- */

static int proj_sy(int y)
{
    return NET_Y + y - (y >> 2) - (y >> 5);
}

static int proj_hw(int y)       /* meia-largura das duplas */
{
    return 44 + (y >> 3) + (y >> 6);
}

static int proj_sx(int x, int y)
{
    int t = x * proj_hw(y);
    return 64 + (t >> 6) + (t >> 8);
}

static int proj_zoff(int z, int y)
{
    return (z * proj_hw(y)) >> 7;
}

/* ---------------- desenho: quadra e HUD ---------------- */

static const char *point_label(int mine, int other)
{
    static const char *lab[4] = { "0", "15", "30", "40" };
    if (mine >= 3 && other >= 3) {
        if (mine > other)
            return "AD";
        if (mine < other)
            return "--";
        return "40";
    }
    return lab[mine > 3 ? 3 : mine];
}

static void draw_hud(void)
{
    rect_fast(0, 0, SCR_W, 15, C_GRN);
    draw_text(2, 5, "VOCE", C_RED, 1);
    if (server == 0)
        rect_fast(19, 6, 3, 3, C_YEL);          /* quem saca */
    draw_num(24, 5, games_p, 1, C_YEL);
    draw_text(30, 5, point_label(points_p, points_e), C_YEL, 1);
    draw_num(58, 5, sets_p, 1, C_RED);
    draw_text(62, 5, "-", C_YEL, 1);
    draw_num(66, 5, sets_e, 1, C_YEL);
    draw_text(98, 5, "IA", C_YEL, 1);
    if (server == 1)
        rect_fast(107, 6, 3, 3, C_YEL);
    draw_num(112, 5, games_e, 1, C_YEL);
    draw_text(118, 5, point_label(points_e, points_p), C_YEL, 1);
    hud_dirty = 0;
}

/* superficie azul em perspectiva + linhas amarelas + rede */
static void draw_court(void)
{
    static const signed char side_x[5] = { -50, -40, 0, 40, 50 };
    int y, sy, hw, sx, i;
    clear_screen(C_GRN);
    for (y = -108; y <= 108; y += 2) {
        sy = proj_sy(y);
        hw = proj_hw(y);
        hw += hw >> 3;
        rect_fast(64 - hw, sy, hw * 2, 2, C_BLU);
        if (y < -100 || y > 100)
            continue;
        for (i = 0; i < 5; i++) {
            if (side_x[i] == 0 && (y < -54 || y > 54))
                continue;
            sx = proj_sx(side_x[i], y);
            if (side_x[i] > 0)
                sx--;
            rect_fast(sx, sy, 2, 2, C_YEL);
        }
        if (y == -100 || y == 100 || y == -54 || y == 54) {
            int lim = (y == -100 || y == 100) ? 50 : 40;
            sx = proj_sx(-lim, y);
            rect_fast(sx, sy, proj_sx(lim, y) - sx + 1, 2, C_YEL);
        }
    }
    /* rede: malha verde, faixa amarela, postes vermelhos */
    sx = proj_sx(-54, 0);
    hw = proj_sx(54, 0) - sx;
    rect_fast(sx, NET_Y - 6, hw, 7, C_GRN);
    for (y = 0; y < hw; y += 4)
        rect_fast(sx + y, NET_Y - 6, 1, 7, C_BLU);
    rect_fast(sx, NET_Y - 7, hw, 2, C_YEL);
    rect_fast(sx - 2, NET_Y - 9, 3, 10, C_RED);
    rect_fast(sx + hw - 1, NET_Y - 9, 3, 10, C_RED);
    draw_hud();
}

/* jogador original por blocos, escala conforme a distancia.
 * (cx, pes_y) na tela; h = altura em px; racket = lado da
 * raquete (+1 direita, -1 esquerda); swing>0 = golpeando. */
static void draw_player_at(int cx, int feet, int h,
                           unsigned char shirt, unsigned char skin,
                           int racket, int swing, int stride)
{
    int w = (h >> 1) + (h >> 3);
    int w2 = w >> 1, w3 = w >> 2;
    int head = h >> 2;
    int leg_h = h >> 2;
    int lx = cx - w3;
    int rx, ry, rs = (h >> 2) + 2;
    rect_fast(cx - w2, feet, w, 2, C_GRN);          /* sombra */
    rect_fast(lx + stride, feet - leg_h, w2 + w3, leg_h, skin);
    rect_fast(lx, feet - leg_h - 2, w2 + w3, 3, C_YEL); /* shorts */
    rect_fast(lx, feet - h + head, w2 + w3,
              h - head - leg_h, shirt);             /* tronco */
    rect_fast(cx - (head >> 1), feet - h, head, head, skin);
    rect_fast(cx - (head >> 1) - 1, feet - h, head + 2, 2, shirt);
    if (swing) {
        rx = cx + racket * w2 - (rs >> 1);
        ry = feet - h - (rs >> 1);
    } else {
        rx = cx + racket * (w2 + 2) - (rs >> 1);
        ry = feet - leg_h - rs;
    }
    rect_fast(cx + racket * w3 - (racket > 0 ? 0 : 2),
              feet - h + head + 2, 2, h >> 2, skin); /* braco */
    rect_fast(rx, ry, rs, rs, C_RED);               /* raquete */
    rect_fast(rx + 1, ry + 1, rs - 2, rs - 2, C_YEL);
    plot(rx + (rs >> 1), ry + (rs >> 1), C_BLU);
}

/* save-under: captura o fundo de todos antes de desenhar
 * qualquer um, restaura todos ao apagar (sem piscada).
 * Captura/restaura em assembly; caixa de 5 bytes de largura.
 * struct under: bx,y,h,drawn (int), data[5*40] */
struct under {
    int bx, y, h, drawn;
    unsigned char data[5 * 25];
};
static struct under under_pl[2];
static struct under under_ball;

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
    under_restore(&under_ball);
    under_restore(&under_pl[1]);
    under_restore(&under_pl[0]);
}

static int actor_h(int y)
{
    return 16 + (y >> 5) + (y >> 6); /* 10 fundo, 20 perto */
}

static void draw_entities(void)
{
    int i, cx, feet, h, bsx, bsy, zoff, bsz;
    for (i = 0; i < 2; i++) {
        int lx = pl[i].x >> 4, ly = pl[i].y >> 4;
        h = actor_h(ly);
        under_capture(&under_pl[i], proj_sx(lx, ly), proj_sy(ly),
                      10, h + 3, 2);
    }
    bsx = proj_sx(ball_x, ball_y);
    bsy = proj_sy(ball_y);
    zoff = proj_zoff(ball_z, ball_y);
    if (zoff > 17)
        zoff = 17;
    under_capture(&under_ball, bsx, bsy, 6, zoff + 5, 2);
    /* sombra da bola no chao, bola vermelha c/ miolo amarelo */
    rect_fast(bsx - 2, bsy, 5, 2, C_GRN);
    bsz = ball_y > 0 ? 3 : 3;
    rect_fast(bsx - 1, bsy - zoff - 1, bsz, bsz, C_RED);
    /* IA primeiro (fundo), voce depois (frente) */
    for (i = 1; i >= 0; i--) {
        int lx = pl[i].x >> 4, ly = pl[i].y >> 4;
        int stride = 0;
        cx = proj_sx(lx, ly);
        feet = proj_sy(ly);
        h = actor_h(ly);
        if (iabs(pl[i].vx) > 6 || iabs(pl[i].vy) > 6)
            stride = (frame_no >> 3) & 1;
        draw_player_at(cx, feet, h,
                       i == 0 ? C_RED : C_YEL,
                       i == 0 ? C_YEL : C_RED,
                       pl[i].racket, pl[i].swing > 0, stride);
    }
}

static void draw_msg(void)
{
    static const char *msgs[12] = {
        "", "SAQUE", "2O SAQUE", "FALTA", "FORA!", "REDE!",
        "PONTO VOCE", "PONTO IA", "ACE!", "GAME VOCE",
        "GAME IA", "SET!"
    };
    static const unsigned char cols[12] = {
        C_YEL, C_YEL, C_YEL, C_RED, C_RED, C_RED,
        C_RED, C_YEL, C_RED, C_RED, C_YEL, C_YEL
    };
    int scale = msg_kind >= 6 ? 2 : 1;
    if (msg_kind == 0)
        return;
    panel(14, 84, 100, 20, C_BLU, cols[msg_kind]);
    draw_text_c(scale == 2 ? 89 : 92, msgs[msg_kind],
                cols[msg_kind], scale);
}

/* ---------------- mecanica ---------------- */

static void update_mirrors(void)
{
    player_x = pl[0].x >> 4;
    player_y = pl[0].y >> 4;
    ai_x = pl[1].x >> 4;
    ai_y = pl[1].y >> 4;
    ball_x = ball.x >> 4;
    ball_y = ball.y >> 4;
    ball_z = ball.z >> 4;
}

static int serve_tx_sign;       /* lado do quadrado de saque */

/* posicoes de saque/recepcao conforme o lado (deuce/ad) */
static void setup_positions(void)
{
    int deuce = ((points_p + points_e) & 1) == 0;
    int sgn = deuce ? 1 : -1;
    int sx = server == 0 ? sgn * 10 : -sgn * 10;
    int sy = server == 0 ? 106 : -106;
    serve_tx_sign = sx > 0 ? -1 : 1;
    pl[server].x = sx << 4;
    pl[server].y = sy << 4;
    pl[1 - server].x = (serve_tx_sign * 18) << 4;
    pl[1 - server].y = (server == 0 ? -92 : 92) << 4;
    pl[0].vx = pl[0].vy = pl[1].vx = pl[1].vy = 0;
    pl[0].swing = pl[1].swing = 0;
    memset(&ball, 0, sizeof ball);
    ball.x = pl[server].x;
    ball.y = pl[server].y;
    ball.z = 30 << 4;
    ball.last_hitter = -1;
    phase = 0;
    serve_t = 55;
    hit_cool = 0;
    msg_kind = serve_no == 2 ? 2 : 0;
    need_court = 1;
    hud_dirty = 1;
    update_mirrors();
}

/* lanca a bola para cair em (tx,ty) apos T passos */
static void launch_to(int tx, int ty, int T, int hitter, int serve)
{
    if (T < 10)
        T = 10;
    ball.vx = ((tx << 4) - ball.x) / T;
    ball.vy = ((ty << 4) - ball.y) / T;
    ball.vz = (GRAV * T >> 1) - ball.z / T;
    ball.last_hitter = hitter;
    ball.bounces = 0;
    ball.is_serve = serve;
    ball.touched = 0;
    land_x = tx;
    land_y = ty;
    hit_cool = 6;
    pl[hitter].swing = 8;
    if (hitter == 0) {
        int amp = 14 - difficulty * 2;
        if (amp < 2)
            amp = 2;
        ai_react = 12 - difficulty;
        if (ai_react < 3)
            ai_react = 3;
        ai_err_x = rnd_amp(amp);
        ai_err_y = rnd_amp(amp >> 1);
    }
    sfx_start(serve ? 11 : 1);
}

static void do_serve(int input)
{
    int tx = serve_tx_sign * 20;
    int ty = server == 0 ? -38 : 38;
    int T, amp;
    ball.x = pl[server].x;
    ball.y = pl[server].y;
    ball.z = 56 << 4;                   /* bola lancada p/ cima */
    if (server == 0) {
        if (input & MOVE_LEFT)
            tx -= 13;
        if (input & MOVE_RIGHT)
            tx += 13;
        if (input & MOVE_UP) {          /* saque forte: arrisca */
            T = 20;
            amp = 11;
        } else if (input & MOVE_DOWN) { /* saque seguro */
            T = 30;
            amp = 3;
        } else {
            T = 25;
            amp = 5;
        }
    } else {
        tx = serve_tx_sign * (14 + (int)(rnd() & 15) + (int)(rnd() & 3));
        ty = (server == 0 ? -1 : 1) * (30 + (int)(rnd() & 15));
        T = 26 - difficulty;
        if (T < 19)
            T = 19;
        amp = 9 - difficulty;
        if (amp < 2)
            amp = 2;
    }
    if (serve_no == 2) {                /* segundo saque: seguro */
        T += 5;
        amp = (amp >> 1) + 1;
    }
    tx += rnd_amp(amp);
    ty += rnd_amp(amp);
    phase = 1;
    msg_kind = 0;
    need_court = 1;
    launch_to(tx, ty, T, server, 1);
}

static void finish_hit(int hitter, int tx, int ty, int T, int amp)
{
    if (ball.z < 6 << 4)
        ball.z = 6 << 4;
    tx += rnd_amp(amp);
    ty += rnd_amp(amp > 1 ? amp - 1 : 1);
    launch_to(tx, ty, T, hitter, 0);
}

/* rebatida automatica sua: direcao pelo movimento/teclas */
static void player_hit(int input)
{
    int dx = ball_x - player_x;
    int dy = ball_y - player_y;
    int tx, ty, T, amp = 3;
    if (iabs(dx) > 8 || iabs(dy) > 8)
        amp += 6;                       /* esticado */
    if (iabs(pl[0].vx) > 20 || iabs(pl[0].vy) > 18)
        amp += 4;                       /* correndo */
    if (ball_z < 8)
        amp += 4;                       /* bola baixa */
    if ((input & MOVE_FIRE) && ball_z > 38 && player_y < 45) {
        ty = -72;                       /* smash perto da rede */
        tx = ai_x > 0 ? -30 : 30;
        T = 15;
        amp += 3;
    } else if (input & MOVE_UP) {
        ty = -94;                       /* lob fundo e alto */
        tx = ai_x > 0 ? -28 : 28;
        T = 42;
    } else if (input & MOVE_DOWN) {
        ty = player_y > 70 ? -22 : -14;/* curta, flutuando */
        tx = ai_x > 0 ? -24 : 24;
        T = 34;
        amp += 2;
    } else {
        ty = -90;
        tx = ai_x > 0 ? -30 : 30;       /* longe da IA */
        T = clampi(((player_y - ty) >> 3) + ((player_y - ty) >> 4), 18, 32);
        if (input & MOVE_FIRE) {        /* forca: mais risco */
            T = T - (T >> 2);
            ty = -94;
            amp += 6;
        }
    }
    if (input & MOVE_LEFT)
        tx = -34;
    if (input & MOVE_RIGHT)
        tx = 34;
    hits_p++;
    finish_hit(0, tx, ty, T, amp);
}

static void ai_hit(void)
{
    int dx = ball_x - ai_x;
    int dy = ball_y - ai_y;
    int tx, ty, T, amp;
    amp = 9 - difficulty;
    if (amp < 2)
        amp = 2;
    if (iabs(dx) > 8 || iabs(dy) > 8)
        amp += 5;
    if (ball_z < 8)
        amp += 3;
    if (player_y < 35 && (rnd() & 3) == 0) {
        ty = 94;                        /* lob por cima de voce */
        tx = player_x > 0 ? -26 : 26;
        T = 40;
    } else {
        ty = 90;
        tx = player_x > 0 ? -30 : 30;
        if ((rnd() & 3) == 0)
            tx = -tx;                   /* as vezes atras de voce */
        T = ((ty - ai_y) >> 3) + ((ty - ai_y) >> 4) - difficulty;
        T = clampi(T, 17, 34);
    }
    hits_e++;
    finish_hit(1, tx, ty, T, amp);
}

static void end_point(int winner, int reason)
{
    int pw, po, gw, go;
    if (winner == 0) {
        points_p++;
        points_won_p++;
    } else {
        points_e++;
    }
    pw = winner == 0 ? points_p : points_e;
    po = winner == 0 ? points_e : points_p;
    msg_kind = reason;
    phase = 2;
    phase_t = 80;
    sfx_start(5);
    if (pw >= 4 && pw - po >= 2) {      /* game! */
        if (winner == 0)
            games_p++;
        else
            games_e++;
        points_p = 0;
        points_e = 0;
        server ^= 1;                    /* saque alterna no game */
        gw = winner == 0 ? games_p : games_e;
        go = winner == 0 ? games_e : games_p;
        msg_kind = winner == 0 ? 9 : 10;
        phase_t = 115;
        sfx_start(6);
        if (gw >= 6 && gw - go >= 2) {  /* set! */
            if (winner == 0)
                sets_p++;
            else
                sets_e++;
            games_p = 0;
            games_e = 0;
            difficulty = base_difficulty + sets_p + sets_e;
            if (difficulty > 8)
                difficulty = 8;
            msg_kind = 11;
            phase_t = 145;
            if (sets_p == 2 || sets_e == 2)
                match_over = 1;
        }
    }
    hud_dirty = 1;
    mirror_score();
}

static void fault_serve(void)
{
    faults++;
    if (serve_no == 1) {
        serve_no = 2;
        phase = 3;                      /* pausa da falta */
        phase_t = 55;
        msg_kind = 3;
        sfx_start(4);
    } else {
        end_point(1 - server, 3);       /* falta dupla */
    }
}

static void bounce_damp(void)
{
    ball.vz = -((ball.vz >> 1) + (ball.vz >> 4));
    ball.vx = (ball.vx >> 1) + (ball.vx >> 2) + (ball.vx >> 4);
    ball.vy = (ball.vy >> 1) + (ball.vy >> 2) + (ball.vy >> 4);
}

/* fisica da bola: voo, rede, quique, fora, rebatida */
static void ball_physics(void)
{
    int sub, prev_y;
    if (phase == 0) {                   /* na mao do sacador */
        ball.x = pl[server].x + (pl[server].racket * 6 << 4);
        ball.y = pl[server].y;
        ball.z = 30 << 4;
        ball.vx = ball.vy = ball.vz = 0;
        return;
    }
    if (hit_cool > 0)
        hit_cool--;
    for (sub = 0; sub < 2; sub++) {
        prev_y = ball.y;
        ball.vz -= 2;
        ball.x += ball.vx >> 1;
        ball.y += ball.vy >> 1;
        ball.z += ball.vz >> 1;
        update_mirrors();
        /* cruzou o plano da rede baixo demais? */
        if (phase == 1 && ball.last_hitter >= 0 &&
            ((prev_y > 0 && ball.y <= 0) ||
             (prev_y < 0 && ball.y >= 0)) &&
            ball.z < NET_Z << 4) {
            ball.y = prev_y > 0 ? 2 << 4 : -(2 << 4);
            ball.vy = -(ball.vy >> 2);
            ball.vx /= 3;
            if (ball.vz > 0)
                ball.vz = 0;
            if (ball.is_serve) {
                fault_serve();
            } else {
                nets++;
                end_point(1 - ball.last_hitter, 5);
            }
            return;
        }
        /* quique */
        if (ball.z <= 0 && ball.vz < 0) {
            ball.z = 0;
            if (phase == 1 && ball.last_hitter >= 0) {
                ball.bounces++;
                sfx_start(2);
                if (ball.bounces == 1) {
                    if (ball.is_serve) {
                        int side_ok = server == 0 ? ball_y < -2
                                                  : ball_y > 2;
                        if (!side_ok || iabs(ball_y) > 55 ||
                            iabs(ball_x) > 40 ||
                            ball_x * serve_tx_sign <= 0) {
                            bounce_damp();
                            fault_serve();
                            return;
                        }
                    } else if ((ball.last_hitter == 0 &&
                                ball_y > 0) ||
                               (ball.last_hitter == 1 &&
                                ball_y < 0)) {
                        end_point(1 - ball.last_hitter, 4);
                        return;
                    } else if (iabs(ball_x) > 40 ||
                               iabs(ball_y) > 100) {
                        outs++;
                        end_point(1 - ball.last_hitter, 4);
                        return;
                    }
                } else if (ball.bounces >= 2) {
                    int w = ball.last_hitter;
                    if (ball.is_serve && !ball.touched) {
                        if (w == 0)
                            aces_p++;
                        else
                            aces_e++;
                        end_point(w, 8);
                    } else {
                        end_point(w, w == 0 ? 6 : 7);
                    }
                    return;
                }
            }
            bounce_damp();
            if (ball.vz < 12)
                ball.vz = 0;
        }
        if (ball.z < 0)
            ball.z = 0;
    }
    update_mirrors();
    if (phase != 1 || ball.last_hitter < 0)
        return;
    /* voou para fora da quadra sem quicar / sumiu apos quique */
    if (ball.bounces == 0 &&
        (iabs(ball_y) > 128 || iabs(ball_x) > 88)) {
        if (ball.is_serve)
            fault_serve();
        else {
            outs++;
            end_point(1 - ball.last_hitter, 4);
        }
        return;
    }
    if (ball.bounces >= 1 &&
        (iabs(ball_y) > 138 || iabs(ball_x) > 95)) {
        int w = ball.last_hitter;
        end_point(w, w == 0 ? 6 : 7);
        return;
    }
    /* rebatida automatica ao encostar */
    if (hit_cool == 0 && ball_z >= 2 && ball_z <= 60 &&
        !(ball.is_serve && ball.bounces == 0)) {
        int i;
        for (i = 0; i < 2; i++) {
            int lx = pl[i].x >> 4, ly = pl[i].y >> 4;
            if (ball.last_hitter == i)
                continue;
            if (i == 0 && ball_y < -8)
                continue;
            if (i == 1 && ball_y > 8)
                continue;
            if (iabs(ball_x - lx) <= 12 &&
                iabs(ball_y - ly) <= 12) {
                ball.touched = 1;
                if (i == 0)
                    player_hit(cur_input);
                else
                    ai_hit();
                update_mirrors();
                break;
            }
        }
    }
}

static void player_step(int input, int prev_input)
{
    int ax = 0, ay = 0;
    if (input & MOVE_LEFT)
        ax = -27;
    if (input & MOVE_RIGHT)
        ax = 27;
    if (input & MOVE_UP)
        ay = -22;
    if (input & MOVE_DOWN)
        ay = 22;
    if (ax && ay) {
        ax = ax > 0 ? 19 : -19;
        ay = ay > 0 ? 16 : -16;
    }
    pl[0].vx = ax;
    pl[0].vy = ay;
    pl[0].x += ax;
    pl[0].y += ay;
    if (phase == 0 && server == 0) {    /* sacando: junto a linha */
        pl[0].x = clampi(pl[0].x, -26 << 4, 26 << 4);
        pl[0].y = clampi(pl[0].y, 98 << 4, 114 << 4);
        if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE))
            do_serve(input);
    } else {
        pl[0].x = clampi(pl[0].x, -58 << 4, 58 << 4);
        pl[0].y = clampi(pl[0].y, 3 << 4, 114 << 4);
    }
}

static void ai_step(void)
{
    int tx = 0, ty = -92;
    int spx = 19 + difficulty * 2;
    int spy = 16 + difficulty * 2;
    if (spx > 34)
        spx = 34;
    if (spy > 30)
        spy = 30;
    if (phase == 0 && server == 1) {
        pl[1].vx = pl[1].vy = 0;
        if (--serve_t <= 0)
            do_serve(0);
        return;
    }
    if (phase == 0) {
        tx = serve_tx_sign * 18;
        ty = -92;
    } else if (phase == 1 && ball.last_hitter == 0) {
        if (ai_react > 0) {
            ai_react--;
            tx = ai_x;
            ty = ai_y;
        } else {
            tx = land_x + ai_err_x;
            ty = land_y + ai_err_y - 5;
            if (ball_y < ai_y - 14) {   /* ja passou: persegue */
                tx = ball_x;
                ty = ball_y;
            }
        }
    } else if (phase == 1 && ball.last_hitter == 1) {
        tx = player_x >> 2;              /* volta p/ a base */
        ty = -92;
    }
    tx = clampi(tx, -56, 56);
    ty = clampi(ty, -112, -4);
    pl[1].vx = clampi((tx << 4) - pl[1].x, -spx, spx);
    pl[1].vy = clampi((ty << 4) - pl[1].y, -spy, spy);
    pl[1].x += pl[1].vx;
    pl[1].y += pl[1].vy;
    pl[1].x = clampi(pl[1].x, -58 << 4, 58 << 4);
    pl[1].y = clampi(pl[1].y, -114 << 4, -3 << 4);
}

/* um passo de ~1/30 s; retorna 0 no fim da partida */
static int match_step(int input, int prev_input)
{
    cur_input = input;
    if (pl[0].swing > 0)
        pl[0].swing--;
    if (pl[1].swing > 0)
        pl[1].swing--;
    if (phase == 2 || phase == 3) {
        ball_physics();                 /* bola rola, sem ponto */
        if (--phase_t <= 0) {
            if (phase == 2 && match_over)
                return 0;
            if (phase == 2)
                serve_no = 1;
            setup_positions();
        }
        update_mirrors();
        return 1;
    }
    update_mirrors();
    player_step(input, prev_input);
    update_mirrors();
    ai_step();
    update_mirrors();
    ball_physics();
    pl[0].racket = ball_x >= player_x ? 1 : -1;
    pl[1].racket = ball_x >= ai_x ? 1 : -1;
    update_mirrors();
    return 1;
}

static void setup_match(void)
{
    z80_outp(0x80, 0x98);               /* CG6 CSS=0 */
    points_p = points_e = 0;
    games_p = games_e = 0;
    sets_p = sets_e = 0;
    server = 0;
    serve_no = 1;
    difficulty = base_difficulty;
    match_over = 0;
    memset(stats, 0, sizeof stats);
    memset(under_pl, 0, sizeof under_pl);
    memset(&under_ball, 0, sizeof under_ball);
    pl[0].racket = 1;
    pl[1].racket = 1;
    mirror_score();
    setup_positions();
    draw_court();
    need_court = 0;
    draw_entities();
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
        dt = 0;
        while (tick_acc >= 12) {
            tick_acc -= 12;
            dt++;
        }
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
        if (need_court) {
            draw_court();
            need_court = 0;
        }
        draw_entities();
        if (msg_kind)
            draw_msg();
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
    z80_outp(0x80, 0x98);               /* CG6 CSS=0 */
    points_p = points_e = games_p = games_e = 0;
    sets_p = sets_e = 0;
    server = 0;
    msg_kind = 0;
    draw_court();
    /* cena: voce embaixo, IA no fundo, bola sobre a rede */
    draw_player_at(proj_sx(-18, 66), proj_sy(66), actor_h(66),
                   C_RED, C_YEL, 1, 0, 0);
    draw_player_at(proj_sx(20, -64), proj_sy(-64), actor_h(-64),
                   C_YEL, C_RED, -1, 1, 0);
    rect_fast(proj_sx(6, -16) - 2, proj_sy(-16), 5, 2, C_GRN);
    rect_fast(proj_sx(6, -16) - 1, proj_sy(-16) - 12, 3, 3, C_RED);
    rect_fast(0, 0, SCR_W, 31, C_GRN);
    draw_text_c(3, "TENNIS", C_RED, 3);
    rect_fast(0, 164, SCR_W, 28, C_GRN);
    draw_text_c(166, "O/P/Q/A OU JOYSTICK", C_YEL, 1);
    draw_text_c(175, "FOGO SACA/TOQUE REBATE", C_YEL, 1);
    draw_text_c(184, "MARCELO COELHO SILVA", C_YEL, 1);
}

static void wait_fire(int y, const char *msg, unsigned char bg)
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
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(14, y, 100, 9, bg);
            if ((frame_no >> 4) & 1)
                draw_text_c(y + 2, msg, C_YEL, 1);
        }
    }
}

static void title_screen(void)
{
    draw_title();
    wait_fire(116, "M TECLADO - FOGO JOYSTICK", C_BLU);
    control_joystick_mode = input_fire_joy && !input_fire_key;
    rng_state ^= (unsigned int)ticks;
}

static void game_over_screen(void)
{
    game_state = 2;
    erase_entities();
    if (sets_p > sets_e) {
        if (base_difficulty < 5)
            base_difficulty++;
        sfx_start(9);
    } else {
        sfx_start(10);
    }
    panel(14, 56, 100, 80, C_BLU, C_YEL);
    if (sets_p > sets_e)
        draw_text_c(62, "VOCE VENCEU!", C_RED, 2);
    else
        draw_text_c(62, "IA VENCEU", C_YEL, 2);
    draw_text(34, 84, "SETS", C_YEL, 1);
    draw_num(56, 84, sets_p, 1, C_RED);
    draw_text(62, 84, "X", C_YEL, 1);
    draw_num(70, 84, sets_e, 1, C_YEL);
    if (sets_p > sets_e) {
        draw_text(24, 100, "IA MAIS DIFICIL", C_YEL, 1);
        draw_num(88, 100, base_difficulty + 1, 1, C_RED);
    }
    draw_hud();
    wait_fire(120, "FOGO VOLTA", C_BLU);
}

/* ---------------- modo de jogo e partida ---------------- */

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
    base_difficulty = 0;
    difficulty = 0;
    control_joystick_mode = 0;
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
        play_match();
        game_over_screen();
    }
    return 0;
}

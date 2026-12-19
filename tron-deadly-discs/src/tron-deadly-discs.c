/*
 * TRON: DEADLY DISCS MC-1000 - conversao homebrew p/ CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada nas regras classicas do duelo de discos (Tron: Deadly
 * Discs, Atari 2600 / M Network, conjunto MC 1000 Software):
 * arena fechada com portas nas paredes, guerreiros inimigos que
 * entram pelas portas e lancam discos que ricocheteiam, o disco
 * do jogador que volta a mao e bloqueia, ondas cada vez maiores
 * e os reconhecedores que selam as portas obrigando a sair pela
 * porta aberta. Nenhum codigo, grafico, som ou arte do cartucho
 * ou do filme foi copiado; desenhos e sons sao originais.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Combat/Freeway
 * MC-1000): modo de jogo (gaming, TLOAD, pagina 0x0100
 * reinicializada, placar espelhado, IRQ da ROM nao encadeada,
 * IRQ propria de 368 Hz, dt compensado ~30 passos/s), desenho
 * incremental com save-under, AY-3-8910 direto com reg7
 * reescrito a cada varredura. Joystick 1 em paralelo a linha Y1
 * (sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9): quem comeca
 * escolhe o modo (M/espaco = teclado, fogo = joystick).
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, VRAM 0x8000, porta
 * 0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). Fundo azul,
 * paredes e grade verdes, jogador amarelo, inimigos vermelhos,
 * portas abertas amarelas e seladas vermelhas. CG6 e nao RG6
 * porque o jogo vive de distinguir lados, discos e estado das
 * portas por cor; em RG6 (2 cores) tudo seria branco sobre
 * preto. Custo declarado: metade da resolucao horizontal.
 *
 * Controles: direcoes movem (8 direcoes, mira = direcao do
 * ultimo movimento); toque no fogo lanca o disco (ele
 * ricocheteia e volta a mao); segurar o fogo com o disco na mao
 * bloqueia (parado, disco a frente). Teclado: O/P lados, Q
 * cima, A baixo, M/espaco fogo.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

#define C0 0    /* verde */
#define C1 1    /* amarelo */
#define C2 2    /* azul (fundo) */
#define C3 3    /* vermelho */
#define SCR_W 128
#define SCR_H 192

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* plot/rect_fast em assembly CG6, reaproveitados do Freeway v2 */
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
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,08000h
    add hl,de
    ld a,(plot_x)
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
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
    ld b,a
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
#define CLAMP(v, lo, hi) do { \
    if ((v) < (lo)) (v) = (lo); \
    if ((v) > (hi)) (v) = (hi); \
} while (0)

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
    {0,0,7,0,0}
};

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
        else
            idx = (*s == '-') ? 36 : -1;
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

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    int n = 0;
    while (s[n])
        n++;
    draw_text((SCR_W - (n * 4 * scale - scale)) >> 1, y, s, c, scale);
}


/* placar de ate 6 digitos: buffer com folga p/ o terminador
 * (buf[6] escreveria o '\0' fora do buffer num placar de 6) */
static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
{
    static const unsigned int pow10[6] =
        { 100000U, 10000U, 1000U, 100U, 10U, 1U };
    char buf[8];        /* folga p/ 6 digitos + terminador */
    int i, d;
    for (i = 0; i < digits; i++) {
        unsigned int p10 = pow10[6 - digits + i];
        d = 0;
        while (value >= p10) {
            value -= p10;
            d++;
        }
        buf[i] = (char)('0' + d);
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}
/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Canal B: motor baixo. Ruido no canal C:
 * explosao. Mixer 0x5C: IOA saida, IOB entrada, tons A/B
 * ligados, tom C desligado, ruido so no C; a varredura da
 * matriz reescreve o mesmo valor, som e entrada nao brigam. */
#define AY_MIXER 0x5C

static unsigned char sfx_frames;
static unsigned char sfx_kind;    /* 1 tiro 2 ricochete 3 explosao
                           4 selecao 5 vitoria 6 derrota */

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

static const unsigned char sfx_len[7] = { 0, 8, 4, 30, 6, 60, 45 };
static void sfx_start(int kind)
{
    sfx_kind = (unsigned char)kind;
    sfx_frames = sfx_len[kind];
}

static void sfx_tick(int dt, int exploding)
{
    static const int sfx_base[7] = { 0, 140, 120, 180, 120, 320, 200 };
    static const signed char sfx_slope[7] =
        { 0, 45, 0, 8, 0, -5, 12 };
    if (sfx_frames > 0) {
        if (sfx_frames > dt)
            sfx_frames -= (unsigned char)dt;
        else
            sfx_frames = 0;
        if (sfx_frames == 0)
            ay_tone(0, 0, 0);
        else
            ay_tone(0, sfx_base[sfx_kind] +
                    sfx_slope[sfx_kind] *
                    (sfx_len[sfx_kind] - sfx_frames), 10);
    }
    ay_noise(9, exploding ? 13 : 0);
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
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;    /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;   /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||       /* M */
                     (scan_line(0xEF) & 0x08);         /* espaco */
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
 * Posicoes em ponto fixo de 4 bits (1/16 de pixel por passo de
 * ~1/30 s). Mira em 8 direcoes (0=leste, horario, y p/ baixo);
 * discos voam nas 16 direcoes da tabela dir_x/dir_y. */

static const signed char dir_x[16] = {
    16, 15, 11, 6, 0, -6, -11, -15,
    -16, -15, -11, -6, 0, 6, 11, 15
};
static const signed char dir_y[16] = {
    0, 6, 11, 15, 16, 15, 11, 6,
    0, -6, -11, -15, -16, -15, -11, -6
};
/* 8 direcoes de movimento/mira: dx, dy em -1/0/1 */
static const signed char face_dx[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
static const signed char face_dy[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };

#define MAX_ENEMIES 4
#define NDOORS 8
/* limites internos da arena (centro dos personagens) */
#define LIM_X0 10
#define LIM_X1 117
#define LIM_Y0 25
#define LIM_Y1 180

unsigned char game_state;         /* 0 titulo, 1 jogo, 2 fim */
unsigned char phase;              /* 0 combate, 1 reconhecedor/saida */
unsigned char wave;
unsigned char lives;
unsigned int score;
int player_x, player_y;
unsigned char player_face;
unsigned char enemies_alive, enemies_queue;
unsigned char doors_open;
unsigned char disc_state;         /* disco do jogador: 0 mao, 1 voo, 2 volta */
int disc_x, disc_y;
int enemy_discs_active;
int kills, blocks, exits, shots_thrown, bounces;
unsigned char recognizer_active;
unsigned char blocking;

struct enemy {
    int x, y;
    unsigned char active, hp, kind, spawn_t, face, anim;
    int cool;
};
struct enemy enemies[MAX_ENEMIES];
struct edisc {
    int x, y, vx, vy;
    unsigned char active, state, bounces, timer;
};
struct edisc ediscs[MAX_ENEMIES];

int px16, py16;
static int pd_x, pd_y, pd_vx, pd_vy, pd_bounces, pd_timer;
unsigned char fire_held_t;
unsigned char death_t, grace_t;
static unsigned char hud_dirty;
int frame_no;
static unsigned char spawn_t, spawned_total;
static unsigned int rng_state;

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static void add_score(unsigned int pts)
{
    score += pts;
    if (score > 60000U)
        score = 60000U;
    *(volatile unsigned char *)0x0123 = (unsigned char)(score & 0xFF);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)((score >> 8) & 0xFF);
    hud_dirty = 1;
}

/* ---------------- portas ----------------
 * 8 portas: 2 em cima, 2 embaixo, 2 de cada lado. side:
 * 0 cima, 1 baixo, 2 esquerda, 3 direita. cx/cy = centro da
 * porta na parede. */
static const unsigned char door_cx[NDOORS] =
    { 32, 96, 32, 96, 3, 3, 124, 124 };
static const unsigned char door_cy[NDOORS] =
    { 18, 18, 187, 187, 64, 144, 64, 144 };
/* lado da porta = indice >> 1 (0 cima, 1 baixo, 2 esq, 3 dir) */
/* ponto de entrada (logo dentro da arena) de cada porta */
static const unsigned char door_in_x[NDOORS] =
    { 32, 96, 32, 96, 12, 12, 115, 115 };
static const unsigned char door_in_y[NDOORS] =
    { 27, 27, 178, 178, 64, 144, 64, 144 };
static unsigned char door_sealed[NDOORS];

static void draw_door(int d)
{
    int cx = door_cx[d], cy = door_cy[d], i;
    unsigned char fill = door_sealed[d] ? C3 : C2;
    if ((d >> 1) <= 1) {               /* cima/baixo */
        rect_fast(cx - 7, cy - 2, 14, 5, fill);
        rect_fast(cx - 8, cy - 2, 1, 5, C1);
        rect_fast(cx + 7, cy - 2, 1, 5, C1);
        if (door_sealed[d])
            for (i = -6; i <= 6; i++) {
                plot(cx + i, cy + (i >> 2), C0);
                plot(cx + i, cy - (i >> 2), C0);
            }
    } else {                            /* lados */
        rect_fast(cx - 2, cy - 7, 5, 14, fill);
        rect_fast(cx - 2, cy - 8, 5, 1, C1);
        rect_fast(cx - 2, cy + 7, 5, 1, C1);
        if (door_sealed[d])
            for (i = -6; i <= 6; i++) {
                plot(cx + (i >> 2), cy + i, C0);
                plot(cx - (i >> 2), cy + i, C0);
            }
    }
}

static void draw_hud(void)
{
    rect_fast(0, 0, SCR_W, 14, C2);
    draw_text(2, 3, "PTS", C1, 1);
    draw_num(16, 3, score, 6, C1);
    draw_text(44, 3, "ONDA", C0, 1);
    draw_num(62, 3, (unsigned int)wave, 2, C0);
    draw_text(76, 3, "VIDAS", C1, 1);
    draw_num(100, 3, (unsigned int)(lives > 0 ? lives : 0), 1, C1);
    if (phase == 1)
        draw_text_c(9, "SAIA PELA PORTA!", C3, 1);
    else {
        draw_text(2, 9, "RESTAM", C3, 1);
        draw_num(28, 9,
                 (unsigned int)(enemies_alive + enemies_queue),
                 2, C3);
    }
    hud_dirty = 0;
}

static void draw_arena(void)
{
    int i, x;
    clear_screen(C2);
    /* grade neon original: linhas verdes espacadas */
    for (x = 16; x < 128; x += 16)
        rect_fast(x, 21, 1, 165, C0);
    for (x = 36; x < 186; x += 16)
        rect_fast(5, x, 118, 1, C0);
    /* paredes verdes com filete amarelo interno */
    {
        static const unsigned char walls[][5] = {
            {0,16,128,5,C0},{0,185,128,5,C0},{0,16,5,174,C0},
            {123,16,5,174,C0},{5,21,118,1,C1},{5,184,118,1,C1},
            {5,21,1,164,C1},{122,21,1,164,C1}
        };
        for (i = 0; i < 8; i++)
            rect_fast(walls[i][0], walls[i][1], walls[i][2],
                      walls[i][3], walls[i][4]);
    }
    for (i = 0; i < NDOORS; i++)
        draw_door(i);
    draw_hud();
}


/* copia rows linhas de bw bytes: src += src_step, dst += dst_step */
static void blit_rows(unsigned char *src, unsigned char *dst,
                      int rows, int src_step, int dst_step, int bw);
#asm
_blit_rows:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; bw
    ld (blit_bw),a
    ld a,(ix+6)         ; dst_step
    ld (blit_ds),a
    ld a,(ix+8)         ; src_step
    ld (blit_ss),a
    ld a,(ix+10)        ; rows
    ld (blit_rows_n),a
    ld l,(ix+12)        ; dst
    ld h,(ix+13)
    ld e,l
    ld d,h
    ld l,(ix+14)        ; src
    ld h,(ix+15)
blit_loop:
    push hl
    push de
    ld a,(blit_bw)
    ld c,a
    ld b,0
    ldir
    pop de
    pop hl
    ld a,(blit_ss)
    ld c,a
    ld b,0
    add hl,bc
    ld a,(blit_ds)
    ld c,a
    ex de,hl
    add hl,bc
    ex de,hl
    ld a,(blit_rows_n)
    dec a
    ld (blit_rows_n),a
    jr nz,blit_loop
    pop ix
    ret
blit_bw: db 0
blit_ds: db 0
blit_ss: db 0
blit_rows_n: db 0
#endasm

/* ---------------- save-under (personagens/discos) ---------------- */
struct under {
    unsigned char bx, y, bw, h, drawn, stride;
    unsigned char data[5 * 17];
};
struct under_small {
    unsigned char bx, y, bw, h, drawn, stride;
    unsigned char data[3 * 7];
};
static struct under under_p, under_rec;
static struct under under_e[MAX_ENEMIES];
static struct under_small under_pd, under_ed[MAX_ENEMIES];

static void under_capture(struct under *u, int cx, int cy,
                          int halfx, int halfy, int stride)
{
    /* sem clipping: pelos limites da arena e raios de desenho,
     * todo sprite cabe inteiro na tela */
    int x0 = cx - halfx, y0 = cy - halfy;
    u->bx = (unsigned char)(x0 >> 2);
    u->bw = (unsigned char)(((cx + halfx) >> 2) - u->bx + 1);
    u->y = (unsigned char)y0;
    u->h = (unsigned char)(2 * halfy + 1);
    u->stride = (unsigned char)stride;
    blit_rows((unsigned char *)0x8000 + y0 * 32 + u->bx, u->data,
              u->h, 32, stride, u->bw);
    u->drawn = 1;
}

static void under_restore(struct under *u)
{
    if (!u->drawn)
        return;
    blit_rows(u->data,
              (unsigned char *)0x8000 + u->y * 32 + u->bx,
              u->h, u->stride, 32, u->bw);
    u->drawn = 0;
}

static void erase_all_sprites(void)
{
    int i;
    under_restore(&under_rec);
    for (i = 0; i < MAX_ENEMIES; i++) {
        under_restore((struct under *)&under_ed[i]);
        under_restore(&under_e[i]);
    }
    under_restore((struct under *)&under_pd);
    under_restore(&under_p);
}

/* ---------------- desenhos originais ----------------
 * Guerreiro de blocos: cabeca, tronco com circuito, bracos e
 * pernas animadas em 2 quadros. Disco: anel com miolo. */
static void draw_warrior(int cx, int cy, unsigned char main_c,
                         unsigned char acc_c, int anim, int face)
{
    int leg = anim ? 1 : -1;
    rect_fast(cx - 2, cy - 7, 5, 4, main_c);        /* cabeca */
    plot(cx, cy - 5, acc_c);
    rect_fast(cx - 4, cy - 3, 9, 6, main_c);        /* tronco+bracos */
    rect_fast(cx - 1, cy - 2, 3, 1, acc_c);         /* circuito */
    rect_fast(cx, cy - 1, 1, 3, acc_c);
    rect_fast(cx - 3 + leg, cy + 3, 2, 5, main_c);  /* pernas */
    rect_fast(cx + 2 - leg, cy + 3, 2, 5, main_c);
    plot(cx + face_dx[face] * 7, cy - 1 + face_dy[face] * 7, acc_c);
}

static const signed char ring_rects[][4] = {
    {-2,-3,5,1},{-2,3,5,1},{-3,-2,1,5},{3,-2,1,5}
};
static void draw_ring(int cx, int cy, unsigned char c,
                      unsigned char core)
{
    int i;
    for (i = 0; i < 4; i++)
        rect_fast(cx + ring_rects[i][0], cy + ring_rects[i][1],
                  ring_rects[i][2], ring_rects[i][3], c);
    plot(cx, cy, core);
}

/* reconhecedor: arco grande original (duas pernas e travessa),
 * paira sobre a porta que vai selar */
static int rec_x, rec_y;
static unsigned char rec_door, rec_state, rec_timer;
static const signed char rec_rects[][5] = {
    {-7,-8,15,3,C1},{-7,-8,3,15,C1},{5,-8,3,15,C1},
    {-4,-5,9,2,C3},{-7,7,4,2,C0},{4,7,4,2,C0}
};
static void draw_recognizer(int cx, int cy)
{
    int i;
    for (i = 0; i < 6; i++)
        rect_fast(cx + rec_rects[i][0], cy + rec_rects[i][1],
                  rec_rects[i][2], rec_rects[i][3], rec_rects[i][4]);
    plot(cx, cy - 2, (frame_no & 4) ? C3 : C1);
}

/* ---------------- onda / partida ---------------- */


static void setup_wave(void)
{
    int i;
    phase = 0;
    memset(door_sealed, 0, NDOORS);
    doors_open = NDOORS;
    enemies_queue = 3 + wave * 2;
    if (enemies_queue > 16)
        enemies_queue = 16;
    enemies_alive = 0;
    spawned_total = 0;
    spawn_t = 1;
    memset(enemies, 0, sizeof(enemies));
    memset(ediscs, 0, sizeof(ediscs));
    memset(under_e, 0, sizeof(under_e));
    memset(under_ed, 0, sizeof(under_ed));
    enemy_discs_active = 0;
    recognizer_active = 0;
    under_rec.drawn = 0;
    under_p.drawn = 0;
    under_pd.drawn = 0;
    (void)i;
    px16 = 64 << 4;
    py16 = 104 << 4;
    player_x = 64;
    player_y = 104;
    player_face = 0;
    disc_state = 0;
    disc_x = player_x + 7;
    disc_y = player_y;
    blocking = 0;
    fire_held_t = 0;
    fire_held_t = 99;           /* nao lancar ao entrar na onda */
    death_t = 0;
    grace_t = 45;
    draw_arena();
    hud_dirty = 1;
}

static void spawn_enemy(void)
{
    int i, d;
    struct enemy *e;
    for (i = 0; i < MAX_ENEMIES; i++)
        if (!enemies[i].active)
            break;
    if (i >= MAX_ENEMIES)
        return;
    /* porta aberta aleatoria, longe do jogador se possivel */
    d = rnd() & 7;
    if (door_sealed[d] ||
        iabs(door_cx[d] - player_x) +
        iabs(door_cy[d] - player_y) <= 45)
        d = (d + 3) & 7;
    if (door_sealed[d])
        return;
    e = &enemies[i];
    e->active = 1;
    e->x = door_in_x[d] << 4;
    e->y = door_in_y[d] << 4;
    spawned_total++;
    /* a partir da onda 3, cada terceiro guerreiro e reforcado
     * (miolo verde, 2 acertos) e mais rapido */
    e->kind = (wave >= 3 && spawned_total >= 3 &&
               (spawned_total == 3 || spawned_total == 6 ||
                spawned_total == 9 || spawned_total == 12)) ? 1 : 0;
    e->hp = e->kind ? 2 : 1;
    e->cool = 70 + (rnd() & 63);
    e->spawn_t = 24;            /* materializando na porta */
    e->face = 4;
    e->anim = 0;
    enemies_queue--;
    enemies_alive++;
    hud_dirty = 1;
}

static int angle_to(int dx, int dy)
{
    int ax = iabs(dx), ay = iabs(dy), t, a;
    if ((ay << 2) <= ax)
        t = 0;
    else if (ay + (ay << 1) <= (ax << 1))
        t = 1;
    else if ((ay << 1) <= ax + (ax << 1))
        t = 2;
    else if (ay <= (ax << 2) + ax)
        t = 3;
    else
        t = 4;
    if (dx >= 0)
        a = dy >= 0 ? t : 16 - t;
    else
        a = dy >= 0 ? 8 - t : 8 + t;
    return a & 15;
}

static void kill_enemy(int i, unsigned int pts)
{
    enemies[i].active = 0;
    enemies_alive--;
    kills++;
    add_score(pts);
    sfx_start(3);
    hud_dirty = 1;
}

/* ---------------- discos ---------------- */

/* ricochete nas paredes da arena; retorna 1 se bateu */
static int disc_bounce(int *x, int *y, int *vx, int *vy)
{
    int hit = 0;
    if (*x < (LIM_X0 - 3) << 4) {
        *x = (LIM_X0 - 3) << 4;
        *vx = iabs(*vx);
        hit = 1;
    } else if (*x > (LIM_X1 + 3) << 4) {
        *x = (LIM_X1 + 3) << 4;
        *vx = -iabs(*vx);
        hit = 1;
    }
    if (*y < (LIM_Y0 - 3) << 4) {
        *y = (LIM_Y0 - 3) << 4;
        *vy = iabs(*vy);
        hit = 1;
    } else if (*y > (LIM_Y1 + 3) << 4) {
        *y = (LIM_Y1 + 3) << 4;
        *vy = -iabs(*vy);
        hit = 1;
    }
    return hit;
}

static int near2(int ax, int ay, int bx, int by, int r)
{
    int dx = (ax >> 4) - (bx >> 4);
    int dy = (ay >> 4) - (by >> 4);
    if (dx > r || dx < -r || dy > r || dy < -r)
        return 0;
    return dx * dx + dy * dy <= r * r;
}

/* volta guiada a mao do dono; retorna 1 ao ser apanhado */
static int disc_return(int *x, int *y, int *vx, int *vy,
                       int tx, int ty)
{
    int dx = tx - *x, dy = ty - *y;
    int ang = angle_to(dx >> 4, dy >> 4);
    *vx = dir_x[ang] * 4;
    *vy = dir_y[ang] * 4;
    *x += *vx;
    *y += *vy;
    return near2(*x, *y, tx, ty, 8);
}


static void update_player_disc(void)
{
    int i, s;
    if (disc_state == 0) {
        disc_x = player_x + face_dx[player_face] * 7;
        disc_y = player_y - 1 + face_dy[player_face] * 7;
        return;
    }
    if (disc_state == 2) {              /* voltando a mao */
        if (disc_return(&pd_x, &pd_y, &pd_vx, &pd_vy,
                        px16, py16 - 16))
            disc_state = 0;
    } else {
        for (s = 0; s < 2; s++) {       /* subpassos de 2 px */
            pd_x += pd_vx >> 1;
            pd_y += pd_vy >> 1;
            if (disc_bounce(&pd_x, &pd_y, &pd_vx, &pd_vy)) {
                pd_bounces++;
                bounces++;
                sfx_start(2);
                if (pd_bounces >= 3)
                    disc_state = 2;
                break;
            }
            /* intercepta disco inimigo e acerta guerreiro */
            for (i = 0; i < MAX_ENEMIES; i++) {
                if (ediscs[i].active && ediscs[i].state == 1 &&
                    near2(pd_x, pd_y, ediscs[i].x, ediscs[i].y, 6)) {
                    ediscs[i].state = 2;
                    blocks++;
                    add_score(25);
                    sfx_start(2);
                }
                if (enemies[i].active && enemies[i].spawn_t == 0 &&
                    near2(pd_x, pd_y, enemies[i].x,
                          enemies[i].y, 7)) {
                    if (--enemies[i].hp <= 0)
                        kill_enemy(i, enemies[i].kind ? 200 : 100);
                    else
                        sfx_start(2);
                    disc_state = 2;
                    break;
                }
            }
            if (disc_state != 1)
                break;
        }
        if (disc_state == 1 && --pd_timer <= 0)
            disc_state = 2;
    }
    disc_x = pd_x >> 4;
    disc_y = pd_y >> 4;
}

static void enemy_throw(int i)
{
    struct edisc *d = &ediscs[i];
    int ang = angle_to(player_x - (enemies[i].x >> 4),
                       player_y - (enemies[i].y >> 4));
    int speed = 40 + wave * 3;          /* 1/16 px por passo */
    if (speed > 62)
        speed = 62;
    d->active = 1;
    d->state = 1;
    d->x = enemies[i].x;
    d->y = enemies[i].y - 16;
    d->vx = (dir_x[ang] * speed) >> 4;
    d->vy = (dir_y[ang] * speed) >> 4;
    d->bounces = 0;
    d->timer = 70;
    enemies[i].cool = 95 - wave * 6 + (rnd() & 63);
    if (enemies[i].cool < 45)
        enemies[i].cool = 45;
    sfx_start(1);
}

/* retorna 1 se o jogador foi atingido */
static int update_enemy_discs(void)
{
    int i, j, s, hit_player = 0;
    enemy_discs_active = 0;
    for (i = 0; i < MAX_ENEMIES; i++) {
        struct edisc *d = &ediscs[i];
        if (!d->active)
            continue;
        enemy_discs_active++;
        if (!enemies[i].active) {       /* dono caiu: disco some */
            d->active = 0;
            continue;
        }
        if (d->state == 2) {
            if (disc_return(&d->x, &d->y, &d->vx, &d->vy,
                            enemies[i].x, enemies[i].y - 16))
                d->active = 0;
            continue;
        }
        for (s = 0; s < 2; s++) {
            d->x += d->vx >> 1;
            d->y += d->vy >> 1;
            if (disc_bounce(&d->x, &d->y, &d->vx, &d->vy)) {
                d->bounces++;
                bounces++;
                sfx_start(2);
                if (d->bounces >= 3)
                    d->state = 2;
                break;
            }
            /* fogo amigo: disco inimigo derruba outro guerreiro */
            for (j = 0; j < MAX_ENEMIES; j++) {
                if (j != i && enemies[j].active &&
                    enemies[j].spawn_t == 0 &&
                    near2(d->x, d->y, enemies[j].x,
                          enemies[j].y, 7)) {
                    if (--enemies[j].hp <= 0)
                        kill_enemy(j, 50);
                    d->state = 2;
                    break;
                }
            }
            if (d->state != 1)
                break;
            if (death_t == 0 && grace_t == 0 &&
                near2(d->x, d->y, px16, py16, 7)) {
                if (blocking) {
                    /* bloqueio com o disco na mao: devolve */
                    d->state = 2;
                    blocks++;
                    add_score(25);
                    sfx_start(2);
                } else {
                    d->active = 0;
                    hit_player = 1;
                }
                break;
            }
        }
        if (d->state == 1 && --d->timer <= 0)
            d->state = 2;
    }
    return hit_player;
}

/* ---------------- inimigos ---------------- */

static void update_enemies(void)
{
    int i;
    int speed = 9 + wave;               /* 1/16 px por passo */
    if (speed > 17)
        speed = 17;
    for (i = 0; i < MAX_ENEMIES; i++) {
        struct enemy *e = &enemies[i];
        int dx, dy, dist2, ang, sp;
        if (!e->active)
            continue;
        if (e->spawn_t > 0) {
            e->spawn_t--;
            continue;
        }
        dx = player_x - (e->x >> 4);
        dy = player_y - (e->y >> 4);
        dist2 = iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy);
        ang = angle_to(dx, dy);
        e->face = ang >> 1;
        sp = speed + (e->kind ? 3 : 0);
        if (dist2 > 42) {          /* aproxima ate o alcance */
            e->x += (dir_x[ang] * sp) >> 4;
            e->y += (dir_y[ang] * sp) >> 4;
            e->anim = (frame_no >> 3) & 1;
        }
        CLAMP(e->x, LIM_X0 << 4, LIM_X1 << 4);
        CLAMP(e->y, LIM_Y0 << 4, LIM_Y1 << 4);
        if (phase == 0 && death_t == 0 && !ediscs[i].active &&
            --e->cool <= 0 && dist2 < 105)
            enemy_throw(i);
    }
}

/* ---------------- reconhecedor e saida ---------------- */

static int rec_target_x, rec_target_y;

static void recognizer_pick_door(void)
{
    int i, start = rnd() & 7;
    for (i = 0; i < NDOORS; i++) {
        int d = (start + i) & 7;
        if (!door_sealed[d]) {
            rec_door = d;
            rec_target_x = door_in_x[d] + ((d >> 1) == 2 ? 4 :
                           (d >> 1) == 3 ? -4 : 0);
            rec_target_y = door_in_y[d] + ((d >> 1) == 0 ? 3 :
                           (d >> 1) == 1 ? -2 : 0);
            rec_state = 0;              /* viajando ate a porta */
            return;
        }
    }
}


/* retorna 1 se a arena terminou (saiu ou ficou preso) */
static int update_recognizer(void)
{
    int dx, dy;
    if (!recognizer_active)
        return 0;
    if (rec_timer > 0) {
        rec_timer--;
        return 0;
    }
    if (rec_state == 0) {               /* viaja ate a porta */
        dx = rec_target_x - rec_x;
        dy = rec_target_y - rec_y;
        if (iabs(dx) <= 2 && iabs(dy) <= 2) {
            rec_x = rec_target_x;
            rec_y = rec_target_y;
            rec_state = 1;
            rec_timer = 55 - wave * 3;  /* tempo p/ selar */
            if (rec_timer < 25)
                rec_timer = 25;
        } else {
            rec_x += dx > 2 ? 2 : dx < -2 ? -2 : dx;
            rec_y += dy > 2 ? 2 : dy < -2 ? -2 : dy;
        }
        return 0;
    }
    /* sela a porta */
    door_sealed[rec_door] = 1;
    doors_open--;
    draw_door(rec_door);
    sfx_start(3);
    hud_dirty = 1;
    if (doors_open <= 0)
        return 2;                       /* preso: todas seladas */
    recognizer_pick_door();
    return 0;
}

/* jogador encostou numa porta aberta durante a fase de saida? */
static int player_exiting(void)
{
    int i;
    if (phase != 1)
        return 0;
    for (i = 0; i < NDOORS; i++)
        if (!door_sealed[i] &&
            iabs(player_x - door_in_x[i]) <= 5 &&
            iabs(player_y - door_in_y[i]) <= 5)
            return 1;
    return 0;
}

/* ---------------- passo do jogo ---------------- */

static void player_die(void)
{
    death_t = 50;
    lives--;
    disc_state = 0;
    blocking = 0;
    sfx_start(3);
    hud_dirty = 1;
}

/* um passo de ~1/30 s; retorna 0 quando a partida acaba */
static int game_step(int input)
{
    int dx = 0, dy = 0, fire_down, r;
    if (death_t > 0) {
        if (--death_t == 0) {
            if (lives <= 0)
                return 0;
            px16 = 64 << 4;
            py16 = 104 << 4;
            grace_t = 60;
        }
        return 1;
    }
    if (grace_t > 0)
        grace_t--;

    /* fogo: toque lanca ao soltar; segurar bloqueia */
    fire_down = (input & MOVE_FIRE) != 0;
    blocking = 0;
    if (fire_down) {
        if (fire_held_t < 99)
            fire_held_t++;
        if (disc_state == 0 && fire_held_t > 7)
            blocking = 1;
    } else {
        if (fire_held_t > 0 && fire_held_t <= 7 &&
            disc_state == 0 && phase == 0) {
            int ang = player_face * 2;
            disc_state = 1;
            pd_x = px16 + face_dx[player_face] * 112;
            pd_y = py16 + face_dy[player_face] * 112;
            pd_vx = dir_x[ang] * 4;     /* 4 px/passo */
            pd_vy = dir_y[ang] * 4;
            pd_bounces = 0;
            pd_timer = 55;
            shots_thrown++;
            sfx_start(1);
        }
        fire_held_t = 0;
    }

    /* movimento em 8 direcoes; bloqueando, fica parado */
    if (input & MOVE_LEFT) dx -= 1;
    if (input & MOVE_RIGHT) dx += 1;
    if (input & MOVE_UP) dy -= 1;
    if (input & MOVE_DOWN) dy += 1;
    if ((dx || dy) && !blocking) {
        static const signed char face_of[9] =
            { 5, 4, 3, 6, 0, 2, 7, 0, 1 };
        int sp = (dx && dy) ? 18 : 26; /* 1/16 px/passo */
        player_face = face_of[(dx + 1) * 3 + dy + 1];
        px16 += dx * sp;
        py16 += dy * sp;
        CLAMP(px16, LIM_X0 << 4, LIM_X1 << 4);
        CLAMP(py16, LIM_Y0 << 4, LIM_Y1 << 4);
    }
    player_x = px16 >> 4;
    player_y = py16 >> 4;

    if (phase == 0) {
        if (enemies_queue > 0 &&
            enemies_alive < (wave >= 2 ? 4 : 3) && --spawn_t <= 0) {
            spawn_enemy();
            spawn_t = 55 - wave * 4;
            if (spawn_t < 22)
                spawn_t = 22;
        }
        update_enemies();
        update_player_disc();
        if (update_enemy_discs())
            player_die();
        if (death_t == 0 && enemies_queue == 0 &&
            enemies_alive == 0) {
            int i;
            add_score(250);             /* onda limpa */
            phase = 1;
            for (i = 0; i < MAX_ENEMIES; i++)
                ediscs[i].active = 0;
            enemy_discs_active = 0;
            recognizer_active = 1;
            rec_x = 64;
            rec_y = 40;
            recognizer_pick_door();
            rec_timer = 200 - wave * 15;
            if (rec_timer < 90)
                rec_timer = 90;
            sfx_start(6);
            hud_dirty = 1;
        }
    } else {
        update_player_disc();
        if (player_exiting()) {
            exits++;
            add_score(100 + (unsigned int)doors_open * 50);
            sfx_start(5);
            wave++;
            setup_wave();
            return 1;
        }
        r = update_recognizer();
        if (r == 2) {                   /* preso na arena */
            player_die();
            if (lives > 0) {
                wave++;
                setup_wave();
            }
        }
    }
    return 1;
}

static void draw_sprites(void)
{
    int i;
    struct enemy *e;
    struct under *u;
    /* ordem: reconhecedor, inimigos, discos, jogador */
    if (recognizer_active) {
        under_capture(&under_rec, rec_x, rec_y, 7, 8, 5);
        draw_recognizer(rec_x, rec_y);
    }
    e = enemies;
    u = under_e;
    for (i = 0; i < MAX_ENEMIES; i++, e++, u++) {
        if (!e->active || (e->spawn_t > 0 && (frame_no & 2)))
            continue;                   /* piscando ao entrar */
        under_capture(u, e->x >> 4, e->y >> 4, 7, 8, 5);
        draw_warrior(e->x >> 4, e->y >> 4, C3,
                     e->kind ? C0 : C1, e->anim, e->face);
    }
    for (i = 0; i < MAX_ENEMIES; i++) {
        if (!ediscs[i].active)
            continue;
        under_capture((struct under *)&under_ed[i],
                      ediscs[i].x >> 4, ediscs[i].y >> 4, 3, 3, 3);
        draw_ring(ediscs[i].x >> 4, ediscs[i].y >> 4, C3, C1);
    }
    if (death_t > 0) {
        /* desintegracao: anel expandindo */
        int r = 8 - (death_t >> 3);
        if (r < 2) r = 2;
        under_capture(&under_p, player_x, player_y, 7, 8, 5);
        draw_ring(player_x, player_y, (frame_no & 2) ? C1 : C3, C0);
        plot(player_x - r, player_y, C1);
        plot(player_x + r, player_y, C1);
        plot(player_x, player_y - r, C3);
        plot(player_x, player_y + r, C3);
        return;
    }
    if (!(grace_t > 0 && (frame_no & 2))) {
        under_capture(&under_p, player_x, player_y, 7, 8, 5);
        draw_warrior(player_x, player_y, C1, C0,
                     (frame_no >> 3) & 1, player_face);
    }
    if (death_t == 0) {
        /* disco na mao (a frente ao bloquear) ou em voo */
        int hx = disc_state == 0 ?
            player_x + face_dx[player_face] * 7 : disc_x;
        int hy = disc_state == 0 ?
            player_y - 1 + face_dy[player_face] * 7 : disc_y;
        under_capture((struct under *)&under_pd, hx, hy, 3, 3, 3);
        draw_ring(hx, hy, C1, C0);
    }
}

static void play_game(void)
{
    unsigned int last_ticks = ticks;
    int tick_acc = 0;
    wave = 1;
    lives = 3;
    score = 0;
    kills = blocks = exits = shots_thrown = bounces = 0;
    add_score(0);
    setup_wave();
    game_state = 1;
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
        erase_all_sprites();
        for (step = 0; step < dt; step++) {
            if (!game_step(input)) {
                alive = 0;
                break;
            }
        }
        draw_sprites();
        if (hud_dirty)
            draw_hud();
        sfx_tick(dt, death_t > 0);
        if (!alive)
            return;
        frame_wait();
    }
}

/* ---------------- titulo e fim ---------------- */


/* espera o fogo piscando um aviso; retorna 1 se foi o joystick */
static int wait_fire(int y, const char *s, unsigned char c,
                     unsigned char bg)
{
    int input, prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            sound_off();
            return input_fire_joy && !input_fire_key;
        }
        prev = input;
        sfx_tick(1, 0);
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(14, y, 100, 7, bg);
            if ((frame_no >> 4) & 1)
                draw_text_c(y, s, c, 1);
        }
    }
}

static void draw_title(void)
{
    int i;
    game_state = 0;
    phase = 0;
    z80_outp(0x80, 0x98);               /* CG6 CSS=0 */
    clear_screen(C2);
    rect_fast(0, 0, SCR_W, 3, C0);
    rect_fast(0, 189, SCR_W, 3, C0);
    {
        static const struct { unsigned char y, c, scale;
                              const char *s; } lines[] = {
            {10,C1,4,"TRON"},{36,C3,2,"DEADLY DISCS"},
            {54,C0,1,"MC-1000"},
            {112,C1,1,"TOQUE LANCA SEGURA BLOQUEIA"},
            {122,C0,1,"LIMPE A ONDA E SAIA PELA PORTA"},
            {176,C1,1,"MARCELO COELHO SILVA"}
        };
        for (i = 0; i < 6; i++)
            draw_text_c(lines[i].y, lines[i].s, lines[i].c,
                        lines[i].scale);
    }
    /* cena original: guerreiro amarelo x vermelho, discos no ar
     * e o reconhecedor embaixo */
    (void)i;
    draw_warrior(34, 88, C1, C0, 0, 0);
    draw_ring(52, 80, C1, C0);
    draw_ring(76, 96, C3, C1);
    draw_warrior(94, 88, C3, C1, 1, 4);
    draw_recognizer(64, 156);
}

static void title_screen(void)
{
    draw_title();
    control_joystick_mode =
        wait_fire(134, "M TECLADO - FOGO JOYSTICK", C1, C2);
    rng_state ^= (unsigned int)ticks;
}

static void game_over_screen(void)
{
    game_state = 2;
    erase_all_sprites();
    sfx_start(6);
    rect_fast(14, 52, 100, 88, C2);
    rect_fast(14, 52, 100, 1, C0);
    rect_fast(14, 139, 100, 1, C0);
    rect_fast(14, 52, 1, 88, C0);
    rect_fast(113, 52, 1, 88, C0);
    draw_text_c(66, "FIM DE JOGO", C3, 2);
    draw_text(34, 88, "PONTOS", C1, 1);
    draw_num(60, 88, score, 6, C1);
    draw_text(34, 98, "ONDA", C0, 1);
    draw_num(54, 98, (unsigned int)wave, 2, C0);
    draw_hud();
    wait_fire(118, "FOGO VOLTA", C1, C2);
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
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    static const unsigned char init[][2] = {
        {0x04,0x01},{0x05,0x01},{0x06,0x00},{0x20,0xC9},
        {0x23,0x00},{0x24,0x00},{0x25,0xFF},{0x30,0xC9},
        {0x39,0x00},{0x42,0x00},{0x4B,0x00},{0x5E,0x00}
    };
    int i;
    memset((void *)page, 0xFF, 256);    /* servicos desligados */
    for (i = 0; i < 12; i++)
        page[init[i][0]] = init[i][1];
    *MC_RCRDPT = 0x010B;
    memset((void *)MC_RECORD, 0, 16);
    memset((void *)MC_KEY0, 0xFF, 4);
    *MC_DSNAM = 0x8000;
    *MC_DENAM = 0x8200;
}

int main(void)
{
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
        game_over_screen();
    }
    return 0;
}

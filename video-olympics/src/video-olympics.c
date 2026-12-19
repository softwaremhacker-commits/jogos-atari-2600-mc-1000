/*
 * VIDEO OLYMPICS MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na coletanea de Pong do lancamento do
 * Atari 2600 (Video Olympics, conjunto MC 1000 Software):
 * menu com tenis, hoquei, parede, basquete e volei contra a
 * IA, efeito pelo ponto de contato na raquete, placar ate 21
 * e IA que acelera. Nenhum codigo, grafico ou som do cartucho
 * original foi copiado; desenhos e sons sao originais. O
 * original e para 2-4 jogadores; aqui e 1 jogador contra a IA
 * (declarado no README).
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * (Freeway/Ice Hockey MC-1000): modo de jogo (gaming mode,
 * TLOAD, pagina 0x0100 reinicializada, placar espelhado, IRQ
 * da ROM nao encadeada, IRQ propria de 368 Hz, dt compensado),
 * desenho incremental com save-under, matriz direta pelo
 * AY-3-8910 (reg7 reescrito a cada varredura) e modo de
 * entrada por quem comeca (fogo = joystick, M/espaco =
 * teclado; Q e o "baixo" do joystick 1).
 *
 * VIDEO: CG6 do MC6847, 128x192, 4 cores, VRAM em 0x8000,
 * porta 0x80 = 0x9A (CSS=1: buff/ciano/magenta/laranja).
 * Quadra buff, voce ciano, IA magenta, linhas/rede/aros/bola
 * laranja. CG6 e nao RG6 porque as formas deste jogo sao
 * simples (raquetes e bola) e nao ganham com 256 px; o que
 * importa e distinguir voce, a IA, a bola e as marcacoes por
 * cor, o que o RG6 (2 cores) nao faz. Custo declarado: metade
 * da resolucao horizontal.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

/* cores CG6 CSS=1: 0 buff (quadra) 1 ciano (voce)
 *                  2 magenta (IA) 3 laranja (linhas/bola) */
#define C_BG  0
#define C_YOU 1
#define C_AI  2
#define C_ORG 3

#define SCR_W 128
#define SCR_H 192

/* quadra */
#define COURT_L 6
#define COURT_R 121
#define COURT_T 20
#define COURT_B 187
#define CENTER_X 64
#define CENTER_Y 103
#define PAD_H 24            /* tenis/hoquei/parede */
#define PAD_H2 16           /* basquete/volei (raquete 2D) */
#define WIN_SCORE 21

#define MODE_TENNIS 0
#define MODE_HOCKEY 1
#define MODE_WALL   2
#define MODE_BASKET 3
#define MODE_VOLLEY 4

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
static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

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

/* buffer folgado: placar de ate 6 digitos sem escrever fora */
static void draw_num(int x, int y, int value, int digits,
                     unsigned char c)
{
    char buf[8];
    int i;
    if (value < 0) value = 0;
    if (digits < 1) digits = 1;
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
 * Canal A: efeitos. Mixer 0x5C: IOA saida, IOB entrada, tons
 * A/B ligados, tom C desligado, ruido so no C; a varredura da
 * matriz reescreve o mesmo valor. Sons originais. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 raquete 2 parede 3 ponto 4 ponto IA
                           5 selecao 6 vitoria 7 derrota 8 aro */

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
    static const unsigned char dur[9] = {
        0, 5, 5, 40, 35, 6, 60, 45, 12
    };
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static void sfx_tick(int dt)
{
    static const int base[9] = {
        0, 180, 320, 0, 0, 160, 0, 740, 90
    };
    int noise = 0;
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else {
            int period = base[sfx_kind];
            if (sfx_kind == 3)
                period = sfx_frames > 20 ? 128 : 96;
            else if (sfx_kind == 4)
                period = sfx_frames > 18 ? 300 : 380;
            else if (sfx_kind == 6) {
                static const int notes[8] = {
                    255, 191, 152, 127, 95, 76, 64, 57
                };
                period = notes[(60 - sfx_frames) >> 3];
            } else if (sfx_kind == 7)
                period = 740 - sfx_frames * 6;
            ay_tone(0, period, 10);
            if (sfx_kind == 3)
                noise = 6;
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
static unsigned char raw_y1, raw_y0, raw_y7;

static int read_input(void)
{
    int input = 0;
    unsigned char y1 = scan_line(0xFD);
    raw_y1 = y1;
    if (y1 & 0x02) input |= MOVE_UP;      /* joystick sobe ou I */
    if (y1 & 0x04)                        /* Q = desce do joystick */
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;    /* A */
    if (y1 & 0x08) input |= MOVE_LEFT;    /* joystick esq ou Y */
    if (y1 & 0x10) input |= MOVE_RIGHT;   /* joystick dir ou 1 */
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou 9 */
    raw_y7 = scan_line(0x7F);
    if (raw_y7 & 0x02) input |= MOVE_LEFT;     /* O */
    raw_y0 = scan_line(0xFE);
    if (raw_y0 & 0x04) input |= MOVE_RIGHT;    /* P */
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
 * por passo de ~1/30 s). Raquetes: 0 voce (esquerda),
 * 1 IA (direita; nao existe na modalidade parede). */
struct padst { int x, y, vx, vy; };
struct padst pad[2];
struct ballst { int x, y, vx, vy; };
struct ballst ball;

int game_state;         /* 0 titulo/menu, 1 partida, 2 fim */
int mode;               /* modalidade 0..4 */
int phase;              /* 0 saque, 1 jogo, 2 ponto */
int score_p, score_e;
int rally;              /* rebatidas no ponto atual */
int ball_x, ball_y;     /* espelhos em px */
int player_x, player_y;
int ai_x, ai_y;
int target_y;           /* alvo movel da parede */
int stats[6];
#define hits_p stats[0]
#define hits_e stats[1]
#define wall_hits stats[2]
#define baskets stats[3]
#define volley_pts stats[4]
#define serves stats[5]
int difficulty, wins;   /* sobe a cada partida vencida */

static int phase_t;
static int server;              /* quem saca / recebe o saque */
static int ai_err;              /* erro de mira da IA no ponto */
static int ai_t, frame_no;
static int hud_dirty, need_court, msg_kind, msg_drawn;
static int target_dir, target_drawn_y;
static unsigned int rng_state;

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 = (unsigned char)score_p;
    *(volatile unsigned char *)0x0124 = (unsigned char)score_e;
}

static int gravity_mode(void)
{
    return mode == MODE_BASKET || mode == MODE_VOLLEY;
}

static int pad_h(void)
{
    return gravity_mode() ? PAD_H2 : PAD_H;
}

static const char *mode_names[5] = {
    "TENIS", "HOQUEI", "PAREDE", "BASQUETE", "VOLEI"
};

/* ---------------- desenho: quadra, HUD, entidades ---------------- */

static void draw_hud(void)
{
    rect_fast(0, 0, SCR_W, 16, C_BG);
    draw_text(2, 5, "VOCE", C_YOU, 1);
    draw_num(20, 5, score_p, 2, C_YOU);
    draw_text_c(5, mode_names[mode], C_ORG, 1);
    draw_text(mode == MODE_WALL ? 92 : 98, 5,
              mode == MODE_WALL ? "PAREDE" : "IA", C_AI, 1);
    draw_num(120, 5, score_e, 2, C_AI);
    hud_dirty = 0;
}

static void draw_court(void)
{
    int i;
    clear_screen(C_BG);
    draw_hud();
    /* moldura */
    rect_fast(COURT_L - 2, COURT_T - 2, 116, 2, C_ORG);
    rect_fast(COURT_L - 2, COURT_B + 1, 116, 2, C_ORG);
    if (mode == MODE_TENNIS) {
        for (i = COURT_T + 4; i < COURT_B - 4; i += 8)
            rect_fast(CENTER_X - 1, i, 2, 4, C_ORG);
    } else if (mode == MODE_HOCKEY) {
        /* paredes laterais com boca de gol no centro */
        rect_fast(2, COURT_T, 3, 62, C_ORG);
        rect_fast(2, 126, 3, 62, C_ORG);
        rect_fast(123, COURT_T, 3, 62, C_ORG);
        rect_fast(123, 126, 3, 62, C_ORG);
        rect_fast(0, 82, 6, 2, C_YOU);      /* traves */
        rect_fast(0, 124, 6, 2, C_YOU);
        rect_fast(122, 82, 6, 2, C_AI);
        rect_fast(122, 124, 6, 2, C_AI);
        for (i = COURT_T + 4; i < COURT_B - 4; i += 8)
            rect_fast(CENTER_X - 1, i, 2, 4, C_ORG);
        rect_fast(24, 78, 2, 52, C_YOU);    /* areas */
        rect_fast(102, 78, 2, 52, C_AI);
    } else if (mode == MODE_WALL) {
        rect_fast(116, COURT_T, 6, COURT_B - COURT_T + 1, C_AI);
        for (i = COURT_T + 6; i < COURT_B - 4; i += 12)
            rect_fast(117, i, 4, 2, C_BG);  /* tijolos */
        target_drawn_y = -1;
    } else if (mode == MODE_BASKET) {
        /* tabelas e aros: abertura entre as pontas do aro */
        rect_fast(8, 28, 3, 24, C_YOU);     /* sua tabela */
        rect_fast(117, 28, 3, 24, C_AI);    /* tabela da IA */
        rect_fast(11, 44, 4, 2, C_ORG);     /* aro esquerdo */
        rect_fast(21, 44, 4, 2, C_ORG);
        rect_fast(103, 44, 4, 2, C_ORG);    /* aro direito */
        rect_fast(113, 44, 4, 2, C_ORG);
        for (i = 0; i < 4; i++) {           /* redezinha */
            plot(16 + i * 2, 48 + i, C_ORG);
            plot(22 - i * 2, 48 + i, C_ORG);
            plot(108 + i * 2, 48 + i, C_ORG);
            plot(114 - i * 2, 48 + i, C_ORG);
        }
        for (i = COURT_T + 4; i < COURT_B - 4; i += 8)
            rect_fast(CENTER_X - 1, i, 2, 4, C_ORG);
    } else {                                /* volei */
        rect_fast(62, 108, 4, COURT_B - 108 + 1, C_ORG);
        for (i = 112; i < COURT_B - 4; i += 6) {
            rect_fast(62, i, 4, 1, C_BG);   /* malha da rede */
        }
        rect_fast(60, 106, 8, 3, C_ORG);    /* topo da rede */
        rect_fast(30, COURT_B - 2, 68, 1, C_ORG);
    }
}

/* save-under: captura o fundo antes de desenhar, restaura ao
 * apagar (sem piscada). Caixa de 5 bytes de largura.
 * struct under: bx,y,h,drawn (int), data[5*34] */
struct under {
    int bx, y, h, drawn;
    unsigned char data[5 * 34];
};
static struct under under_pad[2];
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
    under_restore(&under_pad[1]);
    under_restore(&under_pad[0]);
}

static void draw_entities(void)
{
    int h = pad_h();
    int i;
    if (mode == MODE_WALL) {
        /* alvo movel na parede: apaga o velho, desenha o novo */
        if (target_drawn_y >= 0 && target_drawn_y != target_y)
            rect_fast(116, target_drawn_y, 6, 18, C_AI);
        rect_fast(116, target_y, 6, 18, C_ORG);
        rect_fast(118, target_y + 7, 2, 4, C_BG);
        target_drawn_y = target_y;
    }
    for (i = 0; i < 2; i++) {
        if (mode == MODE_WALL && i == 1)
            continue;
        under_capture(&under_pad[i], pad[i].x >> 4, pad[i].y >> 4,
                      4, h / 2 + 2, h / 2 + 2);
    }
    under_capture(&under_ball, ball.x >> 4, ball.y >> 4, 3, 3, 3);
    for (i = 0; i < 2; i++) {
        int cx, cy;
        if (mode == MODE_WALL && i == 1)
            continue;
        cx = pad[i].x >> 4;
        cy = pad[i].y >> 4;
        /* raquete com cabeca: barra + miolo claro */
        rect_fast(cx - 2, cy - h / 2, 4, h,
                  i == 0 ? C_YOU : C_AI);
        rect_fast(cx - 1, cy - h / 2 + 2, 2, h - 4, C_BG);
        rect_fast(cx - 2, cy - 1, 4, 2,
                  i == 0 ? C_YOU : C_AI);
    }
    /* bola laranja com miolo magenta */
    rect_fast((ball.x >> 4) - 1, (ball.y >> 4) - 1, 3, 3, C_ORG);
    plot(ball.x >> 4, ball.y >> 4, C_AI);
}

static void draw_msg(void)
{
    static const char *msgs[4] = { "", "SAQUE", "PONTO!", "PONTO IA" };
    static const unsigned char cols[4] = { 0, C_ORG, C_YOU, C_AI };
    if (mode == MODE_WALL && msg_kind == 3) {
        panel(24, 92, 80, 18, C_BG, C_AI);
        draw_text_c(97, "ERROU!", C_AI, 2);
        return;
    }
    panel(24, 92, 80, 18, C_BG, cols[msg_kind]);
    draw_text_c(97, msgs[msg_kind], cols[msg_kind],
                msg_kind == 1 ? 1 : 2);
}

/* ---------------- mecanica ---------------- */

static void update_mirrors(void)
{
    ball_x = ball.x >> 4;
    ball_y = ball.y >> 4;
    player_x = pad[0].x >> 4;
    player_y = pad[0].y >> 4;
    ai_x = pad[1].x >> 4;
    ai_y = pad[1].y >> 4;
}

static void serve_setup(int first)
{
    int h = pad_h();
    pad[0].x = (gravity_mode() ? 32 : 14) << 4;
    pad[1].x = (gravity_mode() ? 96 : 114) << 4;
    pad[0].y = pad[1].y =
        (gravity_mode() ? 150 : CENTER_Y) << 4;
    pad[0].vx = pad[0].vy = pad[1].vx = pad[1].vy = 0;
    if (mode == MODE_WALL) {
        ball.x = 40 << 4;
        ball.y = CENTER_Y << 4;
    } else if (mode == MODE_BASKET) {
        ball.x = CENTER_X << 4;
        ball.y = 60 << 4;
    } else if (mode == MODE_VOLLEY) {
        ball.x = (server > 0 ? 32 : 96) << 4;
        ball.y = 70 << 4;
    } else {
        ball.x = CENTER_X << 4;
        ball.y = CENTER_Y << 4;
    }
    ball.vx = ball.vy = 0;
    (void)h;
    rally = 0;
    ai_err = 0;
    phase = 0;
    phase_t = 40;
    msg_kind = first ? 1 : 0;
    update_mirrors();
}

static void launch_serve(void)
{
    int dir = server;           /* +1: bola vai p/ a direita */
    serves++;
    if (mode == MODE_WALL) {
        ball.vx = 42;
        ball.vy = (int)(rnd() & 31) - 16;
    } else if (mode == MODE_BASKET) {
        ball.vx = 18 * dir;
        ball.vy = -30;
    } else if (mode == MODE_VOLLEY) {
        ball.vx = 26 * dir;
        ball.vy = -62;
    } else {
        ball.vx = 38 * dir;
        ball.vy = (int)(rnd() & 31) - 16;
    }
    phase = 1;
    msg_kind = 0;
}

/* ponto: quem sofreu recebe o proximo saque */
static void point_scored(int player_point, int points)
{
    if (player_point) {
        score_p += points;
        server = 1;             /* saque vai p/ a IA */
        msg_kind = 2;
        sfx_start(3);
    } else {
        score_e += points;
        server = -1;
        msg_kind = 3;
        sfx_start(4);
    }
    if (mode == MODE_VOLLEY)
        volley_pts++;
    mirror_score();
    hud_dirty = 1;
    phase = 2;
    phase_t = 55;
}

static int match_over(void)
{
    return score_p >= WIN_SCORE || score_e >= WIN_SCORE;
}

static void move_pad(int i, int dx, int dy)
{
    int h = pad_h();
    int nx = pad[i].x + dx;
    int ny = pad[i].y + dy;
    int xlo, xhi;
    if (gravity_mode()) {
        xlo = i == 0 ? 14 : 72;
        xhi = i == 0 ? 56 : 114;
    } else {
        xlo = xhi = i == 0 ? 14 : 114;
    }
    nx = clampi(nx, xlo << 4, xhi << 4);
    ny = clampi(ny, (COURT_T + h / 2) << 4,
                (COURT_B - h / 2) << 4);
    pad[i].vx = nx - pad[i].x;
    pad[i].vy = ny - pad[i].y;
    pad[i].x = nx;
    pad[i].y = ny;
}

static void player_step(int input)
{
    int dx = 0, dy = 0;
    if (input & MOVE_UP)    dy = -54;
    if (input & MOVE_DOWN)  dy = 54;
    if (gravity_mode()) {
        if (input & MOVE_LEFT)  dx = -46;
        if (input & MOVE_RIGHT) dx = 46;
    }
    move_pad(0, dx, dy);
}

static int ai_speed(void)
{
    int spd = 32 + difficulty * 3 + (score_p + score_e) / 2;
    if (gravity_mode())
        spd -= 2;
    if (spd > 54)
        spd = 54;
    return spd;
}

static void ai_step(void)
{
    int tx, ty, spd;
    if (mode == MODE_WALL)
        return;
    spd = ai_speed();
    if (phase == 0) {                   /* saque: volta p/ a base */
        tx = gravity_mode() ? 96 : 114;
        ty = gravity_mode() ? 150 : CENTER_Y;
    } else if (gravity_mode()) {
        if (ball_x > 58) {
            tx = ball_x + (ball.vx >> 3);
            ty = clampi(ball_y + 10, 92, 172);
        } else {
            tx = 96;
            ty = 150;
        }
    } else {
        tx = 114;
        if (ball.vx > 0)
            ty = ball_y + ai_err;
        else
            ty = CENTER_Y;
    }
    move_pad(1,
             clampi((tx << 4) - pad[1].x, -spd, spd),
             clampi((ty << 4) - pad[1].y, -spd, spd));
}

static int hit_cd;

static void paddle_hit(int i)
{
    int offset = ball_y - (pad[i].y >> 4);
    int dir = i == 0 ? 1 : -1;
    rally++;
    if (i == 0) {
        hits_p++;
        /* novo erro de mira da IA, menor com a dificuldade */
        ai_err = (int)(rnd() % (unsigned int)(21 - difficulty * 2))
                 - (10 - difficulty);
    } else
        hits_e++;
    hit_cd = 6;
    sfx_start(1);
    if (gravity_mode()) {
        ball.vy = mode == MODE_BASKET ? -84 : -80;
        ball.vx = clampi(offset * 5 + (pad[i].vx >> 1), -52, 52);
        if (mode == MODE_VOLLEY) {
            /* garante a travessia da rede */
            if (dir > 0 && ball.vx < 14)
                ball.vx = 14;
            if (dir < 0 && ball.vx > -14)
                ball.vx = -14;
        }
        ball.y = pad[i].y - (pad_h() / 2 + 3) * 16;
    } else {
        int speed = iabs(ball.vx) + 2;
        if (speed > 80)
            speed = 80;
        ball.vx = dir * speed;
        /* efeito: ponto de contato + movimento da raquete */
        ball.vy = clampi(offset * 4 + (pad[i].vy >> 1), -56, 56);
        ball.x = pad[i].x + dir * 5 * 16;
    }
}

static void ball_step(void)
{
    int s, i;
    if (hit_cd > 0)
        hit_cd--;
    if (gravity_mode()) {
        ball.vy += 3;
        if (ball.vy > 84)
            ball.vy = 84;
    }
    for (s = 0; s < 2; s++) {
        int prev_y = ball.y >> 4;
        if (phase != 1)
            return;
        ball.x += ball.vx >> 1;
        ball.y += ball.vy >> 1;
        update_mirrors();
        /* teto e chao */
        if (ball_y <= COURT_T + 2) {
            ball.y = (COURT_T + 3) << 4;
            ball.vy = gravity_mode() ? iabs(ball.vy) >> 1
                                     : iabs(ball.vy);
            if (!gravity_mode())
                sfx_start(2);
        }
        if (ball_y >= COURT_B - 1) {
            if (mode == MODE_VOLLEY) {
                point_scored(ball_x >= CENTER_X, 1);
                return;
            }
            ball.y = (COURT_B - 2) << 4;
            if (mode == MODE_BASKET) {
                ball.vy = -(iabs(ball.vy) * 3 >> 2);
                if (ball.vy > -36)
                    ball.vy = -36;
                ball.vx = ball.vx * 3 >> 2;
            } else {
                ball.vy = -iabs(ball.vy);
                sfx_start(2);
            }
        }
        /* laterais por modalidade */
        if (mode == MODE_TENNIS) {
            if (ball_x < COURT_L - 2) {
                point_scored(0, 1);
                return;
            }
            if (ball_x > COURT_R + 2) {
                point_scored(1, 1);
                return;
            }
        } else if (mode == MODE_HOCKEY) {
            int mouth = ball_y >= 84 && ball_y <= 122;
            if (!mouth && ball.vx < 0 && ball_x <= 7) {
                ball.x = 8 << 4;
                ball.vx = iabs(ball.vx);
                sfx_start(2);
            }
            if (!mouth && ball.vx > 0 && ball_x >= 120) {
                ball.x = 119 << 4;
                ball.vx = -iabs(ball.vx);
                sfx_start(2);
            }
            if (ball_x < 2) {
                point_scored(0, 1);
                return;
            }
            if (ball_x > 125) {
                point_scored(1, 1);
                return;
            }
        } else if (mode == MODE_WALL) {
            if (ball_x < COURT_L - 2) {
                point_scored(0, 1);
                return;
            }
            if (ball.vx > 0 && ball_x >= 113) {
                int on_target =
                    iabs(ball_y - (target_y + 9)) <= 9;
                int speed = iabs(ball.vx) + 2;
                ball.x = 112 << 4;
                if (speed > 78)
                    speed = 78;
                ball.vx = -speed;
                wall_hits++;
                score_p += on_target ? 2 : 1;
                mirror_score();
                hud_dirty = 1;
                sfx_start(on_target ? 3 : 2);
                if (match_over()) {
                    phase = 2;
                    phase_t = 55;
                    msg_kind = 2;
                    return;
                }
            }
        } else {                /* basquete/volei: paredes */
            if (ball_x <= COURT_L + 2 && ball.vx < 0) {
                ball.x = (COURT_L + 3) << 4;
                ball.vx = iabs(ball.vx);
            }
            if (ball_x >= COURT_R - 2 && ball.vx > 0) {
                ball.x = (COURT_R - 3) << 4;
                ball.vx = -iabs(ball.vx);
            }
        }
        if (mode == MODE_VOLLEY) {
            /* rede: x 62..65, topo em 106 */
            if (ball_x >= 59 && ball_x <= 68 && ball_y > 104) {
                if (ball.vx > 0) {
                    ball.x = 58 << 4;
                    ball.vx = -(ball.vx * 3 >> 2);
                } else if (ball.vx < 0) {
                    ball.x = 69 << 4;
                    ball.vx = -(ball.vx * 3 >> 2);
                }
                sfx_start(2);
            }
        }
        if (mode == MODE_BASKET) {
            /* cesta: cai pela abertura do aro, vale 2 */
            if (ball.vy > 0 && prev_y < 44 && ball_y >= 44) {
                if (ball_x >= 107 && ball_x <= 112) {
                    baskets++;
                    point_scored(1, 2);
                    return;
                }
                if (ball_x >= 15 && ball_x <= 20) {
                    baskets++;
                    point_scored(0, 2);
                    return;
                }
            }
            /* tabelas */
            if (ball_y >= 28 && ball_y <= 52) {
                if (ball_x <= 12 && ball.vx < 0) {
                    ball.x = 13 << 4;
                    ball.vx = iabs(ball.vx);
                    sfx_start(8);
                }
                if (ball_x >= 115 && ball.vx > 0) {
                    ball.x = 114 << 4;
                    ball.vx = -iabs(ball.vx);
                    sfx_start(8);
                }
            }
            /* pontas dos aros */
            if (ball.vy > 0 && prev_y < 44 && ball_y >= 44) {
                if ((ball_x >= 11 && ball_x <= 14) ||
                    (ball_x >= 21 && ball_x <= 24) ||
                    (ball_x >= 103 && ball_x <= 106) ||
                    (ball_x >= 113 && ball_x <= 116)) {
                    ball.y = 42 << 4;
                    ball.vy = -(iabs(ball.vy) >> 1) - 12;
                    sfx_start(8);
                }
            }
        }
        /* raquetes */
        if (hit_cd == 0) {
            for (i = 0; i < 2; i++) {
                int px, py;
                if (mode == MODE_WALL && i == 1)
                    continue;
                px = pad[i].x >> 4;
                py = pad[i].y >> 4;
                if (iabs(ball_x - px) > 4)
                    continue;
                if (iabs(ball_y - py) > pad_h() / 2 + 2)
                    continue;
                if (gravity_mode()) {
                    if (ball.vy > 0 && ball_y <= py + 4)
                        paddle_hit(i);
                    else {
                        ball.vx = ball_x < px ? -iabs(ball.vx) - 8
                                              : iabs(ball.vx) + 8;
                        hit_cd = 6;
                        sfx_start(1);
                    }
                } else {
                    if (i == 0 && ball.vx < 0)
                        paddle_hit(i);
                    else if (i == 1 && ball.vx > 0)
                        paddle_hit(i);
                }
                break;
            }
        }
        update_mirrors();
    }
}

/* um passo de ~1/30 s; retorna 0 quando a partida acaba */
static int match_step(int input)
{
    if (phase == 0) {                   /* saque */
        player_step(input);
        ai_step();
        update_mirrors();
        if (--phase_t <= 0)
            launch_serve();
        return 1;
    }
    if (phase == 2) {                   /* ponto */
        if (--phase_t <= 0) {
            if (match_over())
                return 0;
            serve_setup(0);
        }
        return 1;
    }
    player_step(input);
    ai_step();
    if (mode == MODE_WALL && (frame_no & 1) == 0) {
        target_y += target_dir;
        if (target_y < 28 || target_y > 160)
            target_dir = -target_dir;
        target_y = clampi(target_y, 28, 160);
    }
    ball_step();
    update_mirrors();
    return 1;
}

static void setup_match(void)
{
    z80_outp(0x80, 0x9A);               /* CG6 CSS=1 */
    score_p = 0;
    score_e = 0;
    memset(stats, 0, sizeof stats);
    server = 1;
    hit_cd = 0;
    target_y = 94;
    target_dir = 1;
    memset(under_pad, 0, sizeof under_pad);
    memset(&under_ball, 0, sizeof under_ball);
    mirror_score();
    serve_setup(1);
    draw_court();
    draw_entities();
    draw_msg();
    msg_drawn = msg_kind;
    need_court = 0;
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
        /* passos antes de apagar: apagar e redesenhar ficam
         * colados, sem a tela apagada durante a fisica */
        for (step = 0; step < dt; step++) {
            if (!match_step(input)) {
                alive = 0;
                break;
            }
        }
        erase_entities();
        if (msg_kind == 0 && msg_drawn != 0)
            need_court = 1;
        if (need_court) {
            draw_court();
            need_court = 0;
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

/* ---------------- titulo, menu e fim de partida ---------------- */

static void draw_menu(void)
{
    int i;
    rect_fast(24, 78, 80, 62, C_BG);
    for (i = 0; i < 5; i++) {
        int y = 80 + i * 12;
        if (i == mode) {
            panel(28, y - 2, 72, 11, C_BG, C_ORG);
            draw_text(34, y, ">", C_ORG, 1);
            draw_text(42, y, mode_names[i], C_YOU, 1);
        } else
            draw_text(42, y, mode_names[i], C_AI, 1);
    }
}

static void draw_title(void)
{
    game_state = 0;
    z80_outp(0x80, 0x9A);               /* CG6 CSS=1 */
    clear_screen(C_BG);
    rect_fast(0, 0, SCR_W, 3, C_ORG);
    rect_fast(0, 189, SCR_W, 3, C_ORG);
    draw_text_c(8, "VIDEO", C_AI, 3);
    draw_text_c(28, "OLYMPICS", C_YOU, 3);
    draw_text_c(52, "CINCO ESPORTES DE RAQUETE", C_ORG, 1);
    /* cena: raquetes e bola */
    rect_fast(14, 60, 4, 14, C_YOU);
    rect_fast(110, 60, 4, 14, C_AI);
    rect_fast(62, 65, 3, 3, C_ORG);
    plot(63, 66, C_AI);
    draw_menu();
    draw_text_c(146, "O/P OU LADOS ESCOLHEM", C_ORG, 1);
    draw_text_c(156, "ATE 21 PONTOS", C_ORG, 1);
    draw_text_c(178, "MARCELO COELHO SILVA", C_ORG, 1);
}

static void title_screen(void)
{
    int input, prev_fire = 1, prev_nav = 0;
    draw_title();
    for (;;) {
        int nav = 0;
        input = read_input();
        /* navegacao sem usar Q (ambiguo entre teclado/joystick):
         * proxima: P, lado direito do joystick ou A;
         * anterior: O, lado esquerdo do joystick ou I */
        if (raw_y0 & 0x04) nav = 1;
        if (raw_y1 & 0x10) nav = 1;
        if (raw_y1 & 0x01) nav = 1;
        if (raw_y7 & 0x02) nav = -1;
        if (raw_y1 & 0x08) nav = -1;
        if (raw_y1 & 0x02) nav = -1;
        if (nav != 0 && prev_nav == 0) {
            mode = (mode + nav + 5) % 5;
            draw_menu();
            sfx_start(5);
        }
        prev_nav = nav;
        if ((input & MOVE_FIRE) && !prev_fire) {
            control_joystick_mode =
                input_fire_joy && !input_fire_key;
            rng_state ^= (unsigned int)ticks;
            sound_off();
            return;
        }
        prev_fire = (input & MOVE_FIRE) != 0;
        sfx_tick(1);
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(9, 166, 110, 7, C_BG);
            if ((frame_no >> 4) & 1)
                draw_text_c(166, "M TECLADO - FOGO JOYSTICK",
                            C_ORG, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev_fire = 1;
    game_state = 2;
    erase_entities();
    if (score_p > score_e) {
        wins++;
        difficulty = wins > 5 ? 5 : wins;
        sfx_start(6);
    } else
        sfx_start(7);
    panel(14, 52, 100, 88, C_BG, C_ORG);
    if (score_p > score_e)
        draw_text_c(58, "VOCE VENCEU!", C_YOU, 2);
    else
        draw_text_c(58, "IA VENCEU", C_AI, 2);
    draw_text_c(80, mode_names[mode], C_ORG, 1);
    draw_text(34, 92, "VOCE", C_YOU, 1);
    draw_num(52, 92, score_p, 2, C_YOU);
    draw_text(72, 92, "IA", C_AI, 1);
    draw_num(82, 92, score_e, 2, C_AI);
    if (score_p > score_e) {
        draw_text_c(108, "IA MAIS DIFICIL", C_AI, 1);
        draw_text(40, 118, "NIVEL", C_ORG, 1);
        draw_num(62, 118, difficulty + 1, 1, C_AI);
    }
    draw_hud();
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !prev_fire) {
            sound_off();
            return;
        }
        prev_fire = (input & MOVE_FIRE) != 0;
        sfx_tick(1);
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(24, 128, 80, 7, C_BG);
            if ((frame_no >> 4) & 1)
                draw_text_c(128, "FOGO VOLTA", C_ORG, 1);
        }
    }
}

/* ---------------- modo de jogo e partida ---------------- */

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
    memset((void *)0x010B, 0, 16);      /* MC_RECORD */
    for (i = 0; i < 17; i++)
        page[init_tab[i][0]] = init_tab[i][1];
}

int main(void)
{
    rng_state = 0xACE1;
    mode = MODE_TENNIS;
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

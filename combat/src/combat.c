/*
 * COMBAT MC-1000 - conversao homebrew para o CCE MC-1000
 * -------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica de duelo de veiculos (Combat,
 * Atari 2600, no 29 do catalogo Top 100 do conjunto MC 1000
 * Software): tanques em labirintos com tiros que ricocheteiam e
 * avioes (biplano e jato) com inercia, em partidas por tempo.
 * Nenhum codigo, grafico ou som do cartucho original foi copiado;
 * desenhos, labirintos e sons sao originais. O original e para
 * 2 jogadores; aqui e 1 jogador contra a IA (declarado).
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall/Missile Command MC-1000):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada. IRQ propria
 *    de 368 Hz so contando ticks; movimento compensado por dt.
 *  - Desenho incremental: cenario desenhado uma vez por partida;
 *    veiculos com save-under (bytes da VRAM sob o sprite
 *    guardados e restaurados), balas apagadas pixel a pixel.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q avanca,
 *    A recua/freia, O/P giram, M/espaco atira).
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, VRAM em 0x8000,
 * porta 0x80 = 0x98 nos tanques (CSS=0: verde/amarelo/azul/
 * vermelho - campo verde, paredes amarelas, voce azul, IA
 * vermelha) e 0x9A nos avioes (CSS=1: buff/ciano/magenta/
 * laranja - ceu ciano, nuvens buff, voce magenta, IA laranja).
 * CG6 e nao RG6 porque o duelo vive de distinguir os dois lados
 * por cor; em RG6 (2 cores) os veiculos e as paredes seriam
 * todos brancos. Custo: metade da resolucao horizontal.
 *
 * Controles: esquerda/direita giram o veiculo; cima avanca
 * (tanque) / acelera (aviao); baixo recua (tanque) / freia
 * (aviao); fogo atira (um tiro por vez, ricocheteia no tanque).
 * No titulo, esquerda/direita escolhem o modo de jogo.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

/* cores CG6 (o significado muda com o CSS, ver cabecalho) */
#define C0 0
#define C1 1
#define C2 2
#define C3 3

#define SCR_W 128
#define SCR_H 192
#define ARENA_TOP 16
#define MATCH_STEPS (136 * 30)  /* 2:16, como o original */

/* modos selecionaveis no titulo */
#define SEL_TANK1 0
#define SEL_TANK2 1
#define SEL_TANK3 2
#define SEL_BIPLANE 3
#define SEL_JET 4
#define NSEL 5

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

static void clear_screen(unsigned char c)
{
    memset((void *)0x8000, c * 0x55, 6144);
}

static unsigned char get_pixel(int x, int y)
{
    unsigned char b;
    if (x < 0 || x >= SCR_W || y < 0 || y >= SCR_H)
        return 0;
    b = ((unsigned char *)0x8000)[y * 32 + (x >> 2)];
    return (unsigned char)((b >> (6 - (x & 3) * 2)) & 3);
}

static void draw_line(int x0, int y0, int x1, int y1, unsigned char c)
{
    int dx = iabs(x1 - x0), dy = -iabs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    for (;;) {
        plot(x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

/* disco (explosao/torre): octogono de 3 retangulos */
static void draw_disc(int cx, int cy, int r, unsigned char c)
{
    int q = r >> 1;
    rect_fast(cx - r, cy - q, 2 * r + 1, 2 * q + 1, c);
    rect_fast(cx - q, cy - r, 2 * q + 1, r, c);
    rect_fast(cx - q, cy + q + 1, 2 * q + 1, r - q, c);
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
    draw_text((SCR_W - text_w(s, scale)) / 2, y, s, c, scale);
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

struct txt { unsigned char y, c, scale; const char *s; };
static void draw_texts_c(const struct txt *t, int n)
{
    for (; n > 0; n--, t++)
        draw_text_c(t->y, t->s, t->c, t->scale);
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
 * Canal A: efeitos. Canal B: motor baixo. Ruido no canal C:
 * explosao. Mixer 0x5C: IOA saida, IOB entrada, tons A/B
 * ligados, tom C desligado, ruido so no C; a varredura da
 * matriz reescreve o mesmo valor, som e entrada nao brigam. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 tiro 2 ricochete 3 explosao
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

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 8 : (kind == 2) ? 4 :
                 (kind == 3) ? 30 : (kind == 4) ? 6 :
                 (kind == 5) ? 60 : 45;
}

static void sfx_tick(int dt, int exploding, int engine)
{
    if (sfx_frames > 0) {
        int period, vol = 10;
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else {
            if (sfx_kind == 1)
                period = 140 + (8 - sfx_frames) * 45;   /* tiro */
            else if (sfx_kind == 3)
                period = 420 - sfx_frames * 8;          /* explosao */
            else if (sfx_kind == 5) {
                static const int notes[8] = {
                    255, 191, 152, 127, 95, 76, 64, 57
                };
                period = notes[(60 - sfx_frames) >> 3];
                vol = 11;
            } else if (sfx_kind == 6)
                period = 200 + (45 - sfx_frames) * 12;  /* derrota */
            else
                period = 120;           /* ricochete/selecao */
            ay_tone(0, period, vol);
        }
    }
    ay_noise(9, exploding ? 13 : 0);
    ay_tone(1, engine, engine ? 4 : 0); /* ronco baixo do motor */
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
 * Posicoes/velocidades em ponto fixo de 4 bits (1/16 de pixel
 * por passo de ~1/30 s). Angulo em 16 direcoes (0 = leste,
 * cresce no sentido horario, y para baixo). */

static const signed char dir_x[16] = {
    16, 15, 11, 6, 0, -6, -11, -15,
    -16, -15, -11, -6, 0, 6, 11, 15
};
static const signed char dir_y[16] = {
    0, 6, 11, 15, 16, 15, 11, 6,
    0, -6, -11, -15, -16, -15, -11, -6
};

int sel_idx;            /* modo escolhido no titulo */
int game_kind;          /* 0 tanque, 1 biplano, 2 jato */
int maze_idx;           /* 0..2 nos tanques */
int game_state;         /* 0 titulo, 1 partida, 2 fim */
int score_p, score_e;
int time_left_steps;
int player_x, player_y, player_angle;
int enemy_x, enemy_y, enemy_angle;
int shots_fired, hits_p, bounces;
int difficulty, wins;   /* sobe a cada partida vencida */
int pb_active, eb_active;       /* espelhos p/ o smoke test */
struct bullet {
    int active, x, y, life, grace, sx, sy;
};
struct bullet pb, eb;           /* tiros (posicao fixa 1/16) */

static int px16, py16, pvx, pvy;    /* jogador */
static int ex16, ey16, evx, evy;    /* IA */
static int p_turn_t, e_turn_t;
static int ai_t, ai_diff, ai_move;
static int p_cool, e_cool;
static int expl_timer, expl_x, expl_y;
static int respawn_grace;
static int hud_dirty, hud_t, frame_no;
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

/* ---------------- labirintos (tanques) ----------------
 * Retangulos {x, y, w, h} originais; a moldura da arena e o
 * limite x 5..122, y 21..186 (desenhada a parte). */
struct wall { unsigned char x, y, w, h; };
static const struct wall maze0[] = {        /* cruz central */
    {60, 56, 8, 44}, {44, 96, 40, 8},
    {20, 40, 16, 6}, {92, 40, 16, 6},
    {20, 162, 16, 6}, {92, 162, 16, 6},
    {28, 72, 6, 24}, {94, 112, 6, 24},
    {0, 0, 0, 0}
};
static const struct wall maze1[] = {        /* corredores */
    {16, 52, 56, 6}, {56, 84, 56, 6},
    {16, 116, 56, 6}, {56, 148, 56, 6},
    {60, 28, 8, 18}, {60, 162, 8, 18},
    {0, 0, 0, 0}
};
static const struct wall maze2[] = {        /* fortaleza */
    {40, 56, 48, 6}, {40, 146, 48, 6},
    {40, 56, 6, 36}, {82, 56, 6, 36},
    {40, 116, 6, 36}, {82, 116, 6, 36},
    {60, 96, 8, 16},
    {14, 96, 14, 6}, {100, 96, 14, 6},
    {0, 0, 0, 0}
};
static const struct wall *const mazes[3] = { maze0, maze1, maze2 };

static int point_in_wall(int x, int y)
{
    const struct wall *w;
    if (game_kind != 0)
        return 0;
    if (x < 5 || x > 122 || y < 21 || y > 186)
        return 1;
    for (w = mazes[maze_idx]; w->w; w++)
        if (x >= w->x && x < w->x + w->w &&
            y >= w->y && y < w->y + w->h)
            return 1;
    return 0;
}

/* veiculo (raio ~5) encosta em parede? Centro contra os
 * retangulos expandidos de 5 px. */
static int vehicle_blocked(int cx, int cy)
{
    const struct wall *w;
    if (cx < 10 || cx > 117 || cy < 26 || cy > 181)
        return 1;
    for (w = mazes[maze_idx]; w->w; w++)
        if (cx >= w->x - 5 && cx < w->x + w->w + 5 &&
            cy >= w->y - 5 && cy < w->y + w->h + 5)
            return 1;
    return 0;
}

/* ---------------- nuvens (avioes) ---------------- */
struct cloud { unsigned char x, y, w; };
static const struct cloud clouds[4] = {
    {18, 52, 30}, {78, 38, 34}, {44, 104, 36}, {92, 132, 28}
};

static int point_in_cloud(int x, int y)
{
    int i;
    if (game_kind == 0)
        return 0;
    for (i = 0; i < 4; i++)
        if (x >= clouds[i].x && x < clouds[i].x + clouds[i].w &&
            y >= clouds[i].y && y < clouds[i].y + 13)
            return 1;
    return 0;
}

static void draw_cloud(int i)
{
    int x = clouds[i].x, y = clouds[i].y, w = clouds[i].w;
    rect_fast(x + 6, y, w - 12, 5, C0);
    rect_fast(x, y + 4, w, 5, C0);
    rect_fast(x + 5, y + 8, w - 10, 5, C0);
}

/* ---------------- cenario e HUD ---------------- */

#define bg_color() (game_kind == 0 ? C0 : C1)  /* verde / ciano */
#define p_color() C2                    /* azul / magenta */
#define e_color() C3                    /* vermelho / laranja */

static void draw_hud(void)
{
    int sec = time_left_steps / 30;
    unsigned char tc = game_kind == 0 ? C1 : C2;
    if (sec < 0) sec = 0;
    rect_fast(0, 0, SCR_W, 13, bg_color());
    draw_text(2, 3, "VOCE", p_color(), 1);
    draw_num(20, 3, score_p, 2, p_color());
    draw_num(52, 3, sec / 60, 1, tc);
    draw_text(56, 3, ":", tc, 1);
    draw_num(60, 3, sec % 60, 2, tc);
    draw_text(96, 3, "IA", e_color(), 1);
    draw_num(106, 3, score_e, 2, e_color());
    hud_dirty = 0;
}

static void draw_arena(void)
{
    int i;
    const struct wall *w;
    clear_screen(bg_color());
    draw_hud();
    if (game_kind == 0) {
        /* moldura amarela com filete vermelho */
        rect_fast(0, ARENA_TOP, SCR_W, 3, C1);
        rect_fast(0, 189, SCR_W, 3, C1);
        rect_fast(0, ARENA_TOP, 3, 176, C1);
        rect_fast(125, ARENA_TOP, 3, 176, C1);
        for (w = mazes[maze_idx]; w->w; w++) {
            rect_fast(w->x, w->y, w->w, w->h, C1);
            rect_fast(w->x, w->y, w->w, 1, C3);
        }
    } else {
        for (i = 0; i < 4; i++)
            draw_cloud(i);
        rect_fast(0, 186, SCR_W, 6, C0);        /* solo buff */
    }
}

/* ---------------- save-under dos veiculos ---------------- */
struct under {
    int bx, y, bw, h, drawn;
    unsigned char data[8 * 27];
};
static struct under under_p, under_e;

static void under_capture(struct under *u, int cx, int cy, int half)
{
    int x0 = cx - half, y0 = cy - half;
    int x1 = cx + half, y1 = cy + half, r;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= SCR_W) x1 = SCR_W - 1;
    if (y1 >= SCR_H) y1 = SCR_H - 1;
    u->bx = x0 >> 2;
    u->bw = (x1 >> 2) - u->bx + 1;
    u->y = y0;
    u->h = y1 - y0 + 1;
    for (r = 0; r < u->h; r++)
        memcpy(u->data + r * 8,
               (unsigned char *)0x8000 + (y0 + r) * 32 + u->bx,
               u->bw);
    u->drawn = 1;
}

static void under_restore(struct under *u)
{
    int r;
    if (!u->drawn)
        return;
    for (r = 0; r < u->h; r++)
        memcpy((unsigned char *)0x8000 + (u->y + r) * 32 + u->bx,
               u->data + r * 8, u->bw);
    u->drawn = 0;
}

/* ---------------- desenho dos veiculos ----------------
 * Formas originais desenhadas por linhas na direcao do angulo:
 * tanque (esteiras, casco, torre, canhao), biplano (duas asas,
 * helice) e jato (asas enflechadas). */

static int v_cx, v_cy, v_dx, v_dy;
/* bloco do veiculo: {frente, lado, tamanho, cor 0/1}, fim 127.
 * Blocos sobrepostos formam a silhueta na direcao do angulo;
 * formas originais. */
static const signed char blk_tank[] = {
    -5,-5,5,1, 4,-5,5,1, -5,5,5,1, 4,5,5,1,
    -3, 0,6,0, 3, 0,6,0, 9, 0,3,0, 127
};
static const signed char blk_biplane[] = {
    -8,0,5,0, -3,0,5,0, 2,0,5,0, 7,0,5,0,
     1,-8,4,1, 1,8,4,1, -2,-5,3,1, -2,5,3,1,
    -8,-4,3,1, -8,4,3,1, 12,0,2,1, 127
};
static const signed char blk_jet[] = {
    -9,0,5,0, -4,0,5,0, 1,0,5,0, 6,0,5,0, 11,0,3,0,
    -4,-8,4,1, -4,8,4,1, 0,-5,3,1, 0,5,3,1,
    -9,-4,3,1, -9,4,3,1, 127
};
static const signed char *const blk_tables[3] = {
    blk_tank, blk_biplane, blk_jet
};

static void draw_vehicle(int cx, int cy, int ang,
                         unsigned char main_c, unsigned char acc_c)
{
    const signed char *t = blk_tables[game_kind];
    v_cx = cx; v_cy = cy;
    v_dx = dir_x[ang]; v_dy = dir_y[ang];
    for (; *t != 127; t += 4) {
        int bx = v_cx + ((v_dx * t[0] - v_dy * t[1]) >> 4);
        int by = v_cy + ((v_dy * t[0] + v_dx * t[1]) >> 4);
        rect_fast(bx - (t[2] >> 1), by - (t[2] >> 1),
                  t[2], t[2], t[3] ? acc_c : main_c);
    }
    plot(cx, cy, acc_c);                /* torre/cabine */
}

static void draw_vehicles(void)
{
    int blink = respawn_grace > 0 && (frame_no & 2);
    int half = game_kind == 0 ? 11 : 13;
    under_capture(&under_p, player_x, player_y, half);
    if (!blink && !point_in_cloud(player_x, player_y))
        draw_vehicle(player_x, player_y, player_angle,
                     p_color(), game_kind == 0 ? C1 : C3);
    under_capture(&under_e, enemy_x, enemy_y, half);
    if (!blink && !point_in_cloud(enemy_x, enemy_y))
        draw_vehicle(enemy_x, enemy_y, enemy_angle,
                     e_color(), game_kind == 0 ? C1 : C2);
}

static void erase_vehicles(void)
{
    under_restore(&under_e);
    under_restore(&under_p);
}

/* ---------------- balas ---------------- */
static unsigned char pb_saved[4], eb_saved[4];
static int pb_dx, pb_dy, eb_dx, eb_dy, pb_drawn, eb_drawn;

static void bullet_erase(int *drawn, int dx, int dy,
                         unsigned char *saved)
{
    if (!*drawn)
        return;
    plot(dx, dy, saved[0]);
    plot(dx + 1, dy, saved[1]);
    plot(dx, dy + 1, saved[2]);
    plot(dx + 1, dy + 1, saved[3]);
    *drawn = 0;
}

static void bullet_draw(int x16, int y16, unsigned char c,
                        int *drawn, int *dx, int *dy,
                        unsigned char *saved)
{
    *dx = (x16 >> 4) - 1;
    *dy = (y16 >> 4) - 1;
    saved[0] = get_pixel(*dx, *dy);
    saved[1] = get_pixel(*dx + 1, *dy);
    saved[2] = get_pixel(*dx, *dy + 1);
    saved[3] = get_pixel(*dx + 1, *dy + 1);
    rect_fast(*dx, *dy, 2, 2, c);
    *drawn = 1;
}

static void erase_bullets(void)
{
    bullet_erase(&eb_drawn, eb_dx, eb_dy, eb_saved);
    bullet_erase(&pb_drawn, pb_dx, pb_dy, pb_saved);
}

static void draw_bullets(void)
{
    if (pb.active)
        bullet_draw(pb.x, pb.y, game_kind == 0 ? C1 : C2,
                    &pb_drawn, &pb_dx, &pb_dy, pb_saved);
    if (eb.active)
        bullet_draw(eb.x, eb.y, game_kind == 0 ? C1 : C3,
                    &eb_drawn, &eb_dx, &eb_dy, eb_saved);
}

/* ---------------- tiros, acertos, explosao ---------------- */

static void fire(int owner)
{
    struct bullet *b = owner ? &eb : &pb;
    int ang = owner ? enemy_angle : player_angle;
    if (b->active || (owner ? e_cool : p_cool) > 0 ||
        expl_timer > 0)
        return;
    b->active = 1;
    b->x = (owner ? ex16 : px16) + dir_x[ang] * 14;
    b->y = (owner ? ey16 : py16) + dir_y[ang] * 14;
    b->sx = dir_x[ang];
    b->sy = dir_y[ang];
    b->life = 80;
    b->grace = 12;
    sfx_start(1);
    if (owner) {
        /* dificuldade: IA atira mais seguido a cada partida
         * que voce vence */
        e_cool = 130 - difficulty * 16;
        if (e_cool < 55) e_cool = 55;
        e_cool += (int)(rnd() & 31);
    } else {
        p_cool = 14;
        shots_fired++;
    }
}

static void start_explosion(int victim)
{
    expl_x = victim ? enemy_x : player_x;
    expl_y = victim ? enemy_y : player_y;
    expl_timer = 42;
    pb.active = 0;
    eb.active = 0;
    if (victim) {
        score_p++;
        hits_p++;
    } else {
        score_e++;
    }
    hud_dirty = 1;
    mirror_score();
    sfx_start(3);
}

/* avanca uma bala em 3 subpassos de ~1 px (ricochete fino);
 * owner 0 = jogador, 1 = IA. Retorna 1 se houve acerto.
 * Campos em locais: acesso via ponteiro custa caro no sccz80. */
static int update_bullet(struct bullet *b, int owner)
{
    int bx, by, sx, sy, s, tx, ty, dx, dy;
    if (!b->active)
        return 0;
    bx = b->x; by = b->y; sx = b->sx; sy = b->sy;
    if (b->grace > 0) b->grace--;
    if (--b->life <= 0) {
        b->active = 0;
        return 0;
    }
    for (s = 0; s < 3; s++) {
        int ox = bx >> 4, oy = by >> 4;
        int nx = (bx + sx) >> 4;
        int ny = (by + sy) >> 4;
        if (game_kind == 0 && point_in_wall(nx, ny)) {
            /* ricochete: reflete o eixo que bateu */
            if (point_in_wall(nx, oy) && !point_in_wall(ox, ny))
                sx = -sx;
            else if (point_in_wall(ox, ny) &&
                     !point_in_wall(nx, oy))
                sy = -sy;
            else {
                sx = -sx; sy = -sy;
            }
            bounces++;
            sfx_start(2);
            if (b->life < 20)
                b->life = 20;   /* ricochete renova um pouco */
            if (point_in_wall((bx + sx) >> 4, (by + sy) >> 4)) {
                b->active = 0;  /* encurralada no canto */
                return 0;
            }
        }
        bx += sx;
        by += sy;
        if (game_kind != 0 &&
            ((bx >> 4) < 1 || (bx >> 4) > 126 ||
             (by >> 4) < ARENA_TOP + 2 || (by >> 4) > 184)) {
            b->active = 0;      /* avioes: sem ricochete */
            return 0;
        }
    }
    b->x = bx; b->y = by; b->sx = sx; b->sy = sy;
    if (respawn_grace > 0)
        return 0;
    /* alvo: o outro veiculo; apos a carencia, o proprio
     * ricochete tambem acerta quem atirou */
    tx = owner ? player_x : enemy_x;
    ty = owner ? player_y : enemy_y;
    dx = (bx >> 4) - tx; dy = (by >> 4) - ty;
    if (dx * dx + dy * dy <= 36) {
        b->active = 0;
        start_explosion(owner ? 0 : 1);
        return 1;
    }
    if (b->grace == 0) {
        tx = owner ? enemy_x : player_x;
        ty = owner ? enemy_y : player_y;
        dx = (bx >> 4) - tx; dy = (by >> 4) - ty;
        if (dx * dx + dy * dy <= 36) {
            b->active = 0;
            start_explosion(owner ? 1 : 0);
            return 1;
        }
    }
    return 0;
}

/* ---------------- movimento ---------------- */

static void respawn_vehicles(void)
{
    if (game_kind == 0) {
        px16 = 22 << 4; py16 = 104 << 4; player_angle = 0;
        ex16 = 106 << 4; ey16 = 104 << 4; enemy_angle = 8;
    } else {
        px16 = 24 << 4; py16 = 80 << 4; player_angle = 0;
        ex16 = 104 << 4; ey16 = 120 << 4; enemy_angle = 8;
    }
    pvx = (game_kind == 2) ? 48 : (game_kind == 1) ? 32 : 0;
    pvy = 0;
    evx = -pvx;
    evy = 0;
    pb.active = 0;
    eb.active = 0;
    p_cool = 0;
    e_cool = 90;                /* respiro no renascimento */
    respawn_grace = 36;
    player_x = px16 >> 4; player_y = py16 >> 4;
    enemy_x = ex16 >> 4; enemy_y = ey16 >> 4;
}

/* tanque: gira e avanca/recua, parede barra (owner 0/1) */
static void move_tank(int owner, int ang, int move, int speed)
{
    int x16 = owner ? ex16 : px16;
    int y16 = owner ? ey16 : py16;
    int nx, ny;
    if (!move)
        return;
    nx = x16 + ((dir_x[ang] * speed) >> 4) * move;
    ny = y16 + ((dir_y[ang] * speed) >> 4) * move;
    if (!vehicle_blocked(nx >> 4, ny >> 4)) {
        x16 = nx; y16 = ny;
    }
    if (owner) { ex16 = x16; ey16 = y16; }
    else       { px16 = x16; py16 = y16; }
}

/* aviao: inercia, gravidade leve, arrasto; esquerda/direita
 * inclinam (da para fazer looping girando as 16 direcoes),
 * cima acelera, baixo freia. Atravessa as laterais.
 * owner 0 = jogador, 1 = IA (locais, sem ponteiros). */
static void move_plane(int owner, int ang, int thrust, int brake)
{
    int x16 = owner ? ex16 : px16;
    int y16 = owner ? ey16 : py16;
    int vx = owner ? evx : pvx;
    int vy = owner ? evy : pvy;
    int maxv = (game_kind == 2) ? 72 : 56;
    if (thrust) {
        int acc = (game_kind == 2) ? 3 : 2;
        vx += (dir_x[ang] * acc) >> 3;
        vy += (dir_y[ang] * acc) >> 3;
    }
    if (brake) {
        vx -= vx >> 3;
        vy -= vy >> 3;
    }
    vy += 1;                    /* gravidade */
    vx -= vx >> 5;              /* arrasto */
    vy -= vy >> 5;
    if (vx > maxv) vx = maxv;
    if (vx < -maxv) vx = -maxv;
    if (vy > maxv) vy = maxv;
    if (vy < -maxv) vy = -maxv;
    x16 += vx;
    y16 += vy;
    if (x16 < -8 * 16) x16 += 144 * 16;
    if (x16 > 136 * 16) x16 -= 144 * 16;
    if (y16 < 26 * 16) {
        y16 = 26 * 16;
        if (vy < 0) vy = -(vy >> 1);
    }
    if (y16 > 178 * 16) {
        y16 = 178 * 16;
        if (vy > 0) vy = -(vy >> 1);
    }
    if (owner) { ex16 = x16; ey16 = y16; evx = vx; evy = vy; }
    else       { px16 = x16; py16 = y16; pvx = vx; pvy = vy; }
}

/* ---------------- IA ----------------
 * Persegue o jogador: escolhe a direcao (das 16) mais alinhada
 * ao alvo, gira para ela, avanca e atira quando alinhada.
 * Dificuldade (partidas vencidas por voce): gira e avanca mais
 * rapido e atira mais seguido. */

static int angle_to(int dx, int dy)
{
    int i, best = 0;
    int best_dot = -10000;
    for (i = 0; i < 16; i++) {
        int dot = dx * dir_x[i] + dy * dir_y[i];
        if (dot > best_dot) {
            best_dot = dot;
            best = i;
        }
    }
    return best;
}

static void ai_step(void)
{
    int diff, move;
    if (--ai_t <= 0) {                  /* decide a cada 3 passos */
        int dx = player_x - enemy_x;
        int dy = player_y - enemy_y;
        int dist2;
        ai_t = 3;
        if (game_kind != 0) {
            if (dx > 64) dx -= 128;     /* mundo que atravessa */
            if (dx < -64) dx += 128;
        }
        dist2 = dx * dx + dy * dy;
        diff = (angle_to(dx, dy) - enemy_angle) & 15;
        if (diff > 8) diff -= 16;
        ai_diff = diff;
        ai_move = 0;
        if (game_kind == 0) {
            if (dist2 > 28 * 28 && iabs(diff) <= 2)
                ai_move = 1;
            else if (dist2 < 16 * 16 && iabs(diff) <= 2)
                ai_move = -1;
            if (ai_move > 0 &&
                vehicle_blocked(enemy_x + dir_x[enemy_angle],
                                enemy_y + dir_y[enemy_angle])) {
                ai_move = 0;            /* parede: desvia */
                ai_diff = (frame_no & 32) ? 1 : -1;
            }
        } else {
            ai_move = iabs(diff) <= 3 ? 1 : 0;  /* acelera */
        }
        if (diff == 0 && dist2 < 95 * 95 && e_cool <= 0)
            fire(1);
    }
    diff = ai_diff;
    move = ai_move;
    if (diff && --e_turn_t <= 0) {
        enemy_angle = (enemy_angle + (diff > 0 ? 1 : 15)) & 15;
        e_turn_t = 5 - (difficulty > 2 ? 2 : difficulty);
        if (game_kind == 2)
            e_turn_t += 2;
        ai_diff = diff > 0 ? diff - 1 : diff + 1;
    }
    if (game_kind == 0)
        move_tank(1, enemy_angle, move,
                  15 + (difficulty > 4 ? 4 : difficulty));
    else
        move_plane(1, enemy_angle, move, 0);
}

/* ---------------- partida ---------------- */

static void setup_match(void)
{
    game_kind = sel_idx <= SEL_TANK3 ? 0 :
                sel_idx == SEL_BIPLANE ? 1 : 2;
    maze_idx = sel_idx <= SEL_TANK3 ? sel_idx : 0;
    z80_outp(0x80, game_kind == 0 ? 0x98 : 0x9A);  /* CSS */
    score_p = 0;
    score_e = 0;
    time_left_steps = MATCH_STEPS;
    shots_fired = 0;
    hits_p = 0;
    bounces = 0;
    expl_timer = 0;
    hud_t = 30;
    under_p.drawn = 0;
    under_e.drawn = 0;
    pb_drawn = 0;
    eb_drawn = 0;
    mirror_score();
    respawn_vehicles();
    respawn_grace = 0;
    draw_arena();
    draw_vehicles();
    game_state = 1;
}

/* um passo de ~1/30 s; retorna 0 quando o tempo acaba */
static int match_step(int input, int prev_input)
{
    if (expl_timer > 0) {
        /* explosao: relogio parado, veiculos escondidos */
        expl_timer--;
        if (expl_timer == 0) {
            under_restore(&under_e);
            respawn_vehicles();
        }
        return 1;
    }
    if (--time_left_steps <= 0) {
        time_left_steps = 0;
        return 0;
    }
    if (--hud_t <= 0) {
        hud_t = 30;
        hud_dirty = 1;
    }
    if (respawn_grace > 0) respawn_grace--;
    if (p_cool > 0) p_cool--;
    if (e_cool > 0) e_cool--;

    /* jogador: gira */
    if ((input & (MOVE_LEFT | MOVE_RIGHT)) && --p_turn_t <= 0) {
        if (input & MOVE_LEFT)
            player_angle = (player_angle + 15) & 15;
        if (input & MOVE_RIGHT)
            player_angle = (player_angle + 1) & 15;
        p_turn_t = (game_kind == 2) ? 6 : 4;
    }
    if (game_kind == 0) {
        int move = (input & MOVE_UP) ? 1 :
                   (input & MOVE_DOWN) ? -1 : 0;
        move_tank(0, player_angle, move, move < 0 ? 12 : 19);
    } else {
        move_plane(0, player_angle, (input & MOVE_UP) != 0,
                   (input & MOVE_DOWN) != 0);
    }
    if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE))
        fire(0);

    ai_step();

    player_x = px16 >> 4; player_y = py16 >> 4;
    enemy_x = ex16 >> 4; enemy_y = ey16 >> 4;

    if (update_bullet(&pb, 0))
        return 1;
    update_bullet(&eb, 1);
    return 1;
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
        erase_bullets();
        if (expl_timer > 0)
            under_restore(&under_e);
        else
            erase_vehicles();
        for (step = 0; step < dt; step++) {
            if (!match_step(input, prev_input)) {
                alive = 0;
                break;
            }
            prev_input = input;
        }
        prev_input = input;
        if (expl_timer > 0) {
            int r = 12 - (expl_timer >> 2);
            if (r < 2) r = 2;
            under_capture(&under_e, expl_x, expl_y, 12);
            draw_disc(expl_x, expl_y, r,
                      (frame_no & 2) ? C1 : C3);
        } else {
            draw_vehicles();
            draw_bullets();
        }
        if (hud_dirty)
            draw_hud();
        sfx_tick(dt, expl_timer > 0,
                 alive ? 620 - (game_kind == 0 ? 0 : 140) : 0);
        pb_active = pb.active;
        eb_active = eb.active;
        if (!alive)
            return;
        frame_wait();
    }
}

/* ---------------- titulo e fim de partida ---------------- */

static const char sel_names[NSEL][9] = {
    "TANQUE 1", "TANQUE 2", "TANQUE 3", "BIPLANO", "JATO"
};

static void draw_selection(void)
{
    panel(8, 94, 112, 20, C0, C1);
    draw_text(14, 100, "<", C1, 2);
    draw_text(106, 100, ">", C1, 2);
    draw_text_c(99, sel_names[sel_idx], C1, 2);
}

static void draw_title(void)
{
    static const struct txt lines[] = {
        {12, C1, 4, "COMBAT"},
        {38, C2, 2, "MC-1000"},
        {54, C1, 1, "CONTRA A IA"},
        {84, C1, 1, "O/P OU LADOS ESCOLHEM"},
        {134, C1, 1, "CIMA AVANCA BAIXO RECUA"},
        {176, C1, 1, "MARCELO COELHO SILVA"}
    };
    game_state = 0;
    z80_outp(0x80, 0x98);               /* CG6 CSS=0 */
    game_kind = 0;
    clear_screen(C0);
    rect_fast(0, 0, SCR_W, 3, C1);
    rect_fast(0, 189, SCR_W, 3, C1);
    draw_texts_c(lines, 6);
    /* cena: tanque azul x tanque vermelho, tiro ricocheteando */
    draw_vehicle(28, 76, 0, C2, C1);
    draw_vehicle(100, 76, 8, C3, C1);
    rect_fast(60, 64, 8, 18, C1);
    rect_fast(60, 64, 8, 1, C3);
    draw_line(40, 76, 58, 70, C1);
    draw_line(58, 70, 72, 82, C1);
    rect_fast(71, 81, 2, 2, C1);
    draw_selection();
    if (wins > 0) {
        draw_text(28, 152, "VITORIAS", C1, 1);
        draw_num(62, 152, wins, 2, C1);
        draw_text(74, 152, "NIVEL", C1, 1);
        draw_num(96, 152, difficulty + 1, 1, C3);
    }
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    draw_title();
    for (;;) {
        input = read_input();
        if ((input & MOVE_LEFT) && !(prev & MOVE_LEFT)) {
            sel_idx = sel_idx ? sel_idx - 1 : NSEL - 1;
            draw_selection();
            sfx_start(4);
        }
        if ((input & MOVE_RIGHT) && !(prev & MOVE_RIGHT)) {
            sel_idx = sel_idx < NSEL - 1 ? sel_idx + 1 : 0;
            draw_selection();
            sfx_start(4);
        }
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            rng_state ^= (unsigned int)ticks;
            sound_off();
            return;
        }
        prev = input;
        sfx_tick(1, 0, 0);
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(14, 160, 100, 7, C0);
            if ((frame_no >> 4) & 1)
                draw_text_c(160, "M TECLADO - FOGO JOYSTICK",
                            C1, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    unsigned char tc = game_kind == 0 ? C1 : C2;
    game_state = 2;
    erase_bullets();
    erase_vehicles();
    under_restore(&under_e);
    if (score_p > score_e) {
        wins++;
        difficulty = wins > 5 ? 5 : wins;
        sfx_start(5);
    } else {
        sfx_start(6);
    }
    panel(14, 52, 100, 84, bg_color(), C1);
    if (score_p > score_e)
        draw_text_c(74, "VOCE VENCEU!", p_color(), 2);
    else if (score_e > score_p)
        draw_text_c(74, "IA VENCEU", e_color(), 2);
    else
        draw_text_c(74, "EMPATE", tc, 2);
    draw_text(34, 94, "VOCE", p_color(), 1);
    draw_num(52, 94, score_p, 2, p_color());
    draw_text(70, 94, "IA", e_color(), 1);
    draw_num(80, 94, score_e, 2, e_color());
    if (score_p > score_e) {
        draw_text_c(106, "IA MAIS DIFICIL", C3, 1);
        draw_text(40, 114, "NIVEL", tc, 1);
        draw_num(62, 114, difficulty + 1, 1, C3);
    }
    draw_hud();
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            sound_off();
            return;
        }
        prev = input;
        sfx_tick(1, 0, 0);
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(34, 124, 60, 7, bg_color());
            if ((frame_no >> 4) & 1)
                draw_text_c(124, "FOGO VOLTA", tc, 1);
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
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    memset((void *)page, 0xFF, 256);    /* servicos desligados */
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    memset((void *)MC_RECORD, 0, 16);
    memset((void *)MC_KEY0, 0xFF, 4);
    *MC_JOB = 0xC9;                     /* RET */
    *MC_SCOREA = 0;
    *MC_SCOREB = 0;
    *MC_SHAPE0 = 0xFF;
    *MC_JOBM = 0xC9;                    /* RET */
    page[0x39] = 0;
    page[0x42] = 0;
    page[0x4B] = 0;
    page[0x5E] = 0;
    *MC_DSNAM = 0x8000;
    *MC_DENAM = 0x8200;
}

int main(void)
{
    sel_idx = 0;
    difficulty = 0;
    wins = 0;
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
        play_match();
        game_over_screen();
    }
    return 0;
}

/*
 * CALIFORNIA GAMES MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada nas quatro provas classicas dos jogos californianos
 * do Atari 2600: half-pipe de skate (subir as paredes, aereos e
 * manobras com tempo de botao e aterrissagem), foot bag /
 * embaixadinhas (cabeca, joelho e pe, com gaivota atrapalhando),
 * surfe (onda rolando, manobras e equilibrio) e BMX (pista com
 * rampas, saltos e relogio). Menu de provas, placar por prova e
 * total. Nenhum codigo, grafico ou som do cartucho original foi
 * copiado; desenhos, regras numericas e sons sao originais,
 * feitos para o hardware do MC-1000. Credito: Marcelo Coelho
 * Silva. Conjunto MC 1000 Software (conversoes dos principais
 * jogos do Atari 2600).
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall!/Beamrider MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar total
 *    espelhado em MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6 porque as quatro provas se leem por cor: ceu e mar
 *    azuis, areia e sol amarelos, grama e onda verdes, atleta e
 *    detalhes vermelhos. O RG6/HGR (256x192, 2 cores) daria
 *    contornos mais finos, mas praia, onda, rampa e pista
 *    virariam tudo branco sobre preto e as provas perderiam a
 *    identidade visual que as distingue no menu e em jogo.
 *  - Desenho incremental: fundo de cada prova desenhado uma vez;
 *    cada sprite apaga so a sua caixa anterior, repintando o
 *    fundo procedural daquela prova na caixa.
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
int cur_event;              /* 0 menu, 1 skate, 2 foot bag, 3 surfe, 4 BMX */
int menu_sel;               /* 0..3 */
unsigned int ev_score[4];   /* melhor placar de cada prova */
unsigned char ev_done[4];
unsigned int total_score;
unsigned int ev_pts;        /* pontos da prova em andamento */
int time_left;              /* passos restantes da prova */
int player_x, player_y;     /* atleta (pes) */
int ball_x, ball_y;         /* bolinha do foot bag */
int tricks;                 /* manobras/toques da prova */
int falls;                  /* quedas da prova */
int air_state;              /* 0 no chao/rampa, 1 no ar, 2 caido */
int speed_v;                /* velocidade principal (fixo /16) */
int distance_v;             /* BMX: metros percorridos */
int combo_v;                /* foot bag: toques seguidos */
int balance_v;              /* surfe: -50..50 */

static unsigned int rng;
static int frame_no;
static int prev_input_g;
static unsigned int last_ticks_g;
static unsigned char banner_t;
static int trk_t, trk_used; /* manobra em curso / ja usadas no aereo */

static int rnd(int n)       /* 0..n-1, n <= 90 */
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)(((rng >> 8) & 0xFF) * (unsigned int)n >> 8);
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int absi(int v) { return v < 0 ? -v : v; }

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(total_score / 100 > 255 ? 255
                                                : total_score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(ev_pts / 100 > 255 ? 255 : ev_pts / 100);
}

static void add_pts(int pts) { ev_pts += (unsigned int)pts; }

/* manobras no ar (skate e BMX): uma por comando em cada aereo,
 * precisam terminar (trk_t) antes do pouso. pts em unidades de
 * 50, ordem esquerda/direita/cima/baixo/fogo; 0 = sem manobra.
 * Devolve a pose ou -1. */
static int do_tricks(int edge, const unsigned char *pts)
{
    static const unsigned char masks[5] = {
        MOVE_LEFT, MOVE_RIGHT, MOVE_UP, MOVE_DOWN, MOVE_FIRE
    };
    static const unsigned char poses[5] = {3, 4, 3, 2, 2};
    static const unsigned char durs[5] = {12, 12, 14, 10, 12};
    unsigned char i;
    for (i = 0; i < 5; i++)
        if ((edge & masks[i]) && !(trk_used & (1 << i)) && pts[i]) {
            trk_used |= 1 << i;
            trk_t = durs[i];
            add_pts(pts[i] * 50);
            tricks++;
            sfx_start(i == 2 || i == 4 ? 3 : 1);
            return poses[i];
        }
    return -1;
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
    {-3,-6,3,6,COL_BLUE}, {1,-6,3,6,COL_BLUE},
    {-3,-1,3,1,COL_YELLOW}, {1,-1,3,1,COL_YELLOW}
};
static const struct rct ath_legs_k[4] = {
    {-3,-6,3,6,COL_BLUE}, {0,-6,6,2,COL_BLUE},
    {5,-6,2,2,COL_YELLOW}, {-3,-1,3,1,COL_YELLOW}
};
static const struct rct ath_legs_c[4] = {
    {-4,-3,3,3,COL_BLUE}, {1,-3,3,3,COL_BLUE},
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

/* y da superficie do half-pipe na coluna x (U entre 16 e 112) */
static int ramp_y(int x)
{
    int d = x < 44 ? 44 - x : x > 84 ? x - 84 : 0;
    if (d > 28) d = 28;
    return 158 - d * d / 8;
}

/* apaga uma caixa repintando o fundo procedural da prova
 * (desenho incremental): segmentos verticais por coluna no
 * skate/surfe, faixas horizontais nas outras provas */
static int eb_x, eb_y, eb_w, eb_y1, eb_px;
static void seg(int top, int bot, unsigned char c)
{
    if (top < eb_y) top = eb_y;
    if (bot > eb_y1) bot = eb_y1;
    if (bot > top)
        rect_fast(eb_px, top, 1, bot - top, c);
}
static void band(int top, int bot, unsigned char c)
{
    if (top < eb_y) top = eb_y;
    if (bot > eb_y1) bot = eb_y1;
    if (bot > top)
        rect_fast(eb_x, top, eb_w, bot - top, c);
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
    if (cur_event == 1 || cur_event == 3) {
        for (px = x; px < x + w; px++) {
            eb_px = px;
            if (cur_event == 1) {
                int ry = (px >= 12 && px <= 116) ? ramp_y(px) : 158;
                seg(y, 32, COL_BLUE);
                seg(32, 48, COL_GREEN);     /* arquibancada */
                seg(48, ry, COL_BLUE);
                if (px >= 12 && px <= 116)
                    seg(ry, ry + 4, COL_YELLOW);
                seg(ry + 4, 192, COL_GREEN);
                if (px == 14 || px == 15 || px == 113 || px == 114)
                    seg(58, 62, COL_RED);   /* coping */
                if (y < 48)
                    for (py = 34; py < 46; py += 4)
                        if (py >= y && py < eb_y1 &&
                            ((px + py) & 3) == 0)
                            plot(px, py, (px & 4) ? COL_YELLOW
                                                  : COL_RED);
            } else {
                int wt = 46 + px / 4;       /* topo da onda */
                seg(y, wt, COL_BLUE);
                seg(wt, wt + 3, COL_YELLOW);
                seg(wt + 3, 172, COL_GREEN);
                seg(172, 192, COL_BLUE);
            }
        }
        if (cur_event == 3) {
            if (x < 24 && x + w > 8 && y < 34 && eb_y1 > 18)
                draw_sun(16, 26);
        } else if (x < 116 && x + w > 100 && y < 34 && eb_y1 > 18)
            draw_sun(108, 26);
    } else {
        int b1 = cur_event == 4 ? 84 : 120;
        int b2 = cur_event == 4 ? 128 : 140;
        band(y, b1, COL_BLUE);
        band(b1, b2, COL_GREEN);
        band(b2, 192, COL_YELLOW);
        if (cur_event == 2) {
            if (x < 116 && x + w > 100 && y < 34 && eb_y1 > 18)
                draw_sun(108, 26);
            if (x < 30 && x + w > 4 && y < 142 && eb_y1 > 104)
                draw_palm(14, 140);
        }
    }
}

/* ---------------- HUD, aviso e loop comum de prova ---------------- */
static const char *ev_names[4] = {
    "SKATE", "FOOT BAG", "SURFE", "BMX"
};
static int hud_pts, hud_time;

static void hud_val(int x, int w, unsigned int v, int digits)
{
    rect_fast(x, 4, w, 5, COL_BLUE);
    draw_num(x, 4, v, digits, COL_YELLOW);
}

static void hud_draw(int force)
{
    int secs;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 4, ev_names[cur_event - 1], COL_GREEN, 1);
        draw_text(44, 4, "PTS", COL_GREEN, 1);
        draw_text(82, 4, "TEMPO", COL_GREEN, 1);
        hud_pts = hud_time = -1;
    }
    if ((int)ev_pts != hud_pts) {
        hud_pts = (int)ev_pts;
        hud_val(56, 20, ev_pts, 5);
    }
    secs = cur_event == 4 ? (2700 - time_left) / 30
                          : (time_left + 29) / 30;
    if (secs != hud_time) {
        hud_time = secs;
        hud_val(104, 12, (unsigned int)secs, 2);
    }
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
        draw_text(44, 92, "PTS", COL_GREEN, 1);
        draw_num(60, 92, (unsigned int)pts, 5, COL_YELLOW);
    }
}

static void banner_wait(unsigned char steps)
{
    banner_t = steps;
    while (banner_t > 0) {
        banner_t--;
        sfx_tick(1);
        frame_wait();
        frame_no++;
        (void)read_input();
    }
}

/* loop comum: fundo, aviso com o nome, prova com dt compensado */
static void run_event(void (*bg)(void),
                      void (*step)(int, int), void (*draw)(void),
                      int secs)
{
    ev_pts = 0;
    tricks = 0;
    falls = 0;
    time_left = secs * 30;
    bg();
    hud_draw(1);
    banner_show(ev_names[cur_event - 1], -1);
    banner_wait(45);
    erase_box(14, 74, 100, 24);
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
            step(input, s == 0 ? edge : 0);
            time_left--;
        }
        draw();
        hud_draw(0);
        sfx_tick(dt);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

/* ================================================================
 * PROVA 1 - HALF-PIPE DE SKATE (45 s)
 * O skatista vai e volta no U. Segurar o fogo subindo a parede
 * bombeia (ganha velocidade); chegar a borda com o fogo solto
 * lanca o aereo; com o fogo segurado, faz stall no coping.
 * No ar, cada direcao/fogo e uma manobra (uma vez por aereo) e
 * ela precisa TERMINAR antes da aterrissagem; pousar no fundo
 * plano vindo de alto tambem e queda. Aereo limpo paga pela
 * altura. Queda custa tempo parado.
 * ================================================================ */
static int sk_x16, sk_y16, sk_vx, sk_vy, sk_peak, sk_px, sk_py;
static int sk_p16, sk_vp;   /* posicao/velocidade ao longo do U */
static unsigned char sk_pose, sk_fall_t, sk_drawn;
static signed char sk_dir;
static const unsigned char sk_pts[5] = {3, 3, 5, 2, 4};

static void skate_bg(void)
{
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    draw_sun(108, 26);
    erase_box(0, 32, 128, 160);   /* arquibancada + rampa */
    sk_drawn = 0;
}

static void skate_draw(void)
{
    int x = sk_x16 >> 4, y = sk_y16 >> 4;
    if (sk_drawn)
        erase_box(sk_px - 8, sk_py - 19, 17, 24);
    rect_fast(x - 6, y + 1, 13, 2, COL_RED);    /* prancha */
    plot(x - 5, y + 3, COL_BLUE);
    plot(x + 5, y + 3, COL_BLUE);
    draw_athlete(x, y + 1, sk_pose, sk_dir);
    player_x = x;
    player_y = y;
    sk_px = x;
    sk_py = y;
    sk_drawn = 1;
}

static void skate_step(int input, int edge)
{
    int x = sk_x16 >> 4;
    speed_v = sk_vp;
    if (sk_fall_t > 0) {
        sk_pose = 2;
        if (--sk_fall_t == 0) {
            sk_p16 = -85 << 4;      /* drop-in de novo */
            sk_vp = 0;
            air_state = 0;
        }
        return;
    }
    if (air_state == 1) {                   /* aereo */
        int p;
        sk_vy += 4;                         /* gravidade */
        sk_x16 += sk_vx;
        sk_y16 += sk_vy;
        x = sk_x16 >> 4;
        if ((sk_y16 >> 4) < sk_peak)
            sk_peak = sk_y16 >> 4;
        if (trk_t > 0)
            trk_t--;
        p = do_tricks(edge, sk_pts);
        if (p >= 0)
            sk_pose = (unsigned char)p;
        if (x < 10) { sk_x16 = 10 << 4; sk_vx = -sk_vx / 2; }
        if (x > 118) { sk_x16 = 118 << 4; sk_vx = -sk_vx / 2; }
        x = sk_x16 >> 4;
        if (sk_vy > 0 && (sk_y16 >> 4) >= ramp_y(x)) {
            int high = ramp_y(x) - sk_peak > 34;
            sk_y16 = ramp_y(x) << 4;
            air_state = 0;
            if (trk_t > 0 || (x > 46 && x < 82 && high)) {
                falls++;
                sk_fall_t = 45;
                air_state = 2;
                sfx_start(2);
            } else {
                if (ramp_y(x) > sk_peak)
                    add_pts((ramp_y(x) - sk_peak) * 4);
                sk_pose = 0;
                sfx_start(5);
                /* volta ao U descendo a parede */
                sk_p16 = ((x - 64) * 100 / 47) << 4;
                sk_vp = x > 82 ? -46 : x < 46 ? 46 : sk_vx * 4;
            }
        }
        return;
    }
    /* no U: pendulo; fogo subindo a parede bombeia */
    sk_vp -= sk_p16 / 256;
    if (input & MOVE_LEFT) sk_vp -= 2;
    if (input & MOVE_RIGHT) sk_vp += 2;
    if ((input & MOVE_FIRE) && absi(sk_p16) > 40 << 4 &&
        (sk_vp > 0) == (sk_p16 > 0))
        sk_vp += sk_vp > 0 ? 6 : -6;
    sk_vp = clampi(sk_vp, -140, 140);
    sk_p16 += sk_vp;
    sk_dir = sk_vp >= 0 ? 1 : -1;
    sk_pose = (input & MOVE_FIRE) ? 2 : 0;
    if (absi(sk_p16) >= 97 << 4 && absi(sk_vp) >= 28) {
        if (input & MOVE_FIRE) {            /* stall no coping */
            add_pts(150);
            tricks++;
            sk_vp = -sk_vp + sk_vp / 4;
            sk_p16 = (sk_p16 > 0 ? 92 : -92) << 4;
            sk_pose = 3;
            sfx_start(3);
        } else {                            /* lanca o aereo */
            air_state = 1;
            sk_vy = -absi(sk_vp) / 2 - 16;
            sk_vx = -sk_vp / 16;
            trk_used = 0;
            trk_t = 0;
            sk_peak = sk_y16 >> 4;
            sk_pose = 4;
            sfx_start(3);
        }
    }
    if (sk_p16 > 100 << 4) sk_p16 = 100 << 4;
    if (sk_p16 < -100 << 4) sk_p16 = -100 << 4;
    sk_x16 = (64 + (sk_p16 >> 4) * 47 / 100) << 4;
    sk_y16 = ramp_y(sk_x16 >> 4) << 4;
}

static void play_skate(void)
{
    air_state = 0;
    sk_p16 = -85 << 4;                      /* drop-in */
    sk_vp = 0;
    sk_x16 = (64 + (sk_p16 >> 4) * 47 / 100) << 4;
    sk_y16 = ramp_y(sk_x16 >> 4) << 4;
    sk_vx = 0; sk_vy = 0; sk_pose = 0; sk_dir = 1;
    sk_fall_t = 0;
    run_event(skate_bg, skate_step, skate_draw, 45);
}

/* ================================================================
 * PROVA 2 - FOOT BAG / EMBAIXADINHAS (45 s)
 * Mover o jogador sob a bolinha e apertar o fogo para tocar:
 * bolinha alta = cabeca (100), media = joelho (150), baixa =
 * pe (200), vezes o multiplicador do combo (sobe a cada 5
 * toques seguidos, ate x4). Lados miram o toque; cima levanta
 * mais. Bolinha no chao zera o combo e ela e relancada. A
 * gaivota cruza de tempos em tempos: se a bolinha bate nela,
 * desvia e o combo zera.
 * ================================================================ */
#define FB_GROUND 168
static int fb_px16, fb_bx16, fb_by16, fb_vx, fb_vy;
static int gull_x, gull_y, gull_px, gull_py, fb_draw_px;
static int ball_px, ball_py;
static unsigned char fb_pose, fb_pose_t, fb_drop_t, gull_on;
static unsigned char fb_drawn, ball_drawn, gull_drawn;
static signed char fb_dir, gull_dir;

static void footbag_bg(void)
{
    static const struct rct bg[4] = {
        {0,-86,128,106,COL_BLUE}, {0,20,128,20,COL_GREEN},
        {0,40,128,52,COL_YELLOW}, {0,70,128,2,COL_GREEN}
    };
    draw_rcts(0, 100, bg, 4);
    draw_sun(108, 26);
    draw_palm(14, 140);
    fb_drawn = ball_drawn = gull_drawn = 0;
}

static void footbag_draw(void)
{
    if (gull_drawn)
        erase_box(gull_px - 8, gull_py - 4, 17, 9);
    if (ball_drawn) {
        erase_box(ball_px - 3, ball_py - 3, 7, 7);
        erase_box(ball_px - 4, FB_GROUND - 1, 9, 3);
    }
    if (fb_drawn)
        erase_box(fb_draw_px - 8, FB_GROUND - 19, 17, 21);
    draw_athlete(fb_px16 >> 4, FB_GROUND, fb_pose, fb_dir);
    fb_draw_px = fb_px16 >> 4;
    fb_drawn = 1;
    player_x = fb_draw_px;
    player_y = FB_GROUND;
    rect_fast(ball_x - 3, FB_GROUND, 7, 2, COL_GREEN);  /* sombra */
    rect_fast(ball_x - 2, ball_y - 2, 5, 5, COL_RED);   /* bolinha */
    plot(ball_x, ball_y, COL_YELLOW);
    ball_px = ball_x;
    ball_py = ball_y;
    ball_drawn = 1;
    if (gull_on) {                          /* gaivota */
        int wy = ((frame_no >> 2) & 1) ? gull_y - 3 : gull_y + 2;
        rect_fast(gull_x - 3, gull_y, 7, 3, COL_YELLOW);
        rect_fast(gull_x + (gull_dir > 0 ? 3 : -5), gull_y - 1,
                  3, 2, COL_YELLOW);
        plot(gull_x + (gull_dir > 0 ? 5 : -5), gull_y, COL_RED);
        rect_fast(gull_x - 7, wy, 5, 2, COL_YELLOW);
        rect_fast(gull_x + 2, wy, 5, 2, COL_YELLOW);
        gull_px = gull_x;
        gull_py = gull_y;
        gull_drawn = 1;
    } else
        gull_drawn = 0;
}

static void footbag_toss(void)
{
    fb_bx16 = fb_px16 + ((rnd(33) - 16) << 4);
    fb_by16 = 60 << 4;
    fb_vx = rnd(17) - 8;
    fb_vy = -20;
    fb_drop_t = 0;
}

static void footbag_step(int input, int edge)
{
    if (input & MOVE_LEFT) { fb_px16 -= 40; fb_dir = -1; }
    if (input & MOVE_RIGHT) { fb_px16 += 40; fb_dir = 1; }
    fb_px16 = clampi(fb_px16, 30 << 4, 98 << 4);
    if (fb_pose_t > 0 && --fb_pose_t == 0)
        fb_pose = 0;
    if (gull_on) {
        gull_x += gull_dir * 2;
        if (gull_x < -10 || gull_x > 138)
            gull_on = 0;
    } else if ((frame_no & 63) == 0 && rnd(4) == 0) {
        gull_dir = rnd(2) ? 1 : -1;
        gull_x = gull_dir > 0 ? -8 : 136;
        gull_y = 52 + rnd(36);
        gull_on = 1;
    }
    if (fb_drop_t > 0) {
        if (--fb_drop_t == 0)
            footbag_toss();
        ball_x = fb_bx16 >> 4;
        ball_y = fb_by16 >> 4;
        return;
    }
    fb_vy += 2;                             /* gravidade */
    fb_bx16 += fb_vx;
    fb_by16 += fb_vy;
    if (fb_bx16 < 8 << 4) { fb_bx16 = 8 << 4; fb_vx = -fb_vx; }
    if (fb_bx16 > 120 << 4) { fb_bx16 = 120 << 4; fb_vx = -fb_vx; }
    ball_x = fb_bx16 >> 4;
    ball_y = fb_by16 >> 4;
    if ((edge & MOVE_FIRE) && fb_vy > -6 &&
        absi(ball_x - (fb_px16 >> 4)) <= 11 &&
        ball_y > FB_GROUND - 46 && ball_y < FB_GROUND - 2) {
        int zone = ball_y < FB_GROUND - 32 ? 0 :
                   ball_y < FB_GROUND - 16 ? 1 : 2;
        int mult;
        combo_v++;
        tricks++;
        mult = 1 + combo_v / 5;
        if (mult > 4) mult = 4;
        add_pts((100 + zone * 50) * mult);
        fb_pose = zone == 0 ? 3 : 1;
        fb_pose_t = 10;
        fb_vy = (input & MOVE_UP) ? -52 : -40 - zone * 3;
        fb_vx = (ball_x - (fb_px16 >> 4)) * 2;
        if (input & MOVE_LEFT) fb_vx -= 14;
        if (input & MOVE_RIGHT) fb_vx += 14;
        fb_vx = clampi(fb_vx, -26, 26);
        sfx_start(zone == 2 ? 3 : 1);
        return;
    }
    if (gull_on && absi(ball_x - gull_x) < 8 &&
        absi(ball_y - gull_y) < 6) {        /* gaivota desvia */
        fb_vx = gull_dir * 22;
        fb_vy = -18;
        combo_v = 0;
        sfx_start(5);
    }
    if (ball_y >= FB_GROUND - 2) {          /* caiu no chao */
        fb_by16 = (FB_GROUND - 2) << 4;
        ball_y = FB_GROUND - 2;
        combo_v = 0;
        falls++;
        fb_drop_t = 40;
        sfx_start(2);
    }
}

static void play_footbag(void)
{
    combo_v = 0;
    fb_px16 = 64 << 4;
    fb_pose = 0; fb_pose_t = 0; fb_dir = 1;
    gull_on = 0;
    footbag_toss();
    ball_x = fb_bx16 >> 4;
    ball_y = fb_by16 >> 4;
    run_event(footbag_bg, footbag_step, footbag_draw, 45);
}

/* ================================================================
 * PROVA 3 - SURFE (45 s)
 * A onda rola e o surfista fica no centro: cima/baixo sobem e
 * descem a face, esquerda/direita inclinam para equilibrar (a
 * barra de equilibrio no rodape; se encher, caldo). Perto da
 * crista, fogo = aereo (300); embaixo, fogo = cutback (150);
 * ficar no bolso da onda (perto da espuma que quebra, marcada
 * pela faixa amarela) rende pontos de tubo. Passar da crista
 * sem fogo ou ficar tempo demais na espuma de baixo e caldo.
 * ================================================================ */
static int sf_curl, sf_px, sf_py, foam_x[8];
static unsigned char sf_pose, sf_air_t, sf_fall_t, sf_low_t;
static unsigned char sf_tube_t, sf_drift_t, sf_drawn, foam_y[8];
static signed char sf_h, sf_curl_dir, sf_drift;

static void surf_bg(void)
{
    unsigned char i;
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    draw_sun(16, 26);
    erase_box(0, 40, 128, 152);             /* onda procedural */
    draw_text(2, 182, "EQUIL", COL_YELLOW, 1);
    for (i = 0; i < 8; i++) {
        foam_x[i] = 8 + i * 16;
        foam_y[i] = 96 + (i & 3) * 16;
    }
    sf_drawn = 0;
}

static void surf_draw(void)
{
    unsigned char i;
    int y = 46 + 16 + 48 - sf_h;            /* pes na prancha */
    for (i = 0; i < 8; i++) {               /* espuma rolando */
        rect_fast(foam_x[i], foam_y[i], 10, 2, COL_GREEN);
        foam_x[i] -= 2;
        if (foam_x[i] < -10) {
            foam_x[i] = 128;
            foam_y[i] = 92 + rnd(4) * 16;
        }
        rect_fast(foam_x[i], foam_y[i], 10, 2, COL_YELLOW);
    }
    rect_fast(0, 158, 128, 4, COL_GREEN);   /* faixa do bolso */
    rect_fast(sf_curl, 158, 26, 4, COL_YELLOW);
    if (sf_drawn)
        erase_box(sf_px - 9, sf_py - 20, 19, 24);
    rect_fast(56, y + 1, 17, 2, COL_YELLOW);    /* prancha */
    draw_athlete(64, y + 1, sf_pose, 1);
    player_x = 64;
    player_y = y;
    sf_px = 64;
    sf_py = y;
    sf_drawn = 1;
    rect_fast(34, 182, 60, 5, COL_BLUE);    /* barra de equilibrio */
    rect_fast(63, 182, 2, 5, COL_YELLOW);
    rect_fast(64 + balance_v * 28 / 50 - 1, 181, 3, 7,
              absi(balance_v) > 36 ? COL_RED : COL_GREEN);
}

static void surf_wipeout(void)
{
    falls++;
    sf_fall_t = 50;
    air_state = 2;
    sfx_start(2);
}

static void surf_step(int input, int edge)
{
    if (sf_fall_t > 0) {
        sf_pose = 2;
        if (--sf_fall_t == 0) {
            sf_h = 20;
            balance_v = 0;
            air_state = 0;
            sf_pose = 4;
        }
        return;
    }
    if (sf_air_t > 0) {                     /* aereo sobre a crista */
        sf_pose = 3;
        if (--sf_air_t == 0) {
            sf_h = 26;
            air_state = 0;
            sf_pose = 4;
            sfx_start(5);
        }
        return;
    }
    if (input & MOVE_UP) sf_h++;
    if (input & MOVE_DOWN) sf_h--;
    if (input & MOVE_LEFT) balance_v -= 3;
    if (input & MOVE_RIGHT) balance_v += 3;
    if (--sf_drift_t == 0) {                /* a onda empurra */
        sf_drift_t = 90 + rnd(90);
        sf_drift = rnd(3) - 1;
    }
    if ((frame_no & 1) == 0)
        balance_v += sf_drift + (sf_h > 32) - (sf_h < 8);
    balance_v = clampi(balance_v, -60, 60);
    sf_pose = absi(balance_v) > 18 ? 4 : 0;
    sf_curl += sf_curl_dir;                 /* a quebra anda */
    if (sf_curl < 6 || sf_curl > 96)
        sf_curl_dir = -sf_curl_dir;
    if (absi(sf_curl + 13 - 64) < 22) {     /* no tubo */
        if (++sf_tube_t >= 15) {
            sf_tube_t = 0;
            add_pts(25);
        }
    } else
        sf_tube_t = 0;
    if (edge & MOVE_FIRE) {
        if (sf_h >= 32) {                   /* aereo */
            add_pts(300);
            tricks++;
            sf_air_t = 22;
            air_state = 1;
            sf_h = 44;
            sfx_start(3);
            return;
        }
        if (sf_h <= 14) {                   /* cutback */
            add_pts(150);
            tricks++;
            sf_h = 24;
            balance_v /= 2;
            sfx_start(1);
            return;
        }
    }
    if (sf_h > 42 || absi(balance_v) >= 50) {
        surf_wipeout();
        return;
    }
    if (sf_h < 2) {
        sf_h = 2;
        if (++sf_low_t > 70) {              /* atolou na espuma */
            sf_low_t = 0;
            surf_wipeout();
            return;
        }
    } else
        sf_low_t = 0;
    if (sf_h > 44) sf_h = 44;
    if ((frame_no % 30) == 0)
        add_pts(10);                        /* tempo de onda */
}

static void play_surf(void)
{
    sf_h = 20;
    balance_v = 0;
    sf_pose = 4;
    sf_air_t = sf_fall_t = sf_low_t = sf_tube_t = 0;
    sf_curl = 40; sf_curl_dir = 1;
    sf_drift = 0; sf_drift_t = 60;
    air_state = 0;
    run_event(surf_bg, surf_step, surf_draw, 45);
}

/* ================================================================
 * PROVA 4 - BMX (pista de 900 m contra o relogio, teto 90 s)
 * Direita pedala, esquerda freia, cima salta (bunny hop) e
 * baixo abaixa. Rampas lancam no ar (manobras com direcoes/
 * fogo, uma por comando, precisam terminar antes do pouso);
 * lama na pista freia quem passa por cima; tronco derruba quem
 * bate no chao. Placar: bonus pelo tempo + manobras - quedas
 * (as quedas ja custam o tempo parado).
 * ================================================================ */
#define BMX_GROUND 164
#define BMX_LEN 900
static int bx_dist16, bx_spd, bx_y16, bx_vy, bx_prev_feat;
static int bx_elapsed, bx_px, bx_py;
static unsigned char bx_pose, bx_fall_t, bx_drawn;
static const unsigned char bx_pts[5] = {2, 2, 4, 0, 3};
/* obstaculos a cada 75 m a partir dos 90 m: 0/3 rampa, 1 lama,
 * 2 tronco (ciclo pelo indice) */

static void bmx_bg(void)
{
    static const struct rct bg[5] = {
        {0,-86,128,70,COL_BLUE}, {0,-16,128,44,COL_GREEN},
        {10,-24,34,10,COL_GREEN}, {78,-28,40,14,COL_GREEN},
        {0,28,128,64,COL_YELLOW}
    };
    draw_rcts(0, 100, bg, 5);
    draw_sun(108, 26);
    draw_palm(18, 128);
    draw_palm(104, 128);
    bx_drawn = 0;
}

static void bmx_draw_feat(int sx, int type)
{
    if (type == 1 || type == 2) {
        static const struct rct mud[2] = {
            {0,-2,22,5,COL_BLUE}, {4,-4,14,2,COL_BLUE}
        };
        static const struct rct log_[3] = {
            {0,-8,16,8,COL_RED}, {2,-6,3,3,COL_YELLOW},
            {10,-6,3,3,COL_YELLOW}
        };
        if (type == 1)
            draw_rcts(sx, BMX_GROUND, mud, 2);
        else
            draw_rcts(sx, BMX_GROUND, log_, 3);
    } else {                                /* rampa */
        static const unsigned char rh[18] = {
            0,0,1,2,2,3,4,4,5,6,6,7,8,8,9,10,10,11
        };
        unsigned char i;
        for (i = 0; i < 18; i++)
            rect_fast(sx + i, BMX_GROUND - rh[i], 1, rh[i] + 2,
                      COL_GREEN);
        rect_fast(sx + 16, BMX_GROUND - 13, 4, 3, COL_RED);
    }
}

static void bmx_draw(void)
{
    int i, off = distance_v & 15, y = bx_y16 >> 4;
    rect_fast(0, 140, 128, 2, COL_YELLOW);  /* faixas rolando */
    rect_fast(0, 182, 128, 2, COL_YELLOW);
    for (i = -1; i < 9; i++) {
        rect_fast(i * 16 - off, 140, 8, 2, COL_RED);
        rect_fast(i * 16 - off, 182, 8, 2, COL_RED);
    }
    erase_box(0, BMX_GROUND - 16, 128, 20); /* obstaculos */
    rect_fast(0, BMX_GROUND + 2, 128, 2, COL_GREEN);
    {
        int first = distance_v >= 90 ? (distance_v - 90) / 75 : 0;
        for (i = first; i < first + 3; i++) {
        int fm = 90 + i * 75;
        int sx = 36 + fm - distance_v;
            if (fm < BMX_LEN && sx > -24 && sx < 128)
                bmx_draw_feat(sx, i & 3);
        }
    }
    if (bx_drawn && y != bx_py)
        erase_box(bx_px - 10, bx_py - 22, 21, 26);
    {
        static const struct rct bike[5] = {
            {-8,-4,5,5,COL_BLUE}, {4,-4,5,5,COL_BLUE},
            {-6,-2,1,1,COL_YELLOW}, {6,-2,1,1,COL_YELLOW},
            {-4,-7,9,2,COL_RED}
        };
        draw_rcts(36, y, bike, 5);
    }
    draw_athlete(36, y - 6, bx_pose, 1);
    bx_px = 36;
    bx_py = y;
    bx_drawn = 1;
    player_x = 36;
    player_y = y;
    rect_fast(14, 188, 100, 3, COL_BLUE);   /* progresso */
    rect_fast(14, 188, distance_v / 9, 3, COL_GREEN);
}

static void bmx_crash(void)
{
    falls++;
    bx_fall_t = 45;
    bx_spd = 0;
    air_state = 2;
    sfx_start(2);
}

static void bmx_step(int input, int edge)
{
    if (bx_fall_t > 0) {
        bx_pose = 2;
        if (--bx_fall_t == 0) {
            bx_y16 = BMX_GROUND << 4;
            air_state = 0;
            bx_pose = 0;
        }
        return;
    }
    if (input & MOVE_RIGHT) bx_spd += 2;
    if (input & MOVE_LEFT) bx_spd -= 4;
    if (!(input & MOVE_RIGHT)) bx_spd -= 1; /* atrito */
    bx_spd = clampi(bx_spd, 0, 88);
    bx_dist16 += bx_spd / 4;
    distance_v = bx_dist16 >> 4;
    speed_v = bx_spd;
    if (distance_v >= BMX_LEN) {            /* chegada */
        bx_elapsed = 2700 - time_left;
        time_left = 1;                      /* encerra apos o passo */
        return;
    }
    if (air_state == 1) {
        int p;
        bx_vy += 2;
        bx_y16 += bx_vy;
        if (trk_t > 0)
            trk_t--;
        p = do_tricks(edge, bx_pts);
        if (p >= 0)
            bx_pose = (unsigned char)p;
        if (bx_vy > 0 && bx_y16 >= BMX_GROUND << 4) {
            bx_y16 = BMX_GROUND << 4;
            if (trk_t > 0) {
                bmx_crash();
                return;
            }
            air_state = 0;
            bx_pose = 0;
            sfx_start(5);
        }
        return;
    }
    bx_pose = (input & MOVE_DOWN) ? 2 : 0;
    if ((edge & MOVE_UP) && bx_spd > 18) {  /* bunny hop */
        air_state = 1;
        bx_vy = -30;
        trk_used = 0;
        trk_t = 0;
        sfx_start(3);
        return;
    }
    if (distance_v >= 90) {                 /* obstaculo sob a bike */
        int idx = (distance_v - 90) / 75;
        int fm = 90 + idx * 75;
        int type = idx & 3;
        if (distance_v >= fm && distance_v < fm + 14 &&
            fm != bx_prev_feat) {
            if (type == 1) {                /* lama: freia */
                bx_spd /= 3;
                bx_prev_feat = fm;
                sfx_start(5);
            } else if (type == 2) {         /* tronco: queda */
                bx_prev_feat = fm;
                bmx_crash();
            } else if (distance_v >= fm + 10) { /* rampa: lanca */
                bx_prev_feat = fm;
                if (bx_spd > 30) {
                    air_state = 1;
                    bx_vy = -bx_spd / 2 - 14;
                    trk_used = 0;
                    trk_t = 0;
                    sfx_start(3);
                }
            }
        }
    }
}

static void play_bmx(void)
{
    bx_dist16 = 0;
    distance_v = 0;
    bx_spd = 0;
    bx_y16 = BMX_GROUND << 4;
    bx_vy = 0; bx_pose = 0; bx_fall_t = 0;
    bx_prev_feat = -1;
    bx_elapsed = 0;
    air_state = 0;
    run_event(bmx_bg, bmx_step, bmx_draw, 90);
    if (distance_v >= BMX_LEN) {
        int bonus = 3000 - bx_elapsed / 30 * 30;
        add_pts(bonus < 300 ? 300 : bonus);
    }
}

/* ================================================================
 * TITULO, MENU DE PROVAS, PLACAR E PARTIDA
 * Quem comeca no titulo escolhe o modo de entrada (M/espaco =
 * teclado, fogo = joystick). No menu, cima/baixo escolhem a
 * prova e o fogo comeca. O placar guarda o melhor resultado de
 * cada prova e o total e a soma dos quatro.
 * ================================================================ */
static void draw_backdrop(void)
{
    static const struct rct bg[3] = {
        {0,-100,128,140,COL_BLUE}, {0,40,128,52,COL_YELLOW},
        {0,32,128,8,COL_GREEN}
    };
    cur_event = 0;
    draw_rcts(0, 100, bg, 3);

    draw_sun(110, 18);
    draw_palm(16, 140);
    shadow_text(8, "CALIFORNIA", 2);
    shadow_text(24, "GAMES", 2);
}

static void draw_menu(void)
{
    unsigned char i;
    draw_backdrop();
    draw_athlete(104, 140, 3, -1);
    rect_fast(96, 141, 17, 2, COL_RED);     /* prancha */
    for (i = 0; i < 4; i++) {
        int y = 56 + i * 14;
        if (i == menu_sel) {
            rect_fast(16, y - 3, 96, 12, COL_GREEN);
            draw_text(20, y, ">", COL_YELLOW, 1);
        }
        draw_num(28, y, i + 1, 1, i == menu_sel ? COL_YELLOW
                                                : COL_GREEN);
        draw_text(36, y, ev_names[i], i == menu_sel ? COL_YELLOW
                                                    : COL_GREEN, 1);
        if (ev_done[i])
            draw_num(92, y, ev_score[i], 5,
                     i == menu_sel ? COL_YELLOW : COL_RED);
    }
    draw_text(28, 118, "TOTAL", COL_GREEN, 1);
    draw_num(56, 118, total_score, 6, COL_RED);
    if (ev_done[0] && ev_done[1] && ev_done[2] && ev_done[3])
        draw_text_c(148, "4 PROVAS FEITAS!", COL_RED, 1);
    draw_text_c(164, "CIMA/BAIXO + FOGO", COL_RED, 1);
}

static void menu_screen(void)
{
    int input, prev = 0xFFFF;
    draw_menu();
    for (;;) {
        input = read_input();
        if ((input & MOVE_UP) && !(prev & MOVE_UP)) {
            menu_sel = (menu_sel + 3) & 3;
            draw_menu();
            sfx_start(5);
        }
        if ((input & MOVE_DOWN) && !(prev & MOVE_DOWN)) {
            menu_sel = (menu_sel + 1) & 3;
            draw_menu();
            sfx_start(5);
        }
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    draw_backdrop();
    draw_athlete(64, 140, 3, 1);
    rect_fast(56, 141, 17, 2, COL_RED);
    draw_text_c(156, "SKATE BAG SURFE BMX", COL_RED, 1);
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
            rect_fast(8, 104, 112, 8, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(105, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void finish_event(void)
{
    banner_show("FIM DA PROVA", (int)ev_pts);
    sfx_start(4);
    banner_wait(75);
    if (ev_pts > ev_score[cur_event - 1])
        ev_score[cur_event - 1] = ev_pts;
    ev_done[cur_event - 1] = 1;
    total_score = ev_score[0] + ev_score[1] + ev_score[2] +
                  ev_score[3];
    mirror_score();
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
    title_screen();
    for (;;) {
        menu_screen();
        rng ^= ticks | 1U;
        cur_event = menu_sel + 1;
        if (cur_event == 1)
            play_skate();
        else if (cur_event == 2)
            play_footbag();
        else if (cur_event == 3)
            play_surf();
        else
            play_bmx();
        finish_event();
    }
    return 0;
}

/*
 * DECATHLON MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada no decatlo classico do Atari 2600: as dez provas
 * (100 m, salto em distancia, arremesso de peso, salto em
 * altura, 400 m, 110 m com barreiras, lancamento de disco,
 * salto com vara, lancamento de dardo e 1500 m), o esforco de
 * correr balancando esquerda/direita e o botao para saltar ou
 * lancar com angulo. Nenhum codigo, grafico ou som do cartucho
 * original foi copiado; desenhos, regras numericas e sons sao
 * originais, feitos para o hardware do MC-1000. Credito:
 * Marcelo Coelho Silva. Conjunto MC 1000 Software (conversoes
 * dos principais jogos do Atari 2600).
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * California Games MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, total espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6 porque o estadio se le por cor: ceu azul, arquibancada
 *    e campo verdes, pista vermelha, areia do salto e linhas
 *    amarelas. O RG6/HGR (256x192, 2 cores) daria contornos mais
 *    finos, mas pista, campo, areia e arquibancada virariam o
 *    mesmo branco sobre preto e as dez provas perderiam a
 *    leitura imediata de onde o atleta esta.
 *  - Desenho incremental: ceu/arquibancada desenhados uma vez;
 *    a cada quadro so a faixa do campo/pista e repintada (com
 *    as marcas rolando) e a caixa anterior do atleta e apagada
 *    repintando o fundo procedural.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q e o baixo); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco fogo). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *  - As dez provas dividem um motor so (corrida com balanco,
 *    corrida de aproximacao + angulo, lancamento com forca +
 *    angulo, salto sobre sarrafo), que e o que faz tudo caber
 *    na maquina base de 16 KB.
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
    {'A', {2,5,7,5,5}}, {'B', {6,5,6,5,6}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}}, {'J', {1,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}},
    {'Y', {5,5,2,2,2}},
    {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'>', {4,2,1,2,4}},
    {'/', {1,1,2,4,4}}, {'.', {0,0,0,0,2}}, {':', {0,2,0,2,0}},
    {'+', {0,2,7,2,0}},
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
    {-2,-15,5,4,COL_YELLOW}, {-2,-15,5,2,COL_BLUE},
    {-3,-11,6,5,COL_BLUE}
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
    {-3,-6,3,6,COL_YELLOW}, {1,-6,3,6,COL_YELLOW},
    {-3,-1,3,1,COL_RED}, {1,-1,3,1,COL_YELLOW}
};
static const struct rct ath_legs_k[4] = {
    {-3,-6,3,6,COL_YELLOW}, {0,-6,6,2,COL_YELLOW},
    {5,-6,2,2,COL_RED}, {-3,-1,3,1,COL_YELLOW}
};
static const struct rct ath_legs_c[4] = {
    {-4,-3,3,3,COL_YELLOW}, {1,-3,3,3,COL_YELLOW},
    {-4,-1,3,1,COL_RED}, {1,-1,3,1,COL_YELLOW}
};
static const struct rct *ath_legs[5] = {
    ath_legs_n, ath_legs_k, ath_legs_c, ath_legs_n, ath_legs_n
};

static void draw_athlete(int x, int y, unsigned char pose, int dir)
{
    int oy = pose == 2 ? y + 3 : y;
    draw_rcts(x, oy, ath_base, 3);
    rect_fast(x + (dir > 0 ? 2 : -4), oy - 14, 2, 1, COL_BLUE);
    draw_rcts(x, oy, ath_arms[pose], 2);
    draw_rcts(x, y, ath_legs[pose], 4);
}

static void draw_sun(int x, int y)
{
    rect_fast(x - 4, y - 2, 9, 5, COL_YELLOW);
    rect_fast(x - 2, y - 4, 5, 9, COL_YELLOW);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int cur_event;              /* 0 menu, 1..10 provas */
int menu_sel;               /* 0 decatlo completo, 1..10 prova avulsa */
unsigned int ev_score[10];  /* melhor placar de cada prova */
unsigned char ev_done[10];
unsigned int total_score;
unsigned int ev_pts;        /* pontos da prova em andamento */
int time_left;              /* teto de passos da prova */
int player_x, player_y;     /* atleta (pes) */
int speed_v;                /* velocidade /10 m/s (0..118) */
int power_v;                /* forca do lancamento 0..100 */
int distance_v;             /* metros percorridos na prova */
int dist16;                 /* distancia fixa /16 m */
int phase_v;                /* 0 prepara 1 corre 2 angulo 3 voo 4 resultado */
int angle_v;                /* angulo de salto/lancamento */
int mark_v;                 /* melhor marca da prova (cm) */
int last_mark;              /* marca da tentativa (cm, -1 falta) */
int attempts_v;             /* tentativa atual */
int bar_v;                  /* altura do sarrafo (cm) */
int air_state;              /* 0 chao, 1 no ar */
int stamina_v;              /* folego 0..1000 (400 m e 1500 m) */
int decathlon_mode;         /* 1 = dez provas em sequencia */
int falls;                  /* barreiras derrubadas / faltas */

static unsigned int rng;
static int frame_no;
static unsigned int last_ticks_g;
static unsigned char banner_t;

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

/* tipos de prova */
#define T_RUN   0
#define T_HURD  1
#define T_LONG  2
#define T_THROW 3
#define T_JAV   4
#define T_HIGH  5
#define T_POLE  6

static const char *ev_names[10] = {
    "100M", "DISTANCIA", "PESO", "ALTURA", "400M",
    "BARREIRAS", "DISCO", "VARA", "DARDO", "1500M"
};
static const char *ev_hints[10] = {
    "ALTERNE O/P", "FOGO NA TABUA", "FORCA E ANGULO",
    "FOGO NO SARRAFO", "ALTERNE O/P + FOLEGO",
    "FOGO NAS BARREIRAS", "FORCA E ANGULO",
    "FOGO E FOGO NO TOPO", "FOGO NA LINHA",
    "ALTERNE O/P + FOLEGO"
};
static const unsigned char ev_type[10] = {
    T_RUN, T_LONG, T_THROW, T_HIGH, T_RUN,
    T_HURD, T_THROW, T_POLE, T_JAV, T_RUN
};
/* alvo: chegada (corrida) ou tabua/linha/sarrafo (aproximacao) */
static const int ev_target[10] = {
    100, 30, 0, 28, 400, 110, 0, 30, 32, 1500
};
/* compressao de distancia das corridas longas (tempo de jogo) */
static const unsigned char ev_scale[10] = {
    1, 1, 1, 1, 2, 1, 1, 1, 1, 6
};

#define GROUND_Y 160
#define ATH_X    36

static int ev_idx;          /* cur_event - 1 */
static int elapsed;         /* passos da prova (30/s) */
static int ready_t, result_t, go_t;
static int last_side;       /* ultimo lado do balanco */
static unsigned char pose_v;
static int ath_x, ath_y, ath_px, ath_py;
static unsigned char ath_drawn;
static int jump_t;          /* barreiras: passo do salto */
static int next_hurdle;     /* metros da proxima barreira */
static int prop_x;          /* x da tabua/linha/sarrafo */
static int flight_t, flight_total;
static int fly_x0, fly_x1, fly_peak;
static int obj_x, obj_y, obj_px, obj_py;
static unsigned char obj_drawn, obj_kind; /* 1 peso 2 disco 3 dardo */
static int achieved_v;      /* altura alcancada (cm) */
static int fails_v;
static unsigned char bar_fallen, pole_boost, banner_drawn;
static int takeoff16;       /* dist16 no instante do salto/lancamento */
static int hud_pts, hud_right;

/* sin(2*angulo)*100, angulo 0..60 de 5 em 5 */
static const unsigned char sin2_tab[13] = {
    0, 17, 34, 50, 64, 77, 87, 94, 98, 100, 98, 94, 87
};

/* alcance (cm) de um projetil: v em /10 m/s, k calibra a prova */
static int range_cm(int v, int angle, int k)
{
    unsigned int uv = (unsigned int)(v > 250 ? 250 : v);
    unsigned int sq = (uv * uv) >> 4;
    int s = sin2_tab[clampi(angle / 5, 0, 12)];
    /* divide antes de multiplicar: sq*s estouraria 16 bits */
    return (int)(((sq / (unsigned int)k) * (unsigned int)s) >> 2);
}

static int pts_cap(int pts)
{
    return clampi(pts, 0, 1100);
}

/* pontos a partir da melhor marca (cm) das provas de campo */
static int field_pts(int mark)
{
    if (mark <= 0)
        return 0;
    switch (cur_event) {
    case 2:  return pts_cap((mark - 350) * 12 / 5);        /* distancia */
    case 3:  return pts_cap((mark - 900) * 6 / 7);         /* peso */
    case 4:  return pts_cap((mark - 140) * 15);            /* altura */
    case 7:  return pts_cap((mark - 2500) / 25 * 6);       /* disco */
    case 8:  return pts_cap((mark - 300) * 5);             /* vara */
    case 9:  return pts_cap((mark - 3000) / 10 * 19 / 10); /* dardo */
    }
    return 0;
}

/* pontos das corridas pelo tempo (passos de 1/30 s) */
static int run_pts(int steps)
{
    switch (cur_event) {
    case 1:  return pts_cap(2500 - steps * 5);        /* 100 m */
    case 5:  return pts_cap(2250 - steps * 2);        /* 400 m x2 */
    case 6:  return pts_cap(2200 - steps * 3);        /* barreiras */
    case 10: return pts_cap(2350 - steps * 6 / 5);    /* 1500 m x6 */
    }
    return 0;
}

/* apaga uma caixa repintando o fundo procedural do estadio */
static int eb_x, eb_w, eb_y, eb_y1;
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
    eb_x = x; eb_w = w; eb_y = y; eb_y1 = y + h;
    band(14, 64, COL_BLUE);         /* ceu */
    band(64, 92, COL_GREEN);        /* arquibancada */
    band(92, 96, COL_YELLOW);       /* muro */
    band(96, 134, COL_GREEN);       /* campo */
    band(134, 180, COL_RED);        /* pista */
    band(180, 192, COL_BLUE);       /* rodape */
    if (y < 92 && eb_y1 > 64) {     /* torcida */
        for (py = 68; py < 90; py += 4)
            if (py >= y && py < eb_y1)
                for (px = x; px < x + w; px++)
                    if (((px + py) & 3) == 0)
                        plot(px, py, (px & 4) ? COL_YELLOW
                                              : COL_RED);
    }
    if (x < 122 && x + w > 104 && y < 34 && eb_y1 > 16)
        draw_sun(112, 24);
}

static void stadium_bg(void)
{
    rect_fast(0, HUD_H, 128, 50, COL_BLUE);         /* ceu */
    draw_sun(112, 24);
    erase_box(0, 64, 128, 128);                     /* resto */
    ath_drawn = 0;
    obj_drawn = 0;
}

/* ---------------- HUD e avisos ---------------- */
static void hud_val(int x, int w, unsigned int v, int digits)
{
    rect_fast(x, 4, w, 5, COL_BLUE);
    draw_num(x, 4, v, digits, COL_YELLOW);
}

static int hud_right_val(void)
{
    if (ev_type[ev_idx] == T_HIGH || ev_type[ev_idx] == T_POLE)
        return bar_v;
    if (ev_type[ev_idx] == T_RUN || ev_type[ev_idx] == T_HURD)
        return elapsed / 30;
    return attempts_v;
}

static void hud_draw(int force)
{
    int r;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 4, ev_names[ev_idx], COL_GREEN, 1);
        draw_text(52, 4, "PTS", COL_GREEN, 1);
        draw_text(88, 4,
                  ev_type[ev_idx] == T_HIGH ||
                  ev_type[ev_idx] == T_POLE ? "SARRAFO" :
                  ev_type[ev_idx] == T_RUN ||
                  ev_type[ev_idx] == T_HURD ? "TEMPO" : "TENT",
                  COL_GREEN, 1);
        hud_pts = hud_right = -1;
    }
    if ((int)ev_pts != hud_pts) {
        hud_pts = (int)ev_pts;
        hud_val(64, 20, ev_pts, 5);
    }
    r = hud_right_val();
    if (r != hud_right) {
        hud_right = r;
        if (ev_type[ev_idx] == T_HIGH || ev_type[ev_idx] == T_POLE) {
            rect_fast(104, 4, 24, 5, COL_BLUE);
            draw_num(104, 4, (unsigned int)(r / 100), 1, COL_YELLOW);
            plot(108, 8, COL_YELLOW);
            draw_num(110, 4, (unsigned int)(r % 100), 2, COL_YELLOW);
        } else
            hud_val(112, 12, (unsigned int)r, 2);
    }
}

static void shadow_text(int y, const char *txt, int scale)
{
    draw_text_c(y + 2, txt, COL_RED, scale);
    draw_text_c(y, txt, COL_YELLOW, scale);
}

/* marca em metros: 07.42M / 20.15M */
static void draw_mark_c(int y, int cm, unsigned char c)
{
    draw_num(52, y, (unsigned int)(cm / 100), 2, c);
    plot(60, y + 4, c);
    draw_num(64, y, (unsigned int)(cm % 100), 2, c);
    draw_text(72, y, "M", c, 1);
}

static void banner_box(int h)
{
    rect_fast(10, 66, 108, h, COL_GREEN);
    rect_fast(12, 68, 104, h - 4, COL_BLUE);
}

static void banner_show(const char *txt, const char *sub)
{
    banner_box(32);
    draw_text_c(74, txt, COL_YELLOW, 1);
    if (sub)
        draw_text_c(86, sub, COL_GREEN, 1);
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

/* ---------------- desenho da prova ---------------- */
static int bar_y(void)
{
    if (cur_event == 8)
        return 158 - (bar_v - 300) / 4;
    return 158 - (bar_v - 140) / 2;
}

static void draw_ground(void)
{
    int type = ev_type[ev_idx];
    int i, off;
    /* faixa campo+pista repintada a cada quadro (marcas rolam) */
    rect_fast(0, 100, 128, 34, COL_GREEN);
    rect_fast(0, 134, 128, 46,
              type == T_THROW ? COL_GREEN : COL_RED);
    if (type == T_THROW) {
        /* circulo de lancamento e setor */
        rect_fast(22, 156, 30, 3, COL_YELLOW);
        for (i = 0; i < 16; i++)
            plot(52 + i * 4, 158 - i, COL_YELLOW);
        return;
    }
    /* linhas da raia e tracinhos rolando com a distancia */
    rect_fast(0, 140, 128, 2, COL_YELLOW);
    rect_fast(0, 172, 128, 2, COL_YELLOW);
    off = (dist16 >> 1) & 15;
    for (i = -1; i < 9; i++)
        rect_fast(i * 16 - off, 154, 8, 2, COL_YELLOW);
    if (type == T_HURD) {
        int k;
        for (k = 0; k < 10; k++) {
            int hm = 14 + k * 9;
            int hx = ATH_X + ((hm << 4) - dist16) / 2;
            if (hx > -6 && hx < 128) {
                rect_fast(hx, 146, 8, 3, COL_YELLOW);
                rect_fast(hx, 146, 2, 14, COL_BLUE);
                rect_fast(hx + 6, 146, 2, 14, COL_BLUE);
            }
        }
    }
    if (type == T_LONG || type == T_JAV ||
        type == T_HIGH || type == T_POLE) {
        int px = phase_v >= 3 ? prop_x
                 : ATH_X + ((ev_target[ev_idx] << 4) - dist16) / 2;
        prop_x = px;
        if (type == T_LONG) {
            if (px < 128) {
                rect_fast(px, 148, 4, 16, COL_YELLOW);  /* tabua */
                if (px + 4 < 128)
                    rect_fast(px + 4, 148, 128 - px - 4, 16,
                              COL_YELLOW);              /* areia */
                rect_fast(px + 4, 148, 128 - px - 4, 2, COL_GREEN);
            }
        } else if (type == T_JAV) {
            if (px >= 0 && px < 128) {
                rect_fast(px, 140, 3, 34, COL_YELLOW);  /* linha */
                if (px + 3 < 128)
                    rect_fast(px + 3, 134, 128 - px - 3, 40,
                              COL_GREEN);               /* campo */
            }
        } else {
            int by = bar_y();
            if (px > -30 && px < 140) {
                rect_fast(px + 8, 146, 34, 16, COL_BLUE); /* colchao */
                rect_fast(px - 16, by, 3, GROUND_Y - by, COL_YELLOW);
                rect_fast(px + 20, by, 3, GROUND_Y - by, COL_YELLOW);
                if (!bar_fallen)
                    rect_fast(px - 16, by, 39, 2, COL_RED);
                else
                    rect_fast(px - 8, 152, 30, 2, COL_RED);
            }
        }
    }
}

static unsigned char bars_drawn;
static void draw_bars(void)
{
    int type = ev_type[ev_idx];
    int v = type == T_THROW ? power_v : speed_v;
    if (!bars_drawn) {
        bars_drawn = 1;
        rect_fast(0, 180, 128, 12, COL_BLUE);
        draw_text(2, 183, type == T_THROW ? "FORCA" : "VEL",
                  COL_GREEN, 1);
        if (cur_event == 5 || cur_event == 10)
            draw_text(90, 183, "FOLEGO", COL_GREEN, 1);
    }
    rect_fast(26, 183, 60, 5, COL_GREEN);
    rect_fast(26, 183, v * 60 / 120, 5,
              v > 95 ? COL_RED : COL_YELLOW);
    if (cur_event == 5 || cur_event == 10) {
        rect_fast(90, 189, 36, 2, COL_GREEN);
        rect_fast(90, 189, stamina_v * 36 / 1000, 2,
                  stamina_v > 250 ? COL_YELLOW : COL_RED);
    } else if (phase_v == 2) {
        rect_fast(88, 183, 40, 5, COL_BLUE);
        draw_text(90, 183, "ANG", COL_GREEN, 1);
        draw_num(104, 183, (unsigned int)angle_v, 2, COL_YELLOW);
    }
}

static void draw_obj(void)
{
    if (obj_kind == 1) {                    /* peso */
        rect_fast(obj_x, obj_y, 4, 4, COL_BLUE);
        plot(obj_x + 1, obj_y + 1, COL_YELLOW);
    } else if (obj_kind == 2) {             /* disco */
        rect_fast(obj_x, obj_y, 7, 2, COL_YELLOW);
        rect_fast(obj_x + 2, obj_y - 1, 3, 1, COL_RED);
    } else if (obj_kind == 3) {             /* dardo */
        int i;
        for (i = 0; i < 10; i++)
            plot(obj_x + i, obj_y - i / 3, COL_YELLOW);
        plot(obj_x + 10, obj_y - 3, COL_RED);
    }
    obj_px = obj_x;
    obj_py = obj_y;
    obj_drawn = 1;
}

static void event_draw(void)
{
    if (ath_drawn && ath_py < 124)
        banner_drawn = 0;
    if (ath_drawn)
        erase_box(ath_px - 9, ath_py - 22, 19, 26);
    if (obj_drawn)
        erase_box(obj_px - 2, obj_py - 4, 16, 10);
    draw_ground();
    if (phase_v == 0)
        draw_text_c(112, "PREPARA", COL_YELLOW, 1);
    else if (go_t > 0)
        draw_text_c(112, "VAI!", COL_YELLOW, 1);
    if (phase_v == 2)                      /* mira do angulo */
        rect_fast(ath_x + 6, ath_y - 22, angle_v / 2, 3, COL_YELLOW);
    if (ev_type[ev_idx] == T_POLE && phase_v == 3) {
        int i;                              /* vara dobrada */
        for (i = 0; i < 14; i++)
            plot(ath_x + 4 + i, ath_y - i * 2 + i * i / 12,
                 COL_YELLOW);
    }
    if (obj_kind && phase_v >= 3)
        draw_obj();
    draw_athlete(ath_x, ath_y, pose_v, 1);
    player_x = ath_x;
    player_y = ath_y;
    ath_px = ath_x;
    ath_py = ath_y;
    ath_drawn = 1;
    draw_bars();
    if (phase_v == 4 && !banner_drawn) {
        banner_drawn = 1;
        banner_box(32);
        if (last_mark < 0)
            draw_text_c(78, "FALTA!", COL_RED, 1);
        else if (ev_type[ev_idx] == T_HIGH ||
                 ev_type[ev_idx] == T_POLE) {
            draw_text_c(74, bar_fallen ? "DERRUBOU" : "PASSOU!",
                        bar_fallen ? COL_RED : COL_YELLOW, 1);
            draw_mark_c(86, bar_v, COL_GREEN);
        } else if (ev_type[ev_idx] == T_RUN ||
                   ev_type[ev_idx] == T_HURD) {
            draw_text_c(74, "TEMPO", COL_GREEN, 1);
            draw_num(48, 86, (unsigned int)(elapsed / 30), 2,
                     COL_YELLOW);
            plot(56, 90, COL_YELLOW);
            draw_num(60, 86, (unsigned int)((elapsed % 30) / 3), 1,
                     COL_YELLOW);
            draw_text(66, 86, "S", COL_YELLOW, 1);
        } else
            draw_mark_c(80, last_mark, COL_YELLOW);
    }
}

/* ---------------- mecanica ---------------- */
static void reset_attempt(void)
{
    dist16 = 0;
    distance_v = 0;
    speed_v = 0;
    power_v = 0;
    angle_v = 0;
    elapsed = 0;
    last_side = 0;
    jump_t = 0;
    next_hurdle = 14;
    ath_x = ATH_X;
    ath_y = GROUND_Y;
    pose_v = 0;
    air_state = 0;
    obj_kind = 0;
    bar_fallen = 0;
    pole_boost = 0;
    banner_drawn = 0;
    phase_v = 0;
    ready_t = 30;
    go_t = 0;
    prop_x = 200;
    stamina_v = 1000;
}

static void start_event_state(void)
{
    ev_idx = cur_event - 1;
    ev_pts = 0;
    mark_v = 0;
    last_mark = 0;
    attempts_v = 1;
    fails_v = 0;
    falls = 0;
    bar_v = cur_event == 4 ? 170 : cur_event == 8 ? 400 : 0;
    reset_attempt();
}

/* balanco esquerda/direita: alternar acelera, repetir quase nada */
static void waggle(int edge, int gain, int *value, int cap)
{
    int side = (edge & MOVE_LEFT) ? 1 : (edge & MOVE_RIGHT) ? 2 : 0;
    if (!side)
        return;
    if (side != last_side) {
        *value += gain;
        last_side = side;
        pose_v = side == 1 ? 1 : 4;
    } else
        *value += 1;
    if (*value > cap)
        *value = cap;
}

static void advance_run(void)
{
    int scale = ev_type[ev_idx] == T_RUN ? ev_scale[ev_idx] : 1;
    dist16 += (speed_v * scale + 9) / 18;
    distance_v = dist16 >> 4;
}

static void enter_result(int mark)
{
    last_mark = mark;
    phase_v = 4;
    result_t = 70;
    banner_drawn = 0;
    air_state = 0;
    pose_v = mark < 0 ? 2 : 3;
    if (mark > mark_v &&
        ev_type[ev_idx] != T_RUN && ev_type[ev_idx] != T_HURD &&
        ev_type[ev_idx] != T_HIGH && ev_type[ev_idx] != T_POLE) {
        mark_v = mark;
        ev_pts = (unsigned int)field_pts(mark_v);
    }
    mirror_score();
    sfx_start(mark < 0 ? 2 : 1);
}

/* fim da tentativa: proxima, sarrafo sobe ou prova acaba */
static void after_result(void)
{
    int type = ev_type[ev_idx];
    if (type == T_RUN || type == T_HURD) {
        time_left = 1;
        return;
    }
    if (type == T_HIGH || type == T_POLE) {
        if (bar_fallen) {
            fails_v++;
            if (fails_v >= 3) {
                time_left = 1;
                return;
            }
        } else {
            mark_v = bar_v;
            ev_pts = (unsigned int)field_pts(mark_v);
            bar_v += type == T_POLE ? 20 : 5;
            fails_v = 0;
            if (bar_v > (type == T_POLE ? 560 : 230)) {
                time_left = 1;
                return;
            }
        }
        attempts_v++;
        reset_attempt();
        return;
    }
    if (attempts_v >= 3) {
        time_left = 1;
        return;
    }
    attempts_v++;
    reset_attempt();
}

/* deslocamento vertical da parabola no passo t */
static int arc_off(int t, int total, int peak)
{
    int half = total / 2;
    int d = t < half ? half - t : t - half;
    return peak * d * d / (half * half);
}

static void launch_field(void)
{
    int type = ev_type[ev_idx];
    int v, k, mark;
    takeoff16 = dist16;
    if (type == T_LONG) {
        int gap_cm = ((ev_target[ev_idx] << 4) - dist16) * 100 / 16;
        if (gap_cm < -20) {                 /* passou da tabua */
            falls++;
            enter_result(-1);
            return;
        }
        mark = range_cm(speed_v, angle_v, 22) - gap_cm;
        if (mark < 100)
            mark = 100;
        fly_x0 = ath_x;
        fly_x1 = ath_x + mark / 12;
        if (fly_x1 > 118)
            fly_x1 = 118;
        fly_peak = 12 + angle_v / 2;
        flight_total = 16 + angle_v / 2;
        obj_kind = 0;
    } else if (type == T_JAV) {
        int gap_cm = ((ev_target[ev_idx] << 4) - dist16) * 100 / 16;
        if (gap_cm < 0) {                   /* passou da linha */
            falls++;
            enter_result(-1);
            return;
        }
        v = speed_v + 80;
        mark = range_cm(v, angle_v, 8);
        obj_kind = 3;
        fly_x0 = ath_x + 6;
        fly_x1 = 36 + mark / 100;
        fly_peak = 20 + angle_v;
        flight_total = 34;
    } else {                                /* peso / disco */
        if (cur_event == 7 && angle_v > 55) {   /* fora do setor */
            falls++;
            enter_result(-1);
            return;
        }
        if (cur_event == 3) {
            v = 60 + power_v * 6 / 5;       /* ate 18 m/s */
            k = 25;
            obj_kind = 1;
        } else {
            v = 90 + power_v * 8 / 5;       /* ate 25 m/s */
            k = 15;
            obj_kind = 2;
        }
        mark = range_cm(v, angle_v, k);
        fly_x1 = 36 + mark / (cur_event == 3 ? 25 : 80);
        fly_x0 = ath_x + 6;
        fly_peak = 14 + angle_v / 2;
        flight_total = 30;
    }
    if (fly_x1 > 120)
        fly_x1 = 120;
    last_mark = mark;
    flight_t = 0;
    phase_v = 3;
    air_state = 1;
    pose_v = 3;
    sfx_start(3);
}

static void launch_bar(void)
{
    int type = ev_type[ev_idx];
    int gap_cm = ((ev_target[ev_idx] << 4) - dist16) * 100 / 16;
    int timing = absi(gap_cm - 150) / (type == T_POLE ? 2 : 4);
    prop_x = ATH_X + ((ev_target[ev_idx] << 4) - dist16) / 2;
    if (type == T_HIGH)
        achieved_v = 150 + speed_v / 2 - timing;
    else
        achieved_v = 330 + speed_v * 17 / 10 - timing;
    fly_x0 = ath_x;
    fly_x1 = prop_x + 26;
    if (fly_x1 > 118)
        fly_x1 = 118;
    fly_peak = GROUND_Y -
        (type == T_POLE ? (achieved_v - 300) / 4
                        : (achieved_v - 140) / 2);
    flight_total = 36;
    flight_t = 0;
    phase_v = 3;
    air_state = 1;
    pose_v = 3;
    sfx_start(3);
}

static void event_step(int input, int edge)
{
    int type = ev_type[ev_idx];
    if (go_t > 0)
        go_t--;
    if (phase_v == 0) {                     /* prepara */
        if (--ready_t <= 0) {
            phase_v = 1;
            go_t = 20;
            sfx_start(5);
        }
        return;
    }
    if (phase_v == 4) {                     /* resultado */
        if (--result_t <= 0) {
            erase_box(10, 66, 108, 32);
            after_result();
        }
        return;
    }
    if (phase_v == 3) {                     /* voo */
        int t = ++flight_t;
        int half = flight_total / 2;
        int x = fly_x0 + (fly_x1 - fly_x0) * t / flight_total;
        int y;
        if (type == T_HIGH || type == T_POLE) {
            y = fly_peak + arc_off(t, flight_total,
                                   GROUND_Y - fly_peak);
            ath_x = x;
            ath_y = y;
            if (type == T_POLE && (edge & MOVE_FIRE) &&
                t > half - 6 && t < half + 6 && !pole_boost) {
                pole_boost = 1;
                achieved_v += 15;
                fly_peak -= 4;
                sfx_start(1);
            }
            if (t >= flight_total) {
                ath_y = GROUND_Y;
                bar_fallen = achieved_v < bar_v;
                if (bar_fallen)
                    falls++;
                enter_result(bar_fallen ? -2 : bar_v);
                last_mark = bar_v;
            }
        } else if (type == T_LONG) {
            ath_x = x;
            ath_y = GROUND_Y - fly_peak +
                    arc_off(t, flight_total, fly_peak);
            if (t >= flight_total) {
                ath_y = GROUND_Y;
                enter_result(last_mark);
            }
        } else {
            obj_x = x;
            obj_y = GROUND_Y - 14 - fly_peak +
                    arc_off(t, flight_total, fly_peak);
            pose_v = 4;
            if (t >= flight_total) {
                obj_y = GROUND_Y - 2;
                enter_result(last_mark);
            }
        }
        return;
    }
    if (phase_v == 2) {                     /* angulo subindo */
        angle_v += type == T_THROW ? 3 : 5;
        if (angle_v > 60)
            angle_v = 60;
        if (type != T_THROW) {
            if (speed_v > 0)
                speed_v--;
            advance_run();
            pose_v = (frame_no & 4) ? 1 : 0;
        }
        if (!(input & MOVE_FIRE))
            launch_field();
        return;
    }
    /* fase 1: correr / juntar forca */
    elapsed++;
    if (type == T_THROW) {
        waggle(edge, 6, &power_v, 100);
        if ((frame_no & 1) && power_v > 0)
            power_v--;
        if ((edge & MOVE_FIRE) && power_v > 10) {
            phase_v = 2;
            angle_v = 0;
        }
        return;
    }
    waggle(edge, 8, &speed_v, 118);
    if (speed_v > 0)
        speed_v--;                          /* atrito */
    if (cur_event == 5 || cur_event == 10) {
        if (speed_v > 80)
            stamina_v -= (speed_v - 70) / 4;
        else if (speed_v < 65 && stamina_v < 1000)
            stamina_v += 3;
        if (stamina_v <= 0) {
            stamina_v = 0;
            if (speed_v > 62)
                speed_v = 62;
        }
    }
    advance_run();
    pose_v = speed_v > 8 ? ((frame_no & 4) ? 1 : 0) : 0;
    if (type == T_HURD) {
        if ((edge & MOVE_FIRE) && jump_t == 0 && speed_v > 30) {
            jump_t = 1;
            air_state = 1;
            sfx_start(3);
        }
        if (jump_t > 0) {
            int d = jump_t < 8 ? 8 - jump_t : jump_t - 8;
            ath_y = GROUND_Y - 18 + 18 * d * d / 64;
            if (++jump_t > 16) {
                jump_t = 0;
                ath_y = GROUND_Y;
                air_state = 0;
            }
        }
        if (next_hurdle <= 95 && dist16 >= (next_hurdle << 4)) {
            if (!(jump_t >= 3 && jump_t <= 13)) {
                speed_v = speed_v * 55 / 100;   /* derrubou */
                falls++;
                sfx_start(2);
            } else
                sfx_start(1);
            next_hurdle += 9;
        }
    }
    if (type == T_RUN || type == T_HURD) {
        if (distance_v >= ev_target[ev_idx]) {
            ev_pts = (unsigned int)run_pts(elapsed);
            enter_result(elapsed);
            last_mark = elapsed;
        }
        return;
    }
    /* aproximacao: fogo inicia o angulo ou o salto do sarrafo */
    if (edge & MOVE_FIRE) {
        if (type == T_HIGH || type == T_POLE) {
            if (speed_v > 25)
                launch_bar();
        } else if (speed_v > 25) {
            phase_v = 2;
            angle_v = 0;
        }
    }
    if (distance_v > ev_target[ev_idx] + 12 &&
        (type == T_LONG || type == T_JAV ||
         type == T_HIGH || type == T_POLE)) {
        falls++;                            /* correu demais */
        enter_result(-1);
    }
}

/* loop comum da prova */
static void play_event(void)
{
    start_event_state();
    bars_drawn = 0;
    time_left = 180 * 30;
    stadium_bg();
    hud_draw(1);
    banner_show(ev_names[ev_idx], ev_hints[ev_idx]);
    banner_wait(50);
    erase_box(10, 66, 108, 32);
    last_ticks_g = ticks;
    {
        int prev_input = 0xFFFF;
        while (time_left > 0) {
            int input = read_input();
            int edge = input & ~prev_input;
            unsigned int now = ticks;
            int dt = (int)((now - last_ticks_g) / 12U), s;
            last_ticks_g = now;
            if (dt < 1) dt = 1;
            if (dt > 3) dt = 3;
            prev_input = input;
            for (s = 0; s < dt && time_left > 0; s++) {
                event_step(input, s == 0 ? edge : 0);
                time_left--;
            }
            event_draw();
            hud_draw(0);
            sfx_tick(dt);
            frame_wait();
            frame_no++;
        }
    }
    sound_off();
}


/* ================================================================
 * TITULO, MENU DE PROVAS, PLACAR E PARTIDA
 * Quem comeca no titulo escolhe o modo de entrada (M/espaco =
 * teclado, fogo = joystick). No menu, cima/baixo/esquerda/
 * direita escolhem entre o decatlo completo (as dez provas em
 * sequencia, placar zerado) e cada prova avulsa (vale o melhor
 * resultado guardado). O total e a soma dos dez placares.
 * ================================================================ */
static void draw_backdrop(void)
{
    cur_event = 0;
    rect_fast(0, 0, 128, 140, COL_BLUE);
    rect_fast(0, 140, 128, 20, COL_GREEN);
    rect_fast(0, 160, 128, 32, COL_RED);
    rect_fast(0, 160, 128, 2, COL_YELLOW);
    rect_fast(0, 188, 128, 2, COL_YELLOW);
    draw_sun(112, 18);
    shadow_text(6, "DECATHLON", 2);
}

static void draw_menu_item(int i)
{
    int x, y;
    unsigned char fg = i == menu_sel ? COL_YELLOW : COL_GREEN;
    if (i == 0) {
        rect_fast(14, 36, 100, 12,
                  menu_sel == 0 ? COL_GREEN : COL_BLUE);
        draw_text_c(39, "DECATLO COMPLETO", fg, 1);
        return;
    }
    x = (i & 1) ? 8 : 68;
    y = 56 + ((i - 1) / 2) * 14;
    rect_fast(x - 4, y - 3, 60, 12,
              i == menu_sel ? COL_GREEN : COL_BLUE);
    if (i == menu_sel)
        draw_text(x - 2, y, ">", COL_YELLOW, 1);
    draw_num(x + 4, y, (unsigned int)i, 2, fg);
    draw_text(x + 14, y, ev_names[i - 1], fg, 1);
}

static void draw_menu_best(void)
{
    rect_fast(8, 128, 112, 9, COL_BLUE);
    draw_text(8, 130, "MELHOR", COL_GREEN, 1);
    if (menu_sel > 0 && ev_done[menu_sel - 1])
        draw_num(36, 130, ev_score[menu_sel - 1], 5, COL_YELLOW);
    else
        draw_text(36, 130, "-----", COL_GREEN, 1);
    draw_text(64, 130, "TOTAL", COL_GREEN, 1);
    draw_num(88, 130, total_score, 6, COL_YELLOW);
}

static void draw_menu(void)
{
    unsigned char i;
    draw_backdrop();
    draw_athlete(112, 176, 1, 1);
    for (i = 0; i <= 10; i++)
        draw_menu_item(i);
    draw_menu_best();
}

static void menu_screen(void)
{
    int input, prev = 0xFFFF, old;
    draw_menu();
    for (;;) {
        input = read_input();
        old = menu_sel;
        if ((input & MOVE_DOWN) && !(prev & MOVE_DOWN))
            menu_sel = menu_sel == 0 ? 1 :
                       menu_sel <= 8 ? menu_sel + 2 : 0;
        if ((input & MOVE_UP) && !(prev & MOVE_UP))
            menu_sel = menu_sel == 0 ? 9 :
                       menu_sel >= 3 ? menu_sel - 2 : 0;
        if (((input & MOVE_LEFT) && !(prev & MOVE_LEFT)) ||
            ((input & MOVE_RIGHT) && !(prev & MOVE_RIGHT))) {
            if (menu_sel > 0)
                menu_sel = (menu_sel & 1) ? menu_sel + 1
                                          : menu_sel - 1;
        }
        if (menu_sel != old) {
            draw_menu_item(old);
            draw_menu_item(menu_sel);
            draw_menu_best();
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
    draw_text_c(34, "10 PROVAS", COL_GREEN, 1);
    draw_text_c(52, "100M PESO ALTURA 400M", COL_GREEN, 1);
    draw_text_c(64, "DISCO VARA DARDO 1500M", COL_GREEN, 1);
    draw_athlete(64, 176, 3, 1);
    draw_text_c(122, "MARCELO COELHO SILVA", COL_YELLOW, 1);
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
            rect_fast(8, 96, 112, 8, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(97, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void finish_event(void)
{
    banner_box(36);
    draw_text_c(74, "FIM DA PROVA", COL_YELLOW, 1);
    draw_text(40, 88, "PTS", COL_GREEN, 1);
    draw_num(56, 88, ev_pts, 5, COL_YELLOW);
    sfx_start(4);
    banner_wait(75);
    if (ev_pts > ev_score[cur_event - 1] || decathlon_mode)
        ev_score[cur_event - 1] = ev_pts;
    ev_done[cur_event - 1] = 1;
    {
        unsigned char i;
        total_score = 0;
        for (i = 0; i < 10; i++)
            total_score += ev_score[i];
    }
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
        if (menu_sel == 0) {        /* decatlo completo */
            unsigned char i;
            decathlon_mode = 1;
            for (i = 0; i < 10; i++) {
                ev_score[i] = 0;
                ev_done[i] = 0;
            }
            total_score = 0;
            for (i = 1; i <= 10; i++) {
                cur_event = i;
                play_event();
                finish_event();
            }
            decathlon_mode = 0;
            menu_sel = 0;
        } else {
            decathlon_mode = 0;
            cur_event = menu_sel;
            play_event();
            finish_event();
        }
    }
    return 0;
}

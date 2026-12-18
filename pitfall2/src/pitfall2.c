/*
 * PITFALL II: LOST CAVERNS - recriacao para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica da exploracao da
 * caverna perdida: Harry corre e pula por telas empilhadas,
 * desce escadas, nada no rio subterraneo, pega baloes de ar
 * quente para subir, coleta tesouros e, ao ser atingido,
 * volta ao ultimo ponto de retorno (cruz vermelha) perdendo
 * pontos, sem perder vida. O placar desce com o tempo.
 * Nenhum codigo, grafico, mapa ou som do cartucho original
 * foi copiado; desenhos, caverna e sons sao originais.
 *
 * Escopo reduzido, declarado: o original usa um chip extra
 * no cartucho (DPC) e tem musica continua e uma caverna bem
 * maior. Aqui sao 8 telas, 8 tesouros e um jingle original
 * curto na tela de titulo (sem musica continua no jogo).
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * (Freeway/H.E.R.O., provado no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de
 *    variaveis 0x0100-0x01FF reinicializada na partida
 *    (musica/shape desligados com 0xFF, MC_JOB/MC_JOBM = RET,
 *    placar espelhado em MC_SCOREA/MC_SCOREB) e IRQ da ROM
 *    NAO encadeada; IRQ propria de 368 Hz so contando ticks.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM direta em 0x8000.
 *    Porta 0x80 = 0x98 (CSS=0: verde, amarelo, azul,
 *    vermelho). CSS=0 de proposito: azul e a agua do rio e
 *    o fundo escuro da caverna, verde e a rocha, vermelho e
 *    a cruz do ponto de retorno, o balao e os perigos, e
 *    amarelo e o ouro, o chapeu e o HUD. O CSS=1 (buff,
 *    ciano, magenta, laranja) nao tem azul nem vermelho.
 *  - Desenho incremental: a tela e desenhada uma vez; Harry,
 *    criaturas e balao apagam so a area deles (restaurando
 *    os tiles por baixo). Transicao de tela redesenha a cena.
 *  - AY-3-8910 direto; matriz lida reescrevendo o reg7 a
 *    cada varredura. Joystick 1 em paralelo a linha Y1
 *    (sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9): quem
 *    comeca escolhe o modo, pois Q e eletricamente o baixo
 *    do joystick 1 (tecla comeca = teclado, Q sobe; fogo
 *    comeca = joystick, Q desce).
 *  - Temporizacao compensada por dt (passos de logica por
 *    ticks decorridos), velocidade independente do quadro.
 *
 * Controles: esquerda/direita corre e nada; cima/baixo
 * sobe/desce escada, nada e (no balao) nada; fogo pula
 * (tambem solta o balao e pula da escada).
 *
 * Preparado para Marcelo Coelho Silva.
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
#define COL_BLUE    2           /* fundo e agua */
#define COL_RED     3

#define HUD_H       16
#define COLS        16
#define ROWS        11
#define TILE_W      8
#define TILE_H      16
#define NSCREEN     8

#define HARRY_W     10
#define HARRY_H     14
#define START_SCORE 5000
#define HIT_PENALTY 500

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* plot/rect_fast em assembly, do motor provado */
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
    {'J', {1,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {7,5,7,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,2,2}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}}, {'+', {0,2,7,2,0}}, {'-', {0,0,7,0,0}}, {'.', {0,0,0,0,2}},
    {'!', {2,2,2,0,2}}, {'/', {1,1,2,4,4}},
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

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((128 - ((int)strlen(s) * 4 * scale - scale)) / 2,
              y, s, c, scale);
}

static void draw_num(int x, int y, int value, int digits, unsigned char c)
{
    char buf[6];
    int i;
    if (value < 0) value = 0;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

struct txt { unsigned char x, y, c, scale; const char *s; };
static void draw_texts(const struct txt *t, int n)
{
    for (; n > 0; n--, t++) {
        if (t->x == 255)
            draw_text_c(t->y, t->s, t->c, t->scale);
        else
            draw_text(t->x, t->y, t->s, t->c, t->scale);
    }
}

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Canal B: jingle do titulo. Ruido no
 * canal C: respingo/impacto. Mixer 0x5C: IOA saida (bit6=1),
 * IOB entrada (bit7=0), tons A/B ligados, tom C desligado,
 * ruido so no C. A varredura reescreve o mesmo reg7. */
#define AY_MIXER 0x5C

static unsigned char sfx_frames;
static unsigned char sfx_kind; /* 1 pulo 2 tesouro 3 atingido 4 cruz
                        5 respingo 6 vitoria 7 balao */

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
    ay_tone(1, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sfx_start(int kind)
{
    static const unsigned char dur[8] =
        { 0, 10, 32, 36, 24, 14, 64, 12 };
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static void sfx_tick(int dt)
{
    static const unsigned char arp[4] = { 191, 152, 127, 95 };
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    switch (sfx_kind) {
    case 1: ay_tone(0, 320 - sfx_frames * 22, 10); break;  /* pulo */
    case 2: ay_tone(0, arp[(32 - sfx_frames) >> 3], 11); break;
    case 3: ay_tone(0, 140 + (36 - sfx_frames) * 14, 12);  /* queda */
            ay_noise(8, 8); break;
    case 4: ay_tone(0, arp[((24 - sfx_frames) >> 3) & 3], 10); break;
    case 5: ay_noise(12, 10); ay_tone(0, 0, 0); break;    /* agua */
    case 6: ay_tone(0, arp[((64 - sfx_frames) >> 4) & 3], 11); break;
    default: ay_tone(0, 90 + sfx_frames * 6, 9); break;    /* balao */
    }
}

/* jingle original curto do titulo (canal B), com pausa;
 * no jogo nao ha musica continua (escopo declarado) */
static unsigned char jingle_step, jingle_timer;
static void jingle_reset(void) { jingle_step = 0; jingle_timer = 0; }
static void jingle_tick(void)
{
    static const unsigned char notes[16] = {
        255, 191, 152, 191, 127, 152, 191, 255,
        227, 191, 152, 127, 152, 191, 0, 0
    };
    if (++jingle_timer < 9)
        return;
    jingle_timer = 0;
    if (notes[jingle_step])
        ay_tone(1, notes[jingle_step], 8);
    else
        ay_tone(1, 0, 0);
    if (++jingle_step >= 16)
        jingle_step = 0;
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
/* mapas 2 bits/tile: 0 vazio 1 rocha 2 escada 3 agua */
static const unsigned char maps_enc[NSCREEN][ROWS][4] = {
    {
        {0x00, 0x00, 0x00, 0x00},  /* ................ */
        {0x00, 0x00, 0x00, 0x00},  /* ................ */
        {0x00, 0x00, 0x00, 0x00},  /* ................ */
        {0x00, 0x00, 0x00, 0x00},  /* ................ */
        {0x00, 0x00, 0x00, 0x00},  /* ................ */
        {0x00, 0x00, 0x00, 0x00},  /* ................ */
        {0x55, 0x55, 0x00, 0x55},  /* ########....#### */
        {0x55, 0x55, 0x20, 0x55},  /* ########.H..#### */
        {0x55, 0x55, 0x20, 0x55},  /* ########.H..#### */
        {0x55, 0x55, 0x20, 0x55},  /* ########.H..#### */
        {0x55, 0x55, 0x20, 0x55},  /* ########.H..#### */
    },
    {
        {0x55, 0x55, 0x20, 0x55},  /* ########.H..#### */
        {0x40, 0x00, 0x20, 0x01},  /* #........H.....# */
        {0x40, 0x55, 0x20, 0x01},  /* #...####.H.....# */
        {0x40, 0x00, 0x20, 0x01},  /* #........H.....# */
        {0x40, 0x00, 0x20, 0x01},  /* #........H.....# */
        {0x42, 0x55, 0x55, 0x01},  /* #..H########...# */
        {0x42, 0x00, 0x00, 0x01},  /* #..H...........# */
        {0x42, 0x00, 0x00, 0x01},  /* #..H...........# */
        {0x42, 0x00, 0x00, 0x01},  /* #..H...........# */
        {0x42, 0x00, 0x00, 0x01},  /* #..H...........# */
        {0x56, 0x01, 0x55, 0x55},  /* ###H...######### */
    },
    {
        {0x56, 0x01, 0x55, 0x55},  /* ###H...######### */
        {0x42, 0x00, 0x00, 0x01},  /* #..H...........# */
        {0x42, 0x01, 0x55, 0x01},  /* #..H...#####...# */
        {0x42, 0x00, 0x02, 0x01},  /* #..H.......H...# */
        {0x42, 0x00, 0x02, 0x01},  /* #..H.......H...# */
        {0x41, 0x55, 0x56, 0x01},  /* #..########H...# */
        {0x40, 0x00, 0x02, 0x01},  /* #..........H...# */
        {0x40, 0x00, 0x02, 0x01},  /* #..........H...# */
        {0x41, 0x54, 0x02, 0x01},  /* #..####....H...# */
        {0x40, 0x00, 0x02, 0x01},  /* #..........H...# */
        {0x55, 0x55, 0x58, 0x05},  /* ##########H...## */
    },
    {
        {0x55, 0x55, 0x58, 0x05},  /* ##########H...## */
        {0x40, 0x00, 0x02, 0x01},  /* #..........H...# */
        {0x40, 0x55, 0x52, 0x01},  /* #...######.H...# */
        {0x40, 0x00, 0x02, 0x01},  /* #..........H...# */
        {0x40, 0x00, 0x02, 0x01},  /* #..........H...# */
        {0x41, 0x55, 0x42, 0x01},  /* #..######..H...# */
        {0x50, 0x00, 0x02, 0x05},  /* ##.........H..## */
        {0x5F, 0xFF, 0xFF, 0x15},  /* ##~~~~~~~~~~.### */
        {0x7F, 0xFF, 0xFF, 0xC5},  /* #~~~~~~~~~~~~.## */
        {0x7F, 0xFF, 0xFF, 0xC5},  /* #~~~~~~~~~~~~.## */
        {0x55, 0x55, 0x50, 0x05},  /* ##########....## */
    },
    {
        {0x55, 0x55, 0x50, 0x05},  /* ##########....## */
        {0x40, 0x00, 0x00, 0x01},  /* #..............# */
        {0x41, 0x54, 0x00, 0x01},  /* #..####........# */
        {0x40, 0x01, 0x54, 0x01},  /* #......####....# */
        {0x41, 0x54, 0x00, 0x01},  /* #..####........# */
        {0x48, 0x00, 0x00, 0x01},  /* #.H............# */
        {0x48, 0x00, 0x00, 0x01},  /* #.H............# */
        {0x48, 0x01, 0x54, 0x01},  /* #.H....####....# */
        {0x48, 0x00, 0x00, 0x01},  /* #.H............# */
        {0x48, 0x00, 0x00, 0x01},  /* #.H............# */
        {0x55, 0x20, 0x55, 0x55},  /* ####.H..######## */
    },
    {
        {0x55, 0x20, 0x55, 0x55},  /* ####.H..######## */
        {0x40, 0x80, 0x00, 0x01},  /* #...H..........# */
        {0x40, 0x81, 0x55, 0x01},  /* #...H..#####...# */
        {0x40, 0x80, 0x00, 0x01},  /* #...H..........# */
        {0x40, 0x80, 0x00, 0x01},  /* #...H..........# */
        {0x40, 0x81, 0x54, 0x01},  /* #...H..####....# */
        {0x50, 0x80, 0x00, 0x01},  /* ##..H..........# */
        {0x5F, 0xFF, 0xFF, 0x15},  /* ##~~~~~~~~~~.### */
        {0x7F, 0xFF, 0xFF, 0xC5},  /* #~~~~~~~~~~~~.## */
        {0x7F, 0xFF, 0xFF, 0xC5},  /* #~~~~~~~~~~~~.## */
        {0x55, 0x00, 0x55, 0x55},  /* ####....######## */
    },
    {
        {0x55, 0x20, 0x55, 0x55},  /* ####.H..######## */
        {0x40, 0x80, 0x00, 0x01},  /* #...H..........# */
        {0x40, 0x81, 0x54, 0x01},  /* #...H..####....# */
        {0x40, 0x80, 0x00, 0x01},  /* #...H..........# */
        {0x40, 0x80, 0x00, 0x01},  /* #...H..........# */
        {0x40, 0x55, 0x60, 0x01},  /* #...#####H.....# */
        {0x40, 0x00, 0x20, 0x01},  /* #........H.....# */
        {0x41, 0x54, 0x20, 0x01},  /* #..####..H.....# */
        {0x40, 0x00, 0x20, 0x01},  /* #........H.....# */
        {0x40, 0x00, 0x20, 0x01},  /* #........H.....# */
        {0x55, 0x55, 0x60, 0x15},  /* #########H...### */
    },
    {
        {0x55, 0x55, 0x60, 0x15},  /* #########H...### */
        {0x40, 0x00, 0x20, 0x01},  /* #........H.....# */
        {0x41, 0x54, 0x20, 0x01},  /* #..####..H.....# */
        {0x40, 0x00, 0x20, 0x01},  /* #........H.....# */
        {0x40, 0x00, 0x20, 0x01},  /* #........H.....# */
        {0x40, 0x55, 0x20, 0x01},  /* #...####.H.....# */
        {0x40, 0x00, 0x20, 0x01},  /* #........H.....# */
        {0x40, 0x00, 0x20, 0x51},  /* #........H..##.# */
        {0x4F, 0xFF, 0xFF, 0xC1},  /* #.~~~~~~~~~~~..# */
        {0x4F, 0xFF, 0xFF, 0xC1},  /* #.~~~~~~~~~~~..# */
        {0x55, 0x55, 0x55, 0x55},  /* ################ */
    },
};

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

/* ---------------- caverna: 8 telas empilhadas ----------------
 * Tiles: . vazio, # rocha, H escada, ~ agua do rio.
 * Mapas em texto no README; no codigo, 2 bits por tile.
 * Abertura do chao de uma tela alinha com a do teto da
 * seguinte. Tesouro, cruz e balao sao entidades por tela. */

struct enemy_def { unsigned char type, x, y, minx, maxx; };
/* tipo 1=morcego 2=condor 3=escorpiao 4=ra */
static const struct enemy_def enemy_defs[NSCREEN][2] = {
    {{2, 48, 36, 16, 92},   {3, 104, 106, 98, 112}},
    {{1, 88, 64, 72, 104},  {3, 80, 170, 64, 104}},
    {{2, 64, 36, 40, 96},   {3, 56, 90, 40, 72}},
    {{1, 32, 64, 16, 64},   {4, 12, 120, 8, 24}},
    {{2, 40, 32, 16, 80},   {3, 64, 122, 56, 72}},
    {{2, 80, 64, 56, 100},  {4, 106, 120, 98, 110}},
    {{2, 80, 48, 56, 100},  {3, 36, 122, 28, 44}},
    {{1, 32, 56, 16, 56},   {4, 100, 120, 94, 106}}
};

/* tesouro por tela: x, y, tipo (0 barra, 1 anel, 2 diamante),
 * valor/100 */
struct treasure_def { unsigned char x, y, type, value; };
static const struct treasure_def treasure_defs[NSCREEN] = {
    {104, 100, 0, 5}, {40, 38, 0, 5}, {64, 38, 1, 10},
    {24, 152, 1, 5},  {32, 38, 0, 10}, {72, 38, 1, 5},
    {64, 38, 0, 10},  {32, 36, 2, 20}
};

/* cruz vermelha (ponto de retorno) por tela: x, y (topo) */
static const unsigned char checkpoint_defs[NSCREEN][2] = {
    {40, 100}, {40, 84}, {24, 164}, {32, 84},
    {28, 164}, {64, 84}, {24, 164}, {40, 84}
};

/* balao por tela: x inicial, y topo do curso, y base, x min,
 * x max; x=255 = sem balao nesta tela */
struct balloon_def { unsigned char x, ymin, ymax, xmin, xmax; };
static const struct balloon_def balloon_defs[NSCREEN] = {
    {255,0,0,0,0}, {255,0,0,0,0}, {255,0,0,0,0}, {255,0,0,0,0},
    {88, 22, 146, 72, 104},
    {255,0,0,0,0}, {255,0,0,0,0},
    {14, 34, 128, 6, 40}
};

/* estado exposto (o smoke test le pelo .map) */
int harry_x, harry_y;
int screen_no;
int score;
int treasures_found;
int checkpoint_screen;
int hits;
int jumps;
int swimming;
int on_balloon;
int balloon_x, balloon_y;
int expedition;

static int hi_score;
static signed char facing;      /* 1 direita, -1 esquerda */
static signed char harry_vy;    /* meio-pixel por passo */
static unsigned char grounded;
static unsigned char climbing;
static unsigned char invuln;
static int frame_no;
static unsigned char checkpoint_x, checkpoint_y;
static unsigned char treasure_taken[NSCREEN];
static unsigned char balloon_active, balloon_cooldown;
static int map_off;

struct enemy {
    unsigned char type, x, y, minx, maxx, base_y, timer;
    signed char dir;
};
#define MAXENEMIES 2
static struct enemy enemies[MAXENEMIES];
static unsigned char nenemies;

static char tile_at(int col, int row)
{
    char t;
    if (col < 0 || col >= COLS || row < 0 || row >= ROWS)
        return '#';
    t = (char)((((const unsigned char *)maps_enc)
                [map_off + (row << 2) + (col >> 2)] >>
                (6 - ((col & 3) << 1))) & 3);
    return t == 1 ? '#' : t == 2 ? 'H' : t == 3 ? '~' : '.';
}

static int solid_at(int px, int py)
{
    if (px < 0 || px >= 128)
        return 1;
    if (py < HUD_H || py >= 192)
        return 0;               /* passagem entre telas */
    return tile_at(px >> 3, (py - HUD_H) >> 4) == '#';
}

static int box_hits_solid(int x, int y, int w, int h)
{
    int mx = x + (w >> 1), my = y + (h >> 1);
    int x2 = x + w - 1, y2 = y + h - 1;
    return solid_at(x, y) || solid_at(mx, y) || solid_at(x2, y) ||
           solid_at(x, my) || solid_at(x2, my) ||
           solid_at(x, y2) || solid_at(mx, y2) || solid_at(x2, y2);
}

static char tile_at_px(int px, int py)
{
    if (px < 0 || px >= 128 || py < HUD_H || py >= 192)
        return '.';
    return tile_at(px >> 3, (py - HUD_H) >> 4);
}

static int on_ladder(void)
{
    return tile_at_px(harry_x + 5, harry_y + 7) == 'H' ||
           tile_at_px(harry_x + 5, harry_y + 13) == 'H';
}

static int in_water(void)
{
    return tile_at_px(harry_x + 5, harry_y + 9) == '~';
}

static int boxes_overlap(int x1, int y1, int w1, int h1,
                         int x2, int y2, int w2, int h2)
{
    return x1 < x2 + w2 && x2 < x1 + w1 &&
           y1 < y2 + h2 && y2 < y1 + h1;
}

/* ---------------- desenho (CG6) ----------------
 * Tiles 8x16 por padrao 2bpp: rocha verde com dithering,
 * fundo azul escuro, estalactites decorativas, escada de
 * madeira amarela e agua azul animada em 2 quadros. */

enum { PAT_ROCHA_MEIO, PAT_ROCHA_TOPO, PAT_ROCHA_LAJE, PAT_ROCHA_BASE,
       PAT_FUNDO0, PAT_ESTALACTITE, PAT_ESCADA, PAT_AGUA0, PAT_AGUA1 };
static const unsigned char tile_pats[][32] = {
    { /* ROCHA_MEIO */
        0x80,0x00,0x00,0x02,0x00,0x00,0x10,0x00,
        0x00,0x00,0x00,0x80,0x00,0x00,0x00,0x00,
        0x00,0x10,0x20,0x00,0x00,0x00,0x00,0x00,
        0x04,0x00,0x00,0x00,0x00,0x20,0x00,0x00,
    },
    { /* ROCHA_TOPO */
        0x51,0x45,0x40,0x01,0x04,0x00,0x00,0x00,
        0x00,0x00,0x04,0x00,0x00,0x00,0x00,0x20,
        0x00,0x00,0x00,0x00,0x00,0x04,0x08,0x00,
        0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,
    },
    { /* ROCHA_LAJE */
        0x51,0x45,0x40,0x01,0x04,0x00,0x00,0x04,
        0x08,0x00,0x00,0x00,0x00,0x00,0x01,0x00,
        0x00,0x00,0x00,0x08,0x00,0x00,0x40,0x00,
        0x00,0x01,0x02,0x80,0x2A,0xA8,0xA8,0x2A,
    },
    { /* ROCHA_BASE */
        0x01,0x00,0x00,0x00,0x00,0x08,0x00,0x00,
        0x40,0x00,0x00,0x01,0x02,0x00,0x00,0x00,
        0x00,0x00,0x00,0x40,0x80,0x00,0x00,0x02,
        0x00,0x00,0x02,0x80,0x2A,0xA8,0xA8,0x2A,
    },
    { /* FUNDO0 */
        0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,
        0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,
        0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,
        0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,
    },
    { /* ESTALACTITE */
        0x80,0x0A,0x80,0x0A,0xA0,0x2A,0xA1,0x2A,
        0xA0,0x2A,0xA8,0xAA,0xA8,0xAA,0xA9,0xAA,
        0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,
        0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,
    },
    { /* ESCADA */
        0x85, 0x52, 0x8A, 0xA2, 0x8A, 0xA2, 0x8A, 0xA2,
        0x85, 0x52, 0x8A, 0xA2, 0x8A, 0xA2, 0x8A, 0xA2,
        0x85, 0x52, 0x8A, 0xA2, 0x8A, 0xA2, 0x8A, 0xA2,
        0x85, 0x52, 0x8A, 0xA2, 0x8A, 0xA2, 0x8A, 0xA2,
    },
    { /* AGUA0 */
        0x5A, 0x5A, 0xAA, 0xAA, 0xA2, 0xA2, 0xAA, 0xAA,
        0x8A, 0x8A, 0xAA, 0xAA, 0xA2, 0xA2, 0xAA, 0xAA,
        0x8A, 0x8A, 0xAA, 0xAA, 0xA2, 0xA2, 0xAA, 0xAA,
        0x8A, 0x8A, 0xAA, 0xAA, 0xA2, 0xA2, 0xAA, 0xAA,
    },
    { /* AGUA1 */
        0xA5, 0xA5, 0xAA, 0xAA, 0x2A, 0x2A, 0xAA, 0xAA,
        0xA2, 0xA2, 0xAA, 0xAA, 0x2A, 0x2A, 0xAA, 0xAA,
        0xA2, 0xA2, 0xAA, 0xAA, 0x2A, 0x2A, 0xAA, 0xAA,
        0xA2, 0xA2, 0xAA, 0xAA, 0x2A, 0x2A, 0xAA, 0xAA,
    },
};

static unsigned char water_frame;

static void blit_tile(int x, int y, int pat);
#asm
_blit_tile:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; padrao
    sla a
    sla a
    sla a
    sla a
    sla a
    ld l,a
    ld h,0
    ld de,_tile_pats
    add hl,de
    push hl
    ld l,(ix+6)         ; y
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ix+8)         ; x
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ex de,hl            ; de = destino
    pop hl              ; hl = padrao
    ld b,16
bt_row:
    ld a,(hl)
    ld (de),a
    inc hl
    inc de
    ld a,(hl)
    ld (de),a
    inc hl
    dec de
    push hl
    ld hl,32
    add hl,de
    ex de,hl
    pop hl
    djnz bt_row
    pop ix
    ret
#endasm
/* sprites originais gerados de desenhos em texto (gen) */
static const unsigned char spr_harry[] = {
    0x0F, 0x05, 0xFF, 0x55, 0x00, 0x00, 0x3F, 0x15, 0xFF, 0x55, 0xC0, 0x40,
    0xFF, 0x55, 0xFF, 0x55, 0xF0, 0x50, 0x0F, 0x05, 0xFF, 0x55, 0x00, 0x00,
    0x0F, 0x07, 0xFF, 0xFD, 0x00, 0x00, 0x03, 0x03, 0xFC, 0xFC, 0x00, 0x00,
    0x0F, 0x0F, 0xFF, 0xFF, 0x00, 0x00, 0x3F, 0x1F, 0xFF, 0xFF, 0xC0, 0x40,
    0x33, 0x13, 0xFC, 0xFC, 0xC0, 0x40, 0x03, 0x00, 0xFC, 0x00, 0x00, 0x00,
};
static const unsigned char spr_legs1[] = {
    0x0F, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x03, 0x00, 0xC0, 0x00,
    0x3C, 0x00, 0x00, 0x00, 0xF0, 0x00, 0xF0, 0x50, 0x00, 0x00, 0x30, 0x10,
};
static const unsigned char spr_legs2[] = {
    0x03, 0x00, 0xFC, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF0, 0x00, 0x00, 0x00,
    0x03, 0x00, 0x0C, 0x00, 0x00, 0x00, 0x0F, 0x05, 0x0F, 0x05, 0x00, 0x00,
};
static const unsigned char spr_legs_air[] = {
    0x0F, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0F, 0x00, 0x00, 0x00,
    0x3C, 0x00, 0x03, 0x00, 0xC0, 0x00, 0xF0, 0x50, 0x00, 0x00, 0xF0, 0x50,
};
static const unsigned char spr_swim[] = {
    0x00, 0x00, 0xFF, 0x55, 0x00, 0x00, 0x0F, 0x05, 0xFF, 0x55, 0xF0, 0x50,
    0x3F, 0x15, 0xFF, 0x7F, 0xFC, 0xC0, 0xC0, 0x40, 0xFF, 0xFF, 0xFF, 0xC0,
    0x00, 0x00, 0xFF, 0xFF, 0x0F, 0x00, 0x03, 0x03, 0x00, 0x00, 0xC3, 0x01,
    0x0C, 0x0C, 0x00, 0x00, 0x30, 0x00,
};
static const unsigned char spr_bat_up[] = {
    0xF0, 0xF0, 0x00, 0x00, 0x0F, 0x0F, 0xFC, 0xFC, 0x3C, 0x3C, 0x3F, 0x3F,
    0x3F, 0x3F, 0xFF, 0xFF, 0xFC, 0xFC, 0x0F, 0x0F, 0xFF, 0xD7, 0xF0, 0xF0,
    0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x3C, 0x3C, 0x00, 0x00,
};
static const unsigned char spr_bat_down[] = {
    0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x0F, 0x0F, 0xFF, 0xD7, 0xF0, 0xF0,
    0x3F, 0x3F, 0xFF, 0xFF, 0xFC, 0xFC, 0xFC, 0xFC, 0x3C, 0x3C, 0x3F, 0x3F,
    0xF0, 0xF0, 0x00, 0x00, 0x0F, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
static const unsigned char spr_condor1[] = {
    0xF0, 0x50, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x05, 0xFC, 0x54, 0x00, 0x00,
    0x00, 0x00, 0x3F, 0x15, 0x3F, 0x15, 0xC3, 0x41, 0xC3, 0x41, 0xFC, 0x54,
    0x0F, 0x05, 0xFF, 0x55, 0xFF, 0x55, 0xF0, 0x50, 0x00, 0x00, 0xFF, 0x5D,
    0xFF, 0x75, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x05, 0xF0, 0x50, 0x00, 0x00,
    0x00, 0x00, 0x03, 0x01, 0xC0, 0x40, 0x00, 0x00,
};
static const unsigned char spr_condor2[] = {
    0x00, 0x00, 0x0F, 0x05, 0xF0, 0x50, 0x00, 0x00, 0x3F, 0x15, 0xFF, 0x55,
    0xFF, 0x55, 0xFC, 0x54, 0xFF, 0x55, 0x3F, 0x17, 0xFC, 0x5C, 0xFF, 0x55,
    0xF0, 0x50, 0x0F, 0x05, 0xF0, 0x50, 0x0F, 0x05, 0x00, 0x00, 0x03, 0x01,
    0xC0, 0x40, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x30, 0x10, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
static const unsigned char spr_scorp1[] = {
    0x00, 0x00, 0x00, 0x00, 0x0F, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x33, 0x33,
    0x3F, 0x3F, 0x00, 0x00, 0xF0, 0xF0, 0xFF, 0xFF, 0xFF, 0xFF, 0xC0, 0xC0,
    0xCC, 0xCC, 0xCC, 0xCC, 0x00, 0x00,
};
static const unsigned char spr_scorp2[] = {
    0x00, 0x00, 0x00, 0x00, 0x0F, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x3C, 0x3C,
    0x3F, 0x3F, 0x00, 0x00, 0xF0, 0xF0, 0xFF, 0xFF, 0xFF, 0xFF, 0xC0, 0xC0,
    0x0C, 0x0C, 0xCC, 0xCC, 0xC0, 0xC0,
};
static const unsigned char spr_frog1[] = {
    0x3C, 0x00, 0x03, 0x00, 0xC0, 0x00, 0xFC, 0x10, 0x03, 0x00, 0xF0, 0x40,
    0x3F, 0x00, 0xFF, 0x00, 0xC0, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0xF0, 0x00,
    0xCF, 0x00, 0xFF, 0x00, 0x30, 0x00, 0x3F, 0x00, 0xFF, 0x00, 0xC0, 0x00,
    0xF0, 0x00, 0x00, 0x00, 0xF0, 0x00,
};
static const unsigned char spr_frog2[] = {
    0x3C, 0x00, 0x03, 0x00, 0xC0, 0x00, 0xFC, 0x10, 0x03, 0x00, 0xF0, 0x40,
    0x3F, 0x00, 0xFF, 0x00, 0xC0, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0xF0, 0x00,
    0x3F, 0x00, 0xFF, 0x00, 0xC0, 0x00, 0xCF, 0x00, 0xFF, 0x00, 0x30, 0x00,
    0x30, 0x00, 0x00, 0x00, 0xC0, 0x00,
};
static const unsigned char spr_balloon[] = {
    0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x0F, 0x0F, 0xFF, 0x55, 0xF0, 0xF0,
    0x3F, 0x35, 0xFF, 0xFF, 0xFC, 0x5C, 0x3F, 0x37, 0xFF, 0xD7, 0xFC, 0xDC,
    0xFF, 0xFF, 0xFF, 0x55, 0xFF, 0xFF, 0xFF, 0xF7, 0xFF, 0xFF, 0xFF, 0xDF,
    0x3F, 0x3F, 0xFF, 0x55, 0xFC, 0xFC, 0x3F, 0x3F, 0xFF, 0xFF, 0xFC, 0xFC,
    0x0F, 0x0F, 0xFF, 0x55, 0xF0, 0xF0, 0x03, 0x03, 0xFF, 0xFF, 0xC0, 0xC0,
    0x00, 0x00, 0xC3, 0xC3, 0x00, 0x00, 0x00, 0x00, 0xC3, 0x41, 0x00, 0x00,
};

static void draw_tile(int col, int row)
{
    int x = col * TILE_W;
    int y = HUD_H + row * TILE_H;
    char t = tile_at(col, row);
    if (t == '#') {
        int above = tile_at(col, row - 1) == '#';
        int below = tile_at(col, row + 1) == '#';
        blit_tile(x, y, !above && !below ? PAT_ROCHA_LAJE :
                        !above ? PAT_ROCHA_TOPO :
                        !below ? PAT_ROCHA_BASE : PAT_ROCHA_MEIO);
        if (tile_at(col + 1, row) != '#')
            rect_fast(x + 6, y, 2, TILE_H, COL_BLUE);
    } else if (t == 'H') {
        blit_tile(x, y, PAT_ESCADA);
    } else if (t == '~') {
        blit_tile(x, y, water_frame ? PAT_AGUA1 : PAT_AGUA0);
    } else {
        if (screen_no > 0 && tile_at(col, row - 1) == '#' &&
            ((col * 3 + row + screen_no) & 7) < 2)
            blit_tile(x, y, PAT_ESTALACTITE);
        else
            blit_tile(x, y, PAT_FUNDO0);
    }
}

static void redraw_water(void)
{
    int c, r;
    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++)
            if (tile_at(c, r) == '~')
                draw_tile(c, r);
}

/* decoracao da superficie (tela 0): sol, nuvens, arvores */
static void draw_decor(void)
{
    /* sol, nuvens, troncos e copas da superficie */
    static const unsigned char rects[][5] = {
        {104,24,14,14,COL_YELLOW}, {107,21,8,20,COL_YELLOW},
        {101,27,20,8,COL_YELLOW}, {16,30,22,5,COL_GREEN},
        {58,44,18,5,COL_GREEN}, {10,78,4,34,COL_RED},
        {50,84,4,28,COL_RED}, {2,58,20,22,COL_GREEN},
        {42,66,20,20,COL_GREEN}
    };
    int i;
    if (screen_no != 0)
        return;
    for (i = 0; i < 9; i++)
        rect_fast(rects[i][0], rects[i][1], rects[i][2],
                  rects[i][3], rects[i][4]);
}

static void draw_treasure(void)
{
    /* barra de ouro, anel com gema, diamante: retangulos */
    static const unsigned char rects[3][5][5] = {
        {{2,0,6,3,COL_YELLOW},{0,3,10,5,COL_YELLOW},
         {0,6,10,2,COL_RED},{0,0,0,0,0},{0,0,0,0,0}},
        {{2,0,6,2,COL_RED},{3,2,4,2,COL_YELLOW},
         {1,4,2,5,COL_YELLOW},{7,4,2,5,COL_YELLOW},
         {2,8,6,2,COL_YELLOW}},
        {{1,0,8,3,COL_YELLOW},{3,3,4,3,COL_YELLOW},
         {4,6,2,3,COL_YELLOW},{5,1,1,1,COL_RED},{0,0,0,0,0}}
    };
    const struct treasure_def *t = &treasure_defs[screen_no];
    int i;
    if (treasure_taken[screen_no])
        return;
    if ((frame_no >> 3) & 1) {          /* brilho */
        plot(t->x - 2, t->y + 2, COL_YELLOW);
        plot(t->x + 11, t->y + 5, COL_YELLOW);
    }
    for (i = 0; i < 5 && rects[t->type][i][2]; i++)
        rect_fast(t->x + rects[t->type][i][0],
                  t->y + rects[t->type][i][1],
                  rects[t->type][i][2], rects[t->type][i][3],
                  rects[t->type][i][4]);
}

static void draw_checkpoint(void)
{
    int x = checkpoint_defs[screen_no][0];
    int y = checkpoint_defs[screen_no][1];
    int active = (checkpoint_screen == screen_no);
    unsigned char c = active && ((frame_no >> 3) & 1) ?
                      COL_YELLOW : COL_RED;
    rect_fast(x + 3, y, 3, 12, c);      /* cruz vermelha */
    rect_fast(x, y + 3, 9, 3, c);
}

/* restaura os tiles por baixo de uma caixa (apagar entidade) */
static void restore_box(int x, int y, int w, int h)
{
    int c0 = x >> 3, c1 = (x + w - 1) >> 3;
    int r0 = (y - HUD_H) >> 4, r1 = (y + h - 1 - HUD_H) >> 4;
    int c, r;
    if (c0 < 0) c0 = 0;
    if (c1 >= COLS) c1 = COLS - 1;
    if (r0 < 0) r0 = 0;
    if (r1 >= ROWS) r1 = ROWS - 1;
    for (r = r0; r <= r1; r++)
        for (c = c0; c <= c1; c++)
            draw_tile(c, r);
    if (screen_no == 0 &&
        (boxes_overlap(x, y, w, h, 2, 21, 60, 91) ||
         boxes_overlap(x, y, w, h, 101, 21, 27, 41)))
        draw_decor();
    if (boxes_overlap(x, y, w, h, treasure_defs[screen_no].x - 2,
                      treasure_defs[screen_no].y, 14, 11))
        draw_treasure();
    if (boxes_overlap(x, y, w, h, checkpoint_defs[screen_no][0],
                      checkpoint_defs[screen_no][1], 9, 12))
        draw_checkpoint();
}

static void blit_sprite(int x, int y, int wb, int h,
                        const unsigned char *spr, int mirror);
#asm
_blit_sprite:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; mirror
    ld (bs_mirror),a
    ld l,(ix+6)         ; spr
    ld h,(ix+7)
    ld (bs_spr),hl
    ld a,(ix+8)         ; h
    ld (bs_h),a
    ld a,(ix+10)        ; wb
    ld (bs_wb),a
    ld l,(ix+12)        ; y
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ix+14)        ; x
    ld b,a
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld (bs_dst),hl
    ld a,b
    and 3
    add a,a
    ld (bs_shift),a
    pop ix
bs_row:
    xor a
    ld (bs_pm),a
    ld (bs_pd),a
    ld (bs_col),a
bs_col_loop:
    xor a
    ld (bs_m),a
    ld (bs_d),a
    ld a,(bs_col)
    ld b,a
    ld a,(bs_wb)
    cp b
    jr z,bs_have
    jr c,bs_have
    ld a,(bs_mirror)
    or a
    jr z,bs_idx_ok
    ld a,(bs_wb)
    dec a
    sub b
    ld b,a
bs_idx_ok:
    ld a,b
    add a,a
    ld e,a
    ld d,0
    ld hl,(bs_spr)
    add hl,de
    ld a,(hl)
    ld (bs_m),a
    inc hl
    ld a,(hl)
    ld (bs_d),a
    ld a,(bs_mirror)
    or a
    jr z,bs_have
    ld a,(bs_m)
    call bs_mirror_byte
    ld (bs_m),a
    ld a,(bs_d)
    call bs_mirror_byte
    ld (bs_d),a
bs_have:
    ld a,(bs_shift)
    or a
    jr z,bs_noshift
    ld b,a
    ld a,(bs_m)
    call bs_shr
    ld c,a
    ld a,(bs_shift)
    ld b,a
    ld a,8
    sub b
    ld b,a
    ld a,(bs_pm)
    call bs_shl
    or c
    ld (bs_om),a
    ld a,(bs_shift)
    ld b,a
    ld a,(bs_d)
    call bs_shr
    ld c,a
    ld a,(bs_shift)
    ld b,a
    ld a,8
    sub b
    ld b,a
    ld a,(bs_pd)
    call bs_shl
    or c
    ld (bs_od),a
    jr bs_write
bs_noshift:
    ld a,(bs_m)
    ld (bs_om),a
    ld a,(bs_d)
    ld (bs_od),a
bs_write:
    ld a,(bs_om)
    or a
    jr z,bs_next
    ld hl,(bs_dst)
    ld a,(bs_col)
    ld e,a
    ld d,0
    add hl,de
    ld a,(bs_om)
    cpl
    and (hl)
    ld b,a
    ld a,(bs_od)
    or b
    ld (hl),a
bs_next:
    ld a,(bs_m)
    ld (bs_pm),a
    ld a,(bs_d)
    ld (bs_pd),a
    ld a,(bs_col)
    inc a
    ld (bs_col),a
    ld b,a
    ld a,(bs_wb)
    cp b
    jp nc,bs_col_loop
    ld hl,(bs_spr)
    ld a,(bs_wb)
    add a,a
    ld e,a
    ld d,0
    add hl,de
    ld (bs_spr),hl
    ld hl,(bs_dst)
    ld de,32
    add hl,de
    ld (bs_dst),hl
    ld a,(bs_h)
    dec a
    ld (bs_h),a
    jp nz,bs_row
    ret
bs_mirror_byte:
    ld b,a
    srl a
    srl a
    and $33
    ld c,a
    ld a,b
    sla a
    sla a
    and $CC
    or c
    rlca
    rlca
    rlca
    rlca
    ret
bs_shr:
    srl a
    djnz bs_shr
    ret
bs_shl:
    sla a
    djnz bs_shl
    ret
bs_dst: dw 0
bs_spr: dw 0
bs_wb: db 0
bs_h: db 0
bs_shift: db 0
bs_mirror: db 0
bs_col: db 0
bs_m: db 0
bs_d: db 0
bs_pm: db 0
bs_pd: db 0
bs_om: db 0
bs_od: db 0
#endasm

static void draw_harry(void)
{
    int x = harry_x, y = harry_y;
    if (invuln > 0 && ((frame_no >> 2) & 1))
        return;                         /* piscada pos-acerto */
    if (swimming && !on_balloon) {
        blit_sprite(x - 1, y + 3, 3, 7, spr_swim, facing < 0);
        return;
    }
    blit_sprite(x, y, 3, 10, spr_harry, facing < 0);
    blit_sprite(x, y + 10, 3, 4,
                (climbing || on_balloon || !grounded) ? spr_legs_air :
                ((frame_no >> 2) & 1) ? spr_legs1 : spr_legs2,
                facing < 0);
}

static void draw_enemy(struct enemy *e)
{
    static const unsigned char *spr[4][2] = {
        {spr_bat_up, spr_bat_down}, {spr_condor1, spr_condor2},
        {spr_scorp1, spr_scorp2}, {spr_frog1, spr_frog2}
    };
    static const unsigned char dims[4][2] = {
        {3,6}, {4,7}, {3,5}, {3,7}
    };
    int t = e->type - 1;
    blit_sprite(e->x, e->y, dims[t][0], dims[t][1],
                spr[t][(frame_no >> 2) & 1], e->dir < 0);
}

static void draw_balloon(void)
{
    if (!balloon_active)
        return;
    blit_sprite(balloon_x, balloon_y, 3, 12, spr_balloon, 0);
    /* cordas e cesto */
    plot(balloon_x + 3, balloon_y + 12, COL_YELLOW);
    plot(balloon_x + 8, balloon_y + 12, COL_YELLOW);
    plot(balloon_x + 4, balloon_y + 13, COL_YELLOW);
    plot(balloon_x + 7, balloon_y + 13, COL_YELLOW);
    rect_fast(balloon_x + 3, balloon_y + 14, 6, 4, COL_RED);
    rect_fast(balloon_x + 3, balloon_y + 14, 6, 1, COL_YELLOW);
}

/* ---------------- HUD ---------------- */

static int hud_score;
static signed char hud_treas, hud_screen, hud_exp;

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score > 0 ? score / 10 : 0);
    *(volatile unsigned char *)0x0124 = (unsigned char)(hi_score / 10);
}

static void hud_num(int x, int y, int value, int digits)
{
    rect_fast(x, y, digits * 4, 5, COL_BLUE);
    draw_num(x, y, value, digits, COL_YELLOW);
}

static void draw_hud(int force)
{
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        static const struct txt labels[] = {
            {2, 2, COL_GREEN, 1, "PONTOS"},
            {2, 9, COL_GREEN, 1, "TESOUROS"},
            {76, 2, COL_GREEN, 1, "TELA"},
            {76, 9, COL_GREEN, 1, "EXPED"}
        };
        draw_texts(labels, 4);
        hud_score = hud_treas = hud_screen = hud_exp = -1;
    }
    if (score != hud_score) {
        hud_score = score;
        hud_num(28, 2, score > 9999 ? 9999 : score, 4);
        mirror_score();
    }
    if (treasures_found != hud_treas) {
        hud_treas = treasures_found;
        rect_fast(36, 9, 20, 5, COL_BLUE);
        draw_num(36, 9, treasures_found, 1, COL_YELLOW);
        draw_text(40, 9, "/8", COL_GREEN, 1);
    }
    if (screen_no != hud_screen) {
        hud_screen = screen_no;
        hud_num(96, 2, screen_no + 1, 1);
    }
    if (expedition != hud_exp) {
        hud_exp = expedition;
        hud_num(100, 9, expedition, 1);
    }
}

/* ---------------- telas e entidades ---------------- */

static void init_enemies(void)
{
    int i;
    nenemies = 2;
    for (i = 0; i < 2; i++) {
        struct enemy *e = &enemies[i];
        memcpy(e, &enemy_defs[screen_no][i], 5);
        e->base_y = e->y;
        e->timer = i * 30;
        e->dir = (i & 1) ? -1 : 1;
    }
}

static void init_balloon(void)
{
    const struct balloon_def *b = &balloon_defs[screen_no];
    balloon_active = b->x != 255;
    balloon_x = b->x;
    balloon_y = b->ymax;
    on_balloon = 0;
    balloon_cooldown = 0;
}

static void draw_screen(void)
{
    int c, r, i;
    draw_hud(1);
    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++)
            draw_tile(c, r);
    draw_decor();
    draw_treasure();
    draw_checkpoint();
    draw_balloon();
    for (i = 0; i < nenemies; i++)
        draw_enemy(&enemies[i]);
    draw_harry();
}

static void enter_screen(int scr, int hx, int hy)
{
    screen_no = scr;
    map_off = scr * (ROWS * 4);
    harry_x = hx;
    harry_y = hy;
    climbing = 0;
    init_enemies();
    init_balloon();
    draw_screen();
}

static void erase_entities(void)
{
    int i;
    restore_box(harry_x - 2, harry_y, 14, 14);
    for (i = 0; i < nenemies; i++)
        restore_box(enemies[i].x, enemies[i].y, 16, 8);
    if (balloon_active)
        restore_box(balloon_x, balloon_y, 12, 19);
}

static void draw_entities(void)
{
    int i;
    draw_balloon();
    for (i = 0; i < nenemies; i++)
        draw_enemy(&enemies[i]);
    draw_harry();
}

static void add_score(int points)
{
    score += points;
    if (score > 9999)
        score = 9999;
}

/* ---------------- fisica e atualizacao ---------------- */

static void move_axis(int dx, int dy)
{
    int step, sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1;
    int nx = dx > 0 ? dx : -dx, ny = dy > 0 ? dy : -dy;
    for (step = 0; step < nx; step++) {
        if (box_hits_solid(harry_x + sx, harry_y, HARRY_W, HARRY_H))
            break;
        harry_x += sx;
    }
    if (harry_x < 0) harry_x = 0;
    if (harry_x > 128 - HARRY_W) harry_x = 128 - HARRY_W;
    for (step = 0; step < ny; step++) {
        if (box_hits_solid(harry_x, harry_y + sy, HARRY_W, HARRY_H)) {
            if (sy > 0)
                grounded = 1;
            harry_vy = 0;
            break;
        }
        harry_y += sy;
    }
}

static int dir_x(int input)
{
    return (input & MOVE_LEFT) ? -1 : (input & MOVE_RIGHT) ? 1 : 0;
}

/* balao: sobe sozinho, Harry pega no cesto, direciona com
 * esquerda/direita e solta com fogo. Devolve 1 se trocou
 * de tela (balao da tela 5 sobe pelo teto ate o rio). */
static int update_balloon(int input, int fire_edge)
{
    const struct balloon_def *b = &balloon_defs[screen_no];
    if (!balloon_active)
        return 0;
    if (balloon_cooldown > 0)
        balloon_cooldown--;
    if (on_balloon) {
        if (input & MOVE_LEFT) {
            balloon_x--;
            facing = -1;
        }
        if (input & MOVE_RIGHT) {
            balloon_x++;
            facing = 1;
        }
        if (balloon_x < b->xmin) balloon_x = b->xmin;
        if (balloon_x > b->xmax) balloon_x = b->xmax;
        balloon_y--;
        harry_x = balloon_x + 1;
        harry_y = balloon_y + 18;
        if (fire_edge) {
            on_balloon = 0;
            harry_vy = -6;
            balloon_cooldown = 40;
            sfx_start(7);
            return 0;
        }
        if (balloon_y <= b->ymin) {
            if (screen_no == 4) {   /* sobe ate o rio da tela 4 */
                int hx = harry_x;
                on_balloon = 0;
                enter_screen(3, hx, 152);
                sfx_start(5);
                return 1;
            }
            /* topo do curso: solta Harry e o balao recomeca */
            on_balloon = 0;
            harry_vy = -6;
            balloon_cooldown = 40;
            balloon_y = b->ymax;
            balloon_x = b->x;
        }
        return 0;
    }
    balloon_y--;
    if (balloon_y <= b->ymin) {
        balloon_y = b->ymax;
        balloon_x = b->x;
    }
    if (balloon_cooldown <= 0 &&
        boxes_overlap(harry_x, harry_y, HARRY_W, HARRY_H,
                      balloon_x + 1, balloon_y + 10, 10, 11)) {
        on_balloon = 1;
        climbing = 0;
        swimming = 0;
        harry_vy = 0;
        harry_x = balloon_x + 1;
        harry_y = balloon_y + 18;
        sfx_start(7);
    }
    return 0;
}

/* devolve 1 se trocou de tela */
static int update_harry(int input, int fire_edge)
{
    int was_swimming = swimming;
    if (on_balloon)
        return 0;                   /* posicao vem do balao */
    if (input & MOVE_LEFT) facing = -1;
    if (input & MOVE_RIGHT) facing = 1;

    /* escada: cima/baixo sobre ela comeca a subir/descer */
    if (!climbing && on_ladder() && (input & (MOVE_UP | MOVE_DOWN)))
        climbing = 1;
    if (climbing) {
        swimming = 0;
        if (!on_ladder()) {
            climbing = 0;
        } else {
            int vy = (input & MOVE_UP) ? -2 :
                     (input & MOVE_DOWN) ? 2 : 0;
            int vx = dir_x(input);
            if (fire_edge) {        /* pula da escada */
                climbing = 0;
                harry_vy = -9;
                grounded = 0;
                jumps++;
                sfx_start(1);
            } else {
                grounded = 0;
                move_axis(vx, vy);
                harry_vy = 0;
                goto transitions;
            }
        }
    }

    swimming = in_water();
    if (swimming && !was_swimming)
        sfx_start(5);               /* respingo */
    if (swimming) {
        int vx = dir_x(input);
        int vy = (input & MOVE_UP) ? -1 :
                 (input & MOVE_DOWN) ? 1 : 0;
        grounded = 0;
        harry_vy = 0;
        /* fogo perto da superficie: pula para fora da agua */
        if (fire_edge &&
            tile_at_px(harry_x + 5, harry_y + 2) != '~') {
            swimming = 0;
            harry_vy = -9;
            jumps++;
            sfx_start(1);
            move_axis(facing * 2, -((-harry_vy) >> 1));
            goto transitions;
        }
        move_axis(vx, vy);
        goto transitions;
    }

    /* corrida e pulo com gravidade */
    if (fire_edge && grounded) {
        harry_vy = -9;
        grounded = 0;
        jumps++;
        sfx_start(1);
    } else if (grounded) {
        harry_vy = 0;
    } else if (harry_vy < 8) {
        harry_vy++;
    }
    grounded = 0;
    move_axis(dir_x(input) * 2,
              harry_vy >= 0 ? harry_vy >> 1 : -((-harry_vy) >> 1));
    if (harry_vy >= 0 &&
        box_hits_solid(harry_x, harry_y + 1, HARRY_W, HARRY_H))
        grounded = 1;

transitions:
    if (harry_y < HUD_H) {
        if (screen_no > 0) {
            enter_screen(screen_no - 1, harry_x, 192 - HARRY_H - 2);
            return 1;
        }
        harry_y = HUD_H;
        harry_vy = 0;
    }
    if (harry_y + HARRY_H > 192) {
        if (screen_no < NSCREEN - 1) {
            enter_screen(screen_no + 1, harry_x, HUD_H + 2);
            return 1;
        }
        harry_y = 192 - HARRY_H;
        grounded = 1;
    }
    return 0;
}

static int update_enemies(void)
{
    int i;
    static const signed char bob[4] = { 0, -2, 0, 2 };
    for (i = 0; i < nenemies; i++) {
        struct enemy *e = &enemies[i];
        if (e->type == 4) {         /* ra: senta e pula */
            int phase;
            if (++e->timer >= 70)
                e->timer -= 70;
            phase = e->timer;
            if (phase < 40) {
                e->y = e->base_y;
            } else {
                int p = phase - 40;         /* 0..29 */
                e->y = e->base_y - (p * (30 - p)) / 12;
                if ((frame_no & 1) == 0)
                    e->x += e->dir;
                if (e->x <= e->minx) { e->x = e->minx; e->dir = 1; }
                if (e->x >= e->maxx) { e->x = e->maxx; e->dir = -1; }
            }
        } else {
            int speed = 1;
            if (e->type == 3 && (frame_no & 1))
                speed = 0;          /* escorpiao mais lento */
            e->x += e->dir * speed;
            if (e->x <= e->minx) { e->x = e->minx; e->dir = 1; }
            if (e->x >= e->maxx) { e->x = e->maxx; e->dir = -1; }
            if (e->type == 1)
                e->y = e->base_y + bob[(frame_no >> 3) & 3];
            else if (e->type == 2)
                e->y = e->base_y + bob[(frame_no >> 3) & 3] * 2;
        }
        if (invuln <= 0 &&
            boxes_overlap(harry_x + 1, harry_y + 1,
                          HARRY_W - 2, HARRY_H - 2,
                          e->x + 2, e->y + 1,
                          e->type == 2 ? 12 : 8, 6))
            return 1;
    }
    return 0;
}

/* tesouro e cruz; devolve 1 se completou a expedicao */
static int check_pickups(void)
{
    const struct treasure_def *t = &treasure_defs[screen_no];
    int cx = checkpoint_defs[screen_no][0];
    int cy = checkpoint_defs[screen_no][1];
    if (!treasure_taken[screen_no] &&
        boxes_overlap(harry_x, harry_y, HARRY_W, HARRY_H,
                      t->x, t->y, 10, 10)) {
        treasure_taken[screen_no] = 1;
        treasures_found++;
        add_score(t->value * 100);
        sfx_start(2);
        if (treasures_found >= NSCREEN)
            return 1;
    }
    if (boxes_overlap(harry_x, harry_y, HARRY_W, HARRY_H,
                      cx, cy, 9, 12) &&
        checkpoint_screen != screen_no) {
        checkpoint_screen = screen_no;
        checkpoint_x = cx + 1;
        checkpoint_y = cy - 2;
        sfx_start(4);
    }
    return 0;
}

static void pause_frames(int n)
{
    int i;
    for (i = 0; i < n; i++) {
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
}

/* joga ate o placar zerar; devolve sempre 0 (fim de jogo) */
static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    unsigned int score_ticks = ticks;

    score = START_SCORE;
    treasures_found = 0;
    expedition = 1;
    hits = 0;
    jumps = 0;
    memset(treasure_taken, 0, sizeof(treasure_taken));
    checkpoint_screen = 0;
    checkpoint_x = checkpoint_defs[0][0] + 1;
    checkpoint_y = checkpoint_defs[0][1] - 2;
    facing = 1;
    harry_vy = 0;
    grounded = 0;
    climbing = 0;
    swimming = 0;
    invuln = 0;
    enter_screen(0, 16, 98);

    while (score > 0) {
        int input, dt, step, hit = 0, complete = 0, changed = 0;
        int fire_edge;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 8) dt = 8;
        frame_no++;

        input = read_input();
        fire_edge = (input & MOVE_FIRE) && !(prev_input & MOVE_FIRE);
        prev_input = input;

        erase_entities();
        for (step = 0; step < dt && !hit && !complete; step++) {
            if (update_balloon(input, fire_edge))
                changed = 1;
            else if (update_harry(input, fire_edge))
                changed = 1;
            fire_edge = 0;
            if (update_enemies())
                hit = 1;
            if (check_pickups())
                complete = 1;
            if (invuln > 0) invuln--;
            if (changed)
                break;
        }

        /* placar desce com o tempo: 2 pontos por segundo */
        if (now - score_ticks >= 368U) {
            score_ticks += 368U;
            score -= 2;
        }

        if ((frame_no & 15) == 0) {         /* agua ondulando */
            water_frame ^= 1;
            redraw_water();
        }
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);

        if (complete) {             /* os 8 tesouros! */
            add_score(1000);
            draw_hud(0);
            rect_fast(14, 78, 100, 34, COL_GREEN);
            rect_fast(16, 80, 96, 30, COL_BLUE);
            draw_text_c(86, "TESOURO COMPLETO", COL_YELLOW, 1);
            draw_text_c(96, "BONUS 1000", COL_GREEN, 1);
            sfx_start(6);
            pause_frames(70);
            sound_off();
            expedition++;
            treasures_found = 0;
            memset(treasure_taken, 0, sizeof(treasure_taken));
            checkpoint_screen = 0;
            checkpoint_x = checkpoint_defs[0][0] + 1;
            checkpoint_y = checkpoint_defs[0][1] - 2;
            invuln = 60;
            goto respawn;
            prev_input = 0xFFFF;
            last_ticks = ticks;
            score_ticks = ticks;
            continue;
        }
        if (hit) {                  /* volta a cruz, perde pontos */
            hits++;
            score -= HIT_PENALTY;
            draw_hud(0);
            sfx_start(3);
            pause_frames(30);
            sound_off();
            if (score <= 0)
                break;
            invuln = 90;
        respawn:
            facing = 1;
            harry_vy = 0;
            climbing = 0;
            swimming = 0;
            if (complete)
                enter_screen(0, 16, 98);
            else
                enter_screen(checkpoint_screen, checkpoint_x,
                             checkpoint_y);
            prev_input = 0xFFFF;
            last_ticks = ticks;
            score_ticks = ticks;
            continue;
        }
        frame_wait();
    }
    if (score < 0)
        score = 0;
    return 0;
}

/* ---------------- titulo e fim de jogo ---------------- */

static void draw_title_scene(void)
{
    int i;
    for (i = 0; i < 16; i++) {
        blit_tile(i * 8, 52, PAT_ROCHA_BASE);
        blit_tile(i * 8, 116, i >= 10 && i <= 13 ?
                  PAT_AGUA0 : PAT_ROCHA_TOPO);
    }
    for (i = 0; i < 3; i++)
        blit_tile(16 + i * 40, 68, PAT_ESTALACTITE);
    blit_tile(88, 84, PAT_ESCADA);
    blit_tile(88, 100, PAT_ESCADA);
    /* balao, Harry, morcego, cruz e tesouro */
    balloon_active = 1;
    balloon_x = 18;
    balloon_y = 66 + ((frame_no >> 3) & 3);
    draw_balloon();
    harry_x = 48; harry_y = 100; facing = 1;
    grounded = 1; climbing = 0; swimming = 0; on_balloon = 0;
    invuln = 0;
    draw_harry();
    {
        struct enemy bat;
        bat.type = 1; bat.x = 70; bat.y = 78; bat.dir = 1;
        draw_enemy(&bat);
    }
    rect_fast(103, 100, 3, 12, COL_RED);
    rect_fast(100, 103, 9, 3, COL_RED);
    screen_no = 0;
    map_off = 0;
    treasure_taken[0] = 0;
    /* barra de ouro decorativa */
    rect_fast(66, 108, 6, 3, COL_YELLOW);
    rect_fast(64, 111, 10, 5, COL_YELLOW);
}

static void draw_title(void)
{
    int i;
    rect_fast(0, 0, 128, 192, COL_BLUE);
    for (i = 0; i < 40; i++)
        plot((i * 37) & 127, (i * 53) % 192, COL_GREEN);
    draw_text(6, 7, "PITFALL II", COL_RED, 3);
    draw_text(4, 5, "PITFALL II", COL_YELLOW, 3);
    rect_fast(4, 23, 120, 2, COL_GREEN);
    draw_text_c(28, "LOST CAVERNS", COL_GREEN, 2);
    draw_text_c(40, "MC-1000", COL_YELLOW, 1);
    frame_no = 2;
    draw_title_scene();
    {
        static const struct txt lines[] = {
            {255, 138, COL_YELLOW, 1, "PEGUE 8 TESOUROS"},
            {255, 148, COL_GREEN, 1, "Q SOBE A DESCE O P LADOS"},
            {255, 156, COL_GREEN, 1, "M PULA CRUZ RETORNO"},
            {255, 164, COL_GREEN, 1, "MARCELO COELHO SILVA"}
        };
        draw_texts(lines, 4);
    }
    if (hi_score > 0) {
        draw_text(34, 172, "RECORDE", COL_GREEN, 1);
        draw_num(66, 172, hi_score, 4, COL_YELLOW);
    }
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    draw_title();
    jingle_reset();
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            sound_off();
            return;
        }
        prev = input;
        jingle_tick();
        frame_wait();
        frame_no++;
        if ((frame_no & 3) == 0) {      /* anima a cena */
            rect_fast(14, 62, 22, 42, COL_BLUE);
            rect_fast(44, 96, 20, 20, COL_BLUE);
            rect_fast(68, 74, 18, 14, COL_BLUE);
            draw_title_scene();
        }
        if ((frame_no & 15) == 0) {     /* prompt piscando */
            rect_fast(8, 182, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(183, "M TECLADO FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 58, 100, 76, COL_GREEN);
    rect_fast(16, 60, 96, 72, COL_BLUE);
    {
        static const struct txt lines[] = {
            {255, 70, COL_RED, 2, "FIM DE JOGO"},
            {255, 68, COL_YELLOW, 2, "FIM DE JOGO"},
            {34, 94, COL_GREEN, 1, "PONTOS"},
            {34, 104, COL_GREEN, 1, "RECORDE"},
            {255, 124, COL_GREEN, 1, "FOGO VOLTA"}
        };
        draw_texts(lines, 5);
    }
    draw_num(62, 94, score, 4, COL_YELLOW);
    draw_num(66, 104, hi_score, 4, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(114, "NOVO RECORDE!", COL_RED, 1);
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
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    memset((void *)page, 0xFF, 256); /* musica/shape desligados */
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    memset((void *)MC_RECORD, 0, 16);
    memset((void *)MC_KEY0, 0xFF, 4);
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

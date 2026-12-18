/*
 * MILLIPEDE MC-1000 - conversao homebrew para o CCE MC-1000
 * ---------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do campo de cogumelos e flores:
 * milipede segmentada serpenteando fileira a fileira (desce ao
 * bater em cogumelo, flor, bomba de DDT ou borda; segmento
 * atingido vira cogumelo e divide a milipede), aranhas, abelhas
 * que descem deixando cogumelos, besouros que fazem flores
 * indestrutiveis nascerem, libelulas e mosquitos em voo, bombas
 * de DDT que explodem em area ao serem atingidas e enxames de
 * insetos entre as fases. Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos e sons sao originais.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall!/Centipede MC-1000): modo de jogo do MC-1000 (fita
 * principal -subtype=gaming/TLOAD, origem 0x0100, entrada
 * 0x0200, pagina de variaveis 0x0100-0x01FF reinicializada,
 * placar espelhado em MC_SCOREA/MC_SCOREB, IRQ da ROM nao
 * encadeada), MC6847 em CG6 128x192 4 cores (porta 0x80=0x98,
 * CSS=0 verde/amarelo/azul/vermelho; a cor distingue cogumelo,
 * flor, DDT e cada inseto -- em RG6 256x192 2 cores eles se
 * confundiriam), celulas de 4x6 px (grade 32x30), desenho
 * incremental, AY-3-8910 direto com reg7 reescrito a cada
 * varredura da matriz, modo de entrada por quem comeca (fogo =
 * joystick, M/espaco = teclado; Q e o mesmo ponto eletrico do
 * "baixo" do joystick 1) e IRQ propria de 368 Hz com dt.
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
#define COL_BLUE    2
#define COL_RED     3

#define TOP         12          /* HUD acima; campo comeca aqui */
#define COLS        32
#define ROWS        30
#define CELLW       4
#define CELLH       6
#define PLAYER_ROW  24          /* area do jogador: linhas 24..29 */
#define MAXSEG      16
#define MAXFLY      6
#define CELL_FLOWER 5
#define CELL_DDT    6

static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* rect_fast em assembly, reaproveitado do Freeway v2 */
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
/* fonte 3x5 original, indexada por caractere-32 (lookup direto) */
static const unsigned int font_rows[64] = {
    0x0000, 0x2482, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x01C0, 0x0000, 0x12A4,
    0x7B6F, 0x2C97, 0x73E7, 0x72CF, 0x5BC9, 0x79CF, 0x79EF, 0x7292,
    0x7BEF, 0x7BCF, 0x0410, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396B,
    0x5BED, 0x7497, 0x326A, 0x5BAD, 0x4927, 0x5FED, 0x5FFD, 0x2B6A,
    0x6BA4, 0x2B73, 0x6BAD, 0x388E, 0x7492, 0x5B6F, 0x5B6A, 0x5BFD,
    0x5AAD, 0x5A92, 0x72A7, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
};

static void draw_text(int x, int y, const char *s, unsigned char c, int scale)
{
    int r, col;
    unsigned int g;
    for (; *s; s++) {
        g = font_rows[(*s - 32) & 63];
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++)
                if (g & (0x4000 >> (r * 3 + col)))
                    rect_fast(x + col * scale, y + r * scale,
                              scale, scale, c);
        x += 4 * scale;
    }
}

struct text_line { unsigned char x, y, c; const char *s; };

static void draw_lines(const struct text_line *t, int n)
{
    while (n-- > 0) {
        draw_text(t->x, t->y, t->s, t->c, 1);
        t++;
    }
}

static void draw_num(int x, int y, unsigned int value, int digits, unsigned char c)
{
    char buf[7], rev[7];
    int i, n = 0;
    if (!value)
        rev[n++] = '0';
    while (value) {
        unsigned int q = 0;
        while (value >= 10) {
            value -= 10;
            q++;
        }
        rev[n++] = (char)('0' + value);
        value = q;
    }
    for (i = 0; i < digits; i++)
        buf[i] = i < digits - n ? '0' : rev[digits - 1 - i];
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
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;    /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;   /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||       /* M */
                     (scan_line(0xEF) & 0x08);         /* espaco */
    if (input_fire_joy || input_fire_key) input |= MOVE_FIRE;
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

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: morte/explosao.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static signed char sfx_frames;
static unsigned char sfx_kind; /*1 tiro 2 segmento 3 cogumelo 4 bicho 5 morte
                        6 fase/vida extra 7 pulga ferida*/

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

static void sound_off(void);

static void ay_init(void)
{
    ay_write(7, AY_MIXER);
    sound_off();
    sfx_frames = 0;
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sfx_start(int kind)
{
    static const signed char dur[9] = {0, 6, 10, 4, 16, 42, 48, 4, 36};
    sfx_kind = (unsigned char)kind;
    sfx_frames = dur[kind];
}

static void sfx_tick(int dt)
{
    int e;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        sound_off();
        return;
    }
    e = sfx_frames;
    if (sfx_kind == 1)
        ay_tone(0, 90 + (6 - e) * 70, 9);       /* tiro */
    else if (sfx_kind == 2)
        ay_tone(0, 500 - e * 40, 11);           /* segmento */
    else if (sfx_kind == 3)
        ay_tone(0, 800, 8);                     /* cogumelo/flor */
    else if (sfx_kind == 4) {
        ay_tone(0, 200 + ((16 - e) & 3) * 90, 11);
        ay_noise(6, 7);
    } else if (sfx_kind == 5) {
        ay_tone(0, 120 + (42 - e) * 16, 12);    /* morte */
        ay_noise(10, 10);
    } else if (sfx_kind == 6)
        ay_tone(0, 320 - ((48 - e) >> 3) * 36, 11);
    else {                                      /* explosao do DDT */
        ay_tone(0, 60 + e * 4, 12);
        ay_noise(4, 12);
    }
}

/* linha da grade de um y de pixel, sem divisao */
static int row_of(int py)
{
    int cy = 0;
    py -= TOP;
    while (py >= CELLH) {
        py -= CELLH;
        cy++;
    }
    return cy;
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
unsigned char player_x, player_y;
unsigned int score;
unsigned char lives;
unsigned char level;
unsigned char seg_count;
unsigned char mushrooms_count;
unsigned char ddt_count;
unsigned char shots_fired;
unsigned char segs_killed;
unsigned char spider_on, beetle_on;
unsigned char bullet_on;
unsigned char game_state;       /* 0 titulo 1 jogo 2 fim */
int spider_timer, beetle_timer, flyer_timer;
unsigned char spider_x, spider_y, beetle_y;
signed char beetle_x;
unsigned char flyer_type[MAXFLY]; /* 0 nada 1 abelha 2 libelula 3 mosquito */
unsigned char flyer_x[MAXFLY], flyer_y[MAXFLY];
unsigned char swarm_on, swarm_left; /* enxame entre fases */
unsigned char explosion_on, ddt_exploded;
unsigned char invuln;
signed char seg_timer;          /* quadros ate o proximo passo */
/* grade do campo empacotada, 2 celulas por byte (nibbles):
 * 0 = vazio; 1..4 = cogumelo (vida); 5 = flor indestrutivel;
 * 6 = bomba de DDT. Indice = linha*32 + coluna. */
unsigned char mush[COLS * ROWS / 2];

static unsigned char cell_get(int i)
{
    unsigned char b = mush[i >> 1];
    return (i & 1) ? (unsigned char)(b >> 4) : (unsigned char)(b & 15);
}

static void cell_set(int i, unsigned char v)
{
    if (i & 1)
        mush[i >> 1] = (unsigned char)((mush[i >> 1] & 15) | (v << 4));
    else
        mush[i >> 1] = (unsigned char)((mush[i >> 1] & 0xF0) | v);
}
/* segmentos da milipede (celulas da grade) */
signed char seg_x[MAXSEG], seg_y[MAXSEG], seg_dir[MAXSEG];
unsigned char seg_on[MAXSEG], seg_head[MAXSEG], seg_dive[MAXSEG];

static unsigned int hi_score;
static unsigned int next_extra;
static int frame_no;
static unsigned char bullet_x, bullet_y;
static signed char spider_vx, spider_vy, spider_turn;
static signed char beetle_vx, beetle_hp, beetle_cell;
static signed char flyer_vx[MAXFLY], flyer_vy[MAXFLY];
static unsigned char flyer_cycle, swarm_spawned;
static signed char swarm_timer;
static signed char explosion_x;
static unsigned char explosion_y;
static unsigned int rng_state;

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static unsigned char centenas(unsigned int v)
{
    unsigned char n = 0;
    while (v >= 100 && n < 255) {
        v -= 100;
        n++;
    }
    return n;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 = centenas(score);
    *(volatile unsigned char *)0x0124 = centenas(hi_score);
}

static void add_score(unsigned int pts)
{
    score += pts;
    if (score >= next_extra) {
        next_extra += 15000U;
        if (lives < 6) {
            lives++;
            sfx_start(6);
        }
    }
    mirror_score();
}

/* ---------------- desenho das celulas e entidades ---------------- */
/* sprites originais como tabelas de retangulos empacotados:
 * byte0 = dx<<4|dy, byte1 = (w-1)<<5|(h-1)<<2|cor, fim 0xFF */
static const unsigned char spr_player[] = {0x30,0x29,0x13,0xA4,0x05,0xE7,0x34,0x21,0xFF};
static const unsigned char spr_spider[] = {0x02,0x43,0x72,0x43,0x05,0x43,0x75,0x43,0x31,0x71,0x42,0x22,0x44,0x23,0xFF};
static const unsigned char spr_beetle[] = {0x21,0xAC,0x41,0x2F,0x12,0x01,0x82,0x01,0x25,0xA3,0xFF};
static const unsigned char spr_bee[] = {0x00,0x81,0x11,0x4D,0x13,0x42,0xFF};
static const unsigned char spr_dragon[] = {0x00,0x81,0x50,0x61,0x05,0x81,0x55,0x61,0x31,0x4C,0xFF};
static const unsigned char spr_mosq[] = {0x00,0x81,0x05,0x81,0x11,0x4F,0xFF};
static const unsigned char spr_head[] = {0x00,0x71,0x12,0x22,0x14,0x23,0x05,0x60,0xFF};
static const unsigned char spr_body[] = {0x01,0x6F,0x12,0x21,0x05,0x60,0xFF};
static const unsigned char spr_flower[] = {0x00,0x6B,0x11,0x21,0x13,0x08,0xFF};
static const unsigned char spr_ddt[] = {0x10,0x01,0x01,0x6D,0x02,0x63,0xFF};
static const unsigned char spr_mush4[] = {0x10,0x00,0x01,0x64,0x13,0x29,0xFF};
static const unsigned char spr_mush2[] = {0x01,0x44,0x13,0x29,0xFF};
static const unsigned char spr_mush1[] = {0x11,0x24,0x13,0x29,0xFF};

static void draw_sprite(int x, int y, const unsigned char *t)
{
    while (*t != 0xFF) {
        rect_fast(x + (t[0] >> 4), y + (t[0] & 15),
                  ((t[1] >> 5) & 7) + 1, ((t[1] >> 2) & 7) + 1, t[1] & 3);
        t += 2;
    }
}

static void draw_cell(int cx, int cy)
{
    int x = cx * CELLW, y = TOP + cy * CELLH;
    unsigned char m = cell_get(cy * COLS + cx);
    rect_fast(x, y, CELLW, CELLH, COL_BLUE);
    if (m == CELL_FLOWER)
        draw_sprite(x, y, spr_flower);
    else if (m == CELL_DDT)
        draw_sprite(x, y, spr_ddt);
    else if (m >= 3)
        draw_sprite(x, y, spr_mush4);
    else if (m == 2)
        draw_sprite(x, y, spr_mush2);
    else if (m == 1)
        draw_sprite(x, y, spr_mush1);
}

static void draw_segment(int i)
{
    draw_sprite(seg_x[i] * CELLW, TOP + seg_y[i] * CELLH,
                seg_head[i] ? spr_head : spr_body);
}

static void draw_all_segments(void)
{
    int i;
    for (i = 0; i < MAXSEG; i++)
        if (seg_on[i])
            draw_segment(i);
}

/* apaga um retangulo repintando fundo, celulas e segmentos */
static void erase_rect(int x, int y, int w, int h)
{
    int cx, cy, i;
    if (x < 0) { w += x; x = 0; }
    if (y < TOP) { h -= TOP - y; y = TOP; }
    if (x + w > 128) w = 128 - x;
    if (y + h > 192) h = 192 - y;
    if (w <= 0 || h <= 0)
        return;
    rect_fast(x, y, w, h, COL_BLUE);
    for (cy = row_of(y); TOP + cy * CELLH < y + h; cy++)
        for (cx = x >> 2; cx * CELLW < x + w; cx++)
            if (cx < COLS && cy < ROWS && cell_get(cy * COLS + cx))
                draw_cell(cx, cy);
    for (i = 0; i < MAXSEG; i++)
        if (seg_on[i] && seg_x[i] >= (x >> 2) &&
            seg_x[i] * CELLW < x + w &&
            seg_y[i] >= row_of(y) &&
            TOP + seg_y[i] * CELLH < y + h)
            draw_segment(i);
}

static void draw_player(void)
{
    draw_sprite(player_x, player_y, spr_player);
}

static void draw_spider(void)
{
    draw_sprite(spider_x, spider_y, spr_spider);
}

static void draw_beetle(void)
{
    draw_sprite(beetle_x, beetle_y, spr_beetle);
}

static void draw_flyer(int i)
{
    draw_sprite(flyer_x[i], flyer_y[i],
                flyer_type[i] == 1 ? spr_bee :
                flyer_type[i] == 2 ? spr_dragon : spr_mosq);
}

static int hud_score;
static signed char hud_lives, hud_level;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, TOP, COL_BLUE);
        rect_fast(0, TOP - 1, 128, 1, COL_GREEN);
        static const struct text_line labels[3] = {
            {2, 3, COL_GREEN, "PONTOS"},
            {70, 3, COL_GREEN, "FASE"},
            {98, 3, COL_GREEN, "VIDAS"}
        };
        draw_lines(labels, 3);
        hud_score = hud_lives = hud_level = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 3, 24, 5, COL_BLUE);
        draw_num(28, 3, score, 6, COL_YELLOW);
        mirror_score();
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(88, 3, 8, 5, COL_BLUE);
        draw_num(88, 3, (unsigned int)level, 2, COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(120, 2, 8, 7, COL_BLUE);
        draw_num(120, 3, (unsigned int)lives, 1, COL_YELLOW);
        rect_fast(125, 3, 2, 4, COL_YELLOW);
    }
}

static void draw_field(void)
{
    int cx, cy;
    rect_fast(0, TOP, 128, 192 - TOP, COL_BLUE);
    for (cy = 0; cy < ROWS; cy++)
        for (cx = 0; cx < COLS; cx++)
            if (cell_get(cy * COLS + cx))
                draw_cell(cx, cy);
    draw_hud(1);
    draw_all_segments();
}

/* ---------------- campo de cogumelos ---------------- */
static void recount_mushrooms(void)
{
    int i;
    mushrooms_count = ddt_count = 0;
    for (i = 0; i < COLS * ROWS; i++) {
        unsigned char m = cell_get(i);
        if (m >= 1 && m <= 4)
            mushrooms_count++;
        else if (m == CELL_DDT)
            ddt_count++;
    }
}

static void scatter_mushrooms(int target)
{
    int guard = 0;
    if (target > 52) target = 52;
    while (mushrooms_count < target && guard++ < 4000) {
        int cx = rnd() & 31;
        int cy = 1 + (rnd() & 31);      /* linhas 1..27 */
        if (cy > 27) cy -= 16;
        if (!cell_get(cy * COLS + cx)) {
            cell_set(cy * COLS + cx, 4);
            mushrooms_count++;
        }
    }
}

/* planta flores/bombas de DDT em celulas vazias */
static void place_special(unsigned char value, int count)
{
    int guard = 0;
    while (count > 0 && guard++ < 2000) {
        int cx = rnd() & 31;
        int cy = 2 + (rnd() & 15) + (rnd() & 8); /* linhas 2..25 */
        if (!cell_get(cy * COLS + cx)) {
            cell_set(cy * COLS + cx, value);
            count--;
        }
    }
    recount_mushrooms();
}

/* entre vidas/fases: cogumelos danificados voltam inteiros
 * (+5 pontos cada); flores e DDT ficam */
static void restore_mushrooms(int award)
{
    int i;
    for (i = 0; i < COLS * ROWS; i++)
        if (cell_get(i) >= 1 && cell_get(i) < 4) {
            /* danificado volta inteiro */
            cell_set(i, 4);
            if (award)
                add_score(5);
        }
}

/* ---------------- milipede ---------------- */
static void spawn_millipede(void)
{
    int i, len, heads, idx = 0;
    memset(seg_on, 0, sizeof(seg_on));
    len = 13 - level;                   /* fase 1: 12 segmentos */
    if (len < 6) len = 6;
    heads = level - 1;                  /* cabecas soltas extras */
    if (heads > 4) heads = 4;
    if (len + heads > MAXSEG)
        len = MAXSEG - heads;
    for (i = 0; i < len + heads; i++, idx++) {
        seg_on[idx] = 1;
        seg_dive[idx] = 0;
        if (i < len) {
            seg_head[idx] = (i == 0);
            seg_x[idx] = (signed char)(20 - i);
            seg_y[idx] = 0;
            seg_dir[idx] = 1;
        } else {
            int h = i - len;
            seg_head[idx] = 1;
            seg_x[idx] = (signed char)((h & 1) ? 31 : 0);
            seg_y[idx] = (signed char)(1 + h);
            seg_dir[idx] = (h & 1) ? -1 : 1;
        }
    }
    seg_count = idx;
    seg_timer = 2;
}

static int seg_step_interval(void)
{
    int v = 6 - (level >> 1);              /* fase 1: passo/6 quadros */
    if (v < 2) v = 2;
    return v;
}

/* um passo da milipede: serpenteia fileira a fileira; bater em
 * cogumelo, flor, DDT ou borda desce (ou sobe, na area do
 * jogador) e inverte o sentido */
static void step_millipede(void)
{
    int i;
    for (i = 0; i < MAXSEG; i++)
        if (seg_on[i])
            draw_cell(seg_x[i], seg_y[i]);      /* apaga (fundo) */
    for (i = 0; i < MAXSEG; i++) {
        int nx;
        if (!seg_on[i])
            continue;
        nx = seg_x[i] + seg_dir[i];
        if (nx < 0 || nx >= COLS || cell_get(seg_y[i] * COLS + nx)) {
            if (seg_y[i] >= ROWS - 1) {
                seg_y[i] = ROWS - 2;            /* fundo: volta a subir */
                seg_dir[i] = -seg_dir[i];
                seg_dive[i] = 2;                /* 2 = subindo */
            } else if (seg_dive[i] == 2) {      /* subindo na area */
                seg_y[i]--;
                seg_dir[i] = -seg_dir[i];
                if (seg_y[i] <= PLAYER_ROW)
                    seg_dive[i] = 0;
            } else {
                seg_y[i]++;                     /* desce uma fileira */
                seg_dir[i] = -seg_dir[i];
            }
        } else {
            seg_x[i] = (signed char)nx;
        }
    }
    draw_all_segments();
}

/* segmento atingido: vira cogumelo e a milipede se divide
 * (o segmento seguinte vira cabeca nova) */
static void kill_segment(int i)
{
    add_score(seg_head[i] ? 100 : 10);
    segs_killed++;
    cell_set(seg_y[i] * COLS + seg_x[i], 4);
    seg_on[i] = 0;
    seg_count--;
    if (i + 1 < MAXSEG && seg_on[i + 1] && !seg_head[i + 1])
        seg_head[i + 1] = 1;
    draw_cell(seg_x[i], seg_y[i]);
    mushrooms_count++;
    sfx_start(2);
}

/* ---------------- bichos ---------------- */
static void spawn_spider(void)
{
    spider_on = 1;
    spider_x = (rnd() & 1) ? 0 : 118;
    spider_vx = spider_x == 0 ? 1 : -1;
    spider_y = 138 + (rnd() & 31);
    spider_vy = (rnd() & 1) ? 1 : -1;
    spider_turn = 30;
}

static void spawn_beetle(void)
{
    beetle_on = 1;
    beetle_hp = 2;
    beetle_x = (rnd() & 1) ? 0 : 118;
    beetle_vx = beetle_x == 0 ? 1 : -1;
    beetle_y = TOP + (3 + (rnd() & 15)) * CELLH;
    beetle_cell = -1;
}

/* tipo: 1 abelha (desce deixando cogumelos), 2 libelula (voa em
 * diagonal, pausa e deixa cogumelo), 3 mosquito (rapido, rebate) */
static void spawn_flyer(int type)
{
    int i;
    for (i = 0; i < MAXFLY; i++)
        if (!flyer_type[i]) {
            flyer_type[i] = (unsigned char)type;
            flyer_vx[i] = (rnd() & 1) ? 1 : -1;
            if (type == 1) {
                flyer_x[i] = (unsigned char)((rnd() & 31) * CELLW);
                flyer_y[i] = TOP;
                flyer_vy[i] = 2;
            } else {
                flyer_x[i] = flyer_vx[i] > 0 ? 0 : 119;
                flyer_y[i] = (unsigned char)(TOP + (rnd() & 31));
                flyer_vy[i] = 1;
                if (type == 3)
                    flyer_vx[i] *= 2;
            }
            return;
        }
}

static int flyers_active(void)
{
    int i, n = 0;
    for (i = 0; i < MAXFLY; i++)
        if (flyer_type[i])
            n++;
    return n;
}

static void clear_flyers(void)
{
    memset(flyer_type, 0, sizeof(flyer_type));
}

/* deixa um cogumelo na celula sob o inseto, se estiver vazia */
static void drop_mushroom(int px, int py)
{
    int cx = px >> 2, cy = row_of(py);
    if (cx >= 0 && cx < COLS && cy > 0 && cy < ROWS - 1 &&
        !cell_get(cy * COLS + cx) && (rnd() & 1)) {
        cell_set(cy * COLS + cx, 4);
        draw_cell(cx, cy);
        mushrooms_count++;
    }
}

static void update_bichos(void)
{
    int i, cx, cy;
    if (spider_on) {
        spider_x += spider_vx;
        spider_y += spider_vy;
        if (spider_x <= 0) { spider_x = 0; spider_vx = 1; }
        if (spider_x >= 118) { spider_x = 118; spider_vx = -1; }
        if (spider_y <= 118) { spider_y = 118; spider_vy = 1; }
        if (spider_y >= 185) { spider_y = 185; spider_vy = -1; }
        if (--spider_turn <= 0) {
            spider_turn = 20 + (rnd() & 31);
            if (rnd() & 1) spider_vy = -spider_vy;
            if ((rnd() & 3) == 0) spider_vx = -spider_vx;
        }
        cx = (spider_x + 5) >> 2;       /* come cogumelo que pisa */
        cy = row_of(spider_y + 3);
        if (cx < COLS && cy >= 0 && cy < ROWS &&
            cell_get(cy * COLS + cx) >= 1 &&
            cell_get(cy * COLS + cx) <= 4 && (rnd() & 3) == 0) {
            cell_set(cy * COLS + cx, 0);
            mushrooms_count--;
        }
    } else if (!swarm_on && --spider_timer <= 0) {
        spawn_spider();
    }

    if (beetle_on) {
        beetle_x += beetle_vx;
        cx = (beetle_x + 5) >> 2;
        cy = row_of(beetle_y);
        if (cx != beetle_cell && cx >= 0 && cx < COLS &&
            cy >= 0 && cy < ROWS) {
            beetle_cell = cx;
            /* besouro faz flor nascer: converte cogumelo e,
             * as vezes, planta em celula vazia */
            {
                unsigned char m = cell_get(cy * COLS + cx);
                if (m >= 1 && m <= 4) {
                    cell_set(cy * COLS + cx, CELL_FLOWER);
                    mushrooms_count--;
                } else if (!m && (rnd() & 3) == 0) {
                    cell_set(cy * COLS + cx, CELL_FLOWER);
                }
            }
        }
        if (beetle_x < -10 || beetle_x > 120) {
            beetle_on = 0;
            beetle_timer = 700 - level * 50;
            if (beetle_timer < 300) beetle_timer = 300;
        }
    } else if (!swarm_on && --beetle_timer <= 0) {
        spawn_beetle();
    }

    for (i = 0; i < MAXFLY; i++) {
        int phase;
        if (!flyer_type[i])
            continue;
        phase = frame_no + i * 13;
        if (flyer_type[i] == 2 && (phase & 31) >= 24) {
            if ((phase & 31) == 24)     /* libelula pausa e planta */
                drop_mushroom(flyer_x[i] + 4, flyer_y[i] + 3);
        } else {
            if (flyer_type[i] == 1 && (phase & 15) == 0)
                flyer_vx[i] = -flyer_vx[i];
            cx = flyer_x[i] + flyer_vx[i];
            flyer_x[i] = (unsigned char)(cx < 0 ? 0 : cx > 121 ? 121 : cx);
            flyer_y[i] = (unsigned char)(flyer_y[i] + flyer_vy[i]);
            if (flyer_type[i] == 1 && (phase & 7) == 0)
                drop_mushroom(flyer_x[i] + 2, flyer_y[i]);
            if (flyer_type[i] == 3) {   /* mosquito rebate */
                if (flyer_x[i] <= 2 || flyer_x[i] >= 119)
                    flyer_vx[i] = -flyer_vx[i];
                if ((phase & 31) == 0)
                    flyer_vy[i] = flyer_vy[i] == 1 ? 2 : 1;
            }
        }
        if (flyer_y[i] > 186)
            flyer_type[i] = 0;
    }

    if (swarm_on) {                     /* enxame entre fases */
        if (swarm_left > 0 && --swarm_timer <= 0) {
            swarm_timer = 36;
            spawn_flyer((swarm_spawned & 3) == 3 ? 1 : (swarm_spawned & 3) + 1);
            swarm_spawned++;
            swarm_left--;
        }
    } else if (--flyer_timer <= 0) {
        int c = flyer_cycle++ & 3;      /* abelha, abelha, libelula, mosquito */
        spawn_flyer(c == 3 ? 3 : c == 2 ? 2 : 1);
        flyer_timer = 300 - level * 25;
        if (flyer_timer < 150) flyer_timer = 150;
    }
}

/* ---------------- tiro ---------------- */
static int rects_hit(int x, int y, int w, int h,
                     int x2, int y2, int w2, int h2)
{
    return x < x2 + w2 && x + w > x2 && y < y2 + h2 && y + h > y2;
}

static int flyer_points(int type)
{
    return type == 1 ? 200 : type == 2 ? 500 : 400;
}

/* bomba de DDT atingida: explode em area (losango de raio 2
 * celulas), destruindo cogumelos, flores, segmentos e insetos;
 * outra bomba na area explode em cadeia */
static int in_blast(int px, int py, int cx, int cy)
{
    int dx = (px >> 2) - cx, dy = row_of(py) - cy;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    return dx + dy <= 2;
}

static void explode_ddt(int cx, int cy)
{
    int dx, dy, i;
    cell_set(cy * COLS + cx, 0);
    add_score(800);
    ddt_exploded++;
    explosion_on = 18;
    explosion_x = cx * CELLW - 8;
    explosion_y = TOP + cy * CELLH - 12;
    if (explosion_y < TOP) explosion_y = TOP;
    if (explosion_y > 162) explosion_y = 162;
    sfx_start(8);
    for (dy = -2; dy <= 2; dy++)
        for (dx = -2; dx <= 2; dx++) {
            int x = cx + dx, y = cy + dy;
            int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
            if (adx + ady > 2 || x < 0 || x >= COLS ||
                y < 0 || y >= ROWS)
                continue;
            if (cell_get(y * COLS + x) == CELL_DDT && (dx || dy))
                explode_ddt(x, y);
            else
                cell_set(y * COLS + x, 0);
            draw_cell(x, y);
        }
    for (i = 0; i < MAXSEG; i++) {
        int adx = seg_x[i] - cx, ady = seg_y[i] - cy;
        if (adx < 0) adx = -adx;
        if (ady < 0) ady = -ady;
        if (seg_on[i] && adx + ady <= 2) {
            add_score(seg_head[i] ? 100 : 10);
            segs_killed++;
            seg_on[i] = 0;
            seg_count--;
            if (i + 1 < MAXSEG && seg_on[i + 1] && !seg_head[i + 1])
                seg_head[i + 1] = 1;
        }
    }
    for (i = 0; i < MAXFLY; i++)
        if (flyer_type[i] &&
            in_blast(flyer_x[i] + 3, flyer_y[i] + 3, cx, cy)) {
            add_score(flyer_points(flyer_type[i]));
            flyer_type[i] = 0;
        }
    if (spider_on && in_blast(spider_x + 5, spider_y + 3, cx, cy)) {
        add_score(600);
        spider_on = 0;
        spider_timer = 240;
    }
    if (beetle_on && in_blast(beetle_x + 5, beetle_y + 3, cx, cy)) {
        add_score(300);
        beetle_on = 0;
        beetle_timer = 500;
    }
    recount_mushrooms();
}

/* avanca o tiro; devolve 1 se a milipede zerou */
static int update_bullet(void)
{
    int step, cx, cy, i;
    if (!bullet_on)
        return 0;
    for (step = 0; step < 3; step++) {
        bullet_y -= 2;
        if (bullet_y < TOP) {
            bullet_on = 0;
            return 0;
        }
        cx = (bullet_x + 1) >> 2;
        cy = row_of(bullet_y);
        for (i = 0; i < MAXSEG; i++)
            if (seg_on[i] && seg_x[i] == cx && seg_y[i] == cy) {
                bullet_on = 0;
                kill_segment(i);
                return seg_count <= 0 && !swarm_on;
            }
        if (spider_on && rects_hit(bullet_x, bullet_y, 2, 4,
                                   spider_x, spider_y, 10, 7)) {
            int d = player_y - spider_y;
            add_score(d > 60 ? 300 : d > 30 ? 600 : 900);
            spider_on = 0;
            spider_timer = 300 - level * 20;
            if (spider_timer < 120) spider_timer = 120;
            bullet_on = 0;
            sfx_start(4);
            return 0;
        }
        if (beetle_on && rects_hit(bullet_x, bullet_y, 2, 4,
                                   beetle_x, beetle_y, 10, 6)) {
            bullet_on = 0;
            if (--beetle_hp <= 0) {
                add_score(300);
                    beetle_on = 0;
                beetle_timer = 600;
                sfx_start(4);
            } else {
                sfx_start(3);
            }
            return 0;
        }
        for (i = 0; i < MAXFLY; i++)
            if (flyer_type[i] && rects_hit(bullet_x, bullet_y, 2, 4,
                                           flyer_x[i], flyer_y[i],
                                           flyer_type[i] == 2 ? 9 : 7, 6)) {
                add_score(flyer_points(flyer_type[i]));
                    flyer_type[i] = 0;
                bullet_on = 0;
                sfx_start(4);
                return 0;
            }
        if (cx >= 0 && cx < COLS && cy >= 0 && cy < ROWS &&
            cell_get(cy * COLS + cx)) {
            unsigned char m = cell_get(cy * COLS + cx);
            bullet_on = 0;
            if (m == CELL_DDT) {
                explode_ddt(cx, cy);
                return seg_count <= 0 && !swarm_on;
            }
            if (m == CELL_FLOWER) {     /* flor: indestrutivel */
                sfx_start(3);
                return 0;
            }
            if (m <= 1) {
                cell_set(cy * COLS + cx, 0);
                add_score(1);
                mushrooms_count--;
            } else {
                cell_set(cy * COLS + cx, m - 1);
            }
            draw_cell(cx, cy);
            sfx_start(3);
            return 0;
        }
    }
    return 0;
}

static int player_hit(void)
{
    int i;
    if (invuln > 0)
        return 0;
    for (i = 0; i < MAXSEG; i++)
        if (seg_on[i] &&
            rects_hit(player_x + 1, player_y + 1, 6, 6,
                      seg_x[i] * CELLW, TOP + seg_y[i] * CELLH,
                      CELLW, CELLH))
            return 1;
    if (spider_on && rects_hit(player_x + 1, player_y + 1, 6, 6,
                               spider_x + 1, spider_y, 8, 7))
        return 1;
    if (beetle_on && rects_hit(player_x + 1, player_y + 1, 6, 6,
                               beetle_x, beetle_y, 10, 6))
        return 1;
    for (i = 0; i < MAXFLY; i++)
        if (flyer_type[i] &&
            rects_hit(player_x + 1, player_y + 1, 6, 6,
                      flyer_x[i], flyer_y[i], 7, 6))
            return 1;
    return 0;
}

/* ---------------- partida ---------------- */
static void reset_player(void)
{
    player_x = 60;
    player_y = 180;
    bullet_on = 0;
    spider_on = beetle_on = 0;
    clear_flyers();
    explosion_on = 0;
    spider_timer = 240;
    beetle_timer = 500;
    flyer_timer = 180;
    invuln = 60;
}

static void start_wave(int new_field)
{
    swarm_on = 0;
    if (new_field) {
        memset(mush, 0, sizeof(mush));
        mushrooms_count = 0;
        scatter_mushrooms(34 + level * 2);
        place_special(CELL_FLOWER, 3 + level);
        place_special(CELL_DDT, 3);
    } else {
        restore_mushrooms(1);
        scatter_mushrooms(30 + level * 2);
        recount_mushrooms();
        if (ddt_count < 3)
            place_special(CELL_DDT, 3 - ddt_count);
        place_special(CELL_FLOWER, 2);
    }
    spawn_millipede();
    reset_player();
    draw_field();
    draw_player();
}

/* milipede limpa: enxame de insetos antes da proxima fase */
static void start_swarm(void)
{
    swarm_on = 1;
    swarm_left = 6 + level * 2;
    if (swarm_left > 16) swarm_left = 16;
    swarm_spawned = 0;
    swarm_timer = 20;
    spider_on = beetle_on = 0;
    sfx_start(6);
}

/* joga uma partida; devolve quando as vidas acabam */
static void play_game(void)
{
    unsigned int last_ticks = ticks;
    game_state = 1;
    score = 0;
    lives = 3;
    level = 1;
    shots_fired = 0;
    segs_killed = 0;
    ddt_exploded = 0;
    flyer_cycle = 0;
    next_extra = 15000U;
    rng_state ^= ticks + 0x9E37U;
    start_wave(1);

    while (lives > 0) {
        int input, dt, step, wave_done = 0, died = 0;
        unsigned int now = ticks;
        dt = (now - last_ticks) >= 36U ? 3 :
             (now - last_ticks) >= 24U ? 2 : 1;
        last_ticks = now;
        frame_no++;
        input = read_input();

        /* apaga entidades moveis (desenho incremental) */
        if (bullet_on) erase_rect(bullet_x, bullet_y, 2, 4);
        if (spider_on) erase_rect(spider_x, spider_y, 10, 7);
        if (beetle_on) erase_rect(beetle_x, beetle_y, 10, 6);
        for (step = 0; step < MAXFLY; step++)
            if (flyer_type[step])
                erase_rect(flyer_x[step], flyer_y[step], 9, 6);
        if (explosion_on)
            erase_rect(explosion_x, explosion_y, 20, 30);
        if (swarm_on)
            erase_rect(40, TOP, 48, 7);
        erase_rect(player_x, player_y, 8, 7);

        for (step = 0; step < dt && !wave_done && !died; step++) {
            if ((input & MOVE_LEFT) && player_x >= 2) player_x -= 2;
            if ((input & MOVE_RIGHT) && player_x <= 118) player_x += 2;
            if ((input & MOVE_UP) &&
                player_y >= TOP + PLAYER_ROW * CELLH + 2) player_y -= 2;
            if ((input & MOVE_DOWN) && player_y <= 183) player_y += 2;

            if ((input & MOVE_FIRE) && !bullet_on) {
                bullet_on = 1;
                bullet_x = player_x + 3;
                bullet_y = player_y - 4;
                shots_fired++;
                sfx_start(1);
            }
            if (update_bullet())
                wave_done = 1;
            if (!swarm_on && --seg_timer <= 0) {
                seg_timer = seg_step_interval();
                step_millipede();
            }
            update_bichos();
            if (invuln > 0)
                invuln--;
            if (player_hit())
                died = 1;
            if (seg_count <= 0 && !swarm_on)
                wave_done = 1;
        }

        if (wave_done) {                /* milipede limpa: enxame */
            start_swarm();
            last_ticks = ticks;
            continue;
        }
        if (swarm_on && swarm_left <= 0 && flyers_active() == 0) {
            level++;                    /* enxame vencido: fase nova */
            sfx_start(6);
            start_wave(0);
            last_ticks = ticks;
            continue;
        }
        if (died) {
            int i;
            lives--;
            draw_hud(0);
            sfx_start(5);
            for (i = 0; i < 42; i++) {
                erase_rect(player_x, player_y, 8, 7);
                if ((i & 3) < 2)
                    draw_player();
                sfx_tick(1);
                frame_wait();
                frame_no++;
            }
            sound_off();
            if (lives <= 0)
                break;
            restore_mushrooms(1);       /* restaura entre vidas */
            swarm_on = 0;
            spawn_millipede();
            reset_player();
            draw_field();
            draw_player();
            last_ticks = ticks;
            continue;
        }

        if (beetle_on) draw_beetle();
        for (step = 0; step < MAXFLY; step++)
            if (flyer_type[step])
                draw_flyer(step);
        if (spider_on) draw_spider();
        if (explosion_on) {
            unsigned char c1 = (frame_no & 2) ? COL_RED : COL_YELLOW;
            rect_fast(explosion_x + 4, explosion_y, 12, 30, c1);
            rect_fast(explosion_x, explosion_y + 9, 20, 12,
                      c1 == COL_RED ? COL_YELLOW : COL_RED);
            explosion_on--;
        }
        if (swarm_on)
            draw_text(50, TOP + 1, "ENXAME!", COL_YELLOW, 1);
        if (invuln <= 0 || (frame_no & 2))
            draw_player();
        if (bullet_on)
            rect_fast(bullet_x, bullet_y, 2, 4, COL_YELLOW);
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    game_state = 2;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    int i;
    game_state = 0;
    level = 1;
    score = 0;
    lives = 3;
    memset(mush, 0, sizeof(mush));
    mushrooms_count = 0;
    rng_state = 0xACE1U;
    scatter_mushrooms(36);
    place_special(CELL_FLOWER, 5);
    place_special(CELL_DDT, 3);
    spawn_millipede();
    spider_on = beetle_on = bullet_on = 0;
    swarm_on = 0;
    explosion_on = 0;
    clear_flyers();
    draw_field();
    rect_fast(0, 0, 128, TOP, COL_BLUE);
    rect_fast(8, 26, 112, 34, COL_BLUE);
    draw_text(29, 29, "MILLIPEDE", COL_YELLOW, 2);
    draw_text(50, 47, "MC-1000", COL_GREEN, 1);
    rect_fast(4, 92, 120, 66, COL_BLUE);
    {
        static const struct text_line lines[6] = {
            {14, 96, COL_YELLOW, "CABECA 100 CORPO 10"},
            {14, 104, COL_GREEN, "ARANHA 300 BESOURO 300"},
            {14, 112, COL_GREEN, "ABELHA 200 LIBELULA 500"},
            {14, 120, COL_RED, "MOSQUITO 400 DDT 800"},
            {14, 132, COL_YELLOW, "O P Q A MOVE M ATIRA"},
            {24, 148, COL_GREEN, "MARCELO COELHO SILVA"}
        };
        draw_lines(lines, 6);
    }
    player_x = 60; player_y = 166;
    draw_player();
    (void)i;
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    draw_title();
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return;
        }
        prev = input;
        frame_wait();
        frame_no++;
        if ((frame_no & 7) == 0)        /* milipede passeia no titulo */
            step_millipede();
        if ((frame_no & 15) == 0) {
            rect_fast(8, 182, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text(30, 183, "M TECLADO OU FOGO",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 56, 100, 76, COL_GREEN);
    rect_fast(16, 58, 96, 72, COL_BLUE);
    draw_text(42, 64, "FIM DE JOGO", COL_YELLOW, 1);
    {
        static const struct text_line lines[3] = {
            {30, 82, COL_GREEN, "PONTOS"},
            {30, 92, COL_GREEN, "FASE"},
            {30, 102, COL_GREEN, "RECORDE"}
        };
        draw_lines(lines, 3);
    }
    draw_num(58, 82, score, 6, COL_YELLOW);
    draw_num(58, 92, (unsigned int)level, 2, COL_YELLOW);
    draw_num(62, 102, hi_score, 6, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text(38, 114, "NOVO RECORDE!", COL_RED, 1);
    draw_text(44, 122, "FOGO VOLTA", COL_GREEN, 1);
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
    memset((void *)page, 0xFF, 256); /* musica/shape/etc. desligados */
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    memset((void *)MC_RECORD, 0, 16);
    /* MC_KEY0 ja esta 0xFF pelo memset da pagina */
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

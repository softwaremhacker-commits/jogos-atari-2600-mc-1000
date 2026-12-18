/*
 * SOLARIS MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do caca espacial pseudo-3D:
 * voo sobre a superficie de um planeta (horizonte e solo rolando),
 * naves inimigas que se aproximam crescendo e atiram de volta,
 * mapa galactico entre setores para escolher o proximo quadrante
 * (planetas a defender, bases inimigas, pilotos a resgatar),
 * resgate de pilotos a deriva voando baixo sobre eles, e
 * combustivel limitando a missao. Nenhum codigo, grafico ou som
 * do cartucho original foi copiado; desenhos, quadrantes e sons
 * sao originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall! MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores):
 *    ceu azul, solo em faixas verde/amarelo, nave amarela e
 *    inimigos vermelhos precisam se distinguir de relance num
 *    voo pseudo-3D; em 2 cores o solo, a nave e os inimigos
 *    virariam a mesma massa. O CSS=1 (buff/ciano/magenta/
 *    laranja) daria ceu magenta e tiraria o verde do solo.
 *  - Desenho incremental: ceu/estrelas/montanhas desenhados uma
 *    vez por setor; as faixas do solo so sao repintadas quando a
 *    fase da rolagem muda; entidades com save-under (bytes da
 *    VRAM sob cada sprite guardados e restaurados ao apagar).
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco atira).
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: direcoes movem a nave (e o cursor no mapa);
 * fogo atira (e confirma o quadrante no mapa).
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

#define HUD_H       14
#define HORIZON     70
#define NQUAD       12          /* mapa 4x3 */
#define NENEMY      4
#define NPBOLT      4
#define NEBOLT      4
#define NROCK       8

/* tipos de quadrante */
#define QT_EMPTY  0
#define QT_PLANET 1
#define QT_BASE   2
#define QT_PILOT  3

#define AY_MIXER 0x5C

static void rect_fast(int x, int y, int w, int h, unsigned char c);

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
/* plot compacto: o texto em escala 1 desenha pixel a pixel e
 * nao pode pagar o custo de chamada do rect_fast */
static void plot(int x, int y, unsigned char c)
{
    unsigned char *p = (unsigned char *)(0x8000 + (y << 5) + (x >> 2));
    int shift = 6 - ((x & 3) << 1);
    *p = (unsigned char)((*p & ~(3 << shift)) | (c << shift));
}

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
    {'B', {6,5,6,5,6}}, {'J', {7,1,1,5,2}}, {'K', {5,5,6,5,5}},
    {'X', {5,5,2,5,5}}, {'Z', {7,1,2,4,7}},
    {'/', {1,1,2,4,4}},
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
    return (int)strlen(s) * 4 * scale - scale;
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((128 - text_w(s, scale)) / 2, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits, unsigned char c)
{
    char buf[6];
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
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

/* bits extras da tabela: 32 = fogo joystick, 64 = fogo teclado,
 * 128 = tecla Q (sobe no teclado, desce no joystick) */
static const unsigned char key_table[] = {
    0xFD,0x02,MOVE_UP,    /* I / joystick sobe */
    0xFD,0x04,128,        /* Q / joystick desce */
    0xFD,0x01,MOVE_DOWN,  /* A */
    0xFD,0x08,MOVE_LEFT,  /* Y / joystick esquerda */
    0xFD,0x10,MOVE_RIGHT, /* 1 / joystick direita */
    0xFD,0x20,32,         /* 9 / fogo do joystick */
    0x7F,0x02,MOVE_LEFT,  /* O */
    0xFE,0x04,MOVE_RIGHT, /* P */
    0xDF,0x02,64,         /* M */
    0xEF,0x08,64,         /* espaco */
    0
};

static int read_input(void)
{
    int input = 0;
    const unsigned char *k = key_table;
    while (*k) {
        if (scan_line(k[0]) & k[1])
            input |= k[2];
        k += 3;
    }
    input_fire_joy = (input & 32) != 0;
    input_fire_key = (input & 64) != 0;
    if (input & 128)
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (input & 96)
        input |= MOVE_FIRE;
    return input & 31;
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



static void text1(int x, int y, const char *t, unsigned char c)
{
    draw_text(x, y, t, c, 1);
}

static void num1(int x, int y, unsigned int v, int digits)
{
    draw_num(x, y, v, digits, COL_YELLOW);
}

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: explosoes.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. Sons originais. */

static int sfx_frames;
static int sfx_kind; /*1 tiro 2 explosao 3 tiro inimigo 4 resgate
                        5 morte 6 setor limpo 7 cursor*/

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
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void ay_init(void)
{
    ay_write(7, AY_MIXER);
    sound_off();
}

static const unsigned char sfx_dur[8] = {0,7,26,10,36,44,60,5};
static const int sfx_base[8] = {0,90,6,520,286,10,255,340};
static const signed char sfx_delta[8] = {0,55,1,-34,-4,1,-3,0};
static const unsigned char sfx_vol[8] = {0,10,13,8,11,13,11,8};

static void sfx_start(int kind)
{
    if (kind == 1 && sfx_frames > 4)
        return;                 /* tiro nao corta outro efeito */
    sfx_kind = kind;
    sfx_frames = sfx_dur[kind];
}

static void sfx_tick(int dt)
{
    int elapsed, period;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    elapsed = sfx_dur[sfx_kind] - sfx_frames;
    period = sfx_base[sfx_kind] + sfx_delta[sfx_kind] * elapsed;
    if (sfx_kind == 2 || sfx_kind == 5)         /* explosao/morte */
        ay_noise(period & 31, sfx_vol[sfx_kind]);
    else
        ay_tone(0, period, sfx_vol[sfx_kind]);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
unsigned int score;
int lives;
int fuel;                       /* 0..100 */
int sector;                     /* setores limpos (dificuldade) */
int quadrant;                   /* cursor/posicao no mapa 0..11 */
int quadrant_type;
int game_phase;                 /* 0 titulo 1 mapa 2 voo 3 fim */
int ship_x, ship_y;
int enemies_killed;
int quota;
int pilots_rescued;
int shots_fired;
int enemy_bolts_fired;
int difficulty;
int enemy_active_count;
int enemy0_x, enemy0_y, enemy0_z;
int pilot_active, pilot_x, pilot_y, pilot_z;

static unsigned int hi_score;
static unsigned int next_extra;
static int frame_no;
static unsigned char invuln;
static unsigned char fire_cool, spawn_timer, fuel_timer;
static int pilot_timer;
static int band_phase;          /* fase da rolagem do solo */
static unsigned char band_tick;
static unsigned char quad_type[NQUAD];
static unsigned char quad_cleared[NQUAD];
static int quad_pos;            /* onde a nave esta no mapa */
static unsigned int rng_state;

static unsigned int rnd(void)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    rng_state ^= rng_state << 8;
    return rng_state;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static void add_score(int pts)
{
    score += (unsigned int)pts;
    if (score >= next_extra) {
        next_extra += 10000U;
        if (lives < 5)
            lives++;
        sfx_start(4);
    }
    mirror_score();
}

/* ---------------- entidades ---------------- */
/* arrays paralelos: acesso bem mais barato que struct indexada */
static int en_x256[NENEMY], en_z256[NENEMY], en_fire[NENEMY];
static unsigned char en_active[NENEMY], en_hp[NENEMY],
                     en_kind[NENEMY];
static signed char en_bx[NENEMY];       /* caixa na tela */
static unsigned char en_by[NENEMY], en_bw[NENEMY], en_bh[NENEMY];
static int eb_vx[NEBOLT];
static unsigned char pb_active[NPBOLT], pb_x[NPBOLT], pb_y[NPBOLT];
static unsigned char eb_active[NEBOLT], eb_x[NEBOLT], eb_y[NEBOLT],
                     eb_age[NEBOLT];

static int pilot_x256;
static int pilot_z256;

/* pedras/detalhes do solo rolando para o observador */
static unsigned char rock_d[NROCK];     /* profundidade 0..100 */
static unsigned char rock_x[NROCK];     /* x base na tela */
static unsigned char rock_px[NROCK], rock_py[NROCK], rock_ps[NROCK];
static unsigned char rock_drawn[NROCK];

/* save-under: bytes da VRAM sob cada entidade */
#define NSAVE 14
/* pool unico: nave 96, inimigos 4x136, piloto 96, tiros 8x24 */
static unsigned char save_pool[96 + 4 * 136 + 96 + 8 * 24];
static const int save_off[NSAVE] = {
    0, 96, 232, 368, 504, 640,
    736, 760, 784, 808, 832, 856, 880, 904
};
static unsigned char save_bx[NSAVE], save_bw[NSAVE],
                     save_y[NSAVE], save_h[NSAVE], save_on[NSAVE];

static void copy_under(int slot, int restore)
{
    int r, bw = save_bw[slot];
    unsigned char *vram = (unsigned char *)
        (0x8000 + save_y[slot] * 32 + save_bx[slot]);
    unsigned char *buf = save_pool + save_off[slot];
    for (r = 0; r < save_h[slot]; r++, vram += 32, buf += bw)
        if (restore)
            memcpy(vram, buf, bw);
        else
            memcpy(buf, vram, bw);
}

static void save_under(int slot, int x, int y, int w, int h)
{
    int bx = x >> 2, bw = (w >> 2) + 2;
    if (y + h > 192) h = 192 - y;
    if (bx < 0) bx = 0;
    if (bx + bw > 32) bx = 32 - bw;
    save_bx[slot] = (unsigned char)bx;
    save_bw[slot] = (unsigned char)bw;
    save_y[slot] = (unsigned char)y;
    save_h[slot] = (unsigned char)h;
    save_on[slot] = 1;
    copy_under(slot, 0);
}

static void restore_under(int slot)
{
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    copy_under(slot, 1);
}

static unsigned char ground_color_at(int y);

static void erase_all_entities(void)
{
    int i;
    for (i = NSAVE - 1; i >= 0; i--)
        restore_under(i);
    for (i = 0; i < NROCK; i++) {       /* pedras: repinta a faixa */
        if (rock_drawn[i]) {
            rock_drawn[i] = 0;
            rect_fast(rock_px[i], rock_py[i], rock_ps[i],
                      rock_ps[i], ground_color_at(rock_py[i]));
        }
    }
}

static void draw_rects(int x, int y, const signed char *t);

/* ---------------- cenario pseudo-3D ---------------- */
/* limites das faixas do solo (perspectiva: finas no horizonte) */
static const unsigned char band_y[] = {
    70, 73, 77, 82, 88, 96, 106, 119, 135, 154, 175, 192
};
#define NBAND 11

static unsigned char band_color(int idx)
{
    return ((idx + band_phase) & 1) ? COL_YELLOW : COL_GREEN;
}

static unsigned char ground_color_at(int y)
{
    int i;
    for (i = 0; i < NBAND; i++)
        if (y < band_y[i + 1])
            return band_color(i);
    return band_color(NBAND - 1);
}

static void draw_ground(void)
{
    int i, x;
    for (i = 0; i < NBAND; i++)
        rect_fast(0, band_y[i], 128, band_y[i + 1] - band_y[i],
                  band_color(i));
    /* montanhas vermelhas no horizonte */
    {
        static const signed char montanha[] = {
            12,0,8,2,3, 8,2,16,2,3, 4,4,24,2,3, 0,6,32,3,3, 127
        };
        for (x = 0; x < 128; x += 32)
            draw_rects(x, HORIZON - 9, montanha);
    }
    rect_fast(0, HORIZON - 1, 128, 1, COL_YELLOW);
}

static void draw_sky(void)
{
    int i;
    rect_fast(0, HUD_H, 128, HORIZON - HUD_H, COL_BLUE);
    {
        int x = 11, y = HUD_H + 10;
        for (i = 0; i < 36; i++) {          /* estrelas fixas */
            plot(x, y, (i & 3) == 0 ? COL_RED : COL_YELLOW);
            x = (x + 37) & 127;
            y += 23;
            if (y > HORIZON - 12) y -= HORIZON - HUD_H - 14;
        }
    }
    /* planeta no ceu */
    {
        static const signed char planeta[] = {
            6,0,14,3,0, 3,3,20,4,0, 3,7,20,3,1,
            6,10,14,3,0, 0,5,26,2,3, 127
        };
        draw_rects(100, 38, planeta);
    }
}

static void draw_rocks(void)
{
    int i;
    for (i = 0; i < NROCK; i++) {
        int d;
        rock_d[i] += 2;
        if (rock_d[i] > 100) {
            rock_d[i] = (unsigned char)(rnd() & 7);
            rock_x[i] = (unsigned char)(rnd() & 127);
        }
        d = rock_d[i];
        int y = HORIZON + ((d * d) >> 6) - (d >> 2);
        int x = rock_x[i] - ((ship_x - 56) >> 2);
        int s = 1 + (d >> 5);
        if (y > 188) y = 188;
        if (x < 0) x = 0;
        if (x > 124) x = 124;
        rock_px[i] = x; rock_py[i] = y; rock_ps[i] = s;
        rock_drawn[i] = 1;
        rect_fast(x, y, s, s, COL_RED);
    }
}

/* ---------------- desenho das entidades ---------------- */
/* tabela de retangulos: dx,dy,w,h,cor ... 127 termina */
static void draw_rects(int x, int y, const signed char *t)
{
    while (*t != 127) {
        rect_fast(x + t[0], y + t[1], t[2], t[3],
                  (unsigned char)t[4]);
        t += 5;
    }
}

static void enemy_box(int i)
{
    int z = en_z256[i] >> 8;
    int w = z < 35 ? 9 : z < 70 ? 15 : 23;
    if (en_kind[i] == 2)
        w += 4;
    en_bw[i] = (unsigned char)w;
    en_bh[i] = (unsigned char)(z < 35 ? 5 : z < 70 ? 8 : 12);
    en_bx[i] = (signed char)((en_x256[i] >> 8) - w / 2);
    en_by[i] = (unsigned char)(52 + z - (z >> 3));
}

static const signed char spr_disco_p[] = {
    2,0,5,1,3, 0,1,9,3,3, 2,4,5,1,3, 4,1,2,3,1, 127
};
static const signed char spr_disco_m[] = {
    4,0,7,2,3, 0,2,15,4,3, 4,6,7,2,3, 6,2,3,4,1, 127
};
static const signed char spr_disco_g[] = {
    6,0,11,3,3, 0,3,23,6,3, 6,9,11,3,3, 10,3,4,6,1, 127
};
static const signed char spr_dardo_p[] = {
    4,0,2,5,3, 0,3,9,2,3, 4,2,2,2,1, 127
};
static const signed char spr_dardo_m[] = {
    6,0,3,8,3, 0,5,15,3,3, 6,3,3,3,1, 127
};
static const signed char spr_dardo_g[] = {
    10,0,4,12,3, 0,8,23,4,3, 10,5,4,4,1, 127
};
static const signed char *spr_inimigo[6] = {
    spr_disco_p, spr_disco_m, spr_disco_g,
    spr_dardo_p, spr_dardo_m, spr_dardo_g
};

static void draw_ent(int slot, int x, int y, int w, int h,
                     const signed char *t)
{
    save_under(slot, x - 1, y - 1, w + 2, h + 2);
    draw_rects(x, y, t);
}

static void draw_enemy(int i)
{
    int tam = en_bh[i] == 5 ? 0 : en_bh[i] == 8 ? 1 : 2;
    draw_ent(1 + i, en_bx[i] + (en_kind[i] == 2 ? 2 : 0), en_by[i],
             en_bw[i], en_bh[i],
             spr_inimigo[(en_kind[i] == 1 ? 3 : 0) + tam]);
    if (en_kind[i] == 2)
        rect_fast(en_bx[i] + 2, en_by[i] + en_bh[i] - 2,
                  en_bw[i] - 4, 2, COL_GREEN);
}

static const signed char spr_nave[] = {
    7,0,3,5,1, 5,4,7,5,1, 7,5,3,3,0,
    0,7,6,3,3, 11,7,6,3,3, 1,10,4,2,3, 12,10,4,2,3,
    6,9,5,2,0, 127
};

static void draw_ship(void)
{
    if (invuln > 0 && (frame_no & 2)) {
        save_under(0, ship_x - 1, ship_y - 1, 19, 16);
        return;                         /* piscando: invisivel */
    }
    draw_ent(0, ship_x, ship_y, 17, 14, spr_nave);
    if (frame_no & 1)                   /* chama do motor */
        rect_fast(ship_x + 7, ship_y + 13, 3, 3, COL_YELLOW);
    else
        rect_fast(ship_x + 8, ship_y + 13, 1, 2, COL_RED);
}

static const signed char spr_piloto_p[] = {
    2,0,4,1,3, 0,2,8,4,1, 3,3,2,3,3, 1,4,6,1,3, 127
};
static const signed char spr_piloto_g[] = {
    4,0,6,2,3, 0,3,14,8,1, 6,4,2,6,3, 2,7,10,1,3, 127
};

static void draw_pilot(void)
{
    if (pilot_z < 50)
        draw_ent(5, pilot_x - 4, pilot_y - 3, 8, 6, spr_piloto_p);
    else
        draw_ent(5, pilot_x - 7, pilot_y - 3, 14, 11, spr_piloto_g);
}

static void draw_bolts(void)
{
    int i, s;
    for (i = 0; i < NPBOLT; i++) {
        if (pb_active[i]) {
            save_under(6 + i, pb_x[i] - 1, pb_y[i] - 1, 4, 8);
            rect_fast(pb_x[i], pb_y[i], pb_y[i] > 110 ? 2 : 1, 6,
                      COL_YELLOW);
        }
        if (eb_active[i]) {
            s = 2 + (eb_age[i] >> 4);  /* cresce ao chegar */
            if (s > 5) s = 5;
            save_under(10 + i, eb_x[i] - 1, eb_y[i] - 1, 7, 7);
            rect_fast(eb_x[i], eb_y[i], s, s, COL_RED);
        }
    }
}

static void draw_entities(void)
{
    int i;
    draw_rocks();
    if (pilot_active)
        draw_pilot();
    for (i = 0; i < NENEMY; i++)
        if (en_active[i])
            draw_enemy(i);
    draw_bolts();
    draw_ship();
}

/* ---------------- HUD ---------------- */
static int hud_check;

static void draw_hud(int force)
{
    int check = (int)score + (fuel << 3) + (lives << 7) +
                (enemies_killed << 4) + (sector << 9) + quota;
    int i, w;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        text1(2, 1, "PONTOS             VIDAS", COL_GREEN);
        text1(2, 7, "COMB               FALTAM", COL_GREEN);
        hud_check = -1;
    }
    if (check == hud_check)
        return;
    hud_check = check;
    rect_fast(28, 1, 24, 5, COL_BLUE);
    num1(28, 1, score, 6);
    w = (fuel << 2) / 10;
    {
        static const signed char barra[] = {
            0,0,42,5,2, 0,0,42,1,0, 0,4,42,1,0, 127
        };
        draw_rects(20, 7, barra);
    }
    if (w > 0)
        rect_fast(21, 8, w, 3, fuel > 30 ? COL_GREEN :
                  fuel > 15 ? COL_YELLOW : COL_RED);
    rect_fast(102, 1, 26, 5, COL_BLUE);
    for (i = 0; i < lives && i < 5; i++)
        rect_fast(102 + i * 5, 2, 3, 4, COL_YELLOW);
    rect_fast(106, 7, 12, 5, COL_BLUE);
    num1(106, 7, quota - enemies_killed, 2);
}

/* ---------------- setor de voo ---------------- */
static void setup_sector(void)
{
    int i;
    quadrant_type = quad_type[quadrant];
    difficulty = sector + (quadrant_type == QT_BASE ? 1 : 0);
    {
        static const unsigned char cota[4] = {5, 6, 8, 5};
        quota = cota[quadrant_type];
    }
    quota += sector / 2;
    if (quota > 9) quota = 9;
    enemies_killed = 0;
    ship_x = 56; ship_y = 150;
    invuln = 60;
    fire_cool = 0;
    spawn_timer = 30;
    fuel_timer = 0;
    pilot_timer = quadrant_type == QT_PILOT ? 90 : 600;
    pilot_active = 0;
    enemy_active_count = 0;
    enemy0_x = enemy0_y = enemy0_z = -1;
    for (i = 0; i < NENEMY; i++) {
        en_active[i] = 0;
        pb_active[i] = 0;
        eb_active[i] = 0;
    }
    for (i = 0; i < NROCK; i++) {
        rock_d[i] = (unsigned char)(rnd() % 100U);
        rock_x[i] = (signed char)(rnd() & 127);
        rock_drawn[i] = 0;
    }
    memset(save_on, 0, sizeof(save_on));
    band_phase = 0;
    band_tick = 0;
}

static void draw_flight_scene(void)
{
    draw_hud(1);
    draw_sky();
    draw_ground();
    draw_entities();
}

static void spawn_enemy(void)
{
    int i;
    if (enemy_active_count >= 2 + difficulty ||
        enemy_active_count >= NENEMY)
        return;
    if (enemies_killed + enemy_active_count >= quota)
        return;
    for (i = 0; i < NENEMY; i++) {
        if (!en_active[i]) {
            en_active[i] = 1;
            en_x256[i] = (18 + (rnd() & 63) + (rnd() & 31)) << 8;
            en_z256[i] = 0;
            en_kind[i] = (unsigned char)(rnd() & 3);
            if (en_kind[i] == 3) en_kind[i] = 0;
            if (quadrant_type != QT_BASE && difficulty < 2 &&
                en_kind[i] == 2)
                en_kind[i] = 0;
            en_hp[i] = en_kind[i] == 2 ? 2 : 1;
            en_fire[i] = 55 + (rnd() & 63);
            return;
        }
    }
}

static void spawn_pilot(void)
{
    pilot_active = 1;
    pilot_x256 = (24 + (rnd() & 63) + (rnd() & 15)) << 8;
    pilot_z256 = 0;
    pilot_x = pilot_x256 >> 8;
    pilot_z = 0;
    pilot_y = HORIZON;
}

static void fire_player_bolt(void)
{
    int i;
    for (i = 0; i < NPBOLT; i++) {
        if (!pb_active[i]) {
            pb_active[i] = 1;
            pb_x[i] = ship_x + 7;
            pb_y[i] = ship_y - 6;
            shots_fired++;
            sfx_start(1);
            return;
        }
    }
}

static void fire_enemy_bolt(int i)
{
    int j, travel;
    for (j = 0; j < NEBOLT; j++) {
        if (!eb_active[j]) {
            eb_active[j] = 1;
            eb_x[j] = (unsigned char)(en_bx[i] + en_bw[i] / 2);
            eb_y[j] = (unsigned char)(en_by[i] + en_bh[i]);
            travel = ship_y - eb_y[j] + 24;
            eb_vx[j] = ((ship_x + 8 - eb_x[j]) * 768) / travel;
            eb_age[j] = 0;
            enemy_bolts_fired++;
            sfx_start(3);
            return;
        }
    }
}

static void wait_sfx(int frames)
{
    while (frames-- > 0) {
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
}

/* explosao simples no lugar (x,y), sem save-under */
static void explosion_at(int x, int y, int big)
{
    int r;
    sfx_start(2);
    for (r = 3; r < (big ? 17 : 11); r += 4) {
        rect_fast(x - r, y - 1, r * 2, 2, COL_RED);
        rect_fast(x - 1, y - r / 2, 2, r, COL_YELLOW);
        rect_fast(x - 2, y - 2, 5, 5, COL_YELLOW);
        wait_sfx(3);
    }
}

/* um passo de logica do voo; devolve 1 se a nave foi atingida */
static int flight_step(int input)
{
    int i, j, hit = 0;

    /* nave */
    if (input & MOVE_LEFT)  ship_x -= 2;
    if (input & MOVE_RIGHT) ship_x += 2;
    if (input & MOVE_UP)    ship_y -= 2;
    if (input & MOVE_DOWN)  ship_y += 2;
    if (ship_x < 4) ship_x = 4;
    if (ship_x > 108) ship_x = 108;
    if (ship_y < 96) ship_y = 96;
    if (ship_y > 170) ship_y = 170;
    if (fire_cool > 0) fire_cool--;
    if ((input & MOVE_FIRE) && fire_cool == 0) {
        fire_player_bolt();
        fire_cool = 7;
    }
    if (invuln > 0) invuln--;

    /* combustivel: 1 unidade a cada 1,5 s de voo */
    if (++fuel_timer >= 45) {
        fuel_timer = 0;
        if (fuel > 0)
            fuel--;
    }

    /* solo rolando */
    if (++band_tick >= 3) {
        band_tick = 0;
        band_phase++;
    }
    /* inimigos */
    if (--spawn_timer <= 0) {
        spawn_enemy();
        spawn_timer = 70 - difficulty * 6;
        if (spawn_timer < 34) spawn_timer = 34;
    }
    enemy_active_count = 0;
    enemy0_x = enemy0_y = enemy0_z = -1;
    for (i = 0; i < NENEMY; i++) {
        int z, ecx;
        if (!en_active[i])
            continue;
        enemy_active_count++;
        en_z256[i] += 82 + difficulty * 9;
        z = en_z256[i] >> 8;
        /* deriva em direcao a nave, com balanco */
        ecx = en_x256[i] >> 8;
        en_x256[i] += (ship_x + 8 - ecx) * 3;
        en_x256[i] += (i & 1) ? 26 : -26;
        if (en_x256[i] < (8 << 8)) en_x256[i] = 8 << 8;
        if (en_x256[i] > (120 << 8)) en_x256[i] = 120 << 8;
        enemy_box(i);
        if (enemy0_z < 0) {
            enemy0_x = en_bx[i] + en_bw[i] / 2;
            enemy0_y = en_by[i];
            enemy0_z = z;
        }
        /* atira de volta */
        if (z > 28 && --en_fire[i] <= 0) {
            fire_enemy_bolt(i);
            en_fire[i] =
                130 - difficulty * 10 + (rnd() & 63);
            if (en_fire[i] < 55)
                en_fire[i] = 55;
        }
        if (z >= 100) {                     /* passou pela nave */
            en_active[i] = 0;
            continue;
        }
        if (z > 84 && invuln == 0 &&
            en_bx[i] < ship_x + 15 && en_bx[i] + en_bw[i] > ship_x + 1 &&
            en_by[i] + en_bh[i] > ship_y && en_by[i] < ship_y + 12) {
            en_active[i] = 0;
            hit = 1;
        }
    }
    /* tiros do jogador */
    for (i = 0; i < NPBOLT; i++) {
        int prev_y;
        if (!pb_active[i])
            continue;
        prev_y = pb_y[i];
        if (pb_y[i] < HORIZON - 18 || pb_x[i] < 0 ||
            pb_x[i] > 126) {
            pb_active[i] = 0;
            continue;
        }
        for (j = 0; j < NENEMY; j++) {
            if (!en_active[j])
                continue;
            if (pb_x[i] + 1 >= en_bx[j] &&
                pb_x[i] <= en_bx[j] + en_bw[j] &&
                pb_y[i] <= en_by[j] + en_bh[j] &&
                prev_y + 6 >= en_by[j]) {
                pb_active[i] = 0;
                if (--en_hp[j] <= 0) {
                    int z = en_z256[j] >> 8;
                    en_active[j] = 0;
                    enemies_killed++;
                    add_score(100 + (z < 40 ? 50 : 0) +
                              (en_kind[j] == 2 ? 100 : 0));
                    sfx_start(2);
                } else
                    sfx_start(7);
                break;
            }
        }
    }

    /* tiros inimigos */
    for (i = 0; i < NEBOLT; i++) {
        if (!eb_active[i])
            continue;
        eb_age[i]++;
        eb_y[i] += 3;
        eb_x[i] += eb_vx[i] >> 8;
        if (eb_y[i] > 190 || eb_x[i] < -4 ||
            eb_x[i] > 128) {
            eb_active[i] = 0;
            continue;
        }
        if (invuln == 0 &&
            eb_x[i] >= ship_x + 2 && eb_x[i] <= ship_x + 14 &&
            eb_y[i] >= ship_y && eb_y[i] <= ship_y + 11) {
            eb_active[i] = 0;
            hit = 1;
        }
    }

    /* piloto a deriva */
    if (!pilot_active) {
        if (--pilot_timer <= 0) {
            spawn_pilot();
            pilot_timer = quadrant_type == QT_PILOT ? 420 : 900;
        }
    } else {
        pilot_z256 += 62;
        pilot_z = pilot_z256 >> 8;
        pilot_x = pilot_x256 >> 8;
        pilot_y = HORIZON + pilot_z + pilot_z / 8;
        if (pilot_z >= 100) {
            pilot_active = 0;               /* passou: perdido */
        } else if (ship_y >= 138 &&
                   pilot_y >= ship_y - 4 && pilot_y <= ship_y + 14 &&
                   pilot_x > ship_x - 6 && pilot_x < ship_x + 22) {
            pilot_active = 0;               /* resgatado! */
            pilots_rescued++;
            fuel += 10;
            if (fuel > 100) fuel = 100;
            add_score(500);
            sfx_start(4);
        }
    }
    return hit;
}

/* voo de um setor.
 * Devolve 1 = setor limpo, 0 = fim de jogo, 2 = emergencia
 * (sem combustivel: perde a nave e volta ao mapa). */
static int fly_sector(void)
{
    unsigned int last_ticks = ticks;

    game_phase = 2;
    setup_sector();
    draw_flight_scene();

    for (;;) {
        int input, dt, step, hit = 0, ground_dirty;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;

        input = read_input();
        erase_all_entities();
        ground_dirty = band_phase;
        for (step = 0; step < dt && !hit; step++)
            hit = flight_step(input);

        if (ground_dirty != band_phase)
            draw_ground();
        draw_entities();
        draw_hud(0);

        if (enemies_killed >= quota) {      /* setor limpo */
            int bonus = quadrant_type == QT_BASE ? 1000 :
                        quadrant_type == QT_PLANET ? 500 :
                        quadrant_type == QT_PILOT ? 300 : 200;
            add_score(bonus);
            if (quadrant_type == QT_PLANET) {
                fuel += 30;
                if (fuel > 100) fuel = 100;
            } else if (quadrant_type == QT_BASE) {
                fuel += 15;
                if (fuel > 100) fuel = 100;
            }
            quad_cleared[quadrant] = 1;
            sector++;
            sfx_start(6);
            draw_hud(0);
            rect_fast(24, 84, 80, 24, COL_BLUE);
            draw_text_c(90, "SETOR LIMPO!", COL_YELLOW, 1);
            text1(46, 98, "BONUS", COL_GREEN);
            num1(70, 98, bonus, 4);
            wait_sfx(70);
            sound_off();
            return 1;
        }

        if (hit || fuel <= 0) {
            int emergency = fuel <= 0 && !hit;
            erase_all_entities();
            draw_ground();
            explosion_at(ship_x + 8, ship_y + 6, 1);
            sfx_start(5);
            wait_sfx(30);
            sound_off();
            lives--;
            draw_hud(0);
            if (lives <= 0)
                return 0;
            if (emergency) {
                fuel = 40;                  /* tanque reserva */
                return 2;
            }
            /* renasce no mesmo setor */
            ship_x = 56; ship_y = 150;
            invuln = 100;
            {
                int i;
                for (i = 0; i < NEBOLT; i++)
                    eb_active[i] = 0;
            }
            draw_flight_scene();
            last_ticks = ticks;
            continue;
        }

        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- mapa galactico ---------------- */
static const char *quad_name(int t)
{
    return t == QT_PLANET ? "PLANETA - DEFENDA" :
           t == QT_BASE   ? "BASE INIMIGA" :
           t == QT_PILOT  ? "PILOTO A DERIVA" : "ESPACO VAZIO";
}

static int travel_cost(int from, int to)
{
    int dx = (from & 3) - (to & 3);
    int dy = (from >> 2) - (to >> 2);
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    if (fuel <= 25)
        return 0;                   /* reserva de emergencia */
    return (dx + dy) * 3;
}

static const signed char ico_planeta[] = {
    7,8,12,3,0, 5,11,16,5,0, 5,16,16,3,1, 7,19,12,3,0,
    3,14,20,2,3, 127
};
static const signed char ico_base[] = {
    6,18,14,8,3, 6,12,4,6,3, 16,12,4,6,3, 11,8,4,10,3,
    12,13,2,4,1, 127
};
static const signed char ico_piloto[] = {
    8,9,10,3,3, 8,16,10,7,1, 12,17,2,5,3, 9,19,8,1,3, 127
};

static void draw_frame(int x, int y, unsigned char c)
{
    rect_fast(x - 2, y - 2, 30, 2, c);
    rect_fast(x - 2, y + 32, 30, 2, c);
    rect_fast(x - 2, y - 2, 2, 36, c);
    rect_fast(x + 26, y - 2, 2, 36, c);
}

static void draw_quad_cell(int q, int cursor)
{
    int x = 8 + (q & 3) * 30;
    int y = 28 + (q >> 2) * 38;
    int t = quad_type[q];
    unsigned char border = quad_cleared[q] ? COL_GREEN : COL_YELLOW;
    rect_fast(x, y, 26, 1, border);
    rect_fast(x, y + 31, 26, 1, border);
    rect_fast(x, y, 1, 32, border);
    rect_fast(x + 25, y, 1, 32, border);
    if (t == QT_PLANET)
        draw_rects(x, y, ico_planeta);
    else if (t == QT_BASE)
        draw_rects(x, y, ico_base);
    else if (t == QT_PILOT)
        draw_rects(x, y, ico_piloto);
    else {
        plot(x + 8, y + 12, COL_YELLOW);
        plot(x + 17, y + 9, COL_YELLOW);
        plot(x + 13, y + 20, COL_RED);
    }
    if (quad_cleared[q])
        text1(x + 9, y + 24, "OK", COL_GREEN);
    if (q == quad_pos)
        text1(x + 3, y + 2, "NAVE", COL_YELLOW);
    if (cursor)
        draw_frame(x, y, COL_RED);
}

static void draw_map_dyn(void)
{
    rect_fast(0, 148, 128, 6, COL_BLUE);
    draw_text_c(148, quad_name(quad_type[quadrant]), COL_YELLOW, 1);
    rect_fast(82, 158, 8, 5, COL_BLUE);
    num1(82, 158, travel_cost(quad_pos, quadrant), 2);
}

static void draw_map_info(void)
{
    text1(14, 158, "COMB      VIAGEM", COL_GREEN);
    num1(34, 158, fuel, 3);
    text1(14, 168, "PONTOS         VIDAS", COL_GREEN);
    num1(42, 168, score, 6);
    num1(98, 168, lives, 1);
    draw_text_c(180, "DIRECOES ESCOLHEM - FOGO VIAJA", COL_GREEN, 1);
    draw_map_dyn();
}

/* mapa: espera a escolha; devolve com quadrant escolhido e
 * o custo da viagem ja descontado do combustivel */
static void galactic_map(void)
{
    int input, prev = 0xFFFF, i;
    game_phase = 1;
    quadrant_type = quad_type[quadrant];
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_text_c(6, "MAPA GALACTICO", COL_YELLOW, 2);
    draw_text_c(20, "ESCOLHA O QUADRANTE", COL_GREEN, 1);
    for (i = 0; i < NQUAD; i++)
        draw_quad_cell(i, i == quadrant);
    draw_map_info();
    for (;;) {
        int edge;
        input = read_input();
        edge = input & ~prev;
        prev = input;
        frame_no++;
        if (edge & (MOVE_LEFT | MOVE_RIGHT | MOVE_UP | MOVE_DOWN)) {
            int old = quadrant;
            if ((edge & MOVE_LEFT) && (quadrant & 3) > 0)
                quadrant--;
            if ((edge & MOVE_RIGHT) && (quadrant & 3) < 3)
                quadrant++;
            if ((edge & MOVE_UP) && quadrant >= 4)
                quadrant -= 4;
            if ((edge & MOVE_DOWN) && quadrant < 8)
                quadrant += 4;
            if (quadrant != old) {
                draw_frame(8 + (old & 3) * 30, 28 + (old >> 2) * 38,
                           COL_BLUE);
                draw_frame(8 + (quadrant & 3) * 30,
                           28 + (quadrant >> 2) * 38, COL_RED);
                quadrant_type = quad_type[quadrant];
                draw_map_dyn();
                sfx_start(7);
            }
        }
        if (edge & MOVE_FIRE) {
            fuel -= travel_cost(quad_pos, quadrant);
            if (fuel < 10) fuel = 10;
            quad_pos = quadrant;
            sfx_start(6);
            return;
        }
        sfx_tick(1);
        frame_wait();
    }
}

/* ---------------- partida ---------------- */
static const unsigned char quad_layout[NQUAD] = {
    QT_PLANET, QT_EMPTY, QT_BASE,  QT_PLANET,
    QT_EMPTY,  QT_PILOT, QT_PLANET, QT_BASE,
    QT_BASE,   QT_PLANET, QT_EMPTY, QT_PILOT
};

static int play_game(void)
{
    int i;
    score = 0;
    lives = 3;
    fuel = 100;
    sector = 0;
    pilots_rescued = 0;
    shots_fired = 0;
    enemy_bolts_fired = 0;
    next_extra = 10000U;
    quadrant = 0;
    quad_pos = 0;
    rng_state = (ticks | 1U) * 251U + 0xACE1U;
    if (rng_state == 0)
        rng_state = 0xACE1U;
    for (i = 0; i < NQUAD; i++) {
        quad_type[i] = quad_layout[i];
        quad_cleared[i] = 0;
    }
    mirror_score();
    while (lives > 0) {
        int result;
        galactic_map();
        result = fly_sector();
        if (result == 0)
            break;
        /* limpo ou emergencia: volta ao mapa */
    }
    return 0;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title_scene(void)
{
    int i;
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    draw_sky();
    draw_ground();
    /* nave e inimigos de enfeite */
    ship_x = 56; ship_y = 148; invuln = 0;
    for (i = 0; i < NSAVE; i++)
        save_on[i] = 0;
    draw_ship();
    for (i = 0; i < 2; i++) {
        en_active[i] = 1;
        en_kind[i] = (unsigned char)i;
        en_x256[i] = (i ? 94 : 34) << 8;
        en_z256[i] = (i ? 78 : 62) << 8;
        enemy_box(i);
        draw_enemy(i);
        en_active[i] = 0;
    }
    draw_text_c(24, "SOLARIS", COL_RED, 3);
    draw_text_c(22, "SOLARIS", COL_YELLOW, 3);
    draw_text_c(44, "MC-1000", COL_YELLOW, 2);
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    game_phase = 0;
    score = 0; lives = 3; fuel = 100; sector = 0;
    enemies_killed = 0; quota = 0;
    band_phase = 0;
    draw_title_scene();
    rect_fast(0, 168, 128, 24, COL_BLUE);
    draw_text_c(170, "DEFENDA E RESGATE PILOTOS", COL_GREEN, 1);
    draw_text_c(178, "MARCELO COELHO SILVA", COL_YELLOW, 1);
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
            rect_fast(8, 186, 112, 6, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(186, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    game_phase = 3;
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    {
        static const char *rotulos[4] = {
            "PONTOS", "SETORES", "PILOTOS", "RECORDE"
        };
        unsigned int valores[4];
        int i;
        valores[0] = score; valores[1] = sector;
        valores[2] = pilots_rescued; valores[3] = hi_score;
        for (i = 0; i < 4; i++) {
            draw_text(30, 86 + i * 10, rotulos[i], COL_GREEN, 1);
            draw_num(62, 86 + i * 10, valores[i],
                     (i == 0 || i == 3) ? 6 : 2, COL_YELLOW);
        }
    }
    if (score >= hi_score && score > 0)
        draw_text_c(126, "NOVO RECORDE!", COL_RED, 1);
    else
        draw_text_c(126, "FOGO VOLTA", COL_GREEN, 1);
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
    int i;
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

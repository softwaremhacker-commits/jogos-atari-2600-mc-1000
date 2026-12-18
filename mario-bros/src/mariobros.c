/*
 * MARIO BROS. MC-1000 - conversao homebrew para o CCE MC-1000
 * -----------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do esgoto de plataformas: os
 * bichos saem dos canos de cima, andam pelas plataformas, caem
 * de andar em andar e saem pelos canos de baixo voltando mais
 * rapidos; bater por baixo da plataforma vira o bicho de
 * cabeca para baixo e encostar nele o chuta para fora. Tem
 * tartarugas, caranguejos de dois golpes, moscas que so sao
 * atingidas pousadas, bolas de fogo, moeda bonus, bloco POW de
 * tres usos, fases crescentes e fase bonus de moedas. Nenhum
 * codigo, desenho ou som do cartucho original (nem arte da
 * Nintendo) foi copiado; codigo, desenhos e sons sao originais.
 * Conjunto MC 1000 Software, pedido de Marcelo Coelho Silva.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Joust/Beamrider
 * MC-1000): modo de jogo (gaming mode) com fita
 * -subtype=gaming/TLOAD, pagina de variaveis 0x0100-0x01FF
 * reinicializada, placar espelhado, IRQ da ROM nao encadeada,
 * IRQ propria de 368 Hz, matriz direta pelo AY-3-8910 com reg7
 * reescrito a cada varredura, modo de entrada por quem comeca,
 * desenho incremental com save-under e dt compensado.
 *
 * Video CG6 (128x192, 4 cores, CSS=0: verde/amarelo/azul/
 * vermelho), porta 0x80=0x98, VRAM em 0x8000. CG6 e o modo
 * certo: o que decide a leitura do jogo e distinguir de relance
 * tartaruga (verde), caranguejo (vermelho), mosca (amarelo/
 * verde), bola de fogo (vermelho/amarelo), moeda (amarela),
 * canos (verdes), POW (amarelo/vermelho) e o jogador (vermelho/
 * amarelo/verde) sobre o fundo azul do esgoto. O RG6/HGR
 * (256x192, 2 cores) daria resolucao horizontal que a cena de
 * tela unica nao pede e apagaria justamente essa leitura por
 * cor (todos os bichos ficariam iguais).
 */
#include <stdint.h>
#include <string.h>
#include <arch/z80.h>
#define MOVE_RIGHT 1
#define MOVE_LEFT 2
#define MOVE_DOWN 4
#define MOVE_UP 8
#define MOVE_FIRE 16
#define COL_GREEN 0
#define COL_YELLOW 1
#define COL_BLUE 2
#define COL_RED 3
static void rect_fast(int x, int y, int w, int h, unsigned char c);
/* plot/rect/rect_fast em assembly, reaproveitados do Freeway v2 */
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
    {'J', {7,1,1,5,2}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'R', {6,5,6,5,5}}, {'S', {3,4,2,1,6}},
    {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}}, {'V', {5,5,5,5,2}},
    {'W', {5,5,7,7,5}}, {'Y', {5,5,2,2,2}},
    {'-', {0,0,7,0,0}}, {0, {0,0,0,0,0}}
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
                        rect_fast(x + col, y + r, 1, 1, c);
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
    char buf[8];
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

/* sprites originais 12x12 (bola de fogo e moeda 8x8) */
static const unsigned char spr_player_run1[] = {0xAA,0xFF,0xEA,0xAB,0xFF,0xFE,0xA9,0x5D,0xAA,0xA9,0x55,0x6A,0xAA,0x55,0xAA,0xAF,0xFF,0xEA,0xB7,0xFF,0x7A,0xBB,0xFE,0xEA,0xA8,0x02,0xAA,0xA0,0xA0,0xAA,0xA0,0xA8,0x2A,0x95,0xAA,0x56}; /* 12x12 wb=3, azul=transparente */
static const unsigned char spr_player_jump[] = {0xAA,0xFF,0xE6,0xAB,0xFF,0xF5,0xA9,0x5D,0xA6,0xA9,0x55,0x6A,0xAA,0x55,0xAA,0x9F,0xFF,0xEA,0x9F,0xFF,0xEA,0xAF,0xFF,0xAA,0xA8,0x02,0xAA,0xA0,0x00,0xAA,0x80,0xA0,0x2A,0x95,0xA5,0x6A}; /* 12x12 wb=3, azul=transparente */
static const unsigned char spr_turtle1[] = {0xAA,0xAA,0xAA,0xAA,0x00,0x2A,0xA0,0x41,0x0A,0x80,0x00,0x01,0x84,0x01,0x05,0x80,0x00,0x02,0xA0,0x00,0x0A,0xA9,0x55,0x6A,0xA5,0x96,0x5A,0xA5,0xAA,0x5A,0x95,0xAA,0x56,0xAA,0xAA,0xAA}; /* 12x12 wb=3, azul=transparente */
static const unsigned char spr_turtle2[] = {0xAA,0xAA,0xAA,0xAA,0x00,0x2A,0xA0,0x41,0x0A,0x80,0x00,0x01,0x84,0x01,0x05,0x80,0x00,0x02,0xA0,0x00,0x0A,0xA9,0x55,0x6A,0xAA,0x55,0xAA,0xA9,0x69,0x6A,0xA5,0x69,0x5A,0xAA,0xAA,0xAA}; /* 12x12 wb=3, azul=transparente */
static const unsigned char spr_crab1[] = {0xBA,0xAA,0xAE,0xBE,0xAA,0xBE,0xAF,0xAA,0xFA,0xA9,0xAA,0x6A,0xAB,0xFF,0xEA,0xAF,0x7D,0xFA,0xAF,0xFF,0xFA,0xAB,0xFF,0xEA,0xAE,0xEB,0xBA,0xBA,0xEB,0xAE,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA}; /* 12x12 wb=3, azul=transparente */
static const unsigned char spr_crab2[] = {0xBA,0xAA,0xAE,0xBE,0xAA,0xBE,0xAF,0xAA,0xFA,0xA9,0xAA,0x6A,0xAB,0xFF,0xEA,0xAF,0x7D,0xFA,0xAF,0xFF,0xFA,0xAB,0xFF,0xEA,0xAB,0xBE,0xEA,0xAE,0xBE,0xBA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA}; /* 12x12 wb=3, azul=transparente */
static const unsigned char spr_fly1[] = {0xA5,0xAA,0x5A,0x95,0x69,0x56,0xA5,0x55,0x5A,0xA8,0x00,0x2A,0xA3,0x00,0xCA,0xA0,0x00,0x0A,0xA9,0x55,0x6A,0xAA,0x69,0xAA,0xA9,0x69,0x6A,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA}; /* 12x12 wb=3, azul=transparente */
static const unsigned char spr_fly2[] = {0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xA8,0x00,0x2A,0xA3,0x00,0xCA,0xA0,0x00,0x0A,0xA9,0x55,0x6A,0xAA,0x69,0xAA,0xA9,0x69,0x6A,0xA5,0xAA,0x5A,0x96,0xAA,0x96,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA}; /* 12x12 wb=3, azul=transparente */
static const unsigned char spr_turtle_flip[] = {0xA5,0xAA,0x5A,0xA5,0x96,0x5A,0xA9,0x55,0x6A,0xA0,0x00,0x0A,0x80,0x00,0x02,0x84,0x01,0x06,0x80,0x00,0x01,0xA0,0x41,0x06,0xAA,0x00,0x2A,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA}; /* 12x12 wb=3, azul=transparente */
static const unsigned char spr_crab_flip[] = {0xBA,0xEB,0xAE,0xAE,0xEB,0xBA,0xAB,0xFF,0xEA,0xAF,0xFF,0xFA,0xAF,0x7D,0xFA,0xAB,0xFF,0xEA,0xA9,0xAA,0x6A,0xAF,0xAA,0xFA,0xBE,0xAA,0xBE,0xBA,0xAA,0xAE,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA}; /* 12x12 wb=3, azul=transparente */
static const unsigned char spr_fly_flip[] = {0xA9,0x69,0x6A,0xAA,0x69,0xAA,0xA9,0x55,0x6A,0xA0,0x00,0x0A,0xA3,0x00,0xCA,0xA8,0x00,0x2A,0xA5,0x55,0x5A,0x95,0x69,0x56,0xA5,0xAA,0x5A,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA}; /* 12x12 wb=3, azul=transparente */
static const unsigned char spr_fireball[] = {0xAF,0xFA,0xB5,0x5E,0xDF,0xF7,0xDD,0x77,0xDF,0xF7,0xDF,0xF7,0xB5,0x5E,0xAF,0xFA}; /* 8x8 wb=2, azul=transparente */
static const unsigned char spr_coin[] = {0xA5,0x5A,0x9F,0xF6,0x75,0x5D,0x77,0xDD,0x77,0xDD,0x75,0x5D,0x9F,0xF6,0xA5,0x5A}; /* 8x8 wb=2, azul=transparente */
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
    ld e,b
    ld d,0
    ld hl,(bs_spr)
    add hl,de
    ld a,(hl)
    ld (bs_d),a
    xor $AA
    ld b,a
    srl a
    or b
    and $55
    ld b,a
    sla a
    or b
    ld (bs_m),a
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
static int sfx_frames;
/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: respingo/queda.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
#define AY_MIXER 0x5C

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
    ay_noise(16, 0);
    sfx_frames = 0;
}
/* sons AY originais: 1 pulo 2 batida 3 virar 4 chute 5 morte
 * 6 moeda 7 POW 8 fase/bonus 9 bola de fogo destruida.
 * periodo = base + t*passo (t conta para baixo). */
static int sfx_kind;
static const unsigned char sfx_len[10] =
    { 0, 10, 8, 14, 16, 44, 12, 30, 40, 18 };
static const unsigned char sfx_base[10] =
    { 0, 6, 70, 30, 9, 87, 16, 50, 8, 14 };
static const signed char sfx_step[10] =
    { 0, 22, -60, -16, 10, -18, -8, -14, 4, 12 };
static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_len[kind];
}
static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    ay_tone(0, sfx_base[sfx_kind] * 10 +
            sfx_frames * sfx_step[sfx_kind],
            11);
    if (sfx_kind == 2 || sfx_kind == 5 || sfx_kind == 7)
        ay_noise(8, 8);
}

/* ---------------- estado (smoke le pelo .map) ------------------ */
#define EN_MAX 4
#define FIRE_MAX 1
#define SPR_W 12
#define SPR_H 12
/* tipos: 0 tartaruga 1 caranguejo 2 mosca 3 moeda
 * estados: 0 fora 1 saindo do cano 2 andando 3 virado 4 chutado */
int hero_x, hero_y;
int hero_fx, hero_fy, hero_vx, hero_vy;
unsigned int score;
signed char lives, phase;
signed char enemy_count, to_spawn;
unsigned char jumps_count, bumps_count, kicks_count, deaths;
unsigned char coins_collected, fireballs_down;
signed char pow_uses, bonus_mode, bonus_coins_left;
int bonus_timer;
signed char fireball_on, coin_on;
int coin_timer, fire_timer;
signed char en_state[EN_MAX], en_type[EN_MAX], en_dir[EN_MAX];
signed char en_hits[EN_MAX], en_ground[EN_MAX];
int en_fx[EN_MAX], en_fy[EN_MAX], en_vx[EN_MAX], en_vy[EN_MAX];
unsigned char en_flip_timer[EN_MAX];
int fire_fx[FIRE_MAX], fire_fy[FIRE_MAX];
int fire_vx[FIRE_MAX], fire_vy[FIRE_MAX];
signed char fire_state[FIRE_MAX];

static unsigned int hi_score;
static int facing, grounded, invuln, respawn_t; /* grounded=plat+1 */
static int frame_no, prev_input, kick_chain, slot_count;
static unsigned int next_extra, bonus_mask, rng_state;
static int spawn_t, spawn_idx, spawn_side, clear_t, speed_boost;
static signed char en_angry[EN_MAX], en_hop_t[EN_MAX];

/* plataformas: canos de cima sobre as de 48, chao em 176 */
#define NPLAT 7
static const signed char plat_x[NPLAT] = { 0, 84, 24, 0, 84, 24, 0 };
static const unsigned char plat_y[NPLAT] =
    { 48, 48, 80, 112, 112, 144, 176 };
static const unsigned char plat_w[NPLAT] =
    { 44, 44, 80, 44, 44, 80, 128 };
#define POW_X 58
#define POW_Y 152
static const signed char bonus_coin_x[10] =
    { 10, 110, 34, 60, 86, 10, 110, 40, 80, 16 };
static const unsigned char bonus_coin_y[10] =
    { 38, 38, 70, 70, 70, 102, 102, 134, 134, 166 };
static const signed char speed_base[4] = { 8, 10, 14, 12 };

static int rnd(int n)
{
    rng_state = rng_state * 25173U + 13849U;
    return (int)((rng_state >> 8) % (unsigned int)n);
}
static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}
static int absi(int v) { return v < 0 ? -v : v; }
static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}
static void add_score(unsigned int pts)
{
    score += pts;
    if (score >= next_extra) {
        next_extra += 20000U;
        if (lives < 6)
            lives++;
        sfx_start(8);
    }
    mirror_score();
}

/* ------------- desenho incremental com save-under -------------- */
#define NSLOT 6
static unsigned char save_buf[NSLOT][48];
static unsigned char save_bx[NSLOT], save_y[NSLOT], save_on[NSLOT];
static unsigned char drawn_x[NSLOT], drawn_y[NSLOT], drawn_fr[NSLOT];

static void slot_erase(int slot)
{
    int r;
    unsigned char *dst;
    const unsigned char *src = save_buf[slot];
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    dst = (unsigned char *)(0x8000 + save_y[slot] * 32 + save_bx[slot]);
    for (r = 0; r < 12; r++, dst += 32, src += 4)
        memcpy(dst, src, 4);
}
static void slot_draw(int slot, int x, int y, int h,
                      const unsigned char *spr, int mirror, int fr)
{
    int bx, r;
    unsigned char *dst;
    const unsigned char *src;
    if (save_on[slot] && drawn_x[slot] == x && drawn_y[slot] == y &&
        drawn_fr[slot] == fr)
        return;                          /* nada mudou: nao redesenha */
    slot_erase(slot);
    x = clampi(x, 0, 116);
    y = clampi(y, 14, 180);
    bx = x >> 2;
    if (bx > 28) bx = 28;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    save_on[slot] = 1;
    dst = save_buf[slot];
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < 12; r++, src += 32, dst += 4)
        memcpy(dst, src, 4);
    blit_sprite(x, y, h == 8 ? 2 : 3, h, spr, mirror);
    drawn_x[slot] = x;
    drawn_y[slot] = y;
    drawn_fr[slot] = fr;
}
static void erase_all(void)
{
    int i;
    for (i = NSLOT - 1; i >= 0; i--)
        slot_erase(i);
}

/* ------------------------- cenario ----------------------------- */
static int hud_score, hud_pow;
static signed char hud_lives, hud_phase;
static void hud_num(int x, int val, int digits)
{
    rect_fast(x, 8, digits * 4, 5, COL_BLUE);
    draw_num(x, 8, (unsigned int)val, digits, COL_YELLOW);
}
static void draw_hud(int force)
{
    int i, pv;
    if (force) {
        rect_fast(0, 0, 128, 14, COL_BLUE);
        rect_fast(0, 13, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(40, 2, "VIDAS", COL_GREEN, 1);
        draw_text(76, 2, "FASE", COL_GREEN, 1);
        draw_text(100, 2, "POW", COL_GREEN, 1);
        hud_score = hud_pow = -1;
        hud_lives = hud_phase = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        hud_num(2, (int)score, 6);
        mirror_score();
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(40, 8, 24, 5, COL_BLUE);
        for (i = 0; i < lives && i < 6; i++) {
            rect_fast(40 + i * 4, 8, 3, 2, COL_RED);
            rect_fast(40 + i * 4, 10, 3, 2, COL_GREEN);
        }
    }
    pv = bonus_mode ? bonus_timer / 30 : pow_uses;
    if (phase != hud_phase || pv != hud_pow) {
        hud_phase = phase;
        hud_pow = pv;
        hud_num(76, phase, 2);
        hud_num(100, pv, 2);
    }
}
static void draw_platform(int i)
{
    int x, h = (i == 6) ? 16 : 5;
    rect_fast(plat_x[i], plat_y[i], plat_w[i], h, COL_YELLOW);
    rect_fast(plat_x[i], plat_y[i], plat_w[i], 2, COL_GREEN);
    for (x = plat_x[i] + 3; x < plat_x[i] + plat_w[i] - 2; x += 8)
        rect_fast(x, plat_y[i] + 3, 3, 1, COL_RED);
    if (i == 6)
        for (x = 6; x < 124; x += 12)
            rect_fast(x, plat_y[i] + 8, 5, 2, COL_RED);
}
static void draw_pipe(int x, int y)
{
    rect_fast(x, y, 14, 22, COL_GREEN);
    rect_fast(x, y, 14, 3, COL_YELLOW);
    rect_fast(x, y + 19, 14, 3, COL_YELLOW);
    if (x < 64) {
        rect_fast(x + 10, y + 4, 4, 14, COL_BLUE);
        rect_fast(x + 9, y + 4, 1, 14, COL_YELLOW);
    } else {
        rect_fast(x, y + 4, 4, 14, COL_BLUE);
        rect_fast(x + 4, y + 4, 1, 14, COL_YELLOW);
    }
}
static void draw_pow(void)
{
    rect_fast(POW_X, POW_Y, 12, 12,
              pow_uses > 0 ? COL_RED : COL_BLUE);
    if (pow_uses <= 0)
        return;
    rect_fast(POW_X + 1, POW_Y + 1, 10, 10, COL_YELLOW);
    draw_text(POW_X + 1, POW_Y + 1, "POW", COL_RED, 1);
    draw_num(POW_X + 5, POW_Y + 7, (unsigned int)pow_uses, 1,
             COL_RED);
}
static void draw_scene(void)
{
    int i;
    erase_all();
    draw_hud(1);
    rect_fast(0, 14, 128, 178, COL_BLUE);          /* esgoto */
    for (i = 0; i < NPLAT; i++)
        draw_platform(i);
    draw_pipe(0, 26);                              /* canos de cima */
    draw_pipe(114, 26);
    draw_pipe(0, 154);                             /* canos de baixo */
    draw_pipe(114, 154);
    draw_pow();
    if (bonus_mode)
        for (i = 0; i < 10; i++)
            if (bonus_mask & (1U << i))
                blit_sprite(bonus_coin_x[i], bonus_coin_y[i], 2, 8,
                            spr_coin, 0);
}
static const unsigned char *const en_spr_tab[4][2] = {
    { spr_turtle1, spr_turtle2 }, { spr_crab1, spr_crab2 },
    { spr_fly1, spr_fly2 }, { spr_coin, spr_coin }
};
static const unsigned char *const flip_spr_tab[3] = {
    spr_turtle_flip, spr_crab_flip, spr_fly_flip
};
static void draw_entities(void)
{
    int i, frame = (frame_no >> 3) & 1;
    if (respawn_t <= 0 && !(invuln > 0 && (frame_no & 2)))
        slot_draw(0, hero_x,
                  hero_y - (grounded && hero_vx && frame ? 1 : 0),
                  SPR_H,
                  !grounded ? spr_player_jump : spr_player_run1,
                  facing < 0, (!grounded ? 4 : frame) +
                  (facing < 0) * 2);
    else
        slot_erase(0);
    for (i = 0; i < EN_MAX; i++) {
        int t = en_type[i];
        if (!en_state[i]) {
            slot_erase(1 + i);
            continue;
        }
        if (t == 3)
            slot_draw(1 + i, en_fx[i] >> 4, en_fy[i] >> 4, 8,
                      spr_coin, 0, frame);
        else
            slot_draw(1 + i, en_fx[i] >> 4, en_fy[i] >> 4, SPR_H,
                      en_state[i] == 3 ? flip_spr_tab[t] :
                      en_spr_tab[t][frame],
                      en_dir[i] < 0,
                      t * 8 + en_state[i] * 2 + frame +
                      (en_dir[i] < 0));
    }
    if (fire_state[0])
        slot_draw(5, fire_fx[0] >> 4, fire_fy[0] >> 4, 8,
                  spr_fireball, fire_vx[0] < 0, frame);
    else
        slot_erase(5);
}

/* ------------------------- fisica ------------------------------ */
/* plataforma no caminho dos pes, ou -1. landing=0: pes ja sobre
 * ela (andar); landing=1: cruzou o topo caindo (pousar). */
static int plat_scan(int x, int prev_feet, int feet, int h,
                     int landing)
{
    int i, ok;
    for (i = 0; i < NPLAT; i++) {
        if (x + h - 2 < plat_x[i] || x + 2 > plat_x[i] + plat_w[i])
            continue;
        if (landing)
            ok = prev_feet <= plat_y[i] + 2 && feet >= plat_y[i];
        else
            ok = feet >= plat_y[i] - 1 && feet <= plat_y[i] + 3;
        if (ok)
            return i;
    }
    return -1;
}
/* gravidade, pouso e queda de borda; devolve plataforma ou -1 */
static int move_body(int *fx, int *fy, int *vx, int *vy,
                     int plat, int h)
{
    int prev_feet = (*fy >> 4) + h, feet, p;
    if (plat < 0) {
        *vy += 3;
        if (*vy > 64) *vy = 64;
    }
    *fx += *vx;
    *fy += *vy;
    if ((*fy >> 4) < 15) {
        *fy = 15 << 4;
        if (*vy < 0) *vy = 0;
    }
    feet = (*fy >> 4) + h;
    p = plat_scan(*fx >> 4, prev_feet, feet, h, plat < 0);
    if (p < 0 || (plat < 0 && *vy < 0))
        return -1;
    *fy = (plat_y[p] - h) << 4;
    *vy = 0;
    return p;
}

static int enemy_speed(int i)
{
    int s = speed_base[en_type[i]] + clampi(phase - 1, 0, 6) +
            speed_boost + (en_angry[i] ? 6 : 0);
    return s > 26 ? 26 : s;
}
static void hit_enemy(int i, int by_pow)
{
    int t = en_type[i];
    if (t == 3 || en_state[i] == 1 || en_state[i] == 4)
        return;
    if (en_state[i] == 3) {             /* bater de novo desvira */
        if (!by_pow) {
            en_state[i] = 2;
            en_hits[i] = 0;
            en_angry[i] = 1;
            en_dir[i] = hero_x > (en_fx[i] >> 4) ? 1 : -1;
            kick_chain = 0;
        }
        return;
    }
    if (t == 2 && en_ground[i] < 0)
        return;                         /* mosca no ar nao vira */
    if (t == 1 && en_hits[i] == 0 && !by_pow) {
        en_hits[i] = 1;                 /* caranguejo: 1o golpe */
        en_angry[i] = 1;                /* fica bravo e rapido */
        en_vy[i] = -24;
        en_ground[i] = -1;
        sfx_start(2);
        return;
    }
    en_state[i] = 3;                    /* virou de cabeca p/ baixo */
    en_flip_timer[i] = 210;             /* ~7 s virado */
    en_vy[i] = -28;
    en_vx[i] = 0;
    en_ground[i] = -1;
    sfx_start(3);
}
static void kill_fire(int i)
{
    fire_state[i] = 0;
    fireballs_down++;
    add_score(200);
}
/* batida por baixo numa plataforma, no centro cx do jogador */
static void bump_platform(int plat, int cx)
{
    int i;
    bumps_count++;
    sfx_start(2);
    for (i = 0; i < EN_MAX; i++)
        if ((en_state[i] == 2 || en_state[i] == 3) &&
            en_ground[i] == plat &&
            absi((en_fx[i] >> 4) + 6 - cx) <= 14)
            hit_enemy(i, 0);
    if (fire_state[0] &&
        absi((fire_fx[0] >> 4) + 4 - cx) <= 14 &&
        absi((fire_fy[0] >> 4) + 8 - plat_y[plat]) <= 6) {
        kill_fire(0);
        sfx_start(9);
    }
}
static void use_pow(void)
{
    int i;
    pow_uses--;
    bumps_count++;
    erase_all();
    draw_pow();
    sfx_start(7);
    for (i = 0; i < EN_MAX; i++)
        if (en_state[i] == 2 && en_ground[i] >= 0)
            hit_enemy(i, 1);            /* vira todos os pousados */
    if (fire_state[0])
        kill_fire(0);
}

static void respawn_player(void)
{
    hero_fx = 58 << 4;
    hero_fy = (176 - SPR_H) << 4;
    hero_x = 58;
    hero_y = 176 - SPR_H;
    hero_vx = hero_vy = 0;
    facing = 1;
    grounded = 7;                       /* plataforma 6 (chao) + 1 */
    invuln = 90;
    respawn_t = 0;
}
static void kill_player(void)
{
    if (respawn_t > 0 || bonus_mode)
        return;
    deaths++;
    lives--;
    kick_chain = 0;
    sfx_start(5);
    slot_erase(0);
    respawn_t = lives <= 0 ? -1 : 60;
}
static void step_player(int input, int edge)
{
    int prev_head, i, p, dir = 0;
    if (respawn_t > 0) {
        if (--respawn_t == 0)
            respawn_player();
        return;
    }
    if (respawn_t < 0)
        return;
    if (invuln > 0) invuln--;
    if (input & MOVE_LEFT) dir = -1;
    if (input & MOVE_RIGHT) dir = 1;
    if (dir) {
        hero_vx += dir * (grounded ? 3 : 1);
        facing = dir;
    } else if (grounded) {
        if (hero_vx > 0) hero_vx = hero_vx > 2 ? hero_vx - 2 : 0;
        if (hero_vx < 0) hero_vx = hero_vx < -2 ? hero_vx + 2 : 0;
    }
    hero_vx = clampi(hero_vx, -28, 28);
    if (grounded && (edge & (MOVE_FIRE | MOVE_UP))) {
        hero_vy = -58;                  /* sobe ~35 px: um andar */
        grounded = 0;
        jumps_count++;
        sfx_start(1);
    }
    prev_head = hero_fy >> 4;
    p = move_body(&hero_fx, &hero_fy, &hero_vx, &hero_vy,
                  grounded - 1, SPR_H);
    grounded = p + 1;
    hero_fx = clampi(hero_fx, 0, 116 << 4);
    hero_x = hero_fx >> 4;
    hero_y = hero_fy >> 4;
    if (hero_vy >= 0)
        return;
    if (pow_uses > 0 && prev_head >= POW_Y + 12 &&
        hero_y < POW_Y + 12 &&
        hero_x + 10 >= POW_X && hero_x + 2 <= POW_X + 12) {
        hero_fy = (POW_Y + 12) << 4;    /* cabeca no bloco POW */
        hero_y = POW_Y + 12;
        hero_vy = 8;
        use_pow();
        return;
    }
    for (i = 0; i < NPLAT - 1; i++)
        if (prev_head >= plat_y[i] + 5 && hero_y < plat_y[i] + 5 &&
            hero_x + 10 >= plat_x[i] &&
            hero_x + 2 <= plat_x[i] + plat_w[i]) {
            hero_fy = (plat_y[i] + 5) << 4;
            hero_y = plat_y[i] + 5;
            hero_vy = 8;
            bump_platform(i, hero_x + 6);
            return;
        }
}

static void spawn_enemy(int type)
{
    int i, h = type == 3 ? 8 : SPR_H;
    for (i = 0; i < EN_MAX; i++)
        if (!en_state[i])
            break;
    if (i >= EN_MAX)
        return;
    spawn_side ^= 1;
    en_state[i] = 1;                    /* saindo do cano de cima */
    en_type[i] = type;
    en_hits[i] = 0;
    en_angry[i] = 0;
    en_ground[i] = spawn_side ? 1 : 0;
    en_dir[i] = spawn_side ? -1 : 1;
    en_fx[i] = (spawn_side ? 114 : 2) << 4;
    en_fy[i] = (48 - h) << 4;
    en_vx[i] = en_dir[i] * 6;
    en_vy[i] = 0;
    en_hop_t[i] = 20;
    if (type == 3)
        coin_on = 1;
}
static int phase_type(int idx)
{
    if (phase >= 4 && idx % 4 == 3)
        return 2;                       /* mosca */
    if (phase >= 2 && idx % 2 == 1)
        return 1;                       /* caranguejo */
    return 0;                           /* tartaruga */
}
static void step_enemy(int i)
{
    int x = en_fx[i] >> 4, t = en_type[i];
    int h = t == 3 ? 8 : SPR_H;
    if (en_state[i] == 1) {             /* saindo do cano */
        en_fx[i] += en_vx[i];
        x = en_fx[i] >> 4;
        if ((en_dir[i] > 0 && x >= 16) ||
            (en_dir[i] < 0 && x <= 100))
            en_state[i] = 2;
        return;
    }
    if (en_state[i] == 4) {             /* chutado: voa para fora */
        en_vy[i] += 3;
        en_fx[i] += en_vx[i];
        en_fy[i] += en_vy[i];
        x = en_fx[i] >> 4;
        if (x < -14 || x > 130 || (en_fy[i] >> 4) > 190)
            en_state[i] = 0;
        return;
    }
    if (en_state[i] == 3) {             /* virado */
        en_ground[i] = move_body(&en_fx[i], &en_fy[i], &en_vx[i],
                                 &en_vy[i], en_ground[i], h);
        if (en_ground[i] >= 0 && --en_flip_timer[i] <= 0) {
            en_state[i] = 2;            /* desvirado, mais rapido */
            en_hits[i] = 0;
            en_angry[i] = 1;
            en_dir[i] = hero_x > x ? 1 : -1;
            kick_chain = 0;
        }
        return;
    }
    /* andando (bicho ou moeda) */
    if (en_ground[i] == 6 && (x <= 4 || x >= 112)) {
        en_state[i] = 0;                /* saiu pelo cano de baixo */
        slot_erase(1 + i);
        if (t == 3) {
            coin_on = 0;
            coin_timer = 540;
        } else {
            to_spawn++;                 /* volta pelo de cima... */
            if (speed_boost < 8)
                speed_boost += 2;       /* ...mais rapido */
        }
        return;
    }
    if (x <= 0 && en_dir[i] < 0)
        en_dir[i] = 1;
    if (x >= 116 && en_dir[i] > 0)
        en_dir[i] = -1;
    if (t == 2 && en_ground[i] >= 0) {
        en_vx[i] = 0;                   /* mosca pousada espera... */
        if (--en_hop_t[i] <= 0) {       /* ...e pula */
            en_vy[i] = -44;
            en_vx[i] = en_dir[i] * enemy_speed(i);
            en_ground[i] = -1;
            en_hop_t[i] = 26 + rnd(20);
        }
    } else if (en_ground[i] >= 0 || t != 2)
        en_vx[i] = en_dir[i] * enemy_speed(i);
    en_ground[i] = move_body(&en_fx[i], &en_fy[i], &en_vx[i],
                             &en_vy[i], en_ground[i], h);
    en_fx[i] = clampi(en_fx[i], 0, 116 << 4);
}

static void step_fire(int i)
{
    if (!fire_state[i])
        return;
    fire_fx[i] += fire_vx[i];
    fire_fy[i] += fire_vy[i];
    if ((fire_fx[i] >> 4) <= 0 || (fire_fx[i] >> 4) >= 120)
        fire_vx[i] = -fire_vx[i];
    if ((fire_fy[i] >> 4) <= 20 || (fire_fy[i] >> 4) >= 164)
        fire_vy[i] = -fire_vy[i];
    fire_fx[i] = clampi(fire_fx[i], 0, 120 << 4);
    fire_fy[i] = clampi(fire_fy[i], 16 << 4, 168 << 4);
}
static void spawn_fire(void)
{
    int dir = rnd(2) ? -1 : 1;
    fire_state[0] = 1;
    fire_fx[0] = (dir < 0 ? 114 : 6) << 4;
    fire_fy[0] = 32 << 4;
    fire_vx[0] = dir * clampi(13 + phase, 14, 24);
    fire_vy[0] = 6;
}

static void collisions(void)
{
    int i, x, y;
    if (respawn_t != 0)
        return;
    if (bonus_mode) {
        for (i = 0; i < 10; i++)
            if ((bonus_mask & (1U << i)) &&
                absi(hero_x - bonus_coin_x[i]) < 11 &&
                absi(hero_y - bonus_coin_y[i]) < 11) {
                bonus_mask &= ~(1U << i);
                bonus_coins_left--;
                coins_collected++;
                erase_all();
                rect_fast(bonus_coin_x[i], bonus_coin_y[i], 8, 8,
                          COL_BLUE);
                add_score(500);
                sfx_start(6);
            }
        return;
    }
    for (i = 0; i < EN_MAX; i++) {
        if (en_state[i] != 2 && en_state[i] != 3)
            continue;
        x = en_fx[i] >> 4;
        y = en_fy[i] >> 4;
        if (absi(hero_x - x) >= 10 || absi(hero_y - y) >= 10)
            continue;
        if (en_type[i] == 3) {          /* moeda bonus */
            en_state[i] = 0;
            coin_on = 0;
            coin_timer = 540;
            slot_erase(1 + i);
            coins_collected++;
            add_score(800);
            sfx_start(6);
        } else if (en_state[i] == 3) {  /* chute! */
            en_state[i] = 4;
            en_vx[i] = (x >= hero_x ? 1 : -1) * 44;
            en_vy[i] = -22;
            kicks_count++;
            if (kick_chain < 4) kick_chain++;
            add_score((unsigned int)(800 * kick_chain));
            sfx_start(4);
        } else if (invuln <= 0) {
            kill_player();
            return;
        }
    }
    if (fire_state[0] && invuln <= 0 &&
        absi(hero_x - (fire_fx[0] >> 4)) < 10 &&
        absi(hero_y - (fire_fy[0] >> 4)) < 10)
        kill_player();
}
static void count_enemies(void)
{
    int i;
    enemy_count = slot_count = fireball_on = 0;
    for (i = 0; i < EN_MAX; i++)
        if (en_state[i] >= 1 && en_state[i] <= 3) {
            slot_count++;
            if (en_type[i] != 3)
                enemy_count++;
        }
    fireball_on = fire_state[0] ? 1 : 0;
}
static void start_phase(void)
{
    int i;
    for (i = 0; i < EN_MAX; i++)
        en_state[i] = 0;
    fire_state[0] = 0;
    coin_on = 0;
    coin_timer = 360;
    fire_timer = 750;
    speed_boost = 0;
    kick_chain = 0;
    clear_t = 0;
    spawn_idx = 0;
    spawn_t = 20;
    bonus_mask = 0x3FF;
    bonus_coins_left = 10;
    bonus_timer = 600;                  /* 20 segundos */
    to_spawn = bonus_mode ? 0 : clampi(3 + phase, 0, 9);
    respawn_player();
    invuln = 60;
    draw_scene();
    draw_hud(0);
}
static void next_phase(void)
{
    phase++;
    bonus_mode = (phase % 3 == 0);
    if (phase > 1 && (phase - 1) % 5 == 0)
        pow_uses = 3;                   /* POW renova a cada 5 */
    sfx_start(8);
    start_phase();
}
static int play_game(void)
{
    int input, edge, i;
    unsigned int last_ticks;
    score = 0;
    lives = 3;
    phase = 1;
    pow_uses = 3;
    bonus_mode = 0;
    next_extra = 20000U;
    jumps_count = bumps_count = kicks_count = deaths = 0;
    coins_collected = fireballs_down = 0;
    rng_state = (unsigned int)(ticks * 2654435761U >> 8) | 1U;
    start_phase();
    draw_entities();
    prev_input = 0xFFFF;
    last_ticks = ticks;
    for (;;) {
        int dt, s;
        input = read_input();
        edge = input & ~prev_input;
        prev_input = input;
        dt = (int)(ticks - last_ticks) / 12;
        last_ticks = ticks;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;             /* dt compensado */
        for (s = 0; s < dt; s++) {
            frame_no++;
            step_player(input, s == 0 ? edge : 0);
            if (bonus_mode) {
                if (--bonus_timer <= 0 || bonus_coins_left <= 0) {
                    if (bonus_coins_left <= 0)
                        add_score(2000);   /* todas as moedas */
                    next_phase();
                }
            } else {
                if (to_spawn > 0 && slot_count < EN_MAX &&
                    --spawn_t <= 0) {
                    spawn_enemy(phase_type(spawn_idx));
                    spawn_idx++;
                    to_spawn--;
                    spawn_t = 75;
                }
                if (--fire_timer <= 0) {
                    if (!fireball_on)
                        spawn_fire();
                    fire_timer = 600;
                }
                if (!coin_on && slot_count < EN_MAX &&
                    --coin_timer <= 0)
                    spawn_enemy(3);     /* moeda pelo cano */
            }
            for (i = 0; i < EN_MAX; i++)
                if (en_state[i])
                    step_enemy(i);
            step_fire(0);
            collisions();
            count_enemies();
            if (respawn_t < 0)
                return 0;
            if (!bonus_mode && to_spawn == 0 && enemy_count == 0) {
                if (++clear_t > 20)
                    next_phase();
            } else
                clear_t = 0;
        }
        draw_hud(0);
        draw_entities();
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */
static const char title_name[] = "MARIO BROS";
static const char title_msg[] = "VIRE E CHUTE OS BICHOS";
static const signed char title_en_x[4] = { 34, 96, 40, 84 };
static const unsigned char title_en_y[4] = { 68, 100, 132, 72 };
static void draw_title(void)
{
    int i;
    score = 0;
    lives = 3;
    phase = 1;
    pow_uses = 3;
    bonus_mode = 0;
    respawn_player();
    invuln = 0;
    fire_state[0] = 0;
    for (i = 0; i < EN_MAX; i++) {
        en_state[i] = i < 4 ? 2 : 0;
        en_type[i] = i;
        en_dir[i] = i == 1 ? -1 : 1;
        if (i < 4) {
            en_fx[i] = title_en_x[i] << 4;
            en_fy[i] = title_en_y[i] << 4;
        }
    }
    coin_on = 1;
    draw_scene();
    draw_text_c(20, title_name, COL_RED, 2);
    draw_text_c(19, title_name, COL_YELLOW, 2);
    draw_entities();
    rect_fast(0, 176, 128, 16, COL_BLUE);
    draw_text_c(177, title_msg, COL_YELLOW, 1);
    draw_text_c(185, "MARCELO COELHO SILVA", COL_GREEN, 1);
}
static int wait_fire(void)
{
    static int prev = 0xFFFF;
    int input;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return 1;
        }
        prev = input;
        frame_wait();
        frame_no++;
        return 0;
    }
}
static void title_screen(void)
{
    draw_title();
    for (;;) {
        if (wait_fire())
            return;
        if ((frame_no & 15) == 0) {
            rect_fast(4, 177, 120, 7, COL_BLUE);
            draw_text_c(177, (frame_no >> 4) & 1 ?
                        "M TECLADO - FOGO JOYSTICK" : title_msg,
                        COL_YELLOW, 1);
        }
    }
}
static void stat_line(int y, const char *label, unsigned int val,
                      int digits)
{
    draw_text(28, y, label, COL_GREEN, 1);
    draw_num(60, y, val, digits, COL_YELLOW);
}
static const char over_msg[] = "FIM DE JOGO";
static void game_over_screen(void)
{
    erase_all();
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(64, over_msg, COL_RED, 2);
    draw_text_c(62, over_msg, COL_YELLOW, 2);
    stat_line(88, "PONTOS", score, 6);
    stat_line(98, "FASE", (unsigned int)phase, 2);
    stat_line(108, "RECORDE", hi_score, 6);
    draw_text_c(124, "FOGO VOLTA", COL_GREEN, 1);
    while (!wait_fire())
        ;
}

/* ---------------- modo de jogo e partida ------------------------ */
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
    for (i = 0; i < 256; i++)
        page[i] = 0xFF;             /* musica/shape/etc. desligados */
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    for (i = 0; i < 16; i++)
        MC_RECORD[i] = 0;
    for (i = 0; i < 4; i++)
        MC_KEY0[i] = 0xFF;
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
        sound_off();
        game_over_screen();
    }
    return 0;
}

/*
 * MOUNTAIN KING MC-1000 - conversao homebrew p/ CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do rei da montanha: explorar as
 * encostas e as cavernas com rolagem horizontal e vertical, achar
 * a chama do espirito guiado pela musica do AY-3-8910 (o volume
 * sobe conforme a distancia ate a chama diminui), pegar a coroa
 * no topo do templo e coroar-se no pico antes de o tempo acabar.
 * Morcegos roubam a coroa e a largam no ninho; aranhas e
 * escorpioes sao mortais; diamantes e baus dao pontos. Nenhum
 * codigo, grafico ou som do cartucho original foi copiado;
 * desenhos, montanha e sons sao originais, feitos para o
 * hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall!/Montezuma MC-1000): modo de jogo do MC-1000 (fita
 * -subtype=gaming/TLOAD, pagina 0x0100 reinicializada, placar
 * espelhado, IRQ da ROM nao encadeada), MC6847 em CG6, desenho
 * incremental com save-under (o fundo so e redesenhado quando a
 * camera anda), matriz direta pelo AY-3-8910 (reg7 reescrito a
 * cada varredura), modo de entrada escolhido por quem comeca
 * (fogo = joystick, M/espaco = teclado; Q e o "baixo" do
 * joystick 1) e IRQ propria de 368 Hz com dt compensado.
 *
 * Video CG6 (128x192, 4 cores, CSS=0: verde/amarelo/azul/
 * vermelho), porta 0x80 = 0x98, VRAM em 0x8000. CG6 e o modo
 * certo aqui, e nao o RG6/HGR (256x192, 2 cores): a leitura do
 * mundo e por cor - verde e a encosta e o pico, amarelo e a
 * coroa, o templo e os tesouros, vermelho sao os perigos
 * (morcego, escorpiao, lava) e a chama, azul e a noite e a
 * caverna. Em 2 cores, coroa, chama e perigos se confundiriam
 * com a rocha justamente no jogo em que achar a chama e levar
 * a coroa sao o objetivo; a resolucao maior do RG6 nao
 * compensaria. CSS=0 foi escolhido deliberadamente (verde e
 * vermelho verdadeiros); o CSS=1 (buff/ciano/magenta/laranja)
 * nao tem o verde da encosta nem o vermelho do perigo.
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

#define HUD_H       16
#define GROUND      188
#define HERO_W      8
#define HERO_H      14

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
    {'P', {6,5,6,4,4}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'U', {5,5,5,5,7}},
    {'J', {7,1,1,5,2}},  {'K', {5,5,6,5,5}}, {0, {0,0,0,0,0}}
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

static const unsigned char spr_hero_run1[] = { 0x3F,0x15,0xFC,0x54,0xFF,0x55,0xFF,0x55,0x3F,0x15,0xFC,0x54,0x0F,0x06,0xF0,0x90,0x0F,0x05,0xF0,0x50,0x3F,0x3F,0xFC,0xFC,0xFF,0xFD,0xFF,0x7F,0x3F,0x3F,0xFC,0xFC,0x3F,0x00,0xFC,0x00,0x3C,0x00,0x3C,0x00,0x3C,0x00,0x0F,0x00,0xF0,0x00,0x03,0x00,0xF0,0xF0,0x03,0x03,0xFC,0xFC,0x03,0x03 }; /* 8x14 wb=2 */
static const unsigned char spr_spider[] = { 0xC3,0x00,0xC3,0x00,0x33,0x00,0xCC,0x00,0x0F,0x0F,0xF0,0xF0,0x3F,0x3E,0xFC,0xBC,0x3F,0x3F,0xFC,0xFC,0xCF,0x0F,0xF3,0xF0,0xC3,0x03,0xC3,0xC0,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_flame[] = { 0x03,0x03,0xC0,0xC0,0x0F,0x0D,0xF0,0x70,0x0F,0x0D,0xF0,0x70,0x3F,0x35,0xFC,0x5C,0x3F,0x35,0xFC,0x5C,0xFF,0xD7,0xFF,0xD7,0xFF,0xD5,0xFF,0x57,0xFF,0xF5,0xFF,0x5F,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00 }; /* 8x10 wb=2 */
static const unsigned char spr_bat1[] = { 0xF0, 0xF0, 0x00, 0x00, 0x0F, 0x0F, 0xFC, 0xFC, 0x3C, 0x28, 0x3F, 0x3F, 0x3F, 0x3F, 0xFF, 0xAA, 0xFC, 0xFC, 0x0F, 0x0E, 0xFF, 0x69, 0xF0, 0xB0, 0x03, 0x02, 0xFF, 0xAA, 0xC0, 0x80, 0x00, 0x00, 0xC3, 0x82, 0x00, 0x00, 0x03, 0x02, 0xC3, 0x82, 0xC0, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }; /* 12x8 wb=3 */
static const unsigned char spr_scorpion[] = { 0x00, 0x00, 0x00, 0x00, 0x0F, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x33, 0x33, 0x3C, 0x14, 0x00, 0x00, 0x30, 0x30, 0xC3, 0x41, 0x3F, 0x3F, 0xF0, 0xF0, 0x3C, 0x14, 0xFF, 0xDD, 0xFC, 0xDC, 0x0F, 0x0F, 0xFF, 0xFF, 0xFC, 0xFC }; /* 12x6 wb=3 */
static const unsigned char spr_crown[] = { 0xC3, 0x41, 0x0C, 0x04, 0xF3, 0x51, 0xCF, 0x45, 0xFF, 0x5D, 0xFF, 0x75, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x75, 0xFF, 0x5D, 0x3F, 0x15, 0xFC, 0x54, 0x0F, 0x05, 0xF0, 0x50, 0x00, 0x00, 0x00, 0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_chest[] = { 0x0F, 0x05, 0xFF, 0x55, 0xF0, 0x50, 0x3F, 0x1F, 0xFF, 0xFF, 0xFC, 0xF4, 0xFF, 0x7F, 0xFF, 0xD7, 0xFF, 0xFD, 0xFF, 0x7F, 0xFF, 0xD7, 0xFF, 0xFD, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x7F, 0xFF, 0xD7, 0xFF, 0xFD, 0xFF, 0x7F, 0xFF, 0xD7, 0xFF, 0xFD, 0x3F, 0x1F, 0xFF, 0xFF, 0xFC, 0xF4, 0x0F, 0x05, 0xFF, 0x55, 0xF0, 0x50, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }; /* 12x10 wb=3 */
static const unsigned char spr_diamond[] = { 0x0F, 0x00, 0xF0, 0x00, 0x3F, 0x05, 0xFC, 0x50, 0xFF, 0x10, 0xFF, 0x04, 0x3F, 0x04, 0xFC, 0x10, 0x0F, 0x01, 0xF0, 0x10, 0x03, 0x00, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }; /* 8x8 wb=2 */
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
static unsigned char input_fire_joy, input_fire_key;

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
    while ((int)(ticks - next_frame) < 0 && ++guard < 20000U)
        ;
    if (guard >= 20000U)
        next_frame = ticks;
}


/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: respingo/queda.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
#define AY_MIXER 0x5C

static signed char sfx_frames, sfx_kind; /*1 pulo 2 item 3 queda 4 morte 5 golpe 6 fogo 7 nivel 8 chave/porta/amuleto*/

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
    {
        int i;
        for (i = 0; i < 3; i++)
            ay_tone(i, 0, 0);
    }
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static const unsigned char sfx_len[9] =
    {0, 10, 36, 16, 40, 8, 22, 60, 24};

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_len[kind];
}

static void sfx_tick(int dt)
{
    int elapsed, period;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        sound_off();
        return;
    }
    elapsed = sfx_len[sfx_kind] - sfx_frames;
    switch (sfx_kind) {
    case 1: period = 240 - elapsed * 18; break;         /* pulo */
    case 2: period = 191 - (elapsed / 9) * 32; break;   /* item */
    case 3: period = 172 + elapsed * 8; break;          /* queda */
    case 4: period = 100 + elapsed * 14; break;         /* morte */
    case 5: period = 700; break;                        /* golpe */
    case 8: period = 143 - (elapsed / 6) * 24; break;   /* chave */
    default: period = 255 - (elapsed / 12) * 40; break; /* nivel */
    }
    ay_tone(0, period, 11);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int hero_x, hero_y;             /* mundo 896x448, com rolagem */
int cam_x, cam_y;
unsigned int score;
int lives, level, time_left;
int has_flame, has_crown;
int crown_state;    /* 0 templo 1 com heroi 2 roubada 3 no ninho */
int crown_x, crown_y;
int flame_dist, music_vol;      /* distancia e volume-guia 0-15 */
int treasures_found, hero_state;/* hero_state: 0 chao/ar 1 escada */
int jumps_count, deaths_count, crowned_count;
int invuln;

static unsigned int hi_score;
static signed char facing, hero_vy, air_vx;
static unsigned char grounded, run_anim, scene_dirty;
static int peak_feet, frame_no, drawn_cam_x, drawn_cam_y;
static int crown_cooldown;
static unsigned char items_taken[19];

#define FLAME_X 700
#define FLAME_FEET 416
#define NEST_X 512
#define NEST_FEET 384

static void add_score(int p)
{
    score += p;
    if (score > 60000U) score = 60000U;
}

/* Plataformas de um sentido (pula por baixo, pousa por cima),
 * empacotadas: x/8, pes/32, largura/16, tipo (0 rocha 1 encosta
 * 2 caverna 3 templo 4 pico). */
static const unsigned char plats[][4] = {
    {0,9,9,1},{14,8,7,1},{24,7,7,1},{34,6,7,1},{44,5,7,1},
    {52,5,11,3},{56,4,7,3},                 /* templo + telhado */
    {72,5,6,1},{80,4,6,1},{88,3,6,1},{96,2,8,4}, /* ate o pico */
    {0,13,12,2},{28,13,12,2},{56,13,12,2},{84,13,14,2},
    {4,12,5,0},{18,11,5,0},{32,12,5,0},{46,11,5,0},
    {60,12,5,0},{74,11,5,0},{88,12,5,0},{100,11,5,0},
    {12,10,4,0},{40,10,4,0},{68,10,4,0},{94,10,4,0}
};
#define NPLATS 27
/* escadas/cipos: x/8, topo/32, pe/32 */
static const unsigned char ladders[][3] = {
    {8,9,13},{30,7,13},{46,5,11},{62,4,5},{65,5,12},{92,4,12}
};
#define NLADDERS 6
/* tesouros: x/8, pes/32, tipo (0 diamante 500, 1 bau 1500) */
static const unsigned char items[][3] = {
    {6,9,0},{20,8,0},{40,6,0},{76,5,0},{86,4,0},
    {8,12,0},{22,11,0},{36,12,0},{50,11,0},{64,12,0},
    {78,11,0},{92,12,0},{104,11,0},{15,10,0},
    {3,13,1},{50,13,1},{107,13,1},{72,10,1},{97,10,1}
};
#define NITEMS 19

static int landing_top(int cx, int feet_prev, int feet_new)
{
    int i, best = -1;
    for (i = 0; i < NPLATS; i++) {
        int top = plats[i][1] << 5;
        int x = plats[i][0] << 3;
        if (top >= feet_prev - 1 && top <= feet_new &&
            cx >= x && cx < x + (plats[i][2] << 4))
            if (best < 0 || top < best)
                best = top;
    }
    return best;
}

static int ladder_at(int cx, int feet)
{
    int i;
    for (i = 0; i < NLADDERS; i++) {
        int x = ladders[i][0] << 3;
        if (cx > x - 4 && cx < x + 12 &&
            feet >= (ladders[i][1] << 5) &&
            feet <= (ladders[i][2] << 5))
            return i;
    }
    return -1;
}

/* inimigos de chao: x inicial/8, pes/32, min/8, max/8, tipo
 * (1 aranha, 2 escorpiao) */
static const unsigned char enemy_def[6][5] = {
    {37,13,30,47,1},{65,13,58,76,2},{95,13,87,107,1},
    {15,13,3,21,2},{40,6,36,45,2},{82,4,81,90,1}
};
static int enemy_x[6];
static signed char enemy_dir[6];
/* morcegos: ceu do templo ao pico e caverna */
static int bat_x[2], bat_y[2];
static signed char bat_dir[2], bat_stealing[2];

static void reset_enemies(void)
{
    int i;
    for (i = 0; i < 6; i++) {
        enemy_x[i] = enemy_def[i][0] << 3;
        enemy_dir[i] = 1;
    }
    for (i = 0; i < 2; i++) {
        bat_x[i] = i ? 400 : 640;
        bat_y[i] = i ? 360 : 96;
        bat_dir[i] = 1;
        bat_stealing[i] = 0;
    }
}

/* save-under: 0 heroi, 1-2 morcegos, 3-5 inimigos visiveis */
#define NSAVE 6
static unsigned char buf_hero[56], buf_b0[32], buf_b1[32],
                     buf_e0[32], buf_e1[32], buf_e2[32];
static unsigned char *save_buf[NSAVE] = {
    buf_hero, buf_b0, buf_b1, buf_e0, buf_e1, buf_e2
};
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_on[NSAVE];

static void save_under(int slot, int x, int y, int h)
{
    int bx = x >> 2, r;
    unsigned char *dst = save_buf[slot];
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx > 28) bx = 28;
    save_bx[slot] = bx;
    save_y[slot] = y;
    save_h[slot] = h;
    save_on[slot] = 1;
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < h; r++, src += 28) {
        *dst++ = *src++; *dst++ = *src++;
        *dst++ = *src++; *dst++ = *src++;
    }
}

static void erase_entities(void)
{
    int slot, r;
    for (slot = NSAVE - 1; slot >= 0; slot--) {
        unsigned char *dst;
        const unsigned char *src = save_buf[slot];
        if (!save_on[slot])
            continue;
        save_on[slot] = 0;
        dst = (unsigned char *)(0x8000 + save_y[slot] * 32 +
                                save_bx[slot]);
        for (r = 0; r < save_h[slot]; r++, dst += 28) {
            *dst++ = *src++; *dst++ = *src++;
            *dst++ = *src++; *dst++ = *src++;
        }
    }
}

/* ---------------- HUD ---------------- */
static int hud_score, hud_time, hud_vol;
static signed char hud_lives, hud_level, hud_flags;

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static void draw_hud(int force)
{
    int i, flags = (has_flame ? 1 : 0) | (has_crown ? 2 : 0) |
                   (crown_state == 2 ? 4 : 0);
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_YELLOW);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(2, 9, "TEMPO", COL_GREEN, 1);
        draw_text(58, 2, "NIVEL", COL_GREEN, 1);
        draw_text(58, 9, "CHAMA", COL_GREEN, 1);
        hud_score = hud_time = hud_vol = -1;
        hud_lives = hud_level = hud_flags = -1;
    }
    if ((int)score != hud_score) {
        hud_score = score;
        rect_fast(28, 2, 20, 5, COL_BLUE);
        draw_num(28, 2, score, 5, COL_YELLOW);
        mirror_score();
    }
    if (time_left != hud_time) {
        hud_time = time_left;
        rect_fast(28, 9, 16, 5, COL_BLUE);
        draw_num(28, 9, time_left, 3,
                 time_left < 30 ? COL_RED : COL_YELLOW);
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(82, 2, 8, 5, COL_BLUE);
        draw_num(82, 2, level, 2, COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(92, 2, 20, 5, COL_BLUE);
        draw_num(92, 2, lives, 1, COL_YELLOW);
    }
    if (music_vol != hud_vol) {         /* barras = volume-guia */
        hud_vol = music_vol;
        rect_fast(82, 9, 30, 5, COL_BLUE);
        for (i = 0; i < music_vol / 2 && i < 8; i++)
            rect_fast(82 + i * 4, 13 - i / 2, 3, 1 + i / 2,
                      has_flame ? COL_GREEN : COL_RED);
    }
    if (flags != hud_flags) {
        hud_flags = flags;
        rect_fast(114, 2, 14, 12, COL_BLUE);
        if (has_flame) draw_text(114, 2, "F", COL_RED, 1);
        if (has_crown) draw_text(120, 2, "C", COL_YELLOW, 1);
        if (crown_state == 2) draw_text(114, 9, "R", COL_RED, 1);
    }
}

/* ---------------- cena (so quando a camera anda) ----------------- */
static void update_camera(void)
{
    cam_x = (hero_x - 56) & ~7;
    cam_y = (hero_y - 88) & ~15;
    if (cam_x < 0) cam_x = 0;
    if (cam_x > 896 - 128) cam_x = 896 - 128;
    if (cam_y < 0) cam_y = 0;
    if (cam_y > 448 - 176) cam_y = 448 - 176;
}

static void wrect(int x, int y, int w, int h, unsigned char c)
{
    int sx = x - cam_x, sy = y - cam_y + HUD_H;
    if (sx + w <= 0 || sx >= 128 || sy + h <= HUD_H || sy >= 192)
        return;
    if (sx < 0) { w += sx; sx = 0; }
    if (sy < HUD_H) { h -= HUD_H - sy; sy = HUD_H; }
    if (sx + w > 128) w = 128 - sx;
    if (sy + h > 192) h = 192 - sy;
    if (w > 0 && h > 0)
        rect_fast(sx, sy, w, h, c);
}

static void wsprite(int x, int y, int wb, int h,
                    const unsigned char *spr)
{
    int sx = x - cam_x, sy = y - cam_y + HUD_H;
    if (sx >= 0 && sx < 120 && sy >= HUD_H && sy + h <= 192)
        blit_sprite(sx, sy, wb, h, spr, 0);
}

static void draw_scene(void)
{
    int i, x, y;
    draw_hud(0);
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    drawn_cam_x = cam_x;
    drawn_cam_y = cam_y;
    scene_dirty = 0;
    for (i = 0; i < NSAVE; i++)
        save_on[i] = 0;
    /* estrelas (ceu) e estalactites (caverna), grade do mundo */
    for (x = (cam_x & ~63) + 24; x < cam_x + 192; x += 64) {
        wrect(x, 32 + ((x >> 3) & 31), 1, 1, COL_YELLOW);
        wrect(x + 16, 300, 2, 12, COL_RED);
    }
    /* lava nos pocos da caverna */
    for (x = 192; x < 672; x += 224)
        wrect(x, 424, 32, 8, COL_RED);
    /* templo: colunas e frontao; bandeira do pico */
    if (cam_x < 592 && cam_x + 128 > 424) {
        for (x = 424; x < 584; x += 24)
            wrect(x, 128, 4, 32, COL_YELLOW);
        wrect(440, 116, 128, 4, COL_RED);
        wrect(464, 108, 80, 4, COL_YELLOW);
    }
    wrect(848, 36, 2, 28, COL_YELLOW);
    wrect(850, 36, 10, 6, COL_RED);
    /* escadas */
    for (i = 0; i < NLADDERS; i++) {
        int lx = ladders[i][0] << 3;
        int top = ladders[i][1] << 5, bot = ladders[i][2] << 5;
        if (lx + 8 < cam_x || lx > cam_x + 128 ||
            bot < cam_y || top > cam_y + 176)
            continue;
        wrect(lx, top, 1, bot - top, COL_YELLOW);
        wrect(lx + 7, top, 1, bot - top, COL_YELLOW);
        for (y = top + 3; y < bot; y += 6)
            if (y >= cam_y && y < cam_y + 176)
                wrect(lx, y, 8, 1, COL_YELLOW);
    }
    /* plataformas e pinheiros da encosta */
    for (i = 0; i < NPLATS; i++) {
        int px = plats[i][0] << 3, py = plats[i][1] << 5;
        int pw = plats[i][2] << 4, kind = plats[i][3];
        if (px + pw < cam_x || px > cam_x + 128 ||
            py > cam_y + 176 || py + 8 < cam_y)
            continue;
        wrect(px, py, pw, 3,
              kind == 1 || kind == 4 ? COL_GREEN :
              kind == 3 ? COL_YELLOW : COL_RED);
        wrect(px, py + 3, pw, 5,
              kind == 3 ? COL_RED : COL_YELLOW);
        if (kind == 1)
            for (x = px + 10; x < px + pw - 6; x += 40) {
                wrect(x + 2, py - 4, 2, 4, COL_RED);
                wrect(x, py - 10, 6, 3, COL_GREEN);
                wrect(x + 1, py - 14, 4, 4, COL_GREEN);
            }
    }
    for (i = 0; i < NITEMS; i++)
        if (!items_taken[i])
            wsprite(items[i][0] << 3,
                    (items[i][1] << 5) - (items[i][2] ? 10 : 8),
                    items[i][2] ? 3 : 2, items[i][2] ? 10 : 8,
                    items[i][2] ? spr_chest : spr_diamond);
    if (!has_flame)
        wsprite(FLAME_X, FLAME_FEET - 10, 2, 10, spr_flame);
    if (crown_state == 0 || crown_state == 3)
        wsprite(crown_x, crown_y - 8, 2, 8, spr_crown);
}

static void draw_entities(void)
{
    int i, slot = 3, sx, sy;
    for (i = 0; i < 6 && slot < NSAVE; i++) {
        int eh = enemy_def[i][4] == 1 ? 8 : 6;
        sx = enemy_x[i] - cam_x;
        sy = (enemy_def[i][1] << 5) - eh - cam_y + HUD_H;
        if (sx < 0 || sx > 116 || sy < HUD_H || sy > 184)
            continue;
        save_under(slot++, sx - 1 < 0 ? 0 : sx - 1, sy, 8);
        blit_sprite(sx, sy, enemy_def[i][4] == 1 ? 2 : 3, eh,
                    enemy_def[i][4] == 1 ? spr_spider : spr_scorpion,
                    enemy_dir[i] < 0 ||
                    (enemy_def[i][4] == 1 && ((frame_no >> 2) & 1)));
    }
    for (i = 0; i < 2; i++) {
        sx = bat_x[i] - cam_x;
        sy = bat_y[i] - cam_y + HUD_H;
        if (sx < 0 || sx > 116 || sy < HUD_H || sy > 176)
            continue;
        save_under(1 + i, sx - 1 < 0 ? 0 : sx - 1, sy, 8);
        blit_sprite(sx, sy, 3, 8,
                    spr_bat1,
                    bat_dir[i] < 0 || ((frame_no >> 2) & 1));
        if (bat_stealing[i])
            blit_sprite(sx + 2, sy + 8, 2, 8, spr_crown, 0);
    }
    if (invuln > 0 && ((frame_no >> 2) & 1))
        return;
    sx = hero_x - cam_x;
    sy = hero_y - cam_y + HUD_H;
    if (sx < 0) sx = 0;
    if (sx > 120) sx = 120;
    if (sy < HUD_H) sy = HUD_H;
    if (sy > 192 - HERO_H) sy = 192 - HERO_H;
    save_under(0, sx - 1 < 0 ? 0 : sx - 1, sy, HERO_H);
    blit_sprite(sx, sy, 2, HERO_H,
                spr_hero_run1,
                hero_state || (run_anim && ((frame_no >> 2) & 1))
                    ? ((frame_no >> 3) & 1) : facing < 0);
    if (has_crown)
        blit_sprite(sx, sy - 7 < HUD_H ? HUD_H : sy - 7,
                    2, 8, spr_crown, 0);
    else if (has_flame && sx >= 8 && sx <= 112)
        blit_sprite(sx + (facing > 0 ? -8 : 8), sy + 2,
                    2, 10, spr_flame, 0);
}

/* ---------------- musica-guia da chama --------------------------- */
/* Melodia original no canal B (periodos/2); o VOLUME e a bussola:
 * 2 longe, 15 encostando na chama. Com a chama, cheia e aguda. */
static const unsigned char melody[16] = {
    191,170,151,143,151,170,191,227,191,170,151,143,127,143,151,0
};
static unsigned char melody_pos, melody_timer;

static void music_tick(void)
{
    if (has_flame) {
        flame_dist = 0;
        music_vol = 13;
    } else {
        int dx = hero_x - FLAME_X, dy = hero_y + HERO_H - FLAME_FEET;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        flame_dist = dx + dy;
        music_vol = 15 - flame_dist / 56;
        if (music_vol < 2) music_vol = 2;
    }
    if (++melody_timer >= 8) {
        int period;
        melody_timer = 0;
        period = melody[melody_pos] << 1;
        melody_pos = (melody_pos + 1) & 15;
        if (period && has_flame)
            period = period * 3 / 4;
        ay_tone(1, period, period ? music_vol : 0);
    }
}

/* ---------------- logica ---------------- */
/* devolve 0 normal, 1 morreu, 2 coroou-se no pico */
static int update_hero(int input, int jump_edge)
{
    int cx = hero_x + 4, feet = hero_y + HERO_H;
    int lad = ladder_at(cx, feet);
    run_anim = 0;
    if (hero_state == 1) {              /* escada/cipo */
        if (input & MOVE_UP) hero_y -= 2;
        if (input & MOVE_DOWN) hero_y += 2;
        feet = hero_y + HERO_H;
        if (lad >= 0) {
            if (feet < (ladders[lad][1] << 5))
                hero_y = (ladders[lad][1] << 5) - HERO_H;
            if (feet > (ladders[lad][2] << 5))
                hero_y = (ladders[lad][2] << 5) - HERO_H;
            feet = hero_y + HERO_H;
        }
        if (jump_edge && (input & MOVE_FIRE)) {
            hero_state = 0;
            grounded = 0;
            hero_vy = -5;
            air_vx = (input & MOVE_RIGHT) ? 3 :
                     (input & MOVE_LEFT) ? -3 : 0;
            peak_feet = feet;
            jumps_count++;
            sfx_start(1);
        } else if (input & (MOVE_LEFT | MOVE_RIGHT)) {
            int dir = (input & MOVE_RIGHT) ? 2 : -2;
            if (landing_top(cx + dir * 3, feet, feet) == feet) {
                hero_state = 0;
                grounded = 1;
                hero_x += dir;
                facing = dir > 0 ? 1 : -1;
            }
        }
        return 0;
    }
    if ((input & (MOVE_UP | MOVE_DOWN)) && grounded && lad >= 0 &&
        !(input & MOVE_FIRE) &&
        !((input & MOVE_DOWN) && feet >= (ladders[lad][2] << 5)) &&
        !((input & MOVE_UP) && feet <= (ladders[lad][1] << 5))) {
        hero_state = 1;
        hero_x = ladders[lad][0] << 3;
        grounded = 0;
        return 0;
    }
    if ((input & MOVE_UP) && !grounded && lad >= 0) {
        hero_state = 1;
        hero_x = ladders[lad][0] << 3;
        return 0;
    }
    {
        int vx = 0;
        if (input & MOVE_LEFT) { vx = -2; facing = -1; }
        if (input & MOVE_RIGHT) { vx = 2; facing = 1; }
        if (!grounded && vx == 0)
            vx = air_vx;
        if (vx && grounded)
            run_anim = 1;
        hero_x += vx;
        if (hero_x < 0) hero_x = 0;
        if (hero_x > 896 - 8) hero_x = 896 - 8;
    }
    cx = hero_x + 4;
    if (jump_edge && grounded) {
        grounded = 0;
        hero_vy = -6;
        air_vx = (input & MOVE_RIGHT) ? 2 :
                 (input & MOVE_LEFT) ? -2 : 0;
        peak_feet = feet;
        jumps_count++;
        sfx_start(1);
    }
    if (!grounded) {
        int sup;
        hero_y += hero_vy;
        if ((frame_no & 1) == 0 && hero_vy < 6)
            hero_vy++;
        feet = hero_y + HERO_H;
        if (feet < peak_feet)
            peak_feet = feet;
        if (hero_vy >= 0) {
            sup = landing_top(cx, feet - hero_vy, feet);
            if (sup >= 0) {
                hero_y = sup - HERO_H;
                feet = sup;
                grounded = 1;
                hero_vy = 0;
                air_vx = 0;
                if (feet - peak_feet > 80) {
                    sfx_start(3);
                    return 1;           /* queda alta mata */
                }
            } else if (feet > 432)
                return 1;               /* poco de lava */
        }
    } else if (landing_top(cx, feet, feet) != feet) {
        grounded = 0;
        hero_vy = 1;
        air_vx = 0;
        peak_feet = feet;
    }
    feet = hero_y + HERO_H;
    cx = hero_x + 4;
    if (!has_flame && cx > FLAME_X - 4 && cx < FLAME_X + 12 &&
        feet > FLAME_FEET - 16 && feet <= FLAME_FEET + 4) {
        has_flame = 1;
        add_score(1000);
        sfx_start(7);
        scene_dirty = 1;
    }
    if ((crown_state == 0 || crown_state == 3) && has_flame &&
        cx > crown_x - 4 && cx < crown_x + 12 &&
        feet > crown_y - 16 && feet <= crown_y + 4) {
        crown_state = 1;
        has_crown = 1;
        crown_cooldown = 150;
        add_score(1000);
        sfx_start(8);
        scene_dirty = 1;
    }
    if (has_crown && cx >= 832 && feet == 64)
        return 2;                       /* coroacao no pico */
    {
        int i;
        for (i = 0; i < NITEMS; i++) {
            int ix = items[i][0] << 3, iy = items[i][1] << 5;
            if (!items_taken[i] &&
                cx > ix - 4 && cx < ix + 16 &&
                feet > iy - 18 && feet <= iy + 4) {
                items_taken[i] = 1;
                treasures_found++;
                add_score(items[i][2] ? 1500 : 500);
                sfx_start(items[i][2] ? 8 : 2);
                scene_dirty = 1;
            }
        }
        if (invuln <= 0)
            for (i = 0; i < 6; i++) {
                int ey = enemy_def[i][1] << 5;
                int eh = enemy_def[i][4] == 1 ? 8 : 6;
                if (hero_x + 7 > enemy_x[i] + 1 &&
                    enemy_x[i] + 10 > hero_x + 1 &&
                    feet > ey - eh && ey > hero_y + 2)
                    return 1;           /* aranha/escorpiao */
            }
    }
    return 0;
}

static void update_world(void)
{
    int i;
    for (i = 0; i < 6; i++) {
        if (!(enemy_def[i][4] == 2 || level >= 2 ||
              (frame_no & 3) != 3))
            continue;
        enemy_x[i] += enemy_dir[i];
        if (enemy_x[i] < (enemy_def[i][2] << 3)) {
            enemy_x[i] = enemy_def[i][2] << 3;
            enemy_dir[i] = 1;
        }
        if (enemy_x[i] > (enemy_def[i][3] << 3)) {
            enemy_x[i] = enemy_def[i][3] << 3;
            enemy_dir[i] = -1;
        }
    }
    for (i = 0; i < 2; i++) {
        if (bat_stealing[i]) {          /* voa ao ninho e larga */
            if (bat_x[i] < NEST_X) { bat_x[i] += 2; bat_dir[i] = 1; }
            else if (bat_x[i] > NEST_X) {
                bat_x[i] -= 2; bat_dir[i] = -1;
            }
            if (bat_y[i] < NEST_FEET - 24) bat_y[i] += 2;
            else if (bat_y[i] > NEST_FEET - 24) bat_y[i] -= 2;
            if (bat_x[i] >= NEST_X - 2 && bat_x[i] <= NEST_X + 2 &&
                bat_y[i] >= NEST_FEET - 26 &&
                bat_y[i] <= NEST_FEET - 22) {
                bat_stealing[i] = 0;
                crown_state = 3;
                crown_x = NEST_X;
                crown_y = NEST_FEET;
                scene_dirty = 1;
                sfx_start(5);
            }
        } else {
            bat_x[i] += bat_dir[i] * (level >= 3 ? 2 : 1);
            if (bat_x[i] < (i ? 180 : 560)) {
                bat_x[i] = i ? 180 : 560; bat_dir[i] = 1;
            }
            if (bat_x[i] > (i ? 780 : 850)) {
                bat_x[i] = i ? 780 : 850; bat_dir[i] = -1;
            }
            /* mergulho periodico ate a altura do heroi */
            bat_y[i] = (i ? 356 : 84) +
                       (((frame_no + i * 16) >> 3) & 7) * 6;
            if (has_crown && crown_cooldown <= 0 &&
                hero_x + 8 > bat_x[i] && bat_x[i] + 12 > hero_x &&
                hero_y + HERO_H > bat_y[i] &&
                bat_y[i] + 8 > hero_y) {
                has_crown = 0;          /* morcego roubou a coroa */
                crown_state = 2;
                bat_stealing[i] = 1;
                sfx_start(4);
                scene_dirty = 1;
            }
        }
    }
    if (crown_cooldown > 0)
        crown_cooldown--;
}

static void wait_sfx(int frames)
{
    int i;
    for (i = 0; i < frames; i++) {
        erase_entities();
        draw_entities();
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static void place_hero_start(void)
{
    hero_x = 24;
    hero_y = 288 - HERO_H;
    facing = 1;
    hero_vy = 0;
    air_vx = 0;
    grounded = 1;
    hero_state = 0;
    peak_feet = 288;
    time_left = 240 - (level - 1) * 20;
    if (time_left < 150)
        time_left = 150;
}

static void start_level(int keep_score)
{
    if (!keep_score) {
        score = 0;
        lives = 3;
        level = 1;
        treasures_found = 0;
        crowned_count = 0;
    }
    has_flame = 0;
    has_crown = 0;
    crown_state = 0;
    crown_x = 528;
    crown_y = 128;
    crown_cooldown = 0;
    memset(items_taken, 0, 19);
    invuln = 0;
    melody_pos = 0;
    melody_timer = 0;
    place_hero_start();
    reset_enemies();
    update_camera();
    music_tick();
    draw_hud(1);
    draw_scene();
}

static int play_game(void)
{
    int prev_input = 0xFFFF, sec_frames = 0;
    unsigned int last_ticks = ticks;
    jumps_count = 0;
    deaths_count = 0;
    start_level(0);
    while (lives > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        erase_entities();
        for (step = 0; step < dt && result == 0; step++) {
            int jump_edge = step == 0 &&
                ((input & (MOVE_UP | MOVE_FIRE)) &&
                 !(prev_input & (MOVE_UP | MOVE_FIRE)));
            result = update_hero(input, jump_edge);
            update_world();
            if (invuln > 0)
                invuln--;
        }
        prev_input = input;
        if (result == 0 && ++sec_frames >= 30) {
            sec_frames = 0;
            if (--time_left <= 0) {
                time_left = 0;
                result = 1;             /* o tempo acabou */
            }
        }
        if (result == 2) {              /* coroou-se: novo nivel */
            crowned_count++;
            level++;
            add_score(2000 + time_left * 10);
            if (lives < 5)
                lives++;
            update_camera();
            draw_scene();
            draw_entities();
            sfx_start(7);
            wait_sfx(64);
            start_level(1);
            prev_input = 0xFFFF;
            last_ticks = ticks;
            sec_frames = 0;
            continue;
        }
        if (result == 1) {              /* morreu / tempo acabou */
            int stealing = crown_state == 2;
            lives--;
            deaths_count++;
            draw_hud(0);
            sfx_start(4);
            wait_sfx(36);
            if (lives <= 0)
                return 0;
            place_hero_start();         /* renasce na base */
            invuln = 90;
            if (!stealing) {            /* coroa volta ao templo */
                has_crown = 0;
                crown_state = 0;
                crown_x = 528;
                crown_y = 128;
            }
            reset_enemies();
            if (stealing)
                bat_stealing[0] = 1;
            update_camera();
            draw_scene();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            sec_frames = 0;
            continue;
        }
        update_camera();
        if (scene_dirty || cam_x != drawn_cam_x ||
            cam_y != drawn_cam_y)
            draw_scene();
        draw_entities();
        music_tick();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    return 0;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    score = 0; lives = 3; level = 1; time_left = 240;
    has_flame = 1; has_crown = 1; crown_state = 1;
    crown_x = 528; crown_y = 128;
    memset(items_taken, 0, 19); treasures_found = 0;
    hero_x = 800; hero_y = 64 - HERO_H; facing = 1;
    grounded = 1; hero_state = 0; invuln = 0; run_anim = 1;
    reset_enemies();
    update_camera();
    music_tick();
    draw_hud(1);
    draw_scene();
    rect_fast(6, 18, 116, 44, COL_BLUE);
    draw_text_c(22, "MOUNTAIN", COL_YELLOW, 2);
    draw_text_c(38, "KING", COL_YELLOW, 2);
    draw_text_c(50, "MC-1000", COL_GREEN, 1);
    draw_entities();
    rect_fast(0, 122, 128, 34, COL_BLUE);
    draw_text_c(126, "ACHE A CHAMA PELA MUSICA", COL_YELLOW, 1);
    draw_text_c(150, "MARCELO COELHO SILVA", COL_YELLOW, 1);
}

static void wait_fire(int blink)
{
    int input, prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return;
        }
        prev = input;
        frame_wait();
        frame_no++;
        if (blink && (frame_no & 15) == 0) {
            rect_fast(8, 182, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(183, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    rect_fast(14, 52, 100, 84, COL_YELLOW);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 86, "PONTOS", COL_GREEN, 1);
    draw_num(58, 86, score, 5, COL_YELLOW);
    draw_text(30, 116, "RECORDE", COL_GREEN, 1);
    draw_num(62, 116, hi_score, 5, COL_YELLOW);
    wait_fire(0);
}

static void gaming_mode_init(void)
{
    int i;
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    for (i = 0; i < 256; i++)
        page[i] = 0xFF;
    page[4] = page[5] = 0x01;
    page[6] = 0;
    *(volatile unsigned int *)(page + 9) = 0x010B;
    for (i = 0; i < 16; i++)
        page[0x0B + i] = 0;
    page[0x20] = 0xC9;
    page[0x23] = page[0x24] = 0;
    page[0x30] = 0xC9;
    page[0x39] = page[0x42] = page[0x4B] = page[0x5E] = 0;
    *(volatile unsigned int *)(page + 0x63) = 0x8000;
    *(volatile unsigned int *)(page + 0x65) = 0x8200;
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
        draw_title();
        wait_fire(1);
        play_game();
        ay_tone(1, 0, 0);
        sound_off();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

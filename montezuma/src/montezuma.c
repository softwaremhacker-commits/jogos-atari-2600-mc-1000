/*
 * MONTEZUMA'S REVENGE MC-1000 - conversao homebrew p/ CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do explorador na piramide: 16
 * salas interligadas em grade 4x4 (saidas laterais e pocos
 * verticais com escada), correr, pular, subir escadas e cordas,
 * queda alta mortal, chaves coloridas que abrem portas da mesma
 * cor, tocha para as salas escuras, tesouros, espada que mata
 * inimigo, amuleto que protege, caveiras/aranhas/cobras em
 * patrulha e armadilhas (fogo, espinhos, esteiras, plataforma
 * que some). Pegar o idolo na sala mais funda sobe de nivel, com
 * mais escuridao e inimigos mais rapidos. Nenhum codigo, grafico
 * ou som do cartucho original foi copiado; desenhos, piramide e
 * sons sao originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall! MC-1000): modo de jogo do MC-1000 (fita -subtype=
 * gaming/TLOAD, pagina 0x0100 reinicializada, placar espelhado,
 * IRQ da ROM nao encadeada), MC6847 em CG6, desenho incremental
 * com save-under, matriz direta pelo AY-3-8910 (reg7 reescrito a
 * cada varredura), modo de entrada escolhido por quem comeca
 * (fogo = joystick, M/espaco = teclado; Q e o "baixo" do
 * joystick 1) e IRQ propria de 368 Hz com dt compensado.
 *
 * Video CG6 (128x192, 4 cores, CSS=0: verde/amarelo/azul/
 * vermelho), porta 0x80 = 0x98, VRAM em 0x8000. CG6 e o modo
 * certo aqui, e nao o RG6/HGR (256x192, 2 cores): a mecanica
 * central e codificada por cor - chave amarela abre porta
 * amarela, azul a azul, vermelha a vermelha - e a tocha contra
 * a escuridao pede contraste de cor; em 2 cores chave e porta
 * ficariam indistinguiveis e o jogo perderia a regra principal.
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
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}},
    {'J', {7,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'Z', {7,1,2,4,7}},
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

/* ---------------- sprites originais ---------------- */
static const unsigned char spr_hero_run1[] = { 0x3F,0x15,0xFC,0x54,0xFF,0x55,0xFF,0x55,0x3F,0x15,0xFC,0x54,0x0F,0x06,0xF0,0x90,0x0F,0x05,0xF0,0x50,0x3F,0x3F,0xFC,0xFC,0xFF,0xFD,0xFF,0x7F,0x3F,0x3F,0xFC,0xFC,0x3F,0x00,0xFC,0x00,0x3C,0x00,0x3C,0x00,0x3C,0x00,0x0F,0x00,0xF0,0x00,0x03,0x00,0xF0,0xF0,0x03,0x03,0xFC,0xFC,0x03,0x03 }; /* 8x14 wb=2 */
static const unsigned char spr_hero_run2[] = { 0x3F,0x15,0xFC,0x54,0xFF,0x55,0xFF,0x55,0x3F,0x15,0xFC,0x54,0x0F,0x06,0xF0,0x90,0x0F,0x05,0xF0,0x50,0x3F,0x3F,0xFC,0xFC,0xFF,0xFD,0xFF,0x7F,0x3F,0x3F,0xFC,0xFC,0x3F,0x00,0xFC,0x00,0x0F,0x00,0xF0,0x00,0x03,0x00,0xC0,0x00,0x0F,0x00,0x3C,0x00,0x3C,0x3C,0x0F,0x0F,0xF0,0xF0,0x03,0x03 }; /* 8x14 wb=2 */
static const unsigned char spr_skull[] = { 0x3F,0x15,0xFC,0x54,0xFF,0x55,0xFF,0x55,0xFF,0x65,0xFF,0x59,0xFF,0x55,0xFF,0x55,0x3F,0x1A,0xFC,0xA4,0x3F,0x15,0xFC,0x54,0x33,0x11,0x30,0x10,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_spider1[] = { 0xC3,0x00,0xC3,0x00,0x33,0x00,0xCC,0x00,0x0F,0x0F,0xF0,0xF0,0x3F,0x3E,0xFC,0xBC,0x3F,0x3F,0xFC,0xFC,0xCF,0x0F,0xF3,0xF0,0xC3,0x03,0xC3,0xC0,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_snake[] = { 0x00,0x00,0x00,0x00,0x0F,0x05,0x00,0x00,0x00,0x00,0x3F,0x19,0x0F,0x00,0x00,0x00,0x3C,0x14,0x3F,0x00,0xFF,0x00,0xF0,0x00,0xFF,0x04,0xFF,0x10,0xFC,0x40,0xFF,0x00,0xFF,0x00,0xF0,0x00 }; /* 12x6 wb=3 */
static const unsigned char spr_key_y[] = { 0x0F,0x05,0xF0,0x50,0x30,0x10,0x0C,0x04,0x30,0x10,0x0C,0x04,0x0F,0x05,0xF0,0x50,0x03,0x01,0xC0,0x40,0x03,0x01,0x00,0x00,0x03,0x01,0xF0,0x50,0x03,0x01,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_key_b[] = { 0x0F,0x0A,0xF0,0xA0,0x30,0x20,0x0C,0x08,0x30,0x20,0x0C,0x08,0x0F,0x0A,0xF0,0xA0,0x03,0x02,0xC0,0x80,0x03,0x02,0x00,0x00,0x03,0x02,0xF0,0xA0,0x03,0x02,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_key_r[] = { 0x0F,0x0F,0xF0,0xF0,0x30,0x30,0x0C,0x0C,0x30,0x30,0x0C,0x0C,0x0F,0x0F,0xF0,0xF0,0x03,0x03,0xC0,0xC0,0x03,0x03,0x00,0x00,0x03,0x03,0xF0,0xF0,0x03,0x03,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_torch[] = { 0x03,0x03,0xC0,0xC0,0x0F,0x0D,0xF0,0x70,0x0F,0x0D,0xF0,0x70,0x03,0x03,0xC0,0xC0,0x03,0x00,0xC0,0x00,0x03,0x00,0xC0,0x00,0x03,0x00,0xC0,0x00,0x03,0x00,0xC0,0x00,0x0F,0x00,0xF0,0x00,0x00,0x00,0x00,0x00 }; /* 8x10 wb=2 */
static const unsigned char spr_sword[] = { 0x00,0x00,0x03,0x01,0x00,0x00,0x0F,0x05,0x00,0x00,0x3C,0x14,0x00,0x00,0xF0,0x50,0x03,0x01,0xC0,0x40,0x0F,0x05,0x00,0x00,0x3F,0x35,0x00,0x00,0xFC,0xFC,0x00,0x00,0xFC,0x3C,0x00,0x00,0xF0,0x00,0x00,0x00 }; /* 8x10 wb=2 */
static const unsigned char spr_amulet[] = { 0x0F,0x00,0xF0,0x00,0x30,0x00,0x0C,0x00,0xC3,0x01,0xC3,0x40,0xCF,0x07,0xF3,0xD0,0xCF,0x07,0xF3,0xD0,0xC3,0x01,0xC3,0x40,0x30,0x00,0x0C,0x00,0x0F,0x00,0xF0,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_gem[] = { 0x0F,0x00,0xF0,0x00,0x3F,0x01,0xFC,0x40,0xFF,0x05,0xFF,0x50,0x3F,0x01,0xFC,0x40,0x0F,0x00,0xF0,0x00,0x03,0x00,0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_gold[] = { 0x00,0x00,0x00,0x00,0x3F,0x15,0xFC,0x54,0xFF,0x55,0xFF,0x55,0xFF,0x5F,0xFF,0xF5,0xFF,0x55,0xFF,0x55,0x3F,0x15,0xFC,0x54,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_idol[] = { 0x03,0x01,0xFF,0x55,0xC0,0x40,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x0F,0x06,0xFF,0x55,0xF0,0x90,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x03,0x01,0xFF,0xFF,0xC0,0x40,0x3F,0x01,0xFF,0x55,0xFC,0x40,0x3F,0x01,0xFF,0x00,0xFC,0x40,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x0F,0x05,0x00,0x00,0xF0,0x50,0x0F,0x05,0x00,0x00,0xF0,0x50,0x3F,0x15,0xFF,0x55,0xFC,0x54,0xFF,0x00,0xFF,0x00,0xFF,0x00 }; /* 12x12 wb=3 */
static const unsigned char spr_flame1[] = { 0x03,0x03,0xC0,0xC0,0x0F,0x0D,0xF0,0x70,0x0F,0x0D,0xF0,0x70,0x3F,0x35,0xFC,0x5C,0x3F,0x35,0xFC,0x5C,0xFF,0xD7,0xFF,0xD7,0xFF,0xD5,0xFF,0x57,0xFF,0xF5,0xFF,0x5F,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00 }; /* 8x10 wb=2 */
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
    case 6:                                             /* fogo */
        ay_noise(8, 12);
        period = 400;
        break;
    case 8: period = 143 - (elapsed / 6) * 24; break;   /* chave */
    default: period = 255 - (elapsed / 12) * 40; break; /* nivel */
    }
    ay_tone(0, period, 11);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int hero_x, hero_y;
int room_no;
unsigned int score;
int lives;
int level;
int keys_mask;                  /* bit0 amarela bit1 azul bit2 vermelha */
int has_torch, has_sword, has_amulet;
int doors_open;                 /* bit por sala */
int treasures_found;
int hero_state;                 /* 0 chao/ar 1 escada 2 corda */
int jumps_count;
int deaths_count;
int dark_room;                  /* 1 = sala escura sem tocha agora */
int enemy0_x, enemy1_x;
int enemy_alive;                /* quantos inimigos vivos na sala */
int invuln;

static unsigned int hi_score;
static signed char facing, hero_vy, air_vx;
static unsigned char grounded;
static int peak_feet;
static int frame_no, drawn_doors;
static signed char drawn_room;
static unsigned char drawn_dark;
static int items_taken;         /* bit por sala */
static unsigned char run_anim;
static int enemy_x[2], enemy_top[2];
static signed char enemy_dir[2];
static unsigned char enemy_type[2], enemy_min[2], enemy_max[2],
                     enemy_on[2];
static unsigned char vanish_on, vanish_phase;
/* sala atual em cache (setup_room copia com memcpy) */
struct RoomDef;
static unsigned char cur_hatch, cur_ladder_x;

/* ---------------- a piramide: 16 salas em grade 4x4 -------------- */
/* plataformas de um sentido (pula por baixo, pousa por cima) nos
 * pes 64/108/152: mascara de 4 segmentos de 32 px por nivel.
 * Chao nos pes 188. Escada na coluna: x = 24/88/40/104. */
static const unsigned char lvl_top[3] = { 64, 108, 152 };
static const unsigned char ladder_col_x[4] = { 24, 88, 40, 104 };
/* Uma linha por sala: plataformas, item (1 chave amarela 2 azul
 * 3 vermelha 4 tocha 5 espada 6 amuleto 7 gema 8 idolo 9 ouro),
 * inimigo (1 caveira 2 aranha 3 cobra), armadilha (1 fogo
 * 2 espinhos 3 esteira 4 plataforma que some), porta da direita
 * (cor COL_*), escura, corda (x) e poco vertical p/ cima.
 * Topos: 0/1/2 = plataforma 64/108/152, 3 = chao. */
struct RoomDef {
    unsigned char plat[3], item, item_x, item_top, enemy, enemy_top, enemy_x,
                  trap, trap_x, door, dark, rope, shaft;
};
static const struct RoomDef rooms[16] = {
    {{0x3,0x5,0x3},0,0,3,   0,3,56, 0,0,  0,0,0,0},
    {{0xC,0xA,0xC},1,8,3,   3,3,56, 0,0,  0,0,0,0},
    {{0x6,0xB,0x6},7,100,0, 2,1,8, 0,0,  1,0,0,0},
    {{0xC,0xD,0x9},9,104,0, 1,3,56, 2,56, 0,0,0,0},
    {{0x7,0x5,0x7},7,56,2,  1,2,8, 0,0,  0,0,0,1},
    {{0xE,0xA,0xE},4,8,3,   3,3,56, 3,32, 0,0,0,0},
    {{0x6,0xF,0x6},7,16,3,  2,0,40, 1,72, 0,0,0,1},
    {{0xD,0x9,0xD},5,20,3,  1,3,56, 4,32, 0,0,0,0},
    {{0x3,0x7,0x5},7,96,3,  3,2,64, 0,0,  0,0,0,0},
    {{0xC,0xE,0xA},2,8,3,   2,1,96, 0,0,  0,1,24,1},
    {{0x6,0xB,0xE},7,16,0,  1,3,64, 2,80, 2,1,0,0},
    {{0xC,0xD,0xC},6,20,3,  3,3,56, 4,64, 0,1,0,1},
    {{0x7,0x5,0x3},9,72,1,  1,3,16, 1,56, 0,0,0,1},
    {{0xE,0xA,0xC},3,8,3,   2,2,96, 0,0,  0,1,24,0},
    {{0x6,0xF,0x6},7,16,2,  3,3,56, 3,64, 3,0,0,1},
    {{0xC,0x9,0xD},8,40,3,  1,3,56, 2,80, 0,1,0,0}
};
static struct RoomDef cur;
#define cur_plat cur.plat
#define cur_item cur.item
#define cur_item_x cur.item_x
#define cur_item_top cur.item_top
#define cur_trap cur.trap
#define cur_trap_x cur.trap_x
#define cur_door cur.door
#define cur_dark cur.dark
#define cur_rope cur.rope
#define cur_shaft cur.shaft

#define top_of(i) ((i) < 3 ? lvl_top[i] : GROUND)

static int is_dark(void)
{
    int row = room_no >> 2;
    return !has_torch && (cur_dark || (level >= 2 && row >= 2) ||
                          (level >= 3 && row >= 1));
}

static void add_score(int points)
{
    score = (unsigned int)((int)score + points);
    if (score > 60000U)
        score = 60000U;
}

/* ---------------- apoio: plataformas de um sentido --------------- */
/* menor topo de plataforma entre feet_prev e feet_new (pouso);
 * plataformas de um sentido, chao com buracos do poco e do fogo */
static int landing_top(int cx, int feet_prev, int feet_new)
{
    int lvl, best = -1, seg = cx >> 5;
    for (lvl = 0; lvl < 3; lvl++) {
        int top = lvl_top[lvl];
        if (top >= feet_prev - 1 && top <= feet_new && seg >= 0 &&
            seg < 4 && (cur_plat[lvl] & (1 << seg)) &&
            !(cur_trap == 4 && lvl == 1 && vanish_on == 0 &&
              seg == (cur_trap_x >> 5)))
            if (best < 0 || top < best)
                best = top;
    }
    if (GROUND >= feet_prev - 1 && GROUND <= feet_new &&
        !(cur_trap == 1 && cx >= cur_trap_x &&
          cx < cur_trap_x + 24))
        if (best < 0 || GROUND < best)
            best = GROUND;
    return best;
}

#define NSAVE 3
static unsigned char buf_enemy0[32], buf_enemy1[32], buf_hero[56];
static unsigned char *save_buf[NSAVE] = {
    buf_enemy0, buf_enemy1, buf_hero
};
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_on[NSAVE];

/* ---------------- HUD ---------------- */
static int hud_score;
static signed char hud_lives, hud_level, hud_room, hud_keys, hud_items;

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static void hud_num(int x, int y, int value, signed char *cache)
{
    if (value == *cache)
        return;
    *cache = (signed char)value;
    rect_fast(x, y, 8, 5, COL_BLUE);
    draw_num(x, y, value, 2, COL_YELLOW);
}

static void draw_hud(int force)
{
    int i, items = (has_torch ? 1 : 0) | (has_sword ? 2 : 0) |
                   (has_amulet ? 4 : 0);
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_YELLOW);
        {
            static const char *labels[4] = {
                "PONTOS", "VIDAS", "NIVEL", "SALA"
            };
            static const unsigned char lx[4] = {2, 2, 58, 58};
            static const unsigned char ly[4] = {2, 9, 2, 9};
            for (i = 0; i < 4; i++)
                draw_text(lx[i], ly[i], labels[i], COL_GREEN, 1);
        }
        hud_score = -1;
        hud_lives = hud_level = hud_room = hud_keys = hud_items = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 20, 5, COL_BLUE);
        draw_num(28, 2, score, 5, COL_YELLOW);
        mirror_score();
    }
    if (lives != hud_lives) {
        hud_lives = (signed char)lives;
        rect_fast(28, 9, 26, 5, COL_BLUE);
        for (i = 0; i < lives && i < 5; i++) {
            rect_fast(28 + i * 6, 9, 4, 2, COL_YELLOW);
            rect_fast(28 + i * 6, 11, 4, 3, COL_RED);
        }
    }
    hud_num(80, 2, level, &hud_level);
    hud_num(80, 9, room_no + 1, &hud_room);
    if (keys_mask != hud_keys) {
        hud_keys = (signed char)keys_mask;
        rect_fast(92, 9, 20, 5, COL_BLUE);
        for (i = 0; i < 3; i++)
            if (keys_mask & (1 << i))
                rect_fast(92 + i * 7, 9, 5, 5, (unsigned char)(i + 1));
    }
    if (items != hud_items) {
        hud_items = (signed char)items;
        rect_fast(114, 2, 14, 12, COL_BLUE);
        for (i = 0; i < 3; i++)
            if (items & (1 << i))
                draw_text(114 + (i == 1 ? 5 : 0), i == 2 ? 9 : 2,
                          i == 0 ? "T" : i == 1 ? "E" : "A",
                          (unsigned char)(3 - i), 1);
    }
}

/* ---------------- cena da sala (so na transicao) ----------------- */
static const unsigned char *item_spr[10] = {
    0, spr_key_y, spr_key_b, spr_key_r, spr_torch, spr_sword,
    spr_amulet, spr_gem, spr_idol, spr_gold
};
static const unsigned char item_h[10] =
    {0, 8, 8, 8, 10, 10, 8, 8, 12, 8};

static void draw_item(void)
{
    int top = top_of(cur_item_top);
    if (!cur_item || (items_taken & (1 << room_no)))
        return;
    if (dark_room) {                    /* so um brilho no escuro */
        plot(cur_item_x + 3, top - 5, COL_YELLOW);
        plot(cur_item_x + 4, top - 5, COL_YELLOW);
        return;
    }
    blit_sprite(cur_item_x, top - item_h[cur_item],
                cur_item == 8 ? 3 : 2, item_h[cur_item],
                item_spr[cur_item], 0);
}

static void draw_door(void)
{
    int y;
    if (!cur_door || dark_room)
        return;
    if (doors_open & (1 << room_no)) {
        rect_fast(116, 64, 12, GROUND - 64, COL_BLUE);
        rect_fast(124, 64, 4, GROUND - 64,
                  (unsigned char)cur_door);
        rect_fast(116, 64, 12, 3, COL_YELLOW);
        return;
    }
    rect_fast(116, 64, 12, GROUND - 64,
              (unsigned char)cur_door);
    for (y = 72; y < GROUND; y += 16)
        rect_fast(116, y, 12, 2, COL_BLUE);
    rect_fast(119, 64, 2, GROUND - 64, COL_BLUE);
    rect_fast(121, 122, 4, 6, COL_YELLOW);      /* fechadura */
    rect_fast(122, 124, 2, 2, COL_BLUE);
    rect_fast(116, 64, 12, 3, COL_YELLOW);
}

static void draw_vanish_segment(void)
{
    int x = cur_trap_x, px;
    if (dark_room)
        return;
    rect_fast(x, 108, 32, 6, vanish_on ? COL_YELLOW : COL_BLUE);
    for (px = x + 2; px < x + 32; px += 8)
        rect_fast(px, vanish_on ? 108 : 110, 4, vanish_on ? 6 : 1,
                  COL_GREEN);
}

static void draw_fire(void)
{
    int x = cur_trap_x, i;
    if (dark_room)
        return;
    for (i = 0; i < 3; i++)
        blit_sprite(x + i * 8, GROUND - 10, 2, 10, spr_flame1,
                    ((frame_no >> 3) + i) & 1);
    rect_fast(x, GROUND - 2, 24, 2, COL_RED);
}

static void draw_scene(void)
{
    int x, y, lvl, seg;
    dark_room = is_dark();
    draw_hud(1);
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    drawn_room = room_no;
    drawn_dark = dark_room;
    drawn_doors = doors_open;
    save_on[0] = save_on[1] = save_on[2] = 0;
    if (dark_room) {    /* sem tocha: so o brilho do item e olhos */
        draw_item();
        return;
    }
    /* tijolos da piramide */
    for (y = 28; y < GROUND; y += 16)
        rect_fast(0, y, 128, 1, COL_RED);
    /* plataformas */
    for (lvl = 0; lvl < 3; lvl++)
        for (seg = 0; seg < 4; seg++)
            if (cur_plat[lvl] & (1 << seg)) {
                rect_fast(seg * 32, lvl_top[lvl], 32, 4, COL_YELLOW);
                rect_fast(seg * 32, lvl_top[lvl] + 4, 32, 2, COL_RED);
            }
    if (cur_trap == 4)
        draw_vanish_segment();
    /* chao (buraco so o do fogo; poco vertical e pela escada) */
    rect_fast(0, GROUND, 128, 4, COL_YELLOW);
    if (cur_trap == 1)
        rect_fast(cur_trap_x, GROUND, 24, 4, COL_BLUE);
    if (cur_trap == 3) {              /* esteira */
        rect_fast(cur_trap_x, GROUND, 32, 4, COL_GREEN);
        for (x = cur_trap_x + 2; x < cur_trap_x + 32; x += 8)
            rect_fast(x, GROUND + 1, 3, 2, COL_YELLOW);
    }
    if (cur_trap == 1)
        draw_fire();
    if (cur_trap == 2) {              /* espinhos */
        rect_fast(cur_trap_x, GROUND - 3, 24, 3, COL_RED);
        for (x = cur_trap_x + 1; x < cur_trap_x + 24; x += 4)
            rect_fast(x, GROUND - 8, 2, 8, COL_YELLOW);
    }
    /* escada */
    {
        int lx = cur_ladder_x;
        int top = cur_shaft ? HUD_H : 50;
        int bot = cur_hatch ? 192 : GROUND;
        rect_fast(lx, top, 1, bot - top, COL_YELLOW);
        rect_fast(lx + 7, top, 1, bot - top, COL_YELLOW);
        for (y = top + 2; y < bot; y += 6)
            rect_fast(lx, y, 8, 1, COL_YELLOW);
        if (cur_shaft)
            rect_fast(lx - 2, HUD_H, 12, 2, COL_RED);
        if (cur_hatch)
            rect_fast(cur_ladder_x - 2, GROUND, 12, 2, COL_RED);
    }
    /* corda */
    if (cur_rope) {
        x = cur_rope + 3;
        rect_fast(x, 58, 1, GROUND - 58, COL_GREEN);
        for (y = 66; y < GROUND; y += 10)
            rect_fast(x - 1, y, 3, 2, COL_YELLOW);
        rect_fast(x - 4, 56, 9, 3, COL_RED);
    }
    draw_door();
    draw_item();
}

/* ---------------- inimigos ---------------- */
static void setup_enemy(int slot, int type, int top_idx, int x0)
{
    enemy_type[slot] = type;
    enemy_top[slot] = top_of(top_idx);
    enemy_on[slot] = type != 0;
    enemy_x[slot] = x0;
    enemy_dir[slot] = slot ? -1 : 1;
    if (top_idx < 3) {                  /* patrulha o segmento */
        enemy_min[slot] = (x0 & ~31) + 2;
        enemy_max[slot] = (x0 & ~31) + 22;
    } else {
        enemy_min[slot] = 4;
        enemy_max[slot] = cur_door &&
            !(doors_open & (1 << room_no)) ? 104 : 114;
        if (cur_trap == 1 && x0 < cur_trap_x)
            enemy_max[slot] = cur_trap_x - 12;
    }
}

static void setup_room(void)
{
    int type2 = 0, top2 = 3;
    memcpy(&cur, &rooms[room_no], sizeof(cur));
    cur_hatch = room_no < 12 && rooms[room_no + 4].shaft;
    cur_ladder_x = ladder_col_x[room_no & 3];
    vanish_on = 1;
    vanish_phase = 0;
    setup_enemy(0, cur.enemy, cur.enemy_top, cur.enemy_x);
    if (room_no >= 8) {                 /* segundo patrulheiro */
        type2 = (room_no % 3) + 1;
        top2 = cur.enemy_top == 3 ? 2 : 3;
        if (top2 < 3 && !(cur_plat[2] &
                          (1 << ((96 >> 5)))))
            top2 = 3;
    }
    setup_enemy(1, type2, top2, 104);
    enemy_alive = (enemy_on[0] ? 1 : 0) + (enemy_on[1] ? 1 : 0);
    enemy0_x = enemy_x[0];
    enemy1_x = enemy_x[1];
}

/* ---------------- entidades: apagar / desenhar ------------------- */
static void save_under(int slot, int x, int y, int h)
{
    int bx = x >> 2, r;
    unsigned char *dst = save_buf[slot];
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx > 28) bx = 28;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    save_h[slot] = (unsigned char)h;
    save_on[slot] = 1;
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < h; r++, src += 28) {
        *dst++ = *src++;
        *dst++ = *src++;
        *dst++ = *src++;
        *dst++ = *src++;
    }
}

static void restore_under(int slot)
{
    int r;
    unsigned char *dst;
    const unsigned char *src = save_buf[slot];
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    dst = (unsigned char *)(0x8000 + save_y[slot] * 32 + save_bx[slot]);
    for (r = 0; r < save_h[slot]; r++, dst += 28) {
        *dst++ = *src++;
        *dst++ = *src++;
        *dst++ = *src++;
        *dst++ = *src++;
    }
}

static void erase_entities(void)
{
    int slot, i;
    if (dark_room)
        for (i = 0; i < 2; i++)
            if (enemy_on[i]) {
                plot(enemy_x[i] + 1, enemy_top[i] - 6, COL_BLUE);
                plot(enemy_x[i] + 5, enemy_top[i] - 6, COL_BLUE);
            }
    for (slot = NSAVE - 1; slot >= 0; slot--)
        restore_under(slot);
}

static const unsigned char *enemy_spr[4] = {
    0, spr_skull, spr_spider1, spr_snake
};

static void draw_entities(void)
{
    int i, hx;
    for (i = 0; i < 2; i++) {
        int ey;
        if (!enemy_on[i])
            continue;
        if (dark_room) {                /* olhos no escuro */
            plot(enemy_x[i] + 1, enemy_top[i] - 6, COL_RED);
            plot(enemy_x[i] + 5, enemy_top[i] - 6, COL_RED);
            continue;
        }
        ey = enemy_top[i] - (enemy_type[i] == 3 ? 6 : 8);
        save_under(i, enemy_x[i] - 1, ey, 8);
        blit_sprite(enemy_x[i], ey, enemy_type[i] == 3 ? 3 : 2,
                    enemy_type[i] == 3 ? 6 : 8,
                    enemy_spr[enemy_type[i]],
                    enemy_dir[i] < 0 ||
                    (enemy_type[i] == 2 && ((frame_no >> 2) & 1)));
    }
    if (invuln > 0 && ((frame_no >> 2) & 1))
        return;                         /* piscada pos-dano */
    hx = hero_x < 0 ? 0 : hero_x > 120 ? 120 : hero_x;
    save_under(2, hx - 1, hero_y, HERO_H);
    blit_sprite(hx, hero_y, 2, HERO_H,
                (run_anim && ((frame_no >> 2) & 1)) || !grounded
                    ? spr_hero_run1 : spr_hero_run2,
                hero_state ? ((frame_no >> 3) & 1) : facing < 0);
}

/* ---------------- logica ---------------- */
static void goto_room(int delta, int new_y)
{
    room_no += delta;
    hero_y = new_y;
    setup_room();
    draw_scene();
}

/* devolve 0 normal, 1 morreu, 2 pegou o idolo (nivel completo) */
static int update_hero(int input, int jump_edge)
{
    int cx = hero_x + HERO_W / 2;
    int feet = hero_y + HERO_H;
    int lx = cur_ladder_x;
    int near_ladder = cx > lx - 4 && cx < lx + 12;
    int rope_x = cur_rope;
    int near_rope = rope_x && cx > rope_x - 4 && cx < rope_x + 12;
    run_anim = 0;

    if (hero_state != 0) {              /* escada ou corda */
        int is_rope = hero_state == 2;
        int top_feet = is_rope ? 64 :
                       cur_shaft ? HUD_H + HERO_H : 64;
        if (input & MOVE_UP)
            hero_y -= 2;
        if (input & MOVE_DOWN)
            hero_y += is_rope ? 3 : 2;
        feet = hero_y + HERO_H;
        /* transicoes verticais pelo poco */
        if (!is_rope && cur_shaft && hero_y < HUD_H) {
            goto_room(-4, GROUND - HERO_H);
            return 0;
        }
        if (!is_rope && cur_hatch && hero_y > GROUND - HERO_H + 6) {
            goto_room(4, HUD_H + 2);
            return 0;
        }
        if (feet < top_feet)
            hero_y = top_feet - HERO_H;
        if (feet > GROUND && (is_rope || !cur_hatch))
            hero_y = GROUND - HERO_H;
        feet = hero_y + HERO_H;
        /* pular para fora */
        if (jump_edge && (input & MOVE_FIRE)) {
            hero_state = 0;
            grounded = 0;
            hero_vy = -5;
            air_vx = (input & MOVE_RIGHT) ? 3 :
                     (input & MOVE_LEFT) ? -3 : 0;
            peak_feet = feet;
            jumps_count++;
            sfx_start(1);
            return 0;
        }
        /* descer para uma plataforma ao lado */
        if (input & (MOVE_LEFT | MOVE_RIGHT)) {
            int dir = (input & MOVE_RIGHT) ? 2 : -2;
            int ncx = cx + dir * 3;
            if (landing_top(ncx, feet, feet) == feet ||
                feet == GROUND) {
                hero_state = 0;
                grounded = 1;
                hero_x += dir;
                facing = dir > 0 ? 1 : -1;
                return 0;
            }
        }
        return 0;
    }

    /* agarrar escada/corda */
    if ((input & (MOVE_UP | MOVE_DOWN)) && grounded &&
        !((input & MOVE_DOWN) && feet == GROUND && !cur_hatch)) {
        if (near_ladder) {
            hero_state = 1;
            hero_x = lx;
            grounded = 0;
            return 0;
        }
        if (near_rope && !((input & MOVE_DOWN) && feet == GROUND)) {
            hero_state = 2;
            hero_x = rope_x;
            grounded = 0;
            return 0;
        }
    }
    if ((input & MOVE_UP) && !grounded && near_ladder) {
        hero_state = 1;
        hero_x = lx;
        return 0;
    }
    /* horizontal */
    {
        int vx = 0;
        if (input & MOVE_LEFT) { vx = -2; facing = -1; }
        if (input & MOVE_RIGHT) { vx = 2; facing = 1; }
        if (!grounded && vx == 0)
            vx = air_vx;
        if (vx != 0 && grounded)
            run_anim = 1;
        hero_x += vx;
        /* esteira empurra quem esta em cima */
        if (grounded && feet == GROUND &&
            cur_trap == 3 &&
            cx >= cur_trap_x &&
            cx < cur_trap_x + 32)
            hero_x += (room_no == 5) ? -1 : 1;
    }
    cx = hero_x + HERO_W / 2;

    /* porta fechada barra a saida direita em qualquer altura */
    if (cur_door && !(doors_open & (1 << room_no)) &&
        hero_x + HERO_W > 116) {
        int color = cur_door;
        if (keys_mask & (1 << (color - 1))) {
            keys_mask &= ~(1 << (color - 1));
            doors_open |= (1 << room_no);
            add_score(200);
            sfx_start(8);
            erase_entities();
            draw_door();
        } else {
            hero_x = 116 - HERO_W;
            cx = hero_x + HERO_W / 2;
        }
    }

    /* pulo */
    if (jump_edge && grounded) {
        grounded = 0;
        hero_vy = -6;
        air_vx = (input & MOVE_RIGHT) ? 2 :
                 (input & MOVE_LEFT) ? -2 : 0;
        peak_feet = feet;
        jumps_count++;
        sfx_start(1);
    }

    /* gravidade / pouso / queda */
    if (!grounded) {
        int feet_prev = feet;
        int sup;
        hero_y += hero_vy;
        if ((frame_no & 1) == 0 && hero_vy < 6)
            hero_vy++;
        feet = hero_y + HERO_H;
        if (feet < peak_feet)
            peak_feet = feet;
        if (hero_vy >= 0) {
            sup = landing_top(cx, feet_prev, feet);
            if (sup >= 0) {
                hero_y = sup - HERO_H;
                feet = sup;
                grounded = 1;
                hero_vy = 0;
                air_vx = 0;
                if (feet - peak_feet > 54) {
                    sfx_start(3);
                    return 1;           /* queda alta mata */
                }
            } else if (feet > 192) {
                if (cur_hatch && cx >= lx - 2 && cx < lx + 10) {
                    peak_feet -= 176;   /* caiu pelo poco */
                    goto_room(4, HUD_H);
                    return 0;
                }
                return 1;               /* fogo ou fundo do poco */
            }
        }
        /* agarrar a corda no ar */
        if (near_rope && (input & MOVE_UP) && feet > 64) {
            hero_state = 2;
            hero_x = rope_x;
            return 0;
        }
    } else {
        if (landing_top(cx, feet, feet) != feet) {
            grounded = 0;               /* saiu da borda */
            hero_vy = 1;
            air_vx = 0;
            peak_feet = feet;
        }
    }
    feet = hero_y + HERO_H;
    cx = hero_x + HERO_W / 2;

    /* bordas laterais: sala vizinha ou parede da piramide */
    if (hero_x < -4) {
        if ((room_no & 3) == 0)
            hero_x = 0;
        else {
            hero_x = 116;
            goto_room(-1, hero_y);
            return 0;
        }
    }
    if (hero_x > 122) {
        if ((room_no & 3) == 3)
            hero_x = 120;
        else {
            hero_x = 4;
            goto_room(1, hero_y);
            return 0;
        }
    }

    /* armadilhas do chao (ignoram a invulnerabilidade) */
    if (feet == GROUND && cur_trap >= 1 && cur_trap <= 2 &&
        cx >= cur_trap_x && cx < cur_trap_x + 24)
        return 1;                       /* fogo ou espinhos */

    /* item */
    if (cur_item && !(items_taken & (1 << room_no))) {
        int ix = cur_item_x;
        int itop = top_of(cur_item_top);
        if (hero_x < ix + 11 && ix - 1 < hero_x + HERO_W &&
            hero_y < itop && itop - 12 < hero_y + HERO_H) {
            int type = cur_item;
            items_taken |= (1 << room_no);
            rect_fast(ix - 1, itop - 13, 14, 13, COL_BLUE);
            if (itop < GROUND)
                rect_fast(ix - 1, itop, 14, 4, COL_YELLOW);
            if (type <= 3) {
                keys_mask |= (1 << (type - 1));
                sfx_start(8);
            } else if (type == 4) {
                has_torch = 1;
                sfx_start(2);
                draw_scene();           /* a sala acende */
            } else if (type == 5) {
                has_sword = 1;
                sfx_start(2);
            } else if (type == 6) {
                has_amulet = 1;
                sfx_start(2);
            } else {
                treasures_found++;
                sfx_start(2);
            }
            add_score(type == 7 ? 500 : type == 9 ? 1000 :
                      type == 8 ? 2000 : 100);
            if (type == 8)
                return 2;               /* idolo: nivel completo */
        }
    }

    /* inimigos */
    {
        int i;
        for (i = 0; i < 2; i++) {
            int ey, eh;
            if (!enemy_on[i])
                continue;
            eh = enemy_type[i] == 3 ? 6 : 8;
            ey = enemy_top[i] - eh;
            if (hero_x + 7 <= enemy_x[i] + 1 ||
                enemy_x[i] + 8 <= hero_x + 1 ||
                hero_y + HERO_H <= ey || ey + eh <= hero_y + 2)
                continue;
            if (has_sword) {
                has_sword = 0;
                enemy_on[i] = 0;
                enemy_alive--;
                add_score(300);
                sfx_start(5);
                erase_entities();
            } else if (invuln <= 0) {
                if (has_amulet) {
                    has_amulet = 0;
                    invuln = 90;
                    sfx_start(8);
                } else {
                    return 1;
                }
            }
        }
    }
    return 0;
}

static void update_world(void)
{
    int i;
    /* plataforma que some: 2 s visivel, 1 s sumida */
    if (cur_trap == 4) {
        int was = vanish_on;
        if (++vanish_phase >= 90)
            vanish_phase = 0;
        vanish_on = vanish_phase < 60;
        if (vanish_on != was) {
            erase_entities();
            draw_vanish_segment();
        }
    }
    if (cur_trap == 1 && (frame_no & 7) == 0) {
        erase_entities();
        draw_fire();
    }
    for (i = 0; i < 2; i++) {
        int step;
        if (!enemy_on[i])
            continue;
        /* caveira lenta, cobra media, aranha rapida; nivel acelera */
        step = enemy_type[i] == 3 || level >= 2 ||
               (enemy_type[i] == 1 ? (frame_no & 1) == 0
                                   : (frame_no & 3) != 3);
        if (!step)
            continue;
        enemy_x[i] += enemy_dir[i];
        if (enemy_x[i] < enemy_min[i]) {
            enemy_x[i] = enemy_min[i];
            enemy_dir[i] = 1;
        }
        if (enemy_x[i] > enemy_max[i]) {
            enemy_x[i] = enemy_max[i];
            enemy_dir[i] = -1;
        }
    }
    enemy0_x = enemy_x[0];
    enemy1_x = enemy_x[1];
}

static void wait_sfx(int frames)
{
    int i;
    for (i = 0; i < frames; i++) {
        if ((i & 3) == 0) {
            erase_entities();
            draw_entities();
        }
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static void start_level(int keep_score)
{
    if (!keep_score) {
        score = 0;
        lives = 3;
        level = 1;
        treasures_found = 0;
    }
    keys_mask = 0;
    has_torch = has_sword = has_amulet = 0;
    doors_open = 0;
    items_taken = 0;
    room_no = 0;
    hero_x = 8;
    hero_y = GROUND - HERO_H;
    facing = 1;
    hero_vy = 0;
    air_vx = 0;
    grounded = 1;
    hero_state = 0;
    invuln = 0;
    peak_feet = GROUND;
    setup_room();
    draw_scene();
}

/* joga uma partida; devolve 1 = desistiu (nunca), 0 = fim */
static int play_game(void)
{
    int prev_input = 0xFFFF;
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

        if (room_no != drawn_room || is_dark() != drawn_dark ||
            doors_open != drawn_doors) {    /* transicao/poke */
            setup_room();
            draw_scene();
        }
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

        if (result == 2) {              /* idolo: proximo nivel */
            level++;
            add_score(500 + level * 250);
            if (lives < 5)
                lives++;
            draw_entities();
            draw_hud(0);
            sfx_start(7);
            wait_sfx(64);
            start_level(1);
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        if (result == 1) {              /* morreu */
            lives--;
            deaths_count++;
            draw_hud(0);
            sfx_start(4);
            wait_sfx(36);
            if (lives <= 0)
                return 0;
            hero_x = 8;                 /* renasce na mesma sala */
            hero_y = GROUND - HERO_H;
            hero_state = 0;
            grounded = 1;
            hero_vy = 0;
            air_vx = 0;
            invuln = 90;
            peak_feet = GROUND;
            setup_room();
            draw_scene();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    return 0;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void stat_line(int y, const char *label, int value, int digits)
{
    draw_text(30, y, label, COL_GREEN, 1);
    draw_num(30 + (int)strlen(label) * 4 + 4, y, value, digits,
             COL_YELLOW);
}

static void draw_title(void)
{
    room_no = 2;                        /* sala da porta amarela */
    score = 0; lives = 3; level = 1;
    keys_mask = 1; has_torch = 1; has_sword = 0; has_amulet = 0;
    doors_open = 0; items_taken = 0; treasures_found = 0;
    hero_x = 20; hero_y = GROUND - HERO_H; facing = 1;
    grounded = 1; hero_state = 0; invuln = 0; run_anim = 1;
    setup_room();
    draw_scene();
    rect_fast(6, 18, 116, 44, COL_BLUE);
    draw_text_c(22, "MONTEZUMA", COL_YELLOW, 2);
    draw_text_c(38, "REVENGE", COL_YELLOW, 2);
    draw_text_c(50, "MC-1000", COL_GREEN, 1);
    draw_entities();
    rect_fast(0, 122, 128, 34, COL_BLUE);
    draw_text_c(126, "16 SALAS CHAVES PORTAS", COL_YELLOW, 1);
    draw_text_c(134, "TOCHA ACENDE O ESCURO", COL_GREEN, 1);
    draw_text_c(150, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0)
        stat_line(160, "RECORDE", hi_score, 5);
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

static void title_screen(void)
{
    draw_title();
    wait_fire(1);
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 52, 100, 84, COL_YELLOW);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    stat_line(86, "PONTOS", score, 5);
    stat_line(96, "NIVEL", level, 2);
    stat_line(116, "RECORDE", hi_score, 5);
    if (score >= hi_score && score > 0)
        draw_text_c(126, "NOVO RECORDE!", COL_RED, 1);
    wait_fire(0);
}


static void gaming_mode_init(void)
{
    int i;
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    for (i = 0; i < 256; i++)
        page[i] = 0xFF;             /* musica/shape/etc. desligados */
    page[4] = page[5] = 0x01;       /* MC_PLAY/MC_PLAYMX */
    page[6] = 0;                    /* MC_HEAD */
    *(volatile unsigned int *)(page + 9) = 0x010B;
    for (i = 0; i < 16; i++)
        page[0x0B + i] = 0;         /* MC_RECORD */
    page[0x20] = 0xC9;              /* MC_JOB = RET */
    page[0x23] = page[0x24] = 0;    /* placares espelhados */
    page[0x30] = 0xC9;              /* MC_JOBM = RET */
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
        title_screen();
        play_game();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

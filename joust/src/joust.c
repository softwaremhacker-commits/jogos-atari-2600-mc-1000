/*
 * JOUST MC-1000 - conversao homebrew para o CCE MC-1000
 * -----------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da justa em avestruz voador:
 * bater as asas para subir, vencer a colisao estando mais alto,
 * recolher os ovos antes que choquem, plataformas sobre a lava
 * com a mao que agarra quem voa baixo, tres classes de inimigos,
 * ondas crescentes e pterodatilo ocasional. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos e
 * sons sao originais. No 32 do catalogo Top 100 do Atari 2600,
 * conjunto MC 1000 Software, pedido de Marcelo Coelho Silva.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall! MC-1000): modo de jogo (gaming mode) com fita
 * -subtype=gaming/TLOAD, pagina de variaveis 0x0100-0x01FF
 * reinicializada, placar espelhado, IRQ da ROM nao encadeada,
 * IRQ propria de 368 Hz, matriz direta pelo AY-3-8910 com reg7
 * reescrito a cada varredura, modo de entrada por quem comeca,
 * desenho incremental com save-under e dt compensado.
 *
 * Video CG6 (128x192, 4 cores, CSS=0: verde/amarelo/azul/
 * vermelho), porta 0x80=0x98, VRAM em 0x8000. CG6 e o modo
 * certo: as tres classes de inimigos, o jogador, as plataformas
 * e a lava precisam se distinguir pela cor de relance; o RG6
 * (256x192, 2 cores) daria resolucao que a cena de tela unica
 * nao pede e tiraria justamente essa leitura por cor.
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
    {'J', {7,1,1,5,2}}, {'K', {5,5,6,5,5}}, {0, {0,0,0,0,0}}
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
    char buf[8];
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

static const unsigned char spr_player_up[] = {0x00,0x00,0xF0,0x50,0x00,0x00,0x03,0x01,0xFC,0x54,0x00,0x00,0x03,0x01,0xFC,0x54,0x00,0x00,0x0F,0x05,0xFF,0x55,0x0F,0x05,0x3F,0x15,0xFF,0x55,0xFF,0x55,0x0F,0x05,0xF0,0x50,0x3C,0x00,0x03,0x01,0xC0,0x40,0xFF,0x14,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x3F,0x05,0xFF,0x00,0xFC,0x00,0x3F,0x00,0xFF,0x00,0xFC,0x00,0x0C,0x00,0x30,0x00,0x30,0x00,0x3C,0x14,0x3C,0x14,0x3C,0x14}; /* 12x12 wb=3 */
static const unsigned char spr_player_dn[] = {0x00,0x00,0xF0,0x50,0x00,0x00,0x03,0x01,0xFC,0x54,0x00,0x00,0x03,0x01,0xFC,0x54,0x00,0x00,0x0F,0x05,0xFF,0x55,0x0F,0x05,0x3F,0x15,0xFF,0x55,0xFF,0x55,0x0F,0x05,0xF0,0x50,0x3C,0x00,0x03,0x01,0xC0,0x40,0xFF,0x14,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x3F,0x00,0xFF,0x00,0xFC,0x00,0x0F,0x01,0xFF,0x54,0xF0,0x00,0x0C,0x00,0x30,0x00,0x30,0x00,0x3C,0x14,0x3C,0x14,0x3C,0x14}; /* 12x12 wb=3 */
static const unsigned char spr_en0_up[] = {0x00,0x00,0xF0,0x50,0x00,0x00,0x03,0x00,0xFC,0x00,0x00,0x00,0x03,0x00,0xFC,0x50,0x00,0x00,0x0F,0x00,0xFF,0x00,0x0F,0x05,0x3F,0x10,0xFF,0x00,0xFF,0x55,0x0F,0x00,0xF0,0x00,0x3C,0x14,0x03,0x00,0xC0,0x00,0xFF,0x55,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x3F,0x15,0xFF,0x55,0xFC,0x54,0x3F,0x15,0xFF,0x55,0xFC,0x54,0x0C,0x04,0x30,0x10,0x30,0x10,0x3C,0x14,0x3C,0x14,0x3C,0x14}; /* 12x12 wb=3 */
static const unsigned char spr_en0_dn[] = {0x00,0x00,0xF0,0x50,0x00,0x00,0x03,0x00,0xFC,0x00,0x00,0x00,0x03,0x00,0xFC,0x50,0x00,0x00,0x0F,0x00,0xFF,0x00,0x0F,0x05,0x3F,0x10,0xFF,0x00,0xFF,0x55,0x0F,0x00,0xF0,0x00,0x3C,0x14,0x03,0x00,0xC0,0x00,0xFF,0x55,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x3F,0x15,0xFF,0x55,0xFC,0x54,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x0C,0x04,0x30,0x10,0x30,0x10,0x3C,0x14,0x3C,0x14,0x3C,0x14}; /* 12x12 wb=3 */
static const unsigned char spr_en1_up[] = {0x00,0x00,0xF0,0x50,0x00,0x00,0x03,0x03,0xFC,0xFC,0x00,0x00,0x03,0x03,0xFC,0x5C,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0x0F,0x05,0x3F,0x1F,0xFF,0xFF,0xFF,0x55,0x0F,0x0F,0xF0,0xF0,0x3C,0x14,0x03,0x03,0xC0,0xC0,0xFF,0x55,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x3F,0x15,0xFF,0x55,0xFC,0x54,0x3F,0x15,0xFF,0x55,0xFC,0x54,0x0C,0x04,0x30,0x10,0x30,0x10,0x3C,0x14,0x3C,0x14,0x3C,0x14}; /* 12x12 wb=3 */
static const unsigned char spr_en1_dn[] = {0x00,0x00,0xF0,0x50,0x00,0x00,0x03,0x03,0xFC,0xFC,0x00,0x00,0x03,0x03,0xFC,0x5C,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0x0F,0x05,0x3F,0x1F,0xFF,0xFF,0xFF,0x55,0x0F,0x0F,0xF0,0xF0,0x3C,0x14,0x03,0x03,0xC0,0xC0,0xFF,0x55,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x3F,0x15,0xFF,0x55,0xFC,0x54,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x0C,0x04,0x30,0x10,0x30,0x10,0x3C,0x14,0x3C,0x14,0x3C,0x14}; /* 12x12 wb=3 */
static const unsigned char spr_en2_up[] = {0x00,0x00,0xF0,0x50,0x00,0x00,0x03,0x03,0xFC,0xFC,0x00,0x00,0x03,0x03,0xFC,0x5C,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0x0F,0x05,0x3F,0x1F,0xFF,0xFF,0xFF,0x55,0x0F,0x0F,0xF0,0xF0,0x3C,0x00,0x03,0x03,0xC0,0xC0,0xFF,0x14,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x3F,0x05,0xFF,0x00,0xFC,0x00,0x3F,0x00,0xFF,0x00,0xFC,0x00,0x0C,0x00,0x30,0x00,0x30,0x00,0x3C,0x14,0x3C,0x14,0x3C,0x14}; /* 12x12 wb=3 */
static const unsigned char spr_en2_dn[] = {0x00,0x00,0xF0,0x50,0x00,0x00,0x03,0x03,0xFC,0xFC,0x00,0x00,0x03,0x03,0xFC,0x5C,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0x0F,0x05,0x3F,0x1F,0xFF,0xFF,0xFF,0x55,0x0F,0x0F,0xF0,0xF0,0x3C,0x00,0x03,0x03,0xC0,0xC0,0xFF,0x14,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x3F,0x00,0xFF,0x00,0xFC,0x00,0x0F,0x01,0xFF,0x54,0xF0,0x00,0x0C,0x00,0x30,0x00,0x30,0x00,0x3C,0x14,0x3C,0x14,0x3C,0x14}; /* 12x12 wb=3 */
static const unsigned char spr_egg[] = {0x03,0x01,0xC0,0x40,0x0F,0x07,0xF0,0xD0,0x3F,0x1F,0xFC,0xF4,0xFF,0x7D,0xFF,0x7D,0xFF,0x77,0xFF,0xDD,0xFF,0x7F,0xFF,0xFD,0x3F,0x1F,0xFC,0xF4,0x0F,0x05,0xF0,0x50}; /* 8x8 wb=2 */
static const unsigned char spr_ptero[] = {0x00,0x00,0x00,0x00,0x00,0x00,0x0F,0x05,0x00,0x00,0x00,0x00,0x00,0x00,0x3F,0x1F,0x00,0x00,0xF0,0xF0,0x00,0x00,0xF0,0x70,0x0F,0x0F,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x3F,0x35,0xFF,0x55,0xFF,0x55,0xC0,0xC0,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x0C,0x0C,0x30,0x30,0xC0,0xC0,0x00,0x00,0x3C,0x14,0xF3,0x51,0xC0,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}; /* 16x9 wb=4 */
static const unsigned char spr_hand[] = {0x3C,0x3C,0x3C,0x3C,0x00,0x00,0x3C,0x3C,0x3C,0x3C,0xC0,0xC0,0x3F,0x3F,0x3F,0x3F,0xC0,0xC0,0x0F,0x0F,0xFF,0xFF,0x00,0x00,0x3F,0x1F,0xFF,0xFF,0xC0,0x40,0x3F,0x1F,0xFF,0xFF,0xC0,0x40,0x0F,0x07,0xFF,0xFD,0x00,0x00,0x03,0x01,0xFC,0xF4,0x00,0x00,0x03,0x01,0xFC,0xF4,0x00,0x00,0x03,0x01,0xFC,0xF4,0x00,0x00,0x03,0x01,0xFC,0xF4,0x00,0x00,0x03,0x01,0xFC,0xF4,0x00,0x00}; /* 10x12 wb=3 */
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

/* sons AY originais: 1 asa 2 justa vencida 3 ovo 4 eclosao
 * 5 morte 6 onda 7 pterodatilo 8 mao/lava 9 vida extra */
static int sfx_kind;
static const unsigned char sfx_len[10] =
    { 0, 6, 18, 14, 20, 44, 40, 30, 26, 36 };
static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_len[kind];
}
static void sfx_tick(int dt)
{
    int t, period;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    t = sfx_frames;
    /* varreduras originais por tipo de efeito */
    period = sfx_kind == 1 ? 500 - t * 40 :
             sfx_kind == 2 ? 320 - t * 12 :
             sfx_kind == 3 ? 140 + t * 8 :
             sfx_kind == 4 ? 90 + (20 - t) * 16 :
             sfx_kind == 5 ? 80 + (44 - t) * 18 :
             sfx_kind == 6 ? 255 - ((40 - t) / 10) * 45 :
             sfx_kind == 7 ? ((t & 4) ? 90 : 150) :
             700 - t * 10;
    ay_tone(0, period, sfx_kind == 1 ? 6 : 11);
    if (sfx_kind == 1 || sfx_kind == 2 || sfx_kind == 5 ||
        sfx_kind == 8)
        ay_noise(sfx_kind == 1 ? 20 - t : 8, 8);
}

/* ---------------- estado (smoke le pelo .map) ------------------ */
#define EN_MAX 4
#define EGG_MAX 4
#define SPR_W 12
#define SPR_H 12
int hero_x, hero_y;
int hero_fx, hero_fy, hero_vx, hero_vy;
unsigned int score;
int lives, wave;
int enemy_count, egg_count, to_spawn;
int flaps_count, joust_wins, deaths, eggs_collected, hatches;
int hand_state, hand_x, hand_y;      /* 0 oculta 1 sobe 2 recua */
int ptero_on, ptero_x, ptero_y, ptero_timer;
signed char en_state[EN_MAX], en_class[EN_MAX];
int en_fx[EN_MAX], en_fy[EN_MAX], en_vx[EN_MAX], en_vy[EN_MAX];
signed char egg_state[EGG_MAX];
int egg_timer[EGG_MAX];
int egg_fx[EGG_MAX], egg_fy[EGG_MAX];

static unsigned int hi_score;
static int facing, grounded, invuln, joust_cd, respawn_t;
static int frame_no, prev_input, wing_t, egg_chain;
static unsigned int next_extra;
static int spawn_t, spawn_idx, wave_total, wave_clear_t;
static signed char en_inv[EN_MAX], en_flap[EN_MAX], en_ground[EN_MAX];
static signed char en_face[EN_MAX], en_wing[EN_MAX];
static int egg_vx[EGG_MAX], egg_vy[EGG_MAX];
static signed char egg_rest[EGG_MAX];
static int ptero_fx, ptero_fy, ptero_vx;
static unsigned int rng_state;

static const signed char plat_x[6] = { 0, 98, 46, 6, 84, 26 };
static const unsigned char plat_y[6] = { 54, 54, 82, 112, 112, 150 };
static const signed char plat_w[6] = { 30, 30, 36, 38, 38, 76 };
static const int class_pts[3] = { 500, 750, 1500 };

static int rnd(int n)
{
    rng_state = rng_state * 25173U + 13849U;
    return (int)((rng_state >> 8) % (unsigned int)n);
}
static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}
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
        sfx_start(6);
    }
    mirror_score();
}

/* ------------- desenho incremental com save-under -------------- */
#define NSLOT 11
static unsigned char save_buf[NSLOT][48];
static unsigned char save_bx[NSLOT], save_y[NSLOT], save_on[NSLOT];
static unsigned char drawn_x[NSLOT], drawn_y[NSLOT], drawn_fr[NSLOT];
static unsigned char drawn_on[NSLOT];

static void slot_erase(int slot)
{
    int r;
    unsigned char *dst;
    const unsigned char *src = save_buf[slot];
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    drawn_on[slot] = 0;
    dst = (unsigned char *)(0x8000 + save_y[slot] * 32 + save_bx[slot]);
    for (r = 0; r < 12; r++, dst += 32, src += 4)
        memcpy(dst, src, 4);
}
static void slot_draw(int slot, int x, int y, int wb, int h,
                      const unsigned char *spr, int mirror, int fr)
{
    int bx, r;
    unsigned char *dst;
    const unsigned char *src;
    if (drawn_on[slot] && drawn_x[slot] == x && drawn_y[slot] == y &&
        drawn_fr[slot] == fr)
        return;                          /* nada mudou: nao redesenha */
    slot_erase(slot);
    x = clampi(x, 0, 114);
    y = clampi(y, 14, 178);
    bx = x >> 2;
    if (bx > 27) bx = 27;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    save_on[slot] = 1;
    dst = save_buf[slot];
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < 12; r++, src += 32, dst += 4)
        memcpy(dst, src, 4);
    blit_sprite(x, y, wb, h, spr, mirror);
    drawn_x[slot] = x;
    drawn_y[slot] = y;
    drawn_fr[slot] = fr;
    drawn_on[slot] = 1;
}
static void erase_all(void)
{
    int i;
    for (i = NSLOT - 1; i >= 0; i--)
        slot_erase(i);
}

static const unsigned char *rider_spr(int who, int wing)
{
    if (who < 0)
        return wing ? spr_player_up : spr_player_dn;
    if (who == 0)
        return wing ? spr_en0_up : spr_en0_dn;
    if (who == 1)
        return wing ? spr_en1_up : spr_en1_dn;
    return wing ? spr_en2_up : spr_en2_dn;
}

/* ------------------------- cenario ----------------------------- */
static int hud_score;
static signed char hud_lives, hud_wave;
static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, 14, COL_BLUE);
        rect_fast(0, 13, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(62, 2, "VIDAS", COL_GREEN, 1);
        draw_text(100, 2, "ONDA", COL_GREEN, 1);
        hud_score = hud_lives = hud_wave = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(2, 8, 24, 5, COL_BLUE);
        draw_num(2, 8, score, 6, COL_YELLOW);
        mirror_score();
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(62, 8, 36, 5, COL_BLUE);
        for (i = 0; i < lives && i < 6; i++) {
            rect_fast(62 + i * 6, 8, 4, 2, COL_YELLOW);
            rect_fast(62 + i * 6, 10, 4, 2, COL_GREEN);
        }
    }
    if (wave != hud_wave) {
        hud_wave = wave;
        rect_fast(100, 8, 12, 5, COL_BLUE);
        draw_num(100, 8, (unsigned int)wave, 2, COL_YELLOW);
    }
}
static void draw_scene(void)
{
    int i, x;
    erase_all();
    draw_hud(1);
    rect_fast(0, 14, 128, 154, COL_BLUE);          /* ceu */
    for (i = 0; i < 6; i++) {                      /* plataformas */
        int h = (i == 5) ? 18 : 5;
        rect_fast(plat_x[i], plat_y[i], plat_w[i], h, COL_YELLOW);
        rect_fast(plat_x[i], plat_y[i], plat_w[i], 2, COL_GREEN);
        for (x = plat_x[i] + 3; x < plat_x[i] + plat_w[i] - 2; x += 8)
            rect_fast(x, plat_y[i] + 3, 3, 1, COL_RED);
    }
    rect_fast(0, 168, 128, 24, COL_RED);           /* lava */
    for (x = 2; x < 128; x += 10)
        rect_fast(x, 171 + ((x * 7) % 12), 5, 2, COL_YELLOW);
}
static void draw_rider(int slot, int x, int y, int who,
                       int wing, int face)
{
    slot_draw(slot, x, y, 3, SPR_H, rider_spr(who, wing > 0),
              face < 0, (who + 1) * 4 + (wing > 0) + (face < 0) * 2);
}
static void draw_entities(void)
{
    int i;
    if (respawn_t <= 0 && !(invuln > 0 && (frame_no & 2)))
        draw_rider(0, hero_x, hero_y, -1, wing_t, facing);
    else
        slot_erase(0);
    for (i = 0; i < EN_MAX; i++) {
        if (en_state[i] && !(en_inv[i] > 30 && (frame_no & 2)))
            draw_rider(1 + i, en_fx[i] >> 4, en_fy[i] >> 4,
                       en_class[i], en_wing[i], en_face[i]);
        else
            slot_erase(1 + i);
    }
    for (i = 0; i < EGG_MAX; i++) {
        if (egg_state[i])
            slot_draw(5 + i, egg_fx[i] >> 4, egg_fy[i] >> 4, 2, 8,
                      spr_egg, 0, egg_timer[i] < 60 && (frame_no & 4));
        else
            slot_erase(5 + i);
    }
    if (ptero_on)
        slot_draw(9, ptero_x, ptero_y, 4, 9, spr_ptero,
                  ptero_vx < 0, (frame_no >> 2) & 1);
    else
        slot_erase(9);
    if (hand_state)
        slot_draw(10, hand_x, hand_y, 3, 12, spr_hand, 0, hand_y);
    else
        slot_erase(10);
}

/* ------------------------- fisica ------------------------------ */
static int on_platform(int x, int feet, int *py)
{
    int i;
    for (i = 0; i < 6; i++)
        if (feet >= plat_y[i] - 1 && feet <= plat_y[i] + 3 &&
            x + 11 >= plat_x[i] && x + 3 <= plat_x[i] + plat_w[i]) {
            *py = plat_y[i];
            return 1;
        }
    return 0;
}
static int land_check(int fx, int prev_feet, int feet)
{
    int i, x = fx >> 4;
    for (i = 0; i < 6; i++)
        if (prev_feet <= plat_y[i] + 1 && feet >= plat_y[i] &&
            x + 11 >= plat_x[i] && x + 3 <= plat_x[i] + plat_w[i])
            return plat_y[i];
    return -1;
}
static int wrap_fx(int fx)
{
    if (fx < (-8 << 4))
        fx += 128 << 4;
    else if (fx > (122 << 4))
        fx -= 128 << 4;
    return fx;
}

static void spawn_enemy(int cls)
{
    int i, p;
    for (i = 0; i < EN_MAX; i++)
        if (!en_state[i])
            break;
    if (i >= EN_MAX)
        return;
    p = rnd(5);                         /* nasce numa plataforma alta */
    en_state[i] = 1;
    en_class[i] = cls;
    en_fx[i] = (plat_x[p] + 4 + rnd(plat_w[p] - 18)) << 4;
    en_fy[i] = (plat_y[p] - SPR_H) << 4;
    en_vx[i] = en_vy[i] = 0;
    en_inv[i] = 70;                     /* materializando: sem justa */
    en_flap[i] = 20 + rnd(30);
    en_ground[i] = 1;
    en_face[i] = (en_fx[i] >> 4) < 64 ? 1 : -1;
    en_wing[i] = 0;
}
static void start_wave(void)
{
    int i;
    for (i = 0; i < EN_MAX; i++)
        en_state[i] = 0;
    for (i = 0; i < EGG_MAX; i++)
        egg_state[i] = 0;
    ptero_on = 0;
    hand_state = 0;
    wave_total = 3 + wave;
    if (wave_total > 9)
        wave_total = 9;
    to_spawn = wave_total;
    spawn_idx = 0;
    spawn_t = 10;
    wave_clear_t = 0;
    ptero_timer = wave >= 3 ? 900 : 1600;
    egg_chain = 0;
    draw_scene();
    draw_hud(0);
}
static int wave_class(int idx)
{
    int c;
    if (wave <= 1)
        return 0;
    c = (idx + wave - 2) / 2;
    return clampi(c, 0, 2);
}
static void respawn_player(void)
{
    hero_fx = 57 << 4;
    hero_fy = (82 - SPR_H) << 4;        /* plataforma do meio */
    hero_vx = hero_vy = 0;
    facing = 1;
    grounded = 1;
    invuln = 110;
    respawn_t = 0;
    hand_state = 0;
}
static void kill_player(int kind)
{
    if (respawn_t > 0)
        return;
    deaths++;
    lives--;
    sfx_start(kind == 1 ? 8 : 5);
    slot_erase(0);
    if (lives <= 0)
        respawn_t = -1;                 /* fim de jogo */
    else
        respawn_t = 90;
    hand_state = 0;
}
static void drop_egg(int x, int y, int vx)
{
    int i;
    for (i = 0; i < EGG_MAX; i++)
        if (!egg_state[i])
            break;
    if (i >= EGG_MAX)
        return;
    egg_state[i] = 1;
    egg_fx[i] = x << 4;
    egg_fy[i] = y << 4;
    egg_vx[i] = vx;
    egg_vy[i] = -8;
    egg_timer[i] = 300;                 /* ~10 s ate chocar */
    egg_rest[i] = 0;
}

static int move_body(int *fx, int *fy, int *vx, int *vy,
                     int grounded, int h);
static void step_player(int input, int edge)
{
    if (respawn_t > 0) {
        if (--respawn_t == 0)
            respawn_player();
        return;
    }
    if (respawn_t < 0)
        return;
    if (invuln > 0) invuln--;
    if (joust_cd > 0) joust_cd--;
    if (wing_t > 0) wing_t--;
    if (input & MOVE_LEFT) {
        hero_vx -= grounded ? 3 : 2;
        facing = -1;
    }
    if (input & MOVE_RIGHT) {
        hero_vx += grounded ? 3 : 2;
        facing = 1;
    }
    if (grounded && !(input & (MOVE_LEFT | MOVE_RIGHT))) {
        if (hero_vx > 0) hero_vx = hero_vx > 3 ? hero_vx - 3 : 0;
        if (hero_vx < 0) hero_vx = hero_vx < -3 ? hero_vx + 3 : 0;
    }
    hero_vx = clampi(hero_vx, -27, 27);
    if (edge & (MOVE_FIRE | MOVE_UP)) { /* bater as asas: fogo repetido */
        hero_vy = grounded ? -36 : clampi(hero_vy - 34, -44, 60);
        grounded = 0;
        wing_t = 7;
        flaps_count++;
        sfx_start(1);
    }
    grounded = move_body(&hero_fx, &hero_fy, &hero_vx, &hero_vy,
                         grounded, SPR_H);
    hero_x = hero_fx >> 4;
    hero_y = hero_fy >> 4;
    if (hero_y + SPR_H >= 170)          /* lava */
        kill_player(1);
}

/* fisica comum: gravidade, wrap, pouso em plataforma.
 * Devolve o novo estado "no chao". h = altura do corpo. */
static int move_body(int *fx, int *fy, int *vx, int *vy,
                     int grounded, int h)
{
    int py, prev_feet, feet, x, y;
    if (!grounded) {
        *vy += 2;
        if (*vy > 52) *vy = 52;
    }
    prev_feet = (*fy >> 4) + h;
    *fx = wrap_fx(*fx + *vx);
    *fy += *vy;
    x = *fx >> 4;
    y = *fy >> 4;
    if (y < 15) {
        *fy = 15 << 4;
        y = 15;
        if (*vy < 0) *vy = 0;
    }
    feet = y + h;
    if (grounded) {
        if (!on_platform(x, feet, &py)) {
            grounded = 0;
            *vy = 4;
        } else {
            *fy = (py - h) << 4;
            *vy = 0;
        }
    } else if (*vy >= 0) {
        py = land_check(*fx, prev_feet, feet);
        if (py >= 0) {
            *fy = (py - h) << 4;
            *vy = 0;
            grounded = 1;
        }
    }
    return grounded;
}

static void step_enemy(int i)
{
    int cls = en_class[i], dx, target_y, maxv;
    int vx = en_vx[i], vy = en_vy[i], fx = en_fx[i], fy = en_fy[i];
    int x = fx >> 4, y = fy >> 4, g = en_ground[i];
    if (en_inv[i] > 0) en_inv[i]--;
    if (en_wing[i] > 0) en_wing[i]--;
    dx = hero_x - x;                    /* caminho curto pelo wrap */
    if (dx > 64) dx -= 128;
    if (dx < -64) dx += 128;
    maxv = 13 + cls * 6 + wave / 3;
    if (respawn_t == 0 && dx > 4) {
        vx += 1 + (cls == 2);
        en_face[i] = 1;
    } else if (respawn_t == 0 && dx < -4) {
        vx -= 1 + (cls == 2);
        en_face[i] = -1;
    }
    vx = clampi(vx, -maxv, maxv);
    target_y = hero_y - cls * 7 + ((i * 13) % 17) - 8;
    if (target_y < 20) target_y = 20;
    if (en_flap[i] > 0) en_flap[i]--;
    if (en_flap[i] <= 0 && (g || (y > target_y && vy > -12))) {
        vy = g ? -34 : clampi(vy - 32, -42, 60);
        g = 0;
        en_wing[i] = 7;
        en_flap[i] = (cls == 2 ? 8 : cls == 1 ? 11 : 15) + rnd(8);
    }
    g = move_body(&fx, &fy, &vx, &vy, g, SPR_H);
    if (g && en_flap[i] < 12)
        en_flap[i] = 12 + rnd(20);
    en_vx[i] = vx; en_vy[i] = vy; en_fx[i] = fx; en_fy[i] = fy;
    en_ground[i] = g;
    if ((fy >> 4) + SPR_H >= 170) {     /* inimigo na lava vira ovo */
        en_state[i] = 0;
        slot_erase(1 + i);
        drop_egg(clampi(fx >> 4, 4, 112), 140, 0);
    }
}

static void step_egg(int i)
{
    int vx = egg_vx[i], vy = egg_vy[i], fx = egg_fx[i], fy = egg_fy[i];
    int was_falling = vy;
    if (--egg_timer[i] <= 0) {          /* chocou: cavaleiro mais forte */
        egg_state[i] = 0;
        slot_erase(5 + i);
        hatches++;
        sfx_start(4);
        spawn_enemy(1 + rnd(2));
        return;
    }
    if (egg_rest[i])
        return;
    if (move_body(&fx, &fy, &vx, &vy, 0, 8)) {
        if (was_falling > 18) {         /* quica na plataforma */
            vy = -was_falling / 2;
            vx /= 2;
        } else {
            vy = vx = 0;
            egg_rest[i] = 1;
        }
    }
    egg_vx[i] = vx; egg_vy[i] = vy; egg_fx[i] = fx; egg_fy[i] = fy;
    if ((fy >> 4) + 8 >= 170) {         /* ovo na lava se perde */
        egg_state[i] = 0;
        slot_erase(5 + i);
    }
}

static int overlap(int ax, int ay, int aw, int ah,
                   int bx, int by, int bw, int bh)
{
    int dx = ax - bx;
    if (dx > 64) dx -= 128;
    if (dx < -64) dx += 128;
    return dx < bw && dx > -aw && ay < by + bh && ay + ah > by;
}

static void collisions(void)
{
    int i, x, y;
    if (respawn_t != 0)
        return;
    for (i = 0; i < EN_MAX; i++) {
        if (!en_state[i] || en_inv[i] > 0)
            continue;
        x = en_fx[i] >> 4;
        y = en_fy[i] >> 4;
        if (!overlap(hero_x + 2, hero_y + 2, 10, 10,
                     x + 2, y + 2, 10, 10))
            continue;
        if (hero_y < y - 2) {           /* lanca mais alta vence */
            joust_wins++;
            add_score((unsigned int)class_pts[en_class[i]]);
            sfx_start(2);
            en_state[i] = 0;
            slot_erase(1 + i);
            drop_egg(clampi(x, 2, 112), y + 4, en_vx[i] / 2);
            hero_vy = clampi(hero_vy - 10, -44, 60);
        } else if (hero_y > y + 2) {
            if (invuln <= 0)
                kill_player(0);
        } else if (joust_cd <= 0) {     /* empate: ricochete */
            hero_vx = hero_x < x ? -22 : 22;
            en_vx[i] = -hero_vx;
            hero_vy = en_vy[i] = -14;
            grounded = en_ground[i] = 0;
            joust_cd = 18;
            en_inv[i] = 18;
            sfx_start(2);
        }
        if (respawn_t != 0)
            return;
    }
    for (i = 0; i < EGG_MAX; i++) {
        if (!egg_state[i])
            continue;
        x = egg_fx[i] >> 4;
        y = egg_fy[i] >> 4;
        if (overlap(hero_x, hero_y, SPR_W, SPR_H, x, y, 8, 8)) {
            egg_state[i] = 0;
            slot_erase(5 + i);
            eggs_collected++;
            if (egg_chain < 4) egg_chain++;
            add_score((unsigned int)(250 * egg_chain));
            sfx_start(3);
        }
    }
    if (ptero_on &&
        overlap(hero_x + 2, hero_y + 2, 10, 10,
                ptero_x + 2, ptero_y + 2, 12, 6)) {
        if (hero_y < ptero_y - 2) {
            add_score(1000);
            sfx_start(2);
            ptero_on = 0;
            slot_erase(9);
        } else if (invuln <= 0) {
            kill_player(0);
        }
    }
}

static void step_hand_ptero(void)
{
    int feet = hero_y + SPR_H;
    int over_lava = hero_x < 22 || hero_x > 100;
    if (!hand_state && respawn_t == 0 && feet > 146 && over_lava) {
        hand_state = 1;
        hand_x = clampi(hero_x + 2, 0, 114);
        hand_y = 168;
        sfx_start(8);
    }
    if (hand_state == 1) {
        hand_x = clampi(hero_x + 2, 0, 114);
        hand_y -= 2;
        if (feet <= 140 || !over_lava)
            hand_state = 2;
        else if (hand_y <= feet + 1) {
            kill_player(1);             /* a mao agarrou */
            return;
        }
    } else if (hand_state == 2) {
        hand_y += 3;
        if (hand_y >= 170) {
            hand_state = 0;
            slot_erase(10);
        }
    }
    if (!ptero_on) {
        if (--ptero_timer <= 0 && respawn_t == 0) {
            ptero_on = 1;
            ptero_vx = rnd(2) ? 24 : -24;
            ptero_fx = (ptero_vx > 0 ? -10 : 124) << 4;
            ptero_fy = clampi(hero_y, 24, 120) << 4;
            ptero_timer = 1400;
            sfx_start(7);
        }
    } else {
        ptero_fx += ptero_vx;
        if (hero_y > (ptero_fy >> 4) + 4)
            ptero_fy += 8;
        else if (hero_y < (ptero_fy >> 4) - 4)
            ptero_fy -= 8;
        ptero_x = ptero_fx >> 4;
        ptero_y = ptero_fy >> 4;
        if (ptero_x < -18 || ptero_x > 134) {
            ptero_on = 0;
            slot_erase(9);
        }
    }
}

static void count_entities(void)
{
    int i;
    enemy_count = egg_count = 0;
    for (i = 0; i < EN_MAX; i++)
        if (en_state[i]) enemy_count++;
    for (i = 0; i < EGG_MAX; i++)
        if (egg_state[i]) egg_count++;
}

static int play_game(void)
{
    int input, edge, i;
    unsigned int last_ticks;
    score = 0;
    lives = 3;
    wave = 1;
    next_extra = 20000U;
    flaps_count = joust_wins = deaths = eggs_collected = hatches = 0;
    rng_state = (unsigned int)(ticks * 2654435761U >> 8) | 1U;
    respawn_player();
    invuln = 60;
    start_wave();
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
            if (to_spawn > 0) {
                count_entities();
                if (enemy_count < 4 && --spawn_t <= 0) {
                    spawn_enemy(wave_class(spawn_idx));
                    spawn_idx++;
                    to_spawn--;
                    spawn_t = 45;
                }
            }
            for (i = 0; i < EN_MAX; i++)
                if (en_state[i])
                    step_enemy(i);
            for (i = 0; i < EGG_MAX; i++)
                if (egg_state[i])
                    step_egg(i);
            step_hand_ptero();
            collisions();
            count_entities();
            if (respawn_t < 0)
                return 0;
            if (to_spawn == 0 && enemy_count == 0 && egg_count == 0) {
                if (++wave_clear_t > 15) {
                    wave++;
                    add_score(1000);
                    sfx_start(6);
                    respawn_player();
                    start_wave();
                }
            } else {
                wave_clear_t = 0;
            }
        }
        draw_hud(0);
        draw_entities();
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    score = 0;
    lives = 3;
    wave = 1;
    hero_fx = 57 << 4;
    hero_fy = (82 - SPR_H) << 4;
    hero_x = 57;
    hero_y = 82 - SPR_H;
    facing = 1;
    wing_t = 1;
    respawn_t = 0;
    invuln = 0;
    {
        static const signed char tx[3] = { 14, 100, 92 };
        static const signed char ty[3] = { 42, 42, 100 };
        int i;
        for (i = 0; i < 3; i++) {
            en_state[i] = 1;
            en_class[i] = i;
            en_fx[i] = tx[i] << 4;
            en_fy[i] = ty[i] << 4;
            en_face[i] = i ? -1 : 1;
            en_wing[i] = 1;
            en_inv[i] = 0;
        }
        en_state[3] = 0;
    }
    egg_state[0] = 1;
    egg_fx[0] = 20 << 4; egg_fy[0] = (112 - 8) << 4;
    egg_timer[0] = 300;
    egg_state[1] = egg_state[2] = egg_state[3] = 0;
    ptero_on = 0;
    hand_state = 0;
    draw_scene();
    draw_text_c(20, "JOUST", COL_RED, 3);
    draw_text_c(18, "JOUST", COL_YELLOW, 3);
    draw_text_c(36, "MC-1000", COL_YELLOW, 2);
    draw_entities();
    rect_fast(0, 156, 128, 36, COL_BLUE);
    draw_text_c(158, "MAIS ALTO VENCE", COL_YELLOW, 1);
    draw_text_c(166, "RECOLHA OS OVOS", COL_GREEN, 1);
    draw_text_c(174, "MARCELO COELHO SILVA", COL_YELLOW, 1);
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
        if ((frame_no & 7) == 0) {
            wing_t = wing_t > 0 ? 0 : 1;
            en_wing[0] = en_wing[1] = en_wing[2] = wing_t;
            draw_entities();
        }
        if ((frame_no & 15) == 0) {
            rect_fast(4, 183, 120, 7, COL_BLUE);
            if ((frame_no >> 4) & 1) {
                if (hi_score > 0) {
                    draw_text(28, 183, "RECORDE", COL_GREEN, 1);
                    draw_num(60, 183, hi_score, 6, COL_YELLOW);
                } else {
                    draw_text_c(183, "M TECLADO - FOGO JOYSTICK",
                                COL_YELLOW, 1);
                }
            }
        }
    }
}
static void game_over_screen(void)
{
    erase_all();
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(28, 88, "PONTOS", COL_GREEN, 1);
    draw_num(60, 88, score, 6, COL_YELLOW);
    draw_text(28, 98, "ONDA", COL_GREEN, 1);
    draw_num(60, 98, (unsigned int)wave, 2, COL_YELLOW);
    draw_text(28, 108, "RECORDE", COL_GREEN, 1);
    draw_num(60, 108, hi_score, 6, COL_YELLOW);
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

/*
 * PRIVATE EYE MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do detetive de carro: dirigir
 * pela cidade com rolagem horizontal ate o endereco indicado,
 * entrar no predio, subir os andares, pegar a pista e o objeto
 * roubado e, por fim, perseguir e prender o ladrao antes de o
 * relogio do caso zerar. Seis casos em sequencia (depois repetem
 * mais dificeis), pontos por pista/objeto/prisao e bonus pelo
 * tempo restante. Nenhum codigo, grafico ou som do cartucho
 * original foi copiado; desenhos e sons sao originais.
 * Credito: Marcelo Coelho Silva.
 * Conjunto MC 1000 Software, pedido de Marcelo em 2026-12-18.
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * (Freeway/H.E.R.O./Keystone Kapers, provados no MAME4droid):
 * modo de jogo (TLOAD), pagina 0x0100 reinicializada, placar
 * espelhado, IRQ da ROM nao encadeada, IRQ propria de 368 Hz,
 * matriz lida direto pelo AY-3-8910 (reg7 reescrito a cada
 * varredura), modo de entrada escolhido por quem comeca e
 * desenho incremental com save-under.
 *
 * Video CG6 (128x192, 4 cores, CSS=0 verde/amarelo/azul/
 * vermelho), porta 0x80=0x98, VRAM em 0x8000. CG6 e o modo
 * certo aqui, sem duvida para o RG6: a cidade pede cor para
 * distinguir de relance predios, portas e placas, o carro do
 * detetive (amarelo), o transito, o detetive (verde), o
 * ladrao (vermelho) e os guardas; a rolagem horizontal usa os
 * 128 de largura com deslocamento da VRAM de 4 em 4 pixels.
 * No RG6 256x192 em 2 cores a rua, os carros e os personagens
 * se confundiriam pela forma.
 *
 * Controles: dirigindo, esquerda/direita acelera, baixo freia,
 * cima/fogo (parado na porta) entra no predio. Dentro,
 * esquerda/direita anda, cima/baixo nas escadas troca de andar,
 * fogo pula e baixo na porta do terreo sai. Teclado: O/P, Q/A,
 * M/espaco. Joystick 1: direcoes e fogo (comecar pelo fogo).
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
#define HUD_H       26
#define WORLD_W     1024
#define NBUILD      8
#define NFLOOR      4
#define DET_W       10
#define DET_H       16
#define CAR_W       20
#define CAR_H       10
#define NTRAF       4
#define NCASE       6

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

/* fonte 3x5 original, empacotada: 5 linhas de 3 bits por glifo */
static const char font_chars[] = " 0123456789ACDEFGHILMNOPQRSTVY-!U:.BJKWXZ";
static const unsigned int font_packed[] = {
    0x0000, 0x7B6F, 0x2C97, 0x73E7, 0x72CF, 0x5BC9, 0x79CF, 0x79EF, 0x7292, 0x7BEF, 0x7BCF, 0x2BED, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396B, 0x5BED, 0x7497, 0x4927, 0x5FED, 0x5FFD, 0x2B6A, 0x6BA4, 0x2B73, 0x6BAD, 0x388E, 0x7492, 0x5B6A, 0x5A92, 0x01C0, 0x2482, 0x5B6F, 0x0410, 0x0002, 0x6BAE, 0x726A, 0x5BAD, 0x5BFD, 0x5AAD, 0x72A7
};
static int glyph_row(int idx, int row)
{
    return (font_packed[idx] >> (12 - row * 3)) & 7;
}


static void draw_text(int x, int y, const char *s, unsigned char c, int scale)
{
    int r, col, idx;
    for (; *s; s++) {
        idx = 0;
        while (font_chars[idx] && font_chars[idx] != *s) idx++;
        for (r = 0; r < 5; r++) {
            int bits = glyph_row(idx, r);
            for (col = 0; col < 3; col++)
                if (bits & (4 >> col)) {
                    if (scale == 1)
                        plot(x + col, y + r, c);
                    else
                        rect_fast(x + col * scale, y + r * scale,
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

static const unsigned char spr_det1[] = { 0x0F, 0x05, 0xFF, 0x55, 0x00, 0x00, 0x3F, 0x15, 0xFF, 0x55, 0xC0, 0x40, 0x03, 0x01, 0xFC, 0x54, 0x00, 0x00, 0x03, 0x01, 0xFC, 0x54, 0x00, 0x00, 0x0F, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x3F, 0x00, 0xFF, 0x00, 0xC0, 0x00, 0xF3, 0x00, 0xFC, 0x00, 0xF0, 0x00, 0xF3, 0x00, 0xFC, 0x00, 0xF0, 0x00, 0x0F, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x03, 0x02, 0xFC, 0xA8, 0x00, 0x00, 0x0F, 0x0A, 0x0F, 0x0A, 0x00, 0x00, 0x3C, 0x28, 0x03, 0x02, 0xC0, 0x80, 0xF0, 0xA0, 0x00, 0x00, 0xF0, 0xA0, 0xF0, 0xA0, 0x00, 0x00, 0x30, 0x20, 0xF0, 0xF0, 0x00, 0x00, 0x30, 0x30, 0xF0, 0xF0, 0x00, 0x00, 0x00, 0x00 }; /* 10x16 wb=3 */
static const unsigned char spr_susp1[] = { 0x0F, 0x0A, 0xFF, 0xAA, 0x00, 0x00, 0x3F, 0x2A, 0xFF, 0xAA, 0xC0, 0x80, 0x03, 0x01, 0xFC, 0x54, 0x00, 0x00, 0x03, 0x01, 0xFC, 0x54, 0x00, 0x00, 0x0F, 0x0F, 0xFF, 0xFF, 0x00, 0x00, 0x3F, 0x3F, 0xFF, 0xFF, 0xC0, 0xC0, 0xF3, 0xF3, 0xFC, 0xFC, 0xF0, 0xF0, 0xF3, 0xF3, 0xFC, 0xFC, 0xF0, 0xF0, 0x0F, 0x0F, 0xFF, 0xFF, 0x00, 0x00, 0x03, 0x02, 0xFC, 0xA8, 0x00, 0x00, 0x0F, 0x0A, 0x0F, 0x0A, 0x00, 0x00, 0x3C, 0x28, 0x03, 0x02, 0xC0, 0x80, 0xF0, 0xA0, 0x00, 0x00, 0xF0, 0xA0, 0xF0, 0xA0, 0x00, 0x00, 0x30, 0x20, 0xF0, 0xF0, 0x00, 0x00, 0x30, 0x30, 0xF0, 0xF0, 0x00, 0x00, 0x00, 0x00 }; /* 10x16 wb=3 */
static const unsigned char spr_guard1[] = { 0x0F, 0x0F, 0xFF, 0xFF, 0x00, 0x00, 0x3F, 0x3F, 0xFF, 0xFF, 0xC0, 0xC0, 0x03, 0x01, 0xFC, 0x54, 0x00, 0x00, 0x03, 0x01, 0xFC, 0x54, 0x00, 0x00, 0x0F, 0x05, 0xFF, 0x55, 0x00, 0x00, 0x3F, 0x15, 0xFF, 0x55, 0xC0, 0x40, 0xF3, 0x51, 0xFC, 0x54, 0xF0, 0x50, 0xF3, 0x51, 0xFC, 0x54, 0xF0, 0x50, 0x0F, 0x05, 0xFF, 0x55, 0x00, 0x00, 0x03, 0x00, 0xFC, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x3C, 0x00, 0x03, 0x00, 0xC0, 0x00, 0xF0, 0x00, 0x00, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x00, 0x00, 0x30, 0x00, 0xF0, 0xF0, 0x00, 0x00, 0x30, 0x30, 0xF0, 0xF0, 0x00, 0x00, 0x00, 0x00 }; /* 10x16 wb=3 */
static const unsigned char spr_car[] = { 0x00, 0x00, 0x3F, 0x15, 0xFC, 0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x55, 0xFF, 0x55, 0xF0, 0x50, 0x00, 0x00, 0x03, 0x01, 0xFF, 0x6A, 0xFF, 0x95, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x05, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xF0, 0x50, 0x3F, 0x15, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFC, 0x54, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x7D, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x7D, 0xF0, 0x50, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0x0F, 0x05, 0x03, 0x03, 0xFC, 0xFC, 0x03, 0x03, 0xFC, 0xFC, 0x00, 0x00, 0x0F, 0x0F, 0xFF, 0xFF, 0x0F, 0x0F, 0xFF, 0xFF, 0x00, 0x00 }; /* 20x10 wb=5 */
static const unsigned char spr_traf_r[] = { 0x00, 0x00, 0x3F, 0x3F, 0xFC, 0xFC, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0, 0xF0, 0x00, 0x00, 0x03, 0x03, 0xFF, 0xD5, 0xFF, 0x7F, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x0F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0, 0xF0, 0x3F, 0x3F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFC, 0xFC, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0, 0xF0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F, 0x0F, 0x03, 0x00, 0xFC, 0x00, 0x03, 0x00, 0xFC, 0x00, 0x00, 0x00, 0x0F, 0x00, 0xFF, 0x00, 0x0F, 0x00, 0xFF, 0x00, 0x00, 0x00 }; /* 20x10 wb=5 */
static const unsigned char spr_item_clue[] = { 0x00, 0x00, 0x00, 0x00, 0x3F, 0x15, 0xFC, 0x54, 0xFF, 0x5A, 0xFF, 0xA5, 0xFF, 0x66, 0xFF, 0x99, 0xFF, 0x69, 0xFF, 0x69, 0xFF, 0x6A, 0xFF, 0xA9, 0x3F, 0x15, 0xFC, 0x54, 0x00, 0x00, 0x00, 0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_item_loot[] = { 0x03, 0x01, 0xC0, 0x40, 0x0F, 0x07, 0xF0, 0xD0, 0x3F, 0x1F, 0xFC, 0xF4, 0xFF, 0x7D, 0xFF, 0x7D, 0x3F, 0x1F, 0xFC, 0xF4, 0x0F, 0x07, 0xF0, 0xD0, 0x03, 0x01, 0xC0, 0x40, 0x00, 0x00, 0x00, 0x00 }; /* 8x8 wb=2 */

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

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: tombo.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 pulo 2 objeto 3 tombo 4 captura 5 fim 6 aviso*/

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

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 10 : (kind == 2) ? 24 :
                 (kind == 3) ? 20 : (kind == 4) ? 60 :
                 (kind == 5) ? 60 : 6;
}

static void sfx_tick(int dt)
{
    int t;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    t = sfx_frames;
    if (sfx_kind == 3) {
        ay_noise(10, 12);                              /* batida */
        ay_tone(0, 320 - t * 6, 10);
    } else if (sfx_kind == 1) {
        ay_tone(0, 60 + t * 18, 10);                   /* pulo */
    } else if (sfx_kind == 6) {
        ay_tone(0, 90, 10);                            /* buzina/aviso */
    } else if (sfx_kind == 5) {
        ay_tone(0, 120 + (60 - t) * 10, 11);           /* fim */
    } else {
        ay_tone(0, 240 - ((sfx_kind == 2 ? 24 : 60) - t) * 4, 11);
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int game_state;      /* 0 titulo 1 dirigindo 2 dentro 3 banner 4 fim */
int case_no;         /* 1..6 */
int cycle_no;        /* voltas completas pelos 6 casos */
int step_no;         /* 0 pista 1 objeto 2 prender */
int need_exit;
int has_clue, has_item;
unsigned int score;
int time_sec;
int car_x, car_v, cam_x;
int inside_addr;     /* predio onde esta (-1 dirigindo) */
int det_x, det_y, det_floor;
int susp_x, susp_y, susp_floor, susp_present;
int item_x, item_floor, item_present;
int arrests, clues_found, items_found, crashes, jumps_count;
int target_building, target_addr;
int traf_x[NTRAF];

static unsigned int hi_score;
static int facing, susp_dir, run_anim, frame_no;
static int car_acc, det_vy, grounded, climbing, climb_t, climb_dir;
static int climb_x0, climb_y0, climb_x1, climb_y1, grav_phase;
static int stun, invuln, drive_stun, item_just;
static int susp_acc, guard_n;
int guard_x[2], guard_floor[2];
static int guard_dir[2], guard_acc[2];
static int traf_acc[NTRAF];
static unsigned int rng_state;

static const unsigned char floor_y[NFLOOR] = { 184, 146, 108, 70 };
static const unsigned char stair_x[3] = { 8, 96, 8 };

struct case_def {
    const char *item;
    unsigned char b[3];
    unsigned char secs;
};
static const struct case_def cases[NCASE] = {
    { "COLAR",  {1, 4, 6}, 150 },
    { "QUADRO", {2, 5, 0}, 150 },
    { "JOIA",   {3, 6, 1}, 140 },
    { "MAPA",   {5, 0, 3}, 140 },
    { "CHAVE",  {6, 2, 7}, 130 },
    { "DISCO",  {7, 3, 5}, 130 }
};

static int addr_of(int building) { return 12 + building * 12; }
static int door_x(int building) { return building * 128 + 56; }

/* save-under: bytes da VRAM sob cada entidade (desenho incremental) */
#define NSAVE 6
static unsigned char save_buf[NSAVE][64];
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_w[NSAVE], save_on[NSAVE];

static void save_under(int slot, int x, int y, int w, int h)
{
    int bx = x >> 2, r;
    unsigned char *dst = save_buf[slot];
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx + w > 32) bx = 32 - w;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    save_h[slot] = (unsigned char)h;
    save_w[slot] = (unsigned char)w;
    save_on[slot] = 1;
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < h; r++, src += 32, dst += w)
        memcpy(dst, src, (unsigned int)w);
}

static void restore_under(int slot)
{
    int r;
    unsigned char *dst;
    const unsigned char *src = save_buf[slot];
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    dst = (unsigned char *)(0x8000 + save_y[slot] * 32 +
                            save_bx[slot]);
    for (r = 0; r < save_h[slot]; r++, dst += 32, src += save_w[slot])
        memcpy(dst, src, save_w[slot]);
}

static void erase_entities(void)
{
    int slot;
    for (slot = NSAVE - 1; slot >= 0; slot--)
        restore_under(slot);
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static void add_score(int points)
{
    score = (unsigned int)((int)score + points);
    if (score > 60000U)
        score = 60000U;
}

static int boxes_overlap(int x1, int y1, int w1, int h1,
                         int x2, int y2, int w2, int h2)
{
    return x1 < x2 + w2 && x2 < x1 + w1 &&
           y1 < y2 + h2 && y2 < y1 + h1;
}

/* rolagem do fundo (y>=HUD_H) de 4 em 4 pixels, byte a byte */
extern void scroll_bg_left(void);
extern void scroll_bg_right(void);
#asm
_scroll_bg_left:
    ld hl,$8000+26*32
    ld a,166
    ld (sc_rows),a
sc_l_row:
    push hl
    ld d,h
    ld e,l
    inc hl
    ld bc,31
    ldir
    pop hl
    ld de,32
    add hl,de
    ld a,(sc_rows)
    dec a
    ld (sc_rows),a
    jr nz,sc_l_row
    ret
_scroll_bg_right:
    ld hl,$8000+26*32
    ld a,166
    ld (sc_rows),a
sc_r_row:
    push hl
    ld de,31
    add hl,de
    ld c,31
sc_r_copy:
    dec hl
    ld a,(hl)
    inc hl
    ld (hl),a
    dec hl
    dec c
    jr nz,sc_r_copy
    pop hl
    ld de,32
    add hl,de
    ld a,(sc_rows)
    dec a
    ld (sc_rows),a
    jr nz,sc_r_row
    ret
sc_rows: db 0
#endasm

/* ---------------- HUD ---------------- */
static int hud_score, hud_time, hud_case, hud_obj;

static void draw_objective(void)
{
    const char *what = step_no == 0 ? "PISTA" :
                       step_no == 1 ? cases[case_no - 1].item :
                                      "LADRAO";
    rect_fast(0, 15, 128, 9, COL_BLUE);
    if (game_state == 2 && need_exit) {
        draw_text(2, 17, "SAIA DO PREDIO", COL_YELLOW, 1);
        return;
    }
    if (game_state == 2 && inside_addr != target_building) {
        draw_text(2, 17, "PREDIO ERRADO", COL_RED, 1);
        return;
    }
    if (game_state == 2) {
        draw_text(2, 17, step_no == 2 ? "PRENDA O" : "PEGUE",
                  COL_YELLOW, 1);
        draw_text(step_no == 2 ? 38 : 26, 17, what, COL_YELLOW, 1);
        return;
    }
    draw_text(2, 17, "VA AO N", COL_YELLOW, 1);
    draw_num(34, 17, (unsigned int)target_addr, 2, COL_YELLOW);
    draw_text(46, 17, what, COL_YELLOW, 1);
}

static void draw_hud(int force)
{
    int obj_key;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 2, 128, 2, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(50, 2, "CASO", COL_GREEN, 1);
        draw_text(74, 2, "TEMPO", COL_GREEN, 1);
        hud_score = hud_time = hud_case = hud_obj = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 20, 5, COL_BLUE);
        draw_num(28, 2, score, 5, COL_YELLOW);
        mirror_score();
    }
    if (case_no != hud_case) {
        hud_case = case_no;
        rect_fast(66, 2, 4, 5, COL_BLUE);
        draw_num(66, 2, (unsigned int)case_no, 1, COL_YELLOW);
    }
    if (time_sec != hud_time) {
        unsigned char c = time_sec <= 15 ? COL_RED : COL_YELLOW;
        hud_time = time_sec;
        rect_fast(98, 2, 20, 5, COL_BLUE);
        draw_num(98, 2, (unsigned int)(time_sec / 60), 1, c);
        draw_text(102, 2, ":", c, 1);
        draw_num(106, 2, (unsigned int)(time_sec % 60), 2, c);
    }
    obj_key = game_state * 100 + step_no * 10 + need_exit * 3 +
              has_clue * 30 + has_item * 40 +
              (inside_addr == target_building ? 1 : 0);
    if (obj_key != hud_obj) {
        hud_obj = obj_key;
        draw_objective();
    }
}

/* ---------------- cidade: rua com rolagem ---------------- */
/* placa do numero: digitos da fonte 3x5, cada coluna = 4 px,
 * cada linha = 2 px; placa em lx 44..83, y 110..121 */
static int sign_pixel(int building, int lx, int y)
{
    int dig = (lx - 44) >> 4;
    int col = ((lx - 44) & 15) >> 2;
    int row = (y - 110) >> 1;
    int d;
    if (dig > 1 || col > 2 || row > 4)
        return 0;
    if (dig == 0) {
        d = building + 1;
    } else {
        d = building * 2 + 2;
        if (d >= 10) d -= 10;
    }
    return (glyph_row(d + 1, row) & (4 >> col)) != 0;
}

/* desenha uma faixa vertical de 4 px da cidade (wx multiplo de 4) */
static void draw_strip(int wx, int sx)
{
    int b = wx >> 7;                    /* predio 0..7 */
    int lx = wx & 127;
    int top = 42 + ((b * 17) % 28);
    unsigned char facade = (b & 1) ? COL_GREEN : COL_RED;
    int wy;
    rect_fast(sx, HUD_H, 4, 150 - HUD_H, COL_BLUE);     /* ceu */
    if (lx >= 8 && lx < 120) {                          /* predio */
        rect_fast(sx, top, 4, 150 - top, facade);
        rect_fast(sx, top, 4, 3, COL_YELLOW);           /* telhado */
        if ((lx & 15) >= 4 && (lx & 15) < 12)           /* janelas */
            for (wy = top + 10; wy < 104; wy += 16)
                rect_fast(sx, wy, 4, 8, COL_BLUE);
        if (lx >= 44 && lx < 84) {                      /* placa */
            rect_fast(sx, 110, 4, 12, COL_YELLOW);
            for (wy = 110; wy < 120; wy += 2)
                if (sign_pixel(b, lx, wy))
                    rect_fast(sx, wy, 4, 2, COL_BLUE);
        }
        if (lx >= 56 && lx < 72) {                      /* porta */
            rect_fast(sx, 124, 4, 26, COL_BLUE);
            if (lx == 56 || lx == 68)
                rect_fast(sx, 124, 4, 26, COL_YELLOW);
            rect_fast(sx, 124, 4, 2, COL_YELLOW);
        }
    } else if (lx >= 120 || lx < 4) {                   /* arvore */
        rect_fast(sx, 112, 4, 30, COL_GREEN);
        rect_fast(sx, 142, 4, 8, COL_RED);
    }
    rect_fast(sx, 150, 4, 6, COL_YELLOW);               /* calcada */
    rect_fast(sx, 156, 4, 2, COL_RED);                  /* meio-fio */
    rect_fast(sx, 158, 4, 24, COL_BLUE);                /* asfalto */
    if ((wx & 31) < 16)
        rect_fast(sx, 168, 4, 2, COL_YELLOW);           /* faixa */
    rect_fast(sx, 182, 4, 10, COL_GREEN);               /* calcada */
}

static void draw_city_scene(void)
{
    int sx;
    draw_hud(1);
    for (sx = 0; sx < 128; sx += 4)
        draw_strip(cam_x + sx, sx);
    memset(save_on, 0, sizeof(save_on));
}

static void draw_drive_entities(void)
{
    int i, sx;
    /* seta piscante sobre a porta-alvo */
    if ((frame_no >> 3) & 1) {
        int tx = door_x(target_building) + 8 - cam_x;
        if (tx >= 4 && tx < 124) {
            save_under(5, tx - 4, 96, 3, 10);
            rect_fast(tx - 1, 96, 3, 5, COL_YELLOW);
            rect_fast(tx - 4, 101, 9, 2, COL_YELLOW);
            rect_fast(tx - 2, 103, 5, 3, COL_YELLOW);
        }
    }
    for (i = 0; i < NTRAF; i++) {
        sx = traf_x[i] - cam_x;
        if (sx < -20 || sx >= 128)
            continue;
        save_under(1 + i, sx - 1, 172, 6, 10);
        blit_sprite(sx, 172, 5, 10, spr_traf_r, 0);
    }
    sx = car_x - cam_x;
    if (!(invuln > 30 && ((frame_no >> 2) & 1))) {
        save_under(0, sx - 1, 172, 6, 10);
        blit_sprite(sx, 172, 5, 10, spr_car, facing < 0);
    }
}

/* ---------------- interior do predio ---------------- */
static void draw_interior_scene(void)
{
    int f, x, i;
    draw_hud(1);
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);    /* parede */
    draw_text(2, 28, "N", COL_YELLOW, 1);
    draw_num(6, 28, (unsigned int)addr_of(inside_addr), 2,
             COL_YELLOW);
    for (f = 0; f < NFLOOR; f++) {
        int feet = floor_y[f];
        rect_fast(0, feet, 128, 4, COL_YELLOW);         /* laje */
        rect_fast(0, feet + 4, 128, 2, COL_GREEN);
        for (x = 16; x < 112; x += 32)                  /* janelas */
            rect_fast(x, feet - 30, 8, 8, COL_YELLOW);
        if (f == 0) {                                   /* saida */
            rect_fast(59, feet - 24, 10, 24, COL_RED);
            rect_fast(59, feet - 24, 10, 2, COL_YELLOW);
            plot(66, feet - 12, COL_YELLOW);
        }
    }
    rect_fast(0, 188, 128, 4, COL_GREEN);
    for (i = 0; i < 3; i++) {                           /* escadas */
        int lo = floor_y[i], ex = stair_x[i];
        rect_fast(ex + 16, floor_y[i + 1], 16, 6, COL_BLUE);
        for (x = 0; x <= 24; x += 2) {
            int y = lo - (x * 38) / 24;
            rect_fast(ex + x, y - 2, 4, 2, COL_GREEN);
            rect_fast(ex + x, y - 10, 2, 1, COL_YELLOW);
        }
    }
    if (item_present)
        blit_sprite(item_x, floor_y[item_floor] - 8, 2, 8,
                    step_no == 0 ? spr_item_clue :
                    spr_item_loot, 0);
    memset(save_on, 0, sizeof(save_on));
}

static void draw_interior_entities(void)
{
    int i;
    for (i = 0; i < guard_n; i++) {
        save_under(2 + i, guard_x[i] - 1,
                   floor_y[guard_floor[i]] - DET_H, 4, 16);
        blit_sprite(guard_x[i], floor_y[guard_floor[i]] - DET_H,
                    3, 16, spr_guard1,
                    guard_dir[i] < 0);
    }
    if (susp_present) {
        save_under(1, susp_x - 1, susp_y, 4, 16);
        blit_sprite(susp_x, susp_y, 3, 16,
spr_susp1,
                    susp_dir < 0);
    }
    if (!(invuln > 30 && ((frame_no >> 2) & 1))) {
        save_under(0, det_x - 1, det_y, 4, 16);
        blit_sprite(det_x, det_y, 3, 16,
spr_det1,
                    facing < 0);
    }
}

/* ---------------- montagem de caso e de interior ---------------- */
static void clamp_cam(void)
{
    cam_x = car_x - 52;
    if (cam_x < 0) cam_x = 0;
    if (cam_x > WORLD_W - 128) cam_x = WORLD_W - 128;
    cam_x &= ~3;
}

static void setup_case(int at_building)
{
    const struct case_def *cs = &cases[case_no - 1];
    int t = cs->secs - cycle_no * 10, i;
    step_no = 0;
    need_exit = 0;
    has_clue = 0;
    has_item = 0;
    target_building = cs->b[0];
    target_addr = addr_of(target_building);
    time_sec = t < 90 ? 90 : t;
    inside_addr = -1;
    game_state = 1;
    car_x = door_x(at_building) - 4;
    car_v = 0;
    car_acc = 0;
    facing = 1;
    drive_stun = 0;
    invuln = 0;
    clamp_cam();
    for (i = 0; i < NTRAF; i++) {
        traf_x[i] = car_x + 220 + i * 260;
        if (traf_x[i] > WORLD_W - 32) traf_x[i] -= WORLD_W - 64;
        traf_acc[i] = 0;
    }
    draw_city_scene();
}

static void enter_building(int building)
{
    int i;
    inside_addr = building;
    game_state = 2;
    det_floor = 0;
    det_x = 59;
    det_y = floor_y[0] - DET_H;
    facing = 1;
    det_vy = 0;
    grounded = 1;
    climbing = 0;
    stun = 0;
    invuln = 0;
    item_present = building == target_building && step_no < 2 &&
                   !need_exit;
    item_floor = (case_no + step_no + building) & 3;
    item_x = 24 + ((building * 37 + case_no * 19 + step_no * 29) & 63);
    susp_present = building == target_building && step_no == 2;
    susp_floor = 1 + (case_no & 1);
    susp_x = 92;
    susp_dir = -1;
    susp_acc = 0;
    susp_y = floor_y[susp_floor] - DET_H;
    guard_n = 1;
    if (case_no >= 3 || cycle_no > 0) guard_n = 2;
    for (i = 0; i < 2; i++) {
        guard_floor[i] = (building + i + 1) & 3;
        guard_x[i] = 16 + i * 40;
        guard_dir[i] = (i & 1) ? -1 : 1;
        guard_acc[i] = 0;
    }
    draw_interior_scene();
}

static void exit_building(void)
{
    int building = inside_addr;
    inside_addr = -1;
    game_state = 1;
    need_exit = 0;
    car_x = door_x(building) - 4;
    car_v = 0;
    car_acc = 0;
    clamp_cam();
    draw_city_scene();
}

/* ---------------- atualizacao: dirigindo ---------------- */
/* devolve 1 se entrou num predio neste passo */
static int update_drive(int input, int edge)
{
    int i;
    if (drive_stun > 0) {
        drive_stun--;
        car_v = 0;
    } else {
        if (input & MOVE_RIGHT) { car_v += 3; facing = 1; }
        if (input & MOVE_LEFT) { car_v -= 3; facing = -1; }
        if (input & MOVE_DOWN) {                /* freio */
            if (car_v > 0) car_v -= 6;
            else if (car_v < 0) car_v += 6;
            if (car_v > -6 && car_v < 6) car_v = 0;
        }
        if (!(input & (MOVE_LEFT | MOVE_RIGHT))) {
            if (car_v > 0) car_v--;
            else if (car_v < 0) car_v++;
        }
        if (car_v > 48) car_v = 48;
        if (car_v < -48) car_v = -48;
    }
    car_acc += car_v;
    car_x += car_acc >> 4;
    car_acc &= 15;
    if (car_x < 4) { car_x = 4; car_v = 0; }
    if (car_x > WORLD_W - 28) { car_x = WORLD_W - 28; car_v = 0; }

    for (i = 0; i < NTRAF; i++) {
        traf_acc[i] += 18 + i * 4;
        traf_x[i] += traf_acc[i] >> 4;
        traf_acc[i] &= 15;
        if (traf_x[i] > WORLD_W - 28) traf_x[i] = 4;
    }
    /* batida na mesma faixa: para, perde 3 s */
    if (invuln <= 0 && drive_stun <= 0)
        for (i = 0; i < NTRAF; i++)
            if (boxes_overlap(car_x + 2, 172, CAR_W - 4, 8,
                              traf_x[i] + 2, 172, CAR_W - 4, 8)) {
                crashes++;
                drive_stun = 36;
                invuln = 100;
                car_v = 0;
                time_sec -= 3;
                if (time_sec < 0) time_sec = 0;
                sfx_start(3);
                break;
            }
    /* entrar: parado na porta, cima ou fogo */
    if ((edge & (MOVE_UP | MOVE_FIRE)) && car_v > -9 && car_v < 9) {
        int b;
        for (b = 0; b < NBUILD; b++) {
            int dc = door_x(b) + 8, cc = car_x + CAR_W / 2;
            if (cc > dc - 14 && cc < dc + 14) {
                sfx_start(6);
                enter_building(b);
                return 1;
            }
        }
        sfx_start(6);                           /* buzina */
    }
    return 0;
}

static void update_camera(void)
{
    int desired = car_x - 52;
    if (desired < 0) desired = 0;
    if (desired > WORLD_W - 128) desired = WORLD_W - 128;
    desired &= ~3;
    if (desired - cam_x > 16 || cam_x - desired > 16) {
        cam_x = desired;
        draw_city_scene();
        return;
    }
    while (cam_x < desired) {
        scroll_bg_left();
        cam_x += 4;
        draw_strip(cam_x + 124, 124);
    }
    while (cam_x > desired) {
        scroll_bg_right();
        cam_x -= 4;
        draw_strip(cam_x, 0);
    }
}

/* ---------------- atualizacao: dentro do predio ---------------- */
static int stair_at(int *dir)
{
    int i, cx = det_x + DET_W / 2;
    for (i = 0; i < 3; i++) {
        if (cx < stair_x[i] - 2 || cx > stair_x[i] + 28)
            continue;
        if (det_floor == i) { *dir = 1; return i; }
        if (det_floor == i + 1) { *dir = -1; return i; }
    }
    return -1;
}

/* devolve 1 se o caso foi resolvido (ladrao preso) */
static int update_interior(int input, int edge)
{
    int i, dir, st;
    run_anim = 0;
    if (climbing) {
        climb_t++;
        det_x = climb_x0 + (climb_x1 - climb_x0) * climb_t / 18;
        det_y = climb_y0 + (climb_y1 - climb_y0) * climb_t / 18;
        run_anim = 1;
        if (climb_t >= 18) {
            det_floor += climb_dir;
            det_x = climb_x1;
            det_y = floor_y[det_floor] - DET_H;
            climbing = 0;
            grounded = 1;
        }
    } else if (stun > 0) {
        stun--;
        det_y = floor_y[det_floor] - DET_H;
    } else {
        st = stair_at(&dir);
        if (grounded && st >= 0 &&
            ((dir > 0 && (input & MOVE_UP)) ||
             (dir < 0 && (input & MOVE_DOWN)))) {
            climbing = 1;
            climb_dir = dir;
            climb_t = 0;
            climb_x0 = det_x;
            climb_y0 = det_y;
            climb_x1 = dir > 0 ? stair_x[st] + 20 : stair_x[st] + 2;
            climb_y1 = floor_y[det_floor + dir] - DET_H;
            facing = dir > 0 ? 1 : -1;
        } else {
            int vx = 0;
            if (input & MOVE_LEFT) { vx = -2; facing = -1; }
            if (input & MOVE_RIGHT) { vx = 2; facing = 1; }
            if (vx != 0 && grounded)
                run_anim = 1;
            det_x += vx;
            if (det_x < 0) det_x = 0;
            if (det_x > 118) det_x = 118;
            if ((edge & MOVE_FIRE) && grounded) {
                grounded = 0;
                det_vy = -6;
                jumps_count++;
                sfx_start(1);
            }
            if ((edge & MOVE_UP) && grounded && st < 0) {
                grounded = 0;
                det_vy = -6;
                jumps_count++;
                sfx_start(1);
            }
            if (!grounded) {
                det_y += det_vy;
                if ((grav_phase++ & 1) == 0 && det_vy < 5)
                    det_vy++;
                if (det_vy >= 0 &&
                    det_y + DET_H >= floor_y[det_floor]) {
                    det_y = floor_y[det_floor] - DET_H;
                    grounded = 1;
                    det_vy = 0;
                }
            } else {
                det_y = floor_y[det_floor] - DET_H;
            }
            /* sair: terreo, na porta, baixo */
            if (det_floor == 0 && grounded && (input & MOVE_DOWN) &&
                det_x > 50 && det_x < 70) {
                sfx_start(6);
                exit_building();
                return 0;
            }
        }
    }

    /* guardas patrulham o andar */
    for (i = 0; i < guard_n; i++) {
        guard_acc[i] += 14 + case_no;
        guard_x[i] += guard_dir[i] * (guard_acc[i] >> 4);
        guard_acc[i] &= 15;
        if (guard_x[i] > 112) { guard_x[i] = 112; guard_dir[i] = -1; }
        if (guard_x[i] < 4) { guard_x[i] = 4; guard_dir[i] = 1; }
    }
    if (invuln <= 0 && stun <= 0 && !climbing)
        for (i = 0; i < guard_n; i++)
            if (guard_floor[i] == det_floor &&
                boxes_overlap(det_x + 1, det_y + 2, DET_W - 2,
                              DET_H - 4, guard_x[i] + 1,
                              floor_y[guard_floor[i]] - DET_H + 2,
                              DET_W - 2, DET_H - 4)) {
                crashes++;
                stun = 36;
                invuln = 100;
                time_sec -= 3;
                if (time_sec < 0) time_sec = 0;
                grounded = 1;
                det_vy = 0;
                det_y = floor_y[det_floor] - DET_H;
                sfx_start(3);
                break;
            }

    /* pista / objeto roubado */
    if (item_present && item_floor == det_floor && !climbing &&
        boxes_overlap(det_x, det_y, DET_W, DET_H,
                      item_x, floor_y[item_floor] - 8, 8, 8)) {
        item_present = 0;
        if (step_no == 0) {
            has_clue = 1;
            clues_found++;
            add_score(200);
        } else {
            has_item = 1;
            items_found++;
            add_score(500);
        }
        step_no++;
        need_exit = 1;
        target_building = cases[case_no - 1].b[step_no];
        target_addr = addr_of(target_building);
        item_just = 1;          /* apaga apos o erase do quadro */
        sfx_start(2);
    }

    /* ladrao foge no andar; encostar prende */
    if (susp_present) {
        int speed = 20 + case_no * 2 + cycle_no * 3;
        if (speed > 36) speed = 36;
        if (susp_floor == det_floor && !climbing) {
            int dx = susp_x - det_x;
            if (dx > -48 && dx < 48)
                susp_dir = dx >= 0 ? 1 : -1;
        }
        susp_acc += speed;
        susp_x += susp_dir * (susp_acc >> 4);
        susp_acc &= 15;
        if (susp_x > 114) { susp_x = 114; susp_dir = -1; }
        if (susp_x < 4) { susp_x = 4; susp_dir = 1; }
        susp_y = floor_y[susp_floor] - DET_H;
        if (boxes_overlap(det_x + 1, det_y + 2, DET_W - 2,
                          DET_H - 4, susp_x + 1, susp_y + 2,
                          DET_W - 2, DET_H - 4))
            return 1;
    }
    return 0;
}

/* ---------------- banner, partida, titulo, fim ---------------- */
static void draw_box(int x, int y, int w, int h)
{
    rect_fast(x, y, w, h, COL_GREEN);
    rect_fast(x + 2, y + 2, w - 4, h - 4, COL_BLUE);
}

static void label_num(int x, int y, const char *label,
                      unsigned int value, int digits)
{
    draw_text(x, y, label, COL_GREEN, 1);
    draw_num(x + (int)strlen(label) * 4 + 4, y, value, digits,
             COL_YELLOW);
}

static void wait_fire(int frames)
{
    int input, prev = 0xFFFF, i;
    for (i = 0; i < frames; i++) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            break;
        prev = input;
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}


static void case_banner(int bonus)
{
    game_state = 3;
    draw_box(10, 60, 108, 72);
    draw_text_c(68, "CASO RESOLVIDO!", COL_YELLOW, 1);
    label_num(24, 94, "BONUS TEMPO", (unsigned int)bonus, 4);
    label_num(24, 104, "PONTOS", score, 5);
    label_num(24, 114, "CASO",
              (unsigned int)(case_no == NCASE ? 1 : case_no + 1), 1);
    sfx_start(4);
    wait_fire(90);
}

static void play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    unsigned int sec_ticks = ticks;

    score = 0;
    case_no = 1;
    cycle_no = 0;
    arrests = 0;
    clues_found = 0;
    items_found = 0;
    crashes = 0;
    jumps_count = 0;
    rng_state = (unsigned int)(ticks + 54321U);
    setup_case(0);

    while (time_sec > 0) {
        int input, dt, step, solved = 0, moved = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        if (dt < 1) dt = 1;
        if (dt > 3) {
            dt = 3;
            last_ticks = now;
        } else {
            last_ticks += (unsigned int)dt * 12U;
        }
        frame_no++;
        input = read_input();
        for (step = 0; step < dt && !solved; step++) {
            int edge = step == 0 ? input & ~prev_input : 0;
            if (game_state == 1) {
                if (update_drive(input, edge))
                    moved = 1;
            } else if (game_state == 2) {
                int before = game_state;
                solved = update_interior(input, edge);
                if (game_state != before)
                    moved = 1;
            }
            if (invuln > 0)
                invuln--;
        }
        prev_input = input;
        if (moved)
            prev_input = 0xFFFF;
        else
            erase_entities();
        if (item_just) {
            item_just = 0;
            rect_fast(item_x - 1, floor_y[item_floor] - 8, 10, 8,
                      COL_BLUE);
        }

        if (now - sec_ticks >= 368U) {
            sec_ticks += 368U;
            time_sec--;
            if (time_sec > 0 && time_sec <= 15)
                sfx_start(6);
        }

        if (solved) {
            int bonus = time_sec * 10;
            int at = inside_addr;
            arrests++;
            add_score(1000 + bonus);
            draw_interior_entities();
            draw_hud(0);
            case_banner(bonus);
            if (case_no == NCASE) {
                case_no = 1;
                cycle_no++;
            } else {
                case_no++;
            }
            setup_case(at);
            prev_input = 0xFFFF;
            last_ticks = ticks;
            sec_ticks = ticks;
            continue;
        }
        if (game_state == 1) {
            update_camera();
            draw_drive_entities();
        } else {
            draw_interior_entities();
        }
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    sound_off();
}

static void draw_title(void)
{
    case_no = 1;
    cycle_no = 0;
    score = 0;
    arrests = 0;
    setup_case(0);
    car_x = 52;
    cam_x = 0;
    draw_city_scene();
    draw_drive_entities();
    rect_fast(8, 32, 112, 54, COL_BLUE);
    rect_fast(8, 32, 112, 2, COL_GREEN);
    rect_fast(8, 84, 112, 2, COL_GREEN);
    draw_text_c(38, "PRIVATE", COL_YELLOW, 2);
    draw_text_c(56, "EYE", COL_YELLOW, 3);
    draw_text_c(76, "MARCELO COELHO SILVA", COL_GREEN, 1);
    draw_text_c(158, "PRENDA O LADRAO A TEMPO", COL_YELLOW, 1);
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    game_state = 0;
    draw_title();
    game_state = 0;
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
            rect_fast(8, 184, 112, 7, COL_GREEN);
            if ((frame_no >> 4) & 1)
                draw_text(6, 185, "M TECLADO FOGO JOYSTICK",
                          COL_BLUE, 1);
        }
    }
}

static void game_over_screen(void)
{
    game_state = 4;
    draw_box(14, 52, 100, 88);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    label_num(30, 98, "PONTOS", score, 5);
    label_num(30, 108, "CASOS", (unsigned int)arrests, 2);
    label_num(30, 118, "RECORDE", hi_score, 5);
    if (score >= hi_score && score > 0)
        draw_text_c(128, "NOVO RECORDE!", COL_RED, 1);
    sfx_start(5);
    wait_fire(30000);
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
    memset((void *)page, 0xFF, 256);
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    memset((void *)MC_RECORD, 0, 16);
    memset((void *)MC_KEY0, 0xFF, 4);
    *MC_JOB = 0xC9;
    *MC_SCOREA = 0;
    *MC_SCOREB = 0;
    *MC_SHAPE0 = 0xFF;
    *MC_JOBM = 0xC9;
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

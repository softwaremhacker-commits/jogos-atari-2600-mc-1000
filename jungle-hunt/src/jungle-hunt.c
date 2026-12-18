/*
 * JUNGLE HUNT MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica das quatro fases em ciclo:
 * balancar nos cipos sobre a floresta, nadar no rio desviando de
 * crocodilos (faca e bolhas de ar), subir a encosta desviando de
 * pedras que rolam e saltar sobre os canibais para resgatar a
 * mocinha na panela, com relogio/bonus, vidas e placar. Nenhum
 * codigo, grafico ou som do cartucho original foi copiado;
 * desenhos e sons sao originais, feitos para o MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall! MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6/HGR porque a leitura das quatro fases e por cor: selva
 *    verde, rio azul, heroi amarelo/vermelho, crocodilos verdes
 *    sobre a agua azul, panela e fogo vermelhos. Em RG6 tudo
 *    seria branco sobre preto e crocodilo/bolha/pedra se
 *    confundiriam; os sprites de 12-16 px cabem nos 128 px.
 *  - Desenho incremental: cenario desenhado uma vez por fase;
 *    entidades com save-under (bytes da VRAM sob o sprite
 *    guardados e restaurados ao apagar).
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (Q pula, A desce/abaixa,
 *    O/P lados, M/espaco acao). Sem isso Q geraria sobe+desce.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: O/P ou joystick lados; Q/cima ou M/fogo pula nos
 * cipos, na encosta e nos canibais e usa a faca no rio; no rio
 * Q/cima e A/baixo nadam; A/baixo abaixa na encosta/canibais.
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
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}}, {':', {0,2,0,2,0}},
    {'B', {6,5,6,5,6}}, {'J', {7,1,1,5,2}}, {0, {0,0,0,0,0}}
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

/* ---------------- sprites originais ---------------- */
static const unsigned char spr_hero_run1[] = { 0x00,0x00,0xFF,0x55,0x00,0x00,0x03,0x01,0xFF,0x55,0xC0,0x40,0x03,0x01,0xFF,0x55,0xC0,0x40,0x00,0x00,0xFF,0x55,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x3F,0x1F,0xFF,0xFF,0xFC,0xF4,0x33,0x13,0xFF,0xFF,0xCC,0xC4,0x00,0x00,0xFF,0xFF,0x00,0x00,0x03,0x02,0xFF,0xAA,0xC0,0x80,0x03,0x02,0xC3,0x82,0xC0,0x80,0x03,0x02,0xC0,0x80,0xF0,0xA0,0x0F,0x0A,0x00,0x00,0x3C,0x28,0x0F,0x0A,0x00,0x00,0x0C,0x08,0x3F,0x3F,0x00,0x00,0x0F,0x0F }; /* 12x14 wb=3 */
static const unsigned char spr_hero_run2[] = { 0x00,0x00,0xFF,0x55,0x00,0x00,0x03,0x01,0xFF,0x55,0xC0,0x40,0x03,0x01,0xFF,0x55,0xC0,0x40,0x00,0x00,0xFF,0x55,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x3F,0x1F,0xFF,0xFF,0xFC,0xF4,0x33,0x13,0xFF,0xFF,0xCC,0xC4,0x00,0x00,0xFF,0xFF,0x00,0x00,0x03,0x02,0xFF,0xAA,0xC0,0x80,0x00,0x00,0xFF,0xAA,0x00,0x00,0x00,0x00,0xC3,0x82,0x00,0x00,0x03,0x02,0xC3,0x82,0xC0,0x80,0x03,0x02,0x00,0x00,0xC0,0x80,0x0F,0x0F,0xC3,0xC3,0xF0,0xF0 }; /* 12x14 wb=3 */
static const unsigned char spr_hero_jump[] = { 0x30,0x10,0xFF,0x55,0x0C,0x04,0x33,0x11,0xFF,0x55,0xCC,0x44,0x03,0x01,0xFF,0x55,0xC0,0x40,0x00,0x00,0xFF,0x55,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0x00,0x00,0xFF,0xFF,0x00,0x00,0x03,0x02,0xFF,0xAA,0xC0,0x80,0x0F,0x0A,0xC3,0x82,0xF0,0xA0,0x0F,0x0A,0x00,0x00,0xF0,0xA0,0x3C,0x28,0x00,0x00,0x3C,0x28,0x3C,0x3C,0x00,0x00,0x0F,0x0F }; /* 12x12 wb=3 */
static const unsigned char spr_swim[] = { 0x00,0x00,0x0F,0x05,0xF0,0x50,0x00,0x00,0x00,0x00,0x3F,0x15,0xFC,0x54,0x3C,0x14,0x0F,0x0F,0xFF,0xF5,0xFF,0x55,0x30,0x10,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0xFC,0xFC,0x00,0x00,0x3F,0x2A,0xFF,0xAA,0xC0,0x80,0x00,0x00,0x0F,0x0A,0x0F,0x0A,0x00,0x00,0x00,0x00,0x3C,0x28,0x03,0x02,0xC0,0x80,0x00,0x00 }; /* 16x8 wb=4 */
static const unsigned char spr_croc[] = { 0x0F,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x3F,0x0C,0xFF,0x00,0xFF,0x00,0xF0,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFC,0x00,0xFF,0x11,0xFF,0x10,0xFF,0x00,0xFC,0x00,0x3F,0x00,0xFF,0x00,0xFF,0x00,0xC0,0x00,0x0C,0x00,0xC3,0x00,0x30,0x00,0xC0,0x00 }; /* 16x6 wb=4 */
static const unsigned char spr_croc_open[] = { 0x0F,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x3F,0x0C,0xFF,0x00,0xFF,0x00,0xF0,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFC,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0x11,0xFF,0x10,0xFF,0x00,0xFC,0x00,0x3F,0x00,0xFF,0x00,0xFF,0x00,0xC0,0x00,0x0C,0x00,0xC3,0x00,0x30,0x00,0xC0,0x00 }; /* 16x7 wb=4 */
static const unsigned char spr_rock[] = { 0x0F,0x0F,0xF0,0xF0,0x3F,0x35,0xFC,0x5C,0xFF,0xDF,0xFF,0xF7,0xFF,0xF7,0xFF,0xFF,0xFF,0xFF,0xFF,0x7F,0xFF,0xDF,0xFF,0xF7,0x3F,0x3F,0xFC,0xFC,0x0F,0x0F,0xF0,0xF0 }; /* 8x8 wb=2 */
static const unsigned char spr_rock_big[] = { 0x00,0x00,0xFF,0xFF,0x00,0x00,0x0F,0x0F,0xFF,0x55,0xF0,0xF0,0x3F,0x37,0xFF,0xFF,0xFC,0xDC,0xFF,0xF7,0xFF,0xFF,0xFF,0xDF,0xFF,0xFF,0xFF,0x7F,0xFF,0xFF,0xFF,0xFF,0xFF,0xF7,0xFF,0xDF,0xFF,0xDF,0xFF,0xFF,0xFF,0xF7,0x3F,0x3D,0xFF,0xFF,0xFC,0x7C,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x00,0x00,0xFF,0xFF,0x00,0x00 }; /* 12x10 wb=3 */
static const unsigned char spr_cannibal[] = { 0x00,0x00,0xFF,0x55,0x00,0x00,0x03,0x01,0xFF,0xFF,0xC0,0x40,0x03,0x01,0xFF,0x55,0xC0,0x40,0x00,0x00,0xFF,0x55,0x00,0x00,0x0F,0x05,0xFF,0x55,0xF3,0x51,0x33,0x11,0xFF,0x55,0xCC,0x44,0x30,0x10,0xFF,0x55,0x0C,0x04,0x00,0x00,0xFF,0xFF,0x00,0x00,0x03,0x03,0xFF,0xFF,0xC0,0xC0,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x03,0x01,0xC3,0x41,0xC0,0x40,0x03,0x01,0xC3,0x41,0xC0,0x40,0x03,0x01,0xC3,0x41,0xC0,0x40,0x0F,0x05,0x00,0x00,0xF0,0x50,0x0F,0x05,0x00,0x00,0xF0,0x50,0x3F,0x15,0x00,0x00,0xFC,0x54 }; /* 12x16 wb=3 */
static const unsigned char spr_monkey[] = { 0x3C,0x14,0x3C,0x14,0x3F,0x15,0xFC,0x54,0x0F,0x07,0xF0,0xD0,0x3F,0x3F,0xFC,0xFC,0xFF,0x7F,0xFF,0xFD,0xCF,0x4F,0xF3,0xF1,0x0C,0x0C,0x30,0x30,0x3C,0x3C,0x3C,0x3C,0x30,0x30,0x0C,0x0C,0xF0,0xF0,0x0F,0x0F }; /* 8x10 wb=2 */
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
 * Canal A: efeitos. Ruido no canal C: respingo/queda.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind; /*1 pulo 2 tesouro 3 tombo 4 morte 5 tronco 6 respingo 7 vitoria*/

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
    static const unsigned char dur[8] = {0,10,36,16,40,8,22,60};
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
    } else if (sfx_kind == 1) {
        ay_tone(0, 60 + sfx_frames * 18, 10);          /* pulo */
    } else if (sfx_kind == 2) {
        ay_tone(0, 191 - ((36 - sfx_frames) / 9) * 32, 11);
    } else if (sfx_kind == 3) {
        ay_tone(0, 300 - sfx_frames * 8, 11);          /* tombo */
    } else if (sfx_kind == 4) {
        ay_tone(0, 100 + (40 - sfx_frames) * 14, 12);  /* morte */
    } else if (sfx_kind == 5) {
        ay_tone(0, 700, 12);                           /* tronco */
    } else if (sfx_kind == 6) {
        ay_noise(8, 12);                               /* respingo */
        ay_tone(0, 400, 6);
    } else {
        ay_tone(0, 255 - ((60 - sfx_frames) / 12) * 40, 11);
    }
}


/* ---------------- estado exposto (smoke le pelo .map) -------- */
int hero_x, hero_y;
unsigned int score;
int lives;
int phase;              /* 0 cipos 1 rio 2 encosta 3 canibais */
int level;
int time_sec;           /* relogio/bonus do ciclo */
int progress;
int goal;
int vines_grabbed;
int crocs_killed;
int bubbles_caught;
int rocks_dodged;
int cannibals_jumped;
int rescues;
int deaths;
int air;
int hero_state;         /* 0 normal/balanco 1 voando p/ cipo 2 caindo */
int swing_phase;
int swing_off;
int entity_count;
int ent0_x, ent0_y, ent0_type;
int jumps_count;
int knife_count;

static unsigned int hi_score;
static signed char facing;
static signed char hero_vy;
static unsigned char grounded;
static unsigned char ducking;
static int invuln;
static int frame_no;
static unsigned char drawn_phase;
static unsigned char air_t;
static unsigned char knife_timer;
static unsigned char spawn_timer;
static unsigned int rng_state;
static unsigned int next_extra;
static unsigned char prev_hero_x;
static unsigned char vine_prev_x, vine_prev_y, vine2_prev_x, vine2_prev_y;
static unsigned char vine_drawn;

#define NENT 5
static signed char ex[NENT];
static unsigned char ey[NENT], etype[NENT], estate[NENT];
/* etype: 0 livre 1 crocodilo 2 pedra 3 canibal 4 bolha 5 macaco */

static const signed char sine64[64] = {
    0,3,5,8,11,14,16,19,21,23,25,26,27,28,28,28,
    28,28,28,27,26,25,23,21,19,16,14,11,8,5,3,0,
    0,-3,-5,-8,-11,-14,-16,-19,-21,-23,-25,-26,-27,-28,-28,-28,
    -28,-28,-28,-27,-26,-25,-23,-21,-19,-16,-14,-11,-8,-5,-3,0
};

/* save-under: 5 bytes de largura (20 px) x 16 linhas por slot */
#define NSAVE 7
static unsigned char save_buf[NSAVE][80];
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_on[NSAVE];

static void save_under(int slot, int x, int y, int h)
{
    int bx = x >> 2, r;
    unsigned char *dst = save_buf[slot];
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx > 27) bx = 27;
    if (y < 0) y = 0;
    if (y + h > 192) h = 192 - y;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    save_h[slot] = (unsigned char)h;
    save_on[slot] = 1;
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < h; r++, src += 32, dst += 5)
        memcpy(dst, src, 5);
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
    for (r = 0; r < save_h[slot]; r++, dst += 32, src += 5)
        memcpy(dst, src, 5);
}

static int rnd(int n)
{
    rng_state = rng_state * 25173U + 13849U;
    return (int)((rng_state >> 8) % (unsigned int)n);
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
    if (score >= next_extra && lives < 5) {
        lives++;
        next_extra += 10000U;
        sfx_start(2);
    }
    mirror_score();
}

static int overlap(int ax, int ay, int aw, int ah,
                   int bx, int by, int bw, int bh)
{
    return ax < bx + bw && ax + aw > bx &&
           ay < by + bh && ay + ah > by;
}

static int spawn_ent(int type, int x, int y, int st)
{
    int i;
    for (i = 0; i < NENT; i++)
        if (!etype[i]) {
            etype[i] = type; ex[i] = x; ey[i] = y; estate[i] = st;
            return i;
        }
    return -1;
}

static void refresh_ent0(void)
{
    int i;
    entity_count = 0;
    ent0_x = -1; ent0_y = -1; ent0_type = 0;
    for (i = 0; i < NENT; i++)
        if (etype[i]) {
            entity_count++;
            if (ent0_type == 0) {
                ent0_x = ex[i]; ent0_y = ey[i]; ent0_type = etype[i];
            }
        }
}

static const char *phase_names[4] = {
    "CIPOS", "RIO", "ENCOSTA", "CANIBAIS"
};

/* ---------------- cenario ---------------- */
static int ground_hill(int x)
{
    return 172 - (x >> 1);
}

/* retangulos do cenario: fase,x,y,w,h,cor (255 termina) */
static const unsigned char bg_rects[] = {
    0,0,14,128,12,0, 0,0,164,128,28,0, 0,2,24,10,6,0, 0,18,24,10,6,0,
    0,34,24,10,6,0, 0,50,24,10,6,0, 0,66,24,10,6,0, 0,82,24,10,6,0,
    0,98,24,10,6,0, 0,114,24,10,6,0, 0,3,40,3,128,3, 0,0,26,10,8,0,
    0,0,32,12,8,0, 0,1,38,8,6,0, 0,119,40,3,128,3, 0,116,26,10,8,0,
    0,114,32,14,8,0, 0,117,38,8,6,0, 0,4,160,7,6,0, 0,16,160,7,6,0,
    0,28,160,7,6,0, 0,40,160,7,6,0, 0,52,160,7,6,0, 0,64,160,7,6,0,
    0,76,160,7,6,0, 0,88,160,7,6,0, 0,100,160,7,6,0, 0,112,160,7,6,0,
    0,8,176,1,1,1, 0,28,176,1,1,1, 0,48,176,1,1,1, 0,68,176,1,1,1,
    0,88,176,1,1,1, 0,108,176,1,1,1, 1,0,14,128,22,0, 1,0,44,128,4,1,
    1,0,48,128,128,2, 1,0,176,128,16,1, 1,5,30,3,18,3, 1,2,16,10,8,0,
    1,0,22,14,8,0, 1,3,28,8,6,0, 1,115,30,3,18,3, 1,112,16,10,8,0,
    1,110,22,14,8,0, 1,113,28,8,6,0, 1,6,58,8,1,1, 1,34,58,8,1,1,
    1,62,58,8,1,1, 1,90,58,8,1,1, 1,118,58,8,1,1, 1,18,74,8,1,1,
    1,46,74,8,1,1, 1,74,74,8,1,1, 1,102,74,8,1,1, 1,6,90,8,1,1,
    1,34,90,8,1,1, 1,62,90,8,1,1, 1,90,90,8,1,1, 1,118,90,8,1,1,
    1,18,106,8,1,1, 1,46,106,8,1,1, 1,74,106,8,1,1, 1,102,106,8,1,1,
    1,6,122,8,1,1, 1,34,122,8,1,1, 1,62,122,8,1,1, 1,90,122,8,1,1,
    1,118,122,8,1,1, 1,18,138,8,1,1, 1,46,138,8,1,1, 1,74,138,8,1,1,
    1,102,138,8,1,1, 1,6,154,8,1,1, 1,34,154,8,1,1, 1,62,154,8,1,1,
    1,90,154,8,1,1, 1,118,154,8,1,1, 1,6,180,5,3,0, 1,24,180,5,3,0,
    1,42,180,5,3,0, 1,60,180,5,3,0, 1,78,180,5,3,0, 1,96,180,5,3,0,
    1,114,180,5,3,0, 2,5,84,3,66,3, 2,2,70,10,8,0, 2,0,76,14,8,0,
    2,3,82,8,6,0, 2,111,44,3,68,3, 2,108,30,10,8,0, 2,106,36,14,8,0,
    2,109,42,8,6,0, 3,0,14,128,10,0, 3,0,168,128,24,1, 3,3,38,3,130,3,
    3,0,24,10,8,0, 3,0,30,12,8,0, 3,1,36,8,6,0, 3,115,38,3,130,3,
    3,112,24,10,8,0, 3,110,30,14,8,0, 3,113,36,8,6,0, 3,4,164,6,5,0,
    3,18,164,6,5,0, 3,32,164,6,5,0, 3,46,164,6,5,0, 3,60,164,6,5,0,
    3,74,164,6,5,0, 3,88,164,6,5,0, 3,102,164,6,5,0, 3,116,164,6,5,0,
    3,104,146,20,4,3, 3,106,150,16,14,3, 3,108,164,12,3,3, 3,111,132,6,6,1,
    3,110,130,8,3,1, 3,112,138,4,8,1, 3,104,168,4,6,3, 3,112,170,4,5,3,
    3,120,168,4,6,3,
    255
};

static void draw_background(void)
{
    int x, y;
    const unsigned char *r;
    rect_fast(0, 0, 128, 192, COL_BLUE);          /* ceu */
    for (r = bg_rects; *r != 255; r += 6)
        if (r[0] == phase)
            rect_fast(r[1], r[2], r[3], r[4], r[5]);
    if (phase == 2)
        for (x = 0; x < 128; x += 4) {            /* encosta */
            y = ground_hill(x);
            rect_fast(x, y, 4, 192 - y, COL_YELLOW);
            rect_fast(x, y, 4, 4, COL_GREEN);
        }
}


/* textos em tabelas paralelas (struct com ponteiro tem padding
 * no sccz80 e desalinharia a tabela): geo = x,y,cor,escala */
static void draw_texts(const unsigned char *geo,
                       const char *const *strs)
{
    for (; *geo != 255; geo += 4, strs++)
        draw_text(geo[0], geo[1], *strs, geo[2], geo[3]);
}

/* ---------------- HUD ---------------- */
static int hud_score, hud_lives, hud_time, hud_bar, hud_air;

static void draw_hud(int force)
{
    int fill;
    if (force) {
        rect_fast(0, 0, 128, 14, COL_BLUE);
        static const unsigned char geo[] = {
            2,2,0,1, 62,2,0,1, 102,2,0,1, 255
        };
        static const char *const strs[] = {
            "PONTOS", "TEMPO", "VIDAS"
        };
        draw_texts(geo, strs);
        hud_score = -1; hud_lives = -1; hud_time = -1;
        hud_bar = -1; hud_air = -1;
        if (phase == 1)
            draw_text(74, 8, "AR", COL_GREEN, 1);
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 24, 5, COL_BLUE);
        draw_num(28, 2, score, 6, COL_YELLOW);
    }
    if (time_sec != hud_time) {
        hud_time = time_sec;
        rect_fast(84, 2, 14, 5, COL_BLUE);
        draw_num(84, 2, (unsigned int)(time_sec < 0 ? 0 : time_sec),
                 3, time_sec <= 10 ? COL_RED : COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(122, 2, 6, 5, COL_BLUE);
        draw_num(122, 2, (unsigned int)lives, 1, COL_YELLOW);
    }
    /* barra de progresso da fase (rodape) */
    fill = goal > 0 ? progress * 100 / goal : 0;
    if (fill > 100) fill = 100;
    if (fill != hud_bar) {
        hud_bar = fill;
        rect_fast(14, 187, 100, 3, COL_BLUE);
        if (fill > 0)
            rect_fast(14, 187, fill, 3, COL_GREEN);
    }
    if (phase == 1) {                              /* barra de ar */
        fill = air * 30 / 100;
        if (fill != hud_air) {
            hud_air = fill;
            rect_fast(92, 8, 34, 3, COL_BLUE);
            if (fill > 0)
                rect_fast(92, 8, fill, 3,
                          air <= 25 ? COL_RED : COL_YELLOW);
        }
    }
}

/* ---------------- desenho das entidades ---------------- */
static void draw_vine_line(int ax, int bx, int by, unsigned char c)
{
    int i, x, y, dx, dy;
    x = ax << 8;
    y = 24 << 8;
    dx = ((bx - ax) << 8) / 8;
    dy = (by - 24) / 8;
    for (i = 0; i < 8; i++) {
        rect_fast(x >> 8, y >> 8, 2, dy + 1, c);
        x += dx;
        y += dy << 8;
    }
}

static void erase_entities(void)
{
    int i;
    restore_under(0);
    for (i = NENT - 1; i >= 0; i--)
        restore_under(i + 1);
    if (vine_drawn) {
        draw_vine_line(44, vine_prev_x, vine_prev_y, COL_BLUE);
        draw_vine_line(94, vine2_prev_x, vine2_prev_y, COL_BLUE);
        vine_drawn = 0;
    }
}

static const unsigned char *spr_by_type[6] = {
    0, spr_croc, spr_rock, spr_cannibal, 0, spr_monkey
};
static const unsigned char spr_wb[6] = { 0, 4, 2, 3, 0, 2 };
static const unsigned char spr_h[6] = { 0, 8, 8, 16, 0, 10 };

static void draw_entities(void)
{
    int i;
    if (phase == 0) {
        int off2 = sine64[(swing_phase + 32) & 63];
        vine_prev_x = hero_x + 5;
        vine_prev_y = hero_y + 2;
        vine2_prev_x = 94 + off2;
        vine2_prev_y = 76 - (off2 < 0 ? -off2 : off2) / 4;
        draw_vine_line(94, vine2_prev_x, vine2_prev_y, COL_GREEN);
        if (hero_state == 0)
            draw_vine_line(44, vine_prev_x, vine_prev_y, COL_GREEN);
        vine_drawn = 1;
    }
    for (i = 0; i < NENT; i++) {
        const unsigned char *spr;
        int wb, h;
        if (!etype[i])
            continue;
        spr = spr_by_type[etype[i]];
        wb = spr_wb[etype[i]];
        h = spr_h[etype[i]];
        if (etype[i] == 1 && estate[i])
            spr = spr_croc_open;
        if (etype[i] == 2 && (estate[i] & 1)) {
            spr = spr_rock_big; wb = 3; h = 10;
        }
        if (spr) {
            save_under(i + 1, ex[i], ey[i], h);
            blit_sprite(ex[i], ey[i], wb, h, spr,
                        etype[i] == 3 && ((frame_no >> 4) & 1));
        } else {                                   /* bolha */
            save_under(i + 1, ex[i], ey[i], 5);
            plot(ex[i] + 1, ey[i], COL_YELLOW);
            plot(ex[i], ey[i] + 1, COL_YELLOW);
            plot(ex[i] + 2, ey[i] + 1, COL_YELLOW);
            plot(ex[i] + 1, ey[i] + 2, COL_YELLOW);
        }
    }
    if (!(invuln > 0 && (frame_no & 2))) {
        save_under(0, hero_x, hero_y, 15);
        if (phase == 1) {
            blit_sprite(hero_x, hero_y, 4, 8, spr_swim,
                        facing < 0);
            if (knife_timer > 0)
                rect_fast(hero_x + 14, hero_y + 3, 5, 2,
                          COL_YELLOW);
        } else if (!grounded && phase != 0) {
            blit_sprite(hero_x, hero_y, 3, 12, spr_hero_jump,
                        facing < 0);
        } else {
            blit_sprite(hero_x, hero_y, 3, 14,
                        ((frame_no >> 2) & 1) && !ducking
                            ? spr_hero_run1 : spr_hero_run2,
                        facing < 0);
        }
    }
    refresh_ent0();
}

static void draw_scene(void)
{
    int i;
    for (i = 0; i < NSAVE; i++)
        save_on[i] = 0;
    vine_drawn = 0;
    draw_background();
    draw_hud(1);
    draw_entities();
}

/* ---------------- preparo da fase ---------------- */
static void banner(const char *s, int frames)
{
    int i;
    rect_fast(24, 78, 80, 22, COL_GREEN);
    rect_fast(26, 80, 76, 18, COL_BLUE);
    draw_text(64 - (int)strlen(s) * 2, 87, s, COL_YELLOW, 1);
    for (i = 0; i < frames; i++) {
        frame_wait();
        frame_no++;
    }
    draw_scene();
}

static void setup_phase(int with_banner)
{
    int i;
    for (i = 0; i < NENT; i++)
        etype[i] = 0;
    hero_state = 0;
    hero_vy = 0;
    grounded = 1;
    ducking = 0;
    facing = 1;
    knife_timer = 0;
    spawn_timer = 40;
    progress = 0;
    drawn_phase = phase;
    if (phase == 0) {
        goal = 5 + level;
        if (goal > 9) goal = 9;
        vines_grabbed = 0;
        swing_phase = 40;
        swing_off = sine64[40];
        hero_x = 44 + swing_off - 5;
        hero_y = 74;
        if (level >= 2)
            spawn_ent(5, 94, 62, 0);               /* macaco */
    } else if (phase == 1) {
        goal = 420;
        hero_x = 16; hero_y = 46;
        air = 100;
    } else if (phase == 2) {
        goal = 520;
        hero_x = 16;
        hero_y = ground_hill(hero_x + 6) - 14;
    } else {
        int n = 1 + level;
        goal = 96;
        if (n > 4) n = 4;
        hero_x = 10; hero_y = 154;
        for (i = 0; i < n; i++)
            spawn_ent(3, 52 + i * 13, 152, 52 + i * 13);
    }
    prev_hero_x = hero_x;
    draw_scene();
    if (with_banner)
        banner(phase_names[phase], 40);
}

/* ---------------- atualizacao por fase ----------------
 * devolve 0 segue, 1 morreu, 2 fase completa, 3 resgate */
static int update_vines(int input, int fire_edge)
{
    int i;
    if (level >= 2) {                              /* macaco */
        for (i = 0; i < NENT; i++)
            if (etype[i] == 5) {
                ex[i] = 90 + sine64[(frame_no / 2 + 32) & 63] / 2;
                ey[i] = 60 + ((frame_no >> 3) & 3);
            }
    }
    if (hero_state == 0) {
        if (input & MOVE_RIGHT)
            swing_phase += 2;
        else if (input & MOVE_LEFT) {
            if (frame_no & 1)
                swing_phase += 1;
        } else
            swing_phase += 1;
        swing_off = sine64[swing_phase & 63];
        hero_x = 44 + swing_off - 5;
        hero_y = 76 - (swing_off < 0 ? -swing_off : swing_off) / 4;
        if (fire_edge) {
            jumps_count++;
            air_t = 0;
            hero_vy = -4;
            /* janela boa: balanco a frente, ainda subindo */
            if (swing_off >= 12 &&
                sine64[(swing_phase + 4) & 63] >= swing_off - 2) {
                hero_state = 1;
                sfx_start(1);
            } else {
                hero_state = 2;
                sfx_start(3);
            }
        }
    } else if (hero_state == 1) {                  /* voando */
        air_t++;
        hero_x += 3;
        hero_y += hero_vy;
        if (hero_vy < 3)
            hero_vy++;
        for (i = 0; i < NENT; i++)
            if (etype[i] == 5 && invuln <= 0 &&
                overlap(hero_x, hero_y, 12, 14, ex[i], ey[i], 8, 10))
                return 1;                          /* macaco derruba */
        if (air_t >= 15) {
            vines_grabbed++;
            progress = vines_grabbed;
            add_score(100);
            sfx_start(2);
            if (vines_grabbed >= goal)
                return 2;
            hero_state = 0;
            swing_phase = 40;
            swing_off = sine64[40];
            hero_x = 44 + swing_off - 5;
            hero_y = 74;
        }
    } else {                                       /* caindo */
        hero_x += 1;
        hero_y += hero_vy;
        if (hero_vy < 6)
            hero_vy++;
        if (hero_y >= 150)
            return 1;
    }
    return 0;
}

static int update_river(int input, int fire_edge)
{
    int i, interval;
    if (input & MOVE_LEFT) { hero_x -= 2; facing = -1; }
    if (input & MOVE_RIGHT) { hero_x += 2; facing = 1; progress++; }
    if (input & MOVE_UP) hero_y -= 2;
    if (input & MOVE_DOWN) hero_y += 2;
    if (hero_x < 2) hero_x = 2;
    if (hero_x > 104) hero_x = 104;
    if (hero_y < 44) hero_y = 44;
    if (hero_y > 164) hero_y = 164;
    progress++;
    if (knife_timer > 0)
        knife_timer--;
    if (fire_edge && knife_timer <= 0) {
        knife_timer = 9;
        knife_count++;
        sfx_start(5);
    }
    if (hero_y <= 48) {
        air += 3;
        if (air > 100) air = 100;
    } else if (frame_no % 5 == 0) {
        air--;
        if (air <= 0)
            return 1;                              /* afogou */
    }
    interval = 105 - level * 10;
    if (interval < 55) interval = 55;
    if (--spawn_timer <= 0) {
        spawn_timer = interval + rnd(40);
        spawn_ent(1, 114, 56 + rnd(4) * 27 + rnd(8), 0);
    }
    if (frame_no % 170 == 0)
        spawn_ent(4, 16 + rnd(92), 168, 0);
    for (i = 0; i < NENT; i++) {
        if (etype[i] == 1) {
            ex[i] -= 1;
            if (level >= 3 && (frame_no & 1))
                ex[i] -= 1;
            estate[i] = ((frame_no / 18 + i) % 3) == 2;
            if (ex[i] < -16) {
                etype[i] = 0;
                continue;
            }
            if (knife_timer > 0 &&
                overlap(hero_x + 12, hero_y,
                        12, 10, ex[i], ey[i], 16, 8)) {
                etype[i] = 0;
                crocs_killed++;
                add_score(100);
                sfx_start(6);
                continue;
            }
            if (invuln <= 0 &&
                overlap(hero_x + 2, hero_y + 1, 12, 7,
                        ex[i] + 1, ey[i] + 1, 14, 6))
                return 1;
        } else if (etype[i] == 4) {
            ey[i] -= 1;
            if (ey[i] < 50) {
                etype[i] = 0;
                continue;
            }
            if (overlap(hero_x, hero_y, 16, 10, ex[i], ey[i], 4, 4)) {
                etype[i] = 0;
                bubbles_caught++;
                air += 35;
                if (air > 100) air = 100;
                add_score(50);
                sfx_start(2);
            }
        }
    }
    if (progress >= goal)
        return 2;
    return 0;
}


/* heroi no chao: lados, abaixar, pular, gravidade ate o piso.
 * floor_y = y do topo do heroi em pe naquele x. */
static void hero_ground_move(int input, int fire_edge, int floor_y)
{
    prev_hero_x = hero_x;
    if (input & MOVE_LEFT) { hero_x -= 2; facing = -1; }
    if (input & MOVE_RIGHT) { hero_x += 2; facing = 1; }
    ducking = (input & MOVE_DOWN) && grounded;
    if (fire_edge && grounded && !ducking) {
        grounded = 0;
        hero_vy = -7;
        jumps_count++;
        sfx_start(1);
    }
    if (!grounded) {
        hero_y += hero_vy;
        hero_vy++;
        if (hero_vy > 0 && hero_y >= floor_y) {
            hero_y = floor_y;
            grounded = 1;
            hero_vy = 0;
        }
    } else {
        hero_y = floor_y;
    }
}

static int update_hill(int input, int fire_edge)
{
    int i, interval;
    if (input & MOVE_RIGHT)
        progress++;
    hero_ground_move(input, fire_edge, ground_hill(hero_x + 6) - 14);
    if (hero_x < 4) hero_x = 4;
    if (hero_x > 96) hero_x = 96;
    if (grounded)
        hero_y = ground_hill(hero_x + 6) - 14;
    progress++;
    interval = 100 - level * 9;
    if (interval < 52) interval = 52;
    if (--spawn_timer <= 0) {
        spawn_timer = interval + rnd(35);
        spawn_ent(2, 118, 0, (rnd(3) == 0) ? 1 : 0);
    }
    for (i = 0; i < NENT; i++) {
        int w, h, bounce, top;
        if (etype[i] != 2)
            continue;
        ex[i] -= 2;
        if (level >= 3 && (frame_no & 1))
            ex[i] -= 1;
        w = (estate[i] & 1) ? 12 : 8;
        h = (estate[i] & 1) ? 10 : 8;
        bounce = sine64[(frame_no * 2 + i * 16) & 63];
        if (bounce < 0) bounce = -bounce;
        bounce = (estate[i] & 1) ? 0 : bounce / 4;
        ey[i] = ground_hill(ex[i] + w / 2) - h - bounce;
        if (ex[i] < -14) {
            etype[i] = 0;
            continue;
        }
        if (!(estate[i] & 2) && ex[i] + w < hero_x) {
            estate[i] |= 2;
            rocks_dodged++;
            add_score(50);
        }
        top = hero_y + (ducking ? 7 : 0);
        if (invuln <= 0 &&
            overlap(hero_x + 2, top, 8, hero_y + 14 - top,
                    ex[i] + 1, ey[i] + 1, w - 2, h - 1))
            return 1;
    }
    if (progress >= goal)
        return 2;
    return 0;
}

static int update_cannibals(int input, int fire_edge)
{
    int i;
    hero_ground_move(input, fire_edge, 154);
    if (hero_x < 2) hero_x = 2;
    if (hero_x > 100) hero_x = 100;
    progress = hero_x;
    for (i = 0; i < NENT; i++) {
        int off;
        if (etype[i] != 3)
            continue;
        off = sine64[(frame_no + i * 17) & 63];
        if (off < 0) off = -off;
        ex[i] = estate[i] + sine64[(frame_no / 3 + i * 21) & 63] / 4;
        ey[i] = 152 - off / 2 - level;
        if (!grounded && prev_hero_x + 6 < ex[i] + 6 &&
            hero_x + 6 >= ex[i] + 6) {
            cannibals_jumped++;
            add_score(100);
            sfx_start(2);
        }
        if (invuln <= 0 &&
            overlap(hero_x + 2, hero_y + 2, 8, 12,
                    ex[i] + 2, ey[i] + 2, 8, 14))
            return 1;
    }
    if (hero_x >= 96)
        return 3;                                  /* resgate! */
    return 0;
}

static int update_game(int input, int fire_edge)
{
    if (phase == 0) return update_vines(input, fire_edge);
    if (phase == 1) return update_river(input, fire_edge);
    if (phase == 2) return update_hill(input, fire_edge);
    return update_cannibals(input, fire_edge);
}

/* ---------------- partida ---------------- */
static int cycle_time(void)
{
    int t = 130 - level * 10;
    return t < 70 ? 70 : t;
}

static int pg_prev;
static unsigned int pg_last, pg_sec;

static void start_phase(void)
{
    setup_phase(1);
    invuln = 45;
    pg_prev = 0xFFFF;
    pg_last = ticks;
    pg_sec = ticks;
}

static int play_game(void)
{

    score = 0;
    lives = 3;
    level = 1;
    phase = 0;
    time_sec = cycle_time();
    vines_grabbed = 0;
    crocs_killed = 0;
    bubbles_caught = 0;
    rocks_dodged = 0;
    cannibals_jumped = 0;
    rescues = 0;
    deaths = 0;
    jumps_count = 0;
    knife_count = 0;
    next_extra = 10000U;
    rng_state = (unsigned int)(ticks + 12345U);
    mirror_score();
    start_phase();

    while (lives > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)((now - pg_last) / 12U);
        pg_last = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;

        if (phase != drawn_phase) {   /* transicao/poke externo */
            start_phase();
            continue;
        }
        input = read_input();
        erase_entities();
        for (step = 0; step < dt && result == 0; step++) {
            int act = (phase == 1) ? MOVE_FIRE
                                   : (MOVE_UP | MOVE_FIRE);
            int fire_edge = step == 0 &&
                ((input & act) && !(pg_prev & act));
            result = update_game(input, fire_edge);
            if (invuln > 0)
                invuln--;
        }
        pg_prev = input;

        if (now - pg_sec >= 368U) {
            pg_sec += 368U;
            time_sec--;
            if (time_sec < 0 && result == 0)
                result = 1;                        /* tempo acabou */
        }
        if (result == 2) {                         /* fase completa */
            phase++;
            sfx_start(7);
            start_phase();
            continue;
        }
        if (result == 3) {                         /* resgate */
            unsigned int bonus = 500U +
                (unsigned int)(time_sec > 0 ? time_sec : 0) * 10U;
            rescues++;
            add_score(bonus);
            level++;
            phase = 0;
            time_sec = cycle_time();
            draw_entities();
            draw_hud(0);
            sfx_start(7);
            banner("RESGATE!", 60);
            start_phase();
            continue;
        }
        if (result == 1) {                         /* morreu */
            int i;
            lives--;
            deaths++;
            draw_entities();
            draw_hud(0);
            sfx_start(4);
            for (i = 0; i < 36; i++) {
                sfx_tick(1);
                frame_wait();
                frame_no++;
            }
            sound_off();
            if (lives <= 0)
                return 0;
            if (time_sec < 30)
                time_sec = 30;
            start_phase();
            invuln = 60;
            continue;
        }
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    return 0;
}

/* ---------------- titulo e fim de jogo ---------------- */
static void draw_title(void)
{
    phase = 0;
    level = 1;
    score = 0;
    lives = 3;
    time_sec = 120;
    invuln = 0;
    setup_phase(0);
    erase_entities();
    swing_phase = 24;                      /* heroi no centro */
    swing_off = sine64[24];
    hero_x = 44 + swing_off - 5;
    hero_y = 69;
    draw_entities();
    rect_fast(0, 0, 128, 14, COL_BLUE);
    rect_fast(0, 150, 128, 42, COL_BLUE);
    {
        static const unsigned char geo[] = {
            29,18,3,3, 29,16,1,3, 41,36,3,3, 41,34,1,3,
            12,152,1,1, 20,160,0,1, 10,168,0,1, 24,178,1,1, 255
        };
        static const char *const strs[] = {
            "JUNGLE", "JUNGLE", "HUNT", "HUNT",
            "CIPOS RIO ENCOSTA CANIBAIS",
            "O P MOVE Q PULA M ACAO",
            "RESGATE A MOCINHA NA PANELA",
            "MARCELO COELHO SILVA"
        };
        draw_texts(geo, strs);
    }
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
        if ((frame_no & 15) == 0) {
            rect_fast(8, 138, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text(12, 139, "M TECLADO - FOGO JOYSTICK",
                          COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(int won)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    {
        static const unsigned char geo[] = {
            21,64,3,2, 21,62,1,2, 30,86,0,1, 30,96,0,1,
            30,106,0,1, 42,122,0,1, 255
        };
        static const char *const strs[] = {
            "FIM DE JOGO", "FIM DE JOGO", "PONTOS", "RESGATES",
            "RECORDE", "FOGO VOLTA"
        };
        draw_texts(geo, strs);
    }
    draw_num(58, 86, score, 6, COL_YELLOW);
    draw_num(66, 96, (unsigned int)rescues, 2, COL_YELLOW);
    draw_num(62, 106, hi_score, 6, COL_YELLOW);
    (void)won;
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
    int won;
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
        won = play_game();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen(won);
    }
    return 0;
}

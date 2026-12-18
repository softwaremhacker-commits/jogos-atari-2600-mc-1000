/*
 * TAPPER MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do garcom que serve cerveja em
 * 4 balcoes: os clientes entram pela porta e avancam pedindo; o
 * garcom enche a caneca segurando o fogo e solta para ela
 * deslizar ate o cliente, que bebe, e empurrado de volta para a
 * porta e devolve a caneca vazia deslizando, para o garcom
 * aparar. Perde vida se um cliente chegar a ponta do balcao, se
 * uma caneca cheia cair no chao (balcao vazio) ou se uma vazia
 * nao for aparada. Gorjetas aparecem no balcao; fases (bar,
 * arena esportiva, punk, espaco) com meta de servidos e
 * velocidade crescente. Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos e sons sao originais,
 * feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 * Conjunto MC 1000 Software.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall!/Keystone Kapers MC-1000, provados no MAME4droid do
 * Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores):
 *    a cena pede cor para distinguir de relance a cerveja e o
 *    tampo do balcao (amarelo), o garcom (avental amarelo,
 *    camisa verde), os clientes (camisas verde/vermelha/amarela)
 *    e a gorjeta dourada; os 4 balcoes empilhados usam a altura
 *    toda dos dois modos, e os 128 de largura bastam para o
 *    deslize da caneca. No RG6 caneca cheia e vazia, garcom e
 *    cliente se confundiriam pela forma. Nao ficou duvida.
 *  - Desenho incremental: a cena e desenhada uma vez por fase;
 *    dentro da fase so as entidades que mudam sao apagadas
 *    (save-under: bytes da VRAM sob o sprite guardados antes de
 *    desenhar e restaurados ao apagar) e redesenhadas.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce de balcao); M/espaco = teclado
 *    (Q sobe, A desce, O apanha gorjeta, M/espaco enche/solta).
 *    Sem isso Q geraria sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: cima/baixo troca de balcao; segurar o fogo enche a
 * caneca e soltar faz deslizar; esquerda apanha a gorjeta do
 * balcao onde o garcom esta.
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
    {'B', {6,5,6,5,6}}, {'J', {7,1,1,5,2}}, {'K', {5,5,6,5,5}},
    {'W', {5,5,7,7,5}}, {'X', {5,5,2,5,5}}, {'Z', {7,1,2,4,7}},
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

/* sprites originais (mascara+dados, 2 bits por pixel) */
static const unsigned char spr_bartender[] = { 0x00,0x00,0xFF,0xFF,0x00,0x00,0x03,0x03,0xFF,0xFF,0xC0,0xC0,0x03,0x01,0xFF,0x55,0xC0,0x40,0x03,0x01,0xFF,0x99,0x00,0x00,0x03,0x01,0xFF,0x55,0xC0,0x40,0x00,0x00,0xFF,0x55,0x00,0x00,0x0F,0x00,0xFF,0x3C,0xF0,0x00,0x3F,0x00,0xFF,0x3C,0xFC,0x00,0x3F,0x04,0xFF,0x55,0xFC,0x14,0x0F,0x01,0xFF,0x55,0xF0,0x40,0x0F,0x01,0xFF,0x55,0xF0,0x40,0x03,0x01,0xFF,0x55,0xC0,0x40,0x03,0x01,0xFF,0x55,0xC0,0x40,0x03,0x02,0xFF,0xAA,0xC0,0x80,0x03,0x02,0xC3,0x82,0xC0,0x80,0x03,0x02,0xC3,0x82,0xC0,0x80,0x0F,0x0A,0xC3,0x82,0xF0,0xA0,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 12x18 wb=3 */
static const unsigned char spr_cust0[] = { 0x0F,0x0F,0xFF,0xFF,0x00,0x00,0x3F,0x3F,0xFF,0xFF,0xC0,0xC0,0x0F,0x05,0xFF,0x55,0x00,0x00,0x0F,0x06,0xFC,0x64,0x00,0x00,0x0F,0x05,0xFF,0x55,0x00,0x00,0x03,0x02,0xFC,0xA8,0x00,0x00,0x3F,0x00,0xFF,0x00,0xC0,0x00,0xFF,0x00,0xFF,0x00,0xF0,0x00,0xFF,0x40,0xFF,0x00,0xF0,0x10,0xFF,0x40,0xFF,0x00,0xF0,0x10,0x3F,0x00,0xFF,0x00,0xC0,0x00,0x0F,0x0A,0xFF,0xAA,0x00,0x00,0x0F,0x0A,0x0F,0x0A,0x00,0x00,0x0F,0x0A,0x0F,0x0A,0x00,0x00,0x0F,0x0A,0x0F,0x0A,0x00,0x00,0x3F,0x2A,0x0F,0x0A,0xC0,0x80 }; /* 10x16 wb=3 */
static const unsigned char spr_cust1[] = { 0x0F,0x00,0xFF,0x00,0x00,0x00,0x3F,0x00,0xFF,0x00,0xC0,0x00,0x0F,0x05,0xFF,0x55,0x00,0x00,0x0F,0x06,0xFC,0x64,0x00,0x00,0x0F,0x05,0xFF,0x55,0x00,0x00,0x03,0x02,0xFC,0xA8,0x00,0x00,0x3F,0x3F,0xFF,0xFF,0xC0,0xC0,0xFF,0xFF,0xFF,0xFF,0xF0,0xF0,0xFF,0x7F,0xFF,0xFF,0xF0,0xD0,0xFF,0x7F,0xFF,0xFF,0xF0,0xD0,0x3F,0x3F,0xFF,0xFF,0xC0,0xC0,0x0F,0x0A,0xFF,0xAA,0x00,0x00,0x0F,0x0A,0x0F,0x0A,0x00,0x00,0x0F,0x0A,0x0F,0x0A,0x00,0x00,0x0F,0x0A,0x0F,0x0A,0x00,0x00,0x3F,0x2A,0x0F,0x0A,0xC0,0x80 }; /* 10x16 wb=3 */
static const unsigned char spr_cust2[] = { 0x0F,0x05,0xFF,0x55,0x00,0x00,0x3F,0x15,0xFF,0x55,0xC0,0x40,0x0F,0x05,0xFF,0x55,0x00,0x00,0x0F,0x06,0xFC,0x64,0x00,0x00,0x0F,0x05,0xFF,0x55,0x00,0x00,0x03,0x03,0xFC,0xFC,0x00,0x00,0x3F,0x00,0xFF,0x00,0xC0,0x00,0xFF,0x00,0xFF,0x00,0xF0,0x00,0xFF,0x40,0xFF,0x00,0xF0,0x10,0xFF,0x40,0xFF,0x00,0xF0,0x10,0x3F,0x00,0xFF,0x00,0xC0,0x00,0x0F,0x0F,0xFF,0xFF,0x00,0x00,0x0F,0x0A,0x0F,0x0A,0x00,0x00,0x0F,0x0A,0x0F,0x0A,0x00,0x00,0x0F,0x0A,0x0F,0x0A,0x00,0x00,0x3F,0x2A,0x0F,0x0A,0xC0,0x80 }; /* 10x16 wb=3 */
static const unsigned char spr_mug_full[] = { 0x3F,0x15,0xFC,0x54,0xFF,0x44,0xFF,0x45,0xFF,0x15,0xFF,0x54,0xFF,0x15,0xFF,0x54,0xFF,0x15,0xFF,0x54,0xFF,0x15,0xFF,0x54,0x3F,0x00,0xFC,0x00,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_mug_empty[] = { 0x3F,0x00,0xFC,0x00,0x00,0x00,0xC0,0x00,0x03,0x00,0x00,0x00,0xC0,0x00,0x03,0x00,0xC0,0x00,0xC0,0x00,0x03,0x00,0x00,0x00,0xC0,0x00,0x03,0x00,0xC0,0x00,0xC0,0x00,0x03,0x00,0x00,0x00,0x3F,0x00,0xFC,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 9x8 wb=3 */
static const unsigned char spr_tip[] = { 0x0F,0x05,0xF0,0x50,0x3F,0x1F,0xFC,0xF4,0xFF,0x77,0xFF,0xDD,0xFF,0x77,0xFF,0xDD,0xFF,0x77,0xFF,0xDD,0xFF,0x77,0xFF,0xDD,0x3F,0x1F,0xFC,0xF4,0x0F,0x05,0xF0,0x50 }; /* 8x8 wb=2 */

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
 * Canal A: efeitos. Ruido no canal C: caneca no chao.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. Sons originais. */
static int sfx_frames;
static int sfx_kind; /*1 deslize 2 serviu 3 quebra 4 fase 5 fim
                        6 gorjeta 7 aparou*/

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
    sfx_frames = (kind == 1) ? 14 : (kind == 2) ? 18 :
                 (kind == 3) ? 26 : (kind == 4) ? 60 :
                 (kind == 5) ? 60 : (kind == 6) ? 24 : 8;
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
        ay_tone(0, 240 - sfx_frames * 10, 9);   /* deslize */
    } else if (sfx_kind == 2) {
        ay_tone(0, 191 - ((18 - sfx_frames) / 6) * 45, 11);
    } else if (sfx_kind == 3) {
        ay_noise(8, 13);                        /* quebra */
        ay_tone(0, 300 - sfx_frames * 5, 10);
    } else if (sfx_kind == 4) {
        ay_tone(0, 255 - ((60 - sfx_frames) / 12) * 40, 11);
    } else if (sfx_kind == 5) {
        ay_tone(0, 120 + (60 - sfx_frames) * 10, 11);  /* fim */
    } else if (sfx_kind == 6) {
        ay_tone(0, (sfx_frames & 4) ? 95 : 64, 11);    /* moeda */
    } else {
        ay_tone(0, 80, 10);                     /* aparou */
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
#define NROW 4
#define MAXCUST 12
#define MAXMUG 8
int bartender_row, bartender_y;
unsigned int score;
int level, lives;
int game_state;        /* 0 titulo 1 jogando 2 banner 3 fim */
int served_total, served_level, quota;
int caught_count, tips_collected, losses;
int filling, fill_level;
int tip_active, tip_row, tip_x, tip_timer;
int spawn_timer;
int cust_state[MAXCUST];   /* 0 fora 1 avancando 2 bebendo */
int cust_x[MAXCUST], cust_row[MAXCUST];
int mug_state[MAXMUG];     /* 0 fora 1 cheia p/ esquerda
                              2 vazia p/ direita */
int mug_x[MAXMUG], mug_row[MAXMUG];

static unsigned int hi_score;
int frame_no;
static int cust_kind[MAXCUST], cust_acc[MAXCUST], cust_drink[MAXCUST];
static int mug_acc[MAXMUG];
static int move_cool, pending_loss;
static int bartender_drawn_y;  /* -1 = precisa desenhar */ /* 1 cliente
        2 caneca cheia caiu 3 vazia caiu */
static unsigned int rng_state, next_extra;

static const unsigned char surf[NROW] = { 50, 92, 134, 176 };
static const char *theme_name[4] = { "BAR", "ARENA", "PUNK",
                                     "ESPACO" };
static const unsigned char theme_wall[4] = { COL_BLUE, COL_GREEN,
                                             COL_BLUE, COL_BLUE };
static const unsigned char theme_panel[4] = { COL_GREEN, COL_RED,
                                              COL_RED, COL_GREEN };

static unsigned int rng(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static int theme(void) { return (level - 1) & 3; }

/* save-under: 0 garcom, 1-12 clientes, 13-20 canecas, 21 gorjeta,
 * 22 caneca enchendo. Bytes da VRAM sob o sprite, restaurados ao
 * apagar (desenho incremental, sem repintar o fundo). */
#define NSAVE 23
static unsigned char save_buf[NSAVE][68];
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_w[NSAVE], save_on[NSAVE];

static void save_under(int slot, int x, int y, int w, int h)
{
    int bx = x >> 2, r;
    unsigned char *dst = save_buf[slot];
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx + w > 32) bx = 32 - w;
    save_bx[slot] = bx;
    save_y[slot] = y;
    save_h[slot] = h;
    save_w[slot] = w;
    save_on[slot] = 1;
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < h; r++, src += 32, dst += w) {
        int c;
        for (c = 0; c < w; c++)
            dst[c] = src[c];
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
    dst = (unsigned char *)(0x8000 + save_y[slot] * 32 +
                            save_bx[slot]);
    for (r = 0; r < save_h[slot]; r++, dst += 32, src += save_w[slot]) {
        int c;
        for (c = 0; c < save_w[slot]; c++)
            dst[c] = src[c];
    }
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
    if (score >= next_extra) {          /* vida extra a cada 10000 */
        next_extra += 10000U;
        if (lives < 9)
            lives++;
        sfx_start(6);
    }
}

/* ---------------- HUD e cena dos balcoes ---------------- */
static int hud_score, hud_lives, hud_level, hud_served;

static void draw_hud(int force)
{
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(2, 8, "VIDAS", COL_GREEN, 1);
        draw_text(56, 2, "FASE", COL_GREEN, 1);
        draw_text(56, 8, "META", COL_GREEN, 1);
        draw_text(92, 2, theme_name[theme()], COL_YELLOW, 1);
        hud_score = hud_lives = hud_level = hud_served = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 20, 5, COL_BLUE);
        draw_num(28, 2, score, 5, COL_YELLOW);
        mirror_score();
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(28, 8, 8, 5, COL_BLUE);
        draw_num(28, 8, lives, 1, COL_YELLOW);
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(76, 2, 12, 5, COL_BLUE);
        draw_num(76, 2, level, 2, COL_YELLOW);
    }
    if (served_level != hud_served) {
        hud_served = served_level;
        rect_fast(76, 8, 20, 5, COL_BLUE);
        draw_num(76, 8, served_level, 2, COL_YELLOW);
        draw_text(84, 8, ":", COL_YELLOW, 1);
        draw_num(88, 8, quota, 2, COL_YELLOW);
    }
}

/* cena inteira: so na troca de fase / titulo / apos perda */
static void draw_scene(void)
{
    int r, x, t = theme();
    bartender_drawn_y = -1;
    save_on[0] = 0;
    draw_hud(1);
    rect_fast(0, HUD_H, 128, 192 - HUD_H, theme_wall[t]);
    for (r = 0; r < NROW; r++) {
        int s = surf[r];
        /* decoracao do tema na parede acima do balcao */
        if (t == 0) {                   /* bar: prateleira/garrafas */
            rect_fast(18, s - 24, 76, 2, COL_GREEN);
            for (x = 20; x < 92; x += 8)
                rect_fast(x, s - 30, 4, 6,
                          ((x >> 3) & 1) ? COL_YELLOW : COL_RED);
        } else if (t == 1) {            /* arena: bandeirinhas */
            for (x = 18; x < 94; x += 10) {
                rect_fast(x, s - 28, 6, 4,
                          ((x / 10) & 1) ? COL_YELLOW : COL_RED);
                plot(x + 2, s - 23, COL_BLUE);
            }
        } else if (t == 2) {            /* punk: cartazes */
            for (x = 20; x < 90; x += 18) {
                rect_fast(x, s - 30, 12, 9, COL_YELLOW);
                rect_fast(x + 2, s - 28, 8, 2, COL_RED);
                rect_fast(x + 2, s - 24, 8, 2, COL_BLUE);
            }
        } else {                        /* espaco: estrelas */
            for (x = 16; x < 96; x += 7)
                plot(x + ((r * 3 + x) % 5), s - 26 - ((x + r) % 7),
                     COL_YELLOW);
            rect_fast(84, s - 30, 8, 8, COL_RED);   /* planeta */
            rect_fast(82, s - 27, 12, 2, COL_YELLOW);
        }
        /* porta dos clientes a esquerda */
        rect_fast(0, s - 20, 13, 20, COL_GREEN);
        rect_fast(2, s - 18, 9, 18, COL_BLUE);
        rect_fast(9, s - 10, 2, 2, COL_YELLOW);
        /* balcao: tampo amarelo, frente do tema, trilho */
        rect_fast(0, s, 118, 3, COL_YELLOW);
        rect_fast(0, s + 3, 118, 11, theme_panel[t]);
        for (x = 4; x < 114; x += 12)
            rect_fast(x, s + 6, 6, 5, COL_BLUE);
        rect_fast(0, s + 14, 118, 2, COL_YELLOW);
        /* barril e torneira a direita */
        rect_fast(120, s - 16, 8, 30, COL_RED);
        rect_fast(120, s - 16, 8, 3, COL_YELLOW);
        rect_fast(120, s + 8, 8, 3, COL_YELLOW);
        rect_fast(114, s - 13, 7, 3, COL_YELLOW);  /* torneira */
        rect_fast(114, s - 10, 2, 3, COL_YELLOW);
    }
}

/* ---------------- entidades: apagar / desenhar ------------------- */
static void erase_entities(void)
{
    int slot;
    if (bartender_y != bartender_drawn_y)
        restore_under(0);               /* garcom (desenhado por ultimo) */
    for (slot = NSAVE - 1; slot >= 1; slot--)
        restore_under(slot);
}

static void draw_entities(void)
{
    int i;
    if (tip_active) {
        int y = surf[tip_row] - 8;
        save_under(21, tip_x - 1, y, 3, 8);
        if ((frame_no >> 2) & 1)
            blit_sprite(tip_x, y, 2, 8, spr_tip, 0);
    }
    for (i = 0; i < MAXCUST; i++) {
        int y;
        if (!cust_state[i])
            continue;
        y = surf[cust_row[i]] - 16 -
            ((cust_state[i] == 1 && ((frame_no + i) & 4)) ? 1 : 0);
        save_under(1 + i, cust_x[i] - 1, y, 4, 17);
        blit_sprite(cust_x[i], y, 3, 16,
                    cust_kind[i] == 0 ? spr_cust0 :
                    cust_kind[i] == 1 ? spr_cust1 : spr_cust2, 0);
        if (cust_state[i] == 2)         /* caneca na mao, bebendo */
            blit_sprite(cust_x[i] + 8, surf[cust_row[i]] - 10,
                        2, 8, spr_mug_full, 0);
    }
    for (i = 0; i < MAXMUG; i++) {
        int y;
        if (!mug_state[i])
            continue;
        y = surf[mug_row[i]] - 8;
        save_under(13 + i, mug_x[i] - 1, y, 3, 8);
        if (mug_state[i] == 1)
            blit_sprite(mug_x[i], y, 2, 8, spr_mug_full, 0);
        else
            blit_sprite(mug_x[i], y, 3, 8, spr_mug_empty, 0);
    }
    if (filling) {                     /* caneca sob a torneira */
        int s = surf[bartender_row];
        int h = 1 + fill_level / 4;
        if (h > 6) h = 6;
        save_under(22, 99, s - 8, 3, 8);
        blit_sprite(100, s - 8, 3, 8, spr_mug_empty, 0);
        rect_fast(101, s - 1 - h, 5, h, COL_YELLOW);
    }
    if (bartender_y != bartender_drawn_y) {
        save_under(0, 104, bartender_y, 3, 18);
        blit_sprite(104, bartender_y, 3, 18, spr_bartender, 0);
        bartender_drawn_y = bartender_y;
    }
}

/* ---------------- fase: montar / reiniciar ---------------- */
static void clear_entities(void)
{
    int i;
    for (i = 0; i < MAXCUST; i++) cust_state[i] = 0;
    for (i = 0; i < MAXMUG; i++) mug_state[i] = 0;
    tip_active = 0;
    filling = 0;
    fill_level = 0;
    pending_loss = 0;
    memset(save_on, 0, sizeof(save_on));
}

static int cust_in_row(int row)
{
    int i, n = 0;
    for (i = 0; i < MAXCUST; i++)
        if (cust_state[i] && cust_row[i] == row)
            n++;
    return n;
}

static void spawn_customer(int row, int x)
{
    int i;
    for (i = 0; i < MAXCUST; i++)
        if (!cust_state[i]) {
            cust_state[i] = 1;
            cust_row[i] = row;
            cust_x[i] = x;
            cust_kind[i] = (int)(rng() % 3);
            cust_acc[i] = 0;
            cust_drink[i] = 0;
            return;
        }
}

static void setup_entities(void)
{
    static const unsigned char start_x[NROW] = { 30, 46, 60, 40 };
    int r;
    clear_entities();
    bartender_row = 1;
    bartender_y = surf[1] - 18;
    move_cool = 0;
    for (r = 0; r < NROW; r++) {
        spawn_customer(r, start_x[r]);
        cust_kind[r] = r % 3;   /* um de cada tipo no comeco */
    }
    spawn_timer = 150;
}

static void setup_level(void)
{
    quota = 8 + level * 2;
    if (quota > 30) quota = 30;
    served_level = 0;
    setup_entities();
    draw_scene();
}

static void spawn_mug(int state, int row, int x)
{
    int i;
    for (i = 0; i < MAXMUG; i++)
        if (!mug_state[i]) {
            mug_state[i] = state;
            mug_row[i] = row;
            mug_x[i] = x;
            mug_acc[i] = 0;
            return;
        }
}

/* ---------------- logica de um passo (30 por segundo) ------------ */
static void serve_customer(int i)
{
    cust_state[i] = 2;
    cust_drink[i] = 24;
    cust_x[i] -= 18;                    /* empurrado p/ a porta */
    if (cust_x[i] < 6) cust_x[i] = 6;
    served_total++;
    served_level++;
    add_score(50);
    sfx_start(2);
    if (!tip_active && (rng() & 3) == 0) {
        tip_active = 1;
        tip_row = cust_row[i];
        tip_x = cust_x[i] + 14;
        if (tip_x > 92) tip_x = 92;
        tip_timer = 300;
    }
}

static void update_step(int input, int edge, int fire_released)
{
    int i, j;
    if (move_cool > 0)
        move_cool--;
    /* garcom troca de balcao (cima/baixo) */
    if ((edge & MOVE_UP) && bartender_row > 0 && move_cool == 0) {
        bartender_row--;
        move_cool = 4;
        filling = 0;
    }
    if ((edge & MOVE_DOWN) && bartender_row < NROW - 1 &&
        move_cool == 0) {
        bartender_row++;
        move_cool = 4;
        filling = 0;
    }
    /* desliza ate o balcao escolhido */
    {
        int target = surf[bartender_row] - 18;
        if (bartender_y < target) {
            bartender_y += 7;
            if (bartender_y > target) bartender_y = target;
        } else if (bartender_y > target) {
            bartender_y -= 7;
            if (bartender_y < target) bartender_y = target;
        }
    }
    /* esquerda apanha a gorjeta do balcao */
    if ((edge & MOVE_LEFT) && tip_active &&
        tip_row == bartender_row) {
        tip_active = 0;
        tips_collected++;
        add_score(1500);
        sfx_start(6);
    }
    /* encher a caneca: segurar o fogo, soltar para deslizar */
    if ((edge & MOVE_FIRE) && !filling) {
        filling = 1;
        fill_level = 0;
    }
    if (filling) {
        if (input & MOVE_FIRE) {
            fill_level++;
            if (fill_level >= 28) {     /* cheia: sai sozinha */
                filling = 0;
                spawn_mug(1, bartender_row, 98);
                sfx_start(1);
            }
        } else if (fire_released) {
            filling = 0;
            if (fill_level >= 5) {
                spawn_mug(1, bartender_row, 98);
                sfx_start(1);
            }
            fill_level = 0;
        }
    }
    /* novos clientes entram pela porta */
    if (--spawn_timer <= 0) {
        int row = (int)(rng() & 3);
        int interval = 115 - level * 8;
        if (interval < 45) interval = 45;
        spawn_timer = interval + (int)(rng() % 40);
        if (cust_in_row(row) < 3) {
            int blocked = 0;
            for (i = 0; i < MAXCUST; i++)
                if (cust_state[i] && cust_row[i] == row &&
                    cust_x[i] < 20)
                    blocked = 1;
            if (!blocked)
                spawn_customer(row, 8);
        }
    }
    /* clientes avancam / bebem / vao embora */
    {
        int active[MAXCUST], na = 0, a;
        for (i = 0; i < MAXCUST; i++)
            if (cust_state[i])
                active[na++] = i;
        for (a = 0; a < na; a++) {
            i = active[a];
        int speed;
        if (!cust_state[i])
            continue;
        if (cust_state[i] == 2) {
            if (--cust_drink[i] <= 0) {
                spawn_mug(2, cust_row[i], cust_x[i] + 10);
                if (cust_x[i] <= 8) {   /* satisfeito, sai */
                    cust_state[i] = 0;
                    add_score(100);
                } else {
                    cust_state[i] = 1;
                }
            }
            continue;
        }
        speed = 5 + level + cust_kind[i];
        if (speed > 15) speed = 15;
        /* fila: nao passa por cima de quem esta na frente */
        for (j = 0; j < na; j++) {
            int jj = active[j];
            if (jj != i && cust_state[jj] &&
                cust_row[jj] == cust_row[i] &&
                cust_x[jj] > cust_x[i] &&
                cust_x[jj] - cust_x[i] < 13)
                speed = 0;
        }
        cust_acc[i] += speed;
        cust_x[i] += cust_acc[i] >> 4;
        cust_acc[i] &= 15;
        if (cust_x[i] >= 94)
            pending_loss = 1;           /* chegou a ponta */
        }
    }
    /* canecas deslizando */
    for (i = 0; i < MAXMUG && !pending_loss; i++) {
        if (!mug_state[i])
            continue;
        if (mug_state[i] == 1) {        /* cheia, p/ a esquerda */
            int best = -1;
            mug_acc[i] += 44;
            mug_x[i] -= mug_acc[i] >> 4;
            mug_acc[i] &= 15;
            for (j = 0; j < MAXCUST; j++)
                if (cust_state[j] == 1 &&
                    cust_row[j] == mug_row[i] &&
                    mug_x[i] < cust_x[j] + 10 &&
                    mug_x[i] + 8 > cust_x[j] &&
                    (best < 0 || cust_x[j] > cust_x[best]))
                    best = j;
            if (best >= 0) {
                mug_state[i] = 0;
                serve_customer(best);
            } else if (mug_x[i] <= 2) {
                mug_state[i] = 0;
                pending_loss = 2;       /* balcao vazio: caiu */
            }
        } else {                        /* vazia, p/ a direita */
            mug_acc[i] += 34;
            mug_x[i] += mug_acc[i] >> 4;
            mug_acc[i] &= 15;
            if (mug_x[i] >= 100 && bartender_row == mug_row[i]) {
                mug_state[i] = 0;
                caught_count++;
                sfx_start(7);
            } else if (mug_x[i] >= 112) {
                mug_state[i] = 0;
                pending_loss = 3;       /* ninguem aparou */
            }
        }
    }
    if (tip_active && --tip_timer <= 0)
        tip_active = 0;
}

/* banner curto (perda de vida / fase cumprida); fogo pula */
static void banner(const char *line1, const char *line2, int kind)
{
    int input, prev = 0xFFFF, i;
    game_state = 2;
    rect_fast(10, 66, 108, 62, COL_GREEN);
    rect_fast(12, 68, 104, 58, COL_BLUE);
    draw_text_c(78, line1, COL_RED, 1);
    draw_text_c(76, line1, COL_YELLOW, 1);
    draw_text_c(90, line2, COL_GREEN, 1);
    draw_text(34, 104, "PONTOS", COL_GREEN, 1);
    draw_num(62, 104, score, 5, COL_YELLOW);
    draw_text(34, 114, "VIDAS", COL_GREEN, 1);
    draw_num(62, 114, lives, 1, COL_YELLOW);
    sfx_start(kind);
    for (i = 0; i < 45; i++) {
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

static const char *loss_line(int reason)
{
    return reason == 1 ? "CLIENTE CHEGOU A PONTA!" :
           reason == 2 ? "CANECA CAIU NO CHAO!" :
                         "CANECA VAZIA CAIU!";
}

/* joga uma partida; termina quando as vidas acabam */
static void play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;

    score = 0;
    level = 1;
    lives = 3;
    served_total = 0;
    caught_count = 0;
    tips_collected = 0;
    losses = 0;
    next_extra = 10000U;
    rng_state = (unsigned int)(ticks + 12345U);
    game_state = 1;
    setup_level();

    while (lives > 0) {
        int input, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        if (dt < 1) dt = 1;
        if (dt > 8) {
            dt = 8;
            last_ticks = now;   /* descarta atraso grande */
        } else {
            last_ticks += (unsigned int)dt * 12U;  /* guarda o resto */
        }
        frame_no++;

        input = read_input();
        erase_entities();
        for (step = 0; step < dt && !pending_loss; step++) {
            int edge = step == 0 ? input & ~prev_input : 0;
            int released = step == 0 &&
                !(input & MOVE_FIRE) && (prev_input & MOVE_FIRE);
            update_step(input, edge, released);
            if (served_level >= quota)
                break;
        }
        prev_input = input;
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();

        if (pending_loss) {
            losses++;
            lives--;
            draw_hud(0);
            banner(loss_line(pending_loss),
                   lives > 0 ? "MENOS UMA VIDA" : "ACABOU A CERVEJA",
                   3);
            if (lives > 0) {
                game_state = 1;
                setup_entities();
                draw_scene();
                prev_input = 0xFFFF;
                last_ticks = ticks;
            }
            continue;
        }
        if (served_level >= quota) {
            add_score(500);
            banner("META CUMPRIDA! BONUS 500",
                   "PROXIMO BALCAO", 4);
            level++;
            game_state = 1;
            setup_level();
            prev_input = 0xFFFF;
            last_ticks = ticks;
        }
    }
    sound_off();
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    level = 1;
    score = 0;
    lives = 3;
    served_level = 0;
    quota = 10;
    rng_state = 999;
    setup_entities();
    /* pose: clientes e uma caneca deslizando no balcao 2 */
    cust_x[0] = 52; cust_x[1] = 30; cust_x[2] = 66; cust_x[3] = 44;
    spawn_mug(1, 2, 84);
    tip_active = 1; tip_row = 3; tip_x = 70;
    draw_scene();
    draw_entities();
    rect_fast(6, 14, 116, 40, COL_BLUE);
    rect_fast(6, 14, 116, 2, COL_GREEN);
    rect_fast(6, 52, 116, 2, COL_GREEN);
    draw_text_c(20, "TAPPER", COL_RED, 3);
    draw_text_c(18, "TAPPER", COL_YELLOW, 3);
    draw_text_c(40, "MC-1000", COL_GREEN, 1);
    rect_fast(0, 150, 104, 42, COL_BLUE);
    draw_text_c(154, "SIRVA OS CLIENTES SEM", COL_YELLOW, 1);
    draw_text_c(161, "DEIXAR CANECA CAIR", COL_YELLOW, 1);
    draw_text_c(170, "Q A BALCAO FOGO ENCHE", COL_GREEN, 1);
    draw_text_c(177, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(30, 140, "RECORDE", COL_GREEN, 1);
        draw_num(62, 140, hi_score, 5, COL_YELLOW);
    }
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    game_state = 0;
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
            rect_fast(8, 184, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text(6, 185, "M TECLADO FOGO JOYSTICK",
                          COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    game_state = 3;
    rect_fast(14, 52, 100, 88, COL_GREEN);
    rect_fast(16, 54, 96, 84, COL_BLUE);
    draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 86, "PONTOS", COL_GREEN, 1);
    draw_num(58, 86, score, 5, COL_YELLOW);
    draw_text(30, 96, "FASE", COL_GREEN, 1);
    draw_num(50, 96, level, 2, COL_YELLOW);
    draw_text(30, 106, "SERVIDOS", COL_GREEN, 1);
    draw_num(66, 106, served_total, 3, COL_YELLOW);
    draw_text(30, 116, "RECORDE", COL_GREEN, 1);
    draw_num(62, 116, hi_score, 5, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(126, "NOVO RECORDE!", COL_RED, 1);
    sfx_start(5);
    for (;;) {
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

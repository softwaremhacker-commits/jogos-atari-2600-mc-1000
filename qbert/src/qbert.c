/*
 * Q*BERT MC-1000 - conversao homebrew para o CCE MC-1000
 * -------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da piramide de cubos: pular de
 * cubo em cubo mudando a cor do topo ate todos ficarem na cor
 * alvo, fugindo das bolas vermelhas e da cobra Coily (que eclode
 * de um ovo e persegue), apanhando bichos verdes que congelam os
 * inimigos e usando os discos laterais para escapar de volta ao
 * topo. Nenhum codigo, grafico ou som do cartucho original foi
 * copiado; desenhos e sons sao originais, feitos para o hardware
 * do MC-1000. No. 31 do catalogo Top 100 do conjunto
 * MC 1000 Software, pedido de Marcelo Coelho Silva.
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
 *    modo certo aqui, e nao o RG6/HGR de 256x192 em 2 cores:
 *    pintar cubos E a mecanica - topo verde -> vermelho ->
 *    amarelo precisa de 3 cores so para os estados do cubo,
 *    fora fundo, faces e personagens. Em 2 cores os estados
 *    teriam de virar padroes e o jogo perderia a leitura.
 *    CSS=0 foi escolhido deliberadamente: azul e o fundo,
 *    verde e o topo inicial, vermelho o intermediario, amarelo
 *    o alvo; as faces laterais sao listradas com azul (verde/azul e
 *    vermelho/azul (sombra) para o topo solido se destacar.
 *    O CSS=1 (buff/ciano/magenta/laranja) daria fundo magenta
 *    e tiraria o verde inicial.
 *  - Desenho incremental: piramide desenhada uma vez por fase;
 *    a cada quadro so as entidades sao apagadas (save-under, na
 *    ordem inversa do desenho) e redesenhadas, e o topo de um
 *    cubo so repinta quando a cor muda.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado. Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - Diagonais: o pulo e sempre diagonal, entao o comando e a
 *    combinacao de duas cardinais - Q+O cima-esquerda, Q+P
 *    cima-direita, A+O baixo-esquerda, A+P baixo-direita no
 *    teclado; diagonal do joystick no modo joystick. Soltar ou
 *    trocar a diagonal para pular de novo (a diagonal apertada
 *    durante o pulo fica guardada e executa ao pousar).
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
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
#define TOP_Y       44          /* centro do cubo do topo */
#define ROW_DY      15
#define DISC_LX     14          /* centros dos discos laterais */
#define DISC_RX     114
#define DISC_Y      100         /* ao lado da fileira 5 (r=4) */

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

/* fonte 3x5 original (a mesma familia dos portes anteriores) */
struct glyph { char ch; unsigned char rows[5]; };
static const struct glyph font[] = {
    {'0', {7,5,5,5,7}}, {'1', {2,6,2,2,7}}, {'2', {7,1,7,4,7}},
    {'3', {7,1,3,1,7}}, {'4', {5,5,7,1,1}}, {'5', {7,4,7,1,7}},
    {'6', {7,4,7,5,7}}, {'7', {7,1,2,2,2}}, {'8', {7,5,7,5,7}},
    {'9', {7,5,7,1,7}},
    {'A', {2,5,7,5,5}}, {'B', {6,5,6,5,6}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'L', {4,4,4,4,7}}, {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}},
    {'O', {2,5,5,5,2}}, {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}},
    {'R', {6,5,6,5,5}}, {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}},
    {'U', {5,5,5,5,7}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}},
    {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {':', {0,2,0,2,0}},
    {'*', {5,2,5,0,0}}, {'+', {0,2,7,2,0}}, {'/', {1,1,2,4,4}},
    {0, {0,0,0,0,0}}
};

static void draw_text1(int x, int y, const char *s, unsigned char c);
#asm
_draw_text1:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)
    ld (dt_c),a
    ld l,(ix+6)
    ld h,(ix+7)
    ld (dt_s),hl
    ld l,(ix+8)
    ld h,(ix+9)
    ld (dt_y),hl
    ld l,(ix+10)
    ld h,(ix+11)
    ld (dt_x),hl
    pop ix
dt_char:
    ld hl,(dt_s)
    ld a,(hl)
    or a
    ret z
    ld (dt_ch),a
    inc hl
    ld (dt_s),hl
    ld hl,_font
dt_search:
    ld a,(hl)
    or a
    jr z,dt_found
    ld a,(dt_ch)
    cp (hl)
    jr z,dt_found
    ld de,6
    add hl,de
    jr dt_search
dt_found:
    inc hl
    ld (dt_rows),hl
    xor a
    ld (dt_r),a
dt_row:
    ld a,(dt_r)
    ld e,a
    ld d,0
    ld hl,(dt_rows)
    add hl,de
    ld a,(hl)
    ld (dt_bits),a
    xor a
    ld (dt_col),a
dt_colloop:
    ld a,(dt_col)
    ld e,a
    ld d,0
    ld hl,dt_masks
    add hl,de
    ld a,(dt_bits)
    and (hl)
    jr z,dt_nextcol
    ld hl,(dt_x)
    ld a,(dt_col)
    ld e,a
    ld d,0
    add hl,de
    ld (plot_x),hl
    ld hl,(dt_y)
    ld a,(dt_r)
    ld e,a
    ld d,0
    add hl,de
    ld (plot_y),hl
    ld a,(dt_c)
    ld (plot_c),a
    call plot_core
dt_nextcol:
    ld a,(dt_col)
    inc a
    ld (dt_col),a
    cp 3
    jr nz,dt_colloop
    ld a,(dt_r)
    inc a
    ld (dt_r),a
    cp 5
    jr nz,dt_row
    ld hl,(dt_x)
    ld de,4
    add hl,de
    ld (dt_x),hl
    jp dt_char
dt_masks: db 4,2,1
dt_x: dw 0
dt_y: dw 0
dt_s: dw 0
dt_rows: dw 0
dt_c: db 0
dt_ch: db 0
dt_r: db 0
dt_col: db 0
dt_bits: db 0
#endasm

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    int r, col;
    const struct glyph *g;
    if (scale == 1) {
        draw_text1(x, y, s, c);
        return;
    }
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

static void draw_text_c(int y, const char *s, unsigned char c,
                        int scale)
{
    int n = 0;
    while (s[n]) n++;
    draw_text((128 - (n * 4 * scale - scale)) / 2, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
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

/* sprites originais 2bpp (mascara+dados) */
static const unsigned char spr_player[] = { 0x00,0x00,0xFF,0xAA,0x00,0x00,0x0F,0x0A,0xFF,0x55,0xF0,0xA0,0x3F,0x26,0xFF,0x55,0xFC,0x98,0x3F,0x25,0xFF,0x55,0xFC,0x58,0x0F,0x09,0xFF,0x55,0xFF,0x7F,0x0F,0x09,0xFF,0x55,0xFC,0xFC,0x3F,0x25,0xFF,0x55,0xC0,0x80,0x3F,0x25,0xFF,0x55,0xC0,0x80,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x3F,0x00,0x00,0x00,0xFC,0x00,0xFC,0xFC,0x00,0x00,0x3F,0x3F }; /* 12x12 wb=3 */
static const unsigned char spr_snake[] = { 0x3F,0x2A,0xC0,0x80,0xFF,0x88,0xF0,0x20,0xFF,0x80,0xFF,0x0F,0x3F,0x2A,0xC0,0x80,0x0F,0x08,0xFC,0x08,0x3F,0x25,0xFC,0x58,0xFF,0x80,0xFF,0x02,0xFF,0x80,0xFF,0x02,0x3F,0x20,0xFC,0x08,0x3C,0x20,0xF0,0x80 }; /* 8x10 wb=2 */
static const unsigned char spr_green[] = { 0x3F,0x2A,0xC0,0x80,0xFF,0x80,0xFC,0x08,0xFF,0x88,0xF0,0x20,0xFF,0x80,0xFC,0x08,0x3F,0x25,0xF0,0x20,0x3F,0x20,0xF0,0x20,0xFF,0x95,0xFC,0x58,0xFF,0x85,0xFC,0x58,0xFF,0x80,0xFC,0x08,0x3C,0x3C,0xF0,0xF0 }; /* 8x10 wb=2 */
static const unsigned char spr_ball[] = { 0x0F,0x0A,0xF0,0xA0,0x3F,0x2D,0xFC,0xF8,0xFF,0xB7,0xFF,0xFE,0xFF,0xBF,0xFF,0xFE,0xFF,0xBF,0xFF,0xFE,0x3F,0x2F,0xFC,0xF8,0x0F,0x0A,0xF0,0xA0,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_egg[] = { 0x0F,0x0D,0xF0,0xD0,0x3F,0x1D,0xFC,0xDC,0xFF,0xDD,0xFF,0xDD,0xFF,0x77,0xFF,0x77,0xFF,0xDD,0xFF,0xDD,0x3F,0x1D,0xFC,0xDC,0x0F,0x0D,0xF0,0xD0,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_disc1[] = { 0x00,0x00,0xFF,0x55,0xFF,0x55,0x00,0x00,0x0F,0x05,0xFF,0xFF,0xFF,0xFF,0xF0,0x50,0x3F,0x1D,0xFF,0x75,0xFF,0xD7,0xFC,0x5C,0x0F,0x05,0xFF,0xFF,0xFF,0xFF,0xF0,0x50,0x00,0x00,0xFF,0x55,0xFF,0x55,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 16x6 wb=4 */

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
    int input = 0, i;
    unsigned char y1 = scan_line(0xFD);
    static const unsigned char keys[4][3] = {
        {0x7F, 0x02, MOVE_LEFT},   /* O */
        {0xFE, 0x04, MOVE_RIGHT},  /* P */
        {0xDF, 0x02, MOVE_FIRE},   /* M */
        {0xEF, 0x08, MOVE_FIRE}    /* espaco */
    };
    if (y1 & 0x02) input |= MOVE_UP;      /* joystick sobe ou I */
    if (y1 & 0x04)                        /* Q = desce do joystick */
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;    /* A */
    if (y1 & 0x08) input |= MOVE_LEFT;    /* joystick esq ou Y */
    if (y1 & 0x10) input |= MOVE_RIGHT;   /* joystick dir ou 1 */
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou 9 */
    if (input_fire_joy) input |= MOVE_FIRE;
    input_fire_key = 0;
    for (i = 0; i < 4; i++)
        if (scan_line(keys[i][0]) & keys[i][1]) {
            input |= keys[i][2];
            if (keys[i][2] == MOVE_FIRE)
                input_fire_key = 1;
        }
    return input;
}

/* diagonal das cardinais: 0 cima-esq 1 cima-dir 2 baixo-esq
 * 3 baixo-dir; -1 = nenhuma diagonal completa */
static int dir_from_input(int input)
{
    if (input & MOVE_UP) {
        if (input & MOVE_LEFT) return 0;
        if (input & MOVE_RIGHT) return 1;
    }
    if (input & MOVE_DOWN) {
        if (input & MOVE_LEFT) return 2;
        if (input & MOVE_RIGHT) return 3;
    }
    return -1;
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

/* ---------------- som (AY-3-8910, efeitos originais) ------------
 * Canal A: efeitos. Ruido no canal C: queda. Mixer 0x5C: IOA
 * saida (bit6=1), IOB entrada (bit7=0), tom A ligado, tons B/C
 * desligados, ruido so no C. A varredura reescreve o reg7. */
static int sfx_frames, sfx_total, sfx_kind;
/* 1 pulo 2 pinta 3 alvo 4 morte 5 verde/coily 6 eclode
 * 7 disco 8 fase completa 9 vida extra */
static const unsigned char sfx_dur[10] =
    {0, 9, 10, 18, 42, 30, 24, 55, 75, 60};

static void ay_write(unsigned char reg, unsigned char val)
{
    z80_outp(0x20, reg);
    z80_outp(0x60, val);
}

static void ay_tone(int period, int vol)
{
    ay_write(0, (unsigned char)(period & 0xFF));
    ay_write(1, (unsigned char)((period >> 8) & 0x0F));
    ay_write(8, (unsigned char)vol);
}

static void ay_noise(int period, int vol)
{
    ay_write(6, (unsigned char)(period & 0x1F));
    ay_write(10, (unsigned char)vol);
}

static void ay_init(void)
{
    int i;
    ay_write(7, AY_MIXER);
    for (i = 0; i < 3; i++) {
        ay_write((unsigned char)(i * 2), 0);
        ay_write((unsigned char)(i * 2 + 1), 0);
        ay_write((unsigned char)(8 + i), 0);
    }
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sound_off(void)
{
    ay_tone(0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sfx_start(int kind)
{
    if (kind == 1 && sfx_frames > 12)
        return;                         /* nao corta efeito maior */
    sfx_kind = kind;
    sfx_frames = sfx_total = sfx_dur[kind];
}

static void sfx_tick(int dt)
{
    static const int sfx_base[10] =
        {0, 324, 170, 170, 110, 255, 420, 330, 255, 191};
    static const signed char sfx_coef[10] =
        {0, -26, 0, -6, 13, -5, -11, -4, -2, -2};
    int e;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        sound_off();
        return;
    }
    e = sfx_total - sfx_frames;         /* quadros decorridos */
    ay_tone(sfx_base[sfx_kind] + sfx_coef[sfx_kind] * e, 11);
    if (sfx_kind == 4 && sfx_frames < 14)
        ay_noise(10, 10);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
unsigned int score;
int lives;
int level;
int player_r, player_c;
int player_state;   /*0 pousado 1 pulando 2 disco 3 caindo 4 morrendo*/
int game_state;     /*0 jogando 1 morrendo 2 fase completa*/
int cubes_done;
int freeze_timer;
int discs_left;
int jumps_count;
int deaths_count;
int falls_count;
unsigned char cube_state[28];
/* entidades: 0-2 bolas vermelhas, 3 Coily, 4 bicho verde.
 * state: 0 fora; bolas/verde 1 ativo; Coily 1 ovo 2 cobra.
 * phase: 0 esperando 1 pulando 2 caindo fora 3 entrando. */
struct Ent {
    signed char state, phase, r, c, t, dur, wait;
    int px, py, sx, sy, tx, ty;
};
struct Ent ents[5];

static unsigned int hi_score;
static int frame_no;
static unsigned int rng_state;
static int player_px, player_py;
static int player_sx, player_sy, player_tx, player_ty;
static int player_t, player_dur, player_nr, player_nc;
static int player_facing;               /* 1 direita, 0 esquerda */
static int pending_dir;
static int disc_side;                   /* disco em uso: 0 esq 1 dir */
static int disc_avail[2];
static int ride_px256, ride_py256, ride_vx, ride_vy;
static int state_timer;
static int coily_lured;
static int ball_timer, coily_timer, green_timer;
static unsigned int next_extra;
static int message_kind;

/* centros dos 28 cubos (fileira r tem r+1 cubos) */
static const unsigned char cube_cx_tab[28] = {
    64, 56,72, 48,64,80, 40,56,72,88, 32,48,64,80,96,
    24,40,56,72,88,104, 16,32,48,64,80,96,112
};
static const unsigned char cube_cy_tab[28] = {
    44, 59,59, 74,74,74, 89,89,89,89, 104,104,104,104,104,
    119,119,119,119,119,119, 134,134,134,134,134,134,134
};
static const unsigned char row_start[8] = {0,1,3,6,10,15,21,28};
static int cube_idx(int r, int c) { return row_start[r] + c; }

/* direcoes: 0 cima-esq 1 cima-dir 2 baixo-esq 3 baixo-dir */
static const signed char dir_dr[4] = {-1, -1, 1, 1};
static const signed char dir_dc[4] = {-1, 0, 0, 1};
static const signed char dir_dx[4] = {-8, 8, -8, 8};
static const signed char dir_dy[4] = {-15, -15, 15, 15};

static int rand8(void)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    rng_state ^= rng_state << 8;
    return (int)(rng_state & 0xFF);
}

/* regra da fase: ciclo de 4 (1 pisada / 2 pisadas / reverte /
 * 2 pisadas e reverte um passo), velocidade cresce sem parar */
static int level_max_state(void)
{
    int m = level & 3;
    return (m == 2 || m == 0) ? 2 : 1;
}
static int level_reverts(void)
{
    int m = level & 3;
    return (m == 3 || m == 0);
}
static int rule_message(void)
{
    if (level_max_state() == 2)
        return level_reverts() ? 3 : 1;
    return level_reverts() ? 2 : 0;
}

static unsigned char top_color(int state)
{
    if (state <= 0)
        return COL_GREEN;
    if (state >= 2 || level_max_state() == 1)
        return COL_YELLOW;
    return COL_RED;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static void draw_message(int force);
static void add_score(int points)
{
    score = (unsigned int)((int)score + points);
    if (score > 60000U)
        score = 60000U;
    if (score >= next_extra) {
        next_extra += 8000U;
        if (lives < 5) {
            lives++;
            message_kind = 8;
            draw_message(1);
            sfx_start(9);
        }
    }
    mirror_score();
}

/* ---------------- desenho incremental ----------------
 * A piramide e desenhada uma vez por fase. A cada quadro so as
 * entidades sao apagadas (save-under, na ordem inversa do
 * desenho) e redesenhadas; topo de cubo so repinta quando muda.
 * Slots: 0 disco em voo, 1-3 bolas, 4 Coily, 5 verde, 6 jogador.
 * Os discos parados sao parte da cena (desenhados uma vez). */
static unsigned char save_buf[248];
static const unsigned char save_off[7] =
    {0, 24, 56, 88, 120, 160, 200};
static unsigned char save_bx[7], save_y[7], save_h[7], save_on[7];
static unsigned char draw_order[7];
static int ndrawn;

static void save_under(int slot, int x, int y, int h)
{
    int bx = x >> 2, r;
    unsigned char *dst = save_buf + save_off[slot];
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx > 28) bx = 28;
    if (y < 0) y = 0;
    if (y > 191) y = 191;
    if (y + h > 192) h = 192 - y;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    save_h[slot] = (unsigned char)h;
    save_on[slot] = 1;
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < h; r++, src += 32, dst += 4) {
        dst[0] = src[0]; dst[1] = src[1];
        dst[2] = src[2]; dst[3] = src[3];
    }
    draw_order[ndrawn++] = (unsigned char)slot;
}

static void erase_entities(void)
{
    int i, r, slot;
    unsigned char *dst;
    const unsigned char *src;
    for (i = ndrawn - 1; i >= 0; i--) {
        slot = draw_order[i];
        if (!save_on[slot])
            continue;
        save_on[slot] = 0;
        dst = (unsigned char *)(0x8000 + save_y[slot] * 32 +
                                save_bx[slot]);
        src = save_buf + save_off[slot];
        for (r = 0; r < save_h[slot]; r++, dst += 32, src += 4) {
            dst[0] = src[0]; dst[1] = src[1];
            dst[2] = src[2]; dst[3] = src[3];
        }
    }
    ndrawn = 0;
}

/* cubo isometrico: topo em losango + faces listradas, em
 * assembly reusando span_small/rect_set_pat do motor (desenhar a
 * piramide em C levava segundos; assim e uma fracao disso) */
static void draw_top_asm(int cx, int cy, int col);
static void draw_cube_asm(int cx, int cy, int col);
#asm
_draw_cube_asm:
    call dc_args
    xor a
    ld (dc_i),a
dc_face:
    ld a,(dc_i)
    ld e,a
    ld d,0
    ld hl,dc_facew
    add hl,de
    ld a,(hl)
    ld (dc_w),a
    ; face esquerda: x=cx-8, largura w+1, verde/azul listrado
    ld hl,(dc_cx)
    ld de,-8
    add hl,de
    ld (span_x),hl
    call dc_span_yw
    ld a,(dc_i)
    and 1
    jr z,dc_left_green
    ld a,2
    jr dc_left_col
dc_left_green:
    xor a
dc_left_col:
    call rect_set_pat
    call span_small
    ; face direita: x=cx+8-w, vermelho/azul listrado
    ld hl,(dc_cx)
    ld de,8
    add hl,de
    ld a,(dc_w)
    ld e,a
    ld d,0
    or a
    sbc hl,de
    ld (span_x),hl
    call dc_span_yw
    ld a,(dc_i)
    and 1
    jr z,dc_right_blue
    ld a,3
    jr dc_right_col
dc_right_blue:
    ld a,2
dc_right_col:
    call rect_set_pat
    call span_small
    ld a,(dc_i)
    inc a
    ld (dc_i),a
    cp 16
    jr nz,dc_face
    jr dc_top
_draw_top_asm:
    call dc_args
dc_top:
    xor a
    ld (dc_i),a
dc_toploop:
    ld a,(dc_i)
    ld e,a
    ld d,0
    ld hl,dc_tophw
    add hl,de
    ld a,(hl)
    ld (dc_w),a
    add a,a
    inc a
    ld (span_w),a
    ld hl,(dc_cx)
    ld a,(dc_w)
    ld e,a
    ld d,0
    or a
    sbc hl,de
    ld (span_x),hl
    ld a,(dc_cy)
    add a,-6
    ld b,a
    ld a,(dc_i)
    add a,b
    ld (span_y),a
    ld a,1
    ld (span_h),a
    ld a,(dc_col)
    call rect_set_pat
    call span_small
    ld a,(dc_i)
    inc a
    ld (dc_i),a
    cp 13
    jr nz,dc_toploop
    ret
dc_args:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+6)
    ld (dc_col),a
    ld a,(ix+8)
    ld (dc_cy),a
    ld l,(ix+10)
    ld h,(ix+11)
    ld (dc_cx),hl
    pop ix
    ret
dc_span_yw:
    ld a,(dc_cy)
    ld b,a
    ld a,(dc_i)
    add a,b
    ld (span_y),a
    ld a,(dc_w)
    inc a
    ld (span_w),a
    ld a,1
    ld (span_h),a
    ret
dc_facew: db 0,1,2,4,5,6,8,8,8,8,8,8,8,8,8,8
dc_tophw: db 0,1,2,4,5,6,8,6,5,4,2,1,0
dc_cx: dw 0
dc_cy: db 0
dc_col: db 0
dc_i: db 0
dc_w: db 0
#endasm

static void draw_top(int idx, int color_override)
{
    draw_top_asm(cube_cx_tab[idx], cube_cy_tab[idx],
                 color_override >= 0 ? color_override :
                 top_color(cube_state[idx]));
}

static void draw_cube(int idx)
{
    draw_cube_asm(cube_cx_tab[idx], cube_cy_tab[idx],
                  top_color(cube_state[idx]));
}

static int hud_score, hud_lives, hud_level, hud_done;
static void draw_hud(int force)
{
    int i;
    if (force) {
        static const unsigned char lx[4] = {2, 62, 2, 62};
        static const unsigned char ly[4] = {2, 2, 8, 8};
        static const char *const lt[4] =
            {"PONTOS", "FASE", "VIDAS", "CUBOS"};
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        for (i = 0; i < 4; i++)
            draw_text(lx[i], ly[i], lt[i], COL_GREEN, 1);
        draw_text(92, 2, "ALVO", COL_GREEN, 1);
        rect_fast(112, 2, 9, 5, COL_YELLOW);
        draw_text(94, 8, "/28", COL_GREEN, 1);
        hud_score = hud_lives = hud_level = hud_done = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 20, 5, COL_BLUE);
        draw_num(28, 2, score, 5, COL_YELLOW);
        mirror_score();
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(80, 2, 8, 5, COL_BLUE);
        draw_num(80, 2, (unsigned int)level, 2, COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(26, 8, 32, 5, COL_BLUE);
        for (i = 0; i < lives && i < 5; i++) {
            rect_fast(26 + i * 7, 8, 4, 3, COL_YELLOW);
            rect_fast(26 + i * 7, 11, 4, 2, COL_GREEN);
        }
    }
    if (cubes_done != hud_done) {
        hud_done = cubes_done;
        rect_fast(86, 8, 8, 5, COL_BLUE);
        draw_num(86, 8, (unsigned int)cubes_done, 2, COL_YELLOW);
    }
}

/* faixa inferior: mensagem + barra do congelamento + dica */
static const char *const msg_text[9] = {
    "PINTE DE AMARELO", "DUAS PISADAS",
    "CUIDADO: REVERTE", "DUAS E REVERTE",
    "VERDE! CONGELADO", "COILY CAIU! +500",
    "FASE COMPLETA!", "DISCO! +100", "VIDA EXTRA!"
};
static const unsigned char msg_color[9] = {
    COL_GREEN, COL_GREEN, COL_GREEN, COL_GREEN, COL_GREEN,
    COL_YELLOW, COL_GREEN, COL_YELLOW, COL_RED
};
static int drawn_message;
static void draw_freeze_bar(void)
{
    int w = freeze_timer >> 1;
    rect_fast(24, 166, 80, 3, COL_GREEN);
    rect_fast(24 + w, 166, 80 - w, 3, COL_BLUE);
}
static void draw_message(int force)
{
    if (!force && message_kind == drawn_message)
        return;
    drawn_message = message_kind;
    rect_fast(0, 156, 128, 16, COL_BLUE);
    draw_text_c(158, msg_text[message_kind],
                msg_color[message_kind], 1);
    if (message_kind == 4 && freeze_timer > 0)
        draw_freeze_bar();
    if (force == 2) {
        rect_fast(0, 172, 128, 20, COL_BLUE);
        draw_text_c(176, "Q+O Q+P A+O A+P", COL_GREEN, 1);
        draw_text_c(184, "DISCO: FILEIRA 5", COL_GREEN, 1);
    }
}

static void draw_scene(void)
{
    int i;
    ndrawn = 0;                         /* cena nova: sem save-under */
    rect_fast(0, 0, 128, 192, COL_BLUE);
    rect_fast(16, 150, 96, 2, COL_GREEN);   /* sombra */
    rect_fast(30, 152, 68, 2, COL_GREEN);
    for (i = 0; i < 28; i++)
        draw_cube(i);
    if (disc_avail[0])
        blit_sprite(DISC_LX - 8, DISC_Y - 3, 4, 6, spr_disc1, 0);
    if (disc_avail[1])
        blit_sprite(DISC_RX - 8, DISC_Y - 3, 4, 6, spr_disc1, 0);
    draw_hud(1);
    drawn_message = -1;
    draw_message(2);
}

/* tipos de sprite: 0 bola 1 ovo 2 cobra 3 verde */
static const unsigned char *const ent_spr[4] =
    {spr_ball, spr_egg, spr_snake, spr_green};
static const unsigned char ent_wb[4] = {2, 2, 2, 2};
static const unsigned char ent_h[4] = {8, 8, 10, 10};
static const unsigned char ent_yoff[4] = {4, 4, 7, 7};

static void draw_entity(int i)
{
    struct Ent *e = &ents[i];
    int kind = i < 3 ? 0 : i == 3 ? (e->state == 1 ? 1 : 2) : 3;
    int x = e->px, y = e->py;
    if (x < 6) x = 6;
    if (x > 122) x = 122;
    if (y > 184) y = 184;
    save_under(1 + i, x - 4, y - ent_yoff[kind], ent_h[kind]);
    blit_sprite(x - 4, y - ent_yoff[kind],
                ent_wb[kind], ent_h[kind], ent_spr[kind],
                kind == 2 && player_px < x);
}

static void draw_player(void)
{
    int x = player_px, y = player_py;
    if (x < 6) x = 6;
    if (x > 122) x = 122;
    if (y > 184) y = 184;
    if (player_state == 2) {            /* disco sob os pes */
        save_under(0, x - 8, y + 4, 6);
        blit_sprite(x - 8, y + 4, 4, 6, spr_disc1, 0);
    }
    save_under(6, x - 6, y - 8, 12);
    blit_sprite(x - 6, y - 8, 3, 12, spr_player,
                player_facing == 0);
}

static void draw_entities(void)
{
    int r, i, player_drawn = 0;
    ndrawn = 0;
    for (r = 0; r < 8; r++) {
        for (i = 0; i < 5; i++)
            if (ents[i].state && ents[i].r == r)
                draw_entity(i);
        if (player_r == r) {
            draw_player();
            player_drawn = 1;
        }
    }
    if (!player_drawn)
        draw_player();
}

/* ---------------- regras ---------------- */
static void recount_cubes(void)
{
    int i, n = 0, mx = level_max_state();
    for (i = 0; i < 28; i++)
        if (cube_state[i] >= mx)
            n++;
    cubes_done = n;
}

static void clear_entities(void)
{
    int i;
    for (i = 0; i < 5; i++)
        ents[i].state = 0;
    coily_lured = 0;
}

static void level_complete(void)
{
    game_state = 2;
    state_timer = 60;
    clear_entities();
    add_score(1000 + 100 * discs_left);
    message_kind = 6;
    draw_message(1);
    sfx_start(8);
}

/* pisada do jogador: avanca a cor (+25), ou reverte um passo
 * nas fases de reversao. */
static void paint_cube(int idx)
{
    int mx = level_max_state();
    if (cube_state[idx] < mx) {
        cube_state[idx]++;
        add_score(25);
        sfx_start(cube_state[idx] >= mx ? 3 : 2);
    } else if (level_reverts()) {
        cube_state[idx]--;
        sfx_start(2);
    }
    draw_top(idx, -1);
    recount_cubes();
    if (cubes_done >= 28)
        level_complete();
}

static void player_to_top(void)
{
    player_r = 0; player_c = 0;
    player_px = 64; player_py = TOP_Y;
    player_state = 0;
    pending_dir = -1;
}

static void setup_level(void)
{
    int i;
    for (i = 0; i < 28; i++)
        cube_state[i] = 0;
    clear_entities();
    disc_avail[0] = disc_avail[1] = 1;
    discs_left = 2;
    freeze_timer = 0;
    player_to_top();
    player_facing = 1;
    ball_timer = 75;
    coily_timer = 540 - level * 30;
    if (coily_timer < 240) coily_timer = 240;
    green_timer = 360;
    message_kind = rule_message();
    game_state = 0;
    recount_cubes();
    draw_scene();
    paint_cube(0);                      /* cubo inicial pintado */
}

static void start_death(int fell)
{
    if (game_state != 0)
        return;
    game_state = 1;
    deaths_count++;
    if (fell)
        falls_count++;
    player_state = 4;
    state_timer = 48;
    freeze_timer = 0;
    sfx_start(4);
}

static void respawn(void)
{
    clear_entities();
    player_to_top();
    ball_timer = 90;
    if (coily_timer < 300) coily_timer = 300;
    if (green_timer < 240) green_timer = 240;
    message_kind = rule_message();
    game_state = 0;
    draw_message(1);
}

static void attempt_hop(int dir)
{
    int nr = player_r + dir_dr[dir];
    int nc = player_c + dir_dc[dir];
    player_facing = (dir == 1 || dir == 3) ? 1 : 0;
    player_sx = player_px; player_sy = player_py;
    player_t = 0; player_dur = 8;
    player_state = 1;
    jumps_count++;
    sfx_start(1);
    if (nr >= 0 && nr < 7 && nc >= 0 && nc <= nr) {
        int idx = cube_idx(nr, nc);
        player_nr = nr; player_nc = nc;
        player_tx = cube_cx_tab[idx];
        player_ty = cube_cy_tab[idx];
        return;
    }
    /* disco: sair pela fileira 5 (r=4) para o lado do disco */
    if (player_r == 4 && dir < 2 && player_c == dir * 4 &&
        disc_avail[dir]) {
        disc_side = dir;
        player_nr = -2;
        player_tx = dir ? DISC_RX : DISC_LX;
        player_ty = DISC_Y - 7;
        return;
    }
    /* fora da piramide: pula e cai */
    player_nr = -1;
    player_tx = player_px + dir_dx[dir];
    player_ty = player_py + dir_dy[dir];
}

static void start_ride(void)
{
    int dur = 55;
    disc_avail[disc_side] = 0;
    discs_left--;
    rect_fast((disc_side ? DISC_RX : DISC_LX) - 8, DISC_Y - 3,
              16, 6, COL_BLUE);         /* apaga o disco parado */
    player_state = 2;
    player_r = 0; player_c = 0;         /* destino: topo */
    player_t = 0; player_dur = dur;
    ride_px256 = player_px << 8;
    ride_py256 = player_py << 8;
    ride_vx = disc_side ? -232 : 232;   /* 50 px em 55 quadros */
    ride_vy = -470;                     /* arco ate o topo */
    add_score(100);
    message_kind = 7;
    draw_message(1);
    sfx_start(7);
    if (ents[3].state == 2)
        coily_lured = 1;               /* cobra vem atras... */
    else if (ents[3].state == 1) {
        ents[3].state = 0;             /* ovo some sem pontos */
        coily_timer = 450;
    }
}

static void finish_ride(void)
{
    int i;
    player_px = 64; player_py = TOP_Y;
    player_state = 0;
    for (i = 0; i < 3; i++)
        ents[i].state = 0;              /* bolas recomecam */
    ents[4].state = 0;
    ball_timer = 90;
    if (green_timer < 240) green_timer = 240;
    paint_cube(0);
}

static void update_player(int dt)
{
    if (player_state == 1) {            /* pulando */
        player_t += dt;
        if (player_t >= player_dur) {
            player_px = player_tx; player_py = player_ty;
            if (player_nr == -2) {
                start_ride();
            } else if (player_nr == -1) {
                start_death(1);
                player_state = 3;       /* caindo fora */
            } else {
                player_r = player_nr; player_c = player_nc;
                player_state = 0;
                paint_cube(cube_idx(player_r, player_c));
                if (game_state == 0 && pending_dir >= 0) {
                    int d = pending_dir;
                    pending_dir = -1;
                    attempt_hop(d);
                }
            }
        } else {
            player_px = player_sx +
                ((player_tx - player_sx) * player_t >> 3);
            player_py = player_sy +
                ((player_ty - player_sy) * player_t >> 3) -
                (player_t * (player_dur - player_t)) / 2;
        }
    } else if (player_state == 2) {     /* voando no disco */
        int step;
        for (step = 0; step < dt; step++) {
            ride_px256 += ride_vx;
            ride_py256 += ride_vy;
            ride_vy += 8;
            player_t++;
        }
        player_px = ride_px256 >> 8;
        player_py = ride_py256 >> 8;
        if (player_t >= player_dur)
            finish_ride();
    } else if (player_state >= 3) {
        player_py += 3 * dt;            /* caindo */
    } else {                            /* pousado */
        int idx = cube_idx(player_r, player_c);
        player_px = cube_cx_tab[idx];
        player_py = cube_cy_tab[idx];
    }
}

/* ---------------- inimigos e bicho verde ---------------- */
static void ent_motion(struct Ent *e, int nr, int nc,
                       int tx, int ty, int dur, int phase)
{
    e->sx = e->px; e->sy = e->py;
    e->tx = tx; e->ty = ty;
    e->r = (signed char)nr; e->c = (signed char)nc;
    e->t = 0; e->dur = (signed char)dur;
    e->phase = (signed char)phase;
}

static void spawn_ent(int i)
{
    struct Ent *e = &ents[i];
    int idx = 1 + (rand8() & 1);        /* fileira 2, um dos lados */
    e->state = 1;                       /* Coily entra como ovo */
    e->px = cube_cx_tab[idx];
    e->py = cube_cy_tab[idx] - 34;
    ent_motion(e, 1, idx - 1, e->px, cube_cy_tab[idx], 16, 3);
}

/* cobra: escolhe a diagonal valida que mais aproxima do alvo
 * (distancia em fileiras/colunas; o zigue-zague e o classico) */
static void snake_move(int tr, int tc)
{
    struct Ent *e = &ents[3];
    int d, best = -1, best_score = 99;
    if (coily_lured && e->r == 4 &&
        e->c == (disc_side == 0 ? 0 : 4)) {
        /* ja esta na borda do disco: pula atras do jogador */
        ent_motion(e, 7, e->c, e->px + (disc_side == 0 ? -18 : 18),
                   e->py + 44, 16, 2);
        add_score(500);
        message_kind = 5;
        draw_message(1);
        coily_lured = 0;
        coily_timer = 450;
        sfx_start(5);
        return;
    }
    for (d = 0; d < 4; d++) {
        int nr = e->r + dir_dr[d];
        int nc = e->c + dir_dc[d];
        int dr, dc, sc;
        if (nr < 0 || nr > 6 || nc < 0 || nc > nr)
            continue;
        dr = nr - tr; if (dr < 0) dr = -dr;
        dc = nc - tc; if (dc < 0) dc = -dc;
        sc = dr + dc;
        if (sc < best_score) {
            best_score = sc;
            best = d;
        }
    }
    if (best >= 0)
        ent_motion(e, e->r + dir_dr[best], e->c + dir_dc[best],
                   e->px + dir_dx[best], e->py + dir_dy[best], 8, 1);
}

static void ent_choose_move(int i)
{
    struct Ent *e = &ents[i];
    if (i == 3 && e->state == 2) {      /* cobra persegue */
        if (coily_lured)
            snake_move(4, disc_side == 0 ? 0 : 4);
        else
            snake_move(player_r, player_c);
        return;
    }
    if (i == 3 && e->r == 6) {          /* ovo eclode na base */
        e->state = 2;
        e->wait = 22;
        sfx_start(6);
        return;
    }
    if (e->r >= 6) {                    /* bola/verde sai por baixo */
        ent_motion(e, 7, e->c, e->px + (rand8() & 1 ? 8 : -8),
                   e->py + 44, 16, 2);
        if (i == 4)
            green_timer = 420;
        return;
    }
    {
        int dc = rand8() & 1;
        ent_motion(e, e->r + 1, e->c + dc,
                   e->px + (dc ? 8 : -8), e->py + 15, 8, 1);
    }
}

static void ent_land(int i)
{
    struct Ent *e = &ents[i];
    int w = (i == 4) ? 34 - level :
            (i == 3 && e->state == 2) ? 30 - level * 2 :
            36 - level * 2;
    e->phase = 0;
    e->wait = (signed char)(w < 16 ? 16 : w);
    if (i == 3 && e->state == 1 && e->r == 6)
        e->wait = 45;                   /* tempo para eclodir */
    if (i == 4) {                       /* verde despinta um passo */
        int idx = cube_idx(e->r, e->c);
        if (cube_state[idx] > 0) {
            cube_state[idx]--;
            draw_top(idx, -1);
            recount_cubes();
        }
    }
}

static void update_ent(int i, int dt)
{
    struct Ent *e = &ents[i];
    if (!e->state)
        return;
    if (e->phase == 0) {                /* esperando no cubo */
        int idx = cube_idx(e->r, e->c);
        e->px = cube_cx_tab[idx];
        e->py = cube_cy_tab[idx];
        e->wait = (signed char)(e->wait - dt);
        if (e->wait <= 0)
            ent_choose_move(i);
    } else {
        e->t = (signed char)(e->t + dt);
        if (e->t >= e->dur) {
            e->px = e->tx; e->py = e->ty;
            if (e->phase == 2) {        /* caiu fora */
                e->state = 0;
                e->phase = 0;
                if (i == 3)
                    coily_timer = 450;
            } else {
                ent_land(i);
            }
        } else {
            int sh = e->phase == 1 ? 3 : 4;
            e->px = e->sx + ((e->tx - e->sx) * e->t >> sh);
            e->py = e->sy + ((e->ty - e->sy) * e->t >> sh);
            if (e->phase == 1)
                e->py -= (e->t * (e->dur - e->t)) / 2;
        }
    }
}

static void update_spawns(int dt)
{
    int i, balls = 0;
    for (i = 0; i < 3; i++)
        if (ents[i].state)
            balls++;
    ball_timer -= dt;
    if (ball_timer <= 0) {
        if (balls < 1 + (level >= 3) + (level >= 6)) {
            for (i = 0; i < 3; i++)
                if (!ents[i].state) {
                    spawn_ent(i);
                    break;
                }
            ball_timer = 150 - level * 10;
            if (ball_timer < 80) ball_timer = 80;
        } else {
            ball_timer = 60;
        }
    }
    if (!ents[3].state) {
        coily_timer -= dt;
        if (coily_timer <= 0)
            spawn_ent(3);
    }
    if (!ents[4].state) {
        green_timer -= dt;
        if (green_timer <= 0)
            spawn_ent(4);
    }
}

/* colisao ao pousar no mesmo cubo (declarado no README) */
static void check_collisions(void)
{
    int i;
    if (game_state != 0 || player_state != 0)
        return;
    for (i = 0; i < 5; i++) {
        struct Ent *e = &ents[i];
        if (!e->state || e->phase != 0 ||
            e->r != player_r || e->c != player_c)
            continue;
        if (i == 4) {                   /* pegou o verde */
            e->state = 0;
            green_timer = 420;
            freeze_timer = 150;
            add_score(300);
            message_kind = 4;
            draw_message(1);
            sfx_start(5);
        } else {
            start_death(0);
            return;
        }
    }
}

static int play_game(void)
{
    int prev_dir = -2;
    int frame_acc = 0;
    unsigned int last_ticks = ticks;

    score = 0;
    lives = 3;
    level = 1;
    jumps_count = 0;
    deaths_count = 0;
    falls_count = 0;
    next_extra = 8000U;
    rng_state ^= ticks | 1;
    setup_level();

    for (;;) {
        int input, dt, dir, i;
        unsigned int now = ticks;
        /* dt compensado com acumulador: a velocidade do jogo nao
         * depende da taxa de quadros que o desenho alcanca */
        frame_acc += (int)(now - last_ticks);
        last_ticks = now;
        dt = frame_acc / 12;
        frame_acc -= dt * 12;
        if (dt < 1) dt = 1;
        if (dt > 4) dt = 4;
        frame_no++;
        input = read_input();
        dir = dir_from_input(input);
        erase_entities();

        if (game_state == 0) {
            if (dir >= 0 && dir != prev_dir) {
                if (player_state == 0)
                    attempt_hop(dir);
                else if (player_state == 1)
                    pending_dir = dir;
            }
            update_player(dt);
            if (player_state == 2 || freeze_timer > 0) {
                /* no disco ou congelado: so a cobra atraida mexe */
                if (freeze_timer > 0 && player_state != 2) {
                    freeze_timer -= dt;
                    if (freeze_timer <= 0) {
                        freeze_timer = 0;
                        message_kind = rule_message();
                        draw_message(1);
                    } else if ((frame_no & 3) == 0) {
                        draw_freeze_bar();  /* barra andando */
                    }
                }
                if (coily_lured && ents[3].state == 2)
                    update_ent(3, dt);
            } else {
                update_spawns(dt);
                for (i = 0; i < 5; i++)
                    update_ent(i, dt);
            }
            check_collisions();
        } else if (game_state == 1) {   /* morrendo */
            update_player(dt);
            state_timer -= dt;
            if (state_timer <= 0) {
                lives--;
                if (lives <= 0) {
                    sound_off();
                    return 0;
                }
                respawn();
                prev_dir = -2;
            }
        } else {                        /* fase completa */
            state_timer -= dt;
            {
                static int last_flash = -1;
                int flash = (state_timer / 15) & 1;
                if (flash != last_flash) {
                    last_flash = flash;
                    for (i = 0; i < 28; i++)
                        draw_top(i, flash ? COL_GREEN : -1);
                }
            }
            if (state_timer <= 0) {
                level++;
                setup_level();
                prev_dir = -2;
            }
        }
        prev_dir = dir;
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    int i;
    static const signed char pose[3][4] = {
        {0, 1, 3, 2}, {3, 2, 5, 4}, {4, 1, 4, 1}
    };
    level = 2;                          /* mostra as 3 cores do topo */
    score = 0; lives = 3;
    for (i = 0; i < 28; i++)
        cube_state[i] = (unsigned char)(i % 3);
    clear_entities();
    disc_avail[0] = disc_avail[1] = 1;
    discs_left = 2;
    freeze_timer = 0;
    message_kind = 0;
    game_state = 0;
    player_r = 2; player_c = 1;
    player_px = cube_cx_tab[4]; player_py = cube_cy_tab[4];
    player_state = 0; player_facing = 1;
    recount_cubes();
    draw_scene();
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
    draw_text_c(4, "MC-1000", COL_YELLOW, 1);
    for (i = 0; i < 3; i++) {           /* vitrine */
        struct Ent *e = &ents[pose[i][0]];
        int idx = cube_idx(pose[i][2], pose[i][3]);
        e->state = pose[i][1];
        e->phase = 0;
        e->r = pose[i][2]; e->c = pose[i][3];
        e->px = cube_cx_tab[idx]; e->py = cube_cy_tab[idx];
    }
    draw_entities();
    draw_text_c(18, "Q*BERT", COL_RED, 3);
    draw_text_c(16, "Q*BERT", COL_YELLOW, 3);
    rect_fast(0, 152, 128, 40, COL_BLUE);
    draw_text_c(154, "PINTE A PIRAMIDE", COL_GREEN, 1);
    draw_text_c(162, "Q+O Q+P SOBE A+O A+P DESCE", COL_YELLOW, 1);
    draw_text_c(170, "VERDE CONGELA DISCO FOGE", COL_GREEN, 1);
    draw_text_c(178, "MARCELO COELHO SILVA", COL_YELLOW, 1);
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    draw_title();
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            rng_state ^= ticks | 1;
            return;
        }
        prev = input;
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(8, 186, 112, 6, COL_BLUE);
            if (hi_score > 0 && ((frame_no >> 4) & 1)) {
                draw_text(30, 186, "RECORDE", COL_GREEN, 1);
                draw_num(62, 186, hi_score, 5, COL_YELLOW);
            } else if (!((frame_no >> 4) & 1)) {
                draw_text_c(186, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
            }
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 86, "PONTOS", COL_GREEN, 1);
    draw_num(58, 86, score, 5, COL_YELLOW);
    draw_text(30, 96, "FASE", COL_GREEN, 1);
    draw_num(58, 96, (unsigned int)level, 2, COL_YELLOW);
    draw_text(30, 106, "RECORDE", COL_GREEN, 1);
    draw_num(62, 106, hi_score, 5, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(118, "NOVO RECORDE!", COL_RED, 1);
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
    for (i = 0; i < 256; i++)
        page[i] = 0xFF;             /* musica/shape/etc. desligados */
    page[0x04] = 0x01;              /* MC_PLAY */
    page[0x05] = 0x01;              /* MC_PLAYMX */
    page[0x06] = 0x00;              /* MC_HEAD */
    page[0x09] = 0x0B;              /* MC_RCRDPT = 0x010B */
    page[0x0A] = 0x01;
    for (i = 0; i < 16; i++)
        page[0x0B + i] = 0;         /* MC_RECORD */
    page[0x20] = 0xC9;              /* MC_JOB = RET */
    page[0x23] = 0;                 /* MC_SCOREA */
    page[0x24] = 0;                 /* MC_SCOREB */
    page[0x30] = 0xC9;              /* MC_JOBM = RET */
    page[0x39] = 0;
    page[0x42] = 0;
    page[0x4B] = 0;
    page[0x5E] = 0;
    page[0x63] = 0x00;              /* MC_DSNAM = 0x8000 */
    page[0x64] = 0x80;
    page[0x65] = 0x00;              /* MC_DENAM = 0x8200 */
    page[0x66] = 0x82;
}

int main(void)
{
    hi_score = 0;
    rng_state = 0xACE1;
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

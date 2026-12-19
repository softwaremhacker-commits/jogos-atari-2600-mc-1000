/*
 * CRYSTAL CASTLES MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica dos castelos isometricos: o urso
 * Bentley percorre castelos em vista isometrica coletando todas
 * as gemas, fugindo dos comedores de gemas (que tambem comem as
 * gemas), das esferas de cristal, dos enxames de abelhas e da
 * bruxa Berthilda. O pote de mel atrai as abelhas (e vale pontos
 * se o urso pegar antes, mas elas vem atras dele), o chapeu
 * magico da invencibilidade temporaria para derrotar inimigos, e
 * elevadores e tuneis ligam areas separadas do castelo. Quatro
 * castelos em ciclo, com dificuldade crescente. Nenhum codigo,
 * grafico ou som do original foi copiado; desenhos e sons sao
 * originais, feitos para o hardware do MC-1000. Conjunto
 * MC 1000 Software, pedido de Marcelo Coelho Silva.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall!/Q*bert MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui, sem duvida real, e nao o RG6/HGR de
 *    256x192 em 2 cores: o jogo tem muitos elementos que so se
 *    distinguem de relance pela cor - gema amarela no piso
 *    verde, urso vermelho, comedor azul, esfera amarela/vermelha,
 *    abelhas amarelas, bruxa de vestido vermelho, mel amarelo e
 *    chapeu azul. Em 2 cores gema, mel, abelhas e esfera virariam
 *    o mesmo padrao e o castelo perderia a leitura; a resolucao
 *    maior nao compensaria, porque a grade isometrica 7x6 cabe
 *    em CG6 com losangos de 16 px. Por isso nao ha versao RG6.
 *    CSS=0 foi escolhido deliberadamente: azul e o fundo, verde
 *    o piso dos castelos, amarelo as gemas e vermelho o urso e
 *    os perigos. O CSS=1 (buff/ciano/magenta/laranja) daria
 *    fundo magenta e tiraria o piso verde.
 *  - Desenho incremental: castelo desenhado uma vez por fase;
 *    a cada quadro so as entidades sao apagadas (save-under, na
 *    ordem inversa do desenho) e redesenhadas, e o topo de um
 *    losango so repinta quando a gema dele some.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado. Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - Andar e sempre na diagonal da tela (grade isometrica),
 *    entao o comando e a combinacao de duas cardinais - Q+O
 *    cima-esquerda, Q+P cima-direita, A+O baixo-esquerda, A+P
 *    baixo-direita no teclado; diagonal do joystick no modo
 *    joystick. Segurar a diagonal continua andando; trocar a
 *    diagonal muda o rumo ao pousar na casa.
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
    {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'+', {0,2,7,2,0}},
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
    static int r, col;
    static const struct glyph *g;
    if (scale == 1) {
        draw_text1(x, y, s, c);
        return;
    }
    for (; *s; s++, x += 4 * scale) {
        g = font;
        while (g->ch && g->ch != *s) g++;
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++)
                if (g->rows[r] & (4 >> col))
                    rect_fast(x + col * scale, y + r * scale,
                              scale, scale, c);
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
static const unsigned char spr_bear[] = { 0xF0,0xF0,0x0F,0x0F,0xFF,0xFF,0xFF,0xFF,0xFF,0xF7,0xFF,0xDF,0xFF,0xFF,0xFF,0xFF,0x3F,0x3D,0xFC,0x7C,0xFF,0xFF,0xFF,0xFF,0xFF,0xF5,0xFF,0x5F,0xFF,0xF5,0xFF,0x5F,0x3F,0x3F,0xFC,0xFC,0x3C,0x3C,0x3C,0x3C,0xF0,0xF0,0x0F,0x0F }; /* 8x11 wb=2 */
static const unsigned char spr_eater[] = { 0x3C,0x28,0x3C,0x28,0xFF,0xAA,0xFF,0xAA,0xFF,0x9A,0xFF,0xA6,0xFF,0xAA,0xFF,0xAA,0xFF,0xD5,0xFF,0x57,0xFF,0x5A,0xFF,0xA5,0xFF,0xD5,0xFF,0x57,0x3F,0x2A,0xFC,0xA8,0x3C,0x28,0x3C,0x28,0xF0,0xA0,0x0F,0x0A }; /* 8x10 wb=2 */
static const unsigned char spr_ball[] = { 0x0F,0x05,0xF0,0x50,0x3F,0x15,0xFC,0x54,0xFF,0x5A,0xFF,0x55,0xFF,0x69,0xFF,0x57,0xFF,0x55,0xFF,0x5F,0xFF,0x55,0xFC,0xFC,0x3F,0x15,0xFC,0x54,0x0F,0x05,0xF0,0x50 }; /* 8x8 wb=2 */
static const unsigned char spr_bees[] = { 0x3C,0x14,0x3C,0x14,0xFF,0x69,0xFF,0x69,0x3C,0x14,0x3C,0x14,0x03,0x01,0xC0,0x40,0x3C,0x14,0xFF,0x69,0xFF,0x69,0x3C,0x14,0x3C,0x14,0x00,0x00 }; /* 8x7 wb=2 */
static const unsigned char spr_witch[] = { 0x03,0x02,0xC0,0x80,0x0F,0x0A,0xF0,0xA0,0x3F,0x2A,0xFC,0xA8,0xFF,0xAA,0xFF,0xAA,0x0F,0x05,0xF0,0x50,0x0F,0x06,0xF0,0x60,0x3F,0x3F,0xFC,0xFC,0xFF,0xFF,0xFF,0xFF,0xFF,0xF7,0xFF,0xDF,0x3F,0x3F,0xFC,0xFC,0x0C,0x0C,0x30,0x30,0x3C,0x14,0x3C,0x14 }; /* 8x12 wb=2 */
static const unsigned char spr_honey[] = { 0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0x0F,0x05,0xF0,0x50,0x3F,0x15,0xFC,0x54,0xFF,0x59,0xFF,0x65,0xFF,0x55,0xFF,0x55,0x3F,0x15,0xFC,0x54,0x0F,0x05,0xF0,0x50 }; /* 8x8 wb=2 */
static const unsigned char spr_hat[] = { 0x03,0x02,0xC0,0x80,0x0F,0x0A,0xF0,0xA0,0x0F,0x09,0xF0,0xA0,0x3F,0x2A,0xFC,0xA8,0xFF,0x55,0xFF,0x55 }; /* 8x5 wb=2 */

static void blit_sprite(int x, int y, int wb, int h,
                        const unsigned char *spr, int mirror);
#asm
_blit_sprite:
    push ix
    ld ix,0
    add ix,sp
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
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;   /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;  /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||
                     (scan_line(0xEF) & 0x08);        /* M/espaco */
    if (input_fire_key) input |= MOVE_FIRE;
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
/* 1 gema 2 mel 3 chapeu 4 morte 5 inimigo derrotado 6 elevador/
 * tunel 7 bruxa chega 8 castelo completo 9 vida extra */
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
    static const unsigned char sfx_base[10] =
        {0, 162, 85, 85, 55, 127, 210, 165, 127, 95};
    static const signed char sfx_coef[10] =
        {0, -13, 0, -3, 6, -2, -5, -2, -1, -1};
    int e;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        sound_off();
        return;
    }
    e = sfx_total - sfx_frames;         /* quadros decorridos */
    ay_tone((sfx_base[sfx_kind] + sfx_coef[sfx_kind] * e) * 2, 11);
    if (sfx_kind == 4 && sfx_frames < 14)
        ay_noise(10, 10);
}


/* ---------------- estado exposto (smoke test le pelo .map) ------- */
unsigned int score;
int lives;
int level;
int player_gx, player_gy;
int player_state;   /* 0 parado 1 andando 2 morrendo */
int game_state;     /* 0 jogando 1 morrendo 2 castelo completo */
int gems_left;
int gems_collected;
int gems_eaten;
int hat_timer;      /* invencibilidade do chapeu magico */
int item_kind;      /* 0 nenhum 1 mel 2 chapeu */
int item_gx, item_gy;
int deaths_count;
int kills_count;
int teleports_count;
/* casa: -1 vazio; senao altura(2 bits) | tipo<<2 | gema<<4.
 * tipo: 0 normal 1 elevador 2 tunel 3 inicio */
signed char tile[42];
#define TILE_H(i) (tile[i] & 3)
#define TILE_K(i) ((tile[i] >> 2) & 3)
#define TILE_G(i) (tile[i] & 16)

/* entidades: 0-1 comedores de gemas, 2 esfera, 3 abelhas,
 * 4 bruxa Berthilda. kind: 0 comedor 1 esfera 2 abelhas 3 bruxa.
 * state: 0 fora (esperando em wait) 1 ativo 2 comendo mel.
 * gx/gy = casa destino do passo em curso (ou casa atual). */
struct Ent {
    signed char kind, state, gx, gy, ngx, ngy, t, dur;
    unsigned char px, py, sx, sy, tx, ty;
    int wait;
};
struct Ent ents[5];

static unsigned int hi_score;
static int frame_no;
static unsigned int rng_state;
static int player_px, player_py;
static int player_sx, player_sy, player_tx, player_ty;
static int player_t, player_dur, player_ngx, player_ngy;
static int player_facing;               /* 1 direita, 0 esquerda */
static int state_timer;
static int aux_timer[2];                /* 0 teleporte 1 renascer */
#define teleport_cooldown aux_timer[0]
#define invuln_timer aux_timer[1]
static int item_clock;  /* vida do item, ou espera p/ nascer */
static int item_next;                   /* proximo item: 1 mel 2 chapeu */
static unsigned int next_extra;
static int message_kind;
static int start_gx, start_gy;
static signed char pair_xy[2][2][2]; /* [elev/tunel][ponta][x/y] */
static unsigned char dirty_tile[8];
static int ndirty;

/* grade isometrica 7x6: centro do losango (gx,gy) na tela */
#define GRID_W 7
#define GRID_H 6
static int tile_cx(int gx, int gy) { return 64 + (gx - gy) * 8; }
static int tile_cy(int gx, int gy)
{
    int h = tile[gy * GRID_W + gx] < 0 ? 0 :
            TILE_H(gy * GRID_W + gx);
    return 52 + (gx + gy) * 6 - h * 7;
}
static int walkable(int gx, int gy)
{
    return gx >= 0 && gx < GRID_W && gy >= 0 && gy < GRID_H &&
           tile[gy * GRID_W + gx] >= 0;
}

/* direcoes: 0 cima-esq (gx-1) 1 cima-dir (gy-1)
 *           2 baixo-esq (gy+1) 3 baixo-dir (gx+1) */
static const signed char dir_dgx[4] = {-1, 0, 0, 1};
static const signed char dir_dgy[4] = {0, -1, 1, 0};

static int rand8(void)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    rng_state ^= rng_state << 8;
    return (int)(rng_state & 0xFF);
}

static int iabs(int v) { return v < 0 ? -v : v; }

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
        next_extra += 10000U;
        if (lives < 5) {
            lives++;
            message_kind = 7;
            draw_message(1);
            sfx_start(9);
        }
    }
    mirror_score();
}

/* ---------------- castelos ----------------
 * '.' vazio, '0'/'1'/'2' piso com altura, 'S' inicio,
 * 'E' elevador baixo / 'L' elevador alto (par),
 * 'T' tunel (par). Gema em todo piso comum. */
static const unsigned char castles[4][21] = {
    {16,17,17,16,33,34,17,33,51,35,17,34,34,18,17,17,17,1,17,20,1},
    {51,16,17,49,6,33,18,51,16,34,17,17,34,18,81,17,23,1,65,17,7},
    {17,1,34,18,18,32,35,17,113,34,34,34,23,17,50,2,33,33,34,64,17},
    {99,1,17,49,19,16,18,17,1,34,18,18,39,35,17,1,34,18,21,16,20}
};

static void load_castle(int castle)
{
    static int i, gx, gy;
    i = 0;
    unsigned char ch;
    gems_left = 0;
    pair_xy[0][0][0] = pair_xy[1][0][0] = -1;
    for (gy = 0; gy < GRID_H; gy++)
    for (gx = 0; gx < GRID_W; gx++, i++) {
        ch = castles[castle][i >> 1];
        ch = (i & 1) ? ch >> 4 : ch & 15;
        tile[i] = -1;
        if (!ch)
            continue;
        if (ch <= 3) {
            tile[i] = (signed char)((ch - 1) | 16);
            gems_left++;
        } else if (ch == 4) {
            tile[i] = 3 << 2;
            start_gx = gx; start_gy = gy;
        } else {
            int k = ch == 7 ? 1 : 0;
            int ponta = pair_xy[k][0][0] < 0 ? 0 : 1;
            tile[i] = (signed char)((ch == 6 ? 2 : 0) | (k + 1) << 2);
            pair_xy[k][ponta][0] = (signed char)gx;
            pair_xy[k][ponta][1] = (signed char)gy;
        }
    }
}

/* ---------------- desenho incremental ----------------
 * O castelo e desenhado uma vez por fase. A cada quadro so as
 * entidades sao apagadas (save-under, na ordem inversa do
 * desenho) e redesenhadas; topo de losango so repinta quando a
 * gema dele some (dirty_tile, depois de apagar as entidades).
 * Slots: 0 item, 1-5 entidades, 6 jogador. */
static unsigned char save_buf[222];
static const unsigned char save_off[7] =
    {0, 24, 54, 84, 108, 129, 165};
static unsigned char save_bx[7], save_y[7], save_h[7], save_on[7];
static unsigned char draw_order[7];
static int ndrawn;

static void copy_under(int slot, int to_screen)
{
    static int r;
    unsigned char *a = save_buf + save_off[slot];
    unsigned char *b = (unsigned char *)(0x8000 +
                       save_y[slot] * 32 + save_bx[slot]);
    for (r = 0; r < save_h[slot]; r++, a += 3, b += 32)
        memcpy(to_screen ? b : a, to_screen ? a : b, 3);
}

static void save_under(int slot, int x, int y, int h)
{
    int bx = x >> 2;
    if (bx < 0) bx = 0;
    if (bx > 28) bx = 28;
    if (y < 0) y = 0;
    if (y + h > 192) h = 192 - y;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    save_h[slot] = (unsigned char)h;
    save_on[slot] = 1;
    copy_under(slot, 0);
    draw_order[ndrawn++] = (unsigned char)slot;
}

static void erase_entities(void)
{
    int i, slot;
    for (i = ndrawn - 1; i >= 0; i--) {
        slot = draw_order[i];
        if (save_on[slot]) {
            save_on[slot] = 0;
            copy_under(slot, 1);
        }
    }
    ndrawn = 0;
}

/* losango do topo: 16x12, perfil de larguras por linha */
static const unsigned char dia_w[12] =
    {2, 6, 10, 14, 16, 16, 16, 16, 14, 10, 6, 2};

static void draw_diamond(int cx, int cy, unsigned char c)
{
    static int r;
    for (r = 0; r < 12; r++)
        rect_fast(cx - dia_w[r] / 2, cy - 6 + r, dia_w[r], 1, c);
}

static void draw_tile_top(int gx, int gy)
{
    static int i, cx, cy, r;
    i = gy * GRID_W + gx;
    cx = tile_cx(gx, gy); cy = tile_cy(gx, gy);
    static const unsigned char gem_w[5] = {2, 4, 4, 4, 2};
    if (TILE_K(i) == 1) {            /* elevador */
        draw_diamond(cx, cy + 1, COL_RED);
        draw_diamond(cx, cy, COL_YELLOW);
        rect_fast(cx - 1, cy - 3, 3, 7, COL_BLUE);
        return;
    }
    if (TILE_K(i) == 2) {            /* tunel */
        draw_diamond(cx, cy + 1, COL_YELLOW);
        draw_diamond(cx, cy, COL_BLUE);
        rect_fast(cx - 3, cy - 2, 6, 5, COL_YELLOW);
        rect_fast(cx - 2, cy - 1, 4, 3, COL_BLUE);
        return;
    }
    draw_diamond(cx, cy + 1, TILE_H(i) == 2 ? COL_RED :
                 TILE_H(i) == 1 ? COL_YELLOW : COL_BLUE);
    draw_diamond(cx, cy, COL_GREEN);
    if (TILE_K(i) == 3) {
        rect_fast(cx - 2, cy - 1, 4, 3, COL_RED);
    } else if (TILE_G(i)) {
        for (r = 0; r < 5; r++)
            rect_fast(cx - gem_w[r] / 2, cy - 2 + r,
                      gem_w[r], 1, COL_YELLOW);
        plot(cx, cy, COL_RED);
    }
}

static void draw_tile(int gx, int gy)
{
    static int i, cx, cy, side, k;
    i = gy * GRID_W + gx;
    cx = tile_cx(gx, gy); cy = tile_cy(gx, gy);
    side = 10 + TILE_H(i) * 7;
    /* faces laterais: esquerda vermelha, direita azul
     * com listras verdes (sombra) */
    rect_fast(cx - 8, cy, 8, side, COL_RED);
    rect_fast(cx, cy, 8, side, COL_BLUE);
    for (k = 0; k < 2; k++)
        rect_fast(cx + 2 + k * 4, cy, 2, side, COL_GREEN);
    draw_tile_top(gx, gy);
}

static void mark_dirty(int gx, int gy)
{
    if (ndirty < 8)
        dirty_tile[ndirty++] = (unsigned char)(gy * GRID_W + gx);
}

static void redraw_dirty(void)
{
    static int i, gx, gy;
    for (i = 0; i < ndirty; i++) {
        gx = dirty_tile[i] % GRID_W;
        gy = dirty_tile[i] / GRID_W;
        draw_tile_top(gx, gy);
        /* vizinhos da frente podem ter sido cobertos */
        if (walkable(gx + 1, gy)) draw_tile_top(gx + 1, gy);
        if (walkable(gx, gy + 1)) draw_tile_top(gx, gy + 1);
    }
    ndirty = 0;
}

static int hud_score, hud_lives, hud_level, hud_gems;
static void hud_num(int x, int y, int value, int digits, int *cache)
{
    if (value == *cache)
        return;
    *cache = value;
    rect_fast(x, y, digits * 4, 5, COL_BLUE);
    draw_num(x, y, (unsigned int)value, digits, COL_YELLOW);
}
static void draw_hud(int force)
{
    static int i;
    if (force) {
        static const char *const lt[4] =
            {"PONTOS", "CASTELO", "VIDAS", "GEMAS"};
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        for (i = 0; i < 4; i++)
            draw_text(i & 1 ? 62 : 2, i & 2 ? 8 : 2,
                      lt[i], COL_GREEN, 1);
        hud_score = hud_lives = hud_level = hud_gems = -1;
    }
    hud_num(28, 2, (int)score, 5, &hud_score);
    hud_num(94, 2, level, 2, &hud_level);
    hud_num(86, 8, gems_left, 2, &hud_gems);
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(26, 8, 32, 5, COL_BLUE);
        for (i = 0; i < lives && i < 5; i++) {
            rect_fast(26 + i * 7, 8, 4, 3, COL_RED);
            rect_fast(26 + i * 7, 11, 4, 2, COL_YELLOW);
        }
    }
}

/* faixa inferior: mensagem + barra do chapeu + dica */
static const char *const msg_text[10] = {
    "PEGUE AS GEMAS", "MEL +500",
    "CHAPEU MAGICO!", "BERTHILDA!",
    "ELEVADOR!", "TUNEL!",
    "CASTELO LIMPO!", "VIDA EXTRA!",
    "ABELHAS NO MEL", "DERROTADO!"
};
static const unsigned char msg_color[10] = {
    COL_GREEN, COL_YELLOW, COL_YELLOW, COL_RED,
    COL_YELLOW, COL_YELLOW, COL_GREEN, COL_RED,
    COL_GREEN, COL_YELLOW
};
static int drawn_message;
static void draw_message(int force)
{
    if (!force && message_kind == drawn_message)
        return;
    drawn_message = message_kind;
    rect_fast(0, 148, 128, 16, COL_BLUE);
    draw_text_c(150, msg_text[message_kind],
                msg_color[message_kind], 1);
    if (hat_timer > 0) {
        int w = hat_timer / 3;
        if (w > 80) w = 80;
        rect_fast(24, 158, w, 3, COL_YELLOW);
        rect_fast(24 + w, 158, 80 - w, 3, COL_BLUE);
    }
    if (force == 2) {
        draw_text_c(172, "Q+O Q+P A+O A+P ANDA", COL_GREEN, 1);
    }
}

static void draw_scene(int with_hud)
{
    static int sum, gx, gy;
    ndrawn = 0;                         /* cena nova: sem save-under */
    ndirty = 0;
    rect_fast(0, 0, 128, 192, COL_BLUE);
    for (sum = 0; sum <= GRID_W + GRID_H - 2; sum++)
        for (gx = 0; gx < GRID_W; gx++) {
            gy = sum - gx;
            if (walkable(gx, gy))
                draw_tile(gx, gy);
        }
    if (with_hud) {
        draw_hud(1);
        drawn_message = -1;
        draw_message(2);
    }
}

/* sprites por tipo: 0 comedor 1 esfera 2 abelhas 3 bruxa */
static const unsigned char *const ent_spr[4] =
    {spr_eater, spr_ball, spr_bees, spr_witch};
/* wb, h, xoff, yoff por tipo */
static const unsigned char ent_dim[4][4] = {
    {2, 10, 4, 8}, {2, 8, 4, 6}, {2, 7, 4, 10}, {2, 12, 4, 10}
};

static void draw_sprite_slot(int slot, int x, int y, int wb, int h,
                             const unsigned char *spr, int mirror)
{
    if (x < 6) x = 6;
    if (x > 122) x = 122;
    if (y > 184) y = 184;
    save_under(slot, x, y, h);
    blit_sprite(x, y, wb, h, spr, mirror);
}

static void draw_entity(int i)
{
    struct Ent *e = &ents[i];
    draw_sprite_slot(1 + i, e->px - ent_dim[e->kind][2],
                     e->py - ent_dim[e->kind][3],
                     ent_dim[e->kind][0], ent_dim[e->kind][1],
                     ent_spr[e->kind],
                     e->kind == 3 && player_px < e->px);
}

static void draw_player(void)
{
    save_under(6, player_px - 4, player_py - 16, 19);
    blit_sprite(player_px - 4, player_py - 10, 2, 11, spr_bear,
                player_facing == 0);
    if (hat_timer > 0)                  /* chapeu na cabeca */
        blit_sprite(player_px - 4, player_py - 15, 2, 5,
                    spr_hat, 0);
}

static void draw_item(void)
{
    draw_sprite_slot(0, tile_cx(item_gx, item_gy) - 4,
                     tile_cy(item_gx, item_gy) - 7, 2,
                     item_kind == 1 ? 8 : 5,
                     item_kind == 1 ? spr_honey : spr_hat, 0);
}

static void draw_entities(void)
{
    static int i;
    ndrawn = 0;
    if (item_kind)
        draw_item();
    for (i = 4; i >= 0; i--)
        if (ents[i].state)
            draw_entity(i);
    draw_player();
}

/* ---------------- regras ---------------- */
static int cycle_no(void) { return (level - 1) / 4; }

static int ent_duration(int kind)
{
    static const signed char base[4] = {15, 12, 11, 14};
    int d = base[kind] - cycle_no() - (level > 4 ? 1 : 0);
    return d < 7 ? 7 : d;
}

static void place_ent(struct Ent *e, int gx, int gy)
{
    e->gx = e->ngx = (signed char)gx;
    e->gy = e->ngy = (signed char)gy;
    e->t = 0;
    e->px = e->sx = e->tx = (unsigned char)tile_cx(gx, gy);
    e->py = e->sy = e->ty = (unsigned char)tile_cy(gx, gy);
}

static const signed char spawn_tab[4][5][2] = {
    {{0,1},{6,4},{6,1},{6,4},{0,1}},
    {{3,0},{6,4},{6,0},{6,0},{3,0}},
    {{0,0},{0,5},{6,0},{6,0},{0,0}},
    {{4,0},{6,4},{6,0},{6,0},{4,0}}
};
static void spawn_ent(int i)
{
    const signed char *p = spawn_tab[(level - 1) & 3][i];
    place_ent(&ents[i], p[0], p[1]);
}

static void reset_entities(void)
{
    static const signed char kinds[5] = {0, 0, 1, 2, 3};
    int i;
    for (i = 0; i < 5; i++) {
        ents[i].kind = kinds[i];
        ents[i].state = 0;
        ents[i].wait = 0;
        spawn_ent(i);
    }
    /* quem entra em cada fase (dificuldade crescente) */
    {
        static const signed char min_level[5] = {1, 3, 1, 2, 3};
        for (i = 0; i < 5; i++) {
            if (level < min_level[i])
                ents[i].wait = 30000;
            else if (i == 4)
                ents[i].wait = 600;     /* bruxa chega depois */
            else
                ents[i].state = 1;
        }
    }
}

static void player_to_start(void)
{
    player_gx = player_ngx = start_gx;
    player_gy = player_ngy = start_gy;
    player_px = tile_cx(start_gx, start_gy);
    player_py = tile_cy(start_gx, start_gy);
    player_state = 0;
    player_t = 0;
}

static void setup_level(void)
{
    load_castle((level - 1) & 3);
    gems_collected = 0;
    gems_eaten = 0;
    hat_timer = 0;
    invuln_timer = 0;
    teleport_cooldown = 0;
    item_kind = 0;
    item_next = 1;
    item_clock = 540;             /* primeiro mel ~18 s */
    message_kind = 0;
    game_state = 0;
    player_facing = 1;
    player_to_start();
    reset_entities();
    draw_scene(1);
}

static void level_complete(void)
{
    game_state = 2;
    state_timer = 90;
    message_kind = 6;
    draw_message(1);
    add_score(1000);
    sfx_start(8);
}

static void collect_gem(int gx, int gy, int by_player)
{
    int i = gy * GRID_W + gx;
    if (!TILE_G(i))
        return;
    tile[i] &= ~16;
    gems_left--;
    mark_dirty(gx, gy);
    if (by_player) {
        gems_collected++;
        add_score(50);
        sfx_start(1);
    } else {
        gems_eaten++;
    }
    if (gems_left <= 0 && game_state == 0)
        level_complete();
}

static void try_teleport(void)
{
    int k = TILE_K(player_gy * GRID_W + player_gx) - 1;
    int ponta;
    if (teleport_cooldown > 0 || k < 0 || k > 1 ||
        pair_xy[k][0][0] < 0)
        return;
    ponta = player_gx == pair_xy[k][0][0] &&
            player_gy == pair_xy[k][0][1] ? 1 : 0;
    player_gx = player_ngx = pair_xy[k][ponta][0];
    player_gy = player_ngy = pair_xy[k][ponta][1];
    player_px = tile_cx(player_gx, player_gy);
    player_py = tile_cy(player_gx, player_gy);
    teleport_cooldown = 45;
    teleports_count++;
    message_kind = 4 + k;
    draw_message(1);
    sfx_start(6);
}


static void attempt_step(int dir)
{
    static int ngx, ngy, dh;
    ngx = player_gx + dir_dgx[dir];
    ngy = player_gy + dir_dgy[dir];
    player_facing = dir & 1;
    if (!walkable(ngx, ngy))
        return;
    dh = TILE_H(ngy * GRID_W + ngx) -
         TILE_H(player_gy * GRID_W + player_gx);
    if (dh > 1 || dh < -1)
        return;                         /* degrau alto demais */
    player_ngx = ngx;
    player_ngy = ngy;
    player_sx = player_px;
    player_sy = player_py;
    player_tx = tile_cx(ngx, ngy);
    player_ty = tile_cy(ngx, ngy);
    player_t = 0;
    player_dur = 8;
    player_state = 1;
}

static void update_player(int dt)
{
    if (player_state == 1) {
        player_t += dt;
        if (player_t >= player_dur) {
            player_gx = player_ngx;
            player_gy = player_ngy;
            player_px = player_tx;
            player_py = player_ty;
            player_state = 0;
            if (game_state == 0) {
    int i = player_gy * GRID_W + player_gx;
    if (TILE_G(i))
        collect_gem(player_gx, player_gy, 1);
    if (game_state != 0)
        return;
    if (item_kind && item_gx == player_gx && item_gy == player_gy) {
        if (item_kind == 1) {           /* mel */
            add_score(500);
            message_kind = 1;
            sfx_start(2);
        } else {                        /* chapeu magico */
            hat_timer = 240;
            message_kind = 2;
            sfx_start(3);
        }
        item_kind = 0;
        item_clock = 750;
        mark_dirty(player_gx, player_gy);
        draw_message(1);
    }
    try_teleport();
            }
        } else {
            player_px = player_sx + (player_tx - player_sx) *
                        player_t / player_dur;
            player_py = player_sy + (player_ty - player_sy) *
                        player_t / player_dur;
            if (player_t > 1 && player_t < player_dur - 1)
                player_py -= 2;         /* pulinho do andar */
        }
    }
}

static void start_death(void)
{
    game_state = 1;
    state_timer = 45;
    player_state = 2;
    deaths_count++;
    hat_timer = 0;
    sfx_start(4);
}

static void respawn(void)
{
    player_to_start();
    reset_entities();
    invuln_timer = 60;
    game_state = 0;
    message_kind = 0;
    draw_message(1);
}

/* ---------------- inimigos ---------------- */

static int ent_try_dir(struct Ent *e, int dir)
{
    int ngx = e->gx + dir_dgx[dir];
    int ngy = e->gy + dir_dgy[dir];
    int dh;
    if (e->kind >= 2) {                 /* abelhas/bruxa voam */
        if (ngx < 0 || ngx >= GRID_W || ngy < 0 || ngy >= GRID_H)
            return 0;
    } else {
        if (!walkable(ngx, ngy))
            return 0;
        dh = TILE_H(ngy * GRID_W + ngx) -
             TILE_H(e->gy * GRID_W + e->gx);
        if (dh > 1 || dh < -1)
            return 0;
    }
    e->ngx = (signed char)ngx;
    e->ngy = (signed char)ngy;
    e->sx = e->px; e->sy = e->py;
    e->tx = (unsigned char)tile_cx(ngx, ngy);
    e->ty = (unsigned char)tile_cy(ngx, ngy);
    e->t = 0;
    e->dur = (signed char)ent_duration(e->kind);
    return 1;
}

static void ent_choose_move(struct Ent *e)
{
    static signed char tx, ty, gx, gy;
    static int best, d, dx, dy, prim, sec;
    best = 999;
    if (e->kind == 0) {                 /* comedor: gema mais perto */
        tx = (signed char)player_gx; ty = (signed char)player_gy;
        for (gy = 0; gy < GRID_H; gy++)
            for (gx = 0; gx < GRID_W; gx++)
                if (TILE_G(gy * GRID_W + gx)) {
                    d = iabs(gx - e->gx) + iabs(gy - e->gy);
                    if (d < best) {
                        best = d;
                        tx = gx; ty = gy;
                    }
                }
    } else if (e->kind == 2 && item_kind == 1) {
        tx = (signed char)item_gx; ty = (signed char)item_gy;
    } else {
        tx = (signed char)player_gx; ty = (signed char)player_gy;
    }
    dx = tx - e->gx;
    dy = ty - e->gy;
    prim = iabs(dx) >= iabs(dy) ? (dx >= 0 ? 3 : 0)
                                : (dy >= 0 ? 2 : 1);
    sec = iabs(dx) >= iabs(dy) ? (dy >= 0 ? 2 : 1)
                               : (dx >= 0 ? 3 : 0);
    if ((rand8() & 3) == 0 && ent_try_dir(e, rand8() & 3))
        return;                         /* acaso destrava */
    if (ent_try_dir(e, prim) || ent_try_dir(e, sec) ||
        ent_try_dir(e, prim ^ 3))
        return;
    ent_try_dir(e, sec ^ 3);
}


static void update_ent(int i, int dt)
{
    static struct Ent *e;
    e = &ents[i];
    if (e->state == 0) {
        if (e->wait > 0 && e->wait < 20000) {
            e->wait -= dt;
            if (e->wait <= 0) {
                spawn_ent(i);
                e->state = 1;
                if (e->kind == 3) {
                    message_kind = 3;
                    draw_message(1);
                    sfx_start(7);
                }
            }
        }
        return;
    }
    if (e->state == 2) {                /* comendo mel */
        e->wait -= dt;
        if (e->wait <= 0)
            e->state = 1;
        return;
    }
    if (e->t >= e->dur || e->dur == 0)
        ent_choose_move(e);
    if (e->dur == 0)
        return;
    e->t = (signed char)(e->t + dt);
    if (e->t >= e->dur) {
        {
    e->gx = e->ngx;
    e->gy = e->ngy;
    e->px = e->tx;
    e->py = e->ty;
    if (e->kind == 0)
        collect_gem(e->gx, e->gy, 0);
    if (e->kind == 2 && item_kind == 1 &&
        item_gx == e->gx && item_gy == e->gy) {
        item_kind = 0;                  /* abelhas comem o mel */
        item_clock = 750;
        mark_dirty(e->gx, e->gy);
        e->state = 2;
        e->wait = 150;
        message_kind = 8;
        draw_message(1);
        sfx_start(2);
    }
        }
    } else {
        e->px = e->sx + (e->tx - e->sx) * e->t / e->dur;
        e->py = e->sy + (e->ty - e->sy) * e->t / e->dur -
                (e->kind == 1 && e->t > 1 && e->t < e->dur - 1
                 ? 2 : 0);              /* esfera quicando */
    }
}

static void update_item(int dt)
{
    static int gx, gy, tries;
    if (item_kind) {
        item_clock -= dt;
        if (item_clock <= 0) {
            mark_dirty(item_gx, item_gy);
            item_kind = 0;
            item_clock = 450;
        }
        return;
    }
    item_clock -= dt;
    if (item_clock > 0)
        return;
    gx = rand8() % 42;
    for (tries = 0; tries < 42; tries++, gx = (gx + 1) % 42) {
        gy = gx / GRID_W;
        if (!walkable(gx % GRID_W, gy) || TILE_K(gx) != 0)
            continue;
        if (gx % GRID_W == player_gx && gy == player_gy)
            continue;
        item_kind = item_next;
        item_next = item_next == 1 ? 2 : 1;
        item_gx = gx % GRID_W;
        item_gy = gy;
        item_clock = 600;
        return;
    }
    item_clock = 90;
}

static void check_collisions(void)
{
    static int i, dx, dy;
    if (game_state != 0)
        return;
    for (i = 0; i < 5; i++) {
        struct Ent *e = &ents[i];
        if (!e->state)
            continue;
        dx = iabs(e->px - player_px);
        dy = iabs(e->py - player_py);
        if (dx > 5 || dy > 4)
            continue;
        if (hat_timer > 0) {
            add_score(e->kind == 3 ? 2000 : e->kind == 2 ? 1000 : 500);
            kills_count++;
            message_kind = 9;
            draw_message(1);
            sfx_start(5);
            e->state = 0;
            e->wait = e->kind == 3 ? 900 : 450;
        } else if (invuln_timer <= 0) {
            start_death();
            return;
        }
    }
}

static int play_game(void)
{
    static int frame_acc;
    static unsigned int last_ticks;
    frame_acc = 0;
    last_ticks = ticks;

    score = 0;
    lives = 3;
    level = 1;
    deaths_count = 0;
    kills_count = 0;
    teleports_count = 0;
    next_extra = 10000U;
    rng_state ^= ticks | 1;
    setup_level();

    for (;;) {
        static int input, dt, dir, i;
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
        redraw_dirty();

        if (game_state == 0) {
            for (i = 0; i < 2; i++)
                if (aux_timer[i] > 0)
                    aux_timer[i] -= dt;
            if (hat_timer > 0) {
                hat_timer -= dt;
                if (hat_timer <= 0) {
                    hat_timer = 0;
                    message_kind = 0;
                    draw_message(1);
                } else if ((frame_no & 3) == 0) {
                    draw_message(1);
                }
            }
            update_player(dt);
            if (dir >= 0 && player_state == 0 && game_state == 0)
                attempt_step(dir);
            update_item(dt);
            for (i = 0; i < 5; i++)
                update_ent(i, dt);
            check_collisions();
        } else if (game_state == 1) {   /* morrendo */
            state_timer -= dt;
            if (state_timer <= 0) {
                lives--;
                if (lives <= 0) {
                    sound_off();
                    return 0;
                }
                respawn();
            }
        } else {                        /* castelo completo */
            state_timer -= dt;
            if (state_timer <= 0) {
                level++;
                setup_level();
            }
        }
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    level = 1;
    score = 0; lives = 3;
    load_castle(0);
    hat_timer = 0;
    invuln_timer = 0;
    item_kind = 1; item_gx = 1; item_gy = 4;
    game_state = 0;
    player_gx = 3; player_gy = 3;
    player_px = tile_cx(3, 3); player_py = tile_cy(3, 3);
    player_state = 0; player_facing = 1;
    reset_entities();
    {
        static const signed char pose[3][3] =
            {{0, 1, 1}, {2, 5, 1}, {4, 2, 2}};
        int i;
        for (i = 0; i < 3; i++) {
            ents[pose[i][0]].state = 1;
            place_ent(&ents[pose[i][0]], pose[i][1], pose[i][2]);
        }
    }
    draw_scene(0);
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
    draw_text_c(4, "MC-1000", COL_YELLOW, 1);
    draw_entities();
    draw_text_c(18, "CRYSTAL", COL_RED, 3);
    draw_text_c(16, "CRYSTAL", COL_YELLOW, 3);
    draw_text_c(34, "CASTLES", COL_RED, 3);
    draw_text_c(32, "CASTLES", COL_YELLOW, 3);
    rect_fast(0, 140, 128, 52, COL_BLUE);
    {
        static const char *const lines[3] = {
            "PEGUE AS GEMAS",
            "MEL ATRAI - CHAPEU VENCE",
            "MARCELO COELHO SILVA"
        };
        int i;
        for (i = 0; i < 3; i++)
            draw_text_c(146 + i * 10, lines[i],
                        i & 1 ? COL_YELLOW : COL_GREEN, 1);
    }
}

static void wait_fire(int blink)
{
    int input, prev = 0xFFFF;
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
        if (blink && (frame_no & 15) == 0) {
            rect_fast(8, 184, 112, 6, COL_BLUE);
            if (hi_score > 0 && ((frame_no >> 4) & 1)) {
                draw_text(30, 184, "RECORDE", COL_GREEN, 1);
                draw_num(62, 184, hi_score, 5, COL_YELLOW);
            } else if (!((frame_no >> 4) & 1)) {
                draw_text_c(184, "M TECLADO FOGO JOYSTICK",
                            COL_YELLOW, 1);
            }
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
    static const char *const labels[3] =
        {"PONTOS", "CASTELO", "RECORDE"};
    int vals[3], i;
    vals[0] = (int)score;
    vals[1] = level;
    vals[2] = (int)hi_score;
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    for (i = 0; i < 3; i++) {
        draw_text(30, 86 + i * 10, labels[i], COL_GREEN, 1);
        draw_num(62, 86 + i * 10, (unsigned int)vals[i],
                 i == 1 ? 2 : 5, COL_YELLOW);
    }
    draw_text_c(126, "FOGO VOLTA", COL_GREEN, 1);
    wait_fire(0);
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
    static const unsigned char init_tab[][2] = {
        {0x04, 0x01}, {0x05, 0x01}, {0x06, 0x00},
        {0x09, 0x0B}, {0x0A, 0x01}, {0x20, 0xC9},
        {0x23, 0x00}, {0x24, 0x00}, {0x30, 0xC9},
        {0x39, 0x00}, {0x42, 0x00}, {0x4B, 0x00},
        {0x5E, 0x00}, {0x63, 0x00}, {0x64, 0x80},
        {0x65, 0x00}, {0x66, 0x82}
    };
    int i;
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    for (i = 0; i < 256; i++)
        page[i] = 0xFF;             /* musica/shape/etc. desligados */
    for (i = 0; i < 16; i++)
        page[0x0B + i] = 0;         /* MC_RECORD */
    for (i = 0; i < 17; i++)
        page[init_tab[i][0]] = init_tab[i][1];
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

/*
 * KEYSTONE KAPERS MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da perseguicao na loja de
 * departamentos: o policial corre pelos 4 andares, sobe e desce
 * pelas escadas rolantes e pelo elevador, desviando de carrinhos
 * de compras, bolas quicantes e avioes de brinquedo, para pegar
 * o ladrao antes de o relogio zerar. Encostar num obstaculo
 * derruba o policial e custa tempo; capturar o ladrao avanca de
 * fase com bonus pelo tempo restante; objetos valiosos pelo
 * caminho dao pontos. Nenhum codigo, grafico ou som do cartucho
 * original foi copiado; desenhos e sons sao originais, feitos
 * para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 * Numero 16 do catalogo Top 100 do conjunto MC 1000 Software.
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
 *    a loja pede cor para distinguir de relance policial (farda
 *    verde, quepe azul), ladrao (vermelho), carrinhos, bolas e
 *    avioes (amarelo/vermelho) e os pisos dos andares; os 4
 *    andares empilhados usam a altura toda dos dois modos, e os
 *    128 de largura bastam para a corrida de cada andar. No RG6
 *    a cena viraria branco sobre preto e policial, ladrao e
 *    obstaculos se confundiriam pela forma.
 *  - Desenho incremental: a loja e desenhada uma vez por fase;
 *    dentro da fase so as entidades que mudam sao apagadas
 *    (save-under: bytes da VRAM sob o sprite guardados antes de
 *    desenhar e restaurados ao apagar) e redesenhadas.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce/agacha); M/espaco = teclado
 *    (Q sobe/pula, A desce/agacha, O/P lados, M/espaco pula).
 *    Sem isso Q geraria sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: esquerda/direita correr; cima na escada rolante
 * sobe, baixo desce; cima fora dela (ou fogo) pula; baixo fora
 * dela agacha (para o aviao passar); no elevador, cima/baixo
 * move a cabine e esquerda sai quando alinhada num andar.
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
#define NFLOOR      4
#define COP_W       10
#define COP_H       16
#define MAXOBS      6
#define NITEM       3
#define SHAFT_X     112         /* poco do elevador: x 112..127 */
#define RUN_MAX_X   102         /* fim da corrida antes da porta */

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

static const unsigned char spr_cop_run1[] = { 0x00,0x00,0xFF,0xAA,0x00,0x00,0x03,0x02,0xFF,0xAA,0xC0,0x80,0x0F,0x0A,0xFF,0xAA,0xF0,0xA0,0x00,0x00,0xFF,0x55,0x00,0x00,0x00,0x00,0xFF,0x59,0x00,0x00,0x00,0x00,0xFF,0x55,0x00,0x00,0x03,0x00,0xFF,0x00,0x00,0x00,0x0F,0x00,0xFF,0x00,0xC0,0x00,0x0F,0x01,0xFF,0x00,0x00,0x00,0x03,0x00,0xFF,0x00,0x00,0x00,0x03,0x01,0xFF,0x55,0x00,0x00,0x03,0x02,0xFF,0xAA,0x00,0x00,0x03,0x02,0xCF,0x8A,0x00,0x00,0x0F,0x0A,0x03,0x02,0xC0,0x80,0x3C,0x28,0x00,0x00,0xF0,0xA0,0xFC,0xFC,0x00,0x00,0xF0,0xF0 }; /* 10x16 wb=3 */
static const unsigned char spr_cop_run2[] = { 0x00,0x00,0xFF,0xAA,0x00,0x00,0x03,0x02,0xFF,0xAA,0xC0,0x80,0x0F,0x0A,0xFF,0xAA,0xF0,0xA0,0x00,0x00,0xFF,0x55,0x00,0x00,0x00,0x00,0xFF,0x59,0x00,0x00,0x00,0x00,0xFF,0x55,0x00,0x00,0x03,0x00,0xFF,0x00,0x00,0x00,0x0F,0x00,0xFF,0x00,0xC0,0x00,0x0F,0x01,0xFF,0x00,0x00,0x00,0x03,0x00,0xFF,0x00,0x00,0x00,0x03,0x01,0xFF,0x55,0x00,0x00,0x03,0x02,0xFF,0xAA,0x00,0x00,0x00,0x00,0xFC,0xA8,0x00,0x00,0x03,0x02,0xCF,0x8A,0x00,0x00,0x03,0x02,0x03,0x02,0xC0,0x80,0x0F,0x0F,0x00,0x00,0xF0,0xF0 }; /* 10x16 wb=3 */
static const unsigned char spr_cop_duck[] = { 0x00,0x00,0xFF,0xAA,0x00,0x00,0x03,0x02,0xFF,0xAA,0xC0,0x80,0x0F,0x0A,0xFF,0xAA,0xF0,0xA0,0x00,0x00,0xFF,0x55,0x00,0x00,0x03,0x00,0xFF,0x00,0x00,0x00,0x0F,0x00,0xFF,0x00,0xC0,0x00,0x03,0x02,0xFF,0xAA,0x00,0x00,0x0F,0x0A,0x03,0x02,0xC0,0x80,0x3C,0x28,0x00,0x00,0xF0,0xA0,0xFC,0xFC,0x00,0x00,0xF0,0xF0 }; /* 10x10 wb=3 */
static const unsigned char spr_thief_run1[] = { 0x0F,0x0F,0xF0,0xF0,0x00,0x00,0x3F,0x3F,0xFC,0xFC,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0xFF,0x05,0xF0,0x50,0x00,0x00,0xFF,0x01,0xFC,0x74,0x00,0x00,0xFF,0x05,0xF0,0x50,0x00,0x00,0xFF,0x0F,0xFC,0xFC,0x00,0x00,0xFF,0x3F,0xFF,0xFF,0x00,0x00,0x3F,0x1F,0xF0,0xF0,0x00,0x00,0x0F,0x0F,0xFC,0xFC,0x00,0x00,0x0F,0x0A,0xFC,0xA8,0x00,0x00,0x0F,0x0A,0x3C,0x28,0x00,0x00,0x3C,0x28,0x0F,0x0A,0x00,0x00,0xF0,0xA0,0x03,0x02,0xC0,0x80,0xF0,0xF0,0x00,0x00,0xF0,0xF0,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 10x16 wb=3 */
static const unsigned char spr_thief_run2[] = { 0x0F,0x0F,0xF0,0xF0,0x00,0x00,0x3F,0x3F,0xFC,0xFC,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0xFF,0x05,0xF0,0x50,0x00,0x00,0xFF,0x01,0xFC,0x74,0x00,0x00,0xFF,0x05,0xF0,0x50,0x00,0x00,0xFF,0x0F,0xFC,0xFC,0x00,0x00,0xFF,0x3F,0xFF,0xFF,0x00,0x00,0x3F,0x1F,0xF0,0xF0,0x00,0x00,0x0F,0x0F,0xFC,0xFC,0x00,0x00,0x0F,0x0A,0xFC,0xA8,0x00,0x00,0x03,0x02,0xF0,0xA0,0x00,0x00,0x0F,0x0A,0x3C,0x28,0x00,0x00,0x0C,0x08,0x0F,0x0A,0x00,0x00,0x3C,0x3C,0x03,0x03,0xC0,0xC0,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 10x16 wb=3 */
static const unsigned char spr_cart[] = { 0xC0,0x40,0x00,0x00,0x03,0x01,0x3F,0x15,0xFF,0x55,0xFC,0x54,0x3F,0x11,0xFF,0x11,0xF0,0x10,0x3F,0x15,0xFF,0x55,0xF0,0x50,0x0F,0x04,0xFF,0x44,0xC0,0x40,0x0F,0x05,0xFF,0x55,0xC0,0x40,0x03,0x01,0x03,0x01,0x00,0x00,0x0F,0x0F,0x03,0x03,0xC0,0xC0,0x3F,0x3F,0xCF,0xCF,0xF0,0xF0,0x0F,0x0F,0x03,0x03,0xC0,0xC0 }; /* 12x10 wb=3 */
static const unsigned char spr_ball[] = { 0x0F,0x0F,0xF0,0xF0,0x3F,0x35,0xFC,0xFC,0xFF,0xDF,0xFF,0x7F,0xFF,0xFF,0xFF,0xF7,0xFF,0xDF,0xFF,0xFF,0xFF,0xFD,0xFF,0xF7,0x3F,0x3F,0xFC,0xFC,0x0F,0x0F,0xF0,0xF0 }; /* 8x8 wb=2 */
static const unsigned char spr_plane[] = { 0x00,0x00,0x03,0x03,0xC0,0xC0,0x00,0x00,0x00,0x00,0x0F,0x0F,0xC0,0xC0,0x00,0x00,0x0C,0x04,0x0F,0x0F,0x00,0x00,0x00,0x00,0x3F,0x15,0xFF,0xAA,0xFF,0x55,0x00,0x00,0xFF,0x55,0xFF,0xAA,0xFF,0x55,0xF0,0x50,0x3F,0x15,0xFF,0xAA,0xFF,0x55,0x30,0x30,0x0C,0x04,0x0F,0x0F,0x03,0x03,0xF0,0xF0,0x00,0x00,0x0F,0x0F,0x00,0x00,0x00,0x00 }; /* 16x8 wb=4 */
static const unsigned char spr_item_gem[] = { 0x03,0x01,0xC0,0x40,0x0F,0x04,0xF0,0x10,0x3F,0x10,0xFC,0x04,0xFF,0x41,0xFF,0x41,0x3F,0x10,0xFC,0x04,0x0F,0x04,0xF0,0x10,0x03,0x01,0xC0,0x40,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_item_watch[] = { 0x03,0x01,0xC0,0x40,0x0F,0x07,0xF0,0xD0,0x3F,0x1E,0xFC,0xB4,0x3F,0x1E,0xFC,0x74,0x3F,0x1F,0xFC,0xF4,0x0F,0x07,0xF0,0xD0,0x03,0x01,0xC0,0x40,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */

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
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
    } else if (sfx_kind == 1) {
        ay_tone(0, 60 + sfx_frames * 18, 10);          /* pulo */
    } else if (sfx_kind == 2) {
        ay_tone(0, 191 - ((24 - sfx_frames) / 8) * 40, 11);
    } else if (sfx_kind == 3) {
        ay_noise(10, 12);                              /* tombo */
        ay_tone(0, 320 - sfx_frames * 6, 10);
    } else if (sfx_kind == 4) {
        ay_tone(0, 255 - ((60 - sfx_frames) / 12) * 40, 11);
    } else if (sfx_kind == 5) {
        ay_tone(0, 120 + (60 - sfx_frames) * 10, 11);  /* fim */
    } else {
        ay_tone(0, 90, 10);                            /* aviso */
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int cop_x, cop_y, cop_floor;
int thief_x, thief_y, thief_floor;
unsigned int score;
int level;
int time_sec;
int captures;
int hits_count;
int items_found;
int jumps_count;
int elev_feet;                  /* y do piso da cabine do elevador */
int elev_tfloor;                /* andar destino da cabine */
int in_elevator;
int ducking;
int game_state;                 /* 0 titulo 1 jogando 2 captura 3 fim */
int obs_x[MAXOBS], obs_floor[MAXOBS], obs_type[MAXOBS];
int item_x[NITEM], item_floor[NITEM];

static unsigned int hi_score;
static int facing, thief_dir;
static int grav_phase;
static int cabin_drawn_feet;  /* cabine ja desenhada neste y */  /* gravidade a cada 2 passos (nao quadros) */
static int cop_vy, air_vx, grounded;
static int stun, invuln;
static int frame_no, run_anim;
static int climbing, climb_t, climb_dir;
static int climb_x0, climb_y0, climb_x1, climb_y1;
static int thief_acc, obs_acc[MAXOBS], obs_dir[MAXOBS];
static int obs_wait[MAXOBS], obs_phase[MAXOBS], obs_active_n;
static int item_kind[NITEM], item_taken[NITEM];
static unsigned int rng_state;

/* pes de cada andar (0 = terreo, 3 = ultimo) */
static const unsigned char floor_y[NFLOOR] = { 182, 140, 98, 56 };
/* escadas rolantes: ligam o andar i ao i+1, alternando o lado */
static const unsigned char esc_x[3] = { 10, 74, 10 };
static const signed char ball_bounce[16] = {
    0,4,7,10,12,13,14,14,14,14,13,12,10,7,4,0
};

static unsigned int rng(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

/* save-under: bytes da VRAM sob cada entidade, restaurados ao
 * apagar (desenho incremental, sem repintar o fundo) */
#define NSAVE 9                 /* 0 policial 1 ladrao 2-7 obst. 8 elev. */
static unsigned char save_buf[8][64];   /* sprites: ate 4x16 */
static unsigned char cabin_buf[104];    /* cabine: 4x26 */
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_w[NSAVE], save_on[NSAVE];

static void save_under(int slot, int x, int y, int w, int h)
{
    int bx = x >> 2, r;
    unsigned char *dst = slot == 8 ? cabin_buf : save_buf[slot];
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx + w > 32) bx = 32 - w;
    save_bx[slot] = bx;
    save_y[slot] = y;
    save_h[slot] = h;
    save_w[slot] = w;
    save_on[slot] = 1;
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < h; r++, src += 32, dst += w)
        memcpy(dst, src, w);
}

static void restore_under(int slot)
{
    int r;
    unsigned char *dst;
    const unsigned char *src = slot == 8 ? cabin_buf : save_buf[slot];
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    dst = (unsigned char *)(0x8000 + save_y[slot] * 32 +
                            save_bx[slot]);
    for (r = 0; r < save_h[slot]; r++, dst += 32, src += save_w[slot])
        memcpy(dst, src, save_w[slot]);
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

/* ---------------- HUD e cena da loja ---------------- */
static int hud_score, hud_time, hud_level, hud_items;

static void draw_hud(int force)
{
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(2, 8, "TEMPO", COL_GREEN, 1);
        draw_text(62, 2, "FASE", COL_GREEN, 1);
        draw_text(62, 8, "OBJETOS", COL_GREEN, 1);
        hud_score = hud_time = hud_level = hud_items = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 20, 5, COL_BLUE);
        draw_num(28, 2, score, 5, COL_YELLOW);
        mirror_score();
    }
    if (time_sec != hud_time) {
        hud_time = time_sec;
        rect_fast(28, 8, 20, 5, COL_BLUE);
        draw_num(28, 8, time_sec / 60, 2,
                 time_sec <= 10 ? COL_RED : COL_YELLOW);
        draw_text(36, 8, ":", COL_YELLOW, 1);
        draw_num(40, 8, time_sec % 60, 2,
                 time_sec <= 10 ? COL_RED : COL_YELLOW);
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(80, 2, 12, 5, COL_BLUE);
        draw_num(80, 2, level, 2, COL_YELLOW);
    }
    if (items_found != hud_items) {
        hud_items = items_found;
        rect_fast(92, 8, 12, 5, COL_BLUE);
        draw_num(92, 8, items_found, 2, COL_YELLOW);
    }
}

static const char *dept_name[NFLOOR] = {
    "CASA", "ROUPAS", "ELETRO", "BRINQUEDOS"
};

/* cena inteira: so na troca de fase (transicao) */
static void draw_scene(void)
{
    int f, i, x, y;
    draw_hud(1);
    rect_fast(0, HUD_H, SHAFT_X, 192 - HUD_H, COL_BLUE);  /* parede */
    for (f = 0; f < NFLOOR; f++) {
        int feet = floor_y[f];
        /* placa do departamento e prateleira com mercadorias */
        draw_text(4, feet - 38, dept_name[f], COL_GREEN, 1);
        rect_fast(4, feet - 30, 100, 2, COL_GREEN);
        for (x = 6; x < 100; x += 8) {
            unsigned char c = ((x + f * 8) & 16) ? COL_YELLOW
                                                 : COL_RED;
            rect_fast(x, feet - 34, 5, 4, c);
        }
        /* laje do andar */
        rect_fast(0, feet, SHAFT_X, 4, COL_YELLOW);
        rect_fast(0, feet + 4, SHAFT_X, 2, COL_GREEN);
    }
    rect_fast(0, 188, 128, 4, COL_GREEN);                 /* base */
    /* escadas rolantes (rampa diagonal com degraus) */
    for (i = 0; i < 3; i++) {
        int lo = floor_y[i], ex = esc_x[i];
        rect_fast(ex + 16, floor_y[i + 1], 16, 6, COL_BLUE);
        for (x = 0; x <= 26; x += 2) {
            y = lo - (x * 42) / 26;
            rect_fast(ex + x, y - 2, 4, 2, COL_GREEN);
            plot(ex + x, y - 10, COL_YELLOW);      /* corrimao */
            plot(ex + x + 1, y - 10, COL_YELLOW);
        }
        rect_fast(ex, lo - 4, 3, 4, COL_RED);      /* pe da escada */
    }
    /* poco do elevador: trilhos e portas de cada andar */
    rect_fast(SHAFT_X, HUD_H, 16, 192 - HUD_H, COL_GREEN);
    rect_fast(SHAFT_X + 2, HUD_H, 12, 192 - HUD_H, COL_BLUE);
    for (f = 0; f < NFLOOR; f++) {
        int feet = floor_y[f];
        rect_fast(SHAFT_X + 1, feet - 26, 14, 2, COL_YELLOW);
        rect_fast(SHAFT_X + 1, feet - 26, 1, 26, COL_YELLOW);
        rect_fast(SHAFT_X + 14, feet - 26, 1, 26, COL_YELLOW);
    }
    /* objetos valiosos sobre o piso */
    for (i = 0; i < NITEM; i++)
        if (!item_taken[i])
            blit_sprite(item_x[i], floor_y[item_floor[i]] - 8, 2, 8,
                        item_kind[i] ? spr_item_watch : spr_item_gem,
                        0);
}

/* ---------------- entidades: apagar / desenhar ------------------- */
static int obs_y(int i)
{
    int feet = floor_y[obs_floor[i]];
    if (obs_type[i] == 0) return feet - 10;             /* carrinho */
    if (obs_type[i] == 1)                               /* bola */
        return feet - 8 - ball_bounce[obs_phase[i] & 15];
    return feet - 22;                                   /* aviao */
}

static void erase_entities(void)
{
    static const unsigned char order[NSAVE] =
        { 0, 1, 7, 6, 5, 4, 3, 2, 8 };
    int i, slot;
    for (i = 0; i < NSAVE; i++) {
        slot = order[i];
        if (slot == 8 && elev_feet == cabin_drawn_feet)
            continue;           /* cabine parada fica na tela */
        restore_under(slot);
    }
}

static void draw_entities(void)
{
    int i;
    /* cabine do elevador (so redesenha quando se move) */
    if (elev_feet != cabin_drawn_feet) {
        save_under(8, SHAFT_X + 1, elev_feet - 26, 4, 26);
        rect_fast(SHAFT_X + 1, elev_feet - 26, 14, 2, COL_YELLOW);
        rect_fast(SHAFT_X + 1, elev_feet - 2, 14, 2, COL_YELLOW);
        rect_fast(SHAFT_X + 1, elev_feet - 26, 2, 26, COL_YELLOW);
        rect_fast(SHAFT_X + 13, elev_feet - 26, 2, 26, COL_YELLOW);
        rect_fast(SHAFT_X + 6, elev_feet - 24, 1, 22, COL_GREEN);
        rect_fast(SHAFT_X + 9, elev_feet - 24, 1, 22, COL_GREEN);
        cabin_drawn_feet = elev_feet;
    }
    /* obstaculos */
    for (i = 0; i < obs_active_n; i++) {
        int y = obs_y(i);
        if (obs_type[i] == 0) {
            save_under(2 + i, obs_x[i] - 1, y, 4, 10);
            blit_sprite(obs_x[i], y, 3, 10, spr_cart, obs_dir[i] < 0);
        } else if (obs_type[i] == 1) {
            save_under(2 + i, obs_x[i] - 1, y, 3, 8);
            blit_sprite(obs_x[i], y, 2, 8, spr_ball, 0);
        } else {
            save_under(2 + i, obs_x[i] - 1, y, 5, 8);
            blit_sprite(obs_x[i], y, 4, 8, spr_plane, obs_dir[i] < 0);
        }
    }
    /* ladrao */
    save_under(1, thief_x - 1, thief_y, 4, 16);
    blit_sprite(thief_x, thief_y, 3, 16,
                ((frame_no >> 2) & 1) ? spr_thief_run1
                                      : spr_thief_run2,
                thief_dir < 0);
    /* policial (pisca na invulnerabilidade pos-tombo) */
    if (invuln > 30 && ((frame_no >> 2) & 1))
        return;
    if (ducking || stun > 0) {
        save_under(0, cop_x - 1, cop_y + 6, 4, 10);
        blit_sprite(cop_x, cop_y + 6, 3, 10, spr_cop_duck,
                    facing < 0);
    } else {
        save_under(0, cop_x - 1, cop_y, 4, 16);
        blit_sprite(cop_x, cop_y, 3, 16,
                    run_anim && ((frame_no >> 2) & 1) ? spr_cop_run1
                                                      : spr_cop_run2,
                    facing < 0);
    }
}

static int boxes_overlap(int x1, int y1, int w1, int h1,
                         int x2, int y2, int w2, int h2)
{
    return x1 < x2 + w2 && x2 < x1 + w1 &&
           y1 < y2 + h2 && y2 < y1 + h1;
}

/* ---------------- fase: montar / reiniciar ---------------- */
static void obs_spawn(int i, int at_edge)
{
    obs_type[i] = (i + level + (int)(rng() & 1)) % 3;
    obs_floor[i] = rng() & 3;
    obs_dir[i] = (rng() & 1) ? 1 : -1;
    obs_x[i] = at_edge ? (obs_dir[i] > 0 ? 2 : 96)
                       : 10 + (rng() % 84);
    obs_acc[i] = 0;
    obs_phase[i] = rng() & 15;
    obs_wait[i] = 0;
}

static void setup_level(void)
{
    int i;
    cop_floor = 0; cop_x = 8;
    cop_y = floor_y[0] - COP_H;
    facing = 1; cop_vy = 0; air_vx = 0; grounded = 1;
    ducking = 0; climbing = 0; in_elevator = 0;
    stun = 0; invuln = 0;
    thief_floor = 3; thief_x = 88; thief_dir = -1; thief_acc = 0;
    thief_y = floor_y[3] - COP_H;
    elev_feet = floor_y[0]; elev_tfloor = 0;
    time_sec = 65 - 5 * level;
    if (time_sec < 35) time_sec = 35;
    obs_active_n = 2 + level;
    if (obs_active_n > MAXOBS) obs_active_n = MAXOBS;
    for (i = 0; i < MAXOBS; i++) {
        obs_spawn(i, 0);
        obs_wait[i] = i * 40;   /* entram escalonados */
        if (obs_floor[i] == cop_floor && obs_x[i] < 40)
            obs_x[i] = 70;      /* nao nasce em cima do policial */
    }
    for (i = 0; i < NITEM; i++) {
        item_floor[i] = (level + i) & 3;
        item_x[i] = 18 + ((level * 37 + i * 41) % 72);
        item_kind[i] = (level + i) & 1;
        item_taken[i] = 0;
    }
    memset(save_on, 0, sizeof(save_on));
    cabin_drawn_feet = -1;
    draw_scene();
}

/* escada rolante sob o policial: devolve o indice ou -1;
 * dir=+1 se ele esta no andar de baixo dela, -1 se no de cima */
static int escalator_at(int *dir)
{
    int i, cx = cop_x + COP_W / 2;
    for (i = 0; i < 3; i++) {
        if (cx < esc_x[i] - 2 || cx > esc_x[i] + 30)
            continue;
        if (cop_floor == i) { *dir = 1; return i; }
        if (cop_floor == i + 1) { *dir = -1; return i; }
    }
    return -1;
}

static void update_cop(int input, int jump_edge, int edge)
{
    int dir, esc;
    run_anim = 0;
    ducking = 0;

    if (climbing) {                     /* na escada rolante */
        climb_t++;
        cop_x = climb_x0 + (climb_x1 - climb_x0) * climb_t / 18;
        cop_y = climb_y0 + (climb_y1 - climb_y0) * climb_t / 18;
        run_anim = 1;
        if (climb_t >= 18) {
            cop_floor += climb_dir;
            cop_x = climb_x1;
            cop_y = floor_y[cop_floor] - COP_H;
            climbing = 0;
            grounded = 1;
        }
        return;
    }

    if (in_elevator) {                  /* dentro da cabine */
        if ((edge & MOVE_UP) && elev_tfloor < NFLOOR - 1)
            elev_tfloor++;
        if ((edge & MOVE_DOWN) && elev_tfloor > 0)
            elev_tfloor--;
        cop_x = SHAFT_X + 3;
        cop_y = elev_feet - COP_H;
        if (input & MOVE_LEFT) {
            int f;
            for (f = 0; f < NFLOOR; f++)
                if (elev_feet == floor_y[f]) {
                    in_elevator = 0;
                    cop_floor = f;
                    cop_x = RUN_MAX_X - 2;
                    cop_y = floor_y[f] - COP_H;
                    grounded = 1;
                    facing = -1;
                    break;
                }
        }
        return;
    }

    if (stun > 0) {                     /* caido apos o tombo */
        stun--;
        cop_y = floor_y[cop_floor] - COP_H;
        return;
    }

    /* escada rolante tem prioridade sobre pulo/agachamento */
    esc = escalator_at(&dir);
    if (grounded && esc >= 0 &&
        ((dir > 0 && (input & MOVE_UP)) ||
         (dir < 0 && (input & MOVE_DOWN)))) {
        climbing = 1;
        climb_dir = dir;
        climb_t = 0;
        climb_x0 = cop_x;
        climb_y0 = cop_y;
        climb_x1 = dir > 0 ? esc_x[esc] + 24 : esc_x[esc] + 2;
        climb_y1 = floor_y[cop_floor + dir] - COP_H;
        facing = dir > 0 ? 1 : -1;
        return;
    }

    /* porta do elevador: cima/baixo chama a cabine */
    if (grounded && cop_x >= RUN_MAX_X - 4 &&
        (input & (MOVE_UP | MOVE_DOWN)) &&
        elev_feet != floor_y[cop_floor]) {
        elev_tfloor = cop_floor;
        return;
    }

    /* agachar (deixa o aviao passar por cima) */
    if (grounded && (input & MOVE_DOWN)) {
        ducking = 1;
        cop_y = floor_y[cop_floor] - COP_H;
        return;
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
        cop_x += vx;
        if (cop_x < 0) cop_x = 0;
        if (cop_x > RUN_MAX_X) cop_x = RUN_MAX_X;
    }

    /* entrar no elevador quando a cabine esta no andar */
    if (grounded && cop_x >= RUN_MAX_X - 2 &&
        (input & MOVE_RIGHT) && elev_feet == floor_y[cop_floor]) {
        in_elevator = 1;
        elev_tfloor = cop_floor;
        cop_x = SHAFT_X + 3;
        cop_y = elev_feet - COP_H;
        sfx_start(6);
        return;
    }

    /* pulo */
    if (jump_edge && grounded) {
        grounded = 0;
        cop_vy = -6;
        air_vx = (input & MOVE_RIGHT) ? 2 :
                 (input & MOVE_LEFT) ? -2 : 0;
        jumps_count++;
        sfx_start(1);
    }

    /* gravidade / piso do andar */
    if (!grounded) {
        cop_y += cop_vy;
        if ((grav_phase++ & 1) == 0 && cop_vy < 5)
            cop_vy++;
        if (cop_vy >= 0 &&
            cop_y + COP_H >= floor_y[cop_floor]) {
            cop_y = floor_y[cop_floor] - COP_H;
            grounded = 1; cop_vy = 0; air_vx = 0;
        }
    } else {
        cop_y = floor_y[cop_floor] - COP_H;
    }
}

static void update_elevator(void)
{
    int target = floor_y[elev_tfloor];
    if (elev_feet < target) elev_feet++;
    else if (elev_feet > target) elev_feet--;
    if (in_elevator) {
        int f;
        cop_y = elev_feet - COP_H;
        for (f = 0; f < NFLOOR; f++)
            if (elev_feet == floor_y[f])
                cop_floor = f;
    }
}

static void update_thief(void)
{
    int speed = 20 + level * 2;         /* 1/16 px por passo */
    if (speed > 34) speed = 34;
    /* foge do policial quando estao no mesmo andar */
    if (thief_floor == cop_floor && !in_elevator && !climbing) {
        int dx = thief_x - cop_x;
        if (dx > -44 && dx < 44)
            thief_dir = dx >= 0 ? 1 : -1;
    }
    thief_acc += speed;
    thief_x += thief_dir * (thief_acc >> 4);
    thief_acc &= 15;
    thief_y = floor_y[thief_floor] - COP_H;
    /* some na borda e reaparece em outro andar, do outro lado */
    if (thief_x > 100 || thief_x < 2) {
        int exited_right = thief_x > 100;
        thief_floor = (thief_floor + 1 + (rng() % 3)) & 3;
        thief_x = exited_right ? 2 : 98;
        thief_dir = exited_right ? 1 : -1;
        thief_y = floor_y[thief_floor] - COP_H;
    }
}

static void update_obstacles(void)
{
    int i;
    for (i = 0; i < obs_active_n; i++) {
        int speed;
        if (obs_wait[i] > 0) {
            obs_wait[i]--;
            continue;
        }
        speed = obs_type[i] == 0 ? 16 + level * 2 :
                obs_type[i] == 1 ? 22 + level * 2 :
                                   28 + level * 2;
        if (speed > 44) speed = 44;
        obs_acc[i] += speed;
        obs_x[i] += obs_dir[i] * (obs_acc[i] >> 4);
        obs_acc[i] &= 15;
        obs_phase[i]++;
        if (obs_x[i] > 104 || obs_x[i] < 0)
            obs_spawn(i, 1);
    }
}

/* devolve 1 se o ladrao foi capturado neste passo */
static int check_events(void)
{
    int i;
    /* objetos valiosos */
    for (i = 0; i < NITEM; i++)
        if (!item_taken[i] && item_floor[i] == cop_floor &&
            !in_elevator && !climbing &&
            boxes_overlap(cop_x, cop_y, COP_W, COP_H,
                          item_x[i], floor_y[item_floor[i]] - 8,
                          8, 8)) {
            item_taken[i] = 1;
            items_found++;
            add_score(item_kind[i] ? 500 : 300);
            rect_fast(item_x[i] - 1, floor_y[item_floor[i]] - 8,
                      10, 8, COL_BLUE);
            sfx_start(2);
        }
    /* obstaculos: encostar derruba e custa 3 segundos */
    if (invuln <= 0 && stun <= 0 && !in_elevator && !climbing) {
        int by = ducking ? cop_y + 6 : cop_y;
        int bh = ducking ? 10 : COP_H;
        for (i = 0; i < obs_active_n; i++) {
            int ow = obs_type[i] == 2 ? 16 :
                     obs_type[i] == 0 ? 12 : 8;
            int oh = obs_type[i] == 0 ? 10 : 8;
            if (obs_wait[i] > 0 || obs_floor[i] != cop_floor)
                continue;
            if (boxes_overlap(cop_x + 1, by + 2, COP_W - 2, bh - 2,
                              obs_x[i] + 1, obs_y(i) + 1,
                              ow - 2, oh - 1)) {
                hits_count++;
                stun = 36;
                invuln = 100;
                time_sec -= 3;
                if (time_sec < 0) time_sec = 0;
                grounded = 1; cop_vy = 0;
                cop_y = floor_y[cop_floor] - COP_H;
                sfx_start(3);
                break;
            }
        }
    }
    /* captura do ladrao */
    if (!in_elevator &&
        boxes_overlap(cop_x + 1, cop_y + 2, COP_W - 2, COP_H - 4,
                      thief_x + 1, thief_y + 2, COP_W - 2,
                      COP_H - 4))
        return 1;
    return 0;
}

/* banner de captura: bonus pelo tempo restante, depois fase nova */
static void capture_banner(int bonus)
{
    int input, prev = 0xFFFF, i;
    game_state = 2;
    rect_fast(10, 66, 108, 62, COL_GREEN);
    rect_fast(12, 68, 104, 58, COL_BLUE);
    draw_text_c(76, "LADRAO PRESO!", COL_RED, 2);
    draw_text_c(74, "LADRAO PRESO!", COL_YELLOW, 2);
    draw_text(30, 96, "BONUS TEMPO", COL_GREEN, 1);
    draw_num(78, 96, bonus, 4, COL_YELLOW);
    draw_text(30, 106, "PONTOS", COL_GREEN, 1);
    draw_num(58, 106, score, 5, COL_YELLOW);
    draw_text(30, 116, "PROXIMA FASE", COL_GREEN, 1);
    draw_num(84, 116, level + 1, 2, COL_YELLOW);
    sfx_start(4);
    for (i = 0; i < 80; i++) {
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

/* joga uma partida; termina quando o relogio zera */
static void play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    unsigned int sec_ticks = ticks;

    score = 0;
    level = 1;
    captures = 0;
    hits_count = 0;
    items_found = 0;
    jumps_count = 0;
    rng_state = (unsigned int)(ticks + 12345U);
    game_state = 1;
    setup_level();

    while (time_sec > 0) {
        int input, dt, step, caught = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        if (dt < 1) dt = 1;
        if (dt > 3) {
            dt = 3;
            last_ticks = now;   /* descarta atraso grande */
        } else {
            last_ticks += (unsigned int)dt * 12U;  /* guarda o resto */
        }
        frame_no++;

        input = read_input();
        erase_entities();
        for (step = 0; step < dt && !caught; step++) {
            int jump_edge = step == 0 &&
                ((input & (MOVE_UP | MOVE_FIRE)) &&
                 !(prev_input & (MOVE_UP | MOVE_FIRE)));
            /* cima na escada/elevador nao e pulo */
            if (input & MOVE_UP) {
                int d;
                if (escalator_at(&d) >= 0 || in_elevator ||
                    cop_x >= RUN_MAX_X - 4)
                    jump_edge = (input & MOVE_FIRE) &&
                        !(prev_input & MOVE_FIRE);
            }
            update_cop(input, jump_edge,
                       step == 0 ? input & ~prev_input : 0);
            update_elevator();
            update_thief();
            update_obstacles();
            if (invuln > 0)
                invuln--;
            caught = check_events();
        }
        prev_input = input;

        if (now - sec_ticks >= 368U) {          /* relogio real */
            sec_ticks += 368U;
            time_sec--;
            if (time_sec > 0 && time_sec <= 10)
                sfx_start(6);
        }

        if (caught) {
            int bonus = time_sec * 10;
            captures++;
            add_score(1000 + bonus);
            draw_entities();
            draw_hud(0);
            capture_banner(bonus);
            level++;
            game_state = 1;
            setup_level();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            sec_ticks = ticks;
            continue;
        }
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    sound_off();
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    level = 1;
    score = 0; captures = 0; items_found = 0;
    rng_state = 999;
    setup_level();
    obs_active_n = 0;
    thief_floor = 1; thief_x = 16; thief_dir = 1;
    thief_y = floor_y[1] - COP_H;
    in_elevator = 1; cop_x = SHAFT_X + 3;
    cop_y = elev_feet - COP_H;
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    rect_fast(6, 16, 116, 52, COL_BLUE);
    rect_fast(6, 16, 116, 2, COL_GREEN);
    rect_fast(6, 66, 116, 2, COL_GREEN);
    draw_text_c(22, "KEYSTONE", COL_RED, 2);
    draw_text_c(20, "KEYSTONE", COL_YELLOW, 2);
    draw_text_c(38, "KAPERS", COL_RED, 3);
    draw_text_c(36, "KAPERS", COL_YELLOW, 3);
    draw_text_c(56, "MC-1000", COL_GREEN, 1);
    draw_entities();
    rect_fast(0, 150, SHAFT_X, 42, COL_BLUE);
    draw_text_c(154, "PEGUE O LADRAO ANTES", COL_YELLOW, 1);
    draw_text_c(161, "DE O TEMPO ACABAR", COL_YELLOW, 1);
    draw_text_c(170, "O P CORRE Q SOBE A DESCE", COL_GREEN, 1);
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
        if ((frame_no & 3) == 0) {      /* ladrao corre no titulo */
            erase_entities();
            update_thief();
            thief_floor = 1;            /* fica no 1o andar */
            thief_y = floor_y[1] - COP_H;
            run_anim = 1;
            draw_entities();
        }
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
    draw_text(30, 106, "CAPTURAS", COL_GREEN, 1);
    draw_num(66, 106, captures, 2, COL_YELLOW);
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

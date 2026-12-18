/*
 * PAC-MAN MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do labirinto: comer pastilhas e
 * energizantes num labirinto fixo com tunel lateral, fugir de 4
 * fantasmas com personalidades distintas (perseguidor, emboscador,
 * flanqueador e timido) que alternam dispersao e perseguicao em
 * ondas, comer fantasmas azuis em cadeia 200/400/800/1600, fruta
 * bonus parada sob a casa dos fantasmas (cereja, morango, laranja,
 * maca, melao, nave, sino e chave por fase), vidas e vida extra.
 * E a versao bem-feita que o cartucho do 2600 nao teve: labirinto
 * de verdade, os 4 fantasmas na tela sem piscar e fruta no lugar
 * certo. Nenhum codigo, grafico ou som do cartucho original foi
 * copiado; labirinto, desenhos e sons sao originais, feitos para
 * o hardware do MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto MC 1000
 * Software (Freeway/H.E.R.O./Pitfall/Ms. Pac-Man MC-1000):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores):
 *    neste jogo a cor e informacao - o heroi e amarelo, as
 *    paredes sao azuis como no classico, o energizante deixa os
 *    fantasmas AZUIS e comestiveis, a fruta e vermelha; em 2
 *    cores esse estado critico se perderia. O CSS=1 (buff/ciano/
 *    magenta/laranja) nao tem amarelo nem azul. Custo declarado:
 *    labirinto de 16x20 casas de 8 px (o arcade tem 28x31), fundo
 *    verde (o CG6 nao tem preto) e os 4 fantasmas vermelhos,
 *    diferenciados pela posicao das pupilas e pela saia.
 *  - Desenho incremental: labirinto desenhado uma vez por fase;
 *    dentro da fase so as entidades que se movem sao apagadas
 *    (repintando as casas sob o sprite) e redesenhadas.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados). Sem isso Q geraria sobe+desce.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt fracionario (passos proporcionais ao
 *    tempo real decorrido).
 *
 * Controles: direcoes movem o heroi (a direcao desejada fica
 * guardada e e aplicada na proxima esquina, como no classico).
 */

#include <stdint.h>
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

#define MAZE_W 16
#define MAZE_H 20
#define MAZE_Y 16               /* topo do labirinto na tela */
#define TUNNEL_ROW 9
#define DOOR_TX 7               /* porta da casa: casas 7,8 da linha 8 */
#define HOUSE_TY 9

/* direcoes: 0 direita, 1 baixo, 2 esquerda, 3 cima (oposta = ^2) */
#define DIR_R 0
#define DIR_D 1
#define DIR_L 2
#define DIR_U 3
static const signed char dir_dx[4] = { 1, 0, -1, 0 };
static const signed char dir_dy[4] = { 0, 1, 0, -1 };

/* casas do labirinto */
#define T_EMPTY 0
#define T_WALL  1
#define T_DOT   2
#define T_ENERG 3
#define T_DOOR  4
#define T_HOUSE 5

/* estados dos fantasmas */
#define G_HOUSE 0
#define G_EXIT  1
#define G_ACTIVE 2
#define G_EYES  3
#define G_ENTER 4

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

/* fonte 3x5 empacotada: 5 linhas de 3 bits em 2 bytes */
struct glyph { char ch; unsigned char lo, hi; };
static const struct glyph font[] = {
    {' ', 0x00, 0x00},
    {'0', 0x6F, 0x7B},
    {'1', 0x97, 0x2C},
    {'2', 0xE7, 0x73},
    {'3', 0xCF, 0x72},
    {'4', 0xC9, 0x5B},
    {'5', 0xCF, 0x79},
    {'6', 0xEF, 0x79},
    {'7', 0x92, 0x72},
    {'8', 0xEF, 0x7B},
    {'9', 0xCF, 0x7B},
    {'A', 0xED, 0x2B},
    {'B', 0xAE, 0x6B},
    {'C', 0x23, 0x39},
    {'D', 0x6E, 0x6B},
    {'E', 0xA7, 0x79},
    {'F', 0xA4, 0x79},
    {'G', 0x6B, 0x39},
    {'H', 0xED, 0x5B},
    {'I', 0x97, 0x74},
    {'J', 0x6A, 0x72},
    {'L', 0x27, 0x49},
    {'M', 0xED, 0x5F},
    {'N', 0xFD, 0x5F},
    {'O', 0x6A, 0x2B},
    {'P', 0xA4, 0x6B},
    {'Q', 0x73, 0x2B},
    {'R', 0xAD, 0x6B},
    {'S', 0x8E, 0x38},
    {'T', 0x92, 0x74},
    {'U', 0x6F, 0x5B},
    {'V', 0x6A, 0x5B},
    {'Y', 0x92, 0x5A},
    {'Z', 0xA7, 0x72},
    {'-', 0xC0, 0x01},
    {'!', 0x82, 0x24},
    {':', 0x10, 0x04},
    {'/', 0xA4, 0x12},
    {0, 0, 0}
};

static const unsigned char pix_mask[4] = { 0xC0, 0x30, 0x0C, 0x03 };
static void plot_fast(int x, int y, unsigned char c)
{
    unsigned char *p = (unsigned char *)(0x8000 + (y << 5) + (x >> 2));
    int sh = 6 - ((x & 3) << 1);
    *p = (unsigned char)((*p & ~pix_mask[x & 3]) | (c << sh));
}

static void draw_text(int x, int y, const char *s, unsigned char c, int scale)
{
    int r, col;
    const struct glyph *g;
    for (; *s; s++) {
        unsigned int bits;
        g = font;
        while (g->ch && g->ch != *s) g++;
        bits = g->lo | (g->hi << 8);
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++)
                if ((bits >> (14 - r * 3 - col)) & 1) {
                    if (scale == 1)
                        plot_fast(x + col, y + r, c);
                    else
                        rect_fast(x + col * scale, y + r * scale,
                             scale, scale, c);
                }
        x += 4 * scale;
    }
}

static int text_w(const char *s, int scale)
{
    int n = 0;
    while (s[n]) n++;
    return n * 4 * scale - scale;
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((128 - text_w(s, scale)) / 2, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits, unsigned char c)
{
    char buf[7];
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

/* ---------------- sprites originais 8x8 (mascara+dados) ------- */
static const unsigned char spr_pac_r[] = { 0x0F, 0x05, 0xF0, 0x50, 0x3F, 0x15, 0xFC, 0x54, 0xFF, 0x55, 0xC0, 0x40, 0xFC, 0x54, 0x00, 0x00, 0xFC, 0x54, 0x00, 0x00, 0xFF, 0x55, 0xC0, 0x40, 0x3F, 0x15, 0xFC, 0x54, 0x0F, 0x05, 0xF0, 0x50 }; /* 8x8 wb=2 */
static const unsigned char spr_pac_u[] = { 0x0C, 0x04, 0x30, 0x10, 0x3C, 0x14, 0x3C, 0x14, 0xF0, 0x50, 0x0F, 0x05, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0x3F, 0x15, 0xFC, 0x54, 0x0F, 0x05, 0xF0, 0x50 }; /* 8x8 wb=2 */
static const unsigned char spr_pac_d[] = { 0x0F, 0x05, 0xF0, 0x50, 0x3F, 0x15, 0xFC, 0x54, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xF0, 0x50, 0x0F, 0x05, 0x3C, 0x14, 0x3C, 0x14, 0x0C, 0x04, 0x30, 0x10 }; /* 8x8 wb=2 */
static const unsigned char spr_pac_c[] = { 0x0F, 0x05, 0xF0, 0x50, 0x3F, 0x15, 0xFC, 0x54, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0x3F, 0x15, 0xFC, 0x54, 0x0F, 0x05, 0xF0, 0x50 }; /* 8x8 wb=2 */
static const unsigned char spr_ghost0[] = { 0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0xFF,0xFF,0xFF,0xFF,0xFF,0xD7,0xFF,0xD7,0xFF,0xDB,0xFF,0xDB,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xCF,0xCF,0x3C,0x3C }; /* 8x8 wb=2 */
static const unsigned char spr_ghost1[] = { 0x0F, 0x0F, 0xF0, 0xF0, 0x3F, 0x3F, 0xFC, 0xFC, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xD7, 0xFF, 0xD7, 0xFF, 0xE7, 0xFF, 0xE7, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xF3, 0xF3, 0xCF, 0xCF }; /* 8x8 wb=2 */
static const unsigned char spr_ghost2[] = { 0x0F, 0x0F, 0xF0, 0xF0, 0x3F, 0x3F, 0xFC, 0xFC, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xE7, 0xFF, 0xE7, 0xFF, 0xD7, 0xFF, 0xD7, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x3C, 0x3C, 0xF3, 0xF3 }; /* 8x8 wb=2 */
static const unsigned char spr_ghost3[] = { 0x0F, 0x0F, 0xF0, 0xF0, 0x3F, 0x3F, 0xFC, 0xFC, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xDB, 0xFF, 0xDB, 0xFF, 0xD7, 0xFF, 0xD7, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xCC, 0xCC, 0xCC, 0xCC }; /* 8x8 wb=2 */
static const unsigned char spr_ghost_fright[] = { 0x0F, 0x0A, 0xF0, 0xA0, 0x3F, 0x2A, 0xFC, 0xA8, 0xFF, 0xAA, 0xFF, 0xAA, 0xFF, 0x99, 0xFF, 0x9A, 0xFF, 0xAA, 0xFF, 0xAA, 0xFF, 0x95, 0xFF, 0x56, 0xFF, 0x99, 0xFF, 0x99, 0xCC, 0x88, 0xCC, 0x88 }; /* 8x8 wb=2 */
static const unsigned char spr_ghost_flash[] = { 0x0F, 0x05, 0xF0, 0x50, 0x3F, 0x15, 0xFC, 0x54, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x77, 0xFF, 0x75, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x7F, 0xFF, 0xFD, 0xFF, 0x77, 0xFF, 0x77, 0xCC, 0x44, 0xCC, 0x44 }; /* 8x8 wb=2 */
static const unsigned char spr_ghost_eyes[] = { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x3C,0x14,0x3C,0x14,0x3C,0x18,0x3C,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_fruit0[] = { 0x00,0x00,0x3C,0x00,0x00,0x00,0xC0,0x00,0x03,0x00,0x00,0x00,0x3C,0x3C,0x3C,0x3C,0xFF,0xFF,0xFF,0xFF,0xFF,0xF7,0xFF,0xDF,0x3F,0x3F,0xFC,0xFC,0x0C,0x0C,0x30,0x30 }; /* 8x8 wb=2 */
static const unsigned char spr_fruit1[] = { 0x0C,0x00,0x30,0x00,0x3F,0x00,0xFC,0x00,0x3F,0x3F,0xFC,0xFC,0xFF,0xDF,0xFF,0xDF,0x3F,0x3F,0xFC,0xFC,0x3F,0x37,0xFC,0xDC,0x0F,0x0F,0xF0,0xF0,0x03,0x03,0xC0,0xC0 }; /* 8x8 wb=2 */
static const unsigned char spr_fruit2[] = { 0x03,0x00,0xC0,0x00,0x0F,0x05,0xF0,0x50,0x3F,0x15,0xFC,0x54,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x3F,0x15,0xFC,0x54,0x0F,0x05,0xF0,0x50 }; /* 8x8 wb=2 */
static const unsigned char spr_fruit3[] = { 0x03,0x00,0x00,0x00,0x0F,0x00,0x3C,0x3C,0x3F,0x3F,0xFC,0xFC,0xFF,0xFF,0xFF,0xFF,0xFF,0xDF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x3F,0x3F,0xFC,0xFC,0x0C,0x0C,0x30,0x30 }; /* 8x8 wb=2 */
static const unsigned char spr_fruit4[] = { 0x0F,0x00,0xF0,0x00,0x3F,0x15,0xFC,0x54,0xFF,0x51,0xFF,0x45,0xFF,0x55,0xFF,0x55,0xFF,0x51,0xFF,0x45,0xFF,0x55,0xFF,0x55,0x3F,0x15,0xFC,0x54,0x0F,0x05,0xF0,0x50 }; /* 8x8 wb=2 */
static const unsigned char spr_fruit5[] = { 0x03, 0x01, 0xC0, 0x40, 0x03, 0x01, 0xC0, 0x40, 0x3F, 0x15, 0xFC, 0x54, 0xFF, 0x5D, 0xFF, 0x75, 0xFF, 0x55, 0xFF, 0x55, 0x33, 0x11, 0xCC, 0x44, 0x0C, 0x04, 0x30, 0x10, 0x00, 0x00, 0x00, 0x00 }; /* nave 8x8 */
static const unsigned char spr_fruit6[] = { 0x03, 0x01, 0xC0, 0x40, 0x0F, 0x05, 0xF0, 0x50, 0x0F, 0x05, 0xF0, 0x50, 0x3F, 0x15, 0xFC, 0x54, 0x3F, 0x15, 0xFC, 0x54, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0x0C, 0x0C, 0x30, 0x30 }; /* sino 8x8 */
static const unsigned char spr_fruit7[] = { 0x3F, 0x15, 0x00, 0x00, 0xC0, 0x40, 0xC0, 0x40, 0xCC, 0x44, 0xC0, 0x40, 0x3F, 0x15, 0x00, 0x00, 0x0C, 0x04, 0x00, 0x00, 0x0F, 0x05, 0xC0, 0x40, 0x0C, 0x04, 0x00, 0x00, 0x0F, 0x05, 0xC0, 0x40 }; /* chave 8x8 */
static const unsigned char *const spr_pac_dir[4] = {
    spr_pac_r, spr_pac_d, spr_pac_r, spr_pac_u  /* esquerda = espelho */
};
static const unsigned char *const spr_ghost[4] = {
    spr_ghost0, spr_ghost1, spr_ghost2, spr_ghost3
};
static const unsigned char *const spr_fruit[8] = {
    spr_fruit0, spr_fruit1, spr_fruit2, spr_fruit3,
    spr_fruit4, spr_fruit5, spr_fruit6, spr_fruit7
};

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
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;   /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;  /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||
                     (scan_line(0xEF) & 0x08);        /* M, espaco */
    if (input_fire_joy || input_fire_key)
        input |= MOVE_FIRE;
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

/* ---------------- som (AY-3-8910, sons originais) --------------
 * Canal A: efeitos. Canal B: sirene de fundo (sobe/desce devagar;
 * mais rapida e aguda com fantasmas azuis, frenetica com olhos
 * voltando). Ruido no canal C: morte. Mixer 0x5C: IOA saida
 * (bit6=1), IOB entrada (bit7=0), tons A/B ligados, tom C
 * desligado, ruido so no C. A varredura da matriz reescreve este
 * mesmo valor no reg7. */

static signed char sfx_frames;
static unsigned char sfx_kind; /*1 waka 2 energizante 3 fantasma 4 fruta
                        5 morte 6 vida extra 7 pronta 8 fase*/
static unsigned char waka_alt;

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

static void tones_off(void)
{
    ay_tone(0, 0, 0);
    ay_tone(1, 0, 0);
    ay_noise(16, 0);
}

static void ay_init(void)
{
    ay_write(7, AY_MIXER);
    tones_off();
    ay_tone(2, 0, 0);
    sfx_frames = 0;
}

static void sound_off(void)
{
    tones_off();
    sfx_frames = 0;
}

static const unsigned char sfx_len[9] = {
    0, 5, 24, 20, 48, 56, 48, 48, 48
};
static void sfx_start(int kind)
{
    if (kind == 1 && sfx_frames > 6)
        return;                         /* waka nao corta efeito maior */
    sfx_kind = kind;
    sfx_frames = sfx_len[kind];
}

static const unsigned char jingle_notes[9] = {
    191, 143, 127, 191, 143, 107, 127, 95, 191
};

static void sfx_tick(int dt)
{
    int f, period;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    f = sfx_frames;
    if (f <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    if (sfx_kind == 5 && f <= 14) {     /* morte: ruido no fim */
        ay_tone(0, 0, 0);
        ay_noise(10, 10);
        return;
    }
    if (sfx_kind >= 4 && sfx_kind != 5) /* fruta/vida/pronta/fase */
        period = jingle_notes[((48 - f) / 6) & 7];
    else if (sfx_kind == 1)             /* waka: alterna dois tons */
        period = waka_alt ? 150 + f * 22 : 260 - f * 22;
    else if (sfx_kind == 2)             /* energizante: varredura */
        period = 80 + f * 10;
    else if (sfx_kind == 3)             /* fantasma comido: sobe */
        period = 80 + f * 17;
    else                                /* morte: desce */
        period = 644 - f * 9;
    ay_tone(0, period, sfx_kind == 3 ? 12 : sfx_kind == 1 ? 9 : 11);
}

/* ---------------- estado exposto (smoke test le pelo .map) ----- */
unsigned int score;
int lives;
int level;
int maze_no;
int dots_left;
int dots_eaten;
int pac_x, pac_y, pac_dir;
int ghost_x[4], ghost_y[4], ghost_state[4];
int ghost_mode;                 /* 0 dispersao 1 perseguicao 2 azul */
int wave_mode;                  /* 0 dispersao 1 perseguicao */
int fright_timer;
int chain_count;
int ghosts_eaten;
int fruit_active, fruit_x, fruit_y, fruit_eaten;
int deaths;
int tunnels_used;
int extra_lives;

static unsigned int hi_score;
static unsigned char grid[MAZE_W * MAZE_H];
static unsigned char wall_col;
static unsigned char pac_want, pac_acc, pac_drawn;
static int pac_dx, pac_dy;
static unsigned char ghost_dir[4], ghost_acc[4], ghost_timer[4];
static unsigned char ghost_drawn[4];
static int ghost_dx[4], ghost_dy[4];
static unsigned char fruit_drawn;
static int fruit_timer, fruit_dx, fruit_dy;
static unsigned char wave_idx;
static int wave_timer;
static int frame_no;
static unsigned char hud_dirty, energ_flash, energ_timer;
static signed char freeze_timer;
static unsigned char popup_on, popup_timer;
static int popup_x, popup_y;
static unsigned int popup_value;
static unsigned int rng_state;

static unsigned int rng_next(void)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    rng_state ^= rng_state << 8;
    return rng_state;
}

static unsigned char cap100(unsigned int v)
{
    v /= 100;
    return (unsigned char)(v > 255 ? 255 : v);
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 = cap100(score);
    *(volatile unsigned char *)0x0124 = cap100(hi_score);
}

static void add_score(unsigned int pts)
{
    unsigned int before = score;
    score += pts;
    if (before < 10000U && score >= 10000U) {
        lives++;
        extra_lives++;
        hud_dirty = 2;
        sfx_start(6);
    }
    if (!hud_dirty)
        hud_dirty = 1;
    mirror_score();
}

/* ---------------- labirinto classico fixo 16x20 ----------------
 * # parede, . pastilha, o energizante, - porta, H casa,
 * espaco = corredor do tunel (linha 9, sai de um lado e entra
 * pelo outro). Um so labirinto, como no classico, com 142
 * pastilhas + 4 energizantes, casa no centro, tunel lateral e
 * o corredor sob a casa onde aparece a fruta. */
/* paredes em bitmap (1 bit por casa, 40 bytes); pastilhas ocupam
 * todo corredor fora do tunel, energizantes nos 4 cantos, casa e
 * porta em posicao fixa - ver load_maze */
static const unsigned char maze_walls[40] = {
    0xFF,0xFF, 0x81,0x81, 0xBD,0xBD, 0xBD,0xBD, 0x80,0x01,
    0xB5,0xAD, 0x85,0xA1, 0xF4,0x2F, 0xF4,0x2F, 0x04,0x20,
    0xF4,0x2F, 0x80,0x01, 0xB9,0x9D, 0x88,0x11, 0xC5,0xA3,
    0x84,0x21, 0xBD,0xBD, 0x8D,0xB1, 0x80,0x01, 0xFF,0xFF
};

static unsigned char tile_at(int tx, int ty)
{
    if (ty == TUNNEL_ROW && (tx < 0 || tx >= MAZE_W))
        return T_EMPTY;
    if (tx < 0 || tx >= MAZE_W || ty < 0 || ty >= MAZE_H)
        return T_WALL;
    return grid[ty * MAZE_W + tx];
}

/* passavel para quem anda no labirinto (heroi, fantasma ativo) */
static int passable(int tx, int ty)
{
    unsigned char t = tile_at(tx, ty);
    return t != T_WALL && t != T_DOOR && t != T_HOUSE;
}

static void load_maze(void)
{
    int tx, ty, i = 0;
    maze_no = 0;                        /* labirinto unico */
    wall_col = COL_BLUE;                /* paredes azuis */
    dots_left = 0;
    for (ty = 0; ty < MAZE_H; ty++) {
        unsigned int walls = (maze_walls[ty << 1] << 8) |
                             maze_walls[(ty << 1) + 1];
        for (tx = 0; tx < MAZE_W; tx++, i++, walls <<= 1) {
            unsigned char t;
            if (walls & 0x8000)
                t = T_WALL;
            else if (ty == HOUSE_TY && tx >= 6 && tx <= 9)
                t = T_HOUSE;
            else if (ty == HOUSE_TY - 1 && (tx == 7 || tx == 8))
                t = T_DOOR;
            else if (ty == TUNNEL_ROW && (tx < 4 || tx > 11))
                t = T_EMPTY;
            else if ((tx == 1 || tx == 14) && (ty == 3 || ty == 13))
                t = T_ENERG;
            else
                t = T_DOT;
            grid[i] = t;
            if (t == T_DOT || t == T_ENERG)
                dots_left++;
        }
    }
    dots_eaten = 0;
}

/* ---------------- desenho do labirinto (incremental) ----------- */

/* casa alinhada de 8 px = 2 bytes por linha na VRAM: desenha
 * escrevendo os bytes direto (bem mais rapido que rect_fast) */
static const unsigned char wall_bl[4] = { 0, 0x15, 0x2A, 0x3F };
static const unsigned char wall_br[4] = { 0, 0x54, 0xA8, 0xFC };
static const unsigned char wall_ball[4] = { 0, 0x55, 0xAA, 0xFF };

static void draw_tile(int tx, int ty)
{
    unsigned char *p;
    unsigned char t, bl, br;
    int i, r;
    if (tx < 0 || tx >= MAZE_W || ty < 0 || ty >= MAZE_H)
        return;
    i = (ty << 4) + tx;
    t = grid[i];
    p = (unsigned char *)(0x8000 + (MAZE_Y << 5) + (ty << 8) + (tx << 1));
    bl = wall_bl[wall_col];
    br = wall_br[wall_col];
    for (r = 0; r < 8; r++, p += 32) {
        unsigned char b0 = 0, b1 = 0;
        if (t == T_WALL) {
            if (r == 0) {
                if (ty > 0 && grid[i - MAZE_W] == T_WALL) {
                    b0 = bl; b1 = br;
                }
            } else if (r == 7) {
                if (ty < MAZE_H - 1 && grid[i + MAZE_W] == T_WALL) {
                    b0 = bl; b1 = br;
                }
            } else {
                b0 = (tx > 0 && grid[i - 1] == T_WALL)
                    ? wall_ball[wall_col] : bl;
                b1 = (tx < MAZE_W - 1 && grid[i + 1] == T_WALL)
                    ? wall_ball[wall_col] : br;
            }
        } else if (t == T_DOT) {
            if (r == 3 || r == 4) {
                b0 = 0x01; b1 = 0x40;
            }
        } else if (t == T_ENERG && energ_flash) {
            if (r >= 2 && r <= 5) {
                b0 = 0x05; b1 = 0x50;
            }
        } else if (t == T_DOOR) {
            if (r == 3 || r == 4)
                b0 = b1 = 0x55;
        }
        p[0] = b0;
        p[1] = b1;
    }
}

static void redraw_tiles(unsigned char type)
{
    int tx, ty;
    for (ty = 0; ty < MAZE_H; ty++)
        for (tx = 0; tx < MAZE_W; tx++)
            if (grid[ty * MAZE_W + tx] == type)
                draw_tile(tx, ty);
}

/* repinta as casas sob um sprite 8x8 em (px,py) do labirinto */
static void restore_tile(int tx, int ty)
{
    if (tx >= 0 && tx < MAZE_W && ty >= 0 && ty < MAZE_H)
        draw_tile(tx, ty);
    else if (ty == TUNNEL_ROW)
        rect_fast(tx * 8, MAZE_Y + ty * 8, 8, 8, COL_GREEN);
}

static void restore_under(int px, int py)
{
    int tx = px >> 3, ty = py >> 3;
    restore_tile(tx, ty);
    if (px & 7)
        restore_tile(tx + 1, ty);
    if (py & 7) {
        restore_tile(tx, ty + 1);
        if (px & 7)
            restore_tile(tx + 1, ty + 1);
    }
}

static void label_num(int x, int y, const char *label,
                      unsigned int value, int digits)
{
    draw_text(x, y, label, COL_BLUE, 1);
    draw_num(x, y + 7, value, digits, COL_RED);
}

static void draw_hud_full(void)
{
    int i, fi = level - 1;
    rect_fast(0, 0, 128, MAZE_Y, COL_GREEN);
    label_num(2, 2, "PONTOS", score, 6);
    label_num(46, 2, "RECORDE", hi_score > score ? hi_score : score, 6);
    label_num(96, 2, "FASE", (unsigned int)level, 2);
    rect_fast(0, 176, 128, 16, COL_GREEN);
    for (i = 0; i < lives - 1 && i < 5; i++)
        blit_sprite(2 + i * 10, 180, 2, 8, spr_pac_r, 0);
    if (fi > 7) fi = 7;
    blit_sprite(112, 180, 2, 8, spr_fruit[fi], 0);
    hud_dirty = 0;
}

static void draw_maze(void)
{
    int tx, ty;
    rect_fast(0, 0, 128, 192, COL_GREEN);
    for (ty = 0; ty < MAZE_H; ty++)
        for (tx = 0; tx < MAZE_W; tx++)
            if (grid[ty * MAZE_W + tx] != T_EMPTY &&
                grid[ty * MAZE_W + tx] != T_HOUSE)
                draw_tile(tx, ty);
    draw_hud_full();
}

static void draw_score(void)
{
    rect_fast(2, 9, 24, 5, COL_GREEN);
    draw_num(2, 9, score, 6, COL_RED);
    rect_fast(46, 9, 24, 5, COL_GREEN);
    draw_num(46, 9, hi_score > score ? hi_score : score, 6, COL_RED);
    hud_dirty = 0;
}

/* sprite 8x8 em coordenadas do labirinto, com recorte no tunel */
static void draw_sprite_m(int px, int py, const unsigned char *spr,
                          int mirror)
{
    int sx = px, sy = MAZE_Y + py;
    if (sx >= 0 && sx <= 120) {
        blit_sprite(sx, sy, 2, 8, spr, mirror);
    } else {
        int r, c;
        for (r = 0; r < 8; r++)
            for (c = 0; c < 8; c++) {
                int sc = mirror ? 7 - c : c;
                int byte_i = r * 4 + (sc >> 2) * 2;
                int sh = 6 - (sc & 3) * 2;
                if ((spr[byte_i] >> sh) & 3)
                    plot(sx + c, sy + r,
                         (unsigned char)((spr[byte_i + 1] >> sh) & 3));
            }
    }
}



static const unsigned char *pac_sprite(void)
{
    if ((frame_no >> 2) & 1)
        return spr_pac_c;
    return spr_pac_dir[pac_dir];
}

static const unsigned char *ghost_sprite(int i)
{
    if (ghost_state[i] == G_EYES || ghost_state[i] == G_ENTER)
        return spr_ghost_eyes;
    if (ghost_state[i] == G_ACTIVE && fright_timer > 0) {
        if (fright_timer < 60 && ((fright_timer >> 3) & 1))
            return spr_ghost_flash;
        return spr_ghost_fright;
    }
    return spr_ghost[i];
}

static void erase_entities(void)
{
    int i;
    if (popup_on) {
        restore_under(popup_x, popup_y);
        restore_under(popup_x + 8, popup_y);
    }
    if (pac_drawn) {
        restore_under(pac_dx, pac_dy);
        pac_drawn = 0;
    }
    for (i = 0; i < 4; i++)
        if (ghost_drawn[i]) {
            restore_under(ghost_dx[i], ghost_dy[i]);
            ghost_drawn[i] = 0;
        }
    if (fruit_drawn) {
        restore_under(fruit_dx, fruit_dy);
        fruit_drawn = 0;
    }
}

static void draw_entities(void)
{
    int i, fi;
    if (fruit_active) {
        fi = level - 1;
        if (fi > 7) fi = 7;
        draw_sprite_m(fruit_x, fruit_y, spr_fruit[fi], 0);
        fruit_dx = fruit_x; fruit_dy = fruit_y; fruit_drawn = 1;
    }
    for (i = 3; i >= 0; i--) {
        draw_sprite_m(ghost_x[i], ghost_y[i], ghost_sprite(i), 0);
        ghost_dx[i] = ghost_x[i]; ghost_dy[i] = ghost_y[i];
        ghost_drawn[i] = 1;
    }
    draw_sprite_m(pac_x, pac_y, pac_sprite(),
                  pac_dir == DIR_L && !((frame_no >> 2) & 1));
    pac_dx = pac_x; pac_dy = pac_y; pac_drawn = 1;
    if (popup_on) {
        int px = popup_x;
        if (px < 0) px = 0;
        if (px > 112) px = 112;
        draw_num(px, MAZE_Y + popup_y + 1, popup_value, 4, COL_BLUE);
    }
}

/* ---------------- mecanica ------------------------------------- */

static const unsigned char fright_table[8] = {
    180, 150, 120, 90, 60, 30, 15, 0   /* quadros a 30 fps */
};
static const unsigned int fruit_points[8] = {
    100, 300, 500, 700, 1000, 2000, 3000, 5000
    /* cereja, morango, laranja, maca, melao, nave, sino, chave */
};
static const int wave_table[8] = {
    210, 600, 210, 600, 150, 600, 150, 0  /* 0 = perseguicao final */
};
static const signed char scatter_tx[4] = { 14, 1, 14, 1 };
static const signed char scatter_ty[4] = { 1, 1, 18, 18 };

static int ghost_speed(int i)
{
    int sp = 13 + level;
    if (sp > 17) sp = 17;
    if (fright_timer > 0)
        return 9;
    if ((ghost_y[i] >> 3) == TUNNEL_ROW &&
        ((ghost_x[i] >> 3) < 4 || (ghost_x[i] >> 3) > 11))
        return 8;                       /* devagar no tunel */
    return sp;
}

static void reverse_ghosts(void)
{
    int i;
    for (i = 0; i < 4; i++)
        if (ghost_state[i] == G_ACTIVE)
            ghost_dir[i] ^= 2;
}

static int target_x, target_y;
static void ghost_target(int i)
{
    int px = pac_x >> 3, py = pac_y >> 3;
    if (ghost_state[i] == G_EYES) {
        target_x = DOOR_TX;
        target_y = TUNNEL_ROW - 2;
    } else if (wave_mode == 0) {       /* dispersao: cada um ao canto */
        target_x = scatter_tx[i];
        target_y = scatter_ty[i];
    } else if (i == 0) {               /* perseguidor: o heroi */
        target_x = px;
        target_y = py;
    } else if (i == 1) {               /* emboscador: 4 a frente */
        target_x = px + dir_dx[pac_dir] * 4;
        target_y = py + dir_dy[pac_dir] * 4;
    } else if (i == 2) {               /* flanqueador: vetor dobrado */
        target_x = (px + dir_dx[pac_dir] * 2) * 2 - (ghost_x[0] >> 3);
        target_y = (py + dir_dy[pac_dir] * 2) * 2 - (ghost_y[0] >> 3);
    } else {                            /* timido: perto, foge */
        int dx = (ghost_x[i] >> 3) - px;
        int dy = (ghost_y[i] >> 3) - py;
        if (dx * dx + dy * dy > 64) {
            target_x = px;
            target_y = py;
        } else {
            target_x = scatter_tx[i];
            target_y = scatter_ty[i];
        }
    }
}

/* distancia (em casas, BFS) de cada casa ate a porta da casa,
 * empacotada em 5 bits por casa e so da metade esquerda do
 * labirinto (simetrico): 160 casas = 100 bytes; 31 = parede.
 * Os olhos usam isto em vez da distancia euclidiana, que tem
 * minimo local sob a casa e prenderia os olhos em loop no
 * corredor da fruta. Tabela gerada do labirinto fixo. */
static const unsigned char door_dist[100] = {
    0xFF,0xFF,0xFF,0xFF,0xFF,0x9F,0x2D,0x95,0xD0,0xF9,0x7F,0xFD,
    0xFF,0xBF,0xF9,0x5F,0xFD,0xFF,0x7F,0xF9,0x3F,0xA1,0x63,0x0A,
    0x29,0x5F,0xFD,0x7F,0xFE,0xF8,0x7F,0xA9,0x84,0xBE,0xF8,0xFF,
    0xFF,0x9F,0x7E,0x00,0xFF,0xFF,0xAF,0xBE,0xF8,0xCF,0x35,0xB6,
    0xFE,0xFF,0xFF,0xFF,0xCF,0x3E,0x8C,0x1F,0x3E,0xD7,0xDC,0x83,
    0x3F,0xFE,0xFF,0x1F,0xFC,0x5F,0x4E,0xFA,0x61,0x94,0xFF,0xD3,
    0x6A,0xBF,0xFC,0xDF,0x56,0x7B,0xFF,0xA4,0xFF,0xFE,0xFF,0x3F,
    0xFD,0x1F,0x67,0xFD,0x7F,0xFD,0x3F,0xEB,0x8C,0xAF,0xBD,0xFF,
    0xFF,0xFF,0xFF,0xFF
};

static int dist_to_door(int tx, int ty)
{
    int bit, byte, shift, v;
    if (ty == TUNNEL_ROW && tx < 0)
        return dist_to_door(MAZE_W - 1, ty) + 1;
    if (ty == TUNNEL_ROW && tx >= MAZE_W)
        return dist_to_door(0, ty) + 1;
    if (tx > 7)
        tx = 15 - tx;                   /* labirinto simetrico */
    bit = (ty * 8 + tx) * 5;
    byte = bit >> 3;
    shift = bit & 7;
    v = door_dist[byte] >> shift;
    if (shift > 3)
        v |= door_dist[byte + 1] << (8 - shift);
    return v & 31;
}

/* escolhe direcao numa esquina: sem voltar atras (salvo beco),
 * menor distancia a casa-alvo; azul = sorteio */
static int choose_dir(int tx, int ty, int cur_dir,
                      int gx, int gy, int random_pick, int eyes)
{
    static const unsigned char order[4] = { DIR_U, DIR_L, DIR_D, DIR_R };
    unsigned char options[4];
    int i, best = -1, best_d = 0, n_opt = 0;
    for (i = 0; i < 4; i++) {
        int d = order[i], nx, ny;
        if (d == (cur_dir ^ 2))
            continue;
        nx = tx + dir_dx[d];
        ny = ty + dir_dy[d];
        if (!passable(nx, ny))
            continue;
        options[n_opt++] = (unsigned char)d;
        if (!random_pick) {
            int dx = nx - gx, dy = ny - gy;
            int dist = eyes ? dist_to_door(nx, ny)
                            : dx * dx + dy * dy;
            if (best < 0 || dist < best_d) {
                best = d;
                best_d = dist;
            }
        }
    }
    if (n_opt == 0)
        return cur_dir ^ 2;             /* beco: volta */
    if (random_pick)
        return options[(rng_next() >> 8) % n_opt];
    return best;
}

static void wrap_tunnel(int *x, int is_pac)
{
    if (*x < -8) {
        *x = 128;
        if (is_pac) tunnels_used++;
    } else if (*x > 128) {
        *x = -8;
        if (is_pac) tunnels_used++;
    }
}

static void spawn_fruit(void)
{
    fruit_active = 1;
    fruit_timer = 285;                  /* ~9,5 s, parada no lugar */
    fruit_x = 60;                       /* sob a casa, entre as */
    fruit_y = 11 * 8;                   /* casas 7 e 8 da linha 11 */
}

static void eat_at_pac_tile(void)
{
    int tx = pac_x >> 3, ty = pac_y >> 3;
    unsigned char t;
    if ((pac_x & 7) || (pac_y & 7) ||
        tx < 0 || tx >= MAZE_W || ty < 0 || ty >= MAZE_H)
        return;
    t = grid[ty * MAZE_W + tx];
    if (t != T_DOT && t != T_ENERG)
        return;
    grid[ty * MAZE_W + tx] = T_EMPTY;
    dots_left--;
    dots_eaten++;
    if ((dots_eaten == 45 || dots_eaten == 100) && !fruit_active)
        spawn_fruit();
    if (t == T_DOT) {
        add_score(10);
        waka_alt ^= 1;
        sfx_start(1);
    } else {
        int fi = level - 1;
        if (fi > 7) fi = 7;
        add_score(50);
        chain_count = 0;
        if (fright_table[fi] > 0) {
            fright_timer = fright_table[fi];
            ghost_mode = 2;
        }
        reverse_ghosts();
        sfx_start(2);
    }
}

static void move_pac(void)
{
    int sp = (fright_timer > 0) ? 17 : 16;
    pac_acc += sp;
    while (pac_acc >= 16) {
        pac_acc -= 16;
        if ((pac_x & 7) == 0 && (pac_y & 7) == 0) {
            int tx = pac_x >> 3, ty = pac_y >> 3;
            eat_at_pac_tile();
            if (passable(tx + dir_dx[pac_want],
                         ty + dir_dy[pac_want]))
                pac_dir = pac_want;
            if (!passable(tx + dir_dx[pac_dir],
                          ty + dir_dy[pac_dir]))
                break;                  /* parede: espera direcao */
        }
        pac_x += dir_dx[pac_dir];
        pac_y += dir_dy[pac_dir];
        wrap_tunnel(&pac_x, 1);
    }
}

static void move_ghost(int i)
{
    int x = ghost_x[i], y = ghost_y[i], sp;
    if (ghost_state[i] == G_HOUSE) {
        if (ghost_timer[i] > 0)
            ghost_timer[i]--;
        else
            ghost_state[i] = G_EXIT;
        ghost_y[i] = HOUSE_TY * 8 +
            (((frame_no >> 3) + i) & 1 ? 2 : -2);   /* balanca */
        return;
    }
    if (ghost_state[i] == G_EXIT || ghost_state[i] == G_ENTER) {
        int target_y = (ghost_state[i] == G_EXIT)
            ? (TUNNEL_ROW - 2) * 8 : HOUSE_TY * 8;
        if (x != DOOR_TX * 8)
            x += (x < DOOR_TX * 8) ? 1 : -1;
        else if (y != target_y)
            y += (y < target_y) ? 1 : -1;
        ghost_x[i] = x;
        ghost_y[i] = y;
        if (x == DOOR_TX * 8 && y == target_y) {
            if (ghost_state[i] == G_EXIT) {
                ghost_state[i] = G_ACTIVE;
                ghost_dir[i] = (i & 1) ? DIR_R : DIR_L;
            } else {
                ghost_state[i] = G_EXIT;
            }
        }
        return;
    }
    sp = (ghost_state[i] == G_EYES) ? 30 : ghost_speed(i);
    ghost_acc[i] += (unsigned char)sp;
    while (ghost_acc[i] >= 16) {
        ghost_acc[i] -= 16;
        if ((x & 7) == 0 && (y & 7) == 0) {
            int tx = x >> 3, ty = y >> 3;
            if (ghost_state[i] == G_EYES &&
                ty == TUNNEL_ROW - 2 &&
                (tx == DOOR_TX || tx == DOOR_TX + 1)) {
                ghost_state[i] = G_ENTER;
                ghost_x[i] = x;
                ghost_y[i] = y;
                return;
            }
            if (tx >= 0 && tx < MAZE_W) {
                ghost_target(i);
                ghost_dir[i] = (unsigned char)choose_dir(tx, ty,
                    ghost_dir[i], target_x, target_y,
                    ghost_state[i] == G_ACTIVE && fright_timer > 0,
                    ghost_state[i] == G_EYES);
            }
        }
        x += dir_dx[ghost_dir[i]];
        y += dir_dy[ghost_dir[i]];
        wrap_tunnel(&x, 0);
    }
    ghost_x[i] = x;
    ghost_y[i] = y;
}

static void move_fruit(void)
{
    /* a fruta classica nao passeia: fica sob a casa ate sumir */
    if (fruit_active && --fruit_timer <= 0)
        fruit_active = 0;
}

static void set_popup(int x, int y, unsigned int value, int timer)
{
    popup_on = 1;
    popup_x = x - 4;
    popup_y = y;
    popup_value = value;
    popup_timer = (unsigned char)timer;
}

static int near_pac(int x, int y)
{
    int dx = x - pac_x, dy = y - pac_y;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    return dx < 6 && dy < 6;
}

/* um passo de jogo (1/30 s); devolve 0, 1 = morreu, 2 = fase limpa */
static int game_step(void)
{
    int i;
    /* ondas dispersao/perseguicao (pausam com fantasmas azuis) */
    if (fright_timer > 0) {
        fright_timer--;
        if (fright_timer == 0)
            ghost_mode = wave_mode;
    } else if (wave_table[wave_idx] > 0) {
        if (++wave_timer >= wave_table[wave_idx]) {
            wave_timer = 0;
            if (wave_idx < 7)
                wave_idx++;
            wave_mode = wave_idx & 1;
            ghost_mode = wave_mode;
            reverse_ghosts();
        }
    }
    move_pac();
    if (dots_left <= 0)
        return 2;
    for (i = 0; i < 4; i++)
        move_ghost(i);
    move_fruit();
    if (popup_timer > 0 && --popup_timer == 0)
        popup_on = 0;
    /* fruta comida */
    if (fruit_active && near_pac(fruit_x, fruit_y)) {
        int fi = level - 1;
        if (fi > 7) fi = 7;
        fruit_active = 0;
        fruit_eaten++;
        add_score(fruit_points[fi]);
        set_popup(fruit_x, fruit_y, fruit_points[fi], 30);
        sfx_start(4);
    }
    /* fantasmas */
    for (i = 0; i < 4; i++) {
        if (ghost_state[i] != G_ACTIVE)
            continue;
        if (!near_pac(ghost_x[i], ghost_y[i]))
            continue;
        if (fright_timer > 0) {
            unsigned int pts = 200U << chain_count;
            if (chain_count < 3)
                chain_count++;
            ghosts_eaten++;
            add_score(pts);
            ghost_state[i] = G_EYES;
            set_popup(ghost_x[i], ghost_y[i], pts, 14);
            freeze_timer = 14;          /* pausa classica dos pontos */
            sfx_start(3);
        } else {
            return 1;
        }
    }
    return 0;
}

static void siren_tick(void)
{
    int i;
    for (i = 0; i < 4; i++)
        if (ghost_state[i] == G_EYES || ghost_state[i] == G_ENTER) {
            ay_tone(1, 90 + ((frame_no >> 1) & 15) * 6, 5);
            return;
        }
    if (fright_timer > 0)
        ay_tone(1, 200 + ((frame_no >> 2) & 31) * 5, 5);
    else
        ay_tone(1, 300 + ((frame_no >> 4) & 15) * 4, 3);
}

static void reset_positions(void)
{
    static const unsigned char start_x[4] = { 7, 7, 6, 8 };
    int i, delay;
    pac_x = 7 * 8;
    pac_y = 18 * 8;
    pac_dir = DIR_L;
    pac_want = DIR_L;
    pac_acc = 0;
    pac_drawn = 0;
    for (i = 0; i < 4; i++) {
        ghost_x[i] = start_x[i] * 8;
        ghost_y[i] = (i == 0 ? TUNNEL_ROW - 2 : HOUSE_TY) * 8;
        ghost_dir[i] = i == 0 ? DIR_L : DIR_U;
        ghost_state[i] = i == 0 ? G_ACTIVE : G_HOUSE;
        ghost_acc[i] = 0;
        ghost_drawn[i] = 0;
        ghost_timer[i] = 0;
    }
    /* flanqueador e timido esperam na casa (menos a cada fase);
     * perseguidor ja fora, emboscador sai ja */
    delay = 90 - (level - 1) * 20;
    ghost_timer[2] = (unsigned char)(delay < 15 ? 15 : delay);
    delay = 210 - (level - 1) * 40;
    ghost_timer[3] = (unsigned char)(delay < 30 ? 30 : delay);
    fruit_active = 0;
    fruit_drawn = 0;
    fright_timer = 0;
    chain_count = 0;
    freeze_timer = 0;
    popup_on = 0;
    wave_idx = 0;
    wave_timer = 0;
    wave_mode = 0;
    ghost_mode = 0;
    energ_flash = 1;
    energ_timer = 0;
}

/* ---------------- partida -------------------------------------- */

static void read_direction(int input)
{
    if (input & MOVE_UP)
        pac_want = DIR_U;
    else if (input & MOVE_DOWN)
        pac_want = DIR_D;
    else if (input & MOVE_LEFT)
        pac_want = DIR_L;
    else if (input & MOVE_RIGHT)
        pac_want = DIR_R;
    if (pac_want == (pac_dir ^ 2))
        pac_dir = pac_want;             /* meia-volta imediata */
}

static void ready_screen(void)
{
    int i;
    draw_maze();
    draw_entities();
    rect_fast(36, MAZE_Y + 11 * 8, 56, 8, COL_BLUE);
    draw_text_c(MAZE_Y + 11 * 8 + 2, "PRONTO!", COL_YELLOW, 1);
    sfx_start(7);
    for (i = 0; i < 60; i++) {
        read_direction(read_input());
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
    /* apaga o aviso repintando as casas da linha 11 */
    {
        int tx;
        for (tx = 4; tx < 12; tx++)
            draw_tile(tx, 11);
    }
    pac_drawn = 0;
    {
        int j;
        for (j = 0; j < 4; j++)
            ghost_drawn[j] = 0;
    }
    fruit_drawn = 0;
}

static void death_animation(void)
{
    int i;
    deaths++;
    ay_tone(1, 0, 0);                   /* sirene cala */
    erase_entities();
    /* fantasmas somem, o heroi gira e some */
    for (i = 0; i < 56; i++) {
        restore_under(pac_x, pac_y);
        if (i < 44) {
            pac_dir = (i >> 3) & 3;
            draw_sprite_m(pac_x, pac_y,
                        (i & 4) ? spr_pac_c : spr_pac_dir[pac_dir],
                        pac_dir == DIR_L && !(i & 4));
        }
        if (i == 4)
            sfx_start(5);
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    restore_under(pac_x, pac_y);
    sound_off();
}

static void level_clear_animation(void)
{
    int i, tx, ty;
    unsigned char saved = wall_col;
    ay_tone(1, 0, 0);
    erase_entities();
    draw_entities();
    sfx_start(8);
    for (i = 0; i < 8; i++) {
        int j;
        wall_col = (i & 1) ? saved : COL_YELLOW;
        redraw_tiles(T_WALL);
        draw_entities();
        for (j = 0; j < 8; j++) {
            sfx_tick(1);
            frame_wait();
            frame_no++;
        }
    }
    wall_col = saved;
    sound_off();
}

/* joga ate morrer ou limpar a fase; devolve 1 = morreu, 2 = limpou */
static int play_life(void)
{
    unsigned int last_ticks;
    int dt_acc = 0;
    reset_positions();
    ready_screen();
    last_ticks = ticks;
    for (;;) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        /* dt fracionario: passos proporcionais ao tempo real,
         * mesmo se o quadro passar dos 12 ticks */
        dt_acc += (int)(now - last_ticks);
        last_ticks = now;
        dt = dt_acc / 12;
        dt_acc -= dt * 12;
        if (dt > 3) {
            dt = 3;
            dt_acc = 0;
        }
        frame_no++;

        input = read_input();
        read_direction(input);
        erase_entities();
        if (freeze_timer > 0) {
            freeze_timer -= dt;
        } else {
            for (step = 0; step < dt && result == 0; step++)
                result = game_step();
        }
        /* energizantes piscam */
        if (++energ_timer >= 15) {
            energ_timer = 0;
            energ_flash ^= 1;
            redraw_tiles(T_ENERG);
        }
        draw_entities();
        if (hud_dirty == 2)
            draw_hud_full();
        else if (hud_dirty)
            draw_score();
        if (result == 1) {
            death_animation();
            return 1;
        }
        if (result == 2) {
            level_clear_animation();
            return 2;
        }
        siren_tick();
        sfx_tick(dt);
        frame_wait();
    }
}

static void play_game(void)
{
    score = 0;
    lives = 3;
    level = 1;
    ghosts_eaten = 0;
    fruit_eaten = 0;
    deaths = 0;
    tunnels_used = 0;
    extra_lives = 0;
    rng_state = 0xACE1;
    mirror_score();
    for (;;) {
        int result;
        load_maze();                    /* mesmo labirinto, mais rapido */
        hud_dirty = 1;
        do {
            result = play_life();
            if (result == 1) {
                lives--;
                hud_dirty = 1;
                if (lives <= 0)
                    return;
            }
        } while (result == 1);
        level++;
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */

static void panel(int x, int y, int w, int h)
{
    rect_fast(x, y, w, h, COL_YELLOW);
    rect_fast(x + 2, y + 2, w - 4, h - 4, COL_BLUE);
}

static void draw_title(void)
{
    int i;
    static const char *const names[4] = {
        "PERSEGUIDOR", "EMBOSCADOR", "FLANQUEADOR", "TIMIDO"
    };
    load_maze();
    level = 1;
    lives = 3;
    score = 0;
    draw_maze();
    panel(14, 40, 100, 104);
    draw_text_c(48, "PAC-MAN", COL_RED, 2);
    draw_text_c(46, "PAC-MAN", COL_YELLOW, 2);
    draw_text_c(62, "MC-1000", COL_YELLOW, 1);
    for (i = 0; i < 4; i++) {
        blit_sprite(28, 74 + i * 11, 2, 8, spr_ghost[i], 0);
        draw_text(40, 76 + i * 11, names[i], COL_YELLOW, 1);
    }
    rect_fast(27, 117, 10, 10, COL_GREEN);
    blit_sprite(28, 118, 2, 8, spr_ghost_fright, 0);
    draw_text(40, 120, "AZUL: COMA!", COL_YELLOW, 1);
    draw_text_c(132, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    rect_fast(0, 176, 128, 16, COL_GREEN);
    /* desfile na linha de baixo: heroi perseguido pelos 4 */
    draw_sprite_m(76, 18 * 8, spr_pac_r, 0);
    for (i = 0; i < 4; i++)
        draw_sprite_m(64 - i * 12, 18 * 8, spr_ghost[i], 0);
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    draw_title();
    sound_off();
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
            rect_fast(8, 182, 112, 7, COL_GREEN);
            if ((frame_no >> 4) & 1)
                draw_text_c(183, "M TECLADO / FOGO JOY",
                            COL_BLUE, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    sound_off();
    panel(14, 52, 100, 84);
    draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 86, "PONTOS", COL_YELLOW, 1);
    draw_num(58, 86, score, 6, COL_YELLOW);
    draw_text(30, 106, "RECORDE", COL_YELLOW, 1);
    draw_num(62, 106, hi_score, 6, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(118, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(126, "FOGO VOLTA", COL_YELLOW, 1);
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
    for (i = 0; i < 16; i++) {
        MC_RECORD[i] = 0;
        if (i < 4)
            MC_KEY0[i] = 0xFF;
    }
    *MC_JOB = 0xC9;                 /* RET */
    *MC_SCOREA = 0;
    *MC_SCOREB = 0;
    *MC_SHAPE0 = 0xFF;
    *MC_JOBM = 0xC9;                /* RET */
    page[0x39] = page[0x42] = page[0x4B] = page[0x5E] = 0;
    *MC_DSNAM = 0x8000;
    *MC_DENAM = 0x8200;
}

int main(void)
{
    hi_score = 0;
    frame_no = 0;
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

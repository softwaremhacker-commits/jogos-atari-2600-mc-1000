/*
 * GALAXIAN MC-1000 - conversao homebrew para o CCE MC-1000
 * ---------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da formacao de alienigenas que
 * balanca no topo da tela e mergulha em ataques individuais e em
 * esquadrilha (a nave capitania escoltada por vermelhos),
 * atirando durante o mergulho e voltando a formacao pelo topo,
 * contra a nave do jogador com um tiro por vez. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos e
 * sons sao originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 * No 27 do catalogo Top 100 do Atari 2600, conjunto MC 1000
 * Software (pedido de 2026-12-18).
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6/HGR porque a leitura do jogo e por cor: as fileiras
 *    (azuis, roxos, vermelhos, capitania) valem pontos
 *    diferentes e precisam se distinguir num relance; 128 px
 *    comportam as 10 colunas da formacao. O fundo azul e a cor
 *    mais escura da paleta (espaco); por isso os "azuis" sao
 *    desenhados em verde e os "roxos" em amarelo/vermelho -
 *    limite declarado no README.
 *  - Desenho incremental: formacao redesenhada so quando o
 *    balanco muda de pixel ou as asas batem; mergulhadores,
 *    tiros, explosoes e nave apagados pela caixa antiga (com as
 *    estrelas repostas) e redesenhados. Nada de apagar a tela.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (O/P lados, M/espaco
 *    atira). Sem isso Q geraria sobe+desce e cancelaria.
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

#define NALIEN      60          /* 6 fileiras x 10 colunas (46 vivos) */
#define PLAYER_Y    178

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
    {'A', {2,5,7,5,5}}, {'B', {6,5,6,5,6}}, {'J', {7,1,1,5,2}},
    {'K', {5,5,6,5,5}}, {'W', {5,5,5,7,5}}, {'X', {5,5,2,5,5}},
    {'Z', {7,1,2,4,7}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}}, {':', {0,2,0,2,0}},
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
    char buf[8];
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

/* desenhos originais (mascara+dados, 2 bits/pixel),
 * pre-deslocados nas 4 fases de x&3 para o blit rapido: */
static const unsigned char spr_blue1_sh[] = { 0x0F,0x00,0xF0,0x00,0x00,0x00,0x3F,0x00,0xFC,0x00,0x00,0x00,0xFF,0x04,0xFF,0x10,0x00,0x00,0xFF,0x00,0xFF,0x00,0x00,0x00,0x33,0x00,0xCC,0x00,0x00,0x00,0xC3,0x00,0xC3,0x00,0x00,0x00,0x03,0x00,0xFC,0x00,0x00,0x00,0x0F,0x00,0xFF,0x00,0x00,0x00,0x3F,0x01,0xFF,0x04,0xC0,0x00,0x3F,0x00,0xFF,0x00,0xC0,0x00,0x0C,0x00,0xF3,0x00,0x00,0x00,0x30,0x00,0xF0,0x00,0xC0,0x00,0x00,0x00,0xFF,0x00,0x00,0x00,0x03,0x00,0xFF,0x00,0xC0,0x00,0x0F,0x00,0xFF,0x41,0xF0,0x00,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x03,0x00,0x3C,0x00,0xC0,0x00,0x0C,0x00,0x3C,0x00,0x30,0x00,0x00,0x00,0x3F,0x00,0xC0,0x00,0x00,0x00,0xFF,0x00,0xF0,0x00,0x03,0x00,0xFF,0x10,0xFC,0x40,0x03,0x00,0xFF,0x00,0xFC,0x00,0x00,0x00,0xCF,0x00,0x30,0x00,0x03,0x00,0x0F,0x00,0x0C,0x00 }; /* 8x6 wb=2 */
static const unsigned char spr_blue2_sh[] = { 0x0F,0x00,0xF0,0x00,0x00,0x00,0x3F,0x00,0xFC,0x00,0x00,0x00,0xFF,0x04,0xFF,0x10,0x00,0x00,0xFF,0x00,0xFF,0x00,0x00,0x00,0x0F,0x00,0xF0,0x00,0x00,0x00,0x30,0x00,0x0C,0x00,0x00,0x00,0x03,0x00,0xFC,0x00,0x00,0x00,0x0F,0x00,0xFF,0x00,0x00,0x00,0x3F,0x01,0xFF,0x04,0xC0,0x00,0x3F,0x00,0xFF,0x00,0xC0,0x00,0x03,0x00,0xFC,0x00,0x00,0x00,0x0C,0x00,0x03,0x00,0x00,0x00,0x00,0x00,0xFF,0x00,0x00,0x00,0x03,0x00,0xFF,0x00,0xC0,0x00,0x0F,0x00,0xFF,0x41,0xF0,0x00,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x00,0x00,0xFF,0x00,0x00,0x00,0x03,0x00,0x00,0x00,0xC0,0x00,0x00,0x00,0x3F,0x00,0xC0,0x00,0x00,0x00,0xFF,0x00,0xF0,0x00,0x03,0x00,0xFF,0x10,0xFC,0x40,0x03,0x00,0xFF,0x00,0xFC,0x00,0x00,0x00,0x3F,0x00,0xC0,0x00,0x00,0x00,0xC0,0x00,0x30,0x00 }; /* 8x6 wb=2 */
static const unsigned char spr_purple1_sh[] = { 0xC0,0xC0,0x03,0x03,0x00,0x00,0x3F,0x15,0xFC,0x54,0x00,0x00,0xFF,0x75,0xFF,0x5D,0x00,0x00,0x3F,0x15,0xFC,0x54,0x00,0x00,0x0C,0x04,0x30,0x10,0x00,0x00,0x30,0x10,0x0C,0x04,0x00,0x00,0x30,0x30,0x00,0x00,0xC0,0xC0,0x0F,0x05,0xFF,0x55,0x00,0x00,0x3F,0x1D,0xFF,0x57,0xC0,0x40,0x0F,0x05,0xFF,0x55,0x00,0x00,0x03,0x01,0x0C,0x04,0x00,0x00,0x0C,0x04,0x03,0x01,0x00,0x00,0x0C,0x0C,0x00,0x00,0x30,0x30,0x03,0x01,0xFF,0x55,0xC0,0x40,0x0F,0x07,0xFF,0x55,0xF0,0xD0,0x03,0x01,0xFF,0x55,0xC0,0x40,0x00,0x00,0xC3,0x41,0x00,0x00,0x03,0x01,0x00,0x00,0xC0,0x40,0x03,0x03,0x00,0x00,0x0C,0x0C,0x00,0x00,0xFF,0x55,0xF0,0x50,0x03,0x01,0xFF,0xD5,0xFC,0x74,0x00,0x00,0xFF,0x55,0xF0,0x50,0x00,0x00,0x30,0x10,0xC0,0x40,0x00,0x00,0xC0,0x40,0x30,0x10 }; /* 8x6 wb=2 */
static const unsigned char spr_purple2_sh[] = { 0x30,0x30,0x0C,0x0C,0x00,0x00,0xFF,0x55,0xFF,0x55,0x00,0x00,0xFF,0x75,0xFF,0x5D,0x00,0x00,0xFF,0x55,0xFF,0x55,0x00,0x00,0x33,0x11,0xCC,0x44,0x00,0x00,0xC0,0x40,0x03,0x01,0x00,0x00,0x0C,0x0C,0x03,0x03,0x00,0x00,0x3F,0x15,0xFF,0x55,0xC0,0x40,0x3F,0x1D,0xFF,0x57,0xC0,0x40,0x3F,0x15,0xFF,0x55,0xC0,0x40,0x0C,0x04,0xF3,0x51,0x00,0x00,0x30,0x10,0x00,0x00,0xC0,0x40,0x03,0x03,0x00,0x00,0xC0,0xC0,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x0F,0x07,0xFF,0x55,0xF0,0xD0,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x03,0x01,0x3C,0x14,0xC0,0x40,0x0C,0x04,0x00,0x00,0x30,0x10,0x00,0x00,0xC0,0xC0,0x30,0x30,0x03,0x01,0xFF,0x55,0xFC,0x54,0x03,0x01,0xFF,0xD5,0xFC,0x74,0x03,0x01,0xFF,0x55,0xFC,0x54,0x00,0x00,0xCF,0x45,0x30,0x10,0x03,0x01,0x00,0x00,0x0C,0x04 }; /* 8x6 wb=2 */
static const unsigned char spr_red1_sh[] = { 0x0F,0x0F,0xF0,0xF0,0x00,0x00,0x3F,0x3F,0xFC,0xFC,0x00,0x00,0xFF,0xF7,0xFF,0xDF,0x00,0x00,0x3F,0x3F,0xFC,0xFC,0x00,0x00,0x0C,0x0C,0x30,0x30,0x00,0x00,0x30,0x30,0x0C,0x0C,0x00,0x00,0x03,0x03,0xFC,0xFC,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0x00,0x00,0x3F,0x3D,0xFF,0xF7,0xC0,0xC0,0x0F,0x0F,0xFF,0xFF,0x00,0x00,0x03,0x03,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x03,0x03,0x00,0x00,0x00,0x00,0xFF,0xFF,0x00,0x00,0x03,0x03,0xFF,0xFF,0xC0,0xC0,0x0F,0x0F,0xFF,0x7D,0xF0,0xF0,0x03,0x03,0xFF,0xFF,0xC0,0xC0,0x00,0x00,0xC3,0xC3,0x00,0x00,0x03,0x03,0x00,0x00,0xC0,0xC0,0x00,0x00,0x3F,0x3F,0xC0,0xC0,0x00,0x00,0xFF,0xFF,0xF0,0xF0,0x03,0x03,0xFF,0xDF,0xFC,0x7C,0x00,0x00,0xFF,0xFF,0xF0,0xF0,0x00,0x00,0x30,0x30,0xC0,0xC0,0x00,0x00,0xC0,0xC0,0x30,0x30 }; /* 8x6 wb=2 */
static const unsigned char spr_red2_sh[] = { 0xCF,0xCF,0xF3,0xF3,0x00,0x00,0x3F,0x3F,0xFC,0xFC,0x00,0x00,0xFF,0xF7,0xFF,0xDF,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x33,0x33,0xCC,0xCC,0x00,0x00,0xC0,0xC0,0x03,0x03,0x00,0x00,0x33,0x33,0xFC,0xFC,0xC0,0xC0,0x0F,0x0F,0xFF,0xFF,0x00,0x00,0x3F,0x3D,0xFF,0xF7,0xC0,0xC0,0x3F,0x3F,0xFF,0xFF,0xC0,0xC0,0x0C,0x0C,0xF3,0xF3,0x00,0x00,0x30,0x30,0x00,0x00,0xC0,0xC0,0x0C,0x0C,0xFF,0xFF,0x30,0x30,0x03,0x03,0xFF,0xFF,0xC0,0xC0,0x0F,0x0F,0xFF,0x7D,0xF0,0xF0,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x03,0x03,0x3C,0x3C,0xC0,0xC0,0x0C,0x0C,0x00,0x00,0x30,0x30,0x03,0x03,0x3F,0x3F,0xCC,0xCC,0x00,0x00,0xFF,0xFF,0xF0,0xF0,0x03,0x03,0xFF,0xDF,0xFC,0x7C,0x03,0x03,0xFF,0xFF,0xFC,0xFC,0x00,0x00,0xCF,0xCF,0x30,0x30,0x03,0x03,0x00,0x00,0x0C,0x0C }; /* 8x6 wb=2 */
static const unsigned char spr_flag_sh[] = { 0xC3,0xC3,0x0C,0x0C,0x00,0x00,0x00,0x00,0x3F,0x15,0xFF,0x55,0xC0,0x40,0x00,0x00,0xFF,0x5D,0xFF,0x57,0xF0,0x50,0x00,0x00,0xFF,0x55,0xFF,0x55,0xF0,0x50,0x00,0x00,0x3F,0x1D,0xFF,0x57,0xC0,0x40,0x00,0x00,0x0F,0x05,0xFF,0x55,0x00,0x00,0x00,0x00,0x33,0x11,0x0C,0x04,0xC0,0x40,0x00,0x00,0x30,0x30,0xC3,0xC3,0x00,0x00,0x00,0x00,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x00,0x00,0x3F,0x17,0xFF,0x55,0xFC,0xD4,0x00,0x00,0x3F,0x15,0xFF,0x55,0xFC,0x54,0x00,0x00,0x0F,0x07,0xFF,0x55,0xF0,0xD0,0x00,0x00,0x03,0x01,0xFF,0x55,0xC0,0x40,0x00,0x00,0x0C,0x04,0xC3,0x41,0x30,0x10,0x00,0x00,0x0C,0x0C,0x30,0x30,0xC0,0xC0,0x00,0x00,0x03,0x01,0xFF,0x55,0xFC,0x54,0x00,0x00,0x0F,0x05,0xFF,0xD5,0xFF,0x75,0x00,0x00,0x0F,0x05,0xFF,0x55,0xFF,0x55,0x00,0x00,0x03,0x01,0xFF,0xD5,0xFC,0x74,0x00,0x00,0x00,0x00,0xFF,0x55,0xF0,0x50,0x00,0x00,0x03,0x01,0x30,0x10,0xCC,0x44,0x00,0x00,0x03,0x03,0x0C,0x0C,0x30,0x30,0x00,0x00,0x00,0x00,0xFF,0x55,0xFF,0x55,0x00,0x00,0x03,0x01,0xFF,0x75,0xFF,0x5D,0xC0,0x40,0x03,0x01,0xFF,0x55,0xFF,0x55,0xC0,0x40,0x00,0x00,0xFF,0x75,0xFF,0x5D,0x00,0x00,0x00,0x00,0x3F,0x15,0xFC,0x54,0x00,0x00,0x00,0x00,0xCC,0x44,0x33,0x11,0x00,0x00 }; /* 10x7 wb=3 */
static const unsigned char spr_player_sh[] = { 0x00,0x00,0x3C,0x14,0x00,0x00,0x00,0x00,0x00,0x00,0x3C,0x14,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0x55,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0x41,0x00,0x00,0x00,0x00,0x03,0x00,0xFF,0x00,0xC0,0x00,0x00,0x00,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x00,0x00,0x3F,0x03,0xFF,0x00,0xFC,0xC0,0x00,0x00,0xF0,0x00,0xFF,0x00,0x0F,0x00,0x00,0x00,0x00,0x00,0x03,0x01,0xC0,0x40,0x00,0x00,0x00,0x00,0x03,0x01,0xC0,0x40,0x00,0x00,0x00,0x00,0x0F,0x05,0xF0,0x50,0x00,0x00,0x00,0x00,0x0F,0x04,0xF0,0x10,0x00,0x00,0x00,0x00,0x3F,0x00,0xFC,0x00,0x00,0x00,0x00,0x00,0xFF,0x00,0xFF,0x00,0x00,0x00,0x03,0x00,0xFF,0x30,0xFF,0x0C,0xC0,0x00,0x0F,0x00,0x0F,0x00,0xF0,0x00,0xF0,0x00 }; /* 12x8 wb=3 */
static const unsigned char spr_expl1_sh[] = { 0xC3,0x41,0xC3,0x41,0x00,0x00,0x33,0x11,0xCC,0x44,0x00,0x00,0x0F,0x07,0xF0,0xD0,0x00,0x00,0xFF,0x7F,0xFF,0xFD,0x00,0x00,0x0F,0x07,0xF0,0xD0,0x00,0x00,0x33,0x11,0xCC,0x44,0x00,0x00 }; /* 8x6 wb=2 */
static const unsigned char spr_expl2_sh[] = { 0x30,0x10,0x0C,0x04,0x00,0x00,0x0C,0x0C,0x30,0x30,0x00,0x00,0xC3,0x41,0xC3,0x41,0x00,0x00,0x3F,0x1F,0xFC,0xF4,0x00,0x00,0x0C,0x0C,0x30,0x30,0x00,0x00,0xC0,0x40,0x03,0x01,0x00,0x00 }; /* 8x6 wb=2 */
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
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_noise(16, 0);
}


int game_state;
int divers_count;
static int frame_no;


/* blit em assembly: o blit generico dos moldes e o equivalente
 * em C custam dezenas de milhares de ciclos por sprite no sdcc;
 * com 46 alienigenas isso inviabiliza o quadro. Sprites
 * pre-deslocados nas fases de x (ver dados): phase_mode 0 =
 * x&3, 1 = (x>>1)&1 (jogador, x par), 2 = fase unica
 * (explosao, x alinhado a 4). */
static void blit_asm(int x, int y, const unsigned char *spr,
                     int wb, int h, int stride, int phase_mode);
#define blit_alien(x, y, s)  blit_asm(x, y, s, 3, 6, 36, 0)
#define blit_flag(x, y, s)   blit_asm(x, y, s, 4, 7, 56, 0)
#define blit_player(x, y, s) blit_asm(x, y, s, 4, 8, 64, 1)
#asm
_blit_asm:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+8)         ; h
    ld (bf_h),a
    ld a,(ix+10)        ; wb
    ld (bf_wb),a
    ld l,(ix+12)        ; spr
    ld h,(ix+13)
    ld a,(ix+4)         ; phase_mode
    or a
    jr z,bf_ph0
    dec a
    jr z,bf_ph1
    xor a
    jr bf_off
bf_ph0:
    ld a,(ix+16)        ; x & 3
    and 3
    jr bf_off
bf_ph1:
    ld a,(ix+16)        ; (x>>1) & 1
    srl a
    and 1
bf_off:
    or a
    jr z,bf_dst
    ld c,(ix+6)         ; stride
    ld b,(ix+7)
bf_off_loop:
    add hl,bc
    dec a
    jr nz,bf_off_loop
bf_dst:
    push hl
    ld l,(ix+14)        ; y
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ix+16)        ; x >> 2
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ex de,hl
    pop hl
bf_row:
    push de
    ld a,(bf_wb)
    ld (bf_cols),a
bf_byte:
    ld a,(hl)
    inc hl
    ld c,a              ; mascara
    ld a,(hl)
    inc hl
    ld b,a              ; dados
    ld a,c
    or a
    jr z,bf_skip
    cpl
    ld c,a
    ld a,(de)
    and c
    or b
    ld (de),a
bf_skip:
    inc de
    ld a,(bf_cols)
    dec a
    ld (bf_cols),a
    jr nz,bf_byte
    pop de
    ld a,e
    add a,32
    ld e,a
    jr nc,bf_next
    inc d
bf_next:
    ld a,(bf_h)
    dec a
    ld (bf_h),a
    jr nz,bf_row
    pop ix
    ret
bf_h: db 0
bf_wb: db 0
bf_cols: db 0
#endasm

/* ---------------- som: efeitos originais no AY ----------------
 * Canal A: tiro/acerto/fanfarra. Canal B: assobio dos mergulhos.
 * Ruido no canal C: explosao da nave. Mixer 0x5C (ver entrada). */
static int sfx_frames;
static int sfx_kind; /*1 tiro 2 acerto 3 explosao 4 bonus 5 vida extra*/

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 8 : (kind == 2) ? 12 :
                 (kind == 3) ? 40 : (kind == 4) ? 36 : 60;
}

static void sfx_tick(int dt)
{
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
            ay_noise(16, 0);
        } else if (sfx_kind == 1) {
            ay_tone(0, 90 + (8 - sfx_frames) * 55, 10);   /* tiro sobe */
        } else if (sfx_kind == 2) {
            ay_tone(0, 320 - sfx_frames * 18, 11);        /* acerto */
            ay_noise(10, 7);
        } else if (sfx_kind == 3) {
            ay_noise(6 + (40 - sfx_frames) / 3, 13);      /* explosao */
            ay_tone(0, 160 + (40 - sfx_frames) * 9, 9);
        } else if (sfx_kind == 4) {
            ay_tone(0, 255 - ((36 - sfx_frames) / 9) * 42, 11);
        } else {
            ay_tone(0, 191 - ((60 - sfx_frames) / 10) * 24, 11);
        }
    }
    /* assobio dos mergulhadores no canal B */
    if (divers_count > 0 && game_state == 1)
        ay_tone(1, 760 - ((frame_no * 9) % 560), 5);
    else
        ay_tone(1, 0, 0);
}

/* ---------------- estado exposto (smoke le pelo .map) -------- */
unsigned int score;
int lives;
int wave;
int player_x;
int shot_active;
int shot_x, shot_y;
int aliens_alive;
int kills;
int player_deaths;
int enemy_shots_fired;
int flagship_bonus_last;
int dive_countdown;
int form_sway;
int flagship_diving;
unsigned char alien_state[NALIEN]; /*0 morto 1 formacao 2 mergulho 3 volta*/
unsigned char alien_x[NALIEN];
unsigned char alien_y[NALIEN];

static unsigned int hi_score;
static int player_y;
static int player_dead_t;       /* >0: explodindo/renascendo */
static int invuln;
static int sway_dir, sway_t;
static int flap;                /* quadro das asas 0/1 */
static int formation_dirty;
static int dive_serial;
static int banner_t;            /* "ONDA N" no comeco da onda */
static unsigned int next_extra;
static unsigned int rng_state;
static unsigned char alien_phase[NALIEN];
static signed char alien_dir[NALIEN];
static signed char alien_shot_t[NALIEN];
static unsigned char alien_group[NALIEN]; /*1 = esquadrilha da capitania*/
static int flagship_escorts[2];
#define NESHOT 6
static int es_x[NESHOT], es_y[NESHOT], es_vx[NESHOT];
static unsigned char es_on[NESHOT];
#define NEXPL 4
static int ex_x[NEXPL], ex_y[NEXPL], ex_t[NEXPL];
static unsigned char prev_ex_on[NEXPL];
/* posicoes desenhadas no quadro anterior (apagar incremental) */
static int prev_player_x, prev_shot_x, prev_shot_y, prev_shot_on;
static int prev_es_x[NESHOT], prev_es_y[NESHOT];
static unsigned char prev_es_on[NESHOT];
static unsigned char prev_alien_x[NALIEN], prev_alien_y[NALIEN];
static unsigned char prev_alien_on[NALIEN];

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

/* tipo e posicao-base pre-computados (sem divisao no laco quente):
 * kind 0 capitania 1 vermelho 2 roxo 3 azul */
static unsigned char alien_kind[NALIEN];
static unsigned char alien_base_x[NALIEN];
static unsigned char alien_base_y[NALIEN];

static void alien_tables_init(void)
{
    int i;
    for (i = 0; i < NALIEN; i++) {
        int row = i / 10;
        alien_kind[i] = (unsigned char)(row == 0 ? 0 : row == 1 ? 1 :
                                        row == 2 ? 2 : 3);
        alien_base_x[i] = (unsigned char)(15 + (i % 10) * 10);
        alien_base_y[i] = (unsigned char)(24 + row * 9);
    }
}

static int slot_exists(int i)
{
    int row = i / 10, col = i % 10;
    if (row == 0) return col == 4 || col == 5;      /* 2 capitanias */
    if (row == 1) return col >= 2 && col <= 7;      /* 6 vermelhos */
    if (row == 2) return col >= 1 && col <= 8;      /* 8 roxos */
    return 1;                                       /* 30 azuis */
}

static int slot_x(int i)
{
    return alien_base_x[i] + form_sway;
}

static int slot_y(int i)
{
    return alien_base_y[i];
}

static int alien_w(int i)
{
    return alien_kind[i] == 0 ? 10 : 8;
}

static int alien_h(int i)
{
    return alien_kind[i] == 0 ? 7 : 6;
}

static const unsigned char *alien_sprite(int i)
{
    switch (alien_kind[i]) {
    case 0: return spr_flag_sh;
    case 1: return flap ? spr_red2_sh : spr_red1_sh;
    case 2: return flap ? spr_purple2_sh : spr_purple1_sh;
    default: return flap ? spr_blue2_sh : spr_blue1_sh;
    }
}

/* estrelas fixas cintilantes (sem rolagem: limite declarado) */
#define NSTARS 36
static unsigned char star_x[NSTARS], star_y[NSTARS], star_c[NSTARS];

static void stars_init(void)
{
    int i;
    unsigned int s = 12345U;
    for (i = 0; i < NSTARS; i++) {
        s = s * 25173U + 13849U;
        star_x[i] = (unsigned char)((s >> 8) % 128);
        s = s * 25173U + 13849U;
        star_y[i] = (unsigned char)(82 + (s >> 8) % 100);
        star_c[i] = (unsigned char)((i % 5 == 0) ? COL_RED :
                    (i % 3 == 0) ? COL_GREEN : COL_YELLOW);
    }
}

static void draw_stars(void)
{
    int i;
    for (i = 0; i < NSTARS; i++)
        plot(star_x[i], star_y[i], star_c[i]);
}

/* apaga uma caixa para o fundo e repoe as estrelas que estavam nela */
static void erase_box(int x, int y, int w, int h)
{
    int i;
    if (y < 12) { h -= 12 - y; y = 12; }
    if (h <= 0 || x >= 128 || x + w <= 0)
        return;
    rect_fast(x, y, w, h, COL_BLUE);
    if (y + h <= 82)
        return;                 /* estrelas so abaixo da formacao */
    for (i = 0; i < NSTARS; i++)
        if (star_x[i] >= x && star_x[i] < x + w &&
            star_y[i] >= y && star_y[i] < y + h)
            plot(star_x[i], star_y[i], star_c[i]);
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static int hud_score, hud_lives, hud_wave;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, 12, COL_BLUE);
        rect_fast(0, 11, 128, 1, COL_GREEN);
        draw_text(2, 3, "PONTOS", COL_GREEN, 1);
        draw_text(58, 3, "ONDA", COL_GREEN, 1);
        draw_text(96, 3, "VIDAS", COL_GREEN, 1);
        hud_score = hud_lives = hud_wave = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 3, 24, 5, COL_BLUE);
        draw_num(28, 3, score, 6, COL_YELLOW);
        mirror_score();
    }
    if (wave != hud_wave) {
        hud_wave = wave;
        rect_fast(78, 3, 12, 5, COL_BLUE);
        draw_num(78, 3, (unsigned int)wave, 2, COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(118, 2, 10, 7, COL_BLUE);
        for (i = 0; i < lives - 1 && i < 3; i++) {
            rect_fast(118 + i * 4, 4, 3, 2, COL_YELLOW);
            rect_fast(118 + i * 4, 6, 3, 2, COL_GREEN);
        }
    }
}

static void add_score(int points)
{
    score += (unsigned int)points;
    if (score > 60000U)
        score = 60000U;
    if (score >= next_extra) {
        next_extra += 7000U;
        lives++;
        sfx_start(5);
    }
}

static void spawn_explosion(int x, int y)
{
    int i;
    for (i = 0; i < NEXPL; i++)
        if (ex_t[i] <= 0) {
            ex_x[i] = x & ~3; ex_y[i] = y; ex_t[i] = 12;
            return;
        }
}

static void setup_wave(void)
{
    int i;
    aliens_alive = 0;
    divers_count = 0;
    flagship_diving = 0;
    flagship_escorts[0] = flagship_escorts[1] = -1;
    form_sway = 0;
    sway_dir = 1;
    sway_t = 0;
    flap = 0;
    dive_countdown = 70;
    banner_t = 55;
    shot_active = 0;
    prev_shot_on = 0;
    for (i = 0; i < NESHOT; i++) {
        es_on[i] = 0;
        prev_es_on[i] = 0;
    }
    for (i = 0; i < NEXPL; i++) {
        ex_t[i] = 0;
        prev_ex_on[i] = 0;
    }
    for (i = 0; i < NALIEN; i++) {
        alien_state[i] = slot_exists(i) ? 1 : 0;
        if (alien_state[i])
            aliens_alive++;
        alien_x[i] = slot_x(i);
        alien_y[i] = slot_y(i);
        alien_group[i] = 0;
        prev_alien_on[i] = 0;
    }
    player_x = 58;
    player_y = PLAYER_Y;
    player_dead_t = 0;
    invuln = 0;
    prev_player_x = player_x;
    rect_fast(0, 12, 128, 180, COL_BLUE);
    draw_stars();
    draw_hud(1);
    formation_dirty = 1;
    draw_text_c(96, "ONDA", COL_YELLOW, 2);
    draw_num(76, 96, (unsigned int)wave, 2, COL_YELLOW);
}

static void draw_formation(void)
{
    int i;
    /* apaga a faixa inteira da formacao de uma vez (sem estrelas
     * nela: ficam abaixo de y=82); mergulhadores/tiros/explosoes
     * sobre a faixa sao redesenhados depois, em draw_dynamic */
    rect_fast(4, 22, 120, 58, COL_BLUE);
    for (i = 0; i < NALIEN; i++) {
        if (alien_state[i] == 1) {
            int x = slot_x(i), y = slot_y(i);
            if (alien_kind[i] == 0)
                blit_flag(x, y, alien_sprite(i));
            else
                blit_alien(x, y, alien_sprite(i));
            prev_alien_x[i] = x;
            prev_alien_y[i] = y;
            prev_alien_on[i] = 1;
        }
    }
    formation_dirty = 0;
}

static void start_dive(int i, int group)
{
    alien_state[i] = 2;
    alien_x[i] = slot_x(i);
    alien_y[i] = slot_y(i);
    alien_phase[i] = 0;
    alien_dir[i] = (alien_x[i] + 4 < player_x + 6) ? 1 : -1;
    alien_shot_t[i] = 18 + (int)(rnd() % 30);
    alien_group[i] = (unsigned char)group;
    divers_count++;
    if (alien_kind[i] == 0)
        flagship_diving = 1;
}

/* capitania mergulha escoltada por ate 2 vermelhos vivos */
static void start_flagship_dive(void)
{
    int i, found = -1, n = 0;
    for (i = 0; i < NALIEN; i++)
        if (alien_kind[i] == 0 && alien_state[i] == 1)
            found = i;
    if (found < 0)
        return;
    flagship_escorts[0] = flagship_escorts[1] = -1;
    start_dive(found, 1);
    for (i = 10; i < 20 && n < 2; i++) {
        int col = i % 10, fcol = found % 10;
        if (alien_state[i] == 1 && col >= fcol - 1 && col <= fcol + 2) {
            flagship_escorts[n++] = i;
            start_dive(i, 1);
        }
    }
}

static void schedule_dives(void)
{
    int i, tries, maxd;
    if (banner_t > 0 || player_dead_t > 0)
        return;
    if (--dive_countdown > 0)
        return;
    maxd = 2 + wave;
    if (maxd > 6)
        maxd = 6;
    dive_countdown = 105 - wave * 8;
    if (aliens_alive <= 6)
        dive_countdown /= 2;            /* frenesi no fim da onda */
    if (dive_countdown < 38)
        dive_countdown = 38;
    if (divers_count >= maxd)
        return;
    dive_serial++;
    if (dive_serial % 5 == 4) {
        start_flagship_dive();
        if (flagship_diving)
            return;
    }
    for (tries = 0; tries < 24; tries++) {
        i = (int)(rnd() % NALIEN);
        if (alien_state[i] == 1 && alien_kind[i] != 0) {
            start_dive(i, 0);
            return;
        }
    }
    for (i = NALIEN - 1; i >= 0; i--)
        if (alien_state[i] == 1 && alien_kind[i] != 0) {
            start_dive(i, 0);
            return;
        }
}

static void enemy_fire(int i)
{
    int j;
    for (j = 0; j < NESHOT; j++)
        if (!es_on[j]) {
            es_on[j] = 1;
            es_x[j] = alien_x[i] + 3;
            es_y[j] = alien_y[i] + 7;
            es_vx[j] = (player_x + 6 > es_x[j] + 6) ? 1 :
                       (player_x + 6 < es_x[j] - 6) ? -1 : 0;
            enemy_shots_fired++;
            return;
        }
}

/* curva do mergulho: balanco lateral amortecido */
static const signed char dive_curve[16] = {
    2, 2, 1, 1, 0, 0, -1, -1, -2, -2, -1, -1, 0, 0, 1, 1
};

static void kill_alien(int i)
{
    int type = alien_kind[i];
    int diving = alien_state[i] == 2;
    int points;
    static const int base_pts[4] = { 60, 50, 40, 30 };
    points = base_pts[type] * (diving ? 2 : 1);
    if (type == 0 && diving && alien_group[i]) {
        int e = 0, j;
        for (j = 0; j < 2; j++) {
            int id = flagship_escorts[j];
            if (id >= 0 && alien_state[id] == 2)
                e++;
        }
        points = e >= 2 ? 300 : e == 1 ? 200 : 60;
        flagship_bonus_last = points;
        if (points > 60)
            sfx_start(4);
    }
    if (diving)
        divers_count--;
    if (type == 0)
        flagship_diving = 0;
    if (alien_state[i] == 1)
        formation_dirty = 1;
    alien_state[i] = 0;
    alien_group[i] = 0;
    aliens_alive--;
    kills++;
    spawn_explosion(alien_x[i], alien_y[i]);
    if (!(sfx_kind == 4 && sfx_frames > 0))
        sfx_start(2);
    add_score(points);
}

static void player_die(void)
{
    lives--;
    player_deaths++;
    player_dead_t = 55;
    shot_active = 0;
    spawn_explosion(player_x + 2, player_y);
    sfx_start(3);
    draw_hud(0);
}

static int boxes_overlap(int x1, int y1, int w1, int h1,
                         int x2, int y2, int w2, int h2)
{
    return x1 < x2 + w2 && x2 < x1 + w1 &&
           y1 < y2 + h2 && y2 < y1 + h1;
}

static void update_step(int input, int fire_edge)
{
    int i, j;
    frame_no++;

    /* balanco da formacao: 1 px a cada 6 passos, +-7 */
    if (++sway_t >= 9) {
        sway_t = 0;
        form_sway += sway_dir;
        if (form_sway >= 7 || form_sway <= -7)
            sway_dir = -sway_dir;
        if ((frame_no & 1) == 0)
            flap ^= 1;          /* asas batem junto do balanco */
        formation_dirty = 1;
    }
    if (banner_t > 0 && --banner_t == 0) {
        erase_box(40, 96, 52, 10);
        formation_dirty = 1;
    }

    schedule_dives();

    /* jogador */
    if (player_dead_t > 0) {
        if (--player_dead_t == 0 && lives > 0) {
            player_x = 58;
            invuln = 90;
            for (j = 0; j < NESHOT; j++)
                es_on[j] = 0;
        }
    } else {
        if (input & MOVE_LEFT)
            player_x -= 2;
        if (input & MOVE_RIGHT)
            player_x += 2;
        if (player_x < 2) player_x = 2;
        if (player_x > 114) player_x = 114;
        if (fire_edge && !shot_active && banner_t == 0) {
            shot_active = 1;
            shot_x = player_x + 5;
            shot_y = player_y - 6;
            sfx_start(1);
        }
        if (invuln > 0)
            invuln--;
    }

    /* tiro do jogador: um por vez, sobe 4 px/passo com colisao */
    if (shot_active) {
        int sub;
        for (sub = 0; sub < 2 && shot_active; sub++) {
            shot_y -= 2;
            if (shot_y < 13) {
                shot_active = 0;
                break;
            }
            for (i = 0; i < NALIEN; i++) {
                int ax, ay;
                if (alien_state[i] == 0)
                    continue;
                if (alien_state[i] == 1) {
                    ax = slot_x(i); ay = slot_y(i);
                } else {
                    ax = alien_x[i]; ay = alien_y[i];
                }
                if (boxes_overlap(shot_x, shot_y, 2, 6,
                                  ax, ay, alien_w(i), alien_h(i))) {
                    alien_x[i] = ax;
                    alien_y[i] = ay;
                    kill_alien(i);
                    shot_active = 0;
                    break;
                }
            }
        }
    }

    /* alienigenas mergulhando / voltando */
    for (i = 0; i < NALIEN; i++) {
        if (alien_state[i] == 2) {
            int speed = 1;
            alien_phase[i]++;
            if (wave >= 3 && (alien_phase[i] & 1))
                speed = 2;
            if (aliens_alive <= 6 && (alien_phase[i] & 1))
                speed = 2;
            alien_y[i] += speed;
            alien_x[i] += alien_dir[i] *
                dive_curve[(alien_phase[i] >> 2) & 15];
            if (alien_x[i] < 1) alien_x[i] = 1;
            if (alien_x[i] > 119) alien_x[i] = 119;
            if (--alien_shot_t[i] <= 0) {
                alien_shot_t[i] = 45 + (int)(rnd() % 45) - wave * 3;
                if (alien_shot_t[i] < 22)
                    alien_shot_t[i] = 22;
                if (alien_y[i] > 34 && alien_y[i] < 148 &&
                    player_dead_t == 0)
                    enemy_fire(i);
            }
            if (player_dead_t == 0 && invuln == 0 &&
                boxes_overlap(alien_x[i] + 1, alien_y[i] + 1,
                              alien_w(i) - 2, alien_h(i) - 1,
                              player_x + 1, player_y + 1, 10, 7)) {
                kill_alien(i);
                player_die();
            } else if (alien_y[i] > 188) {
                /* sai por baixo e volta pelo topo a formacao */
                alien_state[i] = 3;
                alien_y[i] = 12;
                alien_x[i] = slot_x(i);
                alien_group[i] = 0;
                divers_count--;
                if (alien_kind[i] == 0)
                    flagship_diving = 0;
            }
        } else if (alien_state[i] == 3) {
            int tx = slot_x(i), ty = slot_y(i);
            if (alien_x[i] < tx) alien_x[i]++;
            if (alien_x[i] > tx) alien_x[i]--;
            if (alien_y[i] < ty) alien_y[i] += 2;
            if (alien_y[i] >= ty && alien_x[i] == tx) {
                alien_state[i] = 1;
                alien_y[i] = ty;
                formation_dirty = 1;
            }
        }
    }

    /* tiros inimigos */
    for (j = 0; j < NESHOT; j++) {
        if (!es_on[j])
            continue;
        es_y[j] += wave >= 4 ? 3 : 2;
        es_x[j] += es_vx[j];
        if (es_y[j] > 188 || es_x[j] < 0 || es_x[j] > 126) {
            es_on[j] = 0;
            continue;
        }
        if (player_dead_t == 0 && invuln == 0 &&
            boxes_overlap(es_x[j], es_y[j], 2, 5,
                          player_x + 1, player_y + 1, 10, 7)) {
            es_on[j] = 0;
            player_die();
        }
    }

    for (i = 0; i < NEXPL; i++)
        if (ex_t[i] > 0)
            ex_t[i]--;
}

static void erase_dynamic(void)
{
    int i, j;
    for (i = 0; i < NALIEN; i++)
        if (prev_alien_on[i] && alien_state[i] != 1) {
            erase_box(prev_alien_x[i], prev_alien_y[i],
                      alien_w(i), alien_h(i));
            prev_alien_on[i] = 0;
        }
    if (prev_shot_on)
        erase_box(prev_shot_x, prev_shot_y, 2, 6);
    prev_shot_on = 0;
    for (j = 0; j < NESHOT; j++)
        if (prev_es_on[j]) {
            erase_box(prev_es_x[j], prev_es_y[j], 2, 5);
            prev_es_on[j] = 0;
        }
    for (i = 0; i < NEXPL; i++)
        if (prev_ex_on[i]) {
            erase_box(ex_x[i], ex_y[i], 8, 6);
            prev_ex_on[i] = 0;
        }
    erase_box(prev_player_x, PLAYER_Y, 12, 8);
}

static void draw_dynamic(void)
{
    int i, j;
    if (formation_dirty)
        draw_formation();
    for (i = 0; i < NALIEN; i++) {
        if (alien_state[i] == 2 || alien_state[i] == 3) {
            if (alien_y[i] >= 12)
                if (alien_kind[i] == 0)
                    blit_flag(alien_x[i], alien_y[i], alien_sprite(i));
                else
                    blit_alien(alien_x[i], alien_y[i], alien_sprite(i));
            prev_alien_x[i] = alien_x[i];
            prev_alien_y[i] = alien_y[i] < 12 ? 12 : alien_y[i];
            prev_alien_on[i] = 1;
        }
    }
    for (i = 0; i < NEXPL; i++)
        if (ex_t[i] > 0) {
            blit_alien(ex_x[i], ex_y[i],
                       (ex_t[i] & 2) ? spr_expl1_sh : spr_expl2_sh);
            prev_ex_on[i] = 1;
        }
    if (shot_active) {
        rect_fast(shot_x, shot_y, 2, 6, COL_YELLOW);
        prev_shot_x = shot_x;
        prev_shot_y = shot_y;
        prev_shot_on = 1;
    }
    for (j = 0; j < NESHOT; j++)
        if (es_on[j]) {
            rect_fast(es_x[j], es_y[j], 2, 5, COL_RED);
            prev_es_x[j] = es_x[j];
            prev_es_y[j] = es_y[j];
            prev_es_on[j] = 1;
        }
    if (player_dead_t == 0 &&
        !(invuln > 0 && ((frame_no >> 2) & 1)))
        blit_player(player_x, PLAYER_Y, spr_player_sh);
    prev_player_x = player_x;
}

/* joga uma partida; devolve quando as vidas acabam */
static void play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    score = 0;
    lives = 3;
    wave = 1;
    kills = 0;
    player_deaths = 0;
    enemy_shots_fired = 0;
    flagship_bonus_last = 0;
    dive_serial = 0;
    next_extra = 7000U;
    rng_state = (unsigned int)(ticks | 1);
    game_state = 1;
    setup_wave();
    draw_dynamic();

    while (lives > 0 || player_dead_t > 0) {
        int input, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        input = read_input();
        erase_dynamic();
        for (step = 0; step < dt; step++) {
            int fire_edge = step == 0 &&
                (input & MOVE_FIRE) && !(prev_input & MOVE_FIRE);
            update_step(input, fire_edge);
            if (aliens_alive <= 0) {
                wave++;
                setup_wave();
                prev_input = 0xFFFF;
                break;
            }
        }
        prev_input = input;
        draw_dynamic();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    sound_off();
    ay_tone(1, 0, 0);
    if (score > hi_score)
        hi_score = score;
    mirror_score();
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    int i;
    game_state = 0;
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_stars();
    draw_text_c(16, "GALAXIAN", COL_RED, 3);
    draw_text_c(14, "GALAXIAN", COL_YELLOW, 3);
    draw_text_c(34, "MC-1000", COL_GREEN, 2);
    /* tabela de pontos com os desenhos originais */
    blit_flag(28, 52, spr_flag_sh);
    draw_text(48, 53, "CAPITANIA 60-300", COL_YELLOW, 1);
    blit_alien(30, 66, spr_red1_sh);
    draw_text(48, 67, "VERMELHO 50-100", COL_RED, 1);
    blit_alien(30, 80, spr_purple1_sh);
    draw_text(48, 81, "ROXO 40-80", COL_YELLOW, 1);
    blit_alien(30, 94, spr_blue1_sh);
    draw_text(48, 95, "AZUL 30-60", COL_GREEN, 1);
    draw_text_c(110, "MERGULHANDO VALE O DOBRO", COL_GREEN, 1);
    draw_text_c(122, "O P MOVE  M ATIRA", COL_YELLOW, 1);
    draw_text_c(132, "UM TIRO POR VEZ", COL_GREEN, 1);
    draw_text_c(146, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(34, 158, "RECORDE", COL_GREEN, 1);
        draw_num(66, 158, hi_score, 6, COL_YELLOW);
    }
    (void)i;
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
            erase_box(8, 176, 112, 7);
            if ((frame_no >> 4) & 1)
                draw_text_c(177, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    game_state = 2;
    rect_fast(14, 62, 100, 68, COL_GREEN);
    rect_fast(16, 64, 96, 64, COL_BLUE);
    draw_text_c(74, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(72, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 94, "PONTOS", COL_GREEN, 1);
    draw_num(58, 94, score, 6, COL_YELLOW);
    draw_text(30, 104, "ONDA", COL_GREEN, 1);
    draw_num(52, 104, (unsigned int)wave, 2, COL_YELLOW);
    draw_text(30, 114, "RECORDE", COL_GREEN, 1);
    draw_num(62, 114, hi_score, 6, COL_YELLOW);
    draw_text_c(122, "FOGO VOLTA", COL_GREEN, 1);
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
    hi_score = 0;
    frame_no = 0;
    game_state = 0;
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, 0x98);           /* MC6847 CG6, CSS=0 */
    ay_init();
    stars_init();
    alien_tables_init();
    *(unsigned char *)0x0038 = 0xC3;
    *(unsigned int *)0x0039 = (unsigned int)tick_isr;
    ticks = 0;
    next_frame = 0;
    __asm__("\tei\n");
    for (;;) {
        title_screen();
        play_game();
        game_over_screen();
    }
    return 0;
}

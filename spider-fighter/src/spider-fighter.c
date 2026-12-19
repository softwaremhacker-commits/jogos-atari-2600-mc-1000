/*
 * SPIDER FIGHTER MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica de proteger as frutas do pomar
 * das aranhas que descem em zigue-zague para rouba-las e sobem
 * de volta com a fruta: atirar nas aranhas, salvar a fruta
 * derrubando quem a carrega, apanhar frutas bonus que caem e
 * enfrentar ondas crescentes, mais rapidas e que atiram.
 * Nenhum codigo, grafico ou som do cartucho original foi
 * copiado; desenhos e sons sao originais, feitos para o
 * hardware do MC-1000. Credito: Marcelo Coelho Silva.
 * Conjunto MC 1000 Software (conversoes dos 100 principais
 * jogos do Atari 2600, pedido de 2026-12-18).
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Galaxian MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6/HGR porque a leitura do jogo e por cor: o pomar verde,
 *    as frutas vermelhas/amarelas/verdes, as aranhas vermelhas
 *    de pernas amarelas e o ceu azul se distinguem num relance;
 *    128 px comportam as 6 frutas e o zigue-zague das aranhas.
 *    A resolucao extra do RG6 custaria as cores que identificam
 *    fruta, aranha e cenario. Nao houve duvida real entre modos.
 *  - Desenho incremental: aranhas, tiros, bonus, explosoes e
 *    nave apagados pela caixa antiga (com o cenario e as frutas
 *    repostos) e redesenhados so quando se movem. Nada de
 *    apagar a tela a cada quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (O/P lados, Q/A
 *    sobe/desce, M/espaco atira). Sem isso Q geraria
 *    sobe+desce e cancelaria.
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

#define NSPIDER     6
#define NFRUIT      6
#define FRUIT_Y     132
#define PLAYER_Y0   168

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
    {'K', {5,5,6,5,5}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'U', {5,5,5,5,7}}, {0, {0,0,0,0,0}}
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

/* desenhos originais (mascara+dados, 2 bits/pixel),
 * pre-deslocados nas fases de x para o blit rapido: */
static const unsigned char spr_spider1_sh[] = { 0xC3,0x41,0x00,0x00,0xC3,0x41,0x00,0x00,0x30,0x10,0xC3,0x41,0x0C,0x04,0x00,0x00,0x0C,0x04,0xFF,0xFF,0x30,0x10,0x00,0x00,0x03,0x03,0xFF,0xFF,0xC0,0xC0,0x00,0x00,0xCF,0x4F,0xFF,0x7D,0xF3,0xF1,0x00,0x00,0x33,0x13,0xFF,0xFF,0xCC,0xC4,0x00,0x00,0x0C,0x04,0xFF,0xFF,0x30,0x10,0x00,0x00,0x30,0x10,0xC3,0x41,0x0C,0x04,0x00,0x00,0xC0,0x40,0xC3,0x41,0x03,0x01,0x00,0x00,0x00,0x00,0xC3,0x41,0x00,0x00,0x00,0x00,0x30,0x10,0xC0,0x40,0x30,0x10,0xC0,0x40,0x0C,0x04,0x30,0x10,0xC3,0x41,0x00,0x00,0x03,0x01,0x3F,0x3F,0xCC,0xC4,0x00,0x00,0x00,0x00,0xFF,0xFF,0xF0,0xF0,0x00,0x00,0x33,0x13,0xFF,0xDF,0xFC,0x7C,0xC0,0x40,0x0C,0x04,0xFF,0xFF,0xF3,0xF1,0x00,0x00,0x03,0x01,0x3F,0x3F,0xCC,0xC4,0x00,0x00,0x0C,0x04,0x30,0x10,0xC3,0x41,0x00,0x00,0x30,0x10,0x30,0x10,0xC0,0x40,0xC0,0x40,0x00,0x00,0x30,0x10,0xC0,0x40,0x00,0x00,0x0C,0x04,0x30,0x10,0x0C,0x04,0x30,0x10,0x03,0x01,0x0C,0x04,0x30,0x10,0xC0,0x40,0x00,0x00,0xCF,0x4F,0xF3,0xF1,0x00,0x00,0x00,0x00,0x3F,0x3F,0xFC,0xFC,0x00,0x00,0x0C,0x04,0xFF,0xF7,0xFF,0xDF,0x30,0x10,0x03,0x01,0x3F,0x3F,0xFC,0xFC,0xC0,0x40,0x00,0x00,0xCF,0x4F,0xF3,0xF1,0x00,0x00,0x03,0x01,0x0C,0x04,0x30,0x10,0xC0,0x40,0x0C,0x04,0x0C,0x04,0x30,0x10,0x30,0x10,0x00,0x00,0x0C,0x04,0x30,0x10,0x00,0x00,0x03,0x01,0x0C,0x04,0x03,0x01,0x0C,0x04,0x00,0x00,0xC3,0x41,0x0C,0x04,0x30,0x10,0x00,0x00,0x33,0x13,0xFC,0xFC,0xC0,0x40,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0x00,0x00,0x03,0x01,0x3F,0x3D,0xFF,0xF7,0xCC,0xC4,0x00,0x00,0xCF,0x4F,0xFF,0xFF,0x30,0x10,0x00,0x00,0x33,0x13,0xFC,0xFC,0xC0,0x40,0x00,0x00,0xC3,0x41,0x0C,0x04,0x30,0x10,0x03,0x01,0x03,0x01,0x0C,0x04,0x0C,0x04,0x00,0x00,0x03,0x01,0x0C,0x04,0x00,0x00 }; /* 12x10 wb=4 stride=80 */
static const unsigned char spr_spider2_sh[] = { 0x30,0x10,0xC3,0x41,0x0C,0x04,0x00,0x00,0xC3,0x41,0x00,0x00,0xC3,0x41,0x00,0x00,0x0C,0x04,0xFF,0xFF,0x30,0x10,0x00,0x00,0x03,0x03,0xFF,0xFF,0xC0,0xC0,0x00,0x00,0x3F,0x1F,0xFF,0x7D,0xFC,0xF4,0x00,0x00,0xCF,0x4F,0xFF,0xFF,0xF3,0xF1,0x00,0x00,0x0C,0x04,0xFF,0xFF,0x30,0x10,0x00,0x00,0xC3,0x41,0x00,0x00,0xC3,0x41,0x00,0x00,0x30,0x10,0xC3,0x41,0x0C,0x04,0x00,0x00,0x03,0x01,0x00,0x00,0xC0,0x40,0x00,0x00,0x0C,0x04,0x30,0x10,0xC3,0x41,0x00,0x00,0x30,0x10,0xC0,0x40,0x30,0x10,0xC0,0x40,0x03,0x01,0x3F,0x3F,0xCC,0xC4,0x00,0x00,0x00,0x00,0xFF,0xFF,0xF0,0xF0,0x00,0x00,0x0F,0x07,0xFF,0xDF,0xFF,0x7D,0x00,0x00,0x33,0x13,0xFF,0xFF,0xFC,0xFC,0xC0,0x40,0x03,0x01,0x3F,0x3F,0xCC,0xC4,0x00,0x00,0x30,0x10,0xC0,0x40,0x30,0x10,0xC0,0x40,0x0C,0x04,0x30,0x10,0xC3,0x41,0x00,0x00,0x00,0x00,0xC0,0x40,0x30,0x10,0x00,0x00,0x03,0x01,0x0C,0x04,0x30,0x10,0xC0,0x40,0x0C,0x04,0x30,0x10,0x0C,0x04,0x30,0x10,0x00,0x00,0xCF,0x4F,0xF3,0xF1,0x00,0x00,0x00,0x00,0x3F,0x3F,0xFC,0xFC,0x00,0x00,0x03,0x01,0xFF,0xF7,0xFF,0xDF,0xC0,0x40,0x0C,0x04,0xFF,0xFF,0xFF,0xFF,0x30,0x10,0x00,0x00,0xCF,0x4F,0xF3,0xF1,0x00,0x00,0x0C,0x04,0x30,0x10,0x0C,0x04,0x30,0x10,0x03,0x01,0x0C,0x04,0x30,0x10,0xC0,0x40,0x00,0x00,0x30,0x10,0x0C,0x04,0x00,0x00,0x00,0x00,0xC3,0x41,0x0C,0x04,0x30,0x10,0x03,0x01,0x0C,0x04,0x03,0x01,0x0C,0x04,0x00,0x00,0x33,0x13,0xFC,0xFC,0xC0,0x40,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0x00,0x00,0x00,0x00,0xFF,0x7D,0xFF,0xF7,0xF0,0xD0,0x03,0x01,0x3F,0x3F,0xFF,0xFF,0xCC,0xC4,0x00,0x00,0x33,0x13,0xFC,0xFC,0xC0,0x40,0x03,0x01,0x0C,0x04,0x03,0x01,0x0C,0x04,0x00,0x00,0xC3,0x41,0x0C,0x04,0x30,0x10,0x00,0x00,0x0C,0x04,0x03,0x01,0x00,0x00 }; /* 12x10 wb=4 stride=80 */
static const unsigned char spr_player_sh[] = { 0x00,0x00,0x3C,0x14,0x00,0x00,0x00,0x00,0x00,0x00,0x3C,0x14,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0x55,0x00,0x00,0x00,0x00,0x0F,0x00,0xFF,0x55,0xF0,0x00,0x00,0x00,0x3F,0x00,0xFF,0x00,0xFC,0x00,0x00,0x00,0xFF,0x03,0xFF,0x00,0xFF,0xC0,0x00,0x00,0x3F,0x00,0x00,0x00,0xFC,0x00,0x00,0x00,0x0C,0x04,0x00,0x00,0x30,0x10,0x00,0x00,0x00,0x00,0x03,0x01,0xC0,0x40,0x00,0x00,0x00,0x00,0x03,0x01,0xC0,0x40,0x00,0x00,0x00,0x00,0x0F,0x05,0xF0,0x50,0x00,0x00,0x00,0x00,0xFF,0x05,0xFF,0x50,0x00,0x00,0x03,0x00,0xFF,0x00,0xFF,0x00,0xC0,0x00,0x0F,0x00,0xFF,0x30,0xFF,0x0C,0xF0,0x00,0x03,0x00,0xF0,0x00,0x0F,0x00,0xC0,0x00,0x00,0x00,0xC0,0x40,0x03,0x01,0x00,0x00 }; /* 12x8 wb=4 stride=64 */
static const unsigned char spr_apple_sh[] = { 0x03,0x00,0xC0,0x00,0x00,0x00,0x00,0x00,0xC0,0x00,0x00,0x00,0x0F,0x0F,0xF0,0xF0,0x00,0x00,0x3F,0x37,0xFC,0xFC,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x3F,0x3F,0xFC,0xFC,0x00,0x00,0x0C,0x0C,0x30,0x30,0x00,0x00,0x00,0x00,0xF0,0x00,0x00,0x00,0x00,0x00,0x30,0x00,0x00,0x00,0x03,0x03,0xFC,0xFC,0x00,0x00,0x0F,0x0D,0xFF,0xFF,0x00,0x00,0x3F,0x3F,0xFF,0xFF,0xC0,0xC0,0x3F,0x3F,0xFF,0xFF,0xC0,0xC0,0x0F,0x0F,0xFF,0xFF,0x00,0x00,0x03,0x03,0x0C,0x0C,0x00,0x00,0x00,0x00,0x3C,0x00,0x00,0x00,0x00,0x00,0x0C,0x00,0x00,0x00,0x00,0x00,0xFF,0xFF,0x00,0x00,0x03,0x03,0xFF,0x7F,0xC0,0xC0,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x03,0x03,0xFF,0xFF,0xC0,0xC0,0x00,0x00,0xC3,0xC3,0x00,0x00,0x00,0x00,0x0F,0x00,0x00,0x00,0x00,0x00,0x03,0x00,0x00,0x00,0x00,0x00,0x3F,0x3F,0xC0,0xC0,0x00,0x00,0xFF,0xDF,0xF0,0xF0,0x03,0x03,0xFF,0xFF,0xFC,0xFC,0x03,0x03,0xFF,0xFF,0xFC,0xFC,0x00,0x00,0xFF,0xFF,0xF0,0xF0,0x00,0x00,0x30,0x30,0xC0,0xC0 }; /* 8x8 wb=3 stride=48 */
static const unsigned char spr_orange_sh[] = { 0x03,0x00,0xC0,0x00,0x00,0x00,0x00,0x00,0xC0,0x00,0x00,0x00,0x0F,0x05,0xF0,0x50,0x00,0x00,0x3F,0x1D,0xFC,0x54,0x00,0x00,0xFF,0x55,0xFF,0x55,0x00,0x00,0xFF,0x55,0xFF,0x55,0x00,0x00,0x3F,0x15,0xFC,0x54,0x00,0x00,0x0C,0x04,0x30,0x10,0x00,0x00,0x00,0x00,0xF0,0x00,0x00,0x00,0x00,0x00,0x30,0x00,0x00,0x00,0x03,0x01,0xFC,0x54,0x00,0x00,0x0F,0x07,0xFF,0x55,0x00,0x00,0x3F,0x15,0xFF,0x55,0xC0,0x40,0x3F,0x15,0xFF,0x55,0xC0,0x40,0x0F,0x05,0xFF,0x55,0x00,0x00,0x03,0x01,0x0C,0x04,0x00,0x00,0x00,0x00,0x3C,0x00,0x00,0x00,0x00,0x00,0x0C,0x00,0x00,0x00,0x00,0x00,0xFF,0x55,0x00,0x00,0x03,0x01,0xFF,0xD5,0xC0,0x40,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x03,0x01,0xFF,0x55,0xC0,0x40,0x00,0x00,0xC3,0x41,0x00,0x00,0x00,0x00,0x0F,0x00,0x00,0x00,0x00,0x00,0x03,0x00,0x00,0x00,0x00,0x00,0x3F,0x15,0xC0,0x40,0x00,0x00,0xFF,0x75,0xF0,0x50,0x03,0x01,0xFF,0x55,0xFC,0x54,0x03,0x01,0xFF,0x55,0xFC,0x54,0x00,0x00,0xFF,0x55,0xF0,0x50,0x00,0x00,0x30,0x10,0xC0,0x40 }; /* 8x8 wb=3 stride=48 */
static const unsigned char spr_pear_sh[] = { 0x03,0x00,0xC0,0x00,0x00,0x00,0x00,0x00,0xC0,0x00,0x00,0x00,0x03,0x00,0xC0,0x00,0x00,0x00,0x0F,0x00,0xF0,0x00,0x00,0x00,0x3F,0x04,0xFC,0x00,0x00,0x00,0xFF,0x00,0xFF,0x00,0x00,0x00,0xFF,0x00,0xFF,0x00,0x00,0x00,0x3F,0x00,0xFC,0x00,0x00,0x00,0x00,0x00,0xF0,0x00,0x00,0x00,0x00,0x00,0x30,0x00,0x00,0x00,0x00,0x00,0xF0,0x00,0x00,0x00,0x03,0x00,0xFC,0x00,0x00,0x00,0x0F,0x01,0xFF,0x00,0x00,0x00,0x3F,0x00,0xFF,0x00,0xC0,0x00,0x3F,0x00,0xFF,0x00,0xC0,0x00,0x0F,0x00,0xFF,0x00,0x00,0x00,0x00,0x00,0x3C,0x00,0x00,0x00,0x00,0x00,0x0C,0x00,0x00,0x00,0x00,0x00,0x3C,0x00,0x00,0x00,0x00,0x00,0xFF,0x00,0x00,0x00,0x03,0x00,0xFF,0x40,0xC0,0x00,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x03,0x00,0xFF,0x00,0xC0,0x00,0x00,0x00,0x0F,0x00,0x00,0x00,0x00,0x00,0x03,0x00,0x00,0x00,0x00,0x00,0x0F,0x00,0x00,0x00,0x00,0x00,0x3F,0x00,0xC0,0x00,0x00,0x00,0xFF,0x10,0xF0,0x00,0x03,0x00,0xFF,0x00,0xFC,0x00,0x03,0x00,0xFF,0x00,0xFC,0x00,0x00,0x00,0xFF,0x00,0xF0,0x00 }; /* 8x8 wb=3 stride=48 */
static const unsigned char spr_banana_sh[] = { 0x30,0x10,0x00,0x00,0x00,0x00,0x3C,0x14,0x00,0x00,0x00,0x00,0x0F,0x05,0x00,0x00,0x00,0x00,0x03,0x01,0xC0,0x40,0x00,0x00,0x00,0x00,0xF0,0x50,0x00,0x00,0x30,0x10,0x3C,0x14,0x00,0x00,0x3C,0x14,0x0C,0x04,0x00,0x00,0x0F,0x05,0xF0,0x50,0x00,0x00,0x0C,0x04,0x00,0x00,0x00,0x00,0x0F,0x05,0x00,0x00,0x00,0x00,0x03,0x01,0xC0,0x40,0x00,0x00,0x00,0x00,0xF0,0x50,0x00,0x00,0x00,0x00,0x3C,0x14,0x00,0x00,0x0C,0x04,0x0F,0x05,0x00,0x00,0x0F,0x05,0x03,0x01,0x00,0x00,0x03,0x01,0xFC,0x54,0x00,0x00,0x03,0x01,0x00,0x00,0x00,0x00,0x03,0x01,0xC0,0x40,0x00,0x00,0x00,0x00,0xF0,0x50,0x00,0x00,0x00,0x00,0x3C,0x14,0x00,0x00,0x00,0x00,0x0F,0x05,0x00,0x00,0x03,0x01,0x03,0x01,0xC0,0x40,0x03,0x01,0xC0,0x40,0xC0,0x40,0x00,0x00,0xFF,0x55,0x00,0x00,0x00,0x00,0xC0,0x40,0x00,0x00,0x00,0x00,0xF0,0x50,0x00,0x00,0x00,0x00,0x3C,0x14,0x00,0x00,0x00,0x00,0x0F,0x05,0x00,0x00,0x00,0x00,0x03,0x01,0xC0,0x40,0x00,0x00,0xC0,0x40,0xF0,0x50,0x00,0x00,0xF0,0x50,0x30,0x10,0x00,0x00,0x3F,0x15,0xC0,0x40 }; /* 8x8 wb=3 stride=48 */
static const unsigned char spr_expl1_sh[] = { 0xC3,0x41,0x0C,0x04,0x00,0x00,0x33,0x11,0x30,0x10,0x00,0x00,0x0F,0x05,0xC0,0x40,0x00,0x00,0xFF,0x7F,0xFC,0xF4,0x00,0x00,0x0F,0x05,0xC0,0x40,0x00,0x00,0x33,0x11,0x30,0x10,0x00,0x00 }; /* 8x6 wb=3 stride=36 */
static const unsigned char spr_expl2_sh[] = { 0x30,0x10,0x30,0x10,0x00,0x00,0x0C,0x04,0xC0,0x40,0x00,0x00,0xCF,0x4F,0xCC,0xC4,0x00,0x00,0x0F,0x0F,0xC0,0xC0,0x00,0x00,0xCF,0x4F,0xCC,0xC4,0x00,0x00,0x0C,0x04,0xC0,0x40,0x00,0x00 }; /* 8x6 wb=3 stride=36 */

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
static int frame_no;



/* blit em assembly (motor dos portes anteriores): sprites
 * pre-deslocados nas fases de x (ver dados): phase_mode 0 =
 * x&3, 1 = (x>>1)&1 (jogador, x par), 2 = fase unica
 * (explosao, x alinhado a 4). */
static void blit_asm(int x, int y, const unsigned char *spr,
                     int wb, int h, int stride, int phase_mode);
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
#define blit_spider(x, y, s) blit_asm(x, y, s, 4, 10, 80, 0)
#define blit_player(x, y, s) blit_asm(x, y, s, 4, 8, 64, 1)
#define blit_fruit(x, y, s)  blit_asm(x, y, s, 3, 8, 48, 0)
#define blit_expl(x, y, s)   blit_asm(x, y, s, 3, 6, 18, 2)


/* ---------------- som: efeitos originais no AY ----------------
 * Canal A: tiro/acerto/fanfarra/alarme. Canal B: passo das
 * aranhas. Ruido no canal C: explosao. Mixer 0x5C (ver entrada). */
static int sfx_frames;
static int sfx_kind; /*1 tiro 2 acerto 3 explosao 4 bonus 5 vida
                        extra 6 fruta pega/roubada*/

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 7 : (kind == 2) ? 12 :
                 (kind == 3) ? 40 : (kind == 4) ? 32 :
                 (kind == 5) ? 60 : 26;
}

int spiders_alive;              /* aranhas ativas (canal B) */

static void sfx_tick(int dt)
{
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
            ay_noise(16, 0);
        } else if (sfx_kind == 1) {
            ay_tone(0, 110 + (7 - sfx_frames) * 60, 10);
        } else if (sfx_kind == 2) {
            ay_tone(0, 340 - sfx_frames * 20, 11);
            ay_noise(10, 7);
        } else if (sfx_kind == 3) {
            ay_noise(6 + (40 - sfx_frames) / 3, 13);
            ay_tone(0, 170 + (40 - sfx_frames) * 9, 9);
        } else if (sfx_kind == 4 || sfx_kind == 5) {
            ay_tone(0, 255 - ((sfx_kind == 4 ? 32 : 60) -
                    sfx_frames) / 8 * 40, 11);
        } else {
            ay_tone(0, ((26 - sfx_frames) & 4) ? 520 : 300, 10);
        }
    }
    /* patinhas das aranhas no canal B */
    if (spiders_alive > 0 && game_state == 1)
        ay_tone(1, 900 - ((frame_no * 13) % 420), 3);
    else
        ay_tone(1, 0, 0);
}

/* ---------------- estado exposto (smoke le pelo .map) -------- */
unsigned int score;
int lives;
int wave;
int player_x;
int player_y;
int shot_active;                /* tiros do jogador ativos */
int kills;
int wave_kills;
int spiders_to_kill;
int player_deaths;
int enemy_shots_fired;
int fruits_left;                /* nao roubadas (presentes+carregadas) */
int fruits_stolen;
int bonus_active;
int bonus_x, bonus_y;
int bonus_caught;
int spawn_countdown;
unsigned char spider_state[NSPIDER]; /*0 fora 1 desce 2 sobe c/fruta
                                       3 sobe vazia*/
unsigned char spider_x[NSPIDER];
unsigned char spider_y[NSPIDER];
unsigned char fruit_state[NFRUIT];   /*0 no pomar 1 carregada
                                       2 roubada 3 caindo de volta*/

static unsigned int hi_score;
static signed char player_dead_t;
static unsigned char invuln;
static signed char banner_t;
static unsigned int next_extra;
static unsigned int rng_state;
static int bonus_timer;
static signed char bonus_dir;

static int sp_x16[NSPIDER], sp_y16[NSPIDER];
static signed char sp_dir[NSPIDER];
static signed char sp_target[NSPIDER];
static signed char sp_fruit[NSPIDER];
static unsigned char sp_shot_t[NSPIDER];

static unsigned char fruit_fx[NFRUIT], fruit_fy[NFRUIT];  /* fruta caindo */

#define NSHOT 3
static unsigned char shot_x[NSHOT], shot_y[NSHOT];
static unsigned char shot_on[NSHOT];
#define NESHOT 4
static unsigned char es_x[NESHOT], es_y[NESHOT];
static signed char es_vx[NESHOT];
static unsigned char es_on[NESHOT];
#define NEXPL 4
static unsigned char ex_x[NEXPL], ex_y[NEXPL];
static signed char ex_t[NEXPL];

/* o apagar incremental usa as posicoes atuais (apaga antes de
 * atualizar); so as bandeiras do que foi desenhado ficam */
static unsigned char prev_sp_h[NSPIDER];
static unsigned char prev_sp_on[NSPIDER];
static unsigned char prev_shot_on[NSHOT];
static unsigned char prev_es_on[NESHOT];
static unsigned char prev_ex_on[NEXPL];
static unsigned char prev_bonus_on;
static unsigned char prev_fall_on[NFRUIT];

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static const unsigned char fruit_xs[NFRUIT] =
    { 10, 30, 50, 70, 90, 110 };
#define fruit_x(i) fruit_xs[i]

static const unsigned char *fruit_sprite(int i)
{
    return (i % 3 == 0) ? spr_apple_sh :
           (i % 3 == 1) ? spr_orange_sh : spr_pear_sh;
}

static int boxes_overlap(unsigned char x1, unsigned char y1,
                         unsigned char w1, unsigned char h1,
                         unsigned char x2, unsigned char y2,
                         unsigned char w2, unsigned char h2)
{
    return x1 < x2 + w2 && x2 < x1 + w1 &&
           y1 < y2 + h2 && y2 < y1 + h1;
}

/* cenario estatico: sol, nuvens, copas, troncos e chao.
 * Retangulos {x,y,w,h,cor}; o apagar incremental repoe o que
 * a caixa apagada cobria. */
static const unsigned char scenery[][5] = {
    {106, 16, 14, 4, COL_YELLOW}, {108, 20, 10, 4, COL_YELLOW},
    {8, 26, 22, 4, COL_YELLOW}, {14, 22, 12, 4, COL_YELLOW},
    {52, 40, 26, 4, COL_YELLOW}, {60, 36, 12, 4, COL_YELLOW},
    {92, 58, 20, 4, COL_YELLOW},
    {4, 112, 36, 8, COL_GREEN}, {10, 106, 24, 7, COL_GREEN},
    {46, 112, 36, 8, COL_GREEN}, {52, 106, 24, 7, COL_GREEN},
    {88, 112, 36, 8, COL_GREEN}, {94, 106, 24, 7, COL_GREEN},
    {20, 120, 4, 64, COL_RED}, {62, 120, 4, 64, COL_RED},
    {104, 120, 4, 64, COL_RED},                     /* troncos */
    {0, 184, 128, 8, COL_GREEN},                    /* chao */
    {0, 180, 18, 4, COL_GREEN}, {110, 180, 18, 4, COL_GREEN}
};
#define NSCENERY (sizeof(scenery) / sizeof(scenery[0]))

static void draw_scenery(void)
{
    unsigned int i;
    for (i = 0; i < NSCENERY; i++)
        rect_fast(scenery[i][0], scenery[i][1], scenery[i][2],
                  scenery[i][3], scenery[i][4]);
    for (i = 0; i < NFRUIT; i++)
        if (fruit_state[i] == 0)
            blit_fruit(fruit_x((int)i), FRUIT_Y, fruit_sprite((int)i));
}

/* apaga uma caixa para o ceu e repoe o cenario/frutas da faixa
 * de y coberta (redesenhar o retangulo inteiro, mesmo fora da
 * caixa, e inofensivo: todos os objetos moveis sao apagados
 * antes de serem redesenhados) */
static void erase_box(int x, int y, int w, int h)
{
    unsigned int i;
    if (y < 12) { h -= 12 - y; y = 12; }
    if (h <= 0 || x >= 128 || x + w <= 0)
        return;
    if (x < 0) { w += x; x = 0; }
    if (x + w > 128) w = 128 - x;
    rect_fast(x, y, w, h, COL_BLUE);
    for (i = 0; i < NSCENERY; i++)
        if (scenery[i][1] < y + h && scenery[i][1] + scenery[i][3] > y)
            rect_fast(scenery[i][0], scenery[i][1], scenery[i][2],
                      scenery[i][3], scenery[i][4]);
    if (FRUIT_Y < y + h && FRUIT_Y + 8 > y)
        for (i = 0; i < NFRUIT; i++)
            if (fruit_state[i] == 0)
                blit_fruit(fruit_x(i), FRUIT_Y, fruit_sprite((int)i));
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static int hud_score;
static signed char hud_lives, hud_wave;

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
        next_extra += 10000U;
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
    spiders_alive = 0;
    wave_kills = 0;
    spiders_to_kill = 10 + wave * 2;
    fruits_left = NFRUIT;
    fruits_stolen = 0;
    spawn_countdown = 35;
    banner_t = 50;
    bonus_active = 0;
    prev_bonus_on = 0;
    shot_active = 0;
    for (i = 0; i < NSPIDER; i++) {
        spider_state[i] = 0;
        prev_sp_on[i] = 0;
        sp_target[i] = -1;
        sp_fruit[i] = -1;
        fruit_state[i] = 0;
        prev_fall_on[i] = 0;
        if (i < NESHOT) {
            es_on[i] = 0; prev_es_on[i] = 0;
            ex_t[i] = 0; prev_ex_on[i] = 0;
            if (i < NSHOT) { shot_on[i] = 0; prev_shot_on[i] = 0; }
        }
    }
    player_dead_t = 0;
    invuln = 0;
    rect_fast(0, 12, 128, 180, COL_BLUE);
    draw_scenery();
    draw_hud(1);
    draw_text_c(70, "ONDA", COL_YELLOW, 2);
    draw_num(76, 70, (unsigned int)wave, 2, COL_YELLOW);
    draw_text_c(84, "PROTEJA AS FRUTAS", COL_GREEN, 1);
}

static int pick_fruit(int near_x)
{
    int i, best = -1, bestd = 999;
    for (i = 0; i < NFRUIT; i++)
        if (fruit_state[i] == 0) {
            int d = fruit_x(i) + 4 - near_x;
            if (d < 0) d = -d;
            if (d < bestd) { bestd = d; best = i; }
        }
    return best;
}

static void spawn_spider(void)
{
    int i;
    for (i = 0; i < NSPIDER; i++)
        if (spider_state[i] == 0) {
            spider_state[i] = 1;
            sp_x16[i] = (4 + (int)(rnd() % 108)) << 4;
            sp_y16[i] = 14 << 4;
            spider_x[i] = (unsigned char)(sp_x16[i] >> 4);
            spider_y[i] = 14;
            sp_dir[i] = (rnd() & 1) ? 1 : -1;
            sp_target[i] = (signed char)pick_fruit(spider_x[i] + 6);
            sp_fruit[i] = -1;
            sp_shot_t[i] = 70 + (int)(rnd() % 80);
            spiders_alive++;
            return;
        }
}

static void spider_gone(int i)
{
    spider_state[i] = 0;
    spiders_alive--;
}

static void kill_spider(int i)
{
    int carrying = spider_state[i] == 2;
    spawn_explosion(spider_x[i] + 2, spider_y[i] + 2);
    if (carrying && sp_fruit[i] >= 0) {
        /* a fruta cai de volta para o seu lugar no pomar */
        fruit_state[sp_fruit[i]] = 3;
        fruit_fx[sp_fruit[i]] = spider_x[i] + 2;
        fruit_fy[sp_fruit[i]] = spider_y[i] + 9;
        sp_fruit[i] = -1;
    }
    spider_gone(i);
    kills++;
    wave_kills++;
    sfx_start(2);
    add_score(carrying ? 200 : 100);
}

static void player_die(void)
{
    lives--;
    player_deaths++;
    player_dead_t = 55;
    spawn_explosion(player_x + 2, player_y);
    sfx_start(3);
    draw_hud(0);
}

static void enemy_fire(int i)
{
    int j;
    for (j = 0; j < NESHOT; j++)
        if (!es_on[j]) {
            es_on[j] = 1;
            es_x[j] = spider_x[i] + 5;
            es_y[j] = spider_y[i] + 10;
            es_vx[j] = (player_x + 6 > es_x[j] + 8) ? 1 :
                       (player_x + 6 < es_x[j] - 8) ? -1 : 0;
            enemy_shots_fired++;
            return;
        }
}

static void update_step(int input, int fire_edge)
{
    int i, j;
    frame_no++;

    if (banner_t > 0 && --banner_t == 0)
        erase_box(20, 68, 88, 24);

    /* nascimento das aranhas: mais e mais seguidas a cada onda */
    if (banner_t == 0 && player_dead_t == 0) {
        int maxsp = 2 + wave;
        if (maxsp > NSPIDER) maxsp = NSPIDER;
        if (--spawn_countdown <= 0) {
            spawn_countdown = 150 - wave * 12;
            if (spawn_countdown < 55) spawn_countdown = 55;
            if (spiders_alive < maxsp)
                spawn_spider();
        }
    }

    /* jogador: move nos dois eixos na faixa do pomar */
    if (player_dead_t > 0) {
        if (--player_dead_t == 0 && lives > 0) {
            player_x = 58;
            player_y = PLAYER_Y0;
            invuln = 90;
            for (j = 0; j < NESHOT; j++)
                es_on[j] = 0;
        }
    } else {
        if (input & MOVE_LEFT)  player_x -= 2;
        if (input & MOVE_RIGHT) player_x += 2;
        if (input & MOVE_UP)    player_y -= 1;
        if (input & MOVE_DOWN)  player_y += 1;
        if (player_x < 2) player_x = 2;
        if (player_x > 114) player_x = 114;
        if (player_y < 146) player_y = 146;
        if (player_y > 174) player_y = 174;
        if (fire_edge && banner_t == 0) {
            for (j = 0; j < NSHOT; j++)
                if (!shot_on[j]) {
                    shot_on[j] = 1;
                    shot_x[j] = player_x + 5;
                    shot_y[j] = player_y - 6;
                    shot_active++;
                    sfx_start(1);
                    break;
                }
        }
        if (invuln > 0)
            invuln--;
    }

    /* tiros do jogador: sobem 5 px/passo, colisao em subpassos */
    for (j = 0; j < NSHOT; j++) {
        int sub;
        if (!shot_on[j])
            continue;
        for (sub = 0; sub < 2 && shot_on[j]; sub++) {
            shot_y[j] -= sub ? 3 : 2;
            if (shot_y[j] < 13) {
                shot_on[j] = 0;
                shot_active--;
                break;
            }
            for (i = 0; i < NSPIDER; i++) {
                if (spider_state[i] == 0)
                    continue;
                if (boxes_overlap(shot_x[j], shot_y[j], 2, 6,
                                  spider_x[i], spider_y[i], 12, 10)) {
                    kill_spider(i);
                    shot_on[j] = 0;
                    shot_active--;
                    break;
                }
            }
        }
    }

    /* aranhas: zigue-zague descendo, mira na fruta, sobe com ela */
    for (i = 0; i < NSPIDER; i++) {
        int vx, vy, cx, dx;
        if (spider_state[i] == 0)
            continue;
        if (spider_state[i] == 1 &&
            (sp_target[i] < 0 || fruit_state[sp_target[i]] != 0))
            sp_target[i] = (signed char)pick_fruit(spider_x[i] + 6);
        if (((frame_no + i) & 15) == 0)
            sp_dir[i] = -sp_dir[i];
        vx = sp_dir[i] * 10;                    /* zigue-zague */
        cx = spider_x[i] + 6;
        if (spider_state[i] == 1) {
            vy = 11 + wave * 2;                 /* mais rapida */
            if (vy > 26) vy = 26;
            if (sp_target[i] >= 0 && spider_y[i] > 78) {
                dx = fruit_x(sp_target[i]) + 4 - cx;
                vx += (dx > 0 ? 1 : dx < 0 ? -1 : 0) * 10;
                if (spider_y[i] > 104)          /* mira final */
                    vx = (dx > 2 ? 16 : dx < -2 ? -16 : 0);
            }
        } else {
            vy = -(14 + wave * 2);              /* sobe com a fruta */
            if (vy < -28) vy = -28;
        }
        sp_x16[i] += vx;
        sp_y16[i] += vy;
        if (sp_x16[i] < (2 << 4)) { sp_x16[i] = 2 << 4; sp_dir[i] = 1; }
        if (sp_x16[i] > (114 << 4)) {
            sp_x16[i] = 114 << 4; sp_dir[i] = -1;
        }
        spider_x[i] = (unsigned char)(sp_x16[i] >> 4);
        spider_y[i] = (unsigned char)(sp_y16[i] >> 4);

        /* pegou a fruta? */
        if (spider_state[i] == 1 && sp_target[i] >= 0 &&
            spider_y[i] >= FRUIT_Y - 12) {
            dx = fruit_x(sp_target[i]) + 4 - cx;
            if (dx < 0) dx = -dx;
            if (dx <= 16) {
                fruit_state[sp_target[i]] = 1;
                sp_fruit[i] = sp_target[i];
                spider_state[i] = 2;
                sfx_start(6);
            } else if (spider_y[i] >= FRUIT_Y + 4) {
                spider_state[i] = 3;            /* errou: sobe vazia */
            }
        }
        /* saiu de cena */
        if (spider_state[i] == 2 && spider_y[i] <= 13) {
            if (sp_fruit[i] >= 0) {
                fruit_state[sp_fruit[i]] = 2;   /* fruta roubada */
                sp_fruit[i] = -1;
            }
            fruits_stolen++;
            fruits_left--;
            spider_gone(i);
            sfx_start(6);
            if (fruits_stolen >= NFRUIT && lives > 0) {
                /* pomar perdido: fim de jogo */
                lives = 0;
                player_dead_t = 55;
                spawn_explosion(58, FRUIT_Y - 4);
                draw_hud(0);
            }
            continue;
        }
        if (spider_state[i] == 3 && spider_y[i] <= 13) {
            spider_gone(i);
            continue;
        }
        if (spider_state[i] == 1 && spider_y[i] >= 182) {
            spider_gone(i);                     /* sem fruta: sai */
            continue;
        }
        /* tiros das aranhas, da onda 2 em diante */
        if (wave >= 2 && player_dead_t == 0 &&
            spider_y[i] > 28 && spider_y[i] < 150) {
            if (--sp_shot_t[i] <= 0) {
                sp_shot_t[i] = 130 - wave * 8 + (int)(rnd() % 60);
                if (sp_shot_t[i] < 55) sp_shot_t[i] = 55;
                enemy_fire(i);
            }
        }
        /* colisao com o jogador */
        if (player_dead_t == 0 && invuln == 0 &&
            boxes_overlap(spider_x[i] + 1, spider_y[i] + 1, 10, 9,
                          player_x + 1, player_y + 1, 10, 7)) {
            kill_spider(i);
            player_die();
        }
    }

    /* fruta caindo de volta ao pomar */
    for (i = 0; i < NFRUIT; i++)
        if (fruit_state[i] == 3) {
            if (fruit_fx[i] < fruit_x(i)) fruit_fx[i] += 2;
            if (fruit_fx[i] > fruit_x(i)) fruit_fx[i] -= 2;
            if (fruit_fy[i] < FRUIT_Y) fruit_fy[i] += 2;
            if (fruit_fy[i] > FRUIT_Y) fruit_fy[i] -= 1;
            if (fruit_fy[i] == FRUIT_Y &&
                fruit_fx[i] >= fruit_x(i) - 1 &&
                fruit_fx[i] <= fruit_x(i) + 1) {
                fruit_fx[i] = fruit_x(i);
                fruit_state[i] = 0;
            }
        }

    /* fruta bonus: cai balancando, apanhar com a nave */
    if (!bonus_active && banner_t == 0) {
        if (--bonus_timer <= 0) {
            bonus_timer = 750;
            bonus_active = 1;
            bonus_x = 8 + (int)(rnd() % 104);
            bonus_y = 14;
            bonus_dir = (rnd() & 1) ? 1 : -1;
        }
    }
    if (bonus_active) {
        bonus_y += 1;
        if ((frame_no & 15) == 0)
            bonus_dir = -bonus_dir;
        bonus_x += bonus_dir;
        if (bonus_x < 2) { bonus_x = 2; bonus_dir = 1; }
        if (bonus_x > 118) { bonus_x = 118; bonus_dir = -1; }
        if (bonus_y > 182) {
            bonus_active = 0;
        } else if (player_dead_t == 0 &&
                   boxes_overlap(bonus_x, bonus_y, 8, 8,
                                 player_x, player_y, 12, 8)) {
            bonus_active = 0;
            sfx_start(4);
            add_score(300 + (bonus_caught % 3) * 200);
            bonus_caught++;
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
    for (i = 0; i < NSPIDER; i++)
        if (prev_sp_on[i]) {
            int ty = spider_y[i] - 10;
            if (ty < 12) ty = 12;
            erase_box(spider_x[i], ty, 12,
                      prev_sp_h[i] + spider_y[i] - ty + 2);
            prev_sp_on[i] = 0;
        }
    for (j = 0; j < NSHOT; j++)
        if (prev_shot_on[j]) {
            erase_box(shot_x[j], shot_y[j], 2, 12);
            prev_shot_on[j] = 0;
        }
    for (j = 0; j < NESHOT; j++)
        if (prev_es_on[j]) {
            erase_box(es_x[j], es_y[j] - 3, 2, 9);
            prev_es_on[j] = 0;
        }
    for (i = 0; i < NEXPL; i++)
        if (prev_ex_on[i]) {
            erase_box(ex_x[i], ex_y[i], 8, 6);
            prev_ex_on[i] = 0;
        }
    if (prev_bonus_on) {
        erase_box(bonus_x - 1, bonus_y - 1, 10, 10);
        prev_bonus_on = 0;
    }
    for (i = 0; i < NFRUIT; i++)
        if (prev_fall_on[i]) {
            erase_box(fruit_fx[i] - 2, fruit_fy[i] - 2, 12, 12);
            prev_fall_on[i] = 0;
        }
    erase_box(player_x, player_y, 12, 8);
}

static void draw_dynamic(void)
{
    int i, j;
    for (i = 0; i < NFRUIT; i++)
        if (fruit_state[i] == 3) {
            blit_fruit(fruit_fx[i], fruit_fy[i], fruit_sprite(i));
            prev_fall_on[i] = 1;
        }
    if (bonus_active) {
        blit_fruit(bonus_x, bonus_y, spr_banana_sh);
        prev_bonus_on = 1;
    }
    for (i = 0; i < NSPIDER; i++) {
        if (spider_state[i] == 0)
            continue;
        /* fio de teia curto acima da aranha */
        if (spider_y[i] > 22)
            rect_fast(spider_x[i] + 6, spider_y[i] - 10, 1, 10,
                      COL_YELLOW);
        blit_spider(spider_x[i], spider_y[i],
                    ((frame_no >> 3) + i) & 1 ? spr_spider2_sh
                                              : spr_spider1_sh);
        prev_sp_h[i] = 10;
        if (spider_state[i] == 2 && sp_fruit[i] >= 0) {
            blit_fruit(spider_x[i] + 2, spider_y[i] + 9,
                       fruit_sprite(sp_fruit[i]));
            prev_sp_h[i] = 18;
        }
        prev_sp_on[i] = 1;
    }
    for (i = 0; i < NEXPL; i++)
        if (ex_t[i] > 0) {
            blit_expl(ex_x[i], ex_y[i],
                      (ex_t[i] & 2) ? spr_expl1_sh : spr_expl2_sh);
            prev_ex_on[i] = 1;
        }
    for (j = 0; j < NSHOT; j++)
        if (shot_on[j]) {
            rect_fast(shot_x[j], shot_y[j], 2, 6, COL_YELLOW);
            prev_shot_on[j] = 1;
        }
    for (j = 0; j < NESHOT; j++)
        if (es_on[j]) {
            rect_fast(es_x[j], es_y[j], 2, 5, COL_RED);
            prev_es_on[j] = 1;
        }
    if (player_dead_t == 0 &&
        !(invuln > 0 && ((frame_no >> 2) & 1)))
        blit_player(player_x, player_y, spr_player_sh);
}

/* joga uma partida; devolve quando as vidas/frutas acabam */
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
    bonus_caught = 0;
    bonus_timer = 650;
    next_extra = 10000U;
    rng_state = (unsigned int)(ticks | 1);
    player_x = 58;
    player_y = PLAYER_Y0;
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
            if (wave_kills >= spiders_to_kill && lives > 0) {
                add_score(fruits_left * 100);   /* bonus do pomar */
                sfx_start(4);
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
    rect_fast(0, 184, 128, 8, COL_GREEN);
    for (i = 0; i < NFRUIT; i++) {
        fruit_state[i] = 0;
        blit_fruit(fruit_x(i), 166, fruit_sprite(i));
    }
    draw_text_c(18, "SPIDER", COL_RED, 3);
    draw_text_c(16, "SPIDER", COL_YELLOW, 3);
    draw_text_c(36, "FIGHTER", COL_RED, 2);
    draw_text_c(34, "FIGHTER", COL_YELLOW, 2);
    draw_text_c(48, "MC-1000", COL_GREEN, 2);
    blit_spider(24, 64, spr_spider1_sh);
    draw_text(44, 66, "ARANHA 100", COL_RED, 1);
    blit_spider(24, 80, spr_spider2_sh);
    blit_fruit(26, 89, spr_apple_sh);
    draw_text(44, 84, "COM FRUTA 200", COL_YELLOW, 1);
    blit_fruit(26, 102, spr_banana_sh);
    draw_text(44, 104, "BONUS 300-700", COL_YELLOW, 1);
    draw_text_c(120, "PROTEJA AS FRUTAS", COL_GREEN, 1);
    draw_text(6, 132, "O P Q A MOVE", COL_YELLOW, 1);
    draw_text(78, 132, "M ATIRA", COL_YELLOW, 1);
    draw_text_c(144, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(34, 156, "RECORDE", COL_GREEN, 1);
        draw_num(66, 156, hi_score, 6, COL_YELLOW);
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
            rect_fast(8, 176, 112, 7, COL_BLUE);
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
    spiders_alive = 0;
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
        game_over_screen();
    }
    return 0;
}

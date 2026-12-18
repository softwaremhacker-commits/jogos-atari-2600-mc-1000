/*
 * PITFALL! MC-1000 - conversao homebrew para o CCE MC-1000
 * ---------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do explorador na selva: correr
 * por telas interligadas, pular pocos de piche e areia movediça,
 * balancar no cipo, desviar de troncos, cobras e fogueiras,
 * atravessar o poco dos crocodilos pisando nas cabecas fechadas,
 * descer ao tunel subterraneo (escorpioes; sair pelo tunel avanca
 * 3 telas) e coletar tesouros em 20 minutos. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos,
 * mundo (64 telas geradas por regra deterministica) e sons sao
 * originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O.
 * MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CSS=0 e o
 *    certo para a selva: verde da mata, azul do ceu e do tunel,
 *    amarelo da terra/tesouro e vermelho dos troncos e perigos.
 *    O CSS=1 (buff/ciano/magenta/laranja) daria ceu magenta e
 *    tiraria o verde, a cor principal da cena.
 *  - Desenho incremental: cena desenhada uma vez por tela (na
 *    transicao); dentro da tela so as entidades que mudam sao
 *    apagadas (save-under: bytes da VRAM sob o sprite guardados
 *    antes de desenhar e restaurados ao apagar) e redesenhadas.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q pula/sobe,
 *    A desce, O/P lados, M/espaco pula). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: esquerda/direita correr; cima ou fogo pular (e
 * subir escada / soltar o cipo); baixo descer escada.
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
#define SURF_FEET   100
#define TUN_FEET    172
#define HERO_W      10
#define HERO_H      16
#define WORLD       64          /* telas interligadas (anel) */
#define NTREASURE   16

/* tipos de tela (feature_type) */
#define FT_PLAIN 0
#define FT_LOGS  1
#define FT_TAR   2
#define FT_VINE  3
#define FT_SNAKE 4
#define FT_FIRE  5
#define FT_CROC  6
#define FT_SAND  7
#define FT_HOLE  8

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

static const unsigned char spr_hero_run1[] = { 0x0F,0x05,0xFF,0x55,0x00,0x00,0x3F,0x15,0xFF,0x55,0xC0,0x40,0x03,0x01,0xFC,0x54,0x00,0x00,0x03,0x01,0xFC,0xF4,0x00,0x00,0x00,0x00,0xF0,0x50,0x00,0x00,0x0F,0x00,0xFF,0x00,0x00,0x00,0x3F,0x00,0xFF,0x00,0xC0,0x00,0x3F,0x10,0xFF,0x00,0xC0,0x40,0x0F,0x00,0xFF,0x00,0x00,0x00,0x03,0x03,0xFC,0xFC,0x00,0x00,0x0F,0x0F,0x0F,0x0F,0x00,0x00,0x3C,0x3C,0x03,0x03,0xC0,0xC0,0x3C,0x3C,0x00,0x00,0xF0,0xF0,0xF0,0xF0,0x00,0x00,0x30,0x30,0xF0,0x50,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 12x16 wb=3 */
static const unsigned char spr_hero_run2[] = { 0x0F,0x05,0xFF,0x55,0x00,0x00,0x3F,0x15,0xFF,0x55,0xC0,0x40,0x03,0x01,0xFC,0x54,0x00,0x00,0x03,0x01,0xFC,0xF4,0x00,0x00,0x00,0x00,0xF0,0x50,0x00,0x00,0x0F,0x00,0xFF,0x00,0x00,0x00,0x3F,0x00,0xFF,0x00,0xC0,0x00,0x3F,0x10,0xFF,0x00,0xC0,0x40,0x0F,0x00,0xFF,0x00,0x00,0x00,0x03,0x03,0xFC,0xFC,0x00,0x00,0x03,0x03,0xFC,0xFC,0x00,0x00,0x00,0x00,0xF0,0xF0,0x00,0x00,0x03,0x03,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x03,0x03,0x00,0x00,0x3C,0x14,0x03,0x01,0xC0,0x40,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 12x16 wb=3 */
static const unsigned char spr_hero_jump[] = { 0x0F,0x05,0xFF,0x55,0x00,0x00,0x3F,0x15,0xFF,0x55,0xC0,0x40,0x03,0x01,0xFC,0x54,0x00,0x00,0x03,0x01,0xFC,0xF4,0x00,0x00,0x00,0x00,0xF0,0x50,0x00,0x00,0x0F,0x00,0xFF,0x00,0x00,0x00,0x3F,0x00,0xFF,0x00,0xC0,0x00,0x3F,0x10,0xFF,0x00,0xC0,0x40,0x0F,0x00,0xFF,0x00,0x00,0x00,0x03,0x03,0xFC,0xFC,0x00,0x00,0x0F,0x0F,0x0F,0x0F,0x00,0x00,0x3C,0x3C,0x03,0x03,0xC0,0xC0,0xF0,0xF0,0x00,0x00,0xF0,0xF0,0xF0,0x50,0x00,0x00,0xF0,0x50,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 12x16 wb=3 */
static const unsigned char spr_log[] = { 0x0F,0x0F,0xFF,0xFF,0x00,0x00,0x3F,0x35,0xFF,0x55,0xC0,0xC0,0xFF,0xDD,0xFF,0x57,0xF0,0x70,0xFF,0xDD,0xFF,0x57,0xF0,0x70,0x3F,0x35,0xFF,0x55,0xC0,0xC0,0x0F,0x0F,0xFF,0xFF,0x00,0x00 }; /* 12x6 wb=3 */
static const unsigned char spr_scorpion[] = { 0xC0,0xC0,0x00,0x00,0x0C,0x0C,0xF0,0xF0,0x00,0x00,0x0F,0x0F,0x3C,0x3C,0x3C,0x3C,0x3C,0x3C,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0xF3,0xF3,0xFF,0xFF,0xCF,0xCF,0xC3,0xC3,0x3C,0x3C,0xC3,0xC3,0x00,0x00,0xC3,0xC3,0x00,0x00 }; /* 12x8 wb=3 */
static const unsigned char spr_snake[] = { 0x00,0x00,0xFC,0x00,0x00,0x00,0x03,0x00,0xFF,0xC0,0x00,0x00,0x00,0x00,0xFC,0x00,0x00,0x00,0x03,0x00,0xC0,0x00,0x00,0x00,0x0F,0x00,0xFF,0x00,0x00,0x00,0x3F,0x00,0xFF,0x00,0xF0,0x00,0xFF,0x00,0xFF,0x00,0xFC,0x00,0x3C,0x3C,0xF3,0xF3,0xC0,0xC0 }; /* 12x8 wb=3 */
static const unsigned char spr_fire1[] = { 0x00,0x00,0x30,0x30,0x00,0x00,0x00,0x00,0xFC,0xFC,0x00,0x00,0x03,0x03,0xFF,0xDF,0x00,0x00,0x0F,0x0F,0xFF,0x57,0xC0,0xC0,0x0F,0x0D,0xFF,0x57,0x00,0x00,0x0F,0x0D,0xFF,0x55,0xC0,0xC0,0x3F,0x3D,0xFF,0x55,0xF0,0xF0,0x3F,0x3F,0xFF,0xFF,0xF0,0xF0 }; /* 12x8 wb=3 */
static const unsigned char spr_croc_closed[] = { 0x0F,0x00,0xFF,0x00,0xF0,0x00,0x00,0x00,0x3F,0x00,0xFF,0x00,0xFF,0x00,0x00,0x00,0xFF,0x04,0xFF,0x00,0xFF,0x00,0xF0,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xF0,0x00,0x3F,0x15,0xFF,0x55,0xFC,0x54,0x00,0x00,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x00,0x00 }; /* 16x6 wb=4 */
static const unsigned char spr_croc_open[] = { 0x0F,0x00,0xFF,0x00,0xF0,0x00,0x00,0x00,0x3F,0x00,0xFF,0x00,0xFF,0x00,0x00,0x00,0xFF,0x04,0xFF,0x00,0xFF,0x00,0xF0,0x00,0x3F,0x3F,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x33,0x11,0x33,0x11,0x30,0x10,0x00,0x00,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x00,0x00 }; /* 16x6 wb=4 */
static const unsigned char spr_tre_bag[] = { 0x03,0x01,0xC0,0x40,0x00,0x00,0x0F,0x07,0xF0,0xD0,0x00,0x00,0x3F,0x15,0xFC,0x54,0x00,0x00,0xFF,0x55,0xFF,0x55,0x00,0x00,0xFF,0x5D,0xFF,0x75,0x00,0x00,0xFF,0x55,0xFF,0x55,0x00,0x00,0x3F,0x15,0xFC,0x54,0x00,0x00,0x0F,0x05,0xF0,0x50,0x00,0x00 }; /* 12x8 wb=3 */
static const unsigned char spr_tre_silver[] = { 0x0F,0x0A,0xFF,0xAA,0x00,0x00,0x3F,0x26,0xFF,0xA9,0xC0,0x80,0xFF,0xAA,0xFF,0xAA,0xF0,0xA0,0xFF,0x9A,0xFF,0xAA,0xF0,0x60,0xFF,0xAA,0xFF,0xAA,0xF0,0xA0,0x3F,0x2A,0xFF,0xAA,0xC0,0x80,0x0F,0x0A,0xFF,0xAA,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 12x8 wb=3 */
static const unsigned char spr_tre_gold[] = { 0x0F,0x05,0xFF,0x55,0x00,0x00,0x3F,0x1D,0xFF,0x57,0xC0,0x40,0xFF,0x55,0xFF,0x55,0xF0,0x50,0xFF,0x75,0xFF,0x55,0xF0,0xD0,0xFF,0x55,0xFF,0x55,0xF0,0x50,0x3F,0x15,0xFF,0x55,0xC0,0x40,0x0F,0x05,0xFF,0x55,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 12x8 wb=3 */
static const unsigned char spr_tre_ring[] = { 0x00,0x00,0xF0,0x50,0x00,0x00,0x03,0x01,0xFC,0xA4,0x00,0x00,0x00,0x00,0xF0,0x50,0x00,0x00,0x0F,0x05,0xFF,0x55,0x00,0x00,0x3C,0x14,0x03,0x01,0xC0,0x40,0xF0,0x50,0x00,0x00,0xF0,0x50,0xF0,0x50,0x00,0x00,0xF0,0x50,0x3C,0x14,0x03,0x01,0xC0,0x40,0x0F,0x05,0xFF,0x55,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 12x10 wb=3 */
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
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 10 : (kind == 2) ? 36 :
                 (kind == 3) ? 16 : (kind == 4) ? 40 :
                 (kind == 5) ? 8 : (kind == 6) ? 22 : 60;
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

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int hero_x, hero_y;
int screen_no;
unsigned int score;
int lives;
int time_sec;
int treasures_found;
int feature_type;
int ladder_x;
int vine_state;                 /* 1 = pendurado no cipo */
int hero_state;                 /* 0 superficie 1 tunel 2 escada 3 cipo */
int jumps_count;
int falls_count;

static unsigned int hi_score;
static int facing;
static int hero_vy;
static int air_vx;
static int grounded;
static int in_tunnel;
static int invuln;
static int frame_no;
static int drawn_screen;
static unsigned char treasure_taken[WORLD / 8];
static int treasure_x, treasure_kind;   /* kind -1 = sem tesouro */
static int pit_x0, pit_x1;              /* -1 = sem poco */
static int wall_x;                      /* parede do tunel, -1 = nao */
static int hazard_x;                    /* cobra/fogueira */
static int log_x[3], log_n;
static int scorp_x, scorp_dir, scorp_on;
static int croc_open;                   /* boca dos crocodilos */
static int vine_phase;
static int vine_prev_bx, vine_prev_by, vine_drawn;
static int run_anim;
static unsigned char trees_cx[4];
/* save-under: bytes da VRAM sob cada entidade, restaurados ao
 * apagar (desenho incremental rapido, sem repintar o fundo) */
#define NSAVE 6
static unsigned char buf_hero[56], buf_log[72], buf_scorp[32],
                     buf_haz[32];
static unsigned char *save_buf[NSAVE] = {
    buf_haz, buf_log, buf_log + 24, buf_log + 48, buf_scorp, buf_hero
};
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_on[NSAVE];

static void save_under(int slot, int x, int y, int h)
{
    int bx = x >> 2, r;
    unsigned char *dst = save_buf[slot];
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx > 28) bx = 28;
    save_bx[slot] = bx;
    save_y[slot] = y;
    save_h[slot] = h;
    save_on[slot] = 1;
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < h; r++, src += 32, dst += 4)
        memcpy(dst, src, 4);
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
    for (r = 0; r < save_h[slot]; r++, dst += 32, src += 4)
        memcpy(dst, src, 4);
}

static const unsigned char pattern16[16] = {
    FT_PLAIN, FT_LOGS, FT_PLAIN, FT_TAR, FT_SNAKE, FT_LOGS,
    FT_VINE, FT_FIRE, FT_CROC, FT_LOGS, FT_SAND, FT_SNAKE,
    FT_TAR, FT_VINE, FT_HOLE, FT_FIRE
};
/* balanco do cipo: deslocamento horizontal do pe, periodo 64 */
static const signed char vine_off[64] = {
    0,3,5,8,11,14,16,19,21,23,25,26,27,28,28,28,
    28,28,28,27,26,25,23,21,19,16,14,11,8,5,3,0,
    0,-3,-5,-8,-11,-14,-16,-19,-21,-23,-25,-26,-27,-28,-28,-28,
    -28,-28,-28,-27,-26,-25,-23,-21,-19,-16,-14,-11,-8,-5,-3,0
};

static void setup_screen(void)
{
    int s = screen_no;
    feature_type = pattern16[s & 15];
    ladder_x = 8 + ((s * 29) % 13) * 8;
    pit_x0 = pit_x1 = -1;
    if (feature_type == FT_TAR || feature_type == FT_SAND ||
        feature_type == FT_CROC) {
        pit_x0 = 44; pit_x1 = 84;
    } else if (feature_type == FT_VINE) {
        pit_x0 = 36; pit_x1 = 92;
    } else if (feature_type == FT_HOLE) {
        pit_x0 = 52; pit_x1 = 76;
    }
    if (pit_x0 >= 0 && ladder_x > 32 && ladder_x < 88)
        ladder_x = (s & 1) ? 112 : 8;
    treasure_kind = -1;
    if ((s & 3) == 2 &&
        !(treasure_taken[s >> 3] & (1 << (s & 7)))) {
        treasure_kind = (s >> 2) & 3;
        treasure_x = (s & 4) ? 104 : 14;
    }
    wall_x = -1;
    if (s % 3 == 1)
        wall_x = ladder_x < 64 ? 88 : 32;
    hazard_x = 58;
    log_n = 0;
    if (feature_type == FT_LOGS) {
        int i;
        log_n = 1 + (s % 3);
        for (i = 0; i < log_n; i++)
            log_x[i] = 118 - i * 42;
    }
    scorp_on = (s % 5) != 0;
    scorp_x = 24 + (s * 11) % 72;
    scorp_dir = (s & 1) ? -1 : 1;
    vine_drawn = 0;
    {
        int i;
        for (i = 0; i < 4; i++)
            trees_cx[i] = 16 + 32 * i + ((s * 13 + i * 7) % 9) - 4;
    }
}

/* ---------------- fundo procedural (cena x restaura) -------------
 * bg_color_at e a fonte unica da verdade do fundo estatico:
 * draw_scene desenha a cena inteira com retangulos (rapido, so
 * na transicao) e restore_box repinta pixel a pixel a caixa de
 * uma entidade que se moveu (desenho incremental, sem piscada). */
static const unsigned char canopy_hw[29] = {
    0,5,7,9,10,11,12,12,13,14,14,14,14,14,15,
    14,14,14,14,14,13,12,12,11,10,9,7,5,0
};

static unsigned char bg_color_at(int x, int y)
{
    int i;
    if (y < HUD_H)
        return COL_BLUE;
    if (y < SURF_FEET) {                        /* ceu e mata */
        if (y >= 18 && y <= 46) {
            int hw = canopy_hw[y - 18];
            for (i = 0; i < 4; i++)
                if (x >= trees_cx[i] - hw && x <= trees_cx[i] + hw)
                    return COL_GREEN;
        }
        if (y >= 40)
            for (i = 0; i < 4; i++)
                if (x >= trees_cx[i] - 2 && x <= trees_cx[i] + 1)
                    return COL_RED;             /* tronco */
        if (y >= 92 && (pit_x0 < 0 || x < pit_x0 || x >= pit_x1) &&
            (x & 15) < 12)
            return COL_GREEN;                   /* arbusto */
        return COL_BLUE;
    }
    /* escada (trilhos + degraus), do chao da superficie ao tunel */
    if (y < TUN_FEET && x >= ladder_x && x <= ladder_x + 7) {
        if (x == ladder_x || x == ladder_x + 7 || (y % 6) == 0)
            return COL_YELLOW;
        if (y >= 118)
            return COL_BLUE;            /* abertura na parede */
    }
    /* poco / buraco: corta grama, terra e parede divisoria */
    if (pit_x0 >= 0 && y < 132 && x >= pit_x0 && x < pit_x1) {
        if (feature_type == FT_SAND)
            return COL_YELLOW;          /* areia movediça */
        if (feature_type == FT_TAR || feature_type == FT_VINE)
            return COL_RED;             /* piche */
        return COL_BLUE;                /* agua / escuro do tunel */
    }
    if (y < 104)
        return COL_GREEN;                       /* grama */
    if (y < 118)
        return COL_YELLOW;                      /* terra */
    if (y < 132)                                /* parede divisoria */
        return (y & 7) == 0 ? COL_BLUE : COL_RED;
    if (y < TUN_FEET) {
        /* parede que bloqueia o tunel */
        if (wall_x >= 0 && x >= wall_x && x < wall_x + 8)
            return (y & 7) == 0 ? COL_BLUE : COL_RED;
        return (y & 15) == 0 ? COL_GREEN : COL_BLUE;
    }
    return COL_RED;                             /* chao do tunel p/ baixo */
}

static void draw_treasure(void)
{
    if (treasure_kind == 0)
        blit_sprite(treasure_x, SURF_FEET - 10, 3, 8, spr_tre_bag, 0);
    else if (treasure_kind == 1)
        blit_sprite(treasure_x, SURF_FEET - 10, 3, 8, spr_tre_silver, 0);
    else if (treasure_kind == 2)
        blit_sprite(treasure_x, SURF_FEET - 10, 3, 8, spr_tre_gold, 0);
    else if (treasure_kind == 3)
        blit_sprite(treasure_x, SURF_FEET - 10, 3, 9, spr_tre_ring, 0);
}

static void draw_crocs(void)
{
    int i;
    if (feature_type != FT_CROC)
        return;
    for (i = 0; i < 3; i++)
        blit_sprite(46 + i * 16, 94, 4, 6,
                    croc_open ? spr_croc_open : spr_croc_closed, 0);
}

static void clear_box_bg(int x, int y, int w, int h)
{
    int px, py;
    for (py = y; py < y + h; py++)
        for (px = x; px < x + w; px++)
            plot(px, py, bg_color_at(px, py));
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static int hud_score, hud_lives, hud_time, hud_tre, hud_scr;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(2, 8, "TEMPO", COL_GREEN, 1);
        draw_text(62, 2, "VIDAS", COL_GREEN, 1);
        draw_text(62, 8, "TESOURO", COL_GREEN, 1);
        draw_text(102, 8, "TELA", COL_GREEN, 1);
        hud_score = hud_lives = hud_time = hud_tre = hud_scr = -1;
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
        draw_num(28, 8, time_sec / 60, 2, COL_YELLOW);
        draw_text(36, 8, ":", COL_YELLOW, 1);
        draw_num(40, 8, time_sec % 60, 2, COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(86, 1, 20, 6, COL_BLUE);
        for (i = 0; i < lives && i < 3; i++) {
            rect_fast(86 + i * 6, 2, 4, 2, COL_YELLOW);
            rect_fast(86 + i * 6, 4, 4, 2, COL_GREEN);
        }
    }
    if (treasures_found != hud_tre) {
        hud_tre = treasures_found;
        rect_fast(92, 8, 12, 5, COL_BLUE);
        draw_num(92, 8, treasures_found, 2, COL_YELLOW);
    }
    if (screen_no != hud_scr) {
        hud_scr = screen_no;
        rect_fast(118, 8, 8, 5, COL_BLUE);
        draw_num(118, 8, screen_no + 1, 2, COL_YELLOW);
    }
}

/* cena inteira: so na troca de tela (transicao) */
static void draw_scene(void)
{
    int x, y, i, dy;
    draw_hud(1);
    rect_fast(0, HUD_H, 128, SURF_FEET - HUD_H, COL_BLUE);  /* ceu */
    for (i = 0; i < 4; i++) {                              /* arvores */
        int cx = trees_cx[i];
        rect_fast(cx - 2, 40, 4, SURF_FEET - 40, COL_RED);
        for (dy = -14; dy <= 14; dy++) {
            int hw = canopy_hw[dy + 14];
            rect_fast(cx - hw, 32 + dy, hw * 2 + 1, 1, COL_GREEN);
        }
    }
    for (x = 0; x < 128; x += 16)                           /* arbustos */
        if (pit_x0 < 0 || x + 12 <= pit_x0 || x >= pit_x1)
            rect_fast(x, 92, 12, 8, COL_GREEN);
    rect_fast(0, SURF_FEET, 128, 4, COL_GREEN);              /* grama */
    rect_fast(0, 104, 128, 14, COL_YELLOW);                 /* terra */
    rect_fast(0, 118, 128, 14, COL_RED);                    /* divisoria */
    rect_fast(0, 132, 128, TUN_FEET - 132, COL_BLUE);       /* tunel */
    for (y = 119; y < 132; y += 8)          /* fiadas da divisoria */
        rect_fast(0, y, 128, 1, COL_BLUE);
    for (y = 144; y < TUN_FEET; y += 16)    /* fiadas do tunel */
        rect_fast(0, y, 128, 1, COL_GREEN);
    rect_fast(0, TUN_FEET, 128, 192 - TUN_FEET, COL_RED);
    if (pit_x0 >= 0) {                                      /* poco */
        unsigned char base = feature_type == FT_SAND ? COL_YELLOW :
                             feature_type == FT_CROC ||
                             feature_type == FT_HOLE ? COL_BLUE
                                                     : COL_RED;
        rect_fast(pit_x0, SURF_FEET, pit_x1 - pit_x0, 32, base);
        rect_fast(pit_x0 - 2, SURF_FEET - 2, 2, 2, COL_GREEN);
        rect_fast(pit_x1, SURF_FEET - 2, 2, 2, COL_GREEN);
    }
    if (wall_x >= 0) {                                      /* parede */
        rect_fast(wall_x, 132, 8, TUN_FEET - 132, COL_RED);
        for (y = 136; y < TUN_FEET; y += 8)
            rect_fast(wall_x, y, 8, 1, COL_BLUE);
    }
    /* abertura + escada */
    rect_fast(ladder_x, 118, 8, 14, COL_BLUE);
    rect_fast(ladder_x, SURF_FEET, 1, TUN_FEET - SURF_FEET, COL_YELLOW);
    rect_fast(ladder_x + 7, SURF_FEET, 1, TUN_FEET - SURF_FEET,
              COL_YELLOW);
    for (y = SURF_FEET; y < TUN_FEET; y += 6)
        rect_fast(ladder_x, y, 8, 1, COL_YELLOW);
    draw_treasure();
    draw_crocs();
    drawn_screen = screen_no;
}

/* ---------------- entidades: apagar / desenhar ------------------- */
static void vine_bottom(int *bx, int *by)
{
    int off = vine_off[vine_phase & 63];
    *bx = 64 + off;
    *by = 70 - (off < 0 ? -off : off) / 4;
}

static void draw_vine_line(int bx, int by, int erase)
{
    int i, xfp, yfp, sx, sy, x, y;
    xfp = 64 << 4;
    yfp = 16 << 4;
    sx = ((bx - 64) << 4) / 54;
    sy = ((by - 16) << 4) / 54;
    for (i = 0; i <= 54; i++) {
        x = xfp >> 4;
        y = yfp >> 4;
        if (erase) {
            plot(x, y, bg_color_at(x, y));
            plot(x + 1, y, bg_color_at(x + 1, y));
        } else {
            plot(x, y, COL_GREEN);
            plot(x + 1, y, COL_YELLOW);
        }
        xfp += sx;
        yfp += sy;
    }
}

static void erase_entities(void)
{
    int slot;
    if (vine_drawn)
        draw_vine_line(vine_prev_bx, vine_prev_by, 1);
    vine_drawn = 0;
    for (slot = NSAVE - 1; slot >= 0; slot--)
        restore_under(slot);
    if (feature_type == FT_CROC)        /* agua limpa p/ redesenhar */
        rect_fast(pit_x0, 94, pit_x1 - pit_x0, 6, COL_BLUE);
}

static void draw_entities(void)
{
    int i, bx, by, hx;
    draw_crocs();
    if (feature_type == FT_SNAKE || feature_type == FT_FIRE) {
        save_under(0, hazard_x - 1, SURF_FEET - 8, 8);
        blit_sprite(hazard_x, SURF_FEET - 8, 3, 8,
                    feature_type == FT_SNAKE ? spr_snake : spr_fire1,
                    (frame_no >> 2) & 1);
    }
    for (i = 0; i < log_n; i++)
        if (log_x[i] >= 0 && log_x[i] <= 116) {
            save_under(1 + i, log_x[i] - 1, SURF_FEET - 6, 6);
            blit_sprite(log_x[i], SURF_FEET - 6, 3, 6, spr_log,
                        (log_x[i] >> 2) & 1);
        }
    if (scorp_on) {
        save_under(4, scorp_x - 1, TUN_FEET - 8, 8);
        blit_sprite(scorp_x, TUN_FEET - 8, 3, 8, spr_scorpion,
                    scorp_dir > 0);
    }
    if (feature_type == FT_VINE) {
        vine_bottom(&bx, &by);
        draw_vine_line(bx, by, 0);
        vine_prev_bx = bx; vine_prev_by = by; vine_drawn = 1;
    }
    if (invuln > 0 && ((frame_no >> 2) & 1) && hero_state != 3)
        return;                             /* piscada pos-dano */
    hx = hero_x < 1 ? 1 : hero_x > 117 ? 117 : hero_x;
    save_under(5, hx - 1, hero_y, 14);
    if (hero_state == 2)
        blit_sprite(hx - 1, hero_y, 3, HERO_H, spr_hero_run2,
                    (frame_no >> 3) & 1);
    else if (!grounded && hero_state != 3)
        blit_sprite(hx - 1, hero_y, 3, HERO_H, spr_hero_jump,
                    facing < 0);
    else if (run_anim)
        blit_sprite(hx - 1, hero_y, 3, HERO_H,
                    ((frame_no >> 2) & 1) ? spr_hero_run1
                                          : spr_hero_run2,
                    facing < 0);
    else
        blit_sprite(hx - 1, hero_y, 3, HERO_H, spr_hero_run2,
                    facing < 0);
}

static int boxes_overlap(int x1, int y1, int w1, int h1,
                         int x2, int y2, int w2, int h2)
{
    return x1 < x2 + w2 && x2 < x1 + w1 &&
           y1 < y2 + h2 && y2 < y1 + h1;
}

static void add_score(int points)
{
    if (points < 0 && (int)score < -points)
        score = 0;
    else
        score = (unsigned int)((int)score + points);
    if (score > 60000U)
        score = 60000U;
}

/* chao sob o centro do heroi na superficie: pes ou -1 (poco) */
static int surface_support(int cx)
{
    int i;
    if (pit_x0 >= 0 && cx >= pit_x0 && cx < pit_x1) {
        if (feature_type == FT_CROC && !croc_open) {
            for (i = 0; i < 3; i++)
                if (cx >= 46 + i * 16 && cx < 60 + i * 16)
                    return 94;          /* cabeca fechada do crocodilo */
        }
        return -1;
    }
    return SURF_FEET;
}

/* devolve: 0 normal, 1 morreu, 2 pegou ultimo tesouro */
static int update_hero(int input, int jump_edge)
{
    int cx = hero_x + HERO_W / 2;
    int feet = hero_y + HERO_H;
    run_anim = 0;

    if (hero_state == 3) {                      /* no cipo */
        int bx, by;
        vine_phase++;
        vine_bottom(&bx, &by);
        hero_x = bx - 5;
        hero_y = by - 2;
        facing = vine_off[(vine_phase + 1) & 63] >=
                 vine_off[vine_phase & 63] ? 1 : -1;
        if (jump_edge || (input & (MOVE_LEFT | MOVE_RIGHT))) {
            int vel = vine_off[(vine_phase + 2) & 63] -
                      vine_off[vine_phase & 63];
            hero_state = 0;
            vine_state = 0;
            invuln = 18;
            grounded = 0;
            hero_vy = -4;
            air_vx = vel > 1 ? 3 : vel < -1 ? -3 :
                     (input & MOVE_RIGHT) ? 3 : -3;
            if (input & MOVE_RIGHT) air_vx = 3;
            if (input & MOVE_LEFT) air_vx = -3;
            facing = air_vx > 0 ? 1 : -1;
            sfx_start(1);
        }
        return 0;
    }

    if (hero_state == 2) {                      /* na escada */
        if (input & MOVE_UP)
            hero_y -= 2;
        if (input & MOVE_DOWN)
            hero_y += 2;
        if (hero_y <= SURF_FEET - HERO_H) {
            hero_y = SURF_FEET - HERO_H;
            hero_state = 0; in_tunnel = 0; grounded = 1;
        } else if (hero_y >= TUN_FEET - HERO_H) {
            hero_y = TUN_FEET - HERO_H;
            hero_state = 1; in_tunnel = 1; grounded = 1;
        }
        return 0;
    }

    /* comecar a subir/descer a escada */
    if (grounded && cx > ladder_x - 3 && cx < ladder_x + 11) {
        if (!in_tunnel && (input & MOVE_DOWN)) {
            hero_state = 2; hero_x = ladder_x - 1;
            return 0;
        }
        if (in_tunnel && (input & MOVE_UP)) {
            hero_state = 2; hero_x = ladder_x - 1;
            return 0;
        }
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
        hero_x += vx;
        /* parede do tunel */
        if (in_tunnel && wall_x >= 0) {
            if (hero_x + HERO_W > wall_x && hero_x < wall_x &&
                vx > 0)
                hero_x = wall_x - HERO_W;
            if (hero_x < wall_x + 8 && hero_x + HERO_W > wall_x + 8 &&
                vx < 0)
                hero_x = wall_x + 8;
        }
    }
    cx = hero_x + HERO_W / 2;

    /* pulo */
    if (jump_edge && grounded) {
        grounded = 0;
        hero_vy = -6;
        air_vx = (input & MOVE_RIGHT) ? 2 :
                 (input & MOVE_LEFT) ? -2 : 0;
        jumps_count++;
        sfx_start(1);
    }

    /* gravidade / chao */
    if (!grounded) {
        hero_y += hero_vy;
        if ((frame_no & 1) == 0 && hero_vy < 5)
            hero_vy++;
        feet = hero_y + HERO_H;
        if (!in_tunnel) {
            int sup = surface_support(cx);
            if (hero_vy >= 0 && sup >= 0 && feet >= sup &&
                feet <= sup + 8) {
                hero_y = sup - HERO_H;
                grounded = 1; hero_vy = 0; air_vx = 0;
            } else if (feet > 118) {
                if (feature_type == FT_HOLE &&
                    cx >= pit_x0 && cx < pit_x1) {
                    in_tunnel = 1; hero_state = 1;   /* caiu no buraco */
                } else {
                    return 1;                        /* poco mortal */
                }
            }
            /* agarrar o cipo no ar */
            if (feature_type == FT_VINE && hero_state == 0 &&
                invuln <= 0) {
                int bx, by;
                vine_bottom(&bx, &by);
                if (hero_y > 34 && hero_y < 90 &&
                    cx > bx - 14 && cx < bx + 14 &&
                    feet > by - 14) {
                    hero_state = 3; vine_state = 1;
                    sfx_start(5);
                    return 0;
                }
            }
        } else if (feet >= TUN_FEET) {
            hero_y = TUN_FEET - HERO_H;
            grounded = 1; hero_vy = 0; air_vx = 0;
        }
    } else if (!in_tunnel) {
        int sup = surface_support(cx);
        if (sup < 0) {
            grounded = 0; hero_vy = 1; air_vx = 0;
            if (feature_type == FT_HOLE) {
                falls_count++;
                add_score(-100);        /* cair no buraco: -100 */
                sfx_start(3);
            }
        } else {
            hero_y = sup - HERO_H;
        }
    }

    /* bordas: superficie anda 1 tela, tunel anda 3 */
    if (hero_x < -4) {
        screen_no = (screen_no + WORLD -
                     (in_tunnel ? 3 : 1)) % WORLD;
        hero_x = 118;
        setup_screen();
        draw_scene();
        return 0;
    }
    if (hero_x > 122) {
        screen_no = (screen_no + (in_tunnel ? 3 : 1)) % WORLD;
        hero_x = 0;
        setup_screen();
        draw_scene();
        return 0;
    }

    /* tesouro */
    if (treasure_kind >= 0 && !in_tunnel &&
        boxes_overlap(hero_x, hero_y, HERO_W, HERO_H,
                      treasure_x, SURF_FEET - 10, 10, 10)) {
        add_score((treasure_kind + 2) * 1000);
        treasure_taken[screen_no >> 3] |=
            (unsigned char)(1 << (screen_no & 7));
        treasures_found++;
        treasure_kind = -1;
        clear_box_bg(treasure_x - 1, SURF_FEET - 10, 12, 10);
        sfx_start(2);
        if (treasures_found >= NTREASURE)
            return 2;
    }

    /* perigos */
    if (invuln <= 0) {
        int i;
        if (!in_tunnel &&
            (feature_type == FT_SNAKE || feature_type == FT_FIRE) &&
            boxes_overlap(hero_x + 1, hero_y + 4, HERO_W - 2,
                          HERO_H - 4, hazard_x + 1, SURF_FEET - 7,
                          10, 7))
            return 1;
        if (in_tunnel && scorp_on &&
            boxes_overlap(hero_x + 1, hero_y + 4, HERO_W - 2,
                          HERO_H - 4, scorp_x + 1, TUN_FEET - 7,
                          10, 7))
            return 1;
        if (!in_tunnel && feature_type == FT_CROC && croc_open &&
            grounded && hero_y + HERO_H == 94)
            return 1;                   /* boca abriu sob os pes */
        for (i = 0; i < log_n; i++)
            if (!in_tunnel && invuln <= 0 &&
                boxes_overlap(hero_x + 1, hero_y + 6, HERO_W - 2,
                              HERO_H - 6, log_x[i] + 1,
                              SURF_FEET - 6, 8, 6)) {
                add_score(-100);        /* tronco: -100 */
                invuln = 60;
                grounded = 0; hero_vy = -3;
                air_vx = facing > 0 ? -2 : 2;
                sfx_start(5);
                break;
            }
    }
    return 0;
}

static void update_world(void)
{
    int i;
    vine_phase++;
    croc_open = ((frame_no / 30) % 3) == 2;  /* 2s fechada, 1s aberta */
    for (i = 0; i < log_n; i++) {
        log_x[i]--;
        if (log_x[i] < -10)
            log_x[i] = 122 + i * 30;
    }
    if (scorp_on) {
        scorp_x += scorp_dir;
        if (scorp_x < 8) { scorp_x = 8; scorp_dir = 1; }
        if (scorp_x > 108) { scorp_x = 108; scorp_dir = -1; }
        if (wall_x >= 0 && scorp_x + 12 > wall_x &&
            scorp_x < wall_x && scorp_dir > 0)
            scorp_dir = -1;
        if (wall_x >= 0 && scorp_x < wall_x + 8 &&
            scorp_x + 12 > wall_x + 8 && scorp_dir < 0)
            scorp_dir = 1;
    }
}

static void death_animation(int sink)
{
    int i;
    sfx_start(sink ? 6 : 4);
    for (i = 0; i < 40; i++) {
        erase_entities();
        if (sink && hero_y < 118)
            hero_y++;
        draw_entities();
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

/* joga uma partida; devolve 1 = venceu (16 tesouros), 0 = fim */
static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    unsigned int sec_ticks = ticks;

    score = 2000;
    lives = 3;
    time_sec = 20 * 60;
    treasures_found = 0;
    jumps_count = 0;
    falls_count = 0;
    memset(treasure_taken, 0, sizeof(treasure_taken));
    screen_no = 0;
    hero_x = 16; hero_y = SURF_FEET - HERO_H;
    facing = 1; hero_vy = 0; air_vx = 0;
    grounded = 1; in_tunnel = 0; hero_state = 0; vine_state = 0;
    invuln = 0; vine_phase = 0;
    setup_screen();
    draw_scene();

    while (lives > 0 && time_sec > 0 && score > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;

        if (screen_no != drawn_screen) {  /* poke/transicao externa */
            setup_screen();
            draw_scene();
        }
        input = read_input();
        erase_entities();
        for (step = 0; step < dt && result == 0; step++) {
            int jump_edge = step == 0 &&
                ((input & (MOVE_UP | MOVE_FIRE)) &&
                 !(prev_input & (MOVE_UP | MOVE_FIRE)));
            result = update_hero(input, jump_edge);
            update_world();
            if (invuln > 0)
                invuln--;
        }
        prev_input = input;

        if (now - sec_ticks >= 368U) {          /* relogio real */
            sec_ticks += 368U;
            time_sec--;
        }
        if (result == 2) {                      /* venceu! */
            draw_entities();
            draw_hud(0);
            sfx_start(7);
            {
                int i;
                for (i = 0; i < 64; i++) {
                    sfx_tick(1);
                    frame_wait();
                    frame_no++;
                }
            }
            sound_off();
            return 1;
        }
        if (result == 1) {                      /* morreu */
            lives--;
            draw_hud(0);
            death_animation(hero_y + HERO_H > 104 && !in_tunnel);
            if (lives <= 0)
                return 0;
            hero_x = 8; hero_y = SURF_FEET - HERO_H;
            in_tunnel = 0; hero_state = 0; vine_state = 0;
            grounded = 1; hero_vy = 0; air_vx = 0;
            invuln = 90;
            setup_screen();
            draw_scene();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            sec_ticks = ticks - (368U - (now - sec_ticks) % 368U);
            continue;
        }
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    return 0;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    int i;
    screen_no = 6;                      /* tela do cipo como cenario */
    setup_screen();
    score = 2000; lives = 3; time_sec = 1200; treasures_found = 0;
    draw_scene();
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    draw_text_c(20, "PITFALL!", COL_RED, 3);
    draw_text_c(18, "PITFALL!", COL_YELLOW, 3);
    draw_text_c(38, "MC-1000", COL_YELLOW, 2);
    hero_x = 14; hero_y = SURF_FEET - HERO_H; facing = 1;
    grounded = 1; hero_state = 0; invuln = 0; run_anim = 1;
    draw_entities();
    rect_fast(0, 136, 128, 42, COL_BLUE);
    draw_text_c(140, "16 TESOUROS EM 20 MIN", COL_YELLOW, 1);
    draw_text_c(150, "O P CORRE  Q PULA  A DESCE", COL_GREEN, 1);
    draw_text_c(158, "TUNEL AVANCA 3 TELAS", COL_GREEN, 1);
    draw_text_c(168, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(30, 180, "RECORDE", COL_GREEN, 1);
        draw_num(62, 180, hi_score, 5, COL_YELLOW);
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
        if ((frame_no & 3) == 0) {      /* anima heroi/cipo/crocs */
            erase_entities();
            vine_phase += 2;
            croc_open = ((frame_no / 30) % 3) == 2;
            draw_entities();
        }
        if ((frame_no & 15) == 0) {
            rect_fast(8, 182, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(183, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(int won)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    if (won) {
        draw_text_c(64, "VITORIA!", COL_RED, 2);
        draw_text_c(62, "VITORIA!", COL_YELLOW, 2);
    } else {
        draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
        draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    }
    draw_text(30, 86, "PONTOS", COL_GREEN, 1);
    draw_num(58, 86, score, 5, COL_YELLOW);
    draw_text(30, 96, "TESOUROS", COL_GREEN, 1);
    draw_num(66, 96, treasures_found, 2, COL_YELLOW);
    draw_text(30, 106, "RECORDE", COL_GREEN, 1);
    draw_num(62, 106, hi_score, 5, COL_YELLOW);
    if (score >= hi_score && score > 2000)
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

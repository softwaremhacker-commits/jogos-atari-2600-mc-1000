/*
 * DONKEY KONG MC-1000 (conjunto MC 1000 Software)
 * ------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * da mecanica classica das duas telas do Donkey Kong do Atari
 * 2600: (1) vigas inclinadas com barris rolando e descendo
 * escadas, martelo temporario, pulo sobre barris e bonus por
 * tempo; (2) rebites e esteiras, com tortas e foguinhos, tirando
 * os 8 rebites para derrubar o gorila. Ciclo com dificuldade
 * crescente. Nenhum codigo, desenho ou som do cartucho original
 * (nem arte da Nintendo) foi copiado; codigo, sprites e sons sao
 * originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto (Pitfall!,
 * Beamrider etc., provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores):
 *    vigas vermelhas, escadas e barris amarelos, gorila e heroi
 *    precisam se distinguir de relance sobre o fundo azul; em
 *    2 cores barril, escada e viga virariam a mesma mancha. A
 *    largura de 128 ja comporta as 6 vigas e as escadas.
 *  - Desenho incremental: cena desenhada uma vez por tela; dentro
 *    da tela so as entidades que mudam sao apagadas (save-under)
 *    e redesenhadas.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe/pula,
 *    A desce, O/P lados, M/espaco pula). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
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

#define HUD_H       14
static int hr, hc, hinput;
static unsigned char hy1;
static char hbuf[7];
static const struct glyph *hg;
#define MAX_BARRELS 6
#define MAX_FIRES   4
#define MAX_PIES    4

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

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
    {'A', {2,5,7,5,5}}, {'B', {6,5,6,5,6}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'J', {1,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}},
    {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}},
    {0, {0,0,0,0,0}}
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    for (; *s; s++) {
        hg = font;
        while (hg->ch && hg->ch != *s) hg++;
        for (hr = 0; hr < 5; hr++)
            for (hc = 0; hc < 3; hc++)
                if (hg->rows[hr] & (4 >> hc)) {
                    if (scale == 1)
                        plot(x + hc, y + hr, c);
                    else
                        rect_fast(x + hc * scale, y + hr * scale,
                                  scale, scale, c);
                }
        x += 4 * scale;
    }
}

static int text_w(const char *s, int scale)
{
    hr = 0;
    while (s[hr]) hr++;
    return hr * 4 * scale - scale;
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((128 - text_w(s, scale)) / 2, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
{
    for (hr = digits - 1; hr >= 0; hr--) {
        hbuf[hr] = (char)('0' + value % 10);
        value /= 10;
    }
    hbuf[digits] = 0;
    draw_text(x, y, hbuf, c, 1);
}

static const unsigned char spr_hero_run1[] = { 0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0x0F,0x05,0xF0,0x50,0x0F,0x06,0xF0,0x50,0x03,0x01,0xC0,0x40,0x3F,0x00,0xFC,0x00,0xFF,0x40,0xFF,0x01,0xCF,0x40,0xF3,0x01,0x0F,0x0F,0xF0,0xF0,0x3C,0x3C,0x3C,0x3C,0x3C,0x3C,0x3C,0x3C,0xF0,0xF0,0x0F,0x0F }; /* 8x12 wb=2 */ /* 8x14 wb=2 */
static const unsigned char spr_hero_run2[] = { 0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0x0F,0x05,0xF0,0x50,0x0F,0x06,0xF0,0x50,0x03,0x01,0xC0,0x40,0x3F,0x00,0xFC,0x00,0xFF,0x40,0xFF,0x01,0xCF,0x40,0xF3,0x01,0x0F,0x0F,0xF0,0xF0,0x0F,0x0F,0xF0,0xF0,0x03,0x03,0xC0,0xC0,0x0C,0x0C,0x30,0x30 }; /* 8x12 wb=2 */ /* 8x14 wb=2 */
static const unsigned char spr_hero_jump[] = { 0xCF,0x4F,0xF3,0xF1,0xFF,0x7F,0xFF,0xFD,0x33,0x11,0xCC,0x44,0x0F,0x06,0xF0,0x50,0x03,0x01,0xC0,0x40,0x3F,0x00,0xFC,0x00,0x0F,0x00,0xF0,0x00,0x0F,0x0F,0xF0,0xF0,0x3C,0x3C,0x3C,0x3C,0xF0,0xF0,0x0F,0x0F,0xC0,0xC0,0x03,0x03,0xF0,0xF0,0x0F,0x0F }; /* 8x12 wb=2 */ /* 8x14 wb=2 */
static const unsigned char spr_hero_climb[] = { 0xCF,0x4F,0xF3,0xF1,0xFF,0x7F,0xFC,0xFC,0x0F,0x05,0xF0,0x50,0x0F,0x06,0xF0,0x50,0xC3,0x41,0xC3,0x41,0x3F,0x00,0xFC,0x00,0x0F,0x00,0xF0,0x00,0x0F,0x0F,0xF0,0xF0,0x3C,0x3C,0x3C,0x3C,0x30,0x30,0x0C,0x0C,0xF0,0xF0,0x0F,0x0F,0x00,0x00,0x00,0x00 }; /* 8x12 wb=2 */ /* 8x14 wb=2 */
static const unsigned char spr_barrel1[] = { 0x3F,0x15,0xFC,0x54,0xFF,0x7F,0xFF,0xFD,0xFF,0x75,0xFF,0x5D,0xFF,0x77,0xFF,0xDD,0xFF,0x77,0xFF,0xDD,0xFF,0x75,0xFF,0x5D,0xFF,0x7F,0xFF,0xFD,0x3F,0x15,0xFC,0x54 }; /* 8x8 wb=2 */
static const unsigned char spr_barrel2[] = { 0x3F,0x15,0xFC,0x54,0xFF,0x7D,0xFF,0x7D,0xFF,0x77,0xFF,0xDD,0xFF,0x75,0xFF,0x5D,0xFF,0x75,0xFF,0x5D,0xFF,0x77,0xFF,0xDD,0xFF,0x7D,0xFF,0x7D,0x3F,0x15,0xFC,0x54 }; /* 8x8 wb=2 */
static const unsigned char spr_fire1[] = { 0x03,0x03,0xC0,0xC0,0x0F,0x0D,0xF0,0x70,0x3F,0x37,0xFC,0xDC,0xFF,0xDD,0xFF,0x77,0x0F,0x0F,0xF0,0xF0,0x0F,0x0F,0xF0,0xF0,0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0x0C,0x0C,0x30,0x30,0x3C,0x3C,0x3C,0x3C }; /* 8x10 wb=2 */
static const unsigned char spr_fire2[] = { 0x0C,0x0C,0x30,0x30,0x3F,0x35,0xF0,0xF0,0xFF,0xDF,0xFC,0x7C,0xFF,0xDD,0xFC,0x74,0x0F,0x0F,0xF0,0xF0,0x0F,0x0F,0xF0,0xF0,0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0x03,0x03,0xC0,0xC0,0x0C,0x0C,0x30,0x30 }; /* 8x10 wb=2 */
static const unsigned char spr_pie[] = { 0x3F,0x00,0xFC,0x00,0xFF,0x15,0xFF,0x54,0xFF,0x1D,0xFF,0x74,0xFF,0x15,0xFF,0x54,0x3F,0x00,0xFC,0x00,0x0F,0x00,0xF0,0x00 }; /* 8x6 wb=2 */
static const unsigned char spr_lady[] = { 0x0F,0x05,0xF0,0x50,0x3F,0x15,0xFC,0x54,0x0F,0x06,0xF0,0x50,0x03,0x01,0xC0,0x40,0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0xFF,0x7F,0xFF,0xFD,0x3F,0x3F,0xFC,0xFC,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xF3,0xF3,0xCF,0xCF,0xC3,0xC3,0xC3,0xC3 }; /* 8x12 wb=2 */ /* 8x14 wb=2 */
static const unsigned char spr_ape[] = { 0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0xFF,0xF5,0xFF,0x55,0xFF,0x5F,0xFF,0xD6,0xFF,0x55,0xFF,0x97,0xFF,0xD5,0xFF,0x55,0xFF,0x57,0x3F,0x3D,0xFF,0xFF,0xFC,0x7C,0x0F,0x0D,0xFF,0x55,0xF0,0x70,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0xFF,0xFD,0xFF,0x55,0xFF,0x7F,0xF3,0xF1,0xFF,0x55,0xCF,0x4F,0xF3,0xF3,0xFF,0xFF,0xCF,0xCF,0x33,0x33,0xC3,0xC3,0xCC,0xCC,0x03,0x03,0xC3,0xC3,0xC0,0xC0,0x0F,0x05,0xC3,0x41,0xF0,0x50 }; /* 12x14 wb=3 */ /* 16x16 wb=4 */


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


/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08 */
#define AY_MIXER 0x5C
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
    hinput = 0;
    hy1 = scan_line(0xFD);
    if (hy1 & 0x02) hinput |= MOVE_UP;    /* joystick sobe ou I */
    if (hy1 & 0x04)                       /* Q = desce do joystick */
        hinput |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (hy1 & 0x01) hinput |= MOVE_DOWN;  /* A */
    if (hy1 & 0x08) hinput |= MOVE_LEFT;  /* joystick esq ou Y */
    if (hy1 & 0x10) hinput |= MOVE_RIGHT; /* joystick dir ou 1 */
    input_fire_joy = (hy1 & 0x20) != 0;  /* fogo ou 9 */
    if (scan_line(0x7F) & 0x02) hinput |= MOVE_LEFT;   /* O */
    if (scan_line(0xFE) & 0x04) hinput |= MOVE_RIGHT;  /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||       /* M */
                     (scan_line(0xEF) & 0x08);         /* espaco */
    if (input_fire_joy || input_fire_key)
        hinput |= MOVE_FIRE;
    return hinput;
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
    hinput = 0;
    next_frame += 12;                   /* ~30 fps */
    if ((int)(ticks - next_frame) > 12)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0) {
        if (++hinput > 20000) {
            next_frame = ticks;
            break;
        }
    }
}

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: esmagar/morte.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. */
static int sfx_frames;
static int sfx_kind; /*1 pulo 2 pontos 3 esmaga 4 morte 5 martelo
                        6 tela limpa 7 rebite 8 passo*/
static const unsigned char sfx_dur[9] =
    {0,10,14,12,44,30,64,10,4};
static const int sfx_base[9] =
    {0,220,150,500,90,220,255,340,900};
static const signed char sfx_step[9] =
    {0,-16,-6,0,12,-4,-3,-40,0};

static void ay_write(unsigned char reg, unsigned char val)
{
    z80_outp(0x20, reg);
    z80_outp(0x60, val);
}

static void ay_tone(int period, int vol)
{
    ay_write(0, (unsigned char)period);
    ay_write(1, (unsigned char)((period >> 8) & 0x0F));
    ay_write(8, (unsigned char)vol);
}

static void ay_noise(int vol)
{
    ay_write(6, 8);
    ay_write(10, (unsigned char)vol);
}

static void sound_off(void)
{
    ay_tone(0, 0);
    ay_noise(0);
    sfx_frames = 0;
}

static void ay_init(void)
{
    ay_write(7, AY_MIXER);
    ay_write(9, 0);
    sound_off();
}

static void sfx_start(int kind)
{
    if (kind == 8 && sfx_frames > 0)
        return;                         /* passo nao corta efeito */
    sfx_kind = kind;
    sfx_frames = sfx_dur[kind];
}

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        sound_off();
    } else if (sfx_kind == 3) {
        ay_noise(13);                           /* esmaga */
    } else {
        ay_tone(sfx_base[sfx_kind] +
                sfx_step[sfx_kind] *
                (sfx_dur[sfx_kind] - sfx_frames),
                sfx_kind == 8 ? 5 : 11);
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int hero_x, hero_y;             /* hero_y = pes */
int hero_girder;
int hero_state;                 /* 0 chao 1 escada 2 ar */
int stage_screen;               /* 0 vigas 1 rebites/esteiras */
int level;
int lives;
unsigned int score;
int bonus;
int rivets_left;
int hammer_time;
int jumps_count;
int barrels_active;
int barrels_smashed;
int screens_cleared;

static unsigned int hi_score;
static signed char facing;
static int hero_y8, hero_vy8, air_vx, fall_from_y;
static signed char climb_ladder, invuln, extra_life_given;
static int frame_no, drawn_stage, run_anim;
static unsigned int rng_state;
static int gi, gx, gy;          /* rascunho global (codigo menor) */
static int gcx, ghx, ghy, gprev, ginput, gdt, gstep, gresult;
static int gprev_input, gbonus_frames, gcount, gwant, gspeed;
static unsigned int glast_ticks;
static signed char ghh, gr, gdir, gj, glad;
static int gtop, gbot, gbx, grr, gslot, ganim;
static const unsigned char *gspr, *gsrc;
static unsigned char *gdst;

static unsigned int rnd(void)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    return rng_state & 0xFF;
}

/* ---------------- geometria das duas telas ----------------
 * Tela 0 (vigas): 6 vigas inclinadas, inclinacao alternada;
 * barril rola ladeira abaixo e cai na viga de baixo na ponta.
 * Plataforma da dama no topo (pes em 40).
 * Tela 1 (rebites): 4 vigas retas, as do meio sao esteiras
 * (sentidos opostos), 8 rebites (2 por viga), gorila no topo. */
static const unsigned char girder_y[2][6] = {
    {182,158,134,110,86,62}, {182,146,110,74,0,0}
};
static const signed char girder_dir[6] = {-1,1,-1,1,-1,1};
static const signed char slope_off[8] = {-2,-1,-1,0,0,1,1,2};
#define LADY_Y 40
#define APE_Y1 42
static signed char n_girders, n_ladders, lad_base;
#define N_GIRDERS n_girders
#define N_LADDERS n_ladders
#define LAD_BASE  lad_base

static int ground_y(int g, int x)
{
    if (stage_screen)
        return girder_y[1][g];
    return girder_y[0][g] + girder_dir[g] * slope_off[(x >> 4) & 7];
}

static int conv_dir(int g)
{
    if (!stage_screen || g < 1 || g > 2)
        return 0;
    return g == 1 ? 1 : -1;
}

/* escadas: x, viga de baixo, viga de cima (-1 = plataforma).
 * As 11 primeiras sao da tela 0 (a de indice 3 e quebrada),
 * as 6 seguintes da tela 1. */
struct ladder { unsigned char x; signed char low, high; };
static const struct ladder ladders[17] = {
    {104,0,1},{44,0,1},{20,1,2},{76,1,2},{104,2,3},{52,2,3},
    {16,3,4},{84,3,4},{96,4,5},{40,4,5},{84,5,-1},
    {104,0,1},{24,0,1},{20,1,2},{64,1,2},{104,2,3},{36,2,3}
};
#define LAD(i) (&ladders[LAD_BASE + (i)])

/* martelos da tela 0 e rebites da tela 1 */
static const unsigned char hammer_g[2] = {2, 4};
static const unsigned char hammer_x[2] = {60, 34};
static signed char hammer_taken[2];
static unsigned char rivet_on[8];

/* ---------------- perigos unificados ----------------
 * tipo 0 barril, 1 foguinho, 2 torta. Tela 0: ate 6 barris +
 * 1 foguinho; tela 1: ate 4 foguinhos + 4 tortas. */
#define MAX_HZ 7
static signed char hz_on[MAX_HZ], hz_type[MAX_HZ], hz_g[MAX_HZ],
                   hz_state[MAX_HZ], hz_dir[MAX_HZ],
                   hz_scored[MAX_HZ], hz_acc[MAX_HZ], hz_to[MAX_HZ];
static int hz_x8[MAX_HZ], hz_y8[MAX_HZ], hz_vy[MAX_HZ];
#define HZ_X(i) (hz_x8[i] >> 3)
#define HZ_Y(i) (hz_y8[i] >> 3)
static int barrel_timer, fire_timer, pie_timer;

/* save-under: heroi (96 B) + 7 perigos (40 B cada) */
#define NSAVE 8
static unsigned char save_buf[376];
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_on[NSAVE];

static void save_under(int slot, int x, int y, int h)
{
    gbx = x >> 2;
    gdst = save_buf + (slot ? 96 + (slot - 1) * 40 : 0);
    if (gbx < 0) gbx = 0;
    if (gbx > 28) gbx = 28;
    save_bx[slot] = gbx;
    save_y[slot] = y;
    save_h[slot] = h;
    save_on[slot] = 1;
    gsrc = (const unsigned char *)(0x8000 + y * 32 + gbx);
    for (grr = 0; grr < h; grr++, gsrc += 32, gdst += 4) {
        gdst[0] = gsrc[0]; gdst[1] = gsrc[1];
        gdst[2] = gsrc[2]; gdst[3] = gsrc[3];
    }
}

static void restore_under(int slot)
{
    gsrc = save_buf + (slot ? 96 + (slot - 1) * 40 : 0);
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    gdst = (unsigned char *)(0x8000 + save_y[slot] * 32 +
                             save_bx[slot]);
    for (grr = 0; grr < save_h[slot]; grr++, gdst += 32, gsrc += 4) {
        gdst[0] = gsrc[0]; gdst[1] = gsrc[1];
        gdst[2] = gsrc[2]; gdst[3] = gsrc[3];
    }
}

static void erase_entities(void)
{
    for (gslot = NSAVE - 1; gslot >= 0; gslot--)
        restore_under(gslot);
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
    score += points;
    if (score > 60000U)
        score = 60000U;
    if (!extra_life_given && score >= 10000U) {
        extra_life_given = 1;
        lives++;
        sfx_start(5);
    }
    mirror_score();
}

/* ---------------- desenho da cena (uma vez por tela) ------------- */
static int hud_last[5];
static void hud_num(int idx, int x, int val, int digits,
                    unsigned char c)
{
    if (hud_last[idx] == val)
        return;
    hud_last[idx] = val;
    rect_fast(x, 8, digits * 4, 5, COL_BLUE);
    draw_num(x, 8, (unsigned int)val, digits, c);
}

static void draw_hud(int force)
{
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        draw_text(2, 1, "PONTOS    BONUS   VIDAS NIV",
                  COL_GREEN, 1);
        for (gi = 0; gi < 5; gi++)
            hud_last[gi] = -1;
    }
    hud_num(0, 2, (int)score, 6, COL_YELLOW);
    hud_num(1, 46, bonus, 4, bonus <= 500 ? COL_RED : COL_YELLOW);
    hud_num(2, 84, lives, 1, COL_YELLOW);
    hud_num(3, 110, level, 2, COL_YELLOW);
    if (stage_screen && hud_last[4] != rivets_left) {
        draw_text(96, 8, "R", COL_GREEN, 1);
        hud_last[4] = -1;
        hud_num(4, 101, rivets_left, 1, COL_YELLOW);
    }
}

static void draw_girder(int g)
{
    gy = girder_y[stage_screen][g];
    gdir = conv_dir(g);
    if (gdir) {
        /* esteira: faixa verde com roletes e setas */
        rect_fast(4, gy, 112, 4, COL_GREEN);
        for (gx = 8; gx < 116; gx += 12)
            rect_fast(gx, gy + 1, 2, 2, COL_YELLOW);
        for (gx = 12; gx < 112; gx += 24) {
            plot(gx, gy - 1, COL_YELLOW);
            plot(gx + gdir, gy - 2, COL_YELLOW);
            plot(gx + 2 * gdir, gy - 1, COL_YELLOW);
        }
        return;
    }
    for (gx = 4; gx < 116; gx += 2) {
        gy = ground_y(g, gx);
        rect_fast(gx, gy, 2, 4, COL_RED);
        if ((gx & 15) == 4)
            plot(gx, gy + 1, COL_YELLOW);
    }
}

static void draw_hammer(int x, int y)
{
    rect_fast(x + 3, y - 10, 2, 10, COL_YELLOW);
    rect_fast(x, y - 13, 8, 4, COL_GREEN);
    rect_fast(x, y - 13, 8, 1, COL_YELLOW);
}

static void draw_scene(void)
{
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_hud(1);
    for (gi = 0; gi < N_GIRDERS; gi++)
        draw_girder(gi);
    for (gi = 0; gi < N_LADDERS; gi++) {
        const struct ladder *l = LAD(gi);
        gtop = l->high < 0 ? LADY_Y : ground_y(l->high, l->x);
        gbot = ground_y(l->low, l->x);
        for (gy = gtop; gy < gbot; gy++) {
            if (!stage_screen && gi == 3 &&
                gy > gtop + 6 && gy < gbot - 6)
                continue;               /* escada quebrada */
            plot(l->x, gy, COL_YELLOW);
            plot(l->x + 5, gy, COL_YELLOW);
            if ((gy & 3) == 0)
                rect_fast(l->x, gy, 6, 1, COL_YELLOW);
        }
    }
    if (!stage_screen) {
        rect_fast(52, LADY_Y, 44, 4, COL_RED);
        blit_sprite(70, LADY_Y - 12, 2, 12, spr_lady, 0);
        draw_text(62, LADY_Y - 22, "SOCORRO", COL_YELLOW, 1);
        plot(85, LADY_Y - 17, COL_RED);     /* coracao */
        blit_sprite(6, ground_y(5, 14) - 14, 3, 14, spr_ape, 0);
        gy = ground_y(0, 8);
        rect_fast(2, gy - 12, 11, 12, COL_GREEN);  /* tambor */
        rect_fast(2, gy - 12, 11, 2, COL_YELLOW);
        plot(7, gy - 15, COL_RED);                 /* chama */
        plot(6, gy - 14, COL_YELLOW);
        plot(8, gy - 14, COL_YELLOW);
        for (gi = 0; gi < 2; gi++) {
            if (!hammer_taken[gi])
                draw_hammer(hammer_x[gi],
                            ground_y(hammer_g[gi], hammer_x[gi]));
        }
    } else {
        rect_fast(40, APE_Y1, 48, 4, COL_RED);
        blit_sprite(44, APE_Y1 - 14, 3, 14, spr_ape, 0);
        blit_sprite(72, APE_Y1 - 12, 2, 12, spr_lady, 0);
        draw_text(64, APE_Y1 - 22, "SOCORRO", COL_YELLOW, 1);
        for (gi = 0; gi < 8; gi++) {
            if (rivet_on[gi]) {
                gx = (gi & 1) ? 90 : 30;
                gy = girder_y[1][gi >> 1];
                rect_fast(gx - 2, gy - 2, 5, 2, COL_YELLOW);
                plot(gx, gy - 3, COL_YELLOW);
            }
        }
    }
    drawn_stage = stage_screen;
}

/* braco do gorila jogando barril (tela 0), fundo azul */
static void draw_ape_arm(void)
{
    if (stage_screen)
        return;
    gy = ground_y(5, 14);
    rect_fast(20, gy - 18, 10, 12, COL_BLUE);
    if (barrel_timer < 18)
        blit_sprite(24, gy - 24, 2, 8, spr_barrel1, 0);
    rect_fast(20, barrel_timer < 18 ? gy - 16 : gy - 10,
              barrel_timer < 18 ? 8 : 3, 3, COL_RED);
}

static const unsigned char *hz_spr[3] = {
    spr_barrel1, spr_fire1, spr_pie
};
static const unsigned char hz_h[3] = {8, 10, 6};

static void draw_entities(void)
{
    draw_ape_arm();
    for (gi = 0; gi < MAX_HZ; gi++) {
        if (!hz_on[gi])
            continue;
        gspr = hz_spr[hz_type[gi]];
        ghh = hz_h[hz_type[gi]];
        save_under(1 + gi, HZ_X(gi), HZ_Y(gi) - ghh, ghh);
        blit_sprite(HZ_X(gi), HZ_Y(gi) - ghh, 2, ghh, gspr,
                    hz_type[gi] == 2 ? 0 :
                    ((frame_no >> 2) + gi) & 1);
    }
    if (hammer_time > 0)
        save_under(0, facing > 0 ? hero_x - 4 : hero_x - 8,
                   hero_y - 24, 24);
    else
        save_under(0, hero_x - 4, hero_y - 16, 16);
    if (invuln > 0 && (frame_no & 4))
        return;                         /* pisca */
    gspr = hero_state == 1 ? spr_hero_climb :
          hero_state == 2 ? spr_hero_jump :
          (run_anim >> 2) & 1 ? spr_hero_run2 : spr_hero_run1;
    blit_sprite(hero_x, hero_y - 12, 2, 12, gspr, facing < 0);
    if (hammer_time > 0) {
        if ((frame_no >> 3) & 1)        /* martelo a frente */
            draw_hammer(facing > 0 ? hero_x + 3 : hero_x - 8,
                        hero_y);
        else                            /* sobre a cabeca */
            draw_hammer(hero_x, hero_y - 11);
    }
}

/* ---------------- preparacao de tela/tentativa ------------------- */
static void setup_attempt(void)
{
    n_girders = stage_screen ? 4 : 6;
    n_ladders = stage_screen ? 6 : 11;
    lad_base = stage_screen ? 11 : 0;
    for (gi = 0; gi < MAX_HZ; gi++)
        hz_on[gi] = 0;
    for (gi = 0; gi < 8; gi++)
        rivet_on[gi] = 1;
    barrels_active = 0;
    barrel_timer = 50;
    pie_timer = 120;
    fire_timer = stage_screen ? 90 : 700;
    hammer_time = 0;
    hammer_taken[0] = hammer_taken[1] = 0;
    rivets_left = 8;
    bonus = 3000 + (level - 1) * 500;
    if (bonus > 5000) bonus = 5000;
    hero_x = 18;
    hero_girder = 0;
    hero_state = 0;
    hero_y = ground_y(0, 22);
    hero_y8 = hero_y << 3;
    hero_vy8 = 0;
    facing = 1;
    climb_ladder = -1;
    invuln = 60;
}

static int find_ladder(int up)
{
    if (hammer_time > 0)
        return -1;                  /* com martelo nao sobe */
    for (gi = 0; gi < N_LADDERS; gi++) {
        const struct ladder *l = LAD(gi);
        if (!stage_screen && gi == 3)
            continue;               /* escada quebrada */
        if (hero_x + 4 < l->x - 1 || hero_x + 4 > l->x + 7)
            continue;
        if (up && l->low == hero_girder)
            return gi;
        if (!up && l->high == hero_girder)
            return gi;
    }
    return -1;
}

/* devolve 0 ok, 1 morreu, 2 limpou a tela */
/* devolve 0 ok, 1 morreu, 2 limpou a tela */
static int update_hero(int input, int jump_edge)
{
    gcx = hero_x + 4;
    if (hero_state == 1) {                  /* escada */
        const struct ladder *l = LAD(climb_ladder);
        if (input & MOVE_UP) hero_y8 -= 8;
        if (input & MOVE_DOWN) hero_y8 += 8;
        hero_y = hero_y8 >> 3;
        run_anim++;
        if (hero_y <= (l->high < 0 ? LADY_Y
                              : ground_y(l->high, l->x))) {
            if (l->high < 0)
                return 2;                   /* chegou a dama */
            hero_girder = l->high;
            hero_state = 0;
            hero_y = ground_y(hero_girder, gcx);
            hero_y8 = hero_y << 3;
        } else if (hero_y >= ground_y(l->low, l->x)) {
            hero_girder = l->low;
            hero_state = 0;
            hero_y = ground_y(hero_girder, gcx);
            hero_y8 = hero_y << 3;
        }
        return 0;
    }
    if (hero_state == 2) {                  /* ar */
        hero_x += air_vx;
        if (hero_x < 2) hero_x = 2;
        if (hero_x > 118) hero_x = 118;
        hero_vy8 += 3;                      /* gravidade */
        if (hero_vy8 > 40) hero_vy8 = 40;
        hero_y8 += hero_vy8;
        hero_y = hero_y8 >> 3;
        gcx = hero_x + 4;
        if (hero_vy8 > 0) {
            for (gj = N_GIRDERS - 1; gj >= 0; gj--) {
                gy = ground_y(gj, gcx);
                if (hero_y >= gy && hero_y - gy <= 6 &&
                    fall_from_y <= gy + 2) {
                    hero_girder = gj;
                    hero_y = gy;
                    hero_y8 = gy << 3;
                    hero_state = 0;
                    return gy - fall_from_y > 30;  /* queda alta */
                }
            }
            if (hero_y > 190)
                return 1;
        }
        return 0;
    }
    /* chao */
    glad = find_ladder(1);
    if ((input & MOVE_UP) && glad >= 0) {
        climb_ladder = glad;
        hero_x = LAD(glad)->x - 1;
        hero_state = 1;
        return 0;
    }
    glad = find_ladder(0);
    if ((input & MOVE_DOWN) && glad >= 0) {
        climb_ladder = glad;
        hero_x = LAD(glad)->x - 1;
        hero_state = 1;
        return 0;
    }
    if (jump_edge && hammer_time <= 0) {
        hero_state = 2;
        hero_vy8 = -30;
        fall_from_y = hero_y;
        air_vx = (input & MOVE_RIGHT) ? 1 :
                 (input & MOVE_LEFT) ? -1 : 0;
        if (air_vx) facing = air_vx;
        jumps_count++;
        sfx_start(1);
        return 0;
    }
    if (input & MOVE_LEFT) {
        hero_x--; facing = -1; run_anim++;
    } else if (input & MOVE_RIGHT) {
        hero_x++; facing = 1; run_anim++;
    }
    if ((input & (MOVE_LEFT | MOVE_RIGHT)) && (run_anim & 7) == 0)
        sfx_start(8);
    gdir = conv_dir(hero_girder);
    if (gdir && (frame_no & 1))
        hero_x += gdir;                     /* esteira empurra */
    if (hero_x < 2) hero_x = 2;
    if (hero_x > 118) hero_x = 118;
    gcx = hero_x + 4;
    hero_y = ground_y(hero_girder, gcx);
    hero_y8 = hero_y << 3;
    if (hero_girder > 0 && (gcx <= 4 || gcx >= 116)) {
        hero_state = 2;                     /* caiu da ponta */
        hero_vy8 = 0;
        air_vx = gcx <= 4 ? -1 : 1;
        fall_from_y = hero_y;
        return 0;
    }
    if (!stage_screen && hammer_time <= 0) {
        for (gi = 0; gi < 2; gi++) {
            if (!hammer_taken[gi] && hero_girder == hammer_g[gi] &&
                gcx >= hammer_x[gi] - 2 && gcx <= hammer_x[gi] + 10) {
                hammer_taken[gi] = 1;
                hammer_time = 260;
                rect_fast(hammer_x[gi], hero_y - 14, 8, 14,
                          COL_BLUE);
                sfx_start(5);
            }
        }
    }
    if (stage_screen) {
        gi = hero_girder * 2 + (gcx > 60 ? 1 : 0);
        gx = (gi & 1) ? 90 : 30;
        if (rivet_on[gi] && gcx >= gx - 4 && gcx <= gx + 4) {
            rivet_on[gi] = 0;
            rivets_left--;
            add_score(100);
            sfx_start(7);
            rect_fast(gx - 3, girder_y[1][hero_girder] - 3,
                      7, 3, COL_BLUE);
            rect_fast(gx - 2, girder_y[1][hero_girder],
                      5, 4, COL_BLUE);      /* buraco na viga */
            if (rivets_left <= 0)
                return 2;                   /* gorila cai */
        }
    }
    return 0;
}

/* ---------------- perigos: nascer, mover, colidir --------------- */
static void spawn_hazard(int type)
{
    gcount = 0;
    gwant = type == 1 ? (stage_screen ? 1 + level : (level >= 2))
                      : 3;
    if (gwant > 4) gwant = 4;
    for (gi = 0; gi < MAX_HZ; gi++)
        if (hz_on[gi] && hz_type[gi] == type)
            gcount++;
    if (type != 0 && gcount >= gwant)
        return;
    for (gi = 0; gi < MAX_HZ; gi++) {
        if (hz_on[gi])
            continue;
        hz_on[gi] = 1;
        hz_type[gi] = type;
        hz_state[gi] = 0;
        hz_scored[gi] = 0;
        hz_acc[gi] = 0;
        hz_vy[gi] = 0;
        hz_g[gi] = type == 0 ? 5 : 0;
        if (type == 0) {                    /* barril do gorila */
            hz_x8[gi] = 26 << 3;
            barrels_active++;
        } else if (type == 1) {             /* foguinho */
            hz_x8[gi] = (stage_screen ? (gcount & 1 ? 104 : 12)
                                     : 4) << 3;
            hz_dir[gi] = (gcount & 1) ? -1 : 1;
        } else {                            /* torta na esteira */
            hz_g[gi] = (rnd() & 1) ? 1 : 2;
            hz_x8[gi] = (conv_dir(hz_g[gi]) > 0 ? 6 : 108) << 3;
        }
        hz_y8[gi] = ground_y(hz_g[gi], HZ_X(gi) + 4) << 3;
        return;
    }
}

/* colisao de um perigo: 0 nada, 1 matou, 2 esmagado */
static int hazard_hit(int i, int hh, int prev)
{
    ghx = HZ_X(i); ghy = HZ_Y(i); gcx = ghx + 4;
    if (hammer_time > 0) {
        
        if ((frame_no >> 3) & 1) {
            gx = facing > 0 ? hero_x + 6 : hero_x - 12;
            gy = hero_y - 14;
        } else {
            gx = hero_x - 4;
            gy = hero_y - 26;
        }
        if (ghx + 8 > gx && ghx < gx + 14 &&
            ghy > gy && ghy - hh < gy + 14)
            return 2;
    }
    if (invuln <= 0 &&
        hero_x + 7 > ghx + 1 && ghx + 7 > hero_x + 1 &&
        hero_y > ghy - hh + 1 && ghy > hero_y - 12)
        return 1;
    if (hero_state == 2 && !hz_scored[i] &&
        ((prev < hero_x + 4 && gcx >= hero_x + 4) ||
         (prev > hero_x + 4 && gcx <= hero_x + 4)) &&
        hero_y <= ghy - hh + 4 && hero_y > ghy - hh - 14) {
        hz_scored[i] = 1;                   /* pulou por cima */
        add_score(100);
        sfx_start(2);
    }
    if (hero_state == 0 && (gcx - hero_x > 22 ||
                            hero_x - gcx > 14))
        hz_scored[i] = 0;
    return 0;
}

static int update_hazards(void)
{
    gspeed = 5 + level;
    if (gspeed > 10) gspeed = 10;
    if (!stage_screen && --barrel_timer <= 0) {
        spawn_hazard(0);
        barrel_timer = 150 - level * 14;
        if (barrel_timer < 72) barrel_timer = 72;
    }
    if (--fire_timer <= 0) {
        spawn_hazard(1);
        fire_timer = 240;
    }
    if (stage_screen && --pie_timer <= 0) {
        spawn_hazard(2);
        pie_timer = 170 - level * 12;
        if (pie_timer < 90) pie_timer = 90;
    }
    for (gi = 0; gi < MAX_HZ; gi++) {
        
        if (!hz_on[gi])
            continue;
        gprev = HZ_X(gi) + 4;
        if (hz_type[gi] == 0) {              /* barril */
            ghh = 8;
            if (hz_state[gi] == 0) {         /* rolando */
                gdir = girder_dir[hz_g[gi]];
                hz_x8[gi] += gdir * gspeed;
                gcx = HZ_X(gi) + 4;
                hz_y8[gi] = ground_y(hz_g[gi], gcx) << 3;
                if (hz_g[gi] > 0) {          /* desce escada? */
                    for (gj = 0; gj < N_LADDERS; gj++) {
                        const struct ladder *l = LAD(gj);
                        gx = l->x + 3;
                        if (l->high == hz_g[gi] &&
                            ((gprev < gx && gcx >= gx) ||
                             (gprev > gx && gcx <= gx))) {
                            if ((int)rnd() < 30 + level * 6) {
                                hz_state[gi] = 1;
                                hz_x8[gi] = (l->x - 1) << 3;
                            }
                            break;
                        }
                    }
                }
                if (hz_state[gi] == 0 &&
                    ((gdir > 0 && gcx > 114) ||
                     (gdir < 0 && gcx < 8))) {
                    if (hz_g[gi] == 0) {
                        hz_on[gi] = 0;       /* tambor de oleo */
                        barrels_active--;
                        sfx_start(3);
                        continue;
                    }
                    hz_state[gi] = 2;
                    hz_vy[gi] = 0;
                }
            } else {                        /* escada ou caindo */
                if (hz_state[gi] == 1)
                    hz_y8[gi] += 10;
                else {
                    hz_vy[gi] += 3;
                    hz_y8[gi] += hz_vy[gi];
                }
                if (HZ_Y(gi) >= ground_y(hz_g[gi] - 1, HZ_X(gi) + 4)) {
                    hz_g[gi]--;
                    hz_state[gi] = 0;
                    hz_scored[gi] = 0;
                    hz_y8[gi] = ground_y(hz_g[gi], HZ_X(gi) + 4) << 3;
                }
            }
        } else if (hz_type[gi] == 1) {       /* foguinho */
            ghh = 10;
            hz_acc[gi] += 2 + level;
            if (hz_acc[gi] >= 6) {
                hz_acc[gi] -= 6;
                if (hz_state[gi] == 1) {     /* escada */
                    gy = ground_y(hz_to[gi], HZ_X(gi) + 4) << 3;
                    if (hz_y8[gi] > gy) hz_y8[gi] -= 8;
                    else if (hz_y8[gi] < gy) hz_y8[gi] += 8;
                    if (hz_y8[gi] == gy) {
                        hz_g[gi] = hz_to[gi];
                        hz_state[gi] = 0;
                        hz_scored[gi] = 0;
                    }
                } else {
                    if (hz_g[gi] == hero_girder && hero_state != 1)
                        hz_dir[gi] = hero_x > HZ_X(gi) ? 1 : -1;
                    else if ((rnd() & 63) == 0)
                        hz_dir[gi] = -hz_dir[gi];
                    hz_x8[gi] += hz_dir[gi] << 3;
                    if (hz_x8[gi] < 32) {
                        hz_x8[gi] = 32; hz_dir[gi] = 1;
                    }
                    if (hz_x8[gi] > 880) {
                        hz_x8[gi] = 880; hz_dir[gi] = -1;
                    }
                    hz_y8[gi] = ground_y(hz_g[gi], HZ_X(gi) + 4) << 3;
                    for (gj = 0; gj < N_LADDERS; gj++) {
                        const struct ladder *l = LAD(gj);
                        if (l->high < 0 || HZ_X(gi) + 4 != l->x + 3)
                            continue;
                        if (((l->low == hz_g[gi] &&
                              hero_girder > hz_g[gi]) ||
                             (l->high == hz_g[gi] &&
                              hero_girder < hz_g[gi])) &&
                            (rnd() & 1)) {
                            hz_to[gi] = l->low == hz_g[gi]
                                       ? l->high : l->low;
                            hz_state[gi] = 1;
                            break;
                        }
                    }
                }
            }
        } else {                            /* torta */
            ghh = 6;
            if (hz_state[gi] == 0) {
                hz_x8[gi] += conv_dir(hz_g[gi]) << 2;
                hz_y8[gi] = girder_y[1][hz_g[gi]] << 3;
                if (HZ_X(gi) < 4 || HZ_X(gi) > 110) {
                    hz_state[gi] = 1;
                    hz_vy[gi] = 0;
                }
            } else {
                hz_vy[gi] += 3;
                hz_y8[gi] += hz_vy[gi];
                if (HZ_Y(gi) >= girder_y[1][hz_g[gi] - 1]) {
                    hz_on[gi] = 0;           /* espatifa embaixo */
                    continue;
                }
            }
        }
        gr = hazard_hit(gi, ghh, gprev);
        if (gr == 2) {
            hz_on[gi] = 0;
            if (hz_type[gi] == 0) {
                barrels_active--;
                barrels_smashed++;
            }
            if (hz_type[gi] == 1)
                fire_timer = 300;
            add_score(300);
            sfx_start(3);
        } else if (gr == 1) {
            return 1;
        }
    }
    return 0;
}

/* ---------------- partida ---------------- */
/* kind: 0 morte, 1 limpou vigas, 2 limpou rebites (gorila cai) */
static void animate(int kind)
{
    gcount = kind == 0 ? 44 : 38;
    sfx_start(kind == 0 ? 4 : 6);
    for (ganim = 0; ganim < gcount; ganim++) {
        erase_entities();
        if (kind == 0) {
            if ((ganim & 7) == 0)
                facing = -facing;
            invuln = 0;
        } else if (kind == 2) {
            rect_fast(40, APE_Y1 - 18, 26, 18, COL_BLUE);
            if (ganim < 30)
                blit_sprite(44, APE_Y1 + ganim * 2 - 14, 3, 14,
                            spr_ape, 0);
        }
        draw_entities();
        if (kind == 1 && (ganim & 4))
            plot(85, LADY_Y - 17, COL_YELLOW);
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static void play_game(void)
{
    gprev_input = 0xFFFF;
    gbonus_frames = 0;

    score = 0;
    lives = 3;
    level = 1;
    stage_screen = 0;
    jumps_count = 0;
    barrels_smashed = 0;
    screens_cleared = 0;
    extra_life_given = 0;
    rng_state = ticks | 1;
    glast_ticks = ticks;
    setup_attempt();
    draw_scene();
    mirror_score();

    while (lives > 0) {
        gresult = 0;
        gdt = (int)((ticks - glast_ticks) / 12U);
        glast_ticks = ticks;
        if (gdt < 1) gdt = 1;
        if (gdt > 3) gdt = 3;
        frame_no++;
        if (stage_screen != drawn_stage) {  /* transicao/poke */
            setup_attempt();
            draw_scene();
        }
        ginput = read_input();
        erase_entities();
        if (stage_screen && (frame_no & 3) == 0) {
            draw_girder(1);                 /* esteiras animadas */
            draw_girder(2);
        }
        for (gstep = 0; gstep < gdt && gresult == 0; gstep++) {
            gresult = update_hero(ginput, gstep == 0 &&
                ((ginput & (MOVE_UP | MOVE_FIRE)) &&
                 !(gprev_input & (MOVE_UP | MOVE_FIRE))));
            if (gresult == 0)
                gresult = update_hazards();
            if (hammer_time > 0) hammer_time--;
            if (invuln > 0) invuln--;
            if (++gbonus_frames >= 90) {     /* bonus cai 100/3 s */
                gbonus_frames = 0;
                bonus -= 100;
                if (bonus <= 0) {
                    bonus = 0;
                    gresult = 1;
                }
            }
        }
        gprev_input = ginput;
        if (gresult == 2) {                  /* limpou a tela */
            add_score(bonus);
            screens_cleared++;
            draw_entities();
            draw_hud(0);
            animate(stage_screen ? 2 : 1);
            if (stage_screen) {
                level++;
                stage_screen = 0;
            } else {
                stage_screen = 1;
            }
            setup_attempt();
            draw_scene();
            gprev_input = 0xFFFF;
            glast_ticks = ticks;
            gbonus_frames = 0;
            continue;
        }
        if (gresult == 1) {                  /* morreu */
            lives--;
            draw_hud(0);
            animate(0);
            if (lives <= 0)
                return;
            setup_attempt();
            draw_scene();
            gprev_input = 0xFFFF;
            glast_ticks = ticks;
            gbonus_frames = 0;
            continue;
        }
        draw_entities();
        draw_hud(0);
        sfx_tick(gdt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void wait_fire(int blink)
{
    gprev_input = 0xFFFF;
    for (;;) {
        ginput = read_input();
        if ((ginput & MOVE_FIRE) && !(gprev_input & MOVE_FIRE)) {
            if (blink)
                control_joystick_mode =
                    input_fire_joy && !input_fire_key;
            return;
        }
        gprev_input = ginput;
        frame_wait();
        frame_no++;
        if (blink && (frame_no & 15) == 0) {
            rect_fast(8, 140, 112, 7, COL_BLUE);
            if (frame_no & 16)
                draw_text_c(141, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void title_screen(void)
{
    stage_screen = 0;
    level = 1;
    score = 0;
    lives = 3;
    setup_attempt();
    invuln = 0;
    draw_scene();
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    rect_fast(14, 96, 100, 34, COL_BLUE);
    rect_fast(14, 96, 100, 2, COL_RED);
    draw_text_c(98, "DONKEY", COL_YELLOW, 3);
    draw_text_c(116, "KONG", COL_YELLOW, 2);
    rect_fast(0, 150, 128, 42, COL_BLUE);
    draw_entities();
    draw_text_c(164, "O P CORRE Q SOBE M PULA",
                COL_GREEN, 1);
    draw_text_c(176, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    draw_text(34, 186, "RECORDE", COL_GREEN, 1);
    draw_num(66, 186, hi_score, 6, COL_YELLOW);
    wait_fire(1);
}

static void game_over_screen(void)
{
    rect_fast(16, 58, 96, 76, COL_BLUE);
    draw_text_c(64, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(28, 88, "PONTOS", COL_GREEN, 1);
    draw_num(60, 88, score, 6, COL_YELLOW);
    draw_text(28, 98, "RECORDE", COL_GREEN, 1);
    draw_num(60, 98, hi_score, 6, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(120, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(128, "FOGO VOLTA", COL_GREEN, 1);
    wait_fire(0);
}

/* ---------------- modo de jogo e partida ---------------- */
static void gaming_mode_init(void)
{
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    static const unsigned char init_tab[] = {
        0x04,0x01, 0x05,0x01, 0x06,0x00, 0x20,0xC9,
        0x23,0x00, 0x24,0x00, 0x25,0xFF, 0x30,0xC9,
        0x39,0x00, 0x42,0x00, 0x4B,0x00, 0x5E,0x00
    };
    for (gi = 0; gi < 256; gi++)
        page[gi] = 0xFF;             /* musica/shape/etc. desligados */
    for (gi = 0; gi < 24; gi += 2)
        page[init_tab[gi]] = init_tab[gi + 1];
    *(volatile unsigned int *)(page + 0x09) = 0x010B;
    for (gi = 0; gi < 16; gi++)
        page[0x0B + gi] = 0;         /* MC_RECORD */
    for (gi = 0; gi < 4; gi++)
        page[0x1B + gi] = 0xFF;      /* MC_KEY0 */
    *(volatile unsigned int *)(page + 0x63) = 0x8000;
    *(volatile unsigned int *)(page + 0x65) = 0x8200;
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

/*
 * FRANKENSTEIN'S MONSTER MC-1000 (conjunto MC 1000 Software)
 * -----------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), da mecanica classica do Frankenstein's Monster do
 * Atari 2600 (Data Age): subir pelas plataformas do castelo
 * carregando pedras uma a uma do nivel inferior ate o topo,
 * para erguer a parede de pedra que sela o monstro, desviando
 * de morcegos, aranha, fantasma e do poco de acido, enquanto
 * o monstro se liberta aos poucos das correntes conforme o
 * tempo passa. Completar a parede vence a rodada; as rodadas
 * seguintes sao mais rapidas. Nenhum codigo, desenho ou som do
 * cartucho original foi copiado; codigo, sprites e sons sao
 * originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * (Donkey Kong, Mario Bros. etc., provados no MAME4droid do
 * Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de
 *    variaveis 0x0100-0x01FF reinicializada na partida, placar
 *    espelhado em MC_SCOREA/MC_SCOREB e IRQ da ROM NAO
 *    encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores):
 *    o monstro e o acido sao verdes, a parede e as escadas
 *    amarelas, as plataformas vermelhas e o fundo azul da
 *    noite do castelo; em 2 cores monstro, acido, parede e
 *    plataforma virariam a mesma mancha e o perigo nao se
 *    leria de relance. A largura de 128 ja comporta os 5
 *    andares, as escadas alternadas e a camara do monstro.
 *  - Desenho incremental: cena desenhada uma vez por rodada;
 *    dentro da rodada so as entidades que mudam sao apagadas
 *    (save-under) e redesenhadas; parede, monstro e barra de
 *    libertacao so redesenham quando mudam.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da
 *    matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o
 *    modo: fogo = joystick (Q desce); M/espaco = teclado
 *    (Q sobe/pula, A desce, O/P lados, M/espaco pula). Sem
 *    isso Q geraria sobe+desce e cancelaria.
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
static char hbuf[8];            /* placar de 6 digitos + NUL */
static const struct glyph *hg;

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
    {'V', {5,5,5,5,2}}, {'W', {5,5,5,7,5}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}},
    {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}},
    {'/', {1,1,2,4,4}}, {':', {0,2,0,2,0}},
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


/* ---------------- sprites originais ---------------- */
static const unsigned char spr_hero_run1[] = { 0x0F,0x05,0xF0,0x50,0x3F,0x3F,0xFC,0xFC,0x3F,0x15,0xFC,0x54,0x3F,0x19,0xFC,0x58,0x0F,0x05,0xF0,0x50,0x3F,0x3F,0xFC,0xFC,0xFF,0x7F,0xFF,0xFD,0x3F,0x30,0xFC,0x0C,0x0F,0x00,0xF0,0x00,0x3C,0x00,0x3C,0x00,0xF0,0x00,0x0F,0x00,0xF0,0xF0,0x0F,0x0F }; /* 8x12 wb=2 */
static const unsigned char spr_hero_run2[] = { 0x0F,0x05,0xF0,0x50,0x3F,0x3F,0xFC,0xFC,0x3F,0x15,0xFC,0x54,0x3F,0x19,0xFC,0x64,0x0F,0x05,0xF0,0x50,0x3F,0x3F,0xFC,0xFC,0x3F,0x3F,0xFC,0xFC,0xFF,0x70,0xFF,0x0D,0x0F,0x00,0xF0,0x00,0x03,0x00,0xC0,0x00,0x0C,0x00,0x30,0x00,0x3C,0x3C,0x3C,0x3C }; /* 8x12 wb=2 */
static const unsigned char spr_hero_jump[] = { 0xCF,0x45,0xF3,0x51,0xFF,0x7F,0xFF,0xFD,0x3F,0x15,0xFC,0x54,0x3F,0x19,0xFC,0x64,0x0F,0x05,0xF0,0x50,0x3F,0x3F,0xFC,0xFC,0x3F,0x3F,0xFC,0xFC,0x0F,0x00,0xF0,0x00,0x3F,0x00,0xFC,0x00,0xF0,0x00,0x0F,0x00,0xF0,0xF0,0x0F,0x0F,0x00,0x00,0x00,0x00 }; /* 8x12 wb=2 */
static const unsigned char spr_hero_climb[] = { 0xCF,0x45,0xF3,0x51,0xFF,0x7F,0xFF,0xFD,0x3F,0x15,0xFC,0x54,0x3F,0x15,0xFC,0x54,0x0F,0x05,0xF0,0x50,0x3F,0x3F,0xFC,0xFC,0xFF,0x7F,0xFF,0xFD,0x3F,0x30,0xFC,0x0C,0x0F,0x00,0xF0,0x00,0x3C,0x00,0x3C,0x00,0xF0,0x00,0x0F,0x00,0xF0,0xF0,0x0F,0x0F }; /* 8x12 wb=2 */
static const unsigned char spr_bat1[] = { 0xF0,0xF0,0x00,0x00,0x0F,0x0F,0xFC,0xFC,0x3C,0x00,0x3F,0x3F,0x3F,0x3F,0xFF,0x00,0xFC,0xFC,0x0F,0x0C,0xFF,0xFF,0xF0,0x30,0x00,0x00,0xFF,0x00,0x00,0x00,0x00,0x00,0xC3,0xC3,0x00,0x00 }; /* 12x6 wb=3 */
static const unsigned char spr_bat2[] = { 0x00,0x00,0xFF,0x00,0x00,0x00,0x03,0x00,0xFF,0x00,0xC0,0x00,0xFF,0xFC,0xFF,0xFF,0xFF,0x3F,0xFC,0xFC,0xFF,0xFF,0x3F,0x3F,0x30,0x30,0x3C,0x00,0x0C,0x0C,0x00,0x00,0x3C,0x3C,0x00,0x00 }; /* 12x6 wb=3 */
static const unsigned char spr_spider[] = { 0xC3,0xC3,0xC3,0xC3,0x3F,0x3D,0xFC,0x7C,0x0F,0x0D,0xF0,0x70,0xFF,0xD5,0xFF,0x57,0x3F,0x37,0xFC,0xDC,0xCF,0xC5,0xF3,0x53,0x30,0x30,0x0C,0x0C,0xC0,0xC0,0x03,0x03 }; /* 8x8 wb=2 */
static const unsigned char spr_ghost1[] = { 0x0F,0x05,0xF0,0x50,0x3F,0x15,0xFC,0x54,0xFF,0x59,0xFF,0x65,0xFF,0x55,0xFF,0x55,0xFF,0x56,0xFF,0x95,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xCF,0x45,0x3C,0x14 }; /* 8x10 wb=2 */
static const unsigned char spr_ghost2[] = { 0x0F,0x05,0xF0,0x50,0x3F,0x15,0xFC,0x54,0xFF,0x59,0xFF,0x65,0xFF,0x55,0xFF,0x55,0xFF,0x56,0xFF,0x95,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x3C,0x14,0xF3,0x51 }; /* 8x10 wb=2 */
static const unsigned char spr_monster[] = { 0x00,0x00,0xFF,0x00,0xFF,0x00,0x00,0x00,0x03,0x00,0xFF,0x00,0xFF,0x00,0xC0,0x00,0xF3,0x50,0xFF,0x00,0xFF,0x00,0xCF,0x05,0x03,0x00,0xFF,0x00,0xFF,0x00,0xC0,0x00,0x03,0x00,0xFF,0xF0,0xFF,0x03,0xC0,0xC0,0x03,0x00,0xFF,0x00,0xFF,0x00,0xC0,0x00,0x03,0x00,0xFF,0x05,0xFF,0x50,0xC0,0x00,0x00,0x00,0xFF,0x00,0xFF,0x00,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0xFF,0xFF,0xF0,0xF0,0x3F,0x0F,0xFF,0xFF,0xFF,0xFF,0xFC,0xF0,0x3F,0x0F,0xFF,0x55,0xFF,0x55,0xFC,0xF0,0x3F,0x0F,0xFF,0x75,0xFF,0x5D,0xFC,0xF0,0x3F,0x03,0xFF,0xD5,0xFF,0x57,0xFC,0xC0,0x0F,0x0F,0xFF,0xFF,0xFF,0xFF,0xF0,0xF0,0x03,0x02,0xFC,0xA8,0x3F,0x2A,0xC0,0x80,0x03,0x02,0xFC,0xA8,0x3F,0x2A,0xC0,0x80,0x0F,0x0F,0xF0,0xF0,0x0F,0x0F,0xF0,0xF0,0x0F,0x0F,0xF0,0xF0,0x0F,0x0F,0xF0,0xF0 }; /* 16x18 wb=4 */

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
static int sfx_kind; /*1 pulo 2 pegar pedra 3 pedra na parede 4 morte
                        5 alerta/vida extra 6 rodada vencida 8 passo*/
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
int hero_floor;                 /* 0 = nivel inferior .. 4 = topo */
int hero_state;                 /* 0 chao 1 escada 2 ar */
int level;
int lives;
unsigned int score;
int carrying;                   /* 1 = carregando uma pedra */
int stones_placed;              /* pedras na parede (0..6) */
int monster_frames;             /* tempo decorrido da rodada */
int monster_total;              /* tempo ate o monstro se soltar */
int monster_percent;            /* 0..100 de libertacao */
int enemies_active;
int bat_x, ghost_x;
int jumps_count;
int rounds_won;
int deaths_count;
int last_death_cause;           /* 1 inimigo 2 acido 3 monstro */

static unsigned int hi_score;
static signed char facing;
static int hero_y8, hero_vy8, air_vx, fall_from_y;
static signed char climb_ladder, invuln, extra_life_given;
static int frame_no, run_anim, monster_stage, bar_last;
static unsigned int rng_state;
static int gi, gx, gy;          /* rascunho global (codigo menor) */
static int gcx, gprev_input, ginput, gdt, gstep, gresult;
static int ganim, gcount;
static unsigned int glast_ticks;
static signed char glad;
static const unsigned char *gspr, *gsrc;
static unsigned char *gdst;

static unsigned int rnd(void)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    return rng_state & 0xFF;
}

/* ---------------- geometria do castelo ----------------
 * 5 andares (pes em floor_y), escadas alternando de lado:
 * escada i liga o andar i ao i+1. Pilha de pedras no nivel
 * inferior a esquerda; camara do monstro no topo a direita,
 * com a parede de 6 pedras (3 colunas x 2 fileiras) a erguer
 * diante dele; poco de acido no meio do andar 1. */
static const unsigned char floor_y[5] = {180, 148, 116, 84, 52};
static const unsigned char ladder_x[4] = {104, 20, 104, 20};
#define PILE_CENTER 26          /* pegar pedra: centro <= isto */
#define WALL_CENTER 54          /* depositar: centro >= isto, topo */
#define ACID_X0 58
#define ACID_X1 73
#define ACID_Y  144             /* superficie do acido (andar 1) */
#define STONES_GOAL 6

/* inimigos: 0 morcego, 1 aranha, 2 fantasma, 3 morcego 2 */
#define MAX_EN 4
static signed char en_on[MAX_EN], en_dir[MAX_EN];
static int en_x8[MAX_EN], en_y[MAX_EN], en_base[MAX_EN],
           en_phase[MAX_EN];
static const signed char bob_tab[8] = {-3,-2,0,2,3,2,0,-2};
static const unsigned char bat_bases[3] = {130, 98, 66};

/* save-under: heroi + 4 inimigos, 4 bytes de largura cada */
#define NSAVE 5
static unsigned char save_buf[400];
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_on[NSAVE];

static void save_under(int slot, int x, int y, int h)
{
    hc = x >> 2;                    /* nao clobberar gx do chamador */
    gdst = save_buf + slot * 80;
    if (hc < 0) hc = 0;
    if (hc > 28) hc = 28;
    save_bx[slot] = hc;
    save_y[slot] = y;
    save_h[slot] = h;
    save_on[slot] = 1;
    gsrc = (const unsigned char *)(0x8000 + y * 32 + hc);
    for (hr = 0; hr < h; hr++, gsrc += 32, gdst += 4) {
        *(unsigned int *)gdst = *(const unsigned int *)gsrc;
        *(unsigned int *)(gdst + 2) =
            *(const unsigned int *)(gsrc + 2);
    }
}

static void restore_under(int slot)
{
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    gsrc = save_buf + slot * 80;
    gdst = (unsigned char *)(0x8000 + save_y[slot] * 32 +
                             save_bx[slot]);
    for (hr = 0; hr < save_h[slot]; hr++, gdst += 32, gsrc += 4) {
        *(unsigned int *)gdst = *(const unsigned int *)gsrc;
        *(unsigned int *)(gdst + 2) =
            *(const unsigned int *)(gsrc + 2);
    }
}

static void erase_entities(void)
{
    for (gi = NSAVE - 1; gi >= 0; gi--)
        restore_under(gi);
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

/* ---------------- desenho da cena (uma vez por rodada) ----------- */
static int hud_last[4];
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
        draw_text(2, 1, "PONTOS", COL_GREEN, 1);
        draw_text(44, 1, "VIDAS", COL_GREEN, 1);
        draw_text(72, 1, "NIV", COL_GREEN, 1);
        draw_text(92, 1, "PEDRAS", COL_GREEN, 1);
        for (gi = 0; gi < 4; gi++)
            hud_last[gi] = -1;
    }
    hud_num(0, 2, (int)score, 6, COL_YELLOW);
    hud_num(1, 48, lives, 1, COL_YELLOW);
    hud_num(2, 72, level, 2, COL_YELLOW);
    if (hud_last[3] != stones_placed) {
        hud_last[3] = stones_placed;
        rect_fast(96, 8, 16, 5, COL_BLUE);
        draw_num(96, 8, (unsigned int)stones_placed, 1,
                 COL_YELLOW);
        draw_text(100, 8, "/6", COL_YELLOW, 1);
    }
}

static void draw_monster_bar(void)
{
    if (bar_last == monster_percent)
        return;
    bar_last = monster_percent;
    rect_fast(35, 18, 43, 3, COL_BLUE);
    gx = monster_percent * 43 / 100;
    if (gx > 0)
        rect_fast(35, 18, gx, 3,
                  monster_percent >= 75 ? COL_RED : COL_YELLOW);
}

static void draw_stone_slot(int i)
{
    gx = 58 + (i % 3) * 12;
    gy = 44 - (i / 3) * 8;
    if (i < stones_placed) {
        rect_fast(gx, gy, 11, 7, COL_YELLOW);
        plot(gx + 2, gy + 2, COL_RED);
        plot(gx + 7, gy + 4, COL_RED);
        plot(gx + 5, gy + 1, COL_RED);
        rect_fast(gx, gy + 6, 11, 1, COL_RED);
    } else {
        rect_fast(gx, gy, 11, 7, COL_BLUE);
        for (hr = 0; hr < 11; hr += 2) {
            plot(gx + hr, gy, COL_YELLOW);
            plot(gx + hr, gy + 6, COL_YELLOW);
        }
        for (hr = 0; hr < 7; hr += 2) {
            plot(gx, gy + hr, COL_YELLOW);
            plot(gx + 10, gy + hr, COL_YELLOW);
        }
    }
}

static void draw_monster(void)
{
    rect_fast(94, 30, 30, 22, COL_BLUE);
    gx = 100 - monster_stage * 2;
    blit_sprite(gx, 34, 4, 18, spr_monster, 0);
    /* correntes: somem conforme ele se liberta */
    if (monster_stage < 2) {
        for (hr = 0; hr < 6; hr++)
            plot(99 - monster_stage * 2 - hr, 42 + hr,
                 COL_YELLOW);
    }
    if (monster_stage < 3) {
        for (hr = 0; hr < 7; hr++)
            plot(gx + 16 + hr, 42 + hr, COL_YELLOW);
    }
    if (monster_stage >= 3)
        draw_text(96, 24, "!", COL_RED, 2);
}

static void draw_acid(void)
{
    rect_fast(56, ACID_Y, 20, 4, COL_GREEN);
    plot(59 + ((frame_no >> 3) & 7), ACID_Y, COL_YELLOW);
    plot(70 - ((frame_no >> 4) & 5), ACID_Y + 1, COL_YELLOW);
    plot(64, ACID_Y - 1, COL_GREEN);
}

static void draw_scene(void)
{
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_hud(1);
    /* paredes laterais da torre */
    rect_fast(0, HUD_H, 4, 178, COL_RED);
    rect_fast(124, HUD_H, 4, 178, COL_RED);
    for (gy = 20; gy < 190; gy += 8) {
        plot(1, gy, COL_YELLOW);
        plot(126, gy + 4, COL_YELLOW);
    }
    /* janelas da parede do fundo */
    for (gi = 0; gi < 4; gi++) {
        gy = 62 + gi * 32;
        rect_fast(42, gy, 7, 10, COL_YELLOW);
        rect_fast(43, gy + 1, 5, 8, COL_BLUE);
        rect_fast(64, gy, 7, 10, COL_YELLOW);
        rect_fast(65, gy + 1, 5, 8, COL_BLUE);
    }
    /* andares */
    for (gi = 0; gi < 5; gi++) {
        gy = floor_y[gi];
        rect_fast(4, gy, 120, 4, COL_RED);
        for (gx = 8 + (gi & 1) * 8; gx < 122; gx += 16)
            plot(gx, gy + 1, COL_YELLOW);
    }
    /* escadas */
    for (gi = 0; gi < 4; gi++) {
        gx = ladder_x[gi];
        for (gy = floor_y[gi + 1]; gy < floor_y[gi]; gy++) {
            plot(gx, gy, COL_YELLOW);
            plot(gx + 5, gy, COL_YELLOW);
            if ((gy & 3) == 0)
                rect_fast(gx, gy, 6, 1, COL_YELLOW);
        }
    }
    /* pilha de pedras no nivel inferior */
    rect_fast(6, 172, 11, 7, COL_YELLOW);
    rect_fast(18, 172, 11, 7, COL_YELLOW);
    rect_fast(12, 164, 11, 7, COL_YELLOW);
    plot(9, 174, COL_RED);
    plot(21, 175, COL_RED);
    plot(15, 166, COL_RED);
    draw_acid();
    /* fio da aranha, pendurado do andar 3 sobre o andar 2 */
    for (gy = 88; gy < 114; gy += 3)
        plot(87, gy, COL_YELLOW);
    /* camara do monstro e parede a erguer */
    rect_fast(94, 28, 30, 3, COL_RED);
    draw_monster();
    for (gi = 0; gi < STONES_GOAL; gi++)
        draw_stone_slot(gi);
    plot(52, 48, COL_YELLOW);       /* marca do deposito */
    plot(53, 49, COL_YELLOW);
    plot(52, 50, COL_YELLOW);
    /* barra de libertacao do monstro */
    draw_text(4, 17, "MONSTRO", COL_GREEN, 1);
    rect_fast(34, 17, 45, 5, COL_YELLOW);
    rect_fast(35, 18, 43, 3, COL_BLUE);
    bar_last = -1;
    draw_monster_bar();
}

static void draw_entities(void)
{
    for (gi = 0; gi < MAX_EN; gi++) {
        if (!en_on[gi])
            continue;
        gx = en_x8[gi] >> 3;
        if (gi == 1) {                      /* aranha */
            save_under(2, gx - 4, en_y[gi], 8);
            blit_sprite(gx, en_y[gi], 2, 8, spr_spider,
                        (frame_no >> 3) & 1);
        } else if (gi == 2) {               /* fantasma */
            save_under(3, gx - 4, en_y[gi], 10);
            blit_sprite(gx, en_y[gi], 2, 10,
                        (frame_no >> 3) & 1 ? spr_ghost2
                                            : spr_ghost1,
                        en_dir[gi] < 0);
        } else {                            /* morcegos */
            if (gx < 2) gx = 2;
            if (gx > 114) gx = 114;
            save_under(gi == 0 ? 1 : 4, gx, en_y[gi], 6);
            blit_sprite(gx, en_y[gi], 3, 6,
                        (frame_no >> 2) & 1 ? spr_bat2 : spr_bat1,
                        en_dir[gi] < 0);
        }
    }
    save_under(0, hero_x - 4, hero_y - 20, 20);
    if (invuln > 0 && (frame_no & 4))
        return;                         /* pisca ao renascer */
    if (carrying) {                     /* pedra sobre a cabeca */
        rect_fast(hero_x - 1, hero_y - 19, 10, 6, COL_YELLOW);
        rect_fast(hero_x - 1, hero_y - 19, 10, 1, COL_RED);
        rect_fast(hero_x - 1, hero_y - 14, 10, 1, COL_RED);
        plot(hero_x + 2, hero_y - 17, COL_RED);
        plot(hero_x + 6, hero_y - 15, COL_RED);
    }
    gspr = hero_state == 1 ? spr_hero_climb :
          hero_state == 2 ? spr_hero_jump :
          (run_anim >> 2) & 1 ? spr_hero_run2 : spr_hero_run1;
    blit_sprite(hero_x, hero_y - 12, 2, 12, gspr, facing < 0);
}

/* ---------------- preparacao de rodada/tentativa ----------------- */
static void setup_attempt(int full)
{
    if (full) {
        stones_placed = 0;
        monster_frames = 0;
        monster_stage = 0;
    }
    monster_total = 2700 - (level - 1) * 300;   /* 90 s, -10 s/nivel */
    if (monster_total < 1500)
        monster_total = 1500;
    monster_percent = monster_frames / (monster_total / 100);
    hero_x = 34;
    hero_floor = 0;
    hero_state = 0;
    hero_y = floor_y[0];
    hero_y8 = hero_y << 3;
    hero_vy8 = 0;
    facing = 1;
    carrying = 0;
    climb_ladder = -1;
    invuln = 60;
    en_on[0] = 1; en_dir[0] = 1;            /* morcego */
    en_x8[0] = 16 << 3; en_base[0] = 98; en_y[0] = 98;
    en_on[1] = 1; en_dir[1] = 1;            /* aranha */
    en_x8[1] = 84 << 3; en_y[1] = 92; en_phase[1] = 0;
    en_on[2] = 1; en_dir[2] = -1;           /* fantasma, andar 3 */
    en_x8[2] = 100 << 3; en_y[2] = 74;
    en_on[3] = level >= 2; en_dir[3] = -1;  /* 2o morcego */
    en_x8[3] = 104 << 3; en_base[3] = 130; en_y[3] = 130;
    enemies_active = 3 + (en_on[3] ? 1 : 0);
    bat_x = en_x8[0] >> 3;
    ghost_x = en_x8[2] >> 3;
}

static int find_ladder(int up)
{
    gcx = hero_x + 4;
    if (up && hero_floor < 4) {
        gx = ladder_x[hero_floor];
        if (gcx >= gx - 1 && gcx <= gx + 7)
            return hero_floor;
    }
    if (!up && hero_floor > 0) {
        gx = ladder_x[hero_floor - 1];
        if (gcx >= gx - 1 && gcx <= gx + 7)
            return hero_floor - 1;
    }
    return -1;
}

/* devolve 0 ok, 1 morreu, 2 parede completa */
static int update_hero(int input, int jump_edge)
{
    gcx = hero_x + 4;
    if (hero_state == 1) {                  /* escada */
        if (input & MOVE_UP) hero_y8 -= 8;
        if (input & MOVE_DOWN) hero_y8 += 8;
        hero_y = hero_y8 >> 3;
        run_anim++;
        if (hero_y <= floor_y[climb_ladder + 1]) {
            hero_floor = climb_ladder + 1;
            hero_state = 0;
            hero_y = floor_y[hero_floor];
            hero_y8 = hero_y << 3;
        } else if (hero_y >= floor_y[climb_ladder]) {
            hero_floor = climb_ladder;
            hero_state = 0;
            hero_y = floor_y[hero_floor];
            hero_y8 = hero_y << 3;
        }
        return 0;
    }
    if (hero_state == 2) {                  /* ar */
        hero_x += air_vx;
        if (hero_x < 6) hero_x = 6;
        if (hero_x > 114) hero_x = 114;
        hero_vy8 += 3;                      /* gravidade */
        if (hero_vy8 > 40) hero_vy8 = 40;
        hero_y8 += hero_vy8;
        hero_y = hero_y8 >> 3;
        if (hero_vy8 > 0) {
            for (gi = 4; gi >= 0; gi--) {
                gy = floor_y[gi];
                if (hero_y >= gy && hero_y - gy <= 6 &&
                    fall_from_y <= gy + 2) {
                    hero_floor = gi;
                    hero_y = gy;
                    hero_y8 = gy << 3;
                    hero_state = 0;
                    break;
                }
            }
        }
    } else {                                /* chao */
        glad = find_ladder(1);
        if ((input & MOVE_UP) && glad >= 0) {
            climb_ladder = glad;
            hero_x = ladder_x[glad];
            hero_state = 1;
            return 0;
        }
        glad = find_ladder(0);
        if ((input & MOVE_DOWN) && glad >= 0) {
            climb_ladder = glad;
            hero_x = ladder_x[glad];
            hero_state = 1;
            return 0;
        }
        if (jump_edge) {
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
        if ((input & (MOVE_LEFT | MOVE_RIGHT)) &&
            (run_anim & 7) == 0)
            sfx_start(8);
        if (hero_x < 6) hero_x = 6;
        if (hero_x > 114) hero_x = 114;
        hero_y = floor_y[hero_floor];
        hero_y8 = hero_y << 3;
        gcx = hero_x + 4;
        if (!carrying && hero_floor == 0 && gcx <= PILE_CENTER) {
            carrying = 1;                   /* pegou uma pedra */
            add_score(50);
            sfx_start(2);
        }
        if (carrying && hero_floor == 4 && gcx >= WALL_CENTER) {
            carrying = 0;                   /* pedra na parede */
            stones_placed++;
            add_score(200);
            sfx_start(3);
            draw_stone_slot(stones_placed - 1);
            if (stones_placed >= STONES_GOAL)
                return 2;
        }
    }
    /* poco de acido do andar 1 */
    gcx = hero_x + 4;
    if (gcx >= ACID_X0 && gcx <= ACID_X1 &&
        hero_y >= ACID_Y + 1 && hero_y <= ACID_Y + 10) {
        last_death_cause = 2;
        return 1;
    }
    return 0;
}

/* ---------------- inimigos: mover e colidir ---------------------- */
static int enemy_hit(int i, int w, int h)
{
    gx = en_x8[i] >> 3;
    if (invuln > 0)
        return 0;
    if (hero_x + 7 > gx + 2 && gx + w - 2 > hero_x + 1 &&
        hero_y - 1 > en_y[i] + 1 && en_y[i] + h - 1 > hero_y - 11)
        return 1;
    return 0;
}

static int update_enemies(void)
{
    /* morcegos: voo horizontal com balanco, trocam de altura
     * ao sair da tela e reentrar do outro lado */
    for (gi = 0; gi < MAX_EN; gi += 3) {
        if (!en_on[gi])
            continue;
        gx = 9 + level * 2;
        if (gx > 17) gx = 17;
        en_x8[gi] += en_dir[gi] * gx;
        if (en_dir[gi] > 0 && en_x8[gi] > 126 << 3) {
            en_x8[gi] = -14 << 3;
            en_base[gi] = bat_bases[rnd() % 3];
        }
        if (en_dir[gi] < 0 && en_x8[gi] < -14 << 3) {
            en_x8[gi] = 126 << 3;
            en_base[gi] = bat_bases[rnd() % 3];
        }
        en_y[gi] = en_base[gi] +
                   bob_tab[(frame_no >> 2) & 7];
        if (enemy_hit(gi, 12, 6)) {
            last_death_cause = 1;
            return 1;
        }
    }
    bat_x = en_x8[0] >> 3;
    /* aranha: desce e sobe pelo fio sobre o andar 2 */
    en_phase[1] += level >= 3 ? 2 : 1;
    gy = (en_phase[1] >> 1) & 31;
    if (gy > 16) gy = 32 - gy;
    en_y[1] = 92 + gy;
    if (enemy_hit(1, 8, 8)) {
        last_death_cause = 1;
        return 1;
    }
    /* fantasma: patrulha o andar 3 de ponta a ponta */
    gx = 4 + level;
    if (gx > 9) gx = 9;
    en_x8[2] += en_dir[2] * gx;
    if (en_x8[2] < 8 << 3) {
        en_x8[2] = 8 << 3;
        en_dir[2] = 1;
    }
    if (en_x8[2] > 112 << 3) {
        en_x8[2] = 112 << 3;
        en_dir[2] = -1;
    }
    ghost_x = en_x8[2] >> 3;
    if (enemy_hit(2, 8, 10)) {
        last_death_cause = 1;
        return 1;
    }
    return 0;
}

/* relogio do monstro: devolve 1 se ele se soltou */
static int update_monster(void)
{
    monster_frames++;
    monster_percent = monster_frames / (monster_total / 100);
    draw_monster_bar();
    gi = monster_percent / 25;
    if (gi > 3) gi = 3;
    if (gi != monster_stage) {
        monster_stage = gi;
        draw_monster();
        sfx_start(5);               /* corrente arrebentando */
    }
    if (monster_frames >= monster_total) {
        last_death_cause = 3;
        return 1;
    }
    return 0;
}

/* ---------------- partida ---------------- */
static void animate(int kind)       /* 0 morte, 1 rodada vencida */
{
    gcount = kind == 0 ? 32 : 36;
    sfx_start(kind == 0 ? 4 : 6);
    for (ganim = 0; ganim < gcount; ganim++) {
        erase_entities();
        if (kind == 0) {
            if ((ganim & 7) == 0)
                facing = -facing;
            invuln = 0;
            if (last_death_cause == 3 && ganim == 0) {
                monster_stage = 3;
                draw_monster();
            }
        } else if ((ganim & 7) == 0) {
            draw_stone_slot(ganim >> 3 < STONES_GOAL
                            ? ganim >> 3 : STONES_GOAL - 1);
        }
        draw_entities();
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static void play_game(void)
{
    gprev_input = 0xFFFF;
    score = 0;
    lives = 3;
    level = 1;
    jumps_count = 0;
    rounds_won = 0;
    deaths_count = 0;
    last_death_cause = 0;
    extra_life_given = 0;
    rng_state = ticks | 1;
    setup_attempt(1);
    draw_scene();
    mirror_score();
    glast_ticks = ticks;

    while (lives > 0) {
        gresult = 0;
        gdt = (int)((ticks - glast_ticks) / 12U);
        glast_ticks = ticks;
        if (gdt < 1) gdt = 1;
        if (gdt > 3) gdt = 3;
        frame_no++;
        ginput = read_input();
        erase_entities();
        if ((frame_no % 10) == 0)
            draw_acid();            /* bolhas do acido */
        for (gstep = 0; gstep < gdt && gresult == 0; gstep++) {
            gresult = update_hero(ginput, gstep == 0 &&
                ((ginput & (MOVE_UP | MOVE_FIRE)) &&
                 !(gprev_input & (MOVE_UP | MOVE_FIRE))));
            if (gresult == 0)
                gresult = update_enemies();
            if (gresult == 0 && update_monster())
                gresult = 1;
            if (invuln > 0) invuln--;
        }
        gprev_input = ginput;
        if (gresult == 2) {                  /* parede completa */
            add_score(500 + (monster_total - monster_frames)
                      / 30 * 10);            /* bonus de tempo */
            rounds_won++;
            draw_entities();
            draw_hud(0);
            animate(1);
            level++;
            setup_attempt(1);
            draw_scene();
            gprev_input = 0xFFFF;
            glast_ticks = ticks;
            continue;
        }
        if (gresult == 1) {                  /* morreu */
            lives--;
            deaths_count++;
            draw_entities();
            draw_hud(0);
            animate(0);
            if (lives <= 0)
                return;
            /* inimigo/acido: parede e relogio continuam;
             * monstro solto: relogio zera, parede fica */
            gcount = stones_placed;
            setup_attempt(last_death_cause == 3);
            if (last_death_cause == 3)
                stones_placed = gcount;
            draw_scene();
            gprev_input = 0xFFFF;
            glast_ticks = ticks;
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
            rect_fast(8, 154, 112, 7, COL_BLUE);
            if (frame_no & 16)
                draw_text_c(155, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void title_screen(void)
{
    level = 1;
    score = 0;
    lives = 3;
    setup_attempt(1);
    invuln = 0;
    hero_x = 104;
    en_x8[0] = 56 << 3; en_base[0] = 66; en_y[0] = 66;
    en_x8[2] = 96 << 3;
    en_on[1] = 0;                   /* aranha atras da caixa */
    draw_scene();
    rect_fast(10, 84, 108, 42, COL_BLUE);
    rect_fast(10, 84, 108, 2, COL_RED);
    rect_fast(10, 124, 108, 2, COL_RED);
    draw_text_c(90, "FRANKENSTEIN", COL_YELLOW, 2);
    draw_text_c(106, "MONSTER", COL_GREEN, 2);
    draw_text_c(118, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    rect_fast(0, 127, 128, 37, COL_BLUE);
    draw_text_c(132, "PEGUE PEDRAS E SELE O MONSTRO",
                COL_GREEN, 1);
    draw_text_c(142, "O P CORRE Q SOBE M PULA",
                COL_GREEN, 1);
    rect_fast(40, 164, 12, 6, COL_BLUE);
    rect_fast(62, 164, 12, 6, COL_BLUE);
    draw_entities();
    draw_text(4, 184, "RECORDE", COL_GREEN, 1);
    draw_num(36, 184, hi_score, 6, COL_YELLOW);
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

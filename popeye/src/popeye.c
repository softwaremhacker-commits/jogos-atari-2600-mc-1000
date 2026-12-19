/*
 * POPEYE MC-1000 (conjunto MC 1000 Software)
 * ------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * da mecanica classica do Popeye do Atari 2600: a namorada no
 * balcao do topo joga coracoes (fase 1), notas musicais (fase 2)
 * e letras H-E-L-P (fase 3) que flutuam descendo pela casa e
 * precisam ser coletados antes de cair na agua; o rival persegue
 * o marinheiro pelos andares e escadas jogando garrafas, que o
 * soco rebate; a lata de espinafre da forca temporaria para
 * derrubar o rival. Tres fases em ciclo, dificuldade crescente,
 * 3 vidas. Nenhum codigo, desenho ou som do cartucho original
 * (nem arte dos desenhos animados) foi copiado; codigo, sprites
 * e sons sao originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto (Donkey
 * Kong, Pitfall! etc., provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores):
 *    coracao vermelho, espinafre verde, nota e escadas amarelas
 *    e agua/ceu azuis precisam se distinguir de relance; em
 *    2 cores item, garrafa e lata virariam a mesma mancha e o
 *    jogador nao saberia o que pegar e do que fugir. A largura
 *    de 128 comporta os 4 andares com vaos e as 6 escadas.
 *  - Desenho incremental: cena desenhada uma vez por fase; dentro
 *    da fase so as entidades que mudam sao apagadas (save-under)
 *    e redesenhadas.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco soca). Sem isso Q geraria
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
static char hbuf[8];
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
    {'/', {1,1,2,4,4}}, {'+', {0,2,7,2,0}},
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


static const unsigned char spr_hero1[] = { 0x3F,0x15,0xC0,0x40,0xFF,0x55,0xF0,0x50,0x3F,0x3F,0xC0,0xC0,0x33,0x11,0x00,0x00,0x3F,0x15,0xC0,0x40,0x3F,0x3F,0xF0,0xF0,0xFF,0x7F,0xF0,0xF0,0x3F,0x3F,0xCC,0xC4,0x3F,0x00,0xC0,0x00,0x3C,0x00,0xF0,0x00,0x3C,0x00,0x3C,0x00,0x3C,0x00,0x0C,0x00,0x3C,0x00,0x00,0x00,0xF0,0x50,0x3C,0x14 }; /* 8x14 wb=2 */
static const unsigned char spr_hero2[] = { 0x3F,0x15,0xC0,0x40,0xFF,0x55,0xF0,0x50,0x3F,0x3F,0xC0,0xC0,0x33,0x11,0x00,0x00,0x3F,0x15,0xC0,0x40,0x3F,0x3F,0xF0,0xF0,0xFF,0x7F,0xF0,0xF0,0x3F,0x3F,0xCC,0xC4,0x3F,0x00,0xC0,0x00,0x0F,0x00,0x00,0x00,0x0F,0x00,0x00,0x00,0x3C,0x00,0xC0,0x00,0x30,0x00,0xF0,0x00,0xF0,0x50,0x3C,0x14 }; /* 8x14 wb=2 */
static const unsigned char spr_hero_punch[] = { 0x3F,0x15,0xC0,0x40,0xFF,0x55,0xF0,0x50,0x3F,0x3F,0xC0,0xC0,0x33,0x11,0x00,0x00,0x3F,0x15,0xC0,0x40,0x3F,0x3F,0xFF,0xD5,0xFF,0x7F,0xC0,0xC0,0x3F,0x3F,0xC0,0xC0,0x3F,0x00,0xC0,0x00,0x3C,0x00,0xF0,0x00,0x3C,0x00,0x3C,0x00,0x3C,0x00,0x0C,0x00,0x3C,0x00,0x00,0x00,0xF0,0x50,0x3C,0x14 }; /* 8x14 wb=2 */
static const unsigned char spr_hero_climb[] = { 0xCF,0x45,0xF3,0x51,0xFF,0x55,0xFF,0x55,0x3F,0x3F,0xC0,0xC0,0x3F,0x15,0xC0,0x40,0xFF,0x7F,0xF3,0xF1,0x3F,0x3F,0xF0,0xF0,0x3F,0x3F,0xC0,0xC0,0x3F,0x00,0xC0,0x00,0x3C,0x00,0xF0,0x00,0xF0,0x00,0x3C,0x00,0x3C,0x00,0x00,0x00,0x0F,0x00,0x3C,0x00,0x3C,0x00,0x00,0x00,0xF0,0x50,0x3C,0x14 }; /* 8x14 wb=2 */
static const unsigned char spr_rival1[] = { 0x0F,0x00,0xF0,0x00,0x3F,0x00,0xFC,0x00,0x3F,0x05,0xF0,0x40,0x3C,0x04,0xF0,0x40,0x0F,0x00,0xF0,0x00,0x3F,0x3F,0xFC,0xFC,0xFF,0x7F,0xFF,0xFD,0xFF,0x7F,0xFF,0xFD,0x3F,0x3F,0xFC,0xFC,0x3F,0x15,0xFC,0x54,0x3C,0x14,0x3C,0x14,0x3C,0x14,0x3C,0x14,0x3C,0x14,0x0C,0x04,0xF0,0x00,0x0F,0x00 }; /* 8x14 wb=2 */
static const unsigned char spr_rival2[] = { 0x0F,0x00,0xF0,0x00,0x3F,0x00,0xFC,0x00,0x3F,0x05,0xF0,0x40,0x3C,0x04,0xF0,0x40,0x0F,0x00,0xF0,0x00,0x3F,0x3F,0xFC,0xFC,0xFF,0x7F,0xFF,0xFD,0xFF,0x7F,0xFF,0xFD,0x3F,0x3F,0xFC,0xFC,0x3F,0x15,0xFC,0x54,0x0F,0x05,0xF0,0x50,0x0C,0x04,0x30,0x10,0x3C,0x14,0x3C,0x14,0xF0,0x00,0x0F,0x00 }; /* 8x14 wb=2 */
static const unsigned char spr_girl[] = { 0x03,0x01,0xC0,0x40,0x0F,0x05,0xF0,0x50,0x0C,0x04,0xC0,0x40,0x0F,0x05,0xF0,0x50,0x3F,0x00,0xC0,0x00,0xFF,0x7F,0xF3,0xF1,0x3F,0x3F,0xF0,0xF0,0x3F,0x3F,0xC0,0xC0,0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x30,0x10,0x0C,0x04,0xF0,0x50,0x0F,0x05 }; /* 8x14 wb=2 */
static const unsigned char spr_heart[] = { 0x3C,0x3C,0x3C,0x3C,0xFF,0xFF,0xFF,0xFF,0xFF,0xDF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x3F,0x3F,0xFC,0xFC,0x0F,0x0F,0xF0,0xF0,0x03,0x03,0xC0,0xC0,0x03,0x03,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_note[] = { 0x00,0x00,0xFF,0x55,0x00,0x00,0xC3,0x41,0x00,0x00,0xC0,0x40,0x00,0x00,0xC0,0x40,0x00,0x00,0xC0,0x40,0x3F,0x15,0x30,0x10,0xFF,0x55,0xC0,0x40,0xFF,0x55,0x00,0x00,0x3C,0x14,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 8x10 wb=2 */
static const unsigned char spr_bottle[] = { 0x00,0x00,0x3C,0x14,0x00,0x00,0xF0,0x00,0x3F,0x00,0xFF,0x00,0xFF,0x15,0xFF,0x54,0x3F,0x00,0xFF,0x00,0x00,0x00,0x00,0x00 }; /* 8x6 wb=2 */
static const unsigned char spr_spinach[] = { 0x3F,0x00,0xFC,0x00,0xFF,0x15,0xFF,0x54,0xFF,0x10,0xFF,0x04,0xFF,0x11,0xFF,0x44,0xFF,0x10,0xFF,0x04,0xFF,0x15,0xFF,0x54,0x3F,0x00,0xFC,0x00,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */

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
static int sfx_kind; /*1 soco 2 coleta 3 rebate/KO 4 morte
                        5 espinafre 6 fase 7 garrafa 8 passo*/
static const unsigned char sfx_dur[9] =
    {0,8,16,12,44,34,64,10,4};
static const int sfx_base[9] =
    {0,420,320,500,90,180,255,700,900};
static const signed char sfx_step[9] =
    {0,26,-14,0,12,-3,-3,18,0};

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

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int hero_x, hero_y;             /* hero_y = pes */
int hero_floor;                 /* 0 embaixo .. 3 no topo */
int hero_state;                 /* 0 chao 1 escada 2 caindo */
int phase;                      /* 1 coracoes 2 notas 3 HELP */
int level;                      /* ciclo completo das 3 fases */
int lives;
unsigned int score;
int items_collected, items_needed, items_active;
int bottles_active, bottles_deflected;
int spinach_time, spinach_on, spinach_x, spinach_floor;
int rival_x, rival_y, rival_floor, rival_active, rival_kos;
int punches_count, phases_cleared;
int item0_x, item0_y, bottle0_x;
int item_x8[3], item_y8[3];

static unsigned int hi_score;
static signed char facing, rival_dir;
static int hero_y8, hero_vy8;
static signed char climb_ladder, invuln, extra_life_given;
static int frame_no, drawn_phase, run_anim, punch_time, ganim;
static unsigned int rng_state;
static int gi, gx, gy;          /* rascunho global (codigo menor) */
static int gcx, gprev_input, ginput, gdt, gstep, gresult;
static int gcount, gtarget, gdist;
static unsigned int glast_ticks;
static signed char gj, glad;
static int gtop, gbot, gbx, grr, gslot;
static const unsigned char *gspr, *gsrc;
static unsigned char *gdst;

static unsigned int rnd(void)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    return rng_state & 0xFF;
}

/* ---------------- geometria da casa ----------------
 * 4 andares (pes em floor_y), cada um com um vao (menos o de
 * baixo) para cair ao andar inferior; balcao da namorada no
 * topo (pes em 38) e agua embaixo (superficie em 178). */
static const unsigned char floor_y[4] = {162, 130, 98, 66};
static const unsigned char seg_x1[4][2] = {
    {4, 4}, {4, 68}, {4, 76}, {4, 92}
};
static const unsigned char seg_x2[4][2] = {
    {124, 124}, {52, 124}, {60, 124}, {76, 124}
};
#define BALCONY_Y 38
#define WATER_Y   178

static int on_floor(int g, int cx)
{
    if (cx >= seg_x1[g][0] && cx <= seg_x2[g][0])
        return 1;
    if (cx >= seg_x1[g][1] && cx <= seg_x2[g][1])
        return 1;
    return 0;
}

struct ladder { unsigned char x; signed char low, high; };
static const struct ladder ladders[6] = {
    {16,0,1},{104,0,1},{44,1,2},{96,1,2},{20,2,3},{104,2,3}
};

/* ---------------- entidades ---------------- */
#define MAX_ITEMS   3
#define MAX_BOTTLES 3
static signed char item_on[MAX_ITEMS], item_vx[MAX_ITEMS],
                   item_sway[MAX_ITEMS], item_letter[MAX_ITEMS];
static signed char bottle_on[MAX_BOTTLES], bottle_dir[MAX_BOTTLES];
static int bottle_x8[MAX_BOTTLES], bottle_y8[MAX_BOTTLES],
           bottle_vy[MAX_BOTTLES];
static int item_timer, bottle_timer, spinach_timer;
static int rival_y8, rival_vy8, rival_acc, rival_down_timer;
static signed char rival_state, rival_to;  /* 0 chao 1 escada 2 caindo */

/* save-under: heroi/rival 16 linhas, demais 12 linhas, 4 B/linha */
#define NSAVE 9
static unsigned char save_buf[448];
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_on[NSAVE];

static void save_under(int slot, int x, int y, int h)
{
    gbx = x >> 2;
    gdst = save_buf + (slot < 2 ? slot * 64 : 128 + (slot - 2) * 48);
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
    gsrc = save_buf + (slot < 2 ? slot * 64 : 128 + (slot - 2) * 48);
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
    if (!extra_life_given && score >= 20000U) {
        extra_life_given = 1;
        lives++;
        sfx_start(5);
    }
    mirror_score();
}

/* ---------------- desenho da cena (uma vez por fase) ------------- */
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
        draw_text(2, 1, "PONTOS", COL_GREEN, 1);
        draw_text(50, 1, "FASE", COL_GREEN, 1);
        draw_text(74, 1, "ITENS", COL_GREEN, 1);
        draw_text(106, 1, "VIDAS", COL_GREEN, 1);
        draw_text(82, 8, "/", COL_GREEN, 1);
        for (gi = 0; gi < 5; gi++)
            hud_last[gi] = -1;
    }
    hud_num(0, 2, (int)score, 6, COL_YELLOW);
    hud_num(1, 52, phase, 1, COL_YELLOW);
    hud_num(2, 74, items_collected, 2, COL_YELLOW);
    hud_num(3, 86, items_needed, 2, COL_YELLOW);
    hud_num(4, 110, lives, 1, COL_YELLOW);
    rect_fast(2, 13, 42, 1, COL_BLUE);      /* barra do espinafre */
    if (spinach_time > 0) {
        gx = spinach_time / 7;
        if (gx > 42) gx = 42;
        rect_fast(2, 13, gx, 1, COL_GREEN);
    }
}

/* andares e escadas; redesenhados de tempos em tempos para
 * curar artefato de save-under quando entidades se
 * sobrepoem (garrafa sobre o marinheiro etc.) */
static void draw_floors_ladders(void)
{
    /* andares */
    for (gi = 0; gi < 4; gi++) {
        for (gj = 0; gj < 2; gj++) {
            gx = seg_x1[gi][gj];
            gcount = seg_x2[gi][gj] - gx;
            if (gcount <= 0)
                continue;
            rect_fast(gx, floor_y[gi], gcount, 4, COL_RED);
            rect_fast(gx, floor_y[gi], gcount, 1, COL_YELLOW);
        }
    }
    /* escadas */
    for (gi = 0; gi < 6; gi++) {
        gtop = floor_y[ladders[gi].high];
        gbot = floor_y[ladders[gi].low];
        for (gy = gtop; gy < gbot; gy++) {
            plot(ladders[gi].x, gy, COL_YELLOW);
            plot(ladders[gi].x + 5, gy, COL_YELLOW);
            if ((gy & 3) == 0)
                rect_fast(ladders[gi].x, gy, 6, 1, COL_YELLOW);
        }
    }
}

static void draw_scene(void)
{
    rect_fast(0, 0, 128, 192, COL_BLUE);
    for (gi = 0; gi < 26; gi++) {           /* estrelas */
        gx = (gi * 53 + 19) & 127;
        gy = 18 + ((gi * 29 + gi * gi * 7) & 31);
        if (gx >= 44 || gy >= 30)
            plot(gx, gy, COL_YELLOW);
    }
    rect_fast(112, 21, 4, 6, COL_YELLOW);    /* lua crescente */
    rect_fast(110, 22, 2, 4, COL_YELLOW);
    rect_fast(114, 22, 3, 4, COL_BLUE);
    draw_hud(1);
    draw_text(2, 20, phase == 1 ? "CORACOES" :
                     phase == 2 ? "NOTAS" : "HELP",
              COL_GREEN, 1);
    /* balcao e namorada */
    rect_fast(44, BALCONY_Y, 42, 4, COL_RED);
    rect_fast(44, BALCONY_Y - 8, 2, 8, COL_YELLOW);
    rect_fast(84, BALCONY_Y - 8, 2, 8, COL_YELLOW);
    blit_sprite(58, BALCONY_Y - 14, 2, 14, spr_girl, 0);
    draw_floors_ladders();
    /* agua: superficie e faixas verdes sobre o azul */
    for (gx = 0; gx < 128; gx += 8) {
        plot(gx, WATER_Y, COL_GREEN);
        plot(gx + 1, WATER_Y - 1, COL_GREEN);
        plot(gx + 2, WATER_Y, COL_GREEN);
        plot(gx + 5, WATER_Y, COL_YELLOW);
    }
    for (gy = WATER_Y + 3; gy < 192; gy += 3)
        rect_fast((gy & 3) ? 2 : 6, gy, 120, 1, COL_GREEN);
    drawn_phase = phase;
}

static void draw_item(int i, int x, int y)
{
    if (phase == 1) {
        blit_sprite(x, y, 2, 8, spr_heart, 0);
    } else if (phase == 2) {
        blit_sprite(x, y, 2, 10, spr_note, 0);
    } else {
        hbuf[0] = "HELP"[item_letter[i] & 3];
        hbuf[1] = 0;
        draw_text(x + 1, y, hbuf, COL_YELLOW, 2);
    }
}

static void draw_entities(void)
{
    /* namorada prestes a jogar: item na mao dela */
    rect_fast(68, 22, 12, 15, COL_BLUE);
    if (item_timer < 25 && items_collected + items_active <
        items_needed)
        draw_item(0, 69, 24);
    if (spinach_on) {
        save_under(8, spinach_x, floor_y[spinach_floor] - 9, 12);
        blit_sprite(spinach_x, floor_y[spinach_floor] - 8, 2, 8,
                    spr_spinach, 0);
    }
    for (gi = 0; gi < MAX_ITEMS; gi++) {
        if (!item_on[gi])
            continue;
        save_under(2 + gi, item_x8[gi] >> 3, (item_y8[gi] >> 3) - 1,
                   12);
        draw_item(gi, item_x8[gi] >> 3, item_y8[gi] >> 3);
    }
    for (gi = 0; gi < MAX_BOTTLES; gi++) {
        if (!bottle_on[gi])
            continue;
        save_under(5 + gi, bottle_x8[gi] >> 3,
                   (bottle_y8[gi] >> 3) - 3, 12);
        blit_sprite(bottle_x8[gi] >> 3, (bottle_y8[gi] >> 3) - 3,
                    2, 6, spr_bottle, bottle_dir[gi] < 0);
    }
    if (rival_active) {
        save_under(1, rival_x - 4, rival_y - 16, 16);
        gspr = (run_anim >> 2) & 1 ? spr_rival2 : spr_rival1;
        blit_sprite(rival_x, rival_y - 14, 2, 14, gspr,
                    rival_dir < 0);
    }
    save_under(0, hero_x - 4, hero_y - 16, 16);
    if (invuln > 0 && (frame_no & 4) && spinach_time <= 0)
        return;                         /* pisca ao renascer */
    if (spinach_time > 0 && (frame_no & 2)) {
        rect_fast(hero_x - 2, hero_y - 15, 12, 1, COL_GREEN);
        rect_fast(hero_x - 2, hero_y - 1, 12, 1, COL_GREEN);
        rect_fast(hero_x - 2, hero_y - 15, 1, 15, COL_GREEN);
        rect_fast(hero_x + 9, hero_y - 15, 1, 15, COL_GREEN);
    }
    gspr = punch_time > 0 ? spr_hero_punch :
           hero_state == 1 ? spr_hero_climb :
           (run_anim >> 2) & 1 ? spr_hero2 : spr_hero1;
    blit_sprite(hero_x, hero_y - 14, 2, 14, gspr, facing < 0);
}

/* ---------------- preparacao de tentativa/fase ------------------- */
static void setup_attempt(void)
{
    for (gi = 0; gi < MAX_ITEMS; gi++)
        item_on[gi] = 0;
    for (gi = 0; gi < MAX_BOTTLES; gi++)
        bottle_on[gi] = 0;
    items_active = 0;
    bottles_active = 0;
    items_needed = 12;
    item_timer = 45;
    bottle_timer = 90;
    spinach_on = 0;
    spinach_time = 0;
    spinach_timer = 240;
    punch_time = 0;
    hero_x = 16;
    hero_floor = 0;
    hero_state = 0;
    hero_y = floor_y[0];
    hero_y8 = hero_y << 3;
    hero_vy8 = 0;
    facing = 1;
    climb_ladder = -1;
    invuln = 90;
    rival_x = 100;
    rival_floor = 2;
    rival_state = 0;
    rival_y = floor_y[2];
    rival_y8 = rival_y << 3;
    rival_vy8 = 0;
    rival_acc = 0;
    rival_dir = -1;
    rival_active = 1;
    rival_down_timer = 0;
    item0_x = -1; item0_y = -1; bottle0_x = -1;
}

static int find_ladder(int up)
{
    for (gi = 0; gi < 6; gi++) {
        if (hero_x + 4 < ladders[gi].x - 1 ||
            hero_x + 4 > ladders[gi].x + 7)
            continue;
        if (up && ladders[gi].low == hero_floor)
            return gi;
        if (!up && ladders[gi].high == hero_floor)
            return gi;
    }
    return -1;
}

/* devolve 0 ok, 1 morreu */
static int update_hero(int input, int punch_edge)
{
    if (punch_edge && punch_time <= 0 && hero_state != 1) {
        punch_time = 10;
        punches_count++;
        sfx_start(1);
    }
    if (hero_state == 1) {                  /* escada */
        if (input & MOVE_UP) hero_y8 -= 8;
        if (input & MOVE_DOWN) hero_y8 += 8;
        hero_y = hero_y8 >> 3;
        run_anim++;
        gtop = floor_y[ladders[climb_ladder].high];
        gbot = floor_y[ladders[climb_ladder].low];
        if (hero_y <= gtop) {
            hero_floor = ladders[climb_ladder].high;
            hero_state = 0;
            hero_y = gtop;
            hero_y8 = hero_y << 3;
        } else if (hero_y >= gbot) {
            hero_floor = ladders[climb_ladder].low;
            hero_state = 0;
            hero_y = gbot;
            hero_y8 = hero_y << 3;
        }
        return 0;
    }
    if (hero_state == 2) {                  /* caindo pelo vao */
        hero_vy8 += 3;
        if (hero_vy8 > 40) hero_vy8 = 40;
        hero_y8 += hero_vy8;
        hero_y = hero_y8 >> 3;
        gcx = hero_x + 4;
        if (input & MOVE_LEFT) hero_x--;
        if (input & MOVE_RIGHT) hero_x++;
        if (hero_x < 2) hero_x = 2;
        if (hero_x > 118) hero_x = 118;
        for (gj = hero_floor - 1; gj >= 0; gj--) {
            if (hero_y >= floor_y[gj] && on_floor(gj, gcx)) {
                hero_floor = gj;
                hero_y = floor_y[gj];
                hero_y8 = hero_y << 3;
                hero_state = 0;
                return 0;
            }
        }
        if (hero_y >= WATER_Y)
            return 1;                       /* caiu na agua */
        return 0;
    }
    /* chao */
    glad = find_ladder(1);
    if ((input & MOVE_UP) && glad >= 0) {
        climb_ladder = glad;
        hero_x = ladders[glad].x - 1;
        hero_state = 1;
        return 0;
    }
    glad = find_ladder(0);
    if ((input & MOVE_DOWN) && glad >= 0) {
        climb_ladder = glad;
        hero_x = ladders[glad].x - 1;
        hero_state = 1;
        return 0;
    }
    if (input & MOVE_LEFT) {
        hero_x--; facing = -1; run_anim++;
    } else if (input & MOVE_RIGHT) {
        hero_x++; facing = 1; run_anim++;
    }
    if ((input & (MOVE_LEFT | MOVE_RIGHT)) && (run_anim & 7) == 0)
        sfx_start(8);
    if (hero_x < 2) hero_x = 2;
    if (hero_x > 118) hero_x = 118;
    hero_y = floor_y[hero_floor];
    hero_y8 = hero_y << 3;
    if (hero_floor > 0 && !on_floor(hero_floor, hero_x + 4)) {
        hero_state = 2;                     /* caiu no vao */
        hero_vy8 = 0;
    }
    /* lata de espinafre */
    if (spinach_on && spinach_floor == hero_floor &&
        hero_x + 7 > spinach_x && spinach_x + 7 > hero_x) {
        spinach_on = 0;
        spinach_time = 270;
        spinach_timer = 700;
        add_score(200);
        sfx_start(5);
    }
    return 0;
}

/* itens flutuantes: nascer, descer balancando, coletar, agua.
 * Devolve 0 ok, 1 item na agua (morre), 2 fase completa. */
static int update_items(void)
{
    if (--item_timer <= 0) {
        gcount = phase == 1 ? 2 : 3;
        if (items_active < gcount &&
            items_collected + items_active < items_needed) {
            for (gi = 0; gi < MAX_ITEMS; gi++) {
                if (item_on[gi])
                    continue;
                item_on[gi] = 1;
                items_active++;
                item_x8[gi] = (54 + (int)(rnd() & 15)) << 3;
                item_y8[gi] = 26 << 3;
                item_vx[gi] = (rnd() & 1) ? 2 : -2;
                item_sway[gi] = 30 + (rnd() & 31);
                item_letter[gi] =
                    (items_collected + items_active - 1) & 3;
                break;
            }
        }
        item_timer = 210 - phase * 20 - (level - 1) * 10;
        if (item_timer < 110) item_timer = 110;
    }
    gcount = 4 + phase + level - 1;         /* velocidade de descida */
    if (gcount > 8) gcount = 8;
    for (gi = 0; gi < MAX_ITEMS; gi++) {
        if (!item_on[gi])
            continue;
        item_y8[gi] += gcount;
        item_x8[gi] += item_vx[gi];
        if (--item_sway[gi] <= 0) {
            item_vx[gi] = -item_vx[gi];
            item_sway[gi] = 36 + (rnd() & 31);
        }
        if (item_x8[gi] < 64) {
            item_x8[gi] = 64; item_vx[gi] = 2;
        }
        if (item_x8[gi] > 896) {
            item_x8[gi] = 896; item_vx[gi] = -2;
        }
        gx = item_x8[gi] >> 3;
        gy = item_y8[gi] >> 3;
        if (gx + 7 > hero_x - 2 && hero_x + 9 > gx &&
            gy + 9 > hero_y - 16 && hero_y > gy - 2) {
            item_on[gi] = 0;
            items_active--;
            items_collected++;
            add_score(300);
            sfx_start(2);
            if (items_collected >= items_needed)
                return 2;
            continue;
        }
        if (gy + 10 >= WATER_Y)
            return 1;                       /* caiu na agua */
    }
    item0_x = item_on[0] ? item_x8[0] >> 3 : -1;
    item0_y = item_on[0] ? item_y8[0] >> 3 : -1;
    return 0;
}

/* garrafas do rival: voam em arco baixo; soco rebate.
 * Devolve 0 ok, 1 acertou o marinheiro. */
static int update_bottles(void)
{
    if (--bottle_timer <= 0) {
        bottle_timer = 190 - phase * 15 - level * 10;
        if (bottle_timer < 90) bottle_timer = 90;
        if (rival_active && rival_state == 0 && hero_state == 0 &&
            rival_floor == hero_floor) {
            gdist = hero_x - rival_x;
            if (gdist < 0) gdist = -gdist;
            if (gdist >= 20 && gdist <= 95) {
                for (gi = 0; gi < MAX_BOTTLES; gi++) {
                    if (bottle_on[gi])
                        continue;
                    bottle_on[gi] = 1;
                    bottles_active++;
                    bottle_dir[gi] = hero_x > rival_x ? 1 : -1;
                    rival_dir = bottle_dir[gi];
                    bottle_x8[gi] =
                        (rival_x + bottle_dir[gi] * 8) << 3;
                    bottle_y8[gi] = (rival_y - 10) << 3;
                    bottle_vy[gi] = -7;
                    sfx_start(7);
                    break;
                }
            }
        }
    }
    for (gi = 0; gi < MAX_BOTTLES; gi++) {
        if (!bottle_on[gi])
            continue;
        bottle_x8[gi] += bottle_dir[gi] * 16;
        bottle_vy[gi] += 1;
        if (bottle_vy[gi] > 9) bottle_vy[gi] = 9;
        bottle_y8[gi] += bottle_vy[gi];
        gx = bottle_x8[gi] >> 3;
        gy = bottle_y8[gi] >> 3;
        if (gx < 0 || gx > 120 || gy >= WATER_Y) {
            bottle_on[gi] = 0;
            bottles_active--;
            continue;
        }
        /* soco rebate (ou espinafre esmaga) */
        gtarget = facing > 0 ? hero_x + 14 : hero_x - 8;
        if ((punch_time > 0 || spinach_time > 0) &&
            gy > hero_y - 16 && gy < hero_y - 1 &&
            ((facing > 0 && gx + 7 > hero_x && gx < gtarget) ||
             (facing < 0 && gx < hero_x + 7 && gx + 7 > gtarget))) {
            bottle_on[gi] = 0;
            bottles_active--;
            bottles_deflected++;
            add_score(100);
            sfx_start(3);
            continue;
        }
        if (invuln <= 0 && gx + 6 > hero_x + 1 &&
            hero_x + 7 > gx + 1 &&
            gy > hero_y - 14 && gy < hero_y)
            return 1;
    }
    bottle0_x = bottle_on[0] ? bottle_x8[0] >> 3 : -1;
    return 0;
}

/* rival: persegue pelos andares e escadas (foge do espinafre).
 * Devolve 0 ok, 1 pegou o marinheiro. */
static void rival_step(void)
{
    if (rival_state == 1) {                 /* escada */
        gy = floor_y[rival_to];
        if (rival_y > gy) rival_y--;
        else if (rival_y < gy) rival_y++;
        rival_y8 = rival_y << 3;
        if (rival_y == gy) {
            rival_floor = rival_to;
            rival_state = 0;
        }
        return;
    }
    if (rival_state == 2) {                 /* caindo pelo vao */
        rival_vy8 += 3;
        if (rival_vy8 > 40) rival_vy8 = 40;
        rival_y8 += rival_vy8;
        rival_y = rival_y8 >> 3;
        for (gj = rival_floor - 1; gj >= 0; gj--) {
            if (rival_y >= floor_y[gj] &&
                on_floor(gj, rival_x + 4)) {
                rival_floor = gj;
                rival_y = floor_y[gj];
                rival_y8 = rival_y << 3;
                rival_state = 0;
                return;
            }
        }
        if (rival_y >= WATER_Y) {           /* rival na agua: volta */
            rival_floor = 3;
            rival_x = 100;
            rival_y = floor_y[3];
            rival_y8 = rival_y << 3;
            rival_state = 0;
        }
        return;
    }
    /* chao: decide o alvo */
    gtarget = hero_y <= 82 ? 3 : hero_y <= 114 ? 2 :
              hero_y <= 146 ? 1 : 0;
    if (spinach_time > 0 && rival_floor == gtarget) {
        gx = rival_x < hero_x ? 4 : 112;    /* foge */
    } else if (rival_floor == gtarget) {
        gx = hero_x;                        /* persegue */
    } else {
        glad = -1;
        gdist = 999;
        for (gi = 0; gi < 6; gi++) {
            if (gtarget > rival_floor &&
                ladders[gi].low != rival_floor)
                continue;
            if (gtarget < rival_floor &&
                ladders[gi].high != rival_floor)
                continue;
            gcount = ladders[gi].x - 1 - rival_x;
            if (gcount < 0) gcount = -gcount;
            if (gcount < gdist) {
                gdist = gcount;
                glad = gi;
            }
        }
        if (glad < 0)
            return;
        gx = ladders[glad].x - 1;
        if (rival_x == gx) {
            rival_to = gtarget > rival_floor ?
                       ladders[glad].high : ladders[glad].low;
            rival_state = 1;
            return;
        }
    }
    if (rival_x < gx) {
        rival_x++; rival_dir = 1;
    } else if (rival_x > gx) {
        rival_x--; rival_dir = -1;
    }
    if (rival_x < 2) rival_x = 2;
    if (rival_x > 118) rival_x = 118;
    rival_y = floor_y[rival_floor];
    rival_y8 = rival_y << 3;
    if (rival_floor > 0 && !on_floor(rival_floor, rival_x + 4)) {
        rival_state = 2;
        rival_vy8 = 0;
    }
}

static int update_rival(void)
{
    if (!rival_active) {
        if (--rival_down_timer <= 0) {
            rival_active = 1;
            rival_floor = 3;
            rival_x = hero_x < 64 ? 104 : 12;
            rival_y = floor_y[3];
            rival_y8 = rival_y << 3;
            rival_state = 0;
        }
        return 0;
    }
    gcount = 4 + phase + level;             /* velocidade (oitavos) */
    if (gcount > 10) gcount = 10;
    rival_acc += gcount;
    while (rival_acc >= 8) {
        rival_acc -= 8;
        rival_step();
    }
    /* contato com o marinheiro */
    gdist = rival_x - hero_x;
    if (gdist < 0) gdist = -gdist;
    gy = rival_y - hero_y;
    if (gy < 0) gy = -gy;
    if (gdist < 7 && gy < 12) {
        if (spinach_time > 0) {
            rival_active = 0;
            rival_down_timer = 240;
            rival_kos++;
            add_score(1000);
            sfx_start(3);
        } else if (invuln <= 0) {
            return 1;
        }
    }
    return 0;
}

static void update_spinach(void)
{
    if (spinach_on || spinach_time > 0)
        return;
    if (--spinach_timer > 0)
        return;
    spinach_timer = 900;                    /* some se nao pegar */
    spinach_on = 1;
    gi = rnd() & 3;
    spinach_floor = gi;
    spinach_x = (gi & 1) ? 84 : 28;
    if (spinach_floor == hero_floor &&
        spinach_x > hero_x - 16 && spinach_x < hero_x + 16)
        spinach_x = spinach_x < 64 ? 96 : 16;
}

/* ---------------- partida ---------------- */
/* kind: 0 morte, 1 fase completa */
static void animate(int kind)
{
    gcount = kind == 0 ? 44 : 50;
    sfx_start(kind == 0 ? 4 : 6);
    if (kind == 1) {
        rect_fast(24, 84, 80, 20, COL_BLUE);
        draw_text_c(88, phase == 3 ? "CICLO COMPLETO" :
                           "FASE COMPLETA", COL_YELLOW, 1);
        draw_text_c(96, "+1000", COL_GREEN, 1);
    }
    for (ganim = 0; ganim < gcount; ganim++) {
        erase_entities();
        if (kind == 0) {
            if ((ganim & 7) == 0)
                facing = -facing;
            invuln = 0;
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
    phase = 1;
    level = 1;
    items_collected = 0;
    bottles_deflected = 0;
    rival_kos = 0;
    punches_count = 0;
    phases_cleared = 0;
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
        if (phase != drawn_phase) {         /* transicao/poke */
            items_collected = 0;
            setup_attempt();
            draw_scene();
        }
        ginput = read_input();
        erase_entities();
        if ((frame_no % 60) == 0)
            draw_floors_ladders();
        for (gstep = 0; gstep < gdt && gresult == 0; gstep++) {
            gresult = update_hero(ginput, gstep == 0 &&
                (ginput & MOVE_FIRE) &&
                !(gprev_input & MOVE_FIRE));
            if (gresult == 0)
                gresult = update_items();
            if (gresult == 0)
                gresult = update_bottles();
            if (gresult == 0)
                gresult = update_rival();
            update_spinach();
            if (punch_time > 0) punch_time--;
            if (spinach_time > 0) spinach_time--;
            if (invuln > 0) invuln--;
        }
        gprev_input = ginput;
        if (gresult == 2) {                 /* fase completa */
            add_score(1000);
            phases_cleared++;
            draw_entities();
            draw_hud(0);
            animate(1);
            phase++;
            if (phase > 3) {
                phase = 1;
                level++;
            }
            items_collected = 0;
            setup_attempt();
            draw_scene();
            gprev_input = 0xFFFF;
            glast_ticks = ticks;
            continue;
        }
        if (gresult == 1) {                 /* morreu */
            lives--;
            draw_hud(0);
            animate(0);
            if (lives <= 0)
                return;
            setup_attempt();                /* itens coletados ficam */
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
            rect_fast(8, 140, 112, 7, COL_BLUE);
            if (frame_no & 16)
                draw_text_c(141, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void title_screen(void)
{
    phase = 1;
    level = 1;
    score = 0;
    lives = 3;
    items_collected = 0;
    setup_attempt();
    invuln = 0;
    hero_x = 20;
    hero_floor = 1;
    hero_y = floor_y[1];
    rival_x = 100;
    rival_floor = 1;
    rival_y = floor_y[1];
    rival_dir = -1;
    draw_scene();
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    rect_fast(14, 84, 100, 34, COL_BLUE);
    rect_fast(14, 84, 100, 2, COL_RED);
    draw_text_c(90, "POPEYE", COL_YELLOW, 3);
    rect_fast(0, 150, 128, 42, COL_BLUE);
    draw_entities();
    draw_text_c(154, "PEGUE CORACOES NOTAS HELP", COL_GREEN, 1);
    draw_text_c(164, "O P CORRE Q A ESCADA M SOCO", COL_GREEN, 1);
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

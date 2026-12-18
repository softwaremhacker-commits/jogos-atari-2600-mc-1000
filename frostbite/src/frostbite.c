/*
 * FROSTBITE MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do esquimo no gelo: pular entre
 * 4 fileiras de blocos de gelo flutuantes que derivam em sentidos
 * alternados; cada bloco novo pisado muda de cor e soma um bloco
 * ao iglu em construcao na margem; peixes pulando para recolher
 * (pontos e tempo), ave que empurra, caranguejo e urso perigosos
 * e o termometro caindo - completar o iglu e entrar nele antes
 * de congelar avanca de fase com bonus. Nenhum codigo, grafico
 * ou som do cartucho original foi copiado; desenhos e sons sao
 * originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall! MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x9A (CSS=1: buff/ciano/magenta/laranja). CSS=1 e o
 *    certo para o Artico: buff e o gelo, a neve e o iglu; ciano
 *    e a agua; magenta e o ceu de crepusculo; laranja sao o
 *    esquimo, os peixes e os perigos. O CSS=0 (verde/amarelo/
 *    azul/vermelho) nao tem cor clara para o gelo e o ceu azul
 *    se confundiria com a agua. RG6 (256x192, 2 cores) foi
 *    descartado: a cena pede cor para distinguir de relance
 *    agua, gelo pisado/nao pisado, iglu e perigos, e nao tem
 *    linhas finas nem mira que pedissem resolucao horizontal.
 *  - Desenho incremental: cena estatica desenhada uma vez; as
 *    faixas dos blocos sao repintadas por retangulos rapidos e
 *    as entidades usam save-under (bytes da VRAM sob o sprite
 *    guardados antes de desenhar e restaurados ao apagar).
 *    Nada de apagar a tela toda a cada quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q pula para
 *    cima, A salta para baixo, O/P lados, M/espaco pula).
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: esquerda/direita andar sobre o bloco/margem;
 * cima ou fogo pular (fileira de cima / margem); baixo saltar
 * para a fileira de baixo.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

#define COL_BUFF    0
#define COL_CYAN    1
#define COL_MAGENTA 2
#define COL_ORANGE  3

#define HUD_H      14
#define BANK_FEET  40
#define ROW0_FEET  62
#define ROW_DY     24
#define NROWS      4
#define BLOCKS_PER 3
#define BLOCK_W    28
#define BLOCK_CYCLE 126
#define HERO_W     10
#define HERO_H     14
#define IGLU_TOTAL 12
#define TEMP_MAX   100

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* plot/rect_fast em assembly, reaproveitados do Freeway v2 */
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
    ld b,a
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
    {'J', {7,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'W', {5,5,5,7,5}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}},
    {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {':', {0,2,0,2,0}},
    {'/', {1,1,2,4,4}}, {'.', {0,0,0,0,2}},
    {0, {0,0,0,0,0}}
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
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

static void draw_text_c(int y, const char *s, unsigned char c,
                        int scale)
{
    draw_text((128 - text_w(s, scale)) / 2, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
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

/* ---------------- sprites originais ---------------- */
static const unsigned char spr_hero[] = { 0x03,0x03,0xFC,0xFC,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0x00,0x00,0x3F,0x3C,0xFF,0x03,0xC0,0xC0,0x3F,0x30,0xFF,0x03,0x00,0x00,0x3F,0x30,0xFF,0x83,0x00,0x00,0x3F,0x30,0xFF,0x03,0xC0,0xC0,0x0F,0x0C,0xFC,0x0C,0x00,0x00,0x3F,0x3F,0xFF,0xFF,0x00,0x00,0xFF,0xCF,0xFF,0xFF,0xC0,0x00,0xFF,0xCF,0xFF,0xFF,0x00,0x00,0x3F,0x3F,0xFC,0xFC,0x00,0x00,0x0F,0x0A,0xF0,0xA0,0x00,0x00,0x0F,0x0A,0x3C,0x28,0x00,0x00,0x3F,0x3F,0x3F,0x3F,0x00,0x00 }; /* 12x14 wb=3 */
static const unsigned char spr_hero2[] = { 0x03,0x03,0xFC,0xFC,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0x00,0x00,0x3F,0x3C,0xFF,0x03,0xC0,0xC0,0x3F,0x30,0xFF,0x03,0x00,0x00,0x3F,0x30,0xFF,0x83,0x00,0x00,0x3F,0x30,0xFF,0x03,0xC0,0xC0,0x0F,0x0C,0xFC,0x0C,0x00,0x00,0x3F,0x3F,0xFF,0xFF,0x00,0x00,0xFF,0xCF,0xFF,0xFF,0xC0,0x00,0xFF,0xCF,0xFF,0xFF,0x00,0x00,0x3F,0x3F,0xFC,0xFC,0x00,0x00,0x0F,0x0A,0xF0,0xA0,0x00,0x00,0x3C,0x28,0x3C,0x28,0x00,0x00,0xFC,0xFC,0x0F,0x0F,0xC0,0xC0 }; /* 12x14 wb=3 */
static const unsigned char spr_bird[] = { 0x00,0x00,0xF0,0x00,0x00,0x00,0x03,0x00,0xFC,0x00,0x00,0x00,0x0F,0x00,0xFF,0x00,0x30,0x30,0x3F,0x00,0xFF,0x00,0xFC,0x0C,0xFF,0x01,0xFF,0x54,0xF0,0x00,0x0F,0x00,0xFF,0x00,0x00,0x00,0x03,0x00,0x0C,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 12x8 wb=3 */
static const unsigned char spr_crab[] = { 0xC0,0xC0,0x00,0x00,0x03,0x03,0xF0,0xF0,0x00,0x00,0x0F,0x0F,0x3C,0x3C,0xC3,0x00,0x3C,0x3C,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x3F,0x3E,0xFF,0xFF,0xFC,0xBC,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0x0C,0x0C,0xC3,0xC3,0x30,0x30,0x30,0x30,0x3C,0x3C,0x0C,0x0C }; /* 12x8 wb=3 */
static const unsigned char spr_fish[] = { 0x00,0x00,0xFF,0xFF,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x3F,0x3F,0xFF,0xBF,0xFF,0xFF,0xFF,0x7F,0xFF,0xFF,0xFC,0xFC,0xFF,0x5F,0xFF,0xFF,0xF0,0xF0,0x3F,0x1F,0xFF,0xFF,0xC0,0xC0,0x03,0x03,0xFC,0xFC,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 12x8 wb=3 */
static const unsigned char spr_bear[] = { 0x0F,0x00,0xC0,0x00,0x00,0x00,0x00,0x00,0x3F,0x00,0xF0,0x00,0x00,0x00,0x00,0x00,0x3F,0x08,0xF0,0x00,0x0F,0x00,0xC0,0x00,0xFF,0xA0,0xFF,0x00,0xFF,0x00,0xF0,0x00,0x3F,0x00,0xFF,0x00,0xFF,0x00,0xF0,0x00,0x3F,0x00,0xFF,0x00,0xFF,0x00,0xF0,0x50,0x0F,0x00,0xFF,0x00,0xFF,0x00,0x00,0x00,0x0F,0x00,0x3C,0x00,0x3C,0x00,0xC0,0x00,0x0F,0x00,0x3C,0x00,0x3C,0x00,0xC0,0x00,0x0F,0x00,0x3C,0x00,0x3C,0x00,0xC0,0x00,0x3F,0x00,0x3C,0x00,0x3F,0x00,0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 16x12 wb=4 */
static void blit_sprite(int x, int y, int wb, int h,
                        const unsigned char *spr, int mirror);
/* Blitter CG6 otimizado (o generico dos primeiros portes custava
 * ~865 ciclos/celula e derrubava o ritmo com 5 entidades).
 * Recorta: fora de x 0..116 / y 0..185 nao desenha. */
#asm
_blit_sprite:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+15)        ; x alto: negativo/fora nao desenha
    or a
    jp nz,bf_ret
    ld a,(ix+14)        ; x
    cp 117
    jp nc,bf_ret
    ld (bf_x),a
    ld a,(ix+13)        ; y alto
    or a
    jp nz,bf_ret
    ld a,(ix+12)        ; y
    cp 186
    jp nc,bf_ret
    ld (bf_y),a
    ld a,(ix+4)         ; mirror
    ld (bf_mirror),a
    ld l,(ix+6)         ; spr
    ld h,(ix+7)
    ld (bf_spr),hl
    ld a,(ix+8)         ; h
    ld (bf_h),a
    ld a,(ix+10)        ; wb
    ld (bf_wb),a
    ; dst = $8000 + y*32 + x/4 ; shift = (x&3)*2
    ld a,(bf_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(bf_x)
    and 3
    add a,a
    ld (bf_shift),a
    ld a,(bf_x)
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld (bf_dst),hl
    pop ix
bf_row:
    xor a
    ld (bf_pm),a
    ld (bf_pd),a
    ld (bf_col),a
bf_col_loop:
    xor a
    ld (bf_m),a
    ld (bf_d),a
    ld a,(bf_col)
    ld b,a
    ld a,(bf_wb)
    cp b
    jr z,bf_have
    jr c,bf_have
    ld a,(bf_mirror)
    or a
    jr z,bf_idx_ok
    ld a,(bf_wb)
    dec a
    sub b
    ld b,a
bf_idx_ok:
    ld a,b
    add a,a
    ld e,a
    ld d,0
    ld hl,(bf_spr)
    add hl,de
    ld a,(hl)
    ld (bf_m),a
    inc hl
    ld a,(hl)
    ld (bf_d),a
    ld a,(bf_mirror)
    or a
    jr z,bf_have
    ld a,(bf_m)
    call bf_mirror_byte
    ld (bf_m),a
    ld a,(bf_d)
    call bf_mirror_byte
    ld (bf_d),a
bf_have:
    ld a,(bf_shift)
    or a
    jr z,bf_noshift
    ; out_m = (pm:m) >> shift ; out_d = (pd:d) >> shift
    ld b,a
    ld a,(bf_pm)
    ld h,a
    ld a,(bf_m)
    ld l,a
bf_shr_m:
    srl h
    rr l
    djnz bf_shr_m
    ld a,l
    ld (bf_om),a
    ld a,(bf_shift)
    ld b,a
    ld a,(bf_pd)
    ld h,a
    ld a,(bf_d)
    ld l,a
bf_shr_d:
    srl h
    rr l
    djnz bf_shr_d
    ld a,l
    ld (bf_od),a
    jr bf_write
bf_noshift:
    ld a,(bf_m)
    ld (bf_om),a
    ld a,(bf_d)
    ld (bf_od),a
bf_write:
    ld a,(bf_om)
    or a
    jr z,bf_next
    ld hl,(bf_dst)
    ld a,(bf_col)
    ld e,a
    ld d,0
    add hl,de
    ld a,(bf_om)
    cpl
    and (hl)
    ld b,a
    ld a,(bf_od)
    or b
    ld (hl),a
bf_next:
    ld a,(bf_m)
    ld (bf_pm),a
    ld a,(bf_d)
    ld (bf_pd),a
    ld a,(bf_col)
    inc a
    ld (bf_col),a
    ld b,a
    ld a,(bf_wb)
    cp b
    jp nc,bf_col_loop
    ld hl,(bf_spr)
    ld a,(bf_wb)
    add a,a
    ld e,a
    ld d,0
    add hl,de
    ld (bf_spr),hl
    ld hl,(bf_dst)
    ld de,32
    add hl,de
    ld (bf_dst),hl
    ld a,(bf_h)
    dec a
    ld (bf_h),a
    jp nz,bf_row
    ret
bf_ret:
    pop ix
    ret
bf_mirror_byte:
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
bf_dst: dw 0
bf_spr: dw 0
bf_x: db 0
bf_y: db 0
bf_wb: db 0
bf_h: db 0
bf_shift: db 0
bf_mirror: db 0
bf_col: db 0
bf_m: db 0
bf_d: db 0
bf_pm: db 0
bf_pd: db 0
bf_om: db 0
bf_od: db 0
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
static int sfx_kind; /*1 pulo 2 bloco 3 peixe 4 morte 5 empurrao 6 respingo 7 fase*/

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
        ay_tone(0, 120 + sfx_frames * 22, 11);         /* peixe */
    } else if (sfx_kind == 4) {
        ay_tone(0, 100 + (40 - sfx_frames) * 14, 12);  /* morte */
    } else if (sfx_kind == 5) {
        ay_tone(0, 700, 12);                           /* empurrao */
    } else if (sfx_kind == 6) {
        ay_noise(8, 12);                               /* respingo */
        ay_tone(0, 400, 6);
    } else {
        ay_tone(0, 255 - ((60 - sfx_frames) / 12) * 40, 11);
    }
}


/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int hero_x, hero_y;
unsigned int score;
int lives;
int level;
int temp_left;                  /* termometro: 100..0 */
int igloo_blocks;               /* blocos ja postos no iglu */
int blocks_mask;                /* 12 bits: blocos ja pisados */
int grounded_row;               /* -1 margem, 0..3 fileiras, -2 ar */
int jumps_count;
int fish_caught;
int deaths_count;
int pushes_count;
int fish_x, fish_y, fish_active;
int bird_x, bird_y;
int crab_x, crab_y;

static unsigned int hi_score;
static int facing;
static int hero_vy;
static int air_vx;
static int invuln;
static int frame_no;
static int carry_acc;           /* arrasto do bloco (1/16 px) */
static int ignore_row;          /* fileira atravessada no salto p/ baixo */
static int ignore_bank;
static int run_anim;
static int next_extra;          /* proxima vida extra (pontos) */
static unsigned int rng_state;

static int row_offset_fp[NROWS];        /* deriva, 1/16 px */
static const signed char row_dir[NROWS] = { 1, -1, 1, -1 };

static int bird_dir, bird_wait, bird_phase;
static int crab_dir, crab_wait;
static int bear_x, bear_dir, bear_wait;
static int fish_timer, fish_phase, fish_base_y, fish_vx;
static int temp_timer;

static int rand_next(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (int)((rng_state >> 8) & 0x7FFF);
}

static int row_feet(int row)
{
    return ROW0_FEET + row * ROW_DY;
}

static int drift_speed(int row)         /* 1/16 px por quadro */
{
    int s = 5 + level + row;
    return s > 15 ? 15 : s;
}

/* row_offset_fp fica normalizado em [0, BLOCK_CYCLE*16) */
static int block_x(int row, int i)
{
    int x = i * 42 + (row_offset_fp[row] >> 4);
    if (x >= BLOCK_CYCLE)
        x -= BLOCK_CYCLE;
    if (x >= 98)
        x -= BLOCK_CYCLE;
    return x;
}

static void drift_rows(void)
{
    int row;
    for (row = 0; row < NROWS; row++) {
        row_offset_fp[row] += row_dir[row] * drift_speed(row);
        if (row_offset_fp[row] >= BLOCK_CYCLE * 16)
            row_offset_fp[row] -= BLOCK_CYCLE * 16;
        if (row_offset_fp[row] < 0)
            row_offset_fp[row] += BLOCK_CYCLE * 16;
    }
}

/* bloco sob o centro cx na fileira, ou -1 (agua) */
static int block_under(int row, int cx)
{
    int i, bx;
    for (i = 0; i < BLOCKS_PER; i++) {
        bx = block_x(row, i);
        if (cx >= bx + 2 && cx < bx + BLOCK_W - 2)
            return i;
        if (cx >= bx + BLOCK_CYCLE + 2 &&
            cx < bx + BLOCK_CYCLE + BLOCK_W - 2)
            return i;
        if (cx >= bx - BLOCK_CYCLE + 2 &&
            cx < bx - BLOCK_CYCLE + BLOCK_W - 2)
            return i;
    }
    return -1;
}

/* ---------------- save-under das entidades ---------------------- */
#define NSAVE 5
static int drawn_off[NROWS];
static unsigned char row_dirty[NROWS];
static unsigned char save_buf[NSAVE][96];
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_wb[NSAVE], save_on[NSAVE];

static void save_under(int slot, int x, int y, int wb, int h);
static void restore_under(int slot);
static void clear_bytes(int x, int y, int wb, int h, int pat);
/* save/restore/clear em assembly (versoes em C custavam caro).
 * Chamadores garantem x em 0..127 e y+h <= 192. */
#asm
; hl = $8000 + su_y*32 + su_bx
su_vram:
    ld a,(su_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(su_bx)
    ld e,a
    ld d,0
    add hl,de
    ret
; hl = _save_buf + su_slot*96
su_buf:
    ld a,(su_slot)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl           ; slot*32
    ld d,h
    ld e,l
    add hl,hl           ; slot*64
    add hl,de           ; slot*96
    ld de,_save_buf
    add hl,de
    ret
; copia su_rows linhas de su_wb bytes: su_src -> su_dst,
; avancando su_src de 32 e su_dst de su_wb por linha
su_copy:
    ld hl,(su_src)
    ld de,(su_dst)
    ld a,(su_wb)
    ld c,a
    ld b,0
    ldir
    ld (su_dst),de
    ld hl,(su_src)
    ld de,32
    add hl,de
    ld (su_src),hl
    ld a,(su_rows)
    dec a
    ld (su_rows),a
    jp nz,su_copy
    ret
_save_under:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+12)
    ld (su_slot),a
    ld a,(ix+10)
    srl a
    srl a
    ld (su_bx),a
    ld a,(ix+8)
    ld (su_y),a
    ld a,(ix+6)
    ld (su_wb),a
    ld a,(ix+4)
    ld (su_h),a
    ld (su_rows),a
    pop ix
    ld a,(su_slot)
    ld e,a
    ld d,0
    ld hl,_save_bx
    add hl,de
    ld a,(su_bx)
    ld (hl),a
    ld hl,_save_y
    add hl,de
    ld a,(su_y)
    ld (hl),a
    ld hl,_save_h
    add hl,de
    ld a,(su_h)
    ld (hl),a
    ld hl,_save_wb
    add hl,de
    ld a,(su_wb)
    ld (hl),a
    ld hl,_save_on
    add hl,de
    ld (hl),1
    call su_vram
    ld (su_src),hl
    call su_buf
    ld (su_dst),hl
    jp su_copy
_restore_under:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)
    ld (su_slot),a
    pop ix
    ld e,a
    ld d,0
    ld hl,_save_on
    add hl,de
    ld a,(hl)
    or a
    ret z
    ld (hl),0
    ld hl,_save_bx
    add hl,de
    ld a,(hl)
    ld (su_bx),a
    ld hl,_save_y
    add hl,de
    ld a,(hl)
    ld (su_y),a
    ld hl,_save_h
    add hl,de
    ld a,(hl)
    ld (su_rows),a
    ld hl,_save_wb
    add hl,de
    ld a,(hl)
    ld (su_wb),a
    call su_buf
    ld (su_src),hl
    call su_vram
    ld (su_dst),hl
    ; copia invertida: src avanca wb, dst avanca 32
su_rcopy:
    ld hl,(su_src)
    ld de,(su_dst)
    ld a,(su_wb)
    ld c,a
    ld b,0
    ldir
    ld (su_src),hl
    ld hl,(su_dst)
    ld de,32
    add hl,de
    ld (su_dst),hl
    ld a,(su_rows)
    dec a
    ld (su_rows),a
    jp nz,su_rcopy
    ret
_clear_bytes:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+12)
    srl a
    srl a
    ld (su_bx),a
    ld a,(ix+10)
    ld (su_y),a
    ld a,(ix+8)
    ld (su_wb),a
    ld a,(ix+6)
    ld (su_rows),a
    ld a,(ix+4)
    ld (su_pat),a
    pop ix
    call su_vram
    ld (su_dst),hl
cb_row:
    ld hl,(su_dst)
    ld a,(su_wb)
    ld b,a
    ld a,(su_pat)
cb_byte:
    ld (hl),a
    inc hl
    djnz cb_byte
    ld hl,(su_dst)
    ld de,32
    add hl,de
    ld (su_dst),hl
    ld a,(su_rows)
    dec a
    ld (su_rows),a
    jp nz,cb_row
    ret
su_slot: db 0
su_bx: db 0
su_y: db 0
su_wb: db 0
su_h: db 0
su_rows: db 0
su_pat: db 0
su_src: dw 0
su_dst: dw 0
#endasm

/* Urso e caranguejo so redesenham quando se movem ou sao
 * tocados por outra entidade/fundo (blit de todos a cada quadro
 * derrubava o ritmo). Heroi, ave e peixe redesenham sempre. */
static int drawn_bear_x, drawn_bear_var;
static int drawn_crab_x, drawn_crab_var;
static unsigned char bear_dirty, crab_dirty;
static int drawn_hero_x, drawn_hero_y, drawn_hero_var;
static unsigned char hero_dirty, hero_on_drawn;

static void invalidate_entities(void)
{
    int i;
    for (i = 0; i < NSAVE; i++)
        save_on[i] = 0;
    bear_dirty = 1;
    crab_dirty = 1;
    hero_dirty = 1;
    hero_on_drawn = 0;
    drawn_bear_x = -99;
    drawn_crab_x = -99;
}

static int rects_overlap(int x1, int y1, int w1, int h1,
                         int x2, int y2, int w2, int h2)
{
    return x1 < x2 + w2 && x2 < x1 + w1 &&
           y1 < y2 + h2 && y2 < y1 + h1;
}

/* ---------------- iglu, cena, HUD ------------------------------- */
/* 12 tijolos do iglu (x, y) de 9x5, da base ao topo */
static const unsigned char iglu_brick[IGLU_TOTAL][2] = {
    {88,34},{98,34},{108,34},{118,34},
    {92,28},{102,28},{112,28},
    {95,22},{105,22},{115,22},
    {99,16},{109,16}
};

static int drawn_igloo;
static int drawn_door;

static void draw_igloo(void)
{
    int i;
    rect_fast(86, 14, 42, 26, COL_MAGENTA);     /* ceu atras */
    for (i = 0; i < IGLU_TOTAL; i++) {
        int x = iglu_brick[i][0], y = iglu_brick[i][1];
        if (i < igloo_blocks) {
            rect_fast(x, y, 9, 5, COL_BUFF);
            rect_fast(x, y + 4, 9, 1, COL_CYAN);    /* argamassa */
        } else {                                    /* contorno */
            rect_fast(x, y, 9, 1, COL_CYAN);
            rect_fast(x, y + 4, 9, 1, COL_CYAN);
            rect_fast(x, y, 1, 5, COL_CYAN);
            rect_fast(x + 8, y, 1, 5, COL_CYAN);
        }
    }
    /* porta: escura; laranja piscando quando o iglu esta pronto */
    rect_fast(103, 29, 10, 11, COL_MAGENTA);
    rect_fast(105, 27, 6, 2, COL_MAGENTA);
    if (igloo_blocks >= IGLU_TOTAL && ((frame_no >> 3) & 1)) {
        rect_fast(102, 28, 1, 12, COL_ORANGE);
        rect_fast(113, 28, 1, 12, COL_ORANGE);
        rect_fast(102, 27, 12, 1, COL_ORANGE);
    }
    drawn_igloo = igloo_blocks;
    drawn_door = (frame_no >> 3) & 1;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 10 > 255 ? 255 : score / 10);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 10 > 255 ? 255 : hi_score / 10);
}

static int hud_score, hud_lives, hud_level, hud_igloo, hud_temp;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_MAGENTA);
        rect_fast(0, HUD_H - 1, 128, 1, COL_BUFF);
        draw_text(2, 2, "PONTOS", COL_CYAN, 1);
        draw_text(2, 8, "FASE", COL_CYAN, 1);
        draw_text(62, 2, "VIDAS", COL_CYAN, 1);
        draw_text(62, 8, "IGLU", COL_CYAN, 1);
        hud_score = hud_lives = hud_level = hud_igloo = -1;
        hud_temp = -1;
        rect_fast(0, 180, 22, 12, COL_MAGENTA);
        draw_text(2, 183, "TEMP", COL_CYAN, 1);
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 24, 5, COL_MAGENTA);
        draw_num(28, 2, score, 6, COL_BUFF);
        mirror_score();
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(24, 8, 12, 5, COL_MAGENTA);
        draw_num(24, 8, (unsigned int)level, 2, COL_BUFF);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(86, 1, 40, 6, COL_MAGENTA);
        for (i = 0; i < lives && i < 5; i++) {
            rect_fast(86 + i * 8, 2, 5, 3, COL_ORANGE);
            rect_fast(87 + i * 8, 5, 3, 2, COL_BUFF);
        }
    }
    if (igloo_blocks != hud_igloo) {
        hud_igloo = igloo_blocks;
        rect_fast(82, 8, 20, 5, COL_MAGENTA);
        draw_num(82, 8, (unsigned int)igloo_blocks, 2, COL_BUFF);
        draw_text(90, 8, "/", COL_CYAN, 1);
        draw_num(94, 8, IGLU_TOTAL, 2, COL_BUFF);
    }
    if (temp_left != hud_temp) {        /* termometro embaixo */
        int w;
        hud_temp = temp_left;
        clear_bytes(22, 180, 27, 12, 0xAA);
        rect_fast(22, 182, 82, 7, COL_BUFF);
        w = temp_left - temp_left / 5;
        if (w > 0)
            rect_fast(23, 183, w, 5,
                      temp_left <= 25 ? COL_ORANGE : COL_CYAN);
        draw_num(108, 183, (unsigned int)temp_left, 3, COL_BUFF);
    }
}

/* Faixa de uma fileira em assembly: agua (8 linhas) + 3 blocos
 * (6 linhas; topo laranja se ja pisado). Direto na VRAM, sem
 * dezenas de chamadas rect_fast por quadro. */
static void draw_band(int feet, int bx0, int bx1, int bx2, int mask);
#asm
_draw_band:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; mask (bits dos blocos pisados)
    ld (db_mask),a
    ld a,(ix+6)         ; bx2
    ld (db_bx+2),a
    ld a,(ix+8)         ; bx1
    ld (db_bx+1),a
    ld a,(ix+10)        ; bx0
    ld (db_bx),a
    ld l,(ix+12)        ; feet
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld (db_dst),hl
    pop ix
    ; agua: 192 bytes de $55 (ciano) nas 6 linhas dos blocos;
    ; as 2 de baixo sao agua estatica da cena
    ld b,192
db_water:
    ld (hl),$55
    inc hl
    djnz db_water
    xor a
    ld (db_i),a
db_block:
    ld a,(db_i)
    ld e,a
    ld d,0
    ld hl,db_bx
    add hl,de
    ld a,(hl)           ; bx (com sinal, -28..97)
    ld (db_x),a
    ; x0 = max(bx,0)
    bit 7,a
    jr z,db_x0ok
    xor a
db_x0ok:
    ld (db_x0),a
    ; x1 = min(bx+28,128)
    ld a,(db_x)
    add a,28
    bit 7,a
    jp nz,db_next       ; bx+28 <= 0: fora
    cp 129
    jr c,db_x1ok
    ld a,128
db_x1ok:
    ld (db_x1),a
    ld b,a
    ld a,(db_x0)
    cp b
    jp nc,db_next
    ; b0 = x0/4, b1 = (x1-1)/4
    srl a
    srl a
    ld (db_b0),a
    ld a,(db_x1)
    dec a
    ld (db_x1m),a
    srl a
    srl a
    ld (db_b1),a
    ; mascaras de borda
    ld a,(db_x0)
    and 3
    ld e,a
    ld d,0
    ld hl,db_lmask
    add hl,de
    ld a,(hl)
    ld (db_lm),a
    ld a,(db_x1m)
    and 3
    ld e,a
    ld d,0
    ld hl,db_rmask
    add hl,de
    ld a,(hl)
    ld (db_rm),a
    ; colorido?
    ld a,(db_mask)
    ld b,a
    ld a,(db_i)
    or a
    jr z,db_col
    ld c,a
db_shift:
    srl b
    dec c
    jr nz,db_shift
db_col:
    ld a,b
    and 1
    ld (db_colored),a
    xor a
    ld (db_y),a
db_line:
    ; pat: laranja nas 2 primeiras linhas se pisado, senao buff
    xor a
    ld (db_pat),a
    ld a,(db_colored)
    or a
    jr z,db_pat_ok
    ld a,(db_y)
    cp 2
    jr nc,db_pat_ok
    ld a,$FF
    ld (db_pat),a
db_pat_ok:
    ld hl,(db_dst)
    ld a,(db_y)
    or a
    jr z,db_ptr_ok
    ld b,a
    ld de,32
db_ptr:
    add hl,de
    djnz db_ptr
db_ptr_ok:
    ld a,(db_b0)
    ld e,a
    ld d,0
    add hl,de           ; hl = primeiro byte da linha do bloco
    ld a,(db_b1)
    ld b,a
    ld a,(db_b0)
    cp b
    jr z,db_single
    ; primeiro byte com mascara esquerda
    ld a,(db_lm)
    ld c,a
    cpl
    and (hl)
    ld b,a
    ld a,(db_pat)
    and c
    or b
    ld (hl),a
    inc hl
    ; bytes do meio
    ld a,(db_b1)
    ld b,a
    ld a,(db_b0)
    inc a
    cp b
    jr z,db_last
    ld a,(db_b1)
    ld b,a
    ld a,(db_b0)
    sub b
    neg
    dec a               ; n = b1-b0-1
    ld b,a
    ld a,(db_pat)
db_mid:
    ld (hl),a
    inc hl
    djnz db_mid
db_last:
    ld a,(db_rm)
    ld c,a
    cpl
    and (hl)
    ld b,a
    ld a,(db_pat)
    and c
    or b
    ld (hl),a
    jr db_line_next
db_single:
    ld a,(db_lm)
    ld b,a
    ld a,(db_rm)
    and b
    ld c,a
    cpl
    and (hl)
    ld b,a
    ld a,(db_pat)
    and c
    or b
    ld (hl),a
db_line_next:
    ld a,(db_y)
    inc a
    ld (db_y),a
    cp 6
    jp nz,db_line
db_next:
    ld a,(db_i)
    inc a
    ld (db_i),a
    cp 3
    jp nz,db_block
    ret
db_lmask: db $FF,$3F,$0F,$03
db_rmask: db $C0,$F0,$FC,$FF
db_dst: dw 0
db_bx: db 0,0,0
db_mask: db 0
db_i: db 0
db_x: db 0
db_x0: db 0
db_x1: db 0
db_x1m: db 0
db_b0: db 0
db_b1: db 0
db_lm: db 0
db_rm: db 0
db_colored: db 0
db_y: db 0
db_pat: db 0
#endasm

static void draw_blocks(void)
{
    int row, off;
    for (row = 0; row < NROWS; row++) {
        off = row_offset_fp[row] >> 4;
        if (off == drawn_off[row] && !row_dirty[row])
            continue;
        drawn_off[row] = off;
        row_dirty[row] = 0;
        draw_band(row_feet(row), block_x(row, 0), block_x(row, 1),
                  block_x(row, 2), (blocks_mask >> (row * 3)) & 7);
    }
}

/* cena estatica: so na entrada da fase/titulo */
static void draw_scene(void)
{
    int x, y;
    invalidate_entities();
    draw_hud(1);
    rect_fast(0, HUD_H, 128, BANK_FEET - HUD_H, COL_MAGENTA); /* ceu */
    for (x = 4; x < 84; x += 13)                    /* estrelas */
        plot(x, 17 + (x % 9), COL_BUFF);
    rect_fast(6, 17, 8, 8, COL_BUFF);               /* lua */
    rect_fast(11, 16, 6, 6, COL_MAGENTA);
    rect_fast(0, BANK_FEET, 128, 7, COL_BUFF);      /* margem neve */
    rect_fast(0, BANK_FEET + 5, 128, 2, COL_CYAN);
    rect_fast(0, BANK_FEET + 7, 128, 180 - BANK_FEET - 7,
              COL_CYAN);                            /* agua */
    for (y = 54; y < 176; y += 16)                  /* ondinhas */
        for (x = (y % 32) ? 6 : 22; x < 124; x += 32)
            if (y < ROW0_FEET - 6 || y > row_feet(3) + 8 ||
                ((y - ROW0_FEET) % ROW_DY) > 10)
                rect_fast(x, y, 6, 1, COL_BUFF);
    draw_igloo();
    {
        int row;
        for (row = 0; row < NROWS; row++)
            row_dirty[row] = 1;
    }
    draw_blocks();
    draw_hud(0);
}

/* Apaga uma entidade sempre-redesenhada e marca urso/
 * caranguejo sujos se o retangulo apagado os tocava. */
static void erase_slot(int slot)
{
    int row;
    if (!save_on[slot])
        return;
    for (row = 0; row < NROWS; row++)
        if (save_y[slot] < row_feet(row) + 8 &&
            save_y[slot] + save_h[slot] > row_feet(row))
            row_dirty[row] = 1;
    if (rects_overlap(save_bx[slot] * 4, save_y[slot],
                      save_wb[slot] * 4, save_h[slot],
                      bear_x - 1, BANK_FEET - 12, 16, 12))
        bear_dirty = 1;
    if (rects_overlap(save_bx[slot] * 4, save_y[slot],
                      save_wb[slot] * 4, save_h[slot],
                      crab_x - 1, crab_y, 12, 8))
        crab_dirty = 1;
    restore_under(slot);
}

static void draw_entities(int with_hud)
{
    int hx, var, hero_var, hero_on, hero_redo;
    hx = hero_x < 1 ? 1 : hero_x > 117 ? 117 : hero_x;
    hero_on = !(invuln > 0 && ((frame_no >> 2) & 1));
    hero_var = (facing < 0 ? 2 : 0) +
               (run_anim && ((frame_no >> 2) & 1) ? 1 : 0);
    hero_redo = hero_dirty || hero_on != hero_on_drawn ||
        (hero_on && (hx != drawn_hero_x || hero_y != drawn_hero_y ||
                     hero_var != drawn_hero_var));
    if (hero_redo)
        erase_slot(0);
    erase_slot(1);
    erase_slot(4);
    if (with_hud)
        draw_hud(0);
    if (igloo_blocks != drawn_igloo ||
        (igloo_blocks >= IGLU_TOTAL &&
         ((frame_no >> 3) & 1) != drawn_door)) {
        draw_igloo();
        if (bear_x + 15 > 86)
            bear_dirty = 1;
        if (hx > 70 && hero_y < BANK_FEET)
            hero_dirty = 1, hero_redo = 1;
    }
    draw_blocks();
    if (fish_active && fish_x >= 1 && fish_x <= 117) {
        save_under(4, fish_x - 1, fish_y, 4, 8);
        blit_sprite(fish_x - 1, fish_y, 3, 8, spr_fish, fish_vx < 0);
        if (rects_overlap(fish_x - 1, fish_y, 12, 8,
                          crab_x - 1, crab_y, 12, 8))
            crab_dirty = 1;
    }
    var = crab_dir > 0;
    if (crab_dirty || crab_x != drawn_crab_x ||
        var != drawn_crab_var) {
        restore_under(2);
        clear_bytes(crab_x - 1, crab_y, 4, 8, 0x55);
        save_under(2, crab_x - 1, crab_y, 4, 8);
        blit_sprite(crab_x - 1, crab_y, 3, 8, spr_crab, var);
        drawn_crab_x = crab_x;
        drawn_crab_var = var;
        crab_dirty = 0;
    }
    var = bear_dir > 0;
    if (bear_dirty || bear_x != drawn_bear_x ||
        var != drawn_bear_var) {
        restore_under(3);
        clear_bytes(bear_x - 1, BANK_FEET - 12, 5, 12, 0xAA);
        if (bear_x + 15 > 86)
            draw_igloo();
        save_under(3, bear_x - 1, BANK_FEET - 12, 5, 12);
        blit_sprite(bear_x - 1, BANK_FEET - 12, 4, 12, spr_bear,
                    var);
        drawn_bear_x = bear_x;
        drawn_bear_var = var;
        bear_dirty = 0;
    }
    if (bird_wait <= 0 && bird_x >= 1 && bird_x <= 117) {
        save_under(1, bird_x - 1, bird_y, 4, 8);
        blit_sprite(bird_x - 1, bird_y, 3, 8, spr_bird,
                    bird_dir < 0);
        if (rects_overlap(bird_x - 1, bird_y, 12, 8,
                          crab_x - 1, crab_y, 12, 8))
            crab_dirty = 1;
    }
    if (!hero_redo)
        return;
    hero_dirty = 0;
    hero_on_drawn = hero_on;
    drawn_hero_x = hx;
    drawn_hero_y = hero_y;
    drawn_hero_var = hero_var;
    if (!hero_on)
        return;                             /* piscada pos-empurrao */
    save_under(0, hx - 1, hero_y, 4, HERO_H);
    blit_sprite(hx - 1, hero_y, 3, HERO_H,
                hero_var & 1 ? spr_hero2 : spr_hero,
                hero_var & 2);
    if (rects_overlap(hx - 1, hero_y, 12, HERO_H,
                      bear_x - 1, BANK_FEET - 12, 16, 12))
        bear_dirty = 1;
    if (rects_overlap(hx - 1, hero_y, 12, HERO_H,
                      crab_x - 1, crab_y, 12, 8))
        crab_dirty = 1;
}

static int boxes_overlap(int x1, int y1, int w1, int h1,
                         int x2, int y2, int w2, int h2)
{
    return x1 < x2 + w2 && x2 < x1 + w1 &&
           y1 < y2 + h2 && y2 < y1 + h1;
}

static void add_score(int points)
{
    score = (unsigned int)((int)score + points);
    if (score > 60000U)
        score = 60000U;
    if ((int)score >= next_extra) {     /* vida extra */
        next_extra += 5000;
        if (lives < 5)
            lives++;
        sfx_start(7);
    }
}

/* ---------------- logica do jogo -------------------------------- */
static int temp_start(void)
{
    int t = 95 - level * 5;
    return t < 50 ? 50 : t;
}

static void reset_enemies(void)
{
    bird_x = -14; bird_y = 50; bird_dir = 1; bird_wait = 90;
    bird_phase = 0;
    crab_x = 96; crab_y = row_feet(2) - 8; crab_dir = -1;
    crab_wait = 0;
    bear_x = 66; bear_dir = 1; bear_wait = 0;
    fish_active = 0; fish_timer = 60; fish_x = 0; fish_y = 0;
}

static void reset_level(void)
{
    int row;
    blocks_mask = 0;
    igloo_blocks = 0;
    temp_left = temp_start();
    temp_timer = 0;
    for (row = 0; row < NROWS; row++)
        row_offset_fp[row] = row * 37 * 16;
    hero_x = 10; hero_y = BANK_FEET - HERO_H;
    grounded_row = -1;
    facing = 1; hero_vy = 0; air_vx = 0; invuln = 0;
    carry_acc = 0; ignore_row = -1; ignore_bank = 0;
    reset_enemies();
    draw_scene();
}

/* pisou num bloco: muda de cor e soma ao iglu (uma vez por bloco) */
static void step_on_block(int row, int i)
{
    int bit = 1 << (row * 3 + i);
    if (blocks_mask & bit)
        return;
    blocks_mask |= bit;
    row_dirty[row] = 1;
    if (igloo_blocks < IGLU_TOTAL)
        igloo_blocks++;
    add_score(20);
    sfx_start(2);
}

/* devolve: 0 normal, 1 morreu (agua/urso/caranguejo), 2 entrou
 * no iglu completo, 3 congelou */
static int update_hero(int input, int jump_edge, int down_edge)
{
    int cx, feet, prev_feet, vx, row, i;
    run_anim = 0;

    vx = 0;
    if (input & MOVE_LEFT) { vx = -2; facing = -1; }
    if (input & MOVE_RIGHT) { vx = 2; facing = 1; }

    if (grounded_row >= -1) {           /* margem ou bloco */
        if (jump_edge) {                /* pula p/ cima */
            hero_vy = grounded_row == -1 ? -6 : -7;
            grounded_row = -2;
            air_vx = vx;
            ignore_row = -1; ignore_bank = 0;
            jumps_count++;
            sfx_start(1);
        } else if (down_edge) {         /* salta p/ baixo */
            ignore_bank = (grounded_row == -1);
            ignore_row = grounded_row;
            grounded_row = -2;
            hero_vy = -3;
            air_vx = vx;
            jumps_count++;
            sfx_start(1);
        } else {
            if (vx != 0)
                run_anim = 1;
            hero_x += vx;
            if (grounded_row == -1) {   /* margem: nao sai da tela */
                if (hero_x < 0) hero_x = 0;
                if (hero_x > 118) hero_x = 118;
                hero_y = BANK_FEET - HERO_H;
                cx = hero_x + HERO_W / 2;
                if (igloo_blocks >= IGLU_TOTAL &&
                    cx >= 101 && cx <= 115)
                    return 2;           /* entrou no iglu! */
            } else {                    /* bloco: deriva junto */
                row = grounded_row;
                carry_acc += row_dir[row] * drift_speed(row);
                while (carry_acc >= 16) { hero_x++; carry_acc -= 16; }
                while (carry_acc <= -16) { hero_x--; carry_acc += 16; }
                if (hero_x < -8) hero_x = 124;      /* da a volta */
                if (hero_x > 124) hero_x = -8;
                hero_y = row_feet(row) - HERO_H;
                cx = hero_x + HERO_W / 2;
                i = block_under(row, cx);
                if (i < 0) {            /* bloco escapou: cai */
                    grounded_row = -2;
                    hero_vy = 1;
                    air_vx = 0;
                    ignore_row = -1; ignore_bank = 0;
                } else {
                    step_on_block(row, i);
                }
            }
            return 0;
        }
    }

    /* no ar */
    if (vx != 0)
        air_vx = vx;
    hero_x += air_vx;
    if (hero_x < -8) hero_x = 124;
    if (hero_x > 124) hero_x = -8;
    prev_feet = hero_y + HERO_H;
    hero_y += hero_vy;
    if (hero_vy < 6)
        hero_vy++;
    feet = hero_y + HERO_H;
    cx = hero_x + HERO_W / 2;
    if (ignore_bank && feet > BANK_FEET + 8)
        ignore_bank = 0;
    if (ignore_row >= 0 && feet > row_feet(ignore_row) + 10)
        ignore_row = -1;
    if (hero_vy >= 0) {                 /* caindo: procura apoio */
        if (!ignore_bank && prev_feet <= BANK_FEET &&
            feet >= BANK_FEET) {
            grounded_row = -1;
            hero_y = BANK_FEET - HERO_H;
            hero_vy = 0; air_vx = 0; carry_acc = 0;
            cx = hero_x + HERO_W / 2;
            if (igloo_blocks >= IGLU_TOTAL &&
                cx >= 101 && cx <= 115)
                return 2;
            return 0;
        }
        for (row = 0; row < NROWS; row++) {
            int rf = row_feet(row);
            if (row == ignore_row)
                continue;
            if (prev_feet <= rf && feet >= rf) {
                i = block_under(row, cx);
                if (i >= 0) {
                    grounded_row = row;
                    hero_y = rf - HERO_H;
                    hero_vy = 0; air_vx = 0; carry_acc = 0;
                    step_on_block(row, i);
                    return 0;
                }
            }
        }
        if (feet >= 162)
            return 1;                   /* caiu na agua gelada */
    }
    return 0;
}

static void update_world(void)
{
    drift_rows();

    /* ave: cruza a tela ondulando; empurra o esquimo */
    if (bird_wait > 0) {
        bird_wait--;
    } else {
        bird_phase++;
        bird_x += bird_dir * (level >= 4 ? 3 : 2);
        bird_y = 48 + ((bird_phase >> 2) & 15);
        if (bird_y > 56)
            bird_y = 112 - bird_y;
        if (bird_x > 132 || bird_x < -16) {
            bird_dir = -bird_dir;
            bird_x = bird_dir > 0 ? -14 : 130;
            bird_wait = 120 + (rand_next() % 120);
        }
    }
    /* caranguejo: patrulha a 3a fileira */
    if (++crab_wait >= (level >= 5 ? 2 : 3)) {
        crab_wait = 0;
        crab_x += crab_dir;
        if (crab_x < 2) { crab_x = 2; crab_dir = 1; }
        if (crab_x > 114) { crab_x = 114; crab_dir = -1; }
    }
    crab_y = row_feet(2) - 8;
    /* urso: guarda a margem, perto do iglu */
    if (++bear_wait >= 4) {
        bear_wait = 0;
        bear_x += bear_dir;
        if (bear_x < 52) { bear_x = 52; bear_dir = 1; }
        if (bear_x > 68) { bear_x = 68; bear_dir = -1; }
    }
    /* peixe: pula em arco entre as fileiras */
    if (fish_active && fish_x >= 1 && fish_x <= 117) {
        int arc;
        fish_phase++;
        fish_x += fish_vx;
        arc = fish_phase < 18 ? fish_phase : 36 - fish_phase;
        fish_y = fish_base_y - arc - 4;
        if (fish_phase >= 36 || fish_x < -12 || fish_x > 128) {
            fish_active = 0;
            fish_timer = 70 + (rand_next() % 90);
        }
    } else if (--fish_timer <= 0) {
        fish_active = 1;
        fish_phase = 0;
        fish_x = 10 + (rand_next() % 100);
        fish_vx = (rand_next() & 1) ? 1 : -1;
        fish_base_y = row_feet(rand_next() % NROWS) + 12;
        fish_y = fish_base_y - 4;
    }
    /* termometro caindo */
    if (++temp_timer >= 14) {
        temp_timer = 0;
        if (temp_left > 0)
            temp_left--;
    }
    if (invuln > 0)
        invuln--;
}

/* colisoes com bichos e peixe; devolve 1 se morreu */
static int check_collisions(void)
{
    if (fish_active &&
        boxes_overlap(hero_x, hero_y, HERO_W, HERO_H,
                      fish_x, fish_y, 11, 8)) {
        fish_active = 0;
        fish_timer = 70 + (rand_next() % 90);
        fish_caught++;
        add_score(100);
        temp_left += 6;                 /* peixe esquenta */
        if (temp_left > TEMP_MAX)
            temp_left = TEMP_MAX;
        sfx_start(3);
    }
    if (invuln > 0)
        return 0;
    if (bird_wait <= 0 &&
        boxes_overlap(hero_x + 1, hero_y + 1, HERO_W - 2,
                      HERO_H - 2, bird_x + 1, bird_y + 1, 10, 6)) {
        /* ave empurra: voo curto na direcao dela */
        pushes_count++;
        grounded_row = -2;
        hero_vy = -3;
        air_vx = bird_dir * 3;
        facing = bird_dir;
        ignore_row = -1; ignore_bank = 0;
        invuln = 50;
        sfx_start(5);
        return 0;
    }
    if (boxes_overlap(hero_x + 1, hero_y + 4, HERO_W - 2,
                      HERO_H - 4, crab_x + 1, crab_y + 2, 10, 6))
        return 1;                       /* caranguejo mata */
    if (boxes_overlap(hero_x + 1, hero_y + 2, HERO_W - 2,
                      HERO_H - 2, bear_x + 1, BANK_FEET - 11,
                      14, 11))
        return 1;                       /* urso mata */
    return 0;
}

static void banner(const char *line1, const char *line2, int frames)
{
    int i;
    rect_fast(14, 76, 100, 40, COL_BUFF);
    rect_fast(16, 78, 96, 36, COL_MAGENTA);
    draw_text_c(86, line1, COL_BUFF, 2);
    if (line2)
        draw_text_c(104, line2, COL_CYAN, 1);
    for (i = 0; i < frames; i++) {
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static void death_animation(int sink)
{
    int i;
    sfx_start(sink ? 6 : 4);
    for (i = 0; i < 40; i++) {
        if (sink && hero_y < 168)
            hero_y++;
        draw_entities(0);
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

/* joga ate acabar as vidas */
static void play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;

    score = 0;
    lives = 3;
    level = 1;
    jumps_count = 0;
    fish_caught = 0;
    deaths_count = 0;
    pushes_count = 0;
    next_extra = 5000;
    rng_state = (unsigned int)(ticks | 1);
    reset_level();

    while (lives > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;

        input = read_input();
        for (step = 0; step < dt && result == 0; step++) {
            int jump_edge = step == 0 &&
                ((input & (MOVE_UP | MOVE_FIRE)) &&
                 !(prev_input & (MOVE_UP | MOVE_FIRE)));
            int down_edge = step == 0 &&
                ((input & MOVE_DOWN) &&
                 !(prev_input & MOVE_DOWN));
            result = update_hero(input, jump_edge, down_edge);
            if (result == 0) {
                update_world();
                if (check_collisions())
                    result = 1;
                else if (temp_left <= 0)
                    result = 3;         /* congelou */
            }
        }
        prev_input = input;

        if (result == 2) {              /* fase completa! */
            int bonus = 500 + temp_left * 5;
            draw_entities(1);
            add_score(bonus);
            sfx_start(7);
            banner("FASE OK!", "BONUS DO TERMOMETRO", 55);
            level++;
            reset_level();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        if (result == 1 || result == 3) {
            lives--;
            deaths_count++;
            draw_hud(0);
            death_animation(result == 1 && hero_y > 120);
            if (lives <= 0)
                return;
            /* renasce na margem; iglu e blocos ficam */
            hero_x = 10; hero_y = BANK_FEET - HERO_H;
            grounded_row = -1;
            hero_vy = 0; air_vx = 0; invuln = 60;
            if (result == 3 || temp_left < 30)
                temp_left = temp_start();
            reset_enemies();
            draw_scene();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        draw_entities(1);
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- modo de jogo ---------------- */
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


/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    score = 0; lives = 3; level = 1;
    temp_left = temp_start();
    blocks_mask = 0x0AAA;               /* alguns blocos pisados */
    igloo_blocks = 8;
    hero_x = 16; hero_y = BANK_FEET - HERO_H;
    grounded_row = -1; facing = 1; invuln = 0; run_anim = 0;
    reset_enemies();
    bird_wait = 0; bird_x = 30; bird_y = 52; bird_dir = 1;
    {
        int row;
        for (row = 0; row < NROWS; row++)
            row_offset_fp[row] = row * 37 * 16;
    }
    draw_scene();
    rect_fast(0, 0, 128, HUD_H, COL_MAGENTA);
    draw_text_c(2, "FROSTBITE", COL_ORANGE, 2);
    draw_text_c(1, "FROSTBITE", COL_BUFF, 2);
    draw_entities(0);
    rect_fast(4, 146, 120, 32, COL_MAGENTA);
    draw_text_c(150, "PISE NOS 12 BLOCOS E", COL_BUFF, 1);
    draw_text_c(158, "ENTRE NO IGLU ANTES DE", COL_BUFF, 1);
    draw_text_c(166, "CONGELAR - PEIXE ESQUENTA", COL_CYAN, 1);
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
        if ((frame_no & 1) == 0) {      /* gelo derivando, ave voando */
            drift_rows();
            bird_phase++;
            bird_x += 2;
            bird_y = 48 + ((bird_phase >> 2) & 15);
            if (bird_y > 56)
                bird_y = 112 - bird_y;
            if (bird_x > 130)
                bird_x = -14;
            crab_x += crab_dir;
            if (crab_x < 2) { crab_x = 2; crab_dir = 1; }
            if (crab_x > 114) { crab_x = 114; crab_dir = -1; }
            draw_entities(0);
        }
        if ((frame_no & 15) == 0) {
            rect_fast(0, 180, 128, 12, COL_MAGENTA);
            if ((frame_no >> 4) & 1)
                draw_text_c(183, "M TECLADO - FOGO JOYSTICK",
                            COL_BUFF, 1);
            else
                draw_text_c(183, "MARCELO COELHO SILVA",
                            COL_CYAN, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 52, 100, 84, COL_BUFF);
    rect_fast(16, 54, 96, 80, COL_MAGENTA);
    draw_text_c(64, "FIM DE JOGO", COL_ORANGE, 2);
    draw_text_c(62, "FIM DE JOGO", COL_BUFF, 2);
    draw_text(30, 86, "PONTOS", COL_CYAN, 1);
    draw_num(58, 86, score, 6, COL_BUFF);
    draw_text(30, 96, "FASE", COL_CYAN, 1);
    draw_num(50, 96, (unsigned int)level, 2, COL_BUFF);
    draw_text(30, 106, "RECORDE", COL_CYAN, 1);
    draw_num(62, 106, hi_score, 6, COL_BUFF);
    if (score >= hi_score && score > 0)
        draw_text_c(118, "NOVO RECORDE!", COL_ORANGE, 1);
    draw_text_c(126, "FOGO VOLTA", COL_CYAN, 1);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        frame_no++;
    }
}

int main(void)
{
    hi_score = 0;
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, 0x9A);           /* MC6847 CG6, CSS=1 */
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

/*
 * YARS' REVENGE MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da mosca Yar contra o Qotile:
 * zona neutra no meio (protege do tiro guiado, mas impede
 * atirar), escudo de celulas protegendo o Qotile, tiro normal
 * corroendo o escudo, comer celulas encostando no escudo para
 * carregar o canhao Zorlon (tiro unico que atravessa tudo, mata
 * o Qotile e tambem o Yar se acertar), tiro guiado que persegue
 * o Yar e o redemoinho (Swirl) que voa em direcao a ele.
 * Nenhum codigo, grafico ou som do cartucho original foi copiado;
 * desenhos e sons sao originais, feitos para o MC-1000.
 * Credito: Marcelo Coelho Silva.
 * Sequencia 02 do conjunto MC 1000 Software (n. 6 do catalogo
 * dos 100 principais do Atari 2600), pedido de 2026-12-18.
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
 *    a cena e de objetos grandes numa tela so, sem linhas finas
 *    que pedissem resolucao, e a leitura do jogo e por cor --
 *    zona neutra verde cintilante, escudo mudando de cor a cada
 *    fase, Yar amarelo, Qotile e tiro guiado vermelhos sobre o
 *    fundo azul do espaco. Em RG6 tudo isso viraria branco sobre
 *    preto e o escudo nao mudaria de cor entre fases.
 *  - Desenho incremental: cena desenhada uma vez por fase;
 *    entidades com save-under (bytes da VRAM sob cada sprite
 *    guardados antes de desenhar e restaurados ao apagar);
 *    celulas do escudo e zona neutra redesenhadas so quando
 *    mudam. Nada de apagar a tela toda a cada quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco atira). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: direcoes voam o Yar; fogo atira (ou dispara o
 * Zorlon quando carregado). Na zona neutra nao da para atirar.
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
#define COL_BLUE    2          /* fundo: azul do espaco */
#define COL_RED     3

#define HUD_H       14
#define PLAY_TOP    16
#define PLAY_BOT    188
#define NEUT_X0     46          /* zona neutra: x 46..59 */
#define NEUT_X1     60
#define SH_COLS     6           /* escudo: 6x14 celulas de 4x8 */
#define SH_ROWS     14
#define SH_X        88          /* x 88..111 */
#define SH_Y        42          /* y 42..153 (+ oscilacao) */
#define QOT_X       116
#define QOT_Y       91          /* centro y = 98, como o escudo */
#define YAR_W       12
#define YAR_H       10

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* plot/rect_fast/blit_sprite em assembly, reaproveitados do
 * Freeway v2 / Pitfall! (mesmo formato CG6 2 bits/pixel) */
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
    {'J', {7,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'W', {5,5,7,7,5}}, {'X', {5,5,2,5,5}},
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

/* ---------------- sprites originais (mascara+dados) ---------- */
static const unsigned char spr_yar[] = { 0x30,0x00,0x00,0x00,0x0C,0x00,0x3C,0x00,0x3C,0x14,0x3C,0x00,0x0C,0x00,0xFF,0x55,0x30,0x00,0x03,0x01,0xFF,0x55,0xC0,0x40,0x0F,0x05,0xFF,0x55,0xFC,0x5C,0x3F,0x15,0xFF,0x55,0xFF,0x7F,0x0F,0x05,0xFF,0x55,0xFC,0x5C,0x03,0x01,0xFF,0x55,0xC0,0x40,0x0C,0x00,0xFF,0x55,0x30,0x00,0x3C,0x00,0x3C,0x14,0x3C,0x00 }; /* 12x10 wb=3 */
static const unsigned char spr_yar2[] = { 0x00,0x00,0x00,0x00,0x00,0x00,0x03,0x01,0xFF,0x55,0xC0,0x40,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x3F,0x05,0xFF,0x55,0xFC,0x5C,0xFF,0x05,0xFF,0x55,0xFF,0x5F,0xFF,0x05,0xFF,0x55,0xFF,0x5F,0x3F,0x05,0xFF,0x55,0xFC,0x5C,0x0F,0x05,0xFF,0x55,0xF0,0x50,0x03,0x01,0xFF,0x55,0xC0,0x40,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 12x10 wb=3 */
static const unsigned char spr_qotile[] = { 0x00,0x00,0xFF,0xFF,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x3F,0x3D,0xFF,0x7D,0xFC,0x7C,0x3F,0x3D,0xFF,0xFF,0xFC,0x7C,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFD,0xFF,0x55,0xFF,0x7F,0x3F,0x3D,0xFF,0xFF,0xFC,0x7C,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0xFF,0xFF,0xFF,0x55,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x3F,0x3F,0x3C,0x3C,0xFC,0xFC,0x3C,0x3C,0x3C,0x3C,0x3C,0x3C,0xF0,0xF0,0x3C,0x3C,0x0F,0x0F,0xC0,0xC0,0x3C,0x3C,0x03,0x03 }; /* 12x14 wb=3 */
static const unsigned char spr_swirl[] = { 0x00,0x00,0xFF,0x55,0x00,0x00,0x0F,0x05,0xFF,0xFF,0xF0,0x50,0x3F,0x1F,0x00,0x00,0xFC,0xF4,0x3C,0x1C,0xFF,0x55,0x3C,0x34,0xF3,0x71,0xFF,0xFF,0xCF,0x4D,0xF3,0x71,0xC3,0xC3,0xCF,0x4D,0xF3,0x71,0xC3,0xC3,0xCF,0x4D,0xF3,0x71,0xFF,0xFF,0xCF,0x4D,0x3C,0x1C,0xFF,0x55,0x3C,0x34,0x3F,0x1F,0x00,0x00,0xFC,0xF4,0x0F,0x05,0xFF,0xFF,0xF0,0x50,0x00,0x00,0xFF,0x55,0x00,0x00 }; /* 12x12 wb=3 */
static const unsigned char spr_swirl2[] = { 0x00,0x00,0xFF,0xFF,0x00,0x00,0x0F,0x0F,0xFF,0x55,0xF0,0xF0,0x3F,0x35,0x00,0x00,0xFC,0x5C,0x3C,0x34,0xFF,0xFF,0x3C,0x1C,0xF3,0xD3,0xFF,0x55,0xCF,0xC7,0xF3,0xD3,0xC3,0x41,0xCF,0xC7,0xF3,0xD3,0xC3,0x41,0xCF,0xC7,0xF3,0xD3,0xFF,0x55,0xCF,0xC7,0x3C,0x34,0xFF,0xFF,0x3C,0x1C,0x3F,0x35,0x00,0x00,0xFC,0x5C,0x0F,0x0F,0xFF,0x55,0xF0,0xF0,0x00,0x00,0xFF,0xFF,0x00,0x00 }; /* 12x12 wb=3 */
static const unsigned char spr_guided[] = { 0x3C,0x14,0x00,0x00,0xFF,0x7F,0xF0,0xF0,0xFF,0x7F,0xFF,0xFF,0x3C,0x14,0x00,0x00 }; /* 8x4 wb=2 */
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

/* ---------------- som (AY-3-8910), efeitos originais ----------
 * Canal A: tons. Ruido no canal C: explosoes.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */

static int sfx_frames;
static int sfx_kind;
/* 1 tiro 2 comer 3 zorlon 4 explosao 5 celula 6 vida extra
 * 7 aviso redemoinho 8 morte 9 fase limpa 10 tiro guiado cai */

static void ay_write(unsigned char reg, unsigned char val)
{
    z80_outp(0x20, reg);
    z80_outp(0x60, val);
}

static void ay_tone(int chan, int period, int vol)
{
    ay_write((unsigned char)(chan * 2),
             (unsigned char)(period & 0xFF));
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
    sfx_frames = (kind == 1) ? 8 : (kind == 2) ? 10 :
                 (kind == 3) ? 24 : (kind == 4) ? 36 :
                 (kind == 5) ? 8 : (kind == 6) ? 48 :
                 (kind == 7) ? 30 : (kind == 8) ? 44 :
                 (kind == 9) ? 54 : 16;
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
        ay_tone(0, 90 + (8 - sfx_frames) * 40, 10);    /* tiro */
    } else if (sfx_kind == 2) {
        ay_tone(0, 320 - (10 - sfx_frames) * 24, 11);  /* comer */
    } else if (sfx_kind == 3) {
        ay_tone(0, 700 - (24 - sfx_frames) * 26, 12);  /* zorlon */
        ay_noise(4, 8);
    } else if (sfx_kind == 4) {
        ay_noise(10, 13);                              /* explosao */
        ay_tone(0, 160 + (36 - sfx_frames) * 10, 9);
    } else if (sfx_kind == 5) {
        ay_tone(0, 500, 10);                           /* celula */
        ay_noise(6, 7);
    } else if (sfx_kind == 6) {
        ay_tone(0, 255 - ((48 - sfx_frames) / 12) * 45, 11);
    } else if (sfx_kind == 7) {
        ay_tone(0, (sfx_frames & 4) ? 180 : 360, 11);  /* aviso */
    } else if (sfx_kind == 8) {
        ay_tone(0, 110 + (44 - sfx_frames) * 13, 12);  /* morte */
        ay_noise(14, 10);
    } else if (sfx_kind == 9) {
        ay_tone(0, 191 - ((54 - sfx_frames) / 9) * 24, 11);
    } else {
        ay_tone(0, 240 + (16 - sfx_frames) * 30, 10);
        ay_noise(8, 8);
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) --- */
int yar_x, yar_y;
unsigned int score;
int lives;
int level;
int shield_cells_left;
int zorlon_ready;
int zorlon_on;
int shot_on;
int guided_on;
int guided_x, guided_y;
int swirl_state;        /* 0 qotile 1 aviso 2 voando */
int swirl_timer;
int swirl_x, swirl_y;
int shots_fired;
int cells_eaten;
int cells_shot;
int qotile_kills;
int deaths;
int in_neutral;

static unsigned int hi_score;
static unsigned int next_extra;
static int frame_no;
static int invuln;
static int eat_cooldown;
static unsigned char shield[SH_ROWS][SH_COLS];
static int shield_color;
static int shield_off;          /* oscilacao vertical (fase 3+) */
static int shot_x, shot_y;
static int zorlon_x, zorlon_y, zorlon_grace;
static int guided_x8, guided_y8, guided_vx, guided_vy;
static int guided_timer;
static int swirl_vx, swirl_vy, swirl_x8, swirl_y8;
static int boom_x, boom_y;      /* centro da explosao */

/* save-under: bytes da VRAM sob cada entidade, restaurados ao
 * apagar (desenho incremental, sem repintar o fundo) */
#define NSAVE 5
static unsigned char buf_yar[40], buf_qot[56], buf_guided[16],
                     buf_shot[8], buf_zorlon[24];
static unsigned char *save_buf[NSAVE] = {
    buf_yar, buf_qot, buf_guided, buf_shot, buf_zorlon
};
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_on[NSAVE];
#define SLOT_YAR 0
#define SLOT_QOT 1
#define SLOT_GUIDED 2
#define SLOT_SHOT 3
#define SLOT_ZORLON 4

static void save_under(int slot, int x, int y, int h)
{
    int bx = x >> 2, r;
    unsigned char *dst = save_buf[slot];
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx > 28) bx = 28;
    if (y < 0) y = 0;
    if (y + h > 192) h = 192 - y;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    save_h[slot] = (unsigned char)h;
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

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static void add_score(unsigned int n)
{
    score += n;
    while (score >= next_extra) {
        next_extra += 10000U;
        if (lives < 9)
            lives++;
        sfx_start(6);                   /* vida extra */
    }
    mirror_score();
}

/* ---------------- escudo e zona neutra ----------------------- */

static const unsigned char shield_colors[4] = {
    COL_RED, COL_GREEN, COL_YELLOW, COL_RED
};

static int shield_cell_present(int c, int r)
{
    if (c < 0 || c >= SH_COLS || r < 0 || r >= SH_ROWS)
        return 0;
    return shield[r][c];
}

static void draw_shield_cell(int c, int r)
{
    int x = SH_X + c * 4;
    int y = SH_Y + shield_off + r * 8;
    if (shield[r][c]) {
        rect_fast(x, y, 3, 7, (unsigned char)shield_color);
        plot(x, y, COL_YELLOW);
        plot(x + 2, y + 6, COL_BLUE);
    } else {
        rect_fast(x, y, 4, 8, COL_BLUE);
    }
}

static void draw_shield(void)
{
    int c, r;
    rect_fast(SH_X, SH_Y - 6, SH_COLS * 4, SH_ROWS * 8 + 12,
              COL_BLUE);
    for (r = 0; r < SH_ROWS; r++)
        for (c = 0; c < SH_COLS; c++)
            if (shield[r][c])
                draw_shield_cell(c, r);
}

static void setup_shield(void)
{
    int c, r, pat = (level - 1) & 3;
    shield_color = shield_colors[pat];
    shield_cells_left = 0;
    for (r = 0; r < SH_ROWS; r++)
        for (c = 0; c < SH_COLS; c++) {
            int on = 1;
            if (pat == 1)               /* furos em xadrez esparso */
                on = ((r + c * 2) % 4) != 0;
            else if (pat == 2) {        /* cunha: cantos abertos */
                int d = r - 6;
                if (d < 0) d = -d;
                on = c >= (d > 3 ? d - 3 : 0);
            } else if (pat == 3)        /* colunas com respiros */
                on = !((c & 1) && (r % 3) == 2);
            shield[r][c] = (unsigned char)on;
            if (on)
                shield_cells_left++;
        }
    shield_off = 0;
}

/* remove uma celula; devolve 1 se havia celula */
static int remove_shield_cell(int c, int r)
{
    if (!shield_cell_present(c, r))
        return 0;
    shield[r][c] = 0;
    shield_cells_left--;
    draw_shield_cell(c, r);
    return 1;
}

/* celula sob um ponto, ou -1; c/r devolvidos por ponteiro */
static int shield_at_point(int x, int y, int *cp, int *rp)
{
    int c, r;
    if (x < SH_X || x >= SH_X + SH_COLS * 4)
        return 0;
    c = (x - SH_X) >> 2;
    r = (y - SH_Y - shield_off) >> 3;
    if (y < SH_Y + shield_off || r >= SH_ROWS)
        return 0;
    *cp = c;
    *rp = r;
    return shield[r][c];
}

static void draw_neutral(int phase)
{
    int x, y;
    rect_fast(NEUT_X0, PLAY_TOP, NEUT_X1 - NEUT_X0,
              PLAY_BOT - PLAY_TOP, COL_BLUE);
    for (y = PLAY_TOP + 2; y < PLAY_BOT - 2; y += 6)
        for (x = NEUT_X0 + 2; x < NEUT_X1 - 2; x += 5) {
            int yy = y + ((x + phase) % 3);
            rect_fast(x, yy, 2, 3, COL_GREEN);
        }
    rect_fast(NEUT_X0, PLAY_TOP, 1, PLAY_BOT - PLAY_TOP,
              COL_YELLOW);
    rect_fast(NEUT_X1 - 1, PLAY_TOP, 1, PLAY_BOT - PLAY_TOP,
              COL_YELLOW);
}

static void draw_stars(void)
{
    int i;
    for (i = 0; i < 40; i++) {
        int x = (i * 37 + 11) % 84;
        int y = PLAY_TOP + 4 + (i * 53 + 7) % 164;
        if (x >= NEUT_X0 - 2 && x < NEUT_X1 + 2)
            x = NEUT_X1 + 4 + (i % 18);
        plot(x, y, (i & 3) ? COL_YELLOW : COL_GREEN);
    }
}

/* ---------------- HUD ---------------------------------------- */

static int hud_score, hud_lives, hud_level, hud_zorlon;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 4, "PONTOS", COL_GREEN, 1);
        draw_text(58, 4, "VIDAS", COL_GREEN, 1);
        draw_text(96, 4, "FASE", COL_GREEN, 1);
        hud_score = hud_lives = hud_level = hud_zorlon = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 4, 24, 5, COL_BLUE);
        draw_num(28, 4, score, 6, COL_YELLOW);
        mirror_score();
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(80, 3, 14, 7, COL_BLUE);
        for (i = 0; i < lives && i < 4; i++) {
            rect_fast(80 + i * 4, 4, 3, 2, COL_YELLOW);
            rect_fast(80 + i * 4, 6, 3, 2, COL_GREEN);
        }
        if (lives > 4)
            draw_num(80, 4, (unsigned int)lives, 1, COL_YELLOW);
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(116, 4, 8, 5, COL_BLUE);
        draw_num(116, 4, (unsigned int)level, 2, COL_YELLOW);
    }
    if (zorlon_ready != hud_zorlon) {
        hud_zorlon = zorlon_ready;
        rect_fast(2, HUD_H, 30, 6, COL_BLUE);
        if (zorlon_ready)
            draw_text(2, HUD_H, "ZORLON!", COL_RED, 1);
    }
}

static void draw_scene(void)
{
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_stars();
    draw_neutral(frame_no & 3);
    draw_shield();
    draw_hud(1);
}

/* ---------------- entidades: apagar / desenhar --------------- */

static void erase_entities(void)
{
    restore_under(SLOT_YAR);
    restore_under(SLOT_QOT);
    restore_under(SLOT_ZORLON);
    restore_under(SLOT_GUIDED);
    restore_under(SLOT_SHOT);
}

static void draw_entities(void)
{
    if (shot_on) {
        save_under(SLOT_SHOT, shot_x, shot_y, 2);
        rect_fast(shot_x, shot_y, 6, 2, COL_YELLOW);
    }
    if (guided_on) {
        save_under(SLOT_GUIDED, guided_x, guided_y, 4);
        blit_sprite(guided_x, guided_y, 2, 4, spr_guided, 0);
    }
    if (zorlon_on) {
        save_under(SLOT_ZORLON, zorlon_x, zorlon_y, 6);
        rect_fast(zorlon_x, zorlon_y, 12, 6, COL_GREEN);
        rect_fast(zorlon_x, zorlon_y + 2, 12, 2, COL_YELLOW);
        rect_fast(zorlon_x + 9, zorlon_y + 1, 3, 4, COL_RED);
    }
    if (swirl_state == 0) {
        save_under(SLOT_QOT, QOT_X, QOT_Y, 14);
        blit_sprite(QOT_X, QOT_Y, 3, 14, spr_qotile, 0);
    } else if (swirl_state == 1) {
        /* aviso: Qotile piscando virando redemoinho */
        save_under(SLOT_QOT, QOT_X - 2, QOT_Y, 14);
        if ((frame_no >> 2) & 1)
            blit_sprite(QOT_X - 2, QOT_Y + 1, 3, 12, spr_swirl, 0);
        else
            blit_sprite(QOT_X, QOT_Y, 3, 14, spr_qotile, 0);
    } else {
        save_under(SLOT_QOT, swirl_x, swirl_y, 12);
        blit_sprite(swirl_x, swirl_y, 3, 12,
                    ((frame_no >> 2) & 1) ? spr_swirl : spr_swirl2,
                    0);
    }
    if (!(invuln > 0 && ((frame_no >> 2) & 1))) {
        save_under(SLOT_YAR, yar_x, yar_y, YAR_H);
        blit_sprite(yar_x, yar_y, 3, YAR_H,
                    ((frame_no >> 3) & 1) ? spr_yar2 : spr_yar, 0);
    }
}

static int overlap(int ax, int ay, int aw, int ah,
                   int bx, int by, int bw, int bh)
{
    return ax < bx + bw && ax + aw > bx &&
           ay < by + bh && ay + ah > by;
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* ---------------- fase e logica ------------------------------ */

static void reset_yar(void)
{
    yar_x = 8;
    yar_y = 93;
    invuln = 60;
    zorlon_ready = 0;
    shot_on = 0;
    zorlon_on = 0;
    guided_on = 0;
    guided_timer = 90;
    eat_cooldown = 0;
    in_neutral = 0;
}

static void setup_level(void)
{
    setup_shield();
    swirl_state = 0;
    swirl_timer = 420 - level * 30;
    if (swirl_timer < 240)
        swirl_timer = 240;
    swirl_x = QOT_X - 2;
    swirl_y = QOT_Y + 1;
    reset_yar();
}

/* comer celula encostando no escudo: 1 celula a cada 5 passos,
 * carrega o Zorlon */
static void try_eat(void)
{
    int c0, c1, r0, r1, c, r;
    if (eat_cooldown > 0) {
        eat_cooldown--;
        return;
    }
    c0 = clampi((yar_x - SH_X) >> 2, 0, SH_COLS - 1);
    c1 = clampi((yar_x + YAR_W - 1 - SH_X) >> 2, 0, SH_COLS - 1);
    r0 = clampi((yar_y - SH_Y - shield_off) >> 3, 0, SH_ROWS - 1);
    r1 = clampi((yar_y + YAR_H - 1 - SH_Y - shield_off) >> 3,
                0, SH_ROWS - 1);
    if (yar_x + YAR_W <= SH_X || yar_x >= SH_X + SH_COLS * 4 ||
        yar_y + YAR_H <= SH_Y + shield_off ||
        yar_y >= SH_Y + shield_off + SH_ROWS * 8)
        return;
    for (c = c0; c <= c1; c++)
        for (r = r0; r <= r1; r++)
            if (shield[r][c] &&
                overlap(yar_x, yar_y, YAR_W, YAR_H,
                        SH_X + c * 4, SH_Y + shield_off + r * 8,
                        4, 8)) {
                remove_shield_cell(c, r);
                cells_eaten++;
                zorlon_ready = 1;
                eat_cooldown = 5;
                add_score(100);
                sfx_start(2);
                return;
            }
}

static void fire_weapon(void)
{
    if (in_neutral)
        return;                 /* zona neutra impede atirar */
    if (zorlon_ready && !zorlon_on) {
        zorlon_ready = 0;
        zorlon_on = 1;
        zorlon_x = 0;
        zorlon_y = yar_y + YAR_H / 2 - 3;
        zorlon_grace = 9;       /* tempo de sair da linha */
        shots_fired++;
        sfx_start(3);
    } else if (!shot_on && !zorlon_ready) {
        shot_on = 1;
        shot_x = yar_x + YAR_W;
        shot_y = yar_y + YAR_H / 2 - 1;
        shots_fired++;
        sfx_start(1);
    }
}

/* devolve 0 segue, 1 Yar morreu, 2 Qotile destruido */
static int update_step(int input, int fire_edge)
{
    int c, r;
    /* --- Yar --- */
    if (input & MOVE_LEFT)  yar_x -= 2;
    if (input & MOVE_RIGHT) yar_x += 2;
    if (input & MOVE_UP)    yar_y -= 2;
    if (input & MOVE_DOWN)  yar_y += 2;
    yar_x = clampi(yar_x, 0, 116);
    yar_y = clampi(yar_y, PLAY_TOP, PLAY_BOT - YAR_H);
    in_neutral = (yar_x + YAR_W / 2 >= NEUT_X0 &&
                  yar_x + YAR_W / 2 < NEUT_X1);
    if (invuln > 0)
        invuln--;
    try_eat();
    if (fire_edge)
        fire_weapon();

    /* --- tiro normal: corroi o escudo celula a celula --- */
    if (shot_on) {
        shot_x += 4;
        if (shot_x > 126) {
            shot_on = 0;
        } else if (shield_at_point(shot_x + 5, shot_y, &c, &r) ||
                   shield_at_point(shot_x + 5, shot_y + 1, &c, &r)) {
            remove_shield_cell(c, r);
            cells_shot++;
            shot_on = 0;
            add_score(70);
            sfx_start(5);
        } else if (guided_on &&
                   overlap(shot_x, shot_y, 6, 2,
                           guided_x, guided_y, 8, 4)) {
            shot_on = 0;
            guided_on = 0;
            guided_timer = 75;
            add_score(200);
            sfx_start(10);
        } else if (swirl_state == 0 &&
                   overlap(shot_x, shot_y, 6, 2,
                           QOT_X, QOT_Y, 12, 14)) {
            shot_on = 0;        /* so o Zorlon mata o Qotile */
            sfx_start(5);
        }
    }

    /* --- canhao Zorlon: atravessa tudo --- */
    if (zorlon_on) {
        int c0, c1, r0, r1;
        zorlon_x += 2;
        if (zorlon_grace > 0)
            zorlon_grace--;
        c0 = clampi((zorlon_x - SH_X) >> 2, 0, SH_COLS - 1);
        c1 = clampi((zorlon_x + 11 - SH_X) >> 2, 0, SH_COLS - 1);
        r0 = clampi((zorlon_y - SH_Y - shield_off) >> 3,
                    0, SH_ROWS - 1);
        r1 = clampi((zorlon_y + 5 - SH_Y - shield_off) >> 3,
                    0, SH_ROWS - 1);
        if (zorlon_x + 12 > SH_X && zorlon_x < SH_X + SH_COLS * 4)
            for (c = c0; c <= c1; c++)
                for (r = r0; r <= r1; r++)
                    if (remove_shield_cell(c, r)) {
                        cells_shot++;
                        add_score(70);
                    }
        if (guided_on &&
            overlap(zorlon_x, zorlon_y, 12, 6,
                    guided_x, guided_y, 8, 4)) {
            guided_on = 0;
            guided_timer = 75;
            add_score(200);
            sfx_start(10);
        }
        if (swirl_state == 2 &&
            overlap(zorlon_x, zorlon_y, 12, 6,
                    swirl_x, swirl_y, 12, 12)) {
            boom_x = swirl_x + 6;
            boom_y = swirl_y + 6;
            zorlon_on = 0;
            add_score(2000);    /* redemoinho destruido: bonus */
            return 2;
        }
        if (swirl_state != 2 &&
            overlap(zorlon_x, zorlon_y, 12, 6,
                    QOT_X, QOT_Y, 12, 14)) {
            boom_x = QOT_X + 6;
            boom_y = QOT_Y + 7;
            zorlon_on = 0;
            add_score(1000);
            return 2;
        }
        if (zorlon_grace == 0 &&
            overlap(zorlon_x, zorlon_y, 12, 6,
                    yar_x, yar_y, YAR_W, YAR_H)) {
            boom_x = yar_x + 6;
            boom_y = yar_y + 5;
            zorlon_on = 0;
            return 1;           /* o Zorlon tambem mata o Yar */
        }
        if (zorlon_x > 128)
            zorlon_on = 0;
    }

    /* --- tiro guiado do Qotile: persegue o Yar --- */
    if (!guided_on && swirl_state == 0) {
        if (--guided_timer <= 0) {
            guided_on = 1;
            guided_x = QOT_X - 4;
            guided_y = QOT_Y + 5;
            guided_x8 = guided_x << 3;
            guided_y8 = guided_y << 3;
            guided_vx = -8;
            guided_vy = 0;
        }
    }
    if (guided_on) {
        int spd = 9 + level;
        int dx, dy, dvx, dvy;
        if (spd > 16)
            spd = 16;
        if ((guided_x8 >> 3) != guided_x)
            guided_x8 = guided_x << 3;   /* poke externo (smoke) */
        if ((guided_y8 >> 3) != guided_y)
            guided_y8 = guided_y << 3;
        dx = (yar_x + 6) - (guided_x + 4);
        dy = (yar_y + 5) - (guided_y + 2);
        dvx = clampi(dx * 2, -spd, spd);
        dvy = clampi(dy * 2, -spd, spd);
        if (guided_vx < dvx) guided_vx++;
        else if (guided_vx > dvx) guided_vx--;
        if (guided_vy < dvy) guided_vy++;
        else if (guided_vy > dvy) guided_vy--;
        guided_x8 += guided_vx;
        guided_y8 += guided_vy;
        guided_x = guided_x8 >> 3;
        guided_y = guided_y8 >> 3;
        if (guided_x < -10 || guided_x > 136 ||
            guided_y < PLAY_TOP - 8 || guided_y > PLAY_BOT) {
            guided_on = 0;
            guided_timer = 60;
        } else if (invuln == 0 && !in_neutral &&
                   overlap(guided_x, guided_y, 8, 4,
                           yar_x, yar_y, YAR_W, YAR_H)) {
            boom_x = yar_x + 6;
            boom_y = yar_y + 5;
            guided_on = 0;
            return 1;
        }
        /* na zona neutra o tiro guiado passa sem matar */
    }

    /* --- redemoinho (Swirl) --- */
    if (swirl_state == 0) {
        if (--swirl_timer <= 0) {
            swirl_state = 1;
            swirl_timer = 50;   /* aviso piscando */
            sfx_start(7);
        }
    } else if (swirl_state == 1) {
        if (--swirl_timer <= 0) {
            swirl_state = 2;
            swirl_x = QOT_X - 2;
            swirl_y = QOT_Y + 1;
            swirl_x8 = swirl_x << 3;
            swirl_y8 = swirl_y << 3;
            swirl_vx = -(20 + level * 2);
            if (swirl_vx < -30)
                swirl_vx = -30;
            swirl_vy = clampi((yar_y + 5 - (swirl_y + 6)) * 2,
                              -12, 12);
            sfx_start(3);
        }
    } else {
        if ((frame_no & 3) == 0) {
            int dy = (yar_y + 5) - (swirl_y + 6);
            if (dy > 2 && swirl_vy < 14) swirl_vy++;
            else if (dy < -2 && swirl_vy > -14) swirl_vy--;
        }
        swirl_x8 += swirl_vx;
        swirl_y8 += swirl_vy;
        swirl_x = swirl_x8 >> 3;
        swirl_y = clampi(swirl_y8 >> 3, PLAY_TOP, PLAY_BOT - 12);
        if (swirl_x < -14) {
            swirl_state = 0;    /* errou: Qotile volta */
            swirl_timer = 420 - level * 30;
            if (swirl_timer < 240)
                swirl_timer = 240;
        } else if (invuln == 0 && !in_neutral &&
                   overlap(swirl_x, swirl_y, 12, 12,
                           yar_x, yar_y, YAR_W, YAR_H)) {
            boom_x = yar_x + 6;
            boom_y = yar_y + 5;
            return 1;
        }
        /* a zona neutra tambem protege do redemoinho */
    }

    /* encostar no Qotile mata */
    if (swirl_state == 0 && invuln == 0 &&
        overlap(yar_x, yar_y, YAR_W, YAR_H, QOT_X, QOT_Y, 12, 14)) {
        boom_x = yar_x + 6;
        boom_y = yar_y + 5;
        return 1;
    }
    return 0;
}

static void explosion_anim(void)
{
    int i, r;
    sfx_start(4);
    for (i = 0; i < 36; i++) {
        r = i / 3;
        plot(boom_x - r, boom_y, COL_YELLOW);
        plot(boom_x + r, boom_y, COL_RED);
        plot(boom_x, boom_y - r, COL_YELLOW);
        plot(boom_x, boom_y + r, COL_RED);
        plot(boom_x - r, boom_y - r, COL_GREEN);
        plot(boom_x + r, boom_y + r, COL_YELLOW);
        plot(boom_x - r, boom_y + r, COL_RED);
        plot(boom_x + r, boom_y - r, COL_GREEN);
        if ((i & 3) == 0)
            rect_fast(boom_x - 2, boom_y - 2, 5, 5,
                      (i & 4) ? COL_RED : COL_YELLOW);
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static int play_game(void)
{
    unsigned int last_ticks = ticks;
    int prev_input = 0xFFFF;
    score = 0;
    lives = 3;
    level = 1;
    next_extra = 10000U;
    shots_fired = 0;
    cells_eaten = 0;
    cells_shot = 0;
    qotile_kills = 0;
    deaths = 0;
    setup_level();
    draw_scene();
    draw_entities();
    mirror_score();

    while (lives > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        erase_entities();
        /* escudo oscila na vertical da fase 3 em diante */
        if (level >= 3) {
            int tri = (frame_no >> 3) % 17;
            int off = tri < 9 ? tri - 4 : 12 - tri;
            if (off != shield_off) {
                shield_off = off;
                draw_shield();
            }
        }
        if ((frame_no & 3) == 0)
            draw_neutral((frame_no >> 2) & 3);
        for (step = 0; step < dt && result == 0; step++) {
            int fire_edge = step == 0 &&
                (input & MOVE_FIRE) && !(prev_input & MOVE_FIRE);
            result = update_step(input, fire_edge);
        }
        prev_input = input;
        if (result == 2) {              /* Qotile destruido */
            qotile_kills++;
            draw_entities();
            draw_hud(0);
            explosion_anim();
            level++;
            setup_level();
            draw_scene();
            draw_text_c(84, "FASE", COL_YELLOW, 2);
            draw_num(76, 84, (unsigned int)level, 2, COL_RED);
            draw_entities();
            {
                int i;
                for (i = 0; i < 45; i++) {
                    frame_wait();
                    frame_no++;
                }
            }
            draw_scene();
            draw_entities();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        if (result == 1) {              /* Yar morreu */
            deaths++;
            lives--;
            draw_hud(0);
            explosion_anim();
            if (lives <= 0)
                return 0;
            reset_yar();
            if (swirl_state == 2) {
                swirl_state = 0;
                swirl_timer = 420 - level * 30;
                if (swirl_timer < 240)
                    swirl_timer = 240;
            }
            draw_scene();
            draw_entities();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    return 0;
}

/* ---------------- titulo e fim de jogo ----------------------- */

static void draw_title(void)
{
    score = 0;
    lives = 3;
    level = 1;
    setup_level();
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_stars();
    /* cena: Yar, zona neutra, escudo e Qotile */
    draw_neutral(0);
    draw_shield();
    blit_sprite(14, 93, 3, YAR_H, spr_yar, 0);
    blit_sprite(QOT_X, QOT_Y, 3, 14, spr_qotile, 0);
    /* painel do titulo sobre a cena */
    rect_fast(24, 16, 80, 50, COL_BLUE);
    rect_fast(24, 16, 80, 1, COL_GREEN);
    rect_fast(24, 65, 80, 1, COL_GREEN);
    draw_text_c(22, "YARS", COL_RED, 3);
    draw_text_c(20, "YARS", COL_YELLOW, 3);
    draw_text_c(40, "REVENGE", COL_GREEN, 2);
    draw_text_c(56, "MC-1000", COL_YELLOW, 1);
    rect_fast(0, 158, 128, 34, COL_BLUE);
    draw_text_c(160, "COMA O ESCUDO P/ O ZORLON", COL_YELLOW, 1);
    draw_text_c(168, "ZONA NEUTRA PROTEGE", COL_GREEN, 1);
    draw_text_c(176, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(30, 70, "RECORDE", COL_GREEN, 1);
        draw_num(62, 70, hi_score, 6, COL_YELLOW);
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
        if ((frame_no & 7) == 0) {      /* asas do Yar */
            rect_fast(14, 93, 12, YAR_H, COL_BLUE);
            blit_sprite(14, 93, 3, YAR_H,
                        ((frame_no >> 3) & 1) ? spr_yar2 : spr_yar,
                        0);
        }
        if ((frame_no & 15) == 0) {
            rect_fast(8, 184, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(185, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 86, "PONTOS", COL_GREEN, 1);
    draw_num(58, 86, score, 6, COL_YELLOW);
    draw_text(30, 96, "FASE", COL_GREEN, 1);
    draw_num(58, 96, (unsigned int)level, 2, COL_YELLOW);
    draw_text(30, 106, "RECORDE", COL_GREEN, 1);
    draw_num(62, 106, hi_score, 6, COL_YELLOW);
    if (score >= hi_score && score > 0)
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

/* ---------------- modo de jogo e partida --------------------- */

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

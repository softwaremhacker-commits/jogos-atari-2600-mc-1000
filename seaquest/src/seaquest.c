/*
 * SEAQUEST MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do submarino de resgate: navegar
 * em 8 direcoes sob o mar, torpedear tubaroes e submarinos
 * inimigos, resgatar mergulhadores encostando neles (ate 6 a
 * bordo) e subir a superficie para entregar os resgatados e
 * reabastecer o oxigenio - subir sem nenhum mergulhador a bordo
 * custa uma vida. Nenhum codigo, grafico ou som do cartucho
 * original foi copiado; desenhos e sons sao originais, feitos
 * para o hardware do MC-1000. No 22 do catalogo Top 100 do
 * conjunto MC 1000 Software, pedido de Marcelo Coelho Silva.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall! MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui: a cena e cor pura - agua azul, submarino
 *    amarelo, tubaroes verdes, inimigos e mergulhadores
 *    vermelhos, areia amarela. O RG6/HGR (256x192, 2 cores)
 *    daria resolucao que este jogo nao pede (sprites grandes,
 *    sem linhas finas) e tiraria justamente a cor que separa
 *    amigo, inimigo e resgatado de relance.
 *  - Desenho incremental: fundo desenhado uma vez; a cada quadro
 *    so os retangulos das entidades sao apagados (repondo a faixa
 *    de fundo: ceu/agua/areia) e redesenhados.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco atira). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: 8 direcoes para navegar; fogo dispara torpedo na
 * direcao para a qual o submarino esta virado.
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

#define HUD_H       16
#define SKY_Y       16          /* faixa do ceu: 16..29 */
#define WATER_Y     30          /* linha da agua */
#define SAND_Y      178         /* fundo de areia: 178..191 */
#define SUB_W       20
#define SUB_H       9
#define SURF_Y      24          /* sub_y <= SURF_Y: na superficie */
#define MAX_ENEMY   6
#define MAX_DIVER   4
#define MAX_TORP    2
#define MAX_ETORP   3
#define MAX_BUBBLE  8
#define MAX_ABOARD  6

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
    {'V', {5,5,5,5,2}}, {'W', {5,5,7,7,5}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}},
    {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {':', {0,2,0,2,0}},
    {'+', {0,2,7,2,0}}, {'/', {1,1,2,4,4}},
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

/* ---------------- sprites originais (CG6 empacotado) ----------------
 * Pares mascara/dado de 4 pixels, o formato do blit_sprite
 * (com espelhamento para o outro lado). Desenhos originais:
 * submarino amarelo, tubarao verde, submarino inimigo vermelho,
 * mergulhador de roupa vermelha e capacete amarelo.
 */
static const unsigned char spr_sub[] = { 0x00,0x00,0x0F,0x05,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x0F,0x05,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0x55,0xFF,0x55,0x00,0x00,0x00,0x00,0x0F,0x05,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x00,0x00,0x3F,0x17,0xFF,0x5A,0xFF,0x5A,0xFF,0x55,0xFC,0x5C,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x3F,0x15,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xC0,0x40,0x0F,0x0F,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00,0xFF,0x55,0xFF,0x55,0x00,0x00,0x00,0x00 }; /* 20x9 */
static const unsigned char spr_shark[] = { 0x00,0x00,0x00,0x00,0x3C,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0x00,0x00,0x00,0x00,0x00,0x0C,0x00,0x03,0x00,0xFF,0x00,0xC0,0x00,0x00,0x00,0x3F,0x00,0x0F,0x00,0xFF,0x00,0xFF,0x00,0xC0,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x30,0x3F,0x00,0xFF,0x55,0xFF,0x55,0xFF,0x50,0xF0,0x50,0x0C,0x00,0x0F,0x00,0x00,0x00,0xF0,0x00,0x00,0x00,0x00,0x00,0x03,0x00,0xC0,0x00,0x00,0x00,0x00,0x00 }; /* 20x8 */
static const unsigned char spr_esub[] = { 0x00,0x00,0x0F,0x0F,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x0F,0x0F,0xC0,0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x3F,0x3D,0xFF,0xFA,0xFF,0xFA,0xFF,0xFF,0xFC,0xF4,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x3F,0x3F,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xC0,0xC0,0x0F,0x05,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x00,0x00,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00 }; /* 20x9 */
static const unsigned char spr_diver[] = { 0x00,0x00,0x00,0x00,0x3C,0x14,0x00,0x00,0x00,0x00,0xFF,0x55,0x0F,0x0F,0xFF,0xFF,0xFF,0xF5,0x3F,0x03,0xFF,0xFF,0xFC,0xFC,0xF3,0x03,0xFF,0xFF,0x00,0x00,0x3C,0x00,0x3C,0x3C,0xF0,0xF0,0x00,0x00,0x3C,0x3C,0x3C,0x3C,0x00,0x00,0xF0,0x00,0x3C,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 12x9 */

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
 * Canal A: efeitos. Ruido no canal C: explosao/respingo.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 tiro 2 resgate 3 entrega 4 explosao
                        5 aviso 6 respingo 7 vida extra 8 fim*/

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
    sfx_frames = (kind == 1) ? 8 : (kind == 2) ? 16 :
                 (kind == 3) ? 40 : (kind == 4) ? 36 :
                 (kind == 5) ? 6 : (kind == 6) ? 20 :
                 (kind == 7) ? 48 : 60;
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
        ay_tone(0, 90 + (8 - sfx_frames) * 45, 10);    /* tiro */
    } else if (sfx_kind == 2) {
        ay_tone(0, sfx_frames > 8 ? 255 : 170, 11);    /* resgate */
    } else if (sfx_kind == 3) {
        ay_tone(0, 255 - ((40 - sfx_frames) / 10) * 42, 11);
    } else if (sfx_kind == 4) {
        ay_noise(10, 13);                              /* explosao */
        ay_tone(0, 120 + (36 - sfx_frames) * 12, 9);
    } else if (sfx_kind == 5) {
        ay_tone(0, 140, 10);                           /* aviso */
    } else if (sfx_kind == 6) {
        ay_noise(6, 11);                               /* respingo */
    } else if (sfx_kind == 7) {
        ay_tone(0, 255 - ((48 - sfx_frames) / 12) * 38, 11);
    } else {
        ay_tone(0, 110 + (60 - sfx_frames) * 9, 11);   /* fim */
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int sub_x, sub_y;
unsigned int score;
int lives;
int aboard;                     /* mergulhadores a bordo (0..6) */
int oxygen;                     /* 0..100 */
int level;
int delivered_total;            /* entregues na partida */
int rescued_total;              /* resgatados (encostados) */
int kills;
int shots;
int surf_penalties;             /* subidas sem mergulhador */
int enemy_x[MAX_ENEMY], enemy_y[MAX_ENEMY];
int diver_x[MAX_DIVER], diver_y[MAX_DIVER];

static unsigned int hi_score;
static int facing;              /* 1 direita, -1 esquerda */
static int sub_ax, sub_ay;      /* acumuladores sub-pixel (oitavos) */
int invuln;                    /* exposto p/ smoke */
static int frame_no;
static int fire_cool;
static int oxy_acc;
static int surf_timer, surf_done;
static int spawn_timer, diver_timer;
static int next_level_at;
static unsigned int next_extra;
static unsigned int rng_state;
static int sub_px, sub_py, sub_drawn;
static int death_cause;         /* 1 colisao 2 oxigenio 3 superficie */
static int level_pending;

/* entidades em arrays de bytes (codigo menor no sdcc) */
static unsigned char ex[MAX_ENEMY], ey[MAX_ENEMY], epx[MAX_ENEMY],
    epy[MAX_ENEMY], ebase[MAX_ENEMY], efx[MAX_ENEMY],
    eact[MAX_ENEMY], edrawn[MAX_ENEMY], ekind[MAX_ENEMY],
    eshoot[MAX_ENEMY];
static signed char edir[MAX_ENEMY];
static unsigned char dx[MAX_DIVER], dy[MAX_DIVER], dpx[MAX_DIVER],
    dpy[MAX_DIVER], dbase[MAX_DIVER], dfx[MAX_DIVER],
    dact[MAX_DIVER], ddrawn[MAX_DIVER];
static signed char ddir[MAX_DIVER];
#define MAX_TORP_ALL (MAX_TORP + MAX_ETORP)
static unsigned char tx[MAX_TORP_ALL], ty[MAX_TORP_ALL],
    tpx[MAX_TORP_ALL], tpy[MAX_TORP_ALL], tact[MAX_TORP_ALL],
    tdrawn[MAX_TORP_ALL], town[MAX_TORP_ALL];
static signed char tdir[MAX_TORP_ALL];
static unsigned char bx[MAX_BUBBLE], by[MAX_BUBBLE],
    bact[MAX_BUBBLE], bdrawn[MAX_BUBBLE];

#define OVERLAP(ax, ay, aw, ah, bx2, by2, bw, bh) \
    ((ax) < (bx2) + (bw) && (bx2) < (ax) + (aw) && \
     (ay) < (by2) + (bh) && (by2) < (ay) + (ah))

static unsigned int rng(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static void add_score(unsigned int pts)
{
    score += pts;
    if (score >= next_extra) {
        next_extra += 10000U;
        if (lives < 9) {
            lives++;
            sfx_start(7);
        }
    }
    mirror_score();
}

/* ---------------- fundo e HUD ---------------- */

/* apaga um retangulo repondo a faixa de fundo (ceu/agua/areia) */
static void erase_bg(int x, int y, int w, int h)
{
    int y2 = y + h;
    if (y < WATER_Y) {
        int hh = (y2 < WATER_Y ? y2 : WATER_Y) - y;
        if (hh > 0)
            rect_fast(x, y, w, hh, COL_YELLOW);       /* ceu */
    }
    if (y2 > WATER_Y && y < SAND_Y) {
        int yy = y < WATER_Y ? WATER_Y : y;
        int hh = (y2 < SAND_Y ? y2 : SAND_Y) - yy;
        if (hh > 0)
            rect_fast(x, yy, w, hh, COL_BLUE);        /* agua */
    }
    if (y2 > SAND_Y) {
        int yy = y < SAND_Y ? SAND_Y : y;
        if (y2 - yy > 0)
            rect_fast(x, yy, w, y2 - yy, COL_YELLOW); /* areia */
    }
}

static void draw_background(void)
{
    int i;
    rect_fast(0, SKY_Y, 128, WATER_Y - SKY_Y, COL_YELLOW);
    rect_fast(0, WATER_Y, 128, SAND_Y - WATER_Y, COL_BLUE);
    rect_fast(0, SAND_Y, 128, 192 - SAND_Y, COL_YELLOW);
    for (i = 0; i < 128; i += 8) {              /* ondas */
        rect_fast(i, WATER_Y - 1, 5, 1, COL_GREEN);
        rect_fast(i + 4, WATER_Y, 4, 1, COL_GREEN);
    }
    for (i = 0; i < 8; i++) {                   /* algas e pedras */
        int x = 6 + i * 16 + (i & 1) * 5;
        rect_fast(x, SAND_Y - 7 - (i % 3) * 3, 2,
                  7 + (i % 3) * 3, COL_GREEN);
        rect_fast(x + 3, SAND_Y - 5, 2, 5, COL_GREEN);
        rect_fast(x + 8, SAND_Y + 4, 5, 3, COL_RED);
    }
}

static int hud_score, hud_lives, hud_aboard, hud_oxy, hud_level;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(2, 9, "AR", COL_GREEN, 1);
        draw_text(76, 9, "FASE", COL_GREEN, 1);
        hud_score = hud_lives = hud_aboard = hud_oxy = hud_level = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 28, 5, COL_BLUE);
        draw_num(28, 2, score, 6, COL_YELLOW);
        mirror_score();
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(94, 9, 10, 5, COL_BLUE);
        draw_num(94, 9, (unsigned int)level, 2, COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(66, 1, 60, 7, COL_BLUE);
        draw_text(66, 2, "VIDAS", COL_GREEN, 1);
        for (i = 0; i < lives && i < 5; i++) {
            rect_fast(88 + i * 8, 3, 7, 3, COL_YELLOW);
            rect_fast(90 + i * 8, 1, 2, 2, COL_YELLOW);
        }
    }
    if (oxygen != hud_oxy) {
        hud_oxy = oxygen;
        rect_fast(12, 9, 62, 5, COL_BLUE);
        rect_fast(12, 9, 62, 1, COL_GREEN);
        rect_fast(12, 13, 62, 1, COL_GREEN);
        if (oxygen > 0)
            rect_fast(13, 10, oxygen * 60 / 100, 3,
                      oxygen > 25 ? COL_GREEN : COL_RED);
    }
    if (aboard != hud_aboard) {
        hud_aboard = aboard;
        rect_fast(104, 8, 24, 7, COL_BLUE);
        for (i = 0; i < MAX_ABOARD; i++) {
            int x = 104 + i * 4;
            if (i < aboard) {
                rect_fast(x, 9, 3, 3, COL_YELLOW);   /* cabeca */
                rect_fast(x, 12, 3, 3, COL_RED);     /* corpo */
            } else {
                plot(x + 1, 10, COL_GREEN);
                plot(x + 1, 13, COL_GREEN);
            }
        }
    }
}

/* ---------------- entidades: apagar/desenhar ---------------- */

static void erase_ents(void)
{
    int i;
    if (sub_drawn) {
        erase_bg(sub_px, sub_py, SUB_W, SUB_H);
        sub_drawn = 0;
    }
    for (i = 0; i < MAX_ENEMY; i++)
        if (edrawn[i]) {
            erase_bg(epx[i], epy[i], SUB_W, ekind[i] ? SUB_H : 8);
            edrawn[i] = 0;
        }
    for (i = 0; i < MAX_DIVER; i++)
        if (ddrawn[i]) {
            erase_bg(dpx[i], dpy[i], 12, SUB_H);
            ddrawn[i] = 0;
        }
    for (i = 0; i < MAX_TORP_ALL; i++)
        if (tdrawn[i]) {
            erase_bg(tpx[i], tpy[i], 7, 2);
            tdrawn[i] = 0;
        }
    for (i = 0; i < MAX_BUBBLE; i++)
        if (bdrawn[i]) {
            erase_bg(bx[i], by[i], 2, 2);
            bdrawn[i] = 0;
        }
}

static void draw_ents(void)
{
    int i;
    for (i = 0; i < MAX_DIVER; i++)
        if (dact[i]) {
            blit_sprite(dx[i], dy[i], 3, SUB_H, spr_diver,
                        ddir[i] < 0);
            dpx[i] = dx[i];
            dpy[i] = dy[i];
            ddrawn[i] = 1;
        }
    for (i = 0; i < MAX_ENEMY; i++)
        if (eact[i]) {
            if (ekind[i])
                blit_sprite(ex[i], ey[i], 5, SUB_H, spr_esub,
                            edir[i] < 0);
            else
                blit_sprite(ex[i], ey[i], 5, 8, spr_shark,
                            edir[i] < 0);
            epx[i] = ex[i];
            epy[i] = ey[i];
            edrawn[i] = 1;
        }
    for (i = 0; i < MAX_TORP_ALL; i++)
        if (tact[i]) {
            rect_fast(tx[i], ty[i], 7, 2,
                      town[i] ? COL_RED : COL_YELLOW);
            rect_fast(tdir[i] > 0 ? tx[i] + 5 : tx[i], ty[i], 2, 2,
                      town[i] ? COL_YELLOW : COL_RED);
            tpx[i] = tx[i];
            tpy[i] = ty[i];
            tdrawn[i] = 1;
        }
    for (i = 0; i < MAX_BUBBLE; i++)
        if (bact[i]) {
            rect_fast(bx[i], by[i], 2, 2, COL_GREEN);
            bdrawn[i] = 1;
        }
    if (!(invuln > 0 && (frame_no & 4))) {
        blit_sprite(sub_x, sub_y, 5, SUB_H, spr_sub, facing < 0);
        sub_px = sub_x;
        sub_py = sub_y;
        sub_drawn = 1;
    }
}

static const signed char wiggle[16] = {
    0, 1, 2, 3, 3, 3, 2, 1, 0, -1, -2, -3, -3, -3, -2, -1
};
static const unsigned char lanes[6] = { 44, 64, 84, 104, 124, 144 };

static int count_act(unsigned char *a, int n)
{
    int i, c = 0;
    for (i = 0; i < n; i++)
        if (a[i])
            c++;
    return c;
}

static void spawn_enemy(int kind, int x, int y, int dir)
{
    int i;
    for (i = 0; i < MAX_ENEMY; i++)
        if (!eact[i]) {
            eact[i] = 1;
            edrawn[i] = 0;
            ekind[i] = kind >= 0 ? (unsigned char)kind :
                       ((rng() % 3) == 0 ? 1 : 0);
            edir[i] = dir != 0 ? (signed char)dir :
                      (rng() & 1 ? 1 : -1);
            ex[i] = x >= 0 ? (unsigned char)x :
                    (edir[i] > 0 ? 0 : 128 - SUB_W);
            ebase[i] = y >= 0 ? (unsigned char)y : lanes[rng() % 6];
            ey[i] = ebase[i];
            efx[i] = 0;
            eshoot[i] = 60 + (unsigned char)(rng() % 90);
            return;
        }
}

static void spawn_diver(int x, int y, int dir)
{
    int i;
    for (i = 0; i < MAX_DIVER; i++)
        if (!dact[i]) {
            dact[i] = 1;
            ddrawn[i] = 0;
            ddir[i] = dir != 0 ? (signed char)dir :
                      (rng() & 1 ? 1 : -1);
            dx[i] = x >= 0 ? (unsigned char)x :
                    (ddir[i] > 0 ? 0 : 128 - 12);
            dbase[i] = y >= 0 ? (unsigned char)y :
                       lanes[rng() % 6] + 6;
            dy[i] = dbase[i];
            dfx[i] = 0;
            return;
        }
}

static void sync_exposed(void)
{
    int i;
    for (i = 0; i < MAX_ENEMY; i++) {
        enemy_x[i] = eact[i] ? ex[i] : -1;
        enemy_y[i] = eact[i] ? ey[i] : -1;
    }
    for (i = 0; i < MAX_DIVER; i++) {
        diver_x[i] = dact[i] ? dx[i] : -1;
        diver_y[i] = dact[i] ? dy[i] : -1;
    }
}

/* ---------------- logica do jogo ---------------- */

static void fire_torpedo(int owner, int dir, int x, int y)
{
    int i, mine = 0;
    for (i = 0; i < MAX_TORP_ALL; i++)
        if (tact[i] && town[i] == owner)
            mine++;
    if (mine >= (owner ? MAX_ETORP : MAX_TORP))
        return;
    for (i = 0; i < MAX_TORP_ALL; i++)
        if (!tact[i]) {
            tact[i] = 1;
            tdrawn[i] = 0;
            town[i] = (unsigned char)owner;
            tdir[i] = (signed char)dir;
            tx[i] = x < 0 ? 0 : x > 121 ? 121 : (unsigned char)x;
            ty[i] = (unsigned char)y;
            if (!owner) {
                shots++;
                fire_cool = 12;
                sfx_start(1);
            }
            return;
        }
}

static void deliver_divers(void)
{
    int per = 50 + 50 * (level - 1);
    if (per > 500)
        per = 500;
    add_score((unsigned int)(per * aboard + oxygen));
    delivered_total += aboard;
    aboard = 0;
    sfx_start(3);
    if (delivered_total >= next_level_at) {
        level++;
        next_level_at += 6;
        level_pending = 1;
    }
}

/* um passo de simulacao (~30/s); devolve 1 se o submarino morreu */
static int update_step(int input)
{
    int i, j, speed_e, max_enemy;

    /* --- submarino: 8 direcoes, sub-pixel em oitavos --- */
    if (input & MOVE_LEFT) {
        facing = -1;
        sub_ax -= 10;
    }
    if (input & MOVE_RIGHT) {
        facing = 1;
        sub_ax += 10;
    }
    if (input & MOVE_UP)
        sub_ay -= 8;
    if (input & MOVE_DOWN)
        sub_ay += 8;
    while (sub_ax >= 8) { sub_x++; sub_ax -= 8; }
    while (sub_ax <= -8) { sub_x--; sub_ax += 8; }
    while (sub_ay >= 8) { sub_y++; sub_ay -= 8; }
    while (sub_ay <= -8) { sub_y--; sub_ay += 8; }
    if (sub_x < 0) { sub_x = 0; sub_ax = 0; }
    if (sub_x > 128 - SUB_W) { sub_x = 128 - SUB_W; sub_ax = 0; }
    if (sub_y < SKY_Y + 2) { sub_y = SKY_Y + 2; sub_ay = 0; }
    if (sub_y > SAND_Y - SUB_H) { sub_y = SAND_Y - SUB_H; sub_ay = 0; }

    if (fire_cool > 0)
        fire_cool--;
    if ((input & MOVE_FIRE) && fire_cool == 0 && sub_y > SURF_Y)
        fire_torpedo(0, facing,
                     facing > 0 ? sub_x + SUB_W - 2 : sub_x - 5,
                     sub_y + 4);

    /* --- superficie: entregar/reabastecer ou penalidade --- */
    if (sub_y <= SURF_Y + 2) {
        if (oxygen < 100 && (frame_no & 1) == 0)
            oxygen++;
        if (!surf_done && ++surf_timer >= 15) {
            surf_done = 1;
            if (aboard > 0) {
                deliver_divers();
            } else {
                surf_penalties++;
                death_cause = 3;
                return 1;
            }
        }
    } else {
        surf_timer = 0;
        if (sub_y > SURF_Y + 10)
            surf_done = 0;
    }

    /* --- oxigenio --- */
    if (sub_y > SURF_Y + 2) {
        int interval = 14 - level;
        if (interval < 8)
            interval = 8;
        if (++oxy_acc >= interval) {
            oxy_acc = 0;
            if (oxygen > 0)
                oxygen--;
            if (oxygen == 25 || oxygen == 15 || oxygen == 8)
                sfx_start(5);
            if (oxygen <= 0) {
                death_cause = 2;
                return 1;
            }
        }
    }

    /* --- nascimentos --- */
    max_enemy = 2 + level;
    if (max_enemy > MAX_ENEMY)
        max_enemy = MAX_ENEMY;
    if (--spawn_timer <= 0) {
        int iv = 75 - level * 6;
        spawn_timer = iv < 35 ? 35 : iv;
        if (count_act(eact, MAX_ENEMY) < max_enemy)
            spawn_enemy(-1, -1, -1, 0);
    }
    if (--diver_timer <= 0) {
        diver_timer = 90;
        if (count_act(dact, MAX_DIVER) < 2)
            spawn_diver(-1, -1, 0);
    }

    /* --- inimigos --- */
    speed_e = 6 + level;
    if (speed_e > 13)
        speed_e = 13;
    for (i = 0; i < MAX_ENEMY; i++) {
        if (!eact[i])
            continue;
        efx[i] += ekind[i] ? speed_e - 2 : speed_e;
        while (efx[i] >= 8) {
            ex[i] += edir[i];
            efx[i] -= 8;
        }
        ey[i] = ebase[i] + (ekind[i] ? 0 :
                wiggle[(frame_no / 4 + i * 5) & 15]);
        if ((edir[i] > 0 && ex[i] >= 128 - SUB_W) ||
            (edir[i] < 0 && ex[i] == 0)) {
            eact[i] = 0;
            continue;
        }
        if (ekind[i] && --eshoot[i] == 0) {
            int iv = 90 + (int)(rng() % 90) - level * 5;
            eshoot[i] = iv < 45 ? 45 : (unsigned char)iv;
            if (sub_y > SURF_Y && sub_y > ey[i] - 22 &&
                sub_y < ey[i] + 22)
                fire_torpedo(1, edir[i],
                             edir[i] > 0 ? ex[i] + SUB_W - 2
                                         : ex[i] - 5,
                             ey[i] + 4);
        }
    }

    /* --- mergulhadores --- */
    for (i = 0; i < MAX_DIVER; i++) {
        if (!dact[i])
            continue;
        dfx[i] += 4;
        while (dfx[i] >= 8) {
            dx[i] += ddir[i];
            dfx[i] -= 8;
        }
        dy[i] = dbase[i] + wiggle[(frame_no / 6 + i * 7) & 15] / 2;
        if ((ddir[i] > 0 && dx[i] >= 128 - 12) ||
            (ddir[i] < 0 && dx[i] == 0))
            dact[i] = 0;
    }

    /* --- torpedos --- */
    for (i = 0; i < MAX_TORP_ALL; i++)
        if (tact[i]) {
            int nx = tx[i] + tdir[i] * (town[i] ? 2 : 3);
            if (nx < 0 || nx > 121)
                tact[i] = 0;
            else
                tx[i] = (unsigned char)nx;
        }

    /* --- bolhas decorativas --- */
    for (i = 0; i < MAX_BUBBLE; i++) {
        if (!bact[i]) {
            if ((rng() & 15) == 0) {
                bact[i] = 1;
                bdrawn[i] = 0;
                bx[i] = 4 + (unsigned char)(rng() % 120);
                by[i] = SAND_Y - 6;
            }
            continue;
        }
        if ((frame_no & 1) == 0)
            by[i]--;
        if (by[i] <= WATER_Y + 2)
            bact[i] = 0;
    }

    /* --- torpedo do jogador x inimigo --- */
    for (i = 0; i < MAX_TORP_ALL; i++) {
        if (!tact[i] || town[i])
            continue;
        for (j = 0; j < MAX_ENEMY; j++)
            if (eact[j] &&
                OVERLAP(tx[i], ty[i], 7, 2, ex[j] + 2, ey[j] + 1,
                        SUB_W - 4, (ekind[j] ? SUB_H : 8) - 2)) {
                tact[i] = 0;
                eact[j] = 0;
                kills++;
                add_score(ekind[j] ? 50U : 25U);
                sfx_start(6);
                break;
            }
    }

    /* --- resgate: encostar no mergulhador --- */
    if (aboard < MAX_ABOARD)
        for (i = 0; i < MAX_DIVER; i++)
            if (dact[i] &&
                OVERLAP(sub_x + 2, sub_y + 1, SUB_W - 4, SUB_H - 2,
                        dx[i], dy[i], 12, SUB_H)) {
                dact[i] = 0;
                aboard++;
                rescued_total++;
                sfx_start(2);
            }

    /* --- colisoes fatais --- */
    if (invuln <= 0 && sub_y > SURF_Y) {
        for (i = 0; i < MAX_ENEMY; i++)
            if (eact[i] &&
                OVERLAP(sub_x + 3, sub_y + 2, SUB_W - 6, SUB_H - 4,
                        ex[i] + 3, ey[i] + 2, SUB_W - 6,
                        (ekind[i] ? SUB_H : 8) - 4)) {
                death_cause = 1;
                return 1;
            }
        for (i = 0; i < MAX_TORP_ALL; i++)
            if (tact[i] && town[i] &&
                OVERLAP(sub_x + 2, sub_y + 1, SUB_W - 4, SUB_H - 2,
                        tx[i], ty[i], 7, 2)) {
                death_cause = 1;
                return 1;
            }
    }
    if (invuln > 0)
        invuln--;
    sync_exposed();
    return 0;
}

static void banner(const char *s, unsigned char c, int frames)
{
    int i, w = text_w(s, 1) + 12;
    rect_fast((128 - w) / 2, 84, w, 17, COL_BLUE);
    rect_fast((128 - w) / 2, 84, w, 1, c);
    rect_fast((128 - w) / 2, 100, w, 1, c);
    draw_text_c(90, s, c, 1);
    for (i = 0; i < frames; i++) {
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    erase_ents();
    draw_background();
    draw_hud(1);
}

static void death_animation(void)
{
    int i;
    if (death_cause == 3) {
        sfx_start(6);
        banner("SEM MERGULHADOR!", COL_RED, 45);
    } else if (death_cause == 2) {
        sfx_start(4);
        banner("SEM OXIGENIO!", COL_RED, 45);
    } else {
        sfx_start(4);
        for (i = 0; i < 24; i++) {
            int r = i < 12 ? i : 24 - i;
            erase_bg(sub_x - 2, sub_y - 6, SUB_W + 4, SUB_H + 12);
            rect_fast(sub_x + 8 - r / 2, sub_y + 2 - r / 3,
                      4 + r, 4 + r / 2,
                      (i & 1) ? COL_RED : COL_YELLOW);
            sfx_tick(1);
            frame_wait();
            frame_no++;
        }
    }
    sound_off();
}

static void setup_playfield(void)
{
    memset(eact, 0, sizeof(eact));
    memset(edrawn, 0, sizeof(edrawn));
    memset(dact, 0, sizeof(dact));
    memset(ddrawn, 0, sizeof(ddrawn));
    memset(tact, 0, sizeof(tact));
    memset(tdrawn, 0, sizeof(tdrawn));
    memset(bact, 0, sizeof(bact));
    memset(bdrawn, 0, sizeof(bdrawn));
    sub_drawn = 0;
    draw_background();
    draw_hud(1);
}

static void respawn(void)
{
    sub_x = 54;
    sub_y = 92;
    sub_ax = sub_ay = 0;
    facing = 1;
    oxygen = 100;
    oxy_acc = 0;
    surf_timer = 0;
    surf_done = 0;
    invuln = 90;
    spawn_timer = 60;
    diver_timer = 30;
    setup_playfield();
    /* cena inicial deterministica (previa e smoke) */
    spawn_enemy(0, 92, 64, -1);         /* tubarao */
    spawn_enemy(1, 8, 124, 1);          /* submarino inimigo */
    if (count_act(dact, MAX_DIVER) == 0) {
        spawn_diver(88, 116, -1);
        spawn_diver(16, 48, 1);
    }
    sync_exposed();
}

static void play_game(void)
{
    unsigned int last_ticks = ticks;
    score = 0;
    lives = 3;
    aboard = 0;
    level = 1;
    delivered_total = 0;
    rescued_total = 0;
    kills = 0;
    shots = 0;
    surf_penalties = 0;
    next_level_at = 6;
    next_extra = 10000U;
    level_pending = 0;
    fire_cool = 0;
    rng_state = (unsigned int)(ticks + frame_no * 37 + 12345U);
    memset(dact, 0, sizeof(dact));
    respawn();

    while (lives > 0) {
        int input, dt, step, died = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        erase_ents();
        for (step = 0; step < dt && !died; step++)
            died = update_step(input);
        if (died) {
            draw_ents();
            draw_hud(0);
            lives--;
            death_animation();
            if (lives <= 0)
                return;
            respawn();
            last_ticks = ticks;
            continue;
        }
        draw_ents();
        draw_hud(0);
        if (level_pending) {
            char msg[12];
            level_pending = 0;
            sfx_start(7);
            msg[0] = 'F'; msg[1] = 'A'; msg[2] = 'S'; msg[3] = 'E';
            msg[4] = ' ';
            msg[5] = (char)('0' + (level / 10) % 10);
            msg[6] = (char)('0' + level % 10);
            msg[7] = 0;
            banner(msg, COL_YELLOW, 45);
            last_ticks = ticks;
        }
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */

static void draw_title(void)
{
    score = 0;
    lives = 3;
    aboard = 2;
    oxygen = 80;
    level = 1;
    setup_playfield();
    draw_text_c(36, "SEAQUEST", COL_RED, 3);
    draw_text_c(34, "SEAQUEST", COL_YELLOW, 3);
    draw_text_c(54, "MC-1000", COL_GREEN, 2);
    sub_x = 54; sub_y = 78; facing = 1; invuln = 0;
    spawn_enemy(0, 92, 104, -1);
    spawn_enemy(1, 8, 132, 1);
    spawn_diver(88, 66, -1);
    spawn_diver(18, 104, 1);
    sync_exposed();
    draw_ents();
    rect_fast(0, 146, 128, 32, COL_BLUE);
    draw_text_c(148, "RESGATE ATE 6 MERGULHADORES", COL_YELLOW, 1);
    draw_text_c(156, "SUBA PARA ENTREGAR E RESPIRAR", COL_GREEN, 1);
    draw_text_c(164, "SEM MERGULHADOR CUSTA 1 VIDA", COL_RED, 1);
    draw_text_c(172, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(34, 182, "RECORDE", COL_GREEN, 1);
        draw_num(66, 182, hi_score, 6, COL_YELLOW);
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
        if ((frame_no & 3) == 0) {      /* anima a cena do titulo */
            int i;
            erase_ents();
            for (i = 0; i < MAX_ENEMY; i++)
                if (eact[i]) {
                    ex[i] += edir[i];
                    if (ex[i] == 0 || ex[i] >= 128 - SUB_W)
                        edir[i] = -edir[i];
                    ey[i] = ebase[i] + (ekind[i] ? 0 :
                            wiggle[(frame_no / 4 + i * 5) & 15]);
                }
            for (i = 0; i < MAX_DIVER; i++)
                if (dact[i]) {
                    dx[i] += ddir[i];
                    if (dx[i] == 0 || dx[i] >= 128 - 12)
                        ddir[i] = -ddir[i];
                }
            sub_y = 78 + wiggle[(frame_no / 6) & 15] / 2;
            draw_ents();
        }
        if ((frame_no & 15) == 0) {
            rect_fast(8, 182, 112, 7, COL_YELLOW);
            if (hi_score > 0) {
                draw_text(34, 182, "RECORDE", COL_BLUE, 1);
                draw_num(66, 182, hi_score, 6, COL_BLUE);
            }
            if ((frame_no >> 4) & 1)
                draw_text_c(183, "M TECLADO - FOGO JOYSTICK",
                            COL_BLUE, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 56, 100, 76, COL_GREEN);
    rect_fast(16, 58, 96, 72, COL_BLUE);
    draw_text_c(68, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(66, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 90, "PONTOS", COL_GREEN, 1);
    draw_num(58, 90, score, 6, COL_YELLOW);
    draw_text(30, 100, "RESGATES", COL_GREEN, 1);
    draw_num(66, 100, (unsigned int)delivered_total, 2, COL_YELLOW);
    draw_text(30, 110, "RECORDE", COL_GREEN, 1);
    draw_num(62, 110, hi_score, 6, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(120, "NOVO RECORDE!", COL_RED, 1);
    sfx_start(8);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        sfx_tick(1);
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

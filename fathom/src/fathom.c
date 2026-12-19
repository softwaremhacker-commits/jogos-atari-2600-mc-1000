/*
 * FATHOM MC-1000 - conversao homebrew para o CCE MC-1000
 * -----------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do golfinho que vira gaivota:
 * no mar, coletar as estrelas-do-mar desviando de polvos e das
 * algas; ao completar a cota, subir a superficie e virar gaivota
 * para voar entre as nuvens coletando as estrelas do ceu,
 * desviando dos vulcoes em erupcao (lava e cone); mergulhar de
 * volta rende uma peca do tridente - com 3 pecas, a sereia e
 * libertada e o ciclo recomeca mais dificil. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos e
 * sons sao originais, feitos para o hardware do MC-1000.
 * Conjunto MC 1000 Software, pedido de Marcelo Coelho Silva
 * em 2026-12-18. Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * (Freeway/H.E.R.O./Seaquest MC-1000, provados no MAME4droid):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui, sem duvida real contra o RG6/HGR
 *    (256x192, 2 cores): os dois mundos sao cor pura - agua e
 *    ceu azuis, golfinho e gaivota amarelos, polvos e lava
 *    vermelhos, algas e mar do mundo do ceu verdes, nuvens e
 *    areia amarelas. O RG6 daria resolucao que este jogo nao
 *    pede (sprites grandes, sem linhas finas) e tiraria a cor
 *    que separa estrela, perigo e cenario de relance.
 *  - Desenho incremental: fundo desenhado uma vez; a cada quadro
 *    so os retangulos das entidades sao apagados (repondo a
 *    faixa de fundo do mundo atual), os estaticos (algas,
 *    nuvens, vulcoes) sao repostos e as entidades redesenhadas.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco = arrancada). Sem isso Q
 *    geraria sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: 8 direcoes para nadar/voar; fogo = arrancada
 * (impulso curto de velocidade para desviar).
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
#define WATER_Y     30          /* linha da agua (mundo do mar) */
#define SAND_Y      178         /* areia: 178..191 */
#define SEA_Y       160         /* mar no pe do mundo do ceu */
#define STARS_NEED  4
#define MAX_OCT     4
#define MAX_STAR    4
#define MAX_LAVA    6
#define MAX_BUBBLE  6
#define MODE_SEA    0
#define MODE_SKY    1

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
    char buf[8]; /* 6 digitos + NUL, com folga */
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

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

/* ---------------- sprites originais (CG6 empacotado) ----------------
 * Pares mascara/dado de 4 pixels, o formato do blit_sprite
 * (com espelhamento para o outro lado). Desenhos originais:
 * golfinho amarelo de nadadeiras verdes, gaivota amarela de
 * bico vermelho (asas para cima/baixo), polvo vermelho,
 * estrela-do-mar amarela, estrela do ceu vermelha e amarela,
 * sereia de cabelo vermelho e cauda verde. */
static const unsigned char spr_dolphin[] = { 0x00, 0x00, 0xF0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0xFC, 0x00, 0x00, 0x00, 0x30, 0x00, 0x00, 0x00, 0x3C, 0x00, 0x3F, 0x15, 0xFF, 0x55, 0xFC, 0x54, 0x00, 0x00, 0xFF, 0x05, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0x3F, 0x05, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFC, 0xD4, 0x0F, 0x00, 0xFF, 0x05, 0xFF, 0x55, 0xFF, 0x55, 0x00, 0x00, 0x00, 0x00, 0xF0, 0x00, 0xFF, 0x00, 0xF0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00 }; /* 20x8 */
static const unsigned char spr_gull_up[] = { 0xF0, 0x50, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3C, 0x14, 0x00, 0x00, 0x00, 0x00, 0x3C, 0x14, 0x0F, 0x05, 0x0F, 0x05, 0xF0, 0x50, 0xF0, 0x50, 0x03, 0x01, 0xFF, 0x55, 0xFF, 0x55, 0xF0, 0x70, 0x00, 0x00, 0xFF, 0x55, 0xFF, 0x55, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x00, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }; /* 16x8 */
static const unsigned char spr_gull_dn[] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x01, 0xFC, 0x54, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x05, 0xFF, 0x55, 0xC0, 0xC0, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0x00, 0x00, 0x3C, 0x14, 0x3F, 0x15, 0xC3, 0x41, 0xC0, 0x40, 0x0F, 0x05, 0x3F, 0x00, 0xCF, 0x05, 0x00, 0x00, 0x03, 0x01, 0x3C, 0x00, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }; /* 16x8 */
static const unsigned char spr_octopus[] = { 0x03, 0x03, 0xFF, 0xFF, 0xC0, 0xC0, 0x0F, 0x0F, 0xFF, 0xFF, 0xF0, 0xF0, 0x3F, 0x3F, 0xFF, 0xFF, 0xFC, 0xFC, 0x3F, 0x3D, 0xFF, 0x7D, 0xFC, 0x7C, 0x3F, 0x3D, 0xFF, 0xFF, 0xFC, 0x7C, 0x3F, 0x3F, 0xFF, 0xFF, 0xFC, 0xFC, 0x0F, 0x0F, 0xFF, 0xFF, 0xF0, 0xF0, 0x33, 0x33, 0x3C, 0x3C, 0xCC, 0xCC, 0xC3, 0xC3, 0x3C, 0x3C, 0xC3, 0xC3, 0x00, 0x00, 0xC3, 0xC3, 0x00, 0x00 }; /* 12x10 */
static const unsigned char spr_star_sea[] = { 0x03, 0x01, 0xC0, 0x40, 0x03, 0x01, 0xC0, 0x40, 0x3F, 0x15, 0xFC, 0x54, 0xFF, 0x5D, 0xFF, 0x75, 0x3F, 0x15, 0xFC, 0x54, 0x0C, 0x04, 0x30, 0x10, 0x3C, 0x14, 0x3C, 0x14, 0xC0, 0x40, 0x03, 0x01 }; /* 8x8 */
static const unsigned char spr_star_sky[] = { 0x03, 0x03, 0xC0, 0xC0, 0x03, 0x03, 0xF0, 0x70, 0x3F, 0x3D, 0xFC, 0x7C, 0xFF, 0xD5, 0xFF, 0x57, 0x3F, 0x3D, 0xFC, 0x7C, 0x0C, 0x0C, 0x30, 0x30, 0x3C, 0x3C, 0x3C, 0x3C, 0xC0, 0xC0, 0x03, 0x03 }; /* 8x8 */
static const unsigned char spr_mermaid[] = { 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x03, 0x03, 0xFF, 0xD7, 0xC0, 0xC0, 0x03, 0x03, 0xFF, 0x55, 0xC0, 0xC0, 0x03, 0x03, 0xFF, 0xD7, 0xC0, 0xC0, 0x00, 0x00, 0xFF, 0x55, 0x00, 0x00, 0x0F, 0x05, 0xFF, 0x55, 0xF0, 0x50, 0x3C, 0x14, 0xFF, 0x55, 0x3C, 0x14, 0x00, 0x00, 0xFF, 0x55, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x03, 0x00, 0xFF, 0x00, 0xC0, 0x00, 0x03, 0x00, 0xFC, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x00, 0xC0, 0x00, 0x00, 0x00, 0xFF, 0x00, 0xC0, 0x00, 0x03, 0x00, 0xC3, 0x00, 0xC0, 0x00, 0x0F, 0x00, 0x00, 0x00, 0xF0, 0x00 }; /* 12x16 */

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: arrancada/explosao.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 arrancada 2 estrela 3 transformar
                        4 explosao 5 cota 6 peca 7 sereia/vida
                        8 fim*/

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

static int sfx_total;
static void sfx_start(int kind)
{
    static const unsigned char dur[9] =
        {0, 10, 14, 36, 36, 30, 42, 54, 60};
    sfx_kind = kind;
    sfx_total = sfx_frames = dur[kind];
}

static void sfx_tick(int dt)
{
    int elapsed;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    elapsed = sfx_total - sfx_frames;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
    } else if (sfx_kind == 1) {
        ay_noise(5, 9);                                /* arrancada */
    } else if (sfx_kind == 2) {
        ay_tone(0, sfx_frames > 7 ? 190 : 127, 11);    /* estrela */
    } else if (sfx_kind == 4) {
        ay_noise(10, 13);                              /* explosao */
        ay_tone(0, 120 + elapsed * 12, 9);
    } else if (sfx_kind == 8) {
        ay_tone(0, 110 + elapsed * 9, 11);             /* fim */
    } else {
        ay_tone(0, 300 - elapsed * 5, 11);             /* arpejo */
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int player_x, player_y;
unsigned int score;
int lives;
int level;
int mode;                       /* 0 mar (golfinho) 1 ceu (gaivota) */
int stars_got;                  /* estrelas da cota atual (0..4) */
int pieces;                     /* pecas do tridente (0..2) */
int mermaid_freed;              /* sereias libertadas na partida */
int transforms;
int dashes;
int deaths;
int octopus_x[MAX_OCT], octopus_y[MAX_OCT];
int star_x[MAX_STAR], star_y[MAX_STAR];
int lava_x[MAX_LAVA], lava_y[MAX_LAVA];
int invuln;

static unsigned int hi_score;
static int facing;              /* 1 direita, -1 esquerda */
static int player_ax, player_ay; /* acumuladores sub-pixel (oitavos) */
static int frame_no;
static int dash_timer, dash_cool, prev_input;
static int erupt_timer[2];
static unsigned int next_extra;
static unsigned int rng_state;
static int player_px, player_py, player_drawn;
static int death_cause;         /* 1 polvo 2 alga 3 lava 4 vulcao */
static int banner_kind;         /* 1 gaivota 2 golfinho+peca
                                   3 sereia 4 cota completa */

/* entidades em arrays de bytes (codigo menor no sdcc) */
static unsigned char ox[MAX_OCT], oy[MAX_OCT], opx[MAX_OCT],
    opy[MAX_OCT], obase[MAX_OCT], ofx[MAX_OCT],
    oact[MAX_OCT], odrawn[MAX_OCT];
static signed char odir[MAX_OCT];
static unsigned char sx[MAX_STAR], sy[MAX_STAR], sact[MAX_STAR],
    sdrawn[MAX_STAR];
static unsigned char lx[MAX_LAVA], ly[MAX_LAVA], lact[MAX_LAVA],
    ldrawn[MAX_LAVA], lgrav[MAX_LAVA];
static signed char lvx[MAX_LAVA], lvy[MAX_LAVA];

/* estaticos: algas (mar), nuvens e vulcoes (ceu) */
static const unsigned char weed_x[3] = { 18, 58, 98 };
static const unsigned char weed_top[3] = { 132, 118, 140 };
static const unsigned char cloud_x[6] = { 8, 44, 82, 20, 64, 100 };
static const unsigned char cloud_y[6] = { 34, 54, 38, 86, 98, 80 };
static const unsigned char volc_x[2] = { 24, 100 };

static int overlap(int ax, int ay, int aw, int ah,
                   int bx2, int by2, int bw, int bh)
{
    if (ax >= bx2 + bw) return 0;
    if (bx2 >= ax + aw) return 0;
    if (ay >= by2 + bh) return 0;
    if (by2 >= ay + ah) return 0;
    return 1;
}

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

static int player_w(void)
{
    return mode == MODE_SEA ? 20 : 16;
}

/* ---------------- fundo e HUD ---------------- */

/* apaga um retangulo repondo a faixa de fundo do mundo atual */
static void erase_bg(int x, int y, int w, int h)
{
    int y2 = y + h;
    if (mode == MODE_SEA) {
        if (y < WATER_Y) {
            int hh = (y2 < WATER_Y ? y2 : WATER_Y) - y;
            if (hh > 0)
                rect_fast(x, y, w, hh, COL_YELLOW);   /* ceu */
        }
        if (y2 > WATER_Y && y < SAND_Y) {
            int yy = y < WATER_Y ? WATER_Y : y;
            int hh = (y2 < SAND_Y ? y2 : SAND_Y) - yy;
            if (hh > 0)
                rect_fast(x, yy, w, hh, COL_BLUE);    /* agua */
        }
        if (y2 > SAND_Y) {
            int yy = y < SAND_Y ? SAND_Y : y;
            if (y2 - yy > 0)
                rect_fast(x, yy, w, y2 - yy, COL_YELLOW); /* areia */
        }
    } else {
        if (y < SEA_Y) {
            int hh = (y2 < SEA_Y ? y2 : SEA_Y) - y;
            if (hh > 0)
                rect_fast(x, y, w, hh, COL_BLUE);     /* ceu */
        }
        if (y2 > SEA_Y) {
            int yy = y < SEA_Y ? SEA_Y : y;
            if (y2 - yy > 0)
                rect_fast(x, yy, w, y2 - yy, COL_GREEN); /* mar */
        }
    }
}

static int weed_limit = SAND_Y; /* titulo: para acima do texto */

static void draw_weed(void)
{
    int i, y, seg;
    for (i = 0; i < 3; i++) {
        seg = 0;
        for (y = weed_top[i]; y < weed_limit; y += 6, seg++)
            rect_fast(weed_x[i] + (seg & 1) * 2, y, 4,
                      y + 6 < weed_limit ? 6 : weed_limit - y,
                      COL_GREEN);
        rect_fast(weed_x[i] + 1, weed_top[i] - 3, 3, 3, COL_YELLOW);
    }
}

static void draw_clouds(void)
{
    int i;
    for (i = 0; i < 6; i++) {
        rect_fast(cloud_x[i], cloud_y[i] + 3, 22, 5, COL_YELLOW);
        rect_fast(cloud_x[i] + 4, cloud_y[i], 13, 4, COL_YELLOW);
        rect_fast(cloud_x[i] + 7, cloud_y[i] + 8, 9, 2, COL_YELLOW);
    }
}

static void draw_volcanoes(void)
{
    int i, row, w, cx;
    for (i = 0; i < 2; i++) {
        cx = volc_x[i];  /* int local: volc_x[i]-w direto no
                            argumento miscompila no sccz80 */
        rect_fast(cx - 20, SEA_Y - 2, 40, 5, COL_GREEN);
        for (row = 0; row < 14; row++) {
            w = 16 - row;
            rect_fast(cx - w, SEA_Y - 4 - row * 2, w * 2, 2,
                      COL_RED);
        }
        rect_fast(cx - 4, SEA_Y - 34, 8, 3, COL_YELLOW);
        if ((frame_no >> 3) & 1)
            rect_fast(cx - 1, SEA_Y - 38, 3, 4, COL_RED);
    }
}

static void draw_statics(void)
{
    if (mode == MODE_SEA)
        draw_weed();
    else {
        draw_clouds();
        draw_volcanoes();
    }
}

static void draw_background(void)
{
    int i;
    if (mode == MODE_SEA) {
        rect_fast(0, HUD_H, 128, WATER_Y - HUD_H, COL_YELLOW);
        rect_fast(0, WATER_Y, 128, SAND_Y - WATER_Y, COL_BLUE);
        rect_fast(0, SAND_Y, 128, 192 - SAND_Y, COL_YELLOW);
        for (i = 0; i < 128; i += 8) {          /* ondas */
            rect_fast(i, WATER_Y - 1, 5, 1, COL_GREEN);
            rect_fast(i + 4, WATER_Y, 4, 1, COL_GREEN);
        }
        for (i = 0; i < 8; i++)                 /* pedras */
            rect_fast(6 + i * 16 + (i & 1) * 5, SAND_Y + 4, 5, 3,
                      COL_RED);
    } else {
        rect_fast(0, HUD_H, 128, SEA_Y - HUD_H, COL_BLUE);
        rect_fast(0, SEA_Y, 128, 192 - SEA_Y, COL_GREEN);
        for (i = 0; i < 128; i += 8) {          /* ondas */
            rect_fast(i, SEA_Y, 5, 1, COL_YELLOW);
            rect_fast(i + 4, SEA_Y + 3, 4, 1, COL_YELLOW);
        }
    }
    draw_statics();
}

static int hud_score, hud_lives, hud_level, hud_stars, hud_pieces,
    hud_mode;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(2, 9, "FASE", COL_GREEN, 1);
        hud_score = hud_lives = hud_level = hud_stars =
            hud_pieces = hud_mode = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 28, 5, COL_BLUE);
        draw_num(28, 2, score, 6, COL_YELLOW);
        mirror_score();
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(20, 9, 10, 5, COL_BLUE);
        draw_num(20, 9, (unsigned int)level, 2, COL_YELLOW);
    }
    if (mode != hud_mode) {
        hud_mode = mode;
        rect_fast(34, 9, 16, 5, COL_BLUE);
        draw_text(34, 9, mode == MODE_SEA ? "MAR" : "CEU",
                  COL_GREEN, 1);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(62, 1, 64, 7, COL_BLUE);
        draw_text(62, 2, "VIDAS", COL_GREEN, 1);
        for (i = 0; i < lives && i < 5; i++) {
            rect_fast(86 + i * 8, 3, 7, 3, COL_YELLOW);
            rect_fast(88 + i * 8, 1, 2, 2, COL_YELLOW);
        }
    }
    if (stars_got != hud_stars) {
        hud_stars = stars_got;
        rect_fast(54, 8, 34, 7, COL_BLUE);
        for (i = 0; i < STARS_NEED; i++) {
            int x = 54 + i * 8;
            if (i < stars_got) {
                rect_fast(x + 2, 9, 3, 6, COL_YELLOW);
                rect_fast(x, 11, 7, 2, COL_YELLOW);
            } else {
                plot(x + 3, 11, COL_GREEN);
            }
        }
    }
    if (pieces != hud_pieces) {
        hud_pieces = pieces;
        rect_fast(92, 8, 34, 7, COL_BLUE);
        draw_text(92, 9, "TRI", COL_GREEN, 1);
        for (i = 0; i < 3; i++) {
            int x = 106 + i * 7;
            if (i < pieces) {
                rect_fast(x + 2, 9, 2, 6, COL_YELLOW);
                rect_fast(x, 9, 2, 3, COL_YELLOW);
                rect_fast(x + 4, 9, 2, 3, COL_YELLOW);
            } else {
                plot(x + 2, 12, COL_GREEN);
            }
        }
    }
}

/* ---------------- entidades: apagar/desenhar ---------------- */

static void erase_ents(void)
{
    int i;
    if (player_drawn) {
        erase_bg(player_px, player_py, 20, 8);
        player_drawn = 0;
    }
    for (i = 0; i < MAX_OCT; i++)
        if (odrawn[i]) {
            erase_bg(opx[i], opy[i], 12, 10);
            odrawn[i] = 0;
        }
    for (i = 0; i < MAX_STAR; i++)
        if (sdrawn[i]) {
            erase_bg(sx[i], sy[i], 8, 8);
            sdrawn[i] = 0;
        }
    for (i = 0; i < MAX_LAVA; i++)
        if (ldrawn[i]) {
            erase_bg(lx[i], ly[i], 4, 4);
            ldrawn[i] = 0;
        }
}

static void draw_ents(void)
{
    int i;
    draw_statics();
    for (i = 0; i < MAX_STAR; i++)
        if (sact[i] && ((frame_no >> 2) & 1) == 0) {
            blit_sprite(sx[i], sy[i], 2, 8,
                        mode == MODE_SEA ? spr_star_sea
                                         : spr_star_sky, 0);
            sdrawn[i] = 1;
        }
    for (i = 0; i < MAX_OCT; i++)
        if (oact[i]) {
            blit_sprite(ox[i], oy[i], 3, 10, spr_octopus,
                        odir[i] < 0);
            opx[i] = ox[i];
            opy[i] = oy[i];
            odrawn[i] = 1;
        }
    for (i = 0; i < MAX_LAVA; i++)
        if (lact[i]) {
            rect_fast(lx[i], ly[i], 4, 4, COL_RED);
            rect_fast(lx[i] + 1, ly[i] + 1, 2, 2, COL_YELLOW);
            ldrawn[i] = 1;
        }
    if (!(invuln > 0 && (frame_no & 4))) {
        if (mode == MODE_SEA)
            blit_sprite(player_x, player_y, 5, 8, spr_dolphin,
                        facing < 0);
        else
            blit_sprite(player_x, player_y, 4, 8,
                        ((frame_no >> 3) & 1) ? spr_gull_up
                                              : spr_gull_dn,
                        facing < 0);
        player_px = player_x;
        player_py = player_y;
        player_drawn = 1;
    }
}

static const signed char wiggle[16] = {
    0, 1, 2, 3, 3, 3, 2, 1, 0, -1, -2, -3, -3, -3, -2, -1
};

static void sync_exposed(void)
{
    int i;
    for (i = 0; i < MAX_OCT; i++) {
        octopus_x[i] = oact[i] ? ox[i] : -1;
        octopus_y[i] = oact[i] ? oy[i] : -1;
    }
    for (i = 0; i < MAX_STAR; i++) {
        star_x[i] = sact[i] ? sx[i] : -1;
        star_y[i] = sact[i] ? sy[i] : -1;
    }
    for (i = 0; i < MAX_LAVA; i++) {
        lava_x[i] = lact[i] ? lx[i] : -1;
        lava_y[i] = lact[i] ? ly[i] : -1;
    }
}

static int difficulty(void)
{
    int d = level + pieces;
    return d > 8 ? 8 : d;
}

static void spawn_stars(int first)
{
    static const unsigned char pos[2][4][2] = {
        {{20,60},{96,52},{40,124},{104,140}},
        {{16,44},{96,48},{48,92},{104,96}}
    };
    int i;
    for (i = 0; i < MAX_STAR; i++) {
        sact[i] = 1;
        sdrawn[i] = 0;
        if (first) {
            sx[i] = pos[mode][i][0];
            sy[i] = pos[mode][i][1];
        } else {
            sx[i] = 8 + (unsigned char)(rng() % 104);
            sy[i] = (mode == MODE_SEA ? 44 : 30) +
                    (unsigned char)(rng() % (mode == MODE_SEA ? 104 : 84));
            if (mode == MODE_SEA) {
                if (sx[i] > 12 && sx[i] < 30) sx[i] += 16;
                if (sx[i] > 52 && sx[i] < 70) sx[i] += 16;
                if (sx[i] > 92 && sx[i] < 110) sx[i] -= 16;
            }
        }
    }
}

static void spawn_octopuses(void)
{
    static const unsigned char lanes[4] = { 56, 92, 128, 72 };
    int i, n = 1 + difficulty();
    if (n > MAX_OCT)
        n = MAX_OCT;
    memset(oact, 0, sizeof(oact));
    memset(odrawn, 0, sizeof(odrawn));
    if (mode != MODE_SEA)
        return;
    for (i = 0; i < n; i++) {
        oact[i] = 1;
        odir[i] = (i & 1) ? -1 : 1;
        ox[i] = odir[i] > 0 ? 2 : 114;
        obase[i] = lanes[i];
        oy[i] = obase[i];
        ofx[i] = 0;
    }
}

static void setup_phase(int first)
{
    memset(lact, 0, sizeof(lact));
    memset(ldrawn, 0, sizeof(ldrawn));
    player_drawn = 0;
    stars_got = 0;
    erupt_timer[0] = 70;
    erupt_timer[1] = 130;
    spawn_stars(first);
    spawn_octopuses();
    draw_background();
    draw_hud(1);
    sync_exposed();
}

static void erupt(int v)
{
    int i, spawned = 0;
    for (i = 0; i < MAX_LAVA && spawned < 2; i++)
        if (!lact[i]) {
            lact[i] = 1;
            ldrawn[i] = 0;
            lx[i] = volc_x[v] - 2 + spawned * 3;
            ly[i] = SEA_Y - 40;
            lvx[i] = spawned ? 1 : -1;
            if ((rng() & 3) == 0)
                lvx[i] = 0;
            lvy[i] = (signed char)(-(5 + (int)(rng() % 3) +
                                   difficulty() / 3));
            lgrav[i] = 0;
            spawned++;
        }
    sfx_start(1);
}

/* ---------------- logica do jogo ---------------- */

static void transform_to_sky(void)
{
    mode = MODE_SKY;
    transforms++;
    player_x = 56;
    player_y = 138;
    player_ax = player_ay = 0;
    facing = 1;
    invuln = 60;
    banner_kind = 1;
    sfx_start(3);
    setup_phase(0);
}

static void transform_to_sea(void)
{
    mode = MODE_SEA;
    transforms++;
    player_x = 54;
    player_y = 38;
    player_ax = player_ay = 0;
    facing = 1;
    invuln = 60;
    pieces++;
    add_score(500U);
    if (pieces >= 3) {
        pieces = 0;
        level++;
        mermaid_freed++;
        add_score(1000U);
        banner_kind = 3;
        sfx_start(7);
    } else {
        banner_kind = 2;
        sfx_start(6);
    }
    setup_phase(0);
}

static void move_octopuses(int speed)
{
    int i;
    if (speed > 11)
        speed = 11;
    for (i = 0; i < MAX_OCT; i++) {
        if (!oact[i])
            continue;
        ofx[i] += speed;
        while (ofx[i] >= 8) {
            if (odir[i] > 0) {
                if (ox[i] >= 114) odir[i] = -1; else ox[i]++;
            } else {
                if (ox[i] == 2) odir[i] = 1; else ox[i]--;
            }
            ofx[i] -= 8;
        }
        oy[i] = obase[i] + wiggle[(frame_no / 4 + i * 5) & 15];
    }
}

/* um passo de simulacao (~30/s); devolve 1 se o jogador morreu */
static int update_step(int input)
{
    int i, step;
    step = dash_timer > 0 ? 2 : 1;

    /* --- arrancada (fogo) --- */
    if (dash_cool > 0)
        dash_cool--;
    if (dash_timer > 0)
        dash_timer--;
    if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE) &&
        dash_cool == 0) {
        dash_timer = 12;
        dash_cool = 45;
        dashes++;
        sfx_start(1);
    }
    prev_input = input;

    /* --- jogador: 8 direcoes, sub-pixel em oitavos --- */
    if (input & MOVE_LEFT) {
        facing = -1;
        player_ax -= 10 * step;
    }
    if (input & MOVE_RIGHT) {
        facing = 1;
        player_ax += 10 * step;
    }
    if (input & MOVE_UP)
        player_ay -= 8 * step;
    if (input & MOVE_DOWN)
        player_ay += 8 * step;
    while (player_ax >= 8) { player_x++; player_ax -= 8; }
    while (player_ax <= -8) { player_x--; player_ax += 8; }
    while (player_ay >= 8) { player_y++; player_ay -= 8; }
    while (player_ay <= -8) { player_y--; player_ay += 8; }
    if (player_x < 0) { player_x = 0; player_ax = 0; }
    if (player_x > 128 - player_w()) {
        player_x = 128 - player_w();
        player_ax = 0;
    }
    if (mode == MODE_SEA) {
        if (player_y < WATER_Y + 2) {
            player_y = WATER_Y + 2;
            player_ay = 0;
        }
        if (player_y > SAND_Y - 8) {
            player_y = SAND_Y - 8;
            player_ay = 0;
        }
    } else {
        if (player_y < HUD_H + 2) {
            player_y = HUD_H + 2;
            player_ay = 0;
        }
        if (player_y > 142) {
            player_y = 142;
            player_ay = 0;
        }
    }

    /* --- transformacao --- */
    if (mode == MODE_SEA && stars_got >= STARS_NEED &&
        player_y <= WATER_Y + 4) {
        transform_to_sky();
        sync_exposed();
        return 0;
    }
    if (mode == MODE_SKY && stars_got >= STARS_NEED &&
        player_y >= 136) {
        transform_to_sea();
        sync_exposed();
        return 0;
    }

    /* --- polvos (mar) --- */
    if (mode == MODE_SEA) {
        move_octopuses(4 + difficulty());
    } else {
        /* --- vulcoes e lava (ceu) --- */
        int interval = 115 - difficulty() * 9;
        if (interval < 45)
            interval = 45;
        for (i = 0; i < 2; i++)
            if (--erupt_timer[i] <= 0) {
                erupt_timer[i] = interval +
                                  (int)(rng() % 40);
                erupt(i);
            }
        for (i = 0; i < MAX_LAVA; i++) {
            int nx, ny;
            if (!lact[i])
                continue;
            if (++lgrav[i] >= 4) {
                lgrav[i] = 0;
                if (lvy[i] < 5)
                    lvy[i]++;
            }
            nx = lx[i] + lvx[i];
            ny = ly[i] + lvy[i];
            if (nx < 0 || nx > 124 || ny >= SEA_Y - 2 ||
                ny < HUD_H) {
                if (ny < HUD_H && lvy[i] < 0) {
                    ly[i] = HUD_H;
                    lvy[i] = 0;
                } else {
                    lact[i] = 0;
                    continue;
                }
            } else {
                lx[i] = (unsigned char)nx;
                ly[i] = (unsigned char)ny;
            }
        }
    }

    /* --- coletar estrelas --- */
    for (i = 0; i < MAX_STAR; i++)
        if (sact[i] &&
            overlap(player_x + 2, player_y + 1, player_w() - 4, 6,
                    sx[i], sy[i], 8, 8)) {
            sact[i] = 0;
            stars_got++;
            add_score(mode == MODE_SEA ? 100U : 200U);
            if (stars_got >= STARS_NEED) {
                banner_kind = 4;
                sfx_start(5);
            } else {
                sfx_start(2);
            }
        }

    /* --- colisoes fatais --- */
    if (invuln <= 0) {
        if (mode == MODE_SEA) {
            for (i = 0; i < MAX_OCT; i++)
                if (oact[i] &&
                    overlap(player_x + 3, player_y + 1,
                            player_w() - 6, 6,
                            ox[i] + 1, oy[i] + 1, 10, 8)) {
                    death_cause = 1;
                    return 1;
                }
            for (i = 0; i < 3; i++)
                if (overlap(player_x + 3, player_y + 1,
                            player_w() - 6, 6,
                            weed_x[i] + 1, weed_top[i],
                            4, SAND_Y - weed_top[i])) {
                    death_cause = 2;
                    return 1;
                }
        } else {
            for (i = 0; i < MAX_LAVA; i++)
                if (lact[i] &&
                    overlap(player_x + 2, player_y + 1,
                            player_w() - 4, 6,
                            lx[i], ly[i], 4, 4)) {
                    death_cause = 3;
                    return 1;
                }
            for (i = 0; i < 2; i++)
                if (overlap(player_x + 2, player_y + 1,
                            player_w() - 4, 6,
                            volc_x[i] - 7, SEA_Y - 30, 14, 30)) {
                    death_cause = 4;
                    return 1;
                }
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
    draw_background();
    draw_hud(1);
}

static void show_banner_kind(void)
{
    if (banner_kind == 1) {
        banner("GAIVOTA!", COL_YELLOW, 40);
    } else if (banner_kind == 2) {
        banner("PECA DO TRIDENTE!", COL_YELLOW, 45);
    } else if (banner_kind == 3) {
        int i;
        banner("SEREIA LIBERTADA!", COL_YELLOW, 30);
        rect_fast(44, 66, 40, 52, COL_BLUE);
        rect_fast(44, 66, 40, 1, COL_YELLOW);
        rect_fast(44, 117, 40, 1, COL_YELLOW);
        blit_sprite(58, 72, 3, 16, spr_mermaid, 0);
        draw_text_c(94, "OBRIGADO!", COL_YELLOW, 1);
        draw_text_c(104, "+1000", COL_GREEN, 1);
        for (i = 0; i < 60; i++) {
            sfx_tick(1);
            frame_wait();
            frame_no++;
        }
        draw_background();
        draw_hud(1);
    } else if (banner_kind == 4) {
        banner(mode == MODE_SEA ? "SUBA A SUPERFICIE!"
                                : "MERGULHE NO MAR!",
               COL_YELLOW, 40);
    }
    banner_kind = 0;
}

static void death_animation(void)
{
    int i;
    deaths++;
    sfx_start(4);
    for (i = 0; i < 24; i++) {
        int r = i < 12 ? i : 24 - i;
        erase_bg(player_x - 2, player_y - 6, 24, 20);
        draw_statics();
        rect_fast(player_x + 6 - r / 2, player_y + 2 - r / 3,
                  4 + r, 4 + r / 2,
                  (i & 1) ? COL_RED : COL_YELLOW);
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    {
        static const char *names[5] =
            {"", "POLVO!", "ALGAS!", "LAVA!", "VULCAO!"};
        banner(names[death_cause], COL_RED, 35);
    }
    sound_off();
}

static void respawn(void)
{
    player_x = mode == MODE_SEA ? 54 : 56;
    player_y = mode == MODE_SEA ? 92 : 70;
    player_ax = player_ay = 0;
    facing = 1;
    invuln = 90;
    dash_timer = dash_cool = 0;
    memset(lact, 0, sizeof(lact));
    memset(ldrawn, 0, sizeof(ldrawn));
    erupt_timer[0] = 80;
    erupt_timer[1] = 140;
    player_drawn = 0;
    draw_background();
    draw_hud(1);
    sync_exposed();
}

static void play_game(void)
{
    unsigned int last_ticks = ticks;
    score = 0;
    lives = 3;
    level = 1;
    mode = MODE_SEA;
    pieces = 0;
    mermaid_freed = 0;
    transforms = 0;
    dashes = 0;
    deaths = 0;
    banner_kind = 0;
    next_extra = 10000U;
    dash_timer = dash_cool = 0;
    prev_input = 0;
    rng_state = (unsigned int)(ticks + frame_no * 37 + 12345U);
    player_x = 54;
    player_y = 92;
    player_ax = player_ay = 0;
    facing = 1;
    invuln = 90;
    weed_limit = SAND_Y;
    setup_phase(1);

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
        if (banner_kind) {
            show_banner_kind();
            last_ticks = ticks;
        }
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */

static void title_text(void)
{
    static const char *lines[4] = {
        "ESTRELAS DO MAR E DO CEU", "3 PECAS LIBERTAM A SEREIA",
        "FOGO: ARRANCADA", "MARCELO COELHO SILVA"
    };
    static const unsigned char cols[4] = {
        COL_YELLOW, COL_GREEN, COL_RED, COL_YELLOW
    };
    int i;
    rect_fast(0, 140, 128, 38, COL_BLUE);
    for (i = 0; i < 4; i++)
        draw_text_c(142 + i * 8, lines[i], cols[i], 1);
}

static void draw_title(void)
{
    score = 0;
    lives = 3;
    level = 1;
    mode = MODE_SEA;
    pieces = 1;
    stars_got = 2;
    player_x = 30; player_y = 82; facing = 1; invuln = 0;
    weed_limit = 140;           /* vale por todo o titulo */
    setup_phase(1);
    sy[3] = 118;                /* estrela acima do texto */
    stars_got = 2;
    pieces = 1;
    draw_hud(1);
    draw_text_c(36, "FATHOM", COL_RED, 3);
    draw_text_c(34, "FATHOM", COL_YELLOW, 3);
    draw_text_c(54, "MC-1000", COL_GREEN, 2);
    blit_sprite(100, 76, 3, 16, spr_mermaid, 0);
    draw_ents();
    title_text();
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
            erase_ents();
            move_octopuses(8);
            player_y = 82 + wiggle[(frame_no / 6) & 15] / 2;
            draw_ents();
            blit_sprite(100, 76, 3, 16, spr_mermaid, 0);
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
    rect_fast(14, 50, 100, 84, COL_GREEN);
    rect_fast(16, 52, 96, 80, COL_BLUE);
    draw_text_c(60, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(58, "FIM DE JOGO", COL_YELLOW, 2);
    blit_sprite(58, 76, 3, 16, spr_mermaid, 0);
    draw_text(30, 98, "PONTOS", COL_GREEN, 1);
    draw_num(58, 98, score, 6, COL_YELLOW);
    draw_text(30, 108, "SEREIAS", COL_GREEN, 1);
    draw_num(62, 108, (unsigned int)mermaid_freed, 2, COL_YELLOW);
    draw_text(30, 118, "RECORDE", COL_GREEN, 1);
    draw_num(62, 118, hi_score, 6, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(128, "NOVO RECORDE!", COL_RED, 1);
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

/*
 * VENTURE MC-1000 - conversao homebrew para o CCE MC-1000
 * -------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do salao das camaras: atravessar
 * o salao, entrar pelas portas das camaras, pegar o tesouro de
 * cada uma desviando e atirando nos monstros (tiro SO na
 * horizontal, como no original de 2600), sair com o tesouro e
 * limpar todas as camaras para avancar de nivel, com monstros
 * mais rapidos. Quem demora no salao e perseguido pelo
 * Hallmonster, invencivel. Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos, camaras e sons sao
 * originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Berzerk MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    certo aqui (e nao o RG6/HGR de 256x192 em 2 cores): a cor
 *    identifica tudo de relance - salao e camaras azuis com
 *    paredes amarelas, portas vermelhas (verdes quando a camara
 *    ja foi limpa), tesouro amarelo/vermelho, monstros de tres
 *    cores, aventureiro de chapeu verde e o Hallmonster amarelo
 *    de olhos vermelhos. Em 2 cores porta, tesouro, monstros e
 *    Hallmonster virariam a mesma tinta. A resolucao menor nao
 *    atrapalha: as camaras sao de corredores largos.
 *  - Desenho incremental: cena desenhada uma vez por salao/camara;
 *    dentro dela so as entidades sao apagadas (save-under) e
 *    redesenhadas, nunca a tela toda.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco atira). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: 8 direcoes para mover; fogo atira so na horizontal
 * (esquerda/direita conforme o lado apontado), dentro das
 * camaras. No salao nao ha tiro: fuja do Hallmonster.
 */

#pragma output nostreams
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
#define NCHAMBERS   6
#define MAXMON      5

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

/* ---------------- fonte 3x5 original (15 bits por glifo) ---- */
static const char font_chars[] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-!/";
static const unsigned int font_bits[] = {
    0x0000, 0xF6DE, 0x592E, 0xE7CE, 0xE59E, 0xB792, 0xF39E, 0xF3DE, 0xE524, 0xF7DE, 0xF79E, 0x57DA, 0xD75C, 0x7246, 0xD6DC, 0xF34E, 0xF348, 0x72D6, 0xB7DA, 0xE92E, 0x24D4, 0xB75A, 0x924E, 0xBFDA, 0xBFFA, 0x56D4, 0xD748, 0x56A2, 0xD75A, 0x711C, 0xE924, 0xB6DE, 0xB6D4, 0xB6FA, 0xB55A, 0xB524, 0xE54E, 0x0380, 0x4904, 0x2548
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    int r, col, idx;
    unsigned int bits;
    for (; *s; s++) {
        idx = 0;
        while (font_chars[idx] && font_chars[idx] != *s)
            idx++;
        bits = font_bits[idx];
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++) {
                if (bits & 0x8000)
                    rect_fast(x + col + col * (scale - 1),
                              y + r + r * (scale - 1),
                              scale, scale, c);
                bits <<= 1;
            }
        x += 4 * scale;
    }
}

static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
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



static const unsigned char spr_player[] = { 0x0F,0x00,0xF0,0x00,0x3F,0x00,0xFC,0x00,0xFF,0x00,0xFF,0x00,0x0F,0x05,0xF0,0x50,0x0F,0x06,0xF0,0x90,0x03,0x01,0xC0,0x40,0x3F,0x3F,0xFC,0xFC,0xFF,0x7D,0xFF,0x7D,0xCF,0x4F,0xF3,0xF1,0x0F,0x00,0xF0,0x00,0x0C,0x00,0x30,0x00,0x3C,0x00,0x3C,0x00 }; /* 8x12 wb=2 */
static const unsigned char spr_monster_r[] = { 0x30,0x30,0x0C,0x0C,0x0C,0x0C,0x30,0x30,0x03,0x03,0xC0,0xC0,0x3F,0x3F,0xFC,0xFC,0xFF,0xF5,0xFF,0x5F,0xFF,0xF7,0xFF,0xDF,0xFF,0xFF,0xFF,0xFF,0x3F,0x3D,0xFC,0x7C,0x3F,0x3F,0xFC,0xFC,0x0C,0x0C,0x30,0x30,0x30,0x30,0x0C,0x0C,0xF0,0xF0,0x0F,0x0F }; /* 8x12 wb=2 */
static const unsigned char spr_monster_g[] = { 0x30,0x00,0x0C,0x00,0x0C,0x00,0x30,0x00,0x03,0x00,0xC0,0x00,0x3F,0x00,0xFC,0x00,0xFF,0x05,0xFF,0x50,0xFF,0x04,0xFF,0x10,0xFF,0x00,0xFF,0x00,0x3F,0x0D,0xFC,0x70,0x3F,0x00,0xFC,0x00,0x0C,0x00,0x30,0x00,0x30,0x00,0x0C,0x00,0xF0,0x00,0x0F,0x00 }; /* 8x12 wb=2 */
static const unsigned char spr_monster_y[] = { 0x30,0x10,0x0C,0x04,0x0C,0x04,0x30,0x10,0x03,0x01,0xC0,0x40,0x3F,0x15,0xFC,0x54,0xFF,0x5F,0xFF,0xF5,0xFF,0x5D,0xFF,0x75,0xFF,0x55,0xFF,0x55,0x3F,0x1D,0xFC,0x74,0x3F,0x15,0xFC,0x54,0x0C,0x04,0x30,0x10,0x30,0x10,0x0C,0x04,0xF0,0x50,0x0F,0x05 }; /* 8x12 wb=2 */
static const unsigned char spr_treasure[] = { 0x0F,0x05,0xF0,0x50,0x3F,0x1F,0xFC,0xF4,0xFF,0x74,0xFF,0x1D,0xFF,0x7D,0xFF,0x7D,0xFF,0x55,0xFF,0x55,0xFF,0xFD,0xFF,0x7F,0xFF,0xFC,0xFF,0x3F,0xFF,0xFD,0xFF,0x7F,0xFF,0xFF,0xFF,0xFF,0x3F,0x15,0xFC,0x54 }; /* 8x10 wb=2 */
static const unsigned char spr_hallmonster[] = { 0x03,0x01,0xFF,0x55,0xC0,0x40,0x3F,0x15,0xFF,0x55,0xFC,0x54,0xFF,0x5F,0xFF,0x55,0xFF,0xF5,0xFF,0x5F,0xFF,0x55,0xFF,0xF5,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0xFF,0xFF,0x55,0x3F,0x15,0xFF,0x55,0xFC,0x54,0x0C,0x04,0xFF,0x55,0x30,0x10,0x0C,0x04,0xC3,0x41,0x30,0x10,0x0C,0x04,0xC3,0x41,0x30,0x10,0x3C,0x14,0xC3,0x41,0x3C,0x14,0xF0,0x50,0xC3,0x41,0x0F,0x05 }; /* 12x12 wb=3 */
static const unsigned char spr_explosion[] = { 0x0C,0x04,0x30,0x10,0xCF,0xC7,0xF3,0xD3,0x3F,0x1F,0xFC,0xF4,0xFF,0xF5,0xFF,0x5F,0xFF,0xD0,0xFF,0x07,0xFF,0xD1,0xFF,0x47,0xFF,0xD0,0xFF,0x07,0xFF,0xF5,0xFF,0x5F,0x3F,0x1F,0xFC,0xF4,0xCF,0xC7,0xF3,0xD3,0x0C,0x04,0x30,0x10,0x00,0x00,0x00,0x00 }; /* 8x12 wb=2 */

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
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;   /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;  /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) != 0 ||  /* M */
                     (scan_line(0xEF) & 0x08) != 0;    /* espaco */
    if (input_fire_joy || input_fire_key)
        input |= MOVE_FIRE;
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
 * Canal A: efeitos. Ruido no canal C: explosoes e choque.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. Sons originais. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;

static void ay_write(unsigned char reg, unsigned char val)
{
    z80_outp(0x20, reg);
    z80_outp(0x60, val);
}

static void ay_tone(int chan, int period, int vol)
{
    ay_write((unsigned char)(chan * 2), (unsigned char)period);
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
    int chan;
    ay_write(7, AY_MIXER);
    for (chan = 0; chan < 3; chan++)
        ay_tone(chan, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

/* tipos: 1 tiro 3 explosao/choque 4 morte
 * 5 bonus 6 alarme do Otto */
static void sfx_start(int kind)
{
    sfx_kind = kind;
    {
        static const unsigned char dur[7] =
            {0, 12, 10, 18, 45, 40, 36};
        sfx_frames = dur[kind];
    }
}

static void sfx_tick(int dt)
{
    int elapsed;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    if (sfx_kind == 1) {
        ay_tone(0, 70 + (12 - sfx_frames) * 26, 11);   /* tiro */
    } else if (sfx_kind == 3) {
        ay_noise(9, 12);                               /* explosao */
        ay_tone(0, 420, 7);
    } else if (sfx_kind == 4) {
        ay_tone(0, 110 + (45 - sfx_frames) * 11, 12);  /* morte */
        ay_noise(12, 6);
    } else if (sfx_kind == 5) {
        elapsed = 40 - sfx_frames;                     /* bonus */
        ay_tone(0, 191 - (elapsed / 8) * 24, 11);
    } else if (sfx_kind == 6) {
        ay_tone(0, ((36 - sfx_frames) / 6) & 1 ? 150 : 230, 11);
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int player_x, player_y;
int player_fx, player_fy;
unsigned int score;
int lives;
int level;
int game_state;                 /* 0 titulo 1 jogando 2 fim */
int in_chamber;                 /* 0 salao 1 dentro de camara */
int current_chamber;            /* 0..5 */
int chambers_mask;              /* bit por camara limpa */
int treasures;                  /* camaras limpas neste nivel */
int treasure_taken;             /* carregando o tesouro */
int treasure_x, treasure_y;
int monsters_alive, monsters_total;
int hallmonster_active, hallmonster_x, hallmonster_y;
int hallmonster_fx, hallmonster_fy;
int hall_timer;                 /* quadros ate o Hallmonster */
int bullet_active, bullet_x, bullet_y;
int shots_fired, monsters_killed, death_cause;
int invuln;
/* monstros: fx,fy em 1/16 px; x,y pixel; state 0 fora 1 vivo
 * 2 explodindo; kind 0/1/2 (cor); spd velocidade em px/s.
 * Layout fixo de 10 bytes, o smoke test le os bytes daqui. */
struct Monster {
    int fx, fy;
    unsigned char x, y, state, kind, spd, dying;
};
struct Monster monsters[MAXMON];

static int frame_no, drawn_scene;
static int face_x, fire_cooldown, fire_armed, player_moving;
static int player_exploding;
static int bullet_fx, bullet_fy, bullet_vx;
static int hallmonster_age;

static int iabs(int v) { return v < 0 ? -v : v; }
static int isign(int v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }
static int cap_hi(int v, int hi) { return v > hi ? hi : v; }
static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)cap_hi((int)(score / 10), 255);
}

static void add_score(int points)
{
    score = (unsigned int)((int)score + points);
    mirror_score();
}

/* portas do salao: 0,1,2 em cima; 3,4,5 embaixo */
static const unsigned char door_cx[3] = {28, 64, 100};

/* obstaculos do salao (pilares): x,y,w,h */
static const unsigned char hall_obs[4][4] = {
    {28, 54, 12, 30}, {88, 54, 12, 30},
    {28, 128, 12, 30}, {88, 128, 12, 30}
};

/* obstaculos de cada camara: 3 retangulos x,y,w,h (w=0: vazio).
 * Todos deixam passagem: nenhuma camara fecha o caminho. */
static const unsigned char chamber_obs[NCHAMBERS][3][4] = {
    {{14, 62, 40, 8}, {74, 62, 40, 8}, {52, 112, 24, 8}},
    {{18, 48, 8, 64}, {102, 48, 8, 64}, {40, 100, 48, 8}},
    {{10, 56, 64, 8}, {54, 96, 64, 8}, {10, 136, 64, 8}},
    {{56, 44, 16, 44}, {24, 96, 80, 8}, {56, 112, 16, 40}},
    {{14, 44, 28, 28}, {86, 44, 28, 28}, {44, 118, 40, 8}},
    {{10, 52, 44, 8}, {74, 84, 44, 8}, {10, 116, 44, 8}}
};
static const unsigned char treasure_pos[NCHAMBERS][2] = {
    {60, 26}, {12, 26}, {108, 26}, {60, 26}, {12, 132}, {108, 132}
};
/* nascimentos dos monstros, longe da porta de entrada (embaixo) */
static const unsigned char monster_pos[MAXMON][2] = {
    {14, 28}, {106, 28}, {14, 150}, {106, 150}, {30, 76}
};

static int door_gap_at(int x, int bottom)
{
    int i, idx;
    for (i = 0; i < 3; i++) {
        idx = bottom ? i + 3 : i;
        if (x >= door_cx[i] - 6 && x <= door_cx[i] + 5 &&
            !(chambers_mask & (1 << idx)))
            return idx;
    }
    return -1;
}

/* ponto dentro de parede/obstaculo (portas abertas livres) */
static int solid_at(int x, int y)
{
    int i;
    const unsigned char *o;
    if (x < 3 || x >= 125)
        return 1;
    if (y < HUD_H + 3) {
        if (!in_chamber && door_gap_at(x, 0) >= 0)
            return 0;
        return 1;
    }
    if (y >= 186) {
        if (in_chamber && x >= 58 && x <= 69)
            return 0;
        if (!in_chamber && door_gap_at(x, 1) >= 0)
            return 0;
        return 1;
    }
    if (in_chamber)
        o = chamber_obs[current_chamber][0];
    else
        o = hall_obs[0];
    for (i = 0; i < (in_chamber ? 3 : 4); i++, o += 4) {
        if (o[2] && x >= o[0] && x < o[0] + o[2] &&
            y >= o[1] && y < o[1] + o[3])
            return 1;
    }
    return 0;
}

/* caixa de colisao: miolo 6x10 do sprite 8x12 */
static int hitbox_solid(int px, int py)
{
    return solid_at(px + 1, py + 1) || solid_at(px + 6, py + 1) ||
           solid_at(px + 1, py + 10) || solid_at(px + 6, py + 10);
}

static int hall_time(void)
{
    int t = 22 - level;
    if (t < 12)
        t = 12;
    return t * 30;
}

static void setup_hall(int px, int py)
{
    in_chamber = 0;
    drawn_scene = 0;
    player_x = px;
    player_y = py;
    player_fx = px << 4;
    player_fy = py << 4;
    bullet_active = 0;
    treasure_taken = 0;
    hallmonster_active = 0;
    hallmonster_age = 0;
    hall_timer = hall_time();
    monsters_alive = 0;
    monsters_total = 0;
    memset(monsters, 0, sizeof(monsters));
}

static void setup_chamber(int idx)
{
    int i, spd;
    struct Monster *m;
    in_chamber = 1;
    current_chamber = idx;
    drawn_scene = idx + 1;
    player_x = 60;
    player_y = 166;
    player_fx = player_x << 4;
    player_fy = player_y << 4;
    face_x = 1;
    bullet_active = 0;
    treasure_taken = 0;
    treasure_x = treasure_pos[idx][0];
    treasure_y = treasure_pos[idx][1];
    hallmonster_active = 0;
    invuln = 25;
    monsters_total = 3;
    if (idx >= 4)
        monsters_total++;
    if (level >= 2)
        monsters_total++;
    if (monsters_total > MAXMON)
        monsters_total = MAXMON;
    monsters_alive = monsters_total;
    memset(monsters, 0, sizeof(monsters));
    m = monsters;
    for (i = 0; i < monsters_total; i++, m++) {
        m->x = monster_pos[i][0];
        m->y = monster_pos[i][1];
        m->fx = m->x << 4;
        m->fy = m->y << 4;
        m->state = 1;
        m->kind = (unsigned char)(i % 3);
        spd = 19 + (level - 1) * 3 + idx + (i % 3) * 2;
        m->spd = (unsigned char)cap_hi(spd, 42);
    }
}

/* ---------------- desenho ---------------- */
#define NSAVE 10
static unsigned char save_buf[9 * 36 + 48];
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_on[NSAVE],
                     save_w[NSAVE];

static void save_under(int slot, int x, int y, int wb)
{
    int r;
    unsigned char *dst = save_buf + (slot << 5) + (slot << 2);
    const unsigned char *src =
        (const unsigned char *)(0x8000 + y * 32 + (x >> 2));
    save_bx[slot] = (unsigned char)(x >> 2);
    save_y[slot] = (unsigned char)y;
    save_w[slot] = (unsigned char)wb;
    save_on[slot] = 1;
    for (r = 0; r < 12; r++, src += 32, dst += wb)
        memcpy(dst, src, wb);
}

static void restore_under(int slot)
{
    int r, wb;
    unsigned char *dst;
    const unsigned char *src = save_buf + (slot << 5) + (slot << 2);
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    wb = save_w[slot];
    dst = (unsigned char *)(0x8000 + save_y[slot] * 32 +
                            save_bx[slot]);
    for (r = 0; r < 12; r++, dst += 32, src += wb)
        memcpy(dst, src, wb);
}

struct TextItem {
    unsigned char x, y, color, scale;
    const char *s;
};

static void draw_texts(const struct TextItem *t, int n)
{
    for (; n > 0; n--, t++)
        draw_text(t->x, t->y, t->s, t->color, t->scale);
}

static int hud_val[6];

static void hud_num(int idx, int x, int y, int digits, int value)
{
    if (value == hud_val[idx])
        return;
    hud_val[idx] = value;
    rect_fast(x, y, digits * 4, 5, COL_BLUE);
    draw_num(x, y, (unsigned int)value, digits, COL_YELLOW);
}

static void draw_hud(int force)
{
    static const struct TextItem labels[] = {
        {2, 2, COL_GREEN, 1, "PTS"},
        {46, 2, COL_GREEN, 1, "NIVEL"},
        {2, 9, COL_GREEN, 1, "VIDAS"},
        {40, 9, COL_GREEN, 1, "SALAS"},
        {84, 9, COL_GREEN, 1, "MON"}
    };
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_texts(labels, 5);
        draw_text(68, 9, "/6", COL_GREEN, 1);
        hud_val[0] = hud_val[1] = hud_val[2] = -1;
        hud_val[3] = hud_val[4] = hud_val[5] = -1;
    }
    hud_num(0, 16, 2, 6, (int)score);
    hud_num(1, 68, 2, 2, level);
    hud_num(2, 24, 9, 1, lives);
    hud_num(3, 62, 9, 1, treasures);
    hud_num(5, 98, 9, 1, in_chamber ? monsters_alive : 0);
    if (treasure_taken != hud_val[4]) {
        hud_val[4] = treasure_taken;
        rect_fast(112, 1, 12, 13, COL_BLUE);
        if (treasure_taken)
            blit_sprite(114, 2, 2, 10, spr_treasure, 0);
    }
}

static void draw_wall_rect(int x, int y, int len, int vert)
{
    if (vert) {
        rect_fast(x, y, 3, len, COL_YELLOW);
        rect_fast(x + 1, y, 1, len, COL_RED);
    } else {
        rect_fast(x, y, len, 3, COL_YELLOW);
        rect_fast(x, y + 1, len, 1, COL_RED);
    }
}

static void draw_obstacle(int x, int y, int w, int h)
{
    rect_fast(x, y, w, h, COL_GREEN);
    rect_fast(x, y, w, 2, COL_YELLOW);
    if (h > 6)
        rect_fast(x + 2, y + h - 3, w - 4, 1, COL_RED);
}

/* porta do salao: vermelha fechada p/ camara por limpar,
 * verde quando a camara ja foi limpa (nao abre de novo) */
static void draw_door(int idx)
{
    int i = idx % 3;
    int x = door_cx[i] - 6;
    int y = idx < 3 ? HUD_H : 186;
    unsigned char c = (chambers_mask & (1 << idx)) ?
                      COL_GREEN : COL_RED;
    rect_fast(x, y, 12, 6, c);
    rect_fast(x, y, 12, 1, COL_YELLOW);
    rect_fast(x, y + 5, 12, 1, COL_YELLOW);
    rect_fast(door_cx[i] + 2, y + 2, 2, 2, COL_YELLOW);
    draw_num(door_cx[i] - 2, idx < 3 ? HUD_H + 8 : 178,
             (unsigned int)(idx + 1), 1, COL_YELLOW);
}

/* cena inteira: so na troca de salao/camara */
static void draw_scene(void)
{
    int i, x, y;
    const unsigned char *o;
    draw_hud(1);
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    for (y = 30; y < 186; y += 18)      /* piso pontilhado */
        for (x = 10 + ((y / 18) & 1) * 8; x < 124; x += 18)
            rect_fast(x, y, 2, 2, COL_GREEN);
    /* laterais */
    draw_wall_rect(0, HUD_H, 192 - HUD_H, 1);
    draw_wall_rect(125, HUD_H, 192 - HUD_H, 1);
    if (in_chamber) {
        draw_wall_rect(0, HUD_H, 128, 0);
        draw_wall_rect(0, 186, 58, 0);
        draw_wall_rect(70, 186, 58, 0);
        rect_fast(58, 186, 12, 6, COL_GREEN);   /* saida */
        rect_fast(58, 186, 12, 1, COL_YELLOW);
        rect_fast(58, 191, 12, 1, COL_YELLOW);
        o = chamber_obs[current_chamber][0];
        for (i = 0; i < 3; i++, o += 4)
            if (o[2])
                draw_obstacle(o[0], o[1], o[2], o[3]);
        draw_text(6, 22, "CAMARA", COL_GREEN, 1);
        draw_num(32, 22, (unsigned int)(current_chamber + 1), 1,
                 COL_YELLOW);
    } else {
        /* topo e base com vao das 3 portas */
        draw_wall_rect(0, HUD_H, 22, 0);
        draw_wall_rect(34, HUD_H, 24, 0);
        draw_wall_rect(70, HUD_H, 24, 0);
        draw_wall_rect(106, HUD_H, 22, 0);
        draw_wall_rect(0, 186, 22, 0);
        draw_wall_rect(34, 186, 24, 0);
        draw_wall_rect(70, 186, 24, 0);
        draw_wall_rect(106, 186, 22, 0);
        o = hall_obs[0];
        for (i = 0; i < 4; i++, o += 4)
            draw_obstacle(o[0], o[1], o[2], o[3]);
        for (i = 0; i < NCHAMBERS; i++)
            draw_door(i);
        draw_text(46, 100, "SALAO", COL_GREEN, 1);
    }
}

static const unsigned char *monster_sprite(int kind)
{
    if (kind == 1)
        return spr_monster_g;
    if (kind == 2)
        return spr_monster_y;
    return spr_monster_r;
}

static void erase_entities(void)
{
    int i;
    if (bullet_active)
        rect_fast(bullet_x, bullet_y, 3, 2, COL_BLUE);
    for (i = NSAVE - 1; i >= 0; i--)
        restore_under(i);
}

static void draw_slot(int slot, int x, int y, int wb, int h,
                      const unsigned char *spr)
{
    x = clampi(x, 0, wb == 3 ? 112 : 116);
    y = clampi(y, HUD_H, 180);
    save_under(slot, x, y, wb + 1);
    blit_sprite(x, y, wb, h, spr, 0);
}

static void draw_entities(void)
{
    int i;
    struct Monster *m;
    if ((in_chamber && !treasure_taken) || game_state == 0)
        draw_slot(8, treasure_x, treasure_y, 2, 10, spr_treasure);
    if (in_chamber || game_state == 0) {
        m = monsters;
        for (i = 0; i < MAXMON; i++, m++) {
            if (m->state == 0)
                continue;
            draw_slot(1 + i, m->x,
                      m->y + (((frame_no >> 3) + i) & 1),
                      2, 12, m->state == 2 ? spr_explosion :
                      monster_sprite(m->kind));
        }
    }
    if (hallmonster_active)
        draw_slot(9, hallmonster_x,
                  hallmonster_y - ((frame_no >> 2) & 1) * 2,
                  3, 12, spr_hallmonster);
    if (player_exploding)
        draw_slot(0, player_x, player_y, 2, 12, spr_explosion);
    else if (!(invuln > 0 && ((frame_no >> 2) & 1)))
        draw_slot(0, player_x,
                  player_y + (player_moving &&
                              ((frame_no >> 2) & 1)),
                  2, 12, spr_player);
    if (bullet_active)
        rect_fast(bullet_x, bullet_y, 3, 2, COL_YELLOW);
}

/* ---------------- atualizacao ---------------- */
/* entra na camara idx (porta do salao) */
static void enter_chamber(int idx)
{
    setup_chamber(idx);
    sfx_start(5);
}

/* sai da camara pela porta de baixo; com o tesouro, limpa a
 * camara; limpando a ultima, avanca de nivel */
static void exit_chamber(void)
{
    int idx = current_chamber;
    int cx = door_cx[idx % 3] - 4;
    if (treasure_taken && !(chambers_mask & (1 << idx))) {
        chambers_mask |= (1 << idx);
        treasures++;
        sfx_start(5);
        if (chambers_mask == 0x3F) {
            level++;
            chambers_mask = 0;
            treasures = 0;
            add_score(1000);
            setup_hall(60, 100);
            invuln = 40;
            return;
        }
    }
    setup_hall(cx, idx < 3 ? 26 : 162);
    invuln = 20;
}

/* devolve 0 normal, 2 trocou de cena (salao/camara) */
static int update_player(int input)
{
    int dx, dy, inc, nx, ny, cx, cy, idx;
    dx = (input & MOVE_RIGHT) ? 1 : 0;
    if (input & MOVE_LEFT) dx--;
    dy = (input & MOVE_DOWN) ? 1 : 0;
    if (input & MOVE_UP) dy--;
    if (dx)
        face_x = dx;
    player_moving = 0;
    if (fire_cooldown > 0)
        fire_cooldown--;
    if (!(input & MOVE_FIRE))
        fire_armed = 1;

    /* tiro SO na horizontal, e so dentro das camaras */
    if ((input & MOVE_FIRE) && in_chamber && fire_armed &&
        !bullet_active && fire_cooldown == 0) {
        int dir = dx ? dx : face_x;
        bullet_active = 1;
        bullet_fx = player_fx + (4 + dir * 7) * 16;
        bullet_fy = player_fy + 5 * 16;
        bullet_vx = dir * ((150 * 17) >> 5);
        bullet_x = bullet_fx >> 4;
        bullet_y = bullet_fy >> 4;
        shots_fired++;
        fire_cooldown = 8;
        fire_armed = 0;
        sfx_start(1);
    }

    inc = (52 * 17) >> 5;
    if (dx) {
        nx = (player_fx + dx * inc) >> 4;
        if (!hitbox_solid(nx, player_y)) {
            player_fx += dx * inc;
            player_x = nx;
            player_moving = 1;
        }
    }
    if (dy) {
        ny = (player_fy + dy * inc) >> 4;
        if (!hitbox_solid(player_x, ny)) {
            player_fy += dy * inc;
            player_y = ny;
            player_moving = 1;
        }
    }

    cx = player_x + 4;
    cy = player_y + 6;
    if (in_chamber) {
        if (cy >= 186 && cx >= 58 && cx <= 69) {
            exit_chamber();
            return 2;
        }
        if (!treasure_taken &&
            iabs(player_x - treasure_x) < 7 &&
            iabs(player_y - treasure_y) < 9) {
            treasure_taken = 1;
            add_score(200 + cap_hi(level - 1, 8) * 50);
            sfx_start(5);
        }
    } else {
        if (cy <= 22) {
            idx = door_gap_at(cx, 0);
            if (idx >= 0) {
                enter_chamber(idx);
                return 2;
            }
        }
        if (cy >= 185) {
            idx = door_gap_at(cx, 1);
            if (idx >= 0) {
                enter_chamber(idx);
                return 2;
            }
        }
    }
    return 0;
}

static void kill_monster(struct Monster *m)
{
    if (m->state != 1)
        return;
    m->state = 2;
    m->dying = 14;
    monsters_alive--;
    monsters_killed++;
    add_score(100);
    sfx_start(3);
}

static void update_bullet(void)
{
    int s, bx, by;
    struct Monster *m;
    if (!bullet_active)
        return;
    for (s = 0; s < 3 && bullet_active; s++) {
        bullet_fx += bullet_vx / 3;
        bx = bullet_fx >> 4;
        by = bullet_fy >> 4;
        bullet_x = bx;
        bullet_y = by;
        if (bx < 4 || bx > 122 || solid_at(bx, by) ||
            solid_at(bx + 2, by + 1)) {
            bullet_active = 0;
            break;
        }
        for (m = monsters; m < monsters + MAXMON; m++)
            if (m->state == 1 && bx >= m->x && bx < m->x + 8 &&
                by >= m->y && by < m->y + 12) {
                kill_monster(m);
                bullet_active = 0;
                break;
            }
    }
}

static int monster_try_move(struct Monster *m, int dx, int dy,
                            int inc)
{
    int mx, my;
    if (dx == 0 && dy == 0)
        return 0;
    mx = dx * inc;
    my = dy * inc;
    if (dx && dy) {
        mx -= (mx >> 2);
        my -= (my >> 2);
    }
    if (hitbox_solid((m->fx + mx) >> 4, (m->fy + my) >> 4))
        return 0;
    m->fx += mx;
    m->fy += my;
    m->x = (unsigned char)(m->fx >> 4);
    m->y = (unsigned char)(m->fy >> 4);
    return 1;
}

/* monstros perseguem o aventureiro, contornando obstaculos
 * deslizando; encostar mata (devolve 1) */
static int update_monsters(int dt)
{
    int i, dx, dy, inc;
    struct Monster *m = monsters;
    if (!in_chamber)
        return 0;
    for (i = 0; i < MAXMON; i++, m++) {
        if (m->state == 2) {
            if (m->dying <= dt)
                m->state = 0;
            else
                m->dying -= dt;
            continue;
        }
        if (m->state != 1)
            continue;
        dx = iabs(player_x - m->x) < 3 ? 0 :
             isign(player_x - m->x);
        dy = iabs(player_y - m->y) < 3 ? 0 :
             isign(player_y - m->y);
        inc = ((m->spd * 17) >> 5) * dt;
        if (!monster_try_move(m, dx, dy, inc)) {
            if (!monster_try_move(m, dx, 0, inc)) {
                if (!monster_try_move(m, 0, dy, inc)) {
                    /* preso: tenta o lado, alternando */
                    int side = ((frame_no >> 4) + i) & 1 ? 1 : -1;
                    if (dx)
                        monster_try_move(m, 0, side, inc);
                    else
                        monster_try_move(m, side, 0, inc);
                }
            }
        }
        if (invuln <= 0 && iabs(m->x - player_x) < 6 &&
            iabs(m->y - player_y) < 10) {
            death_cause = 2;
            return 1;
        }
    }
    return 0;
}

/* Hallmonster: aparece se demorar no salao, atravessa os
 * pilares, e invencivel (no salao nem ha tiro) e mata ao
 * encostar. Entrar numa camara o faz sumir e zera o relogio. */
static int update_hallmonster(int dt)
{
    int dx, dy, inc, speed;
    if (in_chamber)
        return 0;
    if (!hallmonster_active) {
        hall_timer -= dt;
        if (hall_timer <= 0) {
            hallmonster_active = 1;
            hallmonster_age = 0;
            hallmonster_x = player_x < 64 ? 106 : 10;
            hallmonster_y = player_y < 104 ? 162 : 26;
            hallmonster_fx = hallmonster_x << 4;
            hallmonster_fy = hallmonster_y << 4;
            sfx_start(6);
        }
        return 0;
    }
    hallmonster_age += dt;
    speed = 30 + level * 2 + hallmonster_age / 180;
    speed = cap_hi(speed, 48);
    dx = iabs(player_x - hallmonster_x) < 2 ? 0 :
         isign(player_x - hallmonster_x);
    dy = iabs(player_y - hallmonster_y) < 2 ? 0 :
         isign(player_y - hallmonster_y);
    inc = ((speed * 17) >> 5) * dt;
    if (dx && dy)
        inc -= inc >> 2;
    hallmonster_fx = clampi(hallmonster_fx + dx * inc,
                            4 << 4, 112 << 4);
    hallmonster_fy = clampi(hallmonster_fy + dy * inc,
                            20 << 4, 174 << 4);
    hallmonster_x = hallmonster_fx >> 4;
    hallmonster_y = hallmonster_fy >> 4;
    if (invuln <= 0 && iabs(hallmonster_x - player_x) < 9 &&
        iabs(hallmonster_y - player_y) < 10) {
        death_cause = 3;
        return 1;
    }
    return 0;
}

static void death_animation(void)
{
    int i;
    sfx_start(4);
    invuln = 0;
    player_exploding = 1;
    for (i = 0; i < 24; i++) {
        erase_entities();
        frame_no++;
        draw_entities();
        sfx_tick(1);
        frame_wait();
    }
    player_exploding = 0;
    sound_off();
}

static void play_game(void)
{
    unsigned int last_ticks = ticks;

    game_state = 1;
    score = 0;
    lives = 3;
    level = 1;
    chambers_mask = 0;
    treasures = 0;
    death_cause = 0;
    shots_fired = 0;
    monsters_killed = 0;
    fire_cooldown = 0;
    fire_armed = 0;
    player_exploding = 0;
    setup_hall(60, 100);
    invuln = 30;
    draw_scene();
    draw_entities();
    mirror_score();

    while (lives > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 6) dt = 6;
        frame_no++;

        erase_entities();
        /* transicao externa (poke do smoke test) */
        if ((in_chamber ? current_chamber + 1 : 0) != drawn_scene) {
            if (in_chamber)
                setup_chamber(current_chamber);
            else
                setup_hall(player_x, player_y);
            draw_scene();
        }
        input = read_input();
        for (step = 0; step < dt && result == 0; step++) {
            result = update_player(input);
            if (result == 0)
                update_bullet();
            if (invuln > 0)
                invuln--;
        }
        if (result == 0) {
            if (update_monsters(dt))
                result = 1;
            else if (update_hallmonster(dt))
                result = 1;
        }

        if (result == 2) {              /* trocou de cena */
            draw_scene();
            draw_entities();
            draw_hud(0);
            sfx_tick(dt);
            frame_wait();
            last_ticks = ticks;
            continue;
        }
        if (result == 1) {              /* morreu */
            lives--;
            draw_hud(0);
            death_animation();
            if (lives <= 0)
                break;
            /* renasce no salao; camaras limpas ficam limpas,
             * tesouro carregado se perde */
            setup_hall(60, 100);
            invuln = 40;
            draw_scene();
            draw_entities();
            last_ticks = ticks;
            continue;
        }
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_box(int x, int y, int w, int h)
{
    rect_fast(x, y, w, h, COL_GREEN);
    rect_fast(x + 2, y + 2, w - 4, h - 4, COL_BLUE);
}

static void draw_title(void)
{
    static const struct TextItem texts[] = {
        {23, 32, COL_RED, 3, "VENTURE"},
        {23, 30, COL_YELLOW, 3, "VENTURE"},
        {14, 152, COL_RED, 1, "PEGUE OS TESOUROS"},
        {14, 162, COL_GREEN, 1, "TIRO SO NA HORIZONTAL"},
        {24, 174, COL_GREEN, 1, "MARCELO COELHO SILVA"}
    };
    game_state = 0;
    level = 1;
    chambers_mask = 0;
    treasures = 0;
    lives = 3;
    score = 0;
    setup_hall(34, 116);
    invuln = 0;
    player_moving = 1;
    treasure_x = 48;
    treasure_y = 134;
    monsters[0].x = 72;
    monsters[0].y = 134;
    monsters[0].fx = 72 << 4;
    monsters[0].fy = 134 << 4;
    monsters[0].state = 1;
    monsters[0].kind = 0;
    hallmonster_active = 1;
    hallmonster_x = 82;
    hallmonster_y = 112;
    hallmonster_fx = 82 << 4;
    hallmonster_fy = 112 << 4;
    draw_scene();
    draw_box(14, 24, 100, 36);
    draw_box(8, 146, 112, 44);
    draw_texts(texts, 5);
    draw_entities();
}

static int fire_pressed(int *prev)
{
    int input = read_input();
    int edge = (input & MOVE_FIRE) && !(*prev & MOVE_FIRE);
    *prev = input;
    return edge;
}

static void title_screen(void)
{
    int prev = 0xFFFF;
    draw_title();
    for (;;) {
        if (fire_pressed(&prev)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return;
        }
        frame_wait();
        frame_no++;
        if ((frame_no & 3) == 0) {
            erase_entities();
            draw_entities();
        }
        if ((frame_no & 15) == 0) {
            rect_fast(14, 100, 100, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text(18, 101, "M TECLADO FOGO JOYSTICK",
                          COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int prev = 0xFFFF;
    static const struct TextItem texts[] = {
        {26, 64, COL_RED, 2, "FIM DE JOGO"},
        {26, 62, COL_YELLOW, 2, "FIM DE JOGO"},
        {30, 86, COL_GREEN, 1, "PTS"},
        {44, 126, COL_GREEN, 1, "FOGO VOLTA"}
    };
    game_state = 2;
    erase_entities();
    draw_box(14, 52, 100, 84);
    draw_texts(texts, 4);
    draw_num(46, 86, score, 6, COL_YELLOW);
    for (;;) {
        if (fire_pressed(&prev))
            return;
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
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    memset((void *)page, 0xFF, 256);   /* musica/shape desligados */
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    memset((void *)MC_RECORD, 0, 16);
    memset((void *)MC_KEY0, 0xFF, 4);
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

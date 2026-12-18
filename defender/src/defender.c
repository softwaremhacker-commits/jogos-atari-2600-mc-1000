/*
 * DEFENDER MC-1000 - conversao homebrew para o CCE MC-1000
 * Recriacao original em C (z88dk, +mc1000), inspirada na mecanica
 * classica de defesa planetaria: mundo circular de 1024 px (8
 * telas) com rolagem e volta, scanner/radar no topo mostrando o
 * mundo inteiro, alienigenas descendo para raptar humanoides e
 * subindo com eles (viram mutantes no topo), atirar no raptor e
 * apanhar o humanoide em queda devolvendo-o ao solo, bomba
 * inteligente limitada, hiperespaco arriscado, pontos, vidas e
 * ondas crescentes. Codigo, desenhos e sons originais; nada do
 * cartucho foi copiado. Credito: Marcelo Coelho Silva.
 *
 * Motor dos portes anteriores (Freeway/H.E.R.O./Pitfall!):
 *  - Modo de jogo: fita -subtype=gaming (TLOAD, origem 0x0100),
 *    pagina 0x0100-0x01FF reinicializada, placar espelhado em
 *    MC_SCOREA/MC_SCOREB, IRQ da ROM nao encadeada, IRQ propria
 *    de 368 Hz so contando ticks, movimento compensado por dt.
 *  - CG6 (128x192, 4 cores, porta 0x80=0x98, CSS=0 verde/
 *    amarelo/azul/vermelho) e nao RG6: aqui a cor e informacao
 *    de jogo - no scanner, humanoide verde, raptor/mutante
 *    vermelho e nave amarela se distinguem de relance, e o
 *    rapto fora da tela e o coracao do jogo. Em RG6 os pontos
 *    do radar seriam todos iguais. Custo: 128 de largura e ceu
 *    azul em vez de preto.
 *  - Desenho incremental: entidades com save-under, terreno
 *    rolando por deslocamento de pixels da faixa do solo em
 *    assembly (so a coluna nova e desenhada), radar/HUD so com
 *    o que mudou.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura. Quem
 *    comeca escolhe o modo (fogo=joystick, M/espaco=teclado),
 *    pois Q e eletricamente o "baixo" do joystick 1. B (bomba)
 *    e H (hiperespaco) vem da aritmetica da matriz (linha =
 *    ASCII&7, bit = (ASCII>>3)&7, que confere com A/I/Q/Y/1/9,
 *    O, P, M ja provados); no joystick, baixo+fogo = bomba e
 *    cima+fogo = hiperespaco.
 * Controles: lados aceleram/viram (inercia), cima/baixo
 * altitude, fogo atira no rumo da nave.
 */
#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16
#define MOVE_BOMB  32
#define MOVE_HYPER 64
#define COL_GREEN  0
#define COL_YELLOW 1
#define COL_BLUE   2
#define COL_RED    3
#define PLAY_TOP   34
#define MAXA       6
#define NHUM       10
#define NBUL       4
#define AL_OFF 0
#define AL_SEEK 1
#define AL_ASCEND 2
#define AL_MUTANT 3
#define HUM_GROUND 0
#define HUM_ABDUCTED 1
#define HUM_FALLING 2
#define HUM_CARRIED 3
#define HUM_DEAD 4

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);
static void scroll_terrain(int dir);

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

/* rola a faixa do solo (y 154..191) 1 pixel; dir>0 camera avanca.
 * A coluna que entra nasce azul; o C desenha o solo nela. */
#asm
_scroll_terrain:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)
    pop ix
    or a
    ret z
    jp m,sc_right
    ld hl,$8000+154*32
    ld b,38
sc_l_row:
    push bc
    push hl
    ld b,31
sc_l_byte:
    ld a,(hl)
    sla a
    sla a
    inc hl
    ld c,a
    ld a,(hl)
    rlca
    rlca
    and 3
    or c
    dec hl
    ld (hl),a
    inc hl
    djnz sc_l_byte
    ld a,(hl)
    sla a
    sla a
    or 2
    ld (hl),a
    pop hl
    ld de,32
    add hl,de
    pop bc
    djnz sc_l_row
    ret
sc_right:
    ld hl,$8000+154*32+31
    ld b,38
sc_r_row:
    push bc
    push hl
    ld b,31
sc_r_byte:
    ld a,(hl)
    srl a
    srl a
    dec hl
    ld c,a
    ld a,(hl)
    rrca
    rrca
    and $C0
    or c
    inc hl
    ld (hl),a
    dec hl
    djnz sc_r_byte
    ld a,(hl)
    srl a
    srl a
    or $80
    ld (hl),a
    pop hl
    ld de,32
    add hl,de
    pop bc
    djnz sc_r_row
    ret
#endasm

/* fonte 3x5 original */
struct glyph { char ch; unsigned int bits; };
static const struct glyph font[] = {
    {' ',0x0000},{'0',0x7B6F},{'1',0x2C97},{'2',0x73E7},{'3',0x72CF},
    {'4',0x5BC9},{'5',0x79CF},{'6',0x79EF},{'7',0x7292},{'8',0x7BEF},
    {'9',0x7BCF},{'A',0x2BED},{'B',0x6BAE},{'C',0x3923},{'D',0x6B6E},
    {'E',0x79A7},{'F',0x79A4},{'G',0x396B},{'H',0x5BED},{'I',0x7497},
    {'J',0x726A},{'L',0x4927},{'M',0x5FED},{'N',0x5FFD},{'O',0x2B6A},
    {'P',0x6BA4},{'Q',0x2B73},{'R',0x6BAD},{'S',0x388E},{'T',0x7492},
    {'U',0x5B6F},{'V',0x5B6A},{'Y',0x5A92},{'-',0x01C0},{'!',0x2482},
    {0,0}
};
static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    static int r, col, px, py;
    static unsigned int bits;
    const struct glyph *g;
    for (; *s; s++) {
        g = font;
        while (g->ch && g->ch != *s) g++;
        bits = g->bits;
        py = y;
        for (r = 0; r < 5; r++, py += scale) {
            px = x;
            for (col = 0; col < 3; col++, px += scale) {
                if (bits & 0x4000) {
                    if (scale == 1)
                        plot(px, py, c);
                    else
                        rect_fast(px, py, scale, scale, c);
                }
                bits <<= 1;
            }
        }
        x += scale << 2;
    }
}
static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    int len = 0;
    while (s[len]) len++;
    len = (len << 2) - 1;
    draw_text((128 - (scale == 1 ? len : scale == 2 ? len << 1 :
              (len << 1) + len)) >> 1, y, s, c, scale);
}
static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
{
    static const unsigned int pow10[5] = {10000, 1000, 100, 10, 1};
    static char buf[6];
    static int i, d;
    const unsigned int *pw = pow10 + (5 - digits);
    for (i = 0; i < digits; i++, pw++) {
        d = 0;
        while (value >= *pw) {
            value -= *pw;
            d++;
        }
        buf[i] = (char)('0' + d);
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

/* sprites originais */
static const unsigned char spr_ship[] = { 0x00,0x00,0xF0,0x00,0x00,0x00,0x0F,0x05,0xFF,0x55,0x00,0x00,0xFF,0xD5,0xFF,0x55,0xFF,0x5F,0x0F,0x05,0xFF,0x55,0x00,0x00,0x00,0x00,0xF0,0x00,0x00,0x00,0x0C,0x0C,0x03,0x03,0x00,0x00 }; /* 12x6 */
static const unsigned char spr_lander[] = { 0x03,0x03,0xFF,0xFF,0xC0,0xC0,0x3F,0x3D,0xFF,0x55,0xFC,0x7C,0xFC,0xDC,0x00,0x00,0x3F,0x37,0xCC,0xCC,0x00,0x00,0x33,0x33,0x30,0x30,0x3C,0x00,0x0C,0x0C,0x0C,0x0C,0x00,0x00,0x30,0x30,0x03,0x03,0x00,0x00,0xC0,0xC0 }; /* 12x7 */
static const unsigned char spr_mutant[] = { 0x30,0x30,0xC3,0xC3,0x0C,0x0C,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x3F,0x31,0xFF,0xFF,0xFC,0x4C,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x33,0x33,0x3C,0x3C,0xCC,0xCC,0xC3,0xC3,0x00,0x00,0xC3,0xC3,0x03,0x03,0x00,0x00,0xC0,0xC0 }; /* 12x7 */
static const unsigned char spr_hum[] = { 0x3C,0x14,0x3C,0x14,0xFF,0x7D,0x3C,0x3C,0x3C,0x3C,0xC3,0xC3,0xC3,0xC3,0xC3,0xC3 }; /* 4x8 */
static const unsigned char *const alien_spr[4] = {
    spr_lander, spr_lander, spr_lander, spr_mutant
};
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
    ld a,(ix+14)        ; x (com sinal: recorta nas bordas)
    ld b,a
    sra a
    sra a
    ld (bs_bx),a
    ld e,a
    ld d,0
    bit 7,a
    jr z,bs_bxok
    ld d,$FF
bs_bxok:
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
    ld a,(bs_bx)
    ld b,a
    ld a,(bs_col)
    add a,b
    cp 32
    jr nc,bs_next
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
bs_bx: db 0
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
/* entrada: matriz direta pelo AY.
 * Y1(0xFD): A=01 I/sobe=02 Q/desce=04 Y/esq=08 1/dir=10 9/fogo=20
 * Y0(0xFE): H=02 P=04  Y2(0xFB): B=01  Y5(0xDF): M=02
 * Y7(0x7F): O=02  Y4(0xEF): espaco=08 */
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
static int input_fire_joy, input_fire_key;
static int read_input(void)
{
    int input = 0;
    unsigned char y1 = scan_line(0xFD);
    if (y1 & 0x02) input |= MOVE_UP;
    if (y1 & 0x04)
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;
    if (y1 & 0x08) input |= MOVE_LEFT;
    if (y1 & 0x10) input |= MOVE_RIGHT;
    input_fire_joy = (y1 & 0x20) != 0;
    if (input_fire_joy) input |= MOVE_FIRE;
    input_fire_key = 0;
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;    /* P */
    if (scan_line(0xFE) & 0x02) input |= MOVE_HYPER;    /* H */
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;     /* O */
    if (scan_line(0xFB) & 0x01) input |= MOVE_BOMB;     /* B */
    if (scan_line(0xDF) & 0x02) {                       /* M */
        input |= MOVE_FIRE;
        input_fire_key = 1;
    }
    if (scan_line(0xEF) & 0x08) {                       /* espaco */
        input |= MOVE_FIRE;
        input_fire_key = 1;
    }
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
    while ((int)(ticks - next_frame) < 0)
        if (++guard > 20000U) {
            next_frame = ticks;
            break;
        }
}

/* som AY: canal A efeitos, ruido no C. Mixer 0x5C (IOA saida,
 * IOB entrada, tom A, ruido C); a varredura reescreve o reg7.
 * Efeitos: 1 tiro 2 explosao 3 alarme 4 resgate 5 morte/bomba
 * 6 hiper/onda/extra. */
static int sfx_frames, sfx_kind;
static const unsigned char sfx_dur[7] = {0, 6, 24, 30, 36, 44, 40};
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
static void sound_off(void)
{
    ay_tone(0, 0);
    ay_write(6, 16);
    ay_write(10, 0);
    sfx_frames = 0;
}
static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_dur[kind];
}
static void sfx_tick(int dt)
{
    static const int sfx_base[7] = {0, 40, 300, 220, 320, 120, 680};
    static const unsigned char sfx_sh[7] = {0, 5, 4, 0, 3, 4, 4};
    static int f, t, period;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        sound_off();
        return;
    }
    f = sfx_frames;
    t = sfx_dur[sfx_kind] - f;
    period = sfx_base[sfx_kind] +
             (sfx_kind >= 4 ? -(t << sfx_sh[sfx_kind]) :
                              (t << sfx_sh[sfx_kind]));
    if (sfx_kind == 3)
        period = (f & 4) ? 180 : 260;
    if (sfx_kind == 2 || sfx_kind == 5) {
        ay_write(6, 7);
        ay_write(10, 13);
    }
    ay_tone(period, 11);
}

/* estado exposto (smoke le pelo .map; y/estado sao bytes) */
unsigned int score;
int lives, wave, bombs, ship_wx, ship_y, cam_x;
int humanoids_alive, landers_left, landers_to_spawn;
int kills, shots_fired;
int bombs_used, hyperspace_count, game_state, invuln;
int alien_wx[MAXA], hum_wx[NHUM];
unsigned char alien_y[MAXA], alien_state[MAXA], hum_y[NHUM],
              hum_state[NHUM];
signed char alien_hum[MAXA];

static unsigned int hi_score, next_extra, rng_state;
static int hud_dirty;
static int frame_no, facing, ship_x4, ship_vx4, fire_cooldown;
static int planet_flat, death_pending, wave_clear_pending;
static int planet_pending, redraw_scene, spawn_timer;
static unsigned char alien_acc[MAXA];
static int hum_y4[NHUM];
static unsigned char hum_vy4[NHUM], hum_fall_from[NHUM];
static int bul_wx[NBUL];
static unsigned char bul_y[NBUL], bul_life[NBUL];
static signed char bul_dir[NBUL];

static int rnd_mask(int mask)
{
    rng_state ^= (unsigned int)(rng_state << 7);
    rng_state ^= (unsigned int)(rng_state >> 9);
    rng_state ^= (unsigned int)(rng_state << 8);
    return (int)(rng_state & (unsigned int)mask);
}
static int wdelta(int wx, int from)     /* -512..511, com volta */
{
    int d = (wx - from) & 1023;
    return d >= 512 ? d - 1024 : d;
}
static int ground_y(int wx)
{
    int t = wx & 255;
    if (planet_flat)
        return 172;
    wx = (t < 128 ? t : 255 - t) >> 4;  /* 0..7, periodo 256 */
    t &= 63;
    return 172 - wx - ((t < 32 ? t : 63 - t) >> 3);  /* 161..172 */
}

/* save-under: slot 0 nave, 1..6 alienigenas, 7..16 humanoides */
#define NSAVE 17
static unsigned char save_buf[196]; /* 7 slots de 28 */
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_w[NSAVE], save_on[NSAVE];
static void save_under(int slot, int x, int y, int h, int w)
{
    int bx = x >> 2, r;
    unsigned char *dst = save_buf + (slot << 5) - (slot << 2);
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx > 32 - w) bx = 32 - w;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    save_h[slot] = (unsigned char)h;
    save_w[slot] = (unsigned char)w;
    save_on[slot] = 1;
    src = (const unsigned char *)(0x8000 + (y << 5) + bx);
    for (r = 0; r < h; r++, src += 32, dst += w)
        memcpy(dst, src, w);
}
static void restore_under(int slot)
{
    int r, w = save_w[slot];
    unsigned char *dst;
    const unsigned char *src = save_buf + (slot << 5) - (slot << 2);
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    dst = (unsigned char *)(0x8000 + (save_y[slot] << 5) +
                            save_bx[slot]);
    for (r = 0; r < save_h[slot]; r++, dst += 32, src += w)
        memcpy(dst, src, w);
}
static void mirror_score(void)
{
    unsigned int a = score, b = hi_score, na = 0, nb = 0;
    while (a >= 100) { a -= 100; na++; }
    while (b >= 100) { b -= 100; nb++; }
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(na > 255 ? 255 : na);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(nb > 255 ? 255 : nb);
}
static void add_score(int pts)
{
    score += (unsigned int)pts;
    hud_dirty = 1;
    if (score > 60000U)
        score = 60000U;
    if (score >= next_extra && next_extra <= 60000U) {
        next_extra += 10000U;
        lives++;
        if (bombs < 5)
            bombs++;
        sfx_start(6);
    }
}
static void recount(void)
{
    static int i, active;
    active = 0;
    humanoids_alive = 0;
    for (i = 0; i < NHUM; i++)
        if (hum_state[i] != HUM_DEAD)
            humanoids_alive++;
    for (i = 0; i < MAXA; i++)
        if (alien_state[i] >= AL_SEEK && alien_state[i] <= AL_MUTANT)
            active++;
    landers_left = landers_to_spawn + active;
}

/* HUD, scanner, cena */
static void draw_hud(void)
{
    static int i, x;
    hud_dirty = 0;
    rect_fast(0, 0, 128, 14, COL_BLUE);
    draw_text(2, 2, "PONTOS     ONDA VIDAS  BOMBA", COL_GREEN, 1);
    draw_num(2, 8, score, 5, COL_YELLOW);
    draw_num(46, 8, (unsigned int)wave, 2, COL_YELLOW);
    for (i = 0, x = 68; i < lives && i < 4; i++, x += 6) {
        rect_fast(x, 9, 4, 2, COL_YELLOW);
        rect_fast(x, 11, 4, 1, COL_RED);
    }
    for (i = 0, x = 96; i < bombs && i < 5; i++, x += 5)
        rect_fast(x, 9, 3, 3, COL_RED);
    mirror_score();
}
static void draw_terrain_col(int x, int wx)
{
    int g = ground_y(wx);
    rect_fast(x, g, 1, 192 - g, COL_GREEN);
    rect_fast(x, g, 1, 2, COL_YELLOW);
}
static unsigned char radar_px[NSAVE], radar_py[NSAVE], radar_on[NSAVE];
static signed char radar_tick_prev[2];
static void radar_dot(int slot, int wx, int y, unsigned char c,
                      int wide)
{
    int rx = (wx & 1023) >> 3;
    int ry = 11 + (y >> 3);
    if (ry < 15) ry = 15;
    if (ry > 30) ry = 30;
    radar_px[slot] = (unsigned char)rx;
    radar_py[slot] = (unsigned char)ry;
    radar_on[slot] = 1;
    plot(rx, ry, c);
    if (wide)
        plot(rx + 1, ry, c);
}
static void draw_radar(void)
{
    static int i;
    for (i = 0; i < NSAVE; i++)
        if (radar_on[i]) {
            radar_on[i] = 0;
            plot(radar_px[i], radar_py[i], COL_BLUE);
            plot(radar_px[i] + 1, radar_py[i], COL_BLUE);
        }
    for (i = 0; i < 2; i++)
        if (radar_tick_prev[i] >= 0) {
            rect_fast(radar_tick_prev[i], 15, 1, 3, COL_BLUE);
            radar_tick_prev[i] = -1;
        }
    rect_fast(0, 31, 128, 1, COL_GREEN);
    radar_tick_prev[0] = (signed char)(cam_x >> 3);
    radar_tick_prev[1] = (signed char)(((cam_x + 127) & 1023) >> 3);
    rect_fast(radar_tick_prev[0], 15, 1, 3, COL_YELLOW);
    rect_fast(radar_tick_prev[1], 15, 1, 3, COL_YELLOW);
    for (i = 0; i < NHUM; i++)
        if (hum_state[i] != HUM_DEAD)
            radar_dot(7 + i, hum_wx[i], hum_y[i],
                      hum_state[i] == HUM_ABDUCTED &&
                      ((frame_no >> 2) & 1) ? COL_YELLOW : COL_GREEN,
                      0);
    for (i = 0; i < MAXA; i++)
        if (alien_state[i] != AL_OFF)
            radar_dot(1 + i, alien_wx[i], alien_y[i], COL_RED,
                      alien_state[i] == AL_MUTANT);
    radar_dot(0, ship_wx, ship_y, COL_YELLOW, 1);
}
static void draw_scene(void)
{
    static int x, i;
    draw_hud();
    rect_fast(0, 14, 128, 20, COL_BLUE);
    rect_fast(0, 14, 128, 1, COL_GREEN);
    rect_fast(0, 31, 128, 1, COL_GREEN);
    rect_fast(0, 33, 128, 1, COL_GREEN);
    for (i = 0; i < NSAVE; i++)
        save_on[i] = radar_on[i] = 0;
    radar_tick_prev[0] = radar_tick_prev[1] = -1;
    rect_fast(0, PLAY_TOP, 128, 192 - PLAY_TOP, COL_BLUE);
    for (x = 0; x < 128; x++)
        draw_terrain_col(x, cam_x + x);
}
static void erase_entities(void)
{
    static int i;
    for (i = 0; i < NBUL; i++)
        if (bul_life[i])
            rect_fast(wdelta(bul_wx[i], cam_x) -
                      (bul_dir[i] > 0 ? 10 : 0), bul_y[i], 11, 2,
                      COL_BLUE);
    restore_under(0);
    for (i = MAXA - 1; i >= 0; i--)
        restore_under(1 + i);
    for (i = 0; i < NHUM; i++) {        /* humanoide: apaga no fundo */
        int sx, k;
        if (hum_state[i] == HUM_DEAD)
            continue;
        sx = wdelta(hum_wx[i], cam_x);
        if (sx < -4 || sx > 127)
            continue;
        rect_fast(sx, hum_y[i], 4, 8, COL_BLUE);
        if (hum_y[i] > 140)
            for (k = 0; k < 4; k++)
                if (sx + k >= 0 && sx + k < 128)
                    draw_terrain_col(sx + k, cam_x + sx + k);
    }
}
static void draw_entities(int thrust)
{
    static int i, sx;
    for (i = 0; i < NHUM; i++) {
        if (hum_state[i] == HUM_DEAD)
            continue;
        sx = wdelta(hum_wx[i], cam_x);
        if (sx < -4 || sx > 127)
            continue;
        blit_sprite(sx, hum_y[i], 1, 8, spr_hum, 0);
    }
    for (i = 0; i < MAXA; i++) {
        if (alien_state[i] == AL_OFF)
            continue;
        sx = wdelta(alien_wx[i], cam_x);
        if (sx < -12 || sx > 127)
            continue;
        save_under(1 + i, sx, alien_y[i], 7, 4);
        blit_sprite(sx, alien_y[i], 3, 7, alien_spr[alien_state[i]],
                    0);
    }
    sx = wdelta(ship_wx, cam_x);
    save_under(0, sx, ship_y, 6, 4);
    if (invuln <= 0 || ((frame_no >> 1) & 1))
        blit_sprite(sx, ship_y, 3, 6, spr_ship, facing < 0);
    if (thrust && ((frame_no >> 1) & 1)) {
        int fx = facing > 0 ? sx - 4 : sx + 12;
        rect_fast(fx, ship_y + 2, 4, 2, COL_RED);
        rect_fast(facing > 0 ? fx + 2 : fx, ship_y + 2, 2, 2,
                  COL_YELLOW);
    }
    for (i = 0; i < NBUL; i++)
        if (bul_life[i]) {
            sx = wdelta(bul_wx[i], cam_x);
            rect_fast(bul_dir[i] > 0 ? sx - 10 : sx, bul_y[i],
                      11, 2, COL_YELLOW);
            }
}

/* mecanica */
static void kill_hum(int i)
{
    static int a;
    if (hum_state[i] == HUM_DEAD)
        return;
    if (hum_state[i] == HUM_ABDUCTED)
        for (a = 0; a < MAXA; a++)
            if (alien_hum[a] == i) {
                alien_hum[a] = -1;
                if (alien_state[a] == AL_ASCEND)
                    alien_state[a] = AL_SEEK;
            }
    hum_state[i] = HUM_DEAD;
    if (--humanoids_alive == 0 && !planet_flat && game_state == 1)
        planet_pending = 1;
}
static void kill_alien(int i, int award)
{
    static int h;
    h = alien_hum[i];
    if (alien_state[i] == AL_OFF)
        return;
    if (h >= 0 && hum_state[h] == HUM_ABDUCTED) {
        hum_state[h] = HUM_FALLING;
        hum_vy4[h] = 0;
        hum_fall_from[h] = hum_y[h];
    }
    if (award) {
        kills++;
        add_score(150);
    }
    alien_state[i] = AL_OFF;
    alien_hum[i] = -1;
}
static void spawn_alien(void)
{
    static int i;
    for (i = 0; i < MAXA; i++)
        if (alien_state[i] == AL_OFF)
            break;
    if (i >= MAXA)
        return;
    alien_wx[i] = (ship_wx + 300 + rnd_mask(255)) & 1023;
    alien_y[i] = (unsigned char)(48 + rnd_mask(63));
    alien_state[i] = (unsigned char)(planet_flat ? AL_MUTANT :
                                     AL_SEEK);
    alien_hum[i] = -1;
    alien_acc[i] = 0;
    if (landers_to_spawn > 0)
        landers_to_spawn--;
}
static void setup_wave(void)
{
    static int i, wx;
    wx = 60;
    planet_flat = planet_pending = 0;
    for (i = 0; i < NHUM; i++, wx += 100) {
        hum_wx[i] = (wx + rnd_mask(31)) & 1023;
        hum_state[i] = HUM_GROUND;
        hum_y[i] = (unsigned char)(ground_y(hum_wx[i]) - 8);
        hum_y4[i] = hum_y[i] << 2;
        hum_vy4[i] = 0;
    }
    memset(alien_state, 0, MAXA);
    memset(bul_life, 0, NBUL);
    memset(alien_hum, 0xFF, MAXA);
    landers_to_spawn = 8 + (wave << 1);
    if (landers_to_spawn > 20)
        landers_to_spawn = 20;
    spawn_timer = 0;
    recount();
}
static void smart_bomb(void)
{
    static int i, sx;
    if (bombs <= 0)
        return;
    bombs--;
    bombs_used++;
    for (i = 0; i < MAXA; i++) {
        if (alien_state[i] == AL_OFF)
            continue;
        sx = wdelta(alien_wx[i], cam_x);
        if (sx >= -8 && sx <= 127)
            kill_alien(i, 1);
    }
    sfx_start(5);
    redraw_scene = 2;                   /* clarão */
}
static void hyperspace(void)
{
    hyperspace_count++;
    sfx_start(6);
    if (rnd_mask(3) == 0) {             /* 1 em 4 nao volta */
        death_pending = 1;
        return;
    }
    ship_wx = rnd_mask(1023);
    ship_x4 = ship_wx << 2;
    ship_y = 44 + rnd_mask(63);
    ship_vx4 = 0;
    invuln = 60;
    cam_x = (ship_wx - (facing > 0 ? 40 : 88)) & 1023;
    redraw_scene = 1;
}
/* rumo a (twx,ty), velocidade em dezesseis-avos de px/passo */
static void alien_move(int i, int twx, int ty, int speed16)
{
    static int dx, dy;
    dx = wdelta(twx, alien_wx[i]);
    dy = ty - alien_y[i];
    alien_acc[i] = (unsigned char)(alien_acc[i] + speed16);
    while (alien_acc[i] >= 16) {
        alien_acc[i] = (unsigned char)(alien_acc[i] - 16);
        if (dx > 0) { alien_wx[i] = (alien_wx[i] + 1) & 1023; dx--; }
        else if (dx < 0) { alien_wx[i] = (alien_wx[i] - 1) & 1023; dx++; }
        if (dy > 0) { alien_y[i]++; dy--; }
        else if (dy < 0) { alien_y[i]--; dy++; }
    }
    if (alien_y[i] < PLAY_TOP + 2)
        alien_y[i] = PLAY_TOP + 2;
    if (alien_y[i] > 160)
        alien_y[i] = 160;
}
static void update_aliens(void)
{
    static int i, h, speed;
    speed = 6 + wave;
    if (speed > 12)
        speed = 12;
    for (i = 0; i < MAXA; i++) {
        if (alien_state[i] == AL_OFF)
            continue;
        if (alien_state[i] == AL_SEEK) {
            h = alien_hum[i];
            if (h < 0 || hum_state[h] != HUM_GROUND) {
                int bestd = 9999, d, dd;
                h = -1;
                for (d = 0; d < NHUM; d++) {
                    if (hum_state[d] != HUM_GROUND)
                        continue;
                    dd = wdelta(hum_wx[d], alien_wx[i]);
                    if (dd < 0) dd = -dd;
                    if (dd < bestd) {
                        bestd = dd;
                        h = d;
                    }
                }
                alien_hum[i] = (signed char)h;
            }
            if (h < 0)                 /* sem alvo: ronda a nave */
                alien_move(i, ship_wx, 70, speed);
            else {
                int dx = wdelta(hum_wx[h], alien_wx[i]);
                alien_move(i, hum_wx[h],
                           dx > -28 && dx < 28 ? hum_y[h] - 7 : 64,
                           speed + 2);
                dx = wdelta(hum_wx[h], alien_wx[i]);
                if (dx > -7 && dx < 7 &&
                    alien_y[i] + 7 >= hum_y[h] - 2) {
                    alien_state[i] = AL_ASCEND;
                    hum_state[h] = HUM_ABDUCTED;
                    sfx_start(3);
                }
            }
        } else if (alien_state[i] == AL_ASCEND) {
            h = alien_hum[i];
            alien_move(i, alien_wx[i], PLAY_TOP, speed + 6);
            if (h >= 0 && hum_state[h] == HUM_ABDUCTED) {
                hum_wx[h] = (alien_wx[i] + 4) & 1023;
                hum_y[h] = (unsigned char)(alien_y[i] + 7);
                hum_y4[h] = hum_y[h] << 2;
            }
            if (alien_y[i] <= PLAY_TOP + 4) {
                if (h >= 0)
                    kill_hum(h);
                alien_hum[i] = -1;
                alien_state[i] = AL_MUTANT;
            }
        } else {                        /* mutante persegue */
            int sp = 17 + wave;
            if (sp > 26)
                sp = 26;
            alien_move(i, ship_wx, ship_y, sp);
        }
        if (invuln <= 0 && !death_pending) {
            int dx = wdelta(alien_wx[i], ship_wx);
            int dy = alien_y[i] - ship_y;
            if (dx > -10 && dx < 10 && dy > -6 && dy < 6) {
                kill_alien(i, 0);
                death_pending = 1;
            }
        }
    }
}
static void update_hums(void)
{
    static int i, g, dx;
    for (i = 0; i < NHUM; i++) {
        if (hum_state[i] == HUM_GROUND) {
            hum_y[i] = (unsigned char)(ground_y(hum_wx[i]) - 8);
            hum_y4[i] = hum_y[i] << 2;
        } else if (hum_state[i] == HUM_FALLING) {
            if (hum_y[i] != (hum_y4[i] >> 2))
                hum_y4[i] = hum_y[i] << 2;
            if (hum_vy4[i] < 12)
                hum_vy4[i]++;
            hum_y4[i] += hum_vy4[i];
            hum_y[i] = (unsigned char)(hum_y4[i] >> 2);
            dx = wdelta(hum_wx[i], ship_wx);
            if (dx > -10 && dx < 10 && hum_y[i] >= ship_y - 4 &&
                hum_y[i] <= ship_y + 12) {
                hum_state[i] = HUM_CARRIED;
                add_score(500);
                sfx_start(4);
                continue;
            }
            g = ground_y(hum_wx[i]);
            if (hum_y[i] + 8 >= g) {
                if (hum_y[i] - hum_fall_from[i] > 42 ||
                    hum_vy4[i] >= 12)
                    kill_hum(i);
                else {
                    hum_state[i] = HUM_GROUND;
                    hum_y[i] = (unsigned char)(g - 8);
                }
            }
        } else if (hum_state[i] == HUM_CARRIED) {
            hum_wx[i] = (ship_wx + 4) & 1023;
            hum_y[i] = (unsigned char)(ship_y + 8);
            hum_y4[i] = hum_y[i] << 2;
            g = ground_y(hum_wx[i]);
            if (ship_y + 16 >= g) {
                hum_state[i] = HUM_GROUND;
                hum_y[i] = (unsigned char)(g - 8);
                add_score(500);
                sfx_start(4);
            }
        }
    }
}
static void update_bullets(void)
{
    static int i, a, dx, dy;
    for (i = 0; i < NBUL; i++) {
        if (!bul_life[i] || --bul_life[i] == 0)
            continue;
        bul_wx[i] = (bul_wx[i] + (bul_dir[i] << 3) +
                     (bul_dir[i] << 1)) & 1023;
        for (a = 0; a < MAXA && bul_life[i]; a++) {
            if (alien_state[a] == AL_OFF)
                continue;
            dx = wdelta(alien_wx[a], bul_wx[i]);
            dy = alien_y[a] + 3 - bul_y[i];
            if (dx > -13 && dx < 13 && dy > -6 && dy < 6) {
                kill_alien(a, 1);
                sfx_start(2);
                bul_life[i] = 0;
            }
        }
    }
}
static void update_ship(int input, int fire_edge, int bomb_edge,
                        int hyper_edge)
{
    static int d, step, maxy, i;
    if (ship_wx != ((ship_x4 >> 2) & 1023)) {
        ship_x4 = ship_wx << 2;
        ship_vx4 = 0;
    }
    if (input & MOVE_LEFT)
        facing = -1;
    if (input & MOVE_RIGHT)
        facing = 1;
    if (input & (MOVE_LEFT | MOVE_RIGHT))
        ship_vx4 += facing << 1;
    if (!(input & (MOVE_LEFT | MOVE_RIGHT))) {
        if (ship_vx4 > 0) ship_vx4--;
        else if (ship_vx4 < 0) ship_vx4++;
    }
    if (ship_vx4 > 12) ship_vx4 = 12;
    if (ship_vx4 < -12) ship_vx4 = -12;
    ship_x4 = (ship_x4 + ship_vx4) & 4095;
    ship_wx = (ship_x4 >> 2) & 1023;
    if (input & MOVE_UP) ship_y -= 2;
    if (input & MOVE_DOWN) ship_y += 2;
    maxy = ground_y(ship_wx) - 12;
    if (ship_y < PLAY_TOP + 4) ship_y = PLAY_TOP + 4;
    if (ship_y > maxy) ship_y = maxy;
    d = wdelta((ship_wx - (facing > 0 ? 40 : 88)) & 1023, cam_x);
    step = d > 4 ? 4 : d < -4 ? -4 : d;
    cam_x = (cam_x + step) & 1023;
    if (fire_cooldown > 0)
        fire_cooldown--;
    if (bomb_edge)
        smart_bomb();
    else if (hyper_edge)
        hyperspace();
    else if (fire_edge && fire_cooldown <= 0) {
        for (i = 0; i < NBUL; i++)
            if (!bul_life[i])
                break;
        if (i < NBUL) {
            bul_wx[i] = (ship_wx + (facing << 3) +
                         (facing << 2)) & 1023;
            bul_y[i] = (unsigned char)(ship_y + 2);
            bul_dir[i] = (signed char)facing;
            bul_life[i] = 16;
            shots_fired++;
            fire_cooldown = 7;
            sfx_start(1);
        }
    }
}
static void update_step(int input, int fire_edge, int bomb_edge,
                        int hyper_edge)
{
    static int concurrent;
    concurrent = 3 + wave;
    if (invuln > 0)
        invuln--;
    update_ship(input, fire_edge, bomb_edge, hyper_edge);
    if (death_pending)
        return;
    if (concurrent > MAXA)
        concurrent = MAXA;
    if (landers_to_spawn > 0 &&
        landers_left - landers_to_spawn < concurrent &&
        --spawn_timer <= 0) {
        spawn_alien();
        spawn_timer = 45;
    }
    update_aliens();
    update_hums();
    update_bullets();
    recount();
    if (landers_to_spawn <= 0 && landers_left <= 0 && !death_pending)
        wave_clear_pending = 1;
}

/* telas e partida */
static void banner(const char *line1, const char *line2, int frames)
{
    static int prev, i, input;
    prev = 0xFFFF;
    rect_fast(14, 66, 100, 44, COL_GREEN);
    rect_fast(16, 68, 96, 40, COL_BLUE);
    draw_text_c(76, line1, COL_YELLOW, 2);
    draw_text_c(94, line2, COL_GREEN, 1);
    for (i = 0; i < frames; i++) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE) && i > 8)
            break;
        prev = input;
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
}
static void play_game(void)
{
    static int prev_input, i, input, dt, step, cam_before, delta;
    static int thrust, fire_edge, bomb_edge, hyper_edge;
    static unsigned int last_ticks, now;
    prev_input = 0xFFFF;
    last_ticks = ticks;
    score = 0;
    lives = 3;
    bombs = 3;
    wave = 1;
    kills = shots_fired = bombs_used = hyperspace_count = 0;
    next_extra = 10000;
    ship_wx = 128;
    ship_x4 = ship_wx << 2;
    ship_y = 80;
    ship_vx4 = 0;
    facing = 1;
    cam_x = ship_wx - 40;
    invuln = 60;
    fire_cooldown = 0;
    death_pending = wave_clear_pending = planet_pending = 0;
    redraw_scene = 0;
    game_state = 1;
    setup_wave();
    draw_scene();
    last_ticks = ticks;
    while (lives > 0) {
        now = ticks;
        dt = 0;
        while (now - last_ticks >= 12U) {
            last_ticks += 12U;
            dt++;
        }
        if (dt < 1) {
            dt = 1;
            last_ticks = now;
        }
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        fire_edge = (input & MOVE_FIRE) && !(prev_input & MOVE_FIRE);
        bomb_edge = ((input & MOVE_BOMB) && !(prev_input & MOVE_BOMB)) ||
                    (fire_edge && (input & MOVE_DOWN));
        hyper_edge = ((input & MOVE_HYPER) &&
                      !(prev_input & MOVE_HYPER)) ||
                     (fire_edge && (input & MOVE_UP) &&
                      !(input & MOVE_DOWN));
        if (bomb_edge || hyper_edge)
            fire_edge = 0;
        thrust = (input & (MOVE_LEFT | MOVE_RIGHT)) != 0;
        erase_entities();
        cam_before = cam_x;
        for (step = 0; step < dt; step++) {
            update_step(input, step == 0 && fire_edge,
                        step == 0 && bomb_edge,
                        step == 0 && hyper_edge);
            if (death_pending || wave_clear_pending || planet_pending)
                break;
        }
        prev_input = input;
        if (death_pending) {
            death_pending = 0;
            lives--;
            draw_hud();
            sfx_start(5);
            for (i = 0; i < 30; i++) {
                rect_fast(wdelta(ship_wx, cam_x) - 2 - (i >> 2),
                          ship_y - 2, 16 + (i >> 1), 6,
                          (i & 2) ? COL_RED : COL_YELLOW);
                sfx_tick(1);
                frame_wait();
                frame_no++;
            }
            sound_off();
            if (lives <= 0)
                return;
            for (i = 0; i < NHUM; i++)
                if (hum_state[i] == HUM_CARRIED) {
                    hum_state[i] = HUM_FALLING;
                    hum_vy4[i] = 0;
                    hum_fall_from[i] = hum_y[i];
                }
            ship_y = 80;
            ship_vx4 = 0;
            invuln = 90;
            cam_x = (ship_wx - (facing > 0 ? 40 : 88)) & 1023;
            recount();
            draw_scene();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        if (planet_pending) {
            planet_pending = 0;
            planet_flat = 1;
            for (i = 0; i < MAXA; i++)
                if (alien_state[i] == AL_SEEK ||
                    alien_state[i] == AL_ASCEND) {
                    alien_state[i] = AL_MUTANT;
                    alien_hum[i] = -1;
                }
            recount();
            draw_scene();
            draw_entities(0);
            draw_radar();
            sfx_start(5);
            banner("PLANETA PERDIDO", "TODOS VIRARAM MUTANTES", 60);
            draw_scene();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        if (wave_clear_pending) {
            wave_clear_pending = 0;
            add_score((humanoids_alive << 6) +
                      (humanoids_alive << 5) +
                      (humanoids_alive << 2));
            draw_scene();
            draw_entities(0);
            draw_radar();
            sfx_start(6);
            banner("ONDA COMPLETA", "BONUS POR HUMANOIDE", 60);
            wave++;
            setup_wave();
            invuln = 60;
            draw_scene();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        delta = wdelta(cam_x, cam_before);
        if (redraw_scene) {
            if (redraw_scene == 2) {
                rect_fast(0, PLAY_TOP, 128, 192 - PLAY_TOP,
                          COL_YELLOW);
                frame_wait();
            }
            redraw_scene = 0;
            draw_scene();
        } else if (delta != 0) {
            int n = delta > 0 ? delta : -delta, k;
            if (n > 16) {
                draw_scene();
            } else {
                for (k = 0; k < n; k++)
                    scroll_terrain(delta > 0 ? 1 : -1);
                for (k = 0; k < n; k++)
                    if (delta > 0)
                        draw_terrain_col(127 - k, cam_x + 127 - k);
                    else
                        draw_terrain_col(k, cam_x + k);
            }
        }
        draw_entities(thrust);
        draw_radar();
        if (hud_dirty)
            draw_hud();
        sfx_tick(dt);
        frame_wait();
    }
}
static void draw_title(void)
{
    score = 0;
    lives = 3;
    bombs = 3;
    wave = 1;
    ship_wx = 128;
    ship_x4 = ship_wx << 2;
    ship_y = 78;
    facing = 1;
    invuln = 0;
    cam_x = ship_wx - 40;
    planet_flat = 0;
    setup_wave();
    alien_wx[0] = cam_x + 92;
    alien_y[0] = 62;
    alien_state[0] = AL_ASCEND;
    alien_hum[0] = 0;
    hum_wx[0] = alien_wx[0] + 4;
    hum_y[0] = 69;
    hum_state[0] = HUM_ABDUCTED;
    recount();
    draw_scene();
    draw_entities(1);
    draw_radar();
    draw_text_c(42, "DEFENDER", COL_RED, 3);
    draw_text_c(40, "DEFENDER", COL_YELLOW, 3);
    draw_text_c(108, "SALVE OS HUMANOIDES", COL_YELLOW, 1);
    rect_fast(0, 118, 128, 36, COL_BLUE);
    rect_fast(0, 118, 128, 1, COL_GREEN);
    draw_text_c(122, "O P VOA  Q A SOBE DESCE", COL_GREEN, 1);
    draw_text_c(130, "M ATIRA B BOMBA H HIPER", COL_GREEN, 1);
    draw_text_c(138, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(34, 146, "RECORDE", COL_GREEN, 1);
        draw_num(64, 146, hi_score, 5, COL_YELLOW);
    }
}
static void wait_fire(int blink)
{
    static int input, prev;
    prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        frame_no++;
        if (blink && (frame_no & 15) == 0) {
            rect_fast(8, 180, 112, 8, COL_GREEN);
            if ((frame_no >> 4) & 1)
                draw_text_c(182, "M TECLADO - FOGO JOYSTICK",
                            COL_BLUE, 1);
        }
    }
}
static void title_screen(void)
{
    game_state = 0;
    draw_title();
    wait_fire(1);
    control_joystick_mode = input_fire_joy && !input_fire_key;
    rng_state ^= (unsigned int)((ticks << 8) - (ticks << 2) -
                                ticks + frame_no + 1);
    if (rng_state == 0)
        rng_state = 0xACE1;
}
static void game_over_screen(void)
{
    game_state = 2;
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 86, "PONTOS", COL_GREEN, 1);
    draw_num(58, 86, score, 5, COL_YELLOW);
    draw_text(30, 96, "ONDA", COL_GREEN, 1);
    draw_num(58, 96, (unsigned int)wave, 2, COL_YELLOW);
    draw_text(30, 106, "RECORDE", COL_GREEN, 1);
    draw_num(58, 106, hi_score, 5, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(118, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(126, "FOGO VOLTA", COL_GREEN, 1);
    wait_fire(0);
}

/* modo de jogo: pagina de variaveis em valores seguros */
static void gaming_mode_init(void)
{
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    memset((void *)page, 0xFF, 256);
    page[0x04] = 0x01;                  /* MC_PLAY */
    page[0x05] = 0x01;                  /* MC_PLAYMX */
    page[0x06] = 0x00;                  /* MC_HEAD */
    *(volatile unsigned int *)0x0109 = 0x010B;  /* MC_RCRDPT */
    memset((void *)(page + 0x0B), 0, 16);       /* MC_RECORD */
    page[0x20] = 0xC9;                  /* MC_JOB = RET */
    page[0x23] = 0;                     /* MC_SCOREA */
    page[0x24] = 0;                     /* MC_SCOREB */
    page[0x30] = 0xC9;                  /* MC_JOBM = RET */
    page[0x39] = page[0x42] = page[0x4B] = page[0x5E] = 0;
    *(volatile unsigned int *)0x0163 = 0x8000;  /* MC_DSNAM */
    *(volatile unsigned int *)0x0165 = 0x8200;  /* MC_DENAM */
}
int main(void)
{
    hi_score = 0;
    rng_state = 0xACE1;
    frame_no = 0;
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, 0x98);               /* MC6847 CG6, CSS=0 */
    ay_write(7, AY_MIXER);
    sound_off();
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

/*
 * CHOPPER COMMAND MC-1000 - conversao homebrew para o CCE MC-1000
 * Recriacao original em C (z88dk, +mc1000), inspirada na mecanica
 * classica de defesa de comboio: helicoptero defendendo 12
 * caminhoes no deserto contra jatos e tanques inimigos, mundo
 * circular de 1024 px (8 telas) com rolagem e volta, radar no
 * topo mostrando o mundo inteiro, tiro para a frente no rumo do
 * helicoptero, inimigos atirando no helicoptero e nos caminhoes,
 * bonus de fim de onda por caminhao sobrevivente, fim de jogo se
 * todo o comboio for destruido e ondas crescentes. Codigo,
 * desenhos e sons originais; nada do cartucho foi copiado.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor dos portes anteriores (Freeway/H.E.R.O./Defender):
 *  - Modo de jogo: fita -subtype=gaming (TLOAD, origem 0x0100),
 *    pagina 0x0100-0x01FF reinicializada, placar espelhado em
 *    MC_SCOREA/MC_SCOREB, IRQ da ROM nao encadeada, IRQ propria
 *    de 368 Hz so contando ticks, movimento compensado por dt.
 *  - CG6 (128x192, 4 cores, porta 0x80=0x98, CSS=0 verde/
 *    amarelo/azul/vermelho) e nao RG6: o deserto amarelo contra
 *    o ceu azul e a identidade da cena, e no radar caminhao
 *    verde, inimigo vermelho e helicoptero amarelo se
 *    distinguem de relance - saber onde o comboio esta sendo
 *    atacado fora da tela e o coracao do jogo. Em RG6 (256x192,
 *    2 cores) deserto e ceu virariam o mesmo tom e os pontos do
 *    radar seriam todos iguais. Custo: 128 de largura.
 *  - Desenho incremental: entidades com save-under, deserto
 *    rolando por deslocamento de pixels da faixa do solo em
 *    assembly (so a coluna nova e desenhada), radar/HUD so com
 *    o que mudou.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura. Quem
 *    comeca escolhe o modo (fogo=joystick, M/espaco=teclado),
 *    pois Q e eletricamente o "baixo" do joystick 1.
 * Controles: lados voam/viram (leve inercia), cima/baixo
 * altitude, fogo atira para a frente.
 */
#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16
#define COL_GREEN  0
#define COL_YELLOW 1
#define COL_BLUE   2
#define COL_RED    3
#define PLAY_TOP   34
#define MAXE       6
#define NTRUCK     12
#define NBUL       4
#define NEBUL      6
#define EN_OFF 0
#define EN_JET 1
#define EN_TANK 2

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

/* rola a faixa do deserto (y 154..191) 1 pixel; dir>0 camera
 * avanca. A coluna que entra nasce azul; o C desenha nela. */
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
static const unsigned char spr_heli1[] = { 0x3F,0x15,0xFF,0x55,0xFC,0x54,0x00,0x00,0x3C,0x14,0x00,0x00,0xC0,0xC0,0x3F,0x15,0xC0,0x40,0xF0,0xF0,0xFF,0x55,0xFC,0x54,0xFF,0xFF,0xFF,0x55,0xFC,0x5C,0x00,0x00,0xFF,0x7F,0xC0,0x40,0x03,0x03,0xFF,0xFF,0xC0,0xC0 }; /* 12x7 */
static const unsigned char spr_heli2[] = { 0x03,0x01,0xFF,0x55,0xC0,0x40,0x00,0x00,0x3C,0x14,0x00,0x00,0xC0,0xC0,0x3F,0x15,0xC0,0x40,0xF0,0xF0,0xFF,0x55,0xFC,0x54,0xFF,0xFF,0xFF,0x55,0xFC,0x5C,0x00,0x00,0xFF,0x7F,0xC0,0x40,0x03,0x03,0xFF,0xFF,0xC0,0xC0 }; /* 12x7 */
static const unsigned char spr_jet[] = { 0xC0,0xC0,0x00,0x00,0x00,0x00,0xF0,0xF0,0x0F,0x05,0x00,0x00,0xFF,0xFF,0xFF,0xD5,0xFF,0x7F,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0x00,0x00,0xFC,0xFC,0x00,0x00,0x03,0x03,0xCF,0xCF,0x00,0x00 }; /* 12x6 */
static const unsigned char spr_tank[] = { 0x00,0x00,0xFF,0xFF,0x00,0x00,0x00,0x00,0xFF,0xFF,0xFF,0x55,0x03,0x00,0xFF,0x00,0xC0,0x00,0x3F,0x00,0xFF,0x00,0xFC,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0xDD,0xFF,0xDD,0xFF,0xDD,0x3F,0x00,0xFF,0x00,0xFC,0x00 }; /* 12x7 */
static const unsigned char spr_truck[] = { 0xFF,0x00,0xFC,0x00,0x00,0x00,0xFF,0x00,0xFC,0x00,0xF0,0x90,0xFF,0x15,0xFC,0x50,0xFC,0xA8,0xFF,0x00,0xFC,0x00,0xFF,0xAA,0xFF,0x00,0xFC,0x00,0xFF,0xAA,0xFF,0x00,0xFC,0x00,0xF0,0xA0,0x3C,0x28,0x0F,0x0A,0x3C,0x28 }; /* 12x7 */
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
 * Y0(0xFE): P=04  Y5(0xDF): M=02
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
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;     /* O */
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
 * Efeitos: 1 tiro 2 explosao 3 caminhao perdido 4 extra
 * 5 morte 6 onda completa. */
static int sfx_frames, sfx_kind;
static const unsigned char sfx_dur[7] = {0, 6, 24, 36, 40, 44, 40};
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

/* estado exposto (smoke le pelo .map; y/estado/tipo sao bytes) */
unsigned int score;
int lives, wave, ship_wx, ship_y, cam_x;
int trucks_alive, enemies_left, jets_to_spawn, tanks_to_spawn;
int kills, shots_fired, game_state, invuln, convoy_lost;
int enemy_wx[MAXE], truck_wx[NTRUCK];
unsigned char enemy_y[MAXE], enemy_state[MAXE], enemy_type[MAXE];
unsigned char enemy_fire[MAXE];
unsigned char truck_y[NTRUCK], truck_state[NTRUCK];
signed char enemy_dir[MAXE];

static unsigned int hi_score, next_extra, rng_state;
static int hud_dirty;
static int frame_no, facing, ship_x4, ship_vx4, fire_cooldown;
static int death_pending, wave_clear_pending, convoy_pending;
static int spawn_timer, truck_acc;
static int enemy_x4[MAXE];
static unsigned char enemy_acc[MAXE], enemy_ty[MAXE];
static int bul_wx[NBUL];
static unsigned char bul_y[NBUL], bul_life[NBUL];
static signed char bul_dir[NBUL];
static int eb_x4[NEBUL], eb_y4[NEBUL];
static unsigned char eb_life[NEBUL];
static signed char eb_vx4[NEBUL], eb_vy4[NEBUL];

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
static int dune_y(int wx)               /* topo da duna 158..166 */
{
    int t = wx & 255;
    t = (t < 128 ? t : 255 - t) >> 4;   /* 0..7 */
    return 166 - t;
}

/* save-under: 0 heli, 1..6 inimigos, 7..18 caminhoes (slot de
 * 28 bytes), 19..22 tiros, 23..28 tiros inimigos (slot de 6).
 * save_bx=0xFF marca slot vazio; altura/largura derivam do slot. */
#define NSAVE 29
static unsigned char save_buf[532], save_small[60];
static unsigned char save_bx[NSAVE], save_y[NSAVE];
static unsigned char *save_ptr(int slot)
{
    if (slot < 19)
        return save_buf + (slot << 5) - (slot << 2);
    slot -= 19;
    return save_small + (slot << 2) + (slot << 1);
}
static void save_under(int slot, int x, int y, int h, int w)
{
    int bx = x >> 2, r;
    unsigned char *dst = save_ptr(slot);
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx > 32 - w) bx = 32 - w;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    src = (const unsigned char *)(0x8000 + (y << 5) + bx);
    for (r = 0; r < h; r++, src += 32, dst += w)
        memcpy(dst, src, w);
}
static void restore_under(int slot)
{
    int r, h, w;
    unsigned char *dst;
    const unsigned char *src = save_ptr(slot);
    if (save_bx[slot] == 0xFF)
        return;
    if (slot < 19) {
        w = 4;
        h = slot >= 1 && slot <= 6 &&
            enemy_type[slot - 1] == EN_JET ? 6 : 7;
    } else if (slot < 23) {
        w = 3; h = 2;
    } else {
        w = 2; h = 3;
    }
    dst = (unsigned char *)(0x8000 + (save_y[slot] << 5) +
                            save_bx[slot]);
    save_bx[slot] = 0xFF;
    for (r = 0; r < h; r++, dst += 32, src += w)
        memcpy(dst, src, w);
}
static unsigned char div100(unsigned int v)
{
    int n = 0;
    while (v >= 100) { v -= 100; n++; }
    return (unsigned char)(n > 255 ? 255 : n);
}
static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 = div100(score);
    *(volatile unsigned char *)0x0124 = div100(hi_score);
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
        sfx_start(4);
    }
}
static void recount(void)
{
    static int i, active;
    active = 0;
    trucks_alive = 0;
    for (i = 0; i < NTRUCK; i++)
        if (truck_state[i] == 0)
            trucks_alive++;
    for (i = 0; i < MAXE; i++)
        if (enemy_state[i] != EN_OFF)
            active++;
    enemies_left = jets_to_spawn + tanks_to_spawn + active;
}

/* HUD, radar, cena */
static void draw_hud(void)
{
    static int i, x;
    hud_dirty = 0;
    rect_fast(0, 0, 128, 14, COL_BLUE);
    draw_text(2, 2, "PONTOS     ONDA VIDAS  CAMIN", COL_GREEN, 1);
    draw_num(2, 8, score, 5, COL_YELLOW);
    draw_num(46, 8, (unsigned int)wave, 2, COL_YELLOW);
    for (i = 0, x = 68; i < lives && i < 4; i++, x += 6) {
        rect_fast(x, 9, 4, 2, COL_YELLOW);
        rect_fast(x, 11, 4, 1, COL_RED);
    }
    draw_num(106, 8, (unsigned int)trucks_alive, 2, COL_GREEN);
    mirror_score();
}
static void draw_terrain_col(int x, int wx)
{
    int g = dune_y(wx);
    rect_fast(x, g, 1, 192 - g, COL_YELLOW);    /* deserto */
    rect_fast(x, 172, 1, 8, COL_RED);           /* estrada */
    if ((((wx << 3) - wx) & 31) < 2)                   /* pedrinhas */
        plot(x, 184 + ((wx >> 3) & 3), COL_GREEN);
}
#define NRADAR 19
static unsigned char radar_px[NRADAR], radar_py[NRADAR];
static signed char radar_tick_prev[2];
static void radar_dot(int slot, int wx, int y, unsigned char c,
                      int wide)
{
    int rx = (wx & 1023) >> 3;
    int ry = 15 + ((y - PLAY_TOP) >> 3);
    if (ry < 15) ry = 15;
    if (ry > 30) ry = 30;
    radar_px[slot] = (unsigned char)rx;
    radar_py[slot] = (unsigned char)ry;
    plot(rx, ry, c);
    if (wide && rx < 127)
        plot(rx + 1, ry, c);
}
static void draw_radar(void)
{
    static int i;
    for (i = 0; i < NRADAR; i++)
        if (radar_py[i] != 0xFF) {
            plot(radar_px[i], radar_py[i], COL_BLUE);
            if (radar_px[i] < 127)
                plot(radar_px[i] + 1, radar_py[i], COL_BLUE);
            radar_py[i] = 0xFF;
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
    for (i = 0; i < NTRUCK; i++)
        if (truck_state[i] == 0)
            radar_dot(7 + i, truck_wx[i], truck_y[i], COL_GREEN, 0);
    for (i = 0; i < MAXE; i++)
        if (enemy_state[i] != EN_OFF)
            radar_dot(1 + i, enemy_wx[i], enemy_y[i], COL_RED,
                      enemy_type[i] == EN_JET);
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
        save_bx[i] = 0xFF;
    for (i = 0; i < NRADAR; i++)
        radar_py[i] = 0xFF;
    radar_tick_prev[0] = radar_tick_prev[1] = -1;
    rect_fast(0, PLAY_TOP, 128, 192 - PLAY_TOP, COL_BLUE);
    for (x = 0; x < 128; x++)
        draw_terrain_col(x, cam_x + x);
}
static void erase_range(int first, int count)
{
    while (count-- > 0)
        restore_under(first + count);
}
static void erase_entities(void)
{
    erase_range(23, NEBUL);
    erase_range(19, NBUL);
    restore_under(0);
    erase_range(1, MAXE);
    erase_range(7, NTRUCK);
}
static void draw_sprite_slot(int slot, int wx, int y, int h,
                             const unsigned char *spr, int mirror)
{
    int sx = wdelta(wx, cam_x);
    if (sx < -12 || sx > 127)
        return;
    save_under(slot, sx, y, h, 4);
    if (spr)
        blit_sprite(sx, y, 3, h, spr, mirror);
}
static void draw_rect_slot(int slot, int wx, int y, int w, int h,
                           unsigned char c)
{
    int sx = wdelta(wx, cam_x);
    if (sx < -w || sx > 127)
        return;
    save_under(slot, sx, y, h, (w >> 2) + 1);
    rect_fast(sx, y, w, h, c);
}
static void draw_entities(void)
{
    static int i;
    for (i = 0; i < NTRUCK; i++)
        if (truck_state[i] == 0)
            draw_sprite_slot(7 + i, truck_wx[i], truck_y[i], 7,
                             spr_truck, 0);
    for (i = 0; i < MAXE; i++)
        if (enemy_state[i] != EN_OFF)
            draw_sprite_slot(1 + i, enemy_wx[i], enemy_y[i],
                             enemy_type[i] == EN_JET ? 6 : 7,
                             enemy_type[i] == EN_JET ? spr_jet
                                                     : spr_tank,
                             enemy_dir[i] < 0);
    draw_sprite_slot(0, ship_wx, ship_y, 7,
                     invuln > 0 && ((frame_no >> 1) & 1) == 0
                         ? (const unsigned char *)0
                         : ((frame_no >> 1) & 1) ? spr_heli2
                                                 : spr_heli1,
                     facing < 0);
    for (i = 0; i < NBUL; i++)
        if (bul_life[i])
            draw_rect_slot(19 + i, bul_wx[i], bul_y[i], 8, 2,
                           COL_YELLOW);
    for (i = 0; i < NEBUL; i++)
        if (eb_life[i])
            draw_rect_slot(23 + i, (eb_x4[i] >> 2) & 1023,
                           eb_y4[i] >> 2, 3, 3, COL_RED);
}

/* mecanica */
static void kill_truck(int i)
{
    if (truck_state[i] != 0)
        return;
    truck_state[i] = 1;
    hud_dirty = 1;
    sfx_start(3);
    recount();
    if (trucks_alive == 0 && game_state == 1)
        convoy_pending = 1;
}
static void kill_enemy(int i, int award)
{
    if (enemy_state[i] == EN_OFF)
        return;
    if (award) {
        kills++;
        add_score(enemy_type[i] == EN_JET ? 100 : 200);
    }
    enemy_state[i] = EN_OFF;
}
static void spawn_enemy(void)
{
    static int i, tank;
    for (i = 0; i < MAXE; i++)
        if (enemy_state[i] == EN_OFF)
            break;
    if (i >= MAXE)
        return;
    tank = tanks_to_spawn > 0 &&
           (jets_to_spawn <= 0 || rnd_mask(3) == 0);
    enemy_wx[i] = (ship_wx + 300 + rnd_mask(255)) & 1023;
    enemy_x4[i] = enemy_wx[i] << 2;
    enemy_acc[i] = 0;
    enemy_fire[i] = 50 + rnd_mask(63);
    if (tank) {
        tanks_to_spawn--;
        enemy_type[i] = EN_TANK;
        enemy_y[i] = 165;
        enemy_dir[i] = 1;
    } else {
        jets_to_spawn--;
        enemy_type[i] = EN_JET;
        enemy_y[i] = (unsigned char)(44 + rnd_mask(63));
        enemy_ty[i] = enemy_y[i];
        enemy_dir[i] = (signed char)
            (wdelta(ship_wx, enemy_wx[i]) >= 0 ? 1 : -1);
    }
    enemy_state[i] = 1;
}
static void setup_trucks(void)
{
    static int i, wx;
    wx = 40;
    for (i = 0; i < NTRUCK; i++, wx += 85) {
        truck_wx[i] = wx & 1023;
        truck_y[i] = 165;
        truck_state[i] = 0;
    }
    truck_acc = 0;
}
static void setup_wave(void)
{
    static int total;
    memset(enemy_state, 0, MAXE);
    memset(bul_life, 0, NBUL);
    memset(eb_life, 0, NEBUL);
    total = 8 + (wave << 1);
    if (total > 20)
        total = 20;
    tanks_to_spawn = 2 + (wave >> 1);
    if (tanks_to_spawn > 6)
        tanks_to_spawn = 6;
    jets_to_spawn = total - tanks_to_spawn;
    spawn_timer = 0;
    recount();
}
static int nearest_truck(int wx)
{
    static int i, best, bestd, d;
    best = -1;
    bestd = 9999;
    for (i = 0; i < NTRUCK; i++) {
        if (truck_state[i] != 0)
            continue;
        d = wdelta(truck_wx[i], wx);
        if (d < 0) d = -d;
        if (d < bestd) {
            bestd = d;
            best = i;
        }
    }
    return best;
}
static void eb_spawn(int wx, int y, int vx4, int vy4)
{
    static int i;
    for (i = 0; i < NEBUL; i++)
        if (!eb_life[i])
            break;
    if (i >= NEBUL)
        return;
    eb_x4[i] = (wx & 1023) << 2;
    eb_y4[i] = y << 2;
    eb_vx4[i] = (signed char)vx4;
    eb_vy4[i] = (signed char)vy4;
    eb_life[i] = 45;
}
static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}
static int enemy_try_fire(int i)
{
    static int dx, dy, t, sp;
    if (enemy_type[i] == EN_JET) {
        dx = wdelta(ship_wx, enemy_wx[i]) * enemy_dir[i];
        dy = ship_y - enemy_y[i];
        if (dx <= 10 || dx >= 95 || dy < -70 || dy > 70)
            return 0;
        sp = 8 + wave;
        if (sp > 12) sp = 12;
        eb_spawn(enemy_wx[i] + (enemy_dir[i] > 0 ? 12 : -3),
                 enemy_y[i] + 2,
                 enemy_dir[i] > 0 ? sp : -sp,
                 clampi(dy >> 3, -6, 6));
        return 1;
    }
    dx = wdelta(ship_wx, enemy_wx[i]);
    if (dx > -70 && dx < 70 && ship_y < 150) {
        eb_spawn(enemy_wx[i] + (dx >= 0 ? 12 : -3), 166,
                 clampi(dx >> 2, -10, 10),
                 clampi((ship_y - 165) >> 3, -8, -2));
        return 1;
    }
    t = nearest_truck(enemy_wx[i]);
    if (t < 0)
        return 0;
    dx = wdelta(truck_wx[t], enemy_wx[i]);
    if (dx > -85 && dx < 85 && (dx > 14 || dx < -14)) {
        eb_spawn(enemy_wx[i] + (dx >= 0 ? 12 : -3), 168,
                 dx >= 0 ? 12 : -12, 0);
        return 1;
    }
    return 0;
}
static void enemy_advance(int i, int speed)
{
    enemy_acc[i] = (unsigned char)(enemy_acc[i] + speed);
    while (enemy_acc[i] >= 16) {
        enemy_acc[i] = (unsigned char)(enemy_acc[i] - 16);
        enemy_x4[i] = (enemy_x4[i] + (enemy_dir[i] << 2)) & 4095;
    }
    enemy_wx[i] = (enemy_x4[i] >> 2) & 1023;
}
static void update_enemies(void)
{
    static int i, t, dx, dy, speed, reset;
    for (i = 0; i < MAXE; i++) {
        if (enemy_state[i] == EN_OFF)
            continue;
        if (enemy_wx[i] != ((enemy_x4[i] >> 2) & 1023))
            enemy_x4[i] = enemy_wx[i] << 2;
        if (enemy_type[i] == EN_JET) {
            speed = 13 + wave;
            if (speed > 22) speed = 22;
            enemy_advance(i, speed);
            if (((frame_no + i) & 1) == 0) {
                if (enemy_y[i] < enemy_ty[i]) enemy_y[i]++;
                else if (enemy_y[i] > enemy_ty[i]) enemy_y[i]--;
            }
            if ((frame_no & 127) == (i << 4))
                enemy_ty[i] = (unsigned char)(44 + rnd_mask(63));
            if ((frame_no & 255) == i * 40)
                enemy_dir[i] = (signed char)
                    (wdelta(ship_wx, enemy_wx[i]) >= 0 ? 1 : -1);
        } else {
            enemy_y[i] = 165;
            t = nearest_truck(enemy_wx[i]);
            if (t >= 0) {
                dx = wdelta(truck_wx[t], enemy_wx[i]);
                enemy_dir[i] = (signed char)(dx >= 0 ? 1 : -1);
                if (dx > 42 || dx < -42) {
                    speed = 4 + (wave >> 1);
                    if (speed > 8) speed = 8;
                    enemy_advance(i, speed);
                }
            }
        }
        if (enemy_fire[i] > 0)
            enemy_fire[i]--;
        if (enemy_fire[i] == 0) {
            if (enemy_try_fire(i)) {
                reset = (enemy_type[i] == EN_JET ? 75 : 85) +
                        rnd_mask(63) - (wave << 2);
                enemy_fire[i] = (unsigned char)(reset < 38 ? 38 : reset);
            } else
                enemy_fire[i] = 14;
        }
        if (invuln <= 0 && !death_pending) {
            dx = wdelta(enemy_wx[i], ship_wx);
            dy = enemy_y[i] - ship_y;
            if (enemy_type[i] == EN_JET) {
                if (dx > -10 && dx < 10 && dy > -6 && dy < 6) {
                    kill_enemy(i, 0);
                    death_pending = 1;
                }
            } else if (dx > -9 && dx < 9 && ship_y >= 158) {
                kill_enemy(i, 0);
                death_pending = 1;
            }
        }
    }
}
static void update_trucks(void)
{
    static int i;
    if (++truck_acc < 6)
        return;
    truck_acc = 0;
    for (i = 0; i < NTRUCK; i++)
        if (truck_state[i] == 0)
            truck_wx[i] = (truck_wx[i] + 1) & 1023;
}
static void update_bullets(void)
{
    static int i, a, dx, dy, bwx;
    for (i = 0; i < NBUL; i++) {
        if (!bul_life[i] || --bul_life[i] == 0)
            continue;
        bul_wx[i] = (bul_wx[i] + (bul_dir[i] << 3) +
                     (bul_dir[i] << 1)) & 1023;
        for (a = 0; a < MAXE && bul_life[i]; a++) {
            if (enemy_state[a] == EN_OFF)
                continue;
            dx = wdelta(enemy_wx[a] + 6, bul_wx[i]);
            dy = enemy_y[a] + 3 - bul_y[i];
            if (dx > -9 && dx < 9 && dy > -6 && dy < 6) {
                kill_enemy(a, 1);
                sfx_start(2);
                bul_life[i] = 0;
            }
        }
    }
    for (i = 0; i < NEBUL; i++) {
        if (!eb_life[i] || --eb_life[i] == 0)
            continue;
        eb_x4[i] = (eb_x4[i] + eb_vx4[i]) & 4095;
        eb_y4[i] += eb_vy4[i];
        bwx = (eb_x4[i] >> 2) & 1023;
        if ((eb_y4[i] >> 2) < PLAY_TOP || (eb_y4[i] >> 2) > 182) {
            eb_life[i] = 0;
            continue;
        }
        if (invuln <= 0 && !death_pending) {
            dx = wdelta(bwx, ship_wx);
            if (dx > -3 && dx < 13 && (eb_y4[i] >> 2) >= ship_y - 1 &&
                (eb_y4[i] >> 2) <= ship_y + 7) {
                eb_life[i] = 0;
                death_pending = 1;
                continue;
            }
        }
        for (a = 0; a < NTRUCK; a++) {
            if (truck_state[a] != 0)
                continue;
            dx = wdelta(bwx, truck_wx[a]);
            if (dx > -2 && dx < 13 && (eb_y4[i] >> 2) >= 164 &&
                (eb_y4[i] >> 2) <= 172) {
                eb_life[i] = 0;
                kill_truck(a);
                break;
            }
        }
    }
}
static void update_ship(int input, int fire_edge)
{
    static int d, step, i;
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
    if (ship_vx4 > 10) ship_vx4 = 10;
    if (ship_vx4 < -10) ship_vx4 = -10;
    ship_x4 = (ship_x4 + ship_vx4) & 4095;
    ship_wx = (ship_x4 >> 2) & 1023;
    if (input & MOVE_UP) ship_y -= 2;
    if (input & MOVE_DOWN) ship_y += 2;
    if (ship_y < PLAY_TOP + 4) ship_y = PLAY_TOP + 4;
    if (ship_y > 160) ship_y = 160;
    d = wdelta((ship_wx - (facing > 0 ? 40 : 88)) & 1023, cam_x);
    step = d > 4 ? 4 : d < -4 ? -4 : d;
    cam_x = (cam_x + step) & 1023;
    if (fire_cooldown > 0)
        fire_cooldown--;
    if (fire_edge && fire_cooldown <= 0) {
        for (i = 0; i < NBUL; i++)
            if (!bul_life[i])
                break;
        if (i < NBUL) {
            bul_wx[i] = (ship_wx + (facing << 3) +
                         (facing << 2)) & 1023;
            bul_y[i] = (unsigned char)(ship_y + 4);
            bul_dir[i] = (signed char)facing;
            bul_life[i] = 14;
            shots_fired++;
            fire_cooldown = 6;
            sfx_start(1);
        }
    }
}
static void update_step(int input, int fire_edge)
{
    static int concurrent;
    concurrent = 3 + wave;
    if (invuln > 0)
        invuln--;
    update_ship(input, fire_edge);
    if (concurrent > MAXE)
        concurrent = MAXE;
    if ((jets_to_spawn > 0 || tanks_to_spawn > 0) &&
        enemies_left - jets_to_spawn - tanks_to_spawn < concurrent &&
        --spawn_timer <= 0) {
        spawn_enemy();
        spawn_timer = 40;
    }
    update_enemies();
    update_trucks();
    update_bullets();
    recount();
    if (trucks_alive == 0 && !death_pending)
        convoy_pending = 1;
    else if (jets_to_spawn <= 0 && tanks_to_spawn <= 0 &&
             enemies_left <= 0 && !death_pending)
        wave_clear_pending = 1;
}

static int prev_input;
static unsigned int last_ticks;
static void resume_play(void)
{
    draw_scene();
    prev_input = 0xFFFF;
    last_ticks = ticks;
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
static void banner_scene(const char *line1, const char *line2)
{
    draw_scene();
    draw_entities();
    draw_radar();
    banner(line1, line2, 60);
}
static void play_game(void)
{
    static int i, input, dt, step, cam_before, delta;
    static int fire_edge;
    static unsigned int now;
    prev_input = 0xFFFF;
    score = 0;
    lives = 3;
    wave = 1;
    kills = shots_fired = 0;
    convoy_lost = 0;
    next_extra = 10000;
    ship_wx = 128;
    ship_x4 = ship_wx << 2;
    ship_y = 80;
    ship_vx4 = 0;
    facing = 1;
    cam_x = ship_wx - 40;
    invuln = 60;
    fire_cooldown = 0;
    death_pending = wave_clear_pending = convoy_pending = 0;
    game_state = 1;
    setup_trucks();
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
        erase_entities();
        cam_before = cam_x;
        for (step = 0; step < dt; step++) {
            update_step(input, step == 0 && fire_edge);
            if (death_pending || wave_clear_pending || convoy_pending)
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
            memset(eb_life, 0, NEBUL);
            ship_y = 80;
            ship_vx4 = 0;
            invuln = 90;
            cam_x = (ship_wx - (facing > 0 ? 40 : 88)) & 1023;
            recount();
            resume_play();
            continue;
        }
        if (convoy_pending) {
            convoy_pending = 0;
            convoy_lost = 1;
            sfx_start(3);
            banner_scene("COMBOIO PERDIDO", "TODOS OS CAMINHOES");
            return;
        }
        if (wave_clear_pending) {
            wave_clear_pending = 0;
            add_score((trucks_alive << 6) + (trucks_alive << 5) +
                      (trucks_alive << 2));
            sfx_start(6);
            banner_scene("ONDA COMPLETA", "BONUS POR CAMINHAO");
            wave++;
            setup_wave();
            invuln = 60;
            resume_play();
            continue;
        }
        delta = wdelta(cam_x, cam_before);
        if (delta != 0) {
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
        draw_entities();
        draw_radar();
        if (hud_dirty)
            draw_hud();
        sfx_tick(dt);
        frame_wait();
    }
}
static void shadow_text(int y, const char *s, int scale)
{
    draw_text_c(y + 2, s, COL_RED, scale);
    draw_text_c(y, s, COL_YELLOW, scale);
}
static void draw_title(void)
{
    score = 0;
    lives = 3;
    wave = 1;
    convoy_lost = 0;
    ship_wx = 128;
    ship_x4 = ship_wx << 2;
    ship_y = 92;
    facing = 1;
    invuln = 0;
    cam_x = ship_wx - 40;
    setup_trucks();
    setup_wave();
    enemy_wx[0] = cam_x + 92;
    enemy_x4[0] = enemy_wx[0] << 2;
    enemy_y[0] = 92;
    enemy_type[0] = EN_JET;
    enemy_dir[0] = -1;
    enemy_state[0] = 1;
    enemy_wx[1] = cam_x + 104;
    enemy_x4[1] = enemy_wx[1] << 2;
    enemy_y[1] = 165;
    enemy_type[1] = EN_TANK;
    enemy_dir[1] = -1;
    enemy_state[1] = 1;
    recount();
    draw_scene();
    draw_entities();
    draw_radar();
    shadow_text(40, "CHOPPER", 3);
    shadow_text(57, "COMMAND", 3);
    draw_text_c(76, "DEFENDA O COMBOIO", COL_YELLOW, 1);
    rect_fast(0, 112, 128, 36, COL_BLUE);
    rect_fast(0, 112, 128, 1, COL_GREEN);
    draw_text_c(116, "O P VOA  Q A SOBE DESCE", COL_GREEN, 1);
    draw_text_c(124, "M ATIRA SALVE O COMBOIO", COL_GREEN, 1);
    draw_text_c(134, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(34, 142, "RECORDE", COL_GREEN, 1);
        draw_num(64, 142, hi_score, 5, COL_YELLOW);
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
static void stat_row(int y, const char *label,
                     unsigned int value, int digits)
{
    draw_text(26, y, label, COL_GREEN, 1);
    draw_num(62, y, value, digits, COL_YELLOW);
}
static void game_over_screen(void)
{
    game_state = 2;
    rect_fast(14, 48, 100, 92, COL_GREEN);
    rect_fast(16, 50, 96, 88, COL_BLUE);
    if (convoy_lost) {
        shadow_text(56, "COMBOIO", 2);
        draw_text_c(72, "PERDIDO", COL_YELLOW, 2);
    } else
        shadow_text(58, "FIM DE JOGO", 2);
    stat_row(88, "PONTOS", score, 5);
    stat_row(98, "ONDA", (unsigned int)wave, 2);
    stat_row(108, "CAMINHOES", (unsigned int)trucks_alive, 2);
    stat_row(118, "RECORDE", hi_score, 5);
    if (score >= hi_score && score > 0)
        draw_text_c(128, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(132, "FOGO VOLTA", COL_GREEN, 1);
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

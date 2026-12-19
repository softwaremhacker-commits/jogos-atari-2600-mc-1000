/*
 * BARNSTORMING MC-1000 - conversao homebrew para o CCE MC-1000
 * Recriacao original em C (z88dk, +mc1000), inspirada na mecanica
 * classica do biplano de exibicao: voar da esquerda para a
 * direita com rolagem, acelerar/frear e subir/descer, atravessar
 * os celeiros pela porta (que abre e fecha; fechada, bate e
 * perde velocidade/tempo), desviar de moinhos, passaros e
 * baloes que derrubam a velocidade, percurso com numero de
 * celeiros contra o relogio, percursos mais longos e dificeis
 * em sequencia e melhor tempo guardado por percurso. Codigo,
 * desenhos e sons originais; nada do cartucho foi copiado.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor dos portes anteriores (Freeway/H.E.R.O./Chopper Command):
 *  - Modo de jogo: fita -subtype=gaming (TLOAD, origem 0x0100),
 *    pagina 0x0100-0x01FF reinicializada, placar espelhado em
 *    MC_SCOREA/MC_SCOREB, IRQ da ROM nao encadeada, IRQ propria
 *    de 368 Hz so contando ticks, movimento compensado por dt.
 *  - CG6 (128x192, 4 cores, porta 0x80=0x98, CSS=0 verde/
 *    amarelo/azul/vermelho) e nao RG6: ceu azul, campo verde,
 *    celeiro vermelho com porta amarela e biplano amarelo sao a
 *    leitura da cena - a cor da porta e da lampada (verde aberta,
 *    vermelha fechada) e o que o jogador le a distancia para
 *    decidir acelerar, frear ou subir. Em RG6 (256x192, 2 cores)
 *    celeiro, campo e ceu virariam o mesmo tom e a porta aberta
 *    nao se distinguiria da fechada. Custo: 128 de largura.
 *  - Desenho incremental: entidades apagadas repintando o fundo
 *    (ceu/campo) do retangulo anterior, cerca e talhoes do campo
 *    redesenhados por faixas so quando a camera anda, HUD so com
 *    o que mudou.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura. Quem
 *    comeca escolhe o modo (fogo=joystick, M/espaco=teclado),
 *    pois Q e eletricamente o "baixo" do joystick 1.
 * Controles: direita acelera, esquerda freia, cima/baixo altitude.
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
#define PLAY_TOP   20
#define GROUND_Y   160
#define MAXBARN    25
#define MAXOBS     48
#define OBS_WIND   0
#define OBS_BIRD   1
#define OBS_BALLOON 2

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

; span_small: retangulo pequeno com y/h ja validos; recorta so x.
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

/* fonte 3x5 original (arrays paralelos: busca por indice int,
 * sem aritmetica de ponteiro de struct no sccz80) */
static const char font_ch[] =
    " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-!.:/";
static const unsigned int font_bits[] = {
    0x0000,0x7B6F,0x2C97,0x73E7,0x72CF,0x5BC9,0x79CF,0x79EF,
    0x7292,0x7BEF,0x7BCF,0x2BED,0x6BAE,0x3923,0x6B6E,0x79A7,
    0x79A4,0x396B,0x5BED,0x7497,0x726A,0xB75A,0x4927,0x5FED,
    0x5FFD,0x2B6A,0x6BA4,0x2B73,0x6BAD,0x388E,0x7492,0x5B6F,
    0x5B6A,0xB6FA,0xB55A,0x5A92,0xE54E,0x01C0,0x2482,0x0004,
    0x0820,0x2548
};
static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    static int r, col, px, py, gi;
    static unsigned int bits;
    for (; *s; s++) {
        gi = 0;
        while (font_ch[gi] && font_ch[gi] != *s) gi++;
        bits = font_ch[gi] ? font_bits[gi] : 0;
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
    static char buf[8];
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
/* tempo em passos de 1/30 s -> "042.3" */
static void draw_time(int x, int y, unsigned int steps,
                      unsigned char c)
{
    static char buf[8];
    static unsigned int t10, sec, rem;
    t10 = steps / 3U;
    sec = t10 / 10U;
    if (sec > 999U)
        sec = 999U;
    buf[0] = (char)('0' + (int)(sec / 100U));
    rem = sec - (sec / 100U) * 100U;
    buf[1] = (char)('0' + (int)(rem / 10U));
    buf[2] = (char)('0' + (int)(rem - (rem / 10U) * 10U));
    buf[3] = '.';
    buf[4] = (char)('0' + (int)(t10 - (t10 / 10U) * 10U));
    buf[5] = 0;
    draw_text(x, y, buf, c, 1);
}
/* sprites originais (mascara,dado por byte de 4 px) */
static const unsigned char spr_plane1[] = { 0x00,0x00,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x00,0x00,0x00,0x00,0xC3,0x41,0x00,0x00,0xC3,0x41,0x0C,0x04,0x30,0x30,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x0C,0x04,0x3C,0x3C,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xF5,0x30,0x30,0xFF,0xFF,0xFF,0xEA,0xFF,0xFF,0xCC,0xC4,0x00,0x00,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x0C,0x04,0x00,0x00,0xC3,0x41,0x00,0x00,0xC3,0x41,0x00,0x00,0x00,0x00,0x03,0x01,0x00,0x00,0xC0,0x40,0x00,0x00,0x00,0x00,0x0F,0x0F,0x00,0x00,0xF0,0xF0,0x00,0x00 }; /* 20x9 */
static const unsigned char spr_plane2[] = { 0x00,0x00,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x00,0x00,0x00,0x00,0xC3,0x41,0x00,0x00,0xC3,0x41,0x0C,0x04,0x30,0x30,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x0F,0x05,0x3C,0x3C,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xF5,0x30,0x30,0xFF,0xFF,0xFF,0xEA,0xFF,0xFF,0xCF,0xC5,0x00,0x00,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x0C,0x04,0x00,0x00,0xC3,0x41,0x00,0x00,0xC3,0x41,0x00,0x00,0x00,0x00,0x03,0x01,0x00,0x00,0xC0,0x40,0x00,0x00,0x00,0x00,0x0F,0x0F,0x00,0x00,0xF0,0xF0,0x00,0x00 }; /* 20x9 */
static const unsigned char spr_bird1[] = { 0xC0,0xC0,0x00,0x00,0x03,0x03,0x3C,0x3C,0x00,0x00,0x3C,0x3C,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0xC0,0x40,0xFF,0xFF,0x00,0x00 }; /* 12x4 */
static const unsigned char spr_bird2[] = { 0xC0,0x40,0xFF,0xFF,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x3C,0x3C,0x00,0x00,0x3C,0x3C,0xC0,0xC0,0x00,0x00,0x03,0x03 }; /* 12x4 */
static const unsigned char spr_balloon[] = { 0x00,0x00,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x0F,0x0F,0xFF,0x5F,0xFF,0x5F,0xF0,0x50,0x3F,0x35,0xFF,0xF5,0xFF,0xF5,0xFC,0xF4,0x3F,0x37,0xFF,0xD7,0xFF,0xD7,0xFC,0xDC,0xFF,0xF5,0xFF,0xF5,0xFF,0xF5,0xFF,0xF5,0xFF,0xF5,0xFF,0xF5,0xFF,0xF5,0xFF,0xF5,0x3F,0x37,0xFF,0xD7,0xFF,0xD7,0xFC,0xDC,0x3F,0x35,0xFF,0xF5,0xFF,0xF5,0xFC,0xF4,0x0F,0x0F,0xFF,0x5F,0xFF,0x5F,0xF0,0x50,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00,0x30,0x30,0x0C,0x0C,0x00,0x00,0x00,0x00,0x0C,0x0C,0x30,0x30,0x00,0x00,0x00,0x00,0x3F,0x15,0xFC,0x54,0x00,0x00,0x00,0x00,0x3F,0x1F,0xFC,0xF4,0x00,0x00,0x00,0x00,0x3F,0x15,0xFC,0x54,0x00,0x00 }; /* 16x15 */
static const unsigned char spr_cloud[] = { 0x00,0x00,0x0F,0x05,0xF0,0x50,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0x55,0xFF,0x55,0xF0,0x50,0x00,0x00,0x0F,0x05,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x00,0x00,0x3F,0x15,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xC0,0x40,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xF0,0x50 }; /* 20x5 */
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

/* mixer: IOA saida, IOB entrada, tom A (efeitos) e B (motor),
 * ruido C. A varredura reescreve o reg7 a cada leitura. */
#define AY_MIXER 0x5A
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

/* som AY original: canal A efeitos, B motor do biplano (tom
 * conforme a velocidade), ruido no C.
 * Efeitos: 1 celeiro atravessado 2 batida no celeiro
 * 3 batida em obstaculo 4 percurso completo. */
static int sfx_frames, sfx_kind;
static const unsigned char sfx_dur[5] = {0, 18, 30, 24, 48};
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
static void engine_sound(int speed16)
{
    static int period;
    if (speed16 < 0)
        speed16 = 0;
    period = 340 - (speed16 << 2);
    if (period < 70)
        period = 70;
    ay_write(2, (unsigned char)period);
    ay_write(3, (unsigned char)((period >> 8) & 0x0F));
    ay_write(9, 4);
}
static void sound_off(void)
{
    ay_tone(0, 0);
    ay_write(9, 0);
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
    static const int sfx_base[5] = {0, 420, 200, 260, 640};
    static const unsigned char sfx_sh[5] = {0, 4, 4, 3, 4};
    static int f, t, period;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0);
        ay_write(10, 0);
        return;
    }
    f = sfx_frames;
    t = sfx_dur[sfx_kind] - f;
    period = sfx_base[sfx_kind] +
             ((sfx_kind == 1 || sfx_kind == 4)
                  ? -(t << sfx_sh[sfx_kind])
                  : (t << sfx_sh[sfx_kind]));
    if (period < 40)
        period = 40;
    if (sfx_kind == 2 || sfx_kind == 3) {
        ay_write(6, 7);
        ay_write(10, 12);
    }
    ay_tone(period, 11);
}

/* estado exposto (smoke le pelo .map; y/estado/tipo sao bytes) */
int game_state, course_no, barns_total, barns_passed, barns_seen;
int barn_crashes, crashes, windmill_hits, bird_hits, balloon_hits;
int finished_courses, plane_wx, plane_y, speed16, cam_x;
int finish_wx, next_door_open, invuln;
unsigned int elapsed, last_time, best_time[4];
int barn_wx[MAXBARN], obs_wx[MAXOBS];
unsigned char barn_state[MAXBARN];
unsigned char obs_y[MAXOBS], obs_type[MAXOBS], obs_state[MAXOBS];

static int frame_no, plane_frac, prev_plane_wx, plane_vy;
static int bounce_t, obs_count;
static int door_open_steps, door_period, door_phase;
static int hud_dirty, last_tenth, last_speed_bucket;
static int course_done_pending, new_best;
static int burst_wx, burst_y, burst_t;
static unsigned int rng_state;

static int iabs(int v)
{
    return v < 0 ? -v : v;
}
static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}
static const signed char sine_tab[16] =
    {0, 2, 4, 5, 6, 5, 4, 2, 0, -2, -4, -5, -6, -5, -4, -2};

/* porta do celeiro i: abre e fecha no relogio do percurso.
 * Percursos seguintes: aberta por menos tempo, fechada por mais.
 * A fase e calculada uma vez por passo (um modulo), nao por
 * celeiro desenhado. */
static int door_is_open(int i)
{
    static int phase;
    phase = door_phase + (i << 6) - (i << 1) - i;
    while (phase >= door_period)
        phase -= door_period;
    return phase < door_open_steps;
}
static void update_next_door(void)
{
    static int i;
    door_phase = (int)(elapsed % (unsigned int)door_period);
    next_door_open = 1;
    for (i = 0; i < barns_total; i++)
        if (barn_state[i] == 0) {
            next_door_open = door_is_open(i);
            return;
        }
}

static void add_obstacle(int wx, int type, int y)
{
    static int n;
    for (n = 0; n < MAXOBS; n++)
        if (obs_state[n] == 2)
            break;
    if (n >= MAXOBS)
        return;
    obs_wx[n] = wx;
    obs_type[n] = (unsigned char)type;
    obs_y[n] = (unsigned char)y;
    obs_state[n] = 1;
}
static void setup_course(int course)
{
    static int i, spacing, gap_mid, type, y, placed;
    course_no = course;
    door_open_steps = 165 - course * 12;
    if (door_open_steps < 95)
        door_open_steps = 95;
    door_period = door_open_steps + 70 + course * 6;
    if (door_period > door_open_steps + 110)
        door_period = door_open_steps + 110;
    barns_total = 10 + (course - 1) * 5;
    if (barns_total > MAXBARN)
        barns_total = MAXBARN;
    spacing = 218 - (course - 1) * 9;
    if (spacing < 172)
        spacing = 172;
    for (i = 0; i < MAXBARN; i++)
        barn_state[i] = 0;
    for (i = 0; i < barns_total; i++)
        barn_wx[i] = 280 + i * spacing +
                     ((i * 37 + course * 13) % 36);
    finish_wx = barn_wx[barns_total - 1] + 240;
    for (i = 0; i < MAXOBS; i++)
        obs_state[i] = 2;               /* livre p/ add_obstacle */
    placed = 0;
    add_obstacle(175, OBS_BIRD, 58);
    placed++;
    for (i = 0; i + 1 < barns_total; i++) {
        if (course == 1 && i % 3 == 2)
            continue;
        if (course == 2 && i % 4 == 3)
            continue;
        gap_mid = (barn_wx[i] + barn_wx[i + 1]) >> 1;
        type = placed % 3;
        placed++;
        y = type == OBS_WIND ? 104 :
            type == OBS_BIRD ? 55 + ((i * 29) % 70) :
                               40 + ((i * 41) % 65);
        add_obstacle(gap_mid, type, y);
        if (course >= 4 && (i & 1) == 0) {
            type = placed % 3;
            placed++;
            y = type == OBS_WIND ? 104 :
                type == OBS_BIRD ? 60 + ((i * 17) % 60) :
                                   45 + ((i * 23) % 55);
            add_obstacle(gap_mid + 68, type, y);
        }
    }
    obs_count = 0;
    for (i = 0; i < MAXOBS; i++)
        if (obs_state[i] == 1)
            obs_count = i + 1;
        else
            obs_state[i] = 0;
    plane_wx = 70;
    plane_frac = 0;
    prev_plane_wx = plane_wx;
    plane_y = 92;
    plane_vy = 0;
    speed16 = 24;                       /* cruzeiro: 1,5 px/passo */
    cam_x = plane_wx - 28;
    elapsed = 0;
    barns_passed = barns_seen = 0;
    barn_crashes = crashes = 0;
    windmill_hits = bird_hits = balloon_hits = 0;
    bounce_t = 0;
    burst_t = 0;
    invuln = 30;
    course_done_pending = 0;
    hud_dirty = 1;
    last_tenth = -1;
    last_speed_bucket = -1;
    update_next_door();
}
static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(barns_passed > 255 ? 255 : barns_passed);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(course_no > 255 ? 255 : course_no);
}

/* fundo: ceu azul, campo verde com faixa de terra, cerca e
 * talhoes amarelos alternados. draw_terrain_col desenha a coluna
 * nova que entra na rolagem; paint_bg repinta um retangulo
 * inteiro com o mesmo padrao (apagar entidade). */
static void draw_terrain_col(int x, int wx)
{
    rect_fast(x, GROUND_Y, 1, 32, COL_GREEN);
    rect_fast(x, GROUND_Y, 1, 2, COL_YELLOW);
    plot(x, GROUND_Y + 10, COL_RED);
    plot(x, GROUND_Y + 16, COL_RED);
    if ((wx >> 5) & 1)
        rect_fast(x, GROUND_Y + 20, 1, 12, COL_YELLOW);
    if ((wx % 24) < 2)
        rect_fast(x, GROUND_Y + 8, 1, 12, COL_RED);
}
static void paint_bg(int x, int y, int w, int h, int cam)
{
    static int x2, cx, wx, run;
    if (w <= 0 || h <= 0)
        return;
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (x + w > 128)
        w = 128 - x;
    if (w <= 0)
        return;
    if (y < PLAY_TOP) {
        h -= PLAY_TOP - y;
        y = PLAY_TOP;
    }
    if (y + h > 192)
        h = 192 - y;
    if (h <= 0)
        return;
    if (y < GROUND_Y)
        rect_fast(x, y, w,
                  (y + h < GROUND_Y ? y + h : GROUND_Y) - y,
                  COL_BLUE);
    if (y + h <= GROUND_Y)
        return;
    rect_fast(x, GROUND_Y, w, 32, COL_GREEN);
    rect_fast(x, GROUND_Y, w, 2, COL_YELLOW);
    rect_fast(x, GROUND_Y + 10, w, 1, COL_RED);
    rect_fast(x, GROUND_Y + 16, w, 1, COL_RED);
    x2 = x + w;
    for (cx = x; cx < x2; ) {
        wx = cam + cx;
        run = 32 - (wx & 31);
        if (cx + run > x2)
            run = x2 - cx;
        if ((wx >> 5) & 1)
            rect_fast(cx, GROUND_Y + 20, run, 12, COL_YELLOW);
        cx += run;
    }
    cx = x - ((cam + x) % 24);
    if (cx + 2 <= x)
        cx += 24;
    for (; cx < x2; cx += 24)
        rect_fast(cx < x ? x : cx, GROUND_Y + 8,
                  cx < x ? cx + 2 - x : 2, 12, COL_RED);
}

/* retangulos desenhados no quadro anterior, para apagar */
#define MAXRECT 40
static int pr_x[MAXRECT];
static unsigned char pr_y[MAXRECT], pr_w[MAXRECT], pr_h[MAXRECT];
static int pr_n;
static void record_rect(int x, int y, int w, int h)
{
    if (pr_n >= MAXRECT)
        return;
    pr_x[pr_n] = x;
    pr_y[pr_n] = (unsigned char)y;
    pr_w[pr_n] = (unsigned char)w;
    pr_h[pr_n] = (unsigned char)h;
    pr_n++;
}
static void erase_entities(int cam)
{
    static int i;
    for (i = 0; i < pr_n; i++)
        paint_bg(pr_x[i], pr_y[i], pr_w[i], pr_h[i], cam);
    pr_n = 0;
}

static void draw_speed_bar(void)
{
    static int w;
    rect_fast(66, 10, 46, 5, COL_BLUE);
    rect_fast(66, 10, 46, 1, COL_GREEN);
    rect_fast(66, 14, 46, 1, COL_GREEN);
    w = speed16 < 0 ? 0 : (speed16 * 44) >> 6;
    if (w > 44)
        w = 44;
    if (w > 0)
        rect_fast(67, 11, w, 3, COL_YELLOW);
}
static void draw_hud(void)
{
    hud_dirty = 0;
    rect_fast(0, 0, 128, PLAY_TOP, COL_BLUE);
    rect_fast(0, PLAY_TOP - 1, 128, 1, COL_GREEN);
    draw_text(2, 2, "PERCURSO", COL_GREEN, 1);
    draw_num(38, 2, (unsigned int)course_no, 2, COL_YELLOW);
    draw_text(52, 2, "CELEIROS", COL_GREEN, 1);
    draw_num(88, 2, (unsigned int)barns_passed, 2, COL_YELLOW);
    draw_text(96, 2, "/", COL_GREEN, 1);
    draw_num(100, 2, (unsigned int)barns_total, 2, COL_YELLOW);
    draw_text(2, 10, "TEMPO", COL_GREEN, 1);
    draw_time(26, 10, elapsed, COL_YELLOW);
    draw_text(50, 10, "VEL", COL_GREEN, 1);
    draw_speed_bar();
    last_tenth = (int)(elapsed / 3U);
    last_speed_bucket = speed16 >> 3;
    mirror_score();
}
/* cerca e talhoes: as unicas faixas do campo com padrao que
 * anda; redesenhar as faixas e muito mais barato que rolar os
 * pixels do solo inteiro a cada quadro. */
static void draw_ground_pattern(void)
{
    static int sx, cx, wx, run;
    rect_fast(0, GROUND_Y + 8, 128, 12, COL_GREEN);
    rect_fast(0, GROUND_Y + 10, 128, 1, COL_RED);
    rect_fast(0, GROUND_Y + 16, 128, 1, COL_RED);
    sx = -(cam_x % 24);
    for (; sx < 128; sx += 24)
        rect_fast(sx, GROUND_Y + 8, 2, 12, COL_RED);
    rect_fast(0, GROUND_Y + 20, 128, 12, COL_GREEN);
    for (cx = 0; cx < 128; ) {
        wx = cam_x + cx;
        run = 32 - (wx & 31);
        if (cx + run > 128)
            run = 128 - cx;
        if ((wx >> 5) & 1)
            rect_fast(cx, GROUND_Y + 20, run, 12, COL_YELLOW);
        cx += run;
    }
}
static void draw_scene(void)
{
    static int x;
    draw_hud();
    rect_fast(0, PLAY_TOP, 128, GROUND_Y - PLAY_TOP, COL_BLUE);
    for (x = 0; x < 128; x++)
        draw_terrain_col(x, cam_x + x);
    pr_n = 0;
}

/* desenho das entidades (tudo original, retangulos e sprites) */
static void draw_barn(int sx, int i)
{
    static int open, k;
    open = door_is_open(i);
    /* cata-vento com lampada: verde porta aberta, vermelha fechada */
    rect_fast(sx + 17, 64, 2, 12, COL_YELLOW);
    rect_fast(sx + 14, 60, 8, 4, open ? COL_GREEN : COL_RED);
    /* telhado de palha em degraus finos */
    rect_fast(sx + 10, 76, 16, 3, COL_YELLOW);
    rect_fast(sx + 6, 79, 24, 3, COL_YELLOW);
    rect_fast(sx + 2, 82, 32, 3, COL_YELLOW);
    rect_fast(sx, 85, 36, 3, COL_YELLOW);
    /* corpo vermelho com tabuas e janela do palheiro */
    rect_fast(sx + 2, 88, 32, 72, COL_RED);
    for (k = 0; k < 4; k++)
        rect_fast(sx + 6 + (k << 3), 88, 1, 26, COL_YELLOW);
    rect_fast(sx + 14, 94, 8, 10, COL_YELLOW);
    rect_fast(sx + 16, 96, 4, 6, COL_BLUE);
    /* porta: moldura amarela; aberta mostra o interior (ceu do
     * outro lado), fechada e o portao vermelho com X amarelo */
    rect_fast(sx + 8, 114, 20, 46, COL_YELLOW);
    if (open) {
        rect_fast(sx + 10, 116, 16, 44, COL_BLUE);
    } else {
        rect_fast(sx + 10, 116, 16, 44, COL_RED);
        for (k = 0; k < 16; k++) {
            plot(sx + 10 + k, 118 + (k << 1), COL_YELLOW);
            plot(sx + 10 + k, 156 - (k << 1), COL_YELLOW);
        }
        rect_fast(sx + 17, 116, 2, 44, COL_YELLOW);
    }
    record_rect(sx, 60, 36, 100);
}
static void draw_windmill(int sx, int i)
{
    static int phase, k;
    phase = (int)((elapsed >> 3) + (unsigned int)i) & 1;
    /* torre */
    rect_fast(sx + 2, 116, 8, 44, COL_YELLOW);
    rect_fast(sx + 1, 132, 10, 3, COL_RED);
    rect_fast(sx, 150, 12, 10, COL_YELLOW);
    rect_fast(sx, 150, 12, 2, COL_RED);
    /* pas: cruz + ou X, alternando (rotacao) */
    if (phase == 0) {
        rect_fast(sx - 14, 102, 40, 4, COL_YELLOW);
        rect_fast(sx + 4, 84, 4, 40, COL_YELLOW);
        rect_fast(sx - 14, 102, 5, 4, COL_RED);
        rect_fast(sx + 21, 102, 5, 4, COL_RED);
        rect_fast(sx + 4, 84, 4, 5, COL_RED);
        rect_fast(sx + 4, 119, 4, 5, COL_RED);
    } else {
        for (k = -14; k <= 14; k += 4) {
            rect_fast(sx + 5 + k, 103 + k, 4, 4, COL_YELLOW);
            rect_fast(sx + 5 + k, 103 - k, 4, 4, COL_YELLOW);
        }
        rect_fast(sx - 10, 88, 5, 5, COL_RED);
        rect_fast(sx + 17, 88, 5, 5, COL_RED);
        rect_fast(sx - 10, 115, 5, 5, COL_RED);
        rect_fast(sx + 17, 115, 5, 5, COL_RED);
    }
    rect_fast(sx + 3, 101, 6, 6, COL_RED);      /* cubo */
    record_rect(sx - 16, 82, 44, 78);
}
static int bird_bob(int i)
{
    static int idx;
    idx = (int)((elapsed >> 2) + (unsigned int)(i << 2)) & 15;
    return sine_tab[idx];
}
static int balloon_bob(int i)
{
    static int idx;
    idx = (int)((elapsed >> 4) + (unsigned int)(i << 3)) & 15;
    return sine_tab[idx];
}
static void draw_entities(void)
{
    static int i, sx, wx, idx, y;
    /* nuvens (cenario, sem colisao) */
    idx = 0;
    for (wx = 40; wx < cam_x + 150; wx += 170, idx++) {
        sx = wx - cam_x;
        if (sx < -22 || sx > 127)
            continue;
        y = 26 + ((idx * 29) % 34);
        blit_sprite(sx, y, 5, 5, spr_cloud, 0);
        record_rect(sx, y, 20, 5);
    }
    /* montes de feno (cenario) */
    idx = 0;
    for (wx = 120; wx < cam_x + 150; wx += 97, idx++) {
        sx = wx - cam_x;
        if (sx < -18 || sx > 127)
            continue;
        rect_fast(sx + 6, 150, 6, 4, COL_YELLOW);
        rect_fast(sx + 3, 154, 12, 3, COL_YELLOW);
        rect_fast(sx, 157, 18, 3, COL_YELLOW);
        record_rect(sx, 150, 18, 10);
    }
    /* linha de chegada: poste com bandeira xadrez */
    sx = finish_wx - cam_x;
    if (sx > -20 && sx < 128) {
        rect_fast(sx, 58, 3, 102, COL_YELLOW);
        for (i = 0; i < 4; i++) {
            rect_fast(sx + 3 + (i << 2), 58, 4, 4,
                      (i & 1) ? COL_YELLOW : COL_RED);
            rect_fast(sx + 3 + (i << 2), 62, 4, 4,
                      (i & 1) ? COL_RED : COL_YELLOW);
            rect_fast(sx + 3 + (i << 2), 66, 4, 4,
                      (i & 1) ? COL_YELLOW : COL_RED);
        }
        record_rect(sx, 58, 20, 102);
    }
    for (i = 0; i < barns_total; i++) {
        sx = barn_wx[i] - cam_x;
        if (sx < -38 || sx > 127)
            continue;
        draw_barn(sx, i);
    }
    for (i = 0; i < obs_count; i++) {
        if (obs_state[i] != 1)
            continue;
        sx = obs_wx[i] - cam_x;
        if (obs_type[i] == OBS_WIND) {
            if (sx < -30 || sx > 140)
                continue;
            draw_windmill(sx, i);
        } else if (obs_type[i] == OBS_BIRD) {
            if (sx < -46 || sx > 127)
                continue;
            y = obs_y[i] + bird_bob(i);
            blit_sprite(sx, y, 3, 4,
                        ((elapsed >> 3) & 1) ? spr_bird2 : spr_bird1,
                        0);
            blit_sprite(sx + 15, y - 7, 3, 4,
                        ((elapsed >> 3) & 1) ? spr_bird1 : spr_bird2,
                        0);
            blit_sprite(sx + 29, y + 3, 3, 4,
                        ((elapsed >> 3) & 1) ? spr_bird2 : spr_bird1,
                        0);
            record_rect(sx, y - 7, 41, 14);
        } else {
            if (sx < -18 || sx > 127)
                continue;
            y = obs_y[i] + balloon_bob(i);
            blit_sprite(sx, y, 4, 15, spr_balloon, 0);
            record_rect(sx, y, 16, 15);
        }
    }
    if (burst_t > 0) {
        sx = burst_wx - cam_x;
        i = 12 - burst_t;
        rect_fast(sx - i, burst_y, (i << 1) + 2, 3, COL_RED);
        rect_fast(sx, burst_y - i, 3, (i << 1) + 2, COL_YELLOW);
        record_rect(sx - 12, burst_y - 12, 27, 27);
    }
    /* biplano (pisca durante a invulnerabilidade pos-batida) */
    if (!(invuln > 20 && ((elapsed >> 2) & 1))) {
        sx = plane_wx - cam_x;
        if (speed16 >= 52) {            /* linhas de velocidade */
            rect_fast(sx - 12, plane_y + 2, 9, 1, COL_YELLOW);
            rect_fast(sx - 15, plane_y + 6, 12, 1, COL_YELLOW);
            record_rect(sx - 15, plane_y, 15, 9);
        }
        blit_sprite(sx, plane_y, 5, 9,
                    ((elapsed >> 2) & 1) ? spr_plane2 : spr_plane1,
                    0);
        record_rect(sx, plane_y, 20, 9);
    }
}

/* mecanica */
static void start_burst(int wx, int y)
{
    burst_wx = wx;
    burst_y = y;
    burst_t = 12;
}
static void obstacle_hit(int kind, int wx, int y)
{
    crashes++;
    invuln = 60;
    speed16 = kind == OBS_BALLOON ? 4 : 8;
    start_burst(wx, y);
    sfx_start(3);
}
static void update_step(int input)
{
    static int i, prev_center, center, dx, dy, target_vy;
    static int phase;
    elapsed++;
    if (invuln > 0)
        invuln--;
    if (burst_t > 0)
        burst_t--;
    if (plane_wx != prev_plane_wx)
        plane_frac = 0;
    prev_center = plane_wx + 10;
    /* velocidade: direita acelera, esquerda freia (ate parar e
     * esperar a porta), sem comando volta ao cruzeiro */
    if (bounce_t > 0) {
        bounce_t--;
        speed16 = -20;
    } else {
        if (input & MOVE_RIGHT)
            speed16 += 2;
        if (input & MOVE_LEFT)
            speed16 -= 3;
        if (!(input & (MOVE_LEFT | MOVE_RIGHT))) {
            if (speed16 < 24)
                speed16++;
            else if (speed16 > 24)
                speed16--;
        }
    }
    speed16 = clampi(speed16, bounce_t > 0 ? -20 : 0, 68);
    /* fracao separada: wx<<4 estouraria o int de 16 bits num
     * percurso longo (wx passa de 4000) */
    plane_frac += speed16;
    while (plane_frac >= 16) {
        plane_frac -= 16;
        plane_wx++;
    }
    while (plane_frac < 0) {
        plane_frac += 16;
        plane_wx--;
    }
    if (plane_wx < 40) {
        plane_wx = 40;
        plane_frac = 0;
        if (speed16 < 0)
            speed16 = 0;
    }
    prev_plane_wx = plane_wx;
    cam_x = plane_wx - 28;
    if (cam_x < 0)
        cam_x = 0;
    /* altitude com leve inercia */
    target_vy = 0;
    if (input & MOVE_UP)
        target_vy = -2;
    if (input & MOVE_DOWN)
        target_vy = 2;
    if (plane_vy < target_vy)
        plane_vy++;
    else if (plane_vy > target_vy)
        plane_vy--;
    plane_y += plane_vy;
    if (plane_y < PLAY_TOP + 4)
        plane_y = PLAY_TOP + 4;
    if (plane_y > 150) {
        plane_y = 150;
        if ((input & MOVE_DOWN) && speed16 > 16)
            speed16--;                  /* raspando no campo */
    }
    center = plane_wx + 10;
    /* passaros voam contra o biplano; balao deriva devagar */
    for (i = 0; i < obs_count; i++) {
        if (obs_state[i] != 1)
            continue;
        if (obs_type[i] == OBS_BIRD && (elapsed & 1) == 0)
            obs_wx[i]--;
        if (obs_type[i] == OBS_BALLOON && (elapsed & 3) == 0)
            obs_wx[i]--;
    }
    /* celeiros: o julgamento e na travessia do plano da porta */
    for (i = 0; i < barns_total; i++) {
        if (barn_state[i] != 0)
            continue;
        if (!(prev_center < barn_wx[i] + 10 &&
              center >= barn_wx[i] + 10))
            continue;
        if (plane_y >= 112 && plane_y <= 150) {
            if (door_is_open(i)) {
                barn_state[i] = 1;
                barns_passed++;
                barns_seen++;
                hud_dirty = 1;
                start_burst(barn_wx[i] + 18, 128);
                sfx_start(1);
            } else {
                barn_crashes++;
                crashes++;
                bounce_t = 10;
                speed16 = -20;
                invuln = 50;
                start_burst(plane_wx + 18, plane_y + 4);
                sfx_start(2);
            }
        } else if (plane_y + 9 <= 72) {
            barn_state[i] = 2;          /* passou por cima: perdeu */
            barns_seen++;
            hud_dirty = 1;
        } else {
            barn_crashes++;             /* telhado/corpo */
            crashes++;
            bounce_t = 10;
            speed16 = -20;
            invuln = 50;
            start_burst(plane_wx + 18, plane_y + 4);
            sfx_start(2);
        }
    }
    /* obstaculos: batida derruba a velocidade (sem vidas) */
    if (invuln <= 0 && bounce_t <= 0) {
        for (i = 0; i < obs_count; i++) {
            if (obs_state[i] != 1)
                continue;
            dx = center - obs_wx[i];
            if (obs_type[i] == OBS_WIND) {
                dy = plane_y + 4 - 104;
                phase = (int)((elapsed >> 3) +
                              (unsigned int)i) & 1;
                if ((dx > -2 && dx < 14 && plane_y + 9 > 116) ||
                    (phase == 0 &&
                     ((iabs(dx - 6) <= 20 && iabs(dy) <= 4) ||
                      (iabs(dx - 6) <= 4 && iabs(dy) <= 20))) ||
                    (phase == 1 && iabs(dx - 6) <= 16 &&
                     iabs(dy) <= 16 &&
                     (iabs((dx - 6) - dy) <= 5 ||
                      iabs((dx - 6) + dy) <= 5))) {
                    windmill_hits++;
                    obstacle_hit(OBS_WIND, plane_wx + 16,
                                 plane_y + 4);
                    plane_y += dy >= 0 ? 6 : -6;
                    plane_y = clampi(plane_y, PLAY_TOP + 4, 150);
                    break;
                }
            } else if (obs_type[i] == OBS_BIRD) {
                dy = plane_y - (obs_y[i] + bird_bob(i));
                if (dx > -12 && dx < 48 && dy > -12 && dy < 10) {
                    bird_hits++;
                    obs_state[i] = 0;   /* bando se dispersa */
                    obstacle_hit(OBS_BIRD, plane_wx + 16,
                                 plane_y + 4);
                    break;
                }
            } else {
                dy = plane_y - (obs_y[i] + balloon_bob(i));
                if (dx > -10 && dx < 24 && dy > -12 && dy < 16) {
                    balloon_hits++;
                    obs_state[i] = 0;   /* balao sobe e some */
                    obstacle_hit(OBS_BALLOON, plane_wx + 16,
                                 plane_y + 4);
                    break;
                }
            }
        }
    }
    update_next_door();
    if (plane_wx >= finish_wx && !course_done_pending)
        course_done_pending = 1;
}

/* telas e partida */
static int prev_input;
static unsigned int last_ticks;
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
            rect_fast(8, 176, 112, 9, COL_GREEN);
            if ((frame_no >> 4) & 1)
                draw_text_c(178, "M TECLADO - FOGO JOYSTICK",
                            COL_BLUE, 1);
        }
    }
}
static void shadow_text(int y, const char *s, int scale)
{
    draw_text_c(y + 2, s, COL_RED, scale);
    draw_text_c(y, s, COL_YELLOW, scale);
}
static void course_banner(void)
{
    static int i, input, prev, slot;
    game_state = 2;
    slot = course_no - 1;
    if (slot > 3)
        slot = 3;
    draw_scene();
    draw_entities();
    rect_fast(12, 44, 104, 84, COL_GREEN);
    rect_fast(14, 46, 100, 80, COL_BLUE);
    draw_text_c(52, "PERCURSO COMPLETO", COL_YELLOW, 1);
    draw_text(24, 66, "CELEIROS", COL_GREEN, 1);
    draw_num(62, 66, (unsigned int)barns_passed, 2, COL_YELLOW);
    draw_text(70, 66, "/", COL_GREEN, 1);
    draw_num(74, 66, (unsigned int)barns_total, 2, COL_YELLOW);
    draw_text(24, 76, "TEMPO", COL_GREEN, 1);
    draw_time(62, 76, last_time, COL_YELLOW);
    draw_text(24, 86, "MELHOR", COL_GREEN, 1);
    draw_time(62, 86, best_time[slot], COL_YELLOW);
    draw_text(24, 96, "BATIDAS", COL_GREEN, 1);
    draw_num(62, 96, (unsigned int)crashes, 2, COL_YELLOW);
    if (new_best)
        draw_text_c(106, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(116, "FOGO CONTINUA", COL_GREEN, 1);
    sound_off();
    sfx_start(4);
    prev = 0xFFFF;
    for (i = 0; i < 150; i++) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE) && i > 8)
            break;
        prev = input;
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}
static void play_game(void)
{
    static int input, dt, step, render_cam, delta, slot;
    static unsigned int now;
    game_state = 1;
    setup_course(1);
    draw_scene();
    draw_entities();
    render_cam = cam_x;
    prev_input = 0xFFFF;
    last_ticks = ticks;
    for (;;) {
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
        for (step = 0; step < dt; step++) {
            update_step(input);
            if (course_done_pending)
                break;
        }
        prev_input = input;
        if (course_done_pending) {
            course_done_pending = 0;
            last_time = elapsed;
            finished_courses++;
            slot = course_no - 1;
            if (slot > 3)
                slot = 3;
            new_best = best_time[slot] == 0 ||
                       last_time < best_time[slot];
            if (new_best)
                best_time[slot] = last_time;
            course_banner();
            setup_course(course_no + 1);
            game_state = 1;
            draw_scene();
            draw_entities();
            render_cam = cam_x;
            last_ticks = ticks;
            continue;
        }
        delta = cam_x - render_cam;
        erase_entities(render_cam);
        if (delta > 16 || delta < -16)
            draw_scene();
        else if (delta != 0)
            draw_ground_pattern();
        render_cam = cam_x;
        draw_entities();
        if (hud_dirty)
            draw_hud();
        else {
            if ((int)(elapsed / 3U) != last_tenth) {
                last_tenth = (int)(elapsed / 3U);
                if (elapsed % 30U < 3U) {
                    rect_fast(26, 10, 22, 5, COL_BLUE);
                    draw_time(26, 10, elapsed, COL_YELLOW);
                } else {
                    rect_fast(42, 10, 4, 5, COL_BLUE);
                    draw_num(42, 10,
                             (unsigned int)((elapsed % 30U) / 3U),
                             1, COL_YELLOW);
                }
            }
            if ((speed16 >> 3) != last_speed_bucket) {
                last_speed_bucket = speed16 >> 3;
                draw_speed_bar();
            }
        }
        engine_sound(speed16);
        sfx_tick(dt);
        frame_wait();
    }
}
static void draw_title(void)
{
    setup_course(1);
    /* cena de vitrine: biplano, balao e o primeiro celeiro */
    plane_wx = 228;
    plane_frac = 0;
    prev_plane_wx = plane_wx;
    plane_y = 92;
    cam_x = 205;
    invuln = 0;
    obs_wx[0] = 255;
    obs_type[0] = OBS_BIRD;
    obs_y[0] = 64;
    obs_state[0] = 1;
    draw_scene();
    draw_entities();
    shadow_text(26, "BARNSTORMING", 2);
    draw_text_c(42, "ATRAVESSE OS CELEIROS", COL_YELLOW, 1);
    rect_fast(4, 116, 120, 38, COL_BLUE);
    rect_fast(4, 116, 120, 1, COL_GREEN);
    rect_fast(4, 153, 120, 1, COL_GREEN);
    draw_text_c(120, "P ACELERA O FREIA Q A ALTURA", COL_GREEN, 1);
    draw_text_c(129, "VERDE ABERTA - VERMELHA FECHADA",
                COL_GREEN, 1);
    draw_text_c(140, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (best_time[0] > 0) {
        draw_text(30, 164, "MELHOR", COL_YELLOW, 1);
        draw_time(58, 164, best_time[0], COL_YELLOW);
    }
}
static void title_screen(void)
{
    game_state = 0;
    sound_off();
    draw_title();
    wait_fire(1);
    control_joystick_mode = input_fire_joy && !input_fire_key;
    rng_state ^= (unsigned int)((ticks << 8) - (ticks << 2) -
                                ticks + frame_no + 1);
    if (rng_state == 0)
        rng_state = 0xACE1;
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
    static int i;
    for (i = 0; i < 4; i++)
        best_time[i] = 0;
    finished_courses = 0;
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
    title_screen();
    play_game();
    return 0;
}

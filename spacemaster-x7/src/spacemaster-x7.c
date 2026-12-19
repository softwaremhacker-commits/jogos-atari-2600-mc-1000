/*
 * SPACEMASTER X-7 MC-1000 - conversao homebrew para o CCE MC-1000
 * Recriacao original em C (z88dk, +mc1000), inspirada na mecanica
 * classica de ataque a estacao: voar sobre a superficie rolante
 * da estacao inimiga, bombardear as bases de misseis e os
 * geradores de escudo para derrubar o escudo que protege o
 * nucleo, e entao bombardear o nucleo ate destrui-lo, sob ataque
 * de cacas e misseis teleguiados, com radar e energia limitada.
 * Fases em ciclo com dificuldade crescente. Codigo, desenhos e
 * sons originais; nada do cartucho foi copiado.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor dos portes anteriores (Freeway/H.E.R.O./Defender/Chopper):
 *  - Modo de jogo: fita -subtype=gaming (TLOAD, origem 0x0100),
 *    pagina 0x0100-0x01FF reinicializada, placar espelhado em
 *    MC_SCOREA/MC_SCOREB, IRQ da ROM nao encadeada, IRQ propria
 *    de 368 Hz so contando ticks, movimento compensado por dt.
 *  - CG6 (128x192, 4 cores, porta 0x80=0x98, CSS=0 verde/
 *    amarelo/azul/vermelho) e nao RG6: a cor e informacao de
 *    jogo - no radar, base de missel vermelha, gerador amarelo,
 *    nucleo piscando, caca vermelho, missel teleguiado verde e
 *    nave amarela se distinguem de relance; na tela, o escudo
 *    amarelo sobre o nucleo diz se ele ja pode ser atingido.
 *    Em RG6 (256x192, 2 cores) tudo isso viraria ponto igual.
 *    Custo: 128 de largura e espaco azul em vez de preto.
 *  - Desenho incremental: nave/cacas/misseis com save-under,
 *    estruturas e projeteis apagados repintando o fundo
 *    deterministico (ceu, torres, conves), conves rolando por
 *    deslocamento de pixels em assembly (so a coluna nova e
 *    desenhada), radar/HUD so com o que mudou.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura. Quem
 *    comeca escolhe o modo (fogo=joystick, M/espaco=teclado),
 *    pois Q e eletricamente o "baixo" do joystick 1. B (bomba)
 *    vem da aritmetica da matriz (linha = ASCII&7, bit =
 *    (ASCII>>3)&7, que confere com as teclas ja provadas);
 *    no joystick, baixo+fogo = bomba.
 * Controles: lados aceleram/viram (inercia), cima/baixo
 * altitude, fogo atira laser no rumo, B solta bomba.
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
#define COL_GREEN  0
#define COL_YELLOW 1
#define COL_BLUE   2
#define COL_RED    3
#define PLAY_TOP   34
#define DECK_Y     172
#define MAXE       6
#define MAXP       6
#define EN_FIGHTER 1
#define EN_MISSILE 2
#define PR_LASER   1
#define PR_BOMB    2
#define NSTR       11
#define ST_MISSILE 0
#define ST_SHIELD  1
#define ST_CORE    2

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
    ld hl,$8000+172*32
    ld b,20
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
    ld hl,$8000+172*32+31
    ld b,20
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
/* fonte 3x5 original: 0-9, A-Z, -, !, espaco */
static const unsigned int font_bits[] = {0x7B6F,0x2C97,0x73E7,0x72CF,0x5BC9,0x79CF,0x79EF,0x7292,0x7BEF,0x7BCF,0x2BED,0x6BAE,0x3923,0x6B6E,0x79A7,0x79A4,0x396B,0x5BED,0x7497,0x726A,0x5D35,0x4927,0x5FED,0x5FFD,0x2B6A,0x6BA4,0x2B73,0x6BAD,0x388E,0x7492,0x5B6F,0x5B6A,0x5B7D,0x5AAD,0x5A92,0x72A7,0x01C0,0x2482,0x0000};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    static int r, col, px, py;
    static unsigned int bits;
    for (; *s; s++) {
        bits = font_bits[*s >= 'A' ? *s - 'A' + 10 :
                         *s >= '0' && *s <= '9' ? *s - '0' :
                         *s == '-' ? 36 : *s == '!' ? 37 : 38];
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


/* sprites originais */
static const unsigned char spr_ship[] = { 0x00,0x00,0xF0,0x50,0x00,0x00,0x03,0x01,0xFC,0x54,0x00,0x00,0xFF,0xF5,0xFF,0x55,0xF0,0x50,0xFF,0xF5,0xFF,0x55,0xFF,0x55,0x03,0x01,0xFC,0x54,0x00,0x00,0x00,0x00,0xF0,0x50,0x00,0x00 }; /* 12x6 */
static const unsigned char spr_fighter[] = { 0x0F,0x0F,0x00,0x00,0xF0,0xF0,0x0F,0x0F,0xC3,0xC3,0xF0,0xF0,0x03,0x03,0xFF,0xFF,0xC0,0xC0,0x3F,0x3F,0xFF,0x5F,0xF0,0xF0,0xFF,0xFF,0xFF,0xFF,0xF0,0xF0,0x03,0x03,0xFF,0xFF,0xC0,0xC0,0x0F,0x0F,0x00,0x00,0xF0,0xF0 }; /* 12x7 */
static const unsigned char spr_missile[] = { 0x0F,0x0F,0x00,0x00,0x3F,0x35,0xC0,0xC0,0xFF,0xF5,0xF0,0xF0,0x3F,0x35,0xC0,0xC0,0x0F,0x0F,0x00,0x00 }; /* 8x5 */
static const unsigned char spr_bomb[] = { 0x3C,0x14,0x3C,0x14,0xFF,0x7D,0xFF,0x7D,0x3C,0x14,0x30,0x10 }; /* 4x6 */
static void blit_sprite(int x, int y, int wb, int h,
                        const unsigned char *spr, int mirror);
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
 * Y0(0xFE): P=04  Y2(0xFB): B=01  Y5(0xDF): M=02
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

static const unsigned char key_tab[5][3] = {
    {0xFE,0x04,MOVE_RIGHT},   /* P */
    {0x7F,0x02,MOVE_LEFT},    /* O */
    {0xFB,0x01,MOVE_BOMB},    /* B */
    {0xDF,0x02,MOVE_FIRE},    /* M */
    {0xEF,0x08,MOVE_FIRE}     /* espaco */
};

static int read_input(void)
{
    int input = 0, i;
    const unsigned char *k = key_tab[0];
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
    for (i = 0; i < 5; i++, k += 3)
        if (scan_line(k[0]) & k[1]) {
            input |= k[2];
            if (k[2] == MOVE_FIRE)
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


/* estado exposto (smoke le pelo .map; y/estado/hp sao bytes) */
unsigned int score;
int lives, phase, energy, ship_wx, ship_y, cam_x;
int structures_alive, shields_alive, bases_alive, core_hp;
int kills, shots_fired, bombs_dropped, missiles_launched;
int game_state, invuln;
int struct_wx[NSTR], enemy_wx[MAXE];
unsigned char struct_type[NSTR], struct_hp[NSTR];
unsigned char enemy_y[MAXE], enemy_state[MAXE];
unsigned char proj_state[MAXP];

static unsigned int hi_score, next_extra, rng_state;
static int frame_no, facing, ship_x4, ship_vx4;
static unsigned int hud_score;
static int proj_cooldown, death_pending;
static int core_pending, spawn_timer, launch_timer;
static int energy_timer;
static unsigned char enemy_acc[MAXE], enemy_life[MAXE];
static signed char enemy_dir[MAXE];
static int enemy_x4[MAXE], enemy_y4[MAXE];
static signed char enemy_vx4[MAXE], enemy_vy4[MAXE];
static int proj_x4[MAXP], proj_y4[MAXP];
static signed char proj_vx4[MAXP], proj_vy4[MAXP];
static unsigned char proj_life[MAXP];
static signed char proj_dsx[MAXP];
static unsigned char proj_dy[MAXP], proj_dstate[MAXP];

static const unsigned char struct_w[3] = {16, 14, 24};
static const unsigned char struct_top[3] = {160, 158, 154};
static const int struct_pts[3] = {200, 300, 1000};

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

/* save-under: slot 0 nave, 1..6 inimigos (stride 28) */
#define NSAVE 7
static unsigned char save_buf[NSAVE * 28];
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_w[NSAVE];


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
    src = (const unsigned char *)(0x8000 + (y << 5) + bx);
    for (r = 0; r < h; r++, src += 32, dst += w)
        memcpy(dst, src, w);
}





static void restore_under(int slot)
{
    int r, w = save_w[slot];
    unsigned char *dst;
    const unsigned char *src = save_buf + (slot << 5) - (slot << 2);
    if (save_bx[slot] == 0xFF)
        return;
    dst = (unsigned char *)(0x8000 + (save_y[slot] << 5) +
                            save_bx[slot]);
    save_bx[slot] = 0xFF;
    for (r = 0; r < save_h[slot]; r++, dst += 32, src += w)
        memcpy(dst, src, w);
}




static unsigned char div100(unsigned int v)
{
    unsigned int n = 0;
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
    if (score > 60000U)
        score = 60000U;
    if (score >= next_extra && next_extra <= 60000U) {
        next_extra += 10000U;
        lives++;
        sfx_start(6);
    }
}
static void recount(void)
{
    static int i;
    structures_alive = shields_alive = bases_alive = 0;
    for (i = 0; i < NSTR; i++) {
        if (struct_hp[i] <= 0)
            continue;
        structures_alive++;
        if (struct_type[i] == ST_SHIELD)
            shields_alive++;
        if (struct_type[i] == ST_MISSILE)
            bases_alive++;
    }
    core_hp = struct_hp[NSTR - 1];
}

/* HUD, fundo, radar, cena */

static void draw_energy(void)
{
    static int bw;
    bw = energy > 0 ? energy >> 3 : 0;
    if (bw > 38) bw = 38;
    rect_fast(86, 8, 40, 5, COL_GREEN);
    rect_fast(87, 9, 38, 3, COL_BLUE);
    if (bw > 0)
        rect_fast(87, 9, bw, 3,
                  energy < 75 ? COL_RED : COL_YELLOW);
}
static void draw_hud(void)
{
    rect_fast(0, 0, 128, 14, COL_BLUE);
    draw_text(2, 2, "PONTOS FASE VIDAS ENERGIA", COL_GREEN, 1);
    draw_num(2, 8, score, 5, COL_YELLOW);
    draw_num(34, 8, (unsigned int)phase, 2, COL_YELLOW);
    draw_num(58, 8, (unsigned int)lives, 2, COL_YELLOW);
    draw_energy();
    mirror_score();
}

/* coluna do fundo: conves da estacao.
 * Deterministica em wx: apagar = repintar, sem save-under. */
static void draw_bg_col(int x, int wx)
{
    rect_fast(x, DECK_Y, 1, 192 - DECK_Y, COL_GREEN);
    rect_fast(x, DECK_Y, 1, 2, COL_YELLOW);
    if ((wx & 31) == 0)
        rect_fast(x, DECK_Y + 2, 1, 18, COL_BLUE);
    if ((wx & 7) == 0)
        plot(x, DECK_Y + 8, COL_YELLOW);
}
/* apaga um retangulo repintando o fundo (ceu, estrelas, torres,
 * conves). So usado na fase de apagar, antes de redesenhar. */

static int erase_cam;
static void repaint_bg(int x, int y, int w, int h)
{
    static int cx, x0, x1, wx;
    rect_fast(x, y, w, h, COL_BLUE);
    if (y + h <= 150)
        return;
    x0 = x < 0 ? 0 : x;
    x1 = x + w > 128 ? 128 : x + w;
    rect_fast(x0, DECK_Y, x1 - x0, 192 - DECK_Y, COL_GREEN);
    rect_fast(x0, DECK_Y, x1 - x0, 2, COL_YELLOW);
    for (cx = x0; cx < x1; cx++) {
        wx = erase_cam + cx;
        if ((wx & 31) == 0)
            rect_fast(cx, DECK_Y + 2, 1, 18, COL_BLUE);
        if ((wx & 7) == 0)
            plot(cx, DECK_Y + 8, COL_YELLOW);
    }
}

#define NRADAR 18
static unsigned char radar_px[NRADAR], radar_py[NRADAR];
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
    if (wide)
        plot(rx + 1, ry, c);
}

static const unsigned char radar_col[3] =
    {COL_RED, COL_YELLOW, COL_YELLOW};
static void draw_radar(void)
{
    static int i, t;
    for (i = 0; i < NRADAR; i++)
        if (radar_py[i] != 0xFF) {
            plot(radar_px[i], radar_py[i], COL_BLUE);
            plot(radar_px[i] + 1, radar_py[i], COL_BLUE);
            radar_py[i] = 0xFF;
        }
    rect_fast(0, 31, 128, 1, COL_GREEN);
    for (i = 0; i < NSTR; i++) {
        if (struct_hp[i] <= 0)
            continue;
        t = struct_type[i];
        radar_dot(7 + i, struct_wx[i], 166,
                  t == ST_CORE && shields_alive <= 0 &&
                  ((frame_no >> 2) & 1) ? COL_RED : radar_col[t],
                  t == ST_CORE);
    }
    for (i = 0; i < MAXE; i++)
        if (enemy_state[i])
            radar_dot(1 + i, enemy_wx[i], enemy_y[i],
                      enemy_state[i] == EN_FIGHTER ?
                      COL_RED : COL_GREEN, 0);
    radar_dot(0, ship_wx, ship_y, COL_YELLOW, 1);
}

static void draw_scene(void)
{
    static int x, i;
    draw_hud();
    rect_fast(0, 14, 128, 20, COL_BLUE);
    rect_fast(0, 14, 128, 1, COL_GREEN);
    rect_fast(0, 31, 128, 3, COL_GREEN);
    memset(save_bx, 0xFF, NSAVE);
    memset(radar_py, 0xFF, NRADAR);
    memset(proj_dstate, 0, MAXP);
    rect_fast(0, PLAY_TOP, 128, 192 - PLAY_TOP, COL_BLUE);
    for (x = 0; x < 128; x++)
        draw_bg_col(x, cam_x + x);
}

/* retangulos das estruturas: dx,y,w,h,cor; w=0 termina */
static const unsigned char struct_rects[] = {
    0,166,16,6,0, 3,162,10,4,3, 6,158,4,4,1, 7,155,2,3,3,
    7,168,2,4,2, 0,0,0,0,0,
    0,168,14,4,0, 5,160,4,8,1, 3,156,8,5,1, 0,0,0,0,0,
    0,168,24,4,0, 4,160,16,8,3, 8,156,8,4,3, 11,150,2,6,1,
    0,0,0,0,0
};
static const unsigned char struct_rect_off[3] = {0, 30, 50};
static void draw_structure(int i)
{
    static int sx, t, w;
    const unsigned char *r;
    sx = wdelta(struct_wx[i], cam_x);
    t = struct_type[i];
    w = struct_w[t];
    if (sx < -w - 4 || sx > 127)
        return;
    if (struct_hp[i] <= 0) {            /* escombros */
        rect_fast(sx + 2, 168, w - 4, 4, COL_RED);
        rect_fast(sx + 4, 166, w - 8, 2, COL_GREEN);
        return;
    }
    for (r = struct_rects + struct_rect_off[t]; r[2]; r += 5)
        rect_fast(sx + r[0], r[1], r[2], r[3], r[4]);
    if (t == ST_CORE) {
        if ((frame_no >> 2) & 1)
            rect_fast(sx + 10, 163, 4, 4, COL_YELLOW);
        if (shields_alive > 0 &&
            ((frame_no >> 2) & 1)) {    /* cupula do escudo */
            rect_fast(sx - 3, 147, 30, 2, COL_YELLOW);
            rect_fast(sx - 3, 147, 2, 25, COL_YELLOW);
            rect_fast(sx + 25, 147, 2, 25, COL_YELLOW);
        }
    }
}



static void erase_entities(int cam)
{
    static int i, sx, t;
    erase_cam = cam;
    for (i = NSAVE - 1; i >= 0; i--)
        restore_under(i);
    for (i = 0; i < MAXP; i++)
        if (proj_dstate[i]) {
            if (proj_dstate[i] == PR_LASER)
                repaint_bg(proj_dsx[i], proj_dy[i], 11, 2);
            else
                repaint_bg(proj_dsx[i], proj_dy[i], 4, 6);
            proj_dstate[i] = 0;
        }
    for (i = 0; i < NSTR; i++) {
        sx = wdelta(struct_wx[i], cam);
        t = struct_type[i];
        if (sx >= -struct_w[t] - 4 && sx <= 127)
            repaint_bg(sx - 4, 146, struct_w[t] + 8, 26);
    }
}



static void draw_sprite_slot(int slot, int wx, int y, int wb, int h,
                             const unsigned char *spr, int mirror)
{
    int sx = wdelta(wx, cam_x);
    if (sx < -12 || sx > 127)
        return;
    save_under(slot, sx, y, h, wb + 1);
    if (spr)
        blit_sprite(sx, y, wb, h, spr, mirror);
}

static void draw_entities(void)
{
    static int i, sx;
    for (i = 0; i < NSTR; i++)
        draw_structure(i);
    for (i = 0; i < MAXE; i++)
        if (enemy_state[i] == EN_FIGHTER)
            draw_sprite_slot(1 + i, enemy_wx[i], enemy_y[i],
                             3, 7, spr_fighter, enemy_dir[i] > 0);
        else if (enemy_state[i] == EN_MISSILE)
            draw_sprite_slot(1 + i, enemy_wx[i], enemy_y[i],
                             2, 5, spr_missile, 0);
    sx = wdelta(ship_wx, cam_x);
    draw_sprite_slot(0, ship_wx, ship_y, 3, 6,
                     invuln > 0 && ((frame_no >> 1) & 1) == 0 ?
                     (const unsigned char *)0 : spr_ship,
                     facing < 0);
    for (i = 0; i < MAXP; i++)
        if (proj_state[i]) {
            sx = wdelta((proj_x4[i] >> 2) & 1023, cam_x);
            proj_dy[i] = (unsigned char)(proj_y4[i] >> 2);
            proj_dstate[i] = proj_state[i];
            if (proj_state[i] == PR_LASER) {
                proj_dsx[i] =
                    (signed char)(proj_vx4[i] > 0 ? sx - 10 : sx);
                rect_fast(proj_dsx[i], proj_dy[i], 11, 2,
                          COL_YELLOW);
            } else {
                proj_dsx[i] = (signed char)sx;
                blit_sprite(sx, proj_dy[i], 1, 6, spr_bomb, 0);
            }
        }
}



/* mecanica */
static void damage_structure(int i)
{
    static int t;
    if (struct_hp[i] <= 0)
        return;
    t = struct_type[i];
    if (t == ST_CORE && shields_alive > 0) {
        sfx_start(3);                   /* escudo segura a bomba */
        return;
    }
    struct_hp[i]--;
    if (struct_hp[i] <= 0) {
        add_score(struct_pts[t]);
        sfx_start(2);
        if (t == ST_CORE)
            core_pending = 1;
        if (t == ST_SHIELD && shields_alive == 1)
            sfx_start(4);               /* ultimo gerador: escudo cai */
    } else {
        add_score(50);
        sfx_start(2);
    }
    recount();
}

static void award_kill(int award, int pts)
{
    if (award) {
        kills++;
        add_score(pts);
    }
}
static int find_free(unsigned char *state, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (!state[i])
            return i;
    return -1;
}

static void kill_enemy(int i, int award)
{
    if (!enemy_state[i])
        return;
    award_kill(award,
               enemy_state[i] == EN_FIGHTER ? 150 : 100);
    enemy_state[i] = 0;
}






static void spawn_fighter(void)
{
    int i = find_free(enemy_state, MAXE);
    if (i < 0)
        return;
    enemy_wx[i] = (ship_wx + 300 + rnd_mask(255)) & 1023;
    enemy_y[i] = (unsigned char)(48 + rnd_mask(63));
    enemy_state[i] = EN_FIGHTER;
    enemy_acc[i] = 0;
    enemy_dir[i] =
        (signed char)(wdelta(ship_wx, enemy_wx[i]) >= 0 ? 1 : -1);
}




static void launch_missile(int from)
{
    int i = find_free(enemy_state, MAXE);
    if (i < 0)
        return;
    enemy_x4[i] = (struct_wx[from] + 6) << 2;
    enemy_y4[i] = 152 << 2;
    enemy_wx[i] = struct_wx[from] + 6;
    enemy_y[i] = 152;
    enemy_vx4[i] = 0;
    enemy_vy4[i] = -8;
    enemy_life[i] = 240;
    enemy_state[i] = EN_MISSILE;
    missiles_launched++;
    sfx_start(3);
}


static void setup_phase(void)
{
    static const unsigned char wx8[NSTR] =
        {12, 28, 44, 84, 100, 116, 52, 58, 70, 76, 62};
    static int i;
    for (i = 0; i < NSTR; i++) {
        struct_wx[i] = wx8[i] << 3;
        struct_type[i] = (unsigned char)(i < 6 ? ST_MISSILE :
                                         i < 10 ? ST_SHIELD :
                                         ST_CORE);
        struct_hp[i] = (unsigned char)(i < 6 ? 1 : i < 10 ? 2 :
                                       (phase + 3 > 6 ? 6 :
                                        phase + 3));
    }
    memset(enemy_state, 0, MAXE);
    memset(proj_state, 0, MAXP);
    spawn_timer = 45;
    launch_timer = 60;
    recount();
}
static void clear_projectiles(void)
{
    memset(enemy_state, 0, MAXE);
    memset(proj_state, 0, MAXP);
}
static int spawn_proj(int type, int wx, int y, int vx4)
{
    int i = find_free(proj_state, MAXP);
    if (i < 0)
        return 0;
    proj_x4[i] = (wx & 1023) << 2;
    proj_y4[i] = y << 2;
    proj_vx4[i] = (signed char)vx4;
    proj_vy4[i] = 0;
    proj_life[i] = 16;
    proj_state[i] = (unsigned char)type;
    sfx_start(1);
    return 1;
}
static void update_ship(int input, int fire_edge, int bomb_edge)
{
    static int d, step, i, t, dx;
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
    if (ship_y < PLAY_TOP + 4) ship_y = PLAY_TOP + 4;
    if (ship_y > 168) ship_y = 168;
    d = wdelta((ship_wx - (facing > 0 ? 40 : 88)) & 1023, cam_x);
    step = d > 4 ? 4 : d < -4 ? -4 : d;
    cam_x = (cam_x + step) & 1023;
    if (invuln <= 0 && ship_y + 6 >= DECK_Y)
        death_pending = 1;              /* bateu no conves */
    if (invuln <= 0 && !death_pending)
        for (i = 0; i < NSTR; i++) {
            if (struct_hp[i] <= 0)
                continue;
            t = struct_type[i];
            dx = wdelta(ship_wx, struct_wx[i]);
            if (dx > -12 && dx < struct_w[t] &&
                ship_y + 6 > struct_top[t])
                death_pending = 1;      /* bateu na estrutura */
        }
    if (proj_cooldown > 0)
        proj_cooldown--;
    if (bomb_edge && proj_cooldown <= 0) {
        if (spawn_proj(PR_BOMB, ship_wx + 4, ship_y + 6,
                       ship_vx4)) {
            bombs_dropped++;
            proj_cooldown = 20;
        }
    } else if (fire_edge && proj_cooldown <= 0) {
        if (spawn_proj(PR_LASER,
                       ship_wx + (facing << 3) + (facing << 2),
                       ship_y + 2, (facing << 3) + (facing << 1))) {
            shots_fired++;
            proj_cooldown = 7;
        }
    }
}


static void update_enemies(void)
{
    static int i, dx, dy, speed, cap, wx, y, acc, vx, vy;
    speed = 7 + phase;
    if (speed > 14)
        speed = 14;
    cap = 5 + phase;
    if (cap > 10)
        cap = 10;
    for (i = 0; i < MAXE; i++) {
        if (!enemy_state[i])
            continue;
        wx = enemy_wx[i];
        y = enemy_y[i];
        if (enemy_state[i] == EN_FIGHTER) {
            dx = wdelta(ship_wx, wx);
            dy = ship_y + (((frame_no + (i << 4)) & 31) - 16) - y;
            enemy_dir[i] = (signed char)(dx >= 0 ? 1 : -1);
            acc = enemy_acc[i] + speed;
            while (acc >= 16) {
                acc -= 16;
                if (dx > 0) { wx = (wx + 1) & 1023; dx--; }
                else if (dx < 0) { wx = (wx - 1) & 1023; dx++; }
                if (dy > 0) { y++; dy--; }
                else if (dy < 0) { y--; dy++; }
            }
            enemy_acc[i] = (unsigned char)acc;
            if (y > 158)
                y = 158;
        } else {                        /* missel teleguiado */
            if (wx != ((enemy_x4[i] >> 2) & 1023))
                enemy_x4[i] = wx << 2;
            if (y != (enemy_y4[i] >> 2))
                enemy_y4[i] = y << 2;
            dx = wdelta(ship_wx, wx);
            dy = ship_y - y;
            vx = enemy_vx4[i];
            vy = enemy_vy4[i];
            if (dx > 2 && vx < cap) vx++;
            if (dx < -2 && vx > -cap) vx--;
            if (dy > 2 && vy < cap) vy++;
            if (dy < -2 && vy > -cap) vy--;
            enemy_vx4[i] = (signed char)vx;
            enemy_vy4[i] = (signed char)vy;
            enemy_x4[i] = (enemy_x4[i] + vx) & 4095;
            enemy_y4[i] += vy;
            wx = (enemy_x4[i] >> 2) & 1023;
            y = enemy_y4[i] >> 2;
            if (y >= 168 || --enemy_life[i] == 0) {
                enemy_wx[i] = wx;
                enemy_y[i] = (unsigned char)y;
                kill_enemy(i, 0);
                sfx_start(2);
                continue;
            }
        }
        if (y < PLAY_TOP + 2)
            y = PLAY_TOP + 2;
        enemy_wx[i] = wx;
        enemy_y[i] = (unsigned char)y;
        if (invuln <= 0 && !death_pending) {
            dx = wdelta(wx, ship_wx);
            dy = y - ship_y;
            if (dx > -10 && dx < 10 && dy > -6 && dy < 6) {
                kill_enemy(i, 0);
                death_pending = 1;
            }
        }
    }
}





static void explode_bomb(int b)
{
    static int i, a, bx, by, dx, dy, t, hit;
    bx = (proj_x4[b] >> 2) & 1023;
    by = proj_y4[b] >> 2;
    proj_state[b] = 0;
    hit = -1;
    for (i = 0; i < NSTR; i++) {
        t = struct_type[i];
        dx = wdelta(bx, struct_wx[i]);
        if (dx >= -6 && dx < struct_w[t] + 6 &&
            by >= struct_top[t] - 6) {
            hit = i;
            break;
        }
    }
    if (hit >= 0 && struct_hp[hit] > 0)
        damage_structure(hit);
    else
        sfx_start(2);
    for (a = 0; a < MAXE; a++) {
        if (!enemy_state[a])
            continue;
        dx = wdelta(enemy_wx[a], bx);
        dy = enemy_y[a] - by;
        if (dx > -14 && dx < 14 && dy > -10 && dy < 10)
            kill_enemy(a, 1);
    }
}





static void update_projectiles(void)
{
    static int i, a, dx, dy, t, wx, y;
    for (i = 0; i < MAXP; i++) {
        if (!proj_state[i])
            continue;
        if (proj_state[i] == PR_BOMB && proj_vy4[i] < 12)
            proj_vy4[i]++;
        proj_x4[i] = (proj_x4[i] + proj_vx4[i]) & 4095;
        proj_y4[i] += proj_vy4[i];
        wx = (proj_x4[i] >> 2) & 1023;
        y = proj_y4[i] >> 2;
        if (proj_state[i] == PR_LASER) {
            if (--proj_life[i] == 0) {
                proj_state[i] = 0;
                continue;
            }
            for (a = 0; a < MAXE && proj_state[i]; a++) {
                if (!enemy_state[a])
                    continue;
                dx = wdelta(enemy_wx[a], wx);
                dy = enemy_y[a] + 3 - y;
                if (dx > -13 && dx < 13 && dy > -6 && dy < 6) {
                    kill_enemy(a, 1);
                    sfx_start(2);
                    proj_state[i] = 0;
                }
            }
            for (a = 0; a < NSTR && proj_state[i]; a++) {
                /* laser nao fere estrutura: so a bomba */
                if (struct_hp[a] <= 0)
                    continue;
                t = struct_type[a];
                dx = wdelta(wx, struct_wx[a]);
                if (dx >= 0 && dx < struct_w[t] &&
                    y >= struct_top[t])
                    proj_state[i] = 0;
            }
        } else {                        /* bomba */
            for (a = 0; a < NSTR; a++) {
                if (struct_hp[a] <= 0)
                    continue;
                t = struct_type[a];
                dx = wdelta(wx, struct_wx[a]);
                if (dx >= -2 && dx < struct_w[t] + 2 &&
                    y + 6 >= struct_top[t]) {
                    explode_bomb(i);
                    break;
                }
            }
            if (proj_state[i] && y + 6 >= DECK_Y)
                explode_bomb(i);
        }
    }
}
static void update_step(int input, int fire_edge, int bomb_edge)
{
    static int i, concurrent, active, interval, dx;
    if (invuln > 0)
        invuln--;
    update_ship(input, fire_edge, bomb_edge);
    if (death_pending)
        return;
    concurrent = 1 + phase;
    if (concurrent > 4)
        concurrent = 4;
    active = 0;
    for (i = 0; i < MAXE; i++)
        if (enemy_state[i] == EN_FIGHTER)
            active++;
    if (active < concurrent && --spawn_timer <= 0) {
        spawn_fighter();
        spawn_timer = 90 - (phase << 3);
        if (spawn_timer < 40)
            spawn_timer = 40;
    }
    if (--launch_timer <= 0) {
        launch_timer = 30;
        interval = 120 - phase * 12;
        if (interval < 55)
            interval = 55;
        for (i = 0; i < 6; i++) {
            if (struct_hp[i] <= 0)
                continue;
            dx = wdelta(struct_wx[i], ship_wx);
            if (dx > -220 && dx < 220) {
                launch_missile(i);
                launch_timer = interval + rnd_mask(63);
                break;
            }
        }
    }
    update_enemies();
    update_projectiles();
    if (++energy_timer >= 6) {
        energy_timer = 0;
        if (energy > 0)
            energy--;
        draw_energy();
        if (energy <= 0)
            death_pending = 1;          /* energia acabou */
    }
    recount();
}

/* telas e partida */

static void wait_fire_limit(int frames, int blink);
static void banner(const char *line1, const char *line2, int frames)
{
    rect_fast(14, 66, 100, 44, COL_GREEN);
    rect_fast(16, 68, 96, 40, COL_BLUE);
    draw_text_c(76, line1, COL_YELLOW, 2);
    draw_text_c(94, line2, COL_GREEN, 1);
    wait_fire_limit(frames, 0);
}

static void reset_ship(void)
{
    ship_wx = 32;
    ship_x4 = ship_wx << 2;
    ship_y = 80;
    ship_vx4 = 0;
    facing = 1;
    cam_x = (ship_wx - 40) & 1023;
    energy = 300;
    energy_timer = 0;
    proj_cooldown = 0;
}
static void play_game(void)
{
    static int prev_input, i, input, dt, step, cam_before, delta;
    static int fire_edge, bomb_edge;
    static unsigned int last_ticks, now;
    prev_input = 0xFFFF;
    score = 0;
    lives = 3;
    phase = 1;
    kills = shots_fired = bombs_dropped = missiles_launched = 0;
    next_extra = 10000;
    death_pending = core_pending = 0;
    game_state = 1;
    reset_ship();
    invuln = 60;
    setup_phase();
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
        if (bomb_edge)
            fire_edge = 0;
        cam_before = cam_x;
        for (step = 0; step < dt; step++) {
            update_step(input, step == 0 && fire_edge,
                        step == 0 && bomb_edge);
            if (death_pending || core_pending)
                break;
        }
        prev_input = input;
        if (core_pending) {
            core_pending = 0;
            add_score(energy << 1);     /* bonus de energia */
            draw_scene();
            draw_entities();
            draw_radar();
            sfx_start(6);
            banner("NUCLEO DESTRUIDO", "BONUS DE ENERGIA", 60);
            phase++;
            reset_ship();
            invuln = 60;
            setup_phase();
            draw_scene();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        if (death_pending) {
            death_pending = 0;
            lives--;
            draw_hud();
            sfx_start(5);
            rect_fast(wdelta(ship_wx, cam_x) - 4, ship_y - 3,
                      20, 12, COL_RED);
            rect_fast(wdelta(ship_wx, cam_x), ship_y - 1,
                      12, 8, COL_YELLOW);
            wait_fire_limit(30, 0);
            sound_off();
            if (lives <= 0)
                return;
            clear_projectiles();
            reset_ship();
            invuln = 90;
            recount();
            draw_scene();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        delta = wdelta(cam_x, cam_before);
        erase_entities(cam_before);
        if (delta != 0) {
            int n = delta > 0 ? delta : -delta, k;
            if (n > 16) {
                draw_scene();
            } else {
                for (k = 0; k < n; k++)
                    scroll_terrain(delta > 0 ? 1 : -1);
                for (k = 0; k < n; k++)
                    if (delta > 0)
                        draw_bg_col(127 - k, cam_x + 127 - k);
                    else
                        draw_bg_col(k, cam_x + k);
            }
        }
        draw_entities();
        draw_radar();
        if (score != hud_score) {
            hud_score = score;
            draw_hud();
        }
        sfx_tick(dt);
        frame_wait();
    }
}
struct tline { unsigned char y, scale, color; const char *s; };
static void draw_lines(const struct tline *t, int n)
{
    int i;
    for (i = 0; i < n; i++, t++)
        draw_text_c(t->y, t->s, t->color, t->scale);
}
static const struct tline title_lines[] = {
    {42,2,COL_RED,"SPACEMASTER"}, {40,2,COL_YELLOW,"SPACEMASTER"},
    {56,3,COL_RED,"X-7"}, {54,3,COL_YELLOW,"X-7"},
    {80,1,COL_YELLOW,"DESTRUA O NUCLEO"},
    {122,1,COL_GREEN,"O P VOA  Q A SOBE DESCE"},
    {130,1,COL_GREEN,"M LASER  B BOMBA"},
    {138,1,COL_YELLOW,"MARCELO COELHO SILVA"}
};
static void draw_title(void)
{
    score = 0;
    lives = 3;
    phase = 1;
    energy = 300;
    reset_ship();
    ship_y = 96;
    invuln = 0;
    setup_phase();
    enemy_wx[0] = (cam_x + 96) & 1023;
    enemy_y[0] = 108;
    enemy_state[0] = EN_FIGHTER;
    enemy_dir[0] = -1;
    enemy_wx[1] = (cam_x + 76) & 1023;
    enemy_y[1] = 124;
    enemy_state[1] = EN_MISSILE;
    recount();
    draw_scene();
    draw_entities();
    draw_radar();
    draw_lines(title_lines, 5);
    rect_fast(0, 118, 128, 36, COL_BLUE);
    rect_fast(0, 118, 128, 1, COL_GREEN);
    draw_lines(title_lines + 5, 3);
    if (hi_score > 0) {
        draw_text(34, 146, "RECORDE", COL_GREEN, 1);
        draw_num(64, 146, hi_score, 5, COL_YELLOW);
    }
}

static void wait_fire_limit(int frames, int blink)
{
    static int input, prev, i;
    prev = 0xFFFF;
    for (i = 0; frames <= 0 || i < frames; i++) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE) &&
            (frames <= 0 || i > 8))
            return;
        prev = input;
        if (frames > 0)
            sfx_tick(1);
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
static void wait_fire(int blink)
{
    wait_fire_limit(0, blink);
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

static const struct tline over_lines[] = {
    {64,2,COL_RED,"FIM DE JOGO"}, {62,2,COL_YELLOW,"FIM DE JOGO"},
    {126,1,COL_GREEN,"FOGO VOLTA"}
};
static void game_over_screen(void)
{
    static int i, yy;
    static const char *labels[3] = {"PONTOS", "FASE", "RECORDE"};
    unsigned int vals[3];
    game_state = 2;
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_lines(over_lines, 2);
    vals[0] = score;
    vals[1] = (unsigned int)phase;
    vals[2] = hi_score;
    yy = 86;
    for (i = 0; i < 3; i++, yy += 10) {
        draw_text(30, yy, labels[i], COL_GREEN, 1);
        draw_num(58, yy, vals[i], i == 1 ? 2 : 5, COL_YELLOW);
    }
    if (score >= hi_score && score > 0)
        draw_text_c(118, "NOVO RECORDE!", COL_RED, 1);
    draw_lines(over_lines + 2, 1);
    wait_fire(0);
}


/* modo de jogo: pagina de variaveis em valores seguros */

static void gaming_mode_init(void)
{
    static const unsigned char tab[] = {
        0x04,1, 0x05,1, 0x06,0, 0x20,0xC9, 0x23,0, 0x24,0,
        0x30,0xC9, 0x39,0, 0x42,0, 0x4B,0, 0x5E,0
    };
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    int i;
    memset((void *)page, 0xFF, 256);
    for (i = 0; i < 22; i += 2)
        page[tab[i]] = tab[i + 1];
    *(volatile unsigned int *)0x0109 = 0x010B;  /* MC_RCRDPT */
    memset((void *)(page + 0x0B), 0, 16);       /* MC_RECORD */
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

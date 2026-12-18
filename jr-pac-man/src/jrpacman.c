/*
 * JR. PAC-MAN MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do Jr.: labirinto MAIOR que a
 * tela com rolagem horizontal seguindo o Jr. (a marca do jogo),
 * SEM tunel de fuga, pastilhas e energizantes, 4 fantasmas com
 * personalidades distintas que alternam perseguicao e dispersao,
 * fantasmas azuis comestiveis em cadeia e o brinquedo bonus que
 * passeia pelo labirinto transformando as pastilhas por onde
 * passa em pastilhas maiores (mais pontos). 2 labirintos
 * alternando por fase, vidas e vida extra por pontos.
 * Nenhum codigo, grafico ou som do cartucho original foi copiado;
 * labirintos, desenhos e sons sao originais, feitos para o
 * hardware do MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall/Ms. Pac-Man MC-1000): modo de jogo do MC-1000 (fita
 * -subtype=gaming/TLOAD, pagina 0x0100-0x01FF reinicializada,
 * placar espelhado, IRQ da ROM nao encadeada), MC6847 em CG6
 * (128x192, 4 cores, VRAM 0x8000, porta 0x80=0x98, CSS=0:
 * verde/amarelo/azul/vermelho - a cor e informacao: Jr. amarelo,
 * fantasma azul comestivel, brinquedo vermelho; o RG6/HGR de
 * 256x192 em 2 cores mostraria mais labirinto, mas perderia o
 * estado azul, e a rolagem ja resolve a largura), desenho
 * incremental (a faixa do labirinto rola 4 pixels em assembly e
 * so a casa que entra e redesenhada; entidades apagadas
 * repintando as casas sob o sprite), matriz direta pelo AY-3-8910
 * com reg7 reescrito a cada varredura, modo de entrada escolhido
 * por quem comeca (fogo=joystick, M/espaco=teclado; Q e o mesmo
 * ponto eletrico do baixo do joystick 1), IRQ propria de 368 Hz
 * so contando ticks e movimento compensado por dt.
 *
 * Controles: direcoes movem o Jr. (a direcao desejada fica
 * guardada e e aplicada na proxima esquina, como no classico).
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

#define MAZE_W 28
#define MAZE_H 20
#define MAZE_Y 16               /* topo do labirinto na tela */
#define EXIT_TY 7               /* linha acima da porta */
#define DOOR_TX 13              /* porta da casa: casas 13,14 da linha 8 */
#define HOUSE_TY 9

/* direcoes: 0 direita, 1 baixo, 2 esquerda, 3 cima (oposta = ^2) */
#define DIR_R 0
#define DIR_D 1
#define DIR_L 2
#define DIR_U 3
static const signed char dir_dx[4] = { 1, 0, -1, 0 };
static const signed char dir_dy[4] = { 0, 1, 0, -1 };

/* casas do labirinto */
#define T_EMPTY 0
#define T_WALL  1
#define T_DOT   2
#define T_ENERG 3
#define T_DOOR  4
#define T_HOUSE 5
#define T_BIG   6               /* pastilha maior (brinquedo) */

/* estados dos fantasmas */
#define G_HOUSE 0
#define G_EXIT  1
#define G_ACTIVE 2
#define G_EYES  3
#define G_ENTER 4

static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* rect_fast em assembly, reaproveitado do Freeway v2 */
#asm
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
struct glyph { char ch; unsigned int bits; };
static const struct glyph font[] = {
    {' ',0x0000},{'0',0x7B6F},{'1',0x2C97},{'2',0x73E7},{'3',0x72CF},
    {'4',0x5BC9},{'5',0x79CF},{'6',0x79EF},{'7',0x7292},{'8',0x7BEF},
    {'9',0x7BCF},{'A',0x2BED},{'B',0x6BAE},{'C',0x3923},{'D',0x6B6E},
    {'E',0x79A7},{'F',0x79A4},{'G',0x396B},{'H',0x5BED},{'I',0x7497},
    {'J',0x726A},{'L',0x4927},{'M',0x5FED},{'N',0x5FFD},{'O',0x2B6A},
    {'P',0x6BA4},{'Q',0x2B73},{'R',0x6BAD},{'S',0x388E},{'T',0x7492},
    {'U',0x5B6F},{'V',0x5B6A},{'Y',0x5A92},{'Z',0x72A7},{'-',0x01C0},
    {'!',0x2482},{':',0x0410},{'/',0x12A4},{0,0}
};

static const unsigned char pix_mask[4] = { 0xC0, 0x30, 0x0C, 0x03 };
static void plot_fast(int x, int y, unsigned char c)
{
    unsigned char *p;
    int sh;
    if ((unsigned int)x > 127 || (unsigned int)y > 191)
        return;
    p = (unsigned char *)(0x8000 + (y << 5) + (x >> 2));
    sh = 6 - ((x & 3) << 1);
    *p = (unsigned char)((*p & ~pix_mask[x & 3]) | (c << sh));
}

static void draw_text(int x, int y, const char *s, unsigned char c, int scale)
{
    int r, col;
    const struct glyph *g;
    unsigned int bits;
    for (; *s; s++) {
        g = font;
        while (g->ch && g->ch != *s) g++;
        bits = g->bits;
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++, bits <<= 1)
                if (bits & 0x4000) {
                    if (scale == 1)
                        plot_fast(x + col, y + r, c);
                    else
                        rect_fast(x + col * scale, y + r * scale,
                             scale, scale, c);
                }
        x += 4 * scale;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    int n = 0;
    while (s[n]) n++;
    draw_text((128 - (n * 4 * scale - scale)) >> 1, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits, unsigned char c)
{
    static const unsigned int pow10[6] = { 1, 10, 100, 1000, 10000, 0 };
    char buf[7];
    int i, d;
    for (i = 0; i < digits; i++) {
        int e = digits - 1 - i;
        unsigned int p = e > 4 ? 0 : pow10[e];
        d = 0;
        while (p && value >= p) {
            value -= p;
            d++;
        }
        buf[i] = (char)('0' + d);
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

/* ---------------- sprites originais 8x8 (mascara+dados) ------- */
static const unsigned char spr_jr_r[] = { 0x03, 0x02, 0xC0, 0x80, 0x3F, 0x3F, 0xC0, 0xC0, 0x0F, 0x05, 0xF0, 0x50, 0x3F, 0x15, 0xC0, 0x40, 0xFF, 0x55, 0xC0, 0x40, 0xFF, 0x55, 0xF0, 0x50, 0x3F, 0x15, 0xC0, 0x40, 0x0F, 0x05, 0xF0, 0x50 };
static const unsigned char spr_jr_u[] = { 0x03, 0x02, 0xC0, 0x80, 0x3F, 0x3F, 0xC0, 0xC0, 0x0C, 0x04, 0x30, 0x10, 0x30, 0x10, 0x0C, 0x04, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0x3F, 0x15, 0xFC, 0x54, 0x0F, 0x05, 0xF0, 0x50 };
static const unsigned char spr_jr_d[] = { 0x03, 0x02, 0xC0, 0x80, 0x3F, 0x3F, 0xC0, 0xC0, 0x0F, 0x05, 0xF0, 0x50, 0x3F, 0x15, 0xFC, 0x54, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0x30, 0x10, 0x0C, 0x04, 0x0C, 0x04, 0x30, 0x10 };
static const unsigned char spr_jr_c[] = { 0x03, 0x02, 0xC0, 0x80, 0x3F, 0x3F, 0xC0, 0xC0, 0x0F, 0x05, 0xF0, 0x50, 0x3F, 0x15, 0xFC, 0x54, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0x3F, 0x15, 0xFC, 0x54, 0x0F, 0x05, 0xF0, 0x50 };
static const unsigned char spr_ghost0[] = { 0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0xFF,0xFF,0xFF,0xFF,0xFF,0xD7,0xFF,0xD7,0xFF,0xDB,0xFF,0xDB,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xCF,0xCF,0x3C,0x3C }; /* 8x8 wb=2 */
static const unsigned char spr_ghost1[] = { 0x0F,0x0F,0xFC,0xF4,0x3F,0x3F,0xFF,0xF5,0xFF,0xFF,0xFF,0xFF,0xFF,0xD7,0xFF,0xD7,0xFF,0xDB,0xFF,0xDB,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xCF,0xCF,0x3C,0x3C }; /* 8x8 wb=2 */
static const unsigned char spr_ghost2[] = { 0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0xFF,0xFF,0xFF,0xFF,0xFF,0xEA,0xFF,0xAB,0xFF,0xDB,0xFF,0xDB,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xCF,0xCF,0x3C,0x3C }; /* 8x8 wb=2 */
static const unsigned char spr_ghost3[] = { 0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0xFF,0xFF,0xFF,0xFF,0xFF,0xD7,0xFF,0xD7,0xFF,0xDB,0xFF,0xDB,0xFF,0xFD,0xFF,0x7F,0xFF,0xFF,0xFF,0xFF,0xCF,0xCF,0x3C,0x3C }; /* 8x8 wb=2 */
static const unsigned char spr_ghost_fright[] = { 0x0F,0x0A,0xF0,0xA0,0x3F,0x2A,0xFC,0xA8,0xFF,0xAA,0xFF,0xAA,0xFF,0x9A,0xFF,0xA6,0xFF,0xAA,0xFF,0xAA,0xFF,0x99,0xFF,0x66,0xFF,0xAA,0xFF,0xAA,0xCF,0x8A,0x3C,0x28 }; /* 8x8 wb=2 */
static const unsigned char spr_ghost_flash[] = { 0x0F,0x05,0xF0,0x50,0x3F,0x15,0xFC,0x54,0xFF,0x55,0xFF,0x55,0xFF,0x75,0xFF,0x5D,0xFF,0x55,0xFF,0x55,0xFF,0x77,0xFF,0xDD,0xFF,0x55,0xFF,0x55,0xCF,0x45,0x3C,0x14 }; /* 8x8 wb=2 */
static const unsigned char spr_ghost_eyes[] = { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x3C,0x14,0x3C,0x14,0x3C,0x18,0x3C,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; /* 8x8 wb=2 */
static const unsigned char spr_toy0[] = { 0x0F, 0x0F, 0xF0, 0xF0, 0x3F, 0x3D, 0xFC, 0x7C, 0xFF, 0xFD, 0xFF, 0x7F, 0xFF, 0xFD, 0xFF, 0x7F, 0x3F, 0x3D, 0xFC, 0x7C, 0x0F, 0x0F, 0xF0, 0xF0, 0x03, 0x01, 0xC0, 0x40, 0x0C, 0x04, 0x30, 0x10 }; /* balao */
static const unsigned char spr_toy1[] = { 0x0F, 0x0A, 0xF0, 0xA0, 0x3F, 0x29, 0xFC, 0x68, 0xFF, 0xA5, 0xFF, 0x5A, 0xFF, 0x95, 0xFF, 0x56, 0xFF, 0xA5, 0xFF, 0x5A, 0x3F, 0x29, 0xFC, 0x68, 0x0F, 0x0A, 0xF0, 0xA0, 0x00, 0x00, 0x00, 0x00 }; /* bola */
static const unsigned char *const spr_jr_dir[4] = {
    spr_jr_r, spr_jr_d, spr_jr_r, spr_jr_u  /* esquerda = espelho */
};
static const unsigned char *const spr_ghost[4] = {
    spr_ghost0, spr_ghost1, spr_ghost2, spr_ghost3
};
static const unsigned char *const spr_toy[2] = {
    spr_toy0, spr_toy1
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

/* rola a faixa do labirinto 4 pixels (1 byte); dir>0 camera
 * avanca (imagem anda para a esquerda). LDIR/LDDR por linha.
 * A coluna que entra nasce verde; o C redesenha nela a casa
 * do labirinto que aparece. */
static void scroll_band(int dir);
#asm
_scroll_band:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)
    pop ix
    or a
    ret z
    jp m,sb_right
    ld hl,$8000+16*32
    ld a,160
sb_l_row:
    push af
    push hl
    ld d,h
    ld e,l
    inc hl
    ld bc,31
    ldir
    xor a
    ld (de),a
    pop hl
    ld de,32
    add hl,de
    pop af
    dec a
    jr nz,sb_l_row
    ret
sb_right:
    ld hl,$8000+16*32+30
    ld a,160
sb_r_row:
    push af
    push hl
    ld d,h
    ld e,l
    inc de
    ld bc,31
    lddr
    xor a
    ld (de),a
    pop hl
    ld de,32
    add hl,de
    pop af
    dec a
    jr nz,sb_r_row
    ret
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
static unsigned char input_fire_joy, input_fire_key;

static int read_input(void)
{
    unsigned char y1 = scan_line(0xFD);
    int input = ((y1 & 0x10) >> 4) | ((y1 & 0x08) >> 2) |
                ((y1 & 0x01) << 2) | ((y1 & 0x02) << 2);
    if (y1 & 0x04)                      /* Q = desce do joystick */
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    input_fire_joy = (y1 & 0x20) != 0;  /* fogo ou 9 */
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;   /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;  /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||
                     (scan_line(0xEF) & 0x08);        /* M, espaco */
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
    next_frame += 12;                   /* ~30 fps */
    if ((int)(ticks - next_frame) > 12)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0)
        ;
}

/* ---------------- som (AY-3-8910, sons originais) --------------
 * Canal A: efeitos. Canal B: sirene de fundo (mais aguda com
 * fantasmas azuis). Ruido no canal C: morte. Mixer 0x5C: IOA saida
 * (bit6=1), IOB entrada (bit7=0), tons A/B ligados, tom C
 * desligado, ruido so no C. A varredura da matriz reescreve este
 * mesmo valor no reg7. */

static signed char sfx_frames;
static unsigned char sfx_kind; /*1 waka 2 energizante 3 fantasma 4 brinquedo
                        5 morte 6 vida extra 7 pronto/fase*/
static unsigned char waka_alt;

static void ay_tone(int chan, int period, int vol)
{
    z80_outp(0x20, chan << 1);
    z80_outp(0x60, period & 0xFF);
    z80_outp(0x20, (chan << 1) + 1);
    z80_outp(0x60, (period >> 8) & 0x0F);
    z80_outp(0x20, 8 + chan);
    z80_outp(0x60, vol);
}

static void ay_noise(int period, int vol)
{
    z80_outp(0x20, 6);
    z80_outp(0x60, period & 0x1F);
    z80_outp(0x20, 10);
    z80_outp(0x60, vol);
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_tone(1, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void ay_init(void)
{
    z80_outp(0x20, 7);
    z80_outp(0x60, AY_MIXER);
    sound_off();
    ay_tone(2, 0, 0);
}

static const unsigned char sfx_len[9] = {
    0, 5, 24, 20, 48, 56, 48, 48, 48
};
static void sfx_start(int kind)
{
    if (kind == 1 && sfx_frames > 6)
        return;                         /* waka nao corta efeito maior */
    sfx_kind = kind;
    sfx_frames = sfx_len[kind];
}

static const unsigned char jingle_notes[9] = {
    191, 143, 127, 191, 143, 107, 127, 95, 191
};

static void sfx_tick(int dt)
{
    int f, period;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    f = sfx_frames;
    if (f <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    if (sfx_kind == 5 && f <= 14) {     /* morte: ruido no fim */
        ay_tone(0, 0, 0);
        ay_noise(10, 10);
        return;
    }
    if (sfx_kind >= 4 && sfx_kind != 5) /* brinquedo/vida/pronto/fase */
        period = jingle_notes[((48 - f) >> 3) & 7];
    else if (sfx_kind == 1)             /* waka: alterna dois tons */
        period = waka_alt ? 150 + f * 22 : 260 - f * 22;
    else if (sfx_kind == 5)             /* morte: desce */
        period = 644 - f * 9;
    else                                /* energizante/fantasma: sobe */
        period = 80 + f * (sfx_kind == 2 ? 10 : 17);
    ay_tone(0, period, sfx_kind == 1 ? 9 : 11);
}

/* ---------------- estado exposto (smoke test le pelo .map) ----- */
unsigned int score;
int lives;
int level;
int maze_no;
int dots_left;
int dots_eaten;
int jr_x, jr_y, jr_dir;
int ghost_x[4], ghost_y[4], ghost_state[4];
int ghost_mode;                 /* 0 dispersao 1 perseguicao 2 azul */
int wave_mode;                  /* 0 dispersao 1 perseguicao */
int fright_timer;
int chain_count;
int ghosts_eaten;
int toy_active, toy_x, toy_y, toy_eaten;
int deaths;
int cam_x;                      /* camera: pixel do mundo na esquerda */
int scroll_count;               /* pixels rolados (smoke test) */
int big_dots_made, big_dots_eaten;
int extra_lives;

static unsigned int hi_score;
static unsigned char grid[MAZE_W * MAZE_H / 2]; /* 2 casas/byte */
static unsigned char tile_get(int i)
{
    return (i & 1) ? (grid[i >> 1] & 0x0F) : (grid[i >> 1] >> 4);
}
static void tile_set(int i, unsigned char t)
{
    if (i & 1)
        grid[i >> 1] = (grid[i >> 1] & 0xF0) | t;
    else
        grid[i >> 1] = (grid[i >> 1] & 0x0F) | (t << 4);
}
static unsigned char wall_col;
static unsigned char jr_want, jr_acc;
static unsigned char jr_dx, jr_dy;
static unsigned char ghost_dir[4], ghost_acc[4], ghost_timer[4];
static unsigned char ghost_dx[4], ghost_dy[4];
static unsigned char toy_dir, toy_acc, toy_target_x,
           toy_target_y, toy_spawned;
static int toy_timer, toy_wait;
static unsigned char toy_dx, toy_dy;
static unsigned char wave_idx;
static int wave_timer;
static unsigned char frame_no;
static unsigned char hud_dirty, energ_flash, energ_timer;
static signed char freeze_timer;
static unsigned int rng_state;

static unsigned int rng_next(void)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    rng_state ^= rng_state << 8;
    return rng_state;
}

static unsigned char cap100(unsigned int v)
{
    unsigned int n = 0;
    while (v >= 100) {
        v -= 100;
        n++;
    }
    return (unsigned char)(n > 255 ? 255 : n);
}

static void mirror_score(void)
{
    unsigned char a = cap100(score);
    *(volatile unsigned char *)0x0123 = a;
    *(volatile unsigned char *)0x0124 =
        score >= hi_score ? a : cap100(hi_score);
}

static void add_score(unsigned int pts)
{
    unsigned int before = score;
    score += pts;
    if (before < 10000U && score >= 10000U) {
        lives++;
        extra_lives++;
        hud_dirty = 2;
        sfx_start(6);
    }
    if (!hud_dirty)
        hud_dirty = 1;
    mirror_score();
}

/* ---------------- labirintos originais 28x20 -------------------
 * Maiores que a tela (16 casas visiveis): a camera rola na
 * horizontal seguindo o Jr. Sem tunel de fuga: as bordas sao
 * parede. Paredes em bitmap (1 bit por casa, 4 bytes por linha,
 * 80 bytes por labirinto); pastilhas ocupam todo corredor,
 * energizantes em (1,3),(26,3),(1,16),(26,16), casa e porta em
 * posicao fixa - ver load_maze. Sem becos sem saida. */
static const unsigned char maze_walls[2][80] = {
    { 0xFF, 0xFF, 0xFF, 0xF0, 0x81, 0xC0, 0x38, 0x10, 0xBD, 0xD9, 0xBB, 0xD0, 0xBD, 0xD9, 0xBB, 0xD0, 0x81, 0xD9, 0xB8, 0x10, 0xBF, 0xD9, 0xBF, 0xD0, 0xBF, 0xD9, 0xBF, 0xD0, 0x81, 0xD9, 0xB8, 0x10, 0xBD, 0xD9, 0xBB, 0xD0, 0x80, 0x10, 0x80, 0x10, 0xBD, 0xDF, 0xBB, 0xD0, 0xBD, 0xC0, 0x3B, 0xD0, 0xBC, 0x19, 0x83, 0xD0, 0xBF, 0xF9, 0xFF, 0xD0, 0xBF, 0xF9, 0xFF, 0xD0, 0x81, 0xC0, 0x38, 0x10, 0xBD, 0xD9, 0xBB, 0xD0, 0xBD, 0xD9, 0xBB, 0xD0, 0x80, 0x00, 0x00, 0x10, 0xFF, 0xFF, 0xFF, 0xF0 },
    { 0xFF, 0xFF, 0xFF, 0xF0, 0x83, 0x80, 0x1C, 0x10, 0xBB, 0xB9, 0xDD, 0xD0, 0xBB, 0xB9, 0xDD, 0xD0, 0xBB, 0xB9, 0xDD, 0xD0, 0x83, 0xB9, 0xDC, 0x10, 0xBF, 0xB9, 0xDF, 0xD0, 0x83, 0xB9, 0xDC, 0x10, 0xBB, 0x99, 0x9D, 0xD0, 0x80, 0x10, 0x80, 0x10, 0xBB, 0x9F, 0x9D, 0xD0, 0xBB, 0x80, 0x1D, 0xD0, 0xB8, 0x39, 0xC1, 0xD0, 0xBF, 0xF9, 0xFF, 0xD0, 0x83, 0x80, 0x1C, 0x10, 0xBB, 0xB9, 0xDD, 0xD0, 0xBB, 0xB9, 0xDD, 0xD0, 0xBB, 0xB9, 0xDD, 0xD0, 0x80, 0x00, 0x00, 0x10, 0xFF, 0xFF, 0xFF, 0xF0 }
};

static int passable_i(int i)
{
    unsigned char t = tile_get(i);
    return t != T_WALL && t != T_DOOR && t != T_HOUSE;
}

static void load_maze(int no)
{
    int tx, ty, i = 0;
    const unsigned char *w = maze_walls[no];
    maze_no = no;
    wall_col = no ? COL_BLUE : COL_RED;
    dots_left = 0;
    for (ty = 0; ty < MAZE_H; ty++) {
        unsigned char wb = 0;
        for (tx = 0; tx < MAZE_W; tx++, i++) {
            unsigned char t;
            if ((tx & 7) == 0)
                wb = *w++;
            t = (wb & 0x80) ? T_WALL : T_DOT;
            if (t == T_DOT)
                dots_left++;
            if (i & 1)
                grid[i >> 1] = (grid[i >> 1] & 0xF0) | t;
            else
                grid[i >> 1] = t << 4;
            wb <<= 1;
        }
    }
    /* casa, porta, energizantes e partida (posicoes fixas) */
    {
        static const unsigned char fix[][2] = {
            {12,9},{13,9},{14,9},{15,9},{13,8},{14,8},
            {1,3},{26,3},{1,16},{26,16},{13,18}
        };
        static const unsigned char fix_t[] = {
            T_HOUSE,T_HOUSE,T_HOUSE,T_HOUSE,T_DOOR,T_DOOR,
            T_ENERG,T_ENERG,T_ENERG,T_ENERG,T_EMPTY
        };
        for (tx = 0; tx < 11; tx++)
            tile_set((fix[tx][1] << 5) - (fix[tx][1] << 2) + fix[tx][0],
                     fix_t[tx]);
    }
    dots_left -= 5;                     /* casa (4) + partida (1) */
    dots_eaten = 0;
    toy_spawned = 0;
    toy_wait = 0;
}

/* ---------------- desenho do labirinto (incremental) ----------- */

/* padrao de uma linha (8 pixels, 2 bpp) da casa (tx,ty) */
static const unsigned char wall_bl[4] = { 0, 0x15, 0x2A, 0x3F };
static const unsigned char wall_br[4] = { 0, 0x54, 0xA8, 0xFC };
static const unsigned char wall_ball[4] = { 0, 0x55, 0xAA, 0xFF };

/* linhas das casas que nao sao parede: pastilha, energizante,
 * porta, casa (vazia) e pastilha maior */
static const unsigned int dot_pat[5][8] = {
    {0,0,0,0x0140,0x0140,0,0,0},
    {0,0,0x0550,0x0550,0x0550,0x0550,0,0},
    {0,0,0,0x5555,0x5555,0,0,0},
    {0,0,0,0,0,0,0,0},
    {0,0,0x0550,0x0770,0x0770,0x0550,0,0}
};

/* desenha a casa na tela; cam_x e multiplo de 4, logo a casa
 * cai alinhada em byte na VRAM. Em assembly: e a rotina mais
 * chamada do quadro (apagar entidades + coluna que entra). */
static void draw_tile(int tx, int ty);
#asm
_draw_tile:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; ty
    cp 20
    jp nc,dt_ret
    ld (dt_ty),a
    ld a,(ix+6)         ; tx
    cp 28
    jp nc,dt_ret
    ld (dt_tx),a
    pop ix
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl           ; tx*8
    ld de,(_cam_x)
    or a
    sbc hl,de           ; sx
    ld (dt_sx),hl
    ld de,7
    add hl,de
    bit 7,h
    ret nz              ; sx < -7
    ld hl,(dt_sx)
    ld de,128
    or a
    sbc hl,de
    ret nc              ; sx >= 128
    ld hl,(dt_sx)
    sra h
    rr l
    sra h
    rr l
    ld a,l
    ld (dt_col),a       ; col = sx/4
    ld a,(dt_ty)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    ld (dt_tmp),hl      ; ty*4
    add hl,hl
    add hl,hl
    add hl,hl           ; ty*32
    ld de,(dt_tmp)
    or a
    sbc hl,de           ; ty*28
    ld a,(dt_tx)
    ld e,a
    ld d,0
    add hl,de
    ld (dt_i),hl
    call dt_get
    ld (dt_t),a
    xor a
    ld (dt_top0),a
    ld (dt_top1),a
    ld (dt_bot0),a
    ld (dt_bot1),a
    ld hl,0
    ld (dt_src),hl
    ld a,(dt_t)
    cp 1
    jp nz,dt_notwall
    ld a,(_wall_col)
    ld e,a
    ld d,0
    ld hl,_wall_bl
    add hl,de
    ld a,(hl)
    ld (dt_bl),a
    ld (dt_mid0),a
    ld hl,_wall_br
    add hl,de
    ld a,(hl)
    ld (dt_br),a
    ld (dt_mid1),a
    ld hl,_wall_ball
    add hl,de
    ld a,(hl)
    ld (dt_ball),a
    ld a,(dt_tx)
    or a
    jp z,dt_mid_r
    ld hl,(dt_i)
    dec hl
    call dt_get
    cp 1
    jp nz,dt_mid_r
    ld a,(dt_ball)
    ld (dt_mid0),a
dt_mid_r:
    ld a,(dt_tx)
    cp 27
    jp z,dt_top_chk
    ld hl,(dt_i)
    inc hl
    call dt_get
    cp 1
    jp nz,dt_top_chk
    ld a,(dt_ball)
    ld (dt_mid1),a
dt_top_chk:
    ld a,(dt_ty)
    or a
    jp z,dt_bot_chk
    ld hl,(dt_i)
    ld de,28
    or a
    sbc hl,de
    call dt_get
    cp 1
    jp nz,dt_bot_chk
    ld a,(dt_bl)
    ld (dt_top0),a
    ld a,(dt_br)
    ld (dt_top1),a
dt_bot_chk:
    ld a,(dt_ty)
    cp 19
    jp z,dt_setup_p
    ld hl,(dt_i)
    ld de,28
    add hl,de
    call dt_get
    cp 1
    jp nz,dt_setup_p
    ld a,(dt_bl)
    ld (dt_bot0),a
    ld a,(dt_br)
    ld (dt_bot1),a
    jr dt_setup_p
dt_notwall:
    ld a,(dt_t)
    cp 2
    jp c,dt_setup_p     ; vazia: padrao zero
    cp 3
    jr nz,dt_src_set
    ld a,(_energ_flash)
    or a
    jp z,dt_setup_p     ; energizante apagado no pisca
dt_src_set:
    ld a,(dt_t)
    sub 2
    add a,a
    add a,a
    add a,a
    add a,a             ; (t-2)*16
    ld e,a
    ld d,0
    ld hl,_dot_pat
    add hl,de
    ld (dt_src),hl
dt_setup_p:
    ld a,(dt_ty)
    add a,$82
    ld h,a
    ld l,0
    ld a,(dt_col)
    ld e,a
    ld d,0
    bit 7,a
    jr z,dt_p_ok
    dec d
dt_p_ok:
    add hl,de
    ld (dt_p),hl
    ld a,8
    ld (dt_r),a
    xor a
    ld (dt_row),a
dt_loop:
    ld a,(dt_t)
    cp 1
    jr z,dt_wall_pat
    ld hl,(dt_src)
    ld a,h
    or l
    jr z,dt_zero_pat
    ld e,(hl)
    inc hl
    ld d,(hl)
    inc hl
    ld (dt_src),hl
    jr dt_write
dt_zero_pat:
    ld de,0
    jr dt_write
dt_wall_pat:
    ld a,(dt_row)
    or a
    jr z,dt_top_pat
    cp 7
    jr z,dt_bot_pat
    ld a,(dt_mid0)
    ld d,a
    ld a,(dt_mid1)
    ld e,a
    jr dt_write
dt_top_pat:
    ld a,(dt_top0)
    ld d,a
    ld a,(dt_top1)
    ld e,a
    jr dt_write
dt_bot_pat:
    ld a,(dt_bot0)
    ld d,a
    ld a,(dt_bot1)
    ld e,a
dt_write:
    ld hl,(dt_p)
    ld a,(dt_col)
    bit 7,a
    jr nz,dt_write1
    ld (hl),d
dt_write1:
    ld a,(dt_col)
    cp 31
    jr z,dt_next
    inc hl
    ld (hl),e
dt_next:
    ld hl,(dt_p)
    ld de,32
    add hl,de
    ld (dt_p),hl
    ld a,(dt_row)
    inc a
    ld (dt_row),a
    ld a,(dt_r)
    dec a
    ld (dt_r),a
    jr nz,dt_loop
    ret
dt_ret:
    pop ix
    ret
dt_get:                 ; HL = indice -> A = casa; destroi BC,DE,HL
    ld a,l
    and 1
    ld c,a
    srl h
    rr l
    ld de,_grid
    add hl,de
    ld a,(hl)
    bit 0,c
    jr nz,dt_get_lo
    srl a
    srl a
    srl a
    srl a
    ret
dt_get_lo:
    and $0F
    ret
dt_tx: db 0
dt_ty: db 0
dt_col: db 0
dt_t: db 0
dt_row: db 0
dt_r: db 0
dt_bl: db 0
dt_br: db 0
dt_ball: db 0
dt_mid0: db 0
dt_mid1: db 0
dt_top0: db 0
dt_top1: db 0
dt_bot0: db 0
dt_bot1: db 0
dt_sx: dw 0
dt_tmp: dw 0
dt_i: dw 0
dt_src: dw 0
dt_p: dw 0
#endasm

/* camera segue o Jr. (centrado, presa as bordas), em passos de
 * 4 pixels: rola a faixa e redesenha so a casa que entra */
static void draw_entering(int tx)
{
    int ty, i = tx;
    for (ty = 0; ty < MAZE_H; ty++, i += MAZE_W) {
        unsigned char t = tile_get(i);
        if (t != T_EMPTY && t != T_HOUSE)
            draw_tile(tx, ty);
    }
}
static void update_camera(void)
{
    int want = (jr_x + 4 - 64) & ~3;
    if (want < 0) want = 0;
    if (want > MAZE_W * 8 - 128) want = MAZE_W * 8 - 128;
    while (cam_x < want) {
        scroll_band(1);
        cam_x += 4;
        scroll_count += 4;
        draw_entering((cam_x + 127) >> 3);
    }
    while (cam_x > want) {
        scroll_band(-1);
        cam_x -= 4;
        scroll_count += 4;
        draw_entering(cam_x >> 3);
    }
}

/* repinta as casas sob um sprite 8x8 em (px,py) do mundo */
static void restore_under(int px, int py)
{
    int tx = px >> 3, ty = py >> 3;
    draw_tile(tx, ty);
    if (px & 7)
        draw_tile(tx + 1, ty);
    if (py & 7) {
        draw_tile(tx, ty + 1);
        if (px & 7)
            draw_tile(tx + 1, ty + 1);
    }
}

static void label_num(int x, int y, const char *label,
                      unsigned int value, int digits)
{
    draw_text(x, y, label, COL_BLUE, 1);
    draw_num(x, y + 7, value, digits, COL_RED);
}

static void draw_hud_full(void)
{
    int i, fi = level - 1;
    rect_fast(0, 0, 128, MAZE_Y, COL_GREEN);
    label_num(2, 2, "PONTOS", score, 6);
    label_num(46, 2, "RECORDE", score > hi_score ? score : hi_score, 6);
    label_num(96, 2, "FASE", (unsigned int)level, 2);
    rect_fast(0, 176, 128, 16, COL_GREEN);
    for (i = 0; i < lives - 1 && i < 5; i++)
        blit_sprite(2 + i * 10, 180, 2, 8, spr_jr_r, 0);
    if (fi > 1) fi = 1;
    blit_sprite(112, 180, 2, 8, spr_toy[fi], 0);
    hud_dirty = 0;
}

static void draw_maze(void)
{
    int tx, ty, x0 = cam_x >> 3, x1 = (cam_x + 127) >> 3;
    for (ty = 0; ty < MAZE_H; ty++)
        for (tx = x0; tx <= x1; tx++)
            draw_tile(tx, ty);
    draw_hud_full();
}

static void draw_score(void)
{
    rect_fast(2, 9, 24, 5, COL_GREEN);
    draw_num(2, 9, score, 6, COL_RED);
    rect_fast(46, 9, 24, 5, COL_GREEN);
    draw_num(46, 9, score > hi_score ? score : hi_score, 6, COL_RED);
    hud_dirty = 0;
}

/* sprite 8x8 em coordenadas do mundo, com camera e recorte */
static void draw_sprite_m(int px, int py, const unsigned char *spr,
                          int mirror)
{
    int sx = px - cam_x, sy = MAZE_Y + py;
    if (sx < -7 || sx > 127)
        return;
    if (sx >= 0 && sx <= 120) {
        blit_sprite(sx, sy, 2, 8, spr, mirror);
    } else {
        int r, c;
        for (r = 0; r < 8; r++)
            for (c = 0; c < 8; c++) {
                int sc = mirror ? 7 - c : c;
                int byte_i = r * 4 + (sc >> 2) * 2;
                int sh = 6 - (sc & 3) * 2;
                if ((spr[byte_i] >> sh) & 3)
                    plot_fast(sx + c, sy + r,
                         (unsigned char)((spr[byte_i + 1] >> sh) & 3));
            }
    }
}


static void erase_entities(void)
{
    int i;
    restore_under(jr_dx, jr_dy);
    for (i = 0; i < 4; i++)
        restore_under(ghost_dx[i], ghost_dy[i]);
    restore_under(toy_dx, toy_dy);
}

static void draw_entities(void)
{
    int i;
    if (toy_active) {
        draw_sprite_m(toy_x, toy_y, spr_toy[level > 1], 0);
        toy_dx = toy_x; toy_dy = toy_y;
    }
    for (i = 3; i >= 0; i--) {
        const unsigned char *spr;
        if (ghost_state[i] == G_EYES || ghost_state[i] == G_ENTER)
            spr = spr_ghost_eyes;
        else if (ghost_state[i] == G_ACTIVE && fright_timer > 0)
            spr = (fright_timer < 60 && ((fright_timer >> 3) & 1))
                ? spr_ghost_flash : spr_ghost_fright;
        else
            spr = spr_ghost[i];
        draw_sprite_m(ghost_x[i], ghost_y[i], spr, 0);
        ghost_dx[i] = ghost_x[i]; ghost_dy[i] = ghost_y[i];
    }
    draw_sprite_m(jr_x, jr_y,
                  ((frame_no >> 2) & 1) ? spr_jr_c : spr_jr_dir[jr_dir],
                  jr_dir == DIR_L && !((frame_no >> 2) & 1));
    jr_dx = jr_x; jr_dy = jr_y;
}

/* ---------------- mecanica ------------------------------------- */

static const unsigned char fright_table[8] = {
    180, 150, 120, 90, 60, 30, 15, 0   /* quadros a 30 fps */
};
static const unsigned int toy_points[6] = {  /* brinquedo por fase */
    100, 200, 300, 500, 700, 1000
};
static const int wave_table[8] = {
    210, 600, 210, 600, 150, 600, 150, 0  /* 0 = perseguicao final */
};
static const signed char scatter_tx[4] = { 26, 1, 26, 1 };
static const signed char scatter_ty[4] = { 1, 1, 18, 18 };

static void reverse_ghosts(void)
{
    int i;
    for (i = 0; i < 4; i++)
        if (ghost_state[i] == G_ACTIVE)
            ghost_dir[i] ^= 2;
}

static signed char target_x, target_y;
static void ghost_target(int i)
{
    int px = jr_x >> 3, py = jr_y >> 3;
    int dx = dir_dx[jr_dir], dy = dir_dy[jr_dir];
    if (ghost_state[i] == G_EYES) {
        target_x = DOOR_TX;
        target_y = EXIT_TY;
    } else if (wave_mode == 0) {        /* dispersao: cada um ao canto */
        target_x = scatter_tx[i];
        target_y = scatter_ty[i];
    } else if (i == 0) {                /* perseguidor: o Jr. */
        target_x = px;
        target_y = py;
    } else if (i == 1) {                /* emboscador: 4 a frente */
        target_x = px + dx * 4;
        target_y = py + dy * 4;
    } else if (i == 2) {                /* flanqueador: vetor dobrado */
        target_x = (px + dx * 2) * 2 - (ghost_x[0] >> 3);
        target_y = (py + dy * 2) * 2 - (ghost_y[0] >> 3);
    } else {                            /* timido: perto, foge */
        int ax = (ghost_x[i] >> 3) - px;
        int ay = (ghost_y[i] >> 3) - py;
        if ((ax < 0 ? -ax : ax) + (ay < 0 ? -ay : ay) > 8) {
            target_x = px;
            target_y = py;
        } else {
            target_x = scatter_tx[i];
            target_y = scatter_ty[i];
        }
    }
}

/* escolhe direcao numa esquina: sem voltar atras (salvo beco),
 * menor distancia Manhattan a casa-alvo; azul = sorteio */
static int choose_dir(int tx, int ty, int cur_dir,
                      int gx, int gy, int random_pick)
{
    static const unsigned char order[4] = { DIR_U, DIR_L, DIR_D, DIR_R };
    static const signed char off[4] = { 1, MAZE_W, -1, -MAZE_W };
    unsigned char options[4];
    int i, best = -1, best_d = 0, n_opt = 0;
    int base = (ty << 5) - (ty << 2) + tx;
    for (i = 0; i < 4; i++) {
        int d = order[i];
        if (d == (cur_dir ^ 2) || !passable_i(base + off[d]))
            continue;
        options[n_opt++] = (unsigned char)d;
        if (!random_pick) {
            int dx = tx + dir_dx[d] - gx, dy = ty + dir_dy[d] - gy;
            int dist = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
            if (best < 0 || dist < best_d) {
                best = d;
                best_d = dist;
            }
        }
    }
    if (n_opt == 0)
        return cur_dir ^ 2;             /* beco: volta */
    if (random_pick) {
        int k = (rng_next() >> 8) & 3;
        return options[k < n_opt ? k : n_opt - 1];
    }
    return best;
}

static void spawn_toy(void)
{
    unsigned int r = rng_next();
    toy_active = 1;
    toy_timer = 600;                    /* passeia ~20 s */
    toy_acc = 0;
    toy_x = DOOR_TX * 8;                /* sai pela porta da casa */
    toy_y = EXIT_TY * 8;
    toy_dir = (r & 0x100) ? DIR_R : DIR_L;
    toy_target_x = 1 + (unsigned char)(((r >> 8) & 15) + ((r >> 4) & 8));
    toy_target_y = 1 + (unsigned char)((r >> 12) & 15);
    toy_spawned++;
}

static void eat_at_jr_tile(void)
{
    int tx = jr_x >> 3, ty = jr_y >> 3;
    unsigned char t;
    if ((jr_x & 7) || (jr_y & 7) ||
        tx < 0 || tx >= MAZE_W || ty < 0 || ty >= MAZE_H)
        return;
    {
        int i = (ty << 5) - (ty << 2) + tx;
        t = tile_get(i);
        if (t != T_DOT && t != T_BIG && t != T_ENERG)
            return;
        tile_set(i, T_EMPTY);
    }
    dots_left--;
    dots_eaten++;
    if (dots_eaten == 40 && !toy_active && !toy_spawned)
        spawn_toy();                    /* 1o brinquedo da fase */
    if (t == T_ENERG) {
        int fi = level > 8 ? 7 : level - 1;
        add_score(50);
        chain_count = 0;
        if (fright_table[fi] > 0) {
            fright_timer = fright_table[fi];
            ghost_mode = 2;
        }
        reverse_ghosts();
        sfx_start(2);
    } else {
        if (t == T_BIG)                 /* maior vale 50 */
            big_dots_eaten++;
        add_score(t == T_BIG ? 50 : 10);
        waka_alt ^= 1;
        sfx_start(1);
    }
}

static void move_jr(void)
{
    int sp = (fright_timer > 0) ? 17 : 16;
    jr_acc += sp;
    while (jr_acc >= 16) {
        jr_acc -= 16;
        if ((jr_x & 7) == 0 && (jr_y & 7) == 0) {
            int tx = jr_x >> 3, ty = jr_y >> 3;
            eat_at_jr_tile();
            {
                static const signed char off[4] =
                    { 1, MAZE_W, -1, -MAZE_W };
                int base = (ty << 5) - (ty << 2) + tx;
                if (passable_i(base + off[jr_want]))
                    jr_dir = jr_want;
                if (!passable_i(base + off[jr_dir]))
                    break;              /* parede: espera direcao */
            }
        }
        jr_x += dir_dx[jr_dir];
        jr_y += dir_dy[jr_dir];
    }
}

static void move_ghost(int i)
{
    int *gx = &ghost_x[i], *gy = &ghost_y[i], *st = &ghost_state[i];
    unsigned char *dir = &ghost_dir[i], *acc = &ghost_acc[i];
    int x = *gx, y = *gy, sp;
    if (*st == G_HOUSE) {
        if (ghost_timer[i] > 0)
            ghost_timer[i]--;
        else
            *st = G_EXIT;
        *gy = HOUSE_TY * 8 + ((((frame_no >> 3) + i) & 1) ? 2 : -2);
        return;
    }
    if (*st == G_EXIT || *st == G_ENTER) {
        int ty2 = (*st == G_EXIT) ? EXIT_TY * 8 : HOUSE_TY * 8;
        if (x != DOOR_TX * 8)
            x += (x < DOOR_TX * 8) ? 1 : -1;
        else if (y != ty2)
            y += (y < ty2) ? 1 : -1;
        *gx = x;
        *gy = y;
        if (x == DOOR_TX * 8 && y == ty2) {
            if (*st == G_EXIT) {
                *st = G_ACTIVE;
                *dir = (i & 1) ? DIR_R : DIR_L;
            } else {
                *st = G_EXIT;
            }
        }
        return;
    }
    if (*st == G_EYES)
        sp = 30;
    else if (fright_timer > 0)
        sp = 9;
    else {
        sp = 13 + level;
        if (sp > 17) sp = 17;
    }
    *acc += (unsigned char)sp;
    while (*acc >= 16) {
        *acc -= 16;
        if ((x & 7) == 0 && (y & 7) == 0) {
            int tx = x >> 3, ty = y >> 3;
            if (*st == G_EYES && ty == EXIT_TY &&
                (tx == DOOR_TX || tx == DOOR_TX + 1)) {
                *st = G_ENTER;
                *gx = x;
                *gy = y;
                return;
            }
            ghost_target(i);
            *dir = (unsigned char)choose_dir(tx, ty, *dir,
                target_x, target_y,
                *st == G_ACTIVE && fright_timer > 0);
        }
        x += dir_dx[*dir];
        y += dir_dy[*dir];
    }
    *gx = x;
    *gy = y;
}

static void move_toy(void)
{
    if (!toy_active)
        return;
    if (--toy_timer <= 0) {
        toy_active = 0;
        toy_wait = 750;                 /* proximo em ~25 s */
        return;
    }
    toy_acc += 10;
    while (toy_acc >= 16) {
        int tx, ty;
        toy_acc -= 16;
        if ((toy_x & 7) == 0 && (toy_y & 7) == 0) {
            tx = toy_x >> 3;
            ty = toy_y >> 3;
            if (tile_get((ty << 5) - (ty << 2) + tx) == T_DOT) {
                tile_set((ty << 5) - (ty << 2) + tx, T_BIG);
                big_dots_made++;
                draw_tile(tx, ty);      /* maior aparece na hora */
            }
            if (tx == toy_target_x && ty == toy_target_y) {
                toy_target_x = 1 + (unsigned char)
                    (((rng_next() >> 8) & 15) + ((rng_next() >> 4) & 8));
                toy_target_y = 1 + (unsigned char)
                    ((rng_next() >> 8) & 15);
            }
            toy_dir = (unsigned char)choose_dir(tx, ty,
                toy_dir, toy_target_x, toy_target_y, 0);
        }
        toy_x += dir_dx[toy_dir];
        toy_y += dir_dy[toy_dir];
    }
}

static int near_jr(int x, int y)
{
    int dx = x - jr_x, dy = y - jr_y;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    return dx < 6 && dy < 6;
}

/* um passo de jogo (1/30 s); devolve 0, 1 = morreu, 2 = fase limpa */
static int game_step(void)
{
    int i;
    /* ondas dispersao/perseguicao (pausam com fantasmas azuis) */
    if (fright_timer > 0) {
        fright_timer--;
        if (fright_timer == 0)
            ghost_mode = wave_mode;
    } else if (wave_table[wave_idx] > 0) {
        if (++wave_timer >= wave_table[wave_idx]) {
            wave_timer = 0;
            if (wave_idx < 7)
                wave_idx++;
            wave_mode = wave_idx & 1;
            ghost_mode = wave_mode;
            reverse_ghosts();
        }
    }
    move_jr();
    if (dots_left <= 0)
        return 2;
    if (!toy_active && toy_spawned && toy_wait > 0 &&
        --toy_wait == 0 && dots_left > 20)
        spawn_toy();
    for (i = 0; i < 4; i++)
        move_ghost(i);
    move_toy();
    /* brinquedo comido */
    if (toy_active && near_jr(toy_x, toy_y)) {
        int fi = level > 6 ? 5 : level - 1;
        toy_active = 0;
        toy_wait = 750;
        toy_eaten++;
        add_score(toy_points[fi]);
        sfx_start(4);
    }
    /* fantasmas */
    for (i = 0; i < 4; i++) {
        if (ghost_state[i] != G_ACTIVE)
            continue;
        if (!near_jr(ghost_x[i], ghost_y[i]))
            continue;
        if (fright_timer > 0) {
            unsigned int pts = 200U << chain_count;
            if (chain_count < 3)
                chain_count++;
            ghosts_eaten++;
            add_score(pts);
            ghost_state[i] = G_EYES;
            freeze_timer = 14;          /* pausa classica dos pontos */
            sfx_start(3);
        } else {
            return 1;
        }
    }
    return 0;
}

static void siren_tick(void)
{
    int base = fright_timer > 0 ? 200 : 300;
    ay_tone(1, base + ((frame_no >> 2) & 15) * 4, base == 300 ? 3 : 5);
}

static void reset_positions(void)
{
    static const unsigned char start_x[4] = { 13, 13, 12, 14 };
    int i, delay;
    jr_x = 13 * 8;
    jr_y = 18 * 8;
    jr_dir = DIR_L;
    jr_want = DIR_L;
    jr_acc = 0;
    cam_x = jr_x + 4 - 64;              /* camera centrada no Jr. */
    for (i = 0; i < 4; i++) {
        ghost_x[i] = start_x[i] * 8;
        ghost_y[i] = (i == 0 ? EXIT_TY : HOUSE_TY) * 8;
        ghost_dir[i] = i == 0 ? DIR_L : DIR_U;
        ghost_state[i] = i == 0 ? G_ACTIVE : G_HOUSE;
        ghost_acc[i] = 0;
        ghost_timer[i] = 0;
    }
    /* flanqueador e timido esperam na casa (menos a cada fase) */
    delay = 90 - ((level - 1) << 4) - ((level - 1) << 2);
    ghost_timer[2] = (unsigned char)(delay < 15 ? 15 : delay);
    delay = 210 - ((level - 1) << 5) - ((level - 1) << 3);
    ghost_timer[3] = (unsigned char)(delay < 30 ? 30 : delay);
    toy_active = fright_timer = chain_count = 0;
    freeze_timer = wave_idx = wave_timer = wave_mode = ghost_mode = 0;
    energ_flash = 1;
    energ_timer = 0;
}

/* ---------------- partida -------------------------------------- */

static void read_direction(int input)
{
    if (input & MOVE_UP)
        jr_want = DIR_U;
    else if (input & MOVE_DOWN)
        jr_want = DIR_D;
    else if (input & MOVE_LEFT)
        jr_want = DIR_L;
    else if (input & MOVE_RIGHT)
        jr_want = DIR_R;
    if (jr_want == (jr_dir ^ 2))
        jr_dir = jr_want;             /* meia-volta imediata */
}

static void tick_frame(void)
{
    sfx_tick(1);
    frame_wait();
    frame_no++;
}

static void ready_screen(void)
{
    int i;
    draw_maze();
    draw_entities();
    rect_fast(36, MAZE_Y + 11 * 8, 56, 8, COL_BLUE);
    draw_text_c(MAZE_Y + 11 * 8 + 2, "PRONTO!", COL_YELLOW, 1);
    sfx_start(7);
    for (i = 0; i < 60; i++) {
        read_direction(read_input());
        tick_frame();
    }
    sound_off();
    /* apaga o aviso repintando as casas visiveis da linha 11 */
    {
        int tx;
        for (tx = cam_x >> 3; tx <= (cam_x + 127) >> 3; tx++)
            draw_tile(tx, 11);
    }
}

static void death_animation(void)
{
    int i;
    deaths++;
    ay_tone(1, 0, 0);                   /* sirene cala */
    erase_entities();
    sfx_start(5);
    for (i = 0; i < 48; i++) {          /* Jr. gira e some */
        restore_under(jr_x, jr_y);
        if (i < 40) {
            jr_dir = (i >> 3) & 3;
            draw_sprite_m(jr_x, jr_y,
                        (i & 4) ? spr_jr_c : spr_jr_dir[jr_dir],
                        jr_dir == DIR_L && !(i & 4));
        }
        tick_frame();
    }
    restore_under(jr_x, jr_y);
    sound_off();
}

static void level_clear_animation(void)
{
    int i;
    ay_tone(1, 0, 0);
    erase_entities();
    draw_entities();
    rect_fast(28, MAZE_Y + 11 * 8, 72, 8, COL_BLUE);
    draw_text_c(MAZE_Y + 11 * 8 + 2, "FASE LIMPA!", COL_YELLOW, 1);
    sfx_start(7);
    for (i = 0; i < 60; i++)
        tick_frame();
    sound_off();
}

/* joga ate morrer ou limpar a fase; devolve 1 = morreu, 2 = limpou */
static int play_life(void)
{
    unsigned int last_ticks;
    int dt_acc = 0;
    reset_positions();
    ready_screen();
    last_ticks = ticks;
    for (;;) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        /* dt fracionario: passos proporcionais ao tempo real,
         * mesmo se o quadro passar dos 12 ticks */
        dt_acc += (int)(now - last_ticks);
        last_ticks = now;
        dt = 0;
        while (dt_acc >= 12) {
            dt_acc -= 12;
            dt++;
        }
        if (dt > 3) {
            dt = 3;
            dt_acc = 0;
        }
        frame_no++;

        input = read_input();
        read_direction(input);
        erase_entities();
        if (freeze_timer > 0) {
            freeze_timer -= dt;
        } else {
            for (step = 0; step < dt && result == 0; step++)
                result = game_step();
        }
        update_camera();
        /* energizantes piscam */
        if (++energ_timer >= 15) {
            energ_timer = 0;
            energ_flash ^= 1;
            {
                int e;
                for (e = 0; e < 4; e++)
                    draw_tile(e & 1 ? 26 : 1, e < 2 ? 3 : 16);
            }
        }
        draw_entities();
        if (hud_dirty == 2)
            draw_hud_full();
        else if (hud_dirty)
            draw_score();
        if (result == 1) {
            death_animation();
            return 1;
        }
        if (result == 2) {
            level_clear_animation();
            return 2;
        }
        siren_tick();
        sfx_tick(dt);
        frame_wait();
    }
}

static void play_game(void)
{
    score = 0;
    lives = 3;
    level = 1;
    ghosts_eaten = 0;
    toy_eaten = 0;
    deaths = 0;
    cam_x = 44;
    scroll_count = 0;
    big_dots_made = 0;
    big_dots_eaten = 0;
    extra_lives = 0;
    rng_state = 0xACE1;
    mirror_score();
    for (;;) {
        int result;
        load_maze((level - 1) & 1);     /* 2 labirintos alternando */
        hud_dirty = 1;
        do {
            result = play_life();
            if (result == 1) {
                lives--;
                hud_dirty = 1;
                if (lives <= 0)
                    return;
            }
        } while (result == 1);
        level++;
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */

static void panel(int x, int y, int w, int h)
{
    rect_fast(x, y, w, h, COL_YELLOW);
    rect_fast(x + 2, y + 2, w - 4, h - 4, COL_BLUE);
}

static void big_title(int y, const char *t)
{
    draw_text_c(y + 2, t, COL_RED, 2);
    draw_text_c(y, t, COL_YELLOW, 2);
}

static void draw_title(void)
{
    int i;
    static const char *const names[4] = {
        "PERSEGUE", "EMBOSCA", "FLANQUEIA", "TIMIDO"
    };
    load_maze(0);
    level = 1;
    lives = 3;
    score = 0;
    cam_x = 44;
    draw_maze();
    panel(14, 40, 100, 104);
    big_title(46, "JR PAC-MAN");
    draw_text_c(62, "MC-1000", COL_YELLOW, 1);
    for (i = 0; i < 4; i++) {
        blit_sprite(28, 74 + i * 11, 2, 8, spr_ghost[i], 0);
        draw_text(40, 76 + i * 11, names[i], COL_YELLOW, 1);
    }
    rect_fast(27, 117, 10, 10, COL_GREEN);
    blit_sprite(28, 118, 2, 8, spr_ghost_fright, 0);
    draw_text(40, 120, "AZUL: COMA!", COL_YELLOW, 1);
    draw_text_c(132, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    rect_fast(0, 176, 128, 16, COL_GREEN);
    /* linha de baixo: Jr. e o brinquedo nos cantos */
    blit_sprite(112, 180, 2, 8, spr_toy0, 0);
    blit_sprite(4, 180, 2, 8, spr_jr_r, 0);
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    draw_title();
    sound_off();
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return;
        }
        prev = input;
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(24, 182, 80, 7, COL_GREEN);
            if ((frame_no >> 4) & 1)
                draw_text_c(183, "M TECLADO / FOGO JOY",
                            COL_BLUE, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    sound_off();
    panel(14, 52, 100, 84);
    big_title(62, "FIM DE JOGO");
    draw_text(30, 86, "PONTOS", COL_YELLOW, 1);
    draw_num(58, 86, score, 6, COL_YELLOW);
    draw_text(30, 106, "RECORDE", COL_YELLOW, 1);
    draw_num(62, 106, hi_score, 6, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(118, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(126, "FOGO VOLTA", COL_YELLOW, 1);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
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
    page[0x04] = 0x01;              /* MC_PLAY */
    page[0x05] = 0x01;              /* MC_PLAYMX */
    page[0x06] = 0x00;              /* MC_HEAD */
    page[0x09] = 0x0B;              /* MC_RCRDPT = 0x010B */
    page[0x0A] = 0x01;
    for (i = 0; i < 16; i++)
        page[0x0B + i] = 0;         /* MC_RECORD */
    page[0x20] = 0xC9;              /* MC_JOB = RET */
    page[0x23] = 0;                 /* MC_SCOREA */
    page[0x24] = 0;                 /* MC_SCOREB */
    page[0x30] = 0xC9;              /* MC_JOBM = RET */
    page[0x39] = page[0x42] = page[0x4B] = page[0x5E] = 0;
    page[0x63] = 0x00;              /* MC_DSNAM = 0x8000 */
    page[0x64] = 0x80;
    page[0x65] = 0x00;              /* MC_DENAM = 0x8200 */
    page[0x66] = 0x82;
}

int main(void)
{
    hi_score = 0;
    frame_no = 0;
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

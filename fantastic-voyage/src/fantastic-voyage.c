/*
 * FANTASTIC VOYAGE MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do submarino miniaturizado na
 * corrente sanguinea: navegar com rolagem por trechos cada vez
 * mais estreitos e rapidos, atirar com laser em bacterias, virus
 * e coagulos sem atingir os globulos vermelhos bons (penalidade
 * em pontos e energia), cuidar do oxigenio e da energia, recolher
 * bolhas de O2 e, no coracao, destruir o grande coagulo com o
 * laser antes que o oxigenio acabe. Nenhum codigo, grafico, som
 * ou arte do cartucho original nem do filme foi copiado; desenhos
 * e sons sao originais, feitos para o hardware do MC-1000.
 * Conjunto MC 1000 Software, pedido de Marcelo Coelho Silva em
 * 2026-12-18. Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * (Freeway/Seaquest/Defender MC-1000):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui: a cor e a informacao do jogo - plasma
 *    amarelo, paredes do vaso e globulos/coagulos vermelhos,
 *    bacterias verdes, virus e submarino azuis. O RG6/HGR
 *    (256x192, 2 cores) daria resolucao que os sprites grandes
 *    nao pedem e tiraria justamente a distincao amigo/inimigo
 *    de relance, que e o coracao da regra da penalidade.
 *  - Desenho incremental: paredes do vaso redesenhadas so nas
 *    colunas que mudam com a rolagem; entidades apagadas
 *    repondo o fundo (parede/plasma) e redesenhadas.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco atira). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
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
#define SUB_W       20
#define SUB_H       9
#define MAX_ENT     8
#define MAX_BOLT    3
#define SECTION_LEN 700
#define KIND_BACTERIA 0
#define KIND_VIRUS    1
#define KIND_CLOT     2
#define KIND_CELL     3
#define KIND_O2       4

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
    {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}},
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
    char buf[8];
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

/* ---------------- sprites originais (CG6 empacotado) ----------------
 * Pares mascara/dado de 4 pixels, o formato do blit_sprite.
 * Desenhos originais: submarino azul de torre amarela, bacteria
 * verde em bastonete, virus azul espinhoso, coagulo vermelho
 * irregular, globulo vermelho com centro claro e bolha de O2. */
static const unsigned char spr_sub[] = { 0x00,0x00,0x0F,0x05,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x3F,0x15,0xC0,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x30,0x10,0xC0,0x40,0x00,0x00,0x00,0x00,0x0F,0x0A,0xFF,0xAA,0xFF,0xAA,0x00,0x00,0x00,0x00,0x3F,0x25,0xFF,0x5A,0xFF,0xAA,0xC0,0x80,0x00,0x00,0xFF,0xAA,0xFF,0xAA,0xFF,0xAA,0xFC,0xA8,0xC0,0x80,0x3F,0x2A,0xFF,0xAA,0xFF,0xAA,0xFF,0xAA,0x00,0x00,0x0F,0x0A,0xFF,0xAA,0xFF,0xAA,0x00,0x00,0x00,0x00,0x00,0x00,0xF0,0xA0,0x0F,0x0A,0x00,0x00,0x00,0x00 }; /* 20x9 */
static const unsigned char spr_bacteria[] = { 0xC0,0x00,0x00,0x00,0x03,0x00,0x3F,0x00,0xFF,0x00,0xFC,0x00,0xFF,0x08,0xFF,0x00,0xFF,0x80,0x3F,0x00,0xFF,0x00,0xFC,0x00,0xCF,0x00,0x3C,0x00,0xF3,0x00 }; /* 12x5 */
static const unsigned char spr_virus[] = { 0x00,0x00,0xC3,0x82,0x00,0x00,0x30,0x20,0xFF,0xAA,0x0C,0x08,0x0F,0x0A,0xFF,0xAA,0xF0,0xA0,0x3F,0x29,0xFF,0xAA,0xFC,0xE8,0xCF,0x8A,0xFF,0xAA,0xF3,0xA2,0x0F,0x0A,0xFF,0xBA,0xF0,0x60,0x3F,0x2A,0xFF,0xAA,0xFC,0xA8,0x0F,0x0A,0xFF,0xAA,0xF0,0xA0,0x30,0x20,0xFF,0xAA,0x0C,0x08,0x00,0x00,0xC3,0x82,0x00,0x00 }; /* 12x10 */
static const unsigned char spr_clot[] = { 0x03,0x03,0xFF,0xFF,0x00,0x00,0x00,0x00,0x3F,0x3F,0xFF,0xFF,0xF0,0xF0,0xC0,0xC0,0xFF,0xFD,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0xFF,0x7F,0xC0,0xC0,0x3F,0x3F,0xFF,0xFF,0xFF,0xFF,0xC0,0xC0,0x0F,0x0F,0xFF,0x7F,0xFF,0xFF,0x00,0x00,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0x00,0x00,0x00,0x00,0xFF,0xFF,0xC0,0xC0,0x00,0x00 }; /* 15x8 */
static const unsigned char spr_cell[] = { 0x03,0x03,0xFF,0xFF,0xC0,0xC0,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0xFF,0xFF,0xFF,0x55,0xFF,0xFF,0xFF,0xFD,0xFF,0x55,0xFF,0x7F,0xFF,0xFF,0xFF,0x55,0xFF,0xFF,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0x03,0x03,0xFF,0xFF,0xC0,0xC0 }; /* 12x7 */
static const unsigned char spr_o2[] = { 0x3F,0x00,0xFC,0x00,0xFF,0x15,0xFF,0x54,0xFF,0x10,0xFF,0x04,0xFF,0x11,0xFF,0x44,0xFF,0x10,0xFF,0x04,0xFF,0x15,0xFF,0x54,0x3F,0x00,0xFC,0x00 }; /* 8x7 */

static const unsigned char ent_w[5] = { 12, 12, 15, 12, 8 };
static const unsigned char ent_h[5] = { 5, 10, 8, 7, 7 };
static void blit_sprite(int x, int y, int wb, int h,
                        const unsigned char *spr, int mirror);
#asm
_blit_sprite:
    push ix
    ld ix,0
    add ix,sp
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

static const unsigned char sfx_len[8] =
    { 8, 16, 40, 36, 6, 12, 48, 60 };

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_len[kind - 1];
}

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
    if (sfx_kind == 4 || sfx_kind == 6)
        ay_noise(sfx_kind == 4 ? 10 : 6, 12);   /* explosao/impacto */
    if (sfx_kind == 1)
        period = 90 + (8 - f) * 45;             /* laser */
    else if (sfx_kind == 2)
        period = f > 8 ? 255 : 170;             /* bolha de O2 */
    else if (sfx_kind == 5)
        period = 140;                           /* aviso */
    else if (sfx_kind == 8)
        period = 110 + (60 - f) * 9;            /* fim de jogo */
    else
        period = 255 - ((sfx_len[sfx_kind - 1] - f) / 10) * 36;
    ay_tone(0, period, 11);
}


/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int sub_x, sub_y;
unsigned int score;
int lives;
int oxygen;                     /* 0..100 */
int energy;                     /* 0..100 */
int level;                      /* missao */
int section;                    /* trecho 1..4 (5 = coracao) */
int progress;                   /* distancia no trecho */
int phase;                      /* 0 viagem, 1 coracao */
int kills;
int shots;
int cells_hit;                  /* globulos bons atingidos */
int clot_hp;                    /* vida do grande coagulo */
int mission_wins;
int invuln;
int ent_x[MAX_ENT], ent_y[MAX_ENT], ent_kind[MAX_ENT];

static unsigned int hi_score;
static int sub_ax, sub_ay;
static int frame_no;
static int fire_cool;
static int oxy_acc, energy_acc, scrape_cool;
static int spawn_timer;
static int scroll_x, scroll_frac;
static int banner_pending;      /* 1..4 trecho, 5 coracao */
static unsigned int next_extra;
static unsigned int rng_state;
static int sub_px, sub_py, sub_drawn;
static int death_cause;         /* 1 energia 2 oxigenio */

static unsigned char ex[MAX_ENT], ey[MAX_ENT], epx[MAX_ENT],
    epy[MAX_ENT], ebase[MAX_ENT], efx[MAX_ENT], eact[MAX_ENT],
    edrawn[MAX_ENT], ekind[MAX_ENT], ehp[MAX_ENT];
static unsigned char tx[MAX_BOLT], ty[MAX_BOLT], tpx[MAX_BOLT],
    tpy[MAX_BOLT], tact[MAX_BOLT], tdrawn[MAX_BOLT];
static signed char prev_top[16], prev_bot[16];

#define OVERLAP(ax, ay, aw, ah, bx2, by2, bw, bh) \
    ((ax) < (bx2) + (bw) && (bx2) < (ax) + (aw) && \
     (ay) < (by2) + (bh) && (by2) < (ay) + (ah))

static const signed char wiggle[16] = {
    0, 1, 2, 3, 3, 3, 2, 1, 0, -1, -2, -3, -3, -3, -2, -1
};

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

/* ------------- perfil do vaso sanguineo (rolagem) ----------------
 * Centro ondula devagar; a meia-altura do canal diminui a cada
 * trecho e a cada missao, com estreitamentos periodicos
 * (estenoses) no caminho. No coracao o canal abre numa camara. */
static int wall_center(int wx)
{
    if (phase == 1)
        return 104;
    return 104 + wiggle[(wx >> 5) & 15] * 2;
}

static int wall_half(int wx)
{
    int half, ph, d;
    if (phase == 1)
        return 66;
    half = 62 - section * 5 - (level - 1) * 2;
    ph = wx & 255;
    if (ph > 184) {
        d = ph - 184;
        if (d > 36)
            d = 72 - d;
        half -= d >> 2;
    }
    if (half < 26)
        half = 26;
    return half;
}

static int wall_cache_wx = -1, wall_cache_top, wall_cache_bot;

static void wall_calc(int sx)
{
    int wx = scroll_x + sx;
    if (wx != wall_cache_wx) {
        int c = wall_center(wx), h = wall_half(wx);
        wall_cache_wx = wx;
        wall_cache_top = c - h;
        wall_cache_bot = c + h;
    }
}

static int wall_top_at(int sx)
{
    wall_calc(sx);
    return wall_cache_top;
}

static int wall_bot_at(int sx)
{
    wall_calc(sx);
    return wall_cache_bot;
}

/* apaga um retangulo com plasma e invalida as colunas de parede
 * tocadas: draw_walls, chamado logo depois, repoe parede/borda
 * nessas colunas. */
static void erase_bg(int x, int y, int w, int h)
{
    int i, i2;
    if (x < 0) { w += x; x = 0; }
    if (y < HUD_H) { h -= HUD_H - y; y = HUD_H; }
    if (w <= 0 || h <= 0)
        return;
    if (x + w > 128) w = 128 - x;
    if (y + h > 192) h = 192 - y;
    rect_fast(x, y, w, h, COL_YELLOW);
    /* so invalida coluna se o retangulo tocou a parede */
    if (y < wall_top_at(x + (w >> 1)) + 3 ||
        y + h > wall_bot_at(x + (w >> 1)) - 3) {
        i2 = (x + w - 1) >> 3;
        for (i = x >> 3; i <= i2; i++) {
            prev_top[i] = -1;
            prev_bot[i] = -1;
        }
    }
}

/* redesenha so as colunas de parede que mudaram com a rolagem */
static void draw_walls(void)
{
    int i;
    for (i = 0; i < 16; i++) {
        int x = i * 8;
        int top = wall_top_at(x + 4);
        int bot = wall_bot_at(x + 4);
        if (top != prev_top[i]) {
            if (prev_top[i] >= 0 && top < prev_top[i])
                rect_fast(x, top + 3, 8, prev_top[i] - top,
                          COL_YELLOW);
            rect_fast(x, HUD_H, 8, top - HUD_H, COL_RED);
            rect_fast(x, top, 8, 3, COL_GREEN);
            prev_top[i] = (signed char)top;
        }
        if (bot != prev_bot[i]) {
            if (prev_bot[i] >= 0 && bot > prev_bot[i])
                rect_fast(x, prev_bot[i] - 3, 8, bot - prev_bot[i],
                          COL_YELLOW);
            rect_fast(x, bot, 8, 192 - bot, COL_RED);
            rect_fast(x, bot - 3, 8, 3, COL_GREEN);
            prev_bot[i] = (signed char)bot;
        }
    }
}

/* ---------------- HUD ---------------- */

static int hud_score, hud_lives, hud_oxy, hud_energy, hud_level,
    hud_prog;

static void draw_bar(int x, int value, unsigned char c)
{
    rect_fast(x, 9, 34, 5, COL_BLUE);
    rect_fast(x, 9, 34, 1, COL_GREEN);
    rect_fast(x, 13, 34, 1, COL_GREEN);
    if (value > 0)
        rect_fast(x + 1, 10, value * 32 / 100, 3,
                  value > 25 ? c : COL_RED);
}

static void draw_hud(int force)
{
    int prog_px;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(84, 2, "VIDAS", COL_GREEN, 1);
        draw_text(2, 9, "O2", COL_GREEN, 1);
        draw_text(52, 9, "EN", COL_GREEN, 1);
        draw_text(98, 9, "NIV", COL_GREEN, 1);
        hud_score = hud_lives = hud_oxy = hud_energy = -1;
        hud_level = hud_prog = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 28, 5, COL_BLUE);
        draw_num(28, 2, score, 6, COL_YELLOW);
        mirror_score();
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(108, 2, 8, 5, COL_BLUE);
        draw_num(108, 2, (unsigned int)lives, 1, COL_YELLOW);
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(112, 9, 12, 5, COL_BLUE);
        draw_num(112, 9, (unsigned int)level, 2, COL_YELLOW);
    }
    if (oxygen != hud_oxy) {
        hud_oxy = oxygen;
        draw_bar(12, oxygen, COL_GREEN);
    }
    if (energy != hud_energy) {
        hud_energy = energy;
        draw_bar(62, energy, COL_YELLOW);
    }
    /* barra fina de progresso: trecho (ou vida do coagulo) */
    if (phase == 1) {
        int maxhp = 18 + level * 4;
        prog_px = clot_hp > 0 ? 128 - clot_hp * 128 / maxhp : 128;
    } else {
        prog_px = ((section - 1) * SECTION_LEN + progress) * 128 /
                  (4 * SECTION_LEN);
    }
    if (prog_px != hud_prog) {
        hud_prog = prog_px;
        rect_fast(0, 15, 128, 1, COL_GREEN);
        if (prog_px > 0)
            rect_fast(0, 15, prog_px, 1, COL_RED);
    }
}

/* ---------------- entidades: apagar/desenhar ---------------- */

static void clear_drawn(void)
{
    int i;
    sub_drawn = 0;
    for (i = 0; i < MAX_ENT; i++)
        edrawn[i] = 0;
    for (i = 0; i < MAX_BOLT; i++)
        tdrawn[i] = 0;
}

static void erase_ents(void)
{
    int i, k;
    if (sub_drawn) {
        erase_bg(sub_px, sub_py, SUB_W, SUB_H);
        sub_drawn = 0;
    }
    for (i = 0; i < MAX_ENT; i++)
        if (edrawn[i]) {
            k = ekind[i];
            erase_bg(epx[i], epy[i], ent_w[k], ent_h[k]);
            edrawn[i] = 0;
        }
    for (i = 0; i < MAX_BOLT; i++)
        if (tdrawn[i]) {
            erase_bg(tpx[i], tpy[i], 7, 2);
            tdrawn[i] = 0;
        }
    if (phase == 1)
        erase_bg(80, 78, 46, 52);
}

static void draw_big_clot(void)
{
    int pulse = (frame_no >> 3) & 3;
    if (pulse == 3)
        pulse = 1;
    rect_fast(88 - pulse, 84 - pulse, 30 + pulse * 2, 40 + pulse * 2,
              COL_RED);
    rect_fast(84 - pulse, 92, 38 + pulse * 2, 24, COL_RED);
    rect_fast(92, 80 - pulse, 18, 48 + pulse * 2, COL_RED);
    rect_fast(94, 94, 4, 4, COL_YELLOW);
    rect_fast(106, 108, 4, 4, COL_YELLOW);
    rect_fast(98, 116, 3, 3, COL_GREEN);
    rect_fast(110, 90, 3, 3, COL_GREEN);
}

static void draw_ents(void)
{
    int i, k;
    if (phase == 1 && clot_hp > 0)
        draw_big_clot();
    for (i = 0; i < MAX_ENT; i++)
        if (eact[i]) {
            k = ekind[i];
            if (k == KIND_BACTERIA)
                blit_sprite(ex[i], ey[i], 3, 5, spr_bacteria, 0);
            else if (k == KIND_VIRUS)
                blit_sprite(ex[i], ey[i], 3, 10, spr_virus, 0);
            else if (k == KIND_CLOT)
                blit_sprite(ex[i], ey[i], 4, 8, spr_clot, 0);
            else if (k == KIND_CELL)
                blit_sprite(ex[i], ey[i], 3, 7, spr_cell, 0);
            else
                blit_sprite(ex[i], ey[i], 2, 7, spr_o2, 0);
            epx[i] = ex[i];
            epy[i] = ey[i];
            edrawn[i] = 1;
        }
    for (i = 0; i < MAX_BOLT; i++)
        if (tact[i]) {
            rect_fast(tx[i], ty[i], 7, 2, COL_GREEN);
            rect_fast(tx[i] + 5, ty[i], 2, 2, COL_BLUE);
            tpx[i] = tx[i];
            tpy[i] = ty[i];
            tdrawn[i] = 1;
        }
    if (!(invuln > 0 && (frame_no & 4))) {
        blit_sprite(sub_x, sub_y, 5, SUB_H, spr_sub, 0);
        sub_px = sub_x;
        sub_py = sub_y;
        sub_drawn = 1;
    }
}

static int count_act(unsigned char *a, int n)
{
    int i, c = 0;
    for (i = 0; i < n; i++)
        if (a[i])
            c++;
    return c;
}

static void spawn_ent(int kind, int x, int y)
{
    int i, top, bot;
    for (i = 0; i < MAX_ENT; i++)
        if (!eact[i]) {
            eact[i] = 1;
            edrawn[i] = 0;
            ekind[i] = (unsigned char)kind;
            ehp[i] = kind == KIND_CLOT ? 2 : 1;
            ex[i] = x >= 0 ? (unsigned char)x :
                    (unsigned char)(128 - ent_w[kind]);
            if (y >= 0) {
                ebase[i] = (unsigned char)y;
            } else {
                top = wall_top_at(120) + 6;
                bot = wall_bot_at(120) - 14;
                if (bot <= top)
                    bot = top + 8;
                ebase[i] = (unsigned char)(top +
                    (int)(rng() % (unsigned int)(bot - top)));
            }
            ey[i] = ebase[i];
            efx[i] = 0;
            return;
        }
}

static void sync_exposed(void)
{
    int i;
    for (i = 0; i < MAX_ENT; i++) {
        ent_x[i] = eact[i] ? ex[i] : -1;
        ent_y[i] = eact[i] ? ey[i] : -1;
        ent_kind[i] = eact[i] ? ekind[i] : -1;
    }
}

static void setup_playfield(void)
{
    int i;
    memset(eact, 0, sizeof(eact));
    memset(tact, 0, sizeof(tact));
    clear_drawn();
    for (i = 0; i < 16; i++) {
        prev_top[i] = -1;
        prev_bot[i] = -1;
    }
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_YELLOW);
    draw_walls();
    draw_hud(1);
}

/* ---------------- logica do jogo ---------------- */

static int scroll_speed8(int input)
{
    int sp;
    if (phase == 1)
        return 0;
    sp = 5 + section + level;
    if (sp > 12)
        sp = 12;
    if (input & MOVE_RIGHT)
        sp += 4;
    if (input & MOVE_LEFT)
        sp -= 3;
    if (sp < 2)
        sp = 2;
    return sp;
}

/* um passo de simulacao (~30/s): 0 ok, 1 morreu, 2 missao cumprida */
static int update_step(int input)
{
    int i, j, sp8, moved;

    /* --- rolagem e progresso --- */
    sp8 = scroll_speed8(input);
    scroll_frac += sp8;
    moved = 0;
    while (scroll_frac >= 8) {
        scroll_frac -= 8;
        scroll_x++;
        moved++;
    }
    if (phase == 0 && moved > 0) {
        progress += moved;
        if (progress >= SECTION_LEN) {
            progress = 0;
            section++;
            if (section > 4) {
                phase = 1;
                clot_hp = 18 + level * 4;
                banner_pending = 5;
                memset(eact, 0, sizeof(eact));
                spawn_timer = 90;
            } else {
                banner_pending = section;
            }
        }
    }

    /* --- submarino --- */
    if (input & MOVE_LEFT)
        sub_ax -= 10;
    if (input & MOVE_RIGHT)
        sub_ax += 10;
    if (input & MOVE_UP)
        sub_ay -= 8;
    if (input & MOVE_DOWN)
        sub_ay += 8;
    while (sub_ax >= 8) { sub_x++; sub_ax -= 8; }
    while (sub_ax <= -8) { sub_x--; sub_ax += 8; }
    while (sub_ay >= 8) { sub_y++; sub_ay -= 8; }
    while (sub_ay <= -8) { sub_y--; sub_ay += 8; }
    if (sub_x < 2) { sub_x = 2; sub_ax = 0; }
    if (sub_x > 100) { sub_x = 100; sub_ax = 0; }
    if (sub_y < HUD_H + 2) { sub_y = HUD_H + 2; sub_ay = 0; }
    if (sub_y > 182) { sub_y = 182; sub_ay = 0; }

    /* raspao na parede: empurra para dentro e gasta energia */
    if (scrape_cool > 0)
        scrape_cool--;
    {
        int top = wall_top_at(sub_x + 10);
        int bot = wall_bot_at(sub_x + 10);
        if (sub_y < top + 3) {
            sub_y = top + 3;
            if (scrape_cool == 0 && invuln <= 0) {
                energy -= 4;
                scrape_cool = 20;
                sfx_start(6);
            }
        }
        if (sub_y + SUB_H > bot - 3) {
            sub_y = bot - 3 - SUB_H;
            if (scrape_cool == 0 && invuln <= 0) {
                energy -= 4;
                scrape_cool = 20;
                sfx_start(6);
            }
        }
    }
    if (energy <= 0) {
        energy = 0;
        death_cause = 1;
        return 1;
    }

    /* --- laser --- */
    if (fire_cool > 0)
        fire_cool--;
    if ((input & MOVE_FIRE) && fire_cool == 0) {
        if (energy >= 3 && count_act(tact, MAX_BOLT) < MAX_BOLT) {
            for (i = 0; i < MAX_BOLT; i++)
                if (!tact[i]) {
                    tact[i] = 1;
                    tdrawn[i] = 0;
                    tx[i] = (unsigned char)(sub_x + SUB_W - 2);
                    ty[i] = (unsigned char)(sub_y + 4);
                    break;
                }
            energy -= 3;
            shots++;
            fire_cool = 9;
            sfx_start(1);
        } else if (energy < 3) {
            fire_cool = 9;
            sfx_start(5);
        }
    }
    if (++energy_acc >= 24) {           /* recarga lenta */
        energy_acc = 0;
        if (energy < 100)
            energy++;
    }

    /* --- oxigenio: o relogio da missao --- */
    {
        int interval = 38 - level * 2;
        if (interval < 26)
            interval = 26;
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
    if (--spawn_timer <= 0) {
        int iv, cap, r, kind;
        if (phase == 1) {
            spawn_timer = 80;
            cap = 4;
        } else {
            iv = 58 - section * 6 - level * 3;
            spawn_timer = iv < 26 ? 26 : iv;
            cap = 4 + section;
            if (cap > MAX_ENT)
                cap = MAX_ENT;
        }
        if (count_act(eact, MAX_ENT) < cap) {
            r = (int)(rng() % 10);
            if (phase == 1) {
                kind = r < 5 ? KIND_BACTERIA :
                       r < 8 ? KIND_VIRUS : KIND_O2;
                spawn_ent(kind, kind == KIND_O2 ? 40 : 76,
                          70 + (int)(rng() % 60));
            } else {
                if (r < 4)
                    kind = KIND_BACTERIA;
                else if (r < 6)
                    kind = KIND_VIRUS;
                else if (r == 6)
                    kind = section >= 2 ? KIND_CLOT : KIND_BACTERIA;
                else if (r < 9)
                    kind = KIND_CELL;
                else
                    kind = oxygen < 75 ? KIND_O2 : KIND_CELL;
                spawn_ent(kind, -1, -1);
            }
        }
    }

    /* --- entidades derivam com a correnteza --- */
    for (i = 0; i < MAX_ENT; i++) {
        int drift;
        if (!eact[i])
            continue;
        drift = ekind[i] == KIND_VIRUS ? 4 :
                ekind[i] == KIND_BACTERIA ? 2 : 0;
        if (phase == 1)
            drift += 5;
        efx[i] = (unsigned char)(efx[i] + sp8 + drift);
        while (efx[i] >= 8) {
            efx[i] -= 8;
            if (ex[i] > 0)
                ex[i]--;
        }
        if (ekind[i] == KIND_VIRUS)
            ey[i] = (unsigned char)(ebase[i] +
                wiggle[(frame_no / 3 + i * 5) & 15] * 2);
        else if (ekind[i] == KIND_CELL)
            ey[i] = (unsigned char)(ebase[i] +
                wiggle[(frame_no / 6 + i * 7) & 15]);
        if (ex[i] <= 1)
            eact[i] = 0;
    }

    /* --- feixes de laser --- */
    for (i = 0; i < MAX_BOLT; i++)
        if (tact[i]) {
            int nx = tx[i] + 5;
            if (nx > 121)
                tact[i] = 0;
            else
                tx[i] = (unsigned char)nx;
        }

    /* --- laser x entidades e grande coagulo --- */
    for (i = 0; i < MAX_BOLT; i++) {
        if (!tact[i])
            continue;
        if (phase == 1 && clot_hp > 0 &&
            OVERLAP(tx[i], ty[i], 7, 2, 84, 80, 42, 48)) {
            tact[i] = 0;
            clot_hp--;
            sfx_start(6);
            if (clot_hp <= 0)
                return 2;
            continue;
        }
        for (j = 0; j < MAX_ENT; j++) {
            int k;
            if (!eact[j])
                continue;
            k = ekind[j];
            if (k == KIND_O2)
                continue;               /* laser atravessa a bolha */
            if (OVERLAP(tx[i], ty[i], 7, 2, ex[j], ey[j],
                        ent_w[k], ent_h[k])) {
                tact[i] = 0;
                if (k == KIND_CELL) {
                    eact[j] = 0;
                    cells_hit++;
                    score = score >= 200 ? score - 200 : 0;
                    energy -= 10;
                    sfx_start(5);
                    mirror_score();
                } else if (--ehp[j] <= 0) {
                    eact[j] = 0;
                    kills++;
                    add_score(k == KIND_BACTERIA ? 100U :
                              k == KIND_VIRUS ? 150U : 300U);
                    sfx_start(6);
                } else {
                    sfx_start(6);
                }
                break;
            }
        }
    }
    if (energy <= 0) {
        energy = 0;
        death_cause = 1;
        return 1;
    }

    /* --- contato com o submarino --- */
    for (i = 0; i < MAX_ENT; i++) {
        int k;
        if (!eact[i])
            continue;
        k = ekind[i];
        if (!OVERLAP(sub_x + 2, sub_y + 1, SUB_W - 4, SUB_H - 2,
                     ex[i], ey[i], ent_w[k], ent_h[k]))
            continue;
        if (k == KIND_O2) {
            eact[i] = 0;
            oxygen += 25;
            if (oxygen > 100)
                oxygen = 100;
            energy += 30;
            if (energy > 100)
                energy = 100;
            add_score(50U);
            sfx_start(2);
        } else if (k == KIND_CELL) {
            eact[i] = 0;
            if (invuln <= 0) {
                energy -= 5;
                sfx_start(6);
            }
        } else if (invuln <= 0) {
            eact[i] = 0;
            energy -= 25;
            invuln = 60;
            sfx_start(4);
        }
    }
    if (energy <= 0) {
        energy = 0;
        death_cause = 1;
        return 1;
    }
    if (invuln > 0)
        invuln--;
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
    setup_playfield();
    sync_exposed();
}

static void death_animation(void)
{
    int i;
    if (death_cause == 2) {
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
        banner("SEM ENERGIA!", COL_RED, 30);
    }
    sound_off();
}

static void respawn(void)
{
    sub_x = 24;
    sub_y = 100;
    sub_ax = sub_ay = 0;
    oxygen = 100;
    energy = 100;
    oxy_acc = energy_acc = scrape_cool = 0;
    invuln = 90;
    spawn_timer = 70;
    setup_playfield();
    if (phase == 0) {
        /* cena inicial deterministica (previa e smoke) */
        spawn_ent(KIND_BACTERIA, 92, 84);
        spawn_ent(KIND_CELL, 104, 122);
        spawn_ent(KIND_VIRUS, 66, 128);
        spawn_ent(KIND_O2, 58, 66);
    }
    sync_exposed();
}

static void play_game(void)
{
    unsigned int last_ticks = ticks;
    score = 0;
    lives = 3;
    level = 1;
    section = 1;
    progress = 0;
    phase = 0;
    kills = 0;
    shots = 0;
    cells_hit = 0;
    clot_hp = 0;
    mission_wins = 0;
    banner_pending = 0;
    fire_cool = 0;
    scroll_x = 0;
    scroll_frac = 0;
    next_extra = 10000U;
    rng_state = (unsigned int)(ticks + frame_no * 37 + 12345U);
    respawn();

    while (lives > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        for (step = 0; step < dt && result == 0; step++)
            result = update_step(input);
        erase_ents();
        draw_walls();
        draw_ents();
        draw_hud(0);
        sync_exposed();
        if (result == 1) {
            lives--;
            death_animation();
            if (lives <= 0)
                return;
            if (phase == 0 && progress > 200)
                progress -= 200;
            respawn();
            last_ticks = ticks;
            continue;
        }
        if (result == 2) {
            mission_wins++;
            add_score(1000U + (unsigned int)(oxygen * 10 + energy * 5));
            sfx_start(3);
            banner("COAGULO DESTRUIDO!", COL_GREEN, 60);
            level++;
            section = 1;
            progress = 0;
            phase = 0;
            clot_hp = 0;
            respawn();
            last_ticks = ticks;
            continue;
        }
        if (banner_pending) {
            if (banner_pending == 5) {
                sfx_start(3);
                banner("DESTRUA O COAGULO!", COL_RED, 60);
            } else {
                char msg[9] = "TRECHO 1";
                msg[7] = (char)('0' + banner_pending);
                sfx_start(3);
                banner(msg, COL_YELLOW, 40);
            }
            banner_pending = 0;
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
    oxygen = 80;
    energy = 90;
    level = 1;
    section = 1;
    progress = 0;
    phase = 0;
    scroll_x = 0;
    setup_playfield();
    sub_x = 20; sub_y = 92; invuln = 0;
    spawn_ent(KIND_BACTERIA, 92, 70);
    spawn_ent(KIND_VIRUS, 104, 104);
    spawn_ent(KIND_CELL, 70, 122);
    spawn_ent(KIND_CLOT, 96, 132);
    spawn_ent(KIND_O2, 14, 64);
    sync_exposed();
    draw_ents();
    draw_text_c(30, "FANTASTIC", COL_RED, 3);
    draw_text_c(28, "FANTASTIC", COL_BLUE, 3);
    draw_text_c(46, "VOYAGE", COL_RED, 3);
    draw_text_c(44, "VOYAGE", COL_BLUE, 3);
    draw_text_c(62, "MC-1000", COL_GREEN, 2);
    rect_fast(0, 146, 128, 32, COL_BLUE);
    draw_text_c(148, "DESTRUA BACTERIAS E VIRUS", COL_YELLOW, 1);
    draw_text_c(156, "NAO ATIRE NOS GLOBULOS!", COL_GREEN, 1);
    draw_text_c(164, "O COAGULO ESPERA NO CORACAO", COL_RED, 1);
    draw_text_c(172, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    rect_fast(8, 182, 112, 7, COL_YELLOW);
    draw_text_c(183, "M TECLADO - FOGO JOYSTICK", COL_BLUE, 1);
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
        if ((frame_no & 3) == 0) {      /* submarino balanca */
            erase_ents();
            sub_y = 92 + wiggle[(frame_no / 6) & 15] / 2;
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

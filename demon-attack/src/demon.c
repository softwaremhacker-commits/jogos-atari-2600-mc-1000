/*
 * DEMON ATTACK MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do canhao laser na superficie
 * da lua contra demonios voadores: ondas de 3 demonios que
 * tecem, mergulham e atiram; nas fases avancadas o demonio
 * atingido se divide em dois menores; fases alternadas com a
 * nave-mae no topo soltando demonios. Nenhum codigo, grafico ou
 * som do cartucho original foi copiado; desenhos, cenario e sons sao originais,
 * feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * MC 1000 Software (Freeway/H.E.R.O./Pitfall! MC-1000, provados
 * no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6/HGR: a leitura do jogo e por cor (demonios mudam de cor
 *    a cada fase, lua amarela com crateras vermelhas, canhao
 *    verde) e nao ha linhas finas que pedissem os 256 px do RG6,
 *    que custaria todas as cores. Custo declarado: o CG6 nao tem
 *    preto, entao o ceu espacial e azul, com estrelas amarelas.
 *  - Desenho incremental: cenario desenhado uma vez; entidades
 *    apagadas por save-under (bytes da VRAM sob o sprite) e
 *    redesenhadas so nas suas caixas. Nada de apagar a tela.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (O/P lados, M/espaco
 *    atira). Sem isso o Q (baixo do joystick) se confundiria.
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

#define HUD_H       14
#define MAX_DEMONS  6
#define MAX_BOLTS   4
#define MAX_SHOTS   2
#define DEMON_W     12
#define DEMON_H     10
#define SMALL_W     8
#define SMALL_H     6
#define MOTHER_W    32
#define MOTHER_H    14
#define CANNON_W    12
#define CANNON_H    10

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
/* blit para x par (shift 0 ou 4) e sprite simetrico, sem mirror:
 * o blit generico dos portes anteriores deslocava bit a bit e
 * custava ~90 ms/quadro com 3 demonios desalinhados; este faz o
 * shift de 4 com rrca/rlca e mantem o jogo a 30 fps. Quem chama
 * garante x par (canhao anda de 2 em 2, demonios sao alinhados
 * no desenho). Formato: por linha wb pares (mascara, dados). */
static void blit_even(int x, int y, int wb, int h,
                      const unsigned char *spr);
#asm
_blit_even:
    push ix
    ld ix,0
    add ix,sp
    ld l,(ix+4)         ; spr
    ld h,(ix+5)
    ld (be_spr),hl
    ld a,(ix+6)         ; h
    ld (be_h),a
    ld a,(ix+8)         ; wb
    ld (be_wb),a
    ld l,(ix+10)        ; y
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ix+12)        ; x (par)
    ld b,a
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld (be_dst),hl
    ld a,b
    and 2
    ld (be_shift),a     ; 0 = alinhado, 2 = shift de 4 bits
    pop ix
be_row:
    xor a
    ld (be_pm),a
    ld (be_pd),a
    ld (be_col),a
be_col_loop:
    xor a
    ld (be_m),a
    ld (be_d),a
    ld a,(be_col)
    ld b,a
    ld a,(be_wb)
    cp b
    jr z,be_have
    jr c,be_have
    ld a,b
    add a,a
    ld e,a
    ld d,0
    ld hl,(be_spr)
    add hl,de
    ld a,(hl)
    ld (be_m),a
    inc hl
    ld a,(hl)
    ld (be_d),a
be_have:
    ld a,(be_shift)
    or a
    jr z,be_noshift
    ld a,(be_m)
    rrca
    rrca
    rrca
    rrca
    and $0F
    ld c,a
    ld a,(be_pm)
    rlca
    rlca
    rlca
    rlca
    and $F0
    or c
    ld (be_om),a
    ld a,(be_d)
    rrca
    rrca
    rrca
    rrca
    and $0F
    ld c,a
    ld a,(be_pd)
    rlca
    rlca
    rlca
    rlca
    and $F0
    or c
    ld (be_od),a
    jr be_write
be_noshift:
    ld a,(be_m)
    ld (be_om),a
    ld a,(be_d)
    ld (be_od),a
be_write:
    ld a,(be_om)
    or a
    jr z,be_next
    ld hl,(be_dst)
    ld a,(be_col)
    ld e,a
    ld d,0
    add hl,de
    ld a,(be_om)
    cpl
    and (hl)
    ld b,a
    ld a,(be_od)
    or b
    ld (hl),a
be_next:
    ld a,(be_m)
    ld (be_pm),a
    ld a,(be_d)
    ld (be_pd),a
    ld a,(be_col)
    inc a
    ld (be_col),a
    ld b,a
    ld a,(be_wb)
    cp b
    jp nc,be_col_loop
    ld hl,(be_spr)
    ld a,(be_wb)
    add a,a
    ld e,a
    ld d,0
    add hl,de
    ld (be_spr),hl
    ld hl,(be_dst)
    ld de,32
    add hl,de
    ld (be_dst),hl
    ld a,(be_h)
    dec a
    ld (be_h),a
    jp nz,be_row
    ret
be_dst: dw 0
be_spr: dw 0
be_wb: db 0
be_h: db 0
be_shift: db 0
be_col: db 0
be_m: db 0
be_d: db 0
be_pm: db 0
be_pd: db 0
be_om: db 0
be_od: db 0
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


/* ---------------- fonte 3x5 original ---------------- */
struct glyph { char ch; unsigned char rows[5]; };
static const struct glyph font[] = {
    {' ', {0,0,0,0,0}},
    {'0', {7,5,5,5,7}}, {'1', {2,6,2,2,7}}, {'2', {7,1,7,4,7}},
    {'3', {7,1,3,1,7}}, {'4', {5,5,7,1,1}}, {'5', {7,4,7,1,7}},
    {'6', {7,4,7,5,7}}, {'7', {7,1,2,2,2}}, {'8', {7,5,7,5,7}},
    {'9', {7,5,7,1,7}},
    {'A', {2,5,7,5,5}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}}, {'J', {3,1,1,5,2}},
    {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, 
    {'Y', {5,5,2,2,2}}, 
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

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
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

/* ---------------- sprites originais ----------------
 * Desenhos originais convertidos para o formato do blit_even:
 * por linha, pares (mascara, dados), 4 pixels de 2 bits por byte.
 * No demonio o corpo vai em vermelho (3) e e recolorido a cada
 * fase na copia para a RAM; olhos azuis, barriga amarela. */
static const unsigned char demon_data0[] = {
    0xF0,0xF0,0x00,0x00,0x0F,0x0F,0xFC,0xFC,0x00,0x00,0x3F,0x3F,
    0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0x0F,0x0E,0xFF,0xFF,0xF0,0xB0,
    0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x03,0x03,0xFF,0x55,0xC0,0xC0,
    0x00,0x00,0xFF,0xFF,0x00,0x00,0x03,0x03,0xC3,0xC3,0xC0,0xC0,
    0x0F,0x0F,0x00,0x00,0xF0,0xF0,0x3C,0x3C,0x00,0x00,0x3C,0x3C,
};
static const unsigned char demon_data1[] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0xFF,0x00,0x00,
    0x03,0x03,0xFF,0xFF,0xC0,0xC0,0xF3,0xF3,0xFF,0xFF,0xCF,0xCF,
    0xFF,0xFE,0xFF,0xFF,0xFF,0xBF,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,
    0x0F,0x0D,0xFF,0x55,0xF0,0x70,0x03,0x03,0xFF,0xFF,0xC0,0xC0,
    0x03,0x03,0xC3,0xC3,0xC0,0xC0,0x0F,0x0F,0x00,0x00,0xF0,0xF0,
};
static const unsigned char small_data[] = {
    0xF0,0xF0,0x0F,0x0F,0x3F,0x3F,0xFC,0xFC,0xFF,0xFB,0xFF,0xEF,
    0x3F,0x3F,0xFC,0xFC,0x0F,0x0D,0xF0,0x70,0x3C,0x3C,0x3C,0x3C,
};
static const unsigned char mother_data[] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x0F,0x05,0xF0,0x50,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0x5F,
    0xFF,0xF5,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x0F,0x05,0xFF,0xFF,0xFF,0xFF,0xF0,0x50,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x0F,0x00,0xFF,0x00,0xFF,0x00,
    0xFF,0x00,0xFF,0x00,0xF0,0x00,0x00,0x00,0x00,0x00,0xFF,0x00,
    0xFF,0x50,0xFF,0x00,0xFF,0x00,0xFF,0x05,0xFF,0x00,0x00,0x00,
    0x0F,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,
    0xFF,0x00,0xF0,0x00,0x3F,0x03,0xFF,0xC0,0xFF,0x00,0xFF,0x00,
    0xFF,0x00,0xFF,0x00,0xFF,0x03,0xFC,0xC0,0xFF,0x00,0xFF,0x00,
    0xFF,0x05,0xFF,0x55,0xFF,0x55,0xFF,0x50,0xFF,0x00,0xFF,0x00,
    0x3F,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,
    0xFF,0x00,0xFC,0x00,0x0F,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,
    0xFF,0x00,0xFF,0x00,0xFF,0x00,0xF0,0x00,0x00,0x00,0xFF,0x00,
    0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0x00,0x00,
    0x00,0x00,0x0F,0x0F,0x00,0x00,0xF0,0xF0,0x0F,0x0F,0x00,0x00,
    0xF0,0xF0,0x00,0x00,0x00,0x00,0x30,0x30,0xC3,0xC3,0x0C,0x0C,
    0x30,0x30,0xC3,0xC3,0x0C,0x0C,0x00,0x00,
};
static const unsigned char cannon_data[] = {
    0x00,0x00,0x3C,0x14,0x00,0x00,0x00,0x00,0x3C,0x14,0x00,0x00,
    0x00,0x00,0xFF,0x55,0x00,0x00,0x00,0x00,0xFF,0x00,0x00,0x00,
    0x03,0x00,0xFF,0x00,0xC0,0x00,0x0F,0x00,0xFF,0x00,0xF0,0x00,
    0x3F,0x00,0xFF,0xC3,0xFC,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,
    0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
};

static unsigned char spr_demon[2][DEMON_H * 8];
static unsigned char spr_small[SMALL_H * 4];

/* cor do corpo do demonio por fase (ciclo original) */
static const unsigned char demon_colors[4] = {
    COL_RED, COL_GREEN, COL_YELLOW, COL_RED
};

static void recolor(unsigned char *dst, const unsigned char *src,
                    int n, unsigned char body)
{
    int i;
    memcpy(dst, src, n);
    for (i = 1; i < n; i += 2) {        /* so os bytes de dados */
        unsigned char b = dst[i];
        /* m: bit baixo de cada pixel que vale 3 (corpo) */
        unsigned char m = (unsigned char)(b & (b >> 1) & 0x55);
        b &= (unsigned char)~(m | (m << 1));
        if (body & 1) b |= m;
        if (body & 2) b |= (unsigned char)(m << 1);
        dst[i] = b;
    }
}

static void build_demon_sprites(int fase)
{
    unsigned char body = demon_colors[(fase - 1) & 3];
    recolor(spr_demon[0], demon_data0, DEMON_H * 8, body);
    recolor(spr_demon[1], demon_data1, DEMON_H * 8, body);
    recolor(spr_small, small_data, SMALL_H * 4, body);
}

/* ---------------- som (AY-3-8910), efeitos originais ----------
 * Canal A: tons. Ruido no canal C: explosoes. Mixer 0x5C: IOA
 * saida (bit6=1), IOB entrada (bit7=0), tom A ligado, tons B/C
 * desligados, ruido so no C. A varredura da matriz reescreve
 * este mesmo valor no reg7. */
static unsigned char sfx_frames;
static unsigned char sfx_kind; /*1 tiro 2 demonio 3 explosao 4 morte
                        5 vida extra 6 fase 7 nave-mae*/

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
    int i;
    ay_write(7, AY_MIXER);
    for (i = 0; i < 3; i++)
        ay_tone(i, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static const unsigned char sfx_len[8] = {0,7,12,20,44,48,36,16};
static const int sfx_base[8] = {0,180,108,500,574,255,191,284};
static const signed char sfx_step[8] = {0,-22,16,0,-11,4,4,-9};

static void sfx_start(int kind)
{
    /* explosao/morte nao sao cortadas pelo tiro */
    if (sfx_frames > 0 && (sfx_kind == 3 || sfx_kind == 4) &&
        kind == 1)
        return;
    sfx_kind = kind;
    sfx_frames = sfx_len[kind];
}

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
    } else {
        ay_tone(0, sfx_base[sfx_kind] +
                   sfx_step[sfx_kind] * sfx_frames, 11);
        if (sfx_kind == 3 || sfx_kind == 4 || sfx_kind == 7)
            ay_noise(8, sfx_kind == 3 ? 13 : 8);
        else if (sfx_kind == 2)
            ay_noise(10, 6);
    }
}

/* ---------------- estado exposto (smoke le pelo .map) -------- */
int game_state;                 /* 0 titulo 1 jogando 2 fim */
int cannon_x;
unsigned int score;
int lives;
int fase;
int demons_alive;
int kills;
int shots_fired;
int splits_count;
int mothership_on;
int wave_spawned;
int wave_quota;
/* posicoes em ponto fixo 1/16 px, para o smoke posicionar */
int demon_x[MAX_DEMONS], demon_y[MAX_DEMONS];
int shot_x[MAX_SHOTS], shot_y[MAX_SHOTS];
int bolt_x[MAX_BOLTS], bolt_y[MAX_BOLTS];
unsigned char shot_on[MAX_SHOTS], bolt_on[MAX_BOLTS];
int mother_x, mother_hp;

static unsigned int hi_score;
static unsigned int rng_state;
static unsigned char frame_no;
static unsigned char invuln;
static unsigned char fire_cooldown;
static unsigned char drawn_fase;
static unsigned char banner_frames;
static int next_extra;          /* proxima vida extra (pontos) */
static signed char mother_dir;
static unsigned char mother_drop_t, mother_flash;
static unsigned char demon_state[MAX_DEMONS]; /*0 fora 1 entra
    2 tece 3 mergulha 4 sobe 5 explode*/
static unsigned char demon_small[MAX_DEMONS];
static signed char demon_vx[MAX_DEMONS];
static unsigned char demon_base_y[MAX_DEMONS];
static unsigned char demon_timer[MAX_DEMONS]; /* mergulho/tiro */
static signed char bolt_vx[MAX_BOLTS], bolt_vy[MAX_BOLTS];

static unsigned int rng(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* superficie da lua recortada: altura do topo por trecho de 8 px */
static const unsigned char ground_profile[16] = {
    176, 174, 172, 174, 177, 175, 173, 176,
    178, 175, 172, 170, 173, 176, 174, 177
};

static int ground_y(int x)
{
    return ground_profile[x >> 3];   /* x sempre 0..127 */
}

static int cannon_y(void)
{
    return ground_y(cannon_x + CANNON_W / 2) - CANNON_H;
}

/* fundo estatico: fonte unica p/ cena e p/ apagar tiros/raios */
static unsigned char bg_color_at(int x, int y)
{
    if (y < HUD_H)
        return COL_BLUE;
    if (y >= ground_y(x)) {
        /* lua amarela, crateras e sombra vermelhas */
        if (((x * 5 + y * 11) & 63) == 0)
            return COL_RED;             /* cratera */
        return COL_YELLOW;
    }
    return COL_BLUE;
}

static void draw_scene(void)
{
    int x, y;
    /* ceu azul: padrao 0xAA = quatro pixels da cor 2 */
    memset((void *)(0x8000 + HUD_H * 32), 0xAA, (192 - HUD_H) * 32);
    for (x = 0; x < 16; x++) {          /* lua recortada, por trecho */
        int gy = ground_profile[x];
        rect_fast(x * 8, gy, 8, 192 - gy, COL_YELLOW);
        rect_fast(x * 8, gy, 8, 1, COL_RED);    /* borda da crista */
    }
    /* estrelas em posicoes pseudo-aleatorias (LCG proprio) */
    {
        unsigned int s = 12345U;
        int i;
        for (i = 0; i < 90; i++) {
            s = s * 25173U + 13849U;
            x = (s >> 8) & 127;
            s = s * 25173U + 13849U;
            y = HUD_H + 2 + ((s >> 8) & 127);
            if (y < ground_profile[x >> 3] - 4)
                plot(x, y, COL_YELLOW);
        }
    }
    /* crateras e sombra da lua, mesmo criterio de bg_color_at */
    for (x = 0; x < 128; x++) {
        int gy = ground_profile[x >> 3];
        int v = x * 5 + (gy + 1) * 11;
        for (y = gy + 1; y < 192; y++, v += 11)
            if ((v & 63) == 0)
                plot(x, y, COL_RED);
    }
}

/* save-under: bytes da VRAM sob cada entidade grande */
#define NSAVE (1 + MAX_DEMONS + 1)
static unsigned char buf_cannon[5 * CANNON_H];
static unsigned char *save_buf[NSAVE];  /* so o slot 0 (canhao) */
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_wb[NSAVE],
                     save_h[NSAVE], save_on[NSAVE];

static void save_under(int slot, int x, int y, int wb, int h)
{
    int bx = x >> 2, r;
    unsigned char *dst = save_buf[slot];
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx + wb > 32) bx = 32 - wb;
    if (y < 0) y = 0;
    if (y + h > 192) h = 192 - y;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    save_wb[slot] = (unsigned char)wb;
    save_h[slot] = (unsigned char)h;
    save_on[slot] = 1;
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < h; r++, src += 32, dst += wb)
        memcpy(dst, src, wb);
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
    for (r = 0; r < save_h[slot]; r++, dst += 32, src += save_wb[slot])
        memcpy(dst, src, save_wb[slot]);
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 10 > 255 ? 255 : score / 10);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 10 > 255 ? 255 : hi_score / 10);
}

static int hud_score;
static unsigned char hud_lives, hud_fase;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(66, 2, "FASE", COL_GREEN, 1);
        draw_text(98, 2, "VIDAS", COL_GREEN, 1);
        hud_score = -1;
        hud_lives = hud_fase = 255;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 24, 5, COL_BLUE);
        draw_num(28, 2, score, 6, COL_YELLOW);
        mirror_score();
    }
    if ((unsigned char)fase != hud_fase) {
        hud_fase = (unsigned char)fase;
        rect_fast(84, 2, 8, 5, COL_BLUE);
        draw_num(84, 2, (unsigned int)fase, 2, COL_YELLOW);
    }
    if ((unsigned char)lives != hud_lives) {
        hud_lives = (unsigned char)lives;
        rect_fast(98, 8, 28, 5, COL_BLUE);
        for (i = 0; i < lives - 1 && i < 5; i++) {
            rect_fast(98 + i * 6, 8, 4, 2, COL_GREEN);
            rect_fast(98 + i * 6, 10, 4, 2, COL_RED);
        }
    }
}

static void add_score(int points)
{
    score += (unsigned int)points;
    if (score > 60000U)
        score = 60000U;
    if ((int)score >= next_extra) {
        next_extra += 10000;
        if (lives < 6) {
            lives++;
            sfx_start(5);               /* vida extra */
        }
    }
}

/* pontos por demonio crescem com a fase */
static int demon_points(int small)
{
    int base = 10 + (fase - 1) * 10;
    if (base > 100)
        base = 100;
    return small ? base * 2 : base;
}

static int count_alive(void)
{
    int i, n = 0;
    for (i = 0; i < MAX_DEMONS; i++)
        if (demon_state[i] >= 1 && demon_state[i] <= 4)
            n++;
    demons_alive = n;
    return n;
}

static int free_demon_slot(void)
{
    int i;
    for (i = 0; i < MAX_DEMONS; i++)
        if (demon_state[i] == 0)
            return i;
    return -1;
}

static int demon_speed(void)    /* px/quadro em 1/16, cresce c/ fase */
{
    int s = 10 + fase * 3;
    return s > 34 ? 34 : s;
}

static void spawn_demon(int x, int y, int small, int vx)
{
    int i = free_demon_slot();
    if (i < 0)
        return;
    demon_x[i] = x << 4;
    demon_y[i] = y << 4;
    demon_small[i] = small;
    demon_state[i] = small ? 2 : 1;
    demon_vx[i] = (signed char)vx;
    demon_base_y[i] = small ? 78 + (rng() & 31)
                            : 34 + (rng() & 3) * 18;
    demon_timer[i] = 60 + (rng() & 127);
}

static void setup_phase(void)
{
    int i;
    drawn_fase = fase;
    build_demon_sprites(fase);
    for (i = 0; i < MAX_DEMONS; i++)
        demon_state[i] = 0;
    for (i = 0; i < MAX_BOLTS; i++)
        bolt_on[i] = 0;
    for (i = 0; i < MAX_SHOTS; i++)
        shot_on[i] = 0;
    wave_spawned = 0;
    mothership_on = (fase & 1) == 0;    /* fases pares: nave-mae */
    if (mothership_on) {
        wave_quota = 6 + fase;          /* demonios que ela solta */
        mother_x = 48 << 4;
        mother_dir = 1;
        mother_hp = 3 + fase / 2;
        mother_drop_t = 40;
        mother_flash = 0;
    } else {
        int q = 6 + 3 * ((fase + 1) / 2);
        wave_quota = q > 24 ? 24 : q;
        for (i = 0; i < 3; i++) {       /* onda inicial de 3 */
            spawn_demon(14 + i * 40, 16, 0,
                        (i & 1) ? -demon_speed() : demon_speed());
            wave_spawned++;
        }
    }
    count_alive();
}

static void erase_entities(void)
{
    int i, x, y;
    restore_under(0);                   /* canhao sobre a lua */
    if (mothership_on)
        rect_fast(((mother_x >> 4) & ~1) - 1, 18, MOTHER_W + 2, MOTHER_H,
                  COL_BLUE);
    for (i = 0; i < MAX_DEMONS; i++)
        if (demon_state[i] != 0) {
            x = (demon_x[i] >> 4) & ~1;
            y = demon_y[i] >> 4;
            rect_fast(x, y, demon_small[i] ? SMALL_W : DEMON_W,
                      demon_small[i] ? SMALL_H : DEMON_H, COL_BLUE);
        }
    for (i = 0; i < MAX_SHOTS; i++)
        if (shot_on[i])
            rect_fast(shot_x[i] >> 4, shot_y[i] >> 4, 2, 7, COL_BLUE);
    for (i = 0; i < MAX_BOLTS; i++)
        if (bolt_on[i])
            rect_fast(bolt_x[i] >> 4, bolt_y[i] >> 4, 2, 5, COL_BLUE);
}

static void draw_entities(void)
{
    int i, x, y;
    if (mothership_on) {
        x = mother_x >> 4;
        if (!(mother_flash > 0 && (frame_no & 1)))
            blit_even(x & ~1, 18, 8, MOTHER_H, mother_data);
    }
    for (i = 0; i < MAX_DEMONS; i++) {
        if (demon_state[i] == 0)
            continue;
        x = (demon_x[i] >> 4) & ~1;     /* x par: blit mais barato */
        y = demon_y[i] >> 4;
        if (demon_state[i] == 5) {      /* explosao: cruz que abre */
            int r = 8 - demon_timer[i] / 2;
            if (r < 1) r = 1;
            rect_fast(x + 5 - r, y + 4, r * 2, 2, COL_YELLOW);
            rect_fast(x + 5, y + 4 - r / 4, 2, r / 2, COL_RED);
        } else if (demon_small[i]) {
            blit_even(x, y, 2, SMALL_H, spr_small);
        } else {
            blit_even(x, y, 3, DEMON_H,
                      spr_demon[(frame_no >> 2) & 1]);
        }
    }
    for (i = 0; i < MAX_BOLTS; i++)
        if (bolt_on[i]) {
            x = bolt_x[i] >> 4;
            y = bolt_y[i] >> 4;
            rect_fast(x, y, 2, 5, COL_RED);
            rect_fast(x, y + 2, 2, 1, COL_YELLOW);
        }
    for (i = 0; i < MAX_SHOTS; i++)
        if (shot_on[i]) {
            x = shot_x[i] >> 4;
            y = shot_y[i] >> 4;
            rect_fast(x, y, 2, 7, COL_YELLOW);
            rect_fast(x, y, 2, 2, COL_RED);
        }
    if (!(invuln > 0 && ((frame_no >> 2) & 1))) {
        save_under(0, cannon_x - 1, cannon_y() - 1, 4, CANNON_H + 1);
        blit_even(cannon_x, cannon_y(), 3, CANNON_H, cannon_data);
    }
}

static void fire_shot(void)
{
    int i;
    if (fire_cooldown > 0)
        return;
    for (i = 0; i < MAX_SHOTS; i++)
        if (!shot_on[i]) {
            shot_on[i] = 1;
            shot_x[i] = (cannon_x + 5) << 4;
            shot_y[i] = (cannon_y() - 7) << 4;
            shots_fired++;
            fire_cooldown = 7;
            sfx_start(1);
            return;
        }
}

static void demon_shoot(int i)
{
    int b;
    for (b = 0; b < MAX_BOLTS; b++)
        if (!bolt_on[b]) {
            int cx = (demon_x[i] >> 4) + (demon_small[i] ? 3 : 5);
            bolt_on[b] = 1;
            bolt_x[b] = cx << 4;
            bolt_y[b] = ((demon_y[i] >> 4) +
                         (demon_small[i] ? SMALL_H : DEMON_H)) << 4;
            bolt_vy[b] = (signed char)(26 + fase * 2);
            if (bolt_vy[b] > 48) bolt_vy[b] = 48;
            /* mira leve no canhao nas fases avancadas */
            bolt_vx[b] = (signed char)(fase >= 3 ?
                (cannon_x + 6 > cx ? 3 : -3) : 0);
            return;
        }
}

static void kill_demon(int i)
{
    int x = demon_x[i] >> 4, y = demon_y[i] >> 4;
    kills++;
    add_score(demon_points(demon_small[i]));
    demon_state[i] = 5;                 /* explode */
    demon_timer[i] = 14;
    sfx_start(3);
    /* fases avancadas: o demonio grande se divide em dois menores */
    if (!demon_small[i] && fase >= 5) {
        int before = count_alive();
        spawn_demon(clampi(x - 4, 0, 118), y + 4, 1,
                    -(demon_speed() + 8));
        spawn_demon(clampi(x + 6, 0, 118), y + 4, 1,
                    demon_speed() + 8);
        if (count_alive() > before)
            splits_count++;
    }
}

/* devolve 1 se o canhao foi atingido neste passo */
static int update_step(int input)
{
    int i, b, hit = 0;
    int spd = demon_speed();

    /* canhao na superficie da lua */
    if (input & MOVE_LEFT)
        cannon_x -= 2;
    if (input & MOVE_RIGHT)
        cannon_x += 2;
    cannon_x = clampi(cannon_x, 2, 114); /* par: blit_even */
    if (fire_cooldown > 0)
        fire_cooldown--;
    if (input & MOVE_FIRE)
        fire_shot();

    /* tiros do canhao */
    for (i = 0; i < MAX_SHOTS; i++)
        if (shot_on[i]) {
            shot_y[i] -= 72;            /* 4,5 px/passo */
            if (shot_y[i] < (HUD_H << 4))
                shot_on[i] = 0;
        }

    /* nave-mae: cruza o topo soltando demonios */
    if (mothership_on) {
        mother_x += mother_dir * (8 + fase * 2);
        if (mother_x < (2 << 4)) {
            mother_x = 2 << 4;
            mother_dir = 1;
        }
        if (mother_x > ((128 - MOTHER_W - 2) << 4)) {
            mother_x = (128 - MOTHER_W - 2) << 4;
            mother_dir = -1;
        }
        if (mother_flash > 0)
            mother_flash--;
        if (--mother_drop_t <= 0) {
            mother_drop_t = 70 - fase * 3;
            if (mother_drop_t < 34) mother_drop_t = 34;
            if (wave_spawned < wave_quota && count_alive() < 3) {
                spawn_demon((mother_x >> 4) + 8, 34, 0,
                            (rng() & 1) ? spd : -spd);
                wave_spawned++;
            }
        }
    } else if (wave_spawned < wave_quota && count_alive() < 3) {
        /* reposicao da onda: sempre 3 demonios em voo */
        spawn_demon(8 + (int)(rng() & 63) + (int)(rng() & 31), 16, 0,
                    (rng() & 1) ? spd : -spd);
        wave_spawned++;
    }

    /* demonios */
    for (i = 0; i < MAX_DEMONS; i++) {
        int x, y, w;
        if (demon_state[i] == 0)
            continue;
        if (demon_state[i] == 5) {
            if (--demon_timer[i] <= 0)
                demon_state[i] = 0;
            continue;
        }
        w = demon_small[i] ? SMALL_W : DEMON_W;
        if (demon_state[i] == 1) {              /* entrando */
            demon_y[i] += 20;
            demon_x[i] += demon_vx[i];
            if ((demon_y[i] >> 4) >= demon_base_y[i])
                demon_state[i] = 2;
        } else if (demon_state[i] == 2) {       /* tecendo */
            demon_x[i] += demon_vx[i];
            /* sobe e desce em torno da altitude base */
            if (((frame_no + i * 7) & 31) < 16)
                demon_y[i] += 5;
            else
                demon_y[i] -= 5;
            if ((demon_y[i] >> 4) < demon_base_y[i] - 8)
                demon_y[i] += 8;
            if ((demon_y[i] >> 4) > demon_base_y[i] + 8)
                demon_y[i] -= 8;
            if (--demon_timer[i] <= 0) {
                demon_timer[i] = 90 + (rng() & 127);
                if (!demon_small[i] && (rng() & 1))
                    demon_state[i] = 3;         /* mergulha! */
                else if ((demon_y[i] >> 4) < 140)
                    demon_shoot(i);
            }
        } else if (demon_state[i] == 3) {       /* mergulho */
            int cx = (demon_x[i] >> 4) + w / 2;
            demon_y[i] += 22 + fase * 3;
            if (cx < cannon_x + 6)
                demon_x[i] += spd;
            else if (cx > cannon_x + 6)
                demon_x[i] -= spd;
            if ((demon_y[i] >> 4) > 156)
                demon_state[i] = 4;
        } else {                                /* sobe de volta */
            demon_y[i] -= 26;
            demon_x[i] += demon_vx[i];
            if ((demon_y[i] >> 4) <= demon_base_y[i]) {
                demon_state[i] = 2;
                demon_timer[i] = 70 + (rng() & 127);
            }
        }
        /* bordas laterais */
        x = demon_x[i] >> 4;
        if (x < 0) {
            demon_x[i] = 0;
            if (demon_vx[i] < 0) demon_vx[i] = -demon_vx[i];
        }
        if (x > 128 - w) {
            demon_x[i] = (128 - w) << 4;
            if (demon_vx[i] > 0) demon_vx[i] = -demon_vx[i];
        }
        y = demon_y[i] >> 4;
        if (y < HUD_H + 2)
            demon_y[i] = (HUD_H + 2) << 4;
        /* colisao com o canhao: base do demonio na caixa dele */
        if (invuln <= 0 && y + (demon_small[i] ? SMALL_H : DEMON_H)
                > cannon_y() + 2 && y < cannon_y() + CANNON_H &&
            x + w - 2 > cannon_x && x + 2 < cannon_x + CANNON_W)
            hit = 1;
    }

    /* raios dos demonios */
    for (b = 0; b < MAX_BOLTS; b++)
        if (bolt_on[b]) {
            bolt_y[b] += bolt_vy[b];
            bolt_x[b] += bolt_vx[b];
            if ((bolt_x[b] >> 4) < 0 || (bolt_x[b] >> 4) > 126 ||
                (bolt_y[b] >> 4) > ground_y(bolt_x[b] >> 4) - 2)
                bolt_on[b] = 0;
            else if (invuln <= 0 &&
                     (bolt_x[b] >> 4) + 1 > cannon_x &&
                     (bolt_x[b] >> 4) < cannon_x + CANNON_W &&
                     (bolt_y[b] >> 4) + 5 > cannon_y() &&
                     (bolt_y[b] >> 4) < cannon_y() + CANNON_H) {
                bolt_on[b] = 0;
                hit = 1;
            }
        }

    /* tiros x demonios / nave-mae */
    for (i = 0; i < MAX_SHOTS; i++) {
        if (!shot_on[i])
            continue;
        if (mothership_on &&
            (shot_x[i] >> 4) + 1 > (mother_x >> 4) + 2 &&
            (shot_x[i] >> 4) < (mother_x >> 4) + MOTHER_W - 2 &&
            (shot_y[i] >> 4) < 18 + MOTHER_H &&
            (shot_y[i] >> 4) + 7 > 19) {
            shot_on[i] = 0;
            mother_flash = 6;
            if (--mother_hp <= 0) {
                add_score(200 * fase);  /* bonus da nave-mae */
                mothership_on = 0;
                wave_spawned = wave_quota;  /* encerra a fase */
                sfx_start(7);
            } else {
                sfx_start(2);
            }
            continue;
        }
        for (b = 0; b < MAX_DEMONS; b++) {
            int w, h;
            if (demon_state[b] < 1 || demon_state[b] > 4)
                continue;
            w = demon_small[b] ? SMALL_W : DEMON_W;
            h = demon_small[b] ? SMALL_H : DEMON_H;
            if ((shot_x[i] >> 4) + 1 > (demon_x[b] >> 4) &&
                (shot_x[i] >> 4) < (demon_x[b] >> 4) + w &&
                (shot_y[i] >> 4) < (demon_y[b] >> 4) + h &&
                (shot_y[i] >> 4) + 7 > (demon_y[b] >> 4)) {
                shot_on[i] = 0;
                kill_demon(b);
                break;
            }
        }
    }
    count_alive();
    return hit;
}

static void death_animation(void)
{
    int i;
    sfx_start(4);
    for (i = 0; i < 24; i++) {
        int r = i < 8 ? i + 1 : 16 - i / 2;
        int cx = cannon_x + 6, cy = cannon_y() + 5;
        erase_entities();
        draw_entities();
        restore_under(0);               /* sem o canhao */
        rect_fast(cannon_x, cannon_y(), CANNON_W, CANNON_H,
                  COL_BLUE);
        rect_fast(cx - r, cy - 1, r * 2, 2, COL_YELLOW);
        rect_fast(cx - 1, cy - r / 2, 2, r, COL_RED);
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
    draw_scene();
    draw_hud(1);
}

static int play_game(void)
{
    unsigned int last_ticks = ticks;

    score = 0;
    lives = 3;
    fase = 1;
    kills = 0;
    shots_fired = 0;
    splits_count = 0;
    next_extra = 10000;
    cannon_x = 58;
    invuln = 0;
    fire_cooldown = 0;
    rng_state = (unsigned int)(ticks * 977U + 12345U);
    setup_phase();
    draw_scene();
    draw_hud(1);
    banner_frames = 24;

    while (lives > 0) {
        int input, dt, step, hit = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;

        if (fase != drawn_fase) {       /* transicao/poke externo */
            setup_phase();
            draw_scene();
            draw_hud(1);
            banner_frames = 24;
        }
        input = read_input();
        erase_entities();

        if (banner_frames > 0) {
            banner_frames--;
            draw_entities();
            if (banner_frames == 23) {
                draw_text(38, 84, "FASE", COL_YELLOW, 2);
                draw_num(74, 87, (unsigned int)fase, 2, COL_YELLOW);
                if (mothership_on)
                    draw_text_c(98, "NAVE-MAE!", COL_YELLOW, 1);
                else if (fase >= 5)
                    draw_text_c(98, "ELES SE DIVIDEM!", COL_YELLOW, 1);
            }
            if (banner_frames == 0)
                rect_fast(24, 80, 80, 28, COL_BLUE); /* apaga texto */
            sfx_tick(dt);
            frame_wait();
            continue;
        }

        for (step = 0; step < dt && !hit; step++) {
            hit = update_step(input);
            if (invuln > 0)
                invuln--;
        }

        if (hit) {
            lives--;
            draw_entities();
            draw_hud(0);
            death_animation();
            if (lives <= 0)
                return 0;
            /* renasce: raios somem, demonios voltam ao alto */
            {
                int i;
                for (i = 0; i < MAX_BOLTS; i++)
                    bolt_on[i] = 0;
                for (i = 0; i < MAX_DEMONS; i++)
                    if (demon_state[i] >= 1 && demon_state[i] <= 4) {
                        demon_y[i] = demon_base_y[i] << 4;
                        demon_state[i] = 2;
                        demon_timer[i] = 80 + (rng() & 127);
                    }
            }
            cannon_x = 58;
            invuln = 90;
            last_ticks = ticks;
            continue;
        }

        /* fim da fase: cota abatida e ceu limpo */
        if (wave_spawned >= wave_quota && demons_alive == 0) {
            int i, exploding = 0;
            for (i = 0; i < MAX_DEMONS; i++)
                if (demon_state[i] == 5)
                    exploding = 1;
            if (!exploding) {
                fase++;
                sfx_start(6);
                setup_phase();
                draw_scene();
                draw_hud(1);
                banner_frames = 24;
                continue;
            }
        }

        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    return 0;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    int i;
    fase = 1;
    score = 0;
    lives = 3;
    build_demon_sprites(1);
    for (i = 0; i < MAX_DEMONS; i++)
        demon_state[i] = 0;
    for (i = 0; i < MAX_BOLTS; i++)
        bolt_on[i] = 0;
    for (i = 0; i < MAX_SHOTS; i++)
        shot_on[i] = 0;
    mothership_on = 0;
    invuln = 0;
    cannon_x = 58;
    draw_scene();
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    draw_text_c(20, "DEMON", COL_RED, 3);
    draw_text_c(18, "DEMON", COL_YELLOW, 3);
    draw_text_c(38, "ATTACK", COL_RED, 3);
    draw_text_c(36, "ATTACK", COL_YELLOW, 3);
    draw_text_c(56, "MC-1000", COL_GREEN, 2);
    /* tres demonios de vitrine */
    spawn_demon(8, 72, 0, 10);
    spawn_demon(56, 66, 0, -10);
    spawn_demon(104, 72, 0, 10);
    draw_entities();
    draw_text_c(106, "O P MOVE  M ATIRA", COL_GREEN, 1);
    draw_text_c(126, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(30, 136, "RECORDE", COL_GREEN, 1);
        draw_num(62, 136, hi_score, 6, COL_YELLOW);
    }
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    game_state = 0;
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
        if ((frame_no & 3) == 0) {      /* asas batem na vitrine */
            erase_entities();
            draw_entities();
        }
        if ((frame_no & 15) == 0) {
            rect_fast(8, 146, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(147, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    game_state = 2;
    erase_entities();
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(64, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 86, "PONTOS", COL_GREEN, 1);
    draw_num(58, 86, score, 6, COL_YELLOW);
    draw_text(30, 96, "DEMONIOS", COL_GREEN, 1);
    draw_num(66, 96, (unsigned int)kills, 3, COL_YELLOW);
    draw_text(30, 106, "RECORDE", COL_GREEN, 1);
    draw_num(62, 106, hi_score, 6, COL_YELLOW);
    draw_text_c(120, "FOGO VOLTA", COL_GREEN, 1);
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
    int i;
    hi_score = 0;
    save_buf[0] = buf_cannon;
    (void)i;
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
        game_state = 1;
        play_game();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

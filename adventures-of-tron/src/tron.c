/*
 * ADVENTURES OF TRON MC-1000 - conversao homebrew para o
 * CCE MC-1000
 * -----------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica dos quatro andares
 * da grade: coletar os bits de E/S que aparecem um de cada vez
 * nos andares, usando os elevadores dos pocos laterais e o
 * pulo (que alcanca o andar de cima e salta os inimigos),
 * desviando dos reconhecedores que patrulham e dos tanques
 * Grid Bugs, que atiram. Completar o conjunto de 6 bits avanca
 * de nivel, com inimigos e elevadores mais rapidos. Nenhum
 * codigo, desenho ou som do cartucho original (nem arte do
 * filme) foi copiado; codigo, desenhos e sons sao originais.
 * Conjunto MC 1000 Software, pedido de Marcelo Coelho Silva.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Mario Bros./
 * Keystone Kapers MC-1000): modo de jogo (gaming mode) com
 * fita -subtype=gaming/TLOAD, pagina de variaveis 0x0100-
 * 0x01FF reinicializada, placar espelhado, IRQ da ROM nao
 * encadeada, IRQ propria de 368 Hz, matriz direta pelo
 * AY-3-8910 com reg7 reescrito a cada varredura, modo de
 * entrada por quem comeca, desenho incremental com save-under
 * e dt compensado.
 *
 * Video CG6 (128x192, 4 cores, CSS=0: verde/amarelo/azul/
 * vermelho), porta 0x80=0x98, VRAM em 0x8000. CG6 e o modo
 * certo: a leitura do jogo e distinguir de relance o heroi
 * (verde/amarelo com disco vermelho), os reconhecedores
 * (vermelhos, em arco), os Grid Bugs (tanques amarelos), o
 * bit de E/S piscando e os elevadores verdes sobre o azul da
 * grade. O RG6/HGR (256x192, 2 cores) daria resolucao
 * horizontal que a cena de tela unica nao pede e apagaria
 * justamente essa leitura por cor. Sem duvida entre os modos.
 */
#include <stdint.h>
#include <string.h>
#include <arch/z80.h>
#define MOVE_RIGHT 1
#define MOVE_LEFT 2
#define MOVE_DOWN 4
#define MOVE_UP 8
#define MOVE_FIRE 16
#define COL_GREEN 0
#define COL_YELLOW 1
#define COL_BLUE 2
#define COL_RED 3
static void rect_fast(int x, int y, int w, int h, unsigned char c);
/* plot/rect/rect_fast em assembly, reaproveitados do Freeway v2 */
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
    {'J', {7,1,1,5,2}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'R', {6,5,6,5,5}}, {'S', {3,4,2,1,6}},
    {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}}, {'V', {5,5,5,5,2}},
    {'W', {5,5,7,7,5}}, {'Y', {5,5,2,2,2}},
    {'F', {7,4,6,4,4}}, {'K', {5,5,6,5,5}},
    {'Q', {2,5,5,6,3}}, {'X', {5,5,2,5,5}}, {'Z', {7,1,2,4,7}},
    {'-', {0,0,7,0,0}}, {0, {0,0,0,0,0}}
};

static void draw_text(int x, int y, const char *s, unsigned char c, int scale)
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
                        rect_fast(x + col, y + r, 1, 1, c);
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

static void draw_num(int x, int y, unsigned int value, int digits, unsigned char c)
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

/* sprites originais 12x12 (bugs 12x8, bits/tiro 8x8) */
static const unsigned char spr_hero1[] = {0xAA,0x00,0xAA,0xA8,0x55,0x2A,0xA8,0x41,0x2A,0xAA,0x00,0xAA,0xA0,0x55,0x0A,0x82,0x7D,0x82,0x82,0x55,0x82,0xAA,0x00,0xAA,0xA8,0x28,0x2A,0xA0,0xAA,0x0A,0xA0,0xAA,0x82,0x96,0xAA,0xA5}; /* 12x12 */
static const unsigned char spr_hero2[] = {0xAA,0x00,0xAA,0xA8,0x55,0x2A,0xA8,0x41,0x2A,0xAA,0x00,0xAA,0xA0,0x55,0x0A,0x82,0x7D,0x82,0x82,0x55,0x82,0xAA,0x00,0xAA,0xAA,0x00,0xAA,0xA8,0x28,0x2A,0xAA,0x00,0xAA,0xA9,0x69,0x6A}; /* 12x12 */
static const unsigned char spr_hero_jump[] = {0x82,0x00,0x82,0x81,0x55,0x42,0xA8,0x41,0x2A,0xAA,0x00,0xAA,0xA0,0x55,0x0A,0xA9,0xF6,0xAA,0xA9,0x56,0xAA,0xAA,0x00,0xAA,0xA8,0x28,0x2A,0xA0,0xAA,0x0A,0xA5,0xAA,0x5A,0xAA,0xAA,0xAA}; /* 12x12 */
static const unsigned char spr_recog1[] = {0xBF,0xFF,0xFE,0xFF,0xAA,0xFF,0xFE,0x96,0xBF,0xFA,0x96,0xAF,0xFA,0xAA,0xAF,0xFE,0xAA,0xBF,0xBF,0xAA,0xFE,0xBE,0xAA,0xBE,0xBE,0xAA,0xBE,0xBE,0xAA,0xBE,0xFE,0xAA,0xBF,0xFF,0xAA,0xFF}; /* 12x12 */
static const unsigned char spr_recog2[] = {0xBF,0xFF,0xFE,0xFF,0xAA,0xFF,0xFE,0xAA,0xBF,0xFA,0x55,0xAF,0xFA,0x96,0xAF,0xFE,0xAA,0xBF,0xBF,0xAA,0xFE,0xBE,0xAA,0xBE,0xBE,0xAA,0xBE,0xBE,0xAA,0xBE,0xFE,0xAA,0xBF,0xFF,0xAA,0xFF}; /* 12x12 */
static const unsigned char spr_bug1[] = {0xAA,0xBE,0xAA,0xAA,0xFF,0xAA,0xA9,0x55,0x6A,0xA5,0x55,0x5A,0x97,0x55,0xD6,0x55,0x55,0x55,0x80,0x00,0x02,0x22,0x28,0x88}; /* 12x8 */
static const unsigned char spr_bug2[] = {0xAA,0xBE,0xAA,0xAA,0xFF,0xAA,0xA9,0x55,0x6A,0xA5,0x55,0x5A,0x97,0x55,0xD6,0x55,0x55,0x55,0x80,0x00,0x02,0x88,0xAA,0x22}; /* 12x8 */
static const unsigned char spr_bit0[] = {0xAB,0xEA,0xAF,0xFA,0xA9,0x6A,0xA9,0x6A,0xA9,0x6A,0xA0,0x0A,0x80,0x02,0x00,0x00}; /* 8x8 */
static const unsigned char spr_bit1[] = {0xA5,0x5A,0x9A,0xA6,0x6B,0xE9,0x6E,0xB9,0x6E,0xB9,0x6B,0xE9,0x9A,0xA6,0xA5,0x5A}; /* 8x8 */
static const unsigned char spr_bit2[] = {0x88,0xA2,0x00,0x00,0x15,0x54,0x1D,0x74,0x15,0x54,0x1F,0xF4,0x00,0x00,0x88,0xA2}; /* 8x8 */
static const unsigned char spr_bolt[] = {0xAA,0xAA,0xAA,0xAA,0xA5,0x5A,0x7F,0xFD,0xA5,0x5A,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA}; /* 8x8 */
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
    ld e,b
    ld d,0
    ld hl,(bs_spr)
    add hl,de
    ld a,(hl)
    ld (bs_d),a
    xor $AA
    ld b,a
    srl a
    or b
    and $55
    ld b,a
    sla a
    or b
    ld (bs_m),a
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
static int sfx_frames;
/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: respingo/queda.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
#define AY_MIXER 0x5C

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
/* sons AY originais: 1 pulo/descida 2 bit 3 morte 4 nivel
 * 5 tiro do grid bug 6 elevador 7 vida extra.
 * periodo = base + t*passo (t conta para baixo). */
static int sfx_kind;
static const unsigned char sfx_len[8] =
    { 0, 12, 16, 44, 40, 10, 14, 30 };
static const unsigned char sfx_base[8] =
    { 0, 6, 14, 87, 8, 40, 20, 8 };
static const signed char sfx_step[8] =
    { 0, 20, -6, -18, 4, -24, -10, 4 };
static void sfx_start(int kind)
{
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
        return;
    }
    ay_tone(0, sfx_base[sfx_kind] * 10 +
            sfx_frames * sfx_step[sfx_kind],
            11);
    if (sfx_kind == 3)
        ay_noise(8, 8);
}

/* ---------------- estado (smoke le pelo .map) ------------------ */
#define EN_MAX 4
#define BITS_PER_LEVEL 6
int hero_x, hero_y;
int hero_fx, hero_fy, hero_vx, hero_vy;
unsigned int score;
signed char lives, level;
signed char bits_collected, bit_on, bit_floor, riding;
int bit_x;
unsigned char jumps_count, drops_count, deaths, bits_total;
unsigned char levels_completed, elev_rides, bolts_fired;
int elev_fy[2];
signed char elev_dir[2];
int en_fx[EN_MAX];
signed char en_floor[EN_MAX], en_dir[EN_MAX], en_type[EN_MAX];
signed char bolt_on;
int bolt_fx, bolt_fy, bolt_vx;

static unsigned int hi_score;
static int facing, grounded, invuln, respawn_t, enter_block;
static int frame_no, prev_input, bit_timer, bolt_cool, level_done;
static unsigned int next_extra, rng_state, jump_over_mask;
static const unsigned char floor_y[4] = { 48, 84, 120, 156 };
static const unsigned char elev_x[2] = { 2, 110 };
/* Indexar floor_y pelo andar guardado em signed char direto o
   sccz80 miscompila (devolve o endereco, nao o valor): passar
   o andar por variavel int nestes ajudantes. */
static int en_floor_y(int i)
{
    int fl = en_floor[i];
    return floor_y[fl];
}
static int bit_floor_y(void)
{
    int fl = bit_floor;
    return floor_y[fl];
}

static int rnd(int n)
{
    rng_state = rng_state * 25173U + 13849U;
    return (int)((rng_state >> 8) % (unsigned int)n);
}
static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}
static int absi(int v) { return v < 0 ? -v : v; }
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
        if (lives < 6)
            lives++;
        sfx_start(7);
    }
    mirror_score();
}

/* ------------- desenho incremental com save-under -------------- */
#define NSLOT 7
static unsigned char save_buf[NSLOT][48];
static unsigned char save_bx[NSLOT], save_y[NSLOT], save_on[NSLOT];
static unsigned char drawn_x[NSLOT], drawn_y[NSLOT], drawn_fr[NSLOT];

static void slot_erase(int slot)
{
    int r;
    unsigned char *dst;
    const unsigned char *src = save_buf[slot];
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    dst = (unsigned char *)(0x8000 + save_y[slot] * 32 + save_bx[slot]);
    for (r = 0; r < 12; r++, dst += 32, src += 4)
        memcpy(dst, src, 4);
}
static void slot_draw(int slot, int x, int y, int wb, int h,
                      const unsigned char *spr, int mirror, int fr)
{
    int bx, r;
    unsigned char *dst;
    const unsigned char *src;
    if (save_on[slot] && drawn_x[slot] == x && drawn_y[slot] == y &&
        drawn_fr[slot] == fr)
        return;                          /* nada mudou: nao redesenha */
    slot_erase(slot);
    x = clampi(x, 0, 120);
    y = clampi(y, 14, 180);
    bx = x >> 2;
    if (bx > 28) bx = 28;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    save_on[slot] = 1;
    dst = save_buf[slot];
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < 12; r++, src += 32, dst += 4)
        memcpy(dst, src, 4);
    blit_sprite(x, y, wb, h, spr, mirror);
    drawn_x[slot] = x;
    drawn_y[slot] = y;
    drawn_fr[slot] = fr;
}
static void erase_all(void)
{
    int i;
    for (i = NSLOT - 1; i >= 0; i--)
        slot_erase(i);
}

/* ------------------------- cenario ----------------------------- */
static int hud_score;
static signed char hud_lives, hud_level, hud_bits;
static const unsigned char *const bit_spr[3] =
    { spr_bit0, spr_bit1, spr_bit2 };
static void hud_num(int x, int val, int digits)
{
    rect_fast(x, 8, digits * 4, 5, COL_BLUE);
    draw_num(x, 8, (unsigned int)val, digits, COL_YELLOW);
}
static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, 14, COL_BLUE);
        rect_fast(0, 13, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(40, 2, "VIDAS", COL_GREEN, 1);
        draw_text(72, 2, "NIVEL", COL_GREEN, 1);
        draw_text(104, 2, "BITS", COL_GREEN, 1);
        hud_score = -1;
        hud_lives = hud_level = hud_bits = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        hud_num(2, (int)score, 6);
        mirror_score();
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(40, 8, 24, 5, COL_BLUE);
        for (i = 0; i < lives && i < 6; i++) {
            rect_fast(40 + i * 4, 8, 3, 2, COL_GREEN);
            rect_fast(40 + i * 4, 10, 3, 2, COL_YELLOW);
        }
    }
    if (level != hud_level) {
        hud_level = level;
        hud_num(72, level, 2);
    }
    if (bits_collected != hud_bits) {
        hud_bits = bits_collected;
        hud_num(104, bits_collected, 1);
        draw_text(109, 8, "DE6", COL_GREEN, 1);
    }
}
static void draw_floor_slab(int f, int x, int w)
{
    int dx;
    rect_fast(x, floor_y[f], w, 4, COL_YELLOW);
    rect_fast(x, floor_y[f], w, 1, COL_GREEN);
    for (dx = x + 4; dx < x + w - 3; dx += 10)
        rect_fast(dx, floor_y[f] + 2, 4, 1, COL_RED);
}
static void draw_bits_strip(void)
{
    int i, x;
    rect_fast(0, 164, 128, 14, COL_BLUE);
    draw_text(2, 168, "BITS", COL_GREEN, 1);
    for (i = 0; i < BITS_PER_LEVEL; i++) {
        x = 26 + i * 16;
        rect_fast(x, 165, 12, 12, COL_GREEN);
        rect_fast(x + 1, 166, 10, 10, COL_BLUE);
        if (i < bits_collected)
            blit_sprite(x + 2, 167, 2, 8, bit_spr[i % 3], 0);
        else
            rect_fast(x + 5, 170, 2, 2, COL_GREEN);
    }
}
static int drawn_elev_y[2];
static void draw_elevator(int i, int force)
{
    int x = elev_x[i], fy = elev_fy[i] >> 4, top = fy - 18, f;
    if (!force && drawn_elev_y[i] == fy)
        return;
    if (drawn_elev_y[i] >= 0) {          /* apaga a cabine antiga */
        int ot = drawn_elev_y[i] - 18;
        rect_fast(x, ot, 16, 21, COL_BLUE);
        for (f = 0; f < 4; f++)
            if (floor_y[f] >= ot && floor_y[f] <= ot + 20)
                draw_floor_slab(f, x, 16);
        rect_fast(x - 2, ot, 2, 21, COL_GREEN);   /* trilhos */
        rect_fast(x + 16, ot, 2, 21, COL_GREEN);
    }
    rect_fast(x, top, 16, 2, COL_GREEN);          /* teto */
    rect_fast(x, top, 2, 18, COL_GREEN);          /* laterais */
    rect_fast(x + 14, top, 2, 18, COL_GREEN);
    rect_fast(x + 4, top + 3, 8, 1, COL_YELLOW);  /* luz da cabine */
    rect_fast(x + 7, top + 5, 2, 11, COL_YELLOW); /* fresta da porta */
    rect_fast(x, fy, 16, 3, COL_YELLOW);          /* piso */
    rect_fast(x, fy, 16, 1, COL_RED);
    drawn_elev_y[i] = fy;
}
static void draw_scene(void)
{
    int f;
    erase_all();
    draw_hud(1);
    rect_fast(0, 14, 128, 178, COL_BLUE);          /* grade */
    for (f = 0; f < 4; f++)
        draw_floor_slab(f, 0, 128);
    rect_fast(0, 30, 2, 130, COL_GREEN);           /* pocos */
    rect_fast(18, 30, 2, 130, COL_GREEN);
    rect_fast(108, 30, 2, 130, COL_GREEN);
    rect_fast(126, 30, 2, 130, COL_GREEN);
    draw_bits_strip();
    drawn_elev_y[0] = drawn_elev_y[1] = -1;
    draw_elevator(0, 1);
    draw_elevator(1, 1);
}
static void draw_entities(void)
{
    int i, frame = (frame_no >> 3) & 1;
    if (riding >= 0)
        slot_erase(0);                  /* cabine redesenha embaixo */
    if (bolt_on)
        slot_erase(6);
    draw_elevator(0, 0);
    draw_elevator(1, 0);
    if (respawn_t <= 0 && !(invuln > 0 && (frame_no & 2)))
        slot_draw(0, hero_x,
                  hero_y - (grounded >= 0 && hero_vx && frame ? 1 : 0),
                  3, 12,
                  grounded < 0 && riding < 0 ? spr_hero_jump :
                      (frame ? spr_hero2 : spr_hero1),
                  facing < 0,
                  (grounded < 0 && riding < 0 ? 4 : frame) +
                  (facing < 0) * 2);
    else
        slot_erase(0);
    for (i = 0; i < EN_MAX; i++) {
        int ex = en_fx[i] >> 4;
        if (en_type[i] == 0)
            slot_draw(1 + i, ex, en_floor_y(i) - 12, 3, 12,
                      frame ? spr_recog2 : spr_recog1, en_dir[i] < 0,
                      frame + (en_dir[i] < 0) * 2);
        else
            slot_draw(1 + i, ex, en_floor_y(i) - 8, 3, 8,
                      frame ? spr_bug2 : spr_bug1, en_dir[i] < 0,
                      8 + frame + (en_dir[i] < 0) * 2);
    }
    if (bit_on && (frame_no & 16) == 0)
        slot_draw(5, bit_x, bit_floor_y() - 10, 2, 8,
                  bit_spr[bits_collected % 3], 0,
                  bits_collected % 3);
    else
        slot_erase(5);
    if (bolt_on)
        slot_draw(6, bolt_fx >> 4, bolt_fy >> 4, 2, 8,
                  spr_bolt, bolt_vx < 0, frame);
    else
        slot_erase(6);
}

/* ------------------------- mecanicas --------------------------- */
static void spawn_bit(void)
{
    int tries, i, ok;
    for (tries = 0; tries < 12; tries++) {
        bit_floor = rnd(4);
        bit_x = 26 + rnd(68);
        ok = 1;
        for (i = 0; i < EN_MAX; i++)
            if (en_floor[i] == bit_floor)
                if (absi((en_fx[i] >> 4) - bit_x) < 20)
                    ok = 0;
        if (ok)
            break;
    }
    bit_on = 1;
}
static void respawn_player(void)
{
    hero_fx = 58 << 4;
    hero_fy = (156 - 12) << 4;
    hero_x = 58;
    hero_y = 156 - 12;
    hero_vx = hero_vy = 0;
    facing = 1;
    grounded = 3;
    riding = -1;
    invuln = 90;
    respawn_t = 0;
    enter_block = 0;
}
static void kill_player(void)
{
    if (respawn_t > 0 || invuln > 0)
        return;
    deaths++;
    lives--;
    sfx_start(3);
    slot_erase(0);
    riding = -1;
    respawn_t = lives <= 0 ? -1 : 60;
}
static void start_level(void)
{
    static const signed char en_floor0[EN_MAX] = { 0, 2, 1, 3 };
    static const signed char en_x0[EN_MAX] = { 30, 84, 84, 24 };
    static const signed char en_dir0[EN_MAX] = { 1, -1, -1, 1 };
    int i;
    for (i = 0; i < EN_MAX; i++) {
        en_type[i] = i < 2 ? 0 : 1;     /* 2 reconhecedores, 2 bugs */
        en_floor[i] = en_floor0[i];
        en_fx[i] = en_x0[i] << 4;
        en_dir[i] = en_dir0[i];
    }
    elev_fy[0] = 156 << 4;
    elev_dir[0] = -1;
    elev_fy[1] = 48 << 4;
    elev_dir[1] = 1;
    bits_collected = 0;
    bolt_on = 0;
    bolt_cool = 120;
    level_done = 0;
    respawn_player();
    invuln = 60;
    spawn_bit();
    draw_scene();
    draw_hud(0);
}
static void step_elevators(void)
{
    int i, speed = 8 + clampi(level - 1, 0, 4);
    for (i = 0; i < 2; i++) {
        elev_fy[i] += elev_dir[i] * speed;
        if (elev_fy[i] <= 48 << 4) {
            elev_fy[i] = 48 << 4;
            elev_dir[i] = 1;
        }
        if (elev_fy[i] >= 156 << 4) {
            elev_fy[i] = 156 << 4;
            elev_dir[i] = -1;
        }
    }
}
static int near_floor(int fy)
{
    int f;
    for (f = 0; f < 4; f++)
        if (absi(fy - floor_y[f]) <= 4)
            return f;
    return -1;
}
static void step_player(int input, int edge)
{
    int dir = 0, prev_feet, feet, f;
    if (respawn_t > 0) {
        if (--respawn_t == 0)
            respawn_player();
        return;
    }
    if (respawn_t < 0)
        return;
    if (invuln > 0) invuln--;
    if (enter_block > 0) enter_block--;
    if (input & MOVE_LEFT) dir = -1;
    if (input & MOVE_RIGHT) dir = 1;
    if (riding >= 0) {                  /* dentro da cabine */
        int i = riding;
        hero_fx = (elev_x[i] + 2) << 4;
        hero_fy = (elev_fy[i] >> 4) - 12;
        hero_fy <<= 4;
        hero_vx = hero_vy = 0;
        hero_x = hero_fx >> 4;
        hero_y = hero_fy >> 4;
        if (edge & (MOVE_LEFT | MOVE_RIGHT)) {
            f = near_floor(elev_fy[i] >> 4);
            if (f >= 0) {               /* sai no andar alinhado */
                riding = -1;
                grounded = f;
                hero_fy = (floor_y[f] - 12) << 4;
                hero_y = floor_y[f] - 12;
                hero_fx += dir * 8 << 4;
                hero_vx = dir * 12;
                facing = dir;
                enter_block = 45;       /* nao reentra na hora */
            }
        }
        return;
    }
    if (dir) {
        hero_vx += dir * (grounded >= 0 ? 3 : 1);
        facing = dir;
    } else if (grounded >= 0) {
        if (hero_vx > 0) hero_vx = hero_vx > 2 ? hero_vx - 2 : 0;
        if (hero_vx < 0) hero_vx = hero_vx < -2 ? hero_vx + 2 : 0;
    }
    hero_vx = clampi(hero_vx, -26, 26);
    if (grounded >= 0) {
        if (enter_block == 0) {         /* entrar no elevador */
            int i;
            for (i = 0; i < 2; i++)
                if (absi(hero_x + 6 - (elev_x[i] + 8)) <= 7)
                    if (absi((elev_fy[i] >> 4) -
                             floor_y[grounded]) <= 3) {
                        riding = i;
                        grounded = -1;
                        elev_rides++;
                        sfx_start(6);
                        return;
                    }
        }
        if ((edge & MOVE_DOWN) && grounded < 3) {
            grounded = -1;              /* desce pelo piso */
            hero_fy += 4 << 4;
            hero_vy = 20;
            drops_count++;
            sfx_start(1);
        } else if (edge & (MOVE_FIRE | MOVE_UP)) {
            grounded = -1;              /* pulo: alcanca o andar
                                           de cima ou salta o
                                           reconhecedor */
            hero_vy = -88;
            jumps_count++;
            jump_over_mask = 0;
            sfx_start(1);
        }
    }
    prev_feet = (hero_fy >> 4) + 12;
    if (grounded < 0) {
        hero_vy += 6;
        if (hero_vy > 72) hero_vy = 72;
    }
    hero_fx += hero_vx;
    hero_fy += hero_vy;
    hero_fx = clampi(hero_fx, 2 << 4, 114 << 4);
    if ((hero_fy >> 4) < 16) {
        hero_fy = 16 << 4;
        if (hero_vy < 0) hero_vy = 0;
    }
    hero_x = hero_fx >> 4;
    hero_y = hero_fy >> 4;
    if (grounded >= 0) {
        hero_y = floor_y[grounded] - 12;
        hero_fy = hero_y << 4;
        return;
    }
    feet = hero_y + 12;
    if (hero_vy >= 0)
        for (f = 0; f < 4; f++)
            if (prev_feet <= floor_y[f] + 2 && feet >= floor_y[f]) {
                grounded = f;           /* pousou (piso de mao
                                           unica, vindo de baixo
                                           ou de cima) */
                hero_vy = 0;
                hero_y = floor_y[f] - 12;
                hero_fy = hero_y << 4;
                jump_over_mask = 0;
                return;
            }
    if (feet >= 156) {                  /* rede de seguranca */
        grounded = 3;
        hero_vy = 0;
        hero_y = 144;
        hero_fy = hero_y << 4;
    }
}
static int enemy_speed(int i)
{
    if (en_type[i] == 0)                /* reconhecedor */
        return clampi(10 + level * 2, 12, 24);
    return clampi(6 + level, 7, 15);    /* grid bug (tanque) */
}
static void step_enemies(void)
{
    int i, x;
    for (i = 0; i < EN_MAX; i++) {
        en_fx[i] += en_dir[i] * enemy_speed(i);
        x = en_fx[i] >> 4;
        if (x <= 22 && en_dir[i] < 0) {
            en_dir[i] = 1;
            if (en_type[i] == 0 && rnd(3) == 0)
                en_floor[i] = clampi(en_floor[i] +
                    (rnd(2) ? 1 : -1), 0, 3);
        }
        if (x >= 94 && en_dir[i] > 0) {
            en_dir[i] = -1;
            if (en_type[i] == 0 && rnd(3) == 0)
                en_floor[i] = clampi(en_floor[i] +
                    (rnd(2) ? 1 : -1), 0, 3);
        }
        en_fx[i] = clampi(en_fx[i], 22 << 4, 94 << 4);
    }
    /* grid bug atira se estiver no andar do jogador */
    if (bolt_cool > 0)
        bolt_cool--;
    if (!bolt_on && bolt_cool == 0 && respawn_t == 0 && riding < 0)
        for (i = 2; i < EN_MAX; i++)
            if (grounded == en_floor[i])
                if (absi((en_fx[i] >> 4) - hero_x) > 28) {
                    bolt_on = 1;
                    bolts_fired++;
                    bolt_fx = ((en_fx[i] >> 4) + 2) << 4;
                    bolt_fy = (en_floor_y(i) - 7) << 4;
                    bolt_vx = hero_x > (en_fx[i] >> 4) ? 30 : -30;
                    bolt_cool = clampi(170 - level * 12, 80, 170);
                    sfx_start(5);
                    break;
                }
    if (bolt_on) {
        bolt_fx += bolt_vx;
        if ((bolt_fx >> 4) < 4 || (bolt_fx >> 4) > 116)
            bolt_on = 0;
    }
}
static void collisions(void)
{
    int i, ex, ey, eh;
    if (respawn_t != 0)
        return;
    if (bit_on && riding < 0 &&
        absi(hero_x - bit_x) < 10 &&
        absi(hero_y - (bit_floor_y() - 10)) < 12) {
        bit_on = 0;
        bits_collected++;
        bits_total++;
        add_score((unsigned int)(100 * bits_collected));
        sfx_start(2);
        erase_all();
        draw_bits_strip();
        if (bits_collected >= BITS_PER_LEVEL)
            level_done = 1;
        else
            bit_timer = 45;
    }
    for (i = 0; i < EN_MAX; i++) {
        ex = en_fx[i] >> 4;
        eh = en_type[i] == 0 ? 12 : 8;
        ey = en_floor_y(i) - eh;
        /* ifs separados: condicao composta aqui o sccz80
           miscompilava e a colisao nunca disparava */
        if (grounded < 0)
            if (riding < 0)
                if (!(jump_over_mask & (1U << i)))
                    if (absi(hero_x - ex) < 8)
                        if (hero_y + 12 <= ey + 4) {
                            jump_over_mask |= 1U << i;
                            add_score(50);  /* saltou por cima */
                        }
        if (absi(hero_x - ex) < 9)
            if (absi(hero_y - ey) < 9) {
                kill_player();
                return;
            }
    }
    if (bolt_on && absi(hero_x - (bolt_fx >> 4)) < 9 &&
        absi(hero_y + 4 - (bolt_fy >> 4)) < 8) {
        bolt_on = 0;
        kill_player();
    }
}
static int play_game(void)
{
    int input, edge;
    unsigned int last_ticks;
    score = 0;
    lives = 3;
    level = 1;
    jumps_count = drops_count = deaths = bits_total = 0;
    levels_completed = elev_rides = bolts_fired = 0;
    next_extra = 10000U;
    rng_state = (unsigned int)(ticks * 2654435761U >> 8) | 1U;
    start_level();
    draw_entities();
    prev_input = 0xFFFF;
    last_ticks = ticks;
    for (;;) {
        int dt, s;
        input = read_input();
        edge = input & ~prev_input;
        prev_input = input;
        dt = (int)(ticks - last_ticks) / 12;
        last_ticks = ticks;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;             /* dt compensado */
        for (s = 0; s < dt; s++) {
            frame_no++;
            step_elevators();
            step_player(input, s == 0 ? edge : 0);
            step_enemies();
            if (!bit_on && !level_done && --bit_timer <= 0)
                spawn_bit();
            collisions();
            if (respawn_t < 0)
                return 0;
            if (level_done) {
                add_score(1000);        /* conjunto completo */
                level++;
                levels_completed++;
                sfx_start(4);
                start_level();
            }
        }
        draw_hud(0);
        draw_entities();
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */
static const char title_msg[] = "COLETE OS BITS DE ES";
static void draw_title(void)
{
    score = 0;
    lives = 3;
    level = 1;
    rng_state = 12345U;
    start_level();
    bits_collected = 2;
    hero_fx = 58 << 4;
    hero_x = 58;
    en_fx[0] = 22 << 4;         /* fora debaixo do titulo */
    bit_floor = 1;
    bit_x = 60;
    bit_on = 1;
    draw_scene();
    draw_text_c(19, "ADVENTURES", COL_RED, 2);
    draw_text_c(18, "ADVENTURES", COL_YELLOW, 2);
    draw_text_c(31, "OF TRON", COL_RED, 2);
    draw_text_c(30, "OF TRON", COL_GREEN, 2);
    draw_entities();
    rect_fast(0, 178, 128, 14, COL_BLUE);
    draw_text_c(179, title_msg, COL_YELLOW, 1);
    draw_text_c(186, "MARCELO COELHO SILVA", COL_GREEN, 1);
}
static int wait_fire(void)
{
    static int prev = 0xFFFF;
    int input;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return 1;
        }
        prev = input;
        frame_wait();
        frame_no++;
        return 0;
    }
}
static void title_screen(void)
{
    draw_title();
    for (;;) {
        if (wait_fire())
            return;
        if ((frame_no & 15) == 0) {
            rect_fast(4, 179, 120, 7, COL_BLUE);
            draw_text_c(179, (frame_no >> 4) & 1 ?
                        "M TECLADO - FOGO JOYSTICK" : title_msg,
                        COL_YELLOW, 1);
        }
    }
}
static void stat_line(int y, const char *label, unsigned int val,
                      int digits)
{
    draw_text(28, y, label, COL_GREEN, 1);
    draw_num(68, y, val, digits, COL_YELLOW);
}
static const char over_msg[] = "FIM DE JOGO";
static void game_over_screen(void)
{
    erase_all();
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(64, over_msg, COL_RED, 2);
    draw_text_c(62, over_msg, COL_YELLOW, 2);
    stat_line(88, "PONTOS", score, 6);
    stat_line(98, "NIVEL", (unsigned int)level, 2);
    stat_line(108, "RECORDE", hi_score, 6);
    draw_text_c(124, "FOGO VOLTA", COL_GREEN, 1);
    while (!wait_fire())
        ;
}

/* ---------------- modo de jogo e partida ------------------------ */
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
        sound_off();
        game_over_screen();
    }
    return 0;
}

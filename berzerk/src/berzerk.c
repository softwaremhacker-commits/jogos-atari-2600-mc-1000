/*
 * BERZERK MC-1000 - conversao homebrew para o CCE MC-1000
 * -------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do labirinto eletrificado:
 * atravessar salas geradas com paredes que matam ao encostar,
 * robos que perseguem e atiram (e morrem nas paredes e nos tiros
 * uns dos outros), tiro em 8 direcoes com o jogador parado ao
 * atirar, portas nas 4 bordas, bonus por limpar a sala e o Evil
 * Otto, rosto sorridente invencivel que entra perseguindo quem
 * demora. Nenhum codigo, grafico ou som do cartucho original foi
 * copiado; desenhos, labirintos e sons sao originais, feitos para
 * o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall! MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    certo aqui (e nao o RG6/HGR de 256x192 em 2 cores): neste
 *    jogo a cor identifica tudo de relance - fundo azul escuro,
 *    paredes eletrificadas amarelas com fio vermelho, robos
 *    vermelhos, jogador verde, tiros amarelos/vermelhos e o Otto
 *    amarelo. Em 2 cores paredes, robos, jogador e Otto virariam
 *    a mesma tinta e o labirinto perderia a leitura. A resolucao
 *    menor nao atrapalha: as salas sao de corredores largos.
 *  - Desenho incremental: cena desenhada uma vez por sala; dentro
 *    da sala so as entidades sao apagadas (save-under) e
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
 * Controles: 8 direcoes para mover; segurar o fogo para atirar
 * na direcao apontada, parado (como no original).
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
#define COLS        6
#define ROWS        5
#define MAXROBOTS   8
#define MAXRBULLETS 6
#define SIDE_LEFT   0
#define SIDE_RIGHT  1
#define SIDE_TOP    2
#define SIDE_BOTTOM 3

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
static const char font_chars[] = " 0123456789ABCDEFGHIJKLMNOPRSTUVYZ-!";
static const unsigned int font_bits[] = {
    0x0000, 0xF6DE, 0x592E, 0xE7CE, 0xE59E, 0xB792, 0xF39E, 0xF3DE, 0xE524, 0xF7DE, 0xF79E, 0x57DA, 0xD75C, 0x7246, 0xD6DC, 0xF34E, 0xF348, 0x72D6, 0xB7DA, 0xE92E, 0x24D4, 0xB75A, 0x924E, 0xBFDA, 0xBFFA, 0x56D4, 0xD748, 0xD75A, 0x711C, 0xE924, 0xB6DE, 0xB6D4, 0xB524, 0xE54E, 0x0380, 0x4904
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
    char buf[6];
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}



static const unsigned char spr_player[] = { 0x0F,0x00,0xF0,0x00,0x3F,0x05,0xFC,0x50,0x3F,0x00,0xFC,0x00,0x0F,0x00,0xF0,0x00,0x3F,0x00,0xFC,0x00,0xF3,0x00,0xCF,0x00,0xC3,0x00,0xC3,0x00,0x03,0x01,0xC0,0x40,0x0F,0x00,0xF0,0x00,0x3C,0x00,0x3C,0x00,0x30,0x00,0x0C,0x00,0xF0,0x50,0x0F,0x05 }; /* 8x12 wb=2 */
static const unsigned char spr_robot[] = { 0x30,0x30,0x0C,0x0C,0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0x3F,0x37,0xFC,0xDC,0x3F,0x3F,0xFC,0xFC,0x0F,0x0F,0xF0,0xF0,0xFF,0xFF,0xFF,0xFF,0xCF,0xCF,0xF3,0xF3,0xCF,0xCD,0xF3,0x73,0x0F,0x0F,0xF0,0xF0,0x3C,0x3C,0x3C,0x3C,0x30,0x30,0x0C,0x0C }; /* 8x12 wb=2 */
static const unsigned char spr_explosion[] = { 0xC3,0x41,0xC3,0x41,0x33,0x13,0xCC,0xC4,0x0F,0x0D,0xF0,0x70,0xCF,0x4D,0xF3,0x71,0x3F,0x35,0xFC,0x5C,0xFF,0x5D,0xFF,0x75,0x3F,0x35,0xFC,0x5C,0xCF,0x4D,0xF3,0x71,0x0F,0x0D,0xF0,0x70,0x33,0x13,0xCC,0xC4,0xC3,0x41,0xC3,0x41,0x00,0x00,0x00,0x00 }; /* 8x12 wb=2 */
static const unsigned char spr_otto[] = { 0x3F,0x15,0xFF,0x55,0xFC,0x54,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x5F,0xFF,0x55,0xFF,0xF5,0xFF,0x5F,0xFF,0x55,0xFF,0xF5,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x75,0xFF,0x55,0xFF,0x5D,0xFF,0x5D,0xFF,0x55,0xFF,0x75,0xFF,0x57,0xFF,0xFF,0xFF,0xD5,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x3F,0x15,0xFF,0x55,0xFC,0x54 }; /* 12x10 wb=3 */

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
int room_no;
unsigned int score;
int lives;
int robots_alive, robots_total;
int otto_active, otto_x, otto_y, otto_timer;
int player_bullet_active, pbullet_x, pbullet_y;
int shots_fired, robots_killed, bonus_last, death_cause;
int entry_side;
int game_state;                 /* 0 titulo 1 jogando 2 fim */
/* robos: fx,fy em 1/16 px; x,y pixel; state 0 fora 1 vivo
 * 2 explodindo. Layout fixo, o smoke test le os bytes daqui. */
struct Robot {
    int fx, fy;
    unsigned char x, y, state, smart, cooldown, dying;
};
struct Robot robots[MAXROBOTS];
unsigned char vwall[(COLS - 1) * ROWS]; /* indice c*5+r */
unsigned char hwall[COLS * (ROWS - 1)]; /* indice c*4+r */

struct RBullet {
    int fx, fy, vx, vy;
    unsigned char active, owner;
};
static struct RBullet rbullets[MAXRBULLETS];

static unsigned int base_seed, rng_state;
static int drawn_room, frame_no;
static int player_fx, player_fy;
static int face_x, face_y, invuln, fire_cooldown, fire_armed;
static int player_moving, player_exploding;
static int exit_side;
static int otto_fx, otto_fy, otto_age;
static int robot_inc, rbullet_inc, robot_fire_base, max_rbullets;
static int pbullet_fx, pbullet_fy, pbullet_vx, pbullet_vy;

/* geometria da sala: grade 6x5, paredes nas linhas da grade */

static int iabs(int v) { return v < 0 ? -v : v; }
static int isign(int v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }
static int cap_hi(int v, int hi) { return v > hi ? hi : v; }
static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static unsigned int rng_next(void)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    rng_state ^= rng_state << 8;
    return rng_state;
}

static int rand_below(int n)
{
    return (int)(rng_next() % (unsigned int)n);
}

/* col_info[x]: >=0 parede vertical c; <0 celula -v-1 (idem linhas) */
static const signed char col_info[128] = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 0, 0, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, 1, 1, 1, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, 2, 2, 2, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, 3, 3, 3, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, 4, 4, 4, -6, -6, -6, -6, -6, -6, -6, -6, -6, -6, -6, -6, -6, -6, -6, -6, -6, -6, -6, -6
};
static const signed char row_info[192] = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 0, 0, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, 1, 1, 1, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, -3, 2, 2, 2, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, -4, 3, 3, 3, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5, -5
};
/* ponto dentro de parede eletrificada (bordas com portas livres) */
static int wall_at(int x, int y)
{
    int c, r, cell_c, cell_r;
    if (x < 3 || x >= 125)
        return !(y >= 95 && y <= 110);
    if (y < HUD_H + 3 || y >= 189)
        return !(x >= 56 && x <= 71);
    c = col_info[x];
    r = row_info[y];
    cell_c = c >= 0 ? c + 1 : -c - 1;
    cell_r = r >= 0 ? r + 1 : -r - 1;
    if (c >= 0 && (vwall[(c << 2) + c + cell_r] ||
                   (r >= 0 && vwall[(c << 2) + c + r])))
        return 1;
    if (r >= 0 && (hwall[(cell_c << 2) + r] ||
                   (c >= 0 && hwall[(c << 2) + r])))
        return 1;
    return 0;
}

/* caixa de colisao de jogador/robo: miolo 6x10 do sprite 8x12 */
static int hitbox_wall(int px, int py)
{
    return wall_at(px + 1, py + 1) || wall_at(px + 6, py + 1) ||
           wall_at(px + 1, py + 10) || wall_at(px + 6, py + 10) ||
           wall_at(px + 3, py + 5);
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

/* entrada por lado: esquerda, direita, cima, baixo */
static const unsigned char entry_px[4] = {6, 114, 60, 60};
static const unsigned char entry_py[4] = {96, 96, 22, 164};

/* dificuldade por sala (1..9, depois repete a ultima):
 * robos, velocidade, cooldown tiro, max tiros, % espertos,
 * segundos p/ Otto, velocidade do tiro dos robos */
static const unsigned char diff_tab[9][7] = {
    {4, 18, 66, 1, 20, 21, 70},
    {4, 20, 66, 1, 27, 20, 76},
    {5, 22, 61, 1, 34, 19, 82},
    {5, 24, 56, 2, 41, 18, 88},
    {6, 26, 51, 2, 48, 17, 94},
    {6, 28, 46, 2, 55, 16, 100},
    {7, 30, 41, 3, 62, 15, 106},
    {7, 32, 36, 3, 69, 14, 112},
    {8, 38, 27, 4, 75, 12, 130}
};

/* labirinto por divisao recursiva: cada parede nova tem uma
 * passagem, entao toda celula continua alcancavel */
static void gen_divide(int c0, int r0, int w, int h)
{
    int c, r, gap;
    if (w >= h && w >= 2) {
        c = c0 + rand_below(w - 1);
        gap = r0 + rand_below(h);
        for (r = r0; r < r0 + h; r++)
            if (r != gap)
                vwall[(c << 2) + c + r] = 1;
        gen_divide(c0, r0, c - c0 + 1, h);
        gen_divide(c + 1, r0, c0 + w - c - 1, h);
    } else if (h >= 2) {
        r = r0 + rand_below(h - 1);
        gap = c0 + rand_below(w);
        for (c = c0; c < c0 + w; c++)
            if (c != gap)
                hwall[(c << 2) + r] = 1;
        gen_divide(c0, r0, w, r - r0 + 1);
        gen_divide(c0, r + 1, w, r0 + h - r - 1);
    }
}

/* ---------------- geracao da sala ----------------
 * Divisao recursiva sobre a grade 6x5 e depois ~55% das paredes
 * removidas, abrindo a sala como no original. A semente depende
 * da sala: morrer repete a mesma sala, sair gera outra. */
static void setup_room(void)
{
    int c, r, i, smart_pct, entry_c, entry_r;
    const unsigned char *d = diff_tab[cap_hi(room_no - 1, 8)];
    unsigned char *p;
    struct Robot *rb;

    drawn_room = room_no;
    otto_active = 0;
    otto_age = 0;
    robots_total = d[0];
    robot_inc = (d[1] * 17) >> 5;
    robot_fire_base = d[2];
    max_rbullets = d[3];
    smart_pct = d[4];
    otto_timer = d[5] * 30;
    rbullet_inc = (d[6] * 17) >> 5;

    rng_state = base_seed ^ (unsigned int)(room_no * 0x9E37) ^ 0x1234;
    if (rng_state == 0)
        rng_state = 1;
    memset(vwall, 0, sizeof(vwall));
    memset(hwall, 0, sizeof(hwall));
    gen_divide(0, 0, COLS, ROWS);
    for (p = vwall; p < vwall + sizeof(vwall); p++)
        if (*p && rand_below(100) < 55)
            *p = 0;
    for (p = hwall; p < hwall + sizeof(hwall); p++)
        if (*p && rand_below(100) < 55)
            *p = 0;

    player_x = entry_px[entry_side];
    player_y = entry_py[entry_side];
    face_x = entry_side == SIDE_LEFT ? 1 :
             entry_side == SIDE_RIGHT ? -1 : 0;
    face_y = entry_side == SIDE_TOP ? 1 :
             entry_side == SIDE_BOTTOM ? -1 : 0;
    otto_x = player_x - 2;
    otto_y = player_y - (entry_side == SIDE_TOP ? 2 : 0);
    player_fx = player_x << 4;
    player_fy = player_y << 4;
    otto_fx = otto_x << 4;
    otto_fy = otto_y << 4;
    invuln = 30;
    fire_cooldown = 0;
    fire_armed = 0;
    player_moving = 0;
    player_exploding = 0;
    player_bullet_active = 0;
    memset(rbullets, 0, sizeof(rbullets));
    memset(robots, 0, sizeof(robots));

    entry_c = entry_side == SIDE_LEFT ? 0 :
              entry_side == SIDE_RIGHT ? 5 : 2;
    entry_r = entry_side == SIDE_TOP ? 0 :
              entry_side == SIDE_BOTTOM ? 4 : 2;
    robots_alive = robots_total;
    rb = robots;
    for (i = 0; i < robots_total; i++, rb++) {
        do {
            c = rand_below(COLS);
            r = rand_below(ROWS);
        } while (iabs(c - entry_c) + iabs(r - entry_r) < 3);
        rb->x = (unsigned char)(12 + 21 * c + rand_below(9) - 8);
        rb->y = (unsigned char)(34 + 34 * r + rand_below(13) - 12);
        rb->fx = rb->x << 4;
        rb->fy = rb->y << 4;
        rb->state = 1;
        rb->smart = (unsigned char)(rand_below(100) < smart_pct);
        rb->cooldown = (unsigned char)(45 + rand_below(45) + i * 15);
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

static int hud_val[4];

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
        {42, 2, COL_GREEN, 1, "SALA"},
        {2, 9, COL_GREEN, 1, "VIDAS"},
        {62, 9, COL_GREEN, 1, "ROBO"}
    };
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_texts(labels, 4);
        hud_val[0] = hud_val[1] = hud_val[2] = hud_val[3] = -1;
    }
    hud_num(0, 16, 2, 5, (int)score);
    hud_num(1, 60, 2, 2, room_no);
    hud_num(2, 88, 9, 2, robots_alive);
    hud_num(3, 26, 9, 1, lives);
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

/* cena inteira: so na troca de sala */
static void draw_scene(void)
{
    int c, r;
    unsigned char *p;
    draw_hud(1);
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    for (c = 0; c < 128; c += 72) {     /* bordas c/ portas */
        draw_wall_rect(c, HUD_H, 56, 0);
        draw_wall_rect(c, 189, 56, 0);
    }
    for (c = 0; c < 128; c += 125) {
        draw_wall_rect(c, HUD_H, 79, 1);
        draw_wall_rect(c, 111, 81, 1);
    }
    p = vwall;
    for (c = 0; c < COLS - 1; c++)
        for (r = 0; r < ROWS; r++)
            if (*p++)
                draw_wall_rect(21 + 21 * c, 16 + 34 * r, 37, 1);
    p = hwall;
    for (c = 0; c < COLS; c++)
        for (r = 0; r < ROWS - 1; r++)
            if (*p++)
                draw_wall_rect(21 * c, 50 + 34 * r, 24, 0);
}

static void erase_bullet_at(int x, int y)
{
    rect_fast(x, y, 2, 2, COL_BLUE);
}

static void erase_entities(void)
{
    int i;
    struct RBullet *rbu;
    if (player_bullet_active)
        erase_bullet_at(pbullet_x, pbullet_y);
    for (rbu = rbullets; rbu < rbullets + MAXRBULLETS; rbu++)
        if (rbu->active)
            erase_bullet_at(rbu->fx >> 4, rbu->fy >> 4);
    /* ordem inversa do desenho: jogador, Otto, robos */
    restore_under(0);
    restore_under(9);
    for (i = MAXROBOTS - 1; i >= 0; i--)
        restore_under(1 + i);
}

static void draw_slot(int slot, int x, int y, int wb,
                      const unsigned char *spr)
{
    x = clampi(x, 0, wb == 3 ? 112 : 116);
    y = clampi(y, HUD_H, 180);
    save_under(slot, x, y, wb + 1);
    blit_sprite(x, y, wb, wb == 3 ? 10 : 12, spr, 0);
}

static void draw_entities(void)
{
    int i;
    struct Robot *rb;
    struct RBullet *rbu;
    rb = robots;
    for (i = 0; i < MAXROBOTS; i++, rb++) {
        if (rb->state == 0)
            continue;
        draw_slot(1 + i, rb->x,
                  rb->y + (((frame_no >> 3) + i) & 1),
                  2, rb->state == 2 ? spr_explosion : spr_robot);
    }
    if (otto_active)
        draw_slot(9, otto_x,
                  otto_y - ((frame_no >> 2) & 1) * 3,
                  3, spr_otto);
    if (player_exploding)
        draw_slot(0, player_x, player_y, 2, spr_explosion);
    else if (!(invuln > 0 && ((frame_no >> 2) & 1)))
        draw_slot(0, player_x,
                  player_y + (player_moving &&
                              ((frame_no >> 2) & 1)),
                  2, spr_player);
    if (player_bullet_active)
        rect_fast(pbullet_x, pbullet_y, 2, 2, COL_YELLOW);
    for (rbu = rbullets; rbu < rbullets + MAXRBULLETS; rbu++)
        if (rbu->active)
            rect_fast(rbu->fx >> 4, rbu->fy >> 4, 2, 2, COL_RED);
}

/* ---------------- atualizacao ---------------- */
static void move_inc(int dx, int dy, int inc, int *mx, int *my)
{
    if (dx && dy)
        inc -= (inc >> 2) + (inc >> 5);  /* diagonal ~0,72x */
    *mx = dx * inc;
    *my = dy * inc;
}

static void kill_robot(struct Robot *rb, int award)
{
    if (rb->state != 1)
        return;
    rb->state = 2;
    rb->dying = 14;
    robots_alive--;
    robots_killed++;
    if (award)
        add_score(50);
    sfx_start(3);
}

static int bullet_blocked(int bx, int by)
{
    return bx < 3 || bx > 124 || by < HUD_H + 3 || by > 188 ||
           wall_at(bx, by) || wall_at(bx + 1, by + 1);
}

static int point_in(int bx, int by, int x, int y, int w, int h)
{
    return bx >= x && bx < x + w && by >= y && by < y + h;
}

/* causa da morte por encostar em robo/Otto, ou 0 */
static int touch_death(void)
{
    struct Robot *rb;
    int dx, dy;
    if (invuln > 0)
        return 0;
    for (rb = robots; rb < robots + MAXROBOTS; rb++) {
        dx = rb->x - player_x;
        dy = rb->y - player_y;
        if (rb->state == 1 && dx > -6 && dx < 6 &&
            dy > -10 && dy < 10)
            return 3;
    }
    dx = otto_x - player_x;
    dy = otto_y - player_y;
    if (otto_active && dx > -10 && dx < 6 && dy > -10 && dy < 10)
        return 4;
    return 0;
}

/* devolve 0 normal, 1 morreu, 2 saiu pela porta */
static int update_player(int input)
{
    int dx, dy, mx, my, nx, ny, cx, cy;
    dx = (input & MOVE_RIGHT) ? 1 : 0;
    if (input & MOVE_LEFT) dx--;
    dy = (input & MOVE_DOWN) ? 1 : 0;
    if (input & MOVE_UP) dy--;
    if (dx || dy) {
        face_x = dx;
        face_y = dy;
    }
    player_moving = 0;
    if (fire_cooldown > 0)
        fire_cooldown--;
    if (!(input & MOVE_FIRE))
        fire_armed = 1;

    if (input & MOVE_FIRE) {
        /* atirando: parado, apontando com a direcao (original) */
        if (fire_armed && !player_bullet_active &&
            fire_cooldown == 0) {
            int bx = (dx || dy) ? dx : face_x;
            int by = (dx || dy) ? dy : face_y;
            move_inc(bx, by, (140 * 17) >> 5, &mx, &my);
            player_bullet_active = 1;
            pbullet_fx = player_fx + (4 + bx * 6) * 16;
            pbullet_fy = player_fy + (6 + by * 6) * 16;
            pbullet_vx = mx;
            pbullet_vy = my;
            pbullet_x = pbullet_fx >> 4;
            pbullet_y = pbullet_fy >> 4;
            shots_fired++;
            fire_cooldown = 5;
            sfx_start(1);
        }
        return 0;
    }

    if (dx || dy) {
        move_inc(dx, dy, (52 * 17) >> 5, &mx, &my);
        nx = (player_fx + mx) >> 4;
        ny = (player_fy + my) >> 4;
        cx = nx + 4;
        cy = ny + 6;
        /* portas: sair gera a proxima sala */
        if (cy >= 95 && cy <= 110 && (cx <= 2 || cx >= 125)) {
            exit_side = cx <= 2 ? SIDE_LEFT : SIDE_RIGHT;
            return 2;
        }
        if (cx >= 56 && cx <= 71 && (cy <= HUD_H + 2 || cy >= 189)) {
            exit_side = cy <= HUD_H + 2 ? SIDE_TOP : SIDE_BOTTOM;
            return 2;
        }
        if (hitbox_wall(nx, ny)) {      /* encostou: morre */
            death_cause = 1;
            return 1;
        }
        player_fx += mx;
        player_fy += my;
        player_x = nx;
        player_y = ny;
        player_moving = 1;
    }
    return 0;
}

static int update_bullets(void)
{
    int s, i, bx, by;
    struct Robot *rb;
    struct RBullet *rbu;
    if (player_bullet_active) {
        for (s = 0; s < 3 && player_bullet_active; s++) {
            pbullet_fx += pbullet_vx / 3;
            pbullet_fy += pbullet_vy / 3;
            bx = pbullet_fx >> 4;
            by = pbullet_fy >> 4;
            pbullet_x = bx;
            pbullet_y = by;
            if (bullet_blocked(bx, by)) {
                player_bullet_active = 0;
                break;
            }
            if (otto_active &&
                point_in(bx, by, otto_x, otto_y, 12, 12)) {
                player_bullet_active = 0;   /* Otto e invencivel */
                sfx_start(1);
                break;
            }
            for (rb = robots; rb < robots + MAXROBOTS; rb++)
                if (rb->state == 1 &&
                    point_in(bx, by, rb->x, rb->y, 8, 12)) {
                    kill_robot(rb, 1);
                    player_bullet_active = 0;
                    break;
                }
        }
    }
    for (rbu = rbullets; rbu < rbullets + MAXRBULLETS; rbu++) {
        if (!rbu->active)
            continue;
        for (s = 0; s < 3 && rbu->active; s++) {
            rbu->fx += rbu->vx / 3;
            rbu->fy += rbu->vy / 3;
            bx = rbu->fx >> 4;
            by = rbu->fy >> 4;
            if (bullet_blocked(bx, by)) {
                rbu->active = 0;
                break;
            }
            if (invuln <= 0 &&
                point_in(bx, by, player_x, player_y, 8, 12)) {
                rbu->active = 0;
                death_cause = 2;
                return 1;
            }
            rb = robots;
            for (i = 0; i < MAXROBOTS; i++, rb++)
                if (i != rbu->owner && rb->state == 1 &&
                    point_in(bx, by, rb->x, rb->y, 8, 12)) {
                    kill_robot(rb, 1);   /* fogo amigo tambem mata */
                    rbu->active = 0;
                    break;
                }
        }
    }
    return 0;
}

static int robot_try_move(struct Robot *rb, int dx, int dy, int inc)
{
    int mx, my;
    if (dx == 0 && dy == 0)
        return 0;
    move_inc(dx, dy, inc, &mx, &my);
    if (hitbox_wall((rb->fx + mx) >> 4, (rb->fy + my) >> 4))
        return 0;
    rb->fx += mx;
    rb->fy += my;
    return 1;
}

static void robot_maybe_shoot(struct Robot *rb, int owner,
                              int adx, int ady)
{
    int accuracy, sx, sy, mx, my, active;
    struct RBullet *rbu, *free_slot;
    if (room_no < 2 || rb->cooldown > 0)
        return;
    if (iabs(ady) >= 5 && iabs(adx) >= 5 &&
        iabs(iabs(adx) - iabs(ady)) >= 5) {
        rb->cooldown = 6;               /* nao esta alinhado */
        return;
    }
    accuracy = cap_hi(55 + (room_no - 1) * 5, 95);
    if (rand_below(100) >= accuracy) {
        rb->cooldown = 12;              /* hesitou */
        return;
    }
    active = 0;
    free_slot = 0;
    for (rbu = rbullets; rbu < rbullets + MAXRBULLETS; rbu++)
        if (rbu->active)
            active++;
        else if (!free_slot)
            free_slot = rbu;
    if (active >= max_rbullets || !free_slot) {
        rb->cooldown = 8;
        return;
    }
    sx = isign(adx);
    sy = isign(ady);
    if (iabs(ady) * 2 < iabs(adx)) sy = 0;
    if (iabs(adx) * 2 < iabs(ady)) sx = 0;
    move_inc(sx, sy, rbullet_inc, &mx, &my);
    free_slot->active = 1;
    free_slot->owner = (unsigned char)owner;
    free_slot->fx = rb->fx + (4 + sx * 6) * 16;
    free_slot->fy = rb->fy + (6 + sy * 6) * 16;
    free_slot->vx = mx;
    free_slot->vy = my;
    sfx_start(1);
    rb->cooldown = (unsigned char)(robot_fire_base + rand_below(30));
}

static void update_robots(int dt)
{
    int i, dx, dy, adx, ady;
    struct Robot *rb = robots;
    for (i = 0; i < MAXROBOTS; i++, rb++) {
        if (rb->state == 2) {
            if (rb->dying <= dt)
                rb->state = 0;
            else
                rb->dying -= dt;
            continue;
        }
        if (rb->state != 1)
            continue;
        if (rb->cooldown > dt)
            rb->cooldown -= dt;
        else
            rb->cooldown = 0;
        adx = (player_x + 4) - (rb->x + 4);
        ady = (player_y + 6) - (rb->y + 6);
        dx = iabs(adx) < 3 ? 0 : isign(adx);
        dy = iabs(ady) < 3 ? 0 : isign(ady);
        if (dx || dy) {
            if (!robot_try_move(rb, dx, dy, robot_inc * dt)) {
                if (rb->smart) {
                    /* tenta contornar a parede */
                    if (!robot_try_move(rb, dx, 0, robot_inc * dt))
                        robot_try_move(rb, 0, dy, robot_inc * dt);
                } else {
                    /* robo burro: vai reto e morre na parede */
                    int mx, my;
                    move_inc(dx, dy, robot_inc * dt, &mx, &my);
                    rb->fx += mx;
                    rb->fy += my;
                    rb->x = (unsigned char)(rb->fx >> 4);
                    rb->y = (unsigned char)(rb->fy >> 4);
                    kill_robot(rb, 1);
                    continue;
                }
            }
            rb->x = (unsigned char)(rb->fx >> 4);
            rb->y = (unsigned char)(rb->fy >> 4);
        }
        robot_maybe_shoot(rb, i, adx, ady);
    }
}

/* devolve 1 se o Otto matou o jogador */
static int update_otto(int dt)
{
    int dx, dy, mx, my, speed;
    struct Robot *rb;
    if (!otto_active) {
        otto_timer -= dt;
        if (otto_timer <= 0) {
            otto_active = 1;
            otto_age = 0;
            sfx_start(6);
        }
    } else {
    otto_age += dt;
    speed = cap_hi(34 + (room_no - 1), 46) + otto_age / 150;
    speed = cap_hi(speed, 56);
    dx = isign((player_x + 4) - (otto_x + 6));
    dy = isign((player_y + 6) - (otto_y + 6));
    if (iabs((player_x + 4) - (otto_x + 6)) < 2) dx = 0;
    if (iabs((player_y + 6) - (otto_y + 6)) < 2) dy = 0;
    move_inc(dx, dy, ((speed * 17) >> 5) * dt, &mx, &my);
    otto_fx += mx;                      /* atravessa paredes */
    otto_fy += my;
    otto_x = otto_fx >> 4;
    otto_y = otto_fy >> 4;
    for (rb = robots; rb < robots + MAXROBOTS; rb++) {
        int rdx = rb->x - otto_x;
        int rdy = rb->y - otto_y;
        if (rb->state == 1 && rdx > -6 && rdx < 10 &&
            rdy > -10 && rdy < 10)
            kill_robot(rb, 0);           /* sem pontos pelo Otto */
    }
    }
    {
        int cause = touch_death();
        if (cause) {
            death_cause = cause;
            return 1;
        }
    }
    return 0;
}

static void death_animation(void)
{
    int i;
    sfx_start(death_cause == 1 ? 3 : 4);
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
    room_no = 1;
    entry_side = SIDE_LEFT;
    bonus_last = 0;
    death_cause = 0;
    shots_fired = 0;
    robots_killed = 0;
    setup_room();
    draw_scene();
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
        if (room_no != drawn_room) {    /* poke/transicao externa */
            setup_room();
            draw_scene();
        }
        input = read_input();
        for (step = 0; step < dt && result == 0; step++) {
            result = update_player(input);
            if (result == 0)
                result = update_bullets();
            if (invuln > 0)
                invuln--;
        }
        if (result == 0) {
            update_robots(dt);
            if (update_otto(dt))
                result = 1;
        }

        if (result == 2) {              /* saiu pela porta */
            bonus_last = robots_alive == 0 ? 10 * robots_total : 0;
            if (bonus_last) {
                add_score(bonus_last);
                sfx_start(5);
            }
            room_no++;
            entry_side = exit_side ^ 1; /* lado oposto */
            setup_room();
            draw_scene();
            last_ticks = ticks;
            continue;
        }
        if (result == 1) {              /* morreu */
            lives--;
            draw_hud(0);
            death_animation();
            if (lives <= 0)
                break;
                    setup_room();               /* mesma sala, robos de volta */
            draw_scene();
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
        {23, 32, COL_RED, 3, "BERZERK"},
        {23, 30, COL_YELLOW, 3, "BERZERK"},
        {14, 155, COL_RED, 1, "PAREDE MATA! FUJA DO OTTO"},
        {24, 165, COL_GREEN, 1, "MARCELO COELHO SILVA"}
    };
    base_seed = 0xBEEF;
    room_no = 1;
    entry_side = SIDE_LEFT;
    score = 0;
    lives = 3;
    setup_room();
    player_x = 50; player_y = 96;
    invuln = 0;
    player_moving = 1;
    otto_active = 1;
    otto_x = 78; otto_y = 76;
    draw_scene();
    draw_box(14, 24, 100, 36);
    draw_box(8, 148, 112, 42);
    draw_texts(texts, 4);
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
    game_state = 0;
    draw_title();
    for (;;) {
        if (fire_pressed(&prev)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return;
        }
        frame_wait();
        frame_no++;
        if ((frame_no & 3) == 0) {      /* anima robos e Otto */
            erase_entities();
            draw_entities();
        }
        if ((frame_no & 15) == 0) {
            rect_fast(14, 180, 100, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text(20, 181, "M TECLADO FOGO JOYSTICK",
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
    draw_num(46, 86, score, 5, COL_YELLOW);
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
        base_seed = (unsigned int)(ticks ^ 0x5A5A);
        if (base_seed == 0)
            base_seed = 1;
        play_game();
        game_over_screen();
    }
    return 0;
}

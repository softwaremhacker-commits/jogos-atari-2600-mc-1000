/*
 * DARK CAVERN MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da caverna escura (Dark Cavern,
 * Atari 2600, M Network): o cacador atravessa labirintos de
 * caverna vistos de cima atirando nos monstros que o perseguem
 * (aranha, morcego, bolha e robo), com municao limitada e
 * recargas que aparecem no labirinto; as portas nas bordas
 * levam a cavernas novas, cada vez com monstros mais rapidos e,
 * nos niveis altos, robos que atiram de volta. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos,
 * labirintos e sons sao originais, feitos para o MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * MC 1000 Software (Berzerk e anteriores, provados no
 * MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    certo aqui (e nao o RG6/HGR de 256x192 em 2 cores): na
 *    caverna escura a cor e a leitura do jogo - fundo azul
 *    escuro, paredes de pedra verdes, cacador amarelo, aranha e
 *    robo vermelhos/amarelos, morcego verde, bolha amarela e a
 *    caixa de recarga verde/amarela piscando. Em 2 cores
 *    paredes, monstros, cacador e recarga virariam a mesma
 *    tinta e o labirinto perderia a leitura; os corredores sao
 *    largos, entao a resolucao menor nao atrapalha.
 *  - Desenho incremental: cena desenhada uma vez por caverna;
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
 * Controles: 8 direcoes para mover (as paredes bloqueiam, nao
 * matam); fogo atira na direcao apontada (ou na ultima direcao
 * se parado), podendo andar e atirar. Cada tiro gasta 1 de
 * municao; pegue as caixas de recarga para repor.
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
#define MAXMON      7
#define MAXEBULLETS 4
#define SIDE_LEFT   0
#define SIDE_RIGHT  1
#define SIDE_TOP    2
#define SIDE_BOTTOM 3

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
    char buf[10];  /* placar de 6 digitos + terminador */
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}



static const unsigned char spr_hunter[] = { 0x0F,0x05,0xF0,0x50,0x3F,0x15,0xFC,0x54,0xFF,0x55,0xFF,0x55,0x0F,0x07,0xF0,0xD0,0x3F,0x00,0xFC,0x00,0xFF,0x04,0xFF,0x13,0xFF,0x00,0xFC,0x0C,0x3F,0x00,0xF0,0x00,0x0C,0x00,0x30,0x00,0x3C,0x00,0x3C,0x00 }; /* 8x10 wb=2 */
static const unsigned char spr_spider[] = { 0xC0,0xC0,0x03,0x03,0x30,0x30,0x0C,0x0C,0x0F,0x0F,0xF0,0xF0,0xCF,0xCD,0xF3,0x73,0x3F,0x3F,0xFC,0xFC,0xFF,0xFF,0xFF,0xFF,0x3F,0x3F,0xFC,0xFC,0xCF,0xCF,0xF3,0xF3,0x30,0x30,0x0C,0x0C,0xC0,0xC0,0x03,0x03 }; /* 8x10 wb=2 */
static const unsigned char spr_bat[] = { 0xF0,0x00,0x0F,0x00,0xFC,0x00,0x3F,0x00,0xFF,0x00,0xFF,0x00,0xCF,0x03,0xF3,0xC0,0x0F,0x03,0xF0,0xC0,0x3F,0x00,0xFC,0x00,0x0F,0x01,0xF0,0x40,0x03,0x00,0xC0,0x00,0x0C,0x00,0x30,0x00,0x30,0x00,0x0C,0x00 }; /* 8x10 wb=2 */
static const unsigned char spr_blob[] = { 0x03,0x01,0xC0,0x40,0x0F,0x05,0xF0,0x50,0x3F,0x15,0xFC,0x54,0xFF,0x5D,0xFF,0x75,0xFF,0x55,0xFF,0x55,0xFF,0x41,0xFF,0x41,0xFF,0x55,0xFF,0x55,0x3F,0x15,0xFC,0x54,0xF3,0x51,0xCF,0x45,0xC3,0x41,0xC3,0x41 }; /* 8x10 wb=2 */
static const unsigned char spr_robot[] = { 0x03,0x03,0xC0,0xC0,0x0F,0x0F,0xF0,0xF0,0x3F,0x15,0xFC,0x54,0x3F,0x11,0xFC,0x44,0x3F,0x15,0xFC,0x54,0xFF,0xFF,0xFF,0xFF,0xCF,0xCD,0xF3,0x73,0x0C,0x0C,0x30,0x30,0x0C,0x0C,0x30,0x30,0x3C,0x3C,0x3C,0x3C }; /* 8x10 wb=2 */
static const unsigned char spr_explosion[] = { 0xC3,0x43,0xC3,0xC1,0x33,0x13,0xCC,0xC4,0x0F,0x05,0xF0,0x50,0xFF,0xD7,0xFF,0xD7,0x3F,0x1F,0xFC,0xF4,0xFF,0x5D,0xFF,0x75,0x3F,0x1F,0xFC,0xF4,0xFF,0xD7,0xFF,0xD7,0x0F,0x05,0xF0,0x50,0xC3,0x43,0xC3,0xC1 }; /* 8x10 wb=2 */
static const unsigned char spr_pickup[] = { 0x00,0x00,0x00,0x00,0x3F,0x00,0xFC,0x00,0xFF,0x15,0xFF,0x54,0xFF,0x1F,0xFF,0xF4,0xFF,0x1D,0xFF,0x74,0xFF,0x1D,0xFF,0x74,0xFF,0x1F,0xFF,0xF4,0xFF,0x15,0xFF,0x54,0x3F,0x00,0xFC,0x00,0x0C,0x00,0x30,0x00 }; /* 8x10 wb=2 */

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

/* tipos: 1 tiro 2 acerto 3 explosao 4 morte
 * 5 bonus 7 recarga 8 clique sem municao.
 * Tabela: periodo inicial, passo por quadro, duracao,
 * volume do tom, volume do ruido. */
struct Sfx { int period; signed char step;
             unsigned char dur, vol, noise; };
static const struct Sfx sfx_tab[9] = {
    {0, 0, 0, 0, 0},
    {70, 22, 12, 11, 0},        /* tiro: periodo sobe */
    {300, 0, 10, 9, 0},         /* acerto na bolha */
    {420, 0, 18, 7, 12},        /* explosao */
    {110, 11, 45, 12, 6},       /* morte */
    {191, -3, 40, 11, 0},       /* bonus */
    {0, 0, 0, 0, 0},
    {240, -5, 36, 11, 0},       /* recarga */
    {900, 0, 8, 6, 0}           /* clique sem municao */
};
static int sfx_period;

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_tab[kind].dur;
    sfx_period = sfx_tab[kind].period;
}

static void sfx_tick(int dt)
{
    const struct Sfx *fx;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    fx = &sfx_tab[sfx_kind];
    sfx_period += fx->step * dt;
    ay_tone(0, sfx_period, fx->vol);
    if (fx->noise)
        ay_noise(sfx_kind == 3 ? 9 : 12, fx->noise);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int player_x, player_y;
int player_fx, player_fy;
int level_no;
unsigned int score;
int lives;
int ammo;
int monsters_alive, monsters_total, monsters_left;
int pickup_active, pickup_x, pickup_y, pickups_taken;
int player_bullet_active, pbullet_x, pbullet_y;
int shots_fired, enemy_shots_fired, monsters_killed;
int bonus_last, death_cause;
int entry_side;
int game_state;                 /* 0 titulo 1 jogando 2 fim */
int invuln;
/* monstros: fx,fy em 1/16 px; x,y pixel; state 0 fora 1 vivo
 * 2 explodindo 3 aguardando renascer; type 0 aranha 1 morcego
 * 2 bolha 3 robo. Layout fixo, o smoke test le os bytes daqui. */
struct Monster {
    int fx, fy;
    unsigned char x, y, state, type, hp, cooldown, dying;
};
struct Monster monsters[MAXMON];
unsigned char vwall[(COLS - 1) * ROWS]; /* indice c*5+r */
unsigned char hwall[COLS * (ROWS - 1)]; /* indice c*4+r */

struct EBullet {
    int fx, fy, vx, vy;
    unsigned char active;
};
static struct EBullet ebullets[MAXEBULLETS];

static unsigned int base_seed, rng_state;
static int drawn_level, frame_no;
static int face_x, face_y, fire_cooldown, fire_armed;
static int player_exploding;
static int exit_side;
static int spawned_count, pickup_timer;
static int type_inc[4], ebullet_inc, robot_fire_base, max_ebullets;
static int pbullet_fx, pbullet_fy, pbullet_vx, pbullet_vy;

static const unsigned char *spr_mon[4] = {
    spr_spider, spr_bat, spr_blob, spr_robot
};
static const int mon_points[4] = {100, 150, 200, 300};
static const unsigned char mon_speed_pct[4] = {100, 135, 65, 90};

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

/* ponto dentro de parede de pedra (bordas com portas livres).
 * Grade 6x5: paredes verticais em x=21,42,63,84,105 (3 px),
 * horizontais em y=50,84,118,152 (3 px). */
static const unsigned char wall_xs[5] = {21, 42, 63, 84, 105};
static const unsigned char wall_ys[4] = {50, 84, 118, 152};

static int wall_at(int x, int y)
{
    unsigned char ux, uy, c, r, cell_c, cell_r, i;
    if (x < 3 || x >= 125)
        return !(y >= 95 && y <= 110);
    if (y < HUD_H + 3 || y >= 189)
        return !(x >= 56 && x <= 71);
    ux = (unsigned char)x;
    uy = (unsigned char)y;
    c = 255;
    cell_c = 0;
    for (i = 0; i < 5; i++) {
        if (ux >= wall_xs[i]) {
            cell_c = i + 1;
            if (ux <= wall_xs[i] + 2)
                c = i;
        }
    }
    r = 255;
    cell_r = 0;
    for (i = 0; i < 4; i++) {
        if (uy >= wall_ys[i]) {
            cell_r = i + 1;
            if (uy <= wall_ys[i] + 2)
                r = i;
        }
    }
    if (c != 255 && (vwall[c * ROWS + cell_r] ||
                     (r != 255 && vwall[c * ROWS + r])))
        return 1;
    if (r != 255 && (hwall[cell_c * (ROWS - 1) + r] ||
                     (c != 255 && hwall[c * (ROWS - 1) + r])))
        return 1;
    return 0;
}

/* caixa de colisao de cacador/monstro: miolo 6x9 do sprite 8x10 */
static int hitbox_wall(int px, int py)
{
    return wall_at(px + 1, py + 1) || wall_at(px + 6, py + 1) ||
           wall_at(px + 1, py + 9) || wall_at(px + 6, py + 9) ||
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

/* dificuldade por caverna (1..9, depois repete a ultima):
 * simultaneos, cota total, velocidade, cooldown do tiro do
 * robo (0 = robo nao atira), tiros inimigos simultaneos,
 * % de paredes removidas do labirinto */
static const unsigned char diff_tab[9][6] = {
    {3, 6, 17, 0, 0, 45},
    {3, 7, 20, 0, 0, 42},
    {4, 8, 23, 0, 0, 40},
    {4, 9, 26, 70, 1, 38},
    {5, 10, 29, 62, 2, 35},
    {5, 12, 32, 54, 2, 32},
    {6, 13, 35, 47, 3, 30},
    {6, 15, 38, 40, 3, 28},
    {7, 18, 42, 34, 4, 25}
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
                vwall[c * ROWS + r] = 1;
        gen_divide(c0, r0, c - c0 + 1, h);
        gen_divide(c + 1, r0, c0 + w - c - 1, h);
    } else if (h >= 2) {
        r = r0 + rand_below(h - 1);
        gap = c0 + rand_below(w);
        for (c = c0; c < c0 + w; c++)
            if (c != gap)
                hwall[c * (ROWS - 1) + r] = 1;
        gen_divide(c0, r0, w, r - r0 + 1);
        gen_divide(c0, r + 1, w, r0 + h - r - 1);
    }
}

/* posicao livre numa celula longe do cacador */
static void place_far(int *out_x, int *out_y)
{
    int tries, x, y;
    x = 60;
    y = 96;
    for (tries = 0; tries < 40; tries++) {
        x = 6 + 21 * rand_below(COLS) + rand_below(5) - 2;
        y = 24 + 34 * rand_below(ROWS) + rand_below(7) - 3;
        if (!hitbox_wall(x, y) &&
            iabs(x - player_x) + iabs(y - player_y) > 44)
            break;
    }
    *out_x = x;
    *out_y = y;
}

static void spawn_monster(int slot)
{
    struct Monster *m = &monsters[slot];
    int unlocked, x, y;
    unlocked = level_no >= 3 ? 4 : level_no + 1;
    m->type = (unsigned char)rand_below(unlocked);
    if (level_no >= 4 && spawned_count % 3 == 2)
        m->type = 3;                    /* robo garantido */
    m->hp = m->type == 2 ? 2 : 1;       /* bolha aguenta 2 tiros */
    place_far(&x, &y);
    m->x = (unsigned char)x;
    m->y = (unsigned char)y;
    m->fx = x << 4;
    m->fy = y << 4;
    m->state = 1;
    m->cooldown = (unsigned char)(60 + rand_below(45));
    m->dying = 0;
    spawned_count++;
    monsters_alive++;
}

static void spawn_pickup(void)
{
    int x, y;
    place_far(&x, &y);
    pickup_x = x;
    pickup_y = y;
    pickup_active = 1;
}

/* ---------------- geracao da caverna ----------------
 * Divisao recursiva sobre a grade 6x5 e depois parte das
 * paredes removida (menos remocao nos niveis altos: caverna
 * mais fechada). A semente depende do nivel: morrer repete a
 * mesma caverna, sair pela porta gera outra. */
static void setup_room(void)
{
    int i, t, base_inc, concurrent;
    const unsigned char *d = diff_tab[cap_hi(level_no - 1, 8)];
    unsigned char *p;

    drawn_level = level_no;
    concurrent = d[0];
    monsters_total = d[1];
    base_inc = (d[2] * 17) >> 5;
    for (t = 0; t < 4; t++)
        type_inc[t] = base_inc * mon_speed_pct[t] / 100;
    robot_fire_base = d[3];
    max_ebullets = d[4];
    ebullet_inc = ((76 + cap_hi(level_no, 9) * 6) * 17) >> 5;

    rng_state = base_seed ^ (unsigned int)(level_no * 0x9E37) ^ 0x51AB;
    if (rng_state == 0)
        rng_state = 1;
    memset(vwall, 0, sizeof(vwall));
    memset(hwall, 0, sizeof(hwall));
    gen_divide(0, 0, COLS, ROWS);
    for (p = vwall; p < vwall + sizeof(vwall); p++)
        if (*p && rand_below(100) < d[5])
            *p = 0;
    for (p = hwall; p < hwall + sizeof(hwall); p++)
        if (*p && rand_below(100) < d[5])
            *p = 0;

    player_x = entry_px[entry_side];
    player_y = entry_py[entry_side];
    face_x = entry_side == SIDE_LEFT ? 1 :
             entry_side == SIDE_RIGHT ? -1 : 0;
    face_y = entry_side == SIDE_TOP ? 1 :
             entry_side == SIDE_BOTTOM ? -1 : 0;
    player_fx = player_x << 4;
    player_fy = player_y << 4;
    invuln = 30;
    fire_cooldown = 0;
    fire_armed = 0;
    player_exploding = 0;
    player_bullet_active = 0;
    memset(ebullets, 0, sizeof(ebullets));
    memset(monsters, 0, sizeof(monsters));
    if (ammo < 6)
        ammo = 6;                       /* entra com pelo menos 6 */
    monsters_alive = 0;
    monsters_left = monsters_total;
    spawned_count = 0;
    for (i = 0; i < concurrent; i++)
        spawn_monster(i);
    spawn_pickup();
    pickup_timer = 0;
}

/* ---------------- desenho ---------------- */
#define NSAVE 9
static unsigned char save_buf[NSAVE * 30];
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_on[NSAVE];

static void save_under(int slot, int x, int y)
{
    int r;
    unsigned char *dst = save_buf + slot * 30;
    const unsigned char *src =
        (const unsigned char *)(0x8000 + y * 32 + (x >> 2));
    save_bx[slot] = (unsigned char)(x >> 2);
    save_y[slot] = (unsigned char)y;
    save_on[slot] = 1;
    for (r = 0; r < 10; r++, src += 32, dst += 3) {
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
    }
}

static void restore_under(int slot)
{
    int r;
    unsigned char *dst;
    const unsigned char *src = save_buf + slot * 30;
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    dst = (unsigned char *)(0x8000 + save_y[slot] * 32 +
                            save_bx[slot]);
    for (r = 0; r < 10; r++, dst += 32, src += 3) {
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
    }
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

static int hud_val[5];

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
        {46, 2, COL_GREEN, 1, "CAV"},
        {2, 9, COL_GREEN, 1, "VIDAS"},
        {34, 9, COL_GREEN, 1, "MUN"},
        {62, 9, COL_GREEN, 1, "RESTAM"}
    };
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_texts(labels, 5);
        hud_val[0] = hud_val[1] = hud_val[2] = hud_val[3] =
            hud_val[4] = -1;
    }
    hud_num(0, 16, 2, 6, (int)score);
    hud_num(1, 60, 2, 2, level_no);
    hud_num(2, 24, 9, 1, lives);
    if (ammo != hud_val[3]) {
        hud_num(3, 48, 9, 2, ammo);
        rect_fast(74, 2, 44, 5, COL_BLUE);
        if (ammo == 0)
            draw_text(74, 2, "SEM MUN", COL_RED, 1);
    }
    hud_num(4, 88, 9, 2, monsters_left);
}

static void draw_wall_rect(int x, int y, int len, int vert)
{
    if (vert)
        rect_fast(x, y, 3, len, COL_GREEN);   /* pedra solida */
    else
        rect_fast(x, y, len, 3, COL_GREEN);
}

/* cena inteira: so na troca de caverna */
static void draw_scene(void)
{
    int c, r, i, x, y;
    unsigned char *p;
    draw_hud(1);
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    for (i = 0; i < 70; i++) {         /* cascalho da caverna */
        x = (i * 37 + 13) & 127;
        y = HUD_H + 2 + ((i * 53 + 7) & 127) + ((i & 1) << 5);
        rect_fast(x, y, 1, 1, (i & 3) == 0 ? COL_YELLOW : COL_GREEN);
    }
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
    struct EBullet *eb;
    if (player_bullet_active)
        erase_bullet_at(pbullet_x, pbullet_y);
    for (eb = ebullets; eb < ebullets + MAXEBULLETS; eb++)
        if (eb->active)
            erase_bullet_at(eb->fx >> 4, eb->fy >> 4);
    /* ordem inversa do desenho: cacador, recarga, monstros */
    restore_under(0);
    restore_under(8);
    for (i = MAXMON - 1; i >= 0; i--)
        restore_under(1 + i);
}

static void draw_slot(int slot, int x, int y,
                      const unsigned char *spr)
{
    x = clampi(x, 0, 116);
    y = clampi(y, HUD_H, 182);
    save_under(slot, x, y);
    blit_sprite(x, y, 2, 10, spr, 0);
}

static void draw_entities(void)
{
    int i, bob;
    struct Monster *m;
    struct EBullet *eb;
    m = monsters;
    for (i = 0; i < MAXMON; i++, m++) {
        if (m->state != 1 && m->state != 2)
            continue;
        bob = ((frame_no >> 3) + i) & 1;
        if (m->type == 1)
            bob = (frame_no >> 2) & 1;  /* morcego bate asa */
        draw_slot(1 + i, m->x, m->y + bob,
                  m->state == 2 ? spr_explosion : spr_mon[m->type]);
    }
    if (pickup_active && ((frame_no >> 2) & 7) != 7)
        draw_slot(8, pickup_x, pickup_y, spr_pickup);
    if (player_exploding)
        draw_slot(0, player_x, player_y, spr_explosion);
    else if (!(invuln > 0 && ((frame_no >> 2) & 1)))
        draw_slot(0, player_x,
                  player_y + ((frame_no >> 2) & 1),
                  spr_hunter);
    if (player_bullet_active)
        rect_fast(pbullet_x, pbullet_y, 2, 2, COL_YELLOW);
    for (eb = ebullets; eb < ebullets + MAXEBULLETS; eb++)
        if (eb->active)
            rect_fast(eb->fx >> 4, eb->fy >> 4, 2, 2, COL_RED);
}

/* ---------------- atualizacao ---------------- */
static void move_inc(int dx, int dy, int inc, int *mx, int *my)
{
    if (dx && dy)
        inc -= (inc >> 2) + (inc >> 5);  /* diagonal ~0,72x */
    *mx = dx * inc;
    *my = dy * inc;
}

static void kill_monster(struct Monster *m)
{
    if (m->state != 1)
        return;
    m->state = 2;
    m->dying = 14;
    monsters_alive--;
    monsters_left--;
    monsters_killed++;
    add_score(mon_points[m->type]);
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

/* encostou em monstro vivo? */
static int touch_death(void)
{
    struct Monster *m;
    int dx, dy;
    if (invuln > 0)
        return 0;
    for (m = monsters; m < monsters + MAXMON; m++) {
        dx = m->x - player_x;
        dy = m->y - player_y;
        if (m->state == 1 && dx > -6 && dx < 6 &&
            dy > -9 && dy < 9)
            return 3;
    }
    return 0;
}

/* devolve 0 normal, 2 saiu pela porta (parede so bloqueia) */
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
    if (fire_cooldown > 0)
        fire_cooldown--;
    if (!(input & MOVE_FIRE))
        fire_armed = 1;

    if (dx || dy) {
        move_inc(dx, dy, (54 * 17) >> 5, &mx, &my);
        nx = (player_fx + mx) >> 4;
        ny = (player_fy + my) >> 4;
        cx = nx + 4;
        cy = ny + 6;
        /* portas: sair gera a proxima caverna */
        if (cy >= 95 && cy <= 110 && (cx <= 2 || cx >= 125)) {
            exit_side = cx <= 2 ? SIDE_LEFT : SIDE_RIGHT;
            return 2;
        }
        if (cx >= 56 && cx <= 71 && (cy <= HUD_H + 2 || cy >= 189)) {
            exit_side = cy <= HUD_H + 2 ? SIDE_TOP : SIDE_BOTTOM;
            return 2;
        }
        if (!hitbox_wall(nx, ny)) {
            player_fx += mx;
            player_fy += my;
        } else if (!hitbox_wall(nx, player_y)) {
            player_fx += mx;            /* desliza na parede */
        } else if (!hitbox_wall(player_x, ny)) {
            player_fy += my;
        }
        player_x = player_fx >> 4;
        player_y = player_fy >> 4;
    }

    if ((input & MOVE_FIRE) && !player_bullet_active &&
        fire_cooldown == 0) {
        if (ammo > 0) {
            int bx = (dx || dy) ? dx : face_x;
            int by = (dx || dy) ? dy : face_y;
            move_inc(bx, by, (150 * 17) >> 5, &mx, &my);
            ammo--;
            player_bullet_active = 1;
            pbullet_fx = player_fx + (4 + bx * 6) * 16;
            pbullet_fy = player_fy + (6 + by * 6) * 16;
            pbullet_vx = mx;
            pbullet_vy = my;
            pbullet_x = pbullet_fx >> 4;
            pbullet_y = pbullet_fy >> 4;
            shots_fired++;
            fire_cooldown = 6;
            sfx_start(1);
            if (ammo == 0 && !pickup_active &&
                pickup_timer > 60)
                pickup_timer = 60;      /* recarga vem logo */
        } else if (fire_armed) {
            fire_armed = 0;
            sfx_start(8);               /* clique: sem municao */
        }
    }
    return 0;
}

static void update_pickup(int dt)
{
    if (!pickup_active) {
        pickup_timer -= dt;
        if (pickup_timer <= 0)
            spawn_pickup();
        return;
    }
    if (iabs(pickup_x - player_x) < 7 &&
        iabs(pickup_y - player_y) < 9) {
        ammo = cap_hi(ammo + 6, 12);
        pickups_taken++;
        pickup_active = 0;
        pickup_timer = 240;             /* proxima em ~8 s */
        sfx_start(7);
    }
}

/* devolve 1 se tiro inimigo matou o cacador */
static int update_bullets(void)
{
    int s, bx, by;
    struct Monster *m;
    struct EBullet *eb;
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
            for (m = monsters; m < monsters + MAXMON; m++)
                if (m->state == 1 &&
                    point_in(bx, by, m->x, m->y, 8, 10)) {
                    player_bullet_active = 0;
                    if (m->hp > 1) {    /* bolha ferida */
                        m->hp--;
                        sfx_start(2);
                    } else
                        kill_monster(m);
                    break;
                }
        }
    }
    for (eb = ebullets; eb < ebullets + MAXEBULLETS; eb++) {
        if (!eb->active)
            continue;
        for (s = 0; s < 3 && eb->active; s++) {
            eb->fx += eb->vx / 3;
            eb->fy += eb->vy / 3;
            bx = eb->fx >> 4;
            by = eb->fy >> 4;
            if (bullet_blocked(bx, by)) {
                eb->active = 0;
                break;
            }
            if (invuln <= 0 &&
                point_in(bx, by, player_x, player_y, 8, 10)) {
                eb->active = 0;
                death_cause = 2;
                return 1;
            }
        }
    }
    return 0;
}

static int monster_try_move(struct Monster *m, int dx, int dy,
                            int inc)
{
    int mx, my;
    if (dx == 0 && dy == 0)
        return 0;
    move_inc(dx, dy, inc, &mx, &my);
    if (hitbox_wall((m->fx + mx) >> 4, (m->fy + my) >> 4))
        return 0;
    m->fx += mx;
    m->fy += my;
    return 1;
}

static void robot_maybe_shoot(struct Monster *m, int adx, int ady)
{
    int accuracy, sx, sy, mx, my, active;
    struct EBullet *eb, *free_slot;
    if (robot_fire_base == 0 || m->cooldown > 0)
        return;
    if (iabs(ady) >= 5 && iabs(adx) >= 5 &&
        iabs(iabs(adx) - iabs(ady)) >= 5) {
        m->cooldown = 6;                /* nao esta alinhado */
        return;
    }
    accuracy = cap_hi(50 + level_no * 5, 92);
    if (rand_below(100) >= accuracy) {
        m->cooldown = 12;               /* hesitou */
        return;
    }
    active = 0;
    free_slot = 0;
    for (eb = ebullets; eb < ebullets + MAXEBULLETS; eb++)
        if (eb->active)
            active++;
        else if (!free_slot)
            free_slot = eb;
    if (active >= max_ebullets || !free_slot) {
        m->cooldown = 8;
        return;
    }
    sx = isign(adx);
    sy = isign(ady);
    if (iabs(ady) * 2 < iabs(adx)) sy = 0;
    if (iabs(adx) * 2 < iabs(ady)) sx = 0;
    move_inc(sx, sy, ebullet_inc, &mx, &my);
    free_slot->active = 1;
    free_slot->fx = m->fx + (4 + sx * 6) * 16;
    free_slot->fy = m->fy + (6 + sy * 6) * 16;
    free_slot->vx = mx;
    free_slot->vy = my;
    enemy_shots_fired++;
    sfx_start(1);
    m->cooldown = (unsigned char)(robot_fire_base + rand_below(30));
}

static void update_monsters(int dt)
{
    int i, dx, dy, adx, ady, inc;
    struct Monster *m = monsters;
    for (i = 0; i < MAXMON; i++, m++) {
        if (m->state == 2 || m->state == 3) {
            if (m->dying <= dt) {
                if (m->state == 2 && spawned_count < monsters_total) {
                    m->state = 3;       /* reposicao a caminho */
                    m->dying = 50;
                } else if (m->state == 3)
                    spawn_monster(i);
                else
                    m->state = 0;
            } else
                m->dying -= dt;
            continue;
        }
        if (m->state != 1)
            continue;
        if (m->cooldown > dt)
            m->cooldown -= dt;
        else
            m->cooldown = 0;
        adx = player_x - m->x;
        ady = player_y - m->y;
        dx = iabs(adx) < 2 ? 0 : isign(adx);
        dy = iabs(ady) < 2 ? 0 : isign(ady);
        inc = type_inc[m->type] * dt;
        if (m->type == 0 && ((frame_no + i * 7) % 45) > 38)
            inc >>= 1;                  /* aranha: avanco e pausa */
        if (m->type == 1) {             /* morcego: voo erratico */
            int wob = ((frame_no >> 4) + i) & 1 ? 1 : -1;
            if (iabs(adx) > iabs(ady))
                dy = wob;
            else
                dx = wob;
        }
        if (dx || dy) {
            if (m->type == 3) {         /* robo: eixo maior primeiro */
                if (iabs(adx) >= iabs(ady)) {
                    if (!monster_try_move(m, dx, 0, inc) &&
                        !monster_try_move(m, 0, dy, inc))
                        monster_try_move(m, dx, dy, inc);
                } else {
                    if (!monster_try_move(m, 0, dy, inc) &&
                        !monster_try_move(m, dx, 0, inc))
                        monster_try_move(m, dx, dy, inc);
                }
            } else if (!monster_try_move(m, dx, dy, inc)) {
                if (!monster_try_move(m, dx, 0, inc))
                    monster_try_move(m, 0, dy, inc);
            }
            m->x = (unsigned char)(m->fx >> 4);
            m->y = (unsigned char)(m->fy >> 4);
        }
        if (m->type == 3)
            robot_maybe_shoot(m, adx, ady);
    }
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
    level_no = 1;
    ammo = 6;
    entry_side = SIDE_LEFT;
    bonus_last = 0;
    death_cause = 0;
    shots_fired = 0;
    enemy_shots_fired = 0;
    monsters_killed = 0;
    pickups_taken = 0;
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
        if (level_no != drawn_level) {  /* poke/transicao externa */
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
            update_pickup(dt);
            update_monsters(dt);
            if (touch_death()) {
                death_cause = 3;
                result = 1;
            }
        }

        if (result == 2) {              /* saiu pela porta */
            bonus_last = monsters_left == 0 ?
                         100 + 50 * cap_hi(level_no, 9) : 0;
            if (bonus_last) {
                add_score(bonus_last);
                sfx_start(5);
            }
            level_no++;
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
            setup_room();               /* mesma caverna de novo */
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
    int i;
    static const struct TextItem texts[] = {
        {40, 28, COL_YELLOW, 3, "DARK"},
        {28, 48, COL_YELLOW, 3, "CAVERN"},
        {14, 146, COL_RED, 1, "ARANHA MORCEGO BOLHA ROBO"},
        {22, 156, COL_GREEN, 1, "MUNICAO LIMITADA!"},
        {24, 166, COL_GREEN, 1, "MARCELO COELHO SILVA"}
    };
    base_seed = 0xCAFE;
    level_no = 1;
    entry_side = SIDE_LEFT;
    score = 0;
    lives = 3;
    ammo = 6;
    setup_room();
    /* vitrine: cacador, os 4 monstros e uma recarga */
    player_x = 14; player_y = 96;
    invuln = 0;
    for (i = 0; i < 4; i++) {
        monsters[i].state = 1;
        monsters[i].type = (unsigned char)i;
        monsters[i].x = (unsigned char)(38 + i * 20);
        monsters[i].y = 96;
    }
    for (i = 4; i < MAXMON; i++)
        monsters[i].state = 0;
    pickup_active = 1;
    pickup_x = 104;
    pickup_y = 120;
    draw_scene();
    draw_box(18, 20, 92, 52);
    draw_box(8, 140, 112, 50);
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
    game_state = 0;
    draw_title();
    for (;;) {
        if (fire_pressed(&prev)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return;
        }
        frame_wait();
        frame_no++;
        if ((frame_no & 3) == 0) {      /* anima monstros/recarga */
            erase_entities();
            draw_entities();
        }
        if ((frame_no & 15) == 0) {
            rect_fast(14, 178, 100, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text(20, 179, "M TECLADO FOGO JOYSTICK",
                          COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int prev = 0xFFFF;
    static const struct TextItem texts[] = {
        {26, 62, COL_YELLOW, 2, "FIM DE JOGO"},
        {30, 86, COL_GREEN, 1, "PTS"},
        {44, 126, COL_GREEN, 1, "FOGO VOLTA"}
    };
    game_state = 2;
    erase_entities();
    draw_box(14, 52, 100, 84);
    draw_texts(texts, 3);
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
        base_seed = (unsigned int)(ticks ^ 0x5A5A);
        if (base_seed == 0)
            base_seed = 1;
        play_game();
        game_over_screen();
    }
    return 0;
}

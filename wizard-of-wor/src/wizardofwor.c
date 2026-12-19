/*
 * WIZARD OF WOR MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica do labirinto do
 * mago (Wizard of Wor, Atari 2600, CBS): o guerreiro atravessa
 * cavernas simetricas com portas laterais de teleporte,
 * atirando nos monstros - o burwor visivel e o garwor e o
 * thorwor invisiveis, que so aparecem no radar da parte
 * inferior. Limpa a cota, surge o Worluk fugindo pelas portas
 * (mata-lo vale pontos dobrados na proxima caverna) e depois o
 * mago, que atira e se teleporta. Nenhum codigo, grafico ou
 * som do cartucho original foi copiado; desenhos, labirintos e
 * sons sao originais, feitos para o MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * MC 1000 Software (Dark Cavern, Berzerk e anteriores, provados
 * no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    certo aqui (e nao o RG6/HGR de 256x192 em 2 cores): a cor
 *    e a leitura do jogo - fundo azul, paredes verdes, guerreiro
 *    amarelo/verde, burwor vermelho, e no radar cada tipo tem
 *    sua cor de ponto (burwor vermelho, garwor verde, thorwor
 *    vermelho/amarelo piscante, guerreiro amarelo maior). Em
 *    2 cores os pontos do radar e os monstros virariam a mesma
 *    tinta e o radar perderia a funcao; os corredores sao
 *    largos, entao a resolucao menor nao atrapalha.
 *  - Desenho incremental: cena desenhada uma vez por caverna;
 *    dentro dela so as entidades e os pontos do radar sao
 *    apagados e redesenhados, nunca a tela toda.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco atira). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: 4 direcoes para mover (como no original; as
 * paredes bloqueiam, nao matam); fogo atira na direcao
 * encarada, podendo andar e atirar. Sair por uma porta lateral
 * teleporta para a porta oposta da mesma caverna.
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

#define HUD_H       14
#define COLS        6
#define ROWS        4
#define MAXMON      5
#define MAXEBULLETS 3
#define SIDE_LEFT   0
#define SIDE_RIGHT  1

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

; span_small: retangulo com x/y/w/h ja validos e dentro da
; tela (todas as chamadas garantem). Entrada: span_x (dw),
; span_y/w/h (db), rect_pat.
span_small:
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
static const char font_chars[] = " 0123456789ABCDEFGHIJKLMNOPRSTUVWXYZ-!";
static const unsigned int font_bits[] = {
    0x0000, 0xF6DE, 0x592E, 0xE7CE, 0xE59E, 0xB792, 0xF39E, 0xF3DE, 0xE524, 0xF7DE, 0xF79E, 0x57DA, 0xD75C, 0x7246, 0xD6DC, 0xF34E, 0xF348, 0x72D6, 0xB7DA, 0xE92E, 0x24D4, 0xB75A, 0x924E, 0xBFDA, 0xBFFA, 0x56D4, 0xD748, 0xD75A, 0x711C, 0xB6F4, 0xB55A, 0xE924, 0xB6DE, 0xB6D4, 0xB524, 0xE54E, 0x0380, 0x4904
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    int r, col, idx, px, py;
    unsigned int bits;
    for (; *s; s++) {
        idx = 0;
        while (font_chars[idx] && font_chars[idx] != *s)
            idx++;
        bits = font_bits[idx];
        py = y;
        for (r = 0; r < 5; r++) {
            px = x;
            for (col = 0; col < 3; col++) {
                if (bits & 0x8000)
                    rect_fast(px, py, scale, scale, c);
                bits <<= 1;
                px += scale;
            }
            py += scale;
        }
        x += 4 * scale;
    }
}

static void draw_num(int x, int y, int value, int digits,
                     unsigned char c)
{
    char buf[4];
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

static const unsigned char spr_warrior[] = { 0x03,0x01,0xC0,0x40,0x0F,0x05,0xF0,0x50,0x0F,0x07,0xF0,0xD0,0x03,0x01,0xC0,0x40,0x3F,0x00,0xFC,0x00,0xFF,0x43,0xFF,0xC1,0x0F,0x00,0xF0,0x00,0x0C,0x00,0x30,0x00,0x3C,0x00,0x3C,0x00,0xF0,0x50,0x0F,0x05 }; /* 8x10 wb=2 */
static const unsigned char spr_burwor[] = { 0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0xFF,0xF7,0xFF,0xDF,0xFF,0xFF,0xFF,0xFF,0xFF,0xD5,0xFF,0x57,0xFF,0xF7,0xFF,0xDF,0x3F,0x3F,0xFC,0xFC,0x0C,0x0C,0x30,0x30,0x3C,0x3C,0x3C,0x3C,0xC0,0xC0,0x03,0x03 }; /* 8x10 wb=2 */
static const unsigned char spr_garwor[] = { 0xC0,0x00,0x03,0x00,0xF0,0x00,0x0F,0x00,0x3F,0x00,0xFC,0x00,0xFF,0x0C,0xFF,0x30,0xFF,0x00,0xFF,0x00,0x3F,0x05,0xFC,0x50,0x0F,0x00,0xF0,0x00,0x3C,0x00,0x3C,0x00,0xF0,0x00,0x0F,0x00,0xC0,0x00,0x03,0x00 }; /* 8x10 wb=2 */
static const unsigned char spr_thorwor[] = { 0xC3,0x41,0xC3,0x41,0x33,0x11,0xCC,0x44,0x0F,0x05,0xF0,0x50,0xFF,0x5D,0xFF,0x75,0xFF,0x55,0xFF,0x55,0x3F,0x1F,0xFC,0xF4,0x0F,0x05,0xF0,0x50,0x3C,0x14,0x3C,0x14,0xF0,0x50,0x0F,0x05,0xC0,0x40,0x03,0x01 }; /* 8x10 wb=2 */
static const unsigned char spr_worluk[] = { 0xC0,0x40,0x03,0x01,0xF0,0x50,0x0F,0x05,0x3F,0x17,0xFC,0xD4,0x0F,0x0F,0xF0,0xF0,0xFF,0x77,0xFF,0xDD,0x3F,0x1F,0xFC,0xF4,0x0C,0x0C,0x30,0x30,0x3C,0x3C,0x3C,0x3C,0xC0,0xC0,0x03,0x03,0x00,0x00,0x00,0x00 }; /* 8x10 wb=2 */
static const unsigned char spr_wizard[] = { 0x00,0x00,0xF0,0x50,0x03,0x01,0xF0,0x50,0x0F,0x05,0xF0,0x50,0x3F,0x15,0xFC,0x54,0x0F,0x05,0xF0,0x50,0x3F,0x00,0xFC,0x00,0xFF,0x03,0xFF,0xC0,0xFF,0x00,0xFF,0x00,0x3F,0x00,0xFC,0x00,0xF0,0x00,0x0F,0x00 }; /* 8x10 wb=2 */
static const unsigned char spr_explosion[] = { 0xC3,0xC1,0xC3,0x43,0x33,0x31,0xCC,0x4C,0x0F,0x05,0xF0,0x50,0xFF,0xD5,0xFF,0x57,0x3F,0x17,0xFC,0xD4,0xFF,0xD5,0xFF,0x57,0x0F,0x05,0xF0,0x50,0x33,0x31,0xCC,0x4C,0xC3,0xC1,0xC3,0x43,0x00,0x00,0x00,0x00 }; /* 8x10 wb=2 */

static void blit_sprite(int x, int y, const unsigned char *spr);
#asm
_blit_sprite:
    push ix
    ld ix,0
    add ix,sp
    ld l,(ix+4)         ; spr
    ld h,(ix+5)
    ld (bs_spr),hl
    ld a,10             ; h fixo
    ld (bs_h),a
    ld l,(ix+6)         ; y
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ix+8)         ; x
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
    ld a,2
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
    ld a,2
    cp b
    jp nc,bs_col_loop
    ld hl,(bs_spr)
    ld a,2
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
    int guard = 0;
    next_frame += 12;                   /* ~30 fps */
    if ((int)(ticks - next_frame) > 12)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0) {
        if (++guard > 20000) {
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


/* tipos: 1 tiro 2 explosao 3 morte 4 bonus 5 Worluk 6 teleporte.
 * Tabela: periodo inicial, passo por quadro, duracao,
 * volume do tom, volume do ruido. */
struct Sfx { int period; signed char step;
             unsigned char dur, vol, noise; };
static const struct Sfx sfx_tab[6] = {
    {70, 22, 12, 11, 0},        /* tiro: periodo sobe */
    {420, 0, 18, 7, 12},        /* explosao */
    {110, 11, 45, 12, 6},       /* morte */
    {191, -3, 40, 11, 0},       /* bonus */
    {500, -8, 30, 11, 0},       /* alarme do Worluk */
    {240, -5, 36, 11, 0}        /* teleporte do mago */
};
static int sfx_period;

static void sfx_start(int kind)
{
    sfx_kind = kind - 1;
    sfx_frames = sfx_tab[kind - 1].dur;
    sfx_period = sfx_tab[kind - 1].period;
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
        ay_noise(sfx_kind == 1 ? 9 : 12, fx->noise);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int player_x, player_y;
int player_fx, player_fy;
int level_no;
unsigned int score;
int lives;
int monsters_alive, monsters_total, monsters_left;
int player_bullet_active, pbullet_x, pbullet_y;
int shots_fired, enemy_shots_fired, monsters_killed;
int death_cause;
int game_state;                 /* 0 titulo 1 jogando 2 fim */
int invuln;
int phase;                      /* 0 monstros 1 Worluk 2 mago */
int double_points;              /* multiplicador da caverna: 1 ou 2 */
int double_next;                /* proxima caverna vale dobrado */
int special_active, special_kind;   /* kind: 1 Worluk 2 mago */
int special_x, special_y, special_fx, special_fy;
int special_state, special_timer;   /* state: 1 vivo 2 explodindo */
int worluk_killed, wizard_killed, worluk_escaped;
int wizard_teleports, invisible_alive, radar_dots;
/* monstros (10 bytes): fx,fy em 1/16 px; x,y pixel; state
 * 0 fora 1 vivo 2 explodindo 3 aguardando renascer;
 * type 0 burwor (visivel)
 * 1 garwor e 2 thorwor (invisiveis, so no radar).
 * Layout fixo, o smoke test le os bytes daqui. */
struct Monster {
    int fx, fy;
    unsigned char x, y, state, type, cooldown, dying;
};
struct Monster monsters[MAXMON];
unsigned char vwall[(COLS - 1) * ROWS]; /* indice c*4+r */
unsigned char hwall[COLS * (ROWS - 1)]; /* indice c*3+r */

struct EBullet {
    int fx, fy, vx, vy;
    unsigned char active;
};
static struct EBullet ebullets[MAXEBULLETS];

static unsigned int base_seed, rng_state;
static int drawn_level, frame_no;
static int face_x, face_y, fire_cooldown;
static int player_exploding, radar_on;
static int spawned_count, concurrent, mon_cycle, mon_types;
static int type_inc[3], ebullet_inc, mon_fire_base, max_ebullets;
static int pbullet_fx, pbullet_fy, pbullet_vx, pbullet_vy;
static int special_cooldown;


static int iabs(int v) { return v < 0 ? -v : v; }
static int isign(int v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }
static int cap_hi(int v, int hi) { return v > hi ? hi : v; }

static unsigned int rng_next(void)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    rng_state ^= rng_state << 8;
    return rng_state;
}

static int rand_below(int n)
{
    return (int)(rng_next() & 0x7FFF) % n;
}

/* ponto dentro de parede (bordas com portas laterais livres).
 * Grade 6x4: paredes verticais em x=21,42,63,84,105 (3 px),
 * horizontais em y=48,82,116 (3 px); campo y=14..151, portas
 * nas laterais em y=76..91. */
static int wall_at(int x, int y)
{
    int c, r, cell_c, cell_r, t;
    if (x < 3 || x >= 125)
        return !(y >= 76 && y <= 91);
    if (y < HUD_H + 3 || y >= 149)
        return 1;
    cell_c = x / 21;
    c = (x % 21 <= 2 && cell_c > 0) ? cell_c - 1 : 255;
    t = y - HUD_H;
    cell_r = t / 34;
    r = (t % 34 <= 2 && cell_r > 0) ? cell_r - 1 : 255;
    if (c != 255 && (vwall[c * ROWS + cell_r] ||
                     (r != 255 && vwall[c * ROWS + r])))
        return 1;
    if (r != 255 && (hwall[cell_c * (ROWS - 1) + r] ||
                     (c != 255 && hwall[c * (ROWS - 1) + r])))
        return 1;
    return 0;
}

/* caixa de colisao de guerreiro/monstro: miolo 6x9 do sprite 8x10 */
static int hitbox_wall(int px, int py)
{
    return wall_at(px + 1, py + 1) || wall_at(px + 6, py + 1) ||
           wall_at(px + 1, py + 9) || wall_at(px + 6, py + 9);
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score >= 2550 ? 255 : (int)score / 10);
}

static void add_score(int points)
{
    if (double_points == 2)
        points += points;
    if (score > (unsigned int)60000)
        score = (unsigned int)65535;
    else
        score = (unsigned int)((int)score + points);
    mirror_score();
}

/* dificuldade por caverna (formulas, com teto na caverna 9):
 * simultaneos 4/5/6, cota 6+2 por caverna, velocidade e
 * cadencia de tiro crescentes, tiros simultaneos 1 a 3 */

/* labirintos simetricos pre-gerados (espelho no eixo vertical,
 * toda celula alcancavel, corredor das portas aberto): 4
 * padroes e seus espelhos verticais, girando por caverna
 * (8 variantes), bits MSB primeiro. vwall: bit c*4+r;
 * hwall: bit c*3+r. */
static const unsigned char maze_v[8][3] = {
    {0x85,0xD5,0x80}, {0x97,0x77,0x90},
    {0x82,0x72,0x80}, {0x0A,0xEA,0x00},
    {0x1A,0xBA,0x10}, {0x9E,0xEE,0x90},
    {0x14,0xE4,0x10}, {0x05,0x75,0x00}
};
static const unsigned char maze_h[8][3] = {
    {0x38,0x0C,0x40}, {0x08,0x04,0x00},
    {0x3C,0x0E,0x40}, {0x8D,0x27,0x00},
    {0x8C,0x07,0x00}, {0x08,0x04,0x00},
    {0x9C,0x0F,0x00}, {0x39,0x2C,0x40}
};

static void unpack_bits(unsigned char *dst, const unsigned char *src,
                        int n)
{
    int i;
    unsigned char byte = *src++;
    for (i = 0; i < n; i++) {
        dst[i] = byte >> 7;
        byte <<= 1;
        if ((i & 7) == 7)
            byte = *src++;
    }
}

static void gen_maze(void)
{
    int idx = ((level_no - 1) & 3) + (((level_no - 1) >> 2) & 1) * 4;
    unpack_bits(vwall, maze_v[idx], 20);
    unpack_bits(hwall, maze_h[idx], 18);
}

/* centro de celula longe do guerreiro (sempre livre de parede) */
static void place_far(int *out_x, int *out_y)
{
    int tries, x, y;
    x = 70;
    y = 90;
    for (tries = 0; tries < 40; tries++) {
        x = 7 + 21 * rand_below(COLS);
        y = 22 + 34 * rand_below(ROWS);
        if (iabs(x - player_x) + iabs(y - player_y) > 44)
            break;
    }
    *out_x = x;
    *out_y = y;
}

static void spawn_monster(int slot)
{
    struct Monster *m = &monsters[slot];
    int x, y;
    /* composicao: cav.1 so burwor; cav.2 alterna garwor;
     * cav.3 em diante gira burwor/garwor/thorwor */
    m->type = (unsigned char)mon_cycle;
    mon_cycle++;
    if (mon_cycle >= mon_types)
        mon_cycle = 0;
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
    if (m->type != 0)
        invisible_alive++;
}

static void set_special(int kind, int x, int y, int timer,
                        int cooldown, int sfx)
{
    phase = kind;
    special_active = 1;
    special_kind = kind;
    special_state = 1;
    special_x = x;
    special_y = y;
    special_fx = x << 4;
    special_fy = y << 4;
    special_timer = timer;
    special_cooldown = cooldown;
    sfx_start(sfx);
}

static void spawn_worluk(void)
{
    set_special(1, player_x < 64 ? 92 : 28, 79, 0, 0, 5);
}

static void spawn_wizard(void)
{
    int x, y;
    place_far(&x, &y);
    set_special(2, x, y, 75, 45, 6);
}

/* ---------------- geracao da caverna ----------------
 * A semente depende do nivel: morrer repete a mesma caverna. */
static void setup_room(void)
{
    int i, base_inc, lv;
    lv = cap_hi(level_no, 9);
    drawn_level = level_no;
    concurrent = lv < 3 ? 4 : 5;
    monsters_total = 4 + 2 * lv;
    base_inc = ((13 + 3 * lv) * 17) >> 5;
    type_inc[0] = base_inc;
    type_inc[1] = base_inc * 120 / 100;
    type_inc[2] = base_inc * 145 / 100;
    mon_fire_base = 95 - 7 * lv;
    if (mon_fire_base < 34)
        mon_fire_base = 34;
    max_ebullets = lv < 2 ? 1 : lv < 4 ? 2 : 3;
    ebullet_inc = ((76 + lv * 6) * 17) >> 5;

    rng_state = base_seed ^ (unsigned int)(level_no * 0x9E37) ^ 0x51AB;
    if (rng_state == 0)
        rng_state = 1;
    gen_maze();

    player_x = 6;
    player_y = 79;
    face_x = 1;
    face_y = 0;
    player_fx = player_x << 4;
    player_fy = player_y << 4;
    invuln = 30;
    fire_cooldown = 0;
    player_exploding = 0;
    player_bullet_active = 0;
    memset(ebullets, 0, sizeof(ebullets));
    memset(monsters, 0, sizeof(monsters));
    monsters_alive = 0;
    invisible_alive = 0;
    monsters_left = monsters_total;
    spawned_count = 0;
    mon_cycle = 0;
    mon_types = lv >= 3 ? 3 : lv;
    phase = 0;
    special_active = 0;
    special_kind = 0;
    special_state = 0;
    for (i = 0; i < concurrent; i++)
        spawn_monster(i);
}

/* ---------------- desenho ---------------- */
#define NSAVE 8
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
    for (r = 0; r < 10; r++, src += 32, dst += 3)
        memcpy(dst, src, 3);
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
    for (r = 0; r < 10; r++, dst += 32, src += 3)
        memcpy(dst, src, 3);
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
    draw_num(x, y, value, digits, COL_YELLOW);
}

static unsigned int hud_score;

static void draw_score(int x, int y)
{
    char buf[7];
    unsigned int v = score;
    int i, d, place;
    buf[0] = '0';
    place = 10000;
    for (i = 0; i < 5; i++) {
        d = 0;
        while (v >= (unsigned int)place) {
            v -= (unsigned int)place;
            d++;
        }
        buf[i + 1] = (char)('0' + d);
        place /= 10;
    }
    buf[6] = 0;
    draw_text(x, y, buf, COL_YELLOW, 1);
}

static void draw_hud(int force)
{
    static const struct TextItem labels[] = {
        {2, 1, COL_GREEN, 1, "PTS"},
        {46, 1, COL_GREEN, 1, "CAV"},
        {2, 8, COL_GREEN, 1, "VIDAS"},
        {34, 8, COL_GREEN, 1, "RESTAM"}
    };
    int tag;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        draw_texts(labels, 4);
        hud_val[0] = hud_val[1] = hud_val[2] = hud_val[3] = -1;
        hud_score = 0xFFFF;
    }
    if (score != hud_score) {
        hud_score = score;
        rect_fast(16, 1, 24, 5, COL_BLUE);
        draw_score(16, 1);
    }
    hud_num(0, 60, 1, 2, level_no);
    hud_num(1, 24, 8, 1, lives);
    hud_num(2, 60, 8, 2, monsters_left);
    tag = phase * 10 + double_points;
    if (tag != hud_val[3]) {
        hud_val[3] = tag;
        rect_fast(72, 1, 56, 12, COL_BLUE);
        if (double_points == 2)
            draw_text(104, 1, "X2", COL_YELLOW, 1);
        if (phase == 1)
            draw_text(72, 8, "WORLUK!", COL_RED, 1);
        if (phase == 2)
            draw_text(72, 8, "WIZARD!", COL_RED, 1);
    }
}

/* cena inteira: so na troca de caverna */
static void draw_scene(void)
{
    int c, r;
    unsigned char *p;
    draw_hud(1);
    rect_fast(0, HUD_H, 128, 152 - HUD_H, COL_BLUE);
    rect_fast(0, HUD_H, 128, 3, COL_GREEN);    /* topo */
    rect_fast(0, 149, 128, 3, COL_GREEN);      /* fundo */
    for (c = 0; c < 128; c += 125) {           /* laterais c/ portas */
        rect_fast(c, HUD_H, 3, 62, COL_GREEN);
        rect_fast(c, 92, 3, 60, COL_GREEN);
        rect_fast(c, 74, 3, 2, COL_YELLOW);    /* batentes da porta */
        rect_fast(c, 92, 3, 2, COL_YELLOW);
    }
    p = vwall;
    for (c = 0; c < COLS - 1; c++)
        for (r = 0; r < ROWS; r++)
            if (*p++)
                rect_fast(21 + 21 * c, 14 + 34 * r, 3, 37, COL_GREEN);
    p = hwall;
    for (c = 0; c < COLS; c++)
        for (r = 0; r < ROWS - 1; r++)
            if (*p++)
                rect_fast(21 * c, 48 + 34 * r, 24, 3, COL_GREEN);
    /* radar: moldura e rotulo; os pontos sao incrementais */
    rect_fast(0, 152, 128, 40, COL_BLUE);
    draw_text(6, 154, "RADAR", COL_GREEN, 1);
    rect_fast(6, 160, 116, 24, COL_GREEN);
    rect_fast(7, 161, 114, 22, COL_BLUE);
    radar_dots = 0;
}

static void erase_bullet_at(int x, int y)
{
    rect_fast(x, y, 2, 2, COL_BLUE);
}

static void radar_dot(int x, int y, int w, unsigned char col)
{
    int rx = 8 + ((x + 4) * 7 >> 3);
    int ry = 162 + ((y - 9) >> 3);
    rect_fast(rx, ry, w, w, col);
    radar_dots++;
}

static void draw_radar(void)
{
    int i;
    struct Monster *m;
    radar_dots = 0;
    if (!radar_on)
        return;
    rect_fast(7, 161, 114, 22, COL_BLUE);
    m = monsters;
    for (i = 0; i < MAXMON; i++, m++) {
        unsigned char col;
        if (m->state != 1)
            continue;
        col = m->type == 1 ? COL_GREEN : COL_RED;
        if (m->type == 2 && ((frame_no >> 2) & 1))
            col = COL_YELLOW;           /* thorwor pisca */
        radar_dot(m->x, m->y, 2, col);
    }
    if (special_active && special_state == 1)
        radar_dot(special_x, special_y, 2,
                  ((frame_no >> 2) & 1) ? COL_YELLOW : COL_RED);
    if (!player_exploding)
        radar_dot(player_x, player_y, 3, COL_YELLOW);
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
    /* ordem inversa do desenho: guerreiro, especial, monstros */
    restore_under(0);
    restore_under(7);
    for (i = MAXMON - 1; i >= 0; i--)
        restore_under(1 + i);
}

static void draw_slot(int slot, int x, int y,
                      const unsigned char *spr)
{
    if (x < 0)
        x = 0;
    if (x > 116)
        x = 116;
    save_under(slot, x, y);
    blit_sprite(x, y, spr);
}

static void draw_entities(void)
{
    int i;
    struct Monster *m;
    struct EBullet *eb;
    m = monsters;
    for (i = 0; i < MAXMON; i++, m++) {
        if (m->state != 1 && m->state != 2)
            continue;
        if (m->state == 1 && m->type != 0)
            continue;                   /* invisivel: so no radar */
        draw_slot(1 + i, m->x, m->y,
                  m->state == 2 ? spr_explosion :
                  m->type == 0 ? spr_burwor :
                  m->type == 1 ? spr_garwor : spr_thorwor);
    }
    if (special_active)
        draw_slot(7, special_x, special_y,
                  special_state == 2 ? spr_explosion :
                  special_kind == 1 ? spr_worluk : spr_wizard);
    if (player_exploding)
        draw_slot(0, player_x, player_y, spr_explosion);
    else if (!(invuln > 0 && ((frame_no >> 2) & 1)))
        draw_slot(0, player_x, player_y, spr_warrior);
    if (player_bullet_active)
        rect_fast(pbullet_x, pbullet_y, 2, 2, COL_YELLOW);
    for (eb = ebullets; eb < ebullets + MAXEBULLETS; eb++)
        if (eb->active)
            rect_fast(eb->fx >> 4, eb->fy >> 4, 2, 2, COL_RED);
    draw_radar();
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
    if (m->type != 0)
        invisible_alive--;
    add_score(m->type == 0 ? 100 : m->type == 1 ? 200 : 500);
    sfx_start(2);
}

static int bullet_blocked(int bx, int by)
{
    if (bx < 3 || bx > 124)
        return !(by >= 76 && by <= 91);
    if (by < HUD_H + 3 || by > 147)
        return 1;
    return wall_at(bx + 1, by + 1);
}

static int bullet_wrap(int fx, int by)
{
    if (by >= 76 && by <= 91) {
        if (fx < 0)
            fx += 124 << 4;             /* tiro atravessa a porta */
        if (fx >= 127 << 4)
            fx -= 124 << 4;
    }
    return fx;
}

static int point_in(int bx, int by, int x, int y, int w, int h)
{
    return bx >= x && bx < x + w && by >= y && by < y + h;
}

static int overlaps(int x, int y)
{
    int dx = x - player_x;
    int dy = y - player_y;
    return dx > -6 && dx < 6 && dy > -9 && dy < 9;
}

/* encostou em monstro vivo ou no especial? */
static int touch_death(void)
{
    struct Monster *m;
    if (invuln > 0)
        return 0;
    for (m = monsters; m < monsters + MAXMON; m++)
        if (m->state == 1 && overlaps(m->x, m->y))
            return 3;
    if (special_active && special_state == 1 &&
        overlaps(special_x, special_y))
        return 4;
    return 0;
}

static int door_wrap(int nx, int ny)
{
    if (ny >= 74 && ny <= 84) {
        if (nx <= -1)
            return 114;                 /* porta esquerda -> direita */
        if (nx >= 121)
            return 6;                   /* porta direita -> esquerda */
    }
    return nx;
}

/* guerreiro: 4 direcoes, portas laterais teleportam */
static void update_player(int input)
{
    int dx, dy, mx, my, nx, ny;
    dx = (input & MOVE_RIGHT) ? 1 : 0;
    if (input & MOVE_LEFT) dx--;
    dy = (input & MOVE_DOWN) ? 1 : 0;
    if (input & MOVE_UP) dy--;
    if (dx)
        dy = 0;                         /* 4 direcoes, como o original */
    if (dx || dy) {
        face_x = dx;
        face_y = dy;
    }
    if (fire_cooldown > 0)
        fire_cooldown--;

    if (dx || dy) {
        move_inc(dx, dy, (54 * 17) >> 5, &mx, &my);
        nx = (player_fx + mx) >> 4;
        ny = (player_fy + my) >> 4;
        {
            int wx = door_wrap(nx, ny);
            if (wx != nx) {
                nx = wx;
                player_fx = nx << 4;
            }
        }
        if (!hitbox_wall(nx, ny)) {
            player_fx += mx;
            player_fy += my;
        } else if (dx && !hitbox_wall(nx, player_y)) {
            player_fx += mx;
        } else if (dy && !hitbox_wall(player_x, ny)) {
            player_fy += my;
        }
        player_x = player_fx >> 4;
        player_y = player_fy >> 4;
    }

    if ((input & MOVE_FIRE) && !player_bullet_active &&
        fire_cooldown == 0) {
        move_inc(face_x, face_y, (150 * 17) >> 5, &mx, &my);
        player_bullet_active = 1;
        pbullet_fx = player_fx + (4 + face_x * 6) * 16;
        pbullet_fy = player_fy + (5 + face_y * 6) * 16;
        pbullet_vx = mx;
        pbullet_vy = my;
        pbullet_x = pbullet_fx >> 4;
        pbullet_y = pbullet_fy >> 4;
        shots_fired++;
        fire_cooldown = 6;
        sfx_start(1);
    }
}

/* devolve 1 se tiro inimigo matou o guerreiro */
static int update_bullets(void)
{
    int s, bx, by;
    struct Monster *m;
    struct EBullet *eb;
    if (player_bullet_active) {
        int pvx = pbullet_vx / 3;
        int pvy = pbullet_vy / 3;
        for (s = 0; s < 3 && player_bullet_active; s++) {
            pbullet_fx += pvx;
            pbullet_fy += pvy;
            by = pbullet_fy >> 4;
            pbullet_fx = bullet_wrap(pbullet_fx, by);
            bx = pbullet_fx >> 4;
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
                    kill_monster(m);
                    break;
                }
            if (player_bullet_active && special_active &&
                special_state == 1 &&
                point_in(bx, by, special_x, special_y, 8, 10)) {
                player_bullet_active = 0;
                special_state = 2;
                special_timer = 14;
                if (special_kind == 1) {
                    worluk_killed++;
                    double_next = 1;
                    add_score(1000);
                    sfx_start(4);
                } else {
                    wizard_killed++;
                    double_next = 1;
                    add_score(2500);
                    sfx_start(4);
                }
            }
        }
    }
    for (eb = ebullets; eb < ebullets + MAXEBULLETS; eb++) {
        if (!eb->active)
            continue;
        {
            int evx = eb->vx / 3;
            int evy = eb->vy / 3;
            for (s = 0; s < 3 && eb->active; s++) {
            eb->fx += evx;
            eb->fy += evy;
            by = eb->fy >> 4;
            eb->fx = bullet_wrap(eb->fx, by);
            bx = eb->fx >> 4;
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
    }
    return 0;
}

static int monster_try_move(struct Monster *m, int dx, int dy,
                            int inc)
{
    int mx, my, nx, ny;
    if (dx == 0 && dy == 0)
        return 0;
    move_inc(dx, dy, inc, &mx, &my);
    nx = (m->fx + mx) >> 4;
    ny = (m->fy + my) >> 4;
    {
        int wx = door_wrap(nx, ny);
        if (wx != nx) {
        m->fx = wx << 4;                /* porta: teleporta */
        m->fy += my;
        return 1;
        }
    }
    if (hitbox_wall(nx, ny))
        return 0;
    m->fx += mx;
    m->fy += my;
    return 1;
}

static void enemy_shoot(int from_fx, int from_fy, int adx, int ady)
{
    int sx, sy, mx, my, active;
    struct EBullet *eb, *free_slot;
    active = 0;
    free_slot = 0;
    for (eb = ebullets; eb < ebullets + MAXEBULLETS; eb++)
        if (eb->active)
            active++;
        else if (!free_slot)
            free_slot = eb;
    if (active >= max_ebullets || !free_slot)
        return;
    sx = isign(adx);
    sy = isign(ady);
    if (iabs(ady) * 2 < iabs(adx)) sy = 0;
    if (iabs(adx) * 2 < iabs(ady)) sx = 0;
    if (sx == 0 && sy == 0)
        sx = 1;
    move_inc(sx, sy, ebullet_inc, &mx, &my);
    free_slot->active = 1;
    free_slot->fx = from_fx + (4 + sx * 6) * 16;
    free_slot->fy = from_fy + (5 + sy * 6) * 16;
    free_slot->vx = mx;
    free_slot->vy = my;
    enemy_shots_fired++;
    sfx_start(1);
}

static void monster_maybe_shoot(struct Monster *m, int adx, int ady)
{
    if (m->cooldown > 0)
        return;
    if (iabs(ady) >= 5 && iabs(adx) >= 5 &&
        iabs(iabs(adx) - iabs(ady)) >= 5) {
        m->cooldown = 6;                /* nao esta alinhado */
        return;
    }
    if ((int)(rng_next() & 63) >= 29 + cap_hi(level_no, 9) * 3) {
        m->cooldown = 12;               /* hesitou */
        return;
    }
    enemy_shoot(m->fx, m->fy, adx, ady);
    m->cooldown = (unsigned char)(mon_fire_base + rand_below(30));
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
        if (dx || dy) {
            if (!monster_try_move(m, dx, dy, inc)) {
                if (!monster_try_move(m, dx, 0, inc))
                    monster_try_move(m, 0, dy, inc);
            }
            m->x = (unsigned char)(m->fx >> 4);
            m->y = (unsigned char)(m->fy >> 4);
        }
        monster_maybe_shoot(m, adx, ady);
    }
}

/* Worluk foge voando para a porta mais perto (sobre as paredes);
 * o mago fica parado, atira e se teleporta.
 * Devolve 3 quando a caverna termina (fuga ou mago morto). */
static int update_special(int dt)
{
    int dx, dy, mx, my, x, y;
    if (!special_active)
        return 0;
    if (special_state == 2) {
        special_timer -= dt;
        if (special_timer > 0)
            return 0;
        if (special_kind == 1) {
            spawn_wizard();
            return 0;
        }
        special_active = 0;
        return 3;
    }
    if (special_kind == 1) {
        dx = special_x < 64 ? -1 : 1;
        dy = special_y < 77 ? 1 : special_y > 81 ? -1 : 0;
        move_inc(dx, dy, ((30 + cap_hi(level_no, 9) * 2) * 17) >> 5,
                 &mx, &my);
        special_fx += mx * dt;
        special_fy += my * dt;
        special_x = special_fx >> 4;
        special_y = special_fy >> 4;
        if (special_x <= -2 || special_x >= 122) {
            worluk_escaped++;
            double_next = 0;
            special_active = 0;
            return 3;
        }
        return 0;
    }
    /* mago */
    special_timer -= dt;
    if (special_timer <= 0) {
        place_far(&x, &y);
        special_x = x;
        special_y = y;
        special_fx = x << 4;
        special_fy = y << 4;
        special_timer = 75;
        wizard_teleports++;
        sfx_start(6);
    }
    if (special_cooldown > dt)
        special_cooldown -= dt;
    else
        special_cooldown = 0;
    if (special_cooldown == 0) {
        enemy_shoot(special_fx, special_fy,
                    player_x - special_x, player_y - special_y);
        special_cooldown = 50;
    }
    return 0;
}

static void death_animation(void)
{
    int i;
    sfx_start(3);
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
    ay_tone(0, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void play_game(void)
{
    unsigned int last_ticks = ticks;

    game_state = 1;
    radar_on = 1;
    score = 0;
    lives = 3;
    level_no = 1;
    double_points = 1;
    double_next = 0;
    death_cause = 0;
    shots_fired = 0;
    enemy_shots_fired = 0;
    monsters_killed = 0;
    worluk_killed = 0;
    wizard_killed = 0;
    worluk_escaped = 0;
    wizard_teleports = 0;
    setup_room();
    draw_scene();
    mirror_score();

    while (lives > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)(now - last_ticks) / 12;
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
            update_player(input);
            result = update_bullets();
            if (invuln > 0)
                invuln--;
        }
        if (result == 0) {
            update_monsters(dt);
            result = update_special(dt);
            if (result == 0 && phase == 0 && monsters_left == 0)
                spawn_worluk();
            if (result == 0) {
                int cause = touch_death();
                if (cause) {
                    death_cause = cause;
                    result = 1;
                }
            }
        }

        if (result == 3) {              /* proxima caverna */
            level_no++;
            double_points = double_next ? 2 : 1;
            double_next = 0;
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
            double_next = 0;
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
        {28, 24, COL_YELLOW, 3, "WIZARD"},
        {28, 46, COL_YELLOW, 3, "OF WOR"},
        {10, 146, COL_RED, 1, "BURWOR GARWOR THORWOR"},
        {14, 156, COL_GREEN, 1, "GARWOR E THORWOR INVISIVEIS"},
        {24, 170, COL_YELLOW, 1, "MARCELO COELHO SILVA"}
    };
    base_seed = 0xCAFE;
    level_no = 1;
    score = 0;
    lives = 3;
    double_points = 1;
    double_next = 0;
    radar_on = 0;
    setup_room();
    /* vitrine: guerreiro, os 3 monstros, Worluk e o mago */
    player_x = 12; player_y = 100;
    invuln = 0;
    monsters[0].state = 1;
    monsters[0].type = 0;
    monsters[0].x = 30;
    monsters[0].y = 100;
    for (i = 1; i < MAXMON; i++)
        monsters[i].state = 0;
    special_active = 1;
    special_kind = 1;
    special_state = 1;
    special_x = 84;
    special_y = 100;
    draw_scene();
    draw_box(18, 18, 92, 52);
    draw_box(4, 140, 120, 50);
    draw_texts(texts, 5);
    draw_entities();
    blit_sprite(48, 100, spr_garwor);
    blit_sprite(66, 100, spr_thorwor);
    blit_sprite(104, 100, spr_wizard);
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
        if ((frame_no & 3) == 0) {      /* anima a vitrine */
            erase_entities();
            draw_entities();
            blit_sprite(48, 100, spr_garwor);
            blit_sprite(66, 100, spr_thorwor);
            blit_sprite(104, 100, spr_wizard);
        }
        if ((frame_no & 15) == 0) {
            rect_fast(14, 184, 100, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text(20, 185, "M TECLADO FOGO JOYSTICK",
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
    draw_score(46, 86);
    draw_radar();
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

/*
 * COSMIC ARK MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica das duas fases alternadas:
 * (1) no espaco, a arca fica no centro da tela atirando em
 * 8 direcoes contra meteoros que vem de todos os lados, com
 * escudo de energia que drena ao ser atingido e regenera;
 * (2) no planeta, o modulo de resgate pousa/voa sobre a
 * superficie e o feixe trator iça as criaturas que correm no
 * chao (duas por planeta), desviando dos tiros das torres (o
 * feixe tambem desativa uma torre por alguns segundos).
 * Completar o par espaco+planeta avanca o sistema, com meteoros
 * e torres mais rapidos. Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos e sons sao originais.
 * Credito: Marcelo Coelho Silva.
 * Conjunto MC 1000 Software, no 36 do catalogo Top 100 do
 * Atari 2600.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall! MC-1000): modo de jogo (gaming mode) com fita
 * -subtype=gaming (TLOAD), pagina 0x0100-0x01FF reinicializada,
 * placar espelhado, IRQ da ROM nao encadeada, IRQ propria de
 * 368 Hz so contando ticks, matriz lida direto pelo AY-3-8910
 * (reg7 reescrito a cada varredura), entrada escolhida por quem
 * comeca (tecla=teclado, fogo=joystick), desenho incremental
 * (so as caixas das entidades sao apagadas, com retangulos
 * rapidos na cor do fundo) e movimento compensado por dt.
 *
 * Video CG6 (128x192, 4 cores, CSS=0: verde/amarelo/azul/
 * vermelho), porta 0x80=0x98, VRAM 0x8000. CG6 e nao RG6/HGR:
 * a cena pede cor para distinguir arca (amarela/verde),
 * meteoros e torres (vermelhos), criaturas (verdes/amarelas) e
 * o espaco/ceu (azul); o RG6 daria resolucao mas so 2 cores e
 * tudo viraria silhueta. A resolucao de 128 ja basta: a arca e
 * fixa no centro e os alvos sao grandes.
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

#define AY_MIXER 0x5C
#define HUD_H    16
#define ARK_CX   64
#define ARK_CY   104
#define GROUND_Y 172
#define MAXMET   6
#define MAXBUL   4
#define MAXTSHOT 6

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
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}}, {':', {0,2,0,2,0}},
    {'K', {5,5,6,5,5}},
       {'/', {1,1,2,4,4}}, {0, {0,0,0,0,0}}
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
    int n = 0;
    while (s[n])
        n++;
    return n * 4 * scale - scale;
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((128 - text_w(s, scale)) / 2, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits, unsigned char c)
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



/* ---------------- som (AY-3-8910), efeitos originais ----------
 * Canal A: tons. Ruido no canal C: explosoes. Mixer 0x5C: IOA
 * saida (bit6=1), IOB entrada (bit7=0), tom A ligado, ruido so
 * no C. A varredura da matriz reescreve o mesmo reg7. */
static int sfx_frames;
static int sfx_kind; /*1 tiro 2 explosao 3 escudo 4 resgate
                        5 torre 6 fanfarra 7 morte 8 feixe*/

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

static void sfx_start(int kind)
{
    static const unsigned char dur[9] =
        {0, 7, 18, 14, 36, 10, 54, 44, 6};
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
    } else if (sfx_kind == 1) {
        ay_tone(0, 90 + (7 - sfx_frames) * 45, 10);    /* tiro */
    } else if (sfx_kind == 2) {
        ay_noise(6, 12);                               /* explosao */
        ay_tone(0, 500, 5);
    } else if (sfx_kind == 3) {
        ay_tone(0, 220 + (14 - sfx_frames) * 30, 12);  /* escudo */
        ay_noise(12, 8);
    } else if (sfx_kind == 4 || sfx_kind == 6) {
        ay_tone(0, 255 - (((sfx_kind == 4 ? 36 : 54) - sfx_frames)
                 / 9) * 42, 11);
    } else if (sfx_kind == 5) {
        ay_tone(0, 640 - (10 - sfx_frames) * 40, 9);   /* torre */
    } else if (sfx_kind == 7) {
        ay_tone(0, 110 + (44 - sfx_frames) * 16, 12);  /* morte */
        ay_noise(9, 10);
    } else {
        ay_tone(0, 96, 6);                             /* feixe */
    }
}

/* ---------------- estado exposto (smoke le pelo .map) --------- */
unsigned int score;
int lives;
int system_no;
int phase;                 /* 0 espaco, 1 planeta */
int energy;                /* escudo/modulo, 0..100 */
int aim_dx, aim_dy;
int quota;                 /* meteoros para fechar a fase 1 */
int meteors_killed;
int shots_fired;
int shield_hits;
int creatures_rescued;     /* total da partida */
int rescued_this;          /* neste planeta (meta 2) */
int module_x, module_y;
int beam_on;
int creature0_x, creature0_y;
int tower_shots;
int towers_disabled;
int frame_no;

static unsigned int hi_score;
static unsigned int next_extra;
static int drawn_phase;
static int banner_frames;
static int invuln;
static int since_hit;
static int regen_acc;
static int cooldown;
static int spawn_timer;
static int spawned;
static unsigned int rng_state;

static int met_on[MAXMET], met_x[MAXMET], met_y[MAXMET];
static int met_vx[MAXMET], met_vy[MAXMET];
static int bul_on[MAXBUL], bul_x[MAXBUL], bul_y[MAXBUL];
static int bul_vx[MAXBUL], bul_vy[MAXBUL];
static int cr_x[2], cr_y[2], cr_dir[2], cr_state[2], cr_acc[2];
static int tw_off[2], tw_timer[2], tw_charge[2];
static int tsh_on[MAXTSHOT], tsh_x[MAXTSHOT], tsh_y[MAXTSHOT];
static int tsh_vx[MAXTSHOT], tsh_vy[MAXTSHOT];

static int rnd(int n)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    rng_state ^= rng_state << 8;
    return (int)(rng_state % (unsigned int)n);
}

static int iabs(int v) { return v < 0 ? -v : v; }

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static void add_score(int pts)
{
    score = (unsigned int)((int)score + pts);
    if (score >= next_extra) {
        next_extra += 10000U;
        if (lives < 5)
            lives++;
        sfx_start(6);
    }
    mirror_score();
}

/* ---------------- fundo --------------------------------------- */
static int tower_x(int i) { return i ? 108 : 10; }

/* ---------------- HUD ----------------------------------------- */
static int hud_score, hud_lives, hud_sys, hud_energy, hud_obj;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        {
            static const char *lab[4] =
                {"PONTOS", "SIST", "VIDAS", "ENERGIA"};
            static const unsigned char lx[4] = {2, 52, 82, 2};
            int i;
            for (i = 0; i < 4; i++)
                draw_text(lx[i], i < 3 ? 2 : 9, lab[i],
                          COL_GREEN, 1);
        }
        hud_score = hud_lives = hud_sys = hud_energy = hud_obj = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(27, 2, 20, 5, COL_BLUE);
        draw_num(27, 2, score, 5, COL_YELLOW);
    }
    if (system_no != hud_sys) {
        hud_sys = system_no;
        rect_fast(69, 2, 8, 5, COL_BLUE);
        draw_num(69, 2, (unsigned int)system_no, 2, COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(104, 1, 24, 6, COL_BLUE);
        for (i = 0; i < lives && i < 4; i++) {
            rect_fast(104 + i * 6, 3, 4, 2, COL_YELLOW);
            rect_fast(104 + i * 6 + 1, 2, 2, 1, COL_GREEN);
        }
    }
    if (energy != hud_energy) {
        unsigned char c = energy > 50 ? COL_GREEN :
                          energy > 25 ? COL_YELLOW : COL_RED;
        hud_energy = energy;
        rect_fast(31, 9, 42, 5, COL_BLUE);
        rect_fast(31, 9, 42, 1, COL_YELLOW);
        rect_fast(31, 13, 42, 1, COL_YELLOW);
        if (energy > 0)
            rect_fast(32, 10, energy * 2 / 5, 3, c);
    }
    {
        int obj = phase == 0 ? meteors_killed : rescued_this;
        if (obj != hud_obj || force) {
            hud_obj = obj;
            rect_fast(78, 9, 50, 5, COL_BLUE);
            draw_text(78, 9, phase == 0 ? "MET" : "CRIAT",
                      COL_GREEN, 1);
            draw_num(99, 9, (unsigned int)obj, 2, COL_YELLOW);
            draw_text(107, 9, "/", COL_GREEN, 1);
            draw_num(111, 9,
                     (unsigned int)(phase == 0 ? quota : 2), 2,
                     COL_YELLOW);
        }
    }
}

/* ---------------- desenhos das entidades (originais) ---------- */
static const signed char ring_off[16][2] = {
    {16,0},{15,5},{11,9},{6,12},{0,13},{-6,12},{-11,9},{-15,5},
    {-16,0},{-15,-5},{-11,-9},{-6,-12},{0,-13},{6,-12},{11,-9},
    {15,-5}
};


/* retangulos por tabela (dx,dy,w,h,cor; termina em -128):
 * economiza codigo contra dezenas de chamadas rect_fast */
static void draw_rects(int x, int y, const signed char *t)
{
    for (; *t != -128; t += 5)
        rect_fast(x + t[0], y + t[1], t[2], t[3],
                  (unsigned char)t[4]);
}
static const signed char ark_rects[] = {
    -5,-10,10,2,1, -7,-8,14,3,1, -2,-8,4,3,2,
    -11,-5,22,3,0, -9,-2,18,3,0, -6,1,12,3,1,
    -8,4,2,4,3, 6,4,2,4,3, -128
};
static const signed char met_rects[] = {
    -1,-4,4,2,3, -4,-2,8,3,3, -3,1,9,2,3, -1,3,4,2,3,
    0,-2,3,3,1, -128
};
static const signed char mod_rects[] = {
    3,0,8,3,1, 5,1,4,2,2, 0,3,14,4,0, 2,7,10,2,1,
    1,9,2,3,3, 11,9,2,3,3, -128
};
static const signed char twr_rects[] = {
    2,0,6,4,1, 1,4,8,8,3, 0,12,10,12,3, 4,6,2,2,2, -128
};

static void draw_ark(void)
{
    int i;
    unsigned char sc = energy > 50 ? COL_GREEN :
                       energy > 25 ? COL_YELLOW : COL_RED;
    draw_rects(ARK_CX, ARK_CY, ark_rects);
    for (i = 0; i < 4; i++)
        rect_fast(ARK_CX - 8 + i * 5, ARK_CY - 4, 2, 2, COL_BLUE);
    if (invuln <= 0 || (frame_no & 4))
        for (i = 0; i < 16; i++)
            plot(ARK_CX + ring_off[i][0], ARK_CY + ring_off[i][1], sc);
    rect_fast(ARK_CX + aim_dx * 20 - 1, ARK_CY + aim_dy * 16 - 1,
              3, 3, COL_RED);
}

static void draw_meteor(int x, int y)
{
    draw_rects(x, y, met_rects);
}

static void draw_tower(int i)
{
    int tx = tower_x(i);
    if (tw_off[i] > 0) {
        rect_fast(tx, 148, 10, GROUND_Y - 148, COL_BLUE);
        rect_fast(tx, 148, 10, 2, COL_YELLOW);
        rect_fast(tx, GROUND_Y - 2, 10, 2, COL_YELLOW);
        rect_fast(tx, 148, 2, GROUND_Y - 148, COL_YELLOW);
        rect_fast(tx + 8, 148, 2, GROUND_Y - 148, COL_YELLOW);
        return;
    }
    draw_rects(tx, 148, twr_rects);
    rect_fast(i ? tx - 2 : tx + 8, 149, 4, 2, COL_YELLOW);
}

static void draw_module(void)
{
    if (invuln > 0 && (frame_no & 4))
        return;
    draw_rects(module_x, module_y, mod_rects);
}

static void draw_creature(int i)
{
    int x = cr_x[i], y = cr_y[i];
    unsigned char body = i ? COL_YELLOW : COL_GREEN;
    unsigned char alt = i ? COL_GREEN : COL_YELLOW;
    int leg = (frame_no >> 2) & 1;
    rect_fast(x + 2, y, 6, 1, COL_RED);
    rect_fast(x + 2, y + 1, 6, 4, body);
    plot(x + 3, y + 2, COL_BLUE);
    plot(x + 6, y + 2, COL_BLUE);
    rect_fast(x + 1, y + 5, 8, 3, alt);
    {
        int lx = cr_state[i] == 1 ? 1 : leg ? 1 : 3;
        rect_fast(x + lx, y + 8, 2, 2, body);
        rect_fast(x + lx + 5, y + 8, 2, 2, body);
    }
}

static int beam_cx(void) { return module_x + 7; }

static void draw_beam(int erase)
{
    /* cone em faixas rect_fast: apagar usa as mesmas faixas na
     * cor do fundo (chao/torres sao redesenhados depois) */
    int cx = beam_cx();
    int top = module_y + 11;
    int h = GROUND_Y - top;
    int k;
    unsigned char edge = erase ? COL_BLUE : COL_YELLOW;
    unsigned char mid = erase ? COL_BLUE : COL_GREEN;
    for (k = 0; k < 4; k++) {
        int y = top + h * k / 4;
        int hh = h / 4 + 1;
        int off = 2 + k * 2;
        rect_fast(cx - off - 1, y, 2, hh, edge);
        rect_fast(cx + off - 1, y, 2, hh, edge);
        if ((k & 1) == 0)
            rect_fast(cx - 1, y, 2, hh, mid);
    }
}

/* ---------------- cena / entidades: apagar e desenhar --------- */
static void draw_scene(void)
{
    int x, y, i;
    draw_hud(1);
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    {
        unsigned int st = 0x1234U + (unsigned int)system_no * 77U;
        for (i = 0; i < 80; i++) {
            st = st * 25173U + 13849U;
            x = (st >> 8) & 127;
            st = st * 25173U + 13849U;
            y = HUD_H + 2 + ((st >> 8) % 150);
            if (phase == 0 || y < GROUND_Y - 4)
                plot(x, y, COL_YELLOW);     /* estrelas */
        }
    }
    if (phase == 1) {
        rect_fast(0, GROUND_Y, 128, 192 - GROUND_Y, COL_GREEN);
        for (y = GROUND_Y; y < 192; y++)
            for (x = 0; x < 128; x++)
                if (((x + y * 5) & 31) == 0)
                    plot(x, y, COL_YELLOW);
        /* crateras */
        for (i = 0; i < 3; i++)
            rect_fast(24 + i * 34, GROUND_Y + 6, 12, 2, COL_YELLOW);
        draw_tower(0);
        draw_tower(1);
    }
    drawn_phase = phase;
}

static void erase_entities(void)
{
    /* apagar = retangulo na cor do fundo (asm, rapido); estrelas
     * sob a entidade sao comidas e voltam na proxima cena, e no
     * planeta chao/torres sao redesenhados em draw_entities */
    int i;
    if (phase == 0) {
        rect_fast(ARK_CX + aim_dx * 20 - 1, ARK_CY + aim_dy * 16 - 1,
                  3, 3, COL_BLUE);
        for (i = 0; i < 16; i++)
            plot(ARK_CX + ring_off[i][0], ARK_CY + ring_off[i][1],
                 COL_BLUE);
        for (i = 0; i < MAXMET; i++)
            if (met_on[i])
                rect_fast((met_x[i] >> 2) - 6, (met_y[i] >> 2) - 6,
                          13, 13, COL_BLUE);
        for (i = 0; i < MAXBUL; i++)
            if (bul_on[i])
                rect_fast((bul_x[i] >> 2) - 2, (bul_y[i] >> 2) - 2,
                          5, 5, COL_BLUE);
    } else {
        if (beam_on)
            draw_beam(1);
        rect_fast(module_x - 1, module_y - 1, 16, 14, COL_BLUE);
        for (i = 0; i < 2; i++)
            if (cr_state[i] != 2)
                rect_fast(cr_x[i] - 1, cr_y[i] - 1, 12, 12, COL_BLUE);
        for (i = 0; i < MAXTSHOT; i++)
            if (tsh_on[i])
                rect_fast((tsh_x[i] >> 2) - 2, (tsh_y[i] >> 2) - 2,
                          5, 5, COL_BLUE);
    }
}

static void draw_entities(void)
{
    int i;
    if (phase == 0) {
        for (i = 0; i < MAXMET; i++)
            if (met_on[i])
                draw_meteor(met_x[i] >> 2, met_y[i] >> 2);
        draw_ark();
        for (i = 0; i < MAXBUL; i++)
            if (bul_on[i])
                rect_fast((bul_x[i] >> 2) - 1, (bul_y[i] >> 2) - 1, 3, 3,
                          COL_YELLOW);
    } else {
        rect_fast(0, GROUND_Y, 128, 192 - GROUND_Y, COL_GREEN);
        draw_tower(0);
        draw_tower(1);
        if (beam_on)
            draw_beam(0);
        for (i = 0; i < 2; i++)
            if (cr_state[i] != 2)
                draw_creature(i);
        draw_module();
        for (i = 0; i < MAXTSHOT; i++)
            if (tsh_on[i])
                rect_fast((tsh_x[i] >> 2) - 1, (tsh_y[i] >> 2) - 1, 3, 3,
                          COL_RED);
    }
}

/* ---------------- fases --------------------------------------- */
static void clear_entities(void)
{
    {
        int i;
        for (i = 0; i < MAXMET; i++)
            met_on[i] = 0;
        for (i = 0; i < MAXBUL; i++)
            bul_on[i] = 0;
        for (i = 0; i < MAXTSHOT; i++)
            tsh_on[i] = 0;
    }
    beam_on = 0;
    cooldown = 0;
}

static void setup_phase_entities(void)
{
    int i;
    clear_entities();
    invuln = 60;
    since_hit = 999;
    if (phase == 0) {
        quota = 8 + system_no * 2;
        if (quota > 20)
            quota = 20;
        meteors_killed = 0;
        spawned = 0;
        spawn_timer = 25;
        aim_dx = 0;
        aim_dy = -1;
    } else {
        module_x = 57;
        module_y = 42;
        for (i = 0; i < 2; i++) {
            if (cr_state[i] == 2 && rescued_this > 0)
                continue;           /* ja resgatada: fica fora */
            cr_state[i] = 0;
            cr_x[i] = i ? 84 : 34;
            cr_y[i] = GROUND_Y - 10;
            cr_dir[i] = i ? -1 : 1;
            cr_acc[i] = 0;
        }
        creature0_x = cr_x[0];
        creature0_y = cr_y[0];
        for (i = 0; i < 2; i++) {
            tw_off[i] = 0;
            tw_charge[i] = 0;
            tw_timer[i] = 80 + i * 55;
        }
    }
}

static void start_phase(int p, int banner)
{
    phase = p;
    setup_phase_entities();
    draw_scene();
    draw_entities();
    draw_hud(1);
    if (banner) {
        banner_frames = 45;
        rect_fast(14, 78, 100, 30, COL_GREEN);
        rect_fast(16, 80, 96, 26, COL_BLUE);
        draw_text_c(84, phase == 0 ? "ESPACO" : "PLANETA",
                    COL_YELLOW, 2);
        draw_text_c(97, phase == 0 ? "DEFENDA A ARCA" :
                    "RESGATE 2 CRIATURAS", COL_GREEN, 1);
        sfx_start(6);
    } else {
        banner_frames = 0;
    }
}

/* devolve 1 se a energia acabou (perdeu vida) */
static int damage(int amount)
{
    if (invuln > 0)
        return 0;
    energy -= amount;
    since_hit = 0;
    shield_hits++;
    if (energy <= 0) {
        energy = 0;
        return 1;
    }
    invuln = 45;
    sfx_start(3);
    return 0;
}

static void regen_step(void)
{
    since_hit++;
    if (since_hit > 90 && energy < 100) {
        regen_acc++;
        if (regen_acc >= (phase == 0 ? 10 : 18)) {
            regen_acc = 0;
            energy++;
        }
    }
}

/* ---------------- fase 1: defesa no espaco -------------------- */
static void spawn_meteor(void)
{
    int i, x, y, tx, ty, dx, dy, steps, speedq;
    for (i = 0; i < MAXMET; i++)
        if (!met_on[i])
            break;
    if (i >= MAXMET)
        return;
    if (spawned == 0) {
        x = ARK_CX;                 /* primeiro: de cima, reto */
        y = 22;
        tx = ARK_CX;
        ty = ARK_CY;
    } else {
        int side = rnd(4);
        if (side == 0)      { x = 6 + rnd(116); y = 20; }
        else if (side == 1) { x = 6 + rnd(116); y = 186; }
        else if (side == 2) { x = 4;   y = 24 + rnd(158); }
        else                { x = 124; y = 24 + rnd(158); }
        tx = ARK_CX + rnd(25) - 12;
        ty = ARK_CY + rnd(21) - 10;
    }
    dx = tx - x;
    dy = ty - y;
    steps = iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy);
    if (steps == 0)
        steps = 1;
    speedq = 2 + system_no / 2 + rnd(2);
    if (speedq > 6)
        speedq = 6;
    met_on[i] = 1;
    met_x[i] = x << 2;
    met_y[i] = y << 2;
    met_vx[i] = dx * speedq / steps;
    met_vy[i] = dy * speedq / steps;
    if (met_vx[i] == 0 && met_vy[i] == 0)
        met_vy[i] = speedq;
    spawned++;
}

static int update_space(int input)
{
    int i, j, active;
    /* mira em 8 direcoes */
    {
        int dx = (input & MOVE_RIGHT) ? 1 :
                 (input & MOVE_LEFT) ? -1 : 0;
        int dy = (input & MOVE_DOWN) ? 1 :
                 (input & MOVE_UP) ? -1 : 0;
        if (dx || dy) {
            aim_dx = dx;
            aim_dy = dy;
        }
    }
    if (cooldown > 0)
        cooldown--;
    if ((input & MOVE_FIRE) && cooldown <= 0) {
        for (i = 0; i < MAXBUL; i++)
            if (!bul_on[i])
                break;
        if (i < MAXBUL) {
            int diag = aim_dx && aim_dy;
            bul_on[i] = 1;
            bul_x[i] = (ARK_CX + aim_dx * 12) << 2;
            bul_y[i] = (ARK_CY + aim_dy * 10) << 2;
            bul_vx[i] = aim_dx * (diag ? 8 : 12);
            bul_vy[i] = aim_dy * (diag ? 8 : 12);
            cooldown = 8;
            shots_fired++;
            sfx_start(1);
        }
    }
    /* surgimento de meteoros */
    active = 0;
    for (i = 0; i < MAXMET; i++)
        if (met_on[i])
            active++;
    if (spawn_timer > 0)
        spawn_timer--;
    else if (active < 3 + system_no / 2 && active < MAXMET) {
        int interval = 72 - system_no * 6;
        spawn_meteor();
        spawn_timer = interval < 34 ? 34 : interval;
    }
    /* tiros */
    for (i = 0; i < MAXBUL; i++) {
        if (!bul_on[i])
            continue;
        bul_x[i] += bul_vx[i];
        bul_y[i] += bul_vy[i];
        if (bul_x[i] < 0 || bul_x[i] > 127 << 2 ||
            bul_y[i] < HUD_H << 2 || bul_y[i] > 191 << 2)
            bul_on[i] = 0;
    }
    /* meteoros */
    for (i = 0; i < MAXMET; i++) {
        int mx, my, dx, dy;
        if (!met_on[i])
            continue;
        met_x[i] += met_vx[i];
        met_y[i] += met_vy[i];
        mx = met_x[i] >> 2;
        my = met_y[i] >> 2;
        if (mx < -8 || mx > 136 || my < 8 || my > 200) {
            met_on[i] = 0;
            continue;
        }
        /* tiro x meteoro */
        for (j = 0; j < MAXBUL; j++) {
            if (!bul_on[j])
                continue;
            dx = (bul_x[j] >> 2) - mx;
            dy = (bul_y[j] >> 2) - my;
            if (dx * dx + dy * dy <= 36) {
                bul_on[j] = 0;
                met_on[i] = 0;
                meteors_killed++;
                add_score(100);
                sfx_start(2);
                break;
            }
        }
        if (!met_on[i])
            continue;
        /* meteoro x escudo */
        dx = mx - ARK_CX;
        dy = my - ARK_CY;
        if (iabs(dx) < 17 && iabs(dy) < 15 &&
            dx * dx + dy * dy <= 225) {
            met_on[i] = 0;
            if (damage(16))
                return 1;
        }
    }
    regen_step();
    if (meteors_killed >= quota)
        return 2;                   /* fase cumprida */
    return 0;
}

/* ---------------- fase 2: resgate no planeta ------------------ */
static void tower_fire(int t)
{
    int i, sx, sy, dx, dy, steps, speedq;
    for (i = 0; i < MAXTSHOT; i++)
        if (!tsh_on[i])
            break;
    if (i >= MAXTSHOT)
        return;
    sx = tower_x(t) + 5;
    sy = 147;
    dx = module_x + 7 - sx;
    dy = module_y + 5 - sy;
    steps = iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy);
    if (steps == 0)
        steps = 1;
    speedq = 5 + system_no;
    if (speedq > 10)
        speedq = 10;
    tsh_on[i] = 1;
    tsh_x[i] = sx << 2;
    tsh_y[i] = sy << 2;
    tsh_vx[i] = dx * speedq / steps;
    tsh_vy[i] = dy * speedq / steps;
    tower_shots++;
    sfx_start(5);
}

static int update_planet(int input)
{
    int i;
    /* modulo voa nas 4 direcoes */
    if (input & MOVE_LEFT)
        module_x -= 2;
    if (input & MOVE_RIGHT)
        module_x += 2;
    if (input & MOVE_UP)
        module_y -= 2;
    if (input & MOVE_DOWN)
        module_y += 2;
    if (module_x < 2) module_x = 2;
    if (module_x > 112) module_x = 112;
    if (module_y < 22) module_y = 22;
    if (module_y > 138) module_y = 138;
    beam_on = (input & MOVE_FIRE) != 0;
    if (beam_on && sfx_frames <= 0)
        sfx_start(8);

    /* criaturas */
    for (i = 0; i < 2; i++) {
        if (cr_state[i] == 2)
            continue;
        if (cr_state[i] == 0) {
            if (beam_on && iabs(cr_x[i] + 5 - beam_cx()) <= 8 &&
                module_y < 140) {
                cr_state[i] = 1;
            } else {
                cr_acc[i]++;
                if (cr_acc[i] >= 2) {  /* ~15 px/s, mais rapido
                                           nos sistemas altos */
                    cr_acc[i] = 0;
                    cr_x[i] += cr_dir[i] *
                        (system_no >= 4 ? 2 : 1);
                    if (cr_x[i] < 24) {
                        cr_x[i] = 24;
                        cr_dir[i] = 1;
                    }
                    if (cr_x[i] > 94) {
                        cr_x[i] = 94;
                        cr_dir[i] = -1;
                    }
                    if (rnd(90) == 0)
                        cr_dir[i] = -cr_dir[i];
                }
            }
        }
        if (cr_state[i] == 1) {
            if (beam_on && iabs(cr_x[i] + 5 - beam_cx()) <= 11) {
                cr_y[i] -= 1;       /* içada pelo feixe */
                cr_x[i] += (beam_cx() - 5 > cr_x[i]) ? 1 :
                           (beam_cx() - 5 < cr_x[i]) ? -1 : 0;
                if (cr_y[i] <= module_y + 12) {
                    cr_state[i] = 2;
                    rescued_this++;
                    creatures_rescued++;
                    add_score(500);
                    sfx_start(4);
                    if (rescued_this >= 2)
                        return 2;   /* planeta cumprido */
                }
            } else {
                cr_y[i] += 2;       /* cai de volta */
                if (cr_y[i] >= GROUND_Y - 10) {
                    cr_y[i] = GROUND_Y - 10;
                    cr_state[i] = 0;
                }
            }
        }
    }
    creature0_x = cr_x[0];
    creature0_y = cr_y[0];

    /* feixe sobre a torre: desativa por ~8 s */
    for (i = 0; i < 2; i++) {
        if (tw_off[i] > 0) {
            tw_off[i]--;
            continue;
        }
        if (beam_on && iabs(beam_cx() - (tower_x(i) + 5)) <= 8) {
            tw_charge[i]++;
            if (tw_charge[i] >= 30) {
                tw_charge[i] = 0;
                tw_off[i] = 240;
                towers_disabled++;
                add_score(100);
                sfx_start(2);
            }
        } else {
            tw_charge[i] = 0;
        }
        /* tiros da torre */
        if (tw_timer[i] > 0)
            tw_timer[i]--;
        else {
            int interval = 115 - system_no * 9;
            tower_fire(i);
            tw_timer[i] = interval < 52 ? 52 : interval;
        }
    }
    /* tiros das torres x modulo */
    for (i = 0; i < MAXTSHOT; i++) {
        int sx, sy;
        if (!tsh_on[i])
            continue;
        tsh_x[i] += tsh_vx[i];
        tsh_y[i] += tsh_vy[i];
        sx = tsh_x[i] >> 2;
        sy = tsh_y[i] >> 2;
        if (sx < 0 || sx > 127 || sy < HUD_H || sy > GROUND_Y) {
            tsh_on[i] = 0;
            continue;
        }
        if (sx >= module_x && sx < module_x + 14 &&
            sy >= module_y && sy < module_y + 12) {
            tsh_on[i] = 0;
            if (damage(20))
                return 1;
        }
    }
    regen_step();
    return 0;
}

/* ---------------- partida ------------------------------------- */
static void death_animation(void)
{
    int i;
    sfx_start(7);
    for (i = 0; i < 42; i++) {
        erase_entities();
        rect_fast(phase == 0 ? ARK_CX - 10 : module_x,
                  phase == 0 ? ARK_CY - 8 : module_y,
                  phase == 0 ? 20 : 14, phase == 0 ? 16 : 12,
                  (i & 4) ? COL_RED : COL_YELLOW);
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static void play_game(void)
{
    unsigned int last_ticks = ticks;
    int prev_input = 0xFFFF;

    score = 0;
    lives = 3;
    system_no = 1;
    energy = 100;
    creatures_rescued = 0;
    rescued_this = 0;
    shots_fired = 0;
    shield_hits = 0;
    tower_shots = 0;
    towers_disabled = 0;
    next_extra = 10000U;
    rng_state = 0xACE1U ^ (unsigned int)ticks;
    cr_state[0] = cr_state[1] = 0;
    mirror_score();
    start_phase(0, 1);

    while (lives > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;

        if (phase != drawn_phase)   /* transicao externa (poke) */
            start_phase(phase, 0);
        input = read_input();
        if (banner_frames > 0) {
            banner_frames -= dt;
            if (banner_frames <= 0) {
                draw_scene();
                draw_entities();
                draw_hud(1);
            }
            prev_input = input;
            sfx_tick(dt);
            frame_wait();
            continue;
        }
        erase_entities();
        for (step = 0; step < dt && result == 0; step++) {
            if (invuln > 0)
                invuln--;
            result = phase == 0 ? update_space(input)
                                : update_planet(input);
        }
        prev_input = input;
        (void)prev_input;

        if (result == 1) {          /* energia zerou: perde vida */
            draw_entities();
            draw_hud(0);
            death_animation();
            lives--;
            if (lives <= 0)
                return;
            energy = 100;
            if (phase == 1 && rescued_this == 0) {
                cr_state[0] = cr_state[1] = 0;
            }
            start_phase(phase, 1);
            last_ticks = ticks;
            continue;
        }
        if (result == 2) {          /* fase cumprida */
            energy += 30;
            if (energy > 100)
                energy = 100;
            if (phase == 0) {
                rescued_this = 0;
                cr_state[0] = cr_state[1] = 0;
                start_phase(1, 1);
            } else {
                system_no++;
                add_score(250);
                start_phase(0, 1);
            }
            last_ticks = ticks;
            continue;
        }
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo ------------------------ */
static void draw_title(void)
{
    int i;
    phase = 0;
    system_no = 1;
    score = 0;
    lives = 3;
    energy = 100;
    quota = 10;
    meteors_killed = 0;
    rescued_this = 0;
    aim_dx = 1;
    aim_dy = -1;
    invuln = 0;
    clear_entities();
    draw_scene();
    draw_hud(1);
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    draw_text_c(24, "COSMIC ARK", COL_RED, 3);
    draw_text_c(22, "COSMIC ARK", COL_YELLOW, 3);
    draw_text_c(42, "MC-1000", COL_GREEN, 2);
    /* arca e meteoros de enfeite */
    draw_ark();
    {
        static const unsigned char deco[4][2] =
            {{18,66},{110,60},{24,140},{106,138}};
        for (i = 0; i < 4; i++)
            draw_meteor(deco[i][0], deco[i][1]);
    }
    /* faixa do planeta com criatura e modulo */
    rect_fast(0, 160, 128, 32, COL_GREEN);
    module_x = 30;
    module_y = 128;
    beam_on = 1;
    draw_beam(0);
    beam_on = 0;
    draw_module();
    cr_x[0] = 32;
    cr_y[0] = 148;
    cr_state[0] = 1;
    draw_creature(0);
    cr_x[1] = 88;
    cr_y[1] = 162;
    cr_state[1] = 0;
    draw_creature(1);
    draw_text_c(178, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    (void)i;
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
        if ((frame_no & 15) == 0) {
            rect_fast(4, 166, 120, 7, COL_GREEN);
            if ((frame_no >> 4) & 1)
                draw_text_c(167, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 56, 100, 80, COL_GREEN);
    rect_fast(16, 58, 96, 76, COL_BLUE);
    draw_text_c(66, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(64, "FIM DE JOGO", COL_YELLOW, 2);
    {
        static const char *labels[4] =
            {"PONTOS", "SISTEMA", "CRIATURAS", "RECORDE"};
        unsigned int vals[4];
        int i;
        vals[0] = score;
        vals[1] = (unsigned int)system_no;
        vals[2] = (unsigned int)creatures_rescued;
        vals[3] = hi_score;
        for (i = 0; i < 4; i++) {
            draw_text(26, 88 + i * 10, labels[i], COL_GREEN, 1);
            draw_num(68, 88 + i * 10, vals[i], 5, COL_YELLOW);
        }
    }
    if (score >= hi_score && score > 0)
        draw_text_c(128, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(138, "FOGO VOLTA", COL_GREEN, 1);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        frame_no++;
    }
}


/* ---------------- modo de jogo ---------------- */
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
    phase = 0;
    drawn_phase = -1;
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

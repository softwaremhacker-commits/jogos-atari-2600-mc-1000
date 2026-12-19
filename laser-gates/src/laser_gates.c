/*
 * LASER GATES MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da nave que voa por um tunel de
 * rolagem atravessando portas de laser que abrem e fecham em
 * ritmo, desviando de detritos e criaturas, com energia, escudos
 * e tempo de missao drenando e estacoes de reabastecimento para
 * pousar e repor os medidores. Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos, regras numericas e
 * sons sao originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Conjunto MC 1000 Software (conversoes dos 100 principais jogos
 * do Atari 2600). Motor reaproveitado dos portes anteriores
 * (Freeway/H.E.R.O./Vanguard MC-1000, provados no MAME4droid):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6 porque a cor e informacao de jogo: feixe da porta e
 *    inimigos vermelhos (perigo), estacao de reabastecimento
 *    verde (pousar), parede amarela de borda vermelha, nave
 *    verde/amarela sobre o interior azul e os tres medidores
 *    coloridos no HUD. Em RG6 (256x192, 2 cores) o tunel seria
 *    mais fino, mas porta, estacao e parede virariam o mesmo
 *    branco justamente nas tres decisoes do jogo. Custo
 *    declarado: tunel em escadinha e sprites mais grossos.
 *  - Rolagem incremental acumulada: a geometria anda 0, 1 ou
 *    2 px por passo (O segura a nave e espera a porta abrir,
 *    P acelera); a cada 4 px rolados a VRAM da area de jogo
 *    desloca 4 px (1 byte) em assembly e so a faixa nova de
 *    4 px e desenhada. Entidades apagam so a caixa anterior,
 *    repintando o fundo procedural do tunel nela.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (Q sobe, A desce, O/P
 *    freia/acelera, M/espaco fogo). Sem isso Q geraria sobe+desce.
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

#define HUD_H       28
#define NEN         6
#define NSHOT       5
#define NESHOT      4
#define GATES_NEED  6

static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* plot/rect_fast/vspan e deslocamento de VRAM em assembly,
 * reaproveitados do Freeway v2 / Vanguard (area y>=28). */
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

; coluna vertical de 1 px: vspan(x, y, h, cor) direto na VRAM
_vspan:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    and 3
    ld (vs_c),a
    ld a,(ix+6)         ; h
    or a
    jr z,vs_done
    ld (vs_h),a
    ld l,(ix+8)         ; y
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ix+10)        ; x
    ld b,a
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld a,b
    and 3
    add a,a
    ld b,a
    ld a,6
    sub b
    ld b,a
    ld a,3
    ld c,a
    ld a,(vs_c)
    inc b
vs_shift:
    dec b
    jr z,vs_ready
    sla c
    sla a
    jr vs_shift
vs_ready:
    ld b,a              ; padrao
    ld a,c
    cpl
    ld c,a              ; mascara invertida
    ld a,(vs_h)
    ld d,a
vs_loop:
    ld a,(hl)
    and c
    or b
    ld (hl),a
    push de
    ld de,32
    add hl,de
    pop de
    dec d
    jr nz,vs_loop
vs_done:
    pop ix
    ret
vs_c: db 0
vs_h: db 0

; desloca a area de jogo (linhas 28..191) 4 px p/ esquerda
; (1 byte por linha; rolagem acumulada a cada 4 px)
_shift_left_4px:
    ld hl,$8380         ; 0x8000 + 28*32
    ld b,164
sl_row:
    push bc
    push hl
    ld d,h
    ld e,l
    inc hl
    ld bc,31
    ldir
    pop hl
    ld de,32
    add hl,de
    pop bc
    djnz sl_row
    ret
#endasm

extern void vspan(int x, int y, int h, unsigned char c);
extern void shift_left_4px(void);

/* ---------------- fonte 3x5 original ---------------- */
static const char font_chars[] = " 0123456789ACDEFGHILMNOPQRSTVY-UBJKZ+/";
static const unsigned int font_rows[] = {
    0,31599,29874,31183,29391,5101,29671,31719,9359,31727,29679,23530,14627,27502,31143,18855,15203,23533,29847,31012,23549,24573,11114,18862,15722,23470,25251,9367,11117,9389,448,31597,27566,10825,23469,30863,1488,18569
};

static void draw_text(int x, int y, const char *s, unsigned char c, int scale)
{
    int r, col, idx;
    unsigned int rows;
    const char *p;
    for (; *s; s++) {
        idx = 0;
        for (p = font_chars; *p && *p != *s; p++)
            idx++;
        rows = font_rows[idx];
        for (r = 0; r < 5; r++, rows >>= 3)
            for (col = 0; col < 3; col++)
                if (rows & (4 >> col)) {
                    if (scale == 1)
                        vspan(x + col, y + r, 1, c);
                    else
                        rect_fast(x + (col << 1), y + (r << 1), 2, 2, c);
                }
        x += scale == 1 ? 4 : 8;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    int n = 0;
    const char *p = s;
    while (*p++) n++;
    draw_text((128 - (n * 4 * scale - scale)) >> 1, y, s, c, scale);
}

static const unsigned int pow10[5] = {10000U, 1000U, 100U, 10U, 1U};
static void draw_num(int x, int y, unsigned int value, int digits, unsigned char c)
{
    char buf[8];                    /* 6 digitos + NUL com folga */
    int i = 0, d;
    if (digits > 5) {
        buf[i++] = '0';
        digits = 5;
    }
    for (; digits > 0; digits--) {
        unsigned int p = pow10[5 - digits];
        d = 0;
        while (value >= p) {
            value -= p;
            d++;
        }
        buf[i++] = (char)('0' + d);
    }
    buf[i] = 0;
    draw_text(x, y, buf, c, 1);
}

#define AY_MIXER 0x5C
/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08
 * Teclado (QAOP): Q sobe (o mesmo ponto e o "desce" do joystick,
 * por isso quem comeca escolhe o modo), A desce, O freia,
 * P acelera, M/espaco fogo. */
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

static int key_down(unsigned char latch, unsigned char mask)
{
    return (scan_line(latch) & mask) != 0;
}

static int read_input(void)
{
    int input = 0;
    unsigned char y1 = scan_line(0xFD);
    if (y1 & 0x02) input |= MOVE_UP;      /* joystick sobe ou I */
    if (y1 & 0x04)                        /* Q: sobe no teclado, */
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;    /* A */
    if (y1 & 0x08) input |= MOVE_LEFT;    /* joystick esq ou Y */
    if (y1 & 0x10) input |= MOVE_RIGHT;   /* joystick dir ou 1 */
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou 9 */
    if (key_down(0x7F, 0x02)) input |= MOVE_LEFT;    /* O */
    if (key_down(0xFE, 0x04)) input |= MOVE_RIGHT;   /* P */
    input_fire_key = key_down(0xDF, 0x02) ||         /* M */
                     key_down(0xEF, 0x08);           /* espaco */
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

/* ---------------- som: efeitos originais no AY ----------------
 * Canal A: tons. Ruido no canal C: explosoes.
 * 1 tiro 2 explosao 3 porta atravessada 4 morte 5 nivel/estacao
 * 6 reabastecendo 7 impacto/dano */
static int sfx_frames, sfx_kind;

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
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static const unsigned char sfx_dur[8] =
    {0, 6, 20, 30, 44, 40, 12, 6};
static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_dur[kind];
}

static const int sfx_base[8] =
    {0, 420, 680, 240, 790, 320, 200, 900};
static const signed char sfx_slope[8] =
    {0, -50, -22, 6, -15, -6, 8, 0};

static void sfx_tick(int dt)
{
    int sl;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    sl = sfx_slope[sfx_kind];
    ay_tone(0, sfx_base[sfx_kind] + sl * sfx_frames, 11);
    if (sfx_kind == 2 || sfx_kind == 4)
        ay_noise(sfx_kind == 2 ? 16 - (sfx_frames >> 1) : 9, 13);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int ship_x, ship_y;
unsigned int score;
int lives;
int level;
int gates_passed;
int energy;                 /* 0..99: atirar gasta, regenera devagar */
int shields;                /* 0..99: dano; zero = nave destruida */
int mission_time;           /* 0..99: relogio da missao */
int time_timer;
int progress;               /* px rolados no total */
int gate_on, gate_x, gate_gap_y, gate_gap_half, gate_phase;
int next_gate_in;           /* px de rolagem ate a proxima porta */
int station_on, station_x, station_y;   /* station_y = topo da plataforma */
int next_station_in;
int landed;
int kills;
int shots_fired;
int enemy_count;
int enemy0_x, enemy0_y;
int invuln;

static unsigned int rng;
static int frame_no;
static int cur_half;
static int energy_timer;
static int refill_timer;
static unsigned char fire_cooldown;
static unsigned char spawn_timer;
static unsigned char ship_hidden;
static unsigned char gate_counted;
static int gate_py, gate_ph;
static unsigned char gate_drawn;
static int station_py;
static unsigned char station_drawn;

struct ent {
    unsigned char on, kind, hp, drawn, timer;
    signed char x, px;
    unsigned char y, py;
    signed char base_y;
};
static struct ent enemies[NEN];

struct shot {
    unsigned char on, drawn;
    signed char x, px, vx, vy;
    unsigned char y, py;
};
static struct shot shots[NSHOT];
static struct shot eshots[NESHOT];

static int ship_px, ship_py;
static unsigned char ship_drawn;
static unsigned char expl_on, expl_t;
static int expl_x, expl_y, expl_px, expl_py, expl_pw;
static unsigned char expl_drawn;

static int iabs(int v) { return v < 0 ? -v : v; }
static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}
static int approach(int cur, int target, int dead)
{
    return target > cur + dead ? cur + 1 :
           target < cur - dead ? cur - 1 : cur;
}

/* aleatorio 0..mask (mask = 2^k-1), sem modulo */
static int rnd(int mask)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)((rng >> 8) & (unsigned int)mask);
}

/* onda triangular -32..32, periodo 128 */
static int tri(int p)
{
    p &= 127;
    return p < 64 ? p - 32 : 96 - p;
}

/* tunel horizontal: centro oscila, meia-altura encolhe por nivel */
static void set_half(void)
{
    cur_half = 40 - (level - 1) * 3;
    if (cur_half < 28) cur_half = 28;
}

static int center_at(int x)
{
    return 110 + tri((x + progress) >> 1);
}

static int is_wall(int x, int y)
{
    return iabs(y - center_at(x)) > cur_half;
}

/* Repinta uma caixa com o fundo procedural do tunel, por coluna
 * (parede amarela, borda vermelha, interior azul). E o apagamento
 * incremental das entidades e tambem desenha o fundo inteiro e
 * as faixas novas da rolagem. */
static void erase_box(int x, int y, int w, int h)
{
    int x1, y1, p, c, lo, hi;
    x1 = clampi(x + w, 0, 128);
    y1 = clampi(y + h, HUD_H, 192);
    x = clampi(x, 0, 128);
    y = clampi(y, HUD_H, 192);
    if (x1 <= x || y1 <= y)
        return;
    /* caminho rapido: caixa toda no interior */
    c = center_at((x + x1) >> 1);
    if (y >= c - cur_half + ((x1 - x) >> 1) + 2 &&
        y1 <= c + cur_half + 1 - ((x1 - x) >> 1) - 2) {
        rect_fast(x, y, x1 - x, y1 - y, COL_BLUE);
        return;
    }
    for (p = x; p < x1; p++) {
        int a;
        c = center_at(p);
        lo = c - cur_half;
        hi = c + cur_half;
        a = y;
        if (a < lo - 3) {
            int b = lo - 3 < y1 ? lo - 3 : y1;
            if (b > a) vspan(p, a, b - a, COL_YELLOW);
            a = b;
        }
        if (a < lo) {
            int b = lo < y1 ? lo : y1;
            if (b > a) vspan(p, a, b - a, COL_RED);
            a = b;
        }
        if (a < hi + 1) {
            int b = hi + 1 < y1 ? hi + 1 : y1;
            if (b > a) vspan(p, a, b - a, COL_BLUE);
            a = b;
        }
        if (a < hi + 4) {
            int b = hi + 4 < y1 ? hi + 4 : y1;
            if (b > a) vspan(p, a, b - a, COL_RED);
            a = b;
        }
        if (a < y1)
            vspan(p, a, y1 - a, COL_YELLOW);
    }
}

static void draw_bg_full(void)
{
    erase_box(0, HUD_H, 128, 192 - HUD_H);
}

static unsigned char mirror_a, mirror_b;

static int hud_score, hud_lives, hud_level, hud_gates;
static int hud_energy, hud_shields, hud_time;

static void hud_num(int x, int y, int w, unsigned int v, int digits,
                    unsigned char c)
{
    rect_fast(x, y, w, 5, COL_BLUE);
    draw_num(x, y, v, digits, c);
}

/* barra de medidor: rotulo de 3 letras + barra + numero */
static void hud_bar(int x, int y, const char *label, int v,
                    unsigned char c)
{
    int w;
    draw_text(x, y, label, COL_GREEN, 1);
    rect_fast(x + 14, y, 30, 5, COL_RED);
    w = (v * 30) / 99;
    if (w > 0)
        rect_fast(x + 14, y, w > 30 ? 30 : w, 5,
                  v < 25 ? COL_YELLOW : c);
    hud_num(x + 46, y, 8, (unsigned int)(v < 0 ? 0 : v), 2,
            v < 25 ? COL_RED : COL_YELLOW);
}

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(64, 2, "NV", COL_GREEN, 1);
        draw_text(88, 2, "PORTAS", COL_GREEN, 1);
        hud_score = hud_lives = hud_level = hud_gates = -1;
        hud_energy = hud_shields = hud_time = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        hud_num(2, 2, 28, score, 6, COL_YELLOW);
        *(volatile unsigned char *)0x0123 = mirror_a;
        *(volatile unsigned char *)0x0124 = mirror_b;
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(36, 2, 20, 5, COL_BLUE);
        for (i = 0; i < lives && i < 3; i++)
            rect_fast(37 + i * 6, 2, 4, 4, COL_GREEN);
    }
    if (level != hud_level) {
        hud_level = level;
        hud_num(72, 2, 8, (unsigned int)level, 2, COL_YELLOW);
    }
    if (gates_passed != hud_gates) {
        hud_gates = gates_passed;
        hud_num(112, 2, 16, (unsigned int)gates_passed, 1, COL_YELLOW);
        draw_text(116, 2, "/", COL_GREEN, 1);
        draw_num(120, 2, GATES_NEED, 1, COL_YELLOW);
    }
    if (energy != hud_energy) {
        hud_energy = energy;
        hud_bar(2, 11, "ENE", energy, COL_GREEN);
    }
    if (shields != hud_shields) {
        hud_shields = shields;
        hud_bar(64, 11, "ESC", shields, COL_YELLOW);
    }
    if (mission_time != hud_time) {
        hud_time = mission_time;
        hud_bar(2, 20, "TEM", mission_time, COL_GREEN);
        if (landed)
            draw_text(64, 20, "POUSADO", COL_GREEN, 1);
        else
            rect_fast(64, 20, 40, 5, COL_BLUE);
    }
}

/* ---------------- desenho das entidades (formas originais) -------
 * Tabelas de retangulos {dx,dy,larg,alt,cor}; larg=0 termina. */
struct rectdef { signed char dx, dy; unsigned char w, h, c; };
static void draw_rects(int cx, int cy, const struct rectdef *t)
{
    for (; t->w; t++)
        rect_fast(cx + t->dx, cy + t->dy, t->w, t->h, t->c);
}

static const struct rectdef ship_r[] = {
    {-5,-3,10,7,0},{5,-1,4,3,1},{-7,-6,4,3,3},{-7,4,4,3,3},
    {-9,-1,2,3,1},{0,0,0,0,0}};

static const struct rectdef rock_r[] = {
    {-5,-4,11,9,1},{-3,-6,6,2,3},{-2,-1,4,3,3},{2,3,3,2,2},
    {0,0,0,0,0}};
static const struct rectdef bat_r[] = {
    {-3,-2,7,5,3},{-8,-5,5,3,3},{4,-5,5,3,3},{-1,-1,3,2,1},
    {-6,2,3,2,1},{4,2,3,2,1},{0,0,0,0,0}};
static const struct rectdef droid_r[] = {
    {-6,-5,13,11,3},{-3,-8,7,3,1},{-2,-2,5,5,1},{0,0,1,1,2},
    {-6,6,3,2,0},{4,6,3,2,0},{0,0,0,0,0}};

static void draw_enemy(struct ent *e)
{
    draw_rects(e->x, e->y, e->kind == 1 ? bat_r :
               e->kind == 2 ? droid_r : rock_r);
}

static void draw_gate(void)
{
    int cen = center_at(gate_x);
    int top = cen - cur_half;
    int bot = cen + cur_half;
    int gt = gate_gap_y - gate_gap_half;
    int gb = gate_gap_y + gate_gap_half;
    /* emissores nas paredes */
    rect_fast(gate_x - 4, top - 5, 9, 6, COL_YELLOW);
    rect_fast(gate_x - 4, bot, 9, 6, COL_YELLOW);
    rect_fast(gate_x - 1, top - 5, 3, 6, COL_RED);
    rect_fast(gate_x - 1, bot, 3, 6, COL_RED);
    /* feixe: dois trechos com a abertura no meio */
    if (gt > top) {
        rect_fast(gate_x - 1, top, 3, gt - top, COL_RED);
        if (frame_no & 2)
            vspan(gate_x, top, gt - top, COL_YELLOW);
    }
    if (bot > gb) {
        rect_fast(gate_x - 1, gb, 3, bot - gb, COL_RED);
        if (frame_no & 2)
            vspan(gate_x, gb, bot - gb, COL_YELLOW);
    }
    gate_py = top - 5;
    gate_ph = (bot + 6) - gate_py;
    gate_drawn = 1;
}

static void draw_station(void)
{
    int pad = station_y;
    /* plataforma verde com luzes, pernas ate a parede, torre */
    rect_fast(station_x, pad, 30, 4, COL_GREEN);
    rect_fast(station_x + 2, pad + 1, 3, 2, COL_YELLOW);
    rect_fast(station_x + 13, pad + 1, 3, 2, COL_YELLOW);
    rect_fast(station_x + 25, pad + 1, 3, 2, COL_YELLOW);
    rect_fast(station_x + 3, pad + 4, 3, 8, COL_RED);
    rect_fast(station_x + 24, pad + 4, 3, 8, COL_RED);
    rect_fast(station_x + 26, pad - 9, 3, 9, COL_YELLOW);
    rect_fast(station_x + 24, pad - 12, 7, 3, COL_GREEN);
    if (frame_no & 8)
        rect_fast(station_x + 26, pad - 14, 3, 2, COL_RED);
    station_py = pad - 14;
    station_drawn = 1;
}

static void erase_shots(struct shot *sh, int n)
{
    for (; n > 0; n--, sh++)
        if (sh->drawn) {
            erase_box(sh->px - 2, sh->py - 2, 7, 5);
            sh->drawn = 0;
        }
}

static void erase_entities(void)
{
    int i;
    struct ent *e;
    if (gate_drawn) {
        erase_box(gate_x - 5, gate_py, 11, gate_ph);
        gate_drawn = 0;
    }
    if (station_drawn) {
        erase_box(station_x - 2, station_py, 36, 28);
        station_drawn = 0;
    }
    if (ship_drawn) {
        erase_box(ship_px - 10, ship_py - 8, 21, 17);
        ship_drawn = 0;
    }
    for (e = enemies, i = NEN; i > 0; i--, e++)
        if (e->drawn) {
            erase_box(e->px - 9, e->py - 9, 19, 19);
            e->drawn = 0;
        }
    erase_shots(shots, NSHOT);
    erase_shots(eshots, NESHOT);
    if (expl_drawn) {
        erase_box(expl_px, expl_py, expl_pw, expl_pw);
        expl_drawn = 0;
    }
}

static void draw_shots(struct shot *sh, int n, unsigned char c)
{
    for (; n > 0; n--, sh++)
        if (sh->on) {
            if (c == COL_RED)
                rect_fast(sh->x - 1, sh->y - 1, 3, 3, c);
            else
                rect_fast(sh->x - 3, sh->y, 7, 2, c);
            sh->px = sh->x; sh->py = sh->y; sh->drawn = 1;
        }
}

static void draw_entities(void)
{
    int i;
    struct ent *e;
    if (station_on)
        draw_station();
    if (gate_on)
        draw_gate();
    for (e = enemies, i = NEN; i > 0; i--, e++)
        if (e->on) {
            draw_enemy(e);
            e->px = e->x; e->py = e->y; e->drawn = 1;
        }
    draw_shots(eshots, NESHOT, COL_RED);
    draw_shots(shots, NSHOT, COL_YELLOW);
    if (expl_on) {
        int r = 3 + (expl_t >> 1);
        rect_fast(expl_x - r, expl_y - (r >> 1), r * 2, r, COL_RED);
        expl_px = expl_x - r - 1;
        expl_py = expl_y - (r >> 1) - 1;
        expl_pw = r * 2 + 2;
        expl_drawn = 1;
    }
    if (!ship_hidden && (invuln == 0 || landed || (frame_no & 4))) {
        draw_rects(ship_x, ship_y, ship_r);
        ship_px = ship_x; ship_py = ship_y; ship_drawn = 1;
    }
}

static void start_explosion(int x, int y)
{
    expl_on = 1;
    expl_x = x;
    expl_y = y;
    expl_t = 0;
}

static int score_rem;
static void add_score(unsigned int pts)
{
    score += pts;
    score_rem += (int)pts;
    while (score_rem >= 100) {
        score_rem -= 100;
        if (mirror_a < 255) mirror_a++;
    }
}

static void clear_entities(void)
{
    memset(enemies, 0, sizeof(enemies));
    memset(shots, 0, sizeof(shots));
    memset(eshots, 0, sizeof(eshots));
    expl_on = enemy_count = 0;
    ship_drawn = gate_drawn = station_drawn = expl_drawn = 0;
    gate_on = station_on = landed = 0;
}

static void place_ship(void)
{
    ship_hidden = 0;
    ship_x = 28;
    ship_y = center_at(ship_x);
}

/* abertura da porta: ciclo de 160 passos (~5,3 s)
 * abre (40) -> aberta (50) -> fecha (40) -> fechada (30) */
static void gate_update_gap(void)
{
    int t = gate_phase % 160;
    int mx = 18 - level;
    if (mx < 10) mx = 10;
    if (mx > 17) mx = 17;
    if (t < 40)
        gate_gap_half = (t * mx) / 40;
    else if (t < 90)
        gate_gap_half = mx;
    else if (t < 130)
        gate_gap_half = ((130 - t) * mx) / 40;
    else
        gate_gap_half = 0;
}

static void spawn_gate(void)
{
    int lim = cur_half - 20;
    gate_on = 1;
    gate_counted = 0;
    gate_x = 124;
    gate_gap_y = center_at(gate_x) +
                 clampi(rnd(31) - 16, -lim, lim);
    gate_phase = 0;
    gate_update_gap();
}

static void spawn_station(void)
{
    station_on = 1;
    station_x = 112;
    station_y = center_at(station_x + 15) + cur_half - 6;
}

static const unsigned int enemy_pts[3] = {50, 100, 150};

static void spawn_enemy(void)
{
    int i, off, lim;
    struct ent *e;
    for (e = enemies, i = NEN; i > 0; i--, e++)
        if (!e->on)
            break;
    if (i == 0)
        return;
    i = rnd(3);
    e->on = 1;
    e->kind = i == 1 ? 1 : i == 2 ? 2 : 0;
    e->hp = e->kind == 2 ? 2 : 1;
    e->timer = 80 + rnd(63);
    lim = clampi(cur_half - 14, 4, 34);
    off = clampi(rnd(63) - 32, -lim, lim);
    e->x = 122;
    e->y = clampi(center_at(122) + off, HUD_H + 9, 183);
    e->base_y = (signed char)e->y;
}

static struct shot *find_shot(struct shot *sh, int n)
{
    for (; n > 0; n--, sh++)
        if (!sh->on)
            return sh;
    return 0;
}

static void fire_shot(void)
{
    struct shot *sh;
    if (energy < 2 || landed)
        return;
    sh = find_shot(shots, NSHOT);
    if (sh) {
        sh->on = 1;
        sh->x = ship_x + 10;
        sh->y = ship_y;
        sh->vx = 6;
        sh->vy = 0;
        shots_fired++;
        energy -= 2;
        energy_timer = 0;
        fire_cooldown = 7;
        sfx_start(1);
    }
}

/* rolagem acumulada: a cada 4 px a VRAM desloca 4 px (1 byte em
 * assembly) e a faixa nova de 4 px e desenhada; entre
 * deslocamentos a geometria anda e a imagem da parede fica no
 * maximo 3 px atrasada em relacao a ela. */
static void scroll_step(int amount)
{
    int i;
    for (i = 0; i < amount; i++) {
        progress++;
        if ((progress & 3) == 0) {
            shift_left_4px();
            erase_box(124, HUD_H, 4, 192 - HUD_H);
        }
    }
    if (gate_on) gate_x -= amount;
    if (station_on && !landed) station_x -= amount;
    next_gate_in -= amount;
    next_station_in -= amount;
}

/* dano aos escudos; devolve 1 se a nave foi destruida */
static int damage(int n)
{
    shields -= n;
    if (shields <= 0) {
        shields = 0;
        return 1;
    }
    return 0;
}

/* um passo de jogo (~1/30 s); devolve 1 se a nave morreu */
static int update_step(int input)
{
    int i, j, dx, dy, amount, max_en;
    struct ent *e;
    struct shot *sh;

    /* relogios: tempo de missao e regeneracao de energia */
    if (++time_timer >= 36) {
        time_timer = 0;
        if (--mission_time <= 0) {
            mission_time = 0;
            return 1;
        }
    }
    if (++energy_timer >= 18) {
        energy_timer = 0;
        if (energy < 99) energy++;
    }
    if (invuln > 0) invuln--;
    if (fire_cooldown > 0) fire_cooldown--;

    dx = dy = 0;
    if (input & MOVE_RIGHT) dx++;
    if (input & MOVE_LEFT) dx--;
    if (input & MOVE_DOWN) dy++;
    if (input & MOVE_UP) dy--;

    if (landed) {
        amount = 0;
        /* reabastece os tres medidores pousado na estacao */
        if (++refill_timer >= 2) {
            refill_timer = 0;
            if (energy < 99) energy++;
            if (shields < 99) shields++;
            if (mission_time < 99) mission_time++;
            add_score(2);
            if ((frame_no & 15) == 0)
                sfx_start(6);
        }
        if (dy < 0) {                       /* decola */
            landed = 0;
            ship_y -= 5;
            invuln = 60;
            hud_time = -1;                  /* apaga "POUSADO" */
            sfx_start(5);
        }
    } else {
        /* O freia ate parar (espera a porta), P acelera */
        amount = dx < 0 ? 0 : dx > 0 ? 2 : 1;
        if (level >= 3 && dx == 0 && (frame_no & 1))
            amount = 2;                     /* fases mais rapidas */
        ship_x = clampi(ship_x + dx, 16, 64);
        ship_y = clampi(ship_y + dy * 2, HUD_H + 8, 184);
        if ((input & MOVE_FIRE) && fire_cooldown == 0)
            fire_shot();
    }

    scroll_step(amount);

    /* surgimento de porta e estacao */
    if (!gate_on && next_gate_in <= 0)
        spawn_gate();
    if (!station_on && next_station_in <= 0 &&
        !(gate_on && gate_x > 72))
        spawn_station();

    /* porta de laser: ritmo, passagem e dano do feixe */
    if (gate_on) {
        gate_phase++;
        gate_update_gap();
        if (!gate_counted && gate_x < ship_x - 9) {
            gate_counted = 1;
            gates_passed++;
            add_score(250);
            sfx_start(3);
            if (gates_passed >= GATES_NEED) {
                add_score((unsigned int)mission_time * 10U);
                gates_passed = 0;
                level++;
                set_half();
                mission_time = 99;
                energy = 99;
                if (shields < 70) shields = 70;
                sfx_start(5);
            }
        }
        if (iabs(ship_x - gate_x) <= 6 && !landed &&
            iabs(ship_y - gate_gap_y) > gate_gap_half - 2) {
            if (damage(2))
                return 1;
            ship_x = clampi(ship_x - 2, 16, 64);
            if ((frame_no & 7) == 0)
                sfx_start(7);
        }
        if (gate_x < -8) {
            gate_on = 0;
            next_gate_in = 230 + rnd(63) - level * 8;
            if (next_gate_in < 170) next_gate_in = 170;
        }
    }

    /* estacao: acompanha a parede, pouso e saida */
    if (station_on) {
        if (!landed)
            station_y = center_at(station_x + 15) + cur_half - 6;
        if (!landed && ship_x >= station_x + 2 &&
            ship_x <= station_x + 28 &&
            ship_y + 5 >= station_y - 2 &&
            ship_y < station_y + 4 && dy >= 0) {
            landed = 1;
            ship_y = station_y - 6;
            refill_timer = 0;
            hud_time = -1;                  /* mostra "POUSADO" */
            sfx_start(5);
        }
        if (station_x < -34) {
            station_on = 0;
            next_station_in = 620 + rnd(127);
        }
    }

    /* surgimento de detritos e criaturas */
    max_en = clampi(3 + level, 0, NEN);
    if (spawn_timer > 0)
        spawn_timer--;
    else if (enemy_count < max_en && !landed) {
        spawn_enemy();
        spawn_timer = clampi(70 - level * 6, 34, 70) + rnd(31);
    }

    enemy_count = 0;
    enemy0_x = enemy0_y = -1;
    for (e = enemies, i = NEN; i > 0; i--, e++) {
        int k;
        if (!e->on)
            continue;
        e->x -= amount;                     /* vem com a rolagem */
        k = e->kind;
        if (k == 1) {                       /* criatura: voa e ondula */
            e->x--;
            e->y = clampi(e->base_y +
                          (tri(frame_no * 2 + i * 16) >> 1),
                          HUD_H + 8, 184);
        } else if (k == 2) {                /* droide: persegue e atira */
            if (((frame_no + i) & 1) == 0)
                e->y = approach(e->y, ship_y, 3);
            if (e->timer > 0)
                e->timer--;
            else if (e->x > 4 && e->x < 124 && !landed) {
                e->timer = clampi(110 + rnd(63) - level * 6, 60, 173);
                sh = find_shot(eshots, NESHOT);
                if (sh) {
                    sh->on = 1;
                    sh->x = e->x - 7;
                    sh->y = e->y;
                    sh->vx = -3;
                    sh->vy = (signed char)
                        approach(0, ship_y - e->y, 4);
                }
            }
        }
        if (e->x < -12 || e->y < HUD_H - 4 || e->y > 204) {
            e->on = 0;
            continue;
        }
        enemy_count++;
        if (enemy0_x < 0) {
            enemy0_x = e->x;
            enemy0_y = e->y;
        }
        /* contato com a nave: escudos pagam */
        if (!landed && invuln == 0 &&
            iabs(e->x - ship_x) < 10 && iabs(e->y - ship_y) < 8) {
            e->on = 0;
            enemy_count--;
            start_explosion(e->x, e->y);
            sfx_start(2);
            invuln = 45;
            if (damage(20))
                return 1;
        }
    }

    /* tiros da nave */
    for (sh = shots, i = NSHOT; i > 0; i--, sh++) {
        if (!sh->on)
            continue;
        sh->x += sh->vx;
        if (sh->x > 125 || is_wall(sh->x, sh->y)) {
            sh->on = 0;
            continue;
        }
        if (gate_on && iabs(sh->x - gate_x) <= 2 &&
            iabs(sh->y - gate_gap_y) > gate_gap_half) {
            sh->on = 0;                     /* feixe bloqueia o tiro */
            continue;
        }
        for (e = enemies, j = NEN; j > 0; j--, e++)
            if (e->on && iabs(sh->x - e->x) < 8 &&
                iabs(sh->y - e->y) < 7) {
                int k = e->kind;
                sh->on = 0;
                if (--e->hp <= 0) {
                    e->on = 0;
                    kills++;
                    add_score(enemy_pts[k]);
                    start_explosion(e->x, e->y);
                    sfx_start(2);
                } else
                    sfx_start(7);
                break;
            }
    }

    /* tiros dos droides */
    for (sh = eshots, i = NESHOT; i > 0; i--, sh++) {
        if (!sh->on)
            continue;
        sh->x += sh->vx;
        sh->y += sh->vy;
        if (sh->x < 1 || sh->y < HUD_H + 1 || sh->y > 190 ||
            is_wall(sh->x, sh->y)) {
            sh->on = 0;
            continue;
        }
        if (!landed && invuln == 0 &&
            iabs(sh->x - ship_x) < 7 && iabs(sh->y - ship_y) < 6) {
            sh->on = 0;
            invuln = 45;
            sfx_start(7);
            if (damage(12))
                return 1;
        }
    }

    /* raspao na parede: escudos drenam e a nave e empurrada */
    if (!landed && invuln == 0) {
        int cen = center_at(ship_x);
        if (iabs(ship_y - cen) > cur_half - 4) {
            ship_y += ship_y < cen ? 1 : -1;
            if ((frame_no & 7) == 0)
                sfx_start(7);
            if (damage(1))
                return 1;
        }
    }

    if (expl_on && ++expl_t > 16)
        expl_on = 0;
    return 0;
}

static void death_animation(void)
{
    int i;
    ship_hidden = 1;
    landed = 0;
    start_explosion(ship_x, ship_y);
    sfx_start(4);
    for (i = 0; i < 42; i++) {
        erase_entities();
        if (expl_on) {
            expl_t++;
            if (expl_t > 22)
                expl_on = 0;
        }
        draw_entities();
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static void reset_field(void)
{
    clear_entities();
    next_gate_in = 150;
    next_station_in = 520;
    spawn_timer = 50;
    invuln = 75;
    place_ship();
    draw_bg_full();
    draw_hud(1);
}

static int play_game(void)
{
    unsigned int last_ticks = ticks;

    score = score_rem = mirror_a = kills = shots_fired = 0;
    lives = 3;
    level = 1;
    gates_passed = 0;
    energy = shields = mission_time = 99;
    time_timer = energy_timer = progress = 0;
    set_half();
    rng ^= ticks | 1U;
    reset_field();

    while (lives > 0) {
        int input, dt, step, died = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        erase_entities();
        for (step = 0; step < dt && !died; step++)
            died = update_step(input);
        if (died) {
            lives--;
            draw_hud(0);
            death_animation();
            if (lives <= 0)
                return 0;
            /* volta com medidores parcialmente repostos */
            shields = 70;
            energy = 99;
            if (mission_time < 50) mission_time = 50;
            reset_field();
            last_ticks = ticks;
            continue;
        }
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    return 0;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void shadow_text(int y, const char *txt, int scale)
{
    draw_text_c(y + 2, txt, COL_RED, scale);
    draw_text_c(y, txt, COL_YELLOW, scale);
}

static void draw_title(void)
{
    score = 0; score_rem = 0; mirror_a = 0;
    lives = 3; level = 1; gates_passed = 0;
    energy = shields = mission_time = 99;
    progress = 140;
    set_half();
    clear_entities();
    draw_bg_full();
    /* porta e estacao de apresentacao */
    gate_on = 1; gate_x = 108; gate_phase = 65;
    gate_gap_y = center_at(gate_x);
    gate_update_gap();
    station_on = 1; station_x = 78;
    station_y = center_at(station_x + 15) + cur_half - 6;
    place_ship();
    draw_hud(1);
    draw_entities();
    gate_drawn = station_drawn = ship_drawn = 0;
    rect_fast(4, 40, 120, 82, COL_BLUE);
    shadow_text(46, "LASER GATES", 2);
    draw_text_c(64, "ATRAVESSE AS PORTAS", COL_GREEN, 1);
    draw_text_c(76, "QAOP MOVE M ATIRA", COL_YELLOW, 1);
    draw_text_c(86, "O FREIA P ACELERA", COL_GREEN, 1);
    draw_text_c(98, "POUSE NA ESTACAO VERDE", COL_YELLOW, 1);
    draw_text_c(110, "MARCELO COELHO SILVA", COL_GREEN, 1);
    rect_fast(8, 178, 112, 10, COL_BLUE);
}

/* espera o fogo (borda de subida); devolve 1 se veio do joystick */
static int wait_fire(int blink)
{
    int input, prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return input_fire_joy && !input_fire_key;
        prev = input;
        frame_wait();
        frame_no++;
        if (blink && (frame_no & 15) == 0) {
            rect_fast(8, 178, 112, 10, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(180, "M TECLADO - FOGO JOY", COL_YELLOW, 1);
        }
    }
}

static void title_screen(void)
{
    draw_title();
    control_joystick_mode = wait_fire(1);
}

static void over_row(int y, const char *label, unsigned int v,
                     int digits)
{
    draw_text(26, y, label, COL_GREEN, 1);
    draw_num(66, y, v, digits, COL_YELLOW);
}

static void game_over_screen(void)
{
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    shadow_text(60, "FIM DE JOGO", 2);
    over_row(86, "PONTOS", score, 6);
    over_row(96, "NIVEL", (unsigned int)level, 2);
    over_row(106, "PORTAS", (unsigned int)gates_passed, 2);
    draw_text_c(126, "FOGO VOLTA", COL_GREEN, 1);
    wait_fire(0);
}

/* ---------------- modo de jogo e partida ---------------- */
static void gaming_mode_init(void)
{
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    memset((void *)page, 0xFF, 256);   /* musica/shape desligados */
    page[0x04] = 0x01;                 /* MC_PLAY */
    page[0x05] = 0x01;                 /* MC_PLAYMX */
    page[0x06] = 0x00;                 /* MC_HEAD */
    page[0x09] = 0x0B;                 /* MC_RCRDPT = 0x010B */
    page[0x0A] = 0x01;
    memset((void *)(page + 0x0B), 0, 16);      /* MC_RECORD */
    page[0x20] = 0xC9;                 /* MC_JOB = RET */
    page[0x23] = 0;                    /* MC_SCOREA */
    page[0x24] = 0;                    /* MC_SCOREB */
    page[0x30] = 0xC9;                 /* MC_JOBM = RET */
    page[0x39] = 0;
    page[0x42] = 0;
    page[0x4B] = 0;
    page[0x5E] = 0;
    page[0x63] = 0x00;                 /* MC_DSNAM = 0x8000 */
    page[0x64] = 0x80;
    page[0x65] = 0x00;                 /* MC_DENAM = 0x8200 */
    page[0x66] = 0x82;
}

int main(void)
{
    rng = 0xACE1U;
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
        if (mirror_a > mirror_b)
            mirror_b = mirror_a;
        *(volatile unsigned char *)0x0123 = mirror_a;
        *(volatile unsigned char *)0x0124 = mirror_b;
        game_over_screen();
    }
    return 0;
}

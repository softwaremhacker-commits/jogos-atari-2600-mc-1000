/*
 * STAR RAIDERS MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do Star Raiders (Atari 2600,
 * catalogo Top 100 do conjunto MC 1000 Software): defender as
 * bases estelares dos Zylon no mapa galactico, hiperespaco ate
 * o setor, combate em primeira pessoa com mira e fotons que
 * viajam ate o alvo, velocidade de cruzeiro, escudos que
 * consomem energia, computador de mira, danos aos sistemas
 * (motores, escudos, computador, fotons), atracagem na base
 * para reabastecer e reparar, e patente ao fim conforme tempo,
 * energia e inimigos abatidos. Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos, numeros e sons sao
 * originais. Credito: Marcelo Coelho Silva.
 *
 * Motor no padrao dos portes publicados (Beamrider/Battlezone/
 * StarMaster): modo de jogo (gaming mode) com
 * -subtype=gaming/TLOAD, pagina 0x0100-0x01FF reinicializada,
 * placar espelhado em MC_SCOREA/MC_SCOREB, IRQ da ROM nao
 * encadeada, IRQ propria de 368 Hz so contando ticks, matriz
 * lida direto pelo AY-3-8910 (reg7 reescrito a cada varredura),
 * temporizacao por dt e desenho incremental (cada entidade
 * apaga so a sua caixa anterior repintando o fundo; HUD so
 * quando muda; no mapa, so as celulas alteradas). Funcoes
 * com __z88dk_callee (quem limpa a pilha e a funcao chamada,
 * inclusive plot/rect_fast em assembly) para caber nos 16 KB.
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, VRAM em 0x8000,
 * porta 0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho).
 * Escolhido porque a leitura do jogo e por cor: fundo azul do
 * espaco, Zylon e ameaca vermelhos, bases e escudos verdes,
 * mira/marcador do computador/cursor/energia amarelos - no
 * mapa e no combate.
 * O RG6 (256x192, 2 cores) daria mira e estrelas mais finas,
 * mas base, frota Zylon e jogador virariam o mesmo branco no
 * mapa, justamente onde a decisao estrategica acontece, e o
 * painel de sistemas perderia o codigo de cores. Nao houve
 * duvida real: a cena pede cor, nao resolucao horizontal.
 * Custo declarado: mira e naves em grade de 128 px.
 *
 * Teclas de comando (como o teclado de comandos do original):
 * a matriz decodifica letra = 0x40 + linha + 8*coluna (conferido
 * na varredura da ROM), logo G = Y7 col0, E = Y5 col0,
 * C = Y3 col0, alem dos conhecidos H (Y0 col1) e B (Y2 col0).
 *  G ou H: mapa galactico    E ou B: escudos on/off
 *  C: computador de mira     Y / 1: velocidade - / + (teclado)
 *  Hiperespaco: no mapa, fogo salta ao setor do cursor.
 * Quem comeca escolhe o modo, pois Q e o mesmo ponto eletrico
 * do "baixo" do joystick 1: M/espaco = teclado, fogo = joystick.
 * No joystick os comandos sao combos com o fogo: cima+fogo
 * escudos, baixo+fogo mapa, esquerda+fogo computador,
 * direita+fogo velocidade+ (de 9 volta a 0); as teclas G/E/C
 * tambem valem nesse modo.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16
#define CMD_MAP    32
#define CMD_SHIELD 64
#define CMD_COMP   128
#define CMD_VEL_UP 256
#define CMD_VEL_DN 512

#define COL_GREEN  0
#define COL_YELLOW 1
#define COL_BLUE   2
#define COL_RED    3

#define VIEW_H   128            /* janela de combate: y 0..127 */
#define MAP_COLS 8
#define MAP_ROWS 4
#define NSECT    32
#define MAXEN    3              /* naves Zylon na tela */
#define NSTARS   14

static void plot(int x, int y, unsigned char c) __z88dk_callee;
static void rect_fast(int x, int y, int w, int h, unsigned char c) __z88dk_callee;

/* plot/rect_fast em assembly CG6, motor dos portes publicados */
#asm
_plot:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)
    and 3
    ld (plot_c),a
    ld l,(ix+6)
    ld h,(ix+7)
    ld (plot_y),hl
    ld l,(ix+8)
    ld h,(ix+9)
    ld (plot_x),hl
    pop ix
    ld hl,(plot_x)
    ld a,h
    or a
    jp nz,plot_ret
    ld a,l
    cp 128
    jp nc,plot_ret
    ld hl,(plot_y)
    ld a,h
    or a
    jp nz,plot_ret
    ld a,l
    cp 192
    jp nc,plot_ret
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
    ld b,a
    ld a,c
    cpl
    and (hl)
    or b
    ld (hl),a
    jp plot_ret
plot_ret:
    pop de
    ld hl,6
    add hl,sp
    ld sp,hl
    ex de,hl
    jp (hl)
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

span_small:
    ld hl,(span_x)
    bit 7,h
    jr z,span_xok
    ld a,(span_w)
    ld e,a
    ld d,0
    add hl,de
    bit 7,h
    jp nz,span_ret
    ld a,h
    or l
    jp z,span_ret
    ld a,l
    ld (span_w),a
    ld hl,0
    ld (span_x),hl
span_xok:
    ld a,(span_x)
    cp 128
    jp nc,span_ret
    ld b,a
    ld a,(span_w)
    or a
    jp z,span_ret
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
    jp span_ret
span_ret:
    pop de
    ld hl,10
    add hl,sp
    ld sp,hl
    ex de,hl
    jp (hl)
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
    {' ', 0x0000},
    {'0', 0x7B6F},
    {'1', 0x2C97},
    {'2', 0x73E7},
    {'3', 0x72CF},
    {'4', 0x5BC9},
    {'5', 0x79CF},
    {'6', 0x79EF},
    {'7', 0x7292},
    {'8', 0x7BEF},
    {'9', 0x7BCF},
    {'A', 0x2BED},
    {'B', 0x6BAE},
    {'C', 0x3923},
    {'D', 0x6B6E},
    {'E', 0x79A7},
    {'F', 0x79A4},
    {'G', 0x396B},
    {'H', 0x5BED},
    {'I', 0x7497},
    {'L', 0x4927},
    {'M', 0x5FED},
    {'N', 0x5FFD},
    {'O', 0x2B6A},
    {'P', 0x6BA4},
    {'R', 0x6BAD},
    {'S', 0x388E},
    {'T', 0x7492},
    {'U', 0x5B6F},
    {'V', 0x5B6A},
    {'Y', 0x5A92},
    {'-', 0x01C0},
    {'!', 0x2482},
    {':', 0x0410},
    {'/', 0x12A4},
    {'J', 0x126A},
    {'K', 0x5BAD},
    {'Q', 0x2B73},
    {'X', 0x5495},
    {'Z', 0x72A7},
    {0, 0}
};

static int tscale = 1;
static int draw_text(int x, int y, const char *s, unsigned char c) __z88dk_callee
{
    int r, col, bits;
    const struct glyph *g;
    for (; *s; s++) {
        g = font;
        while (g->ch && g->ch != *s) g++;
        bits = g->bits;
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++) {
                if (bits & 0x4000) {
                    if (tscale == 1)
                        plot(x + col, y + r, c);
                    else
                        rect_fast(x + col * tscale, y + r * tscale,
                                  tscale, tscale, c);
                }
                bits <<= 1;
            }
        x += 4 * tscale;
    }
    return x;
}

static void draw_text_c(int y, const char *s, unsigned char c) __z88dk_callee
{
    int n = 0;
    while (s[n]) n++;
    draw_text((128 - (n * 4 - 1) * tscale) / 2, y, s, c);
}

static void draw_big(int y, const char *s, unsigned char c, int scale) __z88dk_callee
{
    tscale = scale;
    draw_text_c(y, s, c);
    tscale = 1;
}

static void draw_num(int x, int y, int value, int digits,
                     unsigned char c) __z88dk_callee
{
    char buf[8];
    int i;
    if (value < 0) value = 0;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c);
}

static void label_num(int x, int y, const char *label, int value,
                      int digits, unsigned char c) __z88dk_callee
{
    draw_num(draw_text(x, y, label, c) + 2, y, value, digits, c);
}

/* ---------------- som AY direto ---------------- */
#define AY_MIXER 0x5C
static int sfx_frames, sfx_kind;
/* 1 foton 2 explosao 3 dano 4 hiperespaco 5 atracar 6 alerta
   7 vitoria 8 derrota 9 escudo/computador/velocidade */
static const unsigned char sfx_total[10] =
    { 0, 8, 18, 14, 30, 30, 16, 60, 60, 10 };

static void ay_write(unsigned char reg, unsigned char val) __z88dk_callee
{
    z80_outp(0x20, reg);
    z80_outp(0x60, val);
}

static void ay_tone(int chan, int period, int vol) __z88dk_callee
{
    ay_write((unsigned char)(chan * 2), (unsigned char)period);
    ay_write((unsigned char)(chan * 2 + 1),
             (unsigned char)((period >> 8) & 0x0F));
    ay_write((unsigned char)(8 + chan), (unsigned char)vol);
}

static void ay_init(void) __z88dk_callee
{
    int i;
    ay_write(7, AY_MIXER);
    for (i = 0; i < 3; i++)
        ay_tone(i, 0, 0);
    ay_write(6, 12);
    ay_write(10, 0);
    sfx_frames = 0;
}

static void sfx_start(int kind) __z88dk_callee
{
    sfx_kind = kind;
    sfx_frames = sfx_total[kind];
}

static void sfx_tick(int dt) __z88dk_callee
{
    static const int base[10] =
        { 0, 80, 320, 210, 760, 250, 150, 0, 0, 430 };
    static const signed char slope[10] =
        { 0, 55, 12, 22, -23, -6, 0, 0, 0, -20 };
    static const int notes[8] =
        { 255, 214, 191, 170, 152, 135, 127, 95 };
    int k = sfx_kind;
    if (sfx_frames <= 0) return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_write(10, 0);
        return;
    }
    if (k == 7)
        ay_tone(0, notes[(60 - sfx_frames) >> 3], 11);
    else if (k == 8)
        ay_tone(0, notes[7 - ((60 - sfx_frames) >> 3)] * 2, 11);
    else if (k == 6)
        ay_tone(0, (sfx_frames & 4) ? 150 : 110, 10);
    else
        ay_tone(0, base[k] + slope[k] * (sfx_total[k] - sfx_frames),
                10);
    ay_write(6, 9);
    ay_write(10, (k == 2 || k == 3) ? 12 : 0);
}

/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-cima=02 Q/joy-baixo=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Teclas de comando na tabela: G/H mapa, E/B escudos, C
 * computador, O/P lados, M/espaco fogo do teclado (bit 1024).
 * No modo teclado Q = cima, A = baixo, Y/1 velocidade -/+;
 * no joystick I/Q/Y/1 sao as direcoes e os comandos vem dos
 * combos com o fogo (G/E/C tambem valem). */
static unsigned char scan_line(unsigned char latch) __z88dk_callee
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

struct keydef { unsigned char latch, mask; int bit; };
static const struct keydef keys[] = {
    { 0x7F, 0x01, CMD_MAP },        /* G */
    { 0x7F, 0x02, MOVE_LEFT },      /* O */
    { 0xFE, 0x02, CMD_MAP },        /* H */
    { 0xFE, 0x04, MOVE_RIGHT },     /* P */
    { 0xFB, 0x01, CMD_SHIELD },     /* B */
    { 0xDF, 0x01, CMD_SHIELD },     /* E */
    { 0xF7, 0x01, CMD_COMP },       /* C */
    { 0xDF, 0x02, 1024 },           /* M */
    { 0xEF, 0x08, 1024 }            /* espaco */
};

static int read_input(void) __z88dk_callee
{
    int input = 0;
    const struct keydef *kp;
    unsigned char y1 = scan_line(0xFD);
    if (y1 & 0x01) input |= MOVE_DOWN;                 /* A */
    if (control_joystick_mode) {
        if (y1 & 0x02) input |= MOVE_UP;
        if (y1 & 0x04) input |= MOVE_DOWN;
        if (y1 & 0x08) input |= MOVE_LEFT;
        if (y1 & 0x10) input |= MOVE_RIGHT;
    } else {
        if (y1 & 0x04) input |= MOVE_UP;               /* Q */
        if (y1 & 0x08) input |= CMD_VEL_DN;            /* Y */
        if (y1 & 0x10) input |= CMD_VEL_UP;            /* 1 */
    }
    input_fire_joy = (y1 & 0x20) != 0;
    if (input_fire_joy) input |= MOVE_FIRE;
    for (kp = keys; kp < keys + 9; kp++)
        if (scan_line(kp->latch) & kp->mask)
            input |= kp->bit;
    input_fire_key = (input & 1024) != 0;
    if (input_fire_key)
        input = (input & ~1024) | MOVE_FIRE;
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

static void frame_wait(void) __z88dk_callee
{
    next_frame += 12;                   /* ~30 fps */
    if ((int)(ticks - next_frame) > 12)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0)
        ;
}

/* ---------------- estado da missao ----------------
 * Fases: 0 mapa, 1 combate (vista frontal), 3 fim de missao.
 * dmg[0..3]: danos 0..100 de motores, escudos, computador,
 * fotons. */
int phase;
int difficulty;                 /* 1..4 */
int score;
int energy, energy_max, shields, shield_on;
int player_sector, cursor_sector;
int bases_left, enemies_left;
int sector_enemies;
int kills, shots_fired;
int mission_result;             /* 0 em curso 1 vitoria 2 derrota */
int lose_reason;                /* 1 sem energia 2 bases perdidas */
int cross_x, cross_y;
int enemy0_x, enemy0_y;
int speed;                      /* velocidade de cruzeiro 0..9 */
int computer_on;
int dmg[4];
unsigned char sector_enemy[NSECT];
unsigned char sector_base[NSECT];

static int mission_steps, advance_timer, advance_period;
static int stardate;    /* segundos de missao (data estelar) */
static int prev_input, fire_cool, sector_timer;
static int msg_timer, hud_dirty, map_dirty, info_dirty;
static int hyper_timer;
static int prev_cross_x, prev_cross_y;
static int prev_comp_x, prev_comp_y;
static signed char hud_status;
static unsigned int rng_state;

/* naves em arrays paralelos (acesso barato no sccz80);
 * e_z = distancia, menor = mais perto */
static signed char e_active[MAXEN], e_x[MAXEN], e_y[MAXEN];
static signed char e_size[MAXEN], e_vx[MAXEN], e_vy[MAXEN];
static signed char e_hp[MAXEN], e_type[MAXEN];
static unsigned char e_fire[MAXEN], e_px[MAXEN], e_py[MAXEN];
static unsigned char e_psize[MAXEN];
static int e_z[MAXEN];
static struct { unsigned char active, x, y, timer, psize; } bolt;
static struct { unsigned char active, t, px, py;
                int x, y, tx, ty; } torp;
static unsigned char star_x[NSTARS], star_y[NSTARS], star_c[NSTARS];
static unsigned char star_px[NSTARS], star_py[NSTARS];

static unsigned int rnd(void) __z88dk_callee
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static int iabs(int v) { return v < 0 ? -v : v; }

static void mirror_score(void) __z88dk_callee
{
    int v = score / 100;
    if (v > 255) v = 255;
    *(volatile unsigned char *)0x0123 = (unsigned char)v;
    *(volatile unsigned char *)0x0124 = (unsigned char)v;
}

static int sector_dist(int a, int b) __z88dk_callee
{
    return iabs((a & 7) - (b & 7)) + iabs((a >> 3) - (b >> 3));
}

static int hyper_cost(int from, int to) __z88dk_callee
{
    int cost;
    if (from == to) return 0;
    cost = 40 + 30 * sector_dist(from, to);
    if (dmg[0] >= 100) cost *= 2;
    return cost;
}

static int speed_cap(void) __z88dk_callee
{
    if (dmg[0] >= 100) return 3;
    if (dmg[0] >= 50) return 6;
    return 9;
}

/* por dificuldade: frotas, naves/frota, avanco Zylon (passos
 * de 1/30 s), tiro inimigo, energia */
static const unsigned char diff_fleets[4] = { 6, 8, 10, 12 };
static const unsigned char diff_ships[4]  = { 3, 3, 4, 5 };
static const int diff_advance[4] = { 1800, 1500, 1200, 950 };
static const int diff_fire[4]    = { 170, 150, 130, 110 };
static const int diff_energy[4]  = { 3000, 2800, 2600, 2400 };
static const char *diff_names[4] =
    { "NOVATO", "PILOTO", "GUERREIRO", "COMANDANTE" };
static const unsigned char base_at[4] = { 9, 14, 17, 22 };
static const char *sys_names[4] = { "MOT", "ESC", "COM", "FOT" };

static void setup_mission(void) __z88dk_callee
{
    int i, placed, tries, s;
    memset(sector_enemy, 0, NSECT);
    memset(sector_base, 0, NSECT);
    memset(dmg, 0, sizeof(dmg));
    for (i = 0; i < 4; i++)
        sector_base[base_at[i]] = 1;
    player_sector = cursor_sector = 9;
    bases_left = 4;
    enemies_left = placed = tries = 0;
    while (placed < diff_fleets[difficulty - 1] && tries < 600) {
        tries++;
        s = rnd() & 31;
        if (sector_base[s] || sector_enemy[s] ||
            sector_dist(s, player_sector) < 2)
            continue;
        sector_enemy[s] = diff_ships[difficulty - 1] + (rnd() & 3);
        enemies_left += sector_enemy[s];
        placed++;
    }
    energy = energy_max = diff_energy[difficulty - 1];
    shields = 100;
    shield_on = 0;
    computer_on = 1;
    speed = score = kills = shots_fired = 0;
    mission_result = lose_reason = mission_steps = stardate = 0;
    advance_timer = advance_period = diff_advance[difficulty - 1];
    sector_enemies = phase = 0;
    hud_dirty = map_dirty = 1;
    mirror_score();
}

/* ---------------- desenho: fundo e entidades ---------------- */
static void draw_stars(void) __z88dk_callee
{
    int i;
    for (i = 0; i < NSTARS; i++)
        plot(star_px[i], star_py[i], (unsigned char)star_c[i]);
}

static void space_bg(void) __z88dk_callee
{
    int i;
    memset((void *)0x8000, 0xAA, 6144);    /* fundo azul */
    for (i = 0; i < NSTARS; i++) {
        star_px[i] = star_x[i] = rnd() & 127;
        star_py[i] = star_y[i] = 2 + (rnd() & 127) % (VIEW_H - 4);
        star_c[i] = (i & 3) == 0 ? COL_YELLOW : COL_GREEN;
    }
    draw_stars();
}

static void repaint_box(int x, int y, int w, int h) __z88dk_callee
{
    int i;
    if (w <= 0 || h <= 0) return;
    rect_fast(x, y, w, h, COL_BLUE);
    for (i = 0; i < NSTARS; i++)
        if (star_px[i] >= x && star_px[i] < x + w &&
            star_py[i] >= y && star_py[i] < y + h)
            plot(star_px[i], star_py[i], (unsigned char)star_c[i]);
}

/* naves Zylon originais: 0 caca, 1 cruzador, 2 nave-mae */
static void draw_zylon(int x, int y, int s, int type) __z88dk_callee
{
    int x1 = x - s, w = s * 2 + 1, h = s >> 1, y1 = y - h;
    if (type == 2) {
        rect_fast(x1, y1, w, 2, COL_RED);
        rect_fast(x1, y + h, w, 2, COL_RED);
        rect_fast(x1, y1, 2, s + 1, COL_RED);
        rect_fast(x + s - 1, y1, 2, s + 1, COL_RED);
        rect_fast(x - 2, y - 2, 5, 5, COL_YELLOW);
    } else {
        rect_fast(x1, y - (type ? 1 : 0), w, 3, COL_RED);
        rect_fast(x - (type ? 2 : 1), y1, type ? 5 : 3,
                  h + (type ? 2 : 0), COL_GREEN);
        if (type) {
            rect_fast(x1, y1, 3, h, COL_YELLOW);
            rect_fast(x + s - 2, y1, 3, h, COL_YELLOW);
        } else {
            plot(x1, y - 1, COL_YELLOW);
            plot(x + s, y - 1, COL_YELLOW);
        }
    }
}

static void draw_base_icon(int x, int y, int s) __z88dk_callee
{
    rect_fast(x - s, y - 1, s * 2 + 1, 3, COL_GREEN);
    rect_fast(x - 1, y - s, 3, s * 2 + 1, COL_GREEN);
    rect_fast(x - 2, y - 2, 5, 5, COL_YELLOW);
}

static void draw_crosshair(int x, int y, unsigned char c) __z88dk_callee
{
    int k;
    for (k = 3; k <= 6; k++) {
        plot(x - k, y, c);
        plot(x + k, y, c);
        plot(x, y - k, c);
        plot(x, y + k, c);
    }
    plot(x, y, c);
}

static void draw_systems(int y) __z88dk_callee
{
    int i;
    for (i = 0; i < 4; i++) {
        unsigned char c = dmg[i] >= 100 ? COL_RED :
                          (dmg[i] >= 50 ? COL_YELLOW : COL_GREEN);
        label_num(2 + i * 32, y, sys_names[i], dmg[i], 3, c);
    }
}

/* painel: energia, escudos, velocidade, computador, data
 * estelar, danos aos 4 sistemas e status */
static void draw_combat_hud(int force) __z88dk_callee
{
    int status;
    if (sector_enemies > 0) status = 2;
    else if (sector_base[player_sector] && speed > 2) status = 3;
    else if (sector_base[player_sector]) status = 1;
    else status = 0;
    if (!force && !hud_dirty) return;
    hud_dirty = 0;
    if (force) {
        rect_fast(0, VIEW_H, 128, 64, COL_BLUE);
        rect_fast(0, VIEW_H, 128, 1, COL_GREEN);
        hud_status = -1;
    }
    rect_fast(0, VIEW_H + 2, 128, 42, COL_BLUE);
    label_num(2, VIEW_H + 3, "ENERGIA", energy, 4, COL_YELLOW);
    label_num(70, VIEW_H + 3, "SETOR", player_sector + 1, 2,
              COL_GREEN);
    rect_fast(2, VIEW_H + 10, 60, 4, COL_GREEN);
    if (energy > 0)
        rect_fast(2, VIEW_H + 10,
                  (energy >> 4) * 60 / (energy_max >> 4), 4,
                  COL_YELLOW);
    label_num(70, VIEW_H + 12, "ZYLON", sector_enemies, 2, COL_RED);
    label_num(2, VIEW_H + 17, shield_on ? "ESCUDO ON" : "ESCUDO",
              shields, 3, COL_GREEN);
    rect_fast(2, VIEW_H + 24, 60, 4, COL_YELLOW);
    if (shields > 0)
        rect_fast(2, VIEW_H + 24, (shields >> 1) + (shields >> 3),
                  4, COL_GREEN);
    label_num(2, VIEW_H + 30, "VEL", speed, 1, COL_YELLOW);
    draw_text(26, VIEW_H + 30, computer_on ? "COMP ON" : "COMP",
              COL_GREEN);
    draw_systems(VIEW_H + 38);
    if (status != hud_status || msg_timer > 0) {
        hud_status = (signed char)status;
        rect_fast(2, VIEW_H + 47, 124, 5, COL_BLUE);
        if (msg_timer > 0)
            draw_text(2, VIEW_H + 47, "SISTEMA DANIFICADO!", COL_RED);
        else
            draw_text(2, VIEW_H + 47,
                      status == 2 ? "ZYLON NO SETOR!" :
                      status == 3 ? "REDUZA VEL P/ ATRACAR" :
                      status == 1 ? "BASE NO SETOR" :
                      "SETOR LIMPO - G MAPA",
                      status == 2 ? COL_RED : COL_GREEN);
    }
}

static void spawn_zylon(int i) __z88dk_callee
{
    static const unsigned char hp_tab[3] = { 1, 2, 4 };
    int r = rnd() & 15;
    e_active[i] = 1;
    e_type[i] = r < 9 ? 0 : (r < 13 ? 1 : 2);
    e_hp[i] = hp_tab[(int)e_type[i]];
    e_x[i] = 26 + (rnd() & 63);
    e_y[i] = 30 + (rnd() & 63);
    e_z[i] = 110 + (rnd() & 63);
    e_size[i] = 640 / e_z[i];
    e_vx[i] = (rnd() & 1) ? 1 : -1;
    e_vy[i] = (rnd() & 1) ? 1 : -1;
    e_fire[i] = diff_fire[difficulty - 1] / 2 + (rnd() & 31);
    e_psize[i] = 0;
}

static void enter_sector(void) __z88dk_callee
{
    int i, n;
    sector_enemies = sector_enemy[player_sector];
    cross_x = prev_cross_x = 64;
    cross_y = prev_cross_y = 62;
    msg_timer = sector_timer = 0;
    prev_comp_x = -10;
    for (i = 0; i < MAXEN; i++)
        e_active[i] = e_psize[i] = 0;
    n = sector_enemies < MAXEN ? sector_enemies : MAXEN;
    for (i = 0; i < n; i++)
        spawn_zylon(i);
    bolt.active = torp.active = bolt.psize = 0;
    torp.px = 64;
    torp.py = VIEW_H - 4;
    phase = 1;
    space_bg();
    if (sector_base[player_sector])
        draw_base_icon(22, 26, 9);
    rect_fast(0, 0, 128, 1, COL_GREEN);
    draw_crosshair(cross_x, cross_y, COL_YELLOW);
    hud_dirty = 1;
    draw_combat_hud(1);
}

/* ---------------- mapa galactico ---------------- */
#define MAP_X0 4
#define MAP_Y0 24
#define CELL_W 15
#define CELL_H 17

static void draw_map_cell(int s) __z88dk_callee
{
    int x = MAP_X0 + (s & 7) * CELL_W;
    int y = MAP_Y0 + (s >> 3) * CELL_H;
    rect_fast(x, y, CELL_W - 1, CELL_H - 1, COL_BLUE);
    rect_fast(x, y, CELL_W - 1, 1, COL_GREEN);
    rect_fast(x, y, 1, CELL_H - 1, COL_GREEN);
    if (sector_base[s])
        draw_base_icon(x + 7, y + 7, 5);
    if (sector_enemy[s]) {
        if (!sector_base[s])
            draw_zylon(x + 7, y + 6, 5, 0);
        draw_num(x + 5, y + 11, sector_enemy[s], 2, COL_RED);
    }
    if (s == player_sector) {
        rect_fast(x + 1, y + CELL_H - 3, CELL_W - 3, 1, COL_YELLOW);
        plot(x + 7, y + 2, COL_YELLOW);
    }
    if (s == cursor_sector) {
        rect_fast(x, y, CELL_W - 1, 1, COL_YELLOW);
        rect_fast(x, y + CELL_H - 2, CELL_W - 1, 1, COL_YELLOW);
        rect_fast(x, y, 1, CELL_H - 1, COL_YELLOW);
        rect_fast(x + CELL_W - 2, y, 1, CELL_H - 1, COL_YELLOW);
    }
}

static void draw_map_info(void) __z88dk_callee
{
    rect_fast(0, 94, 128, 98, COL_BLUE);
    label_num(2, 96, "SETOR", cursor_sector + 1, 2, COL_GREEN);
    if (sector_base[cursor_sector])
        draw_text(40, 96, "BASE", COL_GREEN);
    if (sector_enemy[cursor_sector])
        label_num(66, 96, "ZYLON", sector_enemy[cursor_sector], 2,
                  COL_RED);
    if (cursor_sector == player_sector)
        draw_text(2, 105, "VOCE AQUI - FOGO VISTA", COL_YELLOW);
    else
        label_num(2, 105, "HIPERESPACO CUSTA",
                  hyper_cost(player_sector, cursor_sector), 4,
                  COL_YELLOW);
    label_num(2, 116, "ENERGIA", energy, 4, COL_YELLOW);
    label_num(64, 116, "ESCUDO", shields, 3, COL_GREEN);
    label_num(104, 116, "VEL", speed, 1, COL_YELLOW);
    label_num(2, 125, "BASES", bases_left, 1, COL_GREEN);
    label_num(36, 125, "ZYLON", enemies_left, 2, COL_RED);
    label_num(72, 125, "DATA", 1000 + stardate, 4,
              COL_GREEN);
    draw_text(2, 158, "FOGO HIPER - G VOLTA - E/C/Y/1", COL_GREEN);
    if (msg_timer > 0)
        draw_text_c(180, "ENERGIA INSUFICIENTE!", COL_RED);
}

static void map_screen_init(void) __z88dk_callee
{
    int s;
    memset((void *)0x8000, 0xAA, 6144);
    draw_big(4, "MAPA GALATICO", COL_YELLOW, 2);
    draw_text_c(16, "DEFENDA AS BASES DOS ZYLON", COL_RED);
    for (s = 0; s < NSECT; s++)
        draw_map_cell(s);
    draw_map_info();
    map_dirty = info_dirty = hud_dirty = 0;
}

/* ---------------- logica da missao ---------------- */
static void end_mission(int result, int reason) __z88dk_callee
{
    int accuracy = shots_fired ? kills * 100 / shots_fired : 0;
    int time_bonus = 900 - stardate;
    mission_result = result;
    lose_reason = reason;
    phase = 3;
    if (time_bonus < 0) time_bonus = 0;
    if (result == 1)
        score += bases_left * 500 + energy / 5 + accuracy * 5 +
                 time_bonus + difficulty * 250;
    else
        score += kills * 25 + bases_left * 100;
    mirror_score();
    sfx_start(result == 1 ? 7 : 8);
}

static void spend_energy(int amount) __z88dk_callee
{
    energy -= amount;
    hud_dirty = map_dirty = 1;
    if (energy <= 0) {
        energy = 0;
        if (phase != 3)
            end_mission(2, 1);
    }
}

/* frotas Zylon avancam um setor rumo a base mais proxima; a do
 * setor do jogador fica e luta. Chegar a uma base sem o jogador
 * presente destroi a base. */
static void advance_fleets(void) __z88dk_callee
{
    int s, b, best, bestd, nx, ny, dest, count, alert = 0;
    /* avanco no lugar: bit 64 marca frota que ja se moveu
     * neste turno (nao anda duas vezes) */
    for (s = 0; s < NSECT; s++) {
        count = sector_enemy[s] & 63;
        if (!count || (sector_enemy[s] & 64) || s == player_sector)
            continue;
        best = -1;
        bestd = 99;
        for (b = 0; b < 4; b++) {
            int bs = base_at[b];
            if (sector_base[bs] && sector_dist(s, bs) < bestd) {
                bestd = sector_dist(s, bs);
                best = bs;
            }
        }
        if (best < 0) continue;
        nx = s & 7;
        ny = s >> 3;
        if ((best & 7) > nx) nx++;
        else if ((best & 7) < nx) nx--;
        else if ((best >> 3) > ny) ny++;
        else if ((best >> 3) < ny) ny--;
        dest = (ny << 3) + nx;
        sector_enemy[s] = 0;
        sector_enemy[dest] = ((sector_enemy[dest] & 63) + count) | 64;
        if (sector_dist(dest, best) <= 1)
            alert = 1;
    }
    for (s = 0; s < NSECT; s++) {
        sector_enemy[s] &= 63;
        if (sector_base[s] && sector_enemy[s] &&
            s != player_sector) {
            sector_base[s] = 0;
            bases_left--;
            alert = 2;
        }
    }
    if (player_sector >= 0)
        sector_enemies = sector_enemy[player_sector];
    hud_dirty = map_dirty = 1;
    if (alert)
        sfx_start(6);
    if (bases_left <= 0 && phase != 3)
        end_mission(2, 2);
}

static void open_map(void) __z88dk_callee;
static void dock_at_base(void) __z88dk_callee
{
    energy = energy_max;
    shields = 100;
    shield_on = 0;
    memset(dmg, 0, sizeof(dmg));
    sfx_start(5);
    /* atracar, reabastecer e reparar leva tempo: a data estelar
     * avanca e as frotas Zylon dao um passo */
    mission_steps += 300;
    stardate += 10;
    advance_fleets();
    if (phase == 3) return;
    open_map();
}

static void do_hyper(void) __z88dk_callee
{
    int cost = hyper_cost(player_sector, cursor_sector);
    if (cursor_sector == player_sector) {
        enter_sector();
        return;
    }
    if (energy < cost + 1) {
        msg_timer = 90;
        sfx_start(6);
        map_dirty = 1;
        return;
    }
    /* o salto e imediato na tela, mas o tempo passa: a data
     * estelar avanca e as frotas podem dar um passo */
    hyper_timer = sector_dist(player_sector, cursor_sector);
    player_sector = cursor_sector;
    spend_energy(cost);
    if (phase == 3) return;
    sfx_start(4);
    stardate += 1 + (hyper_timer >> 1);
    hyper_timer = 30 + 18 * hyper_timer;
    mission_steps += hyper_timer;
    advance_timer -= hyper_timer;
    if (advance_timer <= 0) {
        advance_timer = advance_period;
        advance_fleets();
        if (phase == 3) return;
    }
    if (sector_base[player_sector] && !sector_enemy[player_sector]
        && speed <= 2)
        dock_at_base();
    else
        enter_sector();
}

/* impacto Zylon: escudo ligado absorve (mas cai); sem escudo,
 * um sistema sorteado sofre dano serio */
static void player_hit(void) __z88dk_callee
{
    int i;
    sfx_start(3);
    msg_timer = 60;
    if (shield_on && shields > 0 && dmg[1] < 100) {
        shields -= 18;
        if (shields <= 0) {
            shields = 0;
            shield_on = 0;
        }
        if ((rnd() & 3) == 0)
            dmg[rnd() & 3] += 10;
        spend_energy(20);
    } else {
        shields -= 10;
        if (shields < 0) shields = 0;
        dmg[rnd() & 3] += 35;
        spend_energy(150);
    }
    for (i = 0; i < 4; i++)
        if (dmg[i] > 100) dmg[i] = 100;
    if (dmg[1] >= 100) shield_on = 0;
    if (dmg[2] >= 100) computer_on = 0;
    if (speed > speed_cap()) speed = speed_cap();
    hud_dirty = 1;
}

static void enemy_killed(int slot) __z88dk_callee
{
    static const int points[3] = { 100, 250, 500 };
    int i, on_screen = 0;
    e_active[slot] = 0;
    kills++;
    enemies_left--;
    sector_enemies--;
    sector_enemy[player_sector] = (unsigned char)sector_enemies;
    score += points[(int)e_type[slot]] * difficulty;
    mirror_score();
    hud_dirty = 1;
    sfx_start(2);
    if (enemies_left <= 0) {
        end_mission(1, 0);
        return;
    }
    for (i = 0; i < MAXEN; i++)
        if (e_active[i]) on_screen++;
    if (sector_enemies > 0 && on_screen < MAXEN &&
        on_screen < sector_enemies)
        spawn_zylon(slot);
}

static void fire_photon(void) __z88dk_callee
{
    if (dmg[3] >= 100) {
        msg_timer = 60;
        sfx_start(6);
        hud_dirty = 1;
        return;
    }
    shots_fired++;
    torp.active = 1;
    torp.t = 0;
    torp.px = torp.x = 64;
    torp.py = torp.y = VIEW_H - 4;
    torp.tx = cross_x;
    torp.ty = cross_y;
    fire_cool = dmg[3] >= 50 ? 22 : 11;
    sfx_start(1);
    spend_energy(12);
}

/* o foton chega ao ponto da mira: acerta a nave mais proxima
 * (o computador de mira aumenta a tolerancia) */
static void torp_arrive(void) __z88dk_callee
{
    int i, best = -1, bestd = 999;
    int radius = computer_on && dmg[2] < 50 ? 10 : 6;
    for (i = 0; i < MAXEN; i++) {
        int d = iabs(torp.tx - e_x[i]) + iabs(torp.ty - e_y[i]);
        if (e_active[i] &&
            iabs(torp.tx - e_x[i]) <= e_size[i] + radius &&
            iabs(torp.ty - e_y[i]) <= e_size[i] / 2 + radius &&
            d < bestd) {
            bestd = d;
            best = i;
        }
    }
    if (best >= 0) {
        if (--e_hp[best] <= 0)
            enemy_killed(best);
        else
            sfx_start(3);
    }
}

/* comandos: 0 escudos, 1 computador, 2 velocidade+, 3 vel- */
static const int cmd_bits[4] =
    { CMD_SHIELD, CMD_COMP, CMD_VEL_UP, CMD_VEL_DN };
static void do_cmd(int cmd) __z88dk_callee
{
    if (cmd == 0) {
        if (dmg[1] >= 100) {
            msg_timer = 60;
            sfx_start(6);
        } else if (shields > 0 || shield_on) {
            shield_on = !shield_on;
            sfx_start(9);
        }
    } else if (cmd == 1) {
        if (dmg[2] >= 100) {
            msg_timer = 60;
            sfx_start(6);
        } else {
            computer_on = !computer_on;
            sfx_start(9);
        }
    } else {
        speed += cmd == 2 ? 1 : -1;
        if (speed > speed_cap()) speed = speed_cap();
        if (speed < 0) speed = 0;
        sfx_start(9);
    }
    hud_dirty = info_dirty = 1;
}

static void run_cmds(int pressed) __z88dk_callee
{
    int i;
    for (i = 0; i < 4; i++)
        if (pressed & cmd_bits[i])
            do_cmd(i);
}

static void open_map(void) __z88dk_callee
{
    phase = 0;
    cursor_sector = player_sector;
    map_screen_init();
}

static void step_map(int input, int pressed) __z88dk_callee
{
    int old = cursor_sector;
    int col = cursor_sector & 7;
    int row = cursor_sector >> 3;
    if (pressed & MOVE_LEFT) { if (col > 0) col--; }
    if (pressed & MOVE_RIGHT) { if (col < MAP_COLS - 1) col++; }
    if (pressed & MOVE_UP) { if (row > 0) row--; }
    if (pressed & MOVE_DOWN) { if (row < MAP_ROWS - 1) row++; }
    cursor_sector = (row << 3) + col;
    if (cursor_sector != old) {
        draw_map_cell(old);
        draw_map_cell(cursor_sector);
        info_dirty = 1;
    }
    run_cmds(pressed);
    if (pressed & MOVE_FIRE)
        do_hyper();
    else if (pressed & CMD_MAP)
        enter_sector();
}

static void step_combat(int input, int pressed) __z88dk_callee
{
    int i;
    sector_timer++;
    /* combos do joystick: direcao segurada + fogo = comando */
    if (control_joystick_mode && (pressed & MOVE_FIRE) &&
        (input & (MOVE_UP | MOVE_DOWN | MOVE_LEFT | MOVE_RIGHT))) {
        if (input & MOVE_DOWN) { open_map(); return; }
        if (input & MOVE_UP) do_cmd(0);
        else if (input & MOVE_LEFT) do_cmd(1);
        else if (input & MOVE_RIGHT) {
            speed = speed >= speed_cap() ? 0 : speed + 1;
            sfx_start(9);
            hud_dirty = 1;
        }
        pressed &= ~MOVE_FIRE;
    }
    if (pressed & CMD_MAP) { open_map(); return; }
    run_cmds(pressed);
    /* atracar: base livre e velocidade baixa */
    if (sector_base[player_sector] && sector_enemies == 0 &&
        speed <= 2 && sector_timer > 45) {
        dock_at_base();
        return;
    }
    if (input & MOVE_LEFT) cross_x -= 2;
    if (input & MOVE_RIGHT) cross_x += 2;
    if (input & MOVE_UP) cross_y -= 2;
    if (input & MOVE_DOWN) cross_y += 2;
    if (cross_x < 8) cross_x = 8;
    if (cross_x > 119) cross_x = 119;
    if (cross_y < 8) cross_y = 8;
    if (cross_y > VIEW_H - 10) cross_y = VIEW_H - 10;
    if (fire_cool > 0) fire_cool--;
    if ((pressed & MOVE_FIRE) && fire_cool == 0 && !torp.active) {
        fire_photon();
        if (phase == 3) return;
    }
    if (torp.active) {
        torp.t++;
        torp.x = 64 + (((torp.tx - 64) * torp.t) >> 3);
        torp.y = (VIEW_H - 4) +
                 (((torp.ty - (VIEW_H - 4)) * torp.t) >> 3);
        if (torp.t >= 7) {
            torp.active = 0;
            torp_arrive();
            if (phase == 3) return;
        }
    }
    /* escudo ligado drena energia (dobro se danificado);
     * velocidade alta tambem consome */
    if (shield_on && mission_steps % (dmg[1] >= 50 ? 7 : 15) == 0) {
        spend_energy(2);
        if (phase == 3) return;
    }
    if (speed >= 6 && mission_steps % 30 == 0) {
        spend_energy(speed - 5);
        if (phase == 3) return;
    }
    /* naves Zylon derivam e se aproximam conforme a sua
     * velocidade: rapido demais, elas ficam para tras */
    for (i = 0; i < MAXEN; i++) {
        if (!e_active[i]) continue;
        if ((mission_steps & 1) == 0) {
            e_x[i] += e_vx[i];
            if (e_x[i] < 16 || e_x[i] > 111) e_vx[i] = -e_vx[i];
            if ((mission_steps & 3) == 0) {
                e_y[i] += e_vy[i];
                if (e_y[i] < 22 || e_y[i] > 104) e_vy[i] = -e_vy[i];
            }
        }
        if ((mission_steps & 3) == 0) {
            e_z[i] += speed - 5 - e_type[i];
            if (e_z[i] < 40) e_z[i] = 40;
            if (e_z[i] > 280) {
                spawn_zylon(i);   /* ficou para tras, outra entra */
                continue;
            }
            e_size[i] = 640 / e_z[i];
            if (e_size[i] < 4) e_size[i] = 4;
            if (e_size[i] > 16) e_size[i] = 16;
        }
        if (--e_fire[i] <= 0) {
            e_fire[i] = diff_fire[difficulty - 1] + (rnd() & 31);
            if (!bolt.active) {
                bolt.active = 1;
                bolt.x = cross_x;
                bolt.y = cross_y;
                bolt.timer = 26;
                bolt.psize = 0;
                sfx_start(6);
            }
        }
    }
    /* tiro Zylon: acerta se a mira nao sair do ponto */
    if (bolt.active && --bolt.timer <= 0) {
        bolt.active = 0;
        if (iabs(cross_x - bolt.x) <= 10 &&
            iabs(cross_y - bolt.y) <= 10)
            player_hit();
    }
}

static void step_game(int input) __z88dk_callee
{
    int pressed = input & ~prev_input;
    prev_input = input;
    if (phase == 3) return;
    mission_steps++;
    if (mission_steps % 30 == 0) stardate++;
    if (msg_timer > 0 && --msg_timer == 0)
        hud_dirty = map_dirty = 1;
    if (--advance_timer <= 0) {
        advance_timer = advance_period;
        advance_fleets();
        if (phase == 3) return;
        if (phase == 0) map_screen_init();
        if (phase == 1) hud_dirty = 1;
    }
    if (phase == 0)
        step_map(input, pressed);
    else if (phase == 1)
        step_combat(input, pressed);
}

/* ---------------- desenho incremental ---------------- */
static void render_combat(void) __z88dk_callee
{
    int i, k, comp = -1;
    for (i = 0; i < MAXEN; i++) {
        if (e_psize[i] > 0)
            repaint_box(e_px[i] - e_psize[i] - 1,
                        e_py[i] - e_psize[i] / 2 - 1,
                        e_psize[i] * 2 + 3, e_psize[i] + 3);
        e_psize[i] = 0;
    }
    if (bolt.psize > 0)
        repaint_box(bolt.x - bolt.psize - 1, bolt.y - bolt.psize - 1,
                    bolt.psize * 2 + 3, bolt.psize * 2 + 3);
    bolt.psize = 0;
    repaint_box(prev_comp_x - 2, prev_comp_y - 2, 5, 5);
    prev_comp_x = -10;
    repaint_box(torp.px - 2, torp.py - 2, 5, 5);
    repaint_box(prev_cross_x - 7, prev_cross_y - 7, 15, 15);
    if (sector_base[player_sector])
        draw_base_icon(22, 26, 9);
    draw_stars();
    for (i = 0; i < MAXEN; i++) {
        if (!e_active[i]) continue;
        draw_zylon(e_x[i], e_y[i], e_size[i], e_type[i]);
        e_px[i] = e_x[i];
        e_py[i] = e_y[i];
        e_psize[i] = e_size[i];
        if (comp < 0 || e_z[i] < e_z[comp])
            comp = i;
    }
    enemy0_x = e_active[0] ? e_x[0] : -1;
    enemy0_y = e_active[0] ? e_y[0] : -1;
    /* computador de mira: marcador amarelo na nave mais proxima */
    if (computer_on && dmg[2] < 100 && comp >= 0) {
        rect_fast(e_x[comp] - 1, e_y[comp] - 1, 3, 3, COL_YELLOW);
        prev_comp_x = e_x[comp];
        prev_comp_y = e_y[comp];
    }
    if (bolt.active) {
        int s = 2 + ((26 - bolt.timer) >> 2);
        for (k = -s; k <= s; k++) {
            plot(bolt.x + k, bolt.y + k, COL_RED);
            plot(bolt.x + k, bolt.y - k, COL_RED);
        }
        bolt.psize = s;
    }
    if (torp.active) {
        rect_fast(torp.x - 1, torp.y - 1, 3, 3, COL_YELLOW);
        torp.px = torp.x;
        torp.py = torp.y;
    }
    draw_crosshair(cross_x, cross_y,
                   shield_on ? COL_GREEN : COL_YELLOW);
    prev_cross_x = cross_x;
    prev_cross_y = cross_y;
    if (hud_dirty) draw_combat_hud(0);
}

static void play_mission(void) __z88dk_callee
{
    unsigned int last_ticks = ticks;
    setup_mission();
    prev_input = 0xFFFF;
    fire_cool = 0;
    map_screen_init();
    while (read_input() & MOVE_FIRE)
        frame_wait();
    prev_input = 0;
    last_ticks = ticks;
    while (phase != 3) {
        int input, dt, s;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 10) dt = 10;
        input = read_input();
        for (s = 0; s < dt && phase != 3; s++)
            step_game(input);
        if (phase == 1)
            render_combat();
        else if (phase == 0 && map_dirty)
            map_screen_init();
        else if (phase == 0 && info_dirty &&
                 !(input & (MOVE_LEFT | MOVE_RIGHT |
                            MOVE_UP | MOVE_DOWN))) {
            info_dirty = 0;
            draw_map_info();
        }
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e avaliacao ---------------- */
static void draw_difficulty_line(void) __z88dk_callee
{
    rect_fast(0, 100, 128, 16, COL_BLUE);
    draw_text_c(102, "DIFICULDADE", COL_GREEN);
    draw_text_c(110, diff_names[difficulty - 1], COL_YELLOW);
}

static void title_screen(void) __z88dk_callee
{
    int input, prev = 0xFFFF, frame = 0;
    space_bg();
    draw_big(14, "STAR RAIDERS", COL_YELLOW, 2);
    draw_text_c(34, "MC-1000", COL_GREEN);
    draw_zylon(32, 78, 12, 1);
    draw_base_icon(96, 76, 12);
    draw_difficulty_line();
    draw_text_c(156, "MARCELO COELHO SILVA", COL_YELLOW);
    for (;;) {
        int pressed;
        input = read_input();
        pressed = input & ~prev;
        prev = input;
        if ((pressed & MOVE_LEFT) && difficulty > 1) {
            difficulty--;
            draw_difficulty_line();
            sfx_start(9);
        }
        if ((pressed & MOVE_RIGHT) && difficulty < 4) {
            difficulty++;
            draw_difficulty_line();
            sfx_start(9);
        }
        if (pressed & MOVE_FIRE) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            rng_state ^= (unsigned int)ticks;
            ay_init();
            return;
        }
        frame_wait();
        sfx_tick(1);
        if ((++frame & 15) == 0) {
            rect_fast(14, 180, 100, 7, COL_BLUE);
            if ((frame >> 4) & 1)
                draw_text_c(180, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW);
        }
    }
}

/* patente conforme pontos (tempo, energia, abates e bases ja
 * entram na conta); a classe e o nivel da missao */

/* patente conforme pontos (tempo, energia, abates e bases ja
 * entram na conta); a classe e o nivel da missao */
static const char *rank_name(void) __z88dk_callee
{
    int rating = score / difficulty;
    if (mission_result != 1 && rating > 1400) rating = 1400;
    if (rating >= 3400) return "COMANDANTE";
    if (rating >= 2600) return "CAPITAO";
    if (rating >= 1800) return "PILOTO";
    if (rating >= 1000) return "CADETE";
    return "COZINHEIRO";
}

static void evaluation_screen(void) __z88dk_callee
{
    static const char *labels[7] = {
        "ABATES       ", "FOTONS       ", "PRECISAO/100 ",
        "BASES SALVAS ", "TEMPO SEG    ", "ENERGIA      ",
        "PONTOS       "
    };
    static const unsigned char digits[7] = { 3, 3, 3, 1, 4, 4, 6 };
    static int values[7];
    int i, prev = 0xFFFF, frame = 0;
    for (i = 0; i < 50; i++) {
        frame_wait();
        sfx_tick(1);
    }
    ay_init();
    memset((void *)0x8000, 0xAA, 6144);
    if (mission_result == 1) {
        draw_big(12, "GALAXIA SALVA!", COL_GREEN, 2);
    } else {
        draw_big(12, "MISSAO FALHOU", COL_RED, 2);
        draw_text_c(30, lose_reason == 2 ? "BASES DESTRUIDAS" :
                    "SEM ENERGIA", COL_RED);
    }
    values[0] = kills;
    values[1] = shots_fired ? kills * 100 / shots_fired : 0;
    values[2] = bases_left;
    values[3] = stardate;
    values[4] = energy;
    values[5] = score;
    for (i = 0; i < 6; i++)
        label_num(18, 72 + i * 9, labels[i], values[i], digits[i],
                  COL_GREEN);
    draw_text_c(140, "PATENTE", COL_GREEN);
    draw_big(149, rank_name(), COL_YELLOW, 2);
    for (;;) {
        int input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        if ((++frame & 15) == 0) {
            rect_fast(24, 182, 80, 7, COL_BLUE);
            if ((frame >> 4) & 1)
                draw_text_c(182, "FOGO VOLTA", COL_YELLOW);
        }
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


static void gaming_mode_init(void) __z88dk_callee
{
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    memset((void *)page, 0xFF, 256);
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    memset((void *)MC_RECORD, 0, 16);
    memset((void *)MC_KEY0, 0xFF, 4);
    *MC_JOB = 0xC9;
    *MC_SCOREA = 0;
    *MC_SCOREB = 0;
    *MC_SHAPE0 = 0xFF;
    *MC_JOBM = 0xC9;
    {
        static const unsigned char offs[4] = { 0x39, 0x42, 0x4B, 0x5E };
        int i;
        for (i = 0; i < 4; i++)
            page[offs[i]] = 0;
    }
    *MC_DSNAM = 0x8000;
    *MC_DENAM = 0x8200;}

int main(void)
{
    difficulty = 1;
    rng_state = 0x51A7;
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
        play_mission();
        evaluation_screen();
    }
    return 0;
}

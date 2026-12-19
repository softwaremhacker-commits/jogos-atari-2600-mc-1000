/*
 * STARMASTER MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da patrulha espacial do
 * StarMaster (Atari 2600, catalogo Top 100 do conjunto
 * MC 1000 Software): mapa galactico de setores com bases
 * estelares e esquadras inimigas avancando sobre elas, warp
 * entre setores consumindo energia, combate em primeira pessoa
 * com mira, escudos e energia, acoplagem na base para
 * reabastecer e reparar, e missao por nivel de dificuldade com
 * avaliacao final. Nenhum codigo, grafico ou som do cartucho
 * original foi copiado; desenhos, numeros e sons sao originais.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor no padrao dos portes publicados (Beamrider/Battlezone):
 * modo de jogo (gaming mode) com -subtype=gaming/TLOAD, pagina
 * 0x0100-0x01FF reinicializada, placar espelhado em
 * MC_SCOREA/MC_SCOREB, IRQ da ROM nao encadeada, IRQ propria de
 * 368 Hz so contando ticks, matriz lida direto pelo AY-3-8910
 * (reg7 reescrito a cada varredura), temporizacao por dt e
 * desenho incremental (cada entidade apaga so a sua caixa
 * anterior repintando o fundo; HUD so quando muda; no mapa, so
 * as celulas alteradas).
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, VRAM em 0x8000,
 * porta 0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho).
 * Escolhido porque a leitura do jogo e por cor: fundo azul do
 * espaco, inimigos e ameaca vermelhos, bases e escudos verdes,
 * mira/cursor/energia amarelos - no mapa e no combate. O RG6
 * (256x192, 2 cores) daria mira e estrelas mais finas, mas
 * base, inimigo e jogador virariam o mesmo branco no mapa,
 * justamente onde a decisao estrategica acontece. Nao houve
 * duvida real: a cena pede cor, nao resolucao horizontal.
 * Custo declarado: mira e naves em grade de 128 px.
 *
 * Controles (quem comeca escolhe o modo, pois Q e o mesmo ponto
 * eletrico do "baixo" do joystick 1):
 *  Combate: direcoes movem a mira, fogo atira; B (ou cima+fogo)
 *  liga/desliga escudos; H (ou baixo+fogo) abre o mapa.
 *  Mapa: direcoes movem o cursor, fogo faz warp ao setor do
 *  cursor (custa energia); H volta sem warp. Warp para setor
 *  de base sem inimigos acopla: energia e escudos restaurados.
 *  Titulo: esquerda/direita escolhem a dificuldade, M/espaco
 *  (teclado) ou fogo (joystick) comeca.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16
#define MOVE_MAP   32
#define MOVE_SHIELD 64

#define COL_GREEN  0
#define COL_YELLOW 1
#define COL_BLUE   2
#define COL_RED    3

#define VIEW_H   144            /* janela de combate: y 0..143 */
#define MAP_COLS 6
#define MAP_ROWS 4
#define NSECT    24
#define MAXEN    3              /* naves inimigas na tela */
#define NSTARS   12

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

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
    {'W', 0x5B7D},
    {0, 0}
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
                if (g->bits & (1 << (14 - r * 3 - col))) {
                    if (scale == 1)
                        plot(x + col, y + r, c);
                    else
                        rect_fast(x + col * scale, y + r * scale,
                                  scale, scale, c);
                }
        x += 4 * scale;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((128 - ((int)strlen(s) * 4 - 1) * scale) / 2, y, s, c,
              scale);
}

static void draw_num(int x, int y, int value, int digits,
                     unsigned char c)
{
    char buf[8];
    int i;
    if (value < 0) value = 0;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

/* linha DDA em C (poucas por quadro: tracantes, moldura) */
static void draw_line(int x0, int y0, int x1, int y1, unsigned char c)
{
    int dx = x1 - x0, dy = y1 - y0, steps, i;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    steps = adx > ady ? adx : ady;
    if (steps == 0) { plot(x0, y0, c); return; }
    for (i = 0; i <= steps; i++)
        plot(x0 + dx * i / steps, y0 + dy * i / steps, c);
}

/* ---------------- som AY direto ---------------- */
#define AY_MIXER 0x5C
static int sfx_frames, sfx_kind;
/* 1 tiro 2 explosao 3 dano 4 warp 5 acoplar 6 alerta 7 vitoria
   8 derrota 9 escudo */
static const unsigned char sfx_total[10] =
    { 0, 7, 18, 14, 26, 30, 16, 60, 60, 10 };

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

static void ay_init(void)
{
    int i;
    ay_write(7, AY_MIXER);
    for (i = 0; i < 3; i++)
        ay_tone(i, 0, 0);
    ay_write(6, 12);
    ay_write(10, 0);
    sfx_frames = 0;
}

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_total[kind];
}

static void sfx_tick(int dt)
{
    static const int base[10] =
        { 0, 90, 300, 200, 700, 240, 150, 0, 0, 420 };
    static const signed char slope[10] =
        { 0, 60, 12, 22, -24, -6, 0, 0, 0, -20 };
    static const int win_notes[6] = { 255, 191, 152, 127, 95, 76 };
    if (sfx_frames <= 0) return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_write(10, 0);
        return;
    }
    if (sfx_kind == 7)
        ay_tone(0, win_notes[(60 - sfx_frames) / 10], 11);
    else if (sfx_kind == 8)
        ay_tone(0, win_notes[5 - (60 - sfx_frames) / 10] * 2, 11);
    else if (sfx_kind == 6)
        ay_tone(0, (sfx_frames & 4) ? 150 : 110, 10);
    else
        ay_tone(0, base[sfx_kind] +
                slope[sfx_kind] * (sfx_total[sfx_kind] - sfx_frames),
                10);
    ay_write(6, 9);
    ay_write(10, (sfx_kind == 2 || sfx_kind == 3) ? 12 : 0);
}

/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-cima=02 Q/joy-baixo=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04 H=02   Y2 (0xFB): B=01
 * Y5 (0xDF): M=02   Y7 (0x7F): O=02   Y4 (0xEF): espaco=08
 * No modo teclado Q = cima e A = baixo; no modo joystick o
 * mesmo ponto de Q e o "baixo". H = mapa, B = escudos (teclas
 * extras; no joystick, baixo+fogo = mapa, cima+fogo = escudo). */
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

static int read_input(void)
{
    int input = 0;
    unsigned char y1 = scan_line(0xFD);
    unsigned char y0 = scan_line(0xFE);
    if (y1 & 0x02) input |= MOVE_UP;
    if (y1 & 0x04)
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;
    if (y1 & 0x08) input |= MOVE_LEFT;
    if (y1 & 0x10) input |= MOVE_RIGHT;
    input_fire_joy = (y1 & 0x20) != 0;
    if (input_fire_joy) input |= MOVE_FIRE;
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;    /* O */
    if (y0 & 0x04) input |= MOVE_RIGHT;                /* P */
    if (y0 & 0x02) input |= MOVE_MAP;                  /* H */
    if (scan_line(0xFB) & 0x01) input |= MOVE_SHIELD;  /* B */
    input_fire_key = ((scan_line(0xDF) & 0x02) ||
                      (scan_line(0xEF) & 0x08)) != 0;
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
    next_frame += 12;                   /* ~30 fps */
    if ((int)(ticks - next_frame) > 12)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0)
        ;
}

/* ---------------- estado da missao ----------------
 * Fases: 0 mapa, 1 combate, 2 acoplado, 3 fim de missao. */
int phase;
int difficulty;                 /* 1..4 */
int score, hi_score;
int energy, energy_max, shields, shield_on;
int player_sector, cursor_sector;
int bases_left, enemies_left;   /* naves inimigas no total */
int sector_enemies;             /* naves restantes no setor atual */
int kills, shots_fired;
int mission_result;             /* 0 em curso 1 vitoria 2 derrota */
int lose_reason;                /* 1 sem energia 2 bases perdidas */
int cross_x, cross_y;
int enemy0_x, enemy0_y, enemy0_size;
int frames_rendered;
unsigned char sector_enemy[NSECT];  /* naves por setor */
unsigned char sector_base[NSECT];

static int mission_steps, advance_timer, advance_period;
static int prev_input, fire_cool, shield_drain, clear_timer;
static int dock_timer, msg_timer, hud_dirty, map_dirty, info_dirty;
static int tracer_timer, tracer_x, tracer_y;
static unsigned int rng_state;

struct enemy {
    signed char active, x, y, size, vx, vy, hp, grow;
    unsigned char fire_timer, px, py, psize;
};
static struct enemy enemies[MAXEN];

struct bolt { unsigned char active, x, y, timer, psize; };
static struct bolt bolt;

static unsigned char star_x[NSTARS], star_y[NSTARS], star_c[NSTARS];
static unsigned char star_px[NSTARS], star_py[NSTARS];

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static int iabs(int v) { return v < 0 ? -v : v; }

static void mirror_score(void)
{
    int v = score / 100;
    if (v > 255) v = 255;
    *(volatile unsigned char *)0x0123 = (unsigned char)v;
    v = hi_score / 100;
    if (v > 255) v = 255;
    *(volatile unsigned char *)0x0124 = (unsigned char)v;
}

static int sector_dist(int a, int b)
{
    return iabs((a % MAP_COLS) - (b % MAP_COLS)) +
           iabs((a / MAP_COLS) - (b / MAP_COLS));
}

static int warp_cost(int from, int to)
{
    return from == to ? 0 : 30 + 25 * sector_dist(from, to);
}

/* parametros por dificuldade: esquadras, naves por esquadra,
 * periodo de avanco (passos de 1/30 s), tiro inimigo, energia */
static const unsigned char diff_squadrons[4] = { 5, 7, 9, 12 };
static const unsigned char diff_ships[4]     = { 2, 3, 3, 4 };
static const int diff_advance[4] = { 1500, 1200, 950, 750 };
static const int diff_fire[4]    = { 170, 140, 110, 85 };
static const int diff_energy[4]  = { 900, 850, 800, 750 };
static const char *diff_names[4] =
    { "CADETE", "PILOTO", "CAPITAO", "ALMIRANTE" };

static void setup_mission(void)
{
    int i, placed, tries, s;
    for (i = 0; i < NSECT; i++) {
        sector_enemy[i] = 0;
        sector_base[i] = 0;
    }
    /* 3 bases espalhadas; jogador comeca na primeira */
    sector_base[7] = 1;
    sector_base[10] = 1;
    sector_base[16] = 1;
    player_sector = 7;
    cursor_sector = 7;
    bases_left = 3;
    enemies_left = 0;
    placed = 0;
    tries = 0;
    while (placed < diff_squadrons[difficulty - 1] && tries < 400) {
        tries++;
        s = rnd() % NSECT;
        if (sector_base[s] || sector_enemy[s] ||
            sector_dist(s, player_sector) < 2)
            continue;
        sector_enemy[s] = diff_ships[difficulty - 1] +
                          (rnd() & 1);
        enemies_left += sector_enemy[s];
        placed++;
    }
    energy_max = diff_energy[difficulty - 1];
    energy = energy_max;
    shields = 100;
    shield_on = 0;
    score = 0;
    kills = 0;
    shots_fired = 0;
    mission_result = 0;
    lose_reason = 0;
    mission_steps = 0;
    advance_period = diff_advance[difficulty - 1];
    advance_timer = advance_period;
    sector_enemies = 0;
    phase = 0;
    hud_dirty = 1;
    map_dirty = 1;
    mirror_score();
}

/* ---------------- desenho: fundo e entidades ---------------- */
static void fill_bg(void)
{
    /* azul em toda a VRAM: padrao 0b10101010 */
    memset((void *)0x8000, 0xAA, 6144);
}

static void init_stars(void)
{
    int i;
    for (i = 0; i < NSTARS; i++) {
        star_x[i] = rnd() & 127;
        star_y[i] = rnd() % VIEW_H;
        star_c[i] = (i & 3) == 0 ? COL_YELLOW : COL_GREEN;
        star_px[i] = star_x[i];
        star_py[i] = star_y[i];
    }
}

/* repinta fundo (azul + estrelas) numa caixa da janela */
static void repaint_box(int x, int y, int w, int h)
{
    int i;
    if (w <= 0 || h <= 0) return;
    rect_fast(x, y, w, h, COL_BLUE);
    for (i = 0; i < NSTARS; i++)
        if (star_px[i] >= x && star_px[i] < x + w &&
            star_py[i] >= y && star_py[i] < y + h)
            plot(star_px[i], star_py[i], (unsigned char)star_c[i]);
}

/* nave inimiga original: casco vermelho, asas amarelas,
 * cabine verde; s = meia-largura */
static void draw_enemy_ship(int x, int y, int s)
{
    int w = s * 2 + 1;
    rect_fast(x - s, y, w, s / 2 + 1, COL_RED);          /* casco */
    rect_fast(x - s, y - s / 2, s / 2 + 1, s / 2, COL_YELLOW);
    rect_fast(x + s - s / 2, y - s / 2, s / 2 + 1, s / 2,
              COL_YELLOW);                               /* asas */
    rect_fast(x - 1, y - s / 2, 3, s / 2 + 1, COL_GREEN);/* cabine */
    plot(x - s, y + s / 2 + 1, COL_YELLOW);
    plot(x + s, y + s / 2 + 1, COL_YELLOW);
}

/* base estelar original: anel verde, nucleo amarelo */
static void draw_base_icon(int x, int y, int s)
{
    rect_fast(x - s, y - 1, s * 2 + 1, 3, COL_GREEN);
    rect_fast(x - 1, y - s, 3, s * 2 + 1, COL_GREEN);
    rect_fast(x - 2, y - 2, 5, 5, COL_YELLOW);
    plot(x - s, y - s, COL_GREEN);
    plot(x + s, y - s, COL_GREEN);
    plot(x - s, y + s, COL_GREEN);
    plot(x + s, y + s, COL_GREEN);
}

static void draw_crosshair(int x, int y, unsigned char c)
{
    rect_fast(x - 6, y, 4, 1, c);
    rect_fast(x + 3, y, 4, 1, c);
    rect_fast(x, y - 6, 1, 4, c);
    rect_fast(x, y + 3, 1, 4, c);
    plot(x, y, c);
}

/* painel inferior do combate: energia, escudos, setor, resto */
static signed char hud_status;
static void draw_combat_hud(int force)
{
    int status = sector_base[player_sector] ? 1 :
                 (sector_enemies > 0 ? 2 : 0);
    if (!force && !hud_dirty) return;
    hud_dirty = 0;
    if (force) {
        rect_fast(0, VIEW_H, 128, 48, COL_BLUE);
        rect_fast(0, VIEW_H, 128, 1, COL_GREEN);
        draw_text(2, VIEW_H + 3, "ENERGIA", COL_YELLOW, 1);
        draw_text(70, VIEW_H + 3, "SETOR", COL_GREEN, 1);
        draw_num(94, VIEW_H + 3, player_sector + 1, 2, COL_GREEN);
        draw_text(70, VIEW_H + 11, "INIM", COL_RED, 1);
        draw_text(70, VIEW_H + 19, "BASES", COL_GREEN, 1);
        draw_text(70, VIEW_H + 27, "PONTOS", COL_YELLOW, 1);
        hud_status = -1;
    }
    rect_fast(34, VIEW_H + 3, 16, 5, COL_BLUE);
    draw_num(34, VIEW_H + 3, energy, 4, COL_YELLOW);
    rect_fast(2, VIEW_H + 10, 60, 4, COL_GREEN);
    if (energy > 0)
        rect_fast(2, VIEW_H + 10, (energy >> 4) * 60 / (energy_max >> 4), 4,
                  COL_YELLOW);
    rect_fast(2, VIEW_H + 17, 62, 5, COL_BLUE);
    draw_text(2, VIEW_H + 17, shield_on ? "ESCUDO ON" : "ESCUDO",
              COL_GREEN, 1);
    draw_num(46, VIEW_H + 17, shields, 3, COL_GREEN);
    rect_fast(2, VIEW_H + 24, 60, 4, COL_YELLOW);
    if (shields > 0)
        rect_fast(2, VIEW_H + 24, 60 * shields / 100, 4, COL_GREEN);
    rect_fast(90, VIEW_H + 11, 12, 5, COL_BLUE);
    draw_num(90, VIEW_H + 11, sector_enemies, 2, COL_RED);
    rect_fast(94, VIEW_H + 19, 8, 5, COL_BLUE);
    draw_num(94, VIEW_H + 19, bases_left, 1, COL_GREEN);
    rect_fast(98, VIEW_H + 27, 24, 5, COL_BLUE);
    draw_num(98, VIEW_H + 27, score, 5, COL_YELLOW);
    if (status != hud_status) {
        hud_status = (signed char)status;
        rect_fast(2, VIEW_H + 34, 100, 5, COL_BLUE);
        draw_text(2, VIEW_H + 34,
                  status == 1 ? "BASE NESTE SETOR" :
                  (status == 2 ? "ESQUADRA INIMIGA!" :
                   "SETOR LIMPO - H MAPA"),
                  status == 2 ? COL_RED : COL_GREEN, 1);
    }
}

static void combat_screen_init(void)
{
    int i;
    fill_bg();
    init_stars();
    for (i = 0; i < NSTARS; i++)
        plot(star_x[i], star_y[i], (unsigned char)star_c[i]);
    if (sector_base[player_sector])
        draw_base_icon(24, 30, 9);
    /* moldura da cabine */
    rect_fast(0, 0, 128, 1, COL_GREEN);
    rect_fast(0, 0, 1, VIEW_H, COL_GREEN);
    rect_fast(127, 0, 1, VIEW_H, COL_GREEN);
    for (i = 0; i < MAXEN; i++) {
        enemies[i].px = enemies[i].x;
        enemies[i].py = enemies[i].y;
        enemies[i].psize = 0;
    }
    bolt.active = 0;
    bolt.psize = 0;
    tracer_timer = 0;
    draw_crosshair(cross_x, cross_y, COL_YELLOW);
    hud_dirty = 1;
    draw_combat_hud(1);
}

static void spawn_enemy_ship(struct enemy *e)
{
    e->active = 1;
    e->x = 24 + (rnd() % 80);
    e->y = 34 + (rnd() % 70);
    e->size = 4 + (rnd() % 4);
    e->vx = (rnd() & 1) ? 1 : -1;
    e->vy = (rnd() & 1) ? 1 : -1;
    e->hp = (difficulty >= 3 && (rnd() & 1)) ? 2 : 1;
    e->fire_timer = diff_fire[difficulty - 1] / 2 + (rnd() % 60);
    e->grow = 1;
    e->psize = 0;
}

static void enter_sector(void)
{
    int i, n;
    sector_enemies = sector_enemy[player_sector];
    cross_x = 64;
    cross_y = 70;
    clear_timer = 0;
    msg_timer = 0;
    for (i = 0; i < MAXEN; i++)
        enemies[i].active = 0;
    n = sector_enemies < MAXEN ? sector_enemies : MAXEN;
    for (i = 0; i < n; i++)
        spawn_enemy_ship(&enemies[i]);
    phase = 1;
    combat_screen_init();
}

/* ---------------- mapa galactico ---------------- */
#define MAP_X0 16
#define MAP_Y0 30
#define CELL_W 16
#define CELL_H 21

static void draw_map_cell(int s)
{
    int x = MAP_X0 + (s % MAP_COLS) * CELL_W;
    int y = MAP_Y0 + (s / MAP_COLS) * CELL_H;
    rect_fast(x, y, CELL_W - 1, CELL_H - 1, COL_BLUE);
    rect_fast(x, y, CELL_W - 1, 1, COL_GREEN);
    rect_fast(x, y, 1, CELL_H - 1, COL_GREEN);
    if (sector_base[s])
        draw_base_icon(x + 7, y + 9, 5);
    if (sector_enemy[s]) {
        draw_enemy_ship(x + 7, y + 8, 5);
        draw_num(x + 5, y + 14, sector_enemy[s], 1, COL_RED);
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

static void draw_map_info(void)
{
    int cost = warp_cost(player_sector, cursor_sector);
    rect_fast(0, 118, 128, 74, COL_BLUE);
    draw_text(2, 120, "SETOR", COL_GREEN, 1);
    draw_num(26, 120, cursor_sector + 1, 2, COL_GREEN);
    if (sector_base[cursor_sector])
        draw_text(42, 120, "BASE", COL_GREEN, 1);
    if (sector_enemy[cursor_sector]) {
        draw_text(70, 120, "INIM", COL_RED, 1);
        draw_num(90, 120, sector_enemy[cursor_sector], 2, COL_RED);
    }
    if (cursor_sector == player_sector)
        draw_text(2, 129, "VOCE ESTA AQUI - FOGO VOLTA",
                  COL_YELLOW, 1);
    else {
        draw_text(2, 129, "WARP CUSTA", COL_YELLOW, 1);
        draw_num(48, 129, cost, 3, COL_YELLOW);
        draw_text(64, 129, "DE ENERGIA", COL_YELLOW, 1);
    }
    draw_text(2, 140, "ENERGIA", COL_YELLOW, 1);
    draw_num(34, 140, energy, 4, COL_YELLOW);
    draw_text(58, 140, "ESCUDO", COL_GREEN, 1);
    draw_num(86, 140, shields, 3, COL_GREEN);
    draw_text(2, 149, "BASES", COL_GREEN, 1);
    draw_num(26, 149, bases_left, 1, COL_GREEN);
    draw_text(40, 149, "INIMIGOS", COL_RED, 1);
    draw_num(76, 149, enemies_left, 2, COL_RED);
    draw_text(2, 162, "FOGO WARP - H VOLTA", COL_GREEN, 1);
    if (msg_timer > 0)
        draw_text_c(180, "ENERGIA INSUFICIENTE!", COL_RED, 1);
}

static void map_screen_init(void)
{
    int s;
    fill_bg();
    draw_text_c(6, "MAPA GALATICO", COL_YELLOW, 2);
    for (s = 0; s < NSECT; s++)
        draw_map_cell(s);
    draw_map_info();
    map_dirty = 0;
    info_dirty = 0;
    hud_dirty = 0;
}

/* ---------------- logica da missao ---------------- */
static void end_mission(int result, int reason)
{
    int accuracy, time_bonus;
    mission_result = result;
    lose_reason = reason;
    phase = 3;
    accuracy = shots_fired ? kills * 100 / shots_fired : 0;
    time_bonus = 600 - mission_steps / 30;
    if (time_bonus < 0) time_bonus = 0;
    if (result == 1)
        score += bases_left * 500 + energy / 2 + accuracy * 5 +
                 time_bonus + difficulty * 250;
    else
        score += kills * 50;
    if (score > hi_score)
        hi_score = score;
    mirror_score();
    sfx_start(result == 1 ? 7 : 8);
}

static void spend_energy(int amount)
{
    energy -= amount;
    hud_dirty = 1;
    map_dirty = 1;
    if (energy <= 0) {
        energy = 0;
        if (phase != 3)
            end_mission(2, 1);
    }
}

/* esquadras avancam um setor rumo a base mais proxima;
 * a do setor do jogador fica e luta. Chegar a base sem o
 * jogador presente destroi a base. */
static void advance_squadrons(void)
{
    int s, b, best, bestd, nx, ny, dest;
    unsigned char next[NSECT];
    int alert = 0;
    for (s = 0; s < NSECT; s++)
        next[s] = 0;
    for (s = 0; s < NSECT; s++) {
        if (!sector_enemy[s]) continue;
        if (s == player_sector) {
            next[s] += sector_enemy[s];
            continue;
        }
        best = -1;
        bestd = 99;
        for (b = 0; b < 3; b++) {
            static const unsigned char base_at[3] = { 7, 10, 16 };
            int bs = base_at[b];
            if (sector_base[bs] && sector_dist(s, bs) < bestd) {
                bestd = sector_dist(s, bs);
                best = bs;
            }
        }
        if (best < 0) {
            next[s] += sector_enemy[s];
            continue;
        }
        nx = s % MAP_COLS;
        ny = s / MAP_COLS;
        if ((best % MAP_COLS) > nx) nx++;
        else if ((best % MAP_COLS) < nx) nx--;
        else if ((best / MAP_COLS) > ny) ny++;
        else if ((best / MAP_COLS) < ny) ny--;
        dest = ny * MAP_COLS + nx;
        next[dest] += sector_enemy[s];
        if (sector_dist(dest, best) <= 1)
            alert = 1;
    }
    for (s = 0; s < NSECT; s++) {
        sector_enemy[s] = next[s];
        if (sector_base[s] && sector_enemy[s] &&
            s != player_sector) {
            sector_base[s] = 0;
            bases_left--;
            alert = 2;
        }
    }
    sector_enemies = sector_enemy[player_sector];
    hud_dirty = 1;
    map_dirty = 1;
    if (alert)
        sfx_start(6);
    if (bases_left <= 0 && phase != 3)
        end_mission(2, 2);
}

static void dock_at_base(void)
{
    energy = energy_max;
    shields = 100;
    shield_on = 0;
    phase = 2;
    dock_timer = 150;
    sfx_start(5);
    fill_bg();
    init_stars();
    {
        int i;
        for (i = 0; i < NSTARS; i++)
            plot(star_x[i], star_y[i], (unsigned char)star_c[i]);
    }
    draw_base_icon(64, 62, 26);
    draw_text_c(104, "ACOPLADO NA BASE", COL_GREEN, 2);
    draw_text_c(126, "ENERGIA/ESCUDOS OK", COL_YELLOW, 1);
    draw_text_c(144, "FOGO: MAPA", COL_GREEN, 1);
}

static void do_warp(void)
{
    int cost = warp_cost(player_sector, cursor_sector);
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
    player_sector = cursor_sector;
    spend_energy(cost);
    if (phase == 3) return;
    sfx_start(4);
    if (sector_base[player_sector] && !sector_enemy[player_sector])
        dock_at_base();
    else
        enter_sector();
}

static void player_hit(void)
{
    sfx_start(3);
    if (shield_on && shields > 0) {
        shields -= 14;
        if (shields <= 0) {
            shields = 0;
            shield_on = 0;
        }
        spend_energy(8);
    } else {
        shields -= 5;
        if (shields < 0) shields = 0;
        spend_energy(30);
    }
    hud_dirty = 1;
}

static void enemy_killed(struct enemy *e)
{
    e->active = 0;
    kills++;
    enemies_left--;
    sector_enemies--;
    sector_enemy[player_sector] = (unsigned char)sector_enemies;
    score += 100 * difficulty;
    mirror_score();
    hud_dirty = 1;
    sfx_start(2);
    if (enemies_left <= 0) {
        end_mission(1, 0);
        return;
    }
    /* reposicao da esquadra: proxima nave entra em cena */
    if (sector_enemies > 0) {
        int i, on_screen = 0;
        for (i = 0; i < MAXEN; i++)
            if (enemies[i].active) on_screen++;
        if (on_screen < MAXEN && on_screen < sector_enemies)
            spawn_enemy_ship(e);
    }
    if (sector_enemies == 0)
        clear_timer = 70;
}

static void fire_phasers(void)
{
    int i;
    shots_fired++;
    tracer_timer = 5;
    tracer_x = cross_x;
    tracer_y = cross_y;
    sfx_start(1);
    spend_energy(4);
    if (phase == 3) return;
    for (i = 0; i < MAXEN; i++) {
        struct enemy *e = &enemies[i];
        if (e->active &&
            iabs(cross_x - e->x) <= e->size + 3 &&
            iabs(cross_y - e->y) <= e->size / 2 + 5) {
            if (--e->hp <= 0)
                enemy_killed(e);
            else
                sfx_start(3);
            return;
        }
    }
}

static int map_repeat;
static void step_map(int input, int pressed)
{
    int old = cursor_sector;
    int col = cursor_sector % MAP_COLS;
    int row = cursor_sector / MAP_COLS;
    int dir = input & (MOVE_LEFT | MOVE_RIGHT | MOVE_UP | MOVE_DOWN);
    if (dir) {
        if ((pressed & dir) || ++map_repeat >= 9) {
            map_repeat = 0;
            if ((dir & MOVE_LEFT) && col > 0) col--;
            if ((dir & MOVE_RIGHT) && col < MAP_COLS - 1) col++;
            if ((dir & MOVE_UP) && row > 0) row--;
            if ((dir & MOVE_DOWN) && row < MAP_ROWS - 1) row++;
            cursor_sector = row * MAP_COLS + col;
        }
    } else {
        map_repeat = 8;
    }
    if (cursor_sector != old) {
        draw_map_cell(old);
        draw_map_cell(cursor_sector);
        info_dirty = 1;
    }
    if (pressed & MOVE_FIRE)
        do_warp();
    else if (pressed & MOVE_MAP)
        enter_sector();
}

static void step_combat(int input, int pressed)
{
    int i;
    /* combos do joystick (e equivalentes no teclado):
     * baixo+fogo abre o mapa, cima+fogo alterna escudos */
    if ((input & MOVE_DOWN) && (pressed & MOVE_FIRE)) {
        phase = 0;
        cursor_sector = player_sector;
        map_screen_init();
        return;
    }
    if (pressed & MOVE_MAP) {
        phase = 0;
        cursor_sector = player_sector;
        map_screen_init();
        return;
    }
    if ((pressed & MOVE_SHIELD) ||
        ((input & MOVE_UP) && (pressed & MOVE_FIRE))) {
        if (shields > 0) {
            shield_on = !shield_on;
            sfx_start(9);
            hud_dirty = 1;
        }
        if (input & MOVE_UP)
            pressed &= ~MOVE_FIRE;
    }
    /* mira */
    if (input & MOVE_LEFT) cross_x -= 2;
    if (input & MOVE_RIGHT) cross_x += 2;
    if (input & MOVE_UP) cross_y -= 2;
    if (input & MOVE_DOWN) cross_y += 2;
    if (cross_x < 8) cross_x = 8;
    if (cross_x > 119) cross_x = 119;
    if (cross_y < 8) cross_y = 8;
    if (cross_y > VIEW_H - 10) cross_y = VIEW_H - 10;
    if (fire_cool > 0) fire_cool--;
    if ((pressed & MOVE_FIRE) && fire_cool == 0) {
        fire_cool = 9;
        fire_phasers();
        if (phase == 3) return;
    }
    /* escudo ligado drena energia */
    if (shield_on && ++shield_drain >= 15) {
        shield_drain = 0;
        spend_energy(1);
        if (phase == 3) return;
    }
    /* naves inimigas */
    for (i = 0; i < MAXEN; i++) {
        struct enemy *e = &enemies[i];
        if (!e->active) continue;
        if ((mission_steps & 1) == 0) {
            e->x += e->vx;
            if (e->x < 16 || e->x > 111) e->vx = -e->vx;
            if ((mission_steps & 3) == 0) {
                e->y += e->vy;
                if (e->y < 24 || e->y > 118) e->vy = -e->vy;
            }
        }
        if (mission_steps % 6 == 0) {
            e->size += e->grow;
            if (e->size >= 17) e->grow = -1;
            if (e->size <= 4) e->grow = 1;
        }
        if (--e->fire_timer <= 0) {
            e->fire_timer = diff_fire[difficulty - 1] +
                            (rnd() % 70);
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
    /* tiro inimigo: acerta se a mira nao sair do ponto */
    if (bolt.active && --bolt.timer <= 0) {
        bolt.active = 0;
        if (iabs(cross_x - bolt.x) <= 10 &&
            iabs(cross_y - bolt.y) <= 10)
            player_hit();
    }
    if (sector_enemies == 0 && clear_timer > 0 &&
        --clear_timer == 0 && phase == 1) {
        if (sector_base[player_sector])
            dock_at_base();
        else {
            phase = 0;
            cursor_sector = player_sector;
            map_screen_init();
        }
    }
}

static void step_game(int input)
{
    int pressed = input & ~prev_input;
    prev_input = input;
    if (phase == 3) return;
    mission_steps++;
    if (msg_timer > 0 && --msg_timer == 0 && phase == 0)
        map_dirty = 1;
    if (--advance_timer <= 0) {
        advance_timer = advance_period;
        advance_squadrons();
        if (phase == 3) return;
        if (phase == 0) map_screen_init();
        if (phase == 1) hud_dirty = 1;
    }
    if (phase == 0)
        step_map(input, pressed);
    else if (phase == 1)
        step_combat(input, pressed);
    else if (phase == 2) {
        if ((pressed & MOVE_FIRE) || --dock_timer <= 0) {
            phase = 0;
            cursor_sector = player_sector;
            map_screen_init();
        }
    }
}

/* ---------------- desenho incremental do combate ---------------- */
static int prev_cross_x, prev_cross_y, prev_tracer;
static void draw_tracer(unsigned char c)
{
    draw_line(6, VIEW_H - 2, tracer_x, tracer_y, c);
    draw_line(121, VIEW_H - 2, tracer_x, tracer_y, c);
}
static void render_combat(void)
{
    int i, dx, dy;
    /* estrelas derivam contra a mira (sensacao de giro) */
    dx = (64 - cross_x) / 16;
    dy = (70 - cross_y) / 16;
    for (i = 0; i < NSTARS; i++) {
        int nx = star_x[i] + dx;
        int ny = star_y[i] + dy;
        if (nx < 1) nx = 1;
        if (nx > 126) nx = 126;
        if (ny < 1) ny = 1;
        if (ny > VIEW_H - 2) ny = VIEW_H - 2;
        if (nx != star_px[i] || ny != star_py[i]) {
            plot(star_px[i], star_py[i], COL_BLUE);
            star_px[i] = nx;
            star_py[i] = ny;
        }
    }
    /* apaga caixas anteriores das naves e do tiro inimigo */
    for (i = 0; i < MAXEN; i++) {
        struct enemy *e = &enemies[i];
        if (e->psize > 0)
            repaint_box(e->px - e->psize - 1,
                        e->py - e->psize / 2 - 1,
                        e->psize * 2 + 3, e->psize + 3);
        e->psize = 0;
    }
    if (bolt.psize > 0) {
        repaint_box(bolt.x - bolt.psize - 1, bolt.y - bolt.psize - 1,
                    bolt.psize * 2 + 3, bolt.psize * 2 + 3);
        bolt.psize = 0;
    }
    if (prev_tracer > 0) {
        draw_tracer(COL_BLUE);
        prev_tracer = 0;
    }
    repaint_box(prev_cross_x - 7, prev_cross_y - 7, 15, 15);
    if (sector_base[player_sector])
        draw_base_icon(24, 30, 9);
    for (i = 0; i < NSTARS; i++)
        plot(star_px[i], star_py[i], (unsigned char)star_c[i]);
    /* desenha o estado novo */
    for (i = 0; i < MAXEN; i++) {
        struct enemy *e = &enemies[i];
        if (!e->active) continue;
        draw_enemy_ship(e->x, e->y, e->size);
        e->px = e->x;
        e->py = e->y;
        e->psize = e->size;
    }
    enemy0_x = enemies[0].active ? enemies[0].x : -1;
    enemy0_y = enemies[0].active ? enemies[0].y : -1;
    enemy0_size = enemies[0].active ? enemies[0].size : 0;
    if (bolt.active) {
        int s = 2 + (26 - bolt.timer) / 4;
        draw_line(bolt.x - s, bolt.y - s, bolt.x + s, bolt.y + s,
                  COL_RED);
        draw_line(bolt.x - s, bolt.y + s, bolt.x + s, bolt.y - s,
                  COL_RED);
        bolt.psize = s;
    }
    if (tracer_timer > 0) {
        tracer_timer--;
        draw_tracer(COL_YELLOW);
        prev_tracer = 1;
    }
    draw_crosshair(cross_x, cross_y,
                   shield_on ? COL_GREEN : COL_YELLOW);
    prev_cross_x = cross_x;
    prev_cross_y = cross_y;
    if (hud_dirty) draw_combat_hud(0);
    frames_rendered++;
}

static void play_mission(void)
{
    unsigned int last_ticks = ticks;
    setup_mission();
    prev_input = 0xFFFF;
    fire_cool = 0;
    shield_drain = 0;
    map_repeat = 8;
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
static void draw_difficulty_line(void)
{
    rect_fast(0, 96, 128, 16, COL_BLUE);
    draw_text_c(98, "DIFICULDADE", COL_GREEN, 1);
    /* setas simples no lugar de < > da fonte */
    plot(8, 100, COL_GREEN);
    plot(119, 100, COL_GREEN);
    draw_text_c(106, diff_names[difficulty - 1], COL_YELLOW, 1);
}

static void title_screen(void)
{
    int input, prev = 0xFFFF, frame = 0;
    fill_bg();
    init_stars();
    {
        int i;
        for (i = 0; i < NSTARS; i++) {
            star_y[i] = rnd() % 90;
            plot(star_x[i], star_y[i], (unsigned char)star_c[i]);
        }
    }
    draw_text_c(14, "STARMASTER", COL_YELLOW, 3);
    draw_text_c(36, "MC-1000", COL_GREEN, 2);
    draw_enemy_ship(34, 66, 11);
    draw_base_icon(94, 64, 12);
    draw_crosshair(64, 66, COL_YELLOW);
    draw_difficulty_line();
    draw_text_c(124, "H MAPA - B ESCUDOS", COL_GREEN, 1);
    draw_text_c(136, "DEFENDA AS 3 BASES!", COL_RED, 1);
    if (hi_score > 0) {
        draw_text(38, 162, "RECORDE", COL_YELLOW, 1);
        draw_num(66, 162, hi_score, 5, COL_YELLOW);
    }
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
        frame++;
        sfx_tick(1);
        if ((frame & 15) == 0) {
            rect_fast(14, 176, 100, 7, COL_BLUE);
            if ((frame >> 4) & 1)
                draw_text_c(176, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static const char *rank_name(void)
{
    int base = score - difficulty * 250;
    if (mission_result != 1) return "CADETE";
    if (base >= 3200) return "STARMASTER";
    if (base >= 2600) return "ALMIRANTE";
    if (base >= 2000) return "CAPITAO";
    if (base >= 1400) return "PILOTO";
    return "CADETE";
}

static void stat_line(int y, const char *label, int value, int digits)
{
    draw_text(20, y, label, COL_GREEN, 1);
    draw_num(76, y, value, digits, COL_YELLOW);
}

static void evaluation_screen(void)
{
    int i, prev = 0xFFFF, frame = 0;
    for (i = 0; i < 50; i++) {
        frame_wait();
        sfx_tick(1);
    }
    ay_init();
    fill_bg();
    if (mission_result == 1) {
        draw_text_c(14, "MISSAO CUMPRIDA!", COL_GREEN, 2);
        draw_base_icon(64, 52, 14);
    } else {
        draw_text_c(14, "MISSAO FALHOU", COL_RED, 2);
        draw_text_c(32, lose_reason == 2 ? "BASES DESTRUIDAS" :
                    "SEM ENERGIA", COL_RED, 1);
        draw_enemy_ship(64, 56, 12);
    }
    stat_line(80, "ABATES", kills, 3);
    stat_line(89, "TIROS", shots_fired, 3);
    stat_line(98, "PRECISAO/100",
              shots_fired ? kills * 100 / shots_fired : 0, 3);
    stat_line(107, "BASES SALVAS", bases_left, 1);
    stat_line(116, "TEMPO SEG", mission_steps / 30, 4);
    stat_line(125, "ENERGIA", energy, 4);
    stat_line(134, "PONTOS", score, 5);
    draw_text_c(148, "AVALIACAO", COL_GREEN, 1);
    draw_text_c(157, rank_name(), COL_YELLOW, 2);
    for (;;) {
        int input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        if ((++frame & 15) == 0) {
            rect_fast(24, 182, 80, 7, COL_BLUE);
            if ((frame >> 4) & 1)
                draw_text_c(182, "FOGO VOLTA", COL_YELLOW, 1);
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

static void gaming_mode_init(void)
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
    difficulty = 1;
    phase = 0;
    rng_state = 0x57A2;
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

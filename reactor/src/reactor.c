/*
 * REACTOR MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do Reactor (Atari 2600, Parker
 * Bros., conjunto MC 1000 Software, pedido de Marcelo Coelho
 * Silva em 2026-12-18): nave com inercia dentro da camara
 * circular do reator, que vai encolhendo enquanto o nucleo
 * central cresce. Nao ha tiro: a nave EMPURRA as particulas
 * inimigas contra as paredes para destrui-las (so o impacto
 * rapido destroi; contato lento rebate), sem tocar nas
 * paredes nem no nucleo (ambos matam). O botao solta uma isca
 * (decoy, estoque limitado por fase) que atrai as particulas;
 * particula que atinge uma das quatro hastes de controle
 * resfria o nucleo (ele encolhe, a camara volta a abrir) e da
 * pontos. Limpar as particulas avanca a fase, com nucleo maior,
 * mais particulas e encolhimento mais rapido. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos e
 * sons sao originais. Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * (Freeway/H.E.R.O./Solar Fox/Asteroids MC-1000):
 *  - Modo de jogo: fita principal -subtype=gaming (TLOAD, origem
 *    0x0100, entrada 0x0200), pagina 0x0100-0x01FF reinicializada,
 *    placar espelhado em MC_SCOREA/MC_SCOREB, IRQ da ROM nao
 *    encadeada, IRQ propria de 368 Hz so contando ticks,
 *    temporizacao compensada por dt (passos de ~1/30 s).
 *  - Matriz do teclado/joystick lida direto pelo AY-3-8910,
 *    reg7 reescrito a cada varredura. Quem comeca escolhe o
 *    modo (M/espaco = teclado, fogo = joystick), pois Q e o
 *    mesmo ponto eletrico do "baixo" do joystick 1.
 *  - Desenho incremental: so nave, particulas e isca que mudaram
 *    de pixel sao apagados/redesenhados; parede/nucleo/hastes so
 *    sao redesenhados quando o raio muda (ou reparados de tempos
 *    em tempos se um objeto os riscou ao passar).
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, VRAM em 0x8000,
 * porta 0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho).
 * Escolhido porque a cena pede leitura por cor: fundo azul,
 * parede e nave verdes, nucleo e isca vermelhos, particulas e
 * hastes amarelas - ameaca, alvo e ferramenta se distinguem de
 * relance. A arena circular cabe nos 128 px de largura (a
 * fisica e circular; na tela ela e uma elipse de 112x148 px,
 * que no pixel largo do CG6 le como circulo). Em RG6/HGR
 * (256x192, 2 cores) o anel seria mais fino, mas nucleo,
 * particulas, hastes e isca virariam o mesmo branco.
 *
 * Fisica em "unidades do reator" (circulo de raio wall_r),
 * posicoes em ponto fixo de 4 bits; tela: sx = 64 + x*15/16,
 * sy = 104 + y*5/4. Colisoes comparam quadrados so depois de
 * testar |dx|/|dy| (int de 16 bits sem overflow).
 *
 * Controles: direcoes aceleram a nave (inercia, sem giro);
 * fogo/M/espaco solta a isca. Teclado: O/P lados, Q cima,
 * A baixo. Joystick: direcoes + fogo.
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

#define CX 64
#define CY 104
#define MAXPART 10
#define WALL_MAX 58
#define WALL_MIN 36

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
/* fonte 3x5 original, indexada por caractere-32 (lookup direto) */
static const unsigned char font_rows[64][5] = {
    {0,0,0,0,0},
    {2,2,2,0,2},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,7,0,0},
    {0,0,0,0,0},
    {1,1,2,4,4},
    {7,5,5,5,7},
    {2,6,2,2,7},
    {7,1,7,4,7},
    {7,1,3,1,7},
    {5,5,7,1,1},
    {7,4,7,1,7},
    {7,4,7,5,7},
    {7,1,2,2,2},
    {7,5,7,5,7},
    {7,5,7,1,7},
    {0,2,0,2,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {2,5,7,5,5},
    {6,5,6,5,6},
    {3,4,4,4,3},
    {6,5,5,5,6},
    {7,4,6,4,7},
    {7,4,6,4,4},
    {3,4,5,5,3},
    {5,5,7,5,5},
    {7,2,2,2,7},
    {3,1,1,5,2},
    {5,5,6,5,5},
    {4,4,4,4,7},
    {5,7,7,5,5},
    {5,7,7,7,5},
    {2,5,5,5,2},
    {6,5,6,4,4},
    {2,5,5,6,3},
    {6,5,6,5,5},
    {3,4,2,1,6},
    {7,2,2,2,2},
    {5,5,5,5,7},
    {5,5,5,5,2},
    {5,5,7,7,5},
    {5,5,2,5,5},
    {5,5,2,2,2},
    {7,1,2,4,7},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
};

static void draw_text(int x, int y, const char *s, unsigned char c, int scale)
{
    int r, col;
    const unsigned char *g;
    for (; *s; s++) {
        g = font_rows[(*s - 32) & 63];
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++)
                if (g[r] & (4 >> col)) {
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



/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: morte.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: destruicoes/morte.
 * Mixer 0x5C: IOA saida, IOB entrada, tom A ligado, ruido so
 * no C; a varredura da matriz reescreve o mesmo reg7. */
static int sfx_frames;
static int sfx_kind; /*1 empurrao 2 parede 3 haste 4 morte
                        5 isca 6 fase/vida extra*/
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

static void sfx_start(int kind)
{
    static const int total[7] = { 0, 6, 14, 20, 42, 12, 48 };
    int k = kind;
    sfx_kind = k;
    sfx_frames = total[k];
}

static void sfx_tick(int dt)
{
    static const int base[7]  = { 0, 500, 260, 700, 130, 900, 340 };
    static const int slope[7] = { 0, -40, 18, -28, 15, -55, -5 };
    static const int total[7] = { 0, 6, 14, 20, 42, 12, 48 };
    int k;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    k = sfx_kind;
    ay_tone(0, base[k] + slope[k] * (total[k] - sfx_frames), 11);
    if (k == 2 || k == 4)
        ay_noise(10, 11);
    else
        ay_noise(10, 0);
}

/* ---------------- estado exposto (smoke le pelo .map) -------- */
unsigned int score;
int lives, phase, particles_left, decoys_left, decoy_active;
int rods_hit, kills, deaths, game_state; /*0 titulo 1 jogo 2 fim*/
int ship_x, ship_y, ship_vx, ship_vy;    /* ponto fixo 1/16 */
int wall_r, core_r;                      /* unidades do reator */
int part_x[MAXPART], part_y[MAXPART];
int part_vx[MAXPART], part_vy[MAXPART];
unsigned char part_on[MAXPART];
int dbg_part_x, dbg_part_y;

static unsigned int hi_score, next_extra;
static int frame_no, hud_dirty, repair_needed;
static unsigned int rng_state;
static int ship_sx, ship_sy, ship_drawn;
static int part_sx[MAXPART], part_sy[MAXPART];
static unsigned char part_drawn[MAXPART];
static int bump_cool[MAXPART];
static int decoy_x, decoy_y, decoy_timer, decoy_sx, decoy_sy;
static int decoy_drawn;
static int shrink_timer, shrink_count, phase_timer;

static const signed char dir_x[32] = {
    16,16,15,13,11,9,6,3,0,-3,-6,-9,-11,-13,-15,-16,
    -16,-16,-15,-13,-11,-9,-6,-3,0,3,6,9,11,13,15,16
};
static const signed char dir_y[32] = {
    0,3,6,9,11,13,15,16,16,16,15,13,11,9,6,3,
    0,-3,-6,-9,-11,-13,-15,-16,-16,-16,-15,-13,-11,-9,-6,-3
};

static int iabs(int v) { return v < 0 ? -v : v; }

static unsigned int rnd(void)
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
    if (score > 60000U)
        score = 60000U;
    hud_dirty = 1;
    if (score >= next_extra) {
        next_extra += 10000U;
        if (lives < 6) {
            lives++;
            sfx_start(6);
        }
    }
    mirror_score();
}

/* unidades do reator (ponto fixo) -> pixel CG6 */
static int to_sx(int x) { return CX + (((x << 4) - x) >> 8); }
static int to_sy(int y) { return CY + ((y * 5) >> 6); }

/* quadrados 0..95: dist2 sem multiplicacao 16x16 do sccz80,
 * que dominava o custo do passo de simulacao */
static const unsigned int sq_tab[96] = {
    0,1,4,9,16,25,36,49,64,81,100,121,
    144,169,196,225,256,289,324,361,400,441,484,529,
    576,625,676,729,784,841,900,961,1024,1089,1156,1225,
    1296,1369,1444,1521,1600,1681,1764,1849,1936,2025,2116,2209,
    2304,2401,2500,2601,2704,2809,2916,3025,3136,3249,3364,3481,
    3600,3721,3844,3969,4096,4225,4356,4489,4624,4761,4900,5041,
    5184,5329,5476,5625,5776,5929,6084,6241,6400,6561,6724,6889,
    7056,7225,7396,7569,7744,7921,8100,8281,8464,8649,8836,9025
};

/* distancia ao quadrado em unidades, com guarda anti-overflow */
static int dist2_units(int ax, int ay, int bx, int by)
{
    int dx = (ax >> 4) - (bx >> 4);
    int dy = (ay >> 4) - (by >> 4);
    if (dx > 90 || dx < -90 || dy > 90 || dy < -90)
        return 30000;
    return (int)(sq_tab[iabs(dx)] + sq_tab[iabs(dy)]);
}

static int isqrt(int v)
{
    int r = 0, bit = 1 << 12;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* ---------------- desenho da camara ---------------- */

const signed char ring_cos[128] = {
    64,64,64,63,63,62,61,60,59,58,56,55,53,51,49,47,
    45,43,41,38,36,33,30,27,24,22,19,16,12,9,6,3,
    0,-3,-6,-9,-12,-16,-19,-22,-24,-27,-30,-33,-36,-38,-41,-43,
    -45,-47,-49,-51,-53,-55,-56,-58,-59,-60,-61,-62,-63,-63,-64,-64,
    -64,-64,-64,-63,-63,-62,-61,-60,-59,-58,-56,-55,-53,-51,-49,-47,
    -45,-43,-41,-38,-36,-33,-30,-27,-24,-22,-19,-16,-12,-9,-6,-3,
    0,3,6,9,12,16,19,22,24,27,30,33,36,38,41,43,
    45,47,49,51,53,55,56,58,59,60,61,62,63,63,64,64
};
const signed char ring_sin[128] = {
    0,3,6,9,12,16,19,22,24,27,30,33,36,38,41,43,
    45,47,49,51,53,55,56,58,59,60,61,62,63,63,64,64,
    64,64,64,63,63,62,61,60,59,58,56,55,53,51,49,47,
    45,43,41,38,36,33,30,27,24,22,19,16,12,9,6,3,
    0,-3,-6,-9,-12,-16,-19,-22,-24,-27,-30,-33,-36,-38,-41,-43,
    -45,-47,-49,-51,-53,-55,-56,-58,-59,-60,-61,-62,-63,-63,-64,-64,
    -64,-64,-64,-63,-63,-62,-61,-60,-59,-58,-56,-55,-53,-51,-49,-47,
    -45,-43,-41,-38,-36,-33,-30,-27,-24,-22,-19,-16,-12,-9,-6,-3
};

/* anel da parede: circulo na fisica, elipse na tela. 128
 * pontos com blocos 3x2, em assembly: a versao em C fazia
 * 768 multiplicacoes 16x16 do sccz80 por redesenho (~0,4 s). */
static void draw_ring(int cy, int r, unsigned char c);
#asm
_draw_ring:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    ld (rg_c),a
    ld a,(ix+6)         ; r
    ld (rg_r),a
    ld a,(ix+8)         ; cy
    ld (rg_cy),a
    pop ix
    ld hl,_ring_cos
    ld (rg_cos),hl
    ld hl,_ring_sin
    ld (rg_sin),hl
    ld a,128
    ld (rg_n),a
rg_loop:
    ld hl,(rg_cos)
    ld a,(hl)
    inc hl
    ld (rg_cos),hl
    call rg_scale       ; HL = (cos*r)>>4  (x em unidades x4)
    ; sx = 64 + ((HL*15)>>6)
    push hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    pop de
    or a
    sbc hl,de           ; HL = tx*15
    sra h
    rr l
    sra h
    rr l
    sra h
    rr l
    sra h
    rr l
    sra h
    rr l
    sra h
    rr l               ; >>6
    ld a,l
    add a,64
    dec a
    ld (rg_sx),a
    ld hl,(rg_sin)
    ld a,(hl)
    inc hl
    ld (rg_sin),hl
    call rg_scale       ; HL = (sin*r)>>4
    push hl
    add hl,hl
    add hl,hl
    pop de
    add hl,de           ; HL = ty*5
    sra h
    rr l
    sra h
    rr l
    sra h
    rr l
    sra h
    rr l               ; >>4
    ld a,(rg_cy)
    add a,l
    dec a
    ld (rg_sy),a
    ; bloco 3x2 em (rg_sx,rg_sy)
    call rg_plot
    ld a,(rg_sx)
    inc a
    ld (rg_sx),a
    call rg_plot
    ld a,(rg_sx)
    inc a
    ld (rg_sx),a
    call rg_plot
    ld a,(rg_sy)
    inc a
    ld (rg_sy),a
    call rg_plot
    ld a,(rg_sx)
    dec a
    ld (rg_sx),a
    call rg_plot
    ld a,(rg_sx)
    dec a
    ld (rg_sx),a
    call rg_plot
    ld a,(rg_n)
    dec a
    ld (rg_n),a
    jp nz,rg_loop
    ret
; A = valor com sinal (-64..64); devolve HL = (A*rg_r)>>4
rg_scale:
    ld b,0              ; sinal
    bit 7,a
    jr z,rg_pos
    neg
    ld b,1
rg_pos:
    ld e,a
    ld a,(rg_r)
    ld d,a
    ld hl,0
    ld c,8
rg_mul:
    add hl,hl
    sla e
    jr nc,rg_nomul
    ld a,l
    add a,d
    ld l,a
    jr nc,rg_nomul
    inc h
rg_nomul:
    dec c
    jr nz,rg_mul
    ld a,b
    or a
    jr z,rg_shift
    ld de,0
    ex de,hl
    or a
    sbc hl,de
rg_shift:
    sra h
    rr l
    sra h
    rr l
    sra h
    rr l
    sra h
    rr l
    ret
; plot CG6 em (rg_sx,rg_sy) cor rg_c, com recorte
rg_plot:
    ld a,(rg_sx)
    cp 128
    ret nc
    ld a,(rg_sy)
    cp 192
    ret nc
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(rg_sx)
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld a,(rg_sx)
    and 3
    add a,a
    ld b,a
    ld a,6
    sub b
    ld b,a
    ld a,3
    ld c,a
    ld a,(rg_c)
    inc b
rg_sh:
    dec b
    jr z,rg_done
    sla c
    sla a
    jr rg_sh
rg_done:
    ld b,a
    ld a,c
    cpl
    and (hl)
    or b
    ld (hl),a
    ret
rg_cos: dw 0
rg_sin: dw 0
rg_n: db 0
rg_r: db 0
rg_c: db 0
rg_cy: db 0
rg_sx: db 0
rg_sy: db 0
#endasm

static void draw_core_at(int cy, int r, unsigned char c)
{
    int dy;
    for (dy = -r; dy <= r; dy++) {
        int dx = isqrt(r * r - dy * dy);
        int sx = CX - dx + (dx >> 4);
        int w = dx + dx - (dx >> 3) + 1;
        int sy = cy + dy + (dy >> 2);
        rect_fast(sx, sy, w, 2, c);
    }
    if (c == COL_RED)
        rect_fast(CX - 2, cy - 2, 5, 5, COL_YELLOW);
}

static void rod_center(int i, int *x, int *y)
{
    int d = (wall_r - 5) * 16;
    *x = 0; *y = 0;
    if (i == 0) *y = -d;
    if (i == 1) *y = d;
    if (i == 2) *x = -d;
    if (i == 3) *x = d;
}

static void draw_rods(unsigned char c)
{
    int i, x, y, sx, sy;
    for (i = 0; i < 4; i++) {
        rod_center(i, &x, &y);
        sx = to_sx(x);
        sy = to_sy(y);
        if (i < 2)
            rect_fast(sx - 2, sy - 4, 5, 9, c);
        else
            rect_fast(sx - 3, sy - 2, 7, 5, c);
    }
}

static void draw_chamber(void)
{
    draw_ring(CY, wall_r, COL_GREEN);
    draw_ring(CY, wall_r - 2, COL_GREEN);
    draw_rods(COL_YELLOW);
    draw_core_at(CY, core_r, COL_RED);
}

static void erase_objects(void);   /* definido apos os sprites */

/* raio mudou: apaga objetos, anel/nucleo velhos, desenha os
 * novos; objetos sao redesenhados no dynamics seguinte */
static void chamber_resized(int old_wall, int old_core)
{
    erase_objects();
    draw_ring(CY, old_wall, COL_BLUE);
    draw_ring(CY, old_wall - 2, COL_BLUE);
    draw_core_at(CY, old_core, COL_BLUE);
    draw_chamber();
    repair_needed = 0;
}

static void draw_hud(void)
{
    rect_fast(0, 0, 128, 11, COL_BLUE);
    draw_text(1, 3, "PONTOS", COL_GREEN, 1);
    draw_num(26, 3, score, 6, COL_YELLOW);
    draw_text(54, 3, "FASE", COL_GREEN, 1);
    draw_num(72, 3, (unsigned int)phase, 2, COL_YELLOW);
    draw_text(84, 3, "ISCA", COL_GREEN, 1);
    draw_num(102, 3, (unsigned int)decoys_left, 1, COL_YELLOW);
    draw_text(110, 3, "V", COL_GREEN, 1);
    draw_num(115, 3, (unsigned int)lives, 1, COL_YELLOW);
    rect_fast(0, 11, 128, 1, COL_GREEN);
    hud_dirty = 0;
}

static const unsigned char ship_rows[7] = {
    0x08, 0x1C, 0x3E, 0x7F, 0x3E, 0x55, 0x41
};

static void draw_ship_sprite(int sx, int sy, unsigned char c)
{
    int r, col;
    if (c == COL_BLUE) {
        rect_fast(sx - 3, sy - 3, 7, 7, COL_BLUE);
        return;
    }
    for (r = 0; r < 7; r++)
        for (col = 0; col < 7; col++)
            if (ship_rows[r] & (0x40 >> col))
                plot(sx - 3 + col, sy - 3 + r, COL_GREEN);
    plot(sx, sy, COL_YELLOW);
}

static void draw_particle_sprite(int sx, int sy, unsigned char c)
{
    rect_fast(sx - 1, sy - 1, 3, 3, c);
    if (c == COL_YELLOW)
        plot(sx, sy, COL_RED);
}

static void draw_decoy_sprite(int sx, int sy, unsigned char c)
{
    if (c == COL_BLUE) {
        rect_fast(sx - 2, sy - 2, 5, 5, COL_BLUE);
        return;
    }
    rect_fast(sx - 2, sy, 5, 1, c);
    rect_fast(sx, sy - 2, 1, 5, c);
    plot(sx, sy, COL_YELLOW);
}

static void erase_objects(void)
{
    int i;
    if (ship_drawn == 1)
        draw_ship_sprite(ship_sx, ship_sy, COL_BLUE);
    ship_drawn = 0;
    for (i = 0; i < MAXPART; i++) {
        if (part_drawn[i] == 1)
            draw_particle_sprite(part_sx[i], part_sy[i], COL_BLUE);
        part_drawn[i] = 0;
    }
    if (decoy_drawn == 1)
        draw_decoy_sprite(decoy_sx, decoy_sy, COL_BLUE);
    decoy_drawn = 0;
}

/* desenho incremental: apaga/redesenha so quem mudou de pixel */
static void dynamics(void)
{
    int i, sx, sy;
    if (repair_needed && (frame_no & 15) == 0) {
        erase_objects();
        draw_chamber();
        repair_needed = 0;
    }
    if (decoy_active) {
        sx = to_sx(decoy_x);
        sy = to_sy(decoy_y);
        if (decoy_drawn == 0 || sx != decoy_sx || sy != decoy_sy ||
            (frame_no & 7) == 0) {
            if (decoy_drawn == 1)
                draw_decoy_sprite(decoy_sx, decoy_sy, COL_BLUE);
            decoy_sx = sx; decoy_sy = sy;
            draw_decoy_sprite(sx, sy,
                (frame_no & 8) ? COL_RED : COL_YELLOW);
            decoy_drawn = 1;
        }
    } else if (decoy_drawn) {
        if (decoy_drawn == 1)
            draw_decoy_sprite(decoy_sx, decoy_sy, COL_BLUE);
        decoy_drawn = 0;
        repair_needed = 1;
    }
    for (i = 0; i < MAXPART; i++) {
        if (part_on[i]) {
            sx = to_sx(part_x[i]);
            sy = to_sy(part_y[i]);
            if (part_drawn[i] == 0 || sx != part_sx[i] ||
                sy != part_sy[i]) {
                if (part_drawn[i] == 1)
                    draw_particle_sprite(part_sx[i], part_sy[i],
                                         COL_BLUE);
                part_sx[i] = sx; part_sy[i] = sy;
                draw_particle_sprite(sx, sy, COL_YELLOW);
                part_drawn[i] = 1;
                if (iabs((part_x[i] >> 4)) > wall_r - 10 ||
                    iabs((part_y[i] >> 4)) > wall_r - 10 ||
                    (iabs((part_x[i] >> 4)) < core_r + 6 &&
                     iabs((part_y[i] >> 4)) < core_r + 6))
                    repair_needed = 1;
            }
        } else if (part_drawn[i]) {
            if (part_drawn[i] == 1)
                draw_particle_sprite(part_sx[i], part_sy[i],
                                     COL_BLUE);
            part_drawn[i] = 0;
            repair_needed = 1;
        }
    }
    sx = to_sx(ship_x);
    sy = to_sy(ship_y);
    if (ship_drawn == 0 || sx != ship_sx || sy != ship_sy) {
        if (ship_drawn == 1)
            draw_ship_sprite(ship_sx, ship_sy, COL_BLUE);
        ship_sx = sx; ship_sy = sy;
        draw_ship_sprite(sx, sy, COL_GREEN);
        ship_drawn = 1;
        if (iabs((ship_x >> 4)) > wall_r - 10 ||
            iabs((ship_y >> 4)) > wall_r - 10 ||
            (iabs((ship_x >> 4)) < core_r + 8 &&
             iabs((ship_y >> 4)) < core_r + 8))
            repair_needed = 1;
    }
    if (hud_dirty)
        draw_hud();
}

/* ---------------- fase ---------------- */

static void setup_phase(void)
{
    int i, n;
    wall_r = WALL_MAX;
    core_r = 9 + phase;
    if (core_r > 18) core_r = 18;
    decoys_left = 3;
    decoy_active = 0;
    decoy_drawn = 0;
    ship_x = 0;
    ship_y = 34 * 16;
    ship_vx = 0;
    ship_vy = 0;
    ship_drawn = 0;
    shrink_count = 0;
    shrink_timer = 150 - phase * 10;
    if (shrink_timer < 70) shrink_timer = 70;
    n = 3 + phase;
    if (n > MAXPART) n = MAXPART;
    particles_left = 0;
    for (i = 0; i < MAXPART; i++) {
        part_on[i] = 0;
        part_drawn[i] = 0;
        bump_cool[i] = 0;
        if (i < n) {
            int ang = (i * 32 / n + (rnd() & 3)) & 31;
            int dist = 30 + (rnd() & 15);
            int tang = (ang + 8) & 31;
            int speed = 10 + phase + (rnd() & 3);
            if (speed > 20) speed = 20;
            part_x[i] = dir_x[ang] * dist;
            part_y[i] = dir_y[ang] * dist;
            /* nao nascer em cima da nave */
            if (dist2_units(part_x[i], part_y[i],
                            ship_x, ship_y) < 225)
                part_y[i] = -part_y[i];
            part_vx[i] = (dir_x[tang] * speed) >> 4;
            part_vy[i] = (dir_y[tang] * speed) >> 4;
            part_on[i] = 1;
            particles_left++;
        }
    }
    memset((void *)0x8000, 0xAA, 6144);   /* fundo azul */
    draw_chamber();
    hud_dirty = 1;
    dynamics();
}

static int ship_dead;   /* 1 parede 2 nucleo */

static void kill_particle(int i, int by_rod)
{
    part_on[i] = 0;
    particles_left--;
    kills++;
    if (by_rod) {
        int old_wall = wall_r, old_core = core_r;
        rods_hit++;
        add_score(250);
        core_r -= 3;
        if (core_r < 8) core_r = 8;
        wall_r += 2;
        if (wall_r > WALL_MAX) wall_r = WALL_MAX;
        shrink_timer = 150 - phase * 10;
        if (shrink_timer < 70) shrink_timer = 70;
        sfx_start(3);
        chamber_resized(old_wall, old_core);
    } else {
        add_score(100);
        sfx_start(2);
    }
    hud_dirty = 1;
}

/* ---------------- passo de simulacao (~1/30 s) ---------------- */

static void step_game(int input, int fire_edge)
{
    int i, j;
    /* nave: aceleracao nas direcoes, inercia com arrasto leve */
    if (input & MOVE_LEFT)  ship_vx -= 2;
    if (input & MOVE_RIGHT) ship_vx += 2;
    if (input & MOVE_UP)    ship_vy -= 2;
    if (input & MOVE_DOWN)  ship_vy += 2;
    ship_vx -= ship_vx >> 5;
    ship_vy -= ship_vy >> 5;
    if (ship_vx > 44) ship_vx = 44;
    if (ship_vx < -44) ship_vx = -44;
    if (ship_vy > 44) ship_vy = 44;
    if (ship_vy < -44) ship_vy = -44;
    ship_x += ship_vx;
    ship_y += ship_vy;

    /* isca */
    if (fire_edge && decoys_left > 0 && !decoy_active) {
        decoys_left--;
        decoy_active = 1;
        decoy_x = ship_x;
        decoy_y = ship_y;
        decoy_timer = 180;
        decoy_drawn = 0;
        hud_dirty = 1;
        sfx_start(5);
    }
    if (decoy_active && --decoy_timer <= 0)
        decoy_active = 0;

    /* camara encolhe; a cada dois encolhimentos o nucleo cresce */
    if (--shrink_timer <= 0) {
        int old_wall = wall_r, old_core = core_r;
        shrink_timer = 150 - phase * 10;
        if (shrink_timer < 70) shrink_timer = 70;
        if (wall_r > WALL_MIN)
            wall_r--;
        shrink_count++;
        if ((shrink_count & 1) == 0 && core_r < 26)
            core_r++;
        chamber_resized(old_wall, old_core);
    }

    /* particulas */
    for (i = 0; i < MAXPART; i++) {
        int d2;
        if (!part_on[i])
            continue;
        if (bump_cool[i] > 0)
            bump_cool[i]--;
        if (decoy_active) {
            int dx = (decoy_x >> 4) - (part_x[i] >> 4);
            int dy = (decoy_y >> 4) - (part_y[i] >> 4);
            if (dx > 4) part_vx[i] += 1;
            if (dx < -4) part_vx[i] -= 1;
            if (dy > 4) part_vy[i] += 1;
            if (dy < -4) part_vy[i] -= 1;
        }
        if (part_vx[i] > 40) part_vx[i] = 40;
        if (part_vx[i] < -40) part_vx[i] = -40;
        if (part_vy[i] > 40) part_vy[i] = 40;
        if (part_vy[i] < -40) part_vy[i] = -40;
        part_x[i] += part_vx[i];
        part_y[i] += part_vy[i];

        /* empurrao da nave (prefiltro por caixa antes do quadrado) */
        if (bump_cool[i] == 0 &&
            iabs((part_x[i] >> 4) - (ship_x >> 4)) <= 7 &&
            iabs((part_y[i] >> 4) - (ship_y >> 4)) <= 7 &&
            dist2_units(part_x[i], part_y[i], ship_x, ship_y) <= 49) {
            int dx = (part_x[i] >> 4) - (ship_x >> 4);
            int dy = (part_y[i] >> 4) - (ship_y >> 4);
            part_vx[i] = ship_vx + dx * 5;
            part_vy[i] = ship_vy + dy * 5;
            if (part_vx[i] > 48) part_vx[i] = 48;
            if (part_vx[i] < -48) part_vx[i] = -48;
            if (part_vy[i] > 48) part_vy[i] = 48;
            if (part_vy[i] < -48) part_vy[i] = -48;
            ship_vx -= ship_vx >> 2;
            ship_vy -= ship_vy >> 2;
            bump_cool[i] = 12;
            sfx_start(1);
        }

        /* rebote no nucleo (particula nao morre nele) */
        d2 = dist2_units(part_x[i], part_y[i], 0, 0);
        if (d2 < (int)sq_tab[core_r + 2]) {
            int dx = part_x[i] >> 4, dy = part_y[i] >> 4;
            if (iabs(dx) > iabs(dy)) {
                part_vx[i] = dx > 0 ? iabs(part_vx[i]) + 4
                                    : -iabs(part_vx[i]) - 4;
                part_x[i] += dx > 0 ? 16 : -16;
            } else {
                part_vy[i] = dy > 0 ? iabs(part_vy[i]) + 4
                                    : -iabs(part_vy[i]) - 4;
                part_y[i] += dy > 0 ? 16 : -16;
            }
        }

        /* hastes de controle: so impacto rapido resfria;
         * contato lento rebate como na parede */
        {
            int sp2 = (int)(sq_tab[iabs(part_vx[i])] +
                            sq_tab[iabs(part_vy[i])]);
            if (sp2 > 676 &&
                (iabs(part_x[i] >> 4) > wall_r - 12 ||
                 iabs(part_y[i] >> 4) > wall_r - 12))
                for (j = 0; j < 4 && part_on[i]; j++) {
                    int rx, ry;
                    rod_center(j, &rx, &ry);
                    if (iabs((part_x[i] >> 4) - (rx >> 4)) <= 5 &&
                        iabs((part_y[i] >> 4) - (ry >> 4)) <= 5 &&
                        dist2_units(part_x[i], part_y[i], rx, ry) <= 25)
                        kill_particle(i, 1);
                }
            if (!part_on[i])
                continue;

            /* parede: impacto rapido (empurrao/isca) destroi;
             * contato lento rebate, senao a particula se
             * destruiria sozinha derivando */
            d2 = dist2_units(part_x[i], part_y[i], 0, 0);
            if (d2 > (int)sq_tab[wall_r - 2]) {
                if (sp2 > 676) {
                    kill_particle(i, 0);
                } else if (iabs(part_x[i]) > iabs(part_y[i])) {
                    part_x[i] = part_x[i] > 0 ?
                        (wall_r - 4) * 16 : -(wall_r - 4) * 16;
                    part_y[i] -= part_y[i] >> 2;
                    part_vx[i] = -(part_vx[i] * 3) / 4;
                    if (part_vx[i] == 0)
                        part_vx[i] = part_x[i] > 0 ? -6 : 6;
                } else {
                    part_y[i] = part_y[i] > 0 ?
                        (wall_r - 4) * 16 : -(wall_r - 4) * 16;
                    part_x[i] -= part_x[i] >> 2;
                    part_vy[i] = -(part_vy[i] * 3) / 4;
                    if (part_vy[i] == 0)
                        part_vy[i] = part_y[i] > 0 ? -6 : 6;
                }
            }
        }
    }

    /* hastes sao seguras para a nave: empurram de volta */
    for (j = 0; j < 4; j++) {
        int rx, ry;
        rod_center(j, &rx, &ry);
        if (dist2_units(ship_x, ship_y, rx, ry) <= 25) {
            if (j == 0) { ship_y = ry + 6 * 16; ship_vy = iabs(ship_vy) >> 1; }
            if (j == 1) { ship_y = ry - 6 * 16; ship_vy = -(iabs(ship_vy) >> 1); }
            if (j == 2) { ship_x = rx + 6 * 16; ship_vx = iabs(ship_vx) >> 1; }
            if (j == 3) { ship_x = rx - 6 * 16; ship_vx = -(iabs(ship_vx) >> 1); }
        }
    }

    /* parede e nucleo matam a nave */
    ship_dead = 0;
    {
        int d2 = dist2_units(ship_x, ship_y, 0, 0);
        if (d2 > (int)sq_tab[wall_r - 3])
            ship_dead = 1;
        if (d2 < (int)sq_tab[core_r + 3])
            ship_dead = 2;
    }
}

/* ---------------- partida ---------------- */

static void death_pause(void)
{
    int i;
    sfx_start(4);
    for (i = 0; i < 45; i++) {
        rect_fast(ship_sx - 5, ship_sy - 5, 11, 11,
                  (i & 4) ? COL_RED : COL_YELLOW);
        frame_wait();
        frame_no++;
        sfx_tick(1);
    }
    sound_off();
}

static void play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks;
    score = 0;
    lives = 3;
    phase = 1;
    kills = 0;
    deaths = 0;
    rods_hit = 0;
    next_extra = 10000U;
    mirror_score();
    game_state = 1;
    setup_phase();
    last_ticks = ticks;
    for (;;) {
        int input, dt, s;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 6) dt = 6;
        input = read_input();
        for (s = 0; s < dt; s++) {
            step_game(input, s == 0 && (input & MOVE_FIRE) &&
                      !(prev_input & MOVE_FIRE));
            if (ship_dead || particles_left <= 0)
                break;
        }
        prev_input = input;
        frame_no++;
        dynamics();
        dbg_part_x = dbg_part_y = -999;
        {
            int i;
            for (i = 0; i < MAXPART; i++)
                if (part_on[i]) {
                    dbg_part_x = part_x[i] >> 4;
                    dbg_part_y = part_y[i] >> 4;
                    break;
                }
        }
        sfx_tick(dt);
        if (ship_dead) {
            deaths++;
            lives--;
            hud_dirty = 1;
            death_pause();
            if (lives <= 0)
                return;
            setup_phase();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        if (particles_left <= 0) {
            int i;
            add_score((unsigned int)(250 * phase));
            sfx_start(6);
            phase++;
            if (phase > 99) phase = 99;
            draw_text_c(96, "FASE LIMPA!", COL_YELLOW, 2);
            for (i = 0; i < 50; i++) {
                frame_wait();
                frame_no++;
                sfx_tick(1);
            }
            sound_off();
            setup_phase();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo ---------------- */

static void blink_wait(int y, const char *prompt)
{
    int input, prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(4, y, 120, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(y, prompt, COL_YELLOW, 1);
        }
    }
}

static void title_screen(void)
{
    int i;
    game_state = 0;
    memset((void *)0x8000, 0xAA, 6144);
    draw_text_c(6, "REACTOR", COL_YELLOW, 3);
    draw_text_c(24, "MC-1000", COL_GREEN, 2);
    wall_r = WALL_MAX;
    core_r = 12;
    draw_ring(98, 38, COL_GREEN);
    draw_ring(98, 36, COL_GREEN);
    draw_core_at(98, 12, COL_RED);
    for (i = 0; i < 6; i++) {
        int a = i * 5 + 2;
        int sx = CX + (dir_x[a] * 26 * 15) / 256;
        int sy = 98 + (dir_y[a] * 26 * 5) / 64;
        draw_particle_sprite(sx, sy, COL_YELLOW);
    }
    draw_ship_sprite(CX, 98 + 24, COL_GREEN);
    draw_text_c(150, "MARCELO COELHO SILVA", COL_GREEN, 1);
    draw_text_c(160, "EMPURRE PARTICULAS P/ PAREDES",
                COL_YELLOW, 1);
    draw_text_c(169, "FUJA DO NUCLEO - FOGO: ISCA",
                COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(40, 180, "RECORDE", COL_GREEN, 1);
        draw_num(70, 180, hi_score, 6, COL_YELLOW);
    }
    blink_wait(180 + (hi_score > 0 ? 9 : 0),
               "M TECLADO - FOGO JOYSTICK");
    control_joystick_mode = input_fire_joy && !input_fire_key;
    rng_state ^= (unsigned int)ticks;
    sound_off();
}

static void game_over_screen(void)
{
    int i;
    game_state = 2;
    sfx_start(4);
    for (i = 0; i < 40; i++) {
        frame_wait();
        frame_no++;
        sfx_tick(1);
    }
    sound_off();
    rect_fast(14, 56, 100, 72, COL_BLUE);
    rect_fast(14, 56, 100, 2, COL_GREEN);
    rect_fast(14, 126, 100, 2, COL_GREEN);
    rect_fast(14, 56, 2, 72, COL_GREEN);
    rect_fast(112, 56, 2, 72, COL_GREEN);
    draw_text_c(66, "FIM DE JOGO", COL_RED, 2);
    draw_text(34, 88, "PONTOS", COL_GREEN, 1);
    draw_num(62, 88, score, 6, COL_YELLOW);
    draw_text(34, 98, "RECORDE", COL_GREEN, 1);
    draw_num(66, 98, hi_score, 6, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(108, "NOVO RECORDE!", COL_YELLOW, 1);
    blink_wait(118, "FOGO VOLTA");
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
        page[i] = 0xFF;             /* musica/shape desligados */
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
    rng_state = 0xACE1U;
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

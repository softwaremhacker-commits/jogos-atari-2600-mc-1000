/*
 * SPACE SHUTTLE MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do Space Shuttle: A Journey
 * into Space (Atari 2600, catalogo Top 100 do conjunto MC 1000
 * Software): a missao completa do onibus espacial - sequencia
 * de lancamento com motor principal e auxiliares, subida com
 * perfil de inclinacao, separacoes, insercao orbital, abertura
 * das portas, encontro e captura do satelite com o braco,
 * queima de retorno, reentrada com angulo e calor e pouso na
 * pista com trem, freio e paraquedas. Nenhum codigo, grafico
 * ou som do cartucho original foi copiado; desenhos, numeros e
 * sons sao originais. Credito: Marcelo Coelho Silva.
 *
 * Motor no padrao dos portes publicados (Star Raiders/Solaris):
 * modo de jogo (gaming mode) com -subtype=gaming/TLOAD, pagina
 * 0x0100-0x01FF reinicializada, placar espelhado em
 * MC_SCOREA/MC_SCOREB, IRQ da ROM nao encadeada, IRQ propria
 * de 368 Hz so contando ticks, matriz lida direto pelo
 * AY-3-8910 (reg7 reescrito a cada varredura), temporizacao
 * por dt e desenho incremental (onibus/satelite apagam so a
 * caixa anterior repintando o fundo da cena; painel so quando
 * muda ou a cada 10 passos). Funcoes com __z88dk_callee para
 * caber nos 16 KB.
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, VRAM em 0x8000,
 * porta 0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho).
 * Escolhido porque a leitura da missao e por cor: ceu/espaco
 * azul, Terra e solo verdes, onibus e avisos amarelos, tanque,
 * calor, alarmes e limites vermelhos - no painel, combustivel,
 * energia, calor e casco usam verde/amarelo/vermelho. O RG6
 * (256x192, 2 cores) daria painel mais fino, mas calor, alarme
 * e estado dos sistemas virariam o mesmo branco justamente
 * onde a decisao acontece. Nao houve duvida real: a cena pede
 * cor, nao resolucao horizontal. Custo declarado: instrumentos
 * e onibus em grade de 128 px, sem o detalhe do RG6.
 *
 * Teclas de comando (como os interruptores do original): a
 * matriz decodifica letra = 0x40 + linha + 8*coluna (conferido
 * na varredura da ROM), logo E = Y5 col0, B = Y2 col0,
 * C = Y3 col0, H = Y0 col1, G = Y7 col0, R = Y2 col2,
 * F = Y6 col0, D = Y4 col0, O = Y7 col1, P = Y0 col2,
 * M = Y5 col1, espaco = Y4 col3.
 *  E motor principal   B auxiliares/separar  C portas do porao
 *  H braco/capturar    G trem de pouso       R motor OMS/retro
 *  F freio aerodinamico  D paraquedas        Y/1 acelerador -/+
 *  Q/A inclinacao      O/P rolagem ou RCS    M/espaco pulso RCS
 * Quem comeca escolhe o modo, pois Q e o mesmo ponto eletrico
 * do "baixo" do joystick 1: M/espaco = teclado, fogo =
 * joystick. No joystick os comandos sao combos contextuais
 * direcao+fogo (ver README) e as teclas E/B/C/H/G/R/F/D tambem
 * valem nesse modo.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16
#define CMD_MAIN   32
#define CMD_BOOST  64
#define CMD_DOORS  128
#define CMD_ARM    256
#define CMD_GEAR   512
#define CMD_OMS    1024
#define CMD_BRAKE  2048
#define CMD_CHUTE  4096
#define CMD_THR_UP 8192
#define CMD_THR_DN 16384

#define COL_GREEN  0
#define COL_YELLOW 1
#define COL_BLUE   2
#define COL_RED    3

#define VIEW_H   128            /* cena: y 0..127, painel abaixo */
#define NSTARS   14

/* fases da missao */
#define PH_PAD     0
#define PH_ASCENT  1
#define PH_ORBIT   2
#define PH_DEORBIT 3
#define PH_REENTRY 4
#define PH_LANDING 5
#define PH_END     6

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
static const unsigned int font_bits[59] = {
    0x0000,0x2482,0x0000,0x0000,0x0000,0x52A5,0x0000,0x0000,0x0000,0x0000,0x0000,0x0BA0,0x0000,0x01C0,0x0002,0x12A4,0x7B6F,0x2C97,0x73E7,0x72CF,0x5BC9,0x79CF,0x79EF,0x7292,0x7BEF,0x7BCF,0x0410,0x0000,0x0000,0x0E38,0x0000,0x0000,0x0000,0x2BED,0x6BAE,0x3923,0x6B6E,0x79A7,0x79A4,0x396B,0x5BED,0x7497,0x126A,0x5BAD,0x4927,0x5FED,0x5FFD,0x2B6A,0x6BA4,0x2B73,0x6BAD,0x388E,0x7492,0x5B6F,0x5B6A,0x5B7D,0x5495,0x5A92,0x72A7
};

static int draw_text(int x, int y, const char *s, unsigned char c) __z88dk_callee
{
    int r, col, bits;
    for (; *s; s++) {
        bits = (*s >= 32 && *s <= 90) ?
               font_bits[*s - 32] : 0;
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++) {
                if (bits & 0x4000)
                    plot(x + col, y + r, c);
                bits <<= 1;
            }
        x += 4;
    }
    return x;
}

static void draw_text_c(int y, const char *s, unsigned char c) __z88dk_callee
{
    int n = 0;
    while (s[n]) n++;
    draw_text((128 - (n * 4 - 1)) >> 1, y, s, c);
}

static void draw_num(int x, int y, int value, int digits,
                     unsigned char c) __z88dk_callee
{
    static const int pow10[5] =
        { 10000, 1000, 100, 10, 1 };   /* int de 16 bits */
    char buf[8];
    int i, d;
    if (value < 0) value = 0;
    for (i = 0; i < digits; i++) {
        int pw = pow10[5 - digits + i];
        d = 0;
        while (value >= pw) { value -= pw; d++; }
        buf[i] = (char)('0' + d);
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c);
}

/* ---------------- som AY direto ---------------- */
#define AY_MIXER 0x5C
static int sfx_frames, sfx_kind;
/* 1 clique 2 explosao/separacao 3 toque no pouso 4 motor
   5 etapa cumprida 6 alerta 7 vitoria 8 derrota 9 interruptor */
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
        { 0, 80, 320, 210, 760, 420, 150, 510, 180, 430 };
    static const signed char slope[10] =
        { 0, 55, 12, 22, -23, -6, 0, -7, 6, -20 };
    int k = sfx_kind;
    if (sfx_frames <= 0) return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_write(10, 0);
        return;
    }
    if (k == 6)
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
 * Comandos na tabela: E/B/C/H/G/R/F/D, O/P lados, M/espaco
 * fogo do teclado (bit 0 na tabela). No modo teclado Q = cima
 * (inclinacao), A = baixo, Y/1 acelerador -/+; no joystick
 * I/Q/Y/1 sao as direcoes e os comandos vem dos combos
 * contextuais direcao+fogo (as teclas tambem valem). */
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

struct keydef { unsigned char line, mask; int bit; };
static const struct keydef keys[] = {
    { 5, 0x01, CMD_MAIN },          /* E */
    { 2, 0x01, CMD_BOOST },         /* B */
    { 3, 0x01, CMD_DOORS },         /* C */
    { 0, 0x02, CMD_ARM },           /* H */
    { 7, 0x01, CMD_GEAR },          /* G */
    { 2, 0x04, CMD_OMS },           /* R */
    { 6, 0x01, CMD_BRAKE },         /* F */
    { 4, 0x01, CMD_CHUTE },         /* D */
    { 7, 0x02, MOVE_LEFT },         /* O */
    { 0, 0x04, MOVE_RIGHT },        /* P */
    { 5, 0x02, 0 },                 /* M = fogo teclado */
    { 4, 0x08, 0 }                  /* espaco = fogo teclado */
};

static int read_input(void) __z88dk_callee
{
    int input = 0, i;
    unsigned char ln[8];
    const struct keydef *kp;
    for (i = 0; i < 8; i++)
        ln[i] = scan_line((unsigned char)~(1 << i));
    if (ln[1] & 0x01) input |= MOVE_DOWN;              /* A */
    if (control_joystick_mode) {
        if (ln[1] & 0x02) input |= MOVE_UP;
        if (ln[1] & 0x04) input |= MOVE_DOWN;
        if (ln[1] & 0x08) input |= MOVE_LEFT;
        if (ln[1] & 0x10) input |= MOVE_RIGHT;
    } else {
        if (ln[1] & 0x04) input |= MOVE_UP;            /* Q */
        if (ln[1] & 0x08) input |= CMD_THR_DN;         /* Y */
        if (ln[1] & 0x10) input |= CMD_THR_UP;         /* 1 */
    }
    input_fire_joy = (ln[1] & 0x20) != 0;
    if (input_fire_joy) input |= MOVE_FIRE;
    input_fire_key = 0;
    for (kp = keys; kp < keys + 12; kp++)
        if (ln[kp->line] & kp->mask) {
            if (kp->bit == 0) input_fire_key = 1;
            else input |= kp->bit;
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

static void frame_wait(void) __z88dk_callee
{
    next_frame += 12;                   /* ~30 fps */
    if ((int)(ticks - next_frame) > 12)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0)
        ;
}

/* ---------------- estado da missao ---------------- */
int phase;
int difficulty;                 /* 1 TREINO 2 NORMAL 3 REAL */
int score;
int mission_result;             /* 0 em curso 1 sucesso 2 falha */
int lose_reason;                /* ver reason_names */
int altitude;                   /* km */
int velocity;                   /* m/s (pouso: velocidade final) */
int pitch;                      /* inclinacao, graus */
int roll;                       /* rolagem, graus */
int throttle;                   /* acelerador 0..9 */
int fuel;                       /* combustivel principal 0..1000 */
int oms_fuel;                   /* combustivel OMS/RCS 0..400 */
int energy;                     /* energia eletrica 0..100 */
int heat;                       /* calor 0..120 */
int hull;                       /* casco 0..100 */
int main_on, booster_on, booster_sep, meco_done;
int doors_open, arm_out, docked;
int gear_down, brake_on, chute_out, oms_on;
int sat_dist;                   /* distancia ao satelite, m */
int sat_dy;                     /* desalinhamento vertical, m */
int closing;                    /* velocidade de aproximacao */
int land_alt;                   /* altura na aproximacao, m */
int runway_left;                /* pista restante, m */
int lateral;                    /* desvio lateral da pista, m */
int touchdown_done;
int stages_done;

static int prev_input, hud_dirty, msg_code, msg_timer;
static int mission_steps, liftoff_timer;
static int alt_acc, dist_acc, rw_acc, sink_acc, spd_acc;
static int oms_burn, scored_flags, wind;
static unsigned int rng_state;
static unsigned char star_x[NSTARS], star_y[NSTARS];
static int sh_px, sh_py, sh_pw, sh_ph, sh_drawn;
static int sat_px, sat_py, sat_drawn;

static unsigned int rnd(void) __z88dk_callee
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static int iabs(int v) { return v < 0 ? -v : v; }

static int clampi(int v, int lo, int hi) __z88dk_callee
{
    if (v > hi) return hi;
    if (v < lo) return lo;
    return v;
}

static void mirror_score(void) __z88dk_callee
{
    int v = score >> 7;
    if (v > 255) v = 255;
    *(volatile unsigned char *)0x0123 = (unsigned char)v;
    *(volatile unsigned char *)0x0124 = (unsigned char)v;
}

static void add_score(int n) __z88dk_callee
{
    score += n * difficulty;
    mirror_score();
    hud_dirty = 1;
}

static void alarm(int code) __z88dk_callee
{
    msg_code = code;
    msg_timer = 90;
    hud_dirty = 1;
    sfx_start(6);
}

static const int diff_fuel[3] = { 1000, 920, 840 };
static const int diff_oms[3] = { 420, 380, 340 };
static const int diff_sat[3] = { 550, 700, 850 };
static const char *diff_names[3] = { "TREINO", "NORMAL", "REAL" };
static const char *phase_names[7] = {
    "BASE", "SUBIDA", "ORBITA", "RETORNO",
    "REENTRADA", "POUSO", "FIM"
};
static const char *msg_names[9] = {
    "", "SEM PRINCIPAL!", "ABRA PORTAS!", "BRACO FORA!",
    "COLISAO!", "CALOR CRITICO!", "FORA DO PERFIL",
    "SEM COMBUSTIVEL", "NAO VALE AGORA"
};

static void setup_mission(void) __z88dk_callee
{
    /* estado contiguo de phase a stages_done (ordem de
     * declaracao no BSS do sccz80); dificuldade preservada */
    int d = difficulty;
    memset(&phase, 0, 68);   /* 34 ints: phase..stages_done */
    difficulty = d;
    pitch = 90;
    throttle = 7;
    fuel = diff_fuel[d - 1];
    oms_fuel = diff_oms[d - 1];
    energy = hull = 100;
    gear_down = 1;
    sat_dist = diff_sat[d - 1];
    sat_dy = d == 1 ? 10 : (d == 2 ? -16 : 22);
    land_alt = 900;
    runway_left = 7500;
    wind = d - 1;
    hud_dirty = 1;
    mirror_score();
}

static void end_mission(int result, int reason) __z88dk_callee
{
    if (phase == PH_END) return;
    phase = PH_END;
    mission_result = result;
    lose_reason = reason;
    if (result == 1) {
        score += hull * 10 + energy * 5 + (fuel >> 1) + (oms_fuel >> 1);
        mirror_score();
        sfx_start(7);
    } else {
        sfx_start(8);
    }
    hud_dirty = 1;
}

static int pitch_target(void) __z88dk_callee
{
    if (phase == PH_PAD) return 90;
    if (phase == PH_ASCENT) return 90 - ((altitude * 77) >> 8);
    if (phase == PH_ORBIT) return 0;
    if (phase == PH_LANDING) return 10;
    return 40;
}

static int capture_window(void) __z88dk_callee
{
    if (sat_dist > 25) return 0;
    if (closing < 0 || closing > 2) return 0;
    if (iabs(sat_dy) > 4) return 0;
    return 1;
}

/* ---------------- desenho da cena ----------------
 * Desenho por tabelas de retangulos (dx,dy,w,h,cor) para o
 * jogo caber nos 16 KB: um interpretador, dados compactos. */
struct rdef { signed char dx, dy, w, h; unsigned char c; };
static void draw_rects(const struct rdef *t, int n, int x, int y)
    __z88dk_callee
{
    int i;
    for (i = 0; i < n; i++) {
        int idx = i;
        rect_fast(x + t[idx].dx, y + t[idx].dy, t[idx].w,
                  t[idx].h, t[idx].c);
    }
}

static int ground_y(void) __z88dk_callee
{
    if (phase == PH_PAD) return 114;
    if (phase == PH_ASCENT && altitude < 24) return 104 + altitude;
    return 128;
}

/* repinta uma caixa com o fundo da cena atual (desenho
 * incremental: so a caixa anterior da entidade) */
static const struct rdef pad_rects[3] = {
    { 34, 42, 4, 72, COL_YELLOW }, { 38, 58, 14, 3, COL_YELLOW },
    { 30, 110, 52, 4, COL_RED }
};
static const struct rdef earth_rects[3] = {
    { 0, 0, 127, 2, COL_YELLOW }, { 8, 8, 22, 8, COL_BLUE },
    { 86, 12, 26, 7, COL_BLUE }
};
static const struct rdef runway_rects[4] = {
    { 58, 0, 12, 10, COL_BLUE }, { 48, 10, 32, 10, COL_BLUE },
    { 34, 20, 60, 12, COL_BLUE }, { 63, 2, 2, 28, COL_YELLOW }
};
static void repaint_box(int x, int y, int w, int h) __z88dk_callee
{
    int i, gy, yy;
    if (w <= 0 || h <= 0) return;
    rect_fast(x, y, w, h, COL_BLUE);
    if (phase >= PH_ORBIT && phase <= PH_REENTRY ||
        altitude >= 120) {
        for (i = 0; i < NSTARS; i++)
            if (star_x[i] >= x && star_x[i] < x + w &&
                star_y[i] >= y && star_y[i] < y + h)
                plot(star_x[i], star_y[i],
                     (i & 3) == 0 ? COL_YELLOW : COL_GREEN);
    }
    gy = ground_y();
    if (gy < 128 && y + h > gy) {
        yy = y > gy ? y : gy;
        rect_fast(x, yy, w, y + h - yy, COL_GREEN);
    }
    if (phase == PH_PAD && x < 82 && x + w > 30)
        draw_rects(pad_rects, 3, 0, 0);
    if (phase == PH_LANDING && y + h > 96) {
        rect_fast(0, 96, 128, 32, COL_GREEN);
        draw_rects(runway_rects, 4, 0, 96);
    }
}

static void scene_init(void) __z88dk_callee
{
    int i;
    memset((void *)0x8000, 0xAA, 6144);    /* fundo azul */
    for (i = 0; i < NSTARS; i++) {
        star_x[i] = rnd() & 127;
        star_y[i] = 2 + (rnd() & 63);
    }
    if (phase >= PH_ORBIT && phase <= PH_REENTRY ||
        altitude >= 120)
        for (i = 0; i < NSTARS; i++)
            plot(star_x[i], star_y[i],
                 (i & 3) == 0 ? COL_YELLOW : COL_GREEN);
    sh_drawn = sat_drawn = 0;
    repaint_box(0, 96, 128, 32);
    if (phase == PH_ORBIT || phase == PH_DEORBIT) {
        rect_fast(0, 104, 128, 24, COL_GREEN);
        draw_rects(earth_rects, 3, 0, 104);
    }
    if (phase == PH_REENTRY)
        rect_fast(0, 112, 128, 16, COL_GREEN);
    if (phase == PH_PAD)
        draw_rects(pad_rects, 3, 0, 0);
    hud_dirty = 1;
}

static const struct rdef tank_rects[3] = {
    { -9, -26, 7, 52, COL_RED }, { -8, -28, 5, 3, COL_RED },
    { -6, -29, 1, 1, COL_RED }
};
static const struct rdef boost_rects[4] = {
    { -14, -20, 4, 46, COL_YELLOW }, { 8, -20, 4, 46, COL_YELLOW },
    { -12, -23, 1, 3, COL_YELLOW }, { 10, -23, 1, 3, COL_YELLOW }
};
static const struct rdef shuttle_v_rects[7] = {
    { -1, -30, 8, 46, COL_YELLOW }, { 1, -34, 4, 5, COL_YELLOW },
    { 2, -36, 2, 2, COL_RED }, { 2, -28, 3, 4, COL_GREEN },
    { 7, 2, 9, 12, COL_GREEN }, { 2, 14, 4, 6, COL_RED },
    { 3, -12, 2, 20, COL_GREEN }
};

static const struct rdef flame_b_rects[4] = {
    { -14, 26, 4, 10, COL_RED }, { 8, 26, 4, 10, COL_RED },
    { -13, 26, 2, 7, COL_YELLOW }, { 9, 26, 2, 7, COL_YELLOW }
};
static const struct rdef flame_m_rects[2] = {
    { 1, 16, 5, 8, COL_RED }, { 2, 16, 3, 5, COL_YELLOW }
};

/* onibus vertical (plataforma/subida) com tanque e auxiliares */
static void draw_shuttle_v(int x, int y) __z88dk_callee
{
    int flame = (mission_steps >> 1) & 3;
    if (!meco_done) draw_rects(tank_rects, 3, x, y);
    if (!booster_sep) draw_rects(boost_rects, 4, x, y);
    draw_rects(shuttle_v_rects, 7, x, y);
    if (gear_down && phase == PH_ASCENT)
        rect_fast(x + 3, y + 16, 2, 6, COL_GREEN);
    if (booster_on)
        draw_rects(flame_b_rects, 4, x, y + flame * 2);
    if (main_on)
        draw_rects(flame_m_rects, 2, x, y + flame);
    sh_px = x - 16; sh_py = y - 38; sh_pw = 34; sh_ph = 82;
}

static const struct rdef shuttle_h_rects[6] = {
    { -20, -4, 38, 9, COL_YELLOW }, { 18, -3, 8, 7, COL_YELLOW },
    { 25, -1, 2, 2, COL_RED }, { 19, -2, 4, 3, COL_GREEN },
    { -8, 5, 18, 5, COL_GREEN }, { -22, -13, 5, 10, COL_RED }
};
static const struct rdef doors_open_rects[2] = {
    { -14, -9, 24, 3, COL_GREEN }, { -14, -6, 24, 2, COL_BLUE }
};
static const struct rdef arm_rects[2] = {
    { 2, -12, 16, 2, COL_RED }, { 16, -14, 3, 5, COL_RED }
};
static const struct rdef gear_rects[4] = {
    { 14, 5, 2, 7, COL_GREEN }, { -6, 10, 2, 5, COL_GREEN },
    { 12, 12, 6, 2, COL_RED }, { -8, 15, 6, 2, COL_RED }
};
static const struct rdef chute_rects[3] = {
    { -38, -10, 12, 8, COL_RED }, { -36, -12, 8, 3, COL_YELLOW },
    { -26, -4, 6, 1, COL_YELLOW }
};
static const struct rdef sat_rects[5] = {
    { -5, -4, 11, 9, COL_GREEN }, { -16, -2, 10, 5, COL_YELLOW },
    { 7, -2, 10, 5, COL_YELLOW }, { -2, -2, 5, 5, COL_YELLOW },
    { 0, 0, 1, 1, COL_RED }
};

/* onibus horizontal (orbita/reentrada/pouso); nose_up sobe o
 * nariz na reentrada, gear/chute/doors/arm conforme estado */
static void draw_shuttle_h(int x, int y, int nose_up) __z88dk_callee
{
    int flame = (mission_steps >> 1) & 3;
    draw_rects(shuttle_h_rects, 6, x, y - (nose_up >> 1));
    if (doors_open)
        draw_rects(doors_open_rects, 2, x, y);
    else
        rect_fast(x - 14, y - 5, 24, 2, COL_GREEN);
    if (arm_out && !docked)
        draw_rects(arm_rects, 2, x, y);
    if (docked)
        rect_fast(x - 6, y - 9, 12, 4, COL_GREEN);
    if (gear_down)
        draw_rects(gear_rects, 4, x, y);
    if (chute_out)
        draw_rects(chute_rects, 3, x, y);
    if (oms_on)
        rect_fast(x - 28 - flame * 2, y - 2, 6 + flame * 2, 4,
                  COL_RED);
    if (phase == PH_REENTRY)
        rect_fast(x - 34 - (mission_steps & 7), y - 4, 12, 8,
                  COL_RED);
    sh_px = x - 40; sh_py = y - 16; sh_pw = 70; sh_ph = 34;
}

static void draw_satellite(int x, int y) __z88dk_callee
{
    draw_rects(sat_rects, 5, x, y);
    sat_px = x - 17; sat_py = y - 5;
    sat_drawn = 1;
}

static void draw_entities(void) __z88dk_callee
{
    int x, y;
    if (sat_drawn) {
        repaint_box(sat_px, sat_py, 35, 11);
        sat_drawn = 0;
    }
    if (sh_drawn)
        repaint_box(sh_px, sh_py, sh_pw, sh_ph);
    if (phase == PH_PAD) {
        draw_shuttle_v(58, 84);
    } else if (phase == PH_ASCENT) {
        draw_shuttle_v(58 + (roll >> 2), 62);
    } else if (phase == PH_ORBIT || phase == PH_DEORBIT) {
        if (phase == PH_ORBIT && !docked) {
            x = clampi(74 + (sat_dist >> 4), 74, 112);
            y = clampi(52 + (sat_dy >> 1), 14, 92);
            draw_satellite(x, y);
        }
        draw_shuttle_h(46, 56, 0);
    } else if (phase == PH_REENTRY) {
        draw_shuttle_h(62, 58, pitch >> 2);
    } else if (phase == PH_LANDING) {
        y = touchdown_done ? 104 :
            clampi(40 + ((900 - land_alt) >> 4), 40, 104);
        draw_shuttle_h(64 + (lateral >> 1), y, pitch >> 2);
    }
    sh_drawn = 1;
}

/* ---------------- painel de instrumentos ---------------- */
static const char *prompts[19] = {
    "E MOTOR PRINCIP", "B AUXILIARES", "G RECOLHE TREM",
    "B SEPARA AUXIL", "E CORTE MECO", "R OMS ORBITA",
    "Q/A INCLINACAO", "C FECHA PORTAS", "C ABRE PORTAS",
    "H DESDOBRA BRACO", "H CAPTURA SATEL",
    "O/P RCS Q/A ALINHA", "R QUEIMA RETORNO", "Q/A ANGULO 40",
    "G RECOLHE TREM!", "F FREIO Q/A FLARE", "D PARAQUEDAS",
    "FREIA ATE PARAR", "G BAIXA TREM"
};

static const char *prompt_text(void) __z88dk_callee
{
    int idx = 6;
    if (phase == PH_PAD)
        idx = main_on ? 1 : 0;
    else if (phase == PH_ASCENT) {
        if (gear_down) idx = 2;
        else if (!booster_sep && altitude >= 100) idx = 3;
        else if (!meco_done && altitude >= 260) idx = 4;
        else if (meco_done) idx = 5;
    } else if (phase == PH_ORBIT) {
        if (docked) idx = 7;
        else if (!doors_open) idx = 8;
        else if (!arm_out) idx = 9;
        else if (capture_window()) idx = 10;
        else idx = 11;
    } else if (phase == PH_DEORBIT)
        idx = oms_on ? 13 : 12;
    else if (phase == PH_REENTRY)
        idx = gear_down ? 14 : 13;
    else if (phase == PH_LANDING) {
        if (touchdown_done) idx = chute_out ? 17 : 16;
        else if (!gear_down) idx = 18;
        else idx = 15;
    }
    return prompts[idx];
}

struct ndef { unsigned char x, digits, c; const char *s; };
static const struct ndef row_top[4] = {
    { 2, 3, COL_GREEN, "ALT" }, { 52, 4, COL_YELLOW, "VEL" },
    { 96, 1, COL_YELLOW, "ACEL" }, { 0, 0, 0, "" }
};
static const struct ndef row_orbit[3] = {
    { 2, 4, COL_YELLOW, "SAT" }, { 52, 2, COL_GREEN, "DY" },
    { 86, 1, COL_GREEN, "APRX" }
};
static const struct ndef row_land[3] = {
    { 2, 4, COL_YELLOW, "PISTA" }, { 64, 2, COL_GREEN, "LAT" },
    { 96, 3, COL_GREEN, "ALT" }
};
static const struct ndef row_fly[3] = {
    { 2, 2, COL_YELLOW, "INC" }, { 40, 2, COL_GREEN, "ALVO" },
    { 84, 2, COL_GREEN, "ROL" }
};
static const struct ndef row_sys1[3] = {
    { 2, 3, COL_YELLOW, "COMB" }, { 52, 3, COL_YELLOW, "OMS" },
    { 92, 3, COL_GREEN, "ENER" }
};
static const struct ndef row_sys2[3] = {
    { 2, 3, COL_YELLOW, "CALOR" }, { 52, 3, COL_GREEN, "CASCO" },
    { 88, 3, COL_GREEN, "TEMPO" }
};

static void draw_row(int y, const struct ndef *t, int *vals)
    __z88dk_callee
{
    int i;
    for (i = 0; i < 3; i++) {
        int idx = i;
        draw_num(draw_text(t[idx].x, y, t[idx].s, t[idx].c) + 2,
                 y, vals[idx], t[idx].digits, t[idx].c);
    }
}

static void draw_hud(int force) __z88dk_callee
{
    int i, vals[3];
    const struct ndef *row;
    if (!force && !hud_dirty) return;
    hud_dirty = 0;
    rect_fast(0, VIEW_H, 128, 64, COL_BLUE);
    rect_fast(0, VIEW_H, 128, 1, COL_GREEN);
    draw_text(2, 131, phase_names[phase], COL_YELLOW);
    draw_num(draw_text(74, 131, "PTS", COL_GREEN) + 2, 131,
             score, 5, COL_GREEN);
    vals[0] = altitude; vals[1] = velocity; vals[2] = throttle;
    draw_row(138, row_top, vals);
    if (phase == PH_ORBIT) {
        row = row_orbit;
        vals[0] = sat_dist; vals[1] = iabs(sat_dy);
        vals[2] = closing;
    } else if (phase == PH_LANDING) {
        row = row_land;
        vals[0] = runway_left; vals[1] = iabs(lateral);
        vals[2] = land_alt;
    } else {
        row = row_fly;
        vals[0] = pitch; vals[1] = pitch_target();
        vals[2] = iabs(roll);
    }
    draw_row(145, row, vals);
    vals[0] = (fuel * 13) >> 7;
    vals[1] = oms_fuel >> 2;
    vals[2] = energy;
    draw_row(152, row_sys1, vals);
    vals[0] = heat;
    vals[1] = hull;
    vals[2] = mission_steps >> 5;
    draw_row(159, row_sys2, vals);
    vals[0] = main_on | ((booster_on || !booster_sep) << 1) |
              (doors_open << 2) | (arm_out << 3) |
              (gear_down << 4) | (oms_on << 5) |
              (brake_on << 6) | (chute_out << 7);
    for (i = 0; i < 8; i++) {
        int idx = i;
        int on = (vals[0] >> idx) & 1;
        {
            char buf[2];
            buf[0] = "EBCHGRFD"[idx];
            buf[1] = 0;
            draw_text(34 + idx * 11, 166, buf,
                      on ? COL_GREEN : COL_RED);
        }
    }
    draw_text(2, 177, msg_timer > 0 ? msg_names[msg_code] :
              prompt_text(), msg_timer > 0 ? COL_RED : COL_YELLOW);
}

/* ---------------- comandos dos interruptores ----------------
 * Um bloco por interruptor; som/hud resolvidos uma vez no fim
 * (snd=9 clique, outro valor = som da etapa, 0 = alarme ja
 * tocado). Fundido para caber nos 16 KB. */
static void run_cmds(int pressed) __z88dk_callee
{
    int snd = 9;
    if (!pressed) return;
    if (pressed & CMD_MAIN) {
        if (phase == PH_PAD) {
            if (!booster_on) main_on = !main_on;
        } else if (phase == PH_ASCENT && main_on) {
            if (!booster_sep) { alarm(8); snd = 0; }
            else {
                main_on = 0;
                if (altitude >= 200 && !meco_done) {
                    meco_done = 1;
                    stages_done++;
                    add_score(500);
                    snd = 5;
                }
            }
        } else if (phase == PH_ASCENT && !meco_done &&
                   fuel > 0)
            main_on = 1;
        else { alarm(8); snd = 0; }
    }
    if (pressed & CMD_BOOST) {
        if (phase == PH_PAD && !main_on) { alarm(1); snd = 0; }
        else if (phase == PH_PAD) {
            if (!booster_on) {
                booster_on = 1;
                liftoff_timer = 40;
                snd = 4;
            }
        } else if (phase == PH_ASCENT && !booster_sep) {
            booster_sep = 1;
            booster_on = 0;
            stages_done++;
            add_score(altitude >= 95 && altitude <= 150 ?
                      500 : 150);
            snd = 2;
        } else { alarm(8); snd = 0; }
    }
    if (pressed & CMD_DOORS) {
        if (phase != PH_ORBIT) { alarm(8); snd = 0; }
        else if (arm_out) { alarm(3); snd = 0; }
        else {
            doors_open = !doors_open;
            if (doors_open && !(scored_flags & 1)) {
                scored_flags |= 1;
                stages_done++;
                add_score(200);
            }
            if (!doors_open && docked) {
                phase = PH_DEORBIT;
                pitch = 0;
                stages_done++;
                add_score(300);
                scene_init();
                snd = 5;
            }
        }
    }
    if (pressed & CMD_ARM) {
        if (phase != PH_ORBIT || docked) { alarm(8); snd = 0; }
        else if (!doors_open) { alarm(2); snd = 0; }
        else if (arm_out && capture_window()) {
            docked = 1;
            arm_out = 0;
            sat_dist = sat_dy = closing = 0;
            stages_done++;
            add_score(2000);
            snd = 5;
        } else
            arm_out = !arm_out;
    }
    if (pressed & CMD_GEAR) {
        if (phase == PH_PAD || touchdown_done) {
            alarm(8); snd = 0;
        } else {
            gear_down = !gear_down;
            if (!gear_down && phase == PH_ASCENT &&
                !(scored_flags & 2)) {
                scored_flags |= 2;
                add_score(100);
            }
            if (gear_down && phase == PH_LANDING &&
                !(scored_flags & 4)) {
                scored_flags |= 4;
                stages_done++;
                add_score(200);
            }
        }
    }
    if (pressed & CMD_OMS) {
        if ((phase == PH_ASCENT && meco_done) ||
            phase == PH_DEORBIT) {
            oms_on = !oms_on;
            if (oms_on && oms_fuel <= 0) {
                oms_on = 0;
                alarm(8);
                snd = 0;
            }
        } else { alarm(8); snd = 0; }
    }
    if (pressed & CMD_BRAKE) {
        if (phase == PH_REENTRY || phase == PH_LANDING)
            brake_on = !brake_on;
        else { alarm(8); snd = 0; }
    }
    if (pressed & CMD_CHUTE) {
        if (phase == PH_LANDING && touchdown_done &&
            !chute_out) {
            chute_out = 1;
            stages_done++;
            add_score(200);
        } else { alarm(8); snd = 0; }
    }
    if (pressed & (CMD_THR_UP | CMD_THR_DN))
        throttle = clampi(throttle +
            ((pressed & CMD_THR_UP) ? 1 : -1), 0, 9);
    if (snd) sfx_start(snd);
    hud_dirty = 1;
}

/* combos do joystick: direcao segurada + fogo, contextuais */
static const int combo_bits[3][4] = {
    { CMD_MAIN, CMD_BOOST, CMD_THR_DN, CMD_THR_UP },
    { CMD_OMS, CMD_GEAR, CMD_DOORS, CMD_ARM },
    { CMD_GEAR, CMD_BRAKE, CMD_CHUTE, CMD_OMS }
};

static int joy_combos(int input, int pressed) __z88dk_callee
{
    int dir, grp;
    if (!control_joystick_mode) return pressed;
    if (!(pressed & MOVE_FIRE)) return pressed;
    if (input & MOVE_UP) dir = 0;
    else if (input & MOVE_DOWN) dir = 1;
    else if (input & MOVE_LEFT) dir = 2;
    else if (input & MOVE_RIGHT) dir = 3;
    else return pressed;
    grp = phase <= PH_ASCENT ? 0 :
          (phase <= PH_DEORBIT ? 1 : 2);
    return (pressed & ~MOVE_FIRE) | combo_bits[grp][dir];
}

static void damage(int n, int reason) __z88dk_callee
{
    hull -= n;
    hud_dirty = 1;
    if (hull <= 0) {
        hull = 0;
        end_mission(2, reason);
    }
}

/* ---------------- logica por fase (passo de 1/30 s) ---------------- */
static void ctrl_pr(int input, int pmin, int pmax, int rmax)
    __z88dk_callee
{
    if ((mission_steps & 1) == 0) {
        if (input & MOVE_UP) pitch++;
        if (input & MOVE_DOWN) pitch--;
        if (rmax > 0) {
            if (input & MOVE_LEFT) roll--;
            if (input & MOVE_RIGHT) roll++;
        }
    }
    pitch = clampi(pitch, pmin, pmax);
    roll = clampi(roll, -rmax, rmax);
}

static void step_ascent(int input, int pressed) __z88dk_callee
{
    int dev, rate;
    if (phase == PH_PAD) {
    if (main_on && (mission_steps & 7) == 0 && fuel > 0)
        fuel--;
    if (booster_on) {
        if ((mission_steps & 7) == 0)
            sfx_start(4);
        if (--liftoff_timer <= 0) {
            phase = PH_ASCENT;
            stages_done++;
            add_score(500);
            scene_init();
            sfx_start(4);
        }
    }
        return;
    }
    ctrl_pr(input, -5, 95, 45);
    dev = iabs(pitch - pitch_target());
    if (dev > 22 || iabs(roll) > 32 || gear_down) {
        if ((mission_steps & 63) == 0) {
            alarm(6);
            damage(1, 2);
            if (phase == PH_END) return;
        }
    }
    if (main_on || booster_on) {
        rate = 6 + throttle + (booster_on ? 4 : 0);
        if (dev > 22 || gear_down) rate >>= 1;
        if (!booster_sep && altitude >= 110) rate >>= 1;
        alt_acc += rate;
        while (alt_acc >= 100) {
            altitude++;
            alt_acc -= 100;
            if (altitude == 24 || altitude == 120)
                scene_init();
        }
        velocity = clampi(velocity + 2 + (throttle >> 2) +
                          (booster_on ? 1 : 0), 0, 8200);
        if ((mission_steps & 3) == 0 && fuel > 0) {
            if (main_on) fuel--;
            if (booster_on) fuel--;
        }
        if (throttle >= 8 && (mission_steps & 7) == 0 &&
            main_on && fuel > 0)
            fuel--;
        if ((mission_steps & 15) == 0)
            sfx_start(4);
    }
    if (fuel <= 0) {
        fuel = 0;
        main_on = 0;
        booster_on = 0;
        if (!meco_done && altitude < 240) {
            end_mission(2, 1);
            return;
        }
        if (!meco_done) {
            meco_done = 1;
            alarm(7);
        }
    }
    if (altitude >= 330 && main_on) {
        main_on = 0;
        meco_done = 1;
        alarm(6);
    }
    if (oms_on) {
        oms_burn++;
        velocity += 5;
        alt_acc += 6;
        while (alt_acc >= 100) { altitude++; alt_acc -= 100; }
        velocity = clampi(velocity, 0, 8200);
        if ((mission_steps & 1) == 0 && oms_fuel > 0)
            oms_fuel--;
        if (oms_fuel <= 0) oms_on = 0;
        if (oms_burn >= 45 && velocity >= 7400 &&
            altitude >= 265) {
            oms_on = 0;
            phase = PH_ORBIT;
            altitude = 300;
            velocity = 7800;
            pitch = 0;
            roll = 0;
            heat = 10;
            stages_done++;
            add_score(1000);
            scene_init();
            sfx_start(5);
            return;
        }
        if (oms_fuel <= 0 && velocity < 7400) {
            end_mission(2, 7);
            return;
        }
    }
}

static void step_orbit(int input, int pressed) __z88dk_callee
{
    if (phase == PH_DEORBIT) {
    ctrl_pr(input, 0, 60, 0);
    if (oms_on) {
        velocity -= 4;
        if ((mission_steps & 1) == 0 && oms_fuel > 0)
            oms_fuel--;
        if ((mission_steps & 31) == 0 && altitude > 160)
            altitude--;
        if (velocity <= 6400) {
            oms_on = 0;
            phase = PH_REENTRY;
            altitude = 160;
            heat = 25;
            if (pitch < 25) pitch = 25;
            stages_done++;
            add_score(500);
            scene_init();
            sfx_start(5);
            return;
        }
        if (oms_fuel <= 0) {
            oms_on = 0;
            if (velocity > 7000) {
                end_mission(2, 7);
                return;
            }
            phase = PH_REENTRY;
            altitude = 160;
            heat = 60;
            scene_init();
            return;
        }
    }
        return;
    }
    if (!docked) {
        if (pressed & (MOVE_RIGHT | MOVE_FIRE)) {
            closing = clampi(closing + 1, -2, 8);
            if ((pressed & MOVE_FIRE) && oms_fuel > 0)
                oms_fuel--;
            sfx_start(9);
        }
        if (pressed & MOVE_LEFT) {
            closing = clampi(closing - 1, -2, 8);
            sfx_start(9);
        }
        if (input & MOVE_UP) {
            if ((mission_steps & 3) == 0) sat_dy--;
        }
        if (input & MOVE_DOWN) {
            if ((mission_steps & 3) == 0) sat_dy++;
        }
        sat_dy = clampi(sat_dy, -40, 40);
        if ((mission_steps & 127) == 0)
            sat_dy += ((rnd() & 1) ? 1 : -1) * difficulty;
        dist_acc += closing;
        while (dist_acc >= 10) { sat_dist--; dist_acc -= 10; }
        while (dist_acc <= -10) { sat_dist++; dist_acc += 10; }
        if (sat_dist > 900) {
            end_mission(2, 7);
            return;
        }
        if (sat_dist <= 0) {
            if (closing > 2 || iabs(sat_dy) > 4) {
                alarm(4);
                sfx_start(2);
                sat_dist = 90;
                closing = 0;
                damage(15, 2);
                if (phase == PH_END) return;
            } else {
                sat_dist = 40;
                closing = 0;
                alarm(8);
            }
        }
    }
    if (doors_open) {
        if ((mission_steps & 15) == 0 && heat > 0) heat--;
    } else {
        if ((mission_steps & 31) == 0 && heat < 120) heat++;
    }
    if (heat > 95 && (mission_steps & 31) == 0) {
        alarm(5);
        damage(2, 2);
        if (phase == PH_END) return;
    }
}

static void step_reentry(int input, int pressed) __z88dk_callee
{
    int lo = 28 + difficulty * 2;       /* corredor 30..50 etc */
    int hi = 52 - difficulty * 2;
    ctrl_pr(input, 0, 70, 50);
    if ((mission_steps & 127) == 0)
        roll += (rnd() & 1) ? difficulty : -difficulty;
    alt_acc += pitch > hi ? 5 : 9;
    while (alt_acc >= 100) { altitude--; alt_acc -= 100; }
    if (pitch < lo) {
        velocity -= 6;
        if ((mission_steps & 3) == 0 && heat < 130) heat++;
    } else if (pitch > hi) {
        velocity -= 1;
        if ((mission_steps & 15) == 0 && heat > 10) heat--;
    } else {
        velocity -= (mission_steps & 1) ? 4 : 3;
        if (heat < 75 && (mission_steps & 15) == 0) heat++;
        if (heat > 80 && (mission_steps & 15) == 0) heat--;
    }
    if (brake_on)
        velocity -= 1;
    if (heat > 95 && (mission_steps & 31) == 0) {
        alarm(5);
        damage(3, 2);
        if (phase == PH_END) return;
    }
    if (velocity < 200) velocity = 200;
    if (altitude <= 18) {
        if (velocity > 1500) {
            end_mission(2, 8);
            return;
        }
        phase = PH_LANDING;
        land_alt = 900;
        velocity = ((velocity * 43) >> 8) + 40;
        pitch = 8;
        roll = 0;
        lateral = wind * 6;
        runway_left = 7500;
        heat = 30;
        stages_done++;
        add_score(1000);
        scene_init();
        sfx_start(5);
        return;
    }
}

static void step_landing(int input, int pressed) __z88dk_callee
{
    if (!touchdown_done) {
        ctrl_pr(input, -5, 30, 0);
        if ((mission_steps & 3) == 0) {
            if (input & MOVE_LEFT) lateral--;
            if (input & MOVE_RIGHT) lateral++;
        }
        sink_acc += pitch < 4 ? 5 : (pitch > 18 ? 2 : 3);
        if (velocity < 65) sink_acc += 3;   /* estol */
        while (sink_acc >= 2) { land_alt--; sink_acc -= 2; }
        spd_acc += brake_on ? 2 : 0;
        if (gear_down) spd_acc += 1;
        spd_acc += pitch > 14 ? 2 : 1;
        while (spd_acc >= 6) { velocity--; spd_acc -= 6; }
        if (pitch < 2 && (mission_steps & 1) == 0)
            velocity++;
        if (velocity < 45) velocity = 45;
        rw_acc += velocity;
        while (rw_acc >= 20) { runway_left--; rw_acc -= 20; }
        if (land_alt <= 0) {
            land_alt = 0;
            if (!gear_down) {
                end_mission(2, 5);
                return;
            }
            if (velocity > 155 || velocity < 55 ||
                pitch > 26 || pitch < -2 ||
                iabs(lateral) > 26) {
                end_mission(2, 4);
                return;
            }
            touchdown_done = 1;
            stages_done++;
            add_score(velocity <= 115 && iabs(lateral) <= 12
                      ? 1200 : 700);
            sfx_start(3);
            hud_dirty = 1;
        }
    } else {
        if (velocity > 0) {
            if ((mission_steps & 3) == 0) velocity--;
            if (brake_on && (mission_steps & 1) == 0) velocity--;
            if (chute_out) velocity--;
        }
        rw_acc += velocity;
        while (rw_acc >= 15) { runway_left--; rw_acc -= 15; }
        if (velocity <= 0) {
            velocity = 0;
            stages_done++;
            add_score(800);
            end_mission(1, 0);
            return;
        }
        if (runway_left <= 0) {
            runway_left = 0;
            if (velocity > 30) {
                end_mission(2, 6);
                return;
            }
            velocity = 0;
            end_mission(1, 0);
            return;
        }
    }
}

static void step_game(int input) __z88dk_callee
{
    int pressed = input & ~prev_input;
    prev_input = input;
    if (phase == PH_END) return;
    mission_steps++;
    if (msg_timer > 0) {
        msg_timer--;
        if (msg_timer == 0) hud_dirty = 1;
    }
    pressed = joy_combos(input, pressed);
    run_cmds(pressed);
    if (phase == PH_END) return;
    /* sem ponteiro de funcao: chamada indireta nao honra o
     * __z88dk_callee e vazaria pilha a cada quadro */
    if (phase <= PH_ASCENT) step_ascent(input, pressed);
    else if (phase <= PH_DEORBIT) step_orbit(input, pressed);
    else if (phase == PH_REENTRY) step_reentry(input, pressed);
    else step_landing(input, pressed);
    if (phase == PH_ORBIT || phase == PH_DEORBIT) {
        if ((mission_steps & 127) == 0 && energy > 0) energy--;
    } else if ((mission_steps & 255) == 0 && energy > 0)
        energy--;
    if (phase != PH_END && energy <= 0) {
        energy = 0;
        end_mission(2, 3);
        return;
    }
    if ((mission_steps & 15) == 0)
        hud_dirty = 1;
}

static void play_mission(void) __z88dk_callee
{
    unsigned int last_ticks;
    setup_mission();
    scene_init();
    draw_entities();
    draw_hud(1);
    prev_input = 0xFFFF;
    last_ticks = ticks;
    while (phase != PH_END) {
        int input, dt, s;
        unsigned int now;
        input = read_input();
        now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 10) dt = 10;
        for (s = 0; s < dt && phase != PH_END; s++)
            step_game(input);
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    draw_entities();
    draw_hud(1);
}

/* ---------------- titulo e avaliacao ---------------- */
static void draw_difficulty_line(void) __z88dk_callee
{
    rect_fast(14, 138, 100, 8, COL_BLUE);
    draw_text_c(139, diff_names[difficulty - 1], COL_GREEN);
}

static void wait_fire(int y, const char *text) __z88dk_callee
{
    int prev = 0xFFFF;
    draw_text_c(y, text, COL_YELLOW);
    for (;;) {
        int input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        sfx_tick(1);
    }
}

static void title_screen(void) __z88dk_callee
{
    int prev = 0xFFFF, input;
    phase = PH_ORBIT;
    altitude = 300;
    doors_open = 1;
    arm_out = 1;
    docked = 0;
    gear_down = 0;
    chute_out = 0;
    oms_on = 0;
    mission_steps = 0;
    scene_init();
    rect_fast(14, 6, 100, 3, COL_RED);
    draw_text_c(14, "S P A C E", COL_YELLOW);
    draw_text_c(24, "S H U T T L E", COL_GREEN);
    rect_fast(14, 34, 100, 3, COL_RED);
    draw_satellite(104, 66);
    draw_shuttle_h(46, 74, 0);
    draw_text_c(88, "MISSAO COMPLETA", COL_GREEN);
    draw_text_c(97, "ORBITA E POUSO", COL_YELLOW);
    draw_difficulty_line();
    draw_text_c(152, "O/P NIVEL", COL_GREEN);
    draw_text_c(164, "MARCELO COELHO SILVA", COL_YELLOW);
    draw_text_c(179, "M TECLADO FOGO JOY", COL_YELLOW);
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
        if ((pressed & MOVE_RIGHT) && difficulty < 3) {
            difficulty++;
            draw_difficulty_line();
            sfx_start(9);
        }
        if (pressed & MOVE_FIRE) {
            control_joystick_mode = input_fire_joy &&
                                    !input_fire_key;
            rng_state ^= (unsigned int)ticks;
            ay_init();
            return;
        }
        frame_wait();
        sfx_tick(1);
    }
}

static const char *reason_names[9] = {
    "", "SEM COMBUSTIVEL", "CASCO DESTRUIDO",
    "SEM ENERGIA", "POUSO DURO",
    "POUSO SEM TREM", "FIM DA PISTA",
    "PRESO EM ORBITA", "REENTRADA RAPIDA"
};

static const char *rank_name(void) __z88dk_callee
{
    int rating = difficulty == 1 ? score :
        (difficulty == 2 ? score >> 1 : (score * 85) >> 8);
    if (mission_result != 1 && rating > 3000) rating = 3000;
    if (rating >= 9500) return "COMANDANTE";
    if (rating >= 7500) return "PILOTO";
    if (rating >= 5000) return "ESPECIALISTA";
    if (rating >= 2500) return "CADETE";
    return "ALUNO";
}

static void evaluation_screen(void) __z88dk_callee
{
    static const char *labels[6] = {
        "ETAPAS", "TEMPO", "CASCO",
        "ENER", "COMB", "PONTOS"
    };
    static const unsigned char digits[6] = { 2, 4, 3, 3, 4, 5 };
    static int *const values[6] = {
        &stages_done, &mission_steps, &hull,
        &energy, &fuel, &score
    };
    int i;
    for (i = 0; i < 50; i++) {
        frame_wait();
        sfx_tick(1);
    }
    ay_init();
    memset((void *)0x8000, 0xAA, 6144);
    if (mission_result == 1) {
        draw_text_c(12, "MISSAO OK!", COL_GREEN);
        draw_text_c(32, "SATELITE A BORDO",
                    COL_YELLOW);
    } else {
        draw_text_c(12, "MISSAO FALHOU", COL_RED);
        draw_text_c(32, reason_names[lose_reason], COL_RED);
    }
    mission_steps >>= 5;    /* vira segundos p/ a tela */
    for (i = 0; i < 6; i++) {
        int idx = i;
        draw_text(18, 56 + idx * 10, labels[idx], COL_GREEN);
        draw_num(84, 56 + idx * 10, *values[idx], digits[idx],
                 COL_GREEN);
    }
    draw_text_c(126, "PATENTE", COL_GREEN);
    draw_text_c(135, rank_name(), COL_YELLOW);
    wait_fire(182, "FOGO VOLTA");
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
    page[0x39] = page[0x42] = page[0x4B] = page[0x5E] = 0;
    *MC_DSNAM = 0x8000;
    *MC_DENAM = 0x8200;
}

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

/*
 * ROBOT TANK MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica do Robot Tank
 * (Atari 2600, conjunto MC 1000 Software): tanque em primeira
 * pessoa contra esquadroes de 12 tanques robos, radar no
 * painel, ciclo dia/noite, neblina/chuva/neve reduzindo a
 * visibilidade, dano progressivo nos sistemas (radar, canhao,
 * esteiras e video) e reparo completo ao fechar o esquadrao,
 * com relogio de dias sobrevividos. Nenhum codigo, grafico ou
 * som do cartucho original foi copiado; desenho, numeros e
 * sons sao originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado do Battlezone/Beamrider MC-1000:
 * modo de jogo (gaming mode, regra do Marcelo) com
 * -subtype=gaming/TLOAD, pagina 0x0100-0x01FF reinicializada,
 * placar espelhado em MC_SCOREA/MC_SCOREB, IRQ da ROM nao
 * encadeada, IRQ propria de 368 Hz so contando ticks, matriz
 * do teclado/joystick lida direto pelo AY-3-8910 (reg7
 * reescrito a cada varredura) e temporizacao compensada por
 * dt (passos de ~1/30 s). Desenho incremental: cada entidade
 * apaga so a sua caixa anterior repintando o fundo procedural
 * (ceu/chao/montanhas) nela; o painel so redesenha quando
 * muda (radar e relogio em cadencia propria) e o fundo inteiro
 * so e repintado quando muda a fase do dia ou o clima.
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, VRAM em 0x8000,
 * porta 0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho).
 * CG6 e nao RG6 porque aqui a cor E a mecanica: o ceu muda
 * com o dia (amarelo no amanhecer, azul de dia, vermelho no
 * entardecer, azul com estrelas a noite), a neve deixa o chao
 * amarelo, a neblina amarela o ceu, os robos sao silhuetas
 * vermelhas solidas sobre o chao verde e o painel usa luzes
 * verdes/vermelhas de dano. O RG6 daria o dobro de resolucao
 * horizontal, mas tudo branco sobre preto: dia/noite, clima e
 * dano perderiam a leitura imediata, e a silhueta solida do
 * robo nao pede linha fina. Nao houve duvida real de modo.
 * Custo declarado: 128 px de largura, robo distante e pequeno.
 *
 * Mundo: planicie toroidal de 4096x4096 unidades, posicoes em
 * ponto fixo de 1/4 de unidade, 64 direcoes de giro. Ate 3
 * robos ativos por vez (o esquadrao tem 12; os demais entram
 * conforme os da frente caem).
 *
 * Controles (quem comeca escolhe o modo, pois Q e o mesmo
 * ponto eletrico do "baixo" do joystick 1): esquerda/direita
 * giram, cima avanca, baixo recua, fogo atira pela mira
 * central. Teclado: O/P giram, Q avanca, A recua, M/espaco
 * atira. Joystick: direcoes + fogo.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

#define COL_GREEN  0
#define COL_YELLOW 1
#define COL_BLUE   2
#define COL_RED    3

#define HORIZON 60
#define VIEW_H  128
#define MAXE    3

/* dano: bits dos sistemas */
#define DMG_RADAR  1
#define DMG_CANNON 2
#define DMG_TRACKS 4
#define DMG_VIDEO  8

/* clima */
#define WX_CLEAR 0
#define WX_FOG   1
#define WX_RAIN  2
#define WX_SNOW  3

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* plot/rect_fast CG6 em assembly, reaproveitados do Beamrider */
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

/* IRQ propria de 368 Hz, sem encadear a da ROM */
volatile unsigned int ticks;
unsigned int frame_deadline;
static int sfx_frames, sfx_kind;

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
    {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}},
    {'-', {0,0,7,0,0}}, {':', {0,2,0,2,0}},
    {0, {0,0,0,0,0}}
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
                if (g->rows[r] & (4 >> col))
                    rect_fast(x + col * scale, y + r * scale,
                              scale, scale, c);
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

static void ay_init(void)
{
    int i;
    ay_write(7, AY_MIXER);
    for (i = 0; i < 3; i++)
        ay_tone(i, 0, 0);
    ay_write(6, 16);
    ay_write(10, 0);
}

/* entrada: matriz direta pelo AY-3-8910, reg7 reescrito a
 * cada varredura. Y1 (0xFD): A=01 I/joy-cima=02 Q/joy-baixo=04
 * Y/joy-esq=08 1/joy-dir=10 9/fogo=20. Y0 (0xFE): P=04.
 * Y5 (0xDF): M=02. Y7 (0x7F): O=02. Y4 (0xEF): espaco=08.
 * No modo teclado Q = avancar e A = recuar; no modo joystick
 * o mesmo ponto de Q e o "baixo" (recuar). */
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
    static const unsigned char keys[4][3] = {
        {0x7F, 0x02, MOVE_LEFT},    /* O */
        {0xFE, 0x04, MOVE_RIGHT},   /* P */
        {0xDF, 0x02, MOVE_FIRE},    /* M */
        {0xEF, 0x08, MOVE_FIRE}     /* espaco */
    };
    int input = 0, i;
    unsigned char y1 = scan_line(0xFD);
    if (y1 & 0x02) input |= MOVE_UP;
    if (y1 & 0x04)
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;
    if (y1 & 0x08) input |= MOVE_LEFT;
    if (y1 & 0x10) input |= MOVE_RIGHT;
    input_fire_joy = (y1 & 0x20) != 0;
    if (input_fire_joy) input |= MOVE_FIRE;
    input_fire_key = 0;
    for (i = 0; i < 4; i++)
        if (scan_line(keys[i][0]) & keys[i][1]) {
            input |= keys[i][2];
            if (keys[i][2] == MOVE_FIRE)
                input_fire_key = 1;
        }
    return input;
}

/* IRQ propria de 368 Hz, sem encadear a da ROM */


static void frame_wait(void)
{
    frame_deadline += 12;
    if ((int)(ticks - frame_deadline) > 12)
        frame_deadline = ticks;
    while ((int)(ticks - frame_deadline) < 0)
        ;
}

/* ---------------- som original no AY ----------------
 * Canal A: efeitos. Ruido no canal C: explosoes e motor.
 * 1 tiro 2 explosao 3 dano no sistema 4 reparo/esquadrao
 * 5 tiro inimigo 6 destruido 7 alarme de clima/noite */
static const unsigned char sfx_total[8] =
    { 0, 8, 18, 30, 54, 8, 60, 24 };
static const int sfx_base[8] =
    { 0, 130, 340, 700, 260, 240, 180, 520 };
static const signed char sfx_slope[8] =
    { 0, 48, 12, -16, -3, 42, 9, 0 };

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_total[kind];
}

static void sfx_tick(int dt, int moving)
{
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0)
            ay_tone(0, 0, 0);
        else if (sfx_kind == 4) {
            static const int notes[6] = { 255, 191, 152, 127, 95, 76 };
            ay_tone(0, notes[(54 - sfx_frames) / 9], 11);
        } else
            ay_tone(0, sfx_base[sfx_kind] + sfx_slope[sfx_kind] *
                    (sfx_total[sfx_kind] - sfx_frames), 10);
    }
    ay_write(6, moving ? 26 : 10);
    ay_write(10, (sfx_frames > 0 &&
                  (sfx_kind == 2 || sfx_kind == 6)) ? 13 :
                 (moving ? 4 : 0));
}

/* ---------------- estado do jogo ----------------
 * Posicoes em ponto fixo 1/4 num mundo toroidal 4096x4096.
 * Direcoes: 64 angulos, 0 = leste, horario visto de cima
 * (y cresce para o sul); 48 = norte. Seno em escala 64. */
static const signed char sin64[64] = {
    0,6,12,19,24,30,36,41,
    45,49,53,56,59,61,63,64,
    64,64,63,61,59,56,53,49,
    45,41,36,30,24,19,12,6,
    0,-6,-12,-19,-24,-30,-36,-41,
    -45,-49,-53,-56,-59,-61,-63,-64,
    -64,-64,-63,-61,-59,-56,-53,-49,
    -45,-41,-36,-30,-24,-19,-12,-6
};
#define head_x(h) sin64[((h) + 16) & 63]
#define head_y(h) sin64[(h) & 63]

int score, hi_score;
int squad, squad_left, kills, shots_fired;
int player_x, player_y, player_heading;
int enemy_active;               /* robos ativos agora */
int enemy0_x, enemy0_y;         /* primeiro robo (smoke) */
int damage_flags;
int weather, visibility;
int day_count, time_of_day;     /* dia = 3600 passos (~2 min) */
int frames_rendered;
int player_dead;

struct enemy {
    int active, x, y, heading, fire_timer, turn_acc;
    int bx, by, bw, bh, drawn;  /* caixa anterior na tela */
};
static struct enemy enemies[MAXE];

static int player_speed, turn_acc, fire_cool, invuln;
static int to_spawn, spawn_timer, banner_timer;
static int shell_active, shell_x, shell_y, shell_vx, shell_vy;
static int shell_life, shell_bx, shell_by, shell_drawn;
static int eshell_active[MAXE], eshell_x[MAXE], eshell_y[MAXE];
static int eshell_vx[MAXE], eshell_vy[MAXE], eshell_life[MAXE];
static int eshell_bx[MAXE], eshell_by[MAXE], eshell_drawn[MAXE];
static int expl_x, expl_y, expl_timer, expl_bx, expl_by, expl_bw;
static int expl_drawn;
static int weather_timer, phase_now, hud_dirty, frame_no;
static int msg_code;
static unsigned int rng_state;

static int iabs(int v) { return v < 0 ? -v : v; }

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 10);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 10);
}

static int wrap_diff(int a, int b)
{
    int d = (a - b) & 16383;
    if (d >= 8192) d -= 16384;
    return d >> 2;
}

static int dist_approx(int dx, int dy)
{
    int ax = iabs(dx), ay = iabs(dy);
    return (ax > ay) ? ax + (ay >> 1) : ay + (ax >> 1);
}

static int near_pt(int ax, int ay, int bx, int by, int r)
{
    int dx = wrap_diff(ax, bx), dy = wrap_diff(ay, by);
    if (iabs(dx) > r || iabs(dy) > r) return 0;
    return dx * dx + dy * dy <= r * r;
}

/* (dx*hx + dy*hy) >> 6, dx/dy em unidades, h em escala 64 */
static int dot64(int dx, int hx, int dy, int hy)
{
    return ((dx >> 3) * hx + (dy >> 3) * hy) >> 3;
}

/* fase do dia: 0 amanhecer 1 dia 2 entardecer 3 noite */
static int day_phase(void)
{
    if (time_of_day < 750) return 3;        /* 0h-5h noite */
    if (time_of_day < 1050) return 0;       /* 5h-7h amanhecer */
    if (time_of_day < 2700) return 1;       /* 7h-18h dia */
    if (time_of_day < 3000) return 2;       /* 18h-20h entardecer */
    return 3;                               /* 20h-24h noite */
}

static void update_visibility(void)
{
    int v = weather == WX_FOG ? 380 : weather == WX_RAIN ? 650 :
            weather == WX_SNOW ? 520 : 1150;
    int ph = day_phase();
    if (ph == 3 && v > 550) v = 550;
    if ((ph == 0 || ph == 2) && v > 820) v = 820;
    visibility = v;
}

static void sync_enemy0(void)
{
    int i;
    enemy_active = 0;
    for (i = 0; i < MAXE; i++)
        if (enemies[i].active) {
            if (enemy_active == 0) {
                enemy0_x = enemies[i].x;
                enemy0_y = enemies[i].y;
            }
            enemy_active++;
        }
    squad_left = to_spawn + enemy_active;
}

static void spawn_enemy(void)
{
    int i, h, d;
    for (i = 0; i < MAXE; i++)
        if (!enemies[i].active) break;
    if (i >= MAXE || to_spawn <= 0) return;
    h = rnd() & 63;
    d = 780 + (rnd() & 127);
    enemies[i].x = (player_x + head_x(h) * d / 16) & 16383;
    enemies[i].y = (player_y + head_y(h) * d / 16) & 16383;
    enemies[i].heading = (h + 32) & 63;
    enemies[i].fire_timer = 160;
    enemies[i].turn_acc = 0;
    enemies[i].drawn = 0;
    enemies[i].active = 1;
    to_spawn--;
    sync_enemy0();
}

static void start_explosion(int x, int y)
{
    expl_x = x;
    expl_y = y;
    expl_timer = 34;
    sfx_start(2);
}

static void take_damage(void)
{
    int bit, tries;
    if (invuln > 0 || player_dead) return;
    invuln = 50;
    if (damage_flags == 15) {
        player_dead = 1;
        start_explosion(player_x, player_y);
        sfx_start(6);
        return;
    }
    /* um sistema novo por impacto, sorteado entre os bons */
    for (tries = 0; tries < 12; tries++) {
        bit = 1 << (rnd() & 3);
        if (!(damage_flags & bit)) break;
    }
    if (damage_flags & bit) {
        bit = 1;
        while (damage_flags & bit) bit <<= 1;
    }
    damage_flags |= bit;
    hud_dirty = 1;
    sfx_start(3);
}

static void kill_enemy(int i)
{
    enemies[i].active = 0;
    kills++;
    score += 100 + (squad - 1) * 50;
    hud_dirty = 1;
    mirror_score();
    start_explosion(enemies[i].x, enemies[i].y);
    sync_enemy0();
    if (to_spawn == 0 && enemy_active == 0) {
        /* esquadrao fechado: reparo completo e bonus */
        squad++;
        to_spawn = 12;
        damage_flags = 0;
        score += 500;
        banner_timer = 150;
        spawn_timer = 170;
        hud_dirty = 1;
        mirror_score();
        sfx_start(4);
        sync_enemy0();
    } else if (spawn_timer > 60) {
        spawn_timer = 60;
    }
}

/* ---------------- logica (passos de ~1/30 s) ---------------- */
static void step_player(int input)
{
    int target, hx, hy, turn_every;
    if (player_dead) return;
    turn_every = (damage_flags & DMG_TRACKS) ? 6 : 3;
    if (input & (MOVE_LEFT | MOVE_RIGHT)) {
        if (++turn_acc >= turn_every) {
            turn_acc = 0;
            player_heading = (player_heading +
                ((input & MOVE_RIGHT) ? 1 : 63)) & 63;
        }
    } else
        turn_acc = turn_every - 1;
    target = (input & MOVE_UP) ?
             ((damage_flags & DMG_TRACKS) ? 3 : 6) :
             ((input & MOVE_DOWN) ? -3 : 0);
    if (player_speed < target) player_speed++;
    else if (player_speed > target) player_speed--;
    if (player_speed) {
        int i, nx, ny;
        hx = head_x(player_heading);
        hy = head_y(player_heading);
        nx = (player_x + hx * player_speed / 16) & 16383;
        ny = (player_y + hy * player_speed / 16) & 16383;
        for (i = 0; i < MAXE; i++)
            if (enemies[i].active &&
                near_pt(nx, ny, enemies[i].x, enemies[i].y, 62))
                player_speed = 0;
        if (player_speed) {
            player_x = nx;
            player_y = ny;
        }
    }
    if (fire_cool > 0) fire_cool--;
    if ((input & MOVE_FIRE) && !shell_active && !fire_cool) {
        int h = player_heading;
        if (damage_flags & DMG_CANNON)
            h = (h + ((rnd() & 3) - 1)) & 63;
        shell_active = 1;
        shell_x = (player_x + head_x(h) * 3) & 16383;
        shell_y = (player_y + head_y(h) * 3) & 16383;
        shell_vx = head_x(h) * 2;
        shell_vy = head_y(h) * 2;
        shell_life = 32;
        shell_drawn = 0;
        shots_fired++;
        sfx_start(1);
    }
}

static void step_shell(void)
{
    int i;
    if (!shell_active) return;
    shell_x = (shell_x + shell_vx) & 16383;
    shell_y = (shell_y + shell_vy) & 16383;
    if (--shell_life <= 0) {
        shell_active = 0;
        fire_cool = (damage_flags & DMG_CANNON) ? 42 : 14;
        return;
    }
    for (i = 0; i < MAXE; i++)
        if (enemies[i].active &&
            near_pt(shell_x, shell_y, enemies[i].x,
                    enemies[i].y, 56)) {
            shell_active = 0;
            fire_cool = (damage_flags & DMG_CANNON) ? 42 : 14;
            kill_enemy(i);
            return;
        }
}

static int se_dx, se_dy, se_dist;
static void step_enemy(int i)
{
    struct enemy *e = &enemies[i];
    int speed, cross;
#define dx se_dx
#define dy se_dy
#define dist se_dist
    if (!e->active) return;
    dx = wrap_diff(player_x, e->x);
    dy = wrap_diff(player_y, e->y);
    dist = dist_approx(dx, dy);
    /* rumo desejado: jogador; perto, tangente (orbita) */
    cross = dist < 330 ?
        dot64(dx, head_x(e->heading), dy, head_y(e->heading)) :
        dot64(dy, head_x(e->heading), -dx, head_y(e->heading));
    if (++e->turn_acc >= 3) {
        e->turn_acc = 0;
        if (cross > 12) e->heading = (e->heading + 1) & 63;
        else if (cross < -12) e->heading = (e->heading - 1) & 63;
    }
    speed = dist < 175 ? -2 : dist < 330 ? 2 :
            3 + (squad > 3) + (squad > 6);
    if (speed) {
        int nx = (e->x + head_x(e->heading) * speed / 16) & 16383;
        int ny = (e->y + head_y(e->heading) * speed / 16) & 16383;
        if (!near_pt(nx, ny, player_x, player_y, 62)) {
            e->x = nx;
            e->y = ny;
        }
    }
    if (e->fire_timer > 0) e->fire_timer--;
    if (!eshell_active[i] && !e->fire_timer && dist < 760 &&
        dist < visibility + 220 && !player_dead) {
        /* direcao do tiro: melhor rumo da tabela p/ o jogador,
         * com erro em degraus que diminui com o esquadrao */
        int h, best = -30000, bh = 0, err;
        for (h = 0; h < 64; h += 2) {
            int d = dot64(dx, head_x(h), dy, head_y(h));
            if (d > best) { best = d; bh = h; }
        }
        err = 7 - squad / 2;
        if (err < 1) err = 1;
        bh = (bh + ((rnd() & 15) - 8) * err / 8) & 63;
        eshell_active[i] = 1;
        eshell_x[i] = e->x;
        eshell_y[i] = e->y;
        eshell_vx[i] = head_x(bh) * 3 / 2;
        eshell_vy[i] = head_y(bh) * 3 / 2;
        eshell_life[i] = 58;
        eshell_drawn[i] = 0;
        e->fire_timer = 190 - (squad > 8 ? 70 : squad * 8) +
                        (rnd() & 63);
        sfx_start(5);
    }
}

#undef dx
#undef dy
#undef dist

static void step_eshell(int i)
{
    if (!eshell_active[i]) return;
    eshell_x[i] = (eshell_x[i] + eshell_vx[i]) & 16383;
    eshell_y[i] = (eshell_y[i] + eshell_vy[i]) & 16383;
    if (--eshell_life[i] <= 0) {
        eshell_active[i] = 0;
        return;
    }
    if (near_pt(eshell_x[i], eshell_y[i], player_x, player_y, 38)) {
        eshell_active[i] = 0;
        take_damage();
    }
}

static void step_clock_weather(void)
{
    int ph;
    if (++time_of_day >= 3600) {
        time_of_day = 0;
        day_count++;
        hud_dirty = 1;
    }
    ph = day_phase();
    if (ph != phase_now) {
        phase_now = ph;
        update_visibility();
        hud_dirty = 2;          /* 2 = repintar fundo tambem */
        if (ph == 3) sfx_start(7);
    }
    if (--weather_timer <= 0) {
        int w = rnd() & 3;
        if (w == weather) w = (w + 1) & 3;
        weather = w;
        weather_timer = 750 + ((rnd() & 255) << 1);
        update_visibility();
        hud_dirty = 2;
        sfx_start(7);
    }
}

static void step_game(int input)
{
    int i, want_active;
    if (invuln > 0) invuln--;
    if (expl_timer > 0) expl_timer--;
    if (banner_timer > 0) banner_timer--;
    step_clock_weather();
    step_player(input);
    step_shell();
    for (i = 0; i < MAXE; i++) {
        step_enemy(i);
        step_eshell(i);
    }
    want_active = squad >= 2 ? 3 : 2;
    if (spawn_timer > 0) spawn_timer--;
    if (to_spawn > 0 && enemy_active < want_active &&
        spawn_timer == 0 && !player_dead) {
        spawn_enemy();
        spawn_timer = 240;
    }
    sync_enemy0();
}

/* ---------------- desenho ---------------- */
static const unsigned char peaks[16] = {
    5, 13, 21, 10, 3, 16, 24, 11, 6, 19, 8, 22, 7, 14, 20, 5
};

/* fundo procedural num retangulo da janela (ceu, montanhas
 * com paralaxe, horizonte, chao, estrelas a noite) */
static void bg_rect(int x, int y, int w, int h)
{
    int x1 = x + w - 1, y1 = y + h - 1, sx;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > 127) x1 = 127;
    if (y1 > VIEW_H - 1) y1 = VIEW_H - 1;
    if (x1 < x || y1 < y) return;
    w = x1 - x + 1;
    if (y < HORIZON) {
        int hh = (y1 < HORIZON ? y1 : HORIZON - 1) - y + 1;
        rect_fast(x, y, w, hh,
                  weather == WX_FOG && day_phase() != 3 ?
                  COL_YELLOW : day_phase() == 0 ? COL_YELLOW :
                  day_phase() == 2 ? COL_RED : COL_BLUE);
        if (day_phase() == 3 && weather == WX_CLEAR)
            for (sx = x; sx <= x1; sx += 9)
                if (y <= (sx * 7 & 31) && (sx * 7 & 31) <= y1)
                    plot(sx, sx * 7 & 31, COL_YELLOW);
        for (sx = x & ~3; sx <= x1; sx += 4) {
            int idx = ((player_heading >> 2) + (sx >> 5)) & 15;
            int py = HORIZON - peaks[idx] -
                     ((peaks[(idx + 1) & 15] - peaks[idx]) *
                      (sx & 31) >> 5);
            if (py >= y && py <= y1)
                rect_fast(sx, py, 4, 1,
                          day_phase() == 2 ? COL_YELLOW : COL_RED);
        }
    }
    if (y1 >= HORIZON) {
        int yy = y < HORIZON ? HORIZON : y;
        rect_fast(x, yy, w, y1 - yy + 1,
                  weather == WX_SNOW ? COL_YELLOW : COL_GREEN);
        if (yy == HORIZON)
            rect_fast(x, HORIZON, w, 1, COL_YELLOW);
    }
    if (weather == WX_FOG && y <= HORIZON + 3 && y1 >= HORIZON - 4) {
        int fy = y < HORIZON - 4 ? HORIZON - 4 : y;
        int fh = (y1 > HORIZON + 3 ? HORIZON + 3 : y1) - fy + 1;
        rect_fast(x, fy, w, fh, COL_YELLOW);
    }
}

/* projecao: devolve fwd (distancia a frente) ou 0 se fora */
static int proj_fwd;
static int project(int wx, int wy, int z, int *sx, int *sy)
{
    int dx = wrap_diff(wx, player_x);
    int dy = wrap_diff(wy, player_y);
    int hx = head_x(player_heading), hy = head_y(player_heading);
    int fwd = dot64(dx, hx, dy, hy);
    int side = dot64(dy, hx, -dx, hy);
    proj_fwd = fwd;
    if (fwd < 26) return 0;
    if (side > 1200) side = 1200;
    if (side < -1200) side = -1200;
    *sx = 64 + (side >> 2) * 85 / (fwd >> 2);
    *sy = HORIZON + (26 - z) * 70 / fwd;
    return 1;
}

/* robo solido: esteiras, casco, torre e canhao, escala pela
 * distancia. Devolve a caixa desenhada. */
static void draw_enemy(struct enemy *e)
{
    int sx, sy, w, h, x, y;
    e->drawn = 0;
    if (!project(e->x, e->y, 0, &sx, &sy)) return;
    if (proj_fwd > visibility) return;
    w = 5200 / (proj_fwd + 40);
    if (w < 4) w = 4;
    if (w > 62) w = 62;
    h = (w >> 1) + (w >> 3);
    if (h < 3) h = 3;
    x = sx - w / 2;
    y = sy - h;
    if (x + w < 0 || x > 127 || y > VIEW_H - 1) return;
    if (y < 0) y = 0;
    rect_fast(x, sy - h / 3, w, h / 3 + 1, COL_RED);
    rect_fast(x + w / 8, y + h / 3, w - w / 4, h / 3, COL_RED);
    rect_fast(x + w / 4, y, w / 2, h / 3 + 1, COL_RED);
    if (w >= 14) {
        plot(x + 2, sy - 1, COL_YELLOW);
        plot(x + w - 3, sy - 1, COL_YELLOW);
        rect_fast(sx - 1, y + 1, 3, 2, COL_YELLOW);
        rect_fast(sx, y + h / 4, 1, h / 4 + 1, COL_YELLOW);
    }
    e->bx = x - 1;
    e->by = y - 1;
    e->bw = w + 2;
    e->bh = h + 3;
    e->drawn = 1;
}

static void draw_shell_dot(int wx, int wy, unsigned char c,
                           int *bx, int *by, int *drawn)
{
    int sx, sy, r;
    *drawn = 0;
    if (!project(wx, wy, 15, &sx, &sy)) return;
    if (proj_fwd > visibility + 120) return;
    r = proj_fwd < 260 ? 2 : 1;
    rect_fast(sx - r, sy - r, 2 * r + 1, 2 * r + 1, c);
    *bx = sx - 3;
    *by = sy - 3;
    *drawn = 1;
}

static void draw_explosion(void)
{
    int sx, sy, r;
    expl_drawn = 0;
    if (expl_timer <= 0) return;
    if (!project(expl_x, expl_y, 14, &sx, &sy)) return;
    if (proj_fwd > visibility + 200) return;
    r = (34 - expl_timer);
    if (r > 20) r = 20;
    rect_fast(sx - r, sy - r / 2, 2 * r, 2, COL_YELLOW);
    rect_fast(sx - r, sy + r / 2, 2 * r, 2, COL_RED);
    rect_fast(sx - r, sy - r / 2, 2, r, COL_RED);
    rect_fast(sx + r - 2, sy - r / 2, 2, r, COL_YELLOW);
    rect_fast(sx - 2, sy - 2, 5, 5, COL_YELLOW);
    expl_bx = sx - r - 2;
    expl_by = sy - r / 2 - 2;
    expl_bw = 2 * r + 5;
    expl_drawn = 1;
}

/* chuva/neve: pontos deterministicos caindo; apaga os de
 * ontem repintando o fundo no ponto */
static unsigned char wx_px[12], wx_py[12];
static int wx_drawn;
static void draw_weather_fx(void)
{
    int i;
    if (wx_drawn) {
        for (i = 0; i < 12; i++)
            bg_rect(wx_px[i], wx_py[i], 2, 3);
        wx_drawn = 0;
    }
    if (weather != WX_RAIN && weather != WX_SNOW) return;
    for (i = 0; i < 12; i++) {
        int x = (i * 37 + frame_no * 3) & 127;
        int y = (i * 29 + frame_no * (weather == WX_RAIN ? 9 : 3)) %
                VIEW_H;
        wx_px[i] = (unsigned char)x;
        wx_py[i] = (unsigned char)y;
        if (weather == WX_RAIN)
            rect_fast(x, y, 1, 4, COL_BLUE);
        else
            rect_fast(x, y, 2, 2, COL_YELLOW);
    }
    wx_drawn = 1;
}

static void draw_crosshair(void)
{
    unsigned char c = (damage_flags & DMG_CANNON) &&
                      (frame_no & 4) ? COL_RED : COL_YELLOW;
    rect_fast(52, HORIZON, 8, 1, c);
    rect_fast(69, HORIZON, 8, 1, c);
    rect_fast(64, HORIZON - 11, 1, 7, c);
    rect_fast(64, HORIZON + 5, 1, 7, c);
    plot(64, HORIZON, c);
}

/* aviso central (esquadrao fechado, clima, dano) */
static void draw_message(void)
{
    int code = player_dead ? 9 : (banner_timer > 0 ? 8 : 0);
    if (code != msg_code) {
        msg_code = code;
        bg_rect(0, 2, 128, 9);
        if (code) {
            const char *txt = code == 9 ? "TANQUE DESTRUIDO" :
                              "ESQUADRAO LIMPO - REPARO OK";
            int w = text_w(txt, 1) + 6;
            rect_fast((128 - w) / 2, 1, w, 9, COL_BLUE);
            draw_text_c(3, txt, COL_YELLOW, 1);
        }
    }
}

/* ---------------- painel (cockpit) ---------------- */
static const char *wx_name(void)
{
    if (weather == WX_FOG) return "NEBLINA";
    if (weather == WX_RAIN) return "CHUVA";
    if (weather == WX_SNOW) return "NEVE";
    return "LIMPO";
}

static void draw_radar(void)
{
    int i;
    rect_fast(5, 137, 38, 46, COL_GREEN);
    if (damage_flags & DMG_RADAR) {
        for (i = 0; i < 22; i++)
            plot(6 + (rnd() % 36), 138 + (rnd() % 44),
                 (i & 1) ? COL_YELLOW : COL_RED);
        draw_text(10, 160, "RADAR", COL_RED, 1);
        return;
    }
    rect_fast(24, 138, 1, 8, COL_YELLOW);
    rect_fast(23, 159, 3, 3, COL_YELLOW);
    for (i = 0; i < MAXE; i++) {
        int dx, dy, x, y;
        if (!enemies[i].active) continue;
        dx = wrap_diff(enemies[i].x, player_x);
        dy = wrap_diff(enemies[i].y, player_y);
        x = 24 + (dot64(dy, head_x(player_heading),
                        -dx, head_y(player_heading)) >> 5);
        y = 160 - (dot64(dx, head_x(player_heading),
                         dy, head_y(player_heading)) >> 5);
        if (x < 6) x = 6;
        if (x > 41) x = 41;
        if (y < 138) y = 138;
        if (y > 181) y = 181;
        rect_fast(x - 1, y - 1, 3, 3, COL_RED);
    }
}

static void txt_num(int x, int y, const char *t, int v, int d)
{
    draw_text(x, y, t, COL_YELLOW, 1);
    draw_num(x + text_w(t, 1) + 4, y, v, d, COL_YELLOW);
}

static void draw_dashboard(void)
{
    int i, mins;
    rect_fast(0, VIEW_H, 128, 64, COL_BLUE);
    rect_fast(0, VIEW_H, 128, 2, COL_YELLOW);
    rect_fast(4, 136, 40, 1, COL_YELLOW);
    rect_fast(4, 183, 40, 1, COL_YELLOW);
    rect_fast(4, 136, 1, 48, COL_YELLOW);
    rect_fast(43, 136, 1, 48, COL_YELLOW);
    draw_radar();
    draw_text(48, 132, "DANOS", COL_YELLOW, 1);
    for (i = 0; i < 4; i++) {
        int y = 140 + i * 8;
        draw_text(48, y, i == 0 ? "RAD" : i == 1 ? "CAN" :
                  i == 2 ? "EST" : "VID", COL_YELLOW, 1);
        rect_fast(62, y, 7, 5,
                  (damage_flags & (1 << i)) ? COL_RED : COL_GREEN);
    }
    draw_text(48, 174, wx_name(), COL_YELLOW, 1);
    txt_num(48, 182, "VIS", visibility, 4);
    txt_num(84, 132, "PTS", score, 5);
    txt_num(84, 142, "ESQ", squad, 2);
    txt_num(84, 152, "RESTAM", squad_left, 2);
    txt_num(84, 162, "DIA", day_count + 1, 2);
    mins = time_of_day * 2 / 5;
    draw_num(84, 176, mins / 60, 2, COL_YELLOW);
    draw_text(92, 176, ":", COL_YELLOW, 1);
    draw_num(96, 176, mins % 60, 2, COL_YELLOW);
    hud_dirty = 0;
}

static void render(void)
{
    int i;
    if (hud_dirty == 2) {
        bg_rect(0, 0, 128, VIEW_H);
        msg_code = -1;
        for (i = 0; i < MAXE; i++)
            enemies[i].drawn = eshell_drawn[i] = 0;
        shell_drawn = expl_drawn = wx_drawn = 0;
    }
    if ((damage_flags & DMG_VIDEO) && (frame_no & 3) == 0)
        bg_rect(0, (frame_no * 7) % 112, 128, 8);
    for (i = 0; i < MAXE; i++) {
        if (enemies[i].drawn) {
            bg_rect(enemies[i].bx, enemies[i].by,
                    enemies[i].bw, enemies[i].bh);
            enemies[i].drawn = 0;
        }
        if (eshell_drawn[i])
            bg_rect(eshell_bx[i], eshell_by[i], 7, 7);
    }
    if (shell_drawn) bg_rect(shell_bx, shell_by, 7, 7);
    if (expl_drawn) bg_rect(expl_bx, expl_by, expl_bw, expl_bw);
    for (i = 0; i < MAXE; i++) {
        if (enemies[i].active)
            draw_enemy(&enemies[i]);
        if (eshell_active[i])
            draw_shell_dot(eshell_x[i], eshell_y[i], COL_RED,
                           &eshell_bx[i], &eshell_by[i],
                           &eshell_drawn[i]);
        else
            eshell_drawn[i] = 0;
    }
    if (shell_active)
        draw_shell_dot(shell_x, shell_y, COL_YELLOW,
                       &shell_bx, &shell_by, &shell_drawn);
    else
        shell_drawn = 0;
    draw_explosion();
    draw_weather_fx();
    if (damage_flags & DMG_VIDEO)
        for (i = 0; i < 12; i++)
            plot(rnd() & 127, rnd() % VIEW_H,
                 (i & 1) ? COL_YELLOW : COL_RED);
    draw_crosshair();
    draw_message();
    if (hud_dirty || (frame_no & 31) == 0)
        draw_dashboard();
    else if ((frame_no & 7) == 0)
        draw_radar();
    frames_rendered++;
}

static int play_game(void)
{
    unsigned int last_ticks;
    player_x = player_y = 8192;
    player_heading = 48;
    player_speed = 0;
    player_dead = 0;
    invuln = 60;
    damage_flags = 0;
    squad = 1;
    to_spawn = 12;
    spawn_timer = 0;
    banner_timer = 0;
    weather = WX_CLEAR;
    weather_timer = 900;
    time_of_day = 1200;         /* 8h da manha do 1o dia */
    day_count = 0;
    phase_now = day_phase();
    update_visibility();
    shell_active = 0;
    expl_timer = 0;
    msg_code = -1;
    wx_drawn = 0;
    memset(enemies, 0, sizeof(enemies));
    memset(eshell_active, 0, sizeof(eshell_active));
    memset(eshell_drawn, 0, sizeof(eshell_drawn));
    spawn_enemy();
    spawn_enemy();
    spawn_timer = 240;
    sync_enemy0();
    bg_rect(0, 0, 128, VIEW_H);
    hud_dirty = 1;
    render();
    last_ticks = ticks;
    for (;;) {
        int input, dt, s;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 10) dt = 10;
        input = read_input();
        for (s = 0; s < dt; s++)
            step_game(input);
        frame_no++;
        render();
        sfx_tick(dt, player_speed != 0 && !player_dead);
        if (player_dead && expl_timer <= 0)
            return 0;
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo ---------------- */

static void draw_title(void)
{
    rect_fast(0, 0, 128, 118, COL_BLUE);
    rect_fast(0, 118, 128, 74, COL_GREEN);
    rect_fast(0, 118, 128, 2, COL_YELLOW);
    draw_text_c(10, "ROBOT", COL_YELLOW, 4);
    draw_text_c(34, "TANK", COL_RED, 4);
    draw_text_c(58, "MC-1000", COL_YELLOW, 2);
    /* robo solido */
    rect_fast(34, 100, 60, 12, COL_RED);
    rect_fast(41, 88, 46, 12, COL_RED);
    rect_fast(49, 76, 30, 13, COL_RED);
    rect_fast(62, 78, 5, 4, COL_YELLOW);
    rect_fast(64, 84, 2, 26, COL_YELLOW);
    draw_text_c(126, "ESQUADROES DE 12 ROBOS", COL_YELLOW, 1);
    draw_text_c(134, "DIA NOITE E CLIMA CONTRA VOCE", COL_YELLOW, 1);
    draw_text_c(142, "RADAR CANHAO ESTEIRAS E VIDEO",
                COL_YELLOW, 1);
    draw_text_c(150, "REPARO AO FECHAR O ESQUADRAO", COL_YELLOW, 1);
    if (hi_score > 0) {
        draw_text(34, 160, "RECORDE", COL_YELLOW, 1);
        draw_num(64, 160, hi_score, 6, COL_YELLOW);
    }
}

static void blink_wait(int y, const char *prompt, unsigned char bg)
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
            rect_fast(4, y, 120, 7, bg);
            if ((frame_no >> 4) & 1)
                draw_text_c(y, prompt, COL_YELLOW, 1);
        }
    }
}

static void title_screen(void)
{
    draw_title();
    blink_wait(176, "M TECLADO - FOGO JOYSTICK", COL_GREEN);
    control_joystick_mode = input_fire_joy && !input_fire_key;
    rng_state ^= (unsigned int)ticks;
    ay_init();
}

static void game_over_screen(void)
{
    int i;
    for (i = 0; i < 30; i++) {
        frame_wait();
        sfx_tick(1, 0);
    }
    ay_init();
    rect_fast(14, 44, 100, 84, COL_BLUE);
    rect_fast(14, 44, 100, 2, COL_YELLOW);
    rect_fast(14, 126, 100, 2, COL_YELLOW);
    rect_fast(14, 44, 2, 84, COL_YELLOW);
    rect_fast(112, 44, 2, 84, COL_YELLOW);
    draw_text_c(54, "FIM DE JOGO", COL_RED, 2);
    txt_num(30, 76, "PONTOS", score, 5);
    txt_num(30, 86, "RECORDE", hi_score, 5);
    txt_num(30, 96, "DIAS", day_count + 1, 2);
    txt_num(30, 106, "ESQUADRAO", squad, 2);
    blink_wait(116, "FOGO VOLTA", COL_BLUE);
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
    memset((void *)page, 0xFF, 256); /* musica/shape desligados */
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
    hi_score = 0;
    rng_state = 0x51A7;
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, 0x98);           /* MC6847 CG6, CSS=0 */
    ay_init();
    *(unsigned char *)0x0038 = 0xC3;
    *(unsigned int *)0x0039 = (unsigned int)tick_isr;
    ticks = 0;
    frame_deadline = 0;
    __asm__("\tei\n");
    for (;;) {
        title_screen();
        score = 0;
        kills = 0;
        shots_fired = 0;
        mirror_score();
        play_game();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

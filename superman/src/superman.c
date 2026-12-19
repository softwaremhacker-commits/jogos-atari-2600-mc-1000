/*
 * SUPERMAN MC-1000 - porte homebrew para o CCE MC-1000
 * ----------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica de missao na
 * cidade: Lex Luthor explodiu a ponte; Clark Kent troca de
 * roupa na cabine telefonica do Planeta Diario, voa pelas
 * telas ligadas da cidade (metro como atalho), captura Lex
 * e os 5 bandidos e leva um a um para a cadeia, recolhe as
 * 3 pecas da ponte e as instala no rio, foge da kriptonita
 * (que tira os poderes ate o beijo da Lois restaurar) e o
 * relogio conta o tempo da missao. Cumpridas as tarefas,
 * volte a ser Clark no Planeta Diario para encerrar.
 * Nenhum codigo, desenho, mapa ou som do cartucho original
 * nem arte da DC foi copiada; cidade, desenhos e sons sao
 * originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado do Adventure MC-1000 (publicado), que
 * veio do Freeway v2 / HERO / River Raid:
 *  - Modo de jogo: fita principal -subtype=gaming (TLOAD,
 *    origem 0x0100, entrada 0x0200), pagina 0x0100-0x01FF
 *    reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB, IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde, amarelo, azul, vermelho).
 *    CG6 e deliberado e sem duvida real contra RG6/HGR
 *    256x192 de 2 cores: aqui a cor E a leitura do jogo -
 *    uniforme azul, capa vermelha, cinto amarelo, kriptonita
 *    verde, rio azul, cabine vermelha e Lex de verde; em
 *    2 cores o heroi, a kriptonita e o rio se confundiriam
 *    e a cidade viraria silhueta. A resolucao menor nao
 *    prejudica: as telas sao quarteiroes grandes e legiveis.
 *  - Desenho incremental: apaga so a caixa das entidades
 *    restaurando o fundo; troca de tela redesenha a cena.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o
 *    modo: fogo = joystick (Q eletrico = baixo); M/espaco =
 *    teclado (Q sobe, A desce, O/P lados, M/espaco acao).
 *  - IRQ propria de 368 Hz so contando ticks; quadro de
 *    ~20 fps (18 ticks) com compensacao por dt.
 *
 * Cidade: 12 telas em grade 4x3 ligadas pelas ruas (sem
 * volta pelas bordas), 3 estacoes de metro ligadas em ciclo,
 * cadeia, ponte sobre o rio e Planeta Diario com a cabine.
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

#define HUD_H       24
#define PLAY_Y0     24
#define NROOMS      12
#define NBAND       6
#define NPIECE      3
#define FORM_CLARK  0
#define FORM_SUPER  1
#define FORM_WEAK   2

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* estado exposto (o smoke test le pelo .map) */
int hero_x, hero_y;
int room;
int form;               /* 0 Clark 1 Superman 2 sem poderes */
int carrying;           /* -1 nada, 0..5 bandido, 10..12 peca */
int captured;           /* bandidos ja na cadeia (0..6) */
int bridge_done;        /* pecas instaladas (0..3) */
int elapsed_sec;        /* relogio da missao, em segundos */
int score;
int win_flag;
int level;
int transforms;
int subway_trips;
int krypt_hits;
int kisses;
int lois_room, lois_x, lois_y;
int krypt_room[2], krypt_x[2], krypt_y[2];

struct bandit { int room, x, y, state, timer, dir; };
/* state: 0 solto 1 carregado 2 na cadeia; o 5 e o Lex */
struct bandit bandits[NBAND];
struct piece { int room, x, y, state, lock; };
/* state: 0 no chao 1 carregada 2 instalada */
struct piece pieces[NPIECE];

static int hi_score;
static int frame_no;
static unsigned int rng_state;

static int rand16(void)
{
    rng_state += 0x9E37U;
    rng_state ^= rng_state << 5;
    return (int)((rng_state >> 8) & 0x7FFF);
}

/* rect_fast em assembly, reaproveitado do Freeway v2 */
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

static void plot(int x, int y, unsigned char c)
{
    rect_fast(x, y, 1, 1, c);
}

/* ---------------- fonte 3x5 original ---------------- */
static const char font_chars[] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVYZ-!WX:/";
static const unsigned int font_bits[] = {
    0x0000, 0x7B6F, 0x2C97, 0x62A7, 0x628E, 0x5BC9, 0x798E, 0x39AA, 0x7292, 0x2AAA, 0x2ACE, 0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396A, 0x5BED, 0x7497, 0x126A, 0x5BAD, 0x4927, 0x5FED, 0x5F6D, 0x2B6A, 0x6BA4, 0x2B73, 0x6BAD, 0x388E, 0x7492, 0x5B6F, 0x5B6A, 0x5A92, 0x72A7, 0x01C0, 0x2482, 0x5b7d, 0x5aad, 0x410, 0x12a4
};

static int dt_x, dt_y, dt_r, dt_col, dt_scale;
static unsigned int dt_mask;
static unsigned char dt_c;
static const char *dt_s;
static int dt_gi;
static char dn_buf[6];
static int dn_i;

static void draw_text(int x, int y, const char *str,
                      unsigned char c, int scale)
{
    dt_x = x; dt_y = y; dt_s = str; dt_c = c; dt_scale = scale;
    for (; *dt_s; dt_s++) {
        dt_gi = 0;
        while (font_chars[dt_gi] && font_chars[dt_gi] != *dt_s)
            dt_gi++;
        dt_mask = 0x4000;
        for (dt_r = 0; dt_r < 5; dt_r++)
            for (dt_col = 0; dt_col < 3; dt_col++, dt_mask >>= 1)
                if (font_bits[dt_gi] & dt_mask) {
                    if (dt_scale == 1)
                        plot(dt_x + dt_col, dt_y + dt_r, dt_c);
                    else
                        rect_fast(dt_x + dt_col * dt_scale,
                                  dt_y + dt_r * dt_scale,
                                  dt_scale, dt_scale, dt_c);
                }
        dt_x += dt_scale << 2;
    }
}

static void draw_text_c(int y, const char *str, unsigned char c,
                        int scale)
{
    draw_text((128 - ((int)strlen(str) * 4 * scale - scale)) >> 1,
              y, str, c, scale);
}

static void draw_num(int x, int y, int value, int digits,
                     unsigned char c)
{
    for (dn_i = digits - 1; dn_i >= 0; dn_i--) {
        dn_buf[dn_i] = (char)('0' + value % 10);
        value /= 10;
    }
    dn_buf[digits] = 0;
    draw_text(x, y, dn_buf, c, 1);
}

struct txt { unsigned char x, y, c, scale; const char *s; };
static const struct txt *dt_t;
static int dt_n;

static void draw_texts(const struct txt *t, int n)
{
    dt_t = t;
    for (dt_n = n; dt_n > 0; dt_n--, dt_t++) {
        if (dt_t->x == 255)
            draw_text_c(dt_t->y, dt_t->s, dt_t->c, dt_t->scale);
        else
            draw_text(dt_t->x, dt_t->y, dt_t->s, dt_t->c,
                      dt_t->scale);
    }
}

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: morte/mordida.
 * Mixer 0x5C: IOA saida, IOB entrada, tom A ligado, ruido
 * so no C; a varredura reescreve o mesmo valor no reg7. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 pega/beijo 2 transforma/ponte 3 kriptonita 4 vitoria
                           5 solta 6 captura/cadeia 7 metro/negado */

static void ay_write(unsigned char reg, unsigned char val)
{
    z80_outp(0x20, reg);
    z80_outp(0x60, val);
}

static void ay_tone(int chan, int period, int vol)
{
    ay_write((unsigned char)(chan * 2),
             (unsigned char)(period & 0xFF));
    ay_write((unsigned char)(chan * 2 + 1),
             (unsigned char)((period >> 8) & 0x0F));
    ay_write((unsigned char)(8 + chan), (unsigned char)vol);
}

static void ay_noise(int period, int vol)
{
    ay_write(6, (unsigned char)(period & 0x1F));
    ay_write(10, (unsigned char)vol);
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_tone(1, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void ay_init(void)
{
    ay_write(7, AY_MIXER);
    sound_off();
}

static void sfx_start(int kind)
{
    if (sfx_frames > 0 && (sfx_kind == 3 || sfx_kind == 4) &&
        kind != 4)
        return;
    static const unsigned char dur[8] =
        {0, 8, 30, 36, 90, 7, 24, 7};
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static const int sfx_base[8] =
    {0, 108, 140, 686, 60, 256, 618, 70};
static const signed char sfx_slope[8] =
    {0, 14, 4, -16, 2, -18, -22, 0};
static const unsigned char sfx_vol_tab[8] =
    {0, 10, 11, 12, 11, 10, 12, 8};

static void sfx_tick(int dt)
{
    int period;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    period = sfx_kind == 7 ? ((sfx_frames & 2) ? 70 : 95)
             : sfx_base[sfx_kind] + sfx_slope[sfx_kind] * sfx_frames;
    ay_tone(0, sfx_frames <= 0 ? 0 : period,
            sfx_frames <= 0 ? 0 : sfx_vol_tab[sfx_kind]);
    if ((sfx_kind == 3 || sfx_kind == 6) && sfx_frames > 0)
        ay_noise(7, 12);
    else
        ay_noise(16, 0);
}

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
static int ri_input;
static unsigned char ri_y1;
static const unsigned char *ri_kp;

static int read_input(void)
{
    static const unsigned char keys[12] = {
        0x7F, 0x02, MOVE_LEFT,      /* O */
        0xFE, 0x04, MOVE_RIGHT,     /* P */
        0xDF, 0x02, MOVE_FIRE,      /* M */
        0xEF, 0x08, MOVE_FIRE       /* espaco */
    };
    ri_input = 0;
    ri_y1 = scan_line(0xFD);
    if (ri_y1 & 0x02) ri_input |= MOVE_UP;   /* joystick sobe ou I */
    if (ri_y1 & 0x04)                /* Q = desce do joystick */
        ri_input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (ri_y1 & 0x01) ri_input |= MOVE_DOWN; /* A */
    if (ri_y1 & 0x08) ri_input |= MOVE_LEFT; /* joystick esq ou Y */
    if (ri_y1 & 0x10) ri_input |= MOVE_RIGHT;/* joystick dir ou 1 */
    input_fire_joy = (ri_y1 & 0x20) != 0;   /* fogo ou 9 */
    if (input_fire_joy) ri_input |= MOVE_FIRE;
    input_fire_key = 0;
    for (ri_kp = keys; ri_kp < keys + 12; ri_kp += 3)
        if (scan_line(ri_kp[0]) & ri_kp[1]) {
            ri_input |= ri_kp[2];
            if (ri_kp[2] == MOVE_FIRE)
                input_fire_key = 1;
        }
    if (input_fire_key) ri_input |= MOVE_FIRE;
    return ri_input;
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

static unsigned int fw_guard;

static void frame_wait(void)
{
    fw_guard = 0;
    next_frame += 18;                   /* ~20 fps */
    if ((int)(ticks - next_frame) > 18)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0) {
        if (++fw_guard > 20000U) {
            next_frame = ticks;
            break;
        }
    }
}

/* ---------------- a cidade: 12 telas 4x3 ----------------
 *  0 PLANETA   1 CENTRO*   2 PONTE     3 LESTE
 *  4 OESTE*    5 PARQUE    6 CADEIA    7 PORTO
 *  8 SUL       9 METRO SUL* 10 PRACA   11 ESCONDERIJO
 *  * estacao de metro (ciclo 1 -> 4 -> 9 -> 1)
 * Saidas N,S,E,O (-1 = fim da cidade, sem volta). */
static const signed char exits_tab[NROOMS][4] = {
    {-1, 4, 1,-1}, {-1, 5, 2, 0}, {-1, 6, 3, 1}, {-1, 7,-1, 2},
    { 0, 8, 5,-1}, { 1, 9, 6, 4}, { 2,10, 7, 5}, { 3,11,-1, 6},
    { 4,-1, 9,-1}, { 5,-1,10, 8}, { 6,-1,11, 9}, { 7,-1,-1,10}
};
static const char *room_names[NROOMS] = {
    "PLANETA", "CENTRO", "PONTE", "LESTE",
    "OESTE", "PARQUE", "CADEIA", "PORTO",
    "SUL", "METRO SUL", "PRACA", "ESCOND"
};
/* predios dos quarteiroes (x,y,w,h); ruas em cruz no meio:
 * vertical x52..75, horizontal y96..119 */
static const unsigned char blocks[4][4] = {
    {8,32,36,56}, {84,32,36,56}, {8,128,36,56}, {84,128,36,56}
};

static int hud_dirty;
static int prev_input;
static int face_left;
static int immune_timer;    /* folga apos o beijo p/ fugir */
static int kiss_cooldown;
static int second_acc;

static void mirror_score(void)
{
    int a = score / 10, b = hi_score / 10;
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(a > 255 ? 255 : a);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(b > 255 ? 255 : b);
}

static void add_score(int points)
{
    score += points;
    if (score > 30000)
        score = 30000;
    hud_dirty = 1;
    mirror_score();
}

static int overlap(int x, int y, int w, int h,
                   int x2, int y2, int w2, int h2)
{
    return x < x2 + w2 && x2 < x + w && y < y2 + h2 && y2 < y + h;
}

static int hero_overlap(int x, int y, int w, int h)
{
    return overlap(hero_x, hero_y, 11, 17, x, y, w, h);
}

static int is_station(int r)
{
    return r == 1 || r == 4 || r == 9;
}

static int station_next(int r)
{
    return r == 1 ? 4 : r == 4 ? 9 : 1;
}

/* ---------------- desenho do fundo ---------------- */

static int clip_x, clip_y, clip_w, clip_h;

static void rect_clip(int x, int y, int w, int h, unsigned char c)
{
    int x2, y2;
    x2 = x + w; y2 = y + h;
    if (x < clip_x) x = clip_x;
    if (y < clip_y) y = clip_y;
    if (x2 > clip_x + clip_w) x2 = clip_x + clip_w;
    if (y2 > clip_y + clip_h) y2 = clip_y + clip_h;
    if (x2 > x && y2 > y)
        rect_fast(x, y, x2 - x, y2 - y, c);
}

/* retangulos em tabela (x,y,w,h,cor; cor 4 = cor passada) */
struct rct { unsigned char x, y, w, h, c; };
static const struct rct *rt_p;
static int rt_i, rt_x, rt_y, rt_col;

static void draw_rcts(int x, int y, const struct rct *tab, int n,
                      int col)
{
    rt_x = x; rt_y = y; rt_col = col; rt_p = tab;
    for (rt_i = 0; rt_i < n; rt_i++, rt_p++)
        rect_fast(rt_x + rt_p->x, rt_y + rt_p->y, rt_p->w, rt_p->h,
                  rt_p->c == 4 ? rt_col : rt_p->c);
}

static void draw_rcts_clip(const struct rct *tab, int n)
{
    rt_p = tab;
    for (rt_i = 0; rt_i < n; rt_i++, rt_p++)
        rect_clip(rt_p->x, rt_p->y, rt_p->w, rt_p->h, rt_p->c);
}

static int bg_i, bg_j, bg_k;
static const unsigned char *bg_b;

static void draw_building(int x, int y, int w, int h,
                          unsigned char c)
{
    if (x + w <= clip_x || x >= clip_x + clip_w ||
        y + h <= clip_y || y >= clip_y + clip_h)
        return;                     /* fora do recorte: nem olha */
    rect_clip(x, y, w, h, c);
    rect_clip(x, y, w, 4, COL_YELLOW);          /* telhado */
    for (bg_j = y + 8; bg_j < y + h - 4; bg_j += 10)
        if (bg_j + 5 > clip_y && bg_j < clip_y + clip_h)
            for (bg_k = x + 4; bg_k < x + w - 4; bg_k += 9)
                if (bg_k + 4 > clip_x && bg_k < clip_x + clip_w)
                    rect_clip(bg_k, bg_j, 4, 5,
                              ((bg_j + bg_k) & 8) ? COL_YELLOW
                                                  : COL_BLUE);
}

static void bg_paint(void)
{
    /* chao e ruas em cruz */
    rect_clip(0, PLAY_Y0, 128, 168, COL_GREEN);
    if (room == 5) {                            /* parque */
        rect_clip(0, PLAY_Y0, 128, 168, COL_YELLOW);
        rect_clip(52, PLAY_Y0, 24, 168, COL_GREEN);
        rect_clip(0, 96, 128, 24, COL_GREEN);
    } else {
        rect_clip(52, PLAY_Y0, 24, 168, COL_YELLOW);
        rect_clip(0, 96, 128, 24, COL_YELLOW);
        for (bg_i = PLAY_Y0 + 4; bg_i < 192; bg_i += 14)
            if (bg_i + 7 > clip_y && bg_i < clip_y + clip_h)
                rect_clip(62, bg_i, 4, 7, COL_BLUE);    /* faixa */
        if (110 > clip_y && 106 < clip_y + clip_h)
            for (bg_i = 4; bg_i < 128; bg_i += 14)
                if (bg_i + 7 > clip_x && bg_i < clip_x + clip_w)
                    rect_clip(bg_i, 106, 7, 4, COL_BLUE);
    }
    if (room == 2) {                            /* rio e ponte */
        rect_clip(54, PLAY_Y0, 20, 168, COL_BLUE);
        for (bg_i = PLAY_Y0 + 6; bg_i < 192; bg_i += 18) {
            rect_clip(58, bg_i, 6, 2, COL_YELLOW);
            rect_clip(66, bg_i + 8, 6, 2, COL_GREEN);
        }
        {   static const struct rct deck[] = {
                {0,100,54,16,COL_RED},{74,100,54,16,COL_RED},
                {0,100,128,3,COL_YELLOW},{0,113,128,3,COL_YELLOW}
            };
            draw_rcts_clip(deck, 4);
        }
        for (bg_i = 0; bg_i < 3; bg_i++)        /* vao das 3 pecas */
            if (bg_i < bridge_done) {
                rect_clip(54 + bg_i * 7, 100, 7, 16, COL_RED);
                rect_clip(54 + bg_i * 7, 100, 7, 3, COL_YELLOW);
                rect_clip(54 + bg_i * 7, 113, 7, 3, COL_YELLOW);
                rect_clip(56 + bg_i * 7, 105, 3, 3, COL_BLUE);
            }
        return;
    }
    if (room == 5) {                            /* arvores */
        for (bg_i = 0; bg_i < 4; bg_i++) {
            bg_b = blocks[bg_i];
            rect_clip(bg_b[0] + 14, bg_b[1] + 30, 5, 18, COL_RED);
            rect_clip(bg_b[0] + 2, bg_b[1] + 4, 32, 28, COL_GREEN);
            rect_clip(bg_b[0] + 8, bg_b[1], 20, 8, COL_GREEN);
        }
        return;
    }
    /* quarteiroes com predios */
    for (bg_i = 0; bg_i < 4; bg_i++) {
        if (room == 0 && bg_i < 2) continue;    /* Planeta ocupa o norte */
        if (room == 6 && bg_i < 2) continue;    /* cadeia ocupa o norte */
        if (is_station(room) && bg_i == 3) continue; /* boca do metro */
        bg_b = blocks[bg_i];
        draw_building(bg_b[0], bg_b[1], bg_b[2], bg_b[3],
                      (unsigned char)(((room + bg_i) & 1) ?
                                      COL_RED : COL_BLUE));
    }
    if (room == 0) {                            /* Planeta Diario */
        draw_building(28, 30, 72, 58, COL_BLUE);
        {   static const struct rct planet[] = {
                {56,32,16,16,COL_YELLOW},{56,38,16,3,COL_BLUE},
                {62,32,3,16,COL_BLUE},
                {14,92,16,28,COL_RED},{17,96,10,16,COL_BLUE},
                {17,96,10,3,COL_YELLOW},{14,92,16,3,COL_YELLOW}
            };                      /* globo + cabine telefonica */
            draw_rcts_clip(planet, 7);
        }
    }
    if (room == 6) {                            /* cadeia */
        draw_building(24, 30, 80, 58, COL_BLUE);
        for (bg_i = 0; bg_i < 6; bg_i++) {      /* celas c/ presos */
            rect_clip(30 + bg_i * 12, 52, 10, 24, COL_GREEN);
            for (bg_j = 0; bg_j < 3; bg_j++)
                rect_clip(31 + bg_i * 12 + bg_j * 3, 52, 2, 24,
                          COL_YELLOW);
            if (bg_i < captured) {
                rect_clip(33 + bg_i * 12, 58, 5, 5, COL_YELLOW);
                rect_clip(33 + bg_i * 12, 64, 5, 8, COL_RED);
            }
        }
        rect_clip(52, 84, 24, 6, COL_YELLOW);   /* porta de entrega */
    }
    if (room == 11)                             /* esconderijo do Lex */
        rect_clip(88, 36, 28, 10, COL_GREEN);
    if (is_station(room)) {                     /* boca do metro */
        rect_clip(88, 132, 32, 40, COL_BLUE);
        for (bg_i = 0; bg_i < 4; bg_i++)
            rect_clip(92, 140 + bg_i * 8, 24, 4, COL_YELLOW);
        rect_clip(98, 124, 12, 10, COL_RED);    /* placa */
        rect_clip(101, 126, 6, 6, COL_YELLOW);
    }
}

static void bg_rect(int x, int y, int w, int h)
{
    clip_x = x; clip_y = y; clip_w = w; clip_h = h;
    bg_paint();
}

static void draw_clock(void)
{
    rect_fast(0, 0, 52, 8, COL_BLUE);
    draw_text(2, 1, "TEMPO", COL_GREEN, 1);
    draw_num(24, 1, elapsed_sec / 60, 2, COL_YELLOW);
    draw_text(32, 1, ":", COL_YELLOW, 1);
    draw_num(36, 1, elapsed_sec % 60, 2, COL_YELLOW);
}

static void draw_hud(void)
{
    static const struct txt labels[] = {
        {56,1,COL_GREEN,1,"PONTOS"}, {2,9,COL_GREEN,1,"BANDIDOS"},
        {40,9,COL_GREEN,1,"/6"}, {56,9,COL_GREEN,1,"PONTE"},
        {82,9,COL_GREEN,1,"/3"}
    };
    const char *st;
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    draw_texts(labels, 5);
    draw_clock();
    draw_num(82, 1, score, 5, COL_YELLOW);
    draw_num(36, 9, captured, 1, COL_YELLOW);
    draw_num(78, 9, bridge_done, 1, COL_YELLOW);
    if (captured >= 6 && bridge_done >= 3)
        draw_text(2, 17, "VOLTE AO PLANETA!", COL_RED, 1);
    else
        draw_text(2, 17, room_names[room], COL_GREEN, 1);
    st = form == FORM_SUPER ? "SUPERMAN" :
         form == FORM_WEAK ? "SEM PODER" : "CLARK";
    draw_text(126 - ((int)strlen(st) * 4 - 1), 17, st,
              form == FORM_WEAK ? COL_GREEN : COL_YELLOW, 1);
    hud_dirty = 0;
}

/* ---------------- desenhos originais ---------------- */

static const struct rct hero_clark[] = {
    {2,5,7,6,COL_BLUE},{5,5,2,6,COL_RED},
    {2,11,3,5,COL_BLUE},{6,11,3,5,COL_BLUE}
};
static const struct rct hero_super[] = {
    {2,5,7,5,COL_BLUE},{4,6,3,3,COL_YELLOW},
    {2,10,7,2,COL_YELLOW},{2,12,3,3,COL_BLUE},
    {6,12,3,3,COL_BLUE},{2,15,3,2,COL_RED},{6,15,3,2,COL_RED}
};

static void draw_hero(void)
{
    if (form != FORM_CLARK)                     /* capa */
        rect_fast(face_left ? hero_x + 9 : hero_x - 5,
                  hero_y + 4, 6, 13, COL_RED);
    rect_fast(hero_x + 3, hero_y, 5, 5,
              form == FORM_WEAK ? COL_GREEN : COL_YELLOW);
    rect_fast(hero_x + 3, hero_y, 5, 2, COL_RED);
    if (form == FORM_CLARK)
        draw_rcts(hero_x, hero_y, hero_clark, 4, 0);
    else
        draw_rcts(hero_x, hero_y, hero_super, 7, 0);
}

static const unsigned char bandit_col[NBAND] = {
    COL_RED, COL_GREEN, COL_YELLOW, COL_RED, COL_GREEN, COL_GREEN
};
static const struct rct bandit_tab[] = {
    {3,2,5,5,COL_YELLOW},{2,7,7,5,4},
    {2,12,3,4,COL_BLUE},{6,12,3,4,COL_BLUE}
};

static void draw_bandit(int i, int x, int y)
{
    draw_rcts(x, y, bandit_tab, 4, bandit_col[i]);
    if (i != 5)                                 /* Lex e careca */
        rect_fast(x + 2, y, 7, 3, COL_BLUE);    /* chapeu */
}

static const struct rct lois_tab[] = {
    {3,0,5,6,COL_YELLOW},{2,0,7,3,COL_RED},{2,6,7,6,COL_YELLOW},
    {3,12,2,4,COL_YELLOW},{6,12,2,4,COL_YELLOW}
};
static const struct rct piece_tab[] = {
    {0,2,14,7,COL_YELLOW},{0,2,14,2,COL_RED},
    {2,5,2,2,COL_BLUE},{6,5,2,2,COL_BLUE},{10,5,2,2,COL_BLUE}
};
static const struct rct krypt_tab[] = {
    {4,0,3,3,COL_GREEN},{2,3,7,4,COL_GREEN},
    {4,7,3,3,COL_GREEN},{5,3,2,4,COL_YELLOW}
};

static void draw_lois(int x, int y)
{
    draw_rcts(x, y, lois_tab, 5, 0);
}

static void draw_piece(int x, int y)
{
    draw_rcts(x, y, piece_tab, 5, 0);
}

static void draw_krypt(int x, int y)
{
    draw_rcts(x, y, krypt_tab, 4, 0);
    if (frame_no & 4)
        rect_fast(x, y + 1, 2, 2, COL_YELLOW);  /* brilho */
}

/* posicoes do quadro anterior (apagar incremental) */
static int old_hero_x, old_hero_y, old_room;
static int old_band_x[NBAND], old_band_y[NBAND], old_band_room[NBAND];
static int old_lois_x, old_lois_y, old_lois_room;
static int old_krypt_x[2], old_krypt_y[2], old_krypt_room[2];

static int ee_i;

static void erase_entities(void)
{
    if (old_room != room)
        return;
    bg_rect(old_hero_x - 7, old_hero_y - 2, 26, 34);
    if (old_lois_room == room)
        bg_rect(old_lois_x - 1, old_lois_y - 1, 13, 18);
    for (ee_i = 0; ee_i < NBAND; ee_i++)
        if (old_band_room[ee_i] == room &&
            bandits[ee_i].state != 2)
            bg_rect(old_band_x[ee_i] - 1, old_band_y[ee_i] - 1,
                    13, 18);
    for (ee_i = 0; ee_i < 2; ee_i++)
        if (old_krypt_room[ee_i] == room)
            bg_rect(old_krypt_x[ee_i] - 1, old_krypt_y[ee_i] - 1,
                    13, 12);
}

static int de_i;

static void draw_entities(void)
{
    for (de_i = 0; de_i < NPIECE; de_i++)
        if (pieces[de_i].state == 0 && pieces[de_i].room == room)
            draw_piece(pieces[de_i].x, pieces[de_i].y);
    for (de_i = 0; de_i < 2; de_i++) {
        if (krypt_room[de_i] == room)
            draw_krypt(krypt_x[de_i], krypt_y[de_i]);
        old_krypt_x[de_i] = krypt_x[de_i];
        old_krypt_y[de_i] = krypt_y[de_i];
        old_krypt_room[de_i] = krypt_room[de_i];
    }
    if (lois_room == room)
        draw_lois(lois_x, lois_y);
    old_lois_x = lois_x; old_lois_y = lois_y;
    old_lois_room = lois_room;
    for (de_i = 0; de_i < NBAND; de_i++) {
        if (bandits[de_i].state == 0 && bandits[de_i].room == room)
            draw_bandit(de_i, bandits[de_i].x, bandits[de_i].y);
        old_band_x[de_i] = bandits[de_i].x;
        old_band_y[de_i] = bandits[de_i].y;
        old_band_room[de_i] = bandits[de_i].state == 1 ? room
                                                       : bandits[de_i].room;
    }
    if (carrying >= 0 && carrying < NBAND)
        draw_bandit(carrying, hero_x, hero_y + 17);
    else if (carrying >= 10)
        draw_piece(hero_x - 2, hero_y + 17);
    draw_hero();
    old_hero_x = hero_x; old_hero_y = hero_y; old_room = room;
}

static void draw_room_full(void)
{
    bg_rect(0, PLAY_Y0, 128, 168);
    draw_entities();
    hud_dirty = 1;
}

/* ---------------- colisao e movimento ---------------- */

static int co_i;
static const unsigned char *co_b;

/* predios/rio barram quem anda; Superman voa por cima */
static int blocks_hit(int x, int y, int shrink)
{
    for (co_i = 0; co_i < 4; co_i++) {
        if ((room == 0 || room == 6) && co_i < 2) continue;
        if (is_station(room) && co_i == 3) continue;
        co_b = blocks[co_i];
        if (overlap(x, y, 11, 17, co_b[0], co_b[1] + shrink,
                    co_b[2], co_b[3] - shrink * 2))
            return 1;
    }
    return 0;
}

static int collides(int x, int y)
{
    if (form == FORM_SUPER)
        return 0;
    if (room == 2)
        return overlap(x, y, 11, 17, 54, PLAY_Y0, 20, 168) &&
               !(bridge_done >= 3 && y >= 96 && y <= 104);
    if (room == 0 && overlap(x, y, 11, 17, 28, 30, 72, 58))
        return 1;
    if (room == 6 && overlap(x, y, 11, 17, 24, 30, 80, 58))
        return 1;
    return blocks_hit(x, y, room == 5 ? 4 : 0);
}

static void enter_room(int nr, int nx, int ny)
{
    room = nr;
    hero_x = nx;
    hero_y = ny;
    draw_room_full();
}

static int mh_step, mh_sx, mh_sy, mh_k, mh_nx, mh_ny;

static void move_hero(int input, int dt)
{
    mh_step = (form == FORM_SUPER ? 3 : form == FORM_WEAK ? 1 : 2)
              * dt;
    mh_sx = (input & MOVE_RIGHT) ? 1 : (input & MOVE_LEFT) ? -1 : 0;
    mh_sy = (input & MOVE_DOWN) ? 1 : (input & MOVE_UP) ? -1 : 0;
    if (mh_sx)
        face_left = mh_sx < 0;
    for (mh_k = 0; mh_k < mh_step; mh_k++) {
        if (mh_sx) {
            mh_nx = hero_x + mh_sx;
            if (mh_nx < 0) {
                if (exits_tab[room][3] >= 0 &&
                    (form == FORM_SUPER ||
                     (hero_y > 88 && hero_y < 120))) {
                    enter_room(exits_tab[room][3], 116, hero_y);
                    return;
                }
            } else if (mh_nx > 117) {
                if (exits_tab[room][2] >= 0 &&
                    (form == FORM_SUPER ||
                     (hero_y > 88 && hero_y < 120))) {
                    enter_room(exits_tab[room][2], 1, hero_y);
                    return;
                }
            } else if (!collides(mh_nx, hero_y))
                hero_x = mh_nx;
        }
        if (mh_sy) {
            mh_ny = hero_y + mh_sy;
            if (mh_ny < PLAY_Y0) {
                if (exits_tab[room][0] >= 0 &&
                    (form == FORM_SUPER ||
                     (hero_x > 44 && hero_x < 76))) {
                    enter_room(exits_tab[room][0], hero_x, 174);
                    return;
                }
            } else if (mh_ny > 175) {
                if (exits_tab[room][1] >= 0 &&
                    (form == FORM_SUPER ||
                     (hero_x > 44 && hero_x < 76))) {
                    enter_room(exits_tab[room][1], hero_x, 25);
                    return;
                }
            } else if (!collides(hero_x, mh_ny))
                hero_y = mh_ny;
        }
    }
}

/* ---------------- acoes: cabine, metro, soltar ---------------- */

static void drop_carried(void)
{
    if (carrying < 0)
        return;
    if (carrying < NBAND) {
        bandits[carrying].state = 0;
        bandits[carrying].room = room;
        bandits[carrying].x = hero_x;
        bandits[carrying].y = hero_y + 26 > 174 ? 174
                                                : hero_y + 26;
        bandits[carrying].timer = 200;
    } else {
        pieces[carrying - 10].state = 0;
        pieces[carrying - 10].room = room;
        pieces[carrying - 10].x = hero_x - 2;
        pieces[carrying - 10].y = hero_y + 18 > 182 ? 182
                                                    : hero_y + 18;
        pieces[carrying - 10].lock = 1;
    }
    carrying = -1;
    hud_dirty = 1;
}

static void update_actions(int input)
{
    if (!((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE)))
        return;
    if (room == 0 && hero_overlap(                             10, 88, 24, 36)) {
        /* cabine telefonica: troca de roupa */
        if (form == FORM_WEAK || carrying >= 0) {
            sfx_start(7);               /* sem poderes nao troca */
            return;
        }
        form = form == FORM_CLARK ? FORM_SUPER : FORM_CLARK;
        transforms++;
        hud_dirty = 1;
        sfx_start(2);
        bg_rect(hero_x - 7, hero_y - 2, 26, 22);
        return;
    }
    if (is_station(room) && hero_overlap(                                    86, 128, 36, 44)) {
        subway_trips++;
        sfx_start(7);
        enter_room(station_next(room), 100, 122);
        return;
    }
    if (carrying >= 0) {
        drop_carried();
        sfx_start(5);
    }
}

/* ---------------- encontros da missao ---------------- */

static int ui_i;

static void update_interactions(void)
{
    /* kriptonita tira os poderes (e derruba o que carrega) */
    if (form == FORM_SUPER && immune_timer <= 0)
        for (ui_i = 0; ui_i < 2; ui_i++)
            if (krypt_room[ui_i] == room &&
                hero_overlap(                        krypt_x[ui_i], krypt_y[ui_i], 11, 10)) {
                form = FORM_WEAK;
                krypt_hits++;
                drop_carried();
                hud_dirty = 1;
                sfx_start(3);
                return;
            }
    /* beijo da Lois restaura os poderes */
    if (lois_room == room &&
        hero_overlap(lois_x, lois_y, 11, 16)) {
        if (form == FORM_WEAK) {
            form = FORM_SUPER;
            kisses++;
            immune_timer = 120;         /* tempo de fugir da pedra */
            add_score(50);
            hud_dirty = 1;
            sfx_start(1);
        } else if (form == FORM_SUPER && kiss_cooldown <= 0) {
            kiss_cooldown = 600;
            add_score(10);
            sfx_start(1);
        }
    }
    /* capturar bandido / pegar peca: so voando, um por vez */
    if (form == FORM_SUPER && carrying < 0) {
        for (ui_i = 0; ui_i < NBAND; ui_i++)
            if (bandits[ui_i].state == 0 &&
                bandits[ui_i].room == room &&
                hero_overlap(                        bandits[ui_i].x, bandits[ui_i].y, 11, 16)) {
                bandits[ui_i].state = 1;
                carrying = ui_i;
                hud_dirty = 1;
                sfx_start(6);
                bg_rect(bandits[ui_i].x - 1, bandits[ui_i].y - 1,
                        13, 18);
                return;
            }
        for (ui_i = 0; ui_i < NPIECE; ui_i++)
            if (pieces[ui_i].state == 0 &&
                pieces[ui_i].room == room && !pieces[ui_i].lock &&
                hero_overlap(                        pieces[ui_i].x, pieces[ui_i].y, 14, 11)) {
                pieces[ui_i].state = 1;
                carrying = 10 + ui_i;
                hud_dirty = 1;
                sfx_start(1);
                bg_rect(pieces[ui_i].x - 1, pieces[ui_i].y - 1,
                        16, 13);
                return;
            }
    }
    for (ui_i = 0; ui_i < NPIECE; ui_i++)
        if (pieces[ui_i].state == 0 && pieces[ui_i].room == room &&
            !hero_overlap(                     pieces[ui_i].x, pieces[ui_i].y, 14, 11))
            pieces[ui_i].lock = 0;
    /* entregar na cadeia */
    if (carrying >= 0 && carrying < NBAND && room == 6 &&
        hero_overlap(40, 80, 48, 24)) {
        bandits[carrying].state = 2;
        bandits[carrying].room = 6;
        captured++;
        carrying = -1;
        add_score(100);
        hud_dirty = 1;
        sfx_start(6);
        bg_rect(24, 30, 80, 62);        /* preso aparece na cela */
        return;
    }
    /* instalar peca na ponte */
    if (carrying >= 10 && room == 2 &&
        hero_overlap(38, 88, 52, 40)) {
        pieces[carrying - 10].state = 2;
        pieces[carrying - 10].room = 2;
        bridge_done++;
        carrying = -1;
        add_score(150);
        hud_dirty = 1;
        sfx_start(2);
        bg_rect(48, 96, 32, 24);        /* tabuleiro cresce */
        return;
    }
    /* missao cumprida: Clark de volta ao Planeta Diario */
    if (!win_flag && captured >= 6 && bridge_done >= 3 &&
        form == FORM_CLARK && room == 0) {
        win_flag = 1;
        add_score(elapsed_sec < 600 ? 600 - elapsed_sec : 0);
        sfx_start(4);
    }
}

/* ---------------- bandidos, Lois e kriptonita ---------------- */

static const signed char dir_tab[8][2] = {
    {1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1},{0,-1},{1,-1}
};

/* tela vizinha permitida p/ quem anda (sem cadeia/ponte/planeta) */
static int wander_room(int from)
{
    int tries, dir, nr;
    for (tries = 0; tries < 8; tries++) {
        dir = rand16() & 3;
        nr = exits_tab[from][dir];
        if (nr >= 0 && nr != 0 && nr != 2 && nr != 6)
            return nr;
    }
    return from;
}

static int lois_dir, lois_timer;
static int krypt_dx[2], krypt_dy[2];
static int ua_i, ua_dx, ua_dy, ua_nx, ua_ny;
static struct bandit *ua_b;

static void update_bandits(int dt)
{
    for (ua_i = 0; ua_i < NBAND; ua_i++) {
        ua_b = &bandits[ua_i];
        if (ua_b->state != 0)
            continue;
        if (--ua_b->timer <= 0) {
            ua_b->room = wander_room(ua_b->room);
            ua_b->x = 58;
            ua_b->y = 100;
            ua_b->timer = 500 + (rand16() & 255);
            ua_b->dir = rand16() & 7;
        }
        /* foge do Superman na mesma tela */
        if (ua_b->room == room && form == FORM_SUPER) {
            ua_dx = ua_b->x - hero_x;
            ua_dy = ua_b->y - hero_y;
            if (ua_dx > -40 && ua_dx < 40 &&
                ua_dy > -40 && ua_dy < 40)
                ua_b->dir = ua_dx >= 0 ?
                    (ua_dy >= 0 ? 1 : 7) : (ua_dy >= 0 ? 3 : 5);
        }
        /* Lex (5) e mais rapido; nivel sobe a velocidade */
        if ((frame_no & 1) || ua_i == 5 || level > 2) {
            ua_nx = ua_b->x + dir_tab[ua_b->dir][0] * dt;
            ua_ny = ua_b->y + dir_tab[ua_b->dir][1] * dt;
            if (ua_nx < 2 || ua_nx > 115 || ua_ny < 26 ||
                ua_ny > 174) {
                ua_b->dir = (ua_b->dir + 4) & 7;
            } else {
                ua_b->x = ua_nx;
                ua_b->y = ua_ny;
            }
        }
        if (((frame_no + ua_i * 37) & 63) == 0)
            ua_b->dir = (frame_no >> 3) & 7;
    }
    /* Lois passeia devagar */
    if ((frame_no & 3) == 0) {
        ua_dx = dir_tab[lois_dir][0];
        ua_dy = dir_tab[lois_dir][1];
        ua_nx = lois_x + ua_dx;
        ua_ny = lois_y + ua_dy;
        if (ua_nx < 2 || ua_nx > 115 || ua_ny < 26 || ua_ny > 174)
            lois_dir = (lois_dir + 4) & 7;
        else {
            lois_x = ua_nx;
            lois_y = ua_ny;
        }
        if ((frame_no & 127) == 0)
            lois_dir = (frame_no >> 4) & 7;
    }
    if (--lois_timer <= 0) {
        lois_room = wander_room(lois_room);
        lois_x = 58;
        lois_y = 100;
        lois_timer = 900 + (rand16() & 255);
    }
    /* kriptonita flutua e rebate nas bordas da tela */
    for (ua_i = 0; ua_i < 2; ua_i++) {
        if (frame_no & 1)
            continue;
        krypt_x[ua_i] += krypt_dx[ua_i];
        krypt_y[ua_i] += krypt_dy[ua_i];
        if (krypt_x[ua_i] < 4 || krypt_x[ua_i] > 112)
            krypt_dx[ua_i] = -krypt_dx[ua_i];
        if (krypt_y[ua_i] < 28 || krypt_y[ua_i] > 176)
            krypt_dy[ua_i] = -krypt_dy[ua_i];
    }
}

/* ---------------- partida ---------------- */

static const unsigned char band_init[NBAND][3] = {
    {3,58,100}, {7,58,60}, {8,58,140},
    {10,20,100}, {4,100,100}, {11,58,100}       /* 5 = Lex */
};
static const unsigned char piece_init[NPIECE][3] = {
    {5,58,140}, {9,20,60}, {3,100,140}
};
static const unsigned char krypt_init[2][4] = {
    {3,30,60,1}, {9,90,150,255}                /* dx=dy=+-1 */
};

static void init_game(void)
{
    int i;
    score = captured = bridge_done = elapsed_sec = second_acc = 0;
    win_flag = transforms = subway_trips = krypt_hits = kisses = 0;
    immune_timer = kiss_cooldown = face_left = form = 0;
    carrying = -1;
    for (i = 0; i < NBAND; i++) {
        bandits[i].room = band_init[i][0];
        bandits[i].x = band_init[i][1];
        bandits[i].y = band_init[i][2];
        bandits[i].state = 0;
        bandits[i].timer = 600 + i * 120;
        bandits[i].dir = i & 7;
    }
    for (i = 0; i < NPIECE; i++) {
        pieces[i].room = piece_init[i][0];
        pieces[i].x = piece_init[i][1];
        pieces[i].y = piece_init[i][2];
        pieces[i].state = 0;
        pieces[i].lock = 0;
    }
    lois_room = 5; lois_x = 58; lois_y = 60;
    lois_dir = 0; lois_timer = 900;
    for (i = 0; i < 2; i++) {
        krypt_room[i] = krypt_init[i][0];
        krypt_x[i] = krypt_init[i][1];
        krypt_y[i] = krypt_init[i][2];
        krypt_dx[i] = krypt_dy[i] = (signed char)krypt_init[i][3];
    }
    room = 0;
    hero_x = 58;
    hero_y = 124;
    old_room = -1;
    mirror_score();
    draw_hud();
    draw_room_full();
}

static int pg_input;
static unsigned int pg_last, pg_now;
static int pg_dt;

static int play_game(void)
{
    init_game();
    pg_last = ticks;
    prev_input = 0xFFFF;
    while (!win_flag) {
        pg_now = ticks;
        pg_dt = (int)((pg_now - pg_last + 9U) / 18U);
        pg_last = pg_now;
        if (pg_dt < 1) pg_dt = 1;
        if (pg_dt > 3) pg_dt = 3;
        pg_input = read_input();
        erase_entities();
        move_hero(pg_input, pg_dt);
        update_actions(pg_input);
        update_bandits(pg_dt);
        update_interactions();
        if (immune_timer > 0)
            immune_timer -= pg_dt;
        if (kiss_cooldown > 0)
            kiss_cooldown -= pg_dt;
        second_acc += pg_dt;
        while (second_acc >= 20) {      /* relogio da missao */
            second_acc -= 20;
            elapsed_sec++;
            if (!hud_dirty)
                hud_dirty = 2;  /* so o relogio */
        }
        draw_entities();
        if (hud_dirty == 1)
            draw_hud();
        else if (hud_dirty == 2) {
            draw_clock();
            hud_dirty = 0;
        }
        prev_input = pg_input;
        sfx_tick(pg_dt);
        frame_wait();
        frame_no++;
    }
    return win_flag;
}

/* ---------------- titulo e fim ---------------- */

static int scr_input, scr_prev;

static void wait_fire(void)
{
    scr_prev = 0xFFFF;
    for (;;) {
        scr_input = read_input();
        if ((scr_input & MOVE_FIRE) && !(scr_prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            sound_off();
            return;
        }
        scr_prev = scr_input;
        frame_wait();
        frame_no++;
    }
}

static int ts_i;

static void title_screen(void)
{
    rect_fast(0, 0, 128, 192, COL_BLUE);
    rect_fast(112, 6, 12, 12, COL_YELLOW);      /* sol */
    clip_x = 0; clip_y = 0; clip_w = 128; clip_h = 192;
    for (ts_i = 0; ts_i < 6; ts_i++)            /* predios */
        draw_building(ts_i * 22 - 4, 158 - (ts_i & 1) * 8,
                      20, 34 + (ts_i & 1) * 8,
                      ts_i & 1 ? COL_RED : COL_GREEN);
    draw_text_c(10, "SUPERMAN", COL_YELLOW, 3);
    {   static const struct rct art[] = {
            {52,34,24,6,COL_YELLOW},{48,40,32,8,COL_YELLOW},
            {52,48,24,6,COL_YELLOW},{58,54,12,6,COL_YELLOW},
            {56,38,16,12,COL_RED},
            {18,66,26,8,COL_RED},{38,62,26,13,COL_YELLOW},
            {40,64,22,9,COL_BLUE},
            {52,66,6,5,COL_YELLOW},{62,63,8,8,COL_YELLOW},
            {62,63,8,3,COL_RED},{70,66,12,4,COL_BLUE},
            {28,73,14,4,COL_BLUE},{24,73,5,4,COL_RED}
        };                          /* escudo + heroi voando */
        draw_rcts(0, 0, art, 14, 0);
    }
    draw_text(62, 41, "S", COL_YELLOW, 2);
    {
        static const struct txt lines[] = {
            {255, 86, COL_RED, 1, "LEX EXPLODIU A PONTE!"},
            {255, 96, COL_YELLOW, 1, "PRENDA OS 6 BANDIDOS"},
            {255, 104, COL_YELLOW, 1, "E RECONSTRUA A PONTE"},
            {255, 116, COL_GREEN, 1, "M TECLADO FOGO JOYSTICK"},
            {255, 124, COL_GREEN, 1, "Q SOBE A DESCE O P LADOS"},
            {255, 132, COL_GREEN, 1, "FOGO CABINE METRO SOLTA"},
            {255, 142, COL_YELLOW, 1, "MARCELO COELHO SILVA"}
        };
        draw_texts(lines, 7);
    }
    wait_fire();
}

static void end_screen(void)
{
    static const struct txt lines[] = {
        {255,62,COL_YELLOW,2,"MISSAO"},
        {255,76,COL_YELLOW,2,"CUMPRIDA!"},
        {24,96,COL_GREEN,1,"TEMPO"}, {56,96,COL_YELLOW,1,":"},
        {24,106,COL_GREEN,1,"PONTOS"},
        {255,122,COL_GREEN,1,"FOGO CONTINUA"}
    };
    rect_fast(8, 52, 112, 88, COL_GREEN);
    rect_fast(10, 54, 108, 84, COL_BLUE);
    draw_texts(lines, 6);
    draw_num(48, 96, elapsed_sec / 60, 2, COL_YELLOW);
    draw_num(60, 96, elapsed_sec % 60, 2, COL_YELLOW);
    draw_num(50, 106, score, 5, COL_YELLOW);
    wait_fire();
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

static int gm_i;
static volatile unsigned char *gm_page;

static void gaming_mode_init(void)
{
    gm_page = (volatile unsigned char *)0x0100;
    for (gm_i = 0; gm_i < 256; gm_i++)
        gm_page[gm_i] = 0xFF;       /* musica/shape/etc. desligados */
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    for (gm_i = 0; gm_i < 16; gm_i++) {
        MC_RECORD[gm_i] = 0;
        if (gm_i < 4)
            MC_KEY0[gm_i] = 0xFF;
    }
    *MC_JOB = 0xC9;                 /* RET */
    *MC_SCOREA = 0;
    *MC_SCOREB = 0;
    *MC_SHAPE0 = 0xFF;
    *MC_JOBM = 0xC9;                /* RET */
    gm_page[0x39] = 0;
    gm_page[0x42] = 0;
    gm_page[0x4B] = 0;
    gm_page[0x5E] = 0;
    *MC_DSNAM = 0x8000;
    *MC_DENAM = 0x8200;
}

int main(void)
{
    hi_score = 0;
    level = 1;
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
        rng_state ^= (unsigned int)ticks;
        play_game();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        end_screen();
        level++;                    /* missao de novo, mais rapida */
        if (level > 9)
            level = 9;
    }
    return 0;
}

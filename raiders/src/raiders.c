/*
 * RAIDERS OF THE LOST ARK MC-1000 - porte homebrew p/ CCE MC-1000
 * --------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica de aventura do
 * cartucho de 1982 (n. 38 do catalogo Top 100 do Atari 2600
 * do conjunto MC 1000 Software): um arqueologo explora telas
 * ligadas (entrada, mercado, templo, mesa do mapa, escavacao
 * e sala da arca), carrega um inventario selecionavel
 * (chicote, pa, medalhao, ampulheta e moedas p/ suborno),
 * usa o medalhao na mesa do mapa na hora certa p/ o feixe
 * revelar onde cavar, cava a entrada da sala da arca, pega
 * a arca e escapa ate a entrada, contra ladroes, cobras,
 * escorpioes e moscas tse-tse, com tempo e energia limitados.
 * Nenhum codigo, grafico, mapa, som, nome de personagem ou
 * imagem do filme/cartucho foi copiado; telas, desenhos e
 * sons sao originais, feitos p/ o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado do Adventure MC-1000 / Freeway v2:
 *  - Modo de jogo: fita principal -subtype=gaming (TLOAD,
 *    origem 0x0100, entrada 0x0200), pagina 0x0100-0x01FF
 *    reinicializada, placar espelhado em MC_SCOREA/B, IRQ da
 *    ROM nao encadeada; IRQ propria de 368 Hz, quadro ~20 fps
 *    com compensacao por dt, desenho incremental.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM 0x8000, porta
 *    0x80=0x98 (CSS=0: verde, amarelo, azul, vermelho). CG6
 *    e deliberado: a cor codifica a mecanica (areia e arca
 *    amarelas, feixe e escorpiao vermelhos, ladrao e templo
 *    azuis, cobra e palmeiras verdes) e os sprites grandes
 *    leem bem; RG6/HGR (256x192, 2 cores) daria texto mais
 *    fino, mas perderia esse codigo de cores.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe:
 *    fogo = joystick; M/espaco = teclado (Q sobe, A desce,
 *    O/P lados, M/espaco usa o item, B troca o item). No
 *    joystick, fogo+para-cima troca o item e fogo sozinho
 *    usa (o original usava um segundo controle p/ isso).
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16
#define MOVE_CYCLE 32

#define COL_GREEN   0
#define COL_YELLOW  1
#define COL_BLUE    2
#define COL_RED     3

#define HUD_H       24          /* painel superior (2 linhas) */
#define PLAY_Y0     24
#define NROOMS      6
#define NITEMS      5
#define ITEM_WHIP   0
#define ITEM_SHOVEL 1
#define ITEM_MEDAL  2
#define ITEM_HOUR   3
#define ITEM_COINS  4
#define NENEMIES    8
#define EN_THIEF    0
#define EN_SNAKE    1
#define EN_SCORP    2
#define EN_FLY      3
#define DIG_X       56          /* ponto de escavacao (sala 5) */
#define DIG_Y       66
#define BEAM_HOUR   9           /* hora certa do feixe (relogio) */
#define TIME_FRAMES 3600        /* 180 s a ~20 fps */

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* estado exposto (o smoke test le pelo .map) */
int hero_x, hero_y;
int room;
int score;
int energy;                     /* 0..100 */
int time_left;                  /* quadros restantes */
int hour;                       /* relogio 1..12 */
int hour_offset;                /* ampulheta adianta o relogio */
int sel;                        /* item selecionado, -1 nenhum */
int inv[NITEMS];                /* moedas: quantidade */
int has_ark;
int dig_revealed;               /* feixe revelou onde cavar */
int dug;                        /* entrada da sala da arca aberta */
int win_flag;
int game_over_flag;
int level;
int pickups, bribes, stuns, steals, bites, sleeps;
int beams, digs, cycles, uses;
int invuln_timer;
int sleep_timer;

/* objetos no chao: room -1 = ja pegos */
struct gobj { int room, x, y, item, qty; };
struct gobj gobjs[7];
/* perigos: so se movem na sala do heroi */
struct enemy { int room, x, y, type, stun, gone, acc, dir; };
struct enemy enemies[NENEMIES];

static int hi_score;
static int frame_no;
static unsigned int rng_state;
static int elapsed;             /* quadros da partida */
static int facing;              /* 0 dir 1 esq 2 baixo 3 cima */

static int rand16(void)
{
    rng_state = rng_state * 25173U + 13849U;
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
static const char font_chars[] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVXYZ-!";
static const unsigned int font_bits[] = {
    0x0000, 0x7B6F, 0x2C97, 0x62A7, 0x628E, 0x5BC9, 0x798E, 0x39AA, 0x7292, 0x2AAA, 0x2ACE, 0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396A, 0x5BED, 0x7497, 0x126A, 0x5BAD, 0x4927, 0x5FED, 0x5F6D, 0x2B6A, 0x6BA4, 0x2B73, 0x6BAD, 0x388E, 0x7492, 0x5B6F, 0x5B6A, 0x5495, 0x5A92, 0x72A7, 0x01C0, 0x2482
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
static int sfx_kind;    /* 1 pega 2 feixe/abre 3 morte 4 vitoria
                           5 usa/troca 6 atordoa/cava 7 perigo */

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

static int sfx_period;

static void sfx_tick(int dt)
{
    static const int base[8] = {0,90,255,110,255,130,90,80};
    static const int step[8] = {0,-14,-14,16,-9,18,22,0};
    static const unsigned char dur[8] = {0,8,30,36,90,7,24,7};
    int el;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    el = dur[sfx_kind] - sfx_frames;
    sfx_period = base[sfx_kind] + step[sfx_kind] * el;
    if (sfx_kind == 7)
        sfx_period = (sfx_frames & 2) ? 70 : 95;
    if (sfx_period < 50) sfx_period = 50;
    ay_tone(0, sfx_frames <= 0 ? 0 : sfx_period,
            sfx_frames <= 0 ? 0 : 11);
    if ((sfx_kind == 3 || sfx_kind == 6) && sfx_frames > 0)
        ay_noise(7, 12);
    else
        ay_noise(16, 0);
}

/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08   Y2 (0xFB): B=01 (troca item) */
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
    static const unsigned char keys[15] = {
        0x7F, 0x02, MOVE_LEFT,      /* O */
        0xFE, 0x04, MOVE_RIGHT,     /* P */
        0xDF, 0x02, MOVE_FIRE,      /* M */
        0xEF, 0x08, MOVE_FIRE,      /* espaco */
        0xFB, 0x01, MOVE_CYCLE      /* B: troca item */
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
    for (ri_kp = keys; ri_kp < keys + 15; ri_kp += 3)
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

/* ---------------- as telas ----------------
 * Saidas N,S,E,O (-1 = parede). A saida norte da escavacao
 * (sala 5 -> sala da arca) fica tapada de areia ate cavar
 * no ponto revelado pelo feixe. */
struct roomdef {
    unsigned char bg, wall;
    signed char ex[4];
};
static const struct roomdef rooms[NROOMS] = {
    /* 0 entrada    */ {1, 3, { 1,-1, 2,-1}},
    /* 1 mercado    */ {1, 2, {-1, 0, 3,-1}},
    /* 2 templo     */ {2, 1, { 3,-1, 5, 0}},
    /* 3 mesa mapa  */ {0, 3, {-1, 2,-1, 1}},
    /* 4 sala arca  */ {2, 3, {-1, 5,-1,-1}},
    /* 5 escavacao  */ {1, 3, { 4,-1,-1, 2}}
};
static const char *room_names[NROOMS] = {
    "ENTRADA", "MERCADO", "TEMPLO", "MESA DO MAPA",
    "SALA DA ARCA", "ESCAVACAO"
};
static const unsigned char obs_start[NROOMS] = {0,4,8,12,13,15};
static const unsigned char obs_count[NROOMS] = {4,4,4,1,2,4};
static const unsigned char obs[19][4] = {
    {16,48,8,36},{104,48,8,36},{20,140,24,8},{88,140,24,8},
    {12,44,28,16},{88,44,28,16},{12,140,28,16},{88,140,28,16},
    {20,40,10,56},{98,40,10,56},{20,128,10,40},{98,128,10,40},
    {44,76,40,28},                       /* a mesa do mapa */
    {48,54,32,8},{16,40,8,48},
    {16,56,24,12},{88,56,24,12},{16,140,24,12},{88,140,24,12}
};
static const char *item_names[NITEMS] = {
    "CHICOTE", "PA", "MEDALHAO", "AMPULHETA", "MOEDAS"
};

static int hud_dirty;
static int prev_input;
static const char *msg;
static int msg_timer;
static int beam_on;             /* feixe desenhado nesta visita */
static int hour_cooldown;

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

static void set_msg(const char *m)
{
    msg = m;
    msg_timer = 90;
    hud_dirty = 1;
}

/* ---------------- desenho da sala ---------------- */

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

static int bg_i;
static const struct roomdef *bg_r;
static const unsigned char *bg_o;

static const signed char spr_ark[] = {
    0,4,16,8,1, 1,2,14,3,1, 3,0,3,3,1, 10,0,3,3,1,
    0,7,16,2,3, 2,12,2,3,3, 12,12,2,3,3, -1
};
static const signed char *dr_p;
static void draw_rects(const signed char *t, int x, int y)
{
    dr_p = t;
    while (*dr_p != -1) {
        rect_fast(x + dr_p[0], y + dr_p[1], dr_p[2], dr_p[3],
                  (unsigned char)dr_p[4]);
        dr_p += 5;
    }
}
static void draw_ark(int x, int y) { draw_rects(spr_ark, x, y); }

static void bg_paint(void)
{
    bg_r = &rooms[room];
    rect_clip(0, PLAY_Y0, 128, 168, bg_r->bg);
    rect_clip(0, PLAY_Y0, 128, 8, bg_r->wall);
    rect_clip(0, 184, 128, 8, bg_r->wall);
    rect_clip(0, PLAY_Y0, 8, 168, bg_r->wall);
    rect_clip(120, PLAY_Y0, 8, 168, bg_r->wall);
    if (bg_r->ex[0] >= 0) rect_clip(52, PLAY_Y0, 24, 8, bg_r->bg);
    if (bg_r->ex[1] >= 0) rect_clip(52, 184, 24, 8, bg_r->bg);
    if (bg_r->ex[2] >= 0) rect_clip(120, 96, 8, 24, bg_r->bg);
    if (bg_r->ex[3] >= 0) rect_clip(0, 96, 8, 24, bg_r->bg);
    for (bg_i = 0; bg_i < obs_count[room]; bg_i++) {
        bg_o = obs[obs_start[room] + bg_i];
        rect_clip(bg_o[0], bg_o[1], bg_o[2], bg_o[3], bg_r->wall);
    }
    if (room == 0) {                            /* palmeiras */
        rect_clip(10, 40, 20, 6, COL_GREEN);
        rect_clip(98, 40, 20, 6, COL_GREEN);
    } else if (room == 1) {                     /* toldos */
        rect_clip(12, 44, 28, 4, COL_RED);
        rect_clip(88, 44, 28, 4, COL_GREEN);
        rect_clip(12, 140, 28, 4, COL_GREEN);
        rect_clip(88, 140, 28, 4, COL_RED);
    } else if (room == 3) {                     /* mapa na mesa */
        rect_clip(48, 80, 32, 20, COL_YELLOW);
        rect_clip(52, 84, 10, 3, COL_BLUE);
        rect_clip(66, 92, 10, 3, COL_RED);
        if (beam_on) {                          /* feixe do sol */
            for (bg_i = 0; bg_i < 26; bg_i++)
                rect_clip(64 + bg_i, 44 + bg_i, 3, 2, COL_RED);
            rect_clip(88, 68, 6, 6, COL_RED);
        }
    } else if (room == 4) {                     /* pedestal */
        if (!has_ark)
            draw_ark(56, 36);
    } else if (room == 5) {
        if (!dug) {                             /* areia tapando */
            for (bg_i = 0; bg_i < 6; bg_i++)
                rect_clip(53 + bg_i * 4, PLAY_Y0, 2, 8, COL_RED);
            rect_clip(52, PLAY_Y0 + 3, 24, 2, COL_RED);
        }
        if (dig_revealed && !dug) {             /* X do feixe */
            for (bg_i = 0; bg_i < 12; bg_i++) {
                rect_clip(DIG_X + bg_i, DIG_Y + bg_i, 2, 2,
                          COL_RED);
                rect_clip(DIG_X + 11 - bg_i, DIG_Y + bg_i, 2, 2,
                          COL_RED);
            }
        }
        if (dug)                                /* buraco aberto */
            rect_clip(DIG_X, DIG_Y, 14, 12, COL_BLUE);
    }
}

static void bg_rect(int x, int y, int w, int h)
{
    clip_x = x; clip_y = y; clip_w = w; clip_h = h;
    bg_paint();
}

static void draw_hud(void)
{
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    draw_text(2, 1, "PONTOS", COL_GREEN, 1);
    draw_num(28, 1, score, 5, COL_YELLOW);
    draw_text(54, 1, "TEMPO", COL_GREEN, 1);
    draw_num(76, 1, time_left / 20, 3, COL_YELLOW);
    draw_text(92, 1, "HORA", COL_GREEN, 1);
    draw_num(112, 1, hour, 2, COL_YELLOW);
    draw_text(2, 9, "ENERGIA", COL_GREEN, 1);
    rect_fast(34, 9, 50, 5, COL_RED);
    if (energy > 0)
        rect_fast(34, 9, energy / 2, 5, COL_GREEN);
    draw_text(88, 9, "MOEDAS", COL_GREEN, 1);
    draw_num(116, 9, inv[ITEM_COINS], 2, COL_YELLOW);
    if (msg_timer > 0 && msg) {
        draw_text(2, 17, msg, COL_RED, 1);
    } else {
        draw_text(2, 17, room_names[room], COL_GREEN, 1);
        if (has_ark)
            draw_text(70, 17, "COM A ARCA!", COL_YELLOW, 1);
    }
    if (sel >= 0) {
        int w = (int)strlen(item_names[sel]) * 4 - 1;
        if (!(msg_timer > 0 && msg))
            draw_text(126 - w, 17, item_names[sel],
                      COL_YELLOW, 1);
    }
    hud_dirty = 0;
}

/* ---------------- sprites originais ---------------- */

static const signed char spr_items[5][26] = {
    {0,8,4,3,3, 3,5,3,3,3, 6,2,3,3,3, 9,0,2,2,2, -1},
    {4,0,2,7,3, 2,7,6,4,2, -1},
    {2,0,6,2,3, 0,2,10,7,1, 3,4,4,3,3, -1},
    {1,0,8,2,2, 3,2,4,3,1, 4,5,2,2,1, 3,7,4,3,1,
     1,10,8,2,2, -1},
    {0,3,6,6,3, 5,0,6,6,3, 2,5,2,2,1, 7,2,2,2,1, -1}
};
static void draw_item_icon(int item, int x, int y)
{
    draw_rects(spr_items[item], x, y);
}

/* atencao: x=-1 e o terminador da tabela de retangulos */
static const signed char spr_hero[] = {
    1,-2,6,2,3, -2,0,12,2,3, 1,2,6,3,1, 2,3,1,1,2,
    5,3,1,1,2, 0,5,8,4,0, -2,5,2,4,0, 8,5,2,4,0,
    1,9,3,3,2, 4,9,3,4,2, -1
};
static void draw_hero(void)
{
    if (invuln_timer > 0 && (frame_no & 2))
        return;                                 /* piscando */
    draw_rects(spr_hero, hero_x, hero_y);
    if (has_ark)
        draw_ark(hero_x - 4, hero_y - 16);
}

static const signed char spr_enemies[4][36] = {
    {1,-2,8,3,2, 2,1,6,3,1, 1,4,8,5,2, 1,9,3,3,3,
     6,9,3,4,3, -1},                                     /* ladrao */
    {0,6,12,3,0, 2,3,8,3,0, 9,0,4,4,0, 11,1,1,1,3,
     13,2,2,1,3, -1},                                    /* cobra */
    {2,4,9,4,3, 0,2,3,3,3, 11,2,3,3,3, 10,0,2,4,3,
     8,-2,4,2,1, 3,8,2,3,3, 8,8,2,3,3, -1},             /* escorpiao */
    {3,3,6,4,2, 0,0,4,2,1, 8,0,4,2,1, 4,4,1,1,3,
     7,4,1,1,3, -1}                                      /* tse-tse */
};
static void draw_enemy(struct enemy *e)
{
    draw_rects(spr_enemies[e->type], e->x, e->y);
    if (e->stun > 0)
        draw_text(e->x, e->y - 8, "Z", COL_YELLOW, 1);
}

/* posicoes desenhadas no quadro anterior (apagar incremental) */
static int old_hero_x, old_hero_y, old_room;
static int old_en_x[NENEMIES], old_en_y[NENEMIES];
static int old_en_room[NENEMIES];

static int ee_i;

static void erase_entities(void)
{
    if (old_room != room)
        return;
    bg_rect(old_hero_x - 6, old_hero_y - 18, 20, 32);
    for (ee_i = 0; ee_i < NENEMIES; ee_i++)
        if (old_en_room[ee_i] == room)
            bg_rect(old_en_x[ee_i] - 2, old_en_y[ee_i] - 10,
                    20, 24);
}

static int de_i;

static void draw_entities(void)
{
    for (de_i = 0; de_i < 7; de_i++)
        if (gobjs[de_i].room == room)
            draw_item_icon(gobjs[de_i].item, gobjs[de_i].x,
                           gobjs[de_i].y);
    for (de_i = 0; de_i < NENEMIES; de_i++)
        if (enemies[de_i].room == room && !enemies[de_i].gone)
            draw_enemy(&enemies[de_i]);
    draw_hero();
    old_hero_x = hero_x; old_hero_y = hero_y; old_room = room;
    for (de_i = 0; de_i < NENEMIES; de_i++) {
        old_en_x[de_i] = enemies[de_i].x;
        old_en_y[de_i] = enemies[de_i].y;
        old_en_room[de_i] = enemies[de_i].room;
    }
}

static void draw_room_full(void)
{
    bg_rect(0, PLAY_Y0, 128, 168);
    draw_entities();
    hud_dirty = 1;
}

/* ---------------- colisao e movimento ---------------- */

static int overlap(int x, int y, int w, int h,
                   int x2, int y2, int w2, int h2)
{
    return x < x2 + w2 && x2 < x + w && y < y2 + h2 && y2 < y + h;
}

static int co_i;
static const struct roomdef *co_r;
static const unsigned char *co_o;

static int collides(int x, int y)
{
    co_r = &rooms[room];
    if (x < 8 && !(co_r->ex[3] >= 0 && y + 12 > 96 && y < 120))
        return 1;
    if (x + 8 > 120 && !(co_r->ex[2] >= 0 && y + 12 > 96 &&
                         y < 120))
        return 1;
    if (y < 32 && !(co_r->ex[0] >= 0 && x + 8 > 52 && x < 76 &&
                    !(room == 5 && !dug)))
        return 1;
    if (y + 12 > 184 && !(co_r->ex[1] >= 0 && x + 8 > 52 &&
                          x < 76))
        return 1;
    for (co_i = 0; co_i < obs_count[room]; co_i++) {
        co_o = obs[obs_start[room] + co_i];
        if (overlap(x, y, 8, 12, co_o[0], co_o[1],
                    co_o[2], co_o[3]))
            return 1;
    }
    return 0;
}

static void enter_room(int nr, int nx, int ny)
{
    room = nr;
    hero_x = nx;
    hero_y = ny;
    beam_on = 0;
    draw_room_full();
    if (room == 0 && has_ark && !win_flag) {
        win_flag = 1;
        add_score(500 + time_left / 20 + energy);
        sfx_start(4);
    }
}

static int mh_step, mh_sx, mh_sy, mh_k;

static void move_hero(int input, int dt)
{
    if (sleep_timer > 0)
        return;                     /* picada da tse-tse */
    mh_step = (has_ark ? 1 : 2) * dt;
    if (has_ark && dt > 1)
        mh_step = dt + 1;
    mh_sx = (input & MOVE_RIGHT) ? 1 : (input & MOVE_LEFT) ? -1 : 0;
    mh_sy = (input & MOVE_DOWN) ? 1 : (input & MOVE_UP) ? -1 : 0;
    if (mh_sx > 0) facing = 0;
    else if (mh_sx < 0) facing = 1;
    else if (mh_sy > 0) facing = 2;
    else if (mh_sy < 0) facing = 3;
    for (mh_k = 0; mh_k < mh_step; mh_k++) {
        if (mh_sx && !collides(hero_x + mh_sx, hero_y))
            hero_x += mh_sx;
        if (mh_sy && !collides(hero_x, hero_y + mh_sy))
            hero_y += mh_sy;
    }
    if (hero_x <= -2 && rooms[room].ex[3] >= 0)
        enter_room(rooms[room].ex[3], 112, hero_y);
    else if (hero_x >= 122 && rooms[room].ex[2] >= 0)
        enter_room(rooms[room].ex[2], 8, hero_y);
    else if (hero_y <= 20 && rooms[room].ex[0] >= 0 &&
             !(room == 5 && !dug))
        enter_room(rooms[room].ex[0], hero_x, 170);
    else if (hero_y >= 186 && rooms[room].ex[1] >= 0)
        enter_room(rooms[room].ex[1], hero_x, 34);
}

/* ---------------- inventario: pegar, trocar, usar ---------------- */

static void cycle_item(void)
{
    int i;
    for (i = 1; i <= NITEMS; i++) {
        int cand = (sel + i) % NITEMS;
        if (cand < 0)
            cand += NITEMS;
        if (inv[cand] > 0) {
            sel = cand;
            cycles++;
            sfx_start(5);
            hud_dirty = 1;
            return;
        }
    }
    sel = -1;
    hud_dirty = 1;
}

static int dist2_hero(int x, int y)
{
    int dx = x - hero_x, dy = y - hero_y;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    return dx + dy;
}

static void use_item(void)
{
    int i;
    if (sel < 0 || inv[sel] <= 0) {
        set_msg("SEM ITEM");
        return;
    }
    uses++;
    if (sel == ITEM_WHIP) {
        int hit = 0;
        sfx_start(6);
        for (i = 0; i < NENEMIES; i++) {
            struct enemy *e = &enemies[i];
            if (e->room == room && !e->gone && e->stun <= 0 &&
                dist2_hero(e->x, e->y) <= 30) {
                e->stun = 110;
                stuns++;
                hit = 1;
                add_score(20);
            }
        }
        set_msg(hit ? "ATORDOOU!" : "NO AR");
    } else if (sel == ITEM_SHOVEL) {
        if (room == 5 && dig_revealed && !dug &&
            overlap(hero_x, hero_y, 8, 12, DIG_X - 4, DIG_Y - 4,
                    22, 22)) {
            dug = 1;
            digs++;
            add_score(150);
            sfx_start(2);
            set_msg("ENTRADA ABERTA!");
            draw_room_full();
        } else if (room == 5 && !dig_revealed) {
            sfx_start(6);
            set_msg("VEJA O FEIXE ANTES");
        } else {
            sfx_start(6);
            set_msg("NADA AQUI");
        }
    } else if (sel == ITEM_MEDAL) {
        if (room != 3) {
            set_msg("BRILHA AO SOL");
            sfx_start(5);
        } else if (dist2_hero(60, 92) > 44) {
            set_msg("PERTO DA MESA!");
            sfx_start(5);
        } else if (hour != BEAM_HOUR) {
            set_msg("HORA ERRADA - 9!");
            sfx_start(7);
        } else if (!dig_revealed) {
            dig_revealed = 1;
            beams++;
            beam_on = 1;
            add_score(100);
            sfx_start(2);
            set_msg("FEIXE MARCOU O PONTO!");
            draw_room_full();
        } else {
            beam_on = 1;
            sfx_start(2);
            set_msg("FEIXE NO PONTO");
            draw_room_full();
        }
    } else if (sel == ITEM_HOUR) {
        if (hour_cooldown > 0) {
            set_msg("VIRANDO");
            return;
        }
        hour_offset++;
        hour_cooldown = 60;
        sfx_start(1);
        set_msg("ADIANTOU 1 HORA");
        hud_dirty = 1;
    } else if (sel == ITEM_COINS) {
        int best = -1, bd = 999;
        for (i = 0; i < NENEMIES; i++) {
            struct enemy *e = &enemies[i];
            if (e->type == EN_THIEF && e->room == room &&
                !e->gone && dist2_hero(e->x, e->y) < bd) {
                bd = dist2_hero(e->x, e->y);
                best = i;
            }
        }
        if (best >= 0 && bd <= 36) {
            inv[ITEM_COINS]--;
            enemies[best].gone = 1;
            bribes++;
            add_score(50);
            sfx_start(1);
            set_msg("SUBORNADO!");
            bg_rect(enemies[best].x - 2, enemies[best].y - 10,
                    20, 24);
            if (inv[ITEM_COINS] <= 0)
                cycle_item();
            hud_dirty = 1;
        } else {
            set_msg("SEM LADRAO PERTO");
            sfx_start(5);
        }
    }
}

static void update_pickups(void)
{
    int i;
    for (i = 0; i < 7; i++) {
        struct gobj *g = &gobjs[i];
        if (g->room == room &&
            overlap(hero_x, hero_y, 8, 12, g->x, g->y, 11, 11)) {
            g->room = -1;
            inv[g->item] += g->qty;
            pickups++;
            add_score(30);
            sfx_start(1);
            if (sel < 0)
                sel = g->item;
            set_msg(item_names[g->item]);
            bg_rect(g->x - 1, g->y - 1, 14, 14);
            hud_dirty = 1;
        }
    }
    if (room == 4 && !has_ark &&
        overlap(hero_x, hero_y, 8, 12, 54, 34, 20, 20)) {
        has_ark = 1;
        pickups++;
        add_score(200);
        sfx_start(2);
        set_msg("COM A ARCA - FUJA!");
        draw_room_full();
    }
}

/* ---------------- perigos ---------------- */

static void hurt(int dmg, const char *m)
{
    energy -= dmg;
    invuln_timer = 60;
    sfx_start(7);
    set_msg(m);
    hud_dirty = 1;
    if (energy <= 0) {
        energy = 0;
        game_over_flag = 1;
    }
}

static void update_enemies(int dt)
{
    int i;
    for (i = 0; i < NENEMIES; i++) {
        struct enemy *e = &enemies[i];
        int speed, sx = 0, sy = 0;
        if (e->room != room || e->gone)
            continue;
        if (e->stun > 0) {
            e->stun -= dt;
            continue;
        }
        speed = e->type == EN_FLY ? 3 :
                e->type == EN_THIEF ? 2 : 1;
        speed += (level > 1 && e->type != EN_FLY) ? 1 : 0;
        e->acc += dt * speed;
        while (e->acc >= 2) {
            e->acc -= 2;
            if (e->type == EN_FLY) {
                if ((rand16() & 15) == 0)
                    e->dir = rand16() & 3;
                sx = e->dir == 0 ? 1 : e->dir == 1 ? -1 : 0;
                sy = e->dir == 2 ? 1 : e->dir == 3 ? -1 : 0;
                /* a tse-tse fareja o arqueologo */
                if (dist2_hero(e->x, e->y) < 56) {
                    sx = e->x < hero_x ? 1 : e->x > hero_x ? -1 : 0;
                    sy = e->y < hero_y ? 1 : e->y > hero_y ? -1 : 0;
                }
            } else {
                sx = e->x < hero_x ? 1 : e->x > hero_x ? -1 : 0;
                sy = e->y < hero_y ? 1 : e->y > hero_y ? -1 : 0;
                if (e->type != EN_THIEF && (frame_no & 1))
                    sx = 0;         /* cobra/escorpiao serpenteia */
            }
            e->x += sx;
            e->y += sy;
            if (e->x < 10) e->x = 10;
            if (e->x > 106) e->x = 106;
            if (e->y < 34) e->y = 34;
            if (e->y > 168) e->y = 168;
        }
        /* contato */
        if (invuln_timer <= 0 && sleep_timer <= 0 &&
            overlap(hero_x, hero_y, 8, 12, e->x, e->y, 12, 11)) {
            if (e->type == EN_THIEF) {
                steals++;
                if (inv[ITEM_COINS] > 0) {
                    inv[ITEM_COINS]--;
                    if (inv[ITEM_COINS] <= 0 && sel == ITEM_COINS)
                        cycle_item();
                    hurt(4, "ROUBOU 1 MOEDA!");
                } else {
                    hurt(10, "LADRAO BATEU!");
                }
                e->x = e->x < 64 ? 104 : 16;   /* foge p/ o canto */
                e->y = 44;
            } else if (e->type == EN_FLY) {
                sleeps++;
                sleep_timer = 50;
                hurt(6, "TSE-TSE! SONO...");
            } else if (e->type == EN_SNAKE) {
                bites++;
                hurt(16, "COBRA MORDEU!");
            } else {
                bites++;
                hurt(14, "ESCORPIAO PICOU!");
            }
        }
    }
}

/* ---------------- partida ---------------- */

static void init_game(void)
{
    int i;
    static const unsigned char gobj_init[7][5] = {
        {0, 59, 116, ITEM_WHIP, 1},
        {0, 24, 60, ITEM_COINS, 2},
        {1, 59, 40, ITEM_SHOVEL, 1},
        {1, 24, 118, ITEM_HOUR, 1},
        {1, 96, 118, ITEM_COINS, 2},
        {2, 59, 40, ITEM_MEDAL, 1},
        {2, 24, 150, ITEM_COINS, 2}
    };
    static const unsigned char en_init[NENEMIES][4] = {
        {1, 92, 96, EN_THIEF}, {1, 28, 80, EN_FLY},
        {2, 92, 96, EN_THIEF}, {2, 28, 80, EN_SNAKE},
        {3, 28, 56, EN_FLY},   {5, 92, 112, EN_SCORP},
        {4, 28, 112, EN_SNAKE},{4, 92, 112, EN_SCORP}
    };
    score = 0;
    energy = 100;
    elapsed = 0;
    time_left = TIME_FRAMES;
    hour_offset = 0;
    hour = 7;
    sel = -1;
    has_ark = 0;
    dig_revealed = 0;
    dug = 0;
    beam_on = 0;
    win_flag = 0;
    game_over_flag = 0;
    pickups = bribes = stuns = steals = 0;
    bites = sleeps = beams = digs = cycles = uses = 0;
    invuln_timer = 40;
    sleep_timer = 0;
    hour_cooldown = 0;
    msg = 0;
    msg_timer = 0;
    facing = 3;
    for (i = 0; i < NITEMS; i++)
        inv[i] = 0;
    for (i = 0; i < 7; i++) {
        gobjs[i].room = gobj_init[i][0];
        gobjs[i].x = gobj_init[i][1];
        gobjs[i].y = gobj_init[i][2];
        gobjs[i].item = gobj_init[i][3];
        gobjs[i].qty = gobj_init[i][4];
    }
    for (i = 0; i < NENEMIES; i++) {
        enemies[i].room = en_init[i][0];
        enemies[i].x = en_init[i][1];
        enemies[i].y = en_init[i][2];
        enemies[i].type = en_init[i][3];
        enemies[i].stun = 0;
        enemies[i].gone = 0;
        enemies[i].acc = 0;
        enemies[i].dir = i & 3;
    }
    room = 0;
    hero_x = 60;
    hero_y = 156;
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
    while (!win_flag && !game_over_flag) {
        int new_hour;
        pg_now = ticks;
        pg_dt = (int)((pg_now - pg_last + 9U) / 18U);
        pg_last = pg_now;
        if (pg_dt < 1) pg_dt = 1;
        if (pg_dt > 3) pg_dt = 3;
        pg_input = read_input();
        elapsed += pg_dt;
        time_left = TIME_FRAMES - elapsed;
        if (time_left <= 0) {
            time_left = 0;
            game_over_flag = 1;
            sfx_start(3);
            break;
        }
        new_hour = (7 + hour_offset + elapsed / 160) % 12;
        if (new_hour == 0)
            new_hour = 12;
        if (new_hour != hour) {
            hour = new_hour;
            hud_dirty = 1;
        }
        if ((elapsed % 120) < pg_dt && energy > 0) {
            energy--;               /* cansaco da expedicao */
            hud_dirty = 1;
            if (energy <= 0)
                game_over_flag = 1;
        }
        if (msg_timer > 0) {
            msg_timer -= pg_dt;
            if (msg_timer <= 0)
                hud_dirty = 1;
        }
        if (hour_cooldown > 0)
            hour_cooldown -= pg_dt;
        if (invuln_timer > 0)
            invuln_timer -= pg_dt;
        if (sleep_timer > 0)
            sleep_timer -= pg_dt;
        /* trocar item: B, ou fogo+para-cima (joystick) */
        if ((pg_input & MOVE_CYCLE) &&
            !(prev_input & MOVE_CYCLE))
            cycle_item();
        else if ((pg_input & MOVE_FIRE) &&
                 !(prev_input & MOVE_FIRE)) {
            if (pg_input & MOVE_UP)
                cycle_item();
            else
                use_item();
        }
        erase_entities();
        move_hero(pg_input, pg_dt);
        if (win_flag)
            break;
        update_pickups();
        update_enemies(pg_dt);
        draw_entities();
        if (hud_dirty)
            draw_hud();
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
    draw_text_c(4, "RAIDERS", COL_YELLOW, 3);
    draw_text_c(22, "OF THE LOST ARK", COL_YELLOW, 2);
    /* templo original ao por do sol */
    rect_fast(0, 108, 128, 84, COL_YELLOW);
    rect_fast(44, 52, 40, 56, COL_RED);
    rect_fast(52, 44, 24, 8, COL_RED);
    rect_fast(60, 76, 8, 32, COL_BLUE);
    for (ts_i = 0; ts_i < 4; ts_i++) {
        rect_fast(20 + ts_i * 24, 96, 6, 12, COL_GREEN);
        rect_fast(16 + ts_i * 24, 90, 14, 6, COL_GREEN);
    }
    rect_fast(52, 112, 24, 20, COL_BLUE);       /* nicho da arca */
    draw_ark(56, 116);
    room = 0;
    hero_x = 34; hero_y = 132;
    invuln_timer = 0;
    has_ark = 0;
    draw_hero();
    draw_text_c(152, "M TECLADO FOGO JOYSTICK", COL_BLUE, 1);
    draw_text_c(160, "B OU FOGO E CIMA TROCA ITEM", COL_BLUE, 1);
    draw_text_c(168, "FEIXE DAS 9 MARCA ONDE CAVAR", COL_RED, 1);
    draw_text_c(180, "MARCELO COELHO SILVA", COL_BLUE, 1);
    wait_fire();
}

static void end_screen(int won)
{
    rect_fast(10, 56, 108, 80, COL_GREEN);
    rect_fast(12, 58, 104, 76, COL_BLUE);
    if (won) {
        draw_text_c(66, "ARCA A SALVO!", COL_YELLOW, 2);
        draw_text_c(90, "O TESOURO ESTA A SALVO", COL_GREEN, 1);
    } else {
        draw_text_c(66, "FIM DE JOGO", COL_YELLOW, 2);
        draw_text_c(90, time_left <= 0 ? "O TEMPO ACABOU" :
                    "SEM ENERGIA", COL_GREEN, 1);
    }
    draw_text(30, 106, "PONTOS", COL_GREEN, 1);
    draw_num(58, 106, score, 5, COL_YELLOW);
    draw_text_c(120, "FOGO CONTINUA", COL_GREEN, 1);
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
    for (gm_i = 0; gm_i < 16; gm_i++)
        MC_RECORD[gm_i] = 0;
    for (gm_i = 0; gm_i < 4; gm_i++)
        MC_KEY0[gm_i] = 0xFF;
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
        if (play_game()) {
            if (score > hi_score)
                hi_score = score;
            mirror_score();
            end_screen(1);
            level++;                /* expedicao de novo, pior */
            if (level > 9)
                level = 9;
        } else {
            if (score > hi_score)
                hi_score = score;
            mirror_score();
            end_screen(0);
            level = 1;
        }
    }
    return 0;
}

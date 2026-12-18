/*
 * ADVENTURE MC-1000 - porte homebrew para o CCE MC-1000
 * -----------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica de exploracao:
 * um quadradinho-heroi explora um reino de salas ligadas,
 * carrega UM objeto por vez (chaves coloridas abrem os
 * castelos da mesma cor, a espada mata dragoes, o ima atrai
 * objetos, a ponte atravessa paredes, o calice encantado
 * deve voltar ao castelo dourado), dragoes perseguem e
 * engolem, um morcego rouba e troca objetos de lugar e o
 * labirinto e escuro (so um circulo de luz ao redor).
 * Nenhum codigo, grafico, mapa ou som do cartucho original
 * foi copiado; reino, desenhos e sons sao originais, feitos
 * para o hardware do MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado do Freeway MC-1000 v2 / HERO MC-1000 /
 * River Raid MC-1000 (que funcionaram no MAME4droid):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de
 *    variaveis 0x0100-0x01FF reinicializada na partida
 *    (musica/shape desligados com 0xFF, MC_JOB/MC_JOBM=RET,
 *    placar espelhado em MC_SCOREA/MC_SCOREB) e IRQ da ROM
 *    NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde, amarelo, azul, vermelho).
 *    CSS=0 e deliberado: as cores identificam a mecanica -
 *    chave/castelo dourados amarelos, azuis azuis, vermelhos
 *    vermelhos, dragoes verde/vermelho/amarelo e o calice
 *    amarelo, tudo sobre campos verdes. O CSS=1 (buff, ciano,
 *    magenta, laranja) nao tem verde p/ campo nem azul e
 *    vermelho verdadeiros p/ chaves e castelos.
 *  - Desenho incremental dentro da sala (apaga so a caixa das
 *    entidades restaurando o fundo); troca de sala redesenha
 *    a cena. No labirinto escuro, so o circulo de luz e
 *    redesenhado (apaga o disco anterior em azul e pinta o
 *    novo), nunca a tela inteira por quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da
 *    matriz (IOA saida, IOB entrada).
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o
 *    modo: fogo = joystick (Q eletrico = baixo); M/espaco =
 *    teclado (Q sobe, A desce, O/P lados, M/espaco solta o
 *    objeto). Sem isso Q geraria sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; quadro de
 *    ~20 fps (18 ticks) com compensacao por dt.
 *
 * Reino desta versao: 20 salas (3 interiores de castelo, 3
 * exteriores com portao, campos e labirinto de 6 salas
 * escuras + sala secreta alem da parede), 3 dragoes, 1
 * morcego, 7 objetos. Um reino so; a cada vitoria o nivel
 * sobe e dragoes/morcego ficam mais rapidos (variacao de
 * dificuldade no lugar dos 3 niveis do original).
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

#define HUD_H       16          /* painel superior */
#define PLAY_Y0     16
#define NROOMS      20
#define NOBJ        7
#define OBJ_KEY_Y   0
#define OBJ_KEY_B   1
#define OBJ_KEY_R   2
#define OBJ_SWORD   3
#define OBJ_MAGNET  4
#define OBJ_BRIDGE  5
#define OBJ_CHALICE 6

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* estado exposto (o smoke test le pelo .map) */
int hero_x, hero_y;
int room;
int carrying;                   /* -1 nada, senao id do objeto */
int lives;
int score;
int deaths;
int kills;
int unlocks;
int swaps;
int win_flag;
int level;
int bat_room, bat_x, bat_y, bat_carrying;
int castle_open[3];             /* 0 dourado 1 azul 2 vermelho */

/* objetos: room -1 = com o heroi, -2 = com o morcego */
struct obj { int room, x, y, lock; };
struct obj objs[NOBJ];
/* dragoes: color = cor do corpo (sprite) */
struct dragon { int room, x, y, alive, timer, home, color; };
struct dragon dragons[3];

static int hi_score;
static int frame_no;
static unsigned int rng_state;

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
static const char font_chars[] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVYZ-!";
static const unsigned int font_bits[] = {
    0x0000, 0x7B6F, 0x2C97, 0x62A7, 0x628E, 0x5BC9, 0x798E, 0x39AA, 0x7292, 0x2AAA, 0x2ACE, 0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396A, 0x5BED, 0x7497, 0x126A, 0x5BAD, 0x4927, 0x5FED, 0x5F6D, 0x2B6A, 0x6BA4, 0x2B73, 0x6BAD, 0x388E, 0x7492, 0x5B6F, 0x5B6A, 0x5A92, 0x72A7, 0x01C0, 0x2482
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
static int sfx_kind;    /* 1 pega 2 portao 3 morte 4 vitoria
                           5 solta 6 mata dragao 7 morcego */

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

static int sfx_period, sfx_vol;

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_period = 160; sfx_vol = 10;
    sfx_frames -= dt;
    if (sfx_kind == 1) {        /* pega: bip subindo */
        sfx_period = 220 - sfx_frames * 14;
    } else if (sfx_kind == 5) { /* solta: bip descendo */
        sfx_period = 130 + (7 - sfx_frames) * 18;
    } else if (sfx_kind == 7) { /* morcego: guincho */
        sfx_period = (sfx_frames & 2) ? 70 : 95;
        sfx_vol = 8;
    } else if (sfx_kind == 2) { /* portao: arpejo */
        sfx_period = 255 - ((30 - sfx_frames) >> 3) * 42;
        sfx_vol = 11;
    } else if (sfx_kind == 3) { /* morte: descida com ruido */
        sfx_period = 110 + (36 - sfx_frames) * 16;
        sfx_vol = 12;
    } else if (sfx_kind == 6) { /* dragao morto: queda */
        sfx_period = 90 + (24 - sfx_frames) * 22;
        sfx_vol = 12;
    } else if (sfx_kind == 4) { /* vitoria: fanfarra */
        sfx_period = 255 - ((90 - sfx_frames) / 12) * 27;
        if (sfx_period < 64) sfx_period = 64;
        sfx_vol = 11;
    }
    ay_tone(0, sfx_frames <= 0 ? 0 : sfx_period,
            sfx_frames <= 0 ? 0 : sfx_vol);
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

/* sprites originais em runs (y,x,comprimento,codigo):
 * codigo 0=corpo 1=barriga/olhos 2=olho; o dragao e
 * recolorido pelo codigo, um desenho p/ os tres */
static const unsigned char spr_dragon[] = {
    0, 5, 2, 0, 1, 4, 4, 0, 1, 11, 2, 0, 2, 3, 2, 0,
    2, 5, 1, 2, 2, 6, 3, 0, 2, 10, 4, 0, 3, 2, 10, 0,
    4, 1, 8, 0, 5, 0, 4, 0, 5, 4, 4, 1, 5, 8, 2, 0,
    6, 1, 3, 0, 6, 4, 4, 1, 6, 8, 3, 0, 7, 2, 10, 0,
    8, 3, 2, 0, 8, 7, 2, 0, 8, 11, 2, 0, 9, 2, 2, 0,
    9, 8, 2, 0, 9, 12, 1, 0, 10, 1, 2, 0, 10, 9, 2, 0,
    11, 0, 2, 0, 11, 10, 2, 0, 255
};
static const unsigned char spr_bat0[] = {
    0, 0, 2, 0, 0, 14, 2, 0, 1, 0, 3, 0, 1, 6, 2, 0,
    1, 11, 3, 0, 2, 1, 12, 0, 3, 2, 2, 0, 3, 4, 1, 1,
    3, 5, 4, 0, 3, 9, 1, 1, 3, 10, 2, 0, 4, 3, 8, 0,
    5, 4, 1, 0, 5, 6, 2, 0, 5, 9, 1, 0, 255
};
static const unsigned char spr_bat1[] = {
    1, 4, 2, 0, 1, 8, 2, 0, 2, 2, 10, 0, 3, 1, 3, 0,
    3, 4, 1, 1, 3, 5, 4, 0, 3, 9, 1, 1, 3, 10, 3, 0,
    4, 0, 14, 0, 5, 1, 2, 0, 5, 5, 4, 0, 5, 11, 2, 0, 255
};

static const unsigned char *rn_p;
static int rn_x, rn_y, rn_body, rn_mirror, rn_col;

static void draw_runs(int x, int y, const unsigned char *tab,
                      int body, int mirror)
{
    rn_x = x; rn_y = y; rn_body = body; rn_mirror = mirror;
    rn_p = tab;
    while (*rn_p != 255) {
        rn_col = rn_p[3] == 0 ? rn_body :
                 rn_p[3] == 1 ? (rn_body == COL_YELLOW ?
                                 COL_RED : COL_YELLOW) :
                 (rn_body == COL_GREEN ? COL_RED : COL_BLUE);
        if (rn_body == COL_BLUE && rn_p[3] == 1)
            rn_col = COL_YELLOW;        /* olhos do morcego */
        rect_fast(rn_x + (rn_mirror ? 16 - rn_p[1] - rn_p[2]
                                    : rn_p[1]),
                  rn_y + rn_p[0], rn_p[2], 1, rn_col);
        rn_p += 4;
    }
}

/* ---------------- o reino: 20 salas ----------------
 * Saidas N,S,E,O (-1 = parede). Portao: 0 nenhum, 1 dourado,
 * 2 azul, 3 vermelho (chave de mesmo numero-1 abre, e fica
 * aberto). No labirinto escuro algumas saidas nao sao
 * reciprocas, como no original: entrar por um lado e sair
 * por outro nao devolve ao mesmo lugar. */
struct roomdef {
    unsigned char bg, wall, dark, gate;
    signed char ex[4];
};
static const struct roomdef rooms[NROOMS] = {
    /* 0 interior dourado */ {0,1,0,0, {-1, 1,-1,-1}},
    /* 1 exterior dourado */ {0,1,0,1, { 0, 2, 3, 4}},
    /* 2 campo sul        */ {0,2,0,0, { 1,-1, 5, 6}},
    /* 3 campo leste      */ {0,2,0,0, { 7, 5,-1, 1}},
    /* 4 campo oeste      */ {0,2,0,0, { 8, 6, 1,-1}},
    /* 5 rio (espada)     */ {2,0,0,0, { 3,-1, 9, 2}},
    /* 6 campo sudoeste   */ {0,2,0,0, { 4,10, 2,-1}},
    /* 7 exterior azul    */ {0,2,0,2, {11, 3,12,-1}},
    /* 8 exterior vermelho*/ {0,3,0,3, {13, 4,-1,14}},
    /* 9 entrada labirinto*/ {1,2,0,0, {12,15,-1, 5}},
    /*10 escuro (ponte)   */ {0,2,1,0, { 6,16,15,-1}},
    /*11 interior azul    */ {0,2,0,0, {-1, 7,-1,-1}},
    /*12 nordeste (ch.azul*/ {1,2,0,0, {-1, 9,-1, 7}},
    /*13 interior vermelho*/ {0,3,0,0, {-1, 8,-1,-1}},
    /*14 escuro           */ {0,2,1,0, {-1,10, 8,17}},
    /*15 escuro           */ {0,2,1,0, { 9,19,18,10}},
    /*16 escuro           */ {0,2,1,0, {10,-1,17,-1}},
    /*17 escuro           */ {0,2,1,0, {14,-1,18,16}},
    /*18 escuro           */ {0,2,1,0, {-1,19,-1,17}},
    /*19 secreta (ch.verm)*/ {1,2,0,0, {18,-1,-1,-1}}
};
static const char *room_name_tab[9] = {
    "CASTELO DOURADO", "CAMPO", "RIO", "CASTELO AZUL",
    "CASTELO VERMELHO", "LABIRINTO", "LABIRINTO ESCURO",
    "SALA SECRETA", "NORDESTE"
};
static const unsigned char room_name_idx[NROOMS] = {
    0,0,1,1,1,2,1,3,4,5,6,3,8,4,6,6,6,6,6,7
};
/* coordenadas da tela, faixa de jogo y16..191, bordas 8px */
/* obstaculos internos x,y,w,h em tabela esparsa */
static const unsigned char obs_start[NROOMS] = {0,3,7,9,11,13,17,19,23,27,29,31,34,36,39,41,43,45,47,50};
static const unsigned char obs_count[NROOMS] = {3,4,2,2,2,4,2,4,4,2,2,3,2,3,2,2,2,2,3,1};
static const unsigned char obs[51][4] = {
    {52,28,24,10},
    {24,56,8,44},
    {96,56,8,44},
    {16,24,16,20},
    {96,24,16,20},
    {20,120,12,28},
    {96,120,12,28},
    {16,120,28,16},
    {84,56,28,16},
    {24,48,36,8},
    {68,140,36,8},
    {24,140,36,8},
    {68,48,36,8},
    {56,40,8,44},
    {56,128,8,44},
    {16,56,24,12},
    {88,132,24,12},
    {20,80,32,8},
    {76,120,32,8},
    {16,24,16,20},
    {96,24,16,20},
    {20,120,12,28},
    {96,120,12,28},
    {16,24,16,20},
    {96,24,16,20},
    {20,120,12,28},
    {96,120,12,28},
    {8,64,72,8},
    {48,128,72,8},
    {40,24,8,64},
    {80,104,8,72},
    {52,28,24,10},
    {24,56,8,44},
    {96,56,8,44},
    {24,64,32,8},
    {72,128,32,8},
    {52,28,24,10},
    {24,56,8,44},
    {96,56,8,44},
    {8,80,64,8},
    {56,136,64,8},
    {56,24,8,68},
    {56,120,8,64},
    {24,24,8,80},
    {96,88,8,96},
    {8,120,80,8},
    {40,56,80,8},
    {40,96,48,8},
    {16,40,8,48},
    {104,128,8,48},
    {8,104,112,8}
};
static const unsigned char obj_color[NOBJ] = {
    COL_YELLOW, COL_BLUE, COL_RED, COL_YELLOW,
    COL_RED, COL_YELLOW, COL_YELLOW
};
static const char *obj_names[NOBJ] = {
    "CHAVE", "CHAVE", "CHAVE", "ESPADA", "IMA", "PONTE",
    "CALICE"
};
/* caixa de cada objeto no chao */
static const unsigned char obj_w[NOBJ] =
    { 10, 10, 10, 8, 10, 24, 10 };
static const unsigned char obj_h[NOBJ] =
    { 8, 8, 8, 12, 10, 24, 12 };

static int hud_dirty;
static int invuln_timer;
static int prev_input;
static int swap_timer;
static int bat_dx, bat_dy, bat_hop, bat_frame;
static int dragon_acc[3];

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

/* ---------------- desenho da sala ---------------- */

static int clip_x, clip_y, clip_w, clip_h;

/* retangulo recortado a caixa clip_* */
static int rc_x2, rc_y2;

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

/* pinta o fundo (chao, bordas, portao, obstaculos) no clip */
static int bg_i;
static const struct roomdef *bg_r;
static const unsigned char *bg_o;

static void bg_paint(void)
{
    bg_r = &rooms[room];
    rect_clip(0, PLAY_Y0, 128, 176, bg_r->bg);
    rect_clip(0, PLAY_Y0, 128, 8, bg_r->wall);
    rect_clip(0, 184, 128, 8, bg_r->wall);
    rect_clip(0, PLAY_Y0, 8, 176, bg_r->wall);
    rect_clip(120, PLAY_Y0, 8, 176, bg_r->wall);
    if (bg_r->ex[0] >= 0) rect_clip(52, PLAY_Y0, 24, 8, bg_r->bg);
    if (bg_r->ex[1] >= 0) rect_clip(52, 184, 24, 8, bg_r->bg);
    if (bg_r->ex[2] >= 0) rect_clip(120, 92, 8, 24, bg_r->bg);
    if (bg_r->ex[3] >= 0) rect_clip(0, 92, 8, 24, bg_r->bg);
    if (bg_r->gate && !castle_open[bg_r->gate - 1]) {
        for (bg_i = 0; bg_i < 6; bg_i++)
            rect_clip(53 + bg_i * 4, PLAY_Y0, 2, 8, bg_r->wall);
        rect_clip(52, PLAY_Y0 + 3, 24, 2, bg_r->wall);
    }
    for (bg_i = 0; bg_i < obs_count[room]; bg_i++) {
        bg_o = obs[obs_start[room] + bg_i];
        rect_clip(bg_o[0], bg_o[1], bg_o[2], bg_o[3], bg_r->wall);
    }
}

static void bg_rect(int x, int y, int w, int h)
{
    clip_x = x; clip_y = y; clip_w = w; clip_h = h;
    if (rooms[room].dark)
        rect_clip(0, PLAY_Y0, 128, 176, COL_BLUE);
    else
        bg_paint();
}

static void draw_hud(void)
{
    const char *nm;
    int w;
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    draw_text(2, 1, "PONTOS", COL_GREEN, 1);
    draw_num(28, 1, score, 5, COL_YELLOW);
    draw_text(54, 1, "VIDAS", COL_GREEN, 1);
    draw_num(76, 1, lives, 1, COL_YELLOW);
    draw_text(86, 1, "NIVEL", COL_GREEN, 1);
    draw_num(108, 1, level > 9 ? 9 : level, 1, COL_YELLOW);
    draw_text(2, 9, "OBJ", COL_GREEN, 1);
    if (carrying >= 0 && hero_y < 168) {
        rect_fast(16, 9, 4, 5, obj_color[carrying]);
        draw_text(22, 9, obj_names[carrying], COL_YELLOW, 1);
    } else {
        draw_text(16, 9, "NADA", COL_YELLOW, 1);
    }
    nm = room_name_tab[room_name_idx[room]];
    w = (int)strlen(nm) * 4 - 1;
    draw_text(126 - w, 9, nm, COL_GREEN, 1);
    hud_dirty = 0;
}

/* ---------------- objetos desenhados a mao ---------------- */

static void draw_bridge(int x, int y, int w, int h)
{
    int i;
    rect_fast(x, y, w, h, COL_YELLOW);
    for (i = 4; i < w; i += 6)
        rect_fast(x + i, y, 2, h, COL_BLUE);
    rect_fast(x, y, w, 2, COL_RED);
    rect_fast(x, y + h - 2, w, 2, COL_RED);
}

static const signed char obj_rects[] = {
    /* chave */ 0,0,5,5,4, 1,1,3,3,5, 5,2,5,2,4, 8,4,2,3,4,
                5,4,2,2,4, -1,
    /* espada */ 3,0,2,8,1, 0,8,8,2,3, 3,10,2,2,2, -1,
    /* ima */ 0,0,3,8,3, 7,0,3,8,3, 0,7,10,3,3, 0,0,3,3,1,
              7,0,3,3,1, -1,
    /* calice */ 0,0,10,3,1, 1,3,8,3,1, 4,4,2,2,3, 4,6,2,4,1,
                 1,10,8,2,1, -1
};
static const unsigned char obj_rect_off[4] = {0, 26, 42, 68};
static const signed char *do_p;
static int do_id, do_x, do_y;

static void draw_obj(int id, int x, int y)
{
    do_id = id; do_x = x; do_y = y;
    if (do_y > 184 - obj_h[id]) do_y = 184 - obj_h[id];
    if (do_y < PLAY_Y0) do_y = PLAY_Y0;
    if (id == OBJ_BRIDGE) {
        draw_bridge(do_x, do_y, 24, 24);
        return;
    }
    do_p = obj_rects + obj_rect_off[id <= OBJ_KEY_R ? 0 :
           id == OBJ_SWORD ? 1 : id == OBJ_MAGNET ? 2 : 3];
    while (*do_p >= 0) {
        rect_fast(do_x + do_p[0], do_y + do_p[1], do_p[2],
                  do_p[3], do_p[4] == 4 ? obj_color[do_id] :
                  do_p[4] == 5 ? (rooms[room].dark ? COL_GREEN :
                                  rooms[room].bg) : do_p[4]);
        do_p += 5;
    }
}

static void draw_hero(void)
{
    if (invuln_timer > 0 && (frame_no & 2))
        return;                         /* piscando */
    rect_fast(hero_x - 1, hero_y - 1, 8, 8, COL_BLUE);
    rect_fast(hero_x, hero_y, 6, 6, COL_YELLOW);
    if (carrying >= 0 && hero_y < 168) {
        if (carrying == OBJ_BRIDGE)
            draw_bridge(hero_x - 5, hero_y + 8, 16, 8);
        else
            draw_obj(carrying, hero_x - 2, hero_y + 8);
    }
}

/* posicoes desenhadas no quadro anterior (apagar incremental) */
static int old_hero_x, old_hero_y, old_room;
static int old_bat_x, old_bat_y, old_bat_room;
static int old_dr_x[3], old_dr_y[3], old_dr_room[3];
static int old_light_x, old_light_y;

static int ee_i;

static void erase_entities(void)
{
    
    if (old_room != room)
        return;
    bg_rect(old_hero_x - 6, old_hero_y - 2, 20, 24);
    if (old_bat_room == room)
        bg_rect(old_bat_x - 1, old_bat_y - 1, 20, 20);
    for (ee_i = 0; ee_i < 3; ee_i++)
        if (old_dr_room[ee_i] == room)
            bg_rect(old_dr_x[ee_i] - 1, old_dr_y[ee_i] - 1, 18, 14);
}

/* circulo de luz do labirinto escuro: meia-largura por dy */
static const unsigned char light_half[29] = {
    28,28,28,27,27,27,26,26,25,25,24,23,22,21,20,
    19,18,17,15,14,13,11,10,8,7,5,4,2,0
};

static int lt_cx, lt_cy, lt_dy, lt_hw;

static void draw_light(void)
{
    lt_cx = hero_x + 3;
    lt_cy = hero_y + 3;
    bg_rect(old_light_x - 30, old_light_y - 30, 60, 60);
    for (lt_dy = -28; lt_dy <= 28; lt_dy++) {
        if (lt_cy + lt_dy < PLAY_Y0 || lt_cy + lt_dy > 191)
            continue;
        lt_hw = light_half[lt_dy < 0 ? -lt_dy : lt_dy];
        clip_x = lt_cx - lt_hw;
        clip_y = lt_cy + lt_dy;
        clip_w = lt_hw * 2;
        clip_h = 1;
        bg_paint();
    }
    old_light_x = lt_cx;
    old_light_y = lt_cy;
}

static int il_dx, il_dy;

static int in_light(int x, int y)
{
    if (!rooms[room].dark)
        return 1;
    il_dx = x - hero_x - 3;
    il_dy = y - hero_y - 3;
    if (il_dx < 0) il_dx = -il_dx;
    if (il_dy < 0) il_dy = -il_dy;
    return il_dx <= 28 && il_dy <= 28 && il_dx + il_dy <= 42;
}

static int de_i;

static void draw_entities(void)
{
    if (rooms[room].dark)
        draw_light();
    for (de_i = 0; de_i < NOBJ; de_i++)
        if (objs[de_i].room == room &&
            in_light(objs[de_i].x + 4, objs[de_i].y + 4))
            draw_obj(de_i, objs[de_i].x, objs[de_i].y);
    if (bat_room == room && in_light(bat_x + 8, bat_y + 4))
        draw_runs(bat_x, bat_y,
                  (bat_frame & 4) ? spr_bat1 : spr_bat0,
                  COL_BLUE, bat_dx < 0);
    for (de_i = 0; de_i < 3; de_i++)
        if (dragons[de_i].alive && dragons[de_i].room == room &&
            in_light(dragons[de_i].x + 8, dragons[de_i].y + 6)) {
            /* sombra azul: o dragao verde nao some no campo */
            rect_fast(dragons[de_i].x - 1, dragons[de_i].y - 1,
                      18, 14, COL_BLUE);
            draw_runs(dragons[de_i].x, dragons[de_i].y,
                      spr_dragon, dragons[de_i].color,
                      dragons[de_i].x > hero_x);
        }
    draw_hero();
    old_hero_x = hero_x; old_hero_y = hero_y; old_room = room;
    old_bat_x = bat_x; old_bat_y = bat_y; old_bat_room = bat_room;
    for (de_i = 0; de_i < 3; de_i++) {
        old_dr_x[de_i] = dragons[de_i].x;
        old_dr_y[de_i] = dragons[de_i].y;
        old_dr_room[de_i] = dragons[de_i].room;
    }
}

static void draw_room_full(void)
{
    bg_rect(0, PLAY_Y0, 128, 176);
    old_light_x = hero_x + 3;
    old_light_y = hero_y + 3;
    draw_entities();
    hud_dirty = 1;
}

/* ---------------- colisao e movimento ---------------- */

static int overlap(int x, int y, int w, int h,
                   int x2, int y2, int w2, int h2)
{
    return x < x2 + w2 && x2 < x + w && y < y2 + h2 && y2 < y + h;
}

/* sobre a ponte largada, paredes internas nao bloqueiam */
static int on_bridge(int x, int y)
{
    if (objs[OBJ_BRIDGE].room != room)
        return 0;
    return overlap(x, y, 6, 6, objs[OBJ_BRIDGE].x,
                   objs[OBJ_BRIDGE].y, 24, 24);
}

static int co_i;
static const struct roomdef *co_r;
static const unsigned char *co_o;

static int collides(int x, int y)
{
    co_r = &rooms[room];
    if (x < 8 && !(co_r->ex[3] >= 0 && y + 6 > 92 && y < 116))
        return 1;
    if (x + 6 > 120 && !(co_r->ex[2] >= 0 && y + 6 > 92 && y < 116))
        return 1;
    if (y < 24 && !(co_r->ex[0] >= 0 && x + 6 > 52 && x < 76 &&
                    !(co_r->gate && !castle_open[co_r->gate - 1])))
        return 1;
    if (y + 6 > 184 && !(co_r->ex[1] >= 0 && x + 6 > 52 && x < 76))
        return 1;
    if (!on_bridge(x, y))
        for (co_i = 0; co_i < obs_count[room]; co_i++) {
            co_o = obs[obs_start[room] + co_i];
            if (overlap(x, y, 6, 6, co_o[0], co_o[1],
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
    draw_room_full();
    if (room == 0 && carrying == OBJ_CHALICE) {
        win_flag = 1;
        add_score(500);
        sfx_start(4);
    }
}

/* tenta abrir o portao norte com a chave carregada */
static void try_gate(void)
{
    const struct roomdef *r = &rooms[room];
    if (r->gate && !castle_open[r->gate - 1] &&
        carrying == r->gate - 1 &&
        hero_y <= 28 && hero_x + 6 > 52 && hero_x < 76) {
        castle_open[r->gate - 1] = 1;
        unlocks++;
        add_score(50);
        sfx_start(2);
        bg_rect(48, PLAY_Y0, 32, 12);
    }
}

static int mh_step, mh_sx, mh_sy, mh_k;

static void move_hero(int input, int dt)
{
    mh_step = 2 * dt;
    mh_sx = (input & MOVE_RIGHT) ? 1 : (input & MOVE_LEFT) ? -1 : 0;
    mh_sy = (input & MOVE_DOWN) ? 1 : (input & MOVE_UP) ? -1 : 0;
    for (mh_k = 0; mh_k < mh_step; mh_k++) {
        if (mh_sx && !collides(hero_x + mh_sx, hero_y))
            hero_x += mh_sx;
        if (mh_sy && !collides(hero_x, hero_y + mh_sy))
            hero_y += mh_sy;
    }
    try_gate();
    if (hero_x <= -2 && rooms[room].ex[3] >= 0)
        enter_room(rooms[room].ex[3], 114, hero_y);
    else if (hero_x >= 124 && rooms[room].ex[2] >= 0)
        enter_room(rooms[room].ex[2], 8, hero_y);
    else if (hero_y <= 12 && rooms[room].ex[0] >= 0)
        enter_room(rooms[room].ex[0], hero_x, 176);
    else if (hero_y >= 188 && rooms[room].ex[1] >= 0)
        enter_room(rooms[room].ex[1], hero_x, 26);
}

/* ---------------- objetos: pegar, soltar, ima ---------------- */

static struct obj *dc_o;

static void drop_carried(void)
{
    if (carrying < 0)
        return;
    dc_o = &objs[carrying];
    dc_o->room = room;
    if (carrying == OBJ_BRIDGE) {
        dc_o->x = hero_x - 9;
        dc_o->y = hero_y - 9;
    } else {
        dc_o->x = hero_x - 2;
        dc_o->y = hero_y + 8;
    }
    if (dc_o->x < 8) dc_o->x = 8;
    if (dc_o->x > 112) dc_o->x = 112;
    if (dc_o->y < 24) dc_o->y = 24;
    if (dc_o->y > 184 - obj_h[carrying])
        dc_o->y = 184 - obj_h[carrying];
    dc_o->lock = 1;
    carrying = -1;
    hud_dirty = 1;
}

static int uo_i, uo_dt;
static struct obj *uo_o;

static void update_objects(int input, int dt)
{
    uo_dt = dt;
    if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE) &&
        carrying >= 0) {
        drop_carried();
        sfx_start(5);
    }
    for (uo_i = 0; uo_i < NOBJ; uo_i++) {
        uo_o = &objs[uo_i];
        if (uo_o->room != room)
            continue;
        if (overlap(hero_x, hero_y, 6, 6, uo_o->x, uo_o->y,
                    obj_w[uo_i], obj_h[uo_i])) {
            if (carrying < 0 && !uo_o->lock) {
                carrying = uo_i;
                uo_o->room = -1;
                hud_dirty = 1;
                sfx_start(1);
                if (uo_i == OBJ_CHALICE)
                    add_score(100);
                if (room == 0 && carrying == OBJ_CHALICE &&
                    !win_flag) {
                    win_flag = 1;
                    add_score(500);
                    sfx_start(4);
                }
                bg_rect(uo_o->x - 1, uo_o->y - 1,
                        obj_w[uo_i] + 2, obj_h[uo_i] + 2);
            }
        } else {
            uo_o->lock = 0;
        }
    }
    if (carrying == OBJ_MAGNET) {
        for (uo_i = 0; uo_i < NOBJ; uo_i++) {
            uo_o = &objs[uo_i];
            if (uo_o->room != room || uo_i == OBJ_MAGNET)
                continue;
            bg_rect(uo_o->x - 1, uo_o->y - 1,
                    obj_w[uo_i] + 2, obj_h[uo_i] + 2);
            if (uo_o->x + 4 < hero_x + 3) uo_o->x += uo_dt;
            if (uo_o->x + 4 > hero_x + 3) uo_o->x -= uo_dt;
            if (uo_o->y + 4 < hero_y + 3) uo_o->y += uo_dt;
            if (uo_o->y + 4 > hero_y + 3) uo_o->y -= uo_dt;
        }
    }
}

/* ---------------- dragoes e morcego ---------------- */

static int room_allowed(int nr)
{
    /* bichos nao entram nos interiores nem na sala secreta:
       evita objeto essencial preso onde o heroi nao alcanca */
    return nr >= 0 && nr != 0 && nr != 11 && nr != 13 && nr != 19;
}

static void place_at_edge(int *x, int *y, int from_dir)
{
    /* from_dir: lado por onde entrou (0 N 1 S 2 E 3 O) */
    if (from_dir == 0) { *x = 56; *y = 28; }
    else if (from_dir == 1) { *x = 56; *y = 164; }
    else if (from_dir == 2) { *x = 100; *y = 96; }
    else { *x = 12; *y = 96; }
}

static int pick_exit(int from)
{
    int tries, dir, nr;
    for (tries = 0; tries < 8; tries++) {
        dir = rand16() & 3;
        nr = rooms[from].ex[dir];
        if (room_allowed(nr))
            return dir;
    }
    return -1;
}

static int ud_i, ud_dir, ud_flee, ud_dt;
static struct dragon *ud_d;

static void update_dragons(int dt)
{
    ud_dt = dt;
    for (ud_i = 0; ud_i < 3; ud_i++) {
        ud_d = &dragons[ud_i];
        if (!ud_d->alive) {
            if (--ud_d->timer <= 0) {
                ud_d->alive = 1;
                ud_d->room = ud_d->home;
                place_at_edge(&ud_d->x, &ud_d->y, 1);
            }
            continue;
        }
        if (ud_d->room == room) {
            ud_flee = (carrying == OBJ_SWORD);
            dragon_acc[ud_i] += ud_dt * (11 + level * 2);
            while (dragon_acc[ud_i] >= 16) {
                dragon_acc[ud_i] -= 16;
                if (ud_d->x + 7 < hero_x + 3)
                    ud_d->x += ud_flee ? -1 : 1;
                else if (ud_d->x + 7 > hero_x + 3)
                    ud_d->x += ud_flee ? 1 : -1;
                if (ud_d->y + 6 < hero_y + 3)
                    ud_d->y += ud_flee ? -1 : 1;
                else if (ud_d->y + 6 > hero_y + 3)
                    ud_d->y += ud_flee ? 1 : -1;
                if (ud_d->x < 8) ud_d->x = 8;
                if (ud_d->x > 104) ud_d->x = 104;
                if (ud_d->y < 24) ud_d->y = 24;
                if (ud_d->y > 172) ud_d->y = 172;
            }
            ud_d->timer = 160 + (rand16() & 127);
        } else if (--ud_d->timer <= 0) {
            ud_dir = pick_exit(ud_d->room);
            if (ud_dir >= 0) {
                ud_d->room = rooms[ud_d->room].ex[ud_dir];
                place_at_edge(&ud_d->x, &ud_d->y, ud_dir ^ 1);
            }
            ud_d->timer = 140 + (rand16() & 127);
        }
    }
}

static int ub_i, ub_dir, ub_step, ub_dt, ub_tmp;
static struct obj *ub_o;

/* tenta sair da sala pelo vao na direcao dir; devolve 1 se saiu */
static int bat_exit(int dir)
{
    if (rooms[bat_room].ex[dir] < 0 ||
        !room_allowed(rooms[bat_room].ex[dir]))
        return 0;
    bat_room = rooms[bat_room].ex[dir];
    place_at_edge(&bat_x, &bat_y, dir ^ 1);
    return 1;
}

static void update_bat(int dt)
{
    ub_dt = dt;
    bat_frame += dt;
    if (swap_timer > 0)
        swap_timer -= dt;
    for (ub_step = 0; ub_step < ub_dt; ub_step++) {
        bat_x += bat_dx;
        bat_y += bat_dy;
        if (bat_x < 8 || bat_x > 104) {
            if (!(bat_y + 8 > 92 && bat_y < 116 &&
                  bat_exit(bat_x < 8 ? 3 : 2))) {
                bat_dx = -bat_dx;
                bat_x += bat_dx * 2;
            }
        }
        if (bat_y < 24 || bat_y > 176) {
            if (!(bat_x + 16 > 52 && bat_x < 76 &&
                  bat_exit(bat_y < 24 ? 0 : 1))) {
                bat_dy = -bat_dy;
                bat_y += bat_dy * 2;
            }
        }
    }
    if (--bat_hop <= 0) {
        ub_dir = pick_exit(bat_room);
        if (ub_dir >= 0)
            bat_exit(ub_dir);
        bat_hop = 300 + (rand16() & 255);
    }
    if (bat_carrying >= 0) {
        objs[bat_carrying].x = bat_x + 3;
        objs[bat_carrying].y = bat_y + 8;
    }
    if (swap_timer <= 0) {
        for (ub_i = 0; ub_i < NOBJ; ub_i++) {
            ub_o = &objs[ub_i];
            if (ub_o->room == bat_room &&
                overlap(bat_x, bat_y, 16, 8, ub_o->x,
                        ub_o->y, obj_w[ub_i], obj_h[ub_i])) {
                if (bat_carrying >= 0) {
                    objs[bat_carrying].room = bat_room;
                    objs[bat_carrying].x = ub_o->x;
                    objs[bat_carrying].y = ub_o->y;
                    objs[bat_carrying].lock = 1;
                }
                bat_carrying = ub_i;
                ub_o->room = -2;
                swaps++;
                swap_timer = 60;
                sfx_start(7);
                break;
            }
        }
        if (swap_timer <= 0 && bat_room == room &&
            carrying >= 0 &&
            overlap(bat_x, bat_y, 16, 8, hero_x, hero_y, 6, 6)) {
            ub_tmp = carrying;
            carrying = bat_carrying;
            if (carrying >= 0)
                objs[carrying].room = -1;
            bat_carrying = ub_tmp;
            objs[ub_tmp].room = -2;
            swaps++;
            swap_timer = 60;
            hud_dirty = 1;
            sfx_start(7);
        }
    }
}

/* ---------------- partida ---------------- */

static void reset_dragons_home(void)
{
    int i;
    for (i = 0; i < 3; i++) {
        dragons[i].alive = 1;
        dragons[i].room = dragons[i].home;
        dragons[i].timer = 200 + i * 80;
        dragon_acc[i] = 0;
    }
    dragons[0].x = 56; dragons[0].y = 60;   /* verde, leste */
    dragons[1].x = 56; dragons[1].y = 60;   /* vermelho, oeste */
    dragons[2].x = 56; dragons[2].y = 130;  /* amarelo, cast. verm. */
}

static void init_game(void)
{
    int i;
    score = 0;
    lives = 3;
    deaths = 0;
    kills = 0;
    unlocks = 0;
    swaps = 0;
    win_flag = 0;
    carrying = -1;
    bat_carrying = -1;
    invuln_timer = 40;
    swap_timer = 0;
    for (i = 0; i < 3; i++)
        castle_open[i] = 0;
    /* objetos nos lugares iniciais: sala, x, y */
    {
        static const unsigned char obj_init[NOBJ][3] = {
            {2,59,148}, {12,59,96}, {19,59,150}, {5,28,96},
            {11,59,64}, {10,16,150}, {13,59,64}
        };
        for (i = 0; i < NOBJ; i++) {
            objs[i].room = obj_init[i][0];
            objs[i].x = obj_init[i][1];
            objs[i].y = obj_init[i][2];
            objs[i].lock = 0;
        }
    }
    dragons[0].home = 3;  dragons[0].color = COL_GREEN;
    dragons[1].home = 4;  dragons[1].color = COL_RED;
    dragons[2].home = 8;  dragons[2].color = COL_YELLOW;
    reset_dragons_home();
    bat_room = 9; bat_x = 56; bat_y = 96;
    bat_dx = 1; bat_dy = 1; bat_hop = 400; bat_frame = 0;
    room = 1;
    hero_x = 61;
    hero_y = 120;
    old_room = -1;
    mirror_score();
    draw_hud();
    draw_room_full();
}

static int pg_input;
static unsigned int pg_last, pg_now;
static int pg_dt;

static void death_respawn(void)
{
    deaths++;
    lives--;
    sfx_start(3);
    drop_carried();
    hud_dirty = 1;
    if (lives <= 0)
        return;
    room = 1;
    hero_x = 61;
    hero_y = 120;
    invuln_timer = 80;
    reset_dragons_home();
    draw_room_full();
}

/* joga ate vencer ou acabarem as vidas; devolve 1 se venceu */
static int play_game(void)
{
    int i;
    init_game();
    pg_last = ticks;
    prev_input = 0xFFFF;
    while (lives > 0 && !win_flag) {
        pg_now = ticks;
        pg_dt = (int)((pg_now - pg_last + 9U) / 18U);
        pg_last = pg_now;
        if (pg_dt < 1) pg_dt = 1;
        if (pg_dt > 3) pg_dt = 3;
        pg_input = read_input();
        erase_entities();
        move_hero(pg_input, pg_dt);
        if (win_flag)
            break;
        update_objects(pg_input, pg_dt);
        if (win_flag)
            break;
        update_dragons(pg_dt);
        update_bat(pg_dt);
        if (invuln_timer > 0)
            invuln_timer -= pg_dt;
        /* encontro com dragao: espada mata, senao engole */
        for (i = 0; i < 3; i++) {
            struct dragon *d = &dragons[i];
            if (d->alive && d->room == room &&
                overlap(hero_x, hero_y, 6, 6,
                        d->x + 2, d->y + 2, 12, 9)) {
                if (carrying == OBJ_SWORD) {
                    d->alive = 0;
                    d->timer = 1800;    /* ~90 s p/ renascer */
                    kills++;
                    add_score(100);
                    sfx_start(6);
                    bg_rect(d->x - 1, d->y - 1, 18, 14);
                } else if (invuln_timer <= 0) {
                    death_respawn();
                    break;
                }
            }
        }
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

/* ---------------- titulo, vitoria e fim ---------------- */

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
static const unsigned char title_rects[][5] = {
    {16,52,18,52,1}, {94,52,18,52,1}, {34,68,60,36,1},
    {52,78,24,26,2}, {0,104,128,8,0}, {44,114,8,8,2},
    {45,115,6,6,1}
};

static void title_screen(void)
{
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_text_c(6, "ADVENTURE", COL_YELLOW, 3);
    for (ts_i = 0; ts_i < 7; ts_i++)
        rect_fast(title_rects[ts_i][0], title_rects[ts_i][1],
                  title_rects[ts_i][2], title_rects[ts_i][3],
                  title_rects[ts_i][4]);
    for (ts_i = 0; ts_i < 3; ts_i++) {
        rect_fast(16 + ts_i * 7, 46, 4, 6, COL_YELLOW);
        rect_fast(94 + ts_i * 7, 46, 4, 6, COL_YELLOW);
    }
    for (ts_i = 0; ts_i < 6; ts_i++)
        rect_fast(53 + ts_i * 4, 78, 2, 26, COL_RED);
    draw_runs(20, 112, spr_dragon, COL_GREEN, 0);
    draw_runs(92, 112, spr_bat0, COL_RED, 0);
    room = 1;
    draw_obj(OBJ_CHALICE, 59, 124);
    {
        static const struct txt lines[] = {
            {255, 140, COL_YELLOW, 1, "M TECLADO FOGO JOYSTICK"},
            {255, 148, COL_GREEN, 1, "Q SOBE A DESCE O P LADOS"},
            {255, 156, COL_GREEN, 1, "FOGO SOLTA OBJETO"},
            {255, 168, COL_RED, 1, "TRAGA O CALICE AO CASTELO"},
            {255, 180, COL_GREEN, 1, "MARCELO COELHO SILVA"}
        };
        draw_texts(lines, 5);
    }
    wait_fire();
}

static void end_screen(int won)
{
    rect_fast(14, 58, 100, 76, COL_GREEN);
    rect_fast(16, 60, 96, 72, COL_BLUE);
    if (won) {
        draw_text_c(68, "VOCE VENCEU!", COL_YELLOW, 2);
        draw_text_c(96, "CALICE NO CASTELO", COL_GREEN, 1);
    } else {
        draw_text_c(68, "FIM DE JOGO", COL_YELLOW, 2);
        draw_text_c(92, "OS DRAGOES VENCERAM", COL_GREEN, 1);
    }
    draw_text(30, 112, "PONTOS", COL_GREEN, 1);
    draw_num(58, 112, score, 5, COL_YELLOW);
    draw_text_c(124, "FOGO CONTINUA", COL_GREEN, 1);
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
            level++;                /* reino de novo, mais rapido */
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

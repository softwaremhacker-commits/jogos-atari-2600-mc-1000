/*
 * HAUNTED HOUSE MC-1000 - porte homebrew para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica da mansao escura:
 * 4 andares de salas ligadas por portas e escadas, no escuro
 * so os olhos do heroi aparecem e o fosforo revela o entorno
 * por instantes; achar as 3 pecas da urna, deposita-las na
 * sala da porta da frente e sair; morcego, aranha e fantasma
 * perseguem e assustam (9 vidas/sustos), chaves destrancam
 * portas, o cetro afasta os monstros, um objeto por vez
 * (encostar em outro troca). Nenhum codigo, grafico, mapa ou
 * som do cartucho original foi copiado; mansao, desenhos e
 * sons sao originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado do Adventure MC-1000 / Freeway v2 /
 * HERO / River Raid (que funcionaram no MAME4droid):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de
 *    variaveis 0x0100-0x01FF reinicializada na partida
 *    (musica/shape desligados com 0xFF, MC_JOB/MC_JOBM=RET,
 *    placar espelhado em MC_SCOREA/MC_SCOREB) e IRQ da ROM
 *    NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde, amarelo, azul, vermelho).
 *    CSS=0 e deliberado: azul e a escuridao, verde e o chao
 *    iluminado pelo fosforo, vermelho sao paredes/moveis e a
 *    aranha, amarelo sao os olhos do heroi, a chama, as
 *    chaves, o cetro, as pecas da urna e o fantasma. O CSS=1
 *    (buff, ciano, magenta, laranja) nao tem um azul escuro
 *    para a noite nem vermelho verdadeiro para o perigo.
 *    RG6/HGR (256x192, 2 cores) foi descartado: sem cor nao
 *    ha como separar escuridao, luz do fosforo, monstros e
 *    objetos, que e o coracao do jogo.
 *  - Desenho incremental: apaga so a caixa das entidades com
 *    a escuridao e repinta o disco de luz do fosforo; troca
 *    de sala redesenha a cena. Nunca apaga a tela inteira
 *    por quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da
 *    matriz (IOA saida, IOB entrada).
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o
 *    modo: fogo = joystick (Q eletrico = baixo); M/espaco =
 *    teclado (Q sobe, A desce, O/P lados, M/espaco acende o
 *    fosforo). Sem isso Q geraria sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; quadro de
 *    ~20 fps (18 ticks) com compensacao por dt.
 *
 * Mansao desta versao: 16 salas (4 andares x 4 colunas),
 * escadas em colunas alternadas, portas trancadas conforme
 * o nivel (1 a 5, escolhido no titulo com O/P), 6 objetos
 * (2 chaves, cetro, 3 pecas da urna) e 3 monstros.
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
#define NROOMS      16
#define NOBJ        6
#define OBJ_KEY0    0
#define OBJ_KEY1    1
#define OBJ_SCEPTER 2
#define OBJ_URN0    3
#define MON_BAT     0
#define MON_SPIDER  1
#define MON_GHOST   2

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* estado exposto (o smoke test le pelo .map) */
int hero_x, hero_y;
int room;
int carrying;                   /* -1 nada, senao id do objeto */
int lives;                      /* sustos restantes (9) */
int score;
int deaths;
int scares;
int repels;
int unlocks;
int matches_lit;
int pieces_home;                /* pecas da urna depositadas */
int win_flag;
int level;                      /* dificuldade 1..5 */
int match_timer;                /* quadros de fosforo restantes */

/* objetos: room -1 = com o heroi, -3 = peca depositada */
struct obj { int room, x, y, lock; };
struct obj objs[NOBJ];
struct monster { int room, x, y, acc, timer; };
struct monster monsters[3];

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

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: susto/fosforo.
 * Mixer 0x5C: IOA saida, IOB entrada, tom A ligado, ruido
 * so no C; a varredura reescreve o mesmo valor no reg7. */

static int sfx_frames;
static int sfx_kind;    /* 1 pega 2 destranca 3 susto 4 vitoria
                           5 troca 6 deposita 7 fosforo 8 repele */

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
    static const unsigned char dur[9] =
        {0, 8, 30, 40, 90, 7, 24, 10, 12};
    if (sfx_frames > 0 && (sfx_kind == 3 || sfx_kind == 4) &&
        kind != 4)
        return;
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static int sfx_period, sfx_vol;

static void sfx_tick(int dt)
{
    /* periodo inicial e passo por quadro de cada efeito:
     * 1 pega 2 destranca 3 susto 4 vitoria 5 troca
     * 6 deposita 7 fosforo 8 repele */
    static const int sfx_start_p[9] =
        {0, 108, 255, 70, 255, 130, 120, 90, 224};
    static const signed char sfx_step[9] =
        {0, 14, -6, 14, -2, 18, -3, 0, 8};
    static const unsigned char sfx_vol_t[9] =
        {0, 10, 11, 13, 11, 10, 11, 6, 11};
    static const unsigned char sfx_dur[9] =
        {0, 8, 30, 40, 90, 7, 24, 10, 12};
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    sfx_period = sfx_start_p[sfx_kind] +
        sfx_step[sfx_kind] * (sfx_dur[sfx_kind] - sfx_frames);
    if (sfx_period < 50) sfx_period = 50;
    sfx_vol = sfx_vol_t[sfx_kind];
    ay_tone(0, sfx_frames <= 0 ? 0 : sfx_period,
            sfx_frames <= 0 ? 0 : sfx_vol);
    if ((sfx_kind == 3 || sfx_kind == 7) && sfx_frames > 0)
        ay_noise(7, sfx_kind == 3 ? 13 : 8);
    else
        ay_noise(16, 0);
}

/* sprites originais em runs (y,x,comprimento,codigo), 16 de
 * largura: codigo 0=corpo 1=amarelo 2=azul 3=vermelho 4=verde */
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
static const unsigned char spr_spider[] = {
    0, 1, 2, 0, 0, 13, 2, 0, 1, 2, 2, 0, 1, 12, 2, 0,
    2, 3, 10, 0, 3, 0, 3, 0, 3, 5, 6, 0, 3, 13, 3, 0,
    4, 1, 2, 0, 4, 5, 1, 1, 4, 6, 4, 0, 4, 10, 1, 1,
    4, 13, 2, 0, 5, 4, 8, 0, 6, 5, 6, 0, 7, 2, 2, 0,
    7, 12, 2, 0, 8, 1, 2, 0, 8, 13, 2, 0, 255
};
static const unsigned char spr_ghost[] = {
    0, 5, 6, 0, 1, 3, 10, 0, 2, 2, 12, 0, 3, 2, 3, 0,
    3, 5, 1, 2, 3, 6, 4, 0, 3, 10, 1, 2, 3, 11, 3, 0,
    4, 2, 12, 0, 5, 2, 5, 0, 5, 7, 2, 2, 5, 9, 5, 0,
    6, 2, 12, 0, 7, 2, 12, 0, 8, 2, 12, 0, 9, 2, 2, 0,
    9, 6, 4, 0, 9, 12, 2, 0, 10, 2, 2, 0, 10, 7, 2, 0,
    10, 12, 2, 0, 255
};

static const unsigned char *rn_p;
static int rn_x, rn_y, rn_body, rn_mirror, rn_col;

static void draw_runs(int x, int y, const unsigned char *tab,
                      int body, int mirror)
{
    static const unsigned char code_col[5] =
        {0, COL_YELLOW, COL_BLUE, COL_RED, COL_GREEN};
    rn_x = x; rn_y = y; rn_body = body; rn_mirror = mirror;
    rn_p = tab;
    while (*rn_p != 255) {
        rn_col = rn_p[3] == 0 ? rn_body : code_col[rn_p[3]];
        rect_fast(rn_x + (rn_mirror ? 16 - rn_p[1] - rn_p[2]
                                    : rn_p[1]),
                  rn_y + rn_p[0], rn_p[2], 1, rn_col);
        rn_p += 4;
    }
}

/* ---------------- a mansao: 4 andares x 4 salas ----------------
 * Sala = andar*4 + coluna (andar 0 = terreo). Portas leste/
 * oeste entre colunas vizinhas; escadas norte/sul so na
 * coluna de escada de cada ligacao entre andares. A porta da
 * frente e a saida oeste da sala 0. Portas trancadas: a porta
 * leste da sala r so esta trancada a partir do nivel
 * lock_min[r] (0 = nunca) e ate ser destrancada com chave. */
static const unsigned char stair_col[3] = {1, 3, 0};
static const unsigned char lock_min[NROOMS] = {
    0, 0, 4, 0, 0, 2, 0, 0, 0, 0, 2, 0, 0, 3, 0, 0
};
/* moveis internos: 2 blocos por sala (x,y,w,h) */
static const unsigned char obs[NROOMS][8] = {
    {20,36,24,10, 88,150,24,10},
    {88,36,24,10, 20,150,24,10},
    {20,56,10,36, 98,118,10,36},
    {98,56,10,36, 20,118,10,36},
    {20,150,24,10, 88,36,24,10},
    {20,36,10,40, 98,132,24,10},
    {88,150,24,10, 20,36,24,10},
    {20,118,10,36, 98,56,10,36},
    {88,36,24,10, 20,150,24,10},
    {20,56,10,36, 98,118,10,36},
    {20,36,24,10, 88,150,24,10},
    {98,118,10,36, 20,56,10,36},
    {20,150,24,10, 88,36,24,10},
    {88,150,10,26, 20,36,24,10},
    {20,118,10,36, 98,56,10,36},
    {88,36,24,10, 20,150,24,10}
};
static const unsigned char obj_color[NOBJ] = {
    COL_YELLOW, COL_YELLOW, COL_YELLOW,
    COL_YELLOW, COL_YELLOW, COL_YELLOW
};
static const char *obj_names[NOBJ] = {
    "CHAVE", "CHAVE", "CETRO", "URNA", "URNA", "URNA"
};
static const unsigned char obj_w[NOBJ] = {10, 10, 8, 10, 10, 10};
static const unsigned char obj_h[NOBJ] = {8, 8, 12, 10, 10, 10};

static int hud_dirty;
static int invuln_timer;
static int repel_timer;
static int prev_input;
static int bat_frame;
static int unlocked[NROOMS];

static int room_floor(int r) { return r >> 2; }
static int room_col(int r) { return r & 3; }
static int has_north(int r)
{
    return room_floor(r) < 3 &&
           room_col(r) == stair_col[room_floor(r)];
}
static int has_south(int r)
{
    return room_floor(r) > 0 &&
           room_col(r) == stair_col[room_floor(r) - 1];
}
static int door_locked_east(int r)
{
    return room_col(r) < 3 && lock_min[r] &&
           level >= lock_min[r] && !unlocked[r];
}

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

/* raio da luz: fosforo aceso, ou luz fraca permanente no
 * nivel 1; no escuro total, 0 (so os olhos e os monstros) */
static int cur_rad(void)
{
    if (match_timer > 0)
        return 46;
    if (level <= 1)
        return 36;
    return 0;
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

/* pinta o fundo iluminado da linha lt_y dentro do span
 * lt_x0..lt_x1 do disco de luz (chao ja pintado de verde):
 * paredes, janelas, portas, escadas e moveis que a linha e o
 * span alcancam. Direto com rect_fast, sem recorte 2D generico,
 * para o disco caber no quadro de ~20 fps. */
static int bg_i;
static const unsigned char *bg_o;
static int lt_x0, lt_x1, lt_y;

static void span_paint(int x, int w, unsigned char c)
{
    int x2 = x + w;
    if (x < lt_x0) x = lt_x0;
    if (x2 > lt_x1) x2 = lt_x1;
    if (x2 > x)
        rect_fast(x, lt_y, x2 - x, 1, c);
}

static void bg_paint_row(void)
{
    /* linha comum, longe das paredes laterais e sem movel:
     * o chao verde do disc_fill ja e o desenho final */
    if (lt_y >= 24 && lt_y < 184 && lt_x0 >= 8 && lt_x1 <= 120) {
        bg_o = &obs[room][0];
        if (lt_y < bg_o[1] || lt_y >= bg_o[1] + bg_o[3]) {
            bg_o = &obs[room][4];
            if (lt_y < bg_o[1] || lt_y >= bg_o[1] + bg_o[3])
                return;
        }
    }
    span_paint(0, 8, COL_RED);
    span_paint(120, 8, COL_RED);
    if (lt_y < 24) {
        span_paint(0, 128, COL_RED);
        if (has_north(room))
            span_paint(52, 24, lt_y == 20 ? COL_YELLOW : COL_GREEN);
    }
    if (lt_y >= 184) {
        span_paint(0, 128, COL_RED);
        if (has_south(room))
            span_paint(52, 24, lt_y == 188 ? COL_YELLOW : COL_GREEN);
    }
    if (lt_y >= 92 && lt_y < 116) {
        if (room_col(room) < 3)
            span_paint(120, 8, COL_GREEN);
        if (room_col(room) > 0)
            span_paint(0, 8, COL_GREEN);
        if (room == 0)
            span_paint(0, 8,
                       pieces_home >= 3 ? COL_GREEN : COL_YELLOW);
        if (door_locked_east(room)) {
            span_paint(121, 2, COL_RED);
            span_paint(125, 2, COL_RED);
            if (lt_y >= 102 && lt_y < 107)
                span_paint(121, 6, COL_YELLOW);
        }
        if (room_col(room) > 0 && door_locked_east(room - 1)) {
            span_paint(1, 2, COL_RED);
            span_paint(5, 2, COL_RED);
            if (lt_y >= 102 && lt_y < 107)
                span_paint(1, 6, COL_YELLOW);
        }
    }
    for (bg_i = 0; bg_i < 2; bg_i++) {
        bg_o = &obs[room][bg_i * 4];
        if (lt_y >= bg_o[1] && lt_y < bg_o[1] + bg_o[3])
            span_paint(bg_o[0], bg_o[2], COL_RED);
    }
}

/* apaga uma caixa com a escuridao (azul); a luz repinta por
 * cima no mesmo quadro quando ha fosforo/luz fraca */
static void bg_rect(int x, int y, int w, int h)
{
    clip_x = x; clip_y = y; clip_w = w; clip_h = h;
    rect_clip(0, PLAY_Y0, 128, 176, COL_BLUE);
}

static void draw_hud(void)
{
    static const struct txt labels[] = {
        {2, 1, COL_GREEN, 1, "VIDAS"},
        {32, 1, COL_GREEN, 1, "URNA"},
        {54, 1, COL_GREEN, 1, "-3"},
        {66, 1, COL_GREEN, 1, "ANDAR"},
        {96, 1, COL_GREEN, 1, "NIVEL"},
        {2, 9, COL_GREEN, 1, "OBJ"}
    };
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    draw_texts(labels, 6);
    draw_num(24, 1, lives, 1, COL_YELLOW);
    draw_num(50, 1, pieces_home, 1, COL_YELLOW);
    draw_num(88, 1, room_floor(room) + 1, 1, COL_YELLOW);
    draw_num(118, 1, level, 1, COL_YELLOW);
    draw_text(16, 9, carrying >= 0 ? obj_names[carrying] : "NADA",
              COL_YELLOW, 1);
    if (match_timer > 0)
        draw_text(84, 9, "FOSFORO", COL_YELLOW, 1);
    else if (level <= 1)
        draw_text(76, 9, "LUZ FRACA", COL_GREEN, 1);
    else
        draw_text(88, 9, "ESCURO", COL_RED, 1);
    hud_dirty = 0;
}

/* ---------------- objetos desenhados a mao ---------------- */

static const signed char obj_rects[] = {
    /* chave */ 0,0,5,5,4, 1,1,3,3,5, 5,2,5,2,4, 8,4,2,3,4,
                5,4,2,2,4, -1,
    /* cetro */ 3,3,2,9,1, 2,0,4,4,3, 3,1,2,2,2, 1,5,6,1,1, -1,
    /* peca da urna */ 2,0,6,2,1, 0,2,10,3,1, 1,5,8,3,1,
                       4,3,2,2,3, 3,8,4,2,1, -1
};
static const unsigned char obj_rect_off[3] = {0, 26, 47};
static const signed char *do_p;
static int do_id, do_x, do_y;

static void draw_obj(int id, int x, int y)
{
    do_id = id; do_x = x; do_y = y;
    if (do_y > 184 - obj_h[id]) do_y = 184 - obj_h[id];
    if (do_y < PLAY_Y0) do_y = PLAY_Y0;
    do_p = obj_rects + obj_rect_off[id <= OBJ_KEY1 ? 0 :
           id == OBJ_SCEPTER ? 1 : 2];
    while (*do_p >= 0) {
        rect_fast(do_x + do_p[0], do_y + do_p[1], do_p[2],
                  do_p[3], do_p[4] == 4 ? obj_color[do_id] :
                  do_p[4] == 5 ? COL_GREEN : do_p[4]);
        do_p += 5;
    }
}

static void draw_hero(void)
{
    if (invuln_timer > 0 && (frame_no & 2))
        return;                         /* piscando */
    if (cur_rad() > 0) {
        rect_fast(hero_x, hero_y, 6, 3, COL_YELLOW);    /* cabeca */
        rect_fast(hero_x + 1, hero_y + 1, 1, 1, COL_BLUE);
        rect_fast(hero_x + 4, hero_y + 1, 1, 1, COL_BLUE);
        rect_fast(hero_x, hero_y + 3, 6, 3, COL_RED);   /* corpo */
    } else {
        /* no escuro, so os olhos */
        rect_fast(hero_x + 1, hero_y + 1, 2, 2, COL_YELLOW);
        rect_fast(hero_x + 4, hero_y + 1, 2, 2, COL_YELLOW);
    }
    if (carrying >= 0 && cur_rad() > 0)
        draw_obj(carrying, hero_x - 2, hero_y + 7);
}

/* posicoes desenhadas no quadro anterior (apagar incremental) */
static int old_hero_x, old_hero_y, old_room;
static int old_mon_x[3], old_mon_y[3], old_mon_room[3];
static int old_light_x, old_light_y, old_rad;

static int ee_i;

static void erase_entities(void)
{
    if (old_room != room)
        return;
    bg_rect(old_hero_x - 6, old_hero_y - 2, 20, 24);
    for (ee_i = 0; ee_i < 3; ee_i++)
        if (old_mon_room[ee_i] == room)
            bg_rect(old_mon_x[ee_i] - 1, old_mon_y[ee_i] - 1,
                    18, 14);
}

/* disco de luz do fosforo ao redor do heroi */
/* meia-largura do circulo por |dy|, raios 46 e 36 */
static const unsigned char light_half46[47] = {
    46,46,46,46,46,46,46,45,45,45,45,45,
    44,44,44,43,43,43,42,42,41,41,40,40,
    39,39,38,37,36,36,35,34,33,32,31,30,
    29,27,26,24,23,21,19,16,13,10,0,
};
static const unsigned char light_half36[37] = {
    36,36,36,36,36,36,35,35,35,35,35,34,
    34,34,33,33,32,32,31,31,30,29,28,28,
    27,26,25,24,23,21,20,18,16,14,12,8,
    0,
};

/* disc_fill: pinta o disco inteiro numa chamada, em
 * faixas de 3 linhas pelo span_small do rect_fast (padrao 0 =
 * verde). Sem isso, 93 chamadas C por quadro derrubam o
 * ritmo com o fosforo aceso para ~4 fps. */
static void disc_fill(int cx, int cy, int rad,
                      const unsigned char *tab, int pat);
#asm
_disc_fill:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)
    ld (rect_pat),a
    ld l,(ix+6)
    ld h,(ix+7)
    ld (disc_tab),hl
    ld a,(ix+8)
    ld (disc_rad),a
    inc a
    ld (disc_bands),a
    ld a,(ix+10)
    ld (disc_cy),a
    ld a,(ix+12)
    ld (disc_cx),a
    pop ix
    ld a,(disc_rad)
    neg
    ld (disc_dy),a
disc_row:
    ; meia-largura da faixa de 2 linhas: a menor das duas
    ld a,(disc_dy)
    bit 7,a
    jr nz,disc_neg
    add a,2
    ld b,a
    ld a,(disc_rad)
    cp b
    jr c,disc_ady
    ld a,b
    jr disc_ady
disc_neg:
    neg
disc_ady:
    ld e,a
    ld d,0
    ld hl,(disc_tab)
    add hl,de
    ld a,(hl)
    or a
    jr z,disc_next
    ld (disc_hw),a
    ld a,(disc_cy)
    ld b,a
    ld a,(disc_dy)
    add a,b
    cp 16
    jr c,disc_next
    cp 192
    jr nc,disc_next
    ld (span_y),a
    ld b,3
    cp 190
    jr c,disc_h
    ld b,192
    sub b
    neg
    ld b,a
disc_h:
    ld a,b
    ld (span_h),a
    ld a,(disc_cx)
    ld b,a
    ld a,(disc_hw)
    ld c,a
    ld a,b
    sub c
    jr nc,disc_x0
    xor a
disc_x0:
    ld (span_x),a
    xor a
    ld (span_x+1),a
    ld a,b
    add a,c
    cp 129
    jr c,disc_x1
    ld a,128
disc_x1:
    ld b,a
    ld a,(span_x)
    ld c,a
    ld a,b
    sub c
    jr z,disc_next
    ld (span_w),a
    call span_small
disc_next:
    ld a,(disc_dy)
    add a,3
    ld (disc_dy),a
    ld a,(disc_bands)
    dec a
    ld (disc_bands),a
    jp nz,disc_row
    ret
disc_tab: dw 0
disc_rad: db 0
disc_bands: db 0
disc_cy: db 0
disc_cx: db 0
disc_dy: db 0
disc_hw: db 0
#endasm

static int lt_cx, lt_cy, lt_dy, lt_hw, lt_rad, lt_ady;

static int pf_y, pf_y0, pf_y1;

/* repinta as feicoes (paredes, portas, moveis) so nas linhas
 * pf_y0..pf_y1 que o disco alcanca */
static void paint_feature_rows(int y0, int y1)
{
    pf_y0 = y0; pf_y1 = y1;
    if (pf_y0 < lt_cy - lt_rad) pf_y0 = lt_cy - lt_rad;
    if (pf_y1 > lt_cy + lt_rad) pf_y1 = lt_cy + lt_rad;
    if (pf_y0 < PLAY_Y0) pf_y0 = PLAY_Y0;
    if (pf_y1 > 191) pf_y1 = 191;
    for (pf_y = pf_y0; pf_y <= pf_y1; pf_y++) {
        lt_dy = pf_y - lt_cy;
        lt_ady = lt_dy < 0 ? -lt_dy : lt_dy;
        lt_hw = lt_rad == 46 ? light_half46[lt_ady]
                             : light_half36[lt_ady];
        if (lt_hw <= 0)
            continue;
        lt_y = pf_y;
        lt_x0 = lt_cx - lt_hw;
        lt_x1 = lt_cx + lt_hw;
        bg_paint_row();
    }
}

static void draw_light(void)
{
    lt_rad = cur_rad();
    if (old_rad > 0)
        disc_fill(old_light_x, old_light_y, old_rad,
                  old_rad == 46 ? light_half46 : light_half36,
                  0xAA);                /* apaga com a escuridao */
    old_rad = lt_rad;
    if (lt_rad <= 0)
        return;
    lt_cx = hero_x + 3;
    lt_cy = hero_y + 3;
    disc_fill(lt_cx, lt_cy, lt_rad,
              lt_rad == 46 ? light_half46 : light_half36, 0x00);
    /* feicoes so nas faixas de linhas que as contem */
    paint_feature_rows(PLAY_Y0, 23);    /* parede norte/janelas */
    paint_feature_rows(184, 191);       /* parede sul */
    if (lt_cx - lt_rad < 8 || lt_cx + lt_rad > 120)
        paint_feature_rows(PLAY_Y0, 191); /* paredes/portas laterais */
    for (bg_i = 0; bg_i < 2; bg_i++) {
        bg_o = &obs[room][bg_i * 4];
        if (bg_o[0] < lt_cx + lt_rad &&
            bg_o[0] + bg_o[2] > lt_cx - lt_rad)
            paint_feature_rows(bg_o[1], bg_o[1] + bg_o[3] - 1);
    }
    old_light_x = lt_cx;
    old_light_y = lt_cy;
}

static int il_dx, il_dy;

static int in_light(int x, int y)
{
    int rad = cur_rad();
    if (rad <= 0)
        return 0;
    il_dx = x - hero_x - 3;
    il_dy = y - hero_y - 3;
    if (il_dx < 0) il_dx = -il_dx;
    if (il_dy < 0) il_dy = -il_dy;
    return il_dx <= rad && il_dy <= rad &&
           il_dx + il_dy <= rad + rad / 2;
}

static int de_i;

static void draw_entities(void)
{
    draw_light();
    for (de_i = 0; de_i < NOBJ; de_i++)
        if (objs[de_i].room == room &&
            in_light(objs[de_i].x + 4, objs[de_i].y + 4))
            draw_obj(de_i, objs[de_i].x, objs[de_i].y);
    for (de_i = 0; de_i < 3; de_i++)
        if (monsters[de_i].room == room) {
            /* monstros brilham no escuro: sempre visiveis */
            if (de_i == MON_BAT)
                draw_runs(monsters[de_i].x, monsters[de_i].y,
                          (bat_frame & 4) ? spr_bat1 : spr_bat0,
                          COL_BLUE, monsters[de_i].x > hero_x);
            else if (de_i == MON_SPIDER)
                draw_runs(monsters[de_i].x, monsters[de_i].y,
                          spr_spider, COL_RED,
                          monsters[de_i].x > hero_x);
            else
                draw_runs(monsters[de_i].x, monsters[de_i].y,
                          spr_ghost, COL_YELLOW,
                          monsters[de_i].x > hero_x);
        }
    draw_hero();
    old_hero_x = hero_x; old_hero_y = hero_y; old_room = room;
    for (de_i = 0; de_i < 3; de_i++) {
        old_mon_x[de_i] = monsters[de_i].x;
        old_mon_y[de_i] = monsters[de_i].y;
        old_mon_room[de_i] = monsters[de_i].room;
    }
}

static void draw_room_full(void)
{
    bg_rect(0, PLAY_Y0, 128, 176);
    old_rad = 0;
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

static int co_i;
static const unsigned char *co_o;

static int collides(int x, int y)
{
    if (x < 8) {
        int west_open = 0;
        if (y + 6 > 92 && y < 116) {
            if (room_col(room) > 0)
                west_open = !door_locked_east(room - 1);
            else if (room == 0 && pieces_home >= 3)
                west_open = 1;
        }
        if (!west_open)
            return 1;
    }
    if (x + 6 > 120 && !(room_col(room) < 3 &&
                         y + 6 > 92 && y < 116 &&
                         !door_locked_east(room)))
        return 1;
    if (y < 24 && !(has_north(room) && x + 6 > 52 && x < 76))
        return 1;
    if (y + 6 > 184 && !(has_south(room) && x + 6 > 52 && x < 76))
        return 1;
    for (co_i = 0; co_i < 2; co_i++) {
        co_o = &obs[room][co_i * 4];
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
}

/* encostar numa porta trancada carregando chave destranca
 * (a chave nao e consumida; a porta fica aberta) */
static void try_unlock(void)
{
    if (carrying != OBJ_KEY0 && carrying != OBJ_KEY1)
        return;
    if (hero_y + 6 <= 92 || hero_y >= 116)
        return;
    if (door_locked_east(room) && hero_x >= 106) {
        unlocked[room] = 1;
        unlocks++;
        add_score(25);
        sfx_start(2);
        bg_rect(118, 90, 10, 28);
    } else if (room_col(room) > 0 &&
               door_locked_east(room - 1) && hero_x <= 16) {
        unlocked[room - 1] = 1;
        unlocks++;
        add_score(25);
        sfx_start(2);
        bg_rect(0, 90, 10, 28);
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
    try_unlock();
    if (hero_x <= -2) {
        if (room == 0) {
            if (pieces_home >= 3 && !win_flag) {
                win_flag = 1;
                add_score(500 + lives * 20);
                sfx_start(4);
            }
        } else if (room_col(room) > 0)
            enter_room(room - 1, 114, hero_y);
    } else if (hero_x >= 124 && room_col(room) < 3)
        enter_room(room + 1, 8, hero_y);
    else if (hero_y <= 12 && has_north(room))
        enter_room(room + 4, hero_x, 176);
    else if (hero_y >= 188 && has_south(room))
        enter_room(room - 4, hero_x, 26);
}

/* ---------------- objetos: pegar, trocar, depositar ------ */

static struct obj *dc_o;

static void drop_carried(void)
{
    if (carrying < 0)
        return;
    dc_o = &objs[carrying];
    dc_o->room = room;
    dc_o->x = hero_x - 2;
    dc_o->y = hero_y + 8;
    if (dc_o->x < 8) dc_o->x = 8;
    if (dc_o->x > 112) dc_o->x = 112;
    if (dc_o->y < 24) dc_o->y = 24;
    if (dc_o->y > 184 - obj_h[carrying])
        dc_o->y = 184 - obj_h[carrying];
    dc_o->lock = 1;
    carrying = -1;
    hud_dirty = 1;
}

static int uo_i;
static struct obj *uo_o;

static void update_objects(void)
{
    /* depositar peca da urna na sala da porta da frente */
    if (room == 0 && carrying >= OBJ_URN0) {
        objs[carrying].room = -3;       /* depositada */
        carrying = -1;
        pieces_home++;
        add_score(100);
        sfx_start(6);
        hud_dirty = 1;
        if (pieces_home >= 3)
            draw_room_full();           /* porta da frente abre */
        return;
    }
    for (uo_i = 0; uo_i < NOBJ; uo_i++) {
        uo_o = &objs[uo_i];
        if (uo_o->room != room)
            continue;
        if (overlap(hero_x, hero_y, 6, 6, uo_o->x, uo_o->y,
                    obj_w[uo_i], obj_h[uo_i])) {
            if (!uo_o->lock) {
                if (carrying >= 0) {
                    drop_carried();     /* troca: um por vez */
                    sfx_start(5);
                } else
                    sfx_start(1);
                carrying = uo_i;
                uo_o->room = -1;
                hud_dirty = 1;
                bg_rect(uo_o->x - 1, uo_o->y - 1,
                        obj_w[uo_i] + 2, obj_h[uo_i] + 2);
            }
        } else {
            uo_o->lock = 0;
        }
    }
}

/* ---------------- monstros ---------------- */

static void place_at_edge(int *x, int *y, int from_dir)
{
    /* from_dir: lado por onde entrou (0 N 1 S 2 E 3 O) */
    if (from_dir == 0) { *x = 56; *y = 28; }
    else if (from_dir == 1) { *x = 56; *y = 164; }
    else if (from_dir == 2) { *x = 100; *y = 96; }
    else { *x = 12; *y = 96; }
}

/* sala vizinha na direcao dir, ou -1 (monstros atravessam
 * portas trancadas, mas nao entram na sala da entrada) */
static int neighbor(int r, int dir)
{
    int nr = -1;
    if (dir == 0 && has_north(r)) nr = r + 4;
    else if (dir == 1 && has_south(r)) nr = r - 4;
    else if (dir == 2 && room_col(r) < 3) nr = r + 1;
    else if (dir == 3 && room_col(r) > 0) nr = r - 1;
    if (nr == 0)
        return -1;
    return nr;
}

static int um_i, um_dir, um_nr, um_best, um_dist, um_flee;
static struct monster *um_m;
static const unsigned char mon_speed[3] = {9, 7, 10};

static void update_monsters(int dt)
{
    bat_frame += dt;
    for (um_i = 0; um_i < 3; um_i++) {
        um_m = &monsters[um_i];
        if (um_m->room == room) {
            um_flee = (carrying == OBJ_SCEPTER);
            um_m->acc += dt * (mon_speed[um_i] + level);
            while (um_m->acc >= 16) {
                um_m->acc -= 16;
                if (um_m->x + 7 < hero_x + 3)
                    um_m->x += um_flee ? -1 : 1;
                else if (um_m->x + 7 > hero_x + 3)
                    um_m->x += um_flee ? 1 : -1;
                if (um_m->y + 5 < hero_y + 3)
                    um_m->y += um_flee ? -1 : 1;
                else if (um_m->y + 5 > hero_y + 3)
                    um_m->y += um_flee ? 1 : -1;
                if (um_i == MON_BAT && (bat_frame & 8))
                    um_m->y += (bat_frame & 16) ? 1 : -1;
                if (um_m->x < 8) um_m->x = 8;
                if (um_m->x > 104) um_m->x = 104;
                if (um_m->y < 24) um_m->y = 24;
                if (um_m->y > 172) um_m->y = 172;
            }
            um_m->timer = 200 - level * 20;
        } else if (--um_m->timer <= 0) {
            /* vaga para a sala vizinha mais perto do heroi */
            um_best = -1;
            um_m->acc = 99;
            for (um_dir = 0; um_dir < 4; um_dir++) {
                um_nr = neighbor(um_m->room, um_dir);
                if (um_nr < 0)
                    continue;
                um_dist = room_floor(um_nr) - room_floor(room);
                if (um_dist < 0) um_dist = -um_dist;
                um_dist += room_col(um_nr) > room_col(room) ?
                    room_col(um_nr) - room_col(room) :
                    room_col(room) - room_col(um_nr);
                if (um_best < 0 || um_dist < um_m->acc) {
                    um_best = um_dir;
                    um_m->acc = um_dist;
                }
            }
            if (um_best >= 0 && (rand16() & 3) != 0) {
                um_m->room = neighbor(um_m->room, um_best);
                place_at_edge(&um_m->x, &um_m->y, um_best ^ 1);
            } else if (um_best >= 0) {
                um_dir = rand16() & 3;  /* as vezes erra o rumo */
                um_nr = neighbor(um_m->room, um_dir);
                if (um_nr >= 0) {
                    um_m->room = um_nr;
                    place_at_edge(&um_m->x, &um_m->y, um_dir ^ 1);
                }
            }
            um_m->acc = 0;
            um_m->timer = 260 - level * 30 + (rand16() & 63);
        }
    }
}

/* ---------------- partida ---------------- */

static void reset_monsters_home(void)
{
    monsters[MON_BAT].room = 7;
    monsters[MON_BAT].x = 56; monsters[MON_BAT].y = 60;
    monsters[MON_SPIDER].room = 10;
    monsters[MON_SPIDER].x = 56; monsters[MON_SPIDER].y = 140;
    monsters[MON_GHOST].room = 14;
    monsters[MON_GHOST].x = 56; monsters[MON_GHOST].y = 60;
    for (um_i = 0; um_i < 3; um_i++) {
        monsters[um_i].acc = 0;
        monsters[um_i].timer = 300 + um_i * 100;
    }
}

static void init_game(void)
{
    int i;
    score = 0;
    lives = 9;                  /* 9 sustos */
    deaths = 0;
    scares = 0;
    repels = 0;
    unlocks = 0;
    matches_lit = 0;
    pieces_home = 0;
    win_flag = 0;
    carrying = -1;
    match_timer = 0;
    invuln_timer = 40;
    repel_timer = 0;
    for (i = 0; i < NROOMS; i++)
        unlocked[i] = 0;
    {
        static const unsigned char obj_init[NOBJ][3] = {
            {1,59,140}, {8,59,60}, {6,59,140},
            {3,59,60}, {11,59,140}, {15,59,60}
        };
        for (i = 0; i < NOBJ; i++) {
            objs[i].room = obj_init[i][0];
            objs[i].x = obj_init[i][1];
            objs[i].y = obj_init[i][2];
            objs[i].lock = 0;
        }
    }
    reset_monsters_home();
    bat_frame = 0;
    room = 0;
    hero_x = 61;
    hero_y = 120;
    old_room = -1;
    old_rad = 0;
    mirror_score();
    draw_hud();
    draw_room_full();
}

static int pg_input;
static unsigned int pg_last, pg_now;
static int pg_dt;

static void scare_respawn(void)
{
    deaths++;
    scares++;
    lives--;
    sfx_start(3);
    drop_carried();
    match_timer = 0;
    hud_dirty = 1;
    if (lives <= 0)
        return;
    room = 0;
    hero_x = 61;
    hero_y = 120;
    invuln_timer = 80;
    draw_room_full();
}

/* joga ate sair pela porta da frente ou acabarem os sustos;
 * devolve 1 se venceu */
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
        /* fogo acende um fosforo */
        if ((pg_input & MOVE_FIRE) && !(prev_input & MOVE_FIRE)) {
            match_timer = 150 - level * 15;
            matches_lit++;
            hud_dirty = 1;
            sfx_start(7);
        }
        if (match_timer > 0) {
            match_timer -= pg_dt;
            if (match_timer <= 0) {
                match_timer = 0;
                hud_dirty = 1;
            } else if (level >= 3 && match_timer > 20 &&
                       (rand16() & 0x1FF) == 0) {
                match_timer = 0;        /* rajada de vento */
                hud_dirty = 1;
            }
        }
        erase_entities();
        move_hero(pg_input, pg_dt);
        if (win_flag)
            break;
        update_objects();
        update_monsters(pg_dt);
        if (invuln_timer > 0)
            invuln_timer -= pg_dt;
        if (repel_timer > 0)
            repel_timer -= pg_dt;
        /* encontro com monstro: cetro repele, senao susto */
        for (i = 0; i < 3; i++) {
            struct monster *m = &monsters[i];
            if (m->room == room &&
                overlap(hero_x, hero_y, 6, 6,
                        m->x + 2, m->y + 1, 12, 8)) {
                if (carrying == OBJ_SCEPTER) {
                    if (repel_timer <= 0) {
                        repels++;
                        repel_timer = 30;
                        sfx_start(8);
                    }
                    m->x += m->x + 7 < hero_x + 3 ? -10 : 10;
                    m->y += m->y + 5 < hero_y + 3 ? -8 : 8;
                    if (m->x < 8) m->x = 8;
                    if (m->x > 104) m->x = 104;
                    if (m->y < 24) m->y = 24;
                    if (m->y > 172) m->y = 172;
                } else if (invuln_timer <= 0) {
                    scare_respawn();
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

static void draw_level_line(void)
{
    rect_fast(0, 158, 128, 8, COL_BLUE);
    draw_text(34, 159, "NIVEL", COL_GREEN, 1);
    draw_num(58, 159, level, 1, COL_YELLOW);
    draw_text(66, 159, "O P MUDA", COL_GREEN, 1);
}

static void title_screen(void)
{
    /* lua, mansao (telhado, corpo, janelas, porta), chao, olhos */
    static const unsigned char rects[][5] = {
        {104,44,14,4,1}, {102,48,18,8,1}, {104,56,14,4,1},
        {34,52,60,6,0}, {40,46,48,6,0}, {38,58,52,48,3},
        {44,66,10,12,1}, {74,66,10,12,1}, {48,66,2,12,3},
        {78,66,2,12,3}, {59,82,10,24,2}, {66,92,2,2,1},
        {58,60,12,10,1}, {0,106,128,6,0},
        {4,122,2,2,1}, {8,122,2,2,1}
    };
    static const struct txt lines[] = {
        {255, 116, COL_RED, 1, "3 PECAS DA URNA E SAIA"},
        {255, 132, COL_YELLOW, 1, "M TECLADO FOGO JOYSTICK"},
        {255, 140, COL_GREEN, 1, "Q SOBE A DESCE O P LADOS"},
        {255, 148, COL_GREEN, 1, "FOGO ACENDE FOSFORO"},
        {255, 170, COL_GREEN, 1, "MARCELO COELHO SILVA"}
    };
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_text_c(6, "HAUNTED", COL_YELLOW, 3);
    draw_text_c(24, "HOUSE", COL_YELLOW, 3);
    for (ts_i = 0; ts_i < 16; ts_i++)
        rect_fast(rects[ts_i][0], rects[ts_i][1], rects[ts_i][2],
                  rects[ts_i][3], rects[ts_i][4]);
    draw_runs(8, 84, spr_bat0, COL_RED, 0);
    draw_runs(104, 88, spr_ghost, COL_YELLOW, 0);
    draw_texts(lines, 5);
    draw_level_line();
    scr_prev = 0xFFFF;
    for (;;) {
        scr_input = read_input();
        if ((scr_input & MOVE_FIRE) && !(scr_prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            sound_off();
            return;
        }
        if ((scr_input & MOVE_LEFT) && !(scr_prev & MOVE_LEFT) &&
            level > 1) {
            level--;
            draw_level_line();
        }
        if ((scr_input & MOVE_RIGHT) && !(scr_prev & MOVE_RIGHT) &&
            level < 5) {
            level++;
            draw_level_line();
        }
        scr_prev = scr_input;
        frame_wait();
        frame_no++;
    }
}

static void end_screen(int won)
{
    rect_fast(14, 58, 100, 76, COL_GREEN);
    rect_fast(16, 60, 96, 72, COL_BLUE);
    if (won) {
        draw_text_c(68, "VOCE SAIU!", COL_YELLOW, 2);
        draw_text_c(92, "URNA COMPLETA", COL_GREEN, 1);
    } else {
        draw_text_c(68, "FIM DE JOGO", COL_YELLOW, 2);
        draw_text_c(92, "9 SUSTOS", COL_GREEN, 1);
    }
    draw_text(30, 108, "PONTOS", COL_GREEN, 1);
    draw_num(58, 108, score, 5, COL_YELLOW);
    draw_text_c(122, "FOGO CONTINUA", COL_GREEN, 1);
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
    level = 2;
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
            if (level < 5)
                level++;            /* mansao de novo, mais dura */
        } else {
            if (score > hi_score)
                hi_score = score;
            mirror_score();
            end_screen(0);
        }
    }
    return 0;
}

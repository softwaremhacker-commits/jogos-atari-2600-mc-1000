/*
 * E.T. MC-1000 - porte homebrew para o CCE MC-1000
 * ------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica de 1982: um
 * visitante perdido numa floresta de pocos precisa achar
 * as 3 pecas de um telefone escondidas nos pocos, montar
 * o aparelho, ligar para a nave e chegar ao ponto de
 * pouso antes de a energia acabar. Um agente federal
 * rouba peca, um cientista leva o visitante ao
 * laboratorio, o menino amigo devolve energia (e aceita
 * doces) e levitar e o jeito de sair dos pocos, gastando
 * energia. Nenhum codigo, desenho, mapa ou som do
 * cartucho original (nem arte do filme) foi copiado;
 * codigo, desenhos e sons sao originais, feitos para o
 * hardware do MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado do Adventure MC-1000 / Freeway v2
 * (que funcionaram no MAME4droid):
 *  - Modo de jogo do MC-1000: fita principal
 *    -subtype=gaming (TLOAD, origem 0x0100, entrada
 *    0x0200), pagina de variaveis 0x0100-0x01FF
 *    reinicializada na partida (musica/shape desligados
 *    com 0xFF, MC_JOB/MC_JOBM=RET, placar espelhado em
 *    MC_SCOREA/MC_SCOREB) e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000,
 *    porta 0x80 = 0x98 (CSS=0: verde, amarelo, azul,
 *    vermelho). CG6 e deliberado e nao ha versao RG6:
 *    aqui a cor identifica a mecanica - o visitante e
 *    verde, pecas e doces sao amarelos, o agente e
 *    vermelho, o cientista e azul/amarelo, o menino tem
 *    camisa vermelha, os pocos sao azuis sobre a
 *    floresta verde e cada zona tem sua cor. Em RG6
 *    (256x192, 2 cores) agente, cientista, pecas e
 *    zonas ficariam indistinguiveis.
 *  - Desenho incremental (apaga so a caixa das entidades
 *    restaurando o fundo); troca de tela redesenha a
 *    cena. Nunca apaga a tela inteira por quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura
 *    da matriz (IOA saida, IOB entrada).
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I,
 *    desce=Q, esquerda=Y, direita=1, fogo=9). Quem
 *    comeca escolhe o modo: fogo = joystick (Q eletrico
 *    = baixo); M/espaco = teclado (Q sobe, A desce,
 *    O/P lados, M/espaco = fogo). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; quadro de
 *    ~20 fps (18 ticks) com compensacao por dt.
 *
 * Mundo desta versao: grade de 12 telas (4x3) - floresta
 * com pocos, casa do menino, clareira de ligar, ponto
 * de pouso e rua - mais o interior do laboratorio e o
 * interior dos pocos. Cada tela tem uma zona de acao,
 * mostrada no painel: o fogo faz o que a zona manda
 * (na floresta, fareja peca no poco da tela; na
 * clareira LIGAR, telefona com o aparelho montado; no
 * poco, segurar o fogo levita).
 *
 * Pocos justos (diferente do original): ao levitar ate
 * o topo, o visitante sai AO LADO do poco, fora da
 * boca, com instantes de graca - nao cai de volta por
 * acidente; so cai de novo se andar para dentro da
 * boca outra vez. Agente e cientista nao acampam na
 * boca do poco nem entram na casa, no laboratorio ou
 * no poco.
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

#define HUD_H       24          /* painel superior */
#define PLAY_Y0     24
#define SCR_LANDING 2
#define SCR_HOUSE   5
#define SCR_CALL    6
#define SCR_STREET  9
#define SCR_LAB     12
#define NPITS       16
#define ENERGY_MAX  2400

static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* estado exposto (o smoke test le pelo .map) */
int hero_x, hero_y;
int scr;                        /* 0..11 grade, 12 laboratorio */
int in_pit;                     /* -1 superficie, senao id do poco */
int pit_id;
int energy;
int pieces;                     /* pecas carregadas 0..3 */
int assembled;                  /* telefone montado */
int called;                     /* ligacao feita, nave a caminho */
int ship_timer;                 /* quadros ate a nave pousar */
int ship_here;                  /* nave pousada esperando */
int ship_wait;                  /* quadros que a nave espera */
int candy;                      /* doces carregados */
int score;
int win_flag;
int game_over;
int level;
int steals;
int captures;
int helps;
int calls;
int falls;
int piece_state[3];             /* 0 num poco, 1 carregada */
int piece_pit[3];               /* poco de cada peca solta */
int fbi_scr, fbi_x, fbi_y;      /* scr -1 = fora, respawn */
int sci_scr, sci_x, sci_y;
int ell_x, ell_y;               /* menino, sempre na casa */

static int hi_score;
static int frame_no;
static unsigned int rng_state;
static int hud_dirty;
static int prev_input;
static int invuln_timer;        /* graca pos-roubo/captura/saida */
static int grace_timer;         /* graca pos-sair do poco */
static int hint_pit, hint_timer;
static int fbi_timer, sci_timer;    /* respawn / troca de tela */
static int hop_timer;
static int fbi_acc, sci_acc;
static int ell_dx, ell_dy, ell_cooldown;
static unsigned char candy_pit[NPITS];

static int rand16(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (int)((rng_state >> 8) & 0x7FFF);
}

/* caixa candidata 10x12 (visitante) contra retangulo */
static int overlap(int x, int y, int x2, int y2, int w2, int h2)
{
    return x < x2 + w2 && x2 < x + 10 &&
           y < y2 + h2 && y2 < y + 12;
}
static int hero_overlap(int x2, int y2, int w2, int h2)
{
    return overlap(hero_x, hero_y, x2, y2, w2, h2);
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
/* ---------------- fonte 3x5 original ---------------- */
static const char font_chars[] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVYZ-!./";
static const unsigned int font_bits[] = {
    0x0000, 0x7B6F, 0x2C97, 0x62A7, 0x628E, 0x5BC9, 0x798E, 0x39AA, 0x7292, 0x2AAA, 0x2ACE, 0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396A, 0x5BED, 0x7497, 0x126A, 0x5BAD, 0x4927, 0x5FED, 0x5F6D, 0x2B6A, 0x6BA4, 0x2B73, 0x6BAD, 0x388E, 0x7492, 0x5B6F, 0x5B6A, 0x5A92, 0x72A7, 0x01C0, 0x2482, 0x0002, 0x12A4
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
                        rect_fast(dt_x + dt_col, dt_y + dt_r, 1, 1, dt_c);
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

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: queda/roubo/fim.
 * Mixer 0x5C: IOA saida, IOB entrada, tom A ligado, ruido
 * so no C; a varredura reescreve o mesmo valor no reg7. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 pega 2 montou/ligou 3 fim 4 vitoria
                           5 queda 6 roubo/captura 7 menino
                           8 farejo 9 nave pousou */
/* duracao, periodo inicial/2, passo/2 por quadro, volume,
 * ruido (periodo/2 para caber em signed char) */
static const signed char sfx_tab[10][5] = {
    {0,0,0,0,0}, {8,110,-7,10,0}, {34,127,-3,11,0},
    {40,55,7,12,1}, {100,127,-1,11,0}, {14,60,9,11,1},
    {22,55,0,12,1}, {16,64,0,9,0}, {7,45,0,8,0},
    {44,100,-2,10,0}
};

static void ay_write(unsigned char reg, unsigned char val)
{
    z80_outp(0x20, reg);
    z80_outp(0x60, val);
}

static void ay_tone(int period, int vol)
{
    ay_write(0, (unsigned char)(period & 0xFF));
    ay_write(1, (unsigned char)((period >> 8) & 0x0F));
    ay_write(8, (unsigned char)vol);
}

static void sound_off(void)
{
    ay_tone(0, 0);
    ay_write(9, 0);
    ay_write(6, 16);
    ay_write(10, 0);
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
    sfx_kind = kind;
    sfx_frames = sfx_tab[kind][0];
}

static void sfx_tick(int dt)
{
    const signed char *t;
    int period;
    if (sfx_frames <= 0)
        return;
    t = sfx_tab[sfx_kind];
    sfx_frames -= dt;
    period = (t[1] + (t[0] - sfx_frames) * t[2]) * 2;
    if (sfx_kind == 6 && (sfx_frames & 4))
        period = 164;                   /* alarme alternado */
    if (sfx_kind == 7 && sfx_frames <= 8)
        period = 96;                    /* sino de dois tons */
    if (period < 64) period = 64;
    ay_tone(sfx_frames <= 0 ? 0 : period,
            sfx_frames <= 0 ? 0 : t[3]);
    ay_write(6, t[4] && sfx_frames > 0 ? 7 : 16);
    ay_write(10, t[4] && sfx_frames > 0 ? 11 : 0);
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

static int read_input(void)
{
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
    if (scan_line(0x7F) & 0x02) ri_input |= MOVE_LEFT;   /* O */
    if (scan_line(0xFE) & 0x04) ri_input |= MOVE_RIGHT;  /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||        /* M */
                     (scan_line(0xEF) & 0x08);          /* espaco */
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

/* ---------------- o mundo: 12 telas + laboratorio ----------------
 * Grade 4x3, indice = linha*4 + coluna:
 *   0 floresta   1 floresta   2 POUSO      3 floresta
 *   4 floresta   5 CASA       6 LIGAR      7 floresta
 *   8 floresta   9 RUA       10 floresta  11 floresta
 * 12 laboratorio (so se sai pelo sul, para a rua).
 * Zona de cada tela (o que o fogo faz ali), no painel:
 * floresta = farejar peca, LIGAR = telefonar montado,
 * CASA = menino devolve energia, POUSO = esperar a nave. */
/* pocos: tela, x, y da boca (28x12) */
struct pitdef { unsigned char scr, x, y; };
static const struct pitdef pits[NPITS] = {
    {0, 18, 52},  {0, 76, 118},  {1, 24, 120}, {1, 82, 48},
    {3, 20, 60},  {3, 78, 126},  {4, 70, 54},  {4, 18, 128},
    {7, 26, 116}, {7, 80, 52},   {8, 18, 64},  {8, 76, 122},
    {10, 72, 58}, {10, 20, 124}, {11, 24, 54}, {11, 80, 120}
};

static int neighbor(int s, int dir)     /* 0 N 1 S 2 E 3 O */
{
    int col, row;
    if (s == SCR_LAB)
        return dir == 1 ? SCR_STREET : -1;
    col = s & 3;
    row = s >> 2;
    if (dir == 0) return row > 0 ? s - 4 : -1;
    if (dir == 1) return row < 2 ? s + 4 : -1;
    if (dir == 2) return col < 3 ? s + 1 : -1;
    return col > 0 ? s - 1 : -1;
}


static int collides(int x, int y)
{
    int i;
    int col = scr & 3, row = scr >> 2;
    if (scr == SCR_LAB) { col = 1; row = 1; }
    if (x < 6 && !(col > 0 && scr != SCR_LAB && y > 92 && y < 124))
        return 1;
    if (x > 112 && !(col < 3 && scr != SCR_LAB && y > 92 && y < 124))
        return 1;
    if (y < PLAY_Y0 + 6 &&
        !(row > 0 && scr != SCR_LAB && x > 48 && x < 80))
        return 1;
    if (y > 174 &&
        !((row < 2 || scr == SCR_LAB) && x > 48 && x < 80))
        return 1;
    if (scr != SCR_STREET && scr != SCR_LAB)
        for (i = 0; i < 4; i++)
            if (overlap(x, y, (i & 1) ? 104 : 10,
                        (i & 2) ? 158 : 34, 12, 16))
                return 1;
    if (scr == SCR_HOUSE)
        return overlap(x, y, 34, 38, 60, 38);
    if (scr == SCR_CALL)
        return overlap(x, y, 56, 42, 16, 30);
    if (scr == SCR_STREET)
        return overlap(x, y, 8, 34, 34, 38) ||
               overlap(x, y, 86, 34, 34, 38) ||
               overlap(x, y, 48, 32, 32, 34);
    if (scr == SCR_LAB)
        return overlap(x, y, 20, 72, 36, 12) ||
               overlap(x, y, 72, 72, 36, 12) ||
               overlap(x, y, 20, 120, 36, 12) ||
               overlap(x, y, 72, 120, 36, 12);
    return 0;
}

/* ---------------- desenho de fundo (com recorte) ---------------- */

static int clip_x, clip_y, clip_w, clip_h;
static void rect_clip(int x, int y, int w, int h, unsigned char c)
{
    int x2, y2;
    if (x >= clip_x + clip_w || y >= clip_y + clip_h ||
        x + w <= clip_x || y + h <= clip_y)
        return;
    x2 = x + w; y2 = y + h;
    if (x < clip_x) x = clip_x;
    if (y < clip_y) y = clip_y;
    if (x2 > clip_x + clip_w) x2 = clip_x + clip_w;
    if (y2 > clip_y + clip_h) y2 = clip_y + clip_h;
    if (x2 > x && y2 > y)
        rect_fast(x, y, x2 - x, y2 - y, c);
}

/* larguras das elipses (pocos, clareira, plataforma),
 * pre-calculadas: divisao por linha custava o quadro */
static const unsigned char ell_widths[] = {
    15,15,14,14,12,10,8,0,13,13,12,11,10,7,0,8,8,6,0,26,26,26,25,25,24,23,21,19,17,14,10,0,18,18,17,17,16,14,12,9,0,30,30,30,29,29,28,28,27,26,25,23,22,20,17,15,10,0,22,22,22,21,20,20,18,17,15,13,9,0,12,12,11,10,9,7,0
};
static void ellipse_tab(int cx, int cy, int off, int ry,
                        unsigned char c)
{
    int dy, w;
    if (cx + 30 < clip_x || cx - 30 >= clip_x + clip_w ||
        cy + ry < clip_y || cy - ry >= clip_y + clip_h)
        return;
    for (dy = -ry; dy <= ry; dy++) {
        if (cy + dy < clip_y || cy + dy >= clip_y + clip_h)
            continue;
        w = ell_widths[off + (dy < 0 ? -dy : dy)];
        rect_clip(cx - w, cy + dy, 2 * w + 1, 1, c);
    }
}

/* desenhos em tabelas de retangulos (dx,dy,w,h,cor),
 * cor 4/5 = cores passadas; -1 termina. Economiza ROM
 * em relacao a dezenas de chamadas soltas. */
static const signed char *rt_p;
static int rt_x, rt_y, rt_c1, rt_c2, rt_clip;

static void draw_rects(int x, int y, const signed char *tab)
{
    rt_x = x; rt_y = y;
    rt_p = tab;
    while (*rt_p >= 0) {
        int c = rt_p[4] == 4 ? rt_c1 :
                rt_p[4] == 5 ? rt_c2 : rt_p[4];
        if (c >= 0) {
            if (rt_clip)
                rect_clip(rt_x + rt_p[0], rt_y + rt_p[1],
                          rt_p[2], rt_p[3], c);
            else
                rect_fast(rt_x + rt_p[0], rt_y + rt_p[1],
                          rt_p[2], rt_p[3], c);
        }
        rt_p += 5;
    }
}

static const signed char tree_rects[] = {
    5,10,3,6,3, 2,0,9,6,2, 0,4,13,7,2, 3,2,2,2,1, 8,6,2,2,1, -1
};

static int bg_i;

static void bg_paint(void)
{
    int bgc = scr == SCR_STREET ? COL_YELLOW :
              scr == SCR_LAB ? COL_BLUE : COL_GREEN;
    const unsigned char *o;
    if (in_pit >= 0) {
        /* interior do poco: paredes azuis, chao amarelo */
        {
            static const signed char pitbg_rects[] = {
                0,24,127,127,2, 127,24,1,127,2, 0,151,127,41,2, 0,24,127,8,0,
                52,24,24,8,1, 24,40,4,127,1, 24,167,4,9,1,
                100,40,4,127,1, 100,167,4,9,1, 24,176,80,16,1,
                24,176,80,3,3, -1
            };
            rt_clip = 1;
            draw_rects(0, 0, pitbg_rects);
        }
        for (bg_i = 0; bg_i < 5; bg_i++)
            rect_clip(0, 52 + bg_i * 26, 24, 3, COL_RED);
        for (bg_i = 0; bg_i < 5; bg_i++)
            rect_clip(104, 64 + bg_i * 26, 24, 3, COL_RED);
        return;
    }
    rect_clip(0, PLAY_Y0, 128, 168, bgc);
    /* bordas com vaos nas saidas */
    {
        static const signed char border_rects[] = {
            0,24,127,6,2, 127,24,1,6,2, 0,186,127,6,2,
            127,186,1,6,2, 0,24,6,127,2, 0,151,6,41,2,
            122,24,6,127,2, 122,151,6,41,2, -1
        };
        rt_clip = 1;
        draw_rects(0, 0, border_rects);
    }
    if (scr != SCR_LAB && (scr >> 2) > 0)
        rect_clip(52, PLAY_Y0, 24, 6, bgc);
    if (scr == SCR_LAB || (scr >> 2) < 2)
        rect_clip(52, 186, 24, 6, bgc);
    if (scr != SCR_LAB && (scr & 3) < 3)
        rect_clip(122, 96, 6, 24, bgc);
    if (scr != SCR_LAB && (scr & 3) > 0)
        rect_clip(0, 96, 6, 24, bgc);
    if (scr == SCR_HOUSE && clip_y < 80) {
        static const signed char house_rects[] = {
            34,44,60,32,1, 30,38,68,8,3, 58,58,12,18,2,
            40,52,10,10,2, 78,52,10,10,2, 42,54,6,6,1,
            80,54,6,6,1, -1
        };
        rt_clip = 1; draw_rects(0, 0, house_rects);
    } else if (scr == SCR_CALL && clip_y < 144) {
        static const signed char booth_rects[] = {
            56,42,16,30,3, 54,38,20,6,2, 59,48,10,14,1,
            62,52,4,6,2, -1
        };
        ellipse_tab(64, 128, 19, 12, COL_BLUE);     /* clareira */
        ellipse_tab(64, 128, 32, 8, COL_YELLOW);
        rt_clip = 1; draw_rects(0, 0, booth_rects);     /* cabine */
    } else if (scr == SCR_LANDING && clip_y < 132 &&
               clip_y + clip_h > 92) {
        ellipse_tab(64, 112, 41, 16, COL_BLUE);     /* plataforma */
        ellipse_tab(64, 112, 58, 11, COL_YELLOW);
        ellipse_tab(64, 112, 70, 6, COL_RED);
        rect_clip(30, 108, 6, 8, COL_RED);
        rect_clip(92, 108, 6, 8, COL_RED);
    } else if (scr == SCR_STREET && clip_y < 148) {
        static const signed char street_rects[] = {
            8,34,34,38,2, 86,34,34,38,3, 48,32,32,34,2,
            58,48,12,18,1, 0,140,128,4,2, -1
        };
        rt_clip = 1; draw_rects(0, 0, street_rects);
        for (bg_i = 0; bg_i < 6; bg_i++) {
            rect_clip(13 + (bg_i % 3) * 10, 40 + (bg_i / 3) * 14,
                      6, 8, COL_YELLOW);
            rect_clip(91 + (bg_i % 3) * 10, 40 + (bg_i / 3) * 14,
                      6, 8, COL_YELLOW);
        }
        for (bg_i = 0; bg_i < 8; bg_i++)
            rect_clip(4 + bg_i * 16, 141, 8, 2, COL_RED);
    } else if (scr == SCR_LAB && clip_y < 192) {
        rect_clip(0, 168, 128, 24, COL_GREEN);      /* piso */
        rect_clip(52, 186, 24, 6, COL_YELLOW);      /* porta sul */
        for (bg_i = 0; bg_i < 4; bg_i++) {
            int tx = (bg_i & 1) ? 72 : 20;
            int ty = (bg_i & 2) ? 120 : 72;
            rect_clip(tx, ty, 36, 12, COL_YELLOW);
            rect_clip(tx + 4, ty - 8, 8, 8, COL_RED);
            rect_clip(tx + 22, ty - 6, 6, 6, COL_GREEN);
        }
        if (clip_y < 48)
            draw_text(54, 36, "LAB", COL_YELLOW, 1);
    }
    /* arvores dos cantos (telas de floresta e vizinhas) */
    if (scr != SCR_STREET && scr != SCR_LAB)
        for (bg_i = 0; bg_i < 4; bg_i++) {
            int tx = (bg_i & 1) ? 104 : 10;
            int ty = (bg_i & 2) ? 158 : 34;
            if (tx + 13 > clip_x && tx < clip_x + clip_w &&
                ty + 16 > clip_y && ty < clip_y + clip_h) {
                rt_clip = 1;
                draw_rects(tx, ty, tree_rects);
            }
        }
    /* bocas dos pocos desta tela */
    for (bg_i = 0; bg_i < NPITS; bg_i++) {
        if (pits[bg_i].scr != scr)
            continue;
        ellipse_tab(pits[bg_i].x + 14, pits[bg_i].y + 6,
                    0, 7, COL_YELLOW);
        ellipse_tab(pits[bg_i].x + 14, pits[bg_i].y + 6,
                    8, 6, COL_BLUE);
        ellipse_tab(pits[bg_i].x + 14, pits[bg_i].y + 5,
                    15, 3, COL_RED);
    }
}

static void bg_rect(int x, int y, int w, int h)
{
    clip_x = x; clip_y = y; clip_w = w; clip_h = h;
    bg_paint();
}

/* ---------------- sprites originais ---------------- */

static const signed char et_rects[] = {
    0,-1,10,7,2, 2,5,6,8,2,
    1,0,8,5,0, 0,2,10,4,0, 2,2,2,2,3, 6,2,2,2,3,
    3,6,4,5,1, 4,7,2,3,0, 0,6,3,2,1, 7,6,3,2,1,
    2,11,2,2,2, 6,11,2,2,2, -1
};
static void draw_et(int x, int y, int glow)
{
    rt_clip = 0; draw_rects(x, y, et_rects);
    if (glow)
        rect_fast(x + 9, y + 4, 3, 3,
                  (frame_no & 2) ? COL_YELLOW : COL_RED);
}

static const signed char man_rects[] = {
    3,0,5,4,1, 2,-2,7,3,5, 2,4,7,6,4, 0,4,2,5,4,
    9,4,2,5,4, 5,4,1,6,2, 2,10,3,5,2, 6,10,3,5,2, -1
};
static void draw_man(int x, int y, int coat, int hat)
{
    rt_c1 = coat; rt_c2 = hat; rt_clip = 0;
    draw_rects(x, y, man_rects);
}

static const signed char boy_rects[] = {
    3,0,5,4,1, 3,-1,5,2,3, 2,4,7,4,3, 0,4,2,4,3,
    9,4,2,4,3, 2,8,3,5,2, 6,8,3,5,2, -1
};

static const signed char piece_rects[] = {
    /* antena */ 5,0,2,10,1, 2,0,8,2,3, 2,10,8,3,1, -1,
    /* caixa */ 0,3,12,9,1, 2,5,3,3,3, 7,5,3,3,2, 3,0,6,3,2, -1,
    /* parabolica */ 0,0,12,4,1, 2,4,8,3,1, 5,7,2,4,3,
                     2,11,8,2,2, -1
};
static const unsigned char piece_off[3] = {0, 16, 37};
static void draw_piece(int id, int x, int y)
{
    rt_clip = 0; draw_rects(x, y, piece_rects + piece_off[id]);
}

static const signed char candy_rects[] = {
    0,2,3,4,3, 9,2,3,4,3, 3,0,6,8,1, 5,2,2,4,2, -1
};

static void draw_ship(void)
{
    int i;
    for (i = 0; i < 6; i++)                         /* feixe */
        rect_fast(56 + i * 3, 84, 2, 34,
                  (frame_no & 2) ? COL_YELLOW : COL_RED);
    {
        static const signed char ship_rects[] = {
            34,62,60,8,2, 42,56,44,7,1, 52,48,24,9,2,
            58,51,12,4,1, -1
        };
        rt_clip = 0; draw_rects(0, 0, ship_rects);
    }
    for (i = 0; i < 5; i++)
        rect_fast(40 + i * 11, 64, 5, 4,
                  ((frame_no >> 1) + i) & 1 ? COL_RED : COL_YELLOW);
}

static void draw_hud(void)
{
    const char *zn;
    int w, bar;
    rect_fast(0, 0, 128, HUD_H, COL_BLUE);
    draw_text(2, 1, "PTS", COL_GREEN, 1);
    draw_num(16, 1, score, 5, COL_YELLOW);
    draw_text(42, 1, "TEL", COL_GREEN, 1);
    if (assembled)
        draw_text(56, 1, "PRONTO", COL_YELLOW, 1);
    else {
        draw_num(56, 1, pieces, 1, COL_YELLOW);
        draw_text(60, 1, "/3", COL_GREEN, 1);
    }
    zn = in_pit >= 0 ? "POCO" :
         scr == SCR_LANDING ? "POUSO" :
         scr == SCR_HOUSE ? "CASA" :
         scr == SCR_CALL ? "LIGAR" :
         scr == SCR_STREET ? "RUA" :
         scr == SCR_LAB ? "LAB" : "MATA";
    w = (int)strlen(zn) * 4 - 1;
    draw_text(126 - w, 1, zn, COL_RED, 1);
    draw_text(2, 9, "ENERGIA", COL_GREEN, 1);
    bar = energy >> 6;
    if (bar > 40) bar = 40;
    if (bar < 0) bar = 0;
    rect_fast(32, 9, 42, 6, COL_GREEN);
    rect_fast(33, 10, bar, 4,
              energy > 500 ? COL_YELLOW : COL_RED);
    draw_num(78, 9, energy > 9999 ? 9999 : energy, 4, COL_YELLOW);
    draw_text(96, 9, "DOCE", COL_GREEN, 1);
    draw_num(114, 9, candy > 9 ? 9 : candy, 1, COL_YELLOW);
    if (ship_here)
        draw_text(2, 17, "NAVE POUSOU!",
                  COL_RED, 1);
    else if (called) {
        draw_text(2, 17, "NAVE EM", COL_GREEN, 1);
        draw_num(34, 17, ship_timer / 20, 2, COL_YELLOW);
        draw_text(44, 17, "S VA AO POUSO", COL_GREEN, 1);
    } else if (assembled)
        draw_text(2, 17, "LIGAR FOGO",
                  COL_YELLOW, 1);
    else if (in_pit >= 0)
        draw_text(2, 17, "FOGO LEVITA",
                  COL_YELLOW, 1);
    hud_dirty = 0;
}

/* ---------------- entidades: apagar e desenhar ---------------- */

static void erase_entities(void)
{
    bg_rect(hero_x - 2, hero_y - 2, 15, 17);
    if (in_pit < 0) {
        if (fbi_scr == scr)
            bg_rect(fbi_x - 2, fbi_y - 4, 15, 21);
        if (sci_scr == scr)
            bg_rect(sci_x - 2, sci_y - 4, 15, 21);
        if (scr == SCR_HOUSE)
            bg_rect(ell_x - 2, ell_y - 3, 15, 18);
        if (scr == SCR_LANDING && ship_here)
            bg_rect(30, 44, 68, 78);
        if (hint_timer > 0 && hint_pit >= 0 &&
            pits[hint_pit].scr == scr)
            bg_rect(pits[hint_pit].x + 8, pits[hint_pit].y - 16,
                    14, 16);
    } else {
        bg_rect(30, 158, 16, 16);       /* peca no fundo */
        bg_rect(80, 158, 16, 16);       /* doce no fundo */
    }
}

static void draw_entities(void)
{
    int i;
    if (in_pit >= 0) {
        for (i = 0; i < 3; i++)
            if (piece_state[i] == 0 && piece_pit[i] == pit_id)
                draw_piece(i, 32, 162);
        if (candy_pit[pit_id])
            rt_clip = 0; draw_rects(82, 166, candy_rects);
        draw_et(hero_x, hero_y, prev_input & MOVE_FIRE);
        return;
    }
    if (scr == SCR_LANDING && ship_here)
        draw_ship();
    if (hint_timer > 0 && hint_pit >= 0 &&
        pits[hint_pit].scr == scr) {
        /* seta farejada sobre o poco com peca */
        static const signed char arrow_rects[] = {
            12,-14,4,8,1, 9,-7,10,3,1, 12,-4,4,3,3, -1
        };
        rt_clip = 0; draw_rects(pits[hint_pit].x, pits[hint_pit].y,
                   arrow_rects);
    }
    if (scr == SCR_HOUSE)
        rt_clip = 0; draw_rects(ell_x, ell_y, boy_rects);
    if (fbi_scr == scr)
        draw_man(fbi_x, fbi_y, COL_RED, COL_BLUE);
    if (sci_scr == scr)
        draw_man(sci_x, sci_y, COL_YELLOW, -1);
    if (!(invuln_timer > 0 && (frame_no & 2)))
        draw_et(hero_x, hero_y, assembled || called);
    if (pieces > 0 && hero_y < 168)
        draw_piece(pieces - 1, hero_x - 1, hero_y + 13);
}

static void draw_room_full(void)
{
    clip_x = 0; clip_y = PLAY_Y0; clip_w = 128; clip_h = 168;
    bg_paint();
    draw_entities();
    hud_dirty = 1;
}

/* ---------------- energia ---------------- */

static void spend_energy(int amount)
{
    energy -= amount;
    if (energy <= 0) {
        energy = 0;
        game_over = 1;
    }
    if ((frame_no & 15) == 0)
        hud_dirty = 1;
}

/* ---------------- visitante: superficie ---------------- */

static int mh_step, mh_sx, mh_sy, mh_k, mh_moved;

static void enter_scr(int s, int x, int y)
{
    scr = s;
    hero_x = x;
    hero_y = y;
    hint_timer = 0;
    draw_room_full();
}

static void fall_into_pit(int id)
{
    in_pit = id;
    pit_id = id;
    falls++;
    hero_x = 59;
    hero_y = 162;
    spend_energy(10);
    sfx_start(5);
    draw_room_full();
}

static void exit_pit(void)
{
    /* sai AO LADO da boca, fora dela, com graca: nao cai
     * de volta por acidente (poco justo) */
    hero_x = pits[pit_id].x + 9;
    hero_y = pits[pit_id].y - 16;
    if (hero_y < PLAY_Y0 + 6)
        hero_y = pits[pit_id].y + 16;
    in_pit = -1;
    grace_timer = 60;
    invuln_timer = 40;
    draw_room_full();
}

static void fire_surface(void)
{
    int i;
    if (scr == SCR_CALL && assembled && !called) {
        called = 1;
        ship_here = 0;
        ship_timer = 1200;              /* ~60 s ate pousar */
        calls++;
        add_score(200);
        sfx_start(2);
        hud_dirty = 1;
        return;
    }
    /* zona floresta: farejar - aponta o poco com peca
     * nesta tela, se houver, por um pouco de energia */
    spend_energy(3);
    hint_pit = -1;
    for (i = 0; i < 3; i++)
        if (piece_state[i] == 0 && pits[piece_pit[i]].scr == scr)
            hint_pit = piece_pit[i];
    if (hint_pit >= 0) {
        hint_timer = 80;
        sfx_start(8);
    } else
        sfx_start(5);
}

static void move_surface(int input, int dt)
{
    int i;
    mh_step = 2 * dt;
    mh_sx = (input & MOVE_RIGHT) ? 1 :
            (input & MOVE_LEFT) ? -1 : 0;
    mh_sy = (input & MOVE_DOWN) ? 1 :
            (input & MOVE_UP) ? -1 : 0;
    mh_moved = 0;
    for (mh_k = 0; mh_k < mh_step; mh_k++) {
        if (mh_sx && !collides(hero_x + mh_sx, hero_y)) {
            hero_x += mh_sx;
            mh_moved = 1;
        }
        if (mh_sy && !collides(hero_x, hero_y + mh_sy)) {
            hero_y += mh_sy;
            mh_moved = 1;
        }
    }
    if (mh_moved && (frame_no & 1))
        spend_energy(1);                /* andar gasta */
    /* troca de tela pelos vaos */
    if (hero_x <= 0 && neighbor(scr, 3) >= 0) {
        enter_scr(neighbor(scr, 3), 110, hero_y);
        return;
    }
    if (hero_x >= 118 && neighbor(scr, 2) >= 0) {
        enter_scr(neighbor(scr, 2), 8, hero_y);
        return;
    }
    if (hero_y <= PLAY_Y0 && neighbor(scr, 0) >= 0) {
        enter_scr(neighbor(scr, 0), hero_x, 168);
        return;
    }
    if (hero_y >= 180 && neighbor(scr, 1) >= 0) {
        if (scr == SCR_LAB)
            enter_scr(SCR_STREET, 59, 84);
        else
            enter_scr(neighbor(scr, 1), hero_x, PLAY_Y0 + 8);
        return;
    }
    /* cair num poco: centro do visitante dentro da boca */
    if (grace_timer <= 0) {
        for (i = 0; i < NPITS; i++) {
            if (pits[i].scr != scr)
                continue;
            if (hero_x + 5 > pits[i].x + 4 &&
                hero_x + 5 < pits[i].x + 24 &&
                hero_y + 10 > pits[i].y + 2 &&
                hero_y + 10 < pits[i].y + 12) {
                fall_into_pit(i);
                return;
            }
        }
    }
    if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE))
        fire_surface();
    /* feixe da nave no ponto de pouso */
    if (ship_here && scr == SCR_LANDING &&
        hero_overlap(52, 84, 24, 40)) {
        win_flag = 1;
        add_score(1000 + energy / 10);
        sfx_start(4);
    }
}

/* ---------------- visitante: dentro do poco ---------------- */

static void move_pit(int input, int dt)
{
    int i;
    if (input & MOVE_LEFT)
        hero_x -= 2 * dt;
    if (input & MOVE_RIGHT)
        hero_x += 2 * dt;
    if (hero_x < 28) hero_x = 28;
    if (hero_x > 90) hero_x = 90;
    if (input & MOVE_FIRE) {
        hero_y -= 3 * dt;               /* levitar */
        spend_energy(dt);               /* ...gastando energia */
    } else {
        hero_y += 3 * dt;               /* gravidade */
        if (hero_y > 162)
            hero_y = 162;
    }
    if (hero_y <= 36 && (input & MOVE_FIRE)) {
        exit_pit();
        return;
    }
    if (hero_y < 36)
        hero_y = 36;
    /* coletar peca/doce no fundo */
    for (i = 0; i < 3; i++) {
        if (piece_state[i] == 0 && piece_pit[i] == pit_id &&
            hero_overlap(32, 162, 12, 13)) {
            piece_state[i] = 1;
            pieces++;
            add_score(100);
            if (pieces >= 3) {
                assembled = 1;
                sfx_start(2);           /* telefone montado */
            } else
                sfx_start(1);
            hud_dirty = 1;
        }
    }
    if (candy_pit[pit_id] &&
        hero_overlap(82, 166, 12, 8)) {
        candy_pit[pit_id] = 0;
        candy++;
        add_score(25);
        sfx_start(1);
        hud_dirty = 1;
    }
}

/* ---------------- agente e cientista ----------------
 * Perseguem na mesma tela; fora dela, andam de tela em
 * tela em direcao ao visitante. Nao entram na casa, no
 * laboratorio nem no poco, e nao acampam na boca do
 * poco enquanto o visitante esta la dentro. */

static int ua_dir;
static int ua_scr, ua_x, ua_y, ua_acc, ua_timer;

static void actor_hop(void)
{
    int acol, arow, hcol, hrow, target;
    if (ua_scr < 0)
        return;
    acol = ua_scr & 3; arow = ua_scr >> 2;
    hcol = scr & 3;    hrow = scr >> 2;
    if (in_pit >= 0 && ua_scr == scr) {
        /* sai da tela do poco: nada de acampar na boca */
        target = neighbor(ua_scr, rand16() & 3);
        if (target >= 0 && target != SCR_HOUSE) {
            bg_rect(ua_x - 2, ua_y - 4, 15, 21);
            ua_scr = target;
            ua_x = 59; ua_y = 100;
        }
        return;
    }
    if (ua_scr == scr || scr == SCR_LAB)
        return;
    if (hcol != acol)
        ua_dir = hcol > acol ? 2 : 3;
    else if (hrow != arow)
        ua_dir = hrow > arow ? 1 : 0;
    else
        return;
    target = neighbor(ua_scr, ua_dir);
    if (target < 0 || target == SCR_HOUSE || target == SCR_LAB)
        return;                         /* espera do lado de fora */
    ua_scr = target;
    if (ua_dir == 2)      { ua_x = 8;   ua_y = 102; }
    else if (ua_dir == 3) { ua_x = 108; ua_y = 102; }
    else if (ua_dir == 1) { ua_x = 59;  ua_y = PLAY_Y0 + 8; }
    else                  { ua_x = 59;  ua_y = 168; }
}

static void update_one_actor(int speed, int spawn_y, int dt)
{
    if (ua_scr < 0) {
        if ((ua_timer -= dt) <= 0 && scr != SCR_HOUSE &&
            scr != SCR_LAB && in_pit < 0) {
            ua_scr = scr;
            ua_x = hero_x < 64 ? 108 : 8;
            ua_y = spawn_y;
        }
        return;
    }
    if (ua_scr != scr || in_pit >= 0)
        return;
    ua_acc += speed * dt;
    while (ua_acc >= 10) {
        ua_acc -= 10;
        if (ua_x < hero_x) ua_x++;
        else if (ua_x > hero_x) ua_x--;
        if (ua_y < hero_y) ua_y++;
        else if (ua_y > hero_y) ua_y--;
    }
    if (ua_x < 6) ua_x = 6;
    if (ua_x > 112) ua_x = 112;
    if (ua_y < PLAY_Y0 + 6) ua_y = PLAY_Y0 + 6;
    if (ua_y > 174) ua_y = 174;
}

#define LOAD_ACTOR(p) ua_scr = p##_scr; ua_x = p##_x; \
    ua_y = p##_y; ua_acc = p##_acc; ua_timer = p##_timer
#define STORE_ACTOR(p) p##_scr = ua_scr; p##_x = ua_x; \
    p##_y = ua_y; p##_acc = ua_acc; p##_timer = ua_timer

static void update_actors(int dt)
{
    int i;
    LOAD_ACTOR(fbi);
    update_one_actor(10 + level, 102, dt);
    STORE_ACTOR(fbi);
    LOAD_ACTOR(sci);
    update_one_actor(9 + level, 60, dt);
    STORE_ACTOR(sci);
    if ((hop_timer -= dt) <= 0) {
        hop_timer = 50;
        LOAD_ACTOR(fbi); actor_hop(); STORE_ACTOR(fbi);
        LOAD_ACTOR(sci); actor_hop(); STORE_ACTOR(sci);
    }
    if (in_pit >= 0 || invuln_timer > 0 || win_flag || game_over)
        return;
    /* agente: rouba uma peca (desmonta e cancela a ligacao);
     * sem peca, confisca um doce; sem nada, so o susto */
    if (fbi_scr == scr && hero_overlap(fbi_x, fbi_y, 11, 15)) {
        steals++;
        if (pieces > 0) {
            for (i = 2; i >= 0; i--)
                if (piece_state[i] == 1) {
                    piece_state[i] = 0;
                    piece_pit[i] = rand16() & 15;
                    break;
                }
            pieces--;
            assembled = 0;
            called = 0;
            ship_here = 0;
        } else if (candy > 0)
            candy--;
        spend_energy(100);
        bg_rect(fbi_x - 2, fbi_y - 4, 15, 21);
        fbi_scr = -1;
        fbi_timer = 160;                /* ~8 s fora de cena */
        invuln_timer = 60;
        sfx_start(6);
        hud_dirty = 1;
        return;
    }
    /* cientista: leva ao laboratorio, gastando energia;
     * escapa-se saindo pela porta do sul */
    if (sci_scr == scr && hero_overlap(sci_x, sci_y, 11, 15)) {
        captures++;
        spend_energy(200);
        sci_scr = -1;
        sci_timer = 240;
        invuln_timer = 60;
        sfx_start(6);
        hud_dirty = 1;
        if (!game_over)
            enter_scr(SCR_LAB, 59, 148);
    }
}

/* ---------------- o menino amigo ---------------- */

static void update_boy(int dt)
{
    if (ell_cooldown > 0)
        ell_cooldown -= dt;
    if (scr != SCR_HOUSE || in_pit >= 0)
        return;
    ell_x += ell_dx * dt;
    ell_y += ell_dy * dt;
    if (ell_x < 12 || ell_x > 104) {
        ell_dx = -ell_dx;
        ell_x += ell_dx * 2 * dt;
    }
    if (ell_y < 84 || ell_y > 164) {
        ell_dy = -ell_dy;
        ell_y += ell_dy * 2 * dt;
    }
    if (ell_cooldown <= 0 &&
        hero_overlap(ell_x, ell_y, 11, 13)) {
        helps++;
        energy += 350;                  /* devolve energia */
        if (candy > 0) {                /* e aceita um doce */
            candy--;
            energy += 150;
            add_score(50);
        }
        if (energy > ENERGY_MAX) energy = ENERGY_MAX;
        ell_cooldown = 400;             /* ~20 s entre ajudas */
        sfx_start(7);
        hud_dirty = 1;
    }
}

/* ---------------- nave ---------------- */

static void update_ship(int dt)
{
    if (called && !ship_here) {
        ship_timer -= dt;
        if ((frame_no & 15) == 0)
            hud_dirty = 1;
        if (ship_timer <= 0) {
            ship_here = 1;
            ship_wait = 500;            /* espera ~25 s */
            sfx_start(9);
            hud_dirty = 1;
            if (scr == SCR_LANDING)
                draw_room_full();
        }
    } else if (ship_here) {
        ship_wait -= dt;
        if (ship_wait <= 0) {
            ship_here = 0;              /* partiu: ligue de novo */
            called = 0;
            hud_dirty = 1;
            if (scr == SCR_LANDING)
                draw_room_full();
        }
    }
}

/* ---------------- partida ---------------- */

static void init_game(void)
{
    int i, off;
    energy = 2000;
    score = pieces = assembled = called = ship_here =
        ship_timer = ship_wait = candy = win_flag =
        game_over = steals = captures = helps = calls =
        falls = grace_timer = hint_timer = fbi_timer =
        sci_timer = ell_cooldown = hop_timer = 0;
    in_pit = -1;
    pit_id = -1;
    invuln_timer = 40;
    hint_pit = -1;
    /* pecas em pocos de telas diferentes; a cada nivel os
     * pocos giram, para nao decorar um roteiro so */
    off = ((level - 1) * 2) % NPITS;
    piece_pit[0] = (0 + off) % NPITS;
    piece_pit[1] = (5 + off) % NPITS;
    piece_pit[2] = (8 + off) % NPITS;
    for (i = 0; i < 3; i++)
        piece_state[i] = 0;
    for (i = 0; i < NPITS; i++)
        candy_pit[i] = (i % 5 == 2);
    fbi_scr = 1;  fbi_x = 24;  fbi_y = 60;  fbi_acc =     sci_scr = 11; sci_x = 90;  sci_y = 140; sci_acc = 0;
    ell_x = 36; ell_y = 120; ell_dx = ell_dy = 1;
    scr = SCR_HOUSE;
    hero_x = 59;
    hero_y = 130;
    mirror_score();
    draw_hud();
    draw_room_full();
}

static int pg_input;
static unsigned int pg_last, pg_now;
static int pg_dt, pg_old_scr, pg_old_pit;

/* joga ate voltar para casa ou a energia acabar */
static int play_game(void)
{
    init_game();
    pg_last = ticks;
    prev_input = 0xFFFF;
    while (!win_flag && !game_over) {
        pg_now = ticks;
        pg_dt = (int)((pg_now - pg_last + 9U) / 18U);
        pg_last = pg_now;
        if (pg_dt < 1) pg_dt = 1;
        if (pg_dt > 3) pg_dt = 3;
        pg_input = read_input();
        pg_old_scr = scr;
        pg_old_pit = in_pit;
        erase_entities();
        if (in_pit >= 0)
            move_pit(pg_input, pg_dt);
        else
            move_surface(pg_input, pg_dt);
        if (win_flag || game_over)
            break;
        update_actors(pg_dt);
        update_boy(pg_dt);
        update_ship(pg_dt);
        if (invuln_timer > 0)
            invuln_timer -= pg_dt;
        if (grace_timer > 0)
            grace_timer -= pg_dt;
        if (hint_timer > 0)
            hint_timer -= pg_dt;
        if ((frame_no & 31) == 0)
            spend_energy(2);            /* o tempo tambem gasta */
        if (scr != pg_old_scr || in_pit != pg_old_pit)
            draw_room_full();
        else
            draw_entities();
        if (hud_dirty)
            draw_hud();
        prev_input = pg_input;
        sfx_tick(pg_dt);
        frame_wait();
        frame_no++;
    }
    if (game_over)
        sfx_start(3);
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
    clip_x = 0; clip_y = 0; clip_w = 128; clip_h = 192;
    rect_fast(0, 0, 128, 192, COL_BLUE);
    draw_text_c(4, "E.T.", COL_YELLOW, 4);
    draw_text_c(28, "LIGUE P CASA", COL_GREEN, 2);
    /* nave sobre a floresta, visitante e um poco */
    scr = SCR_LANDING;
    in_pit = -1;
    draw_ship();
    rect_fast(0, 124, 128, 68, COL_GREEN);
    rt_clip = 1; draw_rects(6, 128, tree_rects);
    rt_clip = 1; draw_rects(108, 128, tree_rects);
    ellipse_tab(64, 152, 0, 7, COL_YELLOW);
    ellipse_tab(64, 152, 8, 6, COL_BLUE);
    draw_et(24, 140, 1);
    draw_piece(1, 88, 140);
    rt_clip = 0; draw_rects(96, 156, candy_rects);
    draw_text_c(164, "M TECLADO FOGO JOY", COL_YELLOW, 1);
    draw_text_c(172, "Q SOBE A DESCE O P", COL_GREEN, 1);
    draw_text_c(186, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    wait_fire();
}

static void end_screen(int won)
{
    rect_fast(10, 54, 108, 84, COL_GREEN);
    rect_fast(12, 56, 104, 80, COL_BLUE);
    if (won) {
        draw_text_c(64, "VOCE VOLTOU!", COL_YELLOW, 2);
        draw_text_c(92, "A NAVE LEVOU VOCE", COL_GREEN, 1);
    } else {
        draw_text_c(64, "ENERGIA ACABOU", COL_YELLOW, 2);
        draw_text_c(92, "FICOU NA MATA", COL_GREEN, 1);
    }
    draw_text(28, 110, "PONTOS", COL_GREEN, 1);
    draw_num(56, 110, score, 5, COL_YELLOW);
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
        {
            int won = play_game();
            if (score > hi_score)
                hi_score = score;
            mirror_score();
            end_screen(won);
            /* vitoria: de novo, mais rapido; derrota: nivel 1 */
            level = won ? (level < 9 ? level + 1 : 9) : 1;
        }
    }
    return 0;
}

/*
 * CENTIPEDE MC-1000 - conversao homebrew para o CCE MC-1000
 * ---------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do campo de cogumelos: centopeia
 * segmentada serpenteando fileira a fileira (desce ao bater em
 * cogumelo ou borda; segmento atingido vira cogumelo e divide a
 * centopeia), aranha saltando na area do jogador, pulga que desce
 * deixando cogumelos, escorpiao que envenena cogumelos (a
 * centopeia mergulha ao tocar cogumelo venenoso) e o jogador
 * atirando para cima na area inferior. Nenhum codigo, grafico ou
 * som do cartucho original foi copiado; desenhos e sons sao
 * originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall! MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores):
 *    a cor e informacao de jogo -- cogumelo venenoso vermelho
 *    contra cogumelo comum verde, cabeca amarela contra corpo
 *    vermelho, aranha/pulga/escorpiao distinguiveis de relance.
 *    Em RG6 o veneno viraria padrao grafico e os bichos se
 *    confundiriam com o campo. O preco do CG6 (128 px de largura)
 *    e pago com celulas de 4x6 px: a grade fica 32x30, a mesma
 *    largura de campo do original, com sprites pequenos mas
 *    coloridos. CSS=1 (buff/ciano/magenta/laranja) foi descartado:
 *    nao tem verde nem vermelho, as duas cores do campo.
 *  - Desenho incremental: campo desenhado uma vez por fase/vida;
 *    dentro do jogo so as entidades que mudam sao apagadas
 *    (repintando fundo, cogumelos e segmentos sob elas) e
 *    redesenhadas. Nada de apagar a tela toda a cada quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco atira). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: mover na area inferior (6 fileiras) e atirar p/ cima.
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

#define TOP         12          /* HUD acima; campo comeca aqui */
#define COLS        32
#define ROWS        30
#define CELLW       4
#define CELLH       6
#define PLAYER_ROW  24          /* area do jogador: linhas 24..29 */
#define MAXSEG      16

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
    char buf[7];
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
 * Canal A: efeitos. Ruido no canal C: morte/explosao.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 tiro 2 segmento 3 cogumelo 4 bicho 5 morte
                        6 fase/vida extra 7 pulga ferida*/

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
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 6 : (kind == 2) ? 10 :
                 (kind == 3) ? 4 : (kind == 4) ? 16 :
                 (kind == 5) ? 42 : (kind == 6) ? 48 : 8;
}

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
    } else if (sfx_kind == 1) {
        ay_tone(0, 90 + (6 - sfx_frames) * 70, 9);      /* tiro */
    } else if (sfx_kind == 2) {
        ay_tone(0, 500 - sfx_frames * 40, 11);          /* segmento */
    } else if (sfx_kind == 3) {
        ay_tone(0, 800, 8);                             /* cogumelo */
    } else if (sfx_kind == 4) {
        ay_tone(0, 200 + ((16 - sfx_frames) & 3) * 90, 11);
        ay_noise(6, 7);
    } else if (sfx_kind == 5) {
        ay_tone(0, 120 + (42 - sfx_frames) * 16, 12);   /* morte */
        ay_noise(10, 10);
    } else if (sfx_kind == 6) {
        ay_tone(0, 320 - ((48 - sfx_frames) / 8) * 36, 11);
    } else {
        ay_tone(0, 650 - sfx_frames * 30, 10);
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int player_x, player_y;
unsigned int score;
int lives;
int level;
int seg_count;
int mushrooms_count;
int poison_count;
int shots_fired;
int segs_killed;
int spider_on, flea_on, scorpion_on;
int bullet_on;
int game_state;                 /* 0 titulo 1 jogo 2 fim */
int last_restored;
int spider_timer, flea_timer, scorpion_timer;
int spider_x, spider_y, flea_x, flea_y, scorpion_x, scorpion_y;
int invuln;
int seg_timer;                  /* quadros ate o proximo passo */
/* grade de cogumelos: 0 = vazio; bits0-2 = vida 1..4;
 * bit4 (0x10) = envenenado. Indice = linha*32 + coluna. */
unsigned char mush[COLS * ROWS];
/* segmentos da centopeia (celulas da grade) */
signed char seg_x[MAXSEG], seg_y[MAXSEG], seg_dir[MAXSEG];
unsigned char seg_on[MAXSEG], seg_head[MAXSEG], seg_dive[MAXSEG];

static unsigned int hi_score;
static unsigned int next_extra;
static int frame_no;
static int bullet_x, bullet_y;
static int seg_anim;
static int spider_vx, spider_vy, spider_turn;
static int flea_hp, flea_vy, flea_row;
static int scorpion_vx;
static unsigned int rng_state;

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
    if (score >= next_extra) {
        next_extra += 12000U;
        if (lives < 6) {
            lives++;
            sfx_start(6);
        }
    }
    mirror_score();
}

/* ---------------- desenho das celulas e entidades ---------------- */
static void draw_mushroom(int cx, int cy)
{
    int x = cx * CELLW, y = TOP + cy * CELLH;
    unsigned char m = mush[cy * COLS + cx];
    int hp = m & 7;
    unsigned char cap = (m & 0x10) ? COL_RED : COL_GREEN;
    rect_fast(x, y, CELLW, CELLH, COL_BLUE);
    if (!hp)
        return;
    if (hp >= 4) {
        plot(x + 1, y, cap); plot(x + 2, y, cap);
        rect_fast(x, y + 1, 4, 2, cap);
        plot(x, y + 3, cap); plot(x + 3, y + 3, cap);
    } else if (hp == 3) {
        plot(x + 1, y, cap);
        rect_fast(x, y + 1, 3, 2, cap);
        plot(x, y + 3, cap);
    } else if (hp == 2) {
        rect_fast(x, y + 1, 2, 2, cap);
        plot(x, y + 3, cap);
    } else {
        plot(x + 1, y + 2, cap); plot(x + 2, y + 2, cap);
    }
    rect_fast(x + 1, y + 3, 2, 3, COL_YELLOW);  /* caule */
    if (m & 0x10)
        plot(x + 1, y + 1, COL_YELLOW);         /* marca do veneno */
}

static void draw_segment(int i)
{
    int x = seg_x[i] * CELLW, y = TOP + seg_y[i] * CELLH;
    if (seg_head[i]) {
        plot(x, y, COL_YELLOW); plot(x + 3, y, COL_YELLOW);
        rect_fast(x, y + 1, 4, 4, COL_YELLOW);
        plot(x + 1, y + 2, COL_BLUE); plot(x + 2, y + 2, COL_BLUE);
        plot(x + 1, y + 4, COL_RED); plot(x + 2, y + 4, COL_RED);
    } else {
        rect_fast(x, y + 1, 4, 4, COL_RED);
        plot(x + 1, y + 2, COL_YELLOW);
        plot(x + 2, y + 3, COL_YELLOW);
    }
    /* perninhas alternadas */
    if ((seg_anim + i) & 1) {
        plot(x, y + 5, COL_GREEN); plot(x + 3, y + 5, COL_GREEN);
    } else {
        plot(x + 1, y + 5, COL_GREEN); plot(x + 2, y + 5, COL_GREEN);
    }
}

static void draw_all_segments(void)
{
    int i;
    for (i = 0; i < MAXSEG; i++)
        if (seg_on[i])
            draw_segment(i);
}

/* apaga um retangulo repintando fundo, cogumelos e segmentos */
static void erase_rect(int x, int y, int w, int h)
{
    int cx, cy, i;
    if (x < 0) { w += x; x = 0; }
    if (y < TOP) { h -= TOP - y; y = TOP; }
    if (x + w > 128) w = 128 - x;
    if (y + h > 192) h = 192 - y;
    if (w <= 0 || h <= 0)
        return;
    rect_fast(x, y, w, h, COL_BLUE);
    for (cy = (y - TOP) / CELLH; cy <= (y + h - 1 - TOP) / CELLH; cy++)
        for (cx = x / CELLW; cx <= (x + w - 1) / CELLW; cx++)
            if (cx >= 0 && cx < COLS && cy >= 0 && cy < ROWS &&
                mush[cy * COLS + cx])
                draw_mushroom(cx, cy);
    for (i = 0; i < MAXSEG; i++)
        if (seg_on[i]) {
            int sx = seg_x[i] * CELLW, sy = TOP + seg_y[i] * CELLH;
            if (sx < x + w && sx + CELLW > x &&
                sy < y + h && sy + CELLH > y)
                draw_segment(i);
        }
}

static void draw_player(void)
{
    rect_fast(player_x + 3, player_y, 2, 3, COL_YELLOW); /* canhao */
    rect_fast(player_x + 1, player_y + 3, 6, 2, COL_GREEN);
    rect_fast(player_x, player_y + 5, 8, 2, COL_RED);
    plot(player_x + 3, player_y + 4, COL_YELLOW);
    plot(player_x + 4, player_y + 4, COL_YELLOW);
}

static void draw_spider(void)
{
    int x = spider_x, y = spider_y, i;
    for (i = 0; i < 3; i++) {           /* pernas */
        int dy = ((frame_no >> 1) + i) & 1 ? 1 : 0;
        plot(x + i, y + 1 + dy, COL_RED);
        plot(x + 9 - i, y + 1 + dy, COL_RED);
        plot(x + i, y + 5 - dy, COL_RED);
        plot(x + 9 - i, y + 5 - dy, COL_RED);
    }
    rect_fast(x + 3, y + 1, 4, 5, COL_YELLOW);
    plot(x + 4, y + 2, COL_BLUE); plot(x + 5, y + 2, COL_BLUE);
    plot(x + 4, y + 4, COL_RED); plot(x + 5, y + 4, COL_RED);
}

static void draw_flea(void)
{
    rect_fast(flea_x + 1, flea_y, 2, 4, COL_GREEN);
    plot(flea_x, flea_y + 1, COL_RED); plot(flea_x + 3, flea_y + 1, COL_RED);
    plot(flea_x, flea_y + 3, COL_RED); plot(flea_x + 3, flea_y + 3, COL_RED);
    plot(flea_x + 1, flea_y + 5, COL_YELLOW);
    plot(flea_x + 2, flea_y + 5, COL_YELLOW);
}

static void draw_scorpion(void)
{
    int x = scorpion_x, y = scorpion_y;
    int d = scorpion_vx > 0 ? 1 : -1;
    rect_fast(x + 2, y + 2, 8, 3, COL_RED);            /* corpo */
    rect_fast(x + 4, y + 1, 4, 1, COL_GREEN);
    /* cauda levantada atras, garra na frente */
    plot(x + (d > 0 ? 1 : 10), y + 1, COL_RED);
    plot(x + (d > 0 ? 0 : 11), y, COL_YELLOW);
    plot(x + (d > 0 ? 10 : 1), y + 1, COL_YELLOW);
    plot(x + (d > 0 ? 11 : 0), y + 3, COL_YELLOW);
    plot(x + 3, y + 5, COL_GREEN); plot(x + 6, y + 5, COL_GREEN);
    plot(x + 8, y + 5, COL_GREEN);
}

static int hud_score, hud_lives, hud_level;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, TOP, COL_BLUE);
        rect_fast(0, TOP - 1, 128, 1, COL_GREEN);
        draw_text(2, 3, "PONTOS", COL_GREEN, 1);
        draw_text(70, 3, "FASE", COL_GREEN, 1);
        draw_text(98, 3, "VIDAS", COL_GREEN, 1);
        hud_score = hud_lives = hud_level = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 3, 24, 5, COL_BLUE);
        draw_num(28, 3, score, 6, COL_YELLOW);
        mirror_score();
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(88, 3, 8, 5, COL_BLUE);
        draw_num(88, 3, (unsigned int)level, 2, COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(120, 2, 8, 7, COL_BLUE);
        for (i = 0; i < lives && i < 3; i++)
            rect_fast(120 + i * 3, 3, 2, 4, COL_YELLOW);
        if (lives > 3)
            draw_num(120, 3, (unsigned int)lives, 1, COL_YELLOW);
    }
}

static void draw_field(void)
{
    int cx, cy;
    rect_fast(0, TOP, 128, 192 - TOP, COL_BLUE);
    for (cy = 0; cy < ROWS; cy++)
        for (cx = 0; cx < COLS; cx++)
            if (mush[cy * COLS + cx])
                draw_mushroom(cx, cy);
    draw_hud(1);
    draw_all_segments();
}

/* ---------------- campo de cogumelos ---------------- */
static void recount_mushrooms(void)
{
    int i;
    mushrooms_count = 0;
    poison_count = 0;
    for (i = 0; i < COLS * ROWS; i++)
        if (mush[i] & 7) {
            mushrooms_count++;
            if (mush[i] & 0x10)
                poison_count++;
        }
}

static void scatter_mushrooms(int target)
{
    int guard = 0;
    recount_mushrooms();
    while (mushrooms_count < target && guard++ < 4000) {
        int cx = rnd() & 31;
        int cy = 1 + rnd() % 27;        /* linhas 1..27 */
        if (!mush[cy * COLS + cx]) {
            mush[cy * COLS + cx] = 4;
            mushrooms_count++;
        }
    }
}

/* entre vidas/fases: cogumelos danificados voltam inteiros
 * (+5 pontos cada) e o veneno e limpo */
static void restore_mushrooms(int award)
{
    int i;
    last_restored = 0;
    for (i = 0; i < COLS * ROWS; i++) {
        if ((mush[i] & 7) && (mush[i] & 7) < 4) {
            mush[i] = 4;
            last_restored++;
            if (award)
                add_score(5);
        } else if (mush[i] & 0x10) {
            mush[i] &= 7;
            last_restored++;
        }
    }
    recount_mushrooms();
}

static int player_area_mushrooms(void)
{
    int cx, cy, n = 0;
    for (cy = PLAYER_ROW; cy < ROWS - 1; cy++)
        for (cx = 0; cx < COLS; cx++)
            if (mush[cy * COLS + cx] & 7)
                n++;
    return n;
}

/* ---------------- centopeia ---------------- */
static void spawn_centipede(void)
{
    int i, len, heads, idx = 0;
    for (i = 0; i < MAXSEG; i++)
        seg_on[i] = 0;
    len = 13 - level;                   /* fase 1: 12 segmentos */
    if (len < 6) len = 6;
    heads = level - 1;                  /* cabecas soltas extras */
    if (heads > 4) heads = 4;
    if (len + heads > MAXSEG)
        len = MAXSEG - heads;
    for (i = 0; i < len; i++, idx++) {
        seg_on[idx] = 1;
        seg_head[idx] = (i == 0);
        seg_x[idx] = (signed char)(20 - i);     /* entra pelo topo */
        seg_y[idx] = 0;
        seg_dir[idx] = -1;
        seg_dive[idx] = 0;
    }
    for (i = 0; i < heads; i++, idx++) {
        seg_on[idx] = 1;
        seg_head[idx] = 1;
        seg_x[idx] = (signed char)((i & 1) ? 31 : 0);
        seg_y[idx] = (signed char)(1 + i);
        seg_dir[idx] = (i & 1) ? -1 : 1;
        seg_dive[idx] = 0;
    }
    seg_count = idx;
    seg_timer = 2;
}

static int seg_step_interval(void)
{
    int v = 6 - level / 2;              /* fase 1: passo/6 quadros */
    if (v < 2) v = 2;
    return v;
}

/* um passo da centopeia: serpenteia fileira a fileira; bater em
 * cogumelo ou borda desce (ou sobe, na area do jogador) e inverte;
 * cogumelo venenoso faz mergulhar direto ate o fundo */
static void step_centipede(void)
{
    int i;
    seg_anim++;
    for (i = 0; i < MAXSEG; i++)
        if (seg_on[i])
            draw_mushroom(seg_x[i], seg_y[i]);  /* apaga (fundo) */
    for (i = 0; i < MAXSEG; i++) {
        int nx;
        unsigned char m;
        if (!seg_on[i])
            continue;
        if (seg_dive[i]) {                      /* mergulho */
            if (seg_y[i] < ROWS - 1)
                seg_y[i]++;
            else
                seg_dive[i] = 0;
            continue;
        }
        nx = seg_x[i] + seg_dir[i];
        m = (nx >= 0 && nx < COLS) ? mush[seg_y[i] * COLS + nx] : 0;
        if (nx < 0 || nx >= COLS || (m & 7)) {
            if ((m & 0x10) && seg_y[i] < ROWS - 1) {
                seg_dive[i] = 1;                /* veneno: mergulha */
                seg_y[i]++;
            } else if (seg_y[i] >= ROWS - 1) {
                seg_y[i] = ROWS - 2;            /* fundo: volta a subir */
                seg_dir[i] = -seg_dir[i];
                seg_dive[i] = 2;                /* 2 = subindo */
            } else if (seg_dive[i] == 2) {      /* subindo na area */
                seg_y[i]--;
                seg_dir[i] = -seg_dir[i];
                if (seg_y[i] <= PLAYER_ROW)
                    seg_dive[i] = 0;
            } else {
                seg_y[i]++;                     /* desce uma fileira */
                seg_dir[i] = -seg_dir[i];
            }
        } else {
            seg_x[i] = (signed char)nx;
        }
    }
    draw_all_segments();
}

/* segmento atingido: vira cogumelo e a centopeia se divide
 * (o segmento seguinte vira cabeca nova) */
static void kill_segment(int i)
{
    add_score(seg_head[i] ? 100 : 10);
    segs_killed++;
    mush[seg_y[i] * COLS + seg_x[i]] = 4;
    seg_on[i] = 0;
    seg_count--;
    if (i + 1 < MAXSEG && seg_on[i + 1] && !seg_head[i + 1])
        seg_head[i + 1] = 1;
    draw_mushroom(seg_x[i], seg_y[i]);
    recount_mushrooms();
    sfx_start(2);
}

/* ---------------- bichos ---------------- */
static void spawn_spider(void)
{
    spider_on = 1;
    spider_x = (rnd() & 1) ? 0 : 118;
    spider_vx = spider_x == 0 ? 1 : -1;
    spider_y = 138 + (rnd() % 24);
    spider_vy = (rnd() & 1) ? 1 : -1;
    spider_turn = 30;
}

static void spawn_flea(void)
{
    flea_on = 1;
    flea_x = (rnd() & 31) * CELLW;
    flea_y = TOP;
    flea_hp = 2;
    flea_vy = 2;
    flea_row = 0;
}

static void spawn_scorpion(void)
{
    scorpion_on = 1;
    scorpion_x = (rnd() & 1) ? 0 : 116;
    scorpion_vx = scorpion_x == 0 ? 1 : -1;
    scorpion_y = TOP + (2 + rnd() % 18) * CELLH;
}

static void update_bichos(void)
{
    if (spider_on) {
        spider_x += spider_vx;
        spider_y += spider_vy;
        if (spider_x <= 0) { spider_x = 0; spider_vx = 1; }
        if (spider_x >= 118) { spider_x = 118; spider_vx = -1; }
        if (spider_y <= 118) { spider_y = 118; spider_vy = 1; }
        if (spider_y >= 185) { spider_y = 185; spider_vy = -1; }
        if (--spider_turn <= 0) {
            spider_turn = 20 + (rnd() % 40);
            if (rnd() & 1) spider_vy = -spider_vy;
            if ((rnd() & 3) == 0) spider_vx = -spider_vx;
        }
        /* aranha come cogumelo que pisa */
        {
            int cx = (spider_x + 5) / CELLW;
            int cy = (spider_y + 3 - TOP) / CELLH;
            if (cx >= 0 && cx < COLS && cy >= 0 && cy < ROWS &&
                (mush[cy * COLS + cx] & 7) && (rnd() & 3) == 0) {
                mush[cy * COLS + cx] = 0;
                recount_mushrooms();
            }
        }
    } else if (--spider_timer <= 0) {
        spawn_spider();
    }

    if (flea_on) {
        int cy;
        flea_y += flea_vy;
        cy = (flea_y - TOP) / CELLH;
        if (cy != flea_row) {           /* deixa cogumelos ao descer */
            flea_row = cy;
            if (cy > 0 && cy < ROWS - 1 &&
                !(mush[cy * COLS + flea_x / CELLW] & 7) &&
                (rnd() & 1)) {
                mush[cy * COLS + flea_x / CELLW] = 4;
                draw_mushroom(flea_x / CELLW, cy);
                recount_mushrooms();
            }
        }
        if (flea_y > 186) {
            flea_on = 0;
            flea_timer = 240;
        }
    } else if (--flea_timer <= 0) {
        if (player_area_mushrooms() < 5 || level >= 3)
            spawn_flea();
        else
            flea_timer = 180;
    }

    if (scorpion_on) {
        int cx, cy;
        scorpion_x += scorpion_vx;
        cx = (scorpion_x + 6) / CELLW;
        cy = (scorpion_y - TOP) / CELLH;
        if (cx >= 0 && cx < COLS && cy >= 0 && cy < ROWS &&
            (mush[cy * COLS + cx] & 7) &&
            !(mush[cy * COLS + cx] & 0x10)) {
            mush[cy * COLS + cx] |= 0x10;       /* envenena */
            poison_count++;
        }
        if (scorpion_x < -12 || scorpion_x > 128) {
            scorpion_on = 0;
            scorpion_timer = 600 - level * 40;
            if (scorpion_timer < 240) scorpion_timer = 240;
        }
    } else if (--scorpion_timer <= 0) {
        spawn_scorpion();
    }
}

/* ---------------- tiro ---------------- */
static int rects_hit(int x, int y, int w, int h,
                     int x2, int y2, int w2, int h2)
{
    return x < x2 + w2 && x + w > x2 && y < y2 + h2 && y + h > y2;
}

/* avanca o tiro; devolve 1 se a fase acabou (centopeia zerou) */
static int update_bullet(void)
{
    int step, cx, cy, i;
    if (!bullet_on)
        return 0;
    for (step = 0; step < 3; step++) {
        bullet_y -= 2;
        if (bullet_y < TOP) {
            bullet_on = 0;
            return 0;
        }
        cx = (bullet_x + 1) / CELLW;
        cy = (bullet_y - TOP) / CELLH;
        for (i = 0; i < MAXSEG; i++)
            if (seg_on[i] && seg_x[i] == cx && seg_y[i] == cy) {
                bullet_on = 0;
                kill_segment(i);
                return seg_count <= 0;
            }
        if (spider_on && rects_hit(bullet_x, bullet_y, 2, 4,
                                   spider_x, spider_y, 10, 7)) {
            int d = player_y - spider_y;
            add_score(d > 60 ? 300 : d > 30 ? 600 : 900);
            spider_on = 0;
            spider_timer = 300 - level * 20;
            if (spider_timer < 120) spider_timer = 120;
            bullet_on = 0;
            sfx_start(4);
            return 0;
        }
        if (flea_on && rects_hit(bullet_x, bullet_y, 2, 4,
                                 flea_x, flea_y, 4, 6)) {
            bullet_on = 0;
            if (--flea_hp <= 0) {
                add_score(200);
                flea_on = 0;
                flea_timer = 300;
                sfx_start(4);
            } else {
                flea_vy = 4;            /* ferida, desce mais rapido */
                sfx_start(7);
            }
            return 0;
        }
        if (scorpion_on && rects_hit(bullet_x, bullet_y, 2, 4,
                                     scorpion_x, scorpion_y, 12, 6)) {
            add_score(1000);
            scorpion_on = 0;
            scorpion_timer = 600;
            bullet_on = 0;
            sfx_start(4);
            return 0;
        }
        if (cx >= 0 && cx < COLS && cy >= 0 && cy < ROWS &&
            (mush[cy * COLS + cx] & 7)) {
            unsigned char m = mush[cy * COLS + cx];
            bullet_on = 0;
            if ((m & 7) <= 1) {
                mush[cy * COLS + cx] = 0;
                add_score(1);
                recount_mushrooms();
            } else {
                mush[cy * COLS + cx] = (m & 0x10) | ((m & 7) - 1);
            }
            draw_mushroom(cx, cy);
            sfx_start(3);
            return 0;
        }
    }
    return 0;
}

static int player_hit(void)
{
    int i;
    if (invuln > 0)
        return 0;
    for (i = 0; i < MAXSEG; i++)
        if (seg_on[i] &&
            rects_hit(player_x + 1, player_y + 1, 6, 6,
                      seg_x[i] * CELLW, TOP + seg_y[i] * CELLH,
                      CELLW, CELLH))
            return 1;
    if (spider_on && rects_hit(player_x + 1, player_y + 1, 6, 6,
                               spider_x + 1, spider_y, 8, 7))
        return 1;
    if (flea_on && rects_hit(player_x + 1, player_y + 1, 6, 6,
                             flea_x, flea_y, 4, 6))
        return 1;
    return 0;
}

/* ---------------- partida ---------------- */
static void reset_player(void)
{
    player_x = 60;
    player_y = 180;
    bullet_on = 0;
    spider_on = flea_on = scorpion_on = 0;
    spider_timer = 240;
    flea_timer = 420;
    scorpion_timer = 540;
    invuln = 60;
}

static void start_wave(int new_field)
{
    if (new_field) {
        memset(mush, 0, sizeof(mush));
        scatter_mushrooms(34 + level * 2 > 52 ? 52 : 34 + level * 2);
    } else {
        restore_mushrooms(1);
        scatter_mushrooms(30 + level * 2 > 48 ? 48 : 30 + level * 2);
    }
    spawn_centipede();
    reset_player();
    draw_field();
    draw_player();
}

/* joga uma partida; devolve quando as vidas acabam */
static void play_game(void)
{
    unsigned int last_ticks = ticks;
    game_state = 1;
    score = 0;
    lives = 3;
    level = 1;
    shots_fired = 0;
    segs_killed = 0;
    next_extra = 12000U;
    rng_state ^= ticks + 0x9E37U;
    start_wave(1);

    while (lives > 0) {
        int input, dt, step, wave_done = 0, died = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();

        /* apaga entidades moveis (desenho incremental) */
        if (bullet_on) erase_rect(bullet_x, bullet_y, 2, 4);
        if (spider_on) erase_rect(spider_x, spider_y, 10, 7);
        if (flea_on) erase_rect(flea_x, flea_y, 4, 6);
        if (scorpion_on) erase_rect(scorpion_x, scorpion_y, 12, 6);
        erase_rect(player_x, player_y, 8, 7);

        for (step = 0; step < dt && !wave_done && !died; step++) {
            if (input & MOVE_LEFT) player_x -= 2;
            if (input & MOVE_RIGHT) player_x += 2;
            if (input & MOVE_UP) player_y -= 2;
            if (input & MOVE_DOWN) player_y += 2;
            if (player_x < 0) player_x = 0;
            if (player_x > 120) player_x = 120;
            if (player_y < TOP + PLAYER_ROW * CELLH)
                player_y = TOP + PLAYER_ROW * CELLH;
            if (player_y > 185) player_y = 185;

            if ((input & MOVE_FIRE) && !bullet_on) {
                bullet_on = 1;
                bullet_x = player_x + 3;
                bullet_y = player_y - 4;
                shots_fired++;
                sfx_start(1);
            }
            if (update_bullet())
                wave_done = 1;
            if (--seg_timer <= 0) {
                seg_timer = seg_step_interval();
                step_centipede();
            }
            update_bichos();
            if (invuln > 0)
                invuln--;
            if (player_hit())
                died = 1;
            if (seg_count <= 0)
                wave_done = 1;
        }

        if (wave_done) {                /* fase limpa: proxima */
            level++;
            sfx_start(6);
            start_wave(0);
            last_ticks = ticks;
            continue;
        }
        if (died) {
            int i;
            lives--;
            draw_hud(0);
            sfx_start(5);
            for (i = 0; i < 42; i++) {
                erase_rect(player_x, player_y, 8, 7);
                if ((i & 3) < 2)
                    draw_player();
                sfx_tick(1);
                frame_wait();
                frame_no++;
            }
            sound_off();
            if (lives <= 0)
                break;
            restore_mushrooms(1);       /* restaura entre vidas */
            spawn_centipede();
            reset_player();
            draw_field();
            draw_player();
            last_ticks = ticks;
            continue;
        }

        if (scorpion_on) draw_scorpion();
        if (flea_on) draw_flea();
        if (spider_on) draw_spider();
        if (invuln <= 0 || (frame_no & 2))
            draw_player();
        if (bullet_on)
            rect_fast(bullet_x, bullet_y, 2, 4, COL_YELLOW);
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    game_state = 2;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    int i;
    game_state = 0;
    level = 1;
    score = 0;
    lives = 3;
    memset(mush, 0, sizeof(mush));
    rng_state = 0xACE1U;
    scatter_mushrooms(40);
    spawn_centipede();
    spider_on = flea_on = scorpion_on = bullet_on = 0;
    draw_field();
    rect_fast(0, 0, 128, TOP, COL_BLUE);
    rect_fast(8, 26, 112, 34, COL_BLUE);
    draw_text_c(31, "CENTIPEDE", COL_RED, 2);
    draw_text_c(29, "CENTIPEDE", COL_YELLOW, 2);
    draw_text_c(47, "MC-1000", COL_GREEN, 1);
    rect_fast(4, 96, 120, 62, COL_BLUE);
    draw_text(14, 100, "CABECA 100  CORPO 10", COL_YELLOW, 1);
    draw_text(14, 108, "ARANHA 300-900", COL_GREEN, 1);
    draw_text(14, 116, "PULGA 200  ESCORPIAO 1000", COL_GREEN, 1);
    draw_text(14, 128, "O P Q A MOVE  M ATIRA", COL_YELLOW, 1);
    draw_text(14, 136, "OU JOYSTICK E FOGO", COL_YELLOW, 1);
    draw_text_c(148, "MARCELO COELHO SILVA", COL_GREEN, 1);
    player_x = 60; player_y = 166;
    draw_player();
    if (hi_score > 0) {
        draw_text(34, 164, "RECORDE", COL_GREEN, 1);
        draw_num(66, 164, hi_score, 6, COL_YELLOW);
    }
    (void)i;
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    draw_title();
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return;
        }
        prev = input;
        frame_wait();
        frame_no++;
        if ((frame_no & 7) == 0)        /* centopeia passeia no titulo */
            step_centipede();
        if ((frame_no & 15) == 0) {
            rect_fast(8, 182, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(183, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 56, 100, 76, COL_GREEN);
    rect_fast(16, 58, 96, 72, COL_BLUE);
    draw_text_c(66, "FIM DE JOGO", COL_RED, 1);
    draw_text_c(64, "FIM DE JOGO", COL_YELLOW, 1);
    draw_text(30, 82, "PONTOS", COL_GREEN, 1);
    draw_num(58, 82, score, 6, COL_YELLOW);
    draw_text(30, 92, "FASE", COL_GREEN, 1);
    draw_num(58, 92, (unsigned int)level, 2, COL_YELLOW);
    draw_text(30, 102, "RECORDE", COL_GREEN, 1);
    draw_num(62, 102, hi_score, 6, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(114, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(122, "FOGO VOLTA", COL_GREEN, 1);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        frame_no++;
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
    int i;
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    for (i = 0; i < 256; i++)
        page[i] = 0xFF;             /* musica/shape/etc. desligados */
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

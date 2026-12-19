/*
 * STAR WARS: THE EMPIRE STRIKES BACK MC-1000
 * ------------------------------------------
 * Conversao homebrew para o CCE MC-1000, conjunto MC 1000
 * Software (conversoes dos principais jogos do Atari 2600).
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica da defesa da base
 * gelada: o snowspeeder voa sobre a neve atirando nos
 * caminhantes gigantes que marcham para o gerador de escudo;
 * tiro na cabeca vale dano dobrado, o ponto fraco piscante no
 * corpo derruba com um tiro so, o dano sofrido se repara
 * pousando na neve e a onda termina quando os transportes
 * escapam ou todos os caminhantes caem. Nenhum codigo, grafico
 * ou som do cartucho original (nem arte do filme) foi copiado;
 * desenhos, regras numericas e sons sao originais, feitos para
 * o hardware do MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall!/Beamrider MC-1000, provados no MAME4droid):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x9A (CSS=1: buff, ciano, magenta, laranja). CG6 e
 *    nao RG6 porque aqui a cor e a cena e a informacao: neve e
 *    blindagem buff, ceu ciano, sombras/contornos e tiros
 *    inimigos magenta, speeder, tiros do jogador e o ponto
 *    fraco laranja piscante. O RG6 (256x192, 2 cores) daria um
 *    caminhante mais detalhado, mas tudo buff sobre preto: neve,
 *    blindagem, speeder e ponto fraco seriam o mesmo tom e o
 *    ponto fraco so se distinguiria piscando. Custo do CG6:
 *    campo de 128 px, caminhante de 44 px e pernas grossas.
 *  - Desenho incremental: cenario (ceu, montanhas, neve, gerador)
 *    desenhado uma vez; cada entidade apaga so a sua caixa
 *    repintando o fundo procedural na caixa.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q e o baixo); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco tiro). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: voar nas 4 direcoes (o speeder vira para o lado do
 * ultimo movimento horizontal e atira nesse rumo); descer ate a
 * neve pousa e repara o dano; subir decola.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

#define COL_BUFF    0
#define COL_CYAN    1
#define COL_MAGENTA 2
#define COL_ORANGE  3

#define HUD_H     14
#define GROUND_Y  168
#define GEN_X     108
#define NWALK     2
#define NSHOT     3
#define NBOLT     4
#define BODY_Y    104
#define BODY_W    30
#define BODY_H    14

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
/* ---------------- fonte 3x5 original ---------------- */

struct glyph { char ch; unsigned char rows[5]; };
static const struct glyph font[] = {
    {' ', {0,0,0,0,0}},
    {'0', {7,5,5,5,7}}, {'1', {2,6,2,2,7}}, {'2', {7,1,7,4,7}},
    {'3', {7,1,3,1,7}}, {'4', {5,5,7,1,1}}, {'5', {7,4,7,1,7}},
    {'6', {7,4,7,5,7}}, {'7', {7,1,2,2,2}}, {'8', {7,5,7,5,7}},
    {'9', {7,5,7,1,7}},
    {'A', {2,5,7,5,5}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}},
    {'B', {6,5,6,5,6}}, {'J', {1,1,1,5,2}}, {'K', {5,5,6,5,5}},
    {0, {0,0,0,0,0}}
};

static void draw_text(int x, int y, const char *s, unsigned char c, int scale)
{
    int r, col;
    const struct glyph *g;
    for (; *s; s++) {
        g = font;
        while (g->ch && g->ch != *s) g++;
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++)
                if (g->rows[r] & (4 >> col)) {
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
    char buf[6];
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


/* ---------------- som: efeitos originais no AY ----------------
 * Canal A: tons. Ruido no canal C: explosoes.
 * 1 tiro 2 explosao 3 ponto fraco 4 dano/morte 5 reparo pronto
 * 6 onda limpa 7 vida extra 8 impacto na blindagem
 * 9 alarme do gerador 10 pouso/decolagem/reparo */
static int sfx_frames;
static int sfx_kind;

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
    static const unsigned char dur[11] =
        {0, 7, 22, 34, 44, 40, 54, 48, 6, 26, 10};
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static const int sfx_base[11] =
    {0, 620, 680, 760, 790, 300, 330, 220, 950, 980, 240};
static const signed char sfx_slope[11] =
    {0, -60, -22, -16, -15, -4, -5, -4, 0, -18, 6};

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    ay_tone(0, sfx_base[sfx_kind] + sfx_slope[sfx_kind] * sfx_frames,
            11);
    if (sfx_kind == 2 || sfx_kind == 3)
        ay_noise(16 - sfx_frames / 3, 13);
    else if (sfx_kind == 4)
        ay_noise(9, 13);
}


/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int ship_x, ship_y;
int ship_dir;               /* 1 direita, -1 esquerda */
unsigned int score;
int lives;
int wave;
int damage;                 /* 0..3 reparavel, 4 = derrubado */
int landed;
int shield;                 /* integridade do gerador, 0..3 */
int transport_timer;        /* passos ate os transportes escaparem */
int walker_count;
int walker0_x, walker0_hp;
int walker0_weak_x, walker0_weak_y;
int kills, weak_kills, shots_fired, hits_taken, repairs_done;
int over_reason;            /* 0 vidas, 1 base perdida */

static unsigned int hi_score;
static unsigned int rng;
static int frame_no;
static unsigned char invuln;
static unsigned char banner;
static unsigned char banner_kind;   /* 0 onda,1 transportes,2 limpa */
static unsigned char banner_drawn;
static unsigned char fire_cooldown;
static unsigned int next_extra;
static int walkers_left;    /* ainda por surgir nesta onda */
static int spawn_timer;
static int repair_timer;
static unsigned char wave_end_timer;

struct walker {
    unsigned char on, drawn, dying, at_gate, hit_flash;
    int x;                  /* canto esquerdo do corpo */
    int hp;
    unsigned char weak_off; /* deslocamento do ponto fraco no corpo */
    unsigned char step_acc;
    int fire_timer;
    int px, py, pw, ph;
};
static struct walker walkers[NWALK];

struct shot {
    unsigned char on, drawn;
    int x, y, px, py;
    signed char dx, dy;
};
static struct shot shots[NSHOT];
static struct shot bolts[NBOLT];

static int ship_px, ship_py;
static unsigned char ship_drawn;
static unsigned char expl_on, expl_t;
static int expl_x, expl_y, expl_px, expl_py, expl_pw;
static unsigned char expl_drawn;

static int rnd(int n)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)(rng % (unsigned int)n);
}

/* ---------------- cenario procedural (fundo) ----------------
 * Ceu ciano com flocos buff, montanhas magenta de neve, chao de
 * neve buff com sombras ciano e o gerador de escudo a direita.
 * erase_box repinta exatamente esse fundo numa caixa: e o que
 * permite o desenho incremental sem piscada. */
static const unsigned char speck_x[16] = {
    6,18,30,41,52,63,74,85,96,107,118,24,48,70,92,114
};
static const unsigned char speck_y[16] = {
    20,34,18,44,26,52,21,38,19,47,29,63,33,55,31,25
};
/* topo da montanha por coluna (pre-calculado: erase_box roda
 * a cada quadro e nao pode recalcular os picos) */
static const unsigned char mtn_top_tab[128] = {
    144,143,142,141,140,139,138,137,136,135,134,135,136,137,138,139,
    140,141,142,143,144,145,146,147,148,149,150,151,152,153,154,153,
    152,151,150,149,148,147,146,147,148,149,150,151,150,149,148,147,
    146,145,144,143,142,141,140,139,138,137,136,135,134,133,132,131,
    130,129,128,129,130,131,132,133,134,135,136,137,138,139,140,141,
    142,143,144,145,146,147,148,147,146,145,144,143,142,143,144,145,
    146,147,148,149,150,151,152,153,154,155,156,157,158,159,158,157,
    156,155,154,153,152,151,150,151,152,153,154,155,156,157,158,159
};

/* sombras/dunas na neve: x, y, largura */
static const unsigned char drift[10][3] = {
    {4,174,16},{30,182,20},{58,176,14},{84,184,18},
    {14,188,22},{46,189,16},{72,172,12},{22,179,10},
    {64,186,20},{104,186,14}
};

static void draw_generator(void)
{
    int i;
    /* cupula magenta com degraus, destaque buff e porta laranja */
    rect_fast(GEN_X, 158, 19, 10, COL_MAGENTA);
    rect_fast(GEN_X + 2, 150, 15, 8, COL_MAGENTA);
    rect_fast(GEN_X + 5, 144, 9, 6, COL_MAGENTA);
    rect_fast(GEN_X + 8, 140, 3, 4, COL_MAGENTA);
    rect_fast(GEN_X + 3, 152, 4, 12, COL_BUFF);
    rect_fast(GEN_X + 8, 160, 4, 8, COL_ORANGE);
    plot(GEN_X + 9, 138, (frame_no & 16) ? COL_ORANGE : COL_BUFF);
    rect_fast(GEN_X + 9, 139, 1, 2, COL_MAGENTA);
    /* arco pontilhado do escudo, se ele ainda esta de pe */
    if (shield > 0) {
        static const signed char arc[9][2] = {
            {-4,162},{-3,152},{0,144},{4,139},{9,137},
            {14,139},{18,144},{21,152},{22,162}
        };
        for (i = 0; i < 9; i++)
            plot(GEN_X + arc[i][0], arc[i][1], COL_CYAN);
    }
}

static void erase_box(int x, int y, int w, int h)
{
    int i, x1, y1;
    if (x < 0) { w += x; x = 0; }
    if (y < HUD_H) { h -= HUD_H - y; y = HUD_H; }
    if (x + w > 128) w = 128 - x;
    if (y + h > 192) h = 192 - y;
    if (w <= 0 || h <= 0)
        return;
    x1 = x + w;
    y1 = y + h;
    if (y < GROUND_Y) {                     /* ceu */
        int hy = y1 < GROUND_Y ? y1 : GROUND_Y;
        rect_fast(x, y, w, hy - y, COL_CYAN);
        for (i = x; hy > 128 && i < x1; i++) {  /* montanhas */
            int top = mtn_top_tab[i];
            int my = top > y ? top : y;
            if (my < hy)
                rect_fast(i, my, 1, hy - my, COL_MAGENTA);
            if (top >= y && top + 2 < hy)   /* neve no pico */
                rect_fast(i, top, 1, 2, COL_BUFF);
        }
        for (i = 0; y < 90 && i < 16; i++)
            if (speck_x[i] >= x && speck_x[i] < x1 &&
                speck_y[i] >= y && speck_y[i] < hy)
                plot(speck_x[i], speck_y[i], COL_BUFF);
    }
    if (y1 > GROUND_Y) {                    /* neve */
        int gy = y > GROUND_Y ? y : GROUND_Y;
        rect_fast(x, gy, w, y1 - gy, COL_BUFF);
        if (gy == GROUND_Y)
            rect_fast(x, GROUND_Y, w, 1, COL_CYAN);
        for (i = 0; i < 10; i++) {
            int dx = drift[i][0], dy = drift[i][1], dw = drift[i][2];
            if (dy >= gy && dy < y1 && dx < x1 && dx + dw > x) {
                int sx = dx > x ? dx : x;
                int ex = dx + dw < x1 ? dx + dw : x1;
                if (ex > sx)
                    rect_fast(sx, dy, ex - sx, 1, COL_CYAN);
            }
        }
    }
    if (x1 > GEN_X - 6 && x < 128 && y1 > 136 && y < GROUND_Y + 2)
        draw_generator();
}

static void draw_scene(void)
{
    erase_box(0, HUD_H, 128, 192 - HUD_H);
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static int hud_score, hud_lives, hud_wave, hud_time, hud_dmg, hud_sh;

static void hud_val(int x, int y, int w, unsigned int v, int digits)
{
    rect_fast(x, y, w, 5, COL_MAGENTA);
    draw_num(x, y, v, digits, COL_ORANGE);
}

static void draw_hud(int force)
{
    int i, tsec;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_MAGENTA);
        rect_fast(0, HUD_H - 1, 128, 1, COL_BUFF);
        draw_text(2, 2, "PONTOS", COL_BUFF, 1);
        draw_text(58, 2, "ONDA", COL_BUFF, 1);
        draw_text(92, 2, "VIDAS", COL_BUFF, 1);
        draw_text(2, 8, "TEMPO", COL_BUFF, 1);
        draw_text(40, 8, "DANO", COL_BUFF, 1);
        draw_text(78, 8, "ESCUDO", COL_BUFF, 1);
        hud_score = hud_lives = hud_wave = hud_time = -1;
        hud_dmg = hud_sh = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        hud_val(28, 2, 24, score, 6);
        mirror_score();
    }
    if (wave != hud_wave) {
        hud_wave = wave;
        hud_val(76, 2, 12, (unsigned int)wave, 2);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(114, 2, 14, 5, COL_MAGENTA);
        for (i = 0; i < lives && i < 3; i++) {
            rect_fast(115 + i * 5, 3, 3, 2, COL_ORANGE);
            rect_fast(116 + i * 5, 2, 1, 1, COL_BUFF);
        }
    }
    tsec = transport_timer / 30;
    if (tsec != hud_time) {
        hud_time = tsec;
        hud_val(24, 8, 12, (unsigned int)(tsec < 0 ? 0 : tsec), 2);
    }
    if (damage != hud_dmg) {
        hud_dmg = damage;
        rect_fast(58, 8, 16, 5, COL_MAGENTA);
        for (i = 0; i < 4; i++)
            rect_fast(58 + i * 4, 8, 3, 5,
                      i < damage ? COL_ORANGE : COL_CYAN);
    }
    if (shield != hud_sh) {
        hud_sh = shield;
        rect_fast(104, 8, 20, 5, COL_MAGENTA);
        for (i = 0; i < 3; i++)
            rect_fast(104 + i * 7, 8, 5, 5,
                      i < shield ? COL_CYAN : COL_ORANGE);
    }
}

/* ---------------- desenho das entidades (formas originais) ------- */
/* pernas do caminhante: deslocamento do pe por fase da marcha */
static const signed char leg_swing[6] = { -3, -1, 2, 3, 2, -1 };

static void draw_walker(struct walker *wk)
{
    int x = wk->x;
    int sink = wk->dying ? (24 - wk->dying) / 3 : 0;
    int by = BODY_Y + sink;
    int i, phase;
    /* pernas: coxa, canela e pe, pares em fases opostas */
    for (i = 0; i < 4; i++) {
        int hipx = x + 3 + i * 8;
        int sw = wk->dying ? 0 :
            leg_swing[((frame_no >> 3) + (i & 1) * 3 + i / 2) % 6];
        int kneex = hipx + sw / 2;
        int footx = hipx + sw;
        int lift = (!wk->dying && sw == 2 && ((frame_no >> 3) & 1))
            ? 2 : 0;
        rect_fast(hipx, by + BODY_H, 4, 22 - sink, COL_BUFF);
        rect_fast(hipx, by + BODY_H, 1, 22 - sink, COL_MAGENTA);
        {
            int shin_y = by + BODY_H + 22 - sink;
            int shin_h = GROUND_Y - shin_y - 3 - lift;
            rect_fast(kneex, shin_y, 3, shin_h, COL_BUFF);
            rect_fast(kneex, shin_y, 1, shin_h, COL_MAGENTA);
        }
        rect_fast(footx - 1, GROUND_Y - 3 - lift, 7, 3, COL_MAGENTA);
    }
    /* corpo: blindagem buff, contorno e paineis magenta */
    rect_fast(x, by, BODY_W, BODY_H, COL_MAGENTA);
    rect_fast(x + 1, by + 1, BODY_W - 2, BODY_H - 2, COL_BUFF);
    rect_fast(x + 1, by + 4, BODY_W - 2, 1, COL_MAGENTA);
    rect_fast(x + 8, by + 1, 1, BODY_H - 2, COL_MAGENTA);
    rect_fast(x + 20, by + 1, 1, BODY_H - 2, COL_MAGENTA);
    if (wk->hit_flash)
        rect_fast(x + 2, by + 2, BODY_W - 4, 2, COL_ORANGE);
    /* ponto fraco piscante: um tiro derruba */
    if (!wk->dying)
        rect_fast(x + wk->weak_off, by + 5, 5, 5,
                  (frame_no & 8) ? COL_ORANGE : COL_MAGENTA);
    /* pescoco e cabeca a frente (marcha para a direita) */
    rect_fast(x + BODY_W, by + 5, 4, 5, COL_MAGENTA);
    rect_fast(x + BODY_W + 3, by + 3, 11, 11, COL_MAGENTA);
    rect_fast(x + BODY_W + 4, by + 4, 9, 9, COL_BUFF);
    plot(x + BODY_W + 11, by + 6, COL_ORANGE);      /* olho */
    rect_fast(x + BODY_W + 11, by + 9, 2, 2, COL_MAGENTA);
    rect_fast(x + BODY_W + 13, by + 11, 5, 2, COL_MAGENTA); /* canhoes */
    phase = wk->hp / 3;
    if (phase < 0) phase = 0;
    if (phase > 6) phase = 6;
    for (i = 0; i < phase; i++)                     /* integridade */
        plot(x + 2 + i * 2, by - 2, COL_MAGENTA);
    wk->px = x - 2;
    wk->py = by - 3;
    wk->pw = BODY_W + 21;
    wk->ph = GROUND_Y - by + 3;
    wk->drawn = 1;
}

static void srect(int dx, int dy, int w, int h, unsigned char c)
{
    int x = ship_dir > 0 ? ship_x + dx : ship_x - dx - w + 1;
    rect_fast(x, ship_y + dy, w, h, c);
}

static void draw_ship(void)
{
    /* snowspeeder de perfil: fuselagem laranja, cupula buff */
    srect(-9, -1, 17, 4, COL_ORANGE);
    srect(6, 0, 4, 2, COL_ORANGE);          /* nariz */
    srect(-2, -4, 7, 3, COL_BUFF);          /* cupula */
    srect(-9, -5, 3, 4, COL_MAGENTA);       /* leme */
    srect(-4, 3, 9, 2, COL_MAGENTA);        /* asa inferior */
    srect(9, 1, 5, 1, COL_MAGENTA);         /* canhao */
    if (damage >= 2 && (frame_no & 4))      /* fumaca do dano */
        srect(-13, -6, 4, 3, COL_MAGENTA);
    if (!landed && (frame_no & 2))          /* escape */
        srect(-12, 0, 3, 2, COL_BUFF);
    if (landed)                             /* patins na neve */
        srect(-7, 5, 14, 1, COL_MAGENTA);
    ship_px = ship_x;
    ship_py = ship_y;
    ship_drawn = 1;
}

static void erase_entities(void)
{
    int i;
    if (ship_drawn) {
        erase_box(ship_px - 15, ship_py - 8, 31, 16);
        ship_drawn = 0;
    }
    for (i = 0; i < NWALK; i++)
        if (walkers[i].drawn) {
            erase_box(walkers[i].px, walkers[i].py,
                      walkers[i].pw, walkers[i].ph);
            walkers[i].drawn = 0;
        }
    for (i = 0; i < NSHOT; i++)
        if (shots[i].drawn) {
            erase_box(shots[i].px - 1, shots[i].py - 1, 9, 4);
            shots[i].drawn = 0;
        }
    for (i = 0; i < NBOLT; i++)
        if (bolts[i].drawn) {
            erase_box(bolts[i].px - 1, bolts[i].py - 1, 7, 4);
            bolts[i].drawn = 0;
        }
    if (expl_drawn) {
        erase_box(expl_px, expl_py, expl_pw, expl_pw);
        expl_drawn = 0;
    }
}

static void draw_entities(void)
{
    int i;
    for (i = 0; i < NWALK; i++)
        if (walkers[i].on)
            draw_walker(&walkers[i]);
    if (expl_on) {
        int r = 3 + expl_t / 2;
        rect_fast(expl_x - r, expl_y - r / 2, r * 2, r, COL_ORANGE);
        rect_fast(expl_x - r / 2, expl_y - r / 4, r, r / 2, COL_BUFF);
        expl_px = expl_x - r - 1;
        expl_py = expl_y - r / 2 - 1;
        expl_pw = r * 2 + 2;
        expl_drawn = 1;
    }
    for (i = 0; i < NBOLT; i++)
        if (bolts[i].on) {
            rect_fast(bolts[i].x, bolts[i].y, 5, 2, COL_MAGENTA);
            plot(bolts[i].x + 2, bolts[i].y, COL_ORANGE);
            bolts[i].px = bolts[i].x;
            bolts[i].py = bolts[i].y;
            bolts[i].drawn = 1;
        }
    for (i = 0; i < NSHOT; i++)
        if (shots[i].on) {
            rect_fast(shots[i].x, shots[i].y, 7, 2, COL_ORANGE);
            plot(shots[i].dx > 0 ? shots[i].x + 7 : shots[i].x - 1,
                 shots[i].y, COL_BUFF);
            shots[i].px = shots[i].x;
            shots[i].py = shots[i].y;
            shots[i].drawn = 1;
        }
    if (invuln == 0 || (frame_no & 4))
        draw_ship();
}

static void start_explosion(int x, int y)
{
    expl_on = 1;
    expl_x = x;
    expl_y = y;
    expl_t = 0;
}

static void add_score(unsigned int pts)
{
    score += pts;
    if (score >= next_extra) {
        next_extra += 10000U;
        if (lives < 5) {
            lives++;
            sfx_start(7);
        }
    }
}

static void clear_entities(void)
{
    memset(walkers, 0, sizeof(walkers));
    memset(shots, 0, sizeof(shots));
    memset(bolts, 0, sizeof(bolts));
    expl_on = 0;
    walker_count = 0;
    walker0_x = -100;
    walker0_hp = 0;
}

static void setup_wave(void)
{
    clear_entities();
    shield = 3;
    damage = 0;                 /* reparo completo entre ondas */
    landed = 0;
    ship_x = 24;
    ship_y = 60;
    ship_dir = 1;
    invuln = 60;
    walkers_left = 2 + wave;    /* onda 1: 3 caminhantes */
    spawn_timer = 30;
    transport_timer = 75 * 30;  /* 75 s ate os transportes escaparem */
    fire_cooldown = 0;
    repair_timer = 0;
    wave_end_timer = 0;
    banner = 55;
    banner_kind = 0;
    banner_drawn = 0;
    draw_scene();
    draw_hud(1);
}

static void spawn_walker(void)
{
    int i;
    for (i = 0; i < NWALK; i++)
        if (!walkers[i].on) {
            struct walker *wk = &walkers[i];
            memset(wk, 0, sizeof(*wk));
            wk->on = 1;
            wk->x = -46;
            wk->hp = 14 + wave * 2;
            wk->weak_off = (unsigned char)(4 + rnd(20));
            wk->fire_timer = 90 + rnd(60);
            walkers_left--;
            return;
        }
}

static void kill_walker(struct walker *wk, int weak)
{
    wk->dying = 24;
    kills++;
    if (weak) {
        weak_kills++;
        add_score(500);
        sfx_start(3);
    } else {
        add_score(300);
        sfx_start(2);
    }
    start_explosion(wk->x + 18, BODY_Y + 8);
}

/* devolve 1 se o speeder caiu, 2 se a base caiu */
static int update_step(int input)
{
    int i, j;
    struct walker *wk;
    struct shot *sh;

    if (wave_end_timer > 0) {
        if (--wave_end_timer == 0) {
            wave++;
            setup_wave();
        }
        return 0;
    }
    if (shield <= 0) {
        over_reason = 1;
        return 2;
    }
    if (damage >= 4)
        return 1;

    /* relogio dos transportes */
    if (--transport_timer <= 0) {
        add_score(1000);        /* transportes escaparam */
        sfx_start(6);
        banner = 70;
        banner_kind = 1;
        banner_drawn = 0;
        wave_end_timer = 80;
        clear_entities();
        draw_scene();
        draw_hud(1);
        return 0;
    }

    /* surgimento dos caminhantes */
    if (walkers_left > 0) {
        if (spawn_timer > 0)
            spawn_timer--;
        else if (walker_count < NWALK) {
            spawn_walker();
            spawn_timer = 430 - wave * 25;
            if (spawn_timer < 220)
                spawn_timer = 220;
        }
    }

    /* speeder: voo livre, pouso na neve e reparo */
    if (landed) {
        if (input & MOVE_UP) {
            landed = 0;
            ship_y -= 3;
            sfx_start(10);
        } else if (damage > 0) {
            if (++repair_timer >= 45) {     /* 1 nivel a cada 1,5 s */
                repair_timer = 0;
                damage--;
                repairs_done++;
                sfx_start(damage == 0 ? 5 : 10);
            }
        }
    } else {
        int hspd = damage >= 3 ? 1 : 2;
        int vspd = damage >= 2 ? 1 : 2;
        if (input & MOVE_LEFT)  { ship_x -= hspd; ship_dir = -1; }
        if (input & MOVE_RIGHT) { ship_x += hspd; ship_dir = 1; }
        if (input & MOVE_UP)    ship_y -= vspd;
        if (input & MOVE_DOWN)  ship_y += vspd;
        if (ship_x < 12) ship_x = 12;
        if (ship_x > 116) ship_x = 116;
        if (ship_y < HUD_H + 8) ship_y = HUD_H + 8;
        if (ship_y >= GROUND_Y - 6) {       /* tocou a neve: pousou */
            ship_y = GROUND_Y - 6;
            landed = 1;
            repair_timer = 0;
            sfx_start(10);
        }
    }
    if (fire_cooldown > 0)
        fire_cooldown--;
    if (!landed && (input & MOVE_FIRE) && fire_cooldown == 0)
        for (sh = shots, i = NSHOT; i > 0; i--, sh++)
            if (!sh->on) {
                sh->on = 1;
                sh->x = ship_dir > 0 ? ship_x + 13 : ship_x - 19;
                sh->y = ship_y + 1;
                sh->dx = (signed char)(ship_dir * 5);
                sh->dy = 0;
                shots_fired++;
                fire_cooldown = damage >= 3 ? 20 :
                                damage >= 1 ? 14 : 8;
                sfx_start(1);
                break;
            }

    /* caminhantes marcham para o gerador e atiram */
    walker_count = 0;
    walker0_x = -100;
    walker0_hp = 0;
    for (wk = walkers, i = NWALK; i > 0; i--, wk++) {
        int head_x;
        if (!wk->on)
            continue;
        walker_count++;
        if (wk->hit_flash)
            wk->hit_flash--;
        if (wk->dying) {
            if (--wk->dying == 0) {
                wk->on = 0;
                walker_count--;
            }
            continue;
        }
        head_x = wk->x + BODY_W + 18;
        if (!wk->at_gate) {
            int period = 9 - wave;          /* passos por pixel */
            if (period < 4) period = 4;
            if (++wk->step_acc >= period) {
                wk->step_acc = 0;
                wk->x++;
            }
            if (head_x >= GEN_X - 2)
                wk->at_gate = 1;            /* chegou: atira no gerador */
        }
        if (walker0_x == -100) {
            walker0_x = wk->x;
            walker0_hp = wk->hp;
            walker0_weak_x = wk->x + wk->weak_off;
            walker0_weak_y = BODY_Y + 5;
        }
        if (--wk->fire_timer <= 0) {
            int interval = 95 - wave * 6;
            if (interval < 50) interval = 50;
            wk->fire_timer = interval + rnd(50);
            if (wk->at_gate) {
                shield--;
                start_explosion(GEN_X + 6, 152);
                sfx_start(9);
                draw_generator();
                if (shield <= 0) {
                    over_reason = 1;
                    return 2;
                }
            } else if (wk->x > -20) {
                for (sh = bolts, j = NBOLT; j > 0; j--, sh++)
                    if (!sh->on) {
                        int dy = ship_y - (BODY_Y + 12);
                        sh->on = 1;
                        sh->x = head_x;
                        sh->y = BODY_Y + 12;
                        sh->dx = ship_x < head_x ? -3 : 3;
                        sh->dy = (signed char)(dy / 18);
                        if (sh->dy > 2) sh->dy = 2;
                        if (sh->dy < -2) sh->dy = -2;
                        break;
                    }
            }
        }
        /* colisao speeder x caminhante */
        if (!landed && invuln == 0 &&
            ship_x + 8 > wk->x && ship_x - 8 < head_x &&
            ship_y + 4 > BODY_Y && ship_y - 5 < BODY_Y + BODY_H + 4) {
            damage++;
            hits_taken++;
            invuln = 50;
            ship_x = wk->x - 14;
            if (ship_x < 12) ship_x = 12;
            sfx_start(4);
            if (damage >= 4)
                return 1;
        }
    }

    /* tiros do jogador */
    for (sh = shots, i = NSHOT; i > 0; i--, sh++) {
        if (!sh->on)
            continue;
        sh->x += sh->dx;
        if (sh->x < -8 || sh->x > 130) {
            sh->on = 0;
            continue;
        }
        for (wk = walkers, j = NWALK; j > 0; j--, wk++) {
            int tip = sh->dx > 0 ? sh->x + 7 : sh->x;
            int weak_band = sh->y >= BODY_Y + 5 &&
                            sh->y < BODY_Y + 10;
            if (!wk->on || wk->dying)
                continue;
            if (weak_band &&
                tip >= wk->x + wk->weak_off &&
                tip < wk->x + wk->weak_off + 5) {
                sh->on = 0;
                kill_walker(wk, 1);         /* ponto fraco: 1 tiro */
                break;
            }
            if (!weak_band &&
                sh->y >= BODY_Y + 3 && sh->y < BODY_Y + 14 &&
                tip >= wk->x + BODY_W + 3 &&
                tip < wk->x + BODY_W + 14) {
                sh->on = 0;
                wk->hp -= 2;                /* cabeca: dano dobrado */
                wk->hit_flash = 4;
                add_score(25);
                sfx_start(8);
                if (wk->hp <= 0)
                    kill_walker(wk, 0);
                break;
            }
            if (!weak_band &&
                sh->y >= BODY_Y && sh->y < BODY_Y + BODY_H &&
                tip >= wk->x && tip < wk->x + BODY_W) {
                sh->on = 0;
                wk->hp -= 1;                /* corpo */
                wk->hit_flash = 4;
                add_score(10);
                sfx_start(8);
                if (wk->hp <= 0)
                    kill_walker(wk, 0);
                break;
            }
            if (sh->y >= BODY_Y + BODY_H && sh->y < GROUND_Y &&
                tip >= wk->x && tip < wk->x + BODY_W) {
                sh->on = 0;                 /* pernas blindadas */
                sfx_start(8);
                break;
            }
        }
    }

    /* tiros dos caminhantes */
    for (sh = bolts, i = NBOLT; i > 0; i--, sh++) {
        if (!sh->on)
            continue;
        sh->x += sh->dx;
        sh->y += sh->dy;
        if (sh->x < -6 || sh->x > 130 || sh->y < HUD_H ||
            sh->y >= GROUND_Y) {
            sh->on = 0;
            continue;
        }
        if (invuln == 0 &&
            sh->x + 5 > ship_x - 9 && sh->x < ship_x + 10 &&
            sh->y + 2 > ship_y - 5 && sh->y < ship_y + 5) {
            sh->on = 0;
            hits_taken++;
            if (landed) {
                damage = 4;     /* atingido pousado: destruido */
                return 1;
            }
            damage++;
            invuln = 50;
            start_explosion(ship_x, ship_y);
            sfx_start(4);
            if (damage >= 4)
                return 1;
        }
    }

    if (expl_on && ++expl_t > 16)
        expl_on = 0;
    if (invuln > 0)
        invuln--;

    /* onda limpa: todos cairam antes do relogio */
    if (walkers_left == 0 && walker_count == 0) {
        add_score((unsigned int)(transport_timer / 30) * 10U);
        sfx_start(6);
        banner = 70;
        banner_kind = 2;
        banner_drawn = 0;
        wave_end_timer = 80;
    }
    return 0;
}

static void draw_banner(void)
{
    if (banner_kind == 0) {
        draw_text_c(44, "ONDA", COL_MAGENTA, 2);
        draw_text_c(42, "ONDA", COL_ORANGE, 2);
        draw_num(60, 56, (unsigned int)wave, 2, COL_MAGENTA);
    } else if (banner_kind == 1) {
        draw_text_c(46, "TRANSPORTES", COL_MAGENTA, 1);
        draw_text_c(54, "ESCAPARAM!", COL_ORANGE, 1);
    } else {
        draw_text_c(46, "CAMINHANTES", COL_MAGENTA, 1);
        draw_text_c(54, "DESTRUIDOS!", COL_ORANGE, 1);
    }
}

static void death_animation(void)
{
    int i;
    start_explosion(ship_x, ship_y);
    sfx_start(4);
    for (i = 0; i < 42; i++) {
        erase_entities();
        if (expl_on) {
            expl_t++;
            if (expl_t > 22)
                expl_on = 0;
        }
        draw_entities();
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static void play_game(void)
{
    unsigned int last_ticks = ticks;

    score = 0;
    lives = 3;
    wave = 1;
    kills = weak_kills = shots_fired = 0;
    hits_taken = repairs_done = 0;
    over_reason = 0;
    next_extra = 10000U;
    rng ^= ticks | 1U;
    setup_wave();

    while (lives > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        erase_entities();
        for (step = 0; step < dt && !result; step++)
            result = update_step(input);
        if (result == 2) {                  /* base perdida */
            draw_entities();
            draw_hud(0);
            death_animation();
            return;
        }
        if (result == 1) {                  /* speeder derrubado */
            lives--;
            draw_hud(0);
            death_animation();
            if (lives <= 0)
                return;
            damage = 0;
            landed = 0;
            ship_x = 24;
            ship_y = 60;
            ship_dir = 1;
            invuln = 90;
            memset(bolts, 0, sizeof(bolts));
            memset(shots, 0, sizeof(shots));
            draw_scene();
            draw_hud(1);
            last_ticks = ticks;
            continue;
        }
        draw_entities();
        if (banner > 0) {
            if (!banner_drawn) {
                draw_banner();
                banner_drawn = 1;
            }
            banner -= dt;
            if (banner <= 0) {
                banner_drawn = 0;
                erase_entities();
                draw_scene();
                draw_hud(1);
                draw_entities();
            }
        }
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void shadow_text(int y, const char *txt, int scale)
{
    draw_text_c(y + 2, txt, COL_MAGENTA, scale);
    draw_text_c(y, txt, COL_ORANGE, scale);
}

static void draw_title(void)
{
    struct walker demo;
    score = 0; lives = 3; wave = 1; damage = 0; shield = 3;
    transport_timer = 75 * 30;
    draw_scene();
    draw_hud(1);
    shadow_text(24, "O IMPERIO", 2);
    shadow_text(40, "CONTRA-ATACA", 2);
    memset(&demo, 0, sizeof(demo));
    demo.on = 1;
    demo.x = 34;
    demo.hp = 16;
    demo.weak_off = 12;
    draw_walker(&demo);
    ship_x = 24; ship_y = 58; ship_dir = 1; landed = 0;
    draw_ship();
    rect_fast(0, 66, 128, 36, COL_CYAN);
    draw_text_c(68, "DERRUBE OS CAMINHANTES", COL_MAGENTA, 1);
    draw_text_c(76, "PONTO PISCANTE: 1 TIRO", COL_ORANGE, 1);
    draw_text_c(84, "POUSE NA NEVE P REPARAR", COL_MAGENTA, 1);
    draw_text_c(92, "Q A O P VOA  M ATIRA", COL_MAGENTA, 1);
    if (hi_score > 0) {
        draw_text(30, 158, "RECORDE", COL_MAGENTA, 1);
        draw_num(62, 158, hi_score, 6, COL_ORANGE);
    }
    draw_text_c(186, "MARCELO COELHO SILVA", COL_MAGENTA, 1);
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
        if ((frame_no & 15) == 0) {
            erase_box(8, 172, 112, 8);
            if ((frame_no >> 4) & 1)
                draw_text_c(173, "M TECLADO - FOGO JOYSTICK",
                            COL_MAGENTA, 1);
        }
    }
}

static void over_row(int y, const char *label, unsigned int v,
                     int digits)
{
    draw_text(26, y, label, COL_BUFF, 1);
    draw_num(62, y, v, digits, COL_ORANGE);
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 52, 100, 84, COL_MAGENTA);
    rect_fast(16, 54, 96, 80, COL_CYAN);
    shadow_text(60, "FIM DE JOGO", 2);
    draw_text_c(76, over_reason ? "BASE PERDIDA" : "SEM SPEEDERS",
                COL_MAGENTA, 1);
    over_row(88, "PONTOS", score, 6);
    over_row(98, "ONDA", (unsigned int)wave, 2);
    over_row(108, "RECORDE", hi_score, 6);
    if (score >= hi_score && score > 0)
        draw_text_c(118, "NOVO RECORDE!", COL_ORANGE, 1);
    draw_text_c(128, "FOGO VOLTA", COL_MAGENTA, 1);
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
    rng = 0xACE1U;
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, 0x9A);           /* MC6847 CG6, CSS=1 */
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

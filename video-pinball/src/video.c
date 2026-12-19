/*
 * VIDEO PINBALL MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do pinball de mesa unica do
 * Atari 2600: lancador com forca regulavel, tres bumpers, alvo
 * giratorio (spinner) na orbita esquerda, cinco alvos que acendem
 * as letras A-T-A-R-I, slingshots, canaletas de entrada e saida
 * (inlanes/outlanes), especial que da bola extra, multiplicador
 * de bonus, empurrao (nudge) com TILT e bonus pago ao drenar.
 * Nenhum codigo, grafico ou som do cartucho original foi copiado;
 * mesa, regras numericas, desenhos e sons sao originais, feitos
 * para o hardware do MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Conjunto MC 1000 Software (conversoes dos 100 principais jogos
 * do Atari 2600, pedido de 2026-12-18). Diferente do Midnight
 * Magic do mesmo conjunto (dois andares, mini-flippers, cova e
 * multiball): aqui a mesa e unica e aberta, com uma bola por vez,
 * spinner, banco de letras e especial nas canaletas.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Beamrider/Midnight Magic MC-1000, provados no MAME4droid do
 * Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6 porque a mesa e vertical (a altura, igual nos dois
 *    modos, e a dimensao que manda) e a leitura do jogo e por
 *    cor: fundo azul, paredes amarelas, bumpers e flippers
 *    vermelhos, bola, letras acesas e especial verdes. O RG6
 *    daria paredes mais finas, mas tudo branco sobre preto:
 *    letra acesa/apagada, especial e spinner se leriam so pela
 *    forma, justamente o retorno central do pinball.
 *  - Desenho incremental: mesa desenhada uma vez; bola com
 *    save-under de 7x7, flippers redesenhados so no lado que
 *    mudou, lampadas/spinner so quando mudam, HUD so quando muda.
 *  - Fisica propria em ponto fixo 1/16 px, 2 subpassos por
 *    quadro: gravidade, colisao circulo-segmento com reflexao e
 *    restituicao por tipo de parede, bumpers/alvos circulares,
 *    flippers como segmentos moveis que impartem velocidade
 *    conforme o ponto de contato.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q e o baixo, sem funcao; empurrao no cima);
 *    M/espaco = teclado (O/P flippers, M/espaco lancador,
 *    Q empurrao/nudge).
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: esquerda/direita = flippers; segurar fogo carrega o
 * lancador, soltar lanca; cima/Q = empurrao (3 avisos = TILT,
 * flippers mortos e bonus perdido).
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

#define HUD_H       14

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
    {'P', {6,5,6,4,4}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}}, {':', {0,2,0,2,0}},
    {'B', {6,5,6,5,6}}, {'J', {1,1,1,5,2}}, {'K', {5,5,6,5,5}},
    {'V', {5,5,5,5,2}}, {'X', {5,5,2,5,5}}, {'+', {0,2,7,2,0}}, {'.', {0,0,0,0,2}},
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
    if (y1 & 0x08) input |= MOVE_LEFT;    /* joystick esq ou Y */
    if (y1 & 0x10) input |= MOVE_RIGHT;   /* joystick dir ou 1 */
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou 9 */
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;   /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;  /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||
                     (scan_line(0xEF) & 0x08);        /* M/espaco */
    if (input_fire_joy || input_fire_key) input |= MOVE_FIRE;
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
 * 1 tiro 2 explosao 3 torpedo 4 morte 5 setor 6 capitania
 * 7 vida extra 8 impacto sem dano */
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
    static const unsigned char dur[9] =
        {0, 7, 20, 26, 44, 54, 60, 48, 6};
    sfx_kind = kind;
    sfx_frames = dur[kind];
}


static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        sound_off();
        return;
    }
    ay_tone(0, 160 + sfx_kind * 85 - sfx_frames * 5,
            11);
    if (sfx_kind == 2 || sfx_kind == 4 || sfx_kind == 6)
        ay_noise(8, 12);
}


/* ---------------- estado exposto (smoke test le pelo .map) ------- */
/* posicoes/velocidades da bola em ponto fixo 1/16 px */
int ball_x[2], ball_y[2], ball_vx[2], ball_vy[2];
unsigned char ball_on[2];
unsigned int score;
unsigned int hi_score;
int ball_no;                /* bola atual, 1.. */
int balls_left;             /* bolas depois da atual */
int phase;                  /* 0 lancador, 1 jogo, 2 bonus */
int multiplier;             /* 1..5 */
int bonus_pool;
int logo_mask;              /* letras A-T-A-R-I acesas, bits 0..4 */
int special_lit;            /* especial aceso nas canaletas */
int spinner_value;          /* pontos por giro do spinner */
int spinner_spin;          /* giros restantes do spinner */
int bumper_hits, logo_hits, launches, drains, spinner_hits;
int extra_balls, tilt, nudges, flipper_hits, inlane_hits;
int specials;
int flip_l, flip_r;         /* estado 0..3 dos flippers */
int launch_power;           /* 0..100 no lancador */

static unsigned int rng;
static int frame_no;
static int max_balls;
static unsigned int next_extra;
static int charge;                  /* carregando o lancador */
static int bonus_timer, bonus_pay;
static int banner_timer;
static int banner_drawn;
static const char *banner_text;
static unsigned char sensor_cool[3]; /* spinner, inlane esq/dir */
static int spin_timer;
static unsigned char ball_cool[2];  /* anti-repeticao flipper */
static unsigned char ball_drawn[2];
static unsigned char ball_px[2], ball_py[2];
static unsigned char ball_save[2][21];
static int prev_flip_l, prev_flip_r;
static int nudge_warn;
static int lamps_dirty;

static int rnd(int n)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)(rng % (unsigned int)n);
}

static int iabs(int v) { return v < 0 ? -v : v; }

/* ---------------- geometria da mesa ----------------
 * Mesa unica x=8..102, canal do lancador x=102..118, HUD ate
 * y=13. Orbita esquerda com spinner entre x=8 e x=20; bumpers
 * no topo; banco de letras A-T-A-R-I no meio; slingshots,
 * canaletas de entrada/saida e flippers embaixo. */
#define SEG_WALL 0
#define SEG_GUIDE 1
#define SEG_SLING_L 2
#define SEG_SLING_R 3
struct seg { unsigned char x1, y1, x2, y2, kind; };
static const struct seg segs[] = {
    {8,52,10,32,0},{10,32,24,20,0},{24,20,42,16,0},
    {42,16,68,16,0},{68,16,90,20,0},{90,20,108,30,0},
    {108,30,118,48,0},                       /* arco */
    {8,52,8,150,0},                          /* parede esquerda */
    {118,48,118,178,0},                      /* parede do lancador */
    {102,178,118,178,1},                     /* fundo do lancador */
    {102,52,102,178,0},                      /* divisoria */
    {102,52,93,42,0},                        /* portao anti-retorno */
    {20,40,20,80,0},{20,80,30,92,1},         /* orbita do spinner */
    {20,122,20,146,0},{90,122,90,146,0},     /* divisores canaleta */
    {26,154,36,163,1},{84,154,74,163,1},     /* guias p/ flippers */
    {30,124,46,142,2},{80,124,64,142,3}      /* slingshots */
};
#define NSEG (sizeof(segs) / sizeof(segs[0]))

static const signed char bumper_x[3] = {38, 72, 55};
static const signed char bumper_y[3] = {50, 50, 74};
static const signed char logo_x[5] = {27, 41, 55, 69, 83};
static const signed char logo_y[5] = {102, 98, 96, 98, 102};
static const char logo_letters[6] = "ATARI";

/* pontas dos flippers por estado 0..3 (pivos fixos) */
static const unsigned char flip_tip[2][4][2] = {
    {{51,173},{52,168},{52,162},{51,157}},   /* esquerdo */
    {{59,173},{58,168},{58,162},{59,157}}    /* direito */
};
static const unsigned char flip_pivot[2][2] = {
    {36,165},{74,165}
};

/* ---------------- desenho basico ---------------- */
static void draw_line(int x0, int y0, int x1, int y1, unsigned char c);
#asm
_draw_line:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)
    ld (plot_c),a
    ld l,(ix+6)
    ld h,(ix+7)
    ld (dl_y1),hl
    ld l,(ix+8)
    ld h,(ix+9)
    ld (dl_x1),hl
    ld l,(ix+10)
    ld h,(ix+11)
    ld (dl_y0),hl
    ld l,(ix+12)
    ld h,(ix+13)
    ld (dl_x0),hl
    pop ix
    ; dx = abs(x1-x0), sx
    ld hl,(dl_x1)
    ld de,(dl_x0)
    or a
    sbc hl,de
    ld de,1
    bit 7,h
    jr z,dl_dxpos
    ld de,-1
    ld a,h
    cpl
    ld h,a
    ld a,l
    cpl
    ld l,a
    inc hl
dl_dxpos:
    ld (dl_dx),hl
    ld (dl_sx),de
    ; dy = -abs(y1-y0), sy
    ld hl,(dl_y1)
    ld de,(dl_y0)
    or a
    sbc hl,de
    ld de,1
    bit 7,h
    jr z,dl_dypos
    ld de,-1
    ld a,h
    cpl
    ld h,a
    ld a,l
    cpl
    ld l,a
    inc hl
dl_dypos:
    ld a,h
    cpl
    ld h,a
    ld a,l
    cpl
    ld l,a
    inc hl
    ld (dl_dy),hl
    ld (dl_sy),de
    ld hl,(dl_dx)
    ld de,(dl_dy)
    add hl,de
    ld (dl_err),hl
dl_loop:
    ld hl,(dl_x0)
    ld (plot_x),hl
    ld hl,(dl_y0)
    ld (plot_y),hl
    call plot_core
    ld hl,(dl_x0)
    ld de,(dl_x1)
    or a
    sbc hl,de
    jr nz,dl_step
    ld hl,(dl_y0)
    ld de,(dl_y1)
    or a
    sbc hl,de
    ret z
dl_step:
    ld hl,(dl_err)
    add hl,hl
    ld (dl_e2),hl
    ; if e2 >= dy: err += dy; x0 += sx
    ld de,(dl_dy)
    or a
    sbc hl,de
    bit 7,h
    jr nz,dl_nox
    ld hl,(dl_err)
    ld de,(dl_dy)
    add hl,de
    ld (dl_err),hl
    ld hl,(dl_x0)
    ld de,(dl_sx)
    add hl,de
    ld (dl_x0),hl
dl_nox:
    ; if e2 <= dx: err += dx; y0 += sy
    ld hl,(dl_dx)
    ld de,(dl_e2)
    or a
    sbc hl,de
    bit 7,h
    jr nz,dl_loop
    ld hl,(dl_err)
    ld de,(dl_dx)
    add hl,de
    ld (dl_err),hl
    ld hl,(dl_y0)
    ld de,(dl_sy)
    add hl,de
    ld (dl_y0),hl
    jr dl_loop
dl_x0: dw 0
dl_y0: dw 0
dl_x1: dw 0
dl_y1: dw 0
dl_dx: dw 0
dl_dy: dw 0
dl_sx: dw 0
dl_sy: dw 0
dl_err: dw 0
dl_e2: dw 0
#endasm

static void draw_disc(int cx, int cy, int r, int rin, unsigned char c)
{
    /* spans por linha com rect_fast (plot por pixel era lento) */
    int dy, rr = r * r, ri = rin * rin;
    for (dy = -r; dy <= r; dy++) {
        int w = r, wi;
        while (w * w + dy * dy > rr)
            w--;
        if (rin == 0) {
            rect_fast(cx - w, cy + dy, 2 * w + 1, 1, c);
        } else {
            wi = 0;
            while (wi * wi + dy * dy <= ri && wi <= w)
                wi++;
            if (wi > w) {
                rect_fast(cx - w, cy + dy, 2 * w + 1, 1, c);
            } else {
                rect_fast(cx - w, cy + dy, w - wi + 1, 1, c);
                rect_fast(cx + wi, cy + dy, w - wi + 1, 1, c);
            }
        }
    }
}



static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static int hud_phase;
static void draw_hud(int force)
{
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(2, 8, "BONUS", COL_GREEN, 1);
        draw_text(64, 8, "X", COL_GREEN, 1);
        draw_text(84, 8, "BOLA", COL_GREEN, 1);
    }
    if (force || (frame_no & 7) == 0) {
        rect_fast(28, 2, 26, 5, COL_BLUE);
        draw_num(28, 2, score, 6, COL_YELLOW);
        mirror_score();
        rect_fast(28, 8, 22, 5, COL_BLUE);
        draw_num(28, 8, (unsigned int)bonus_pool, 5, COL_YELLOW);
        rect_fast(68, 8, 5, 5, COL_BLUE);
        draw_num(68, 8, (unsigned int)multiplier, 1, COL_RED);
        rect_fast(104, 8, 13, 5, COL_BLUE);
        draw_num(104, 8, (unsigned int)ball_no, 1, COL_YELLOW);
        if (balls_left > 0)
            draw_text(109, 8, "+", COL_GREEN, 1);
    }
    if (force || phase == 0 || phase != hud_phase) {
        hud_phase = phase;
        rect_fast(84, 2, 42, 5, COL_BLUE);
        if (phase == 0)
            rect_fast(84, 2, launch_power / 3, 5, COL_RED);
        else if (tilt)
            draw_text(96, 2, "TILT", COL_RED, 1);
    }
}

/* spinner da orbita esquerda: barra que gira enquanto pontua */
static void draw_spinner(void)
{
    static const signed char sx[4] = {0, 4, 0, -4};
    static const signed char sy[4] = {-7, 0, 7, 0};
    int ph = spinner_spin > 0 ? (frame_no >> 1) & 3 : 0;
    rect_fast(10, 50, 9, 17, COL_BLUE);
    draw_line(14, 58, 14 + sx[ph], 58 + sy[ph],
              spinner_spin > 0 ? COL_GREEN : COL_YELLOW);
    draw_line(14, 58, 14 - sx[ph], 58 - sy[ph],
              spinner_spin > 0 ? COL_GREEN : COL_YELLOW);
    draw_disc(14, 58, 1, 0, COL_RED);
}

/* lampadas e pecas que mudam de estado */
static void draw_lamps(void)
{
    int i;
    for (i = 0; i < 5; i++) {
        int lit = (logo_mask & (1 << i)) != 0;
        char buf[2];
        buf[0] = logo_letters[i]; buf[1] = 0;
        rect_fast(logo_x[i] - 2, logo_y[i] - 13, 5, 6, COL_BLUE);
        draw_text(logo_x[i] - 1, logo_y[i] - 13, buf,
                  lit ? COL_GREEN : COL_YELLOW, 1);
        if (lit) {
            draw_disc(logo_x[i], logo_y[i], 4, 0, COL_BLUE);
            draw_disc(logo_x[i], logo_y[i], 4, 3, COL_GREEN);
        } else {
            draw_disc(logo_x[i], logo_y[i], 4, 0, COL_YELLOW);
            draw_disc(logo_x[i], logo_y[i], 2, 0, COL_RED);
        }
    }
    /* especial nas duas canaletas de saida */
    draw_disc(14, 158, 4, 3, special_lit ? COL_GREEN : COL_YELLOW);
    draw_disc(14, 158, 2, 0, special_lit ? COL_GREEN : COL_BLUE);
    draw_disc(96, 158, 4, 3, special_lit ? COL_GREEN : COL_YELLOW);
    draw_disc(96, 158, 2, 0, special_lit ? COL_GREEN : COL_BLUE);
    draw_spinner();
    lamps_dirty = 0;
}

static void draw_bumper(int i)
{
    draw_disc(bumper_x[i], bumper_y[i], 7, 0, COL_RED);
    draw_disc(bumper_x[i], bumper_y[i], 7, 6, COL_YELLOW);
    draw_disc(bumper_x[i], bumper_y[i], 3, 0, COL_YELLOW);
}

static void draw_static_lines(void)
{
    unsigned int i;
    for (i = 0; i < NSEG; i++)
        draw_line(segs[i].x1, segs[i].y1, segs[i].x2, segs[i].y2,
                  COL_YELLOW);
    /* triangulos dos slingshots */
    draw_line(30, 142, 46, 142, COL_YELLOW);
    draw_line(80, 142, 64, 142, COL_YELLOW);
    draw_text(24, 30, "SPIN", COL_YELLOW, 1);
    draw_line(106, 176, 114, 172, COL_RED);   /* mola */
}

static void draw_table(void)
{
    int i;
    rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_BLUE);
    draw_static_lines();
    for (i = 0; i < 3; i++)
        draw_bumper(i);
    draw_lamps();
    draw_hud(1);
}

/* flippers: linha grossa de 3 px */
static void draw_flipper(int idx, int state, unsigned char c)
{
    int px = flip_pivot[idx][0], py = flip_pivot[idx][1];
    int tx = flip_tip[idx][state][0], ty = flip_tip[idx][state][1];
    draw_line(px, py - 1, tx, ty - 1, c);
    draw_line(px, py, tx, ty, c);
    draw_line(px, py + 1, tx, ty + 1, c);
    draw_disc(px, py, 2, 0, c == COL_BLUE ? COL_BLUE : COL_YELLOW);
}

static void erase_flipper_side(int side)
{
    int st = side ? prev_flip_r : prev_flip_l;
    draw_flipper(side, st, COL_BLUE);
    /* repoe a guia vizinha do lado */
    if (side == 0)
        draw_line(26, 154, 36, 163, COL_YELLOW);
    else
        draw_line(84, 154, 74, 163, COL_YELLOW);
}

static void draw_flippers(void)
{
    draw_flipper(0, flip_l, COL_RED);
    draw_flipper(1, flip_r, COL_RED);
    prev_flip_l = flip_l;
    prev_flip_r = flip_r;
}

static void draw_flipper_side(int side)
{
    int st = side ? flip_r : flip_l;
    draw_flipper(side, st, COL_RED);
    if (side) prev_flip_r = flip_r;
    else prev_flip_l = flip_l;
}

/* bola 7x7 com save-under por bytes da VRAM (3 bytes x 7 linhas);
 * bola verde (cor 0) = limpar os bits do padrao */
static const unsigned char ball_rows[7] = {0x38, 0x7C, 0xFE, 0xFE,
                                           0xFE, 0x7C, 0x38};
static void ball_bytes(int b, int save)
{
    int dy;
    unsigned char *sv = ball_save[b];
    unsigned char *p = (unsigned char *)0x8000 +
                       ball_py[b] * 32 + (ball_px[b] >> 2);
    for (dy = 0; dy < 7; dy++, p += 32) {
        if (save) {
            *sv++ = p[0]; *sv++ = p[1]; *sv++ = p[2];
        } else {
            p[0] = *sv++; p[1] = *sv++; p[2] = *sv++;
        }
    }
}

static void erase_ball(int b)
{
    if (!ball_drawn[b])
        return;
    ball_bytes(b, 0);
    ball_drawn[b] = 0;
}

static void draw_ball(int b)
{
    int cx = ball_x[b] >> 4, cy = ball_y[b] >> 4;
    int dy, dx, o;
    unsigned char *p;
    ball_px[b] = (unsigned char)(cx - 3);
    ball_py[b] = (unsigned char)(cy - 3);
    ball_bytes(b, 1);
    o = ball_px[b] & 3;
    p = (unsigned char *)0x8000 + ball_py[b] * 32 + (ball_px[b] >> 2);
    for (dy = 0; dy < 7; dy++, p += 32) {
        unsigned int m = 0;
        for (dx = 0; dx < 7; dx++)
            if (ball_rows[dy] & (0x80 >> dx))
                m |= 3U << (14 - 2 * dx);
        p[0] &= (unsigned char)~(m >> (8 + 2 * o));
        p[1] &= (unsigned char)~(m >> (2 * o));
        if (o)
            p[2] &= (unsigned char)~((m & ((1 << (2 * o)) - 1)) <<
                                      (8 - 2 * o));
    }
    plot(cx - 1, cy - 1, COL_YELLOW);
    plot(cx, cy - 1, COL_YELLOW);
    ball_drawn[b] = 1;
}

/* ---------------- pontuacao / avisos ---------------- */
static void show_banner(const char *txt, int frames)
{
    banner_text = txt;
    banner_timer = frames;
    banner_drawn = 0;
}

static void add_score(unsigned int pts)
{
    score += pts;
    if (score >= next_extra) {
        next_extra += 30000U;
        max_balls++;
        extra_balls++;
        balls_left = max_balls - ball_no;
        show_banner("BOLA EXTRA!", 90);
        sfx_start(7);
    }
}

/* normal aproximada (escala 16) a partir de dx,dy */
static void approx_normal(int dx, int dy, int *nx, int *ny)
{
    int m = iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy);
    if (m == 0) { *nx = 0; *ny = -16; return; }
    *nx = dx * 16 / m;
    *ny = dy * 16 / m;
}

/* reflexao com restituicao e/16; devolve vn (escala 1/16 px) */
static int reflect_ball(int b, int nx, int ny, int e)
{
    int vn = (ball_vx[b] * nx + ball_vy[b] * ny) >> 4;
    if (vn < 0) {
        int k = vn * (16 + e) / 16;
        ball_vx[b] -= k * nx / 16;
        ball_vy[b] -= k * ny / 16;
    }
    return vn;
}

/* colisao bola x segmento; kind SEG_* ou 4=flipper esq,5=dir
 * (flipper usa rising/dist p/ impartir velocidade) */
static int flip_rising_l, flip_rising_r;
static void collide_seg(int b, int x1, int y1, int x2, int y2,
                        int kind, int upper)
{
    /* matematica inteira em px: os segmentos longos sao axiais e
     * os diagonais sao curtos, entao produtos cabem em 16 bits
     * (sem biblioteca de long, que custava ~550 bytes) */
    int px = ball_x[b] >> 4, py = ball_y[b] >> 4;
    int abx = x2 - x1, aby = y2 - y1;
    int den, tnum, cx, cy, dx, dy, nx, ny, vn;
    if ((px < x1 - 4 && px < x2 - 4) || (px > x1 + 4 && px > x2 + 4) ||
        (py < y1 - 4 && py < y2 - 4) || (py > y1 + 4 && py > y2 + 4))
        return;
    den = abx * abx + aby * aby;
    tnum = (px - x1) * abx + (py - y1) * aby;
    if (tnum < 0) tnum = 0;
    if (tnum > den) tnum = den;
    cx = x1 + abx * tnum / den;
    cy = y1 + aby * tnum / den;
    dx = ball_x[b] - (cx << 4);
    dy = ball_y[b] - (cy << 4);
    if ((dx >> 2) * (dx >> 2) + (dy >> 2) * (dy >> 2) >= 144)
        return;
    approx_normal(dx, dy, &nx, &ny);
    if (dx == 0 && dy == 0) {       /* centro sobre o segmento */
        approx_normal(-aby, abx, &nx, &ny);
        if (ny > 0) { nx = -nx; ny = -ny; }
    }
    ball_x[b] = (cx << 4) + nx * 3; /* empurra p/ fora (r=3px) */
    ball_y[b] = (cy << 4) + ny * 3;
    if (kind >= 4) {                /* flipper */
        int rising = kind == 4 ? flip_rising_l : flip_rising_r;
        int dist = tnum * 20 / den; /* 0 pivo .. 20 ponta */
        if (rising && ball_cool[b] == 0 && ny < 4) {
            int base = 78; (void)upper;
            ball_vy[b] = -(base + dist * 2);
            if (kind == 4)
                ball_vx[b] = (dist - 9) * 2 + ball_vx[b] / 4;
            else
                ball_vx[b] = (9 - dist) * 2 + ball_vx[b] / 4;
            ball_cool[b] = 12;
            flipper_hits++;
            sfx_start(8);
        } else {
            reflect_ball(b, nx, ny, 2);
        }
        return;
    }
    vn = reflect_ball(b, nx, ny,
                      kind == SEG_WALL ? 6 : 3);
    if ((kind == SEG_SLING_L || kind == SEG_SLING_R) && vn < -4) {
        ball_vx[b] += nx * 3;
        ball_vy[b] += ny * 3 - 8;
        add_score(50);
        bonus_pool += 5;
        sfx_start(1);
    }
}

static int hit_nx, hit_ny;
static int collide_circle(int b, int cx, int cy, int rsum)
{
    int dx = ball_x[b] - (cx << 4);
    int dy = ball_y[b] - (cy << 4);
    int lim = rsum << 4;
    if (iabs(dx) > lim || iabs(dy) > lim)
        return 0;
    if ((dx >> 2) * (dx >> 2) + (dy >> 2) * (dy >> 2) >=
        (lim >> 2) * (lim >> 2))
        return 0;
    approx_normal(dx, dy, &hit_nx, &hit_ny);
    ball_x[b] = (cx << 4) + hit_nx * rsum;
    ball_y[b] = (cy << 4) + hit_ny * rsum;
    return 1;
}

static void check_sensors(int b)
{
    int px = ball_x[b] >> 4, py = ball_y[b] >> 4;
    /* spinner: bola atravessando a orbita esquerda gira o alvo;
     * os giros pontuam aos poucos no laco principal */
    if (sensor_cool[0] == 0 && px >= 10 && px <= 18 &&
        py >= 50 && py <= 66 && iabs(ball_vy[b]) > 16) {
        sensor_cool[0] = 60;
        spinner_hits++;
        spinner_spin += 5 + iabs(ball_vy[b]) / 10;
        if (spinner_spin > 16)
            spinner_spin = 16;
        bonus_pool += 10;
        sfx_start(1);
        lamps_dirty = 1;
    }
    /* canaletas de entrada (inlanes): bonus e spinner mais caro */
    if (ball_vy[b] > 0 && py >= 144 && py <= 156) {
        int side = -1;
        if (px >= 21 && px <= 29) side = 1;
        if (px >= 81 && px <= 89) side = 2;
        if (side > 0 && sensor_cool[side] == 0) {
            sensor_cool[side] = 60;
            inlane_hits++;
            add_score(250);
            bonus_pool += 25;
            if (spinner_value < 500)
                spinner_value += 100;
            show_banner("SPINNER +", 45);
            sfx_start(5);
        }
    }
}

/* um subpasso de fisica (2 por quadro) */
static void physics_substep(void)
{
    int b = 0, i;
    unsigned int s;
    if (!ball_on[b] || phase == 0)
        return;                     /* bola esperando no lancador */
    ball_vy[b] += (frame_no & 1) ? 1 : 2;  /* gravidade media 1,5 */
    if (ball_vy[b] > 80) ball_vy[b] = 80;
    if (ball_vx[b] > 80) ball_vx[b] = 80;
    if (ball_vx[b] < -80) ball_vx[b] = -80;
    ball_x[b] += ball_vx[b] / 2;
    ball_y[b] += ball_vy[b] / 2;
    {
        int py = ball_y[b] >> 4;
        const struct seg *sp = segs;
        for (s = 0; s < NSEG; s++, sp++)
            collide_seg(b, sp->x1, sp->y1, sp->x2, sp->y2,
                        sp->kind, 0);
        if (!tilt && py > 140) {
            collide_seg(b, flip_pivot[0][0], flip_pivot[0][1],
                        flip_tip[0][flip_l][0], flip_tip[0][flip_l][1],
                        4, 0);
            collide_seg(b, flip_pivot[1][0], flip_pivot[1][1],
                        flip_tip[1][flip_r][0], flip_tip[1][flip_r][1],
                        5, 0);
        }
        if (py < 92) {
            for (i = 0; i < 3; i++) {
                if (collide_circle(b, bumper_x[i], bumper_y[i], 10)) {
                    ball_vx[b] = hit_nx * 4 + (rnd(9) - 4);
                    ball_vy[b] = hit_ny * 4;
                    if (ball_vy[b] > 56) ball_vy[b] = 56;
                    bumper_hits++;
                    add_score(special_lit ? 1000 : 100);
                    bonus_pool += 10;
                    sfx_start(1);
                }
            }
        }
        if (py >= 84 && py <= 118) {
            for (i = 0; i < 5; i++) {
                if (logo_mask & (1 << i))
                    continue;
                if (collide_circle(b, logo_x[i], logo_y[i], 7)) {
                    reflect_ball(b, hit_nx, hit_ny, 8);
                    ball_vx[b] += hit_nx;
                    ball_vy[b] += hit_ny;
                    logo_mask |= 1 << i;
                    logo_hits++;
                    add_score(500);
                    bonus_pool += 50;
                    sfx_start(8);
                    lamps_dirty = 1;
                    if (logo_mask == 31) {
                        logo_mask = 0;
                        special_lit = 1;
                        if (multiplier < 5)
                            multiplier++;
                        else
                            add_score(5000);
                        show_banner("ESPECIAL!", 75);
                        sfx_start(5);
                    }
                }
            }
        }
    }
    check_sensors(b);
    /* seguranca de limites */
    if (ball_x[b] < (11 << 4)) { ball_x[b] = 11 << 4; ball_vx[b] = iabs(ball_vx[b]); }
    if (ball_x[b] > (115 << 4)) { ball_x[b] = 115 << 4; ball_vx[b] = -iabs(ball_vx[b]); }
    if (ball_y[b] < (17 << 4)) ball_vy[b] = iabs(ball_vy[b]);
}

/* ---------------- fluxo da partida ---------------- */
static void setup_serve(void)
{
    int i;
    phase = 0;
    multiplier = 1;
    bonus_pool = 0;
    logo_mask = 0;
    special_lit = 0;
    spinner_value = 100;
    spinner_spin = 0;
    spin_timer = 0;
    tilt = 0;
    nudge_warn = 0;
    launch_power = 0;
    charge = 0;
    balls_left = max_balls - ball_no;
    ball_on[0] = 1;
    ball_on[1] = 0;
    ball_x[0] = 110 << 4;
    ball_y[0] = 172 << 4;
    ball_vx[0] = ball_vy[0] = 0;
    flip_l = flip_r = 0;
    for (i = 0; i < 3; i++)
        sensor_cool[i] = 0;
    draw_table();
    draw_flippers();
    draw_ball(0);
}

static void draw_banner(void)
{
    rect_fast(18, 88, 92, 13, COL_RED);
    rect_fast(19, 89, 90, 11, COL_BLUE);
    draw_text_c(92, banner_text, COL_YELLOW, 1);
}

static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    int i;

    score = 0;
    ball_no = 1;
    max_balls = 5;
    next_extra = 30000U;
    bumper_hits = logo_hits = launches = drains = 0;
    spinner_hits = extra_balls = nudges = flipper_hits = 0;
    inlane_hits = specials = 0;
    rng ^= ticks | 1U;
    setup_serve();
    show_banner("SEGURE E SOLTE", 75);

    while (ball_no <= max_balls) {
        int input, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 4) dt = 4;
        frame_no++;
        input = read_input();

        /* flippers acompanham o comando (mortos no tilt) */
        {
            int want_l = (!tilt && (input & MOVE_LEFT)) ? 3 : 0;
            int want_r = (!tilt && (input & MOVE_RIGHT)) ? 3 : 0;
            flip_rising_l = want_l > flip_l;
            flip_rising_r = want_r > flip_r;
            if (flip_l < want_l) flip_l++;
            if (flip_l > want_l) flip_l--;
            if (flip_r < want_r) flip_r++;
            if (flip_r > want_r) flip_r--;
        }
        /* empurrao/nudge */
        if (phase == 1 && (input & MOVE_UP) &&
            !(prev_input & MOVE_UP) && !tilt) {
            nudges++;
            nudge_warn++;
            if (ball_on[0]) {
                ball_vx[0] += (ball_x[0] >> 4) < 55 ? 10 : -10;
                ball_vy[0] -= 8;
            }
            if (nudge_warn >= 3) {
                tilt = 1;
                bonus_pool = 0;
                show_banner("TILT!", 90);
                sfx_start(4);
            } else {
                show_banner("CUIDADO!", 30);
                sfx_start(8);
            }
        }
        /* lancador: segurar carrega, soltar lanca */
        if (phase == 0) {
            if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE)) {
                charge = 1;
                launch_power = 0;
            }
            if (charge && (input & MOVE_FIRE)) {
                launch_power += 3 * dt;
                if (launch_power > 100)
                    launch_power = 100;
            }
            if (charge && !(input & MOVE_FIRE)) {
                charge = 0;
                phase = 1;
                launches++;
                ball_vy[0] = -(84 + launch_power * 44 / 100);
                ball_vx[0] = 0;
                sfx_start(3);
            }
        }
        if (flip_l != prev_flip_l) erase_flipper_side(0);
        if (flip_r != prev_flip_r) erase_flipper_side(1);
        erase_ball(0);

        if (phase == 2) {           /* contagem do bonus */
            if (bonus_timer > 0) {
                bonus_timer--;
                if (bonus_pay > 0) {
                    int chunk = bonus_pay > 250 ? 250 : bonus_pay;
                    bonus_pay -= chunk;
                    score += (unsigned int)chunk;
                    sfx_start(8);
                }
            } else {
                ball_no++;
                if (ball_no > max_balls)
                    break;
                setup_serve();
                prev_input = 0xFFFF;
                last_ticks = ticks;
                continue;
            }
        } else {
            for (step = 0; step < dt * 2; step++)
                physics_substep();
            /* dreno / retorno ao lancador */
            if (ball_on[0] && phase == 1) {
                int bx = ball_x[0] >> 4, by = ball_y[0] >> 4;
                if (by > 184) {
                    if (bx > 102) {
                        setup_serve();      /* voltou ao lancador */
                        show_banner("DE NOVO!", 45);
                    } else {
                        int got_special = 0;
                        /* especial: drenar pela canaleta de saida
                         * com a lampada acesa da bola extra */
                        if (special_lit && (bx < 20 || bx > 90)) {
                            special_lit = 0;
                            specials++;
                            max_balls++;
                            extra_balls++;
                            balls_left = max_balls - ball_no;
                            got_special = 1;
                            sfx_start(7);
                        }
                        ball_on[0] = 0;
                        drains++;
                        phase = 2;
                        bonus_pay = tilt ? 0 : bonus_pool * multiplier;
                        bonus_timer = 45 + bonus_pay / 250;
                        if (bonus_timer > 150)
                            bonus_timer = 150;
                        show_banner(got_special ? "BOLA EXTRA!" :
                                    (tilt ? "SEM BONUS" : "BONUS!"),
                                    bonus_timer);
                        if (!got_special)
                            sfx_start(4);
                    }
                } else if (bx > 102 && by > 166 &&
                           iabs(ball_vy[0]) < 12) {
                    setup_serve();
                    show_banner("DE NOVO!", 45);
                }
            }
        }

        /* spinner girando pontua aos poucos */
        if (phase == 1 && spinner_spin > 0) {
            spin_timer += dt;
            if (spin_timer >= 6) {
                spin_timer = 0;
                spinner_spin--;
                add_score((unsigned int)spinner_value);
                sfx_start(8);
                if ((frame_no & 3) == 0)
                    lamps_dirty = 1;
            }
        }
        for (i = 0; i < 3; i++)
            sensor_cool[i] = sensor_cool[i] > dt ? sensor_cool[i] - dt : 0;
        for (i = 0; i < 2; i++)
            ball_cool[i] = ball_cool[i] > dt ? ball_cool[i] - dt : 0;
        if (lamps_dirty)
            draw_lamps();
        if (flip_l != prev_flip_l) draw_flipper_side(0);
        if (flip_r != prev_flip_r) draw_flipper_side(1);
        if (banner_timer > 0 && !banner_drawn) {
            draw_banner();
            banner_drawn = 1;
        }
        if (ball_on[0]) draw_ball(0);
        if (banner_timer > 0) {
            banner_timer -= dt;
            if (banner_timer <= 0) {
                erase_ball(0);
                rect_fast(18, 88, 92, 13, COL_BLUE);
                draw_static_lines();
                draw_lamps();
                if (ball_on[0]) draw_ball(0);
            }
        }
        draw_hud(0);
        sfx_tick(dt);
        prev_input = input;
        frame_wait();
    }
    sound_off();
    return 0;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void shadow_text(int y, const char *txt, int scale)
{
    draw_text_c(y + 2, txt, COL_RED, scale);
    draw_text_c(y, txt, COL_YELLOW, scale);
}

static void draw_title(void)
{
    score = 0; ball_no = 1; balls_left = 4; multiplier = 1;
    bonus_pool = 0; logo_mask = 21; special_lit = 1;
    spinner_value = 100; spinner_spin = 0;
    tilt = 0; phase = 1;
    ball_on[0] = 1; ball_on[1] = 0;
    ball_x[0] = 110 << 4; ball_y[0] = 160 << 4;
    flip_l = flip_r = 0;
    draw_table();
    draw_flippers();
    draw_ball(0);
    rect_fast(10, 56, 108, 66, COL_RED);
    rect_fast(12, 58, 104, 62, COL_BLUE);
    shadow_text(62, "VIDEO", 2);
    shadow_text(76, "PINBALL", 2);
    draw_text_c(104, "O P FLIPPERS", COL_YELLOW, 1);
    draw_text_c(112, "SEGURE M: LANCADOR", COL_YELLOW, 1);
    draw_text_c(168, "MARCELO COELHO SILVA", COL_YELLOW, 1);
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
            rect_fast(8, 180, 112, 8, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(181, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 56, 100, 80, COL_GREEN);
    rect_fast(16, 58, 96, 76, COL_BLUE);
    shadow_text(64, "FIM DE JOGO", 2);
    draw_text(26, 90, "PONTOS", COL_GREEN, 1);
    draw_num(62, 90, score, 6, COL_YELLOW);
    draw_text(26, 110, "RECORDE", COL_GREEN, 1);
    draw_num(62, 110, hi_score, 6, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(122, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(132, "FOGO VOLTA", COL_GREEN, 1);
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
    rng = 0xACE1U;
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

/*
 * MOON PATROL MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do buggy lunar: rolagem para a
 * direita com parallax em tres camadas, velocidade controlavel,
 * salto sobre crateras e minas, tiro simultaneo para a frente
 * (pedras e tanques) e para cima (OVNIs que bombardeiam e criam
 * crateras novas), percurso em trechos com pontos de controle
 * (letras) e bonus por tempo, vidas e placar. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos,
 * regras numericas e sons sao originais, feitos para o hardware
 * do MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Conjunto MC 1000 Software (conversoes dos principais jogos do
 * Atari 2600). Motor reaproveitado dos portes anteriores
 * (Freeway/H.E.R.O./Pitfall!/Beamrider MC-1000, provados no
 * MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6/HGR porque a leitura deste jogo e por camadas de cor:
 *    ceu azul, montanhas distantes vermelhas, colinas proximas
 *    verdes, solo lunar amarelo, buggy verde/vermelho, OVNI e
 *    pedras vermelhos, cratera azul. O RG6 (256x192, 2 cores)
 *    daria rolagem mais fina, mas tudo branco sobre preto: as
 *    tres camadas de parallax se confundiriam e a cratera (pular)
 *    ficaria igual a pedra (atirar). Custo declarado do CG6:
 *    rolagem em passos de 4 px por camada (deslocamento de bytes
 *    da VRAM) e sprites mais grossos.
 *  - Rolagem por deslocamento de faixas da VRAM em assembly
 *    (ceu+montanhas a 1/4 da velocidade, colinas a 1/2, solo na
 *    velocidade cheia), desenhando so a coluna nova da direita.
 *    Entidades sao apagadas repintando o fundo procedural da
 *    caixa (perfis das camadas sao funcoes deterministicas do
 *    deslocamento de cada faixa). Nada de apagar a tela inteira.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (Q/I salta, O/P regula a
 *    velocidade, M/espaco atira). Sem isso Q geraria sobe+desce.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: esquerda/direita regulam a velocidade do buggy;
 * cima salta; fogo atira ao mesmo tempo para a frente e para
 * cima, como no classico.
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
#define MTN_BASE    104
#define HILL_BASE   140
#define GROUND_Y    150
#define SECTION_LEN 700
#define NSECTIONS   10
#define NOBS        8
#define NUFO        3
#define NBOMB       3
#define NSHELL      2

#define OBS_ROCK    0
#define OBS_TANK    1
#define OBS_MINE    2
#define OBS_CRATER  3

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);
static void shift_band(int y0, int y1);
static void col4(int x, int y, int h, unsigned char c);

/* plot/rect_fast em assembly, reaproveitados do Freeway v2;
 * shift_band desloca uma faixa da VRAM 1 byte (4 px) p/ esquerda */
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

; _shift_band(y0, y1): faixa y0..y1-1 da VRAM anda 1 byte p/ esq.
_shift_band:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; y1
    ld b,a
    ld a,(ix+6)         ; y0
    ld c,a
    pop ix
    ld a,b
    sub c
    ret z
    ret c
    ld (shift_rows),a
    ld h,0
    ld l,c
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de           ; hl = inicio da linha y0
shift_row:
    push hl
    ld d,h
    ld e,l
    inc hl
    ld bc,31
    ldir
    pop hl
    ld de,32
    add hl,de
    ld a,(shift_rows)
    dec a
    ld (shift_rows),a
    jr nz,shift_row
    ret
shift_rows: db 0

; _col4(x, y, h, c): coluna alinhada de 4 px (x multiplo de 4),
; um byte por linha, direto na VRAM
_col4:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    call rect_set_pat
    ld a,(rect_pat)
    ld c,a              ; padrao
    ld a,(ix+6)         ; h
    or a
    jr z,col4_done
    ld b,a
    ld l,(ix+8)         ; y
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ix+10)        ; x
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld de,32
col4_row:
    ld (hl),c
    add hl,de
    djnz col4_row
col4_done:
    pop ix
    ret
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
    {'J', {1,1,1,5,2}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'+', {0,2,7,2,0}},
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

static void draw_text_c(int y, const char *s, unsigned char c,
                        int scale)
{
    draw_text((128 - text_w(s, scale)) / 2, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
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
    if (y1 & 0x01) input |= MOVE_DOWN;    /* A: freia */
    if (y1 & 0x08) input |= MOVE_LEFT;    /* joystick esq ou Y */
    if (y1 & 0x10) input |= MOVE_RIGHT;   /* joystick dir ou 1 */
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou 9 */
    if (input_fire_joy) input |= MOVE_FIRE;
    {
        static const unsigned char keys[4][3] = {
            {0x7F, 0x02, MOVE_LEFT},   /* O: diminui a velocidade */
            {0xFE, 0x04, MOVE_RIGHT},  /* P: aumenta a velocidade */
            {0xDF, 0x02, MOVE_FIRE},   /* M: atira */
            {0xEF, 0x08, MOVE_FIRE}    /* espaco: atira */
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
 * Canal A: efeitos. Canal B: ronco do motor (segue a velocidade).
 * Ruido no canal C: explosoes.
 * 1 tiro 2 explosao 3 salto 4 morte 5 ponto de controle
 * 6 fim de percurso 7 vida extra 8 bomba/cratera */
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
    ay_tone(1, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sfx_start(int kind)
{
    static const unsigned char dur[9] =
        {0, 6, 20, 16, 44, 40, 64, 48, 18};
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static const int sfx_base[9] =
    {0, 420, 680, 260, 790, 330, 300, 220, 520};
static const signed char sfx_slope[9] =
    {0, -60, -22, 14, -15, -4, -3, -4, -20};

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
    if (sfx_kind == 2 || sfx_kind == 8)
        ay_noise(14 - sfx_frames / 3, 12);
    else if (sfx_kind == 4)
        ay_noise(9, 13);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
unsigned int score;
int lives;
int course;                 /* percurso atual, a partir de 1 */
int section;                /* trecho atual 0..9 (letras A..J) */
int checkpoints;            /* pontos de controle alcancados */
int bonus_last;             /* ultimo bonus de tempo concedido */
int speed_level;            /* 0..4 */
int scroll_px;              /* distancia no percurso, em px */
int buggy_x;
int buggy_y;                /* base das rodas (150 = no solo) */
int jumps;
int shots_fired;            /* tiros para a frente */
int up_shots_fired;         /* tiros para cima */
int kills;
int ufo_count;
int obstacle_count;
int bombs_dropped;
int craters_made;           /* crateras abertas por bombas */
int deaths;
int obstacle0_x, obstacle0_type;
int ufo0_x, ufo0_y;
int ufo_timer;

static unsigned int hi_score;
static unsigned int rng;
static int frame_no;
static unsigned char invuln;
static unsigned char banner;          /* passos restantes do aviso */
static unsigned char banner_drawn;
static char banner_text[24];
static unsigned char fire_cooldown;
static unsigned int next_extra;
static int scroll_frac;               /* /16 px */
static int mtn_offset;                /* deslocamento das faixas */
static int hill_offset;
static int ground_offset;
static int buggy_y16;                 /* base das rodas, /16 px */
static int buggy_vy;                  /* /16 px por passo */
static unsigned char buggy_air;
static int buggy_px, buggy_py;
static unsigned char buggy_drawn;
static int section_time;              /* passos no trecho atual */
static int next_ob_wx;
static int spawn_count;
static int speed_hold;                /* tempo segurando esq/dir */

static int rnd(int n)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)(rng % (unsigned int)n);
}

/* -------- perfis deterministicos das camadas de parallax -------- */
static int mtn_top(int wx)
{
    int phase = wx & 63;
    int tri = phase < 32 ? phase : 64 - phase;
    int amp = 20 + (int)(((unsigned int)(wx >> 6) * 37U) & 15U);
    return MTN_BASE - 6 - ((tri * amp) >> 5);
}

static int hill_top(int wx)
{
    int phase = wx & 63;
    int tri = phase < 32 ? phase : 64 - phase;
    int amp = 12 + (int)(((unsigned int)(wx >> 6) * 23U) & 7U);
    return HILL_BASE - 4 - ((tri * amp) >> 5);
}

static int star_at(int wx, int y)
{
    unsigned char h = (unsigned char)(wx ^ (wx >> 3) ^ (y << 3) ^
                                      (y >> 1));
    return h == 0x5A;
}

static int speckle_at(int wx, int y)
{
    unsigned char h = (unsigned char)(wx * 3 ^ (wx >> 2) ^ (y << 2));
    return (h & 127) == 0x2B;
}

/* colunas de uma camada: perfil (montanha/colina) sobre o ceu */
static void fill_columns(int x, int w, int seg_top, int seg_bot,
                         int offset, int hills, unsigned char c)
{
    int cx, top, t;
    if (seg_top >= (hills ? HILL_BASE - 4 : MTN_BASE - 6)) {
        rect_fast(x, seg_top, w, seg_bot - seg_top, c);
        return;
    }
    rect_fast(x, seg_top, w, seg_bot - seg_top, COL_BLUE);
    for (cx = x & ~3; cx < x + w; cx += 4) {
        top = hills ? hill_top(cx + 2 + offset) :
                      mtn_top(cx + 2 + offset);
        if (top < seg_bot) {
            t = top > seg_top ? top : seg_top;
            col4(cx, t, seg_bot - t, c);
        }
    }
}

/* repinta o fundo procedural numa caixa (apaga entidade/aviso) */
static void erase_box(int x, int y, int w, int h)
{
    int cx, cy, seg_top, seg_bot;
    if (x < 0) { w += x; x = 0; }
    if (y < HUD_H) { h -= HUD_H - y; y = HUD_H; }
    if (x + w > 128) w = 128 - x;
    if (y + h > 192) h = 192 - y;
    if (w <= 0 || h <= 0)
        return;
    seg_bot = y + h < MTN_BASE ? y + h : MTN_BASE;
    if (seg_bot > y)                   /* ceu + montanhas */
        fill_columns(x, w, y, seg_bot, mtn_offset, 0, COL_RED);
    seg_top = y > MTN_BASE ? y : MTN_BASE;
    seg_bot = y + h < GROUND_Y ? y + h : GROUND_Y;
    if (seg_bot > seg_top) {            /* colinas + planicie */
        fill_columns(x, w, seg_top, seg_bot, hill_offset, 1,
                     COL_GREEN);
        if (seg_bot > HILL_BASE) {
            int t = seg_top > HILL_BASE ? seg_top : HILL_BASE;
            rect_fast(x, t, w, seg_bot - t, COL_GREEN);
        }
    }
    seg_top = y > GROUND_Y ? y : GROUND_Y;
    if (y + h > seg_top) {              /* solo lunar */
        rect_fast(x, seg_top, w, y + h - seg_top, COL_YELLOW);
        if (seg_top == GROUND_Y)
            rect_fast(x, GROUND_Y, w, 1, COL_RED);
    }
}

/* coluna nova da direita apos deslocar uma faixa */
static void draw_column(int x, int band)
{
    int y, top;
    if (band == 2) {                    /* solo */
        col4(x, GROUND_Y, 192 - GROUND_Y, COL_YELLOW);
        rect_fast(x, GROUND_Y, 4, 1, COL_RED);
        for (y = GROUND_Y + 2; y < 192; y += 2)
            if (speckle_at(x + 2 + ground_offset, y))
                plot(x + 2, y, COL_RED);
    } else if (band == 1) {             /* colinas + planicie */
        top = hill_top(x + 2 + hill_offset);
        col4(x, MTN_BASE, top - MTN_BASE, COL_BLUE);
        col4(x, top, GROUND_Y - top, COL_GREEN);
    } else {                            /* ceu + montanhas */
        top = mtn_top(x + 2 + mtn_offset);
        col4(x, HUD_H, top - HUD_H, COL_BLUE);
        col4(x, top, MTN_BASE - top, COL_RED);
        for (y = HUD_H; y < 62; y += 2)
            if (star_at(x + 2 + mtn_offset, y))
                plot(x + 2, y, COL_YELLOW);
    }
}

static void draw_background(void)
{
    int x;
    for (x = 0; x < 128; x += 4) {
        draw_column(x, 0);
        draw_column(x, 1);
        draw_column(x, 2);
    }
}

static int scroll_one(int offset, int target, int y0, int y1,
                      int band)
{
    while (offset + 4 <= target) {
        offset += 4;
        shift_band(y0, y1);
        if (band == 0) mtn_offset = offset;
        else if (band == 1) hill_offset = offset;
        else ground_offset = offset;
        draw_column(124, band);
    }
    return offset;
}

/* desloca as faixas ate acompanhar a rolagem (passos de 4 px) */
static void scroll_bands(void)
{
    if (scroll_px - ground_offset > 64) {   /* salto: redesenha tudo */
        ground_offset = scroll_px & ~3;
        hill_offset = (scroll_px / 2) & ~3;
        mtn_offset = (scroll_px / 4) & ~3;
        draw_background();
        return;
    }
    ground_offset = scroll_one(ground_offset, scroll_px,
                               GROUND_Y, 192, 2);
    hill_offset = scroll_one(hill_offset, scroll_px / 2,
                             MTN_BASE, GROUND_Y, 1);
    mtn_offset = scroll_one(mtn_offset, scroll_px / 4,
                            HUD_H, MTN_BASE, 0);
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static int hud_score, hud_lives, hud_section, hud_speed, hud_prog;
static int hud_scroll;

static void hud_num(int x, int w, unsigned int v, int digits)
{
    rect_fast(x, 2, w, 5, COL_BLUE);
    draw_num(x, 2, v, digits, COL_YELLOW);
}

static void draw_hud(int force)
{
    int i, prog;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(66, 2, "TRECHO", COL_GREEN, 1);
        draw_text(2, 8, "VIDAS", COL_GREEN, 1);
        hud_score = hud_lives = hud_section = hud_speed = -1;
        hud_prog = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        hud_num(28, 36, score, 6);
        mirror_score();
    }
    if (section != hud_section) {
        char buf[2];
        hud_section = section;
        buf[0] = (char)('A' + section);
        buf[1] = 0;
        rect_fast(94, 2, 12, 5, COL_BLUE);
        draw_text(94, 2, buf, COL_YELLOW, 1);
        draw_num(100, 2, (unsigned int)course, 1, COL_YELLOW);
    }
    prog = hud_prog;
    if (scroll_px != hud_scroll) {
        hud_scroll = scroll_px;
        prog = (scroll_px - section * SECTION_LEN) / 29;
        if (prog > 24) prog = 24;
    }
    if (prog != hud_prog) {
        hud_prog = prog;
        rect_fast(104, 8, 24, 4, COL_BLUE);
        rect_fast(104, 8, 24, 1, COL_GREEN);
        if (prog > 0)
            rect_fast(104, 9, prog, 3, COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(28, 8, 24, 5, COL_BLUE);
        for (i = 0; i < lives && i < 4; i++) {
            rect_fast(28 + i * 6, 10, 4, 2, COL_GREEN);
            rect_fast(29 + i * 6, 12, 1, 1, COL_RED);
            rect_fast(31 + i * 6, 12, 1, 1, COL_RED);
        }
    }
}

/* ---------------- entidades ---------------- */
struct obstacle {
    unsigned char on, type, drawn;
    int wx;                     /* posicao no percurso (px) */
    int px, pw;                 /* caixa desenhada (p/ apagar) */
    int timer;                  /* tanque: tempo p/ atirar */
};
static struct obstacle obstacles[NOBS];

struct ufo {
    unsigned char on, drawn;
    int x16, y;                 /* x em /16 px de tela */
    int px, py;
    int timer;                  /* tempo p/ bombardear */
};
static struct ufo ufos[NUFO];

struct bomb {
    unsigned char on, drawn;
    int x, y16, vy, px, py;
};
static struct bomb bombs[NBOMB];

struct shell {
    unsigned char on, drawn;
    int x16, px;
};
static struct shell shells[NSHELL];

static unsigned char fshot_on, fshot_drawn;
static int fshot_x, fshot_px;
static unsigned char ushot_on, ushot_drawn;
static int ushot_x, ushot_y, ushot_px, ushot_py;

static unsigned char expl_on, expl_drawn;
static int expl_x, expl_y, expl_t, expl_px, expl_py, expl_pw;

static const unsigned char obs_w_tab[4] = {11, 17, 9, 20};
static const unsigned char obs_h_tab[4] = {10, 12, 6, 5};
#define obs_w(t) obs_w_tab[t]
#define obs_h(t) obs_h_tab[t]

/* sprites como tabelas de retangulos {dx,dy,w,h,cor}, w=0 encerra */
static void draw_rects(int x, int y, const signed char *t)
{
    for (; t[2]; t += 5)
        rect_fast(x + t[0], y + t[1], t[2], t[3],
                  (unsigned char)t[4]);
}

static const signed char buggy_rects[] = {
    -10,-8,20,5,COL_YELLOW, -4,-13,9,6,COL_RED, -2,-12,5,3,COL_BLUE,
    10,-7,5,2,COL_RED, 3,-18,2,5,COL_RED, -9,-16,1,8,COL_YELLOW,
    -10,-5,6,5,COL_GREEN, 4,-5,6,5,COL_GREEN, 0,0,0,0,0
};

static void draw_buggy_at(int cx, int bottom)
{
    draw_rects(cx, bottom, buggy_rects);
    plot(cx - 9, bottom - 17, COL_RED);         /* ponta da antena */
    plot(cx - 8, bottom - 3, COL_YELLOW);       /* cubos das rodas */
    plot(cx + 6, bottom - 3, COL_YELLOW);
}

static const signed char rock_rects[] = {
    0,-6,11,6,COL_RED, 2,-10,6,4,COL_RED, 0,0,0,0,0
};
static const signed char tank_rects[] = {
    0,-5,17,5,COL_GREEN, 2,-9,12,4,COL_GREEN, 6,-12,6,3,COL_RED,
    -5,-11,6,2,COL_RED, 0,0,0,0,0
};
static const signed char mine_rects[] = {
    0,-3,9,3,COL_RED, 2,-6,5,3,COL_RED, 0,0,0,0,0
};
static const signed char crater_rects[] = {
    0,-1,20,6,COL_BLUE, 2,5,16,3,COL_BLUE, -2,-3,3,3,COL_RED,
    19,-3,3,3,COL_RED, 0,0,0,0,0
};
static const signed char *obs_rects[4] = {
    rock_rects, tank_rects, mine_rects, crater_rects
};

static void draw_obstacle(struct obstacle *o, int sx)
{
    draw_rects(sx, GROUND_Y, obs_rects[o->type]);
    if (o->type == OBS_MINE && ((frame_no >> 3) & 1))
        plot(sx + 4, GROUND_Y - 7, COL_YELLOW); /* luz piscando */
}

static const signed char ufo_rects[] = {
    -9,0,19,4,COL_RED, -5,-4,11,4,COL_YELLOW, -3,4,7,2,COL_RED,
    0,0,0,0,0
};

static void draw_ufo_at(int cx, int cy)
{
    draw_rects(cx, cy, ufo_rects);
    plot(cx - 7, cy + 1, COL_GREEN);
    plot(cx, cy + 1, (frame_no >> 2) & 1 ? COL_YELLOW : COL_GREEN);
    plot(cx + 7, cy + 1, COL_GREEN);
}

static void erase_entities(void)
{
    struct obstacle *o;
    struct ufo *u;
    struct bomb *bm;
    struct shell *sh;
    int i;
    if (buggy_drawn) {
        erase_box(buggy_px - 11, buggy_py - 19, 28, 20);
        buggy_drawn = 0;
    }
    for (o = obstacles, i = NOBS; i > 0; i--, o++)
        if (o->drawn) {
            erase_box(o->px - 6, GROUND_Y - 14, o->pw + 9, 24);
            o->drawn = 0;
        }
    for (u = ufos, i = NUFO; i > 0; i--, u++)
        if (u->drawn) {
            erase_box(u->px - 10, u->py - 5, 21, 12);
            u->drawn = 0;
        }
    for (bm = bombs, i = NBOMB; i > 0; i--, bm++)
        if (bm->drawn) {
            erase_box(bm->px - 2, bm->py - 1, 5, 7);
            bm->drawn = 0;
        }
    for (sh = shells, i = NSHELL; i > 0; i--, sh++)
        if (sh->drawn) {
            erase_box(sh->px - 1, GROUND_Y - 12, 6, 4);
            sh->drawn = 0;
        }
    if (fshot_drawn) {
        erase_box(fshot_px, GROUND_Y - 9, 6, 4);
        fshot_drawn = 0;
    }
    if (ushot_drawn) {
        erase_box(ushot_px - 1, ushot_py - 1, 4, 8);
        ushot_drawn = 0;
    }
    if (expl_drawn) {
        erase_box(expl_px, expl_py, expl_pw, expl_pw);
        expl_drawn = 0;
    }
}

static void draw_entities(void)
{
    struct obstacle *o;
    struct ufo *u;
    struct bomb *bm;
    struct shell *sh;
    int i, sx;
    for (o = obstacles, i = NOBS; i > 0; i--, o++)
        if (o->on) {
            sx = o->wx - scroll_px;
            if (sx > -24 && sx < 128) {
                draw_obstacle(o, sx);
                o->px = sx;
                o->pw = obs_w(o->type);
                o->drawn = 1;
            }
        }
    for (u = ufos, i = NUFO; i > 0; i--, u++)
        if (u->on) {
            sx = u->x16 >> 4;
            draw_ufo_at(sx, u->y);
            u->px = sx;
            u->py = u->y;
            u->drawn = 1;
        }
    for (bm = bombs, i = NBOMB; i > 0; i--, bm++)
        if (bm->on) {
            rect_fast(bm->x - 1, bm->y16 >> 4, 3, 5, COL_RED);
            plot(bm->x, (bm->y16 >> 4) + 5, COL_YELLOW);
            bm->px = bm->x;
            bm->py = bm->y16 >> 4;
            bm->drawn = 1;
        }
    for (sh = shells, i = NSHELL; i > 0; i--, sh++)
        if (sh->on) {
            sx = sh->x16 >> 4;
            rect_fast(sx, GROUND_Y - 11, 4, 2, COL_RED);
            sh->px = sx;
            sh->drawn = 1;
        }
    if (fshot_on) {
        rect_fast(fshot_x, GROUND_Y - 8, 5, 2, COL_YELLOW);
        fshot_px = fshot_x;
        fshot_drawn = 1;
    }
    if (ushot_on) {
        rect_fast(ushot_x, ushot_y, 2, 6, COL_YELLOW);
        ushot_px = ushot_x;
        ushot_py = ushot_y;
        ushot_drawn = 1;
    }
    if (expl_on) {
        int r = 3 + expl_t / 2;
        rect_fast(expl_x - r, expl_y - r / 2, r * 2, r, COL_RED);
        rect_fast(expl_x - r / 2, expl_y - r / 4, r, r / 2,
                  COL_YELLOW);
        expl_px = expl_x - r - 1;
        expl_py = expl_y - r / 2 - 1;
        expl_pw = r * 2 + 2;
        expl_drawn = 1;
    }
    if (invuln == 0 || (frame_no & 4)) {
        draw_buggy_at(buggy_x, buggy_y);
        buggy_px = buggy_x;
        buggy_py = buggy_y;
        buggy_drawn = 1;
    }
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
    memset(obstacles, 0, sizeof(obstacles));
    memset(ufos, 0, sizeof(ufos));
    memset(bombs, 0, sizeof(bombs));
    memset(shells, 0, sizeof(shells));
    fshot_on = ushot_on = expl_on = 0;
    obstacle_count = 0;
    ufo_count = 0;
}

/* comeca (ou recomeca) um percurso de 10 trechos, letras A..J */
static void setup_course(void)
{
    clear_entities();
    scroll_px = 0;
    scroll_frac = 0;
    mtn_offset = hill_offset = ground_offset = 0;
    section = 0;
    section_time = 0;
    speed_level = 1;
    buggy_x = 25;
    buggy_y16 = GROUND_Y << 4;
    buggy_y = GROUND_Y;
    buggy_vy = 0;
    buggy_air = 0;
    invuln = 60;
    fire_cooldown = 0;
    next_ob_wx = 230;
    spawn_count = 0;
    ufo_timer = 240;
    banner = 0;
    banner_drawn = 0;
    draw_background();
    draw_hud(1);
}

static void show_banner(const char *txt)
{
    strcpy(banner_text, txt);
    banner = 80;
    banner_drawn = 0;
}

static const unsigned char speed_tab[5] = {12, 20, 28, 40, 52};

static void spawn_obstacle(void)
{
    static const unsigned char first4[4] = {
        OBS_ROCK, OBS_CRATER, OBS_MINE, OBS_TANK
    };
    struct obstacle *o;
    int i, type, roll;
    for (o = obstacles, i = NOBS; i > 0; i--, o++)
        if (!o->on) {
            if (spawn_count < 4)        /* comeco gentil, em ordem */
                type = first4[spawn_count];
            else {
                roll = rnd(100);
                type = roll < 32 ? OBS_ROCK :
                       roll < 58 ? OBS_CRATER :
                       roll < 78 ? OBS_TANK : OBS_MINE;
            }
            o->on = 1;
            o->type = (unsigned char)type;
            o->wx = next_ob_wx;
            o->timer = 70 + rnd(80);
            spawn_count++;
            break;
        }
    next_ob_wx += 105 + rnd(75) - course * 4;
    if (next_ob_wx < scroll_px + 150)
        next_ob_wx = scroll_px + 150 + rnd(60);
}

static void spawn_ufo(void)
{
    int i;
    for (i = 0; i < NUFO; i++)
        if (!ufos[i].on) {
            ufos[i].on = 1;
            ufos[i].x16 = 140 << 4;
            ufos[i].y = 34 + rnd(22);
            ufos[i].timer = 80 + rnd(70);
            return;
        }
}

static void make_crater(int wx)
{
    int i;
    for (i = 0; i < NOBS; i++)
        if (!obstacles[i].on) {
            obstacles[i].on = 1;
            obstacles[i].type = OBS_CRATER;
            obstacles[i].wx = wx - 10;
            craters_made++;
            return;
        }
}

/* um passo de jogo (~1/30 s); devolve 1 se o buggy morreu */
static int update_step(int input, int up_edge, int fire_edge)
{
    int i, j, sx, delta;
    section_time++;

    /* velocidade: segurar esquerda/direita regula o nivel */
    if (input & (MOVE_LEFT | MOVE_RIGHT | MOVE_DOWN)) {
        if (++speed_hold >= 14) {
            speed_hold = 0;
            if ((input & MOVE_RIGHT) && speed_level < 4)
                speed_level++;
            if ((input & (MOVE_LEFT | MOVE_DOWN)) && speed_level > 0)
                speed_level--;
        }
    } else
        speed_hold = 10;                /* primeira regulagem rapida */
    buggy_x = 20 + speed_level * 5;

    /* rolagem */
    scroll_frac += speed_tab[speed_level];
    delta = scroll_frac >> 4;
    scroll_frac &= 15;
    scroll_px += delta;

    /* ponto de controle / fim de percurso */
    if (scroll_px >= (section + 1) * SECTION_LEN) {
        int par = 560 - course * 20;
        bonus_last = (par - section_time) * 2;
        if (bonus_last < 0) bonus_last = 0;
        if (bonus_last > 500) bonus_last = 500;
        checkpoints++;
        add_score((unsigned int)bonus_last);
        section++;
        section_time = 0;
        if (section >= NSECTIONS) {
            course++;
            add_score(1000U);
            setup_course();
            show_banner("PERCURSO COMPLETO +1000");
            sfx_start(6);
            return 0;
        }
        {
            static char buf[] = "TRECHO A +000";
            buf[7] = (char)('A' + section);
            buf[10] = (char)('0' + bonus_last / 100);
            buf[11] = (char)('0' + (bonus_last / 10) % 10);
            buf[12] = (char)('0' + bonus_last % 10);
            show_banner(buf);
        }
        sfx_start(5);
    }

    /* salto e gravidade */
    if (up_edge && !buggy_air) {
        buggy_air = 1;
        buggy_vy = -66;
        jumps++;
        sfx_start(3);
    }
    if (buggy_air) {
        buggy_y16 += buggy_vy;
        buggy_vy += 6;
        if (buggy_y16 >= (GROUND_Y << 4)) {
            buggy_y16 = GROUND_Y << 4;
            buggy_air = 0;
            buggy_vy = 0;
        }
    }
    buggy_y = buggy_y16 >> 4;

    /* fogo: tiro p/ frente e p/ cima ao mesmo tempo */
    if (fire_cooldown > 0)
        fire_cooldown--;
    if ((input & MOVE_FIRE) && fire_cooldown == 0 &&
        (fire_edge || !fshot_on)) {
        if (!fshot_on) {
            fshot_on = 1;
            fshot_x = buggy_x + 15;
            shots_fired++;
        }
        if (!ushot_on) {
            ushot_on = 1;
            ushot_x = buggy_x + 3;
            ushot_y = buggy_y - 24;
            up_shots_fired++;
        }
        fire_cooldown = 12;
        sfx_start(1);
    }
    if (fshot_on) {
        fshot_x += 5;
        if (fshot_x > 126)
            fshot_on = 0;
    }
    if (ushot_on) {
        ushot_y -= 6;
        if (ushot_y < HUD_H)
            ushot_on = 0;
    }

    /* surgimento de obstaculos e OVNIs */
    if (next_ob_wx < scroll_px + 170)
        spawn_obstacle();
    if (ufo_timer > 0)
        ufo_timer--;
    else {
        int max_ufo = 1 + course / 2;
        if (max_ufo > NUFO) max_ufo = NUFO;
        if (ufo_count < max_ufo)
            spawn_ufo();
        ufo_timer = 300 + rnd(220) - course * 15;
        if (ufo_timer < 150)
            ufo_timer = 150;
    }

    /* obstaculos: tanque atira; colisao com o buggy */
    {
        struct obstacle *o;
        struct shell *sh;
        obstacle_count = 0;
        obstacle0_x = -999;
        obstacle0_type = -1;
        for (o = obstacles, i = NOBS; i > 0; i--, o++)
            if (o->on) {
                sx = o->wx - scroll_px;
                if (sx < -30) {
                    o->on = 0;
                    continue;
                }
                obstacle_count++;
                if (obstacle0_x == -999) {
                    obstacle0_x = sx;
                    obstacle0_type = o->type;
                }
                if (o->type == OBS_TANK && sx < 122 &&
                    sx > buggy_x + 24) {
                    if (o->timer > 0)
                        o->timer--;
                    else {
                        o->timer = 110 + rnd(90);
                        for (sh = shells, j = NSHELL; j > 0;
                             j--, sh++)
                            if (!sh->on) {
                                sh->on = 1;
                                sh->x16 = (sx - 6) << 4;
                                break;
                            }
                    }
                }
                if (invuln == 0 && sx < buggy_x + 9 &&
                    sx + obs_w(o->type) > buggy_x - 9) {
                    if (o->type == OBS_CRATER) {
                        if (buggy_y >= GROUND_Y - 1)
                            return 1;   /* caiu na cratera */
                    } else if (buggy_y > GROUND_Y - obs_h(o->type) + 3)
                        return 1;       /* bateu no obstaculo */
                }
            }
        /* tiro p/ frente x pedra/tanque (mina/cratera: so pulando) */
        if (fshot_on)
            for (o = obstacles, i = NOBS; i > 0; i--, o++)
                if (o->on && o->type <= OBS_TANK) {
                    sx = o->wx - scroll_px;
                    if (fshot_x + 5 >= sx &&
                        fshot_x <= sx + obs_w(o->type)) {
                        add_score(o->type == OBS_TANK ? 200U : 50U);
                        start_explosion(sx + obs_w(o->type) / 2,
                                        GROUND_Y - 6);
                        o->on = 0;
                        fshot_on = 0;
                        kills++;
                        sfx_start(2);
                        break;
                    }
                }
    }

    /* OVNIs: atravessam e bombardeiam */
    {
        struct ufo *u;
        struct bomb *bm;
        ufo_count = 0;
        ufo0_x = -999;
        ufo0_y = -1;
        for (u = ufos, i = NUFO; i > 0; i--, u++)
            if (u->on) {
                u->x16 -= 11 + course;  /* ~0,75 px/passo */
                sx = u->x16 >> 4;
                if (sx < -14) {
                    u->on = 0;
                    continue;
                }
                ufo_count++;
                if (ufo0_x == -999) {
                    ufo0_x = sx;
                    ufo0_y = u->y;
                }
                if (u->timer > 0)
                    u->timer--;
                else if (sx > 16 && sx < 116) {
                    u->timer = 100 + rnd(80);
                    for (bm = bombs, j = NBOMB; j > 0; j--, bm++)
                        if (!bm->on) {
                            bm->on = 1;
                            bm->x = sx;
                            bm->y16 = (u->y + 7) << 4;
                            bm->vy = 8;
                            bombs_dropped++;
                            break;
                        }
                }
                /* tiro p/ cima x OVNI */
                if (ushot_on && ushot_x > sx - 10 &&
                    ushot_x < sx + 10 && ushot_y < u->y + 8 &&
                    ushot_y > u->y - 12) {
                    add_score(100U);
                    start_explosion(sx, u->y);
                    u->on = 0;
                    ushot_on = 0;
                    kills++;
                    sfx_start(2);
                }
            }
        /* bombas caem (relativas ao solo) e abrem cratera */
        for (bm = bombs, i = NBOMB; i > 0; i--, bm++)
            if (bm->on) {
                bm->x -= delta;
                bm->y16 += bm->vy;
                bm->vy += 3;
                if ((bm->y16 >> 4) >= GROUND_Y - 2) {
                    start_explosion(bm->x, GROUND_Y - 4);
                    make_crater(scroll_px + bm->x);
                    bm->on = 0;
                    sfx_start(8);
                } else if (invuln == 0 && bm->x > buggy_x - 10 &&
                           bm->x < buggy_x + 10 &&
                           (bm->y16 >> 4) > buggy_y - 16 &&
                           (bm->y16 >> 4) < buggy_y)
                    return 1;           /* bomba no buggy */
            }
    }

    /* tiros de tanque voam p/ esquerda; pular evita */
    {
        struct shell *sh;
        for (sh = shells, i = NSHELL; i > 0; i--, sh++)
            if (sh->on) {
                sh->x16 -= 56;          /* 3,5 px/passo */
                sx = sh->x16 >> 4;
                if (sx < -6)
                    sh->on = 0;
                else if (invuln == 0 && sx < buggy_x + 10 &&
                         sx + 4 > buggy_x - 10 &&
                         buggy_y > GROUND_Y - 16)
                    return 1;
            }
    }

    if (expl_on && ++expl_t > 14)
        expl_on = 0;
    if (invuln > 0)
        invuln--;
    return 0;
}

static void death_animation(void)
{
    int i;
    start_explosion(buggy_x, buggy_y - 7);
    sfx_start(4);
    ay_tone(1, 0, 0);                   /* motor para */
    for (i = 0; i < 42; i++) {
        erase_entities();
        if (expl_on) {
            expl_t++;
            if (expl_t > 20)
                expl_on = 0;
        }
        draw_entities();
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;

    score = 0;
    lives = 3;
    course = 1;
    checkpoints = 0;
    bonus_last = 0;
    jumps = 0;
    shots_fired = 0;
    up_shots_fired = 0;
    kills = 0;
    bombs_dropped = 0;
    craters_made = 0;
    deaths = 0;
    next_extra = 10000U;
    rng ^= ticks | 1U;
    setup_course();
    show_banner("TRECHO A");

    while (lives > 0) {
        int input, dt, step, died = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        erase_entities();
        for (step = 0; step < dt && !died; step++) {
            int up_edge = step == 0 &&
                (input & MOVE_UP) && !(prev_input & MOVE_UP);
            int fire_edge = step == 0 &&
                (input & MOVE_FIRE) && !(prev_input & MOVE_FIRE);
            died = update_step(input, up_edge, fire_edge);
        }
        prev_input = input;
        if (died) {
            int i;
            lives--;
            deaths++;
            draw_hud(0);
            death_animation();
            if (lives <= 0)
                return 0;
            /* renasce no mesmo ponto, caminho limpo a frente */
            for (i = 0; i < NOBS; i++)
                if (obstacles[i].on &&
                    obstacles[i].wx - scroll_px < 95)
                    obstacles[i].on = 0;
            memset(bombs, 0, sizeof(bombs));
            memset(shells, 0, sizeof(shells));
            fshot_on = ushot_on = 0;
            speed_level = 1;
            buggy_y16 = GROUND_Y << 4;
            buggy_y = GROUND_Y;
            buggy_air = 0;
            buggy_vy = 0;
            invuln = 90;
            draw_background();
            draw_hud(1);
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        scroll_bands();
        draw_entities();
        if (banner > 0) {
            if (!banner_drawn) {
                int w = text_w(banner_text, 1) + 12;
                rect_fast((128 - w) / 2, 66, w, 15, COL_BLUE);
                rect_fast((128 - w) / 2, 66, w, 1, COL_YELLOW);
                rect_fast((128 - w) / 2, 80, w, 1, COL_YELLOW);
                draw_text_c(71, banner_text, COL_YELLOW, 1);
                banner_drawn = 1;
            }
            banner -= dt;
            if (banner <= 0) {
                banner_drawn = 0;
                erase_entities();
                erase_box(8, 64, 112, 19);
                draw_entities();
            }
        }
        draw_hud(0);
        ay_tone(1, 340 - speed_level * 42, 4);  /* ronco do motor */
        sfx_tick(dt);
        frame_wait();
    }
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
    score = 0; lives = 3; course = 1; section = 0; speed_level = 1;
    scroll_px = 0;
    mtn_offset = hill_offset = ground_offset = 0;
    clear_entities();
    invuln = 0;
    frame_no = 8;
    draw_background();
    draw_hud(1);
    shadow_text(24, "MOON", 2);
    shadow_text(38, "PATROL", 2);
    draw_ufo_at(104, 30);
    rect_fast(0, 100, 128, 36, COL_BLUE);
    draw_text_c(102, "PULE CRATERAS E MINAS", COL_YELLOW, 1);
    draw_text_c(110, "O P VELOCIDADE  Q SALTO", COL_GREEN, 1);
    draw_text_c(118, "M ATIRA FRENTE E CIMA", COL_GREEN, 1);
    draw_text_c(126, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    draw_buggy_at(34, GROUND_Y);
    draw_rects(84, GROUND_Y, rock_rects);
    draw_rects(104, GROUND_Y, crater_rects);
    if (hi_score > 0) {
        draw_text(30, 158, "RECORDE", COL_RED, 1);
        draw_num(62, 158, hi_score, 6, COL_RED);
    }
}

static void wait_fire_press(void)
{
    int input, prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0 && banner) {   /* pisca no titulo */
            erase_box(8, 180, 112, 8);
            if ((frame_no >> 4) & 1)
                draw_text_c(181, "M TECLADO - FOGO JOYSTICK",
                            COL_RED, 1);
        }
    }
}

static void title_screen(void)
{
    draw_title();
    banner = 1;                 /* liga o aviso piscante */
    wait_fire_press();
    banner = 0;
    control_joystick_mode = input_fire_joy && !input_fire_key;
}

static void over_row(int y, const char *label, unsigned int v,
                     int digits)
{
    draw_text(26, y, label, COL_GREEN, 1);
    draw_num(62, y, v, digits, COL_YELLOW);
}

static void game_over_screen(void)
{
    sound_off();
    rect_fast(14, 56, 100, 76, COL_GREEN);
    rect_fast(16, 58, 96, 72, COL_BLUE);
    shadow_text(64, "FIM DE JOGO", 2);
    over_row(90, "PONTOS", score, 6);
    over_row(100, "TRECHO", (unsigned int)(section + 1), 2);
    over_row(110, "RECORDE", hi_score, 6);
    if (score >= hi_score && score > 0)
        draw_text_c(120, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(130, "FOGO VOLTA", COL_GREEN, 1);
    banner = 0;
    wait_fire_press();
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

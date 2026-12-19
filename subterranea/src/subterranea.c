/*
 * SUBTERRANEA MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do submarino nas cavernas
 * subterraneas: mergulhar com rolagem vertical por cavernas
 * sinuosas, atirar torpedos em criaturas e barreiras de rocha,
 * recolher tesouros e cristais, pegar a chave que abre o portao
 * do fundo e alcancar a camara do tesouro, vigiando o oxigenio,
 * que so recarrega na superficie. Niveis cada vez mais fundos e
 * estreitos. Nenhum codigo, grafico ou som do cartucho original
 * foi copiado; desenhos, regras numericas e sons sao originais,
 * feitos para o hardware do MC-1000. Credito: Marcelo Coelho
 * Silva. Conjunto MC 1000 Software (conversoes do Atari 2600).
 *
 * Motor reaproveitado dos portes anteriores do conjunto (Freeway/
 * H.E.R.O./Beamrider MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6 porque a leitura deste jogo e por cor: agua azul, rocha
 *    verde, submarino e tesouro amarelos, criaturas e portao
 *    vermelhos, cristal verde-claro sobre a agua. O RG6/HGR
 *    (256x192, 2 cores) daria paredes mais finas, mas tesouro,
 *    criatura, barreira e portao ficariam todos brancos sobre
 *    preto, justamente as decisoes do mergulho (pegar, atirar,
 *    evitar, abrir). A caverna e um corredor de ~50 px que cabe
 *    nos 128 px do CG6. Custo declarado: sprites mais grossos.
 *  - Rolagem vertical incremental: quando a camera anda, a VRAM
 *    da area de jogo e deslocada com memmove (linhas inteiras) e
 *    so a faixa exposta e repintada; cada entidade apaga so a sua
 *    caixa anterior, repintando o fundo procedural (agua, paredes,
 *    superficie, portao, fundo) naquela caixa. Nada de apagar a
 *    tela a cada quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q e o baixo); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco torpedo). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: quatro direcoes navegam; fogo = torpedo na direcao
 * para a qual o submarino aponta (ultimo lado usado).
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

#define HUD_H       20
#define WORLD_H     768
#define WATER_Y     30
#define NOBJ        28
#define NSHOT       3
#define NESHOT      3


static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* plot/rect/rect_fast em assembly, reaproveitados do Freeway v2 */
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
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}}, {':', {0,2,0,2,0}},
    {'B', {6,5,6,5,6}}, {'J', {1,1,1,5,2}}, {'K', {5,5,6,5,5}},
    {'+', {0,2,7,2,0}}, {'.', {0,0,0,0,2}},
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
                if (g->rows[r] & (4 >> col))
                    rect_fast(x + col * scale, y + r * scale,
                              scale, scale, c);
        x += 4 * scale;
    }
}

static int text_w(const char *s, int scale)
{
    int n = 0;
    while (*s++)
        n++;
    return n * 4 * scale - scale;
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
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;    /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;   /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||
                     (scan_line(0xEF) & 0x08);         /* M/espaco */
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
    int i;
    ay_write(7, AY_MIXER);
    for (i = 0; i < 3; i++)
        ay_tone(i, 0, 0);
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

static const int sfx_base[9] =
    {0, 480, 680, 130, 790, 300, 720, 220, 900};
static const signed char sfx_slope[9] =
    {0, -55, -22, 19, -15, -5, -9, -4, 0};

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
    if (sfx_kind == 2)
        ay_noise(16 - sfx_frames / 2, 13);
    else if (sfx_kind == 4 || sfx_kind == 6)
        ay_noise(sfx_kind == 4 ? 9 : 5, 13);
    else if (sfx_kind == 3)
        ay_noise(20, 5);
}


/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int sub_x, sub_y, cam_y, facing;
unsigned int score;
int lives, level, oxygen, oxygen_max;
int has_key, gate_open, gate_y;
int kills, treasures, crystals, barriers_destroyed;
int shots_fired, levels_done, creatures_alive;
int creature0_x, creature0_y;
int treasure_x, treasure_y, key_x, key_y, barrier_x, barrier_y;

static unsigned int hi_score, rng, next_extra;
static int frame_no, cave_l, cave_r;
static unsigned char invuln, banner, banner_kind, banner_drawn;
static unsigned char fire_cooldown, level_end_timer, force_redraw;
static unsigned char sub_dead, sub_drawn, expl_on, expl_t, expl_drawn;
static int sub_px, sub_py, expl_x, expl_y, expl_px, expl_py, expl_pw;
static unsigned char cave_lut[49], cave_rut[49];
static unsigned char draw_gen, barrier_idx;

/* tipos: 1 peixe, 2 agua-viva, 3 tesouro, 4 cristal, 5 chave,
 * 6 barreira de rocha */
struct obj {
    unsigned char on, kind, hp, drawn, x, px, timer;
    signed char dir;
    int y, base_y, py;
};
static struct obj objs[NOBJ];
struct shot {
    unsigned char on, drawn, x, px, kind;
    signed char dir;
    int y, py;
};
static struct shot shots[NSHOT + NESHOT];

static const unsigned char obj_w[7] = {19, 13, 9, 11, 7, 9, 19};
static const unsigned char obj_h[7] = {8, 7, 9, 6, 8, 5, 9};

/* desenhos originais em RLE: byte = (trecho << 2) | cor,
 * cor 2 = vazio, 0 = fim da linha, 255 = fim do desenho.
 * 0 submarino, 1 peixe, 2 agua-viva, 3 bau, 4 cristal, 5 chave,
 * 6 barreira */
static const unsigned char spr0[] = {30,11,42,0,30,7,46,0,22,21,38,0,22,21,38,0,10,57,14,0,11,69,0,11,13,6,13,6,13,6,21,0,10,57,14,0,255};
static const unsigned char spr1[] = {9,18,23,10,0,13,10,31,6,0,17,27,5,11,0,17,39,0,9,18,23,10,0,26,13,18,0,255};
static const unsigned char spr2[] = {10,20,10,0,6,28,6,0,16,7,16,0,36,0,6,4,6,4,6,4,6,4,6,0,6,4,6,4,6,4,6,4,6,0,6,4,6,4,6,4,6,4,6,0,10,4,6,4,6,4,10,0,10,4,14,4,10,0,255};
static const unsigned char spr3[] = {6,39,6,0,47,0,21,11,17,0,21,11,17,0,21,4,7,17,0,21,11,17,0,255};
static const unsigned char spr4[] = {14,4,14,0,10,4,5,4,10,0,10,12,10,0,6,20,6,0,12,5,12,0,6,20,6,0,10,12,10,0,10,12,10,0,255};
static const unsigned char spr5[] = {13,26,0,5,6,5,26,0,33,6,0,22,5,6,5,6,0,255};
static const unsigned char spr6[] = {22,32,26,0,10,56,14,0,6,16,5,32,5,12,6,0,76,0,28,5,44,0,6,68,6,0,10,24,5,28,14,0,255};
static const unsigned char *sprites[7] =
    {spr0, spr1, spr2, spr3, spr4, spr5, spr6};

static void draw_sprite(int kind, int sx, int sy, int flip)
{
    const unsigned char *d = sprites[kind];
    int w = obj_w[kind], x0 = sx - w / 2, x = x0;
    int y = sy - obj_h[kind] / 2;
    unsigned char b;
    while ((b = *d++) != 255) {
        if (b == 0) {
            y++;
            x = x0;
        } else {
            int len = b >> 2, c = b & 3;
            if (c != 2)
                rect_fast(flip ? sx + w / 2 - (x - x0) - len : x,
                          y, len, 1, (unsigned char)c);
            x += len;
        }
    }
}

static int rnd(int n)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)(rng % (unsigned int)n);
}

/* paredes da caverna na profundidade wy -> cave_l/cave_r */
static void cave_at(int wy)
{
    int seg = wy >> 4;
    if (seg < 0) seg = 0;
    if (seg > 48) seg = 48;
    cave_l = cave_lut[seg];
    cave_r = cave_rut[seg];
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

/* ---------------- HUD ---------------- */
static int hud_score, hud_lives, hud_level, hud_o2w, hud_key;

static void hud_num(int x, int y, int w, unsigned int v, int digits)
{
    rect_fast(x, y, w, 5, COL_BLUE);
    draw_num(x, y, v, digits, COL_YELLOW);
}

static void draw_hud(int force)
{
    int i, w;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        {
            static const unsigned char lab[4][2] =
                {{2, 2}, {54, 2}, {2, 11}, {62, 11}};
            static const char *txt[4] =
                {"PONTOS", "NIVEL", "O2", "CHAVE"};
            int k;
            for (k = 0; k < 4; k++)
                draw_text(lab[k][0], lab[k][1], txt[k], COL_GREEN, 1);
        }
        hud_score = hud_lives = hud_level = hud_o2w = hud_key = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        hud_num(27, 2, 24, score, 6);
        mirror_score();
    }
    if (level != hud_level) {
        hud_level = level;
        hud_num(76, 2, 8, (unsigned int)level, 2);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(92, 2, 34, 5, COL_BLUE);
        for (i = 0; i < lives && i < 5; i++) {
            rect_fast(93 + i * 7, 3, 5, 2, COL_YELLOW);
            rect_fast(95 + i * 7, 2, 2, 1, COL_RED);
        }
    }
    w = oxygen >> 5;
    if (w > 44) w = 44;
    if (w != hud_o2w) {
        hud_o2w = w;
        rect_fast(11, 11, 46, 5, COL_GREEN);
        rect_fast(12, 12, 44, 3, COL_BLUE);
        if (w > 0)
            rect_fast(12, 12, w, 3,
                      oxygen < 280 ? COL_RED : COL_YELLOW);
    }
    if (has_key != hud_key) {
        hud_key = has_key;
        rect_fast(82, 11, 10, 5, COL_BLUE);
        if (has_key)
            draw_sprite(5, 87, 13, 0);
    }
}

/* ------------- fundo procedural (agua, rocha, portao) ----------- */
static void draw_bg_seg(int x, int sy, int w)
{
    int wy = cam_y + sy - HUD_H, x2 = x + w;
    if (wy < WATER_Y) {
        rect_fast(x, sy, w, 1, COL_YELLOW);       /* ceu */
        return;
    }
    rect_fast(x, sy, w, 1, wy == WATER_Y ? COL_GREEN : COL_BLUE);
    if (wy <= 44)
        return;
    cave_at(wy);
    if (x < cave_l)
        rect_fast(x, sy, (cave_l < x2 ? cave_l : x2) - x, 1,
                  COL_GREEN);
    if (x2 > cave_r)
        rect_fast(cave_r > x ? cave_r : x, sy,
                  x2 - (cave_r > x ? cave_r : x), 1, COL_GREEN);
    if (wy >= gate_y && wy < gate_y + 12) {       /* portao */
        if (!gate_open) {
            int gx0 = cave_l > x ? cave_l : x;
            int gx1 = cave_r < x2 ? cave_r : x2;
            if (gx1 > gx0) {
                rect_fast(gx0, sy, gx1 - gx0, 1,
                          wy == gate_y || wy == gate_y + 11 ?
                          COL_YELLOW : COL_RED);
            }
        } else {
            if (cave_l >= x && cave_l < x2)
                rect_fast(cave_l, sy, 2, 1, COL_RED);
            if (cave_r - 1 >= x && cave_r - 1 < x2)
                rect_fast(cave_r - 1, sy, 2, 1, COL_RED);
        }
    }
}

static void draw_playfield(void)
{
    unsigned char *vram = (unsigned char *)0x8000 + HUD_H * 32;
    int sy, wy = cam_y;
    memset(vram, 0xAA, 172 * 32);                 /* agua azul */
    if (cam_y < WATER_Y) {                        /* ceu + superficie */
        int rows = WATER_Y - cam_y;
        memset(vram, 0x55, (unsigned int)rows * 32U);
        memset(vram + rows * 32, 0x00, 32);
    }
    for (sy = HUD_H; sy < 192; sy++, wy++)
        if (wy > 44) {
            cave_at(wy);
            rect_fast(0, sy, cave_l, 1, COL_GREEN);
            rect_fast(cave_r, sy, 128 - cave_r, 1, COL_GREEN);
            if (wy >= gate_y && wy < gate_y + 12)
                draw_bg_seg(0, sy, 128);
        }
}

static void erase_box(int x, int y, int w, int h)
{
    if (x < 0) { w += x; x = 0; }
    if (y < HUD_H) { h -= HUD_H - y; y = HUD_H; }
    if (x + w > 128) w = 128 - x;
    if (y + h > 192) h = 192 - y;
    for (; h > 0; h--, y++)
        if (w > 0)
            draw_bg_seg(x, y, w);
}

/* rolagem: desloca a VRAM da area de jogo e repinta a faixa nova */
static void scroll_vram(int dy)
{
    unsigned char *vram = (unsigned char *)0x8000;
    int sy, n = dy > 0 ? dy : -dy;
    if (n > 171)
        n = 171;
    if (dy > 0)
        memmove(vram + HUD_H * 32, vram + (HUD_H + n) * 32,
                (unsigned int)(192 - HUD_H - n) * 32U);
    else
        memmove(vram + (HUD_H + n) * 32, vram + HUD_H * 32,
                (unsigned int)(192 - HUD_H - n) * 32U);
    for (sy = dy > 0 ? 192 - n : HUD_H;
         sy < (dy > 0 ? 192 : HUD_H + n); sy++)
        draw_bg_seg(0, sy, 128);
}

/* ---------------- entidades: apagar e desenhar ---------------- */
static void clear_drawn(void)
{
    draw_gen++;
}

static void erase_entities(int dy)
{
    struct obj *o;
    struct shot *s;
    int i;
    if (sub_drawn == draw_gen) {
        erase_box(sub_px - 10, sub_py - dy - 5, 21, 10);
        sub_drawn = 0;
    }
    for (o = objs, i = NOBJ; i > 0; i--, o++)
        if (o->drawn == draw_gen && (o->kind <= 2 || !o->on)) {
            erase_box(o->px - obj_w[o->kind] / 2 - 1,
                      (o->on ? o->py - dy
                             : o->y - cam_y + HUD_H) -
                      obj_h[o->kind] / 2 - 1,
                      obj_w[o->kind] + 2, obj_h[o->kind] + 2);
            o->drawn = 0;
        }
    for (s = shots, i = NSHOT + NESHOT; i > 0; i--, s++)
        if (s->drawn == draw_gen) {
            erase_box(s->px - 4, s->py - dy - 2, 9, 5);
            s->drawn = 0;
        }
    if (expl_drawn == draw_gen) {
        erase_box(expl_px, expl_py - dy, expl_pw, expl_pw);
        expl_drawn = 0;
    }
}

static void draw_entities(void)
{
    struct obj *o;
    struct shot *s;
    int i, sy;
    for (o = objs, i = NOBJ; i > 0; i--, o++)
        if (o->on) {
            sy = o->y - cam_y + HUD_H;
            if (sy > HUD_H - 10 && sy < 202) {
                draw_sprite(o->kind, o->x, sy,
                            o->kind == 1 && o->dir < 0);
                if (o->kind == 6 && o->hp < 3) {  /* rachaduras */
                    plot(o->x - 2, sy - 2, COL_RED);
                    plot(o->x - 1, sy + 1, COL_RED);
                    if (o->hp < 2) {
                        plot(o->x + 4, sy - 3, COL_RED);
                        plot(o->x + 3, sy + 2, COL_RED);
                    }
                }
                o->px = o->x;
                o->py = sy;
                o->drawn = draw_gen;
            }
        }
    for (s = shots, i = NSHOT + NESHOT; i > 0; i--, s++)
        if (s->on) {
            sy = s->y - cam_y + HUD_H;
            if (sy > HUD_H && sy < 192) {
                if (s->kind) {            /* bolha */
                    rect_fast(s->x - 1, sy - 1, 3, 3, COL_GREEN);
                    plot(s->x, sy, COL_BLUE);
                } else {                  /* torpedo */
                    rect_fast(s->x - 3, sy - 1, 7, 2, COL_YELLOW);
                    rect_fast(s->x + s->dir * 3 - 1, sy - 1, 2, 2,
                              COL_RED);
                }
                s->px = s->x;
                s->py = sy;
                s->drawn = draw_gen;
            }
        }
    if (expl_on) {
        int r = 3 + expl_t / 2;
        sy = expl_y - cam_y + HUD_H;
        rect_fast(expl_x - r, sy - r / 2, r * 2, r, COL_RED);
        rect_fast(expl_x - r / 2, sy - r / 4, r, r / 2, COL_YELLOW);
        expl_px = expl_x - r - 1;
        expl_py = sy - r / 2 - 1;
        expl_pw = r * 2 + 2;
        expl_drawn = draw_gen;
    }
    if (!sub_dead && (invuln == 0 || (frame_no & 4))) {
        sy = sub_y - cam_y + HUD_H;
        draw_sprite(0, sub_x, sy, facing < 0);
        plot(sub_x - facing * 10, sy + ((frame_no & 2) ? 2 : -2),
             COL_GREEN);                          /* helice */
        sub_px = sub_x;
        sub_py = sy;
        sub_drawn = draw_gen;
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

/* ---------------- geracao do nivel ---------------- */
static void gen_level(void)
{
    int seg, c, h, i, n;
    struct obj *o = objs;
    rng = 0xACE1U ^ (unsigned int)(level * 0x2545);
    c = 64;
    for (seg = 0; seg < 49; seg++) {
        if (seg < 3) {
            c = 64;
            h = 62;
        } else if (seg > 45) {
            c += (64 - c) / 2;
            h = 46;
        } else {
            c += rnd(17) - 8;
            if (c < 36) c = 36;
            if (c > 92) c = 92;
            h = 36 - (level < 7 ? level : 7) + rnd(9);
            if (h < 22) h = 22;
        }
        cave_lut[seg] = (unsigned char)(c - h < 2 ? 2 : c - h);
        cave_rut[seg] = (unsigned char)(c + h > 125 ? 125 : c + h);
    }
    gate_y = WORLD_H - 96;
    memset(objs, 0, sizeof(objs));
    memset(shots, 0, sizeof(shots));
    /* tipo, quantidade, y inicial, passo, margem x (0 = centro) */
    {
        static const unsigned char tab[5][5] = {
            {1, 0, 65, 0, 12},       /* criaturas (qtd. = n) */
            {3, 5, 80, 108, 10},     /* tesouros */
            {4, 6, 52, 96, 9},       /* cristais */
            {6, 3, 107, 165, 0},     /* barreiras */
            {5, 1, 227, 0, 11}       /* chave (y inicial x2) */
        };
        int g;
        n = 7 + level;
        if (n > 13) n = 13;
        creatures_alive = n;
        for (g = 0; g < 5; g++)
            for (i = 0; i < (g == 0 ? n : tab[g][1]); i++, o++) {
                int margin = tab[g][4], span;
                o->on = 1;
                o->kind = g == 0 && i % 3 == 2 ? 2 : tab[g][0];
                o->hp = o->kind == 1 ? 1 : o->kind == 2 ? 2 : 3;
                o->y = o->base_y = tab[g][2] * 2 +
                    i * (g == 0 ? 500 / n : tab[g][3]) + rnd(28);
                cave_at(o->y);
                if (margin) {
                    span = cave_r - cave_l - 2 * margin;
                    o->x = (unsigned char)(cave_l + margin +
                            rnd(span < 1 ? 1 : span));
                } else
                    o->x = (unsigned char)((cave_l + cave_r) / 2 +
                                           rnd(25) - 12);
                o->dir = rnd(2) ? 1 : -1;
                o->timer = 60 + rnd(90);
                if (i == 0 && o->kind == 3) {
                    treasure_x = o->x;
                    treasure_y = o->y;
                }
                if (i == 0 && o->kind == 6) {
                    barrier_idx = (unsigned char)(o - objs);
                    barrier_x = o->x;
                    barrier_y = o->y;
                }
                if (o->kind == 5) {
                    key_x = o->x;
                    key_y = o->y;
                }
            }
        creature0_x = objs[0].x;
        creature0_y = objs[0].y;
    }
}

static void setup_level(void)
{
    gen_level();
    has_key = gate_open = 0;
    oxygen_max = 1500 - level * 40;
    if (oxygen_max < 1000) oxygen_max = 1000;
    oxygen = oxygen_max;
    sub_x = 64;
    sub_y = 48;
    facing = 1;
    cam_y = 0;
    invuln = 60;
    fire_cooldown = level_end_timer = expl_on = sub_dead = 0;
    banner = 32;
    banner_kind = banner_drawn = 0;
    force_redraw = 1;
    clear_drawn();
}

static void draw_banner(void)
{
    if (banner_kind == 0) {
        draw_text_c(66, "NIVEL", COL_RED, 2);
        draw_text_c(64, "NIVEL", COL_YELLOW, 2);
        draw_num(60, 78, (unsigned int)level, 2, COL_YELLOW);
        draw_text_c(88, "MERGULHE!", COL_GREEN, 1);
    } else
        draw_text_c(72, banner_kind == 1 ? "PORTAO ABERTO!" :
                    "CAMARA DO TESOURO!", COL_YELLOW, 1);
}

static int barrier_hit(int x, int y)
{
    struct obj *o;
    int i;
    for (o = objs + barrier_idx, i = 3; i > 0; i--, o++)
        if (o->on &&
            x > o->x - 16 && x < o->x + 16 &&
            y > o->y - 9 && y < o->y + 9)
            return 1;
    return 0;
}

/* um passo de jogo (~1/30 s); devolve 1 se o submarino morreu */
static int update_step(int input)
{
    struct obj *o;
    struct shot *s;
    int i, target, diff;
    if (level_end_timer > 0) {
        if (--level_end_timer == 0) {
            level++;
            setup_level();
        }
        return 0;
    }
    if (input & MOVE_LEFT) {
        facing = -1;
        if (!barrier_hit(sub_x - 2, sub_y)) sub_x -= 2;
    }
    if (input & MOVE_RIGHT) {
        facing = 1;
        if (!barrier_hit(sub_x + 2, sub_y)) sub_x += 2;
    }
    if ((input & MOVE_UP) && !barrier_hit(sub_x, sub_y - 2))
        sub_y -= 2;
    if ((input & MOVE_DOWN) && !barrier_hit(sub_x, sub_y + 2))
        sub_y += 2;
    if (sub_y < 38) sub_y = 38;
    if (sub_y > WORLD_H - 30) sub_y = WORLD_H - 30;
    cave_at(sub_y);
    if (sub_y > 52) {
        if (sub_x < cave_l + 9) sub_x = cave_l + 9;
        if (sub_x > cave_r - 9) sub_x = cave_r - 9;
    } else {
        if (sub_x < 12) sub_x = 12;
        if (sub_x > 116) sub_x = 116;
    }
    /* portao: a chave abre ao encostar; fechado, bloqueia */
    if (!gate_open && has_key &&
        sub_y > gate_y - 30 && sub_y < gate_y + 24) {
        gate_open = 1;
        has_key = 0;
        add_score(200);
        banner = 32;
        banner_kind = 1;
        banner_drawn = 0;
        force_redraw = 1;
        sfx_start(5);
    }
    if (!gate_open) {
        if (sub_y > gate_y - 10 && sub_y < gate_y + 6)
            sub_y = gate_y - 10;
        else if (sub_y >= gate_y + 6 && sub_y < gate_y + 22)
            sub_y = gate_y + 22;
    }
    /* torpedo */
    if (fire_cooldown > 0)
        fire_cooldown--;
    if ((input & MOVE_FIRE) && fire_cooldown == 0)
        for (s = shots, i = NSHOT; i > 0; i--, s++)
            if (!s->on) {
                s->on = 1;
                s->kind = 0;
                s->dir = (signed char)facing;
                s->x = (unsigned char)(sub_x + facing * 10);
                s->y = sub_y;
                shots_fired++;
                fire_cooldown = 9;
                sfx_start(1);
                break;
            }
    for (s = shots, i = NSHOT + NESHOT; i > 0; i--, s++)
        if (s->on) {
            int j;
            s->x = (unsigned char)(s->x + s->dir * (s->kind ? 2 : 4));
            cave_at(s->y);
            if (s->x < cave_l + 2 || s->x > cave_r - 2 ||
                s->x < 4 || s->x > 124)
                s->on = 0;
            else if (s->kind) {          /* bolha */
                if (invuln == 0 && s->x > sub_x - 8 &&
                    s->x < sub_x + 8 && s->y > sub_y - 6 &&
                    s->y < sub_y + 6)
                    return 1;
            } else if (!gate_open && s->y >= gate_y &&
                     s->y < gate_y + 12) {
                s->on = 0;
                sfx_start(8);
            } else
                for (o = objs, j = NOBJ; j > 0; j--, o++) {
                    if (!o->on || o->kind > 2 && o->kind < 6)
                        continue;
                    if (s->x > o->x - obj_w[o->kind] / 2 - 2 &&
                        s->x < o->x + obj_w[o->kind] / 2 + 2 &&
                        s->y > o->y - obj_h[o->kind] / 2 - 2 &&
                        s->y < o->y + obj_h[o->kind] / 2 + 2) {
                        s->on = 0;
                        if (--o->hp <= 0) {
                            o->on = 0;
                            start_explosion(o->x, o->y);
                            if (o->kind == 6) {
                                barriers_destroyed++;
                                add_score(50);
                            } else {
                                kills++;
                                add_score(o->kind == 2 ? 200 : 100);
                            }
                            sfx_start(2);
                        } else
                            sfx_start(8);
                        break;
                    }
                }
        }
    /* criaturas e coletas */
    creatures_alive = 0;
    creature0_x = -1;
    for (o = objs, i = NOBJ; i > 0; i--, o++) {
        int hw, hh, hit;
        if (!o->on)
            continue;
        hw = obj_w[o->kind] / 2 + 5;
        hh = obj_h[o->kind] / 2 + 4;
        hit = sub_x > o->x - hw && sub_x < o->x + hw &&
              sub_y > o->y - hh && sub_y < o->y + hh;
        if (o->kind <= 2) {
            creatures_alive++;
            if (creature0_x < 0) {
                creature0_x = o->x;
                creature0_y = o->y;
            }
            cave_at(o->y);
            if (o->kind == 1)
                o->x = (unsigned char)(o->x + o->dir *
                        (level >= 3 && (frame_no & 1) ? 2 : 1));
            else {
                int ph = (frame_no >> 2) & 15;
                o->y = o->base_y + (ph < 8 ? ph - 4 : 12 - ph);
                if ((frame_no & 3) == 0)
                    o->x = (unsigned char)(o->x + o->dir);
                if (o->timer > 0)
                    o->timer--;
                else if (o->y > sub_y - 70 && o->y < sub_y + 70 &&
                         o->x > sub_x - 64 && o->x < sub_x + 64) {
                    int j;
                    struct shot *b;
                    o->timer = 150 + rnd(90) - level * 6;
                    if (o->timer < 80) o->timer = 80;
                    for (b = shots + NSHOT, j = NESHOT; j > 0; j--, b++)
                        if (!b->on) {
                            b->on = 1;
                            b->kind = 1;
                            b->dir = sub_x >= o->x ? 1 : -1;
                            b->x = o->x;
                            b->y = o->y;
                            break;
                        }
                }
            }
            if (o->x < cave_l + 9) {
                o->x = (unsigned char)(cave_l + 9);
                o->dir = 1;
            }
            if (o->x > cave_r - 9) {
                o->x = (unsigned char)(cave_r - 9);
                o->dir = -1;
            }
            if (invuln == 0 && hit)
                return 1;
        } else if (o->kind < 6 && hit) {
            o->on = 0;
            if (o->kind == 3) {
                treasures++;
                add_score(250);
            } else if (o->kind == 4) {
                crystals++;
                add_score(150);
            } else {
                has_key = 1;
                add_score(100);
            }
            sfx_start(3);
        }
    }
    /* oxigenio: recarrega na superficie, gasta no mergulho */
    if (sub_y < 54) {
        oxygen += 18;
        if (oxygen > oxygen_max) oxygen = oxygen_max;
    } else {
        oxygen--;
        if (level >= 4 && (frame_no & 1))
            oxygen--;
        if (oxygen < 280 && oxygen > 0 && (frame_no % 30) == 0)
            sfx_start(8);
        if (oxygen <= 0) {
            oxygen = 0;
            return 1;
        }
    }
    /* camara do tesouro: fim do nivel */
    if (gate_open && sub_y > WORLD_H - 52) {
        levels_done++;
        add_score(500U + (unsigned int)(oxygen / 10));
        banner = 45;
        banner_kind = 2;
        banner_drawn = 0;
        level_end_timer = 80;
        sfx_start(5);
        return 0;
    }
    /* camera segue o submarino (salta se estiver longe) */
    target = sub_y - 86;
    if (target < 0) target = 0;
    if (target > WORLD_H - 172) target = WORLD_H - 172;
    diff = target - cam_y;
    if (diff > 110 || diff < -110) {
        cam_y = target;
        force_redraw = 1;
    } else if (diff > 3)
        cam_y += 3;
    else if (diff < -3)
        cam_y -= 3;
    else
        cam_y = target;
    if (expl_on && ++expl_t > 14)
        expl_on = 0;
    if (invuln > 0)
        invuln--;
    return 0;
}

static void death_animation(void)
{
    int i;
    sub_dead = 1;
    start_explosion(sub_x, sub_y);
    sfx_start(4);
    for (i = 0; i < 42; i++) {
        erase_entities(0);
        if (expl_on && ++expl_t > 20)
            expl_on = 0;
        draw_entities();
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static int play_game(void)
{
    unsigned int last_ticks = ticks;
    score = 0;
    lives = 3;
    level = 1;
    kills = treasures = crystals = barriers_destroyed = 0;
    shots_fired = levels_done = 0;
    next_extra = 10000U;
    setup_level();
    while (lives > 0) {
        int input, dt, step, died = 0, old_cam;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks + 6U) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        old_cam = cam_y;
        for (step = 0; step < dt && !died; step++)
            died = update_step(input);
        if (died) {
            lives--;
            draw_hud(0);
            death_animation();
            if (lives <= 0)
                return 0;
            /* renasce na superficie, com ar; chave e portao ficam */
            memset(shots, 0, sizeof(shots));
                    sub_x = 64;
            sub_y = 48;
            oxygen = oxygen_max;
            invuln = 90;
            sub_dead = 0;
            cam_y = 0;
            clear_drawn();
            draw_playfield();
            draw_hud(1);
            last_ticks = ticks;
            continue;
        }
        if (force_redraw) {
            force_redraw = 0;
            clear_drawn();
            draw_playfield();
            draw_hud(1);
        } else {
            if (cam_y != old_cam)
                scroll_vram(cam_y - old_cam);
            erase_entities(cam_y - old_cam);
        }
        draw_entities();
        if (banner > 0) {
            if (!banner_drawn) {
                draw_banner();
                banner_drawn = 1;
            }
            if (banner <= dt) {
                banner = 0;
                banner_drawn = 0;
                clear_drawn();
                force_redraw = 1;
            } else
                banner -= dt;
        }
        draw_hud(0);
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
    static const unsigned char demo[5][3] = {
        {1, 30, 96}, {2, 98, 92}, {3, 34, 122},
        {4, 94, 124}, {5, 64, 118}
    };
    int i;
    score = 0;
    lives = 3;
    level = 1;
    has_key = gate_open = 0;
    oxygen_max = oxygen = 1460;
    sub_x = 64;
    sub_y = 48;
    gen_level();
    cam_y = 150;
    clear_drawn();
    draw_playfield();
    draw_hud(1);
    shadow_text(34, "SUBTERRANEA", 2);
    draw_sprite(0, 64, 74, 0);
    for (i = 0; i < 5; i++)
        draw_sprite(demo[i][0], demo[i][1], demo[i][2], 0);
    rect_fast(4, 134, 120, 40, COL_BLUE);
    {
        static const char *lines[4] = {
            "CHAVE ABRE O PORTAO", "VOLTE AO AR NA SUPERFICIE",
            "O P Q A MOVE  M TORPEDO", "MARCELO COELHO SILVA"
        };
        for (i = 0; i < 4; i++)
            draw_text_c(138 + i * 9, lines[i],
                        i == 3 ? COL_YELLOW : COL_GREEN, 1);
    }
    if (hi_score > 0) {
        draw_text(30, 178, "RECORDE", COL_GREEN, 1);
        draw_num(62, 178, hi_score, 6, COL_YELLOW);
    }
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
            erase_box(8, 184, 112, 8);
            if ((frame_no >> 4) & 1)
                draw_text_c(185, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 56, 100, 76, COL_GREEN);
    rect_fast(16, 58, 96, 72, COL_BLUE);
    shadow_text(64, "FIM DE JOGO", 2);
    {
        static const char *lab[3] = {"PONTOS", "NIVEL", "RECORDE"};
        unsigned int val[3];
        int k;
        val[0] = score;
        val[1] = (unsigned int)level;
        val[2] = hi_score;
        for (k = 0; k < 3; k++) {
            draw_text(26, 90 + k * 10, lab[k], COL_GREEN, 1);
            draw_num(56, 90 + k * 10, val[k], k == 1 ? 2 : 6,
                     COL_YELLOW);
        }
    }
    if (score >= hi_score && score > 0)
        draw_text_c(120, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(130, "FOGO VOLTA", COL_GREEN, 1);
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
    memset((void *)page, 0xFF, 256);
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

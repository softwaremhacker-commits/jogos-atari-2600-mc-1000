/*
 * TUTANKHAM MC-1000 - conversao homebrew p/ CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da tumba (versao Atari 2600,
 * Parker Bros.): explorar camaras com rolagem horizontal, tiro
 * so na horizontal, chave que abre a porta trancada da saida,
 * tesouros, monstros que saem dos buracos e perseguem pelos
 * corredores, bomba-relampago (flash) limitada que limpa a tela
 * e a saida para a camara seguinte, em sequencia com dificuldade
 * crescente. Nenhum codigo, grafico ou som do cartucho original
 * foi copiado; camaras, desenhos e sons sao originais, feitos
 * para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Montezuma MC-1000): modo de jogo do MC-1000 (fita -subtype=
 * gaming/TLOAD, pagina 0x0100 reinicializada, placar espelhado,
 * IRQ da ROM nao encadeada), MC6847 em CG6, desenho incremental
 * com save-under (a cena so redesenha na rolagem/transicao),
 * matriz direta pelo AY-3-8910 (reg7 reescrito a cada varredura),
 * modo de entrada escolhido por quem comeca (fogo = joystick,
 * M/espaco = teclado; Q e o "baixo" do joystick 1) e IRQ propria
 * de 368 Hz com dt compensado.
 *
 * Video CG6 (128x192, 4 cores, CSS=0: verde/amarelo/azul/
 * vermelho), porta 0x80 = 0x98, VRAM em 0x8000. CG6 e o modo
 * certo aqui, e nao o RG6/HGR (256x192, 2 cores): chave, porta,
 * tesouro, bomba-relampago, buracos e os quatro monstros se
 * distinguem por cor sobre o chao azul da tumba, e a parede de
 * pedra amarela com argamassa vermelha pede as 4 cores; em
 * 2 cores esses elementos se confundiriam e a leitura da camara
 * - que e a mecanica central - se perderia.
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

#define HUD_H       16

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
    {'A', {2,5,7,5,5}}, {'B', {6,5,6,5,6}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'L', {4,4,4,4,7}},
    {'M', {5,7,5,5,5}}, {'N', {5,7,7,5,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'X', {5,5,2,5,5}}, {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}}, {'-', {0,0,7,0,0}}, {'+', {0,2,7,2,0}}, {'!', {2,2,2,0,2}}, {'U', {5,5,5,5,7}},
    {'J', {7,1,1,5,2}}, {'K', {5,5,6,5,5}},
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
    char buf[8];  /* 6 digitos + terminador, sem estourar */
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
static unsigned char input_fire_joy, input_fire_key;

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
    input_fire_key = (scan_line(0xDF) & 0x02) ||       /* M */
                     (scan_line(0xEF) & 0x08);         /* espaco */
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
    while ((int)(ticks - next_frame) < 0 && ++guard < 20000U)
        ;
    if (guard >= 20000U)
        next_frame = ticks;
}


/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: respingo/queda.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
#define AY_MIXER 0x5C

static signed char sfx_frames, sfx_kind; /*1 pulo 2 item 3 queda 4 morte 5 golpe 6 fogo 7 nivel 8 chave/porta/amuleto*/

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
    {
        int i;
        for (i = 0; i < 3; i++)
            ay_tone(i, 0, 0);
    }
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static const unsigned char sfx_len[9] =
    {0, 10, 36, 16, 40, 8, 22, 60, 24};

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_len[kind];
}

static void sfx_tick(int dt)
{
    int elapsed, period;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        sound_off();
        return;
    }
    elapsed = sfx_len[sfx_kind] - sfx_frames;
    switch (sfx_kind) {
    case 1: period = 240 - elapsed * 18; break;         /* pulo */
    case 2: period = 191 - (elapsed / 9) * 32; break;   /* item */
    case 3: period = 172 + elapsed * 8; break;          /* queda */
    case 4: period = 100 + elapsed * 14; break;         /* morte */
    case 5: period = 700; break;                        /* golpe */
    case 6:                                             /* fogo */
        ay_noise(8, 12);
        period = 400;
        break;
    case 8: period = 143 - (elapsed / 6) * 24; break;   /* chave */
    default: period = 255 - (elapsed / 12) * 40; break; /* nivel */
    }
    ay_tone(0, period, 11);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int hero_x, hero_y;             /* mundo: x 0..319, y 0..159 */
int cam_x;
int chamber;                    /* 0..3 */
int level;
unsigned int score;
int lives;
int keys_held;
int doors_open;
int treasures_found;
int flash_count;
int shots_fired;
int kills;
int deaths_count;
int monsters_alive;
int monster0_x, monster0_y;
int invuln;

static unsigned int hi_score;
static signed char facing;
static int frame_no;
static int drawn_chamber, drawn_cam;
static unsigned char scene_dirty;
static int start_x, start_y;
static int spawn_timer, spawn_count, hole_next;
static int flash_timer;
static unsigned int next_extra;
static unsigned char run_anim;

/* ---------------- as camaras: 20x10 celulas de 16 px ------------- */
/* # parede  P inicio  K chave  D porta trancada  E saida
 * T tesouro  F bomba-relampago  H buraco (monstros)  . chao
 * A porta e a unica passagem para a saida; a chave fica antes. */
#define COLS 20
#define ROWS 10
#define NCHAM 4
static const char chambers[NCHAM][ROWS][COLS] = {
    {
    "####################",
    "#P....#......#.##.T#",
    "#.....#..H...#.##..#",
    "#..#.....#####.##..#",
    "#..#.###.......##..#",
    "#..#...#.#####..DE.#",
    "#K.###.#.....#.##..#",
    "#....#.#.###.#.##T.#",
    "#H...#...#...T.##..#",
    "####################"
    },
    {
    "####################",
    "#P..#.....#....##..#",
    "#...#.##..#..H.##T.#",
    "#.###.##..####.##..#",
    "#.....##.....#.##..#",
    "#.#####..###....DE.#",
    "#T....#..#...#.##..#",
    "#.##K.#..#.###.##..#",
    "#H...F#..#.....##..#",
    "####################"
    },
    {
    "####################",
    "#P....#....#.T.##.T#",
    "#.##..#..H.#.#.##..#",
    "#.##.####..#.#.##..#",
    "#..............##..#",
    "####.#.##.##....DE.#",
    "#K...#.....#...##..#",
    "#.######.#.##..##..#",
    "#H....F#.#...H.##..#",
    "####################"
    },
    {
    "####################",
    "#P.#......#....##.T#",
    "#..#.####.#.##.##..#",
    "#.##.#..#.#..#.##..#",
    "#....#..#....#.##..#",
    "#.####..#####...DE.#",
    "#K..........#..##..#",
    "#.##.#####..#.###..#",
    "#H..T#....H.#F.##..#",
    "####################"
    }
};
static unsigned char grid[ROWS][COLS];
static unsigned char hole_x[4], hole_y[4], n_holes;

#define MAXM 4
static int mon_x[MAXM], mon_y[MAXM];
static unsigned char mon_on[MAXM], mon_type[MAXM], mon_acc[MAXM];
static unsigned char bullet_on;
static int bullet_x, bullet_y, bullet_vx, bullet_range;

static void add_score(int points)
{
    score = (unsigned int)((int)score + points);
    if (score > 60000U)                 /* placar de 16 bits */
        score = 60000U;
    if (score >= next_extra && lives < 5) {
        lives++;
        next_extra += 10000U;
        sfx_start(7);
    }
}

static char cell_at(int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= COLS || cy >= ROWS)
        return '#';
    return (char)grid[cy][cx];
}

static int box_solid(int x, int y, int w, int h)
{
    int cx, cy;
    for (cy = y >> 4; cy <= (y + h - 1) >> 4; cy++)
        for (cx = x >> 4; cx <= (x + w - 1) >> 4; cx++) {
            char c = cell_at(cx, cy);
            if (c == '#' || c == 'D')
                return 1;
        }
    return 0;
}

/* ---------------- HUD ---------------- */
static int hud_score;
static unsigned char hud_labels_done;
static signed char hud_lives, hud_chamber, hud_level, hud_flash,
                   hud_keys;

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score / 100 > 255 ? 255 : score / 100);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
}

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_YELLOW);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(2, 9, "VIDAS", COL_GREEN, 1);
        draw_text(62, 2, "CAMARA", COL_GREEN, 1);
        draw_text(62, 9, "FLASH", COL_GREEN, 1);
        hud_score = -1;
        hud_lives = hud_chamber = hud_level = hud_flash =
            hud_keys = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 24, 5, COL_BLUE);
        draw_num(28, 2, score, 6, COL_YELLOW);
        mirror_score();
    }
    if (lives != hud_lives) {
        hud_lives = (signed char)lives;
        rect_fast(28, 9, 30, 5, COL_BLUE);
        for (i = 0; i < lives && i < 5; i++) {
            rect_fast(28 + i * 6, 9, 4, 2, COL_RED);
            rect_fast(28 + i * 6, 11, 4, 3, COL_GREEN);
        }
    }
    if (chamber != hud_chamber || level != hud_level) {
        hud_chamber = (signed char)chamber;
        hud_level = (signed char)level;
        rect_fast(88, 2, 16, 5, COL_BLUE);
        draw_num(88, 2, chamber + 1, 1, COL_YELLOW);
        draw_text(93, 2, "-", COL_YELLOW, 1);
        draw_num(97, 2, level, 2, COL_YELLOW);
    }
    if (flash_count != hud_flash || keys_held != hud_keys) {
        hud_flash = (signed char)flash_count;
        hud_keys = (signed char)keys_held;
        rect_fast(88, 9, 38, 5, COL_BLUE);
        for (i = 0; i < flash_count && i < 5; i++) {
            rect_fast(88 + i * 6, 9, 3, 2, COL_YELLOW);
            rect_fast(89 + i * 6, 11, 2, 3, COL_YELLOW);
        }
        if (keys_held > 0) {           /* chave carregada */
            rect_fast(117, 9, 4, 4, COL_YELLOW);
            rect_fast(118, 10, 2, 2, COL_BLUE);
            rect_fast(120, 12, 4, 1, COL_YELLOW);
        }
    }
}

/* ---------------- desenho da camara (so na rolagem/transicao) ---- */
/* cam_x e multiplo de 8 e a celula tem 16 px: sx e multiplo de 8,
 * logo a celula cai alinhada em bytes da VRAM (4 bytes por linha).
 * Parede, chao e porta sao copiados em assembly de padroes de
 * 16 linhas x 4 bytes: a cena inteira redesenha em poucos ms na
 * rolagem. Os detalhes dos itens (poucas celulas) vao em C. */
static void draw_cells_asm(int cam, unsigned char *grid,
                           int cx0, int n);
static void shift_play_asm(int dir);
#asm
_draw_cells_asm:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+10)        ; cam_x (0..192, multiplo de 8)
    ld (dc_cam),a
    ld l,(ix+8)         ; grid
    ld h,(ix+9)
    ld (dc_grid),hl
    ld a,(ix+6)         ; primeira celula
    ld (dc_cx0),a
    ld a,(ix+4)         ; quantas celulas por linha
    ld (dc_n0),a
    pop ix
    xor a
    ld (dc_cy),a
dc_row:
    ld a,(dc_cx0)
    ld (dc_cx),a
    ld a,(dc_n0)
    ld (dc_n),a
dc_cell:
    ; ch = grid[cy*20 + cx]
    ld a,(dc_cy)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl           ; cy*4
    ld e,l
    ld d,h
    add hl,hl
    add hl,hl           ; cy*16
    add hl,de           ; cy*20
    ld a,(dc_cx)
    ld e,a
    ld d,0
    add hl,de
    ld de,(dc_grid)
    add hl,de
    ld a,(hl)
    ld (dc_ch),a
    ; bc = cx*4 - cam/4  (byte da VRAM, -2..30)
    ld a,(dc_cx)
    add a,a
    add a,a
    ld b,a
    ld a,(dc_cam)
    srl a
    srl a
    ld c,a
    ld a,b
    sub c
    ld (dc_bc),a
    ; dst = $8200 + cy*512 + (bc<0 ? 0 : bc)
    ld a,(dc_cy)
    add a,a
    ld d,a
    ld e,0
    ld hl,$8200
    add hl,de
    ld a,(dc_bc)
    bit 7,a
    jr nz,dc_dst_ok
    ld e,a
    ld d,0
    add hl,de
dc_dst_ok:
    ld (dc_dst),hl
    ; padrao pela celula
    ld a,(dc_ch)
    cp '#'
    jr nz,dc_not_wall
    ld a,4
    ld (dc_stride),a
    ld hl,dc_wall
    jr dc_pat_ok
dc_not_wall:
    cp 'D'
    jr nz,dc_not_door
    xor a
    ld (dc_stride),a
    ld hl,dc_door
    jr dc_pat_ok
dc_not_door:
    xor a
    ld (dc_stride),a
    ld hl,dc_floor
dc_pat_ok:
    ld de,(dc_dst)
    ld bc,$FFFF
    ld a,16
    ld (dc_rows),a
    ld a,(dc_bc)
    cp -2
    jp z,dc_copy_left
    cp 30
    jp z,dc_copy_right
dc_copy_full:
    ldi
    ldi
    ldi
    ldi
    ex de,hl
    ld bc,28
    add hl,bc
    ex de,hl
    ld a,(dc_stride)
    or a
    jr nz,dc_full_next
    ld bc,-4
    add hl,bc
dc_full_next:
    ld bc,$FFFF
    ld a,(dc_rows)
    dec a
    ld (dc_rows),a
    jr nz,dc_copy_full
    jp dc_cell_done
dc_copy_left:
    inc hl
    inc hl
    ldi
    ldi
    ex de,hl
    ld bc,30
    add hl,bc
    ex de,hl
    ld a,(dc_stride)
    or a
    jr nz,dc_left_next
    ld bc,-4
    add hl,bc
dc_left_next:
    ld bc,$FFFF
    ld a,(dc_rows)
    dec a
    ld (dc_rows),a
    jr nz,dc_copy_left
    jp dc_cell_done
dc_copy_right:
    ldi
    ldi
    inc hl
    inc hl
    ex de,hl
    ld bc,30
    add hl,bc
    ex de,hl
    ld a,(dc_stride)
    or a
    jr nz,dc_right_next
    ld bc,-4
    add hl,bc
dc_right_next:
    ld bc,$FFFF
    ld a,(dc_rows)
    dec a
    ld (dc_rows),a
    jr nz,dc_copy_right
dc_cell_done:
    ld a,(dc_cx)
    inc a
    ld (dc_cx),a
    ld a,(dc_n)
    dec a
    ld (dc_n),a
    jp nz,dc_cell
    ld a,(dc_cy)
    inc a
    ld (dc_cy),a
    cp 10
    jp nz,dc_row
    ret
dc_cam: db 0
dc_cy: db 0
dc_cx: db 0
dc_n: db 0
dc_ch: db 0
dc_bc: db 0
dc_rows: db 0
dc_stride: db 0
dc_cx0: db 0
dc_n0: db 0
dc_grid: dw 0
dc_dst: dw 0
dc_pat: dw 0
dc_wall:
    db $55,$55,$5D,$55
    db $55,$55,$5D,$55
    db $55,$55,$5D,$55
    db $55,$55,$5D,$55
    db $55,$55,$5D,$55
    db $FF,$FF,$FF,$FF
    db $55,$75,$55,$55
    db $55,$75,$55,$55
    db $55,$75,$55,$55
    db $55,$75,$55,$55
    db $55,$75,$55,$55
    db $FF,$FF,$FF,$FF
    db $55,$55,$5D,$55
    db $55,$55,$5D,$55
    db $55,$55,$5D,$55
    db $55,$55,$5D,$55
dc_floor:
    db $AA,$AA,$AA,$AA
dc_door:
    db $FE,$BF,$FE,$BF
#endasm

/* Desloca a area de jogo 8 px (2 bytes) para a rolagem: dir>0 a
 * camera avancou (conteudo p/ esquerda), dir<0 voltou. O HUD
 * (linhas 0..15) nao se move. So a coluna nova e desenhada. */
#asm
_shift_play_asm:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; dir
    ld (sh_dir),a
    pop ix
    ld hl,$8200         ; linha 16 da VRAM
    ld a,176
    ld (sh_rows),a
sh_row:
    push hl
    ld a,(sh_dir)
    bit 7,a
    jr nz,sh_right
    ld d,h
    ld e,l
    inc hl
    inc hl
    ld bc,30
    ldir
    jr sh_next
sh_right:
    ld bc,31
    add hl,bc
    ld d,h
    ld e,l
    dec hl
    dec hl
    ld bc,30
    lddr
sh_next:
    pop hl
    ld de,32
    add hl,de
    ld a,(sh_rows)
    dec a
    ld (sh_rows),a
    jr nz,sh_row
    ret
sh_dir: db 0
sh_rows: db 0
#endasm

/* detalhes dos itens sobre o chao ja desenhado pelo assembly */
static void draw_item_cell(int cx, int cy)
{
    int sx = cx * 16 - cam_x;
    int sy = HUD_H + cy * 16;
    char c = cell_at(cx, cy);
    if (c == 'D') {                     /* fechadura da porta */
        rect_fast(sx + 6, sy + 6, 5, 5, COL_YELLOW);
        rect_fast(sx + 8, sy + 8, 1, 2, COL_BLUE);
    } else if (c == 'E') {              /* saida */
        rect_fast(sx + 2, sy + 1, 12, 15, COL_GREEN);
        rect_fast(sx + 5, sy + 4, 6, 12, COL_BLUE);
        rect_fast(sx + 7, sy + 1, 2, 3, COL_YELLOW);
    } else if (c == 'H') {              /* buraco */
        rect_fast(sx + 2, sy + 9, 12, 6, COL_RED);
        rect_fast(sx + 4, sy + 10, 8, 4, COL_BLUE);
        rect_fast(sx + 3, sy + 8, 10, 1, COL_YELLOW);
    } else if (c == 'K') {              /* chave */
        rect_fast(sx + 3, sy + 3, 6, 6, COL_YELLOW);
        rect_fast(sx + 5, sy + 5, 2, 2, COL_BLUE);
        rect_fast(sx + 8, sy + 5, 6, 2, COL_YELLOW);
        rect_fast(sx + 11, sy + 7, 2, 3, COL_YELLOW);
        rect_fast(sx + 13, sy + 7, 1, 2, COL_YELLOW);
    } else if (c == 'T') {              /* tesouro */
        rect_fast(sx + 2, sy + 7, 12, 7, COL_RED);
        rect_fast(sx + 2, sy + 5, 12, 3, COL_YELLOW);
        rect_fast(sx + 7, sy + 5, 2, 9, COL_GREEN);
        rect_fast(sx + 7, sy + 8, 2, 2, COL_YELLOW);
    } else if (c == 'F') {              /* bomba-relampago */
        rect_fast(sx + 8, sy + 2, 4, 4, COL_YELLOW);
        rect_fast(sx + 6, sy + 6, 4, 4, COL_YELLOW);
        rect_fast(sx + 4, sy + 10, 4, 4, COL_GREEN);
    }
}

#define NSAVE 6
static unsigned char buf_mon0[40], buf_mon1[40], buf_mon2[40],
                     buf_mon3[40], buf_bullet[8], buf_hero[56];
static unsigned char *save_buf[NSAVE] = {
    buf_mon0, buf_mon1, buf_mon2, buf_mon3, buf_bullet, buf_hero
};
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_on[NSAVE];

static void save_under(int slot, int x, int y, int h)
{
    int bx = x >> 2, r;
    unsigned char *dst = save_buf[slot];
    const unsigned char *src;
    if (bx < 0) bx = 0;
    if (bx > 28) bx = 28;
    save_bx[slot] = (unsigned char)bx;
    save_y[slot] = (unsigned char)y;
    save_h[slot] = (unsigned char)h;
    save_on[slot] = 1;
    src = (const unsigned char *)(0x8000 + y * 32 + bx);
    for (r = 0; r < h; r++, src += 28) {
        *dst++ = *src++;
        *dst++ = *src++;
        *dst++ = *src++;
        *dst++ = *src++;
    }
}

static void restore_under(int slot)
{
    int r;
    unsigned char *dst;
    const unsigned char *src = save_buf[slot];
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    dst = (unsigned char *)(0x8000 + save_y[slot] * 32 + save_bx[slot]);
    for (r = 0; r < save_h[slot]; r++, dst += 28) {
        *dst++ = *src++;
        *dst++ = *src++;
        *dst++ = *src++;
        *dst++ = *src++;
    }
}

static void erase_entities(void)
{
    int slot;
    for (slot = NSAVE - 1; slot >= 0; slot--)
        restore_under(slot);
}

static void draw_scene(void)
{
    int cx, cy;
    if (!hud_labels_done) {
        draw_hud(1);
        hud_labels_done = 1;
    }
    rect_fast(0, 176, 128, 16, COL_BLUE);   /* faixa inferior */
    rect_fast(0, 176, 128, 1, COL_YELLOW);
    draw_cells_asm(cam_x, &grid[0][0], cam_x >> 4, 9);
    for (cy = 0; cy < ROWS; cy++)
        for (cx = cam_x >> 4; cx <= (cam_x + 127) >> 4; cx++) {
            char c = cell_at(cx, cy);
            if (c == 'D' || c == 'E' || c == 'H' || c == 'K' ||
                c == 'T' || c == 'F')
                draw_item_cell(cx, cy);
        }
    save_on[0] = save_on[1] = save_on[2] = save_on[3] =
        save_on[4] = save_on[5] = 0;
    drawn_cam = cam_x;
    drawn_chamber = chamber;
    scene_dirty = 0;
}


/* rolagem de um passo (8 px): desloca a VRAM e desenha so a
 * coluna que entrou; devolve 0 se precisa da cena inteira */
static int draw_scroll_step(void)
{
    int dir = cam_x - drawn_cam;
    int cx, cy;
    if (dir != 8 && dir != -8)
        return 0;
    shift_play_asm(dir);
    cx = dir > 0 ? (cam_x + 127) >> 4 : cam_x >> 4;
    draw_cells_asm(cam_x, &grid[0][0], cx, 1);
    for (cy = 0; cy < ROWS; cy++) {
        char c = cell_at(cx, cy);
        if (c == 'D' || c == 'E' || c == 'H' || c == 'K' ||
            c == 'T' || c == 'F')
            draw_item_cell(cx, cy);
    }
    drawn_cam = cam_x;
    return 1;
}

/* ---------------- entidades ---------------- */
static void draw_hero(void)
{
    int sx = hero_x - cam_x;
    int sy = HUD_H + hero_y;
    int leg = run_anim && ((frame_no >> 2) & 1);
    if (sx < -14 || sx >= 128)
        return;
    if (invuln > 0 && ((frame_no >> 2) & 1))
        return;                         /* piscada pos-morte */
    save_under(5, sx - 2, sy, 14);
    rect_fast(sx + 1, sy, 8, 2, COL_RED);       /* chapeu */
    rect_fast(sx, sy + 2, 10, 1, COL_RED);
    rect_fast(sx + 2, sy + 3, 6, 3, COL_YELLOW);/* rosto */
    rect_fast(sx + (facing > 0 ? 6 : 3), sy + 4, 1, 1, COL_BLUE);
    rect_fast(sx + 2, sy + 6, 6, 4, COL_GREEN); /* camisa */
    if (facing > 0) {                           /* arma p/ direita */
        rect_fast(sx + 7, sy + 7, 5, 1, COL_YELLOW);
        rect_fast(sx + 11, sy + 6, 1, 2, COL_YELLOW);
    } else {                                    /* arma p/ esquerda */
        rect_fast(sx - 2, sy + 7, 5, 1, COL_YELLOW);
        rect_fast(sx - 2, sy + 6, 1, 2, COL_YELLOW);
    }
    rect_fast(sx + 2, sy + 10, 2, leg ? 3 : 4, COL_RED);
    rect_fast(sx + 6, sy + 10, 2, leg ? 4 : 3, COL_RED);
}

static void draw_monster(int i)
{
    int sx = mon_x[i] - cam_x;
    int sy = HUD_H + mon_y[i];
    int flap = (frame_no >> 2) & 1;
    if (sx < -14 || sx >= 128)
        return;
    save_under(i, sx - 2, sy, 10);
    switch (mon_type[i]) {
    case 0:                                     /* escaravelho */
        rect_fast(sx + 2, sy + 2, 8, 6, COL_RED);
        rect_fast(sx + 5, sy + 2, 2, 6, COL_YELLOW);
        rect_fast(sx + 3, sy + 3, 1, 1, COL_YELLOW);
        rect_fast(sx + 8, sy + 3, 1, 1, COL_YELLOW);
        rect_fast(sx, sy + 4, 2, 1, COL_GREEN);
        rect_fast(sx + 10, sy + 4, 2, 1, COL_GREEN);
        rect_fast(sx + 1, sy + 8, 2, 2, COL_GREEN);
        rect_fast(sx + 9, sy + 8, 2, 2, COL_GREEN);
        break;
    case 1:                                     /* morcego */
        rect_fast(sx + 4, sy + 3, 4, 5, COL_RED);
        rect_fast(sx + 5, sy + 4, 1, 1, COL_YELLOW);
        rect_fast(sx + 7, sy + 4, 1, 1, COL_YELLOW);
        rect_fast(sx, sy + (flap ? 1 : 4), 4, 2, COL_GREEN);
        rect_fast(sx + 8, sy + (flap ? 1 : 4), 4, 2, COL_GREEN);
        rect_fast(sx + 5, sy + 8, 2, 2, COL_RED);
        break;
    case 2:                                     /* cobra */
        rect_fast(sx + 1, sy + 7, 10, 3, COL_GREEN);
        rect_fast(sx + 2, sy + 5, 3, 3, COL_GREEN);
        rect_fast(sx + 7, sy + 3, 4, 4, COL_RED);
        rect_fast(sx + 9, sy + 4, 1, 1, COL_YELLOW);
        rect_fast(sx + 11, sy + 5, 2, 1, COL_RED);
        rect_fast(sx + 4, sy + 8, 2, 1, COL_YELLOW);
        break;
    default:                                    /* mumia */
        rect_fast(sx + 3, sy, 6, 10, COL_YELLOW);
        rect_fast(sx + 4, sy + 2, 1, 1, COL_RED);
        rect_fast(sx + 7, sy + 2, 1, 1, COL_RED);
        rect_fast(sx + 3, sy + 4, 6, 1, COL_BLUE);
        rect_fast(sx + 3, sy + 7, 6, 1, COL_BLUE);
        rect_fast(sx + 1, sy + 4, 2, 4, COL_YELLOW);
        rect_fast(sx + 9, sy + 4, 2, 4, COL_YELLOW);
        break;
    }
}

static void draw_entities(void)
{
    int i;
    for (i = 0; i < MAXM; i++)
        if (mon_on[i])
            draw_monster(i);
    if (bullet_on) {
        int sx = bullet_x - cam_x;
        int sy = HUD_H + bullet_y;
        if (sx >= -4 && sx < 128) {
            save_under(4, sx - 2, sy, 2);
            rect_fast(sx, sy, 4, 2, COL_YELLOW);
        }
    }
    draw_hero();
}

/* ---------------- camara ---------------- */
static void setup_chamber(void)
{
    int cx, cy, i;
    n_holes = 0;
    for (cy = 0; cy < ROWS; cy++)
        for (cx = 0; cx < COLS; cx++) {
            char c = chambers[chamber][cy][cx];
            grid[cy][cx] = (unsigned char)c;
            if (c == 'P') {
                start_x = cx * 16 + 3;
                start_y = cy * 16 + 1;
                grid[cy][cx] = '.';
            } else if (c == 'H' && n_holes < 4) {
                hole_x[n_holes] = (unsigned char)cx;
                hole_y[n_holes] = (unsigned char)cy;
                n_holes++;
            }
        }
    hero_x = start_x;
    hero_y = start_y;
    facing = 1;
    cam_x = 0;
    for (i = 0; i < MAXM; i++)
        mon_on[i] = 0;
    monsters_alive = 0;
    monster0_x = monster0_y = 0;
    bullet_on = 0;
    spawn_timer = 50;
    hole_next = 0;
    flash_timer = 0;
    scene_dirty = 1;
    drawn_chamber = chamber;
}

static void update_cam(void)
{
    int target = hero_x - 56;
    if (target < 0) target = 0;
    if (target > COLS * 16 - 128) target = COLS * 16 - 128;
    target &= ~7;                       /* rolagem em passos de 8 */
    if (target != cam_x) {
        cam_x = target;
        scene_dirty = 1;
    }
}

/* tenta abrir a porta encostada; devolve 1 se abriu */
static int try_open_door(int x, int y, int w, int h)
{
    int cx, cy;
    if (keys_held <= 0)
        return 0;
    for (cy = y >> 4; cy <= (y + h - 1) >> 4; cy++)
        for (cx = x >> 4; cx <= (x + w - 1) >> 4; cx++)
            if (cell_at(cx, cy) == 'D') {
                grid[cy][cx] = '.';
                keys_held--;
                doors_open++;
                add_score(200);
                sfx_start(8);
                scene_dirty = 1;
                return 1;
            }
    return 0;
}

/* devolve 0 normal, 1 morreu, 2 saiu da camara */
static int update_hero(int input, int fire_edge)
{
    int nx, ny;
    run_anim = 0;
    /* bomba-relampago: baixo + fogo */
    if (fire_edge && (input & MOVE_DOWN)) {
        if (flash_count > 0) {
            int i, n = 0;
            flash_count--;
            for (i = 0; i < MAXM; i++)
                if (mon_on[i]) {
                    mon_on[i] = 0;
                    n++;
                }
            kills += n;
            monsters_alive = 0;
            add_score(50 * n);
            flash_timer = 6;
            sfx_start(6);
        }
        return 0;
    }
    /* tiro: so na horizontal, na direcao que encara */
    if (fire_edge && !bullet_on) {
        bullet_on = 1;
        bullet_x = facing > 0 ? hero_x + 12 : hero_x - 4;
        bullet_y = hero_y + 7;
        bullet_vx = facing > 0 ? 4 : -4;
        bullet_range = 110;
        shots_fired++;
        sfx_start(1);
    }
    nx = hero_x;
    ny = hero_y;
    if (input & MOVE_LEFT) { nx -= 2; facing = -1; run_anim = 1; }
    if (input & MOVE_RIGHT) { nx += 2; facing = 1; run_anim = 1; }
    if (nx != hero_x) {
        if (!box_solid(nx + 1, hero_y + 1, 8, 12))
            hero_x = nx;
        else if (try_open_door(nx + 1, hero_y + 1, 8, 12) &&
                 !box_solid(nx + 1, hero_y + 1, 8, 12))
            hero_x = nx;
    }
    if (input & MOVE_UP) { ny -= 2; run_anim = 1; }
    if (input & MOVE_DOWN) { ny += 2; run_anim = 1; }
    if (ny != hero_y) {
        if (!box_solid(hero_x + 1, ny + 1, 8, 12))
            hero_y = ny;
        else if (try_open_door(hero_x + 1, ny + 1, 8, 12) &&
                 !box_solid(hero_x + 1, ny + 1, 8, 12))
            hero_y = ny;
    }
    update_cam();
    /* itens e saida pela celula do centro */
    {
        int cx = (hero_x + 5) >> 4;
        int cy = (hero_y + 7) >> 4;
        char c = cell_at(cx, cy);
        if (c == 'K' || c == 'T' || c == 'F') {
            grid[cy][cx] = '.';
            scene_dirty = 1;
            if (c == 'K') {
                keys_held++;
                add_score(100);
                sfx_start(8);
            } else if (c == 'F') {
                if (flash_count < 5)
                    flash_count++;
                add_score(100);
                sfx_start(2);
            } else {
                static const int tval[4] = {100, 200, 300, 500};
                treasures_found++;
                add_score(tval[(treasures_found + chamber) & 3]);
                sfx_start(2);
            }
        } else if (c == 'E') {
            return 2;
        }
    }
    /* contato com monstro */
    if (invuln <= 0) {
        int i;
        for (i = 0; i < MAXM; i++)
            if (mon_on[i] &&
                hero_x + 9 > mon_x[i] + 1 &&
                mon_x[i] + 11 > hero_x + 1 &&
                hero_y + 13 > mon_y[i] + 1 &&
                mon_y[i] + 9 > hero_y + 1)
                return 1;
    }
    return 0;
}

static void update_world(void)
{
    int i;
    /* nascimento nos buracos */
    if (spawn_timer > 0)
        spawn_timer--;
    else {
        int cap = 2 + chamber + (level - 1);
        if (cap > MAXM) cap = MAXM;
        if (monsters_alive < cap && n_holes > 0) {
            int tries;
            for (tries = 0; tries < n_holes; tries++) {
                int hx = hole_x[hole_next] * 16 + 2;
                int hy = hole_y[hole_next] * 16 + 3;
                hole_next = (hole_next + 1) % n_holes;
                if (hx - hero_x > 48 || hero_x - hx > 48 ||
                    hy - hero_y > 48 || hero_y - hy > 48) {
                    for (i = 0; i < MAXM; i++)
                        if (!mon_on[i]) {
                            mon_on[i] = 1;
                            mon_x[i] = hx;
                            mon_y[i] = hy;
                            mon_type[i] =
                                (unsigned char)(spawn_count & 3);
                            mon_acc[i] = 0;
                            spawn_count++;
                            monsters_alive++;
                            break;
                        }
                    break;
                }
            }
        }
        spawn_timer = 200 - chamber * 35 - (level - 1) * 25;
        if (spawn_timer < 70)
            spawn_timer = 70;
    }
    /* monstros perseguem pelos corredores */
    for (i = 0; i < MAXM; i++) {
        int speed, dx, dy, stepx, stepy, moved;
        if (!mon_on[i])
            continue;
        speed = 6 + chamber + (level - 1);      /* decimos de px */
        if (speed > 12) speed = 12;
        mon_acc[i] = (unsigned char)(mon_acc[i] + speed);
        while (mon_acc[i] >= 10) {
            mon_acc[i] = (unsigned char)(mon_acc[i] - 10);
            dx = hero_x - mon_x[i];
            dy = hero_y - mon_y[i];
            stepx = dx > 0 ? 1 : dx < 0 ? -1 : 0;
            stepy = dy > 0 ? 1 : dy < 0 ? -1 : 0;
            moved = 0;
            if ((dx < 0 ? -dx : dx) >= (dy < 0 ? -dy : dy)) {
                if (stepx && !box_solid(mon_x[i] + stepx + 1,
                                        mon_y[i] + 1, 10, 8)) {
                    mon_x[i] += stepx;
                    moved = 1;
                } else if (stepy && !box_solid(mon_x[i] + 1,
                                               mon_y[i] + stepy + 1,
                                               10, 8)) {
                    mon_y[i] += stepy;
                    moved = 1;
                }
            } else {
                if (stepy && !box_solid(mon_x[i] + 1,
                                        mon_y[i] + stepy + 1, 10, 8)) {
                    mon_y[i] += stepy;
                    moved = 1;
                } else if (stepx && !box_solid(mon_x[i] + stepx + 1,
                                               mon_y[i] + 1, 10, 8)) {
                    mon_x[i] += stepx;
                    moved = 1;
                }
            }
            if (!moved) {               /* desvia pela parede */
                int alt = ((frame_no + i) & 1) ? 1 : -1;
                if (!box_solid(mon_x[i] + 1, mon_y[i] + alt + 1,
                               10, 8))
                    mon_y[i] += alt;
                else if (!box_solid(mon_x[i] + alt + 1,
                                    mon_y[i] + 1, 10, 8))
                    mon_x[i] += alt;
            }
        }
    }
    if (mon_on[0]) {
        monster0_x = mon_x[0];
        monster0_y = mon_y[0];
    }
    /* bala horizontal */
    if (bullet_on) {
        int s;
        for (s = 0; s < 2 && bullet_on; s++) {
            char c;
            bullet_x += bullet_vx / 2;
            bullet_range -= 2;
            c = cell_at((bullet_x + 2) >> 4, (bullet_y + 1) >> 4);
            if (c == '#' || c == 'D' || bullet_range <= 0) {
                bullet_on = 0;
                break;
            }
            for (i = 0; i < MAXM; i++)
                if (mon_on[i] &&
                    bullet_x + 4 > mon_x[i] &&
                    mon_x[i] + 12 > bullet_x &&
                    bullet_y + 2 > mon_y[i] &&
                    mon_y[i] + 10 > bullet_y) {
                    mon_on[i] = 0;
                    monsters_alive--;
                    kills++;
                    add_score(100);
                    sfx_start(3);
                    bullet_on = 0;
                    break;
                }
        }
    }
}

static void wait_sfx(int frames)
{
    int i;
    for (i = 0; i < frames; i++) {
        if ((i & 3) == 0) {
            erase_entities();
            if (scene_dirty)
                draw_scene();
            draw_entities();
        }
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static void start_game(void)
{
    score = 0;
    lives = 3;
    level = 1;
    chamber = 0;
    keys_held = 0;
    doors_open = 0;
    treasures_found = 0;
    flash_count = 2;
    shots_fired = 0;
    kills = 0;
    deaths_count = 0;
    spawn_count = 0;
    invuln = 0;
    next_extra = 10000U;
    setup_chamber();
    draw_scene();
}

static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    start_game();

    while (lives > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;

        if (chamber != drawn_chamber) { /* transicao/poke */
            setup_chamber();
        }
        update_cam();
        input = read_input();
        erase_entities();
        for (step = 0; step < dt && result == 0; step++) {
            int fire_edge = step == 0 &&
                ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE));
            result = update_hero(input, fire_edge);
            if (result == 0)
                update_world();
            if (invuln > 0)
                invuln--;
        }
        prev_input = input;

        if (result == 2) {              /* saida: proxima camara */
            add_score(500);
            chamber++;
            if (chamber >= NCHAM) {
                chamber = 0;
                level++;
            }
            if (flash_count < 1)
                flash_count = 1;        /* ao menos uma por camara */
            keys_held = 0;
            sfx_start(7);
            draw_hud(0);
            wait_sfx(40);
            setup_chamber();
            draw_scene();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        if (result == 1) {              /* monstro encostou */
            lives--;
            deaths_count++;
            draw_hud(0);
            sfx_start(4);
            wait_sfx(36);
            if (lives <= 0)
                return 0;
            setup_chamber();            /* renasce no inicio */
            invuln = 90;
            draw_scene();
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        if (flash_timer > 0) {          /* clarão da bomba */
            if (flash_timer == 6)
                rect_fast(0, HUD_H, 128, 192 - HUD_H, COL_YELLOW);
            flash_timer--;
            if (flash_timer == 0)
                scene_dirty = 1;
            save_on[0] = save_on[1] = save_on[2] = save_on[3] =
                save_on[4] = save_on[5] = 0;
        } else {
            if (scene_dirty || cam_x != drawn_cam) {
                if (scene_dirty || !draw_scroll_step())
                    draw_scene();
            }
            draw_entities();
        }
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    return 0;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void stat_line(int y, const char *label, int value, int digits)
{
    draw_text(30, y, label, COL_GREEN, 1);
    draw_num(30 + (int)strlen(label) * 4 + 4, y, value, digits,
             COL_YELLOW);
}

static void draw_title(void)
{
    chamber = 0;
    level = 1;
    score = 0;
    lives = 3;
    keys_held = 1;
    flash_count = 2;
    doors_open = 0;
    treasures_found = 0;
    invuln = 0;
    setup_chamber();
    hero_x = 131;
    hero_y = 65;
    update_cam();
    draw_scene();
    draw_entities();
    rect_fast(8, 24, 112, 42, COL_BLUE);
    draw_text_c(30, "TUTANKHAM", COL_YELLOW, 2);
    draw_text_c(48, "MC-1000", COL_GREEN, 1);
    draw_text_c(58, "A TUMBA DO FARAO", COL_RED, 1);
    rect_fast(0, 128, 128, 40, COL_BLUE);
    draw_text_c(132, "CHAVE ABRE A PORTA", COL_YELLOW, 1);
    draw_text_c(140, "TIRO SO NA HORIZONTAL", COL_GREEN, 1);
    draw_text_c(148, "BAIXO+FOGO BOMBA FLASH", COL_YELLOW, 1);
    draw_text_c(160, "MARCELO COELHO SILVA", COL_YELLOW, 1);
    if (hi_score > 0)
        stat_line(170, "RECORDE", hi_score, 6);
}

static void wait_fire(int blink)
{
    int input, prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return;
        }
        prev = input;
        frame_wait();
        frame_no++;
        if (blink && (frame_no & 15) == 0) {
            rect_fast(8, 182, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(183, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void title_screen(void)
{
    draw_title();
    wait_fire(1);
}

static void game_over_screen(void)
{
    rect_fast(14, 52, 100, 84, COL_YELLOW);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    stat_line(86, "PONTOS", score, 6);
    stat_line(96, "CAMARA", chamber + 1, 1);
    stat_line(106, "TESOUROS", treasures_found, 2);
    stat_line(116, "RECORDE", hi_score, 6);
    if (score >= hi_score && score > 0)
        draw_text_c(126, "NOVO RECORDE!", COL_RED, 1);
    wait_fire(0);
}

static void gaming_mode_init(void)
{
    int i;
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    for (i = 0; i < 256; i++)
        page[i] = 0xFF;             /* musica/shape/etc. desligados */
    page[4] = page[5] = 0x01;       /* MC_PLAY/MC_PLAYMX */
    page[6] = 0;                    /* MC_HEAD */
    *(volatile unsigned int *)(page + 9) = 0x010B;
    for (i = 0; i < 16; i++)
        page[0x0B + i] = 0;         /* MC_RECORD */
    page[0x20] = 0xC9;              /* MC_JOB = RET */
    page[0x23] = page[0x24] = 0;    /* placares espelhados */
    page[0x30] = 0xC9;              /* MC_JOBM = RET */
    page[0x39] = page[0x42] = page[0x4B] = page[0x5E] = 0;
    *(volatile unsigned int *)(page + 0x63) = 0x8000;
    *(volatile unsigned int *)(page + 0x65) = 0x8200;
}

int main(void)
{
    hi_score = 0;
    drawn_chamber = -1;
    drawn_cam = -1;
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

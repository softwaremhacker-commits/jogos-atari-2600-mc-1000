/*
 * SOLAR FOX MC-1000 - conversao homebrew para o CCE MC-1000
 * ---------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da nave raposa: coletar todas as
 * celulas solares de uma grade enquanto quatro sentinelas, uma em
 * cada borda do campo, patrulham e atiram para dentro. A nave
 * NUNCA para: o jogador so muda a direcao (bater na borda inverte
 * o rumo) e o botao acelera. Limpar a grade avanca o nivel, com
 * mais celulas e tiros de sentinela mais rapidos e frequentes.
 * Nenhum codigo, grafico ou som do cartucho original foi copiado;
 * desenhos e sons sao originais, feitos para o hardware do
 * MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Centipede MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores): a
 *    cor separa de relance celula solar amarela, nave vermelha,
 *    sentinela verde e tiro vermelho sobre o fundo azul, e a
 *    grade de 14x18 celulas cabe folgada nos 128 px. Em RG6 a
 *    grade seria mais fina, mas celulas, nave e tiros virariam
 *    padroes monocromaticos confundiveis em movimento continuo.
 *  - Desenho incremental: campo desenhado uma vez por nivel/vida;
 *    dentro do jogo so nave, sentinelas e tiros sao apagados
 *    (repintando fundo, moldura e celulas sob eles) e redesenhados.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco acelera). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Controles: direcao muda o rumo da nave (que nunca para);
 * botao segurado acelera.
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

#define TOP         12          /* HUD acima das pistas */
#define COLS        14          /* grade de celulas solares */
#define ROWS        18
#define MAXSHOT     10
#define DIR_R 0
#define DIR_L 1
#define DIR_D 2
#define DIR_U 3
#define MINX 9                  /* limites da nave (canto sup. esq.) */
#define MAXX 111
#define MINY 21
#define MAXY 176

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
 * Canal A: efeitos. Ruido no canal C: morte.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 celula 2 tiro sentinela 3 morte
                        4 fase/vida extra 5 batida na borda*/
int cells_collected;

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
    /* tiro de sentinela nao corta o blip da celula nem a fanfarra */
    if (kind == 2 && sfx_frames > 0 && sfx_kind != 2)
        return;
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 8 : (kind == 2) ? 7 :
                 (kind == 3) ? 42 : (kind == 4) ? 48 : 5;
}

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
    } else if (sfx_kind == 1) {         /* celula: blip subindo */
        ay_tone(0, 380 - (8 - sfx_frames) * 35
                   - (cells_collected & 7) * 12, 10);
    } else if (sfx_kind == 2) {         /* tiro: zap descendo */
        ay_tone(0, 160 + (7 - sfx_frames) * 90, 8);
    } else if (sfx_kind == 3) {         /* morte */
        ay_tone(0, 120 + (42 - sfx_frames) * 16, 12);
        ay_noise(10, 10);
    } else if (sfx_kind == 4) {         /* fase / vida extra */
        ay_tone(0, 320 - ((48 - sfx_frames) / 8) * 36, 11);
    } else {                            /* batida na borda */
        ay_tone(0, 700 - sfx_frames * 60, 7);
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int player_x, player_y;
int player_dir;
int boost_on;
unsigned int score;
int lives;
int level;
int cells_left;
int sentinel_shots;
int deaths;
int shot_count;
int game_state;                 /* 0 titulo 1 jogo 2 fim */
int invuln;
unsigned char cells[COLS * ROWS];
int sent_x[4], sent_y[4], sent_timer[4];
signed char sent_dir[4];
int shot_x[MAXSHOT], shot_y[MAXSHOT];
signed char shot_vx[MAXSHOT], shot_vy[MAXSHOT];
unsigned char shot_on[MAXSHOT];

static unsigned int hi_score;
static unsigned int next_extra;
static int frame_no;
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
        next_extra += 5000U;
        if (lives < 6) {
            lives++;
            sfx_start(4);
        }
    }
    mirror_score();
}

static int cell_cx(int c) { return 12 + c * 8; }
static int cell_cy(int r) { return 27 + r * 9; }

/* ---------------- desenho ---------------- */
static void draw_frame(void)
{
    rect_fast(8, 20, 112, 1, COL_GREEN);
    rect_fast(8, 183, 112, 1, COL_GREEN);
    rect_fast(8, 20, 1, 164, COL_GREEN);
    rect_fast(119, 20, 1, 164, COL_GREEN);
}

static void draw_cell(int c, int r)
{
    int cx, cy;
    if (!cells[r * COLS + c])
        return;
    cx = cell_cx(c); cy = cell_cy(r);
    rect_fast(cx - 2, cy - 2, 5, 5, COL_YELLOW);   /* painel solar */
    rect_fast(cx - 1, cy - 1, 3, 3, COL_GREEN);
    plot(cx, cy, COL_RED);
}

/* apaga um retangulo repintando fundo, celulas e moldura */
static void erase_rect(int x, int y, int w, int h)
{
    int c, r;
    if (x < 0) { w += x; x = 0; }
    if (y < TOP) { h -= TOP - y; y = TOP; }
    if (x + w > 128) w = 128 - x;
    if (y + h > 192) h = 192 - y;
    if (w <= 0 || h <= 0)
        return;
    rect_fast(x, y, w, h, COL_BLUE);
    /* so as celulas sob o retangulo (varrer as 252 derruba o fps) */
    {
        int c0 = x > 15 ? (x - 15) / 8 : 0;
        int c1 = (x + w) / 8 + 1;
        int r0 = y > 29 ? (y - 29) / 9 : 0;
        int r1 = (y + h) / 9 + 1;
        if (c1 >= COLS) c1 = COLS - 1;
        if (r1 >= ROWS) r1 = ROWS - 1;
        for (r = r0; r <= r1; r++)
            for (c = c0; c <= c1; c++)
                if (cells[r * COLS + c] &&
                    cell_cx(c) + 2 >= x && cell_cx(c) - 2 < x + w &&
                    cell_cy(r) + 2 >= y && cell_cy(r) - 2 < y + h)
                    draw_cell(c, r);
    }
    if (x <= 119 && x + w > 8 && y <= 183 && y + h > 20 &&
        (x <= 9 || x + w >= 119 || y <= 21 || y + h >= 183))
        draw_frame();
}

/* nave raposa 8x7 apontando para player_dir: corpo vermelho,
 * focinho amarelo, orelhas e rabo verdes */
static void draw_player(void)
{
    int x = player_x, y = player_y;
    if (player_dir == DIR_R) {
        rect_fast(x, y + 2, 6, 3, COL_RED);
        plot(x + 6, y + 2, COL_RED); plot(x + 7, y + 3, COL_YELLOW);
        plot(x + 6, y + 4, COL_RED);
        plot(x + 1, y + 1, COL_RED); plot(x + 3, y + 1, COL_RED);
        plot(x, y + 1, COL_GREEN); plot(x, y + 5, COL_GREEN);
        plot(x + 3, y + 3, COL_YELLOW);
    } else if (player_dir == DIR_L) {
        rect_fast(x + 2, y + 2, 6, 3, COL_RED);
        plot(x + 1, y + 2, COL_RED); plot(x, y + 3, COL_YELLOW);
        plot(x + 1, y + 4, COL_RED);
        plot(x + 6, y + 1, COL_RED); plot(x + 4, y + 1, COL_RED);
        plot(x + 7, y + 1, COL_GREEN); plot(x + 7, y + 5, COL_GREEN);
        plot(x + 4, y + 3, COL_YELLOW);
    } else if (player_dir == DIR_U) {
        rect_fast(x + 2, y + 2, 4, 5, COL_RED);
        plot(x + 3, y + 1, COL_RED); plot(x + 4, y + 1, COL_RED);
        plot(x + 3, y, COL_YELLOW); plot(x + 4, y, COL_YELLOW);
        plot(x + 1, y + 2, COL_RED); plot(x + 6, y + 2, COL_RED);
        plot(x + 2, y + 6, COL_GREEN); plot(x + 5, y + 6, COL_GREEN);
        plot(x + 3, y + 4, COL_YELLOW); plot(x + 4, y + 4, COL_YELLOW);
    } else {                            /* DIR_D */
        rect_fast(x + 2, y, 4, 5, COL_RED);
        plot(x + 3, y + 5, COL_RED); plot(x + 4, y + 5, COL_RED);
        plot(x + 3, y + 6, COL_YELLOW); plot(x + 4, y + 6, COL_YELLOW);
        plot(x + 1, y + 4, COL_RED); plot(x + 6, y + 4, COL_RED);
        plot(x + 2, y, COL_GREEN); plot(x + 5, y, COL_GREEN);
        plot(x + 3, y + 2, COL_YELLOW); plot(x + 4, y + 2, COL_YELLOW);
    }
    if (boost_on)                       /* chama do acelerador */
        plot(x + 3 + (frame_no & 1), y + 3, COL_YELLOW);
}

/* sentinela: 0 topo, 1 baixo, 2 esquerda, 3 direita.
 * Corpo verde, olho vermelho, canhao amarelo p/ dentro. */
static void draw_sentinel(int i)
{
    int x = sent_x[i], y = sent_y[i];
    if (i < 2) {                        /* topo/baixo: 8x7 */
        rect_fast(x, y + 1, 8, 5, COL_GREEN);
        plot(x + 1, y, COL_GREEN); plot(x + 6, y, COL_GREEN);
        plot(x + 1, y + 6, COL_GREEN); plot(x + 6, y + 6, COL_GREEN);
        rect_fast(x + 3, y + 2, 2, 2, COL_RED);
        if (i == 0)
            rect_fast(x + 3, y + 7, 2, 1, COL_YELLOW);
        else
            rect_fast(x + 3, y - 1, 2, 1, COL_YELLOW);
    } else {                            /* lados: 7x8 */
        rect_fast(x + 1, y, 5, 8, COL_GREEN);
        plot(x, y + 1, COL_GREEN); plot(x, y + 6, COL_GREEN);
        plot(x + 6, y + 1, COL_GREEN); plot(x + 6, y + 6, COL_GREEN);
        rect_fast(x + 2, y + 3, 2, 2, COL_RED);
        if (i == 2)
            rect_fast(x + 7, y + 3, 1, 2, COL_YELLOW);
        else
            rect_fast(x - 1, y + 3, 1, 2, COL_YELLOW);
    }
}

static void draw_shots(void)
{
    int i;
    for (i = 0; i < MAXSHOT; i++)
        if (shot_on[i]) {
            rect_fast(shot_x[i], shot_y[i], 3, 3, COL_RED);
            plot(shot_x[i] + 1, shot_y[i] + 1, COL_YELLOW);
        }
}

static int hud_score, hud_lives, hud_level, hud_cells;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, TOP, COL_BLUE);
        draw_text(2, 3, "PONTOS", COL_GREEN, 1);
        draw_text(54, 3, "FASE", COL_GREEN, 1);
        draw_text(82, 3, "CEL", COL_GREEN, 1);
        hud_score = hud_lives = hud_level = hud_cells = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 3, 24, 5, COL_BLUE);
        draw_num(28, 3, score, 6, COL_YELLOW);
        mirror_score();
    }
    if (level != hud_level) {
        hud_level = level;
        rect_fast(72, 3, 8, 5, COL_BLUE);
        draw_num(72, 3, (unsigned int)level, 2, COL_YELLOW);
    }
    if (cells_left != hud_cells) {
        hud_cells = cells_left;
        rect_fast(96, 3, 12, 5, COL_BLUE);
        draw_num(96, 3, (unsigned int)cells_left, 3, COL_YELLOW);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(112, 2, 16, 7, COL_BLUE);
        for (i = 0; i < lives && i < 5; i++)
            rect_fast(112 + i * 3, 3, 2, 4, COL_RED);
        if (lives > 5)
            draw_num(112, 3, (unsigned int)lives, 1, COL_YELLOW);
    }
}

static void draw_field(void)
{
    int c, r, i;
    rect_fast(0, TOP, 128, 192 - TOP, COL_BLUE);
    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++)
            draw_cell(c, r);
    draw_frame();
    draw_hud(1);
    for (i = 0; i < 4; i++)
        draw_sentinel(i);
}

/* ---------------- grade de celulas ---------------- */
/* nivel 1: 64 celulas; +10 por nivel, teto 150 (de 252 casas).
 * Padrao por hash do nivel, ajustado ao total exato; a casa do
 * nascimento da nave fica vazia. */
static void gen_cells(void)
{
    int c, r, target, thr, count = 0, guard = 0;
    target = 54 + level * 10;
    if (target > 150) target = 150;
    thr = target * 100 / (COLS * ROWS);
    memset(cells, 0, sizeof(cells));
    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++)
            if ((c * 37 + r * 61 + level * 29) % 100 < thr) {
                cells[r * COLS + c] = 1;
                count++;
            }
    /* nascimento livre: pista vazia sob a nave e a frente dela */
    {
        int cc;
        for (cc = 6; cc <= 8; cc++)
            if (cells[8 * COLS + cc]) {
                cells[8 * COLS + cc] = 0;
                count--;
            }
    }
    while (count < target && guard++ < 8000) {
        int idx = (rnd() % ROWS) * COLS + (rnd() % COLS);
        if (!cells[idx] && !(idx >= 8 * COLS + 6 &&
                             idx <= 8 * COLS + 8)) {
            cells[idx] = 1;
            count++;
        }
    }
    while (count > target && guard++ < 16000) {
        int idx = (rnd() % ROWS) * COLS + (rnd() % COLS);
        if (cells[idx]) {
            cells[idx] = 0;
            count--;
        }
    }
    cells_left = count;
}

/* ---------------- sentinelas e tiros ---------------- */
static void reset_sentinels(void)
{
    sent_x[0] = 60; sent_y[0] = 12;  sent_dir[0] = 1;
    sent_x[1] = 60; sent_y[1] = 185; sent_dir[1] = -1;
    sent_x[2] = 0;  sent_y[2] = 96;  sent_dir[2] = 1;
    sent_x[3] = 121; sent_y[3] = 96; sent_dir[3] = -1;
    sent_timer[0] = 110;
    sent_timer[1] = 170;
    sent_timer[2] = 140;
    sent_timer[3] = 200;
}

static void clear_shots(void)
{
    int i;
    for (i = 0; i < MAXSHOT; i++)
        shot_on[i] = 0;
    shot_count = 0;
}

static int shot_speed(void)
{
    int v = 2;                          /* px/quadro */
    if (level >= 4) v++;
    if (level >= 8) v++;
    return v;
}

static int fire_interval(void)
{
    int v = 150 - level * 12;           /* quadros entre tiros */
    if (v < 60) v = 60;
    return v + (rnd() % 70);
}

static void sentinel_fire(int i)
{
    int j, spd = shot_speed();
    for (j = 0; j < MAXSHOT; j++)
        if (!shot_on[j]) {
            shot_on[j] = 1;
            shot_count++;
            sentinel_shots++;
            if (i == 0) {
                shot_x[j] = sent_x[i] + 3; shot_y[j] = 21;
                shot_vx[j] = 0; shot_vy[j] = (signed char)spd;
            } else if (i == 1) {
                shot_x[j] = sent_x[i] + 3; shot_y[j] = 179;
                shot_vx[j] = 0; shot_vy[j] = (signed char)-spd;
            } else if (i == 2) {
                shot_x[j] = 9; shot_y[j] = sent_y[i] + 3;
                shot_vx[j] = (signed char)spd; shot_vy[j] = 0;
            } else {
                shot_x[j] = 116; shot_y[j] = sent_y[i] + 3;
                shot_vx[j] = (signed char)-spd; shot_vy[j] = 0;
            }
            sfx_start(2);
            return;
        }
}

static void update_sentinels(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        /* patrulha: 1 px a cada 2 quadros (todo quadro do nivel 5) */
        if ((frame_no & 1) == 0 || level >= 5) {
            if (i < 2) {
                sent_x[i] += sent_dir[i];
                if (sent_x[i] <= MINX) { sent_x[i] = MINX; sent_dir[i] = 1; }
                if (sent_x[i] >= MAXX) { sent_x[i] = MAXX; sent_dir[i] = -1; }
            } else {
                sent_y[i] += sent_dir[i];
                if (sent_y[i] <= MINY) { sent_y[i] = MINY; sent_dir[i] = 1; }
                if (sent_y[i] >= MAXY) { sent_y[i] = MAXY; sent_dir[i] = -1; }
            }
            if ((rnd() & 0x3F) == 0)   /* inversao surpresa rara */
                sent_dir[i] = -sent_dir[i];
        }
        if (--sent_timer[i] <= 0) {
            sentinel_fire(i);
            sent_timer[i] = fire_interval();
        }
    }
}

/* avanca os tiros px a px; devolve 1 se algum acertou a nave */
static int update_shots(void)
{
    int i, s, steps;
    for (i = 0; i < MAXSHOT; i++) {
        if (!shot_on[i])
            continue;
        steps = shot_vx[i] ? (shot_vx[i] > 0 ? shot_vx[i] : -shot_vx[i])
                           : (shot_vy[i] > 0 ? shot_vy[i] : -shot_vy[i]);
        for (s = 0; s < steps && shot_on[i]; s++) {
            shot_x[i] += shot_vx[i] > 0 ? 1 : shot_vx[i] < 0 ? -1 : 0;
            shot_y[i] += shot_vy[i] > 0 ? 1 : shot_vy[i] < 0 ? -1 : 0;
            if (shot_x[i] < 9 || shot_x[i] > 116 ||
                shot_y[i] < 21 || shot_y[i] > 180) {
                shot_on[i] = 0;
                shot_count--;
                break;
            }
            if (invuln <= 0 &&
                shot_x[i] + 2 >= player_x + 1 &&
                shot_x[i] <= player_x + 6 &&
                shot_y[i] + 2 >= player_y + 1 &&
                shot_y[i] <= player_y + 5)
                return 1;
        }
    }
    return 0;
}

/* ---------------- nave: nunca para ---------------- */
static void collect_check(void)
{
    int cx = player_x + 4, cy = player_y + 3;
    int c0 = (cx - 12) / 8, r0 = (cy - 27) / 9;
    int c, r;
    for (r = r0 - 1; r <= r0 + 1; r++)
        for (c = c0 - 1; c <= c0 + 1; c++) {
            int dx, dy;
            if (c < 0 || c >= COLS || r < 0 || r >= ROWS)
                continue;
            if (!cells[r * COLS + c])
                continue;
            dx = cx - cell_cx(c); if (dx < 0) dx = -dx;
            dy = cy - cell_cy(r); if (dy < 0) dy = -dy;
            if (dx <= 4 && dy <= 4) {
                cells[r * COLS + c] = 0;
                cells_left--;
                cells_collected++;
                add_score(10);
                erase_rect(cell_cx(c) - 2, cell_cy(r) - 2, 5, 5);
                sfx_start(1);
            }
        }
}

static void update_player(int input)
{
    int speed, s;
    if (input & MOVE_UP) player_dir = DIR_U;
    if (input & MOVE_DOWN) player_dir = DIR_D;
    if (input & MOVE_LEFT) player_dir = DIR_L;
    if (input & MOVE_RIGHT) player_dir = DIR_R;
    boost_on = (input & MOVE_FIRE) != 0;
    speed = boost_on ? 2 : 1;           /* px/quadro; nunca zero */
    for (s = 0; s < speed; s++) {
        if (player_dir == DIR_R) player_x++;
        else if (player_dir == DIR_L) player_x--;
        else if (player_dir == DIR_D) player_y++;
        else player_y--;
        /* bater na moldura inverte o rumo (a nave nao para) */
        if (player_x < MINX) { player_x = MINX; player_dir = DIR_R; sfx_start(5); }
        if (player_x > MAXX) { player_x = MAXX; player_dir = DIR_L; sfx_start(5); }
        if (player_y < MINY) { player_y = MINY; player_dir = DIR_D; sfx_start(5); }
        if (player_y > MAXY) { player_y = MAXY; player_dir = DIR_U; sfx_start(5); }
        collect_check();
    }
}

static void reset_player(void)
{
    player_x = 60;
    player_y = 96;
    player_dir = DIR_R;
    boost_on = 0;
    invuln = 90;
    clear_shots();
    reset_sentinels();
}

static void start_level(void)
{
    gen_cells();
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
    cells_collected = 0;
    sentinel_shots = 0;
    deaths = 0;
    next_extra = 5000U;
    rng_state ^= ticks + 0x9E37U;
    start_level();

    while (lives > 0) {
        int input, dt, step, i, died = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();

        /* apaga entidades moveis (desenho incremental) */
        for (i = 0; i < MAXSHOT; i++)
            if (shot_on[i])
                erase_rect(shot_x[i], shot_y[i], 3, 3);
        for (i = 0; i < 4; i++)
            erase_rect(sent_x[i] - 1, sent_y[i] - 1, 10, 10);
        erase_rect(player_x, player_y, 8, 7);

        for (step = 0; step < dt && !died; step++) {
            update_player(input);
            update_sentinels();
            if (update_shots())
                died = 1;
            if (invuln > 0)
                invuln--;
        }

        if (cells_left <= 0) {          /* grade limpa: proximo nivel */
            add_score((unsigned int)(200 + level * 50));
            level++;
            sfx_start(4);
            start_level();
            last_ticks = ticks;
            continue;
        }
        if (died) {
            lives--;
            deaths++;
            draw_hud(0);
            sfx_start(3);
            for (i = 0; i < 42; i++) {
                erase_rect(player_x - 2, player_y - 2, 12, 11);
                if ((i & 3) < 2) {
                    rect_fast(player_x + 1, player_y + 1, 6, 5, COL_RED);
                    plot(player_x + 3, player_y + 3, COL_YELLOW);
                    plot(player_x + 4, player_y + 3, COL_YELLOW);
                }
                sfx_tick(1);
                frame_wait();
                frame_no++;
            }
            sound_off();
            if (lives <= 0)
                break;
            reset_player();             /* celulas restantes ficam */
            draw_field();
            draw_player();
            last_ticks = ticks;
            continue;
        }

        for (i = 0; i < 4; i++)
            draw_sentinel(i);
        draw_shots();
        if (invuln <= 0 || (frame_no & 2))
            draw_player();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    game_state = 2;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    game_state = 0;
    level = 1;
    score = 0;
    lives = 3;
    rng_state = 0xACE1U;
    gen_cells();
    reset_player();
    invuln = 0;
    draw_field();
    rect_fast(0, 0, 128, TOP, COL_BLUE);
    rect_fast(8, 30, 112, 36, COL_BLUE);
    draw_text_c(37, "SOLAR FOX", COL_RED, 2);
    draw_text_c(35, "SOLAR FOX", COL_YELLOW, 2);
    draw_text_c(55, "MC-1000", COL_GREEN, 1);
    rect_fast(8, 84, 112, 78, COL_BLUE);
    draw_frame();
    draw_text_c(90, "COLETE AS CELULAS", COL_YELLOW, 1);
    draw_text_c(99, "A NAVE NUNCA PARA", COL_GREEN, 1);
    draw_text_c(108, "SENTINELAS ATIRAM", COL_GREEN, 1);
    draw_text_c(120, "O P Q A DIRECAO", COL_YELLOW, 1);
    draw_text_c(129, "M ACELERA", COL_YELLOW, 1);
    draw_text_c(138, "OU JOYSTICK E FOGO", COL_YELLOW, 1);
    draw_text_c(154, "MARCELO COELHO SILVA", COL_GREEN, 1);
    player_x = 16; player_y = 164; player_dir = DIR_R;
    draw_player();
    if (hi_score > 0) {
        draw_text(34, 70, "RECORDE", COL_GREEN, 1);
        draw_num(66, 70, hi_score, 6, COL_YELLOW);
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
        /* a raposa passeia no titulo, sem parar, como no jogo */
        erase_rect(player_x, player_y, 8, 7);
        player_x += player_dir == DIR_R ? 1 : -1;
        if (player_x >= 104) player_dir = DIR_L;
        if (player_x <= 16) player_dir = DIR_R;
        draw_player();
        if ((frame_no & 15) == 0) {
            rect_fast(8, 173, 112, 8, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(174, "M TECLADO - FOGO JOYSTICK",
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

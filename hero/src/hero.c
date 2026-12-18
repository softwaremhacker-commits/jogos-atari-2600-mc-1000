/*
 * HERO MC-1000 - porte homebrew para o CCE MC-1000
 * ------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do resgate na mina: heroi com
 * mochila-helicoptero desce por telas de caverna, atira laser,
 * detona paredes rachadas com dinamite, evita morcegos, aranhas
 * e lava, e resgata o mineiro no fundo. Nenhum codigo, grafico
 * ou som do cartucho original foi copiado; desenhos, mapas e
 * sons sao originais, feitos para o hardware do MC-1000.
 *
 * Motor reaproveitado do Freeway MC-1000 v2 (que funcionou no
 * MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000 (regra do Marcelo): fita principal
 *    com -subtype=gaming (startup=2, TLOAD, origem 0x0100,
 *    entrada 0x0200), pagina de variaveis 0x0100-0x01FF
 *    reinicializada na partida (musica/shape desligados com
 *    0xFF, MC_JOB/MC_JOBM = RET, placar espelhado em
 *    MC_SCOREA/MC_SCOREB) e IRQ da ROM NAO encadeada.
 *  - MC6847 em modo de video CG6: 128x192, 4 cores, 2 bits por
 *    pixel, VRAM direta em 0x8000 (32 bytes por linha, 6 KB).
 *    Porta 0x80 = 0x98: bit7 A/G=1 (grafico), bit6 A/S=0,
 *    bit5 INT/EXT=0, bits4-2 GM2/GM1/GM0=110 (CG6), bit1 CSS=0,
 *    bit0=0 (acesso da CPU a VRAM, como no Freeway v2 testado).
 *    CSS=0 escolhido de proposito para a caverna: 0=verde
 *    (rocha, com dithering azul/amarelo), 1=amarelo (destaques,
 *    capacete, laser), 2=azul (fundo escuro da caverna e
 *    sombras), 3=vermelho (lava, criaturas, traje). O CSS=1
 *    (buff/ciano/magenta/laranja) foi descartado: o fundo
 *    magenta e claro demais para uma mina e nao ha vermelho
 *    para a lava. A imagem usa padroes de tile 8x16 com
 *    dithering de 2 cores (textura/sombra da rocha, fundo com
 *    textura sutil, estalactites/estalagmites decorativas sem
 *    colisao, lava animada em 2 quadros) e sprites maiores.
 *  - Desenho incremental: a caverna e desenhada uma vez por tela;
 *    heroi/criaturas/laser so apagam a area deles (restaurando
 *    os tiles por baixo) e redesenham. Nada de apagar a tela
 *    toda a cada quadro (era o flicker da v1 do Freeway).
 *  - AY-3-8910 direto (0x20 endereco, 0x40 leitura, 0x60
 *    escrita), reg7 reescrito a cada varredura da matriz
 *    (IOA saida = seletor de linha, IOB entrada = dados, tons
 *    e ruido preservados no mesmo valor do mixer).
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o
 *    modo: fogo do joystick = modo joystick (Q = desce);
 *    M/espaco = modo teclado (Q sobe, A desce, O/P lados,
 *    M fogo). Sem isso Q geraria sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz (NE555) so contando ticks.
 *
 * Controles:
 *  - Cima (segurar): voa. Soltar: gravidade. Chao: anda.
 *  - Esquerda/direita: move e vira para o lado.
 *  - Fogo: laser. Baixo+fogo: solta dinamite (6 por vida).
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
#define COL_BLUE    2           /* fundo da caverna */
#define COL_RED     3

#define HUD_H       16
#define COLS        16
#define ROWS        11
#define TILE_W      8
#define TILE_H      16
#define NSCREEN     7

#define HERO_W      10
#define HERO_H      14
#define MINER_X     102
#define MINER_Y     160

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
    {'A', {2,5,7,5,5}}, {'+', {0,2,7,2,0}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'J', {1,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'.', {0,0,0,0,2}},
    {'!', {2,2,2,0,2}},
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

static void draw_num(int x, int y, int value, int digits, unsigned char c)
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

/* textos estaticos em tabela (economiza codigo): x=255 centra */
struct txt { unsigned char x, y, c, scale; const char *s; };
static void draw_texts(const struct txt *t, int n)
{
    for (; n > 0; n--, t++) {
        if (t->x == 255)
            draw_text_c(t->y, t->s, t->c, t->scale);
        else
            draw_text(t->x, t->y, t->s, t->c, t->scale);
    }
}

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Canal B: zumbido do rotor. Ruido no canal C:
 * rotor/explosao. Mixer 0x5C: IOA saida (bit6=1), IOB entrada
 * (bit7=0), tons A/B ligados, tom C desligado, ruido so no C.
 * A varredura da matriz reescreve este mesmo valor no reg7, entao
 * som e entrada nao brigam. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 laser 2 explosao 3 morte 4 resgate 5 bip */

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
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 8 : (kind == 2) ? 25 :
                 (kind == 3) ? 32 : (kind == 4) ? 40 : 6;
}

static void sfx_tick(int dt, int flying)
{
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else if (sfx_kind == 1) {
            ay_tone(0, 50 + sfx_frames * 22, 11);      /* laser */
        } else if (sfx_kind == 2) {
            ay_tone(0, 700 - sfx_frames * 12, 12);     /* explosao */
        } else if (sfx_kind == 3) {
            ay_tone(0, 120 + (32 - sfx_frames) * 16, 12); /* morte */
        } else if (sfx_kind == 4) {
            static const int notes[5] = { 255, 191, 152, 127, 95 };
            ay_tone(0, notes[(40 - sfx_frames) / 8], 11); /* resgate */
        } else {
            ay_tone(0, 95, 9);                          /* bip */
        }
    }
    /* rotor: ruido + zumbido grave enquanto voa */
    if (sfx_kind == 2 && sfx_frames > 0) {
        ay_noise(6, 13);
        ay_tone(1, 0, 0);
    } else if (flying) {
        ay_noise(22, 5);
        ay_tone(1, 480, 2);
    } else {
        ay_noise(22, 0);
        ay_tone(1, 0, 0);
    }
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

/* ---------------- caverna: 7 telas empilhadas ----------------
 * # rocha, X parede rachada (dinamite), ~ lava, . vazio.
 * As aberturas do teto/chao de telas vizinhas se alinham. */
/* mapas comprimidos: 2 bits por tile (0 vazio, 1 rocha,
 * 2 rachada, 3 lava), 4 bytes por linha. As telas, em
 * texto, estao no README do projeto. */
static const unsigned char maps_enc[NSCREEN][ROWS][4] = {
    {
        {0x55,0x55,0x55,0x55},  /* ################ */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x45,0x00,0x00,0x01},  /* #.##...........# */
        {0x40,0x55,0x00,0x01},  /* #...####.......# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x15,0x40,0x01},  /* #....####......# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x55,0x55,0x50,0x01},  /* ##########.....# */
    },
    {
        {0x55,0x55,0x50,0x01},  /* ##########.....# */
        {0x40,0x01,0x00,0x01},  /* #......#.......# */
        {0x40,0x01,0x00,0x01},  /* #......#.......# */
        {0x41,0x41,0x00,0x01},  /* #..##..#.......# */
        {0x40,0x02,0x00,0x01},  /* #......X.......# */
        {0x40,0x01,0x00,0x51},  /* #......#....##.# */
        {0x40,0x01,0x00,0x01},  /* #......#.......# */
        {0x40,0x01,0x00,0x01},  /* #......#.......# */
        {0x40,0x01,0x00,0x01},  /* #......#.......# */
        {0x40,0x01,0x00,0x01},  /* #......#.......# */
        {0x50,0x05,0x55,0x55},  /* ##....########## */
    },
    {
        {0x50,0x05,0x55,0x55},  /* ##....########## */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x15,0x40,0x01},  /* #....####......# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x01,0x54,0x01},  /* #......####....# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x3F,0xC0,0x01},  /* #....~~~~......# */
        {0x55,0x55,0x54,0x01},  /* ###########....# */
    },
    {
        {0x55,0x55,0x54,0x01},  /* ###########....# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x01,0x54,0x01},  /* #......####....# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x41,0x54,0x01,0x41},  /* #..####....##..# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x43,0xFF,0xC0,0x01},  /* #..~~~~~~......# */
        {0x54,0x01,0x55,0x55},  /* ###....######### */
    },
    {
        {0x54,0x01,0x55,0x55},  /* ###....######### */
        {0x40,0x00,0x40,0x01},  /* #.......#......# */
        {0x40,0x00,0x40,0x01},  /* #.......#......# */
        {0x41,0x40,0x40,0x01},  /* #..##...#......# */
        {0x40,0x00,0x80,0x01},  /* #.......X......# */
        {0x40,0x00,0x40,0x01},  /* #.......#......# */
        {0x40,0x00,0x41,0x41},  /* #.......#..##..# */
        {0x40,0x00,0x40,0x01},  /* #.......#......# */
        {0x40,0x00,0x40,0x01},  /* #.......#......# */
        {0x40,0x00,0x40,0x01},  /* #.......#......# */
        {0x55,0x55,0x40,0x15},  /* #########....### */
    },
    {
        {0x55,0x55,0x40,0x15},  /* #########....### */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x55,0x00,0x01},  /* #...####.......# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x15,0x40,0x01},  /* #....####......# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x7F,0xC0,0x3F,0xFD},  /* #~~~~....~~~~~~# */
        {0x55,0x00,0x55,0x55},  /* ####....######## */
    },
    {
        {0x55,0x00,0x55,0x55},  /* ####....######## */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x15,0x40,0x01},  /* #....####......# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x01,0x54,0x01},  /* #......####....# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x40,0x00,0x00,0x01},  /* #..............# */
        {0x55,0x55,0x55,0x55},  /* ################ */
    },
};

/* criaturas por tela: tipo 1=morcego 2=aranha, x, y, minx, maxx.
 * A terceira de cada tela so entra a partir do nivel 2. */
struct creature_def { unsigned char type, x, y, minx, maxx; };
static const struct creature_def creature_defs[NSCREEN][3] = {
    {{1, 88, 88, 56, 102}, {2, 32, 168, 16, 72},  {1, 48, 56, 24, 88}},
    {{1, 96, 48, 80, 104}, {2, 24, 168, 16, 44},  {2, 96, 168, 80, 104}},
    {{1, 40, 80, 16, 72},  {2, 96, 168, 80, 104}, {1, 88, 48, 64, 104}},
    {{1, 64, 80, 32, 96},  {2, 80, 168, 72, 102}, {2, 32, 168, 16, 40}},
    {{1, 96, 48, 80, 104}, {2, 24, 168, 16, 52},  {1, 32, 80, 16, 52}},
    {{1, 72, 64, 40, 104}, {2, 40, 88, 32, 56},   {1, 32, 112, 16, 64}},
    {{1, 40, 80, 16, 72},  {2, 64, 168, 48, 88},  {1, 88, 56, 64, 104}}
};

/* estado exposto (o smoke test le pelo .map) */
int hero_x, hero_y;
int screen_no;
int score;
int lives;
int dynamite;
int energy;
int level_no;
int laser_frames;
int shots_fired;
int rescued_count;

static int hi_score;
static int facing;              /* 1 direita, -1 esquerda */
static int hero_vy;
static int grounded;
static int flying;
static int invuln;
static int frame_no;
static int energy_max;
static int checkpoint_screen, checkpoint_x, checkpoint_y;
static unsigned char cracked_gone[NSCREEN];
static unsigned char creature_killed[NSCREEN][3];

struct creature {
    int type, x, y, base_y, minx, maxx, dir, alive, idx;
};
#define MAXCREATURES 3
static struct creature creatures[MAXCREATURES];
static int ncreatures;

static int laser_x, laser_y, laser_dir, laser_cooldown;
static int dyn_active, dyn_x, dyn_y, dyn_fuse;
static int expl_frames, expl_x, expl_y;

static int map_off;             /* screen_no * ROWS * 4, p/ tile_at */

static char tile_at(int scr, int col, int row)
{
    char t;
    if (col < 0 || col >= COLS || row < 0 || row >= ROWS)
        return '#';
    t = (char)((((const unsigned char *)maps_enc)
                [(scr == screen_no ? map_off : scr * (ROWS * 4)) +
                 (row << 2) + (col >> 2)] >>
                (6 - ((col & 3) << 1))) & 3);
    if (t == 2 && cracked_gone[scr])
        return '.';
    return t == 1 ? '#' : t == 2 ? 'X' : t == 3 ? '~' : '.';
}

static int solid_at(int scr, int px, int py)
{
    char t;
    if (px < 0 || px >= 128)
        return 1;
    if (py < HUD_H || py >= 192)
        return 0;               /* passagem entre telas */
    t = tile_at(scr, px >> 3, (py - HUD_H) >> 4);
    return t == '#' || t == 'X';
}

/* caixa colide com rocha/parede rachada? (amostra os tiles) */
static int box_hits_solid(int x, int y, int w, int h)
{
    int xs[3], ys[3], i, j;
    xs[0] = x; xs[1] = x + (w >> 1); xs[2] = x + w - 1;
    ys[0] = y; ys[1] = y + (h >> 1); ys[2] = y + h - 1;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            if ((i != 1 || j != 1) && solid_at(screen_no, xs[i], ys[j]))
                return 1;
    return 0;
}

static int box_hits_lava(int x, int y, int w, int h)
{
    int cx, cy;
    for (cy = y + 4; cy < y + h; cy += 4)
        for (cx = x + 1; cx < x + w - 1; cx += 3)
            if (cy >= HUD_H && cy < 192 &&
                tile_at(screen_no, cx >> 3, (cy - HUD_H) >> 4) == '~')
                return 1;
    return 0;
}

static int boxes_overlap(int x1, int y1, int w1, int h1,
                         int x2, int y2, int w2, int h2)
{
    return x1 < x2 + w2 && x2 < x1 + w1 &&
           y1 < y2 + h2 && y2 < y1 + h1;
}

/* ---------------- desenho da caverna (CG6) ----------------
 * Tiles 8x16 desenhados por padrao 2bpp (32 bytes, blit direto
 * na VRAM, x sempre multiplo de 8): rocha verde com dithering
 * azul (sombra) e amarelo (brilho), borda de luz no topo
 * exposto, sombra azul na base exposta, fundo azul com textura
 * sutil, estalactites/estalagmites decorativas (sem colisao),
 * parede rachada amarelada com rachadura vermelha e lava
 * vermelha com bolhas amarelas animada em 2 quadros. */

enum { PAT_ROCHA_MEIO, PAT_ROCHA_TOPO, PAT_ROCHA_LAJE, PAT_ROCHA_BASE,
       PAT_FUNDO0, PAT_ESTALACTITE, PAT_RACHADA, PAT_LAVA0, PAT_LAVA1 };
static const unsigned char tile_pats[][32] = {
    { /* ROCHA_MEIO */
        0x80,0x00,0x00,0x02,0x00,0x00,0x10,0x00,
        0x00,0x00,0x00,0x80,0x00,0x00,0x00,0x00,
        0x00,0x10,0x20,0x00,0x00,0x00,0x00,0x00,
        0x04,0x00,0x00,0x00,0x00,0x20,0x00,0x00,
    },
    { /* ROCHA_TOPO */
        0x51,0x45,0x40,0x01,0x04,0x00,0x00,0x00,
        0x00,0x00,0x04,0x00,0x00,0x00,0x00,0x20,
        0x00,0x00,0x00,0x00,0x00,0x04,0x08,0x00,
        0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,
    },
    { /* ROCHA_LAJE */
        0x51,0x45,0x40,0x01,0x04,0x00,0x00,0x04,
        0x08,0x00,0x00,0x00,0x00,0x00,0x01,0x00,
        0x00,0x00,0x00,0x08,0x00,0x00,0x40,0x00,
        0x00,0x01,0x02,0x80,0x2A,0xA8,0xA8,0x2A,
    },
    { /* ROCHA_BASE */
        0x01,0x00,0x00,0x00,0x00,0x08,0x00,0x00,
        0x40,0x00,0x00,0x01,0x02,0x00,0x00,0x00,
        0x00,0x00,0x00,0x40,0x80,0x00,0x00,0x02,
        0x00,0x00,0x02,0x80,0x2A,0xA8,0xA8,0x2A,
    },
    { /* FUNDO0 */
        0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,
        0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,
        0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,
        0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,
    },
    { /* ESTALACTITE */
        0x80,0x0A,0x80,0x0A,0xA0,0x2A,0xA1,0x2A,
        0xA0,0x2A,0xA8,0xAA,0xA8,0xAA,0xA9,0xAA,
        0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,
        0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,
    },
    { /* RACHADA */
        0x53,0x50,0x03,0x00,0x00,0xC0,0x40,0xF0,
        0x03,0x01,0x03,0x00,0x10,0xF0,0x00,0x30,
        0x00,0x70,0x00,0xF0,0x00,0xC0,0x03,0x10,
        0x13,0xC0,0x00,0xC0,0x00,0xC0,0x00,0x34,
    },
    { /* LAVA0 */
        0x5D,0x75,0x7F,0xFD,0xFF,0xFF,0xFF,0xFF,
        0xFF,0xFF,0xDF,0xFF,0xFF,0xDF,0xFF,0xFF,
        0xFF,0xFF,0xFF,0xFF,0xF7,0xFF,0xFF,0xF7,
        0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFD,0xFF,
    },
    { /* LAVA1 */
        0xD7,0x5D,0xF7,0xDF,0xFF,0xFF,0xFF,0xFF,
        0xF7,0xFF,0xFF,0xF7,0xFF,0xFF,0xFF,0xFF,
        0xFF,0xFF,0xFD,0xFF,0xFF,0xFD,0xFF,0xFF,
        0xFF,0xFF,0x7F,0xFF,0xFF,0x7F,0xFF,0xFF,
    },
};

static int lava_frame;

static void blit_tile(int x, int y, int pat);
#asm
_blit_tile:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; padrao
    sla a
    sla a
    sla a
    sla a
    sla a
    ld l,a
    ld h,0
    ld de,_tile_pats
    add hl,de
    push hl
    ld l,(ix+6)         ; y
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ix+8)         ; x
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ex de,hl            ; de = destino
    pop hl              ; hl = padrao
    ld b,16
bt_row:
    ld a,(hl)
    ld (de),a
    inc hl
    inc de
    ld a,(hl)
    ld (de),a
    inc hl
    dec de
    push hl
    ld hl,32
    add hl,de
    ex de,hl
    pop hl
    djnz bt_row
    pop ix
    ret
#endasm

static void draw_tile(int col, int row)
{
    int x = col * TILE_W;
    int y = HUD_H + row * TILE_H;
    char t = tile_at(screen_no, col, row);
    if (t == '#') {
        int above = tile_at(screen_no, col, row - 1) == '#';
        int below = tile_at(screen_no, col, row + 1) == '#';
        blit_tile(x, y, !above && !below ? PAT_ROCHA_LAJE :
                        !above ? PAT_ROCHA_TOPO :
                        !below ? PAT_ROCHA_BASE : PAT_ROCHA_MEIO);
        /* sombra lateral onde a rocha termina */
        if (tile_at(screen_no, col + 1, row) != '#')
            rect_fast(x + 6, y, 2, TILE_H, COL_BLUE);
    } else if (t == 'X') {
        blit_tile(x, y, PAT_RACHADA);
    } else if (t == '~') {
        blit_tile(x, y, lava_frame ? PAT_LAVA1 : PAT_LAVA0);
    } else {
        int hash = (col * 7 + row * 11 + screen_no * 3) % 9;
        if (tile_at(screen_no, col, row - 1) == '#' && hash < 2)
            blit_tile(x, y, PAT_ESTALACTITE);
        else {
            blit_tile(x, y, PAT_FUNDO0);
            if (hash == 0)
                plot(x + 3, y + 6, COL_GREEN);
            else if (hash == 5)
                plot(x + 5, y + 9, COL_YELLOW);
        }
    }
}

/* anima a lava redesenhando so os tiles dela */
static void redraw_lava(void)
{
    int c, r;
    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++)
            if (tile_at(screen_no, c, r) == '~')
                draw_tile(c, r);
}

static void draw_miner(void);

/* restaura os tiles por baixo de uma caixa (apagar entidade) */
static void restore_box(int x, int y, int w, int h)
{
    int c0 = x >> 3, c1 = (x + w - 1) >> 3;
    int r0 = (y - HUD_H) >> 4, r1 = (y + h - 1 - HUD_H) >> 4;
    int c, r;
    if (c0 < 0) c0 = 0;
    if (c1 >= COLS) c1 = COLS - 1;
    if (r0 < 0) r0 = 0;
    if (r1 >= ROWS) r1 = ROWS - 1;
    for (r = r0; r <= r1; r++)
        for (c = c0; c <= c1; c++)
            draw_tile(c, r);
    if (screen_no == NSCREEN - 1 &&
        boxes_overlap(x, y, w, h, MINER_X - 3, MINER_Y, 16, 16))
        draw_miner();
}

/* Sprites bitmap 2bpp com mascara (pares mascara,dados por
 * byte), desenhados direto na VRAM com deslocamento de pixel
 * e espelhamento horizontal opcional. Origem x >= 0 e sprite
 * inteiro dentro da tela (garantido pelos limites do jogo). */
static const unsigned char spr_hero[] = {
    0x00,0x00,0xFF,0x55,0x00,0x00,0x03,0x01,0xFF,0x55,0xCC,0x4C,
    0x0F,0x05,0xFF,0x55,0xF0,0x50,0x3F,0x15,0xFF,0x55,0xFC,0x54,
    0x0F,0x00,0xFF,0x55,0xF0,0x50,0x0F,0x00,0xFF,0x56,0xF0,0x50,
    0x0F,0x00,0xFF,0x55,0xF0,0x70,0x0F,0x00,0xFF,0xFF,0xFF,0xF1,
    0x0F,0x00,0xFF,0xFF,0xF0,0xF0,0x03,0x03,0xFF,0xD5,0xC0,0x40,
};
static const unsigned char spr_legs_fly[] = {
    0x03,0x00,0xF3,0x00,0xF0,0x00,0x03,0x00,0xF3,0x00,0xF0,0x00,
    0x03,0x00,0xF3,0x00,0xF0,0x00,0x0F,0x0F,0xC0,0xC0,0xFC,0xFC,
};
static const unsigned char spr_legs_w1[] = {
    0x0F,0x00,0xC3,0x00,0xF0,0x00,0x0F,0x00,0xC3,0x00,0xF0,0x00,
    0x0F,0x00,0xC3,0x00,0xF0,0x00,0x3F,0x3F,0x00,0x00,0xFC,0xFC,
};
static const unsigned char spr_bat_up[] = {
    0xFC,0x00,0x00,0x00,0x03,0x00,0xF0,0x00,0x3F,0x00,0x00,0x00,
    0x0F,0x00,0xC0,0x00,0x0F,0x00,0xCF,0x0F,0x3F,0x00,0x00,0x00,
    0x03,0x00,0xFF,0x3F,0xFC,0xC0,0x00,0x00,0x00,0x00,0x3F,0x3F,
    0xC0,0xC0,0x00,0x00,0x00,0x00,0x3F,0x37,0xC0,0x40,0x00,0x00,
    0x00,0x00,0x3F,0x3F,0xC0,0xC0,0x00,0x00,0x00,0x00,0x0F,0x05,
    0x00,0x00,0x00,0x00,
};
static const unsigned char spr_bat_down[] = {
    0x00,0x00,0x0F,0x0F,0x00,0x00,0x00,0x00,0x00,0x00,0x3F,0x3F,
    0xC0,0xC0,0x00,0x00,0x0F,0x00,0x3F,0x37,0xCF,0x40,0x00,0x00,
    0x3F,0x00,0x3F,0x3F,0xCF,0xC0,0xC0,0x00,0xFC,0x00,0x0F,0x05,
    0x03,0x00,0xF0,0x00,0xF0,0x00,0x00,0x00,0x00,0x00,0xF0,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,
};
static const unsigned char spr_spider1[] = {
    0x00,0x00,0xFF,0xFF,0x00,0x00,0x03,0x03,0xFF,0xD7,0xC0,0xC0,
    0xC3,0x03,0xFF,0xD7,0xC3,0xC0,0x33,0x03,0xFF,0xFF,0xCC,0xC0,
    0x0F,0x03,0xFF,0xFF,0xF0,0xC0,0x33,0x03,0xFF,0x7D,0xCC,0xC0,
    0xC0,0x00,0xFF,0xFF,0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
};
static const unsigned char spr_spider2[] = {
    0x00,0x00,0xFF,0xFF,0x00,0x00,0x03,0x03,0xFF,0xD7,0xC0,0xC0,
    0x33,0x03,0xFF,0xD7,0xCC,0xC0,0xC3,0x03,0xFF,0xFF,0xC3,0xC0,
    0x0F,0x03,0xFF,0xFF,0xF0,0xC0,0xC3,0x03,0xFF,0x7D,0xC3,0xC0,
    0x30,0x00,0xFF,0xFF,0x0C,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
};
static const unsigned char spr_miner1[] = {
    0x00,0x00,0xFF,0x55,0x00,0x00,0x03,0x01,0xFF,0x7D,0xC0,0x40,
    0x0F,0x05,0xFF,0x55,0xF0,0x50,0x3C,0x14,0xFF,0x55,0xF0,0x50,
    0x3C,0x14,0xFF,0x66,0xF0,0x50,0x0F,0x00,0xFF,0x55,0xF0,0x50,
    0x0F,0x00,0xFF,0xFF,0xFC,0x00,0x0F,0x00,0xFF,0x00,0xFC,0x04,
    0x0F,0x00,0xFF,0x00,0xFC,0x04,0x0F,0x05,0xFF,0x55,0xFC,0x54,
    0x03,0x00,0xC3,0x00,0xC0,0x00,0x03,0x00,0xC3,0x00,0xC0,0x00,
    0x03,0x00,0xC3,0x00,0xC0,0x00,0x03,0x00,0xC3,0x00,0xC0,0x00,
    0x03,0x00,0xC3,0x00,0xC0,0x00,0x0F,0x0F,0xC3,0xC3,0xF0,0xF0,
};
static const unsigned char spr_miner2[] = {
    0x00,0x00,0xFF,0x55,0x00,0x00,0x03,0x01,0xFF,0x7D,0xC0,0x40,
    0x0F,0x05,0xFF,0x55,0xF0,0x50,0x03,0x01,0xFF,0x55,0xC0,0x40,
    0x03,0x01,0xFF,0x99,0xC0,0x40,0x3C,0x14,0xFF,0x55,0xF0,0x50,
    0x0F,0x00,0xFF,0xFF,0xFC,0x00,0x3F,0x00,0xFF,0x00,0xFC,0x04,
    0x0F,0x00,0xFF,0x00,0xFC,0x04,0x0F,0x05,0xFF,0x55,0xFC,0x54,
    0x03,0x00,0xC3,0x00,0xC0,0x00,0x03,0x00,0xC3,0x00,0xC0,0x00,
    0x03,0x00,0xC3,0x00,0xC0,0x00,0x03,0x00,0xC3,0x00,0xC0,0x00,
    0x03,0x00,0xC3,0x00,0xC0,0x00,0x0F,0x0F,0xC3,0xC3,0xF0,0xF0,
};

static const unsigned char spr_rotor1[] = {
    0xFF,0xD5,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x57,0x00,0x00,
    0x00,0x00,0xF0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0xF0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xF0,0x00,
    0x00,0x00,0x00,0x00,
};
static const unsigned char spr_rotor2[] = {
    0x00,0x00,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x00,0x00,0x00,0x00,
    0x0F,0x00,0xFF,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0xF0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xF0,0x00,
    0x00,0x00,0x00,0x00,
};
static void blit_sprite(int x, int y, int wb, int h,
                        const unsigned char *spr, int mirror);
#asm
_blit_sprite:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; mirror
    ld (bs_mirror),a
    ld l,(ix+6)         ; spr
    ld h,(ix+7)
    ld (bs_spr),hl
    ld a,(ix+8)         ; h
    ld (bs_h),a
    ld a,(ix+10)        ; wb
    ld (bs_wb),a
    ld l,(ix+12)        ; y
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ix+14)        ; x
    ld b,a
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld (bs_dst),hl
    ld a,b
    and 3
    add a,a
    ld (bs_shift),a
    pop ix
bs_row:
    xor a
    ld (bs_pm),a
    ld (bs_pd),a
    ld (bs_col),a
bs_col_loop:
    xor a
    ld (bs_m),a
    ld (bs_d),a
    ld a,(bs_col)
    ld b,a
    ld a,(bs_wb)
    cp b
    jr z,bs_have
    jr c,bs_have
    ld a,(bs_mirror)
    or a
    jr z,bs_idx_ok
    ld a,(bs_wb)
    dec a
    sub b
    ld b,a
bs_idx_ok:
    ld a,b
    add a,a
    ld e,a
    ld d,0
    ld hl,(bs_spr)
    add hl,de
    ld a,(hl)
    ld (bs_m),a
    inc hl
    ld a,(hl)
    ld (bs_d),a
    ld a,(bs_mirror)
    or a
    jr z,bs_have
    ld a,(bs_m)
    call bs_mirror_byte
    ld (bs_m),a
    ld a,(bs_d)
    call bs_mirror_byte
    ld (bs_d),a
bs_have:
    ld a,(bs_shift)
    or a
    jr z,bs_noshift
    ld b,a
    ld a,(bs_m)
    call bs_shr
    ld c,a
    ld a,(bs_shift)
    ld b,a
    ld a,8
    sub b
    ld b,a
    ld a,(bs_pm)
    call bs_shl
    or c
    ld (bs_om),a
    ld a,(bs_shift)
    ld b,a
    ld a,(bs_d)
    call bs_shr
    ld c,a
    ld a,(bs_shift)
    ld b,a
    ld a,8
    sub b
    ld b,a
    ld a,(bs_pd)
    call bs_shl
    or c
    ld (bs_od),a
    jr bs_write
bs_noshift:
    ld a,(bs_m)
    ld (bs_om),a
    ld a,(bs_d)
    ld (bs_od),a
bs_write:
    ld a,(bs_om)
    or a
    jr z,bs_next
    ld hl,(bs_dst)
    ld a,(bs_col)
    ld e,a
    ld d,0
    add hl,de
    ld a,(bs_om)
    cpl
    and (hl)
    ld b,a
    ld a,(bs_od)
    or b
    ld (hl),a
bs_next:
    ld a,(bs_m)
    ld (bs_pm),a
    ld a,(bs_d)
    ld (bs_pd),a
    ld a,(bs_col)
    inc a
    ld (bs_col),a
    ld b,a
    ld a,(bs_wb)
    cp b
    jp nc,bs_col_loop
    ld hl,(bs_spr)
    ld a,(bs_wb)
    add a,a
    ld e,a
    ld d,0
    add hl,de
    ld (bs_spr),hl
    ld hl,(bs_dst)
    ld de,32
    add hl,de
    ld (bs_dst),hl
    ld a,(bs_h)
    dec a
    ld (bs_h),a
    jp nz,bs_row
    ret
bs_mirror_byte:
    ld b,a
    srl a
    srl a
    and $33
    ld c,a
    ld a,b
    sla a
    sla a
    and $CC
    or c
    rlca
    rlca
    rlca
    rlca
    ret
bs_shr:
    srl a
    djnz bs_shr
    ret
bs_shl:
    sla a
    djnz bs_shl
    ret
bs_dst: dw 0
bs_spr: dw 0
bs_wb: db 0
bs_h: db 0
bs_shift: db 0
bs_mirror: db 0
bs_col: db 0
bs_m: db 0
bs_d: db 0
bs_pm: db 0
bs_pd: db 0
bs_om: db 0
bs_od: db 0
#endasm

static void draw_miner_xy(int x, int y)
{
    blit_sprite(x - 1, y, 3, 16,
                ((frame_no >> 4) & 1) ? spr_miner1 : spr_miner2, 0);
}

static void draw_miner(void)
{
    draw_miner_xy(MINER_X, MINER_Y);
}

static void draw_hero(void)
{
    int x = hero_x, y = hero_y;
    if (invuln > 0 && ((frame_no >> 2) & 1))
        return;                             /* piscada pos-morte */
    /* rotor da mochila-helicoptero (2 quadros) */
    if (flying || !grounded) {
        blit_sprite(x - 5, y - 5, 5, 4,
                    ((frame_no >> 1) & 1) ? spr_rotor1 : spr_rotor2, 0);
        if (flying) {                               /* escape */
            plot(x + (facing > 0 ? 0 : 9), y + 11, COL_YELLOW);
            plot(x + (facing > 0 ? 1 : 8), y + 12, COL_RED);
        }
    }
    blit_sprite(x - 1, y, 3, 10, spr_hero, facing < 0);
    blit_sprite(x - 1, y + 10, 3, 4,
                !grounded ? spr_legs_fly : spr_legs_w1,
                (facing < 0) ^ (grounded && (frame_no & 8) != 0));
}

static void draw_creature(struct creature *cr)
{
    if (cr->type == 1)                      /* morcego 16x8 */
        blit_sprite(cr->x - 1, cr->y, 4, 7,
                    ((frame_no >> 2) & 1) ? spr_bat_up : spr_bat_down, 0);
    else                                    /* aranha 12x8 */
        blit_sprite(cr->x, cr->y, 3, 7,
                    ((frame_no >> 2) & 1) ? spr_spider1 : spr_spider2, 0);
}

static void draw_laser(void)
{
    int x0, x1;
    if (laser_frames <= 0)
        return;
    if (laser_dir > 0) { x0 = laser_x; x1 = laser_x + 24; }
    else { x0 = laser_x - 24; x1 = laser_x; }
    /* feixe com brilho: nucleo amarelo, halo vermelho piscando */
    if (laser_frames & 1)
        rect_fast(x0, laser_y - 1, x1 - x0, 4, COL_RED);
    rect_fast(x0, laser_y, x1 - x0, 2, COL_YELLOW);
}

static void draw_dynamite(void)
{
    if (!dyn_active)
        return;
    /* feixe de 3 cartuchos com cinta amarela e pavio faiscando */
    rect_fast(dyn_x, dyn_y, 5, 6, COL_RED);
    rect_fast(dyn_x, dyn_y + 2, 5, 1, COL_YELLOW);
    plot(dyn_x + 2, dyn_y - 2 - ((dyn_fuse >> 1) & 1), COL_YELLOW);
    if ((dyn_fuse >> 1) & 1)
        plot(dyn_x + 1, dyn_y - 3, COL_RED);
}

static void draw_explosion(void)
{
    int r;
    if (expl_frames <= 0)
        return;
    r = 18 - expl_frames;
    if (r < 4) r = 4;
    /* bola de fogo em camadas com faiscas */
    rect_fast(expl_x - r, expl_y - r / 2, r * 2, r, COL_YELLOW);
    rect_fast(expl_x - r / 2, expl_y - r / 4, r, r / 2, COL_RED);
    plot(expl_x - r - 2, expl_y, COL_YELLOW);
    plot(expl_x + r + 1, expl_y - r / 2, COL_RED);
}

/* ---------------- HUD ---------------- */

static int hud_score, hud_lives, hud_dyn, hud_energy, hud_level;

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 = (unsigned char)(score / 10);
    *(volatile unsigned char *)0x0124 = (unsigned char)(hi_score / 10);
}

static void hud_num(int x, int y, int value, int digits)
{
    rect_fast(x, y, digits * 4, 5, COL_BLUE);
    draw_num(x, y, value, digits, COL_YELLOW);
}

static void draw_hud(int force)
{
    int i, bar;
    (void)i;
    if (force) {
        /* painel azul escuro com filete verde embaixo */
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        static const struct txt labels[] = {
            {2, 2, COL_GREEN, 1, "PONTOS"}, {2, 9, COL_GREEN, 1, "NIVEL"},
            {46, 2, COL_GREEN, 1, "VIDAS"}, {46, 9, COL_GREEN, 1, "DIN"},
            {84, 2, COL_GREEN, 1, "ENERGIA"}
        };
        draw_texts(labels, 5);
        hud_score = hud_lives = hud_dyn = hud_energy = hud_level = -1;
    }
    if (score != hud_score) {
        hud_score = score;
        hud_num(28, 2, score > 9999 ? 9999 : score, 4);
        mirror_score();
    }
    if (level_no != hud_level) {
        hud_level = level_no;
        hud_num(28, 9, level_no, 2);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(68, 1, 15, 6, COL_BLUE);
        for (i = 0; i < lives && i < 3; i++) {
            /* mini capacete por vida */
            rect_fast(68 + i * 5, 2, 4, 2, COL_YELLOW);
            rect_fast(68 + i * 5, 4, 4, 2, COL_RED);
        }
    }
    if (dynamite != hud_dyn) {
        hud_dyn = dynamite;
        rect_fast(60, 8, 12, 6, COL_BLUE);
        rect_fast(60, 9, 3, 5, COL_RED);        /* icone dinamite */
        rect_fast(60, 11, 3, 1, COL_YELLOW);
        draw_num(66, 9, dynamite, 1, COL_YELLOW);
    }
    if (energy != hud_energy) {
        hud_energy = energy;
        bar = energy_max > 0 ? (energy * 40) / energy_max : 0;
        rect_fast(84, 9, 42, 5, COL_GREEN);     /* moldura */
        rect_fast(85, 10, 40, 3, COL_BLUE);
        if (bar > 0)
            rect_fast(85, 10, bar, 3,
                      energy > 25 ? COL_YELLOW : COL_RED);
    }
}

/* ---------------- telas e entidades ---------------- */

static void init_creatures(void)
{
    int i, count = level_no >= 2 ? 3 : 2;
    ncreatures = 0;
    for (i = 0; i < count; i++) {
        struct creature *cr;
        const struct creature_def *d;
        if (creature_killed[screen_no][i])
            continue;
        d = &creature_defs[screen_no][i];
        cr = &creatures[ncreatures++];
        {
            int *f = (int *)cr;
            const unsigned char *b = (const unsigned char *)d;
            int k;
            for (k = 0; k < 6; k++)
                f[k] = b[k < 3 ? k : k - 1];
        }
        cr->dir = (i & 1) ? -1 : 1;
        cr->alive = 1;
        cr->idx = i;
    }
}

static void draw_screen(void)
{
    int c, r, i;
    draw_hud(1);
    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++)
            draw_tile(c, r);
    if (screen_no == NSCREEN - 1)
        draw_miner();
    for (i = 0; i < ncreatures; i++)
        if (creatures[i].alive)
            draw_creature(&creatures[i]);
    draw_dynamite();
    draw_laser();
    draw_hero();
}

static void enter_screen(int scr, int hx, int hy)
{
    screen_no = scr;
    map_off = scr * (ROWS * 4);
    hero_x = hx;
    hero_y = hy;
    laser_frames = 0;
    init_creatures();
    draw_screen();
}

static void erase_entities(void)
{
    int i;
    restore_box(hero_x - 4, hero_y - 6, 19, 21);
    for (i = 0; i < ncreatures; i++)
        if (creatures[i].alive)
            restore_box(creatures[i].x, creatures[i].y, 14, 8);
    if (laser_frames > 0)
        restore_box(laser_dir > 0 ? laser_x : laser_x - 24,
                    laser_y - 1, 24, 4);
    if (dyn_active)
        restore_box(dyn_x - 1, dyn_y - 4, 7, 11);
    if (expl_frames > 0)
        restore_box(expl_x - 22, expl_y - 14, 44, 28);
}

static void draw_entities(void)
{
    int i;
    if (screen_no == NSCREEN - 1)
        draw_miner();
    for (i = 0; i < ncreatures; i++)
        if (creatures[i].alive)
            draw_creature(&creatures[i]);
    draw_dynamite();
    draw_laser();
    draw_explosion();
    draw_hero();
}

static void add_score(int points)
{
    score += points;
    if (score > 9999)
        score = 9999;
}

static void kill_creature(struct creature *cr)
{
    cr->alive = 0;
    creature_killed[screen_no][cr->idx] = 1;
    add_score(cr->type == 1 ? 50 : 75);
    sfx_start(5);
}

/* ---------------- acoes ---------------- */

static void fire_laser(void)
{
    int i, bx0, bx1;
    laser_dir = facing;
    laser_x = facing > 0 ? hero_x + HERO_W : hero_x;
    laser_y = hero_y + 7;
    laser_frames = 5;
    laser_cooldown = 10;
    shots_fired++;
    sfx_start(1);
    bx0 = facing > 0 ? laser_x : laser_x - 24;
    bx1 = bx0 + 24;
    for (i = 0; i < 24; i++) {
        int px = facing > 0 ? laser_x + i : laser_x - 1 - i;
        if (solid_at(screen_no, px, laser_y)) {
            if (facing > 0) bx1 = px; else bx0 = px + 1;
            break;
        }
    }
    for (i = 0; i < ncreatures; i++) {
        struct creature *cr = &creatures[i];
        if (cr->alive &&
            boxes_overlap(bx0, laser_y - 1, bx1 - bx0, 4,
                          cr->x, cr->y, 14, 8))
            kill_creature(cr);
    }
}

static void place_dynamite(void)
{
    if (dyn_active || dynamite <= 0)
        return;
    dynamite--;
    dyn_active = 1;
    dyn_x = hero_x + 2;
    dyn_y = hero_y + HERO_H - 6;
    dyn_fuse = 50;
    sfx_start(5);
}

/* devolve 1 se a explosao feriu o heroi */
static int explode_dynamite(void)
{
    int i, hurt = 0;
    int cx = dyn_x + 2, cy = dyn_y + 3;
    dyn_active = 0;
    expl_frames = 12;
    expl_x = cx;
    expl_y = cy;
    sfx_start(2);
    {
        static const char cracked_col[NSCREEN] =
            { -1, 7, -1, -1, 8, -1, -1 };
        int cc = cracked_col[screen_no];
        if (cc >= 0 && !cracked_gone[screen_no]) {
            int tx = cc * TILE_W + 4;
            int ty = HUD_H + 4 * TILE_H + 8;
            if (tx - cx < 26 && cx - tx < 26 &&
                ty - cy < 26 && cy - ty < 26)
                cracked_gone[screen_no] = 1;
        }
    }
    for (i = 0; i < ncreatures; i++) {
        struct creature *cr = &creatures[i];
        if (cr->alive && cr->x + 7 - cx < 24 && cx - cr->x - 7 < 24 &&
            cr->y + 4 - cy < 24 && cy - cr->y - 4 < 24)
            kill_creature(cr);
    }
    if (hero_x + 5 - cx < 16 && cx - hero_x - 5 < 16 &&
        hero_y + 7 - cy < 16 && cy - hero_y - 7 < 16)
        hurt = 1;
    return hurt;
}

/* ---------------- fisica e atualizacao ---------------- */

/* devolve: 0 normal, 1 morreu, 2 resgatou, 3 trocou de tela */
static int update_hero(int input)
{
    int step, vx = 0;
    if (input & MOVE_LEFT) { vx = -2; facing = -1; }
    if (input & MOVE_RIGHT) { vx = 2; facing = 1; }
    flying = (input & MOVE_UP) != 0;
    if (flying) {
        hero_vy = -2;
    } else if (!grounded) {
        if ((frame_no & 1) && hero_vy < 3)
            hero_vy++;
    } else {
        hero_vy = 0;
    }
    /* horizontal, 1 px por vez */
    for (step = 0; step < 2 && vx; step++) {
        int nx = hero_x + (vx > 0 ? 1 : -1);
        if (box_hits_solid(nx, hero_y, HERO_W, HERO_H))
            break;
        hero_x = nx;
    }
    /* vertical, 1 px por vez */
    grounded = 0;
    if (hero_vy != 0) {
        int dir = hero_vy > 0 ? 1 : -1;
        int n = hero_vy > 0 ? hero_vy : -hero_vy;
        for (step = 0; step < n; step++) {
            int ny = hero_y + dir;
            if (box_hits_solid(hero_x, ny, HERO_W, HERO_H)) {
                if (dir > 0)
                    grounded = 1;
                hero_vy = 0;
                break;
            }
            hero_y = ny;
        }
    } else if (box_hits_solid(hero_x, hero_y + 1, HERO_W, HERO_H)) {
        grounded = 1;
    }
    /* troca de tela */
    if (hero_y < HUD_H) {
        if (screen_no > 0) {
            enter_screen(screen_no - 1, hero_x, 192 - HERO_H - 2);
            return 3;
        }
        hero_y = HUD_H;
        hero_vy = 0;
    }
    if (hero_y + HERO_H > 192) {
        if (screen_no < NSCREEN - 1) {
            int scr = screen_no + 1;
            checkpoint_screen = scr;
            checkpoint_x = hero_x;
            checkpoint_y = HUD_H + 8;
            enter_screen(scr, hero_x, HUD_H + 2);
            return 3;
        }
        hero_y = 192 - HERO_H;
        grounded = 1;
    }
    if (box_hits_lava(hero_x, hero_y, HERO_W, HERO_H))
        return 1;
    if (screen_no == NSCREEN - 1 &&
        boxes_overlap(hero_x, hero_y, HERO_W, HERO_H,
                      MINER_X, MINER_Y, 10, 16))
        return 2;
    return 0;
}

static int update_creatures(void)
{
    int i, speed = level_no >= 3 ? 2 : 1;
    static const int bob[4] = { 0, -2, 0, 2 };
    for (i = 0; i < ncreatures; i++) {
        struct creature *cr = &creatures[i];
        if (!cr->alive)
            continue;
        cr->x += cr->dir * speed;
        if (cr->x <= cr->minx) { cr->x = cr->minx; cr->dir = 1; }
        if (cr->x >= cr->maxx) { cr->x = cr->maxx; cr->dir = -1; }
        if (cr->type == 1)
            cr->y = cr->base_y + bob[(frame_no >> 3) & 3];
        if (invuln <= 0 &&
            boxes_overlap(hero_x + 1, hero_y + 1, HERO_W - 2, HERO_H - 2,
                          cr->x + 2, cr->y + 1, 10, 6))
            return 1;
    }
    return 0;
}

static void death_animation(void)
{
    int i;
    expl_frames = 12;
    expl_x = hero_x + 5;
    expl_y = hero_y + 7;
    sfx_start(3);
    for (i = 0; i < 36; i++) {
        erase_entities();
        if (expl_frames > 0)
            expl_frames--;
        draw_entities();
        sfx_tick(1, 0);
        frame_wait();
        frame_no++;
    }
    expl_frames = 0;
    sound_off();
}

/* joga um nivel; devolve 1 = resgatou, 0 = acabaram as vidas */
static int play_level(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    unsigned int energy_ticks = ticks;

    energy_max = 100 - (level_no - 1) * 15;
    if (energy_max < 55)
        energy_max = 55;
    energy = energy_max;
    dynamite = 6;
    dyn_active = 0;
    expl_frames = 0;
    laser_frames = 0;
    laser_cooldown = 0;
    invuln = 0;
    facing = 1;
    hero_vy = 0;
    grounded = 0;
    checkpoint_screen = 0;
    checkpoint_x = 16;
    checkpoint_y = 32;
    enter_screen(0, 16, 32);

    while (lives > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;

        input = read_input();
        /* acoes na borda do fogo */
        if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE)) {
            if (input & MOVE_DOWN)
                place_dynamite();
            else if (laser_cooldown <= 0)
                fire_laser();
        }
        prev_input = input;

        erase_entities();
        for (step = 0; step < dt && result == 0; step++) {
            result = update_hero(input);
            if (result == 3)
                result = 0;         /* trocou de tela, segue */
            else if (result == 0 && update_creatures())
                result = 1;
            if (laser_frames > 0) laser_frames--;
            if (laser_cooldown > 0) laser_cooldown--;
            if (expl_frames > 0) expl_frames--;
            if (invuln > 0) invuln--;
            if (dyn_active && --dyn_fuse <= 0) {
                if (explode_dynamite() && invuln <= 0)
                    result = 1;
            }
        }
        /* energia: 1 unidade por segundo */
        if (now - energy_ticks >= 368U) {
            energy_ticks += 368U;
            if (--energy <= 0) {
                energy = 0;
                result = 1;
            }
        }

        if (result == 2) {          /* resgatou o mineiro! */
            add_score(500 + energy * 10);
            rescued_count++;
            draw_hud(0);
            sfx_start(4);
            erase_entities();
            draw_entities();
            {
                int i;
                for (i = 0; i < 44; i++) {
                    sfx_tick(1, 0);
                    frame_wait();
                    frame_no++;
                    if ((i & 7) == 0) {
                        erase_entities();
                        draw_entities();
                    }
                }
            }
            sound_off();
            return 1;
        }
        if (result == 1) {          /* morreu */
            lives--;
            draw_hud(0);
            death_animation();
            if (lives <= 0)
                return 0;
            energy = energy_max;
            energy_ticks = ticks;
            dynamite = 6;
            dyn_active = 0;
            expl_frames = 0;
            invuln = 90;
            hero_vy = 0;
            enter_screen(checkpoint_screen, checkpoint_x, checkpoint_y);
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        if ((frame_no % 18) == 0) {         /* lava borbulhando */
            lava_frame ^= 1;
            redraw_lava();
        }
        draw_entities();
        draw_hud(0);
        sfx_tick(dt, flying && !grounded);
        frame_wait();
    }
    return 0;
}

/* ---------------- titulo e fim de jogo ---------------- */

static struct creature title_bat;

static void draw_title_scene(void)
{
    int i;
    /* teto e chao de rocha com os padroes do jogo */
    for (i = 0; i < 16; i++) {
        blit_tile(i * 8, 44, PAT_ROCHA_BASE);
        blit_tile(i * 8, 116, i >= 11 ? PAT_LAVA0 : PAT_ROCHA_TOPO);
    }
    for (i = 0; i < 3; i++)
        blit_tile(16 + i * 44, 60, PAT_ESTALACTITE);
    for (i = 0; i < 4; i++)
        blit_tile(8 + i * 8, 92, PAT_ROCHA_LAJE);
    /* heroi voando, morcego e mineiro esperando */
    hero_x = 40; hero_y = 70; facing = 1;
    grounded = 0; flying = 1; invuln = 0;
    draw_hero();
    title_bat.type = 1;
    title_bat.x = 88; title_bat.y = 78;
    draw_creature(&title_bat);
    draw_miner_xy(72, 100);
}

static void draw_title(void)
{
    int i;
    rect_fast(0, 0, 128, 192, COL_BLUE);
    for (i = 0; i < 40; i++)            /* textura do fundo */
        plot((i * 37) & 127, (i * 53) % 192, COL_GREEN);
    /* logo grande com sombra */
    draw_text(19, 7, "H.E.R.O.", COL_RED, 3);
    draw_text(17, 5, "H.E.R.O.", COL_YELLOW, 3);
    rect_fast(17, 23, 94, 2, COL_GREEN);
    draw_text_c(28, "MC-1000", COL_GREEN, 2);
    frame_no = 2;
    draw_title_scene();
    {
        static const struct txt lines[] = {
            {255, 138, COL_YELLOW, 1, "RESGATE O MINEIRO"},
            {255, 148, COL_GREEN, 1, "Q VOA  A DESCE  O P LADOS"},
            {255, 156, COL_GREEN, 1, "M LASER  A+M DINAMITE"}
        };
        draw_texts(lines, 3);
    }
    if (hi_score > 0) {
        draw_text(34, 166, "RECORDE", COL_GREEN, 1);
        draw_num(66, 166, hi_score, 4, COL_YELLOW);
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
        if ((frame_no & 3) == 0) {      /* anima a cena */
            rect_fast(34, 62, 24, 24, COL_BLUE);
            rect_fast(86, 76, 18, 12, COL_BLUE);
            rect_fast(68, 98, 18, 18, COL_BLUE);
            draw_title_scene();
        }
        if ((frame_no & 15) == 0) {     /* prompt piscando */
            rect_fast(8, 178, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(179, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect_fast(14, 58, 100, 76, COL_GREEN);
    rect_fast(16, 60, 96, 72, COL_BLUE);
    {
        static const struct txt lines[] = {
            {255, 70, COL_RED, 2, "FIM DE JOGO"},
            {255, 68, COL_YELLOW, 2, "FIM DE JOGO"},
            {34, 94, COL_GREEN, 1, "PONTOS"},
            {34, 104, COL_GREEN, 1, "RECORDE"},
            {255, 124, COL_GREEN, 1, "FOGO VOLTA"}
        };
        draw_texts(lines, 5);
    }
    draw_num(62, 94, score, 4, COL_YELLOW);
    draw_num(66, 104, hi_score, 4, COL_YELLOW);
    if (score >= hi_score && score > 0)
        draw_text_c(114, "NOVO RECORDE!", COL_RED, 1);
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
    int i;
    hi_score = 0;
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
        score = 0;
        lives = 3;
        level_no = 1;
        rescued_count = 0;
        for (;;) {
            memset(cracked_gone, 0, sizeof(cracked_gone));
            memset(creature_killed, 0, sizeof(creature_killed));
            if (!play_level())
                break;
            level_no++;
            if (level_no > 9)
                level_no = 9;
        }
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

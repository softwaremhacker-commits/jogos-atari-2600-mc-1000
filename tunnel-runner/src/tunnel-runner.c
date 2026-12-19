/*
 * TUNNEL RUNNER MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do Tunnel Runner (Atari 2600, do
 * catalogo Top 100 do conjunto MC 1000 Software): labirinto de
 * corredores em primeira pessoa (vista pseudo-3D), achar a chave
 * e depois a saida de cada nivel fugindo dos Zots que perseguem
 * pelos corredores, com aviso sonoro/visual de proximidade e
 * mapa do labirinto consultavel. Nenhum codigo, grafico ou som
 * do cartucho original foi copiado; o labirinto e gerado por
 * algoritmo proprio (busca em profundidade com alguns lacos
 * abertos), os desenhos e os sons sao originais.
 *
 * Motor reaproveitado dos portes anteriores do conjunto (Freeway,
 * Mountain King, Battlezone): modo de jogo (gaming mode, regra do
 * Marcelo) com -subtype=gaming/TLOAD, pagina 0x0100-0x01FF
 * reinicializada, placar espelhado em MC_SCOREA/MC_SCOREB, IRQ da
 * ROM nao encadeada, IRQ propria de 368 Hz so contando ticks,
 * matriz do teclado/joystick lida direto pelo AY-3-8910 (reg7
 * reescrito a cada varredura) e temporizacao compensada por dt.
 * O desenho e incremental: a vista do corredor (ou o mapa) so e
 * redesenhada quando a assinatura da cena muda (posicao, rumo,
 * Zots, chave, mapa), o HUD so quando um valor muda e o aviso de
 * proximidade pisca so a moldura/linha dele - nunca a tela toda
 * a cada quadro.
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, 2 bits por pixel,
 * VRAM direta em 0x8000 (32 bytes por linha, 6 KB), porta
 * 0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o modo
 * certo aqui, sem duvida real contra o RG6/HGR (256x192, 2
 * cores): a vista do corredor e feita de retangulos grandes
 * aninhados (paredes, teto, piso), geometria que nao ganha nada
 * com o dobro de resolucao horizontal, e a leitura do jogo e por
 * cor - amarelo e parede/chave, azul e teto/passagem, verde e
 * piso/saida, vermelho e Zot/perigo. Em 2 cores, chave, saida e
 * Zot se confundiriam com a parede justamente no jogo de achar
 * a chave e fugir. Custo declarado: a vista e de bandas retas
 * (sem diagonais suaves), com profundidade de ate 7 celulas.
 *
 * Controles (quem comeca escolhe o modo, pois Q e o mesmo ponto
 * eletrico do "baixo" do joystick 1): esquerda/direita viram 90
 * graus, cima avanca, baixo recua sem virar, fogo abre/fecha o
 * mapa. Teclado: O/P viram, Q avanca, A recua, M/espaco mapa.
 * Joystick: direcoes + fogo. Credito: Marcelo Coelho Silva.
 */

#include <stdint.h>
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

#define VIEW_Y0 18              /* vista: y 18..173, HUD acima, */
#define VIEW_Y1 174             /* barra de mensagem abaixo     */
#define MAXW    12              /* labirinto maximo 12x12       */
#define STRIDE  16              /* passo das tabelas (pot. de 2:
                                   indice vira shift, sem mul/div) */
#define MAXZOT  5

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

/* glifos 3x5 empacotados: 5 linhas de 3 bits num uint16.
 * Indice: 0-9 digitos, 10-35 A-Z, 36 espaco, 37 '-', 38 '!',
 * 39 ':', 40 '/', 41 '.', 42 '+'. */
static const unsigned int font[43] = {
    0x7B6F, 0x2C97, 0x73E7, 0x72CF, 0x5BC9, 0x79CF, 0x79EF, 0x7292, 0x7BEF, 0x7BCF, 0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396B, 0x5BED, 0x7497, 0x726A, 0x5BAD, 0x4927, 0x5F6D, 0x5FED, 0x2B6A, 0x6BA4, 0x2B73, 0x6BAD, 0x388E, 0x7492, 0x5B6F, 0x5B6A, 0x5BFD, 0x5AAD, 0x5A92, 0x72A7, 0x0000, 0x01C0, 0x2482, 0x0410, 0x12A4, 0x0002, 0x05D0
};

/* draw_text em assembly: o laco em C (plot por pixel com
 * multiplicacoes) custava ~500 bytes e era o gargalo do titulo,
 * do HUD e do mapa. Reaproveita plot_core do bloco acima. */
static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale);
#asm
_draw_text:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)
    ld (tx_scale),a
    ld a,(ix+6)
    ld (plot_c),a
    ld l,(ix+8)
    ld h,(ix+9)
    ld (tx_s),hl
    ld a,(ix+10)
    ld (tx_y),a
    ld a,(ix+12)
    ld (tx_x),a
    pop ix
tx_char:
    ld hl,(tx_s)
    ld a,(hl)
    or a
    ret z
    inc hl
    ld (tx_s),hl
    cp 48
    jr c,tx_punct
    cp 58
    jr c,tx_digit
    cp 65
    jr c,tx_space
    cp 91
    jr nc,tx_space
    sub 55
    jr tx_idx
tx_digit:
    sub 48
    jr tx_idx
tx_punct:
    cp 45
    jr z,tx_37
    cp 33
    jr nz,tx_space
    ld a,38
    jr tx_idx
tx_37:
    ld a,37
    jr tx_idx
tx_space:
    ld a,36
tx_idx:
    add a,a
    ld e,a
    ld d,0
    ld hl,_font
    add hl,de
    ld e,(hl)
    inc hl
    ld d,(hl)
    ex de,hl
    ld (tx_bits),hl
    xor a
    ld (tx_row),a
tx_rowloop:
    ld hl,(tx_bits)
    ld a,h
    ld (tx_rowbits),a
    xor a
    ld (tx_col),a
tx_colloop:
    ld a,(tx_col)
    or a
    jr z,tx_m6
    cp 1
    jr z,tx_m5
    ld a,(tx_rowbits)
    and 16
    jr tx_test
tx_m6:
    ld a,(tx_rowbits)
    and 64
    jr tx_test
tx_m5:
    ld a,(tx_rowbits)
    and 32
tx_test:
    jr z,tx_nextcol
    ; bloco scale x scale em (tx_x+col*scale, tx_y+row*scale)
    ld a,(tx_y)
    ld (tx_cy),a
    ld a,(tx_row)
    or a
    jr z,tx_yok
    ld b,a
tx_yadd:
    ld a,(tx_cy)
    ld hl,tx_scale
    add a,(hl)
    ld (tx_cy),a
    djnz tx_yadd
tx_yok:
    ld a,(tx_scale)
    ld (tx_dy),a
tx_dyloop:
    ld a,(tx_x)
    ld (tx_cx),a
    ld a,(tx_col)
    or a
    jr z,tx_xok
    ld b,a
tx_xadd:
    ld a,(tx_cx)
    ld hl,tx_scale
    add a,(hl)
    ld (tx_cx),a
    djnz tx_xadd
tx_xok:
    ld a,(tx_scale)
    ld (tx_dx),a
tx_dxloop:
    ld a,(tx_cx)
    ld (plot_x),a
    xor a
    ld (plot_x+1),a
    ld a,(tx_cy)
    ld (plot_y),a
    xor a
    ld (plot_y+1),a
    call plot_core
    ld hl,tx_cx
    inc (hl)
    ld hl,tx_dx
    dec (hl)
    jr nz,tx_dxloop
    ld hl,tx_cy
    inc (hl)
    ld hl,tx_dy
    dec (hl)
    jr nz,tx_dyloop
tx_nextcol:
    ld hl,tx_col
    inc (hl)
    ld a,(hl)
    cp 3
    jp nz,tx_colloop
    ld hl,(tx_bits)
    add hl,hl
    add hl,hl
    add hl,hl
    ld (tx_bits),hl
    ld hl,tx_row
    inc (hl)
    ld a,(hl)
    cp 5
    jp nz,tx_rowloop
    ld a,(tx_scale)
    add a,a
    add a,a
    ld b,a
    ld a,(tx_x)
    add a,b
    ld (tx_x),a
    jp tx_char
tx_s: dw 0
tx_bits: dw 0
tx_x: db 0
tx_y: db 0
tx_scale: db 0
tx_row: db 0
tx_col: db 0
tx_rowbits: db 0
tx_cx: db 0
tx_cy: db 0
tx_dx: db 0
tx_dy: db 0
#endasm

static void draw_text_c(int y, const char *s, unsigned char c,
                        int scale)
{
    int n = 0;
    while (s[n]) n++;
    draw_text((128 - (n * 4 * scale - scale)) >> 1, y, s, c, scale);
}

/* buffer de 8: placar de 6 digitos + terminador sem estourar
 * (defeito conhecido de motores anteriores com buf[6]) */
static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
{
    char buf[8];
    int i;
    if (digits > 6) digits = 6;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08 */
#define AY_MIXER 0x5C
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
    /* Y1: A desce, I sobe, Y esquerda, 1 direita, 9 fogo */
    {
        static const unsigned char bits[5][2] = {
            {0x01, MOVE_DOWN}, {0x02, MOVE_UP}, {0x08, MOVE_LEFT},
            {0x10, MOVE_RIGHT}, {0x20, MOVE_FIRE}
        };
        int i;
        for (i = 0; i < 5; i++)
            if (y1 & bits[i][0])
                input |= bits[i][1];
    }
    if (y1 & 0x04)                        /* Q = desce do joystick */
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    input_fire_joy = (y1 & 0x20) != 0;
    input_fire_key = 0;
    {
        /* O vira esquerda, P direita, M/espaco fogo (mapa) */
        static const unsigned char lines[4][3] = {
            {0x7F, 0x02, MOVE_LEFT}, {0xFE, 0x04, MOVE_RIGHT},
            {0xDF, 0x02, MOVE_FIRE}, {0xEF, 0x08, MOVE_FIRE}
        };
        int i;
        for (i = 0; i < 4; i++)
            if (scan_line(lines[i][0]) & lines[i][1]) {
                input |= lines[i][2];
                if (lines[i][2] == MOVE_FIRE)
                    input_fire_key = 1;
            }
    }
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
 * Canal A: efeitos. Canal B: apito de aviso do Zot (volume e
 * ritmo pela distancia). Ruido no canal C: batida/morte.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tons A
 * e B ligados, tom C desligado, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */

static signed char sfx_frames, sfx_kind;
/* 1 passo 2 batida 3 virada 4 chave 5 saida/nivel 6 morte
 * 7 mapa 8 saida trancada 9 vida extra */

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
    ay_tone(1, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static const unsigned char sfx_len[10] =
    {0, 5, 8, 6, 30, 48, 42, 8, 20, 40};

static void sfx_start(int kind)
{
    sfx_kind = (signed char)kind;
    sfx_frames = (signed char)sfx_len[kind];
}

static void sfx_tick(int dt)
{
    int elapsed, period;
    if (sfx_frames <= 0)
        return;
    sfx_frames = (signed char)(sfx_frames - dt);
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    elapsed = sfx_len[sfx_kind] - sfx_frames;
    /* periodo = base + inclinacao * decorrido, por tipo */
    {
        static const int sfx_base[10] =
            {0, 420, 900, 300, 191, 255, 120, 180, 640, 143};
        static const signed char sfx_slope[10] =
            {0, 0, 0, -20, -4, -4, 16, 30, -12, -2};
        period = sfx_base[sfx_kind] + elapsed * sfx_slope[sfx_kind];
    }
    if (period < 40) period = 40;
    ay_tone(0, period, 11);
    if (sfx_kind == 2 || sfx_kind == 6)
        ay_noise(sfx_kind == 6 ? 20 : 8, 9);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int px, py, pdir;               /* celula e rumo 0=N 1=L 2=S 3=O */
unsigned int score;
int lives, level, maze_w, has_key, map_open;
int key_x, key_y, exit_x, exit_y;
int zot_count, zot_dist, zot_interval, invuln;
int zot_x[MAXZOT], zot_y[MAXZOT];
int steps_count, bumps_count, deaths_count, levels_done;
int keys_taken, locked_count, warn_level;
unsigned char walls[STRIDE * MAXW];   /* bits: N=1 L=2 S=4 O=8 */

static unsigned int hi_score, next_extra, rng_state;
static unsigned char dist_map[STRIDE * MAXW];
static unsigned char queue_buf[STRIDE * MAXW];
static signed char zot_t[MAXZOT];
static int frame_no, move_cool, death_pause, warn_timer, warn_on;
static int drawn_sig, hud_dirty;
static int map_static;          /* camada estatica do mapa pronta */
static int map_old_px, map_old_py;
static int map_old_zx[MAXZOT], map_old_zy[MAXZOT];
static const char *message;
static int msg_kind;            /* cor da mensagem */
static int msg_timer;           /* quadros segurando a mensagem */

static const signed char dir_dx[4] = {0, 1, 0, -1};
static const signed char dir_dy[4] = {-1, 0, 1, 0};
static const unsigned char dir_bit[4] = {1, 2, 4, 8};
static const char dir_name[5] = "NLSO";

static unsigned int rnd(void)
{
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    rng_state ^= rng_state << 8;
    return rng_state;
}

#define cell_idx(x, y) ((y) * STRIDE + (x))
#define wall_at(x, y, dir) \
    ((walls[cell_idx(x, y)] & dir_bit[dir]) != 0)

static void add_score(int p)
{
    score += (unsigned int)p;
    if (score > 60000U) score = 60000U;
    if (score >= next_extra) {
        next_extra += 10000U;
        if (lives < 9) {
            lives++;
            sfx_start(9);
        }
    }
    hud_dirty = 1;
}

/* BFS: distancia (em celulas) de (sx,sy) a todo o labirinto */
static void bfs(int sx, int sy)
{
    int head = 0, tail = 0;
    unsigned char *dp = dist_map;
    int i;
    for (i = 0; i < STRIDE * MAXW; i++)
        *dp++ = 255;
    dist_map[cell_idx(sx, sy)] = 0;
    queue_buf[tail++] = (unsigned char)cell_idx(sx, sy);
    while (head < tail) {
        int cur = queue_buf[head++];
        int cx = cur & 15, cy = cur >> 4, d;
        for (d = 0; d < 4; d++) {
            int nx, ny;
            if (walls[cur] & dir_bit[d])
                continue;
            nx = cx + dir_dx[d];
            ny = cy + dir_dy[d];
            if (dist_map[cell_idx(nx, ny)] != 255)
                continue;
            dist_map[cell_idx(nx, ny)] =
                (unsigned char)(dist_map[cur] + 1);
            queue_buf[tail++] = (unsigned char)cell_idx(nx, ny);
        }
    }
}

/* labirinto perfeito por busca em profundidade iterativa, mais
 * alguns lacos abertos para dar rota de fuga dos Zots */
static void gen_maze(void)
{
    int x, y, sp = 0, i;
    for (i = 0; i < STRIDE * MAXW; i++) {
        walls[i] = 15;
        dist_map[i] = 0;                /* visitado */
    }
    dist_map[0] = 1;
    queue_buf[sp++] = 0;
    while (sp > 0) {
        int cur = queue_buf[sp - 1];
        int cx = cur & 15, cy = cur >> 4;
        int d = -1, tries;
        for (tries = 0; tries < 8 && d < 0; tries++) {
            int dd = tries < 4 ? (int)(rnd() & 3) : tries - 4;
            int nx = cx + dir_dx[dd], ny = cy + dir_dy[dd];
            if (nx >= 0 && ny >= 0 && nx < maze_w && ny < maze_w &&
                !dist_map[cell_idx(nx, ny)])
                d = dd;
        }
        if (d < 0) {
            sp--;
            continue;
        }
        x = cx + dir_dx[d];
        y = cy + dir_dy[d];
        walls[cur] &= (unsigned char)~dir_bit[d];
        walls[cell_idx(x, y)] &= (unsigned char)~dir_bit[(d + 2) & 3];
        dist_map[cell_idx(x, y)] = 1;
        queue_buf[sp++] = (unsigned char)cell_idx(x, y);
    }
    /* lacos: derruba algumas paredes internas */
    for (i = 0; i < maze_w; i++) {
        int d;
        x = (int)(rnd() % (unsigned int)maze_w);
        y = (int)(rnd() % (unsigned int)maze_w);
        d = (int)(rnd() & 3);
        if (x + dir_dx[d] < 0 || y + dir_dy[d] < 0 ||
            x + dir_dx[d] >= maze_w || y + dir_dy[d] >= maze_w)
            continue;
        walls[cell_idx(x, y)] &= (unsigned char)~dir_bit[d];
        walls[cell_idx(x + dir_dx[d], y + dir_dy[d])] &=
            (unsigned char)~dir_bit[(d + 2) & 3];
    }
}

/* celula aleatoria longe (distancia BFS >= min_dist) de onde o
 * dist_map foi calculado; devolve pelo par (ox,oy) */
static void far_cell(int min_dist, int avoid_x, int avoid_y,
                     int *ox, int *oy)
{
    int tries, cx, cy;
    for (tries = 0; tries < 30; tries++) {
        cx = (int)(rnd() % (unsigned int)maze_w);
        cy = (int)(rnd() % (unsigned int)maze_w);
        if ((cx == 0 && cy == 0) || (cx == avoid_x && cy == avoid_y))
            continue;
        if (dist_map[cell_idx(cx, cy)] >= min_dist) {
            *ox = cx; *oy = cy;
            return;
        }
    }
    /* reserva: canto oposto (ou o outro canto, se ocupado) */
    *ox = maze_w - 1;
    *oy = maze_w - 1;
    if (*ox == avoid_x && *oy == avoid_y)
        *oy = 0;
}

static void spawn_zots(void)
{
    int i;
    bfs(px, py);
    for (i = 0; i < zot_count; i++) {
        far_cell(maze_w + 2, key_x, key_y, &zot_x[i], &zot_y[i]);
        zot_t[i] = (signed char)(zot_interval * (i + 1) /
                                 (zot_count + 1) + 10);
    }
}

static void set_message(const char *s, int kind)
{
    if (message == s && msg_kind == kind)
        return;                 /* nao redesenha o HUD a toa */
    message = s;
    msg_kind = kind;
    msg_timer = 90;
    hud_dirty = 1;
}

static void start_level(void)
{
    maze_w = 8 + (level - 1) * 2;
    if (maze_w > MAXW) maze_w = MAXW;
    zot_count = 2 + (level - 1) / 2;
    if (zot_count > MAXZOT) zot_count = MAXZOT;
    zot_interval = 38 - level * 2;
    if (zot_interval < 15) zot_interval = 15;
    rng_state ^= ticks + (unsigned int)(level * 7919);
    if (rng_state == 0) rng_state = 0xACE1;
    gen_maze();
    px = 0; py = 0;
    pdir = wall_at(0, 0, 1) ? 2 : 1;
    has_key = 0;
    map_open = 0;
    map_static = 0;
    death_pause = 0;
    invuln = 90;
    bfs(0, 0);
    far_cell(maze_w, -1, -1, &key_x, &key_y);
    far_cell(maze_w, key_x, key_y, &exit_x, &exit_y);
    spawn_zots();
    bfs(px, py);
    zot_dist = 99;
    drawn_sig = -1;
    hud_dirty = 1;
    set_message("ACHE A CHAVE", COL_YELLOW);
}

/* ---------------- HUD e barra de mensagem ---------------- */

static void mirror_score(void)
{
    unsigned int a = score / 100, b = hi_score / 100;
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(a > 255 ? 255 : a);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(b > 255 ? 255 : b);
}

static void draw_hud(void)
{
    char rumo[2];
    rect_fast(0, 0, 128, VIEW_Y0, COL_BLUE);
    rect_fast(0, VIEW_Y0 - 1, 128, 1, COL_YELLOW);
    {
        static const struct { unsigned char x; const char *s; }
            labels[3] = {{2, "PONTOS"}, {58, "NIVEL"}, {94, "VIDAS"}};
        int i;
        for (i = 0; i < 3; i++)
            draw_text(labels[i].x, 1, labels[i].s, COL_GREEN, 1);
    }
    draw_num(28, 1, score, 6, COL_YELLOW);
    draw_num(82, 1, (unsigned int)level, 2, COL_YELLOW);
    draw_num(120, 1, (unsigned int)lives, 1, COL_YELLOW);
    draw_text(2, 9, "CHAVE", has_key ? COL_YELLOW : COL_GREEN, 1);
    if (has_key)
        rect_fast(24, 11, 8, 2, COL_YELLOW);
    draw_text(40, 9, "RUMO", COL_GREEN, 1);
    rumo[0] = dir_name[pdir];
    rumo[1] = 0;
    draw_text(60, 9, rumo, COL_YELLOW, 1);
    if (warn_level > 0)
        draw_text(88, 9, "ZOT!",
                  (frame_no & 8) ? COL_RED : COL_YELLOW, 1);
    /* barra de mensagem */
    rect_fast(0, VIEW_Y1, 128, 192 - VIEW_Y1, COL_BLUE);
    rect_fast(0, VIEW_Y1, 128, 1, COL_YELLOW);
    draw_text_c(VIEW_Y1 + 4, message, (unsigned char)msg_kind, 1);
    draw_text_c(VIEW_Y1 + 11, map_open ? "FOGO FECHA O MAPA" :
                "FOGO ABRE O MAPA", COL_GREEN, 1);
    hud_dirty = 0;
    mirror_score();
}

/* ---------------- vista do corredor (pseudo-3D) ----------------
 * Retangulos aninhados por profundidade: a fatia d (celula a d
 * passos a frente) fica entre o retangulo d (borda perto) e o
 * d+1 (borda longe). Teto azul, piso verde, paredes laterais
 * amarelas com painel azul; abertura lateral e passagem azul
 * com piso verde. A parede do fundo fecha a vista. Objetos
 * (chave, saida, Zots) sao desenhados do fundo para a frente,
 * com tamanho pela profundidade. */

static const unsigned char vx0[8] = {0, 16, 28, 38, 46, 52, 57, 61};
static const unsigned char vx1[8] = {128, 112, 100, 90, 82, 76, 71, 67};
static const unsigned char vy0[8] = {18, 34, 46, 56, 64, 70, 75, 79};
static const unsigned char vy1[8] = {174, 158, 146, 136, 128, 122, 117, 113};
static const unsigned char obj_h[8] = {0, 62, 46, 35, 27, 21, 16, 12};

/* Sprites como listas de retangulos numa grade de 8 colunas
 * (rx relativo ao centro, ry do topo, rw, rh, cor), desenhados
 * por um interpretador unico com escala = altura/8: tres
 * desenhos pelo preco de um, e o tamanho acompanha a
 * profundidade do corredor. Desenhos originais. */
static const signed char spr_zot[] = {
    -4,3,1,3,COL_RED,  3,3,1,3,COL_RED,        /* bracos */
    -3,2,6,6,COL_RED,                          /* corpo */
    -2,0,4,3,COL_RED,                          /* cabeca */
    -2,1,1,1,COL_YELLOW, 1,1,1,1,COL_YELLOW,   /* olhos */
    -1,2,2,1,COL_BLUE,                         /* boca */
    -3,7,6,1,COL_BLUE                          /* pes */
};
static const signed char spr_key[] = {
    -4,0,8,5,COL_BLUE,                         /* fundo */
    -4,1,3,3,COL_YELLOW,                       /* argola */
    -3,2,1,1,COL_BLUE,                         /* furo */
    -1,2,5,1,COL_YELLOW,                       /* haste */
    3,3,1,2,COL_YELLOW, 1,3,1,1,COL_YELLOW     /* dentes */
};
static const signed char spr_exit[] = {
    -3,0,6,8,COL_YELLOW,                       /* moldura */
    -2,1,4,7,COL_GREEN,                        /* porta */
    -1,2,2,2,COL_BLUE,                         /* janela */
    1,4,1,1,COL_YELLOW                         /* macaneta */
};

static void draw_sprite(int cx, int bottom, int h, int rows,
                        const signed char *data, int n)
{
    int sc = h >> 3, i;
    if (sc < 1) sc = 1;
    for (i = 0; i < n; i++, data += 5)
        rect_fast(cx + data[0] * sc, bottom - (rows - data[1]) * sc,
                  data[2] * sc, data[3] * sc,
                  (unsigned char)data[4]);
}

static void draw_zot_sprite(int cx, int bottom, int h)
{
    draw_sprite(cx, bottom, h, 8, spr_zot, 8);
}

static void draw_key_sprite(int cx, int bottom, int h)
{
    draw_sprite(cx, bottom, h, 5, spr_key, 6);
}

static void draw_exit_sprite(int cx, int bottom, int h)
{
    draw_sprite(cx, bottom, h, 8, spr_exit, 4);
    if (h >= 35)
        draw_text(cx - 10, bottom - h - 8, "SAIDA", COL_YELLOW, 1);
}

static void draw_side(int x, int w, int y, int h, int left,
                      int has_wall)
{
    if (w <= 0)
        return;
    if (has_wall) {
        rect_fast(x, y, w, h, COL_YELLOW);
        /* parede amarela com painel azul */
        if (w >= 7 && h >= 24)
            rect_fast(x + 2, y + 6, w - 4, h - 12, COL_BLUE);
    } else {
        /* abertura: passagem azul com piso verde e batente */
        rect_fast(x, y, w, h, COL_BLUE);
        rect_fast(x, y + h - (h >> 2), w, h >> 2, COL_GREEN);
        rect_fast(left ? x + w - 1 : x, y, 1, h, COL_YELLOW);
    }
}

static void draw_view(void)
{
    int d, depth_max = 6, cx, cy, i;
    int fx = 0, fy = 0, fw = 0, fh = 0;
    const unsigned char *ax = vx0, *bx = vx1, *ay = vy0, *by = vy1;
    /* profundidade visivel: ate a primeira parede a frente */
    cx = px; cy = py;
    for (d = 0; d <= 6; d++) {
        if (wall_at(cx, cy, pdir)) {
            depth_max = d;
            break;
        }
        cx += dir_dx[pdir];
        cy += dir_dy[pdir];
    }
    cx = px; cy = py;
    for (d = 0; d <= depth_max; d++, ax++, bx++, ay++, by++) {
        int x0 = *ax, x1 = *bx, y0 = *ay, y1 = *by;
        int nx0 = ax[1], nx1 = bx[1], ny0 = ay[1], ny1 = by[1];
        rect_fast(x0, y0, x1 - x0, ny0 - y0, COL_BLUE);
        rect_fast(x0, ny1, x1 - x0, y1 - ny1, COL_GREEN);
        draw_side(x0, nx0 - x0, ny0, ny1 - ny0, 1,
                  wall_at(cx, cy, (pdir + 3) & 3));
        draw_side(nx1, x1 - nx1, ny0, ny1 - ny0, 0,
                  wall_at(cx, cy, (pdir + 1) & 3));
        /* luminaria no teto e linha do piso: pistas de fundo */
        if (ny0 - y0 >= 6)
            rect_fast(61, y0 + 2, 6, ny0 - y0 - 4, COL_YELLOW);
        if (y1 - ny1 >= 6)
            rect_fast(63, ny1 + 2, 2, y1 - ny1 - 4, COL_YELLOW);
        fx = nx0; fy = ny0; fw = nx1 - nx0; fh = ny1 - ny0;
        if (d < depth_max) {
            cx += dir_dx[pdir];
            cy += dir_dy[pdir];
        }
    }
    /* parede do fundo (ou escuridao, se o corredor segue) */
    if (!wall_at(cx, cy, pdir))
        rect_fast(fx, fy, fw, fh, COL_BLUE);  /* corredor segue */
    else {
        rect_fast(fx, fy, fw, fh, COL_YELLOW);
        if (fw >= 16 && fh >= 24)
            rect_fast(fx + 4, fy + 5, fw - 8, fh - 10, COL_BLUE);
    }
    /* objetos do fundo para a frente */
    for (d = depth_max; d >= 1; d--) {
        int bottom = vy1[d] - 3, h = obj_h[d];
        if (cx == exit_x && cy == exit_y)
            draw_exit_sprite(64, bottom, h);
        if (!has_key && cx == key_x && cy == key_y)
            draw_key_sprite(64, bottom - (h >> 3), h);
        for (i = 0; i < zot_count; i++)
            if (zot_x[i] == cx && zot_y[i] == cy)
                draw_zot_sprite(64, bottom, h);
        cx -= dir_dx[pdir];
        cy -= dir_dy[pdir];
    }
    /* moldura de aviso: vermelha piscando com Zot colado */
    if (warn_level >= 2 && (frame_no & 8)) {
        rect_fast(0, VIEW_Y0, 128, 3, COL_RED);
        rect_fast(0, VIEW_Y1 - 3, 128, 3, COL_RED);
        rect_fast(0, VIEW_Y0, 3, VIEW_Y1 - VIEW_Y0, COL_RED);
        rect_fast(125, VIEW_Y0, 3, VIEW_Y1 - VIEW_Y0, COL_RED);
    }
}

/* ---------------- mapa do labirinto ---------------- */

static void map_marker(int ox, int oy, int cs, int cx, int cy,
                       unsigned char c)
{
    int sz = cs - 4 > 1 ? cs - 4 : 2;
    rect_fast(ox + cx * cs + 2, oy + cy * cs + 2, sz, sz, c);
}

static void map_cell(int ox, int oy, int cs, int t, int x, int y)
{
    /* repinta uma celula (piso + paredes) apagando um marcador */
    int cx = ox + x * cs, cy = oy + y * cs;
    rect_fast(cx, cy, cs, cs, COL_GREEN);
    if (wall_at(x, y, 0))
        rect_fast(cx, cy, cs, t, COL_YELLOW);
    if (wall_at(x, y, 3))
        rect_fast(cx, cy, t, cs, COL_YELLOW);
    if (x == maze_w - 1)
        rect_fast(cx + cs - t, cy, t, cs, COL_YELLOW);
    if (y == maze_w - 1)
        rect_fast(cx, cy + cs - t, cs, t, COL_YELLOW);
}

static void draw_map(void)
{
    static const unsigned char geom[3][3] = {
        {14, 8, 42}, {11, 9, 43}, {9, 10, 44}
    };
    const unsigned char *g = geom[(maze_w - 8) >> 1];
    int cs = g[0], ox = g[1], oy = g[2], x, y, i, t, cx, cy;
    t = cs >= 10 ? 2 : 1;
    if (!map_static) {
        /* camada estatica: fundo, paredes, saida, chave, legenda.
         * Desenhada uma vez por abertura do mapa; depois so os
         * marcadores (voce e Zots) sao repintados. */
        rect_fast(0, VIEW_Y0, 128, VIEW_Y1 - VIEW_Y0, COL_BLUE);
        draw_text_c(VIEW_Y0 + 1, "MAPA", COL_YELLOW, 1);
        rect_fast(ox, oy, cs * maze_w, cs * maze_w, COL_GREEN);
        cy = oy;
        for (y = 0; y < maze_w; y++, cy += cs) {
            cx = ox;
            for (x = 0; x < maze_w; x++, cx += cs) {
                if (wall_at(x, y, 0))
                    rect_fast(cx, cy, cs, t, COL_YELLOW);
                if (wall_at(x, y, 3))
                    rect_fast(cx, cy, t, cs, COL_YELLOW);
            }
        }
        rect_fast(ox, oy + cs * maze_w - t, cs * maze_w, t,
                  COL_YELLOW);
        rect_fast(ox + cs * maze_w - t, oy, t, cs * maze_w,
                  COL_YELLOW);
        rect_fast(ox + exit_x * cs + 1, oy + exit_y * cs + 1,
                  cs - 2, cs - 2, COL_YELLOW);
        map_marker(ox, oy, cs, exit_x, exit_y, COL_GREEN);
        if (!has_key)
            map_marker(ox, oy, cs, key_x, key_y, COL_YELLOW);
        draw_text_c(VIEW_Y1 - 7, "AMARELO VOCE - VERMELHO ZOT",
                    COL_YELLOW, 1);
        map_static = 1;
        map_old_px = map_old_py = -1;
        for (i = 0; i < MAXZOT; i++)
            map_old_zx[i] = map_old_zy[i] = -1;
    }
    /* apaga marcadores antigos e desenha os novos */
    if (map_old_px >= 0)
        map_cell(ox, oy, cs, t, map_old_px, map_old_py);
    for (i = 0; i < zot_count; i++)
        if (map_old_zx[i] >= 0)
            map_cell(ox, oy, cs, t, map_old_zx[i], map_old_zy[i]);
    rect_fast(ox + exit_x * cs + 1, oy + exit_y * cs + 1,
              cs - 2, cs - 2, COL_YELLOW);
    map_marker(ox, oy, cs, exit_x, exit_y, COL_GREEN);
    if (!has_key)
        map_marker(ox, oy, cs, key_x, key_y, COL_YELLOW);
    for (i = 0; i < zot_count; i++) {
        map_marker(ox, oy, cs, zot_x[i], zot_y[i], COL_RED);
        map_old_zx[i] = zot_x[i];
        map_old_zy[i] = zot_y[i];
    }
    x = ox + px * cs;
    y = oy + py * cs;
    rect_fast(x + 1, y + 1, cs - 2, cs - 2, COL_YELLOW);
    rect_fast(x + (cs >> 1) - 1, y + (cs >> 1) - 1, 3, 3, COL_BLUE);
    rect_fast(x + (cs >> 1) + dir_dx[pdir] * (cs >> 1) - 1,
              y + (cs >> 1) + dir_dy[pdir] * (cs >> 1) - 1, 2, 2,
              COL_RED);
    map_old_px = px;
    map_old_py = py;
}

static int scene_sig(void)
{
    int s = px | (py << 4) | (pdir << 8) | (map_open << 10) |
            (has_key << 11) | (level << 12);
    int i;
    for (i = 0; i < zot_count; i++)
        s += (zot_x[i] | (zot_y[i] << 4)) << i;
    return s;
}

/* ---------------- jogo ---------------- */

static void update_warning(int dt)
{
    static int warn_sig = -1;
    int i, sig = scene_sig();
    if (sig != warn_sig) {
        int best = 99;
        warn_sig = sig;
        bfs(px, py);
        for (i = 0; i < zot_count; i++) {
            int dd = dist_map[cell_idx(zot_x[i], zot_y[i])];
            if (dd < best) best = dd;
        }
        zot_dist = best;
        warn_level = best <= 2 ? 2 : (best <= 4 ? 1 : 0);
    }
    /* apito no canal B: mais rapido e agudo conforme aproxima */
    warn_timer -= dt;
    if (warn_level > 0 && warn_timer <= 0) {
        ay_tone(1, 90 + zot_dist * 28, 10);
        warn_timer = 4 + zot_dist * 5;
        warn_on = 3;
    } else if (warn_on > 0) {
        warn_on -= dt;
        if (warn_on <= 0)
            ay_tone(1, 0, 0);
    }
    if (msg_timer > 0) {
        msg_timer -= dt;        /* mensagem especial em exibicao */
        return;
    }
    {
        static const char *const msgs[4] = {
            "ZOT PERTO - FUJA!", "ZOT SE APROXIMANDO",
            "VA PARA A SAIDA", "ACHE A CHAVE"
        };
        static const unsigned char msgc[4] = {
            COL_RED, COL_YELLOW, COL_GREEN, COL_YELLOW
        };
        int mi = warn_level == 2 ? 0 : warn_level == 1 ? 1 :
                 has_key ? 2 : 3;
        set_message(msgs[mi], msgc[mi]);
        msg_timer = 0;
    }
}

static void panel(int x, int y, int w, int h)
{
    rect_fast(x, y, w, h, COL_BLUE);
    rect_fast(x, y, w, 2, COL_YELLOW);
    rect_fast(x, y + h - 2, w, 2, COL_YELLOW);
}

static void die(void)
{
    lives--;
    deaths_count++;
    death_pause = 50;
    sfx_start(6);
    ay_tone(1, 0, 0);
    rect_fast(10, 70, 108, 44, COL_RED);
    panel(12, 72, 104, 40);
    draw_text_c(80, "ZOT PEGOU VOCE!", COL_RED, 1);
    draw_text_c(94, lives > 0 ? "VOLTA AO INICIO" : "FIM DE JOGO",
                COL_YELLOW, 1);
    hud_dirty = 1;
}

static void check_cell(void)
{
    if (!has_key && px == key_x && py == key_y) {
        has_key = 1;
        keys_taken++;
        add_score(500);
        sfx_start(4);
        set_message("CHAVE! VA PARA A SAIDA", COL_YELLOW);
    } else if (px == exit_x && py == exit_y) {
        if (has_key) {
            levels_done++;
            add_score(1000 + level * 100);
            sfx_start(5);
            level++;
            start_level();
            set_message("NIVEL COMPLETO!", COL_GREEN);
        } else {
            locked_count++;
            sfx_start(8);
            set_message("SAIDA TRANCADA - FALTA A CHAVE", COL_RED);
        }
    }
}

static void try_step(int dir)
{
    if (wall_at(px, py, dir)) {
        bumps_count++;
        sfx_start(2);
        return;
    }
    px += dir_dx[dir];
    py += dir_dy[dir];
    steps_count++;
    sfx_start(1);
    check_cell();
}

static void move_zots(int dt)
{
    int i, any = 0;
    for (i = 0; i < zot_count; i++) {
        zot_t[i] = (signed char)(zot_t[i] - dt);
        if (zot_t[i] <= 0) {
            zot_t[i] = (signed char)zot_interval;
            any = 1;
        }
    }
    if (!any)
        return;
    /* dist_map (distancia a voce) e mantido por update_warning */
    for (i = 0; i < zot_count; i++) {
        int d, best_d = 999, best_dir = -1;
        if (zot_t[i] != (signed char)zot_interval)
            continue;           /* este nao anda neste turno */
        for (d = 0; d < 4; d++) {
            int nx, ny, dd;
            if (wall_at(zot_x[i], zot_y[i], d))
                continue;
            nx = zot_x[i] + dir_dx[d];
            ny = zot_y[i] + dir_dy[d];
            dd = dist_map[cell_idx(nx, ny)];
            if (dd < best_d) {
                best_d = dd;
                best_dir = d;
            }
        }
        if (best_dir < 0)
            continue;
        /* 1 em 6: passo aleatorio, para nao ser cacada perfeita */
        if ((rnd() % 6) == 0) {
            d = (int)(rnd() & 3);
            if (!wall_at(zot_x[i], zot_y[i], d))
                best_dir = d;
        }
        zot_x[i] += dir_dx[best_dir];
        zot_y[i] += dir_dy[best_dir];
    }
}

static int play_game(void)
{
    int input, prev = 0xFFFF;
    unsigned int last_ticks = ticks;
    score = 0;
    lives = 3;
    level = 1;
    next_extra = 10000U;
    steps_count = bumps_count = deaths_count = 0;
    levels_done = keys_taken = locked_count = 0;
    rng_state ^= ticks * 31U + 0x1234;
    start_level();
    draw_hud();
    for (;;) {
        int dt = (int)((ticks - last_ticks) / 12);
        last_ticks = ticks;
        if (dt < 1) dt = 1;
        if (dt > 5) dt = 5;
        frame_no++;
        input = read_input();
        if (death_pause > 0) {
            death_pause -= dt;
            if (death_pause <= 0) {
                if (lives <= 0)
                    return 0;
                px = 0; py = 0;
                pdir = wall_at(0, 0, 1) ? 2 : 1;
                invuln = 120;
                spawn_zots();
                drawn_sig = -1;
                hud_dirty = 1;
            }
        } else {
            if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
                map_open = !map_open;
                if (!map_open)
                    map_static = 0;
                sfx_start(7);
                hud_dirty = 1;
            }
            if (move_cool > 0)
                move_cool -= dt;
            if (!(input & (MOVE_LEFT | MOVE_RIGHT | MOVE_UP |
                           MOVE_DOWN)))
                move_cool = 0;
            else if (move_cool <= 0) {
                if (input & MOVE_LEFT) {
                    pdir = (pdir + 3) & 3;
                    sfx_start(3);
                    move_cool = 10;
                    hud_dirty = 1;
                } else if (input & MOVE_RIGHT) {
                    pdir = (pdir + 1) & 3;
                    sfx_start(3);
                    move_cool = 10;
                    hud_dirty = 1;
                } else if (input & MOVE_UP) {
                    try_step(pdir);
                    move_cool = 9;
                } else if (input & MOVE_DOWN) {
                    try_step((pdir + 2) & 3);
                    move_cool = 9;
                }
            }
            move_zots(dt);
            if (invuln > 0)
                invuln -= dt;
            update_warning(dt);
            if (invuln <= 0) {
                int i;
                for (i = 0; i < zot_count; i++)
                    if (zot_x[i] == px && zot_y[i] == py) {
                        die();
                        break;
                    }
            }
        }
        prev = input;
        if (death_pause <= 0) {
            int sig = scene_sig();
            if (sig != drawn_sig) {
                if (map_open)
                    draw_map();
                else
                    draw_view();
                drawn_sig = sig;
            } else if (!map_open && warn_level >= 2 &&
                       (frame_no % 8) == 0) {
                draw_view();    /* pisca a moldura de aviso */
            }
        }
        if (hud_dirty || (warn_level > 0 && (frame_no % 8) == 0))
            draw_hud();
        sfx_tick(dt);
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */

static void draw_title(void)
{
    score = 0; lives = 3; level = 1;
    next_extra = 10000U;
    rng_state ^= ticks + 0x5EED;
    start_level();
    /* vista do corredor de fundo, com paineis por cima */
    warn_level = 0;
    draw_view();
    panel(4, 20, 120, 52);
    draw_text_c(25, "TUNNEL", COL_YELLOW, 3);
    draw_text_c(43, "RUNNER", COL_YELLOW, 3);
    draw_text_c(61, "MC-1000", COL_GREEN, 1);
    panel(4, 118, 120, 52);
    {
        static const char *const lines[4] = {
            "ACHE A CHAVE E A SAIDA", "FUJA DOS ZOTS VERMELHOS",
            "FOGO ABRE O MAPA", "MARCELO COELHO SILVA"
        };
        static const unsigned char linec[4] = {
            COL_YELLOW, COL_RED, COL_GREEN, COL_YELLOW
        };
        int i;
        for (i = 0; i < 4; i++)
            draw_text_c(123 + i * 9 + (i == 3 ? 5 : 0), lines[i],
                        linec[i], 1);
    }
    draw_hud();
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
            rect_fast(0, VIEW_Y1, 128, 192 - VIEW_Y1, COL_BLUE);
            rect_fast(0, VIEW_Y1, 128, 1, COL_YELLOW);
            if ((frame_no >> 4) & 1)
                draw_text_c(180, "M TECLADO - FOGO JOYSTICK",
                            COL_YELLOW, 1);
        }
    }
}

static void game_over_screen(void)
{
    rect_fast(14, 52, 100, 84, COL_YELLOW);
    panel(16, 54, 96, 80);
    draw_text_c(62, "FIM DE JOGO", COL_YELLOW, 2);
    draw_text(30, 86, "PONTOS", COL_GREEN, 1);
    draw_num(58, 86, score, 6, COL_YELLOW);
    draw_text(30, 98, "NIVEL", COL_GREEN, 1);
    draw_num(58, 98, (unsigned int)level, 2, COL_YELLOW);
    draw_text(30, 116, "RECORDE", COL_GREEN, 1);
    draw_num(62, 116, hi_score, 6, COL_YELLOW);
    wait_fire(0);
}

static void gaming_mode_init(void)
{
    int i;
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    volatile unsigned char *p = page;
    for (i = 0; i < 256; i++)
        *p++ = 0xFF;
    page[4] = page[5] = 0x01;
    page[6] = 0;
    *(volatile unsigned int *)(page + 9) = 0x010B;
    for (i = 0; i < 16; i++)
        page[0x0B + i] = 0;
    {
        static const unsigned char rets[2] = {0x20, 0x30};
        static const unsigned char zeros[6] =
            {0x23, 0x24, 0x39, 0x42, 0x4B, 0x5E};
        for (i = 0; i < 2; i++)
            page[rets[i]] = 0xC9;
        for (i = 0; i < 6; i++)
            page[zeros[i]] = 0;
    }
    *(volatile unsigned int *)(page + 0x63) = 0x8000;
    *(volatile unsigned int *)(page + 0x65) = 0x8200;
}

int main(void)
{
    hi_score = 0;
    rng_state = 0xACE1;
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
        draw_title();
        wait_fire(1);
        play_game();
        sound_off();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

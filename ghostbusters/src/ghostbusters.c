/*
 * GHOSTBUSTERS MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada no ciclo classico do jogo de caca-fantasmas da era
 * 8 bits: com o emprestimo inicial compra-se equipamento, o mapa
 * da cidade mostra o predio assombrado piscando, dirige-se ate
 * la desviando do transito (e aspirando fantasmas pelo caminho),
 * captura-se o fantasma com os feixes e a armadilha, ganha-se
 * dinheiro e mantem-se o nivel de PK abaixo do limite ate juntar
 * o bastante para o confronto final no templo. Nenhum codigo,
 * grafico ou som do cartucho original, nem arte do filme, foi
 * copiado; desenhos e sons sao originais, feitos para o hardware
 * do MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto MC 1000
 * Software (Freeway/H.E.R.O./Keystone Kapers, provados no
 * MAME4droid do Marcelo):
 *  - Modo de jogo: fita principal -subtype=gaming (TLOAD, origem
 *    0x0100, entrada 0x0200), pagina 0x0100-0x01FF reinicializada,
 *    saldo espelhado em MC_SCOREA/MC_SCOREB, IRQ da ROM nao
 *    encadeada; IRQ propria de 368 Hz so contando ticks.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR de 256x192 em 2 cores): o
 *    jogo alterna loja, mapa, rua e captura, e a cor e quem
 *    separa de relance predio assombrado piscando em vermelho,
 *    templo, sede, carro do jogador, transito, fantasmas, feixes
 *    e a barra de PK. No RG6 tudo viraria branco sobre preto e o
 *    mapa perderia justamente o sinal principal (o predio que
 *    pisca). Os 128 de largura bastam: mapa em grade 6x4, rua
 *    vertical com 3 faixas e cacadores lado a lado.
 *  - Desenho incremental: cena estatica uma vez por fase; so as
 *    entidades sao apagadas (save-under) e redesenhadas, feixes
 *    apagados replontando a linha com a cor do fundo.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (Q sobe, A desce,
 *    O/P lados, M/espaco fogo).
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

#define HUD_H 14
#define META  14000
#define PK_MAX 100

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

/* fonte 3x5 original, indexada por (caractere - 32) */
static const unsigned char font[][5] = {
    {0,0,0,0,0},
    {2,2,2,0,2},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {2,7,6,3,7},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,0,0,0,0},
    {0,2,7,2,0},
    {0,0,0,0,0},
    {0,0,7,0,0},
    {0,0,0,0,2},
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
    {4,2,1,2,4},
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
    {7,1,1,5,2},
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
    {7,1,2,4,7}
};

static void draw_text(int x, int y, const char *s, unsigned char c, int scale)
{
    int r, col;
    const unsigned char *g;
    for (; *s; s++) {
        g = font[*s - 32];
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++)
                if (g[r] & (4 >> col)) {
                    if (scale == 1)
                        plot(x + col, y + r, c);
                    else
                        rect_fast(x + col * 2, y + r * 2, 2, 2, c);
                }
        x += 4 * scale;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    int n = 0;
    while (s[n]) n++;
    draw_text((128 - (n * 4 * scale - scale)) / 2, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits, unsigned char c)
{
    char buf[8];
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}


/* Chamadas empacotadas: 5 argumentos inteiros por retangulo/texto
 * custariam ~4 KB a mais e o jogo nao caberia nos 16 KB. R/T/N
 * empacotam coordenadas em um int (constantes dobram na compilacao).
 * Largura/altura empacotadas tem 7 bits: maximo 127 (telas cheias
 * usam 127 de largura e duas metades de altura). */
static void rect_p(int xy, int whc)
{
    rect_fast(xy & 255, (xy >> 8) & 255, whc & 127,
              (whc >> 7) & 127, (unsigned char)(whc >> 14));
}
#define R(x,y,w,h,c) rect_p((x)|((y)<<8),(w)|((h)<<7)|((c)<<14))
static void text_p(int xy, const char *s, int c)
{
    draw_text(xy & 255, (xy >> 8) & 255, s, (unsigned char)c, 1);
}
#define T(x,y,s,c) text_p((x)|((y)<<8),s,c)
static void num_p(int xy, unsigned int v, int dc)
{
    draw_num(xy & 255, (xy >> 8) & 255, v, dc & 7,
             (unsigned char)(dc >> 3));
}
#define N(x,y,v,d,c) num_p((x)|((y)<<8),v,(d)|((c)<<3))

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
    if (y1 & 0x02) input |= MOVE_UP;
    if (y1 & 0x04)
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;
    if (y1 & 0x08) input |= MOVE_LEFT;
    if (y1 & 0x10) input |= MOVE_RIGHT;
    input_fire_joy = (y1 & 0x20) != 0;
    if (input_fire_joy) input |= MOVE_FIRE;
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;   /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;  /* P */
    input_fire_key = 0;
    if (scan_line(0xDF) & 0x02) input_fire_key = 1;   /* M */
    if (scan_line(0xEF) & 0x08) input_fire_key = 1;   /* espaco */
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
    int guard = 0;
    next_frame += 12;                   /* ~30 fps */
    if ((int)(ticks - next_frame) > 12)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0) {
        if (++guard > 20000) {
            next_frame = ticks;
            break;
        }
    }
}

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: tombo.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 compra 2 premio 3 batida 4 captura 5 fim 6 bip*/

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
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sfx_start(int kind)
{
    static const unsigned char dur[7] = { 0, 10, 24, 20, 60, 60, 6 };
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static void sfx_tick(int dt)
{
    int period;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    period = 90;
    if (sfx_kind == 1) period = 60 + sfx_frames * 18;
    if (sfx_kind == 2) period = 191 - ((24 - sfx_frames) >> 3) * 40;
    if (sfx_kind == 3) {
        ay_noise(10, 12);
        period = 320 - sfx_frames * 6;
    }
    if (sfx_kind == 4) period = 255 - ((60 - sfx_frames) / 12) * 40;
    if (sfx_kind == 5) period = 120 + (60 - sfx_frames) * 10;
    ay_tone(0, period, 11);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int game_state;   /*0 titulo 1 loja 2 mapa 3 direcao 4 captura
                    5 templo 6 fim 7 vitoria 8 aviso*/
unsigned int money;
int pk, pk_ticks;
int captures, escapes, vacuumed, hits_count;
int traps, has_pack;
int shop_sel;
int map_x, map_y, haunted_x, haunted_y, temple_unlocked;
int car_x, drive_dist, dest_final;
int hunter_x, ghost_x, ghost_y, capture_prog, capture_time;
int trap_dropped, trap_x, beam_on;
int frame_no;
static unsigned int rng_state;
static const char *msg_text;
static signed char banner_next, banner_timer;
static signed char shop_dirty, map_flash, map_repeat;
static unsigned char traffic_x[4], traffic_y[4], traffic_v[4],
                   traffic_on[4];
static unsigned char dgh_x[2], dgh_y[2], dgh_on[2], dgh_phase[2];
static signed char drive_invuln, drive_stun, lane_off, spawn_timer;
static signed char lane_drawn;
static signed char ghost_vx, ghost_base_y, ghost_phase;
static signed char title_ghost_y;

static unsigned int rng(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

/* save-under generico: 8 entidades de ate 5 bytes x 18 linhas */
#define NSAVE 7
static unsigned char save_buf[NSAVE][96];
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_w[NSAVE], save_on[NSAVE];

static void copy_under(int slot, int save)
{
    int r, k, w = save_w[slot];
    unsigned char *buf = save_buf[slot];
    unsigned char *vram = (unsigned char *)(0x8000 +
        save_y[slot] * 32 + save_bx[slot]);
    unsigned char *src = save ? vram : buf;
    unsigned char *dst = save ? buf : vram;
    for (r = 0; r < save_h[slot]; r++) {
        for (k = 0; k < w; k++)
            *dst++ = *src++;
        if (save)
            src += 32 - w;
        else
            dst += 32 - w;
    }
}

static void save_under(int slot, int x, int y, int w, int h)
{
    save_bx[slot] = (unsigned char)(x >> 2);
    save_y[slot] = (unsigned char)y;
    save_h[slot] = (unsigned char)h;
    save_w[slot] = (unsigned char)w;
    save_on[slot] = 1;
    copy_under(slot, 1);
}

static void restore_under(int slot)
{
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    copy_under(slot, 0);
}

static void erase_entities(void)
{
    int i;
    for (i = NSAVE - 1; i >= 0; i--)
        restore_under(i);
}

static void save_p(int slot, int xy, int wh)
{
    save_under(slot, xy & 255, (xy >> 8) & 255, wh & 15, wh >> 4);
}
#define S(slot,x,y,w,h) save_p(slot,(x)|((y)<<8),(w)|((h)<<4))

static void mirror_money(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(money / 100 > 255 ? 255 : money / 100);
    *(volatile unsigned char *)0x0124 = 0;
}

static void add_money(int delta)
{
    int m = (int)money + delta;
    if (m < 0) m = 0;
    if (m > 60000) m = 60000;
    money = (unsigned int)m;
    mirror_money();
}

/* ---------------- desenhos originais (retangulos) ---------------- */

/* Formas como tabelas de retangulos relativos (dx,dy,w,h,cor;
 * cor 4 = cor do corpo passada; -1 termina). Tabela + interpretador
 * ocupam bem menos que uma chamada por retangulo. */
static void draw_shape(int x, int y, const signed char *t,
                       int flipw, int body)
{
    while (*t >= 0) {
        int dx = t[0];
        if (flipw)
            dx = flipw - dx - t[2];
        rect_fast(x + dx, y + t[1], t[2], t[3],
                  (unsigned char)(t[4] == 4 ? body : t[4]));
        t += 5;
    }
}
static const signed char shape_car[] = {
    1,0,10,18,4, 0,3,2,4,2, 10,3,2,4,2, 0,12,2,4,2, 10,12,2,4,2,
    3,5,6,4,2, 3,10,6,3,2, 2,1,2,2,1, 8,1,2,2,1,
    2,16,2,2,3, 8,16,2,2,3, -1 };
static const signed char shape_ghost[] = {
    2,0,8,3,1, 0,3,12,8,1, 2,5,2,3,2, 8,5,2,3,2, 4,9,4,2,3,
    0,11,3,3,1, 5,11,3,3,1, 9,11,3,3,1, -1 };
static const signed char shape_hunter[] = {
    2,0,4,4,1, 1,4,6,7,3, 0,4,2,6,1, 1,11,2,5,2, 5,11,2,5,2,
    7,5,1,4,1, -1 };
static const signed char shape_trap[] = {
    0,3,10,4,3, 1,4,8,1,1, -1 };
static const signed char shape_trap_open[] = {
    -2,0,3,3,1, 9,0,3,3,1, -1 };

static void draw_car(int x, int y, unsigned char body)
{
    draw_shape(x, y, shape_car, 0, body);
}
static void draw_ghost(int x, int y)
{
    draw_shape(x, y, shape_ghost, 0, 0);
}
static void draw_hunter(int x, int y, int flip)
{
    draw_shape(x, y, shape_hunter, flip ? 8 : 0, 0);
}
static void draw_trap(int x, int y, int open)
{
    draw_shape(x, y, shape_trap, 0, 0);
    if (open) {
        draw_shape(x, y, shape_trap_open, 0, 0);
        plot(x + 5, y - 2, COL_RED);
    }
}

/* salva o fundo e desenha a forma (entidade incremental) */
static void draw_ent(int slot, int x, int y, int wh,
                     const signed char *shape, int flipw, int body)
{
    S(slot, x - 1, y, wh & 15, wh >> 4);
    draw_shape(x, y, shape, flipw, body);
}
#define ENT(slot,x,y,w,h,shape,flipw,body) \
    draw_ent(slot,x,y,(w)|((h)<<4),shape,flipw,body)

static void draw_line(int x0, int y0, int x1, int y1,
                      unsigned char c, int erase)
{
    int i, steps, xfp, step;
    steps = y0 - y1;
    if (steps < 1) steps = 1;
    xfp = x0 << 8;
    step = ((x1 - x0) << 8) / steps;
    for (i = 0; i <= steps; i += 3) {
        int y = y0 - i;
        plot(xfp >> 8, y, erase ?
             (y >= 150 ? COL_GREEN : COL_BLUE) : c);
        if (!erase)
            plot((xfp >> 8) + 1, y, COL_RED);
        xfp += step * 3;
    }
}

/* ---------------- HUD ---------------- */
static int hud_money, hud_pk, hud_traps;
static int hud_dist, hud_ctime, hud_cprog, cap_step;

static void draw_hud(int force)
{
    if (force) {
        R(0, 0, 127, HUD_H, COL_BLUE);
        R(0, HUD_H - 1, 127, 1, COL_GREEN);
        T(2,2,"$",COL_GREEN);
        T(2,8,"PK",COL_GREEN);
        T(72,2,"ARM",COL_GREEN);
        if (temple_unlocked)
            T(104,4,"TEMPLO!",COL_RED);
        hud_money = -1;
    }
    if ((int)money != hud_money || pk != hud_pk ||
        traps != hud_traps) {
        hud_money = (int)money; hud_pk = pk; hud_traps = traps;
        R(8, 2, 24, 5, COL_BLUE);
        N(8,2,money,5,COL_YELLOW);
        R(12, 8, 54, 5, COL_BLUE);
        N(12, 8, pk, 3, pk >= 75 ? COL_RED : COL_YELLOW);
        rect_fast(26, 9, 40, 3, COL_GREEN);
        rect_fast(26, 9, pk * 40 / PK_MAX, 3,
                  (unsigned char)(pk >= 75 ? COL_RED : COL_YELLOW));
        R(86, 2, 12, 5, COL_BLUE);
        N(86, 2, traps, 2, COL_YELLOW);
    }
}

static void show_msg(const char *s)
{
    msg_text = s;
    R(0, 182, 127, 10, COL_BLUE);
    draw_text_c(184, s, COL_YELLOW, 1);
}

static int clamp(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void tick_pk(void)
{
    pk_ticks++;
    if (pk_ticks >= 75) {
        pk_ticks = 0;
        if (pk < PK_MAX)
            pk++;
    }
}

static void enter_shop(void);
static void enter_map(void);
static void enter_drive(int final);
static void enter_capture(int final);
static void enter_title(void);
static void enter_end(int victory);
static void enter_banner(const char *title, int pay, int next);

static void clear_screen(int state)
{
    game_state = state;
    memset(save_on, 0, sizeof(save_on));
    R(0, 0, 127, 96, COL_BLUE);
    R(0, 96, 127, 96, COL_BLUE);
    draw_hud(1);
}

/* ---------------- loja ---------------- */
static const char *shop_name[3] = {
    "MOCHILA FEIXES", "ARMADILHA X3", "SAIR"
};
static const int shop_price[3] = { 2000, 800, 0 };

static void draw_shop_list(void)
{
    int i;
    R(0, 34, 127, 118, COL_BLUE);
    for (i = 0; i < 3; i++) {
        int y = 40 + i * 22;
        if (i == shop_sel)
            T(4,y,">",COL_RED);
        T(12,y,shop_name[i],COL_YELLOW);
        if (shop_price[i] > 0) {
            T(12,y + 7,"$",COL_GREEN);
            N(18, y + 7, shop_price[i], 4, COL_GREEN);
        }
        if (i == 1)
            N(112, y, traps, 2, COL_GREEN);
        else if (i == 0 && has_pack)
            T(100,y,"OK",COL_GREEN);
    }
}

static void enter_shop(void)
{
    shop_sel = 0;
    clear_screen(1);
    draw_text_c(20, "LOJA", COL_YELLOW, 1);
    draw_text_c(27, "META $14000", COL_GREEN, 1);
    draw_shop_list();
    draw_text_c(166, "CIMA BAIXO FOGO COMPRA", COL_GREEN, 1);
    shop_dirty = 0;
}

static void update_shop(int edge)
{
    if (edge & MOVE_UP)
        shop_sel = shop_sel > 0 ? shop_sel - 1 : 2;
    if (edge & MOVE_DOWN)
        shop_sel = shop_sel < 2 ? shop_sel + 1 : 0;
    if (edge & (MOVE_UP | MOVE_DOWN)) {
        shop_dirty = 1;
        sfx_start(6);
    }
    if (edge & MOVE_FIRE) {
        if (shop_sel == 2) {
            if (has_pack && traps > 0) {
                sfx_start(2);
                enter_map();
                return;
            }
            sfx_start(6);
            show_msg("FALTA EQUIPAMENTO");
            return;
        }
        if (shop_sel == 0 && has_pack) {
            sfx_start(6);
            show_msg("JA TEM");
            return;
        }
        if ((int)money < shop_price[shop_sel]) {
            sfx_start(6);
            show_msg("SEM DINHEIRO");
            return;
        }
        add_money(-shop_price[shop_sel]);
        if (shop_sel == 0) has_pack = 1;
        if (shop_sel == 1) traps += 3;
        sfx_start(1);
        shop_dirty = 1;
    }
}

static void draw_shop(void)
{
    if (shop_dirty) {
        draw_shop_list();
        shop_dirty = 0;
    }
    draw_hud(0);
}

/* ---------------- mapa da cidade ---------------- */
#define MAP_COLS 6
#define MAP_ROWS 4
#define CELL_W 19
#define CELL_H 36
#define MAP_OX 7
#define MAP_OY 22
#define HQ_X 0
#define HQ_Y 3
#define TEMPLE_X 5
#define TEMPLE_Y 0

static void new_haunted(void)
{
    int tries = 0;
    do {
        haunted_x = rng() % MAP_COLS;
        haunted_y = rng() % MAP_ROWS;
        tries++;
    } while (tries < 40 &&
             ((haunted_x == HQ_X && haunted_y == HQ_Y) ||
              (haunted_x == TEMPLE_X && haunted_y == TEMPLE_Y) ||
              (haunted_x == map_x && haunted_y == map_y)));
}

static const signed char shape_temple_map[] = {
    1,26,17,6,0, 3,20,13,6,1, 5,8,9,12,3, 8,2,3,6,1, -1 };
static const signed char shape_hq[] = {
    2,6,15,24,0, 2,6,15,4,1, 7,22,5,8,2, -1 };
static void draw_building(int cx, int cy)
{
    int x = MAP_OX + cx * CELL_W, y = MAP_OY + cy * CELL_H;
    int wx, wy;
    if (cx == TEMPLE_X && cy == TEMPLE_Y) {
        draw_shape(x, y, shape_temple_map, 0, 0);
        T(x + 1,y + 33,"TEMPLO",COL_RED);
        return;
    }
    if (cx == HQ_X && cy == HQ_Y) {
        draw_shape(x, y, shape_hq, 0, 0);
        T(x + 5,y + 14,"HQ",COL_BLUE);
        return;
    }
    R(x + 2, y + 4, 15, 28, COL_GREEN);
    R(x + 2, y + 4, 15, 3, COL_BLUE);
    for (wy = 0; wy < 3; wy++)
        for (wx = 0; wx < 3; wx++)
            R(x + 4 + wx * 5, y + 10 + wy * 7, 3, 4,
              ((wx + wy) & 1) ? COL_YELLOW : COL_BLUE);
    if (cx == haunted_x && cy == haunted_y) {
        R(x + 1, y + 2, 17, 4, map_flash ? COL_RED : COL_YELLOW);
        draw_ghost(x + 4, y + 12);
    }
}

static const signed char shape_marker[] = {
    3,23,13,8,1, 6,25,7,4,2, 4,24,2,2,3, 13,24,2,2,3, -1 };
static void draw_map_marker(void)
{
    int x = MAP_OX + map_x * CELL_W, y = MAP_OY + map_y * CELL_H;
    S(0, x + 2, y + 22, 5, 10);
    draw_shape(x, y, shape_marker, 0, 0);
}

static void enter_map(void)
{
    int cx, cy;
    temple_unlocked = (int)money >= META;
    clear_screen(2);
    draw_text_c(15, "SIGA O PREDIO PISCANDO", COL_YELLOW, 1);
    for (cy = 0; cy < MAP_ROWS; cy++)
        for (cx = 0; cx < MAP_COLS; cx++)
            draw_building(cx, cy);
    draw_map_marker();
    if (temple_unlocked)
        draw_text_c(170, "VA AO TEMPLO!", COL_RED, 1);
    else
        draw_text_c(170, "HQ E A LOJA", COL_GREEN, 1);
    map_repeat = 0;
}

static void map_land(void)
{
    int dest = -1;
    if (map_x == HQ_X && map_y == HQ_Y) {
        enter_shop();
        return;
    }
    if (map_x == TEMPLE_X && map_y == TEMPLE_Y) {
        if (!temple_unlocked) {
            sfx_start(6);
            show_msg("META $14000");
            return;
        }
        dest = 1;
    }
    if (map_x == haunted_x && map_y == haunted_y)
        dest = 0;
    if (dest >= 0) {
        if (traps <= 0) {
            sfx_start(6);
            show_msg("SEM ARMADILHA");
            return;
        }
        enter_drive(dest);
    }
}

static void update_map(int input, int edge)
{
    int nx = map_x, ny = map_y, act = edge;
    tick_pk();
    if (map_repeat > 0)
        map_repeat--;
    if (!act && map_repeat == 0)
        act = input;
    if (act & MOVE_LEFT) nx--;
    if (act & MOVE_RIGHT) nx++;
    if (act & MOVE_UP) ny--;
    if (act & MOVE_DOWN) ny++;
    nx = clamp(nx, 0, MAP_COLS - 1);
    ny = clamp(ny, 0, MAP_ROWS - 1);
    if (nx != map_x || ny != map_y) {
        map_repeat = 12;
        restore_under(0);
        draw_building(map_x, map_y);
        map_x = nx; map_y = ny;
        sfx_start(6);
        map_land();
        if (game_state == 2)
            draw_map_marker();
    }
    if (pk >= PK_MAX)
        enter_end(0);
}

static void draw_map(void)
{
    if ((frame_no & 15) == 0) {
        map_flash = !map_flash;
        restore_under(0);
        draw_building(haunted_x, haunted_y);
        if (haunted_x == map_x && haunted_y == map_y)
            draw_map_marker();
        else
            save_on[0] = 1;   /* marcador continua salvo */
    }
    draw_hud(0);
}

/* ---------------- direcao ate o local ---------------- */
static void lane_marks(int off, unsigned char c)
{
    int y;
    for (y = HUD_H; y < 180; y += 16) {
        int yy = y + (off & 15);
        if (yy > 176) yy -= 16;
        rect_fast(62, yy, 4, 8, c);
    }
}

static const signed char scene_road[] = {
    0,14,28,84,0, 0,98,28,84,0, 100,14,28,84,0, 100,98,28,84,0,
    29,14,2,84,1, 29,98,2,84,1, 97,14,2,84,1, 97,98,2,84,1,
    0,182,127,10,2, -1 };
static void enter_drive(int final)
{
    int i, y;
    dest_final = final;
    car_x = 58;
    drive_dist = final ? 420 : 540;
    drive_invuln = 0; drive_stun = 0; lane_off = 0; lane_drawn = 0;
    spawn_timer = 30;
    hud_dist = -1;
    for (i = 0; i < 4; i++) traffic_on[i] = 0;
    for (i = 0; i < 2; i++) dgh_on[i] = 0;
    clear_screen(3);
    draw_shape(0, 0, scene_road, 0, 0);
    for (y = 22; y < 176; y += 18) {
        R(6, y, 5, 7, COL_YELLOW);
        R(16, y + 8, 5, 7, COL_YELLOW);
        R(106, y, 5, 7, COL_YELLOW);
        R(116, y + 8, 5, 7, COL_YELLOW);
    }
    T(2, 184, final ? "RUMO AO TEMPLO" : "RUMO AO PREDIO", COL_YELLOW);
    T(84,184,"DIST",COL_GREEN);
    lane_marks(0, COL_YELLOW);
}

/* colisao por distancia entre cantos (dx,dy = soma das meias
 * larguras/alturas aproximada) */
static int overlap(int x1, int y1, int x2, int y2, int dx, int dy)
{
    int d = x1 - x2;
    if (d < 0) d = -d;
    if (d >= dx) return 0;
    d = y1 - y2;
    if (d < 0) d = -d;
    return d < dy;
}

static void update_drive(int input)
{
    int i, speed;
    tick_pk();
    speed = 2;
    if (input & MOVE_UP) speed = 3;
    if (input & MOVE_DOWN) speed = 1;
    if (drive_stun > 0) {
        drive_stun--;
        speed = 0;
    }
    if (drive_invuln > 0)
        drive_invuln--;
    if (input & MOVE_LEFT) car_x -= 2;
    if (input & MOVE_RIGHT) car_x += 2;
    car_x = clamp(car_x, 33, 83);
    drive_dist -= speed;
    lane_off += speed * 2;
    if (drive_dist <= 0) {
        enter_capture(dest_final);
        return;
    }
    spawn_timer--;
    if (spawn_timer <= 0) {
        spawn_timer = 55 + (rng() % 50);
        for (i = 0; i < 4; i++)
            if (!traffic_on[i]) {
                int lane = rng() % 3;
                traffic_on[i] = 1;
                traffic_x[i] = 38 + lane * 20;
                traffic_y[i] = 0;
                traffic_v[i] = 2 + (rng() & 1);
                break;
            }
        if ((rng() & 1)) {
            for (i = 0; i < 2; i++)
                if (!dgh_on[i]) {
                    dgh_on[i] = 1;
                    dgh_x[i] = 36 + (rng() % 52);
                    dgh_y[i] = 0;
                    dgh_phase[i] = rng() & 31;
                    break;
                }
        }
    }
    for (i = 0; i < 4; i++) {
        if (!traffic_on[i]) continue;
        traffic_y[i] += traffic_v[i] + speed;
        if (traffic_y[i] > 182) {
            traffic_on[i] = 0;
            continue;
        }
        if (drive_invuln <= 0 &&
            overlap(car_x, 150, (int)traffic_x[i],
                    (int)traffic_y[i], 11, 17)) {
            hits_count++;
            add_money(-200);
            drive_stun = 30;
            drive_invuln = 90;
            traffic_on[i] = 0;
            sfx_start(3);
            show_msg("BATIDA -200");
        }
    }
    for (i = 0; i < 2; i++) {
        if (!dgh_on[i]) continue;
        dgh_y[i] += 1 + speed;
        dgh_phase[i]++;
        dgh_x[i] += ((dgh_phase[i] >> 3) & 1) ? 1 : -1;
        dgh_x[i] = clamp(dgh_x[i], 33, 83);
        if (dgh_y[i] > 182) {
            dgh_on[i] = 0;
            continue;
        }
        if (overlap(car_x, 150, (int)dgh_x[i], (int)dgh_y[i],
                    11, 15)) {
            dgh_on[i] = 0;
            vacuumed++;
            add_money(100);
            sfx_start(2);
            show_msg("ASPIRADO +100");
        }
    }
    if (pk >= PK_MAX)
        enter_end(0);
}

static void draw_drive(void)
{
    int i;
    erase_entities();
    lane_marks(lane_drawn, COL_BLUE);
    lane_marks(lane_off, COL_YELLOW);
    lane_drawn = lane_off;
    for (i = 0; i < 4; i++)
        if (traffic_on[i] && traffic_y[i] >= HUD_H)
            ENT(1 + i, traffic_x[i], traffic_y[i], 5, 18,
                shape_car, 0, (i & 1) ? COL_RED : COL_GREEN);
    for (i = 0; i < 2; i++)
        if (dgh_on[i] && dgh_y[i] >= HUD_H)
            ENT(5 + i, dgh_x[i], dgh_y[i], 5, 14, shape_ghost, 0, 0);
    if (!(drive_invuln > 30 && ((frame_no >> 2) & 1))) {
        ENT(0, car_x, 150, 5, 18, shape_car, 0, COL_YELLOW);
        rect_fast(car_x + 2, 158, 8, 3, COL_RED); /* sirene */
    }
    if (drive_dist != hud_dist) {
        hud_dist = drive_dist;
        R(104, 184, 22, 5, COL_BLUE);
        N(104, 184, drive_dist > 0 ? drive_dist : 0, 3, COL_YELLOW);
    }
    draw_hud(0);
}

/* ---------------- captura / templo ---------------- */
static int prev_beam_on, prev_bx0, prev_bx1, drawn_hx, drawn_trap,
           prev_gx, prev_gy;

static const signed char scene_temple[] = {
    14,96,100,54,2, 14,146,100,4,0, 24,78,80,18,1,
    44,34,40,44,3, 60,22,8,12,1, 56,52,16,26,2, -1 };
static const signed char scene_building[] = {
    8,24,112,126,2, 8,24,2,126,0, 118,24,2,126,0,
    8,24,112,10,3, 56,118,16,32,2, -1 };
static const signed char scene_street[] = {
    0,150,127,42,0, 0,150,127,3,1, -1 };
static void enter_capture(int final)
{
    int i, x, y;
    dest_final = final;
    hunter_x = 34;
    ghost_x = 58;
    ghost_base_y = final ? 44 : 56;
    ghost_y = ghost_base_y;
    ghost_vx = final ? 2 : 1;
    ghost_phase = 0;
    capture_prog = 0;
    hud_ctime = hud_cprog = -1;
    cap_step = 0;
    capture_time = final ? 60 : 45;
    trap_dropped = 0;
    trap_x = 0;
    beam_on = 0;
    prev_beam_on = 0;
    drawn_hx = -99; drawn_trap = -1;
    clear_screen(final ? 5 : 4);
    if (final) {
        draw_shape(0, 0, scene_temple, 0, 0);
        for (x = 20; x < 104; x += 14)
            R(x, 100, 5, 46, COL_YELLOW);
        draw_text_c(16, "TEMPLO", COL_RED, 1);
    } else {
        draw_shape(0, 0, scene_building, 0, 0);
        draw_text_c(27, "ASSOMBRADO", COL_YELLOW, 1);
        for (y = 42; y < 130; y += 26)
            for (x = 16; x < 108; x += 22)
                R(x, y, 10, 13,
                          ((x + y) & 16) ? COL_YELLOW : COL_BLUE);
    }
    draw_shape(0, 0, scene_street, 0, 0);
    T(2,184,"TEMPO",COL_BLUE);
    T(52,184,"CAPTURA",COL_BLUE);
}

static void capture_success(void)
{
    int pay;
    captures++;
    if (dest_final) {
        add_money(2000);
        if (pk > 20) pk = 20;
        enter_banner("TEMPLO LIMPO!", 2000, 7);
        sfx_start(4);
        return;
    }
    pay = 1000 + (rng() % 6) * 100;
    add_money(pay);
    pk -= 5;
    if (pk < 0) pk = 0;
    new_haunted();
    enter_banner("FANTASMA PRESO!", pay, 2);
    sfx_start(4);
}

static void update_capture(int input, int edge)
{
    int i, center, in_beams;
    tick_pk();
    if (++cap_step >= 15) {
        cap_step = 0;
        if (capture_time > 0)
            capture_time--;
    }
    if (input & MOVE_LEFT) hunter_x -= 2;
    if (input & MOVE_RIGHT) hunter_x += 2;
    hunter_x = clamp(hunter_x, 6, 76);
    if ((edge & MOVE_DOWN) && !trap_dropped) {
        if (traps > 0) {
            traps--;
            trap_dropped = 1;
            trap_x = hunter_x + 18;
            sfx_start(1);
        } else {
            sfx_start(6);
            show_msg("SEM ARMADILHA");
        }
    }
    beam_on = (input & MOVE_FIRE) && has_pack;
    center = hunter_x + 23;
    in_beams = 0;
    if (beam_on && ghost_x + 6 >= hunter_x &&
        ghost_x + 6 <= hunter_x + 46)
        in_beams = 1;
    if (!in_beams) {
        ghost_x += ghost_vx;
        ghost_phase++;
        if (ghost_x < 10) { ghost_x = 10; ghost_vx = dest_final ? 2 : 1; }
        if (ghost_x > 104) { ghost_x = 104; ghost_vx = dest_final ? -2 : -1; }
        ghost_y = ghost_base_y + ((ghost_phase >> 3) & 7) - 3;
    }
    if (in_beams) {
        /* feixes seguram e puxam para o centro dos cacadores */
        if (ghost_x + 6 < center) ghost_x++;
        if (ghost_x + 6 > center) ghost_x--;
        if (trap_dropped) {
            capture_prog += dest_final ? 2 : 4;
            if (ghost_y < 128)
                ghost_y++;
        }
    } else if (capture_prog > 0) {
        capture_prog--;
    }
    if (capture_prog >= 100) {
        capture_success();
        return;
    }
    if (capture_time <= 0) {
        escapes++;
        pk += 8;
        if (dest_final) {
            enter_banner("ESCAPOU!", 0, 2);
        } else {
            new_haunted();
            enter_banner("FANTASMA ESCAPOU!", 0, 2);
        }
        sfx_start(5);
        return;
    }
    if (pk >= PK_MAX)
        enter_end(0);
}

static void beams(int x0, int x1, int gx, int gy, int erase)
{
    draw_line(x0, 160, gx, gy, COL_YELLOW, erase);
    draw_line(x1, 160, gx, gy, COL_YELLOW, erase);
}

static void draw_capture(void)
{
    int beam_was = prev_beam_on;
    int trap_state = trap_dropped ? (beam_on ? 2 : 1) : 0;
    if (prev_beam_on) {
        beams(prev_bx0, prev_bx1, prev_gx, prev_gy, 1);
        prev_beam_on = 0;
    }
    restore_under(0);                   /* fantasma sempre se move */
    if (beam_on) {
        prev_bx0 = hunter_x + 7;
        prev_bx1 = hunter_x + 38;
        prev_gx = ghost_x + 6; prev_gy = ghost_y + 8;
        beams(prev_bx0, prev_bx1, prev_gx, prev_gy, 0);
        prev_beam_on = 1;
    }
    ENT(0, ghost_x, ghost_y, 5, 16, shape_ghost, 0, 0);
    if (dest_final)
        rect_fast(ghost_x + 3, ghost_y - 2, 6, 2, COL_RED);
    if (trap_state != drawn_trap) {
        restore_under(3);
        if (trap_dropped) {
            S(3,trap_x - 3,172,5,10);
            draw_trap(trap_x, 174, beam_on);
        }
        drawn_trap = trap_state;
    }
    if (hunter_x != drawn_hx || beam_was) {
        restore_under(1);
        restore_under(2);
        ENT(1, hunter_x, 158, 4, 16, shape_hunter, 0, 0);
        ENT(2, hunter_x + 38, 158, 4, 16, shape_hunter, 8, 0);
        drawn_hx = hunter_x;
    }
    if (capture_time != hud_ctime) {
        hud_ctime = capture_time;
        R(24, 184, 16, 5, COL_GREEN);
        N(24, 184, capture_time, 2,
          capture_time <= 10 ? COL_RED : COL_BLUE);
    }
    if (capture_prog != hud_cprog) {
        hud_cprog = capture_prog;
        R(84, 185, 40, 4, COL_BLUE);
        rect_fast(84, 185, capture_prog * 40 / 100, 4, COL_RED);
    }
    draw_hud(0);
}

/* ---------------- aviso, titulo, fim ---------------- */
static const signed char scene_banner[] = {
    8,62,112,64,0, 10,64,108,60,2, -1 };
static const signed char scene_end[] = {
    10,44,108,104,0, 12,46,104,100,2, -1 };
static void enter_banner(const char *title, int pay, int next)
{
    game_state = 8;
    banner_next = next;
    banner_timer = 120;
    beam_on = 0;
    draw_shape(0, 0, scene_banner, 0, 0);
    draw_text_c(74, title, COL_YELLOW, 1);
    if (pay > 0) {
        T(34,90,"PAGAMENTO $",COL_GREEN);
        N(80, 90, pay, 4, COL_YELLOW);
    }
    T(34,102,"SALDO $",COL_GREEN);
    N(66,102,money,5,COL_YELLOW);
    draw_text_c(114, "FOGO CONTINUA", COL_GREEN, 1);
}

static void update_banner(int edge)
{
    if (banner_timer > 0)
        banner_timer--;
    if ((edge & MOVE_FIRE) || banner_timer <= 0) {
        if (banner_next == 7)
            enter_end(1);
        else if (pk >= PK_MAX)
            enter_end(0);
        else
            enter_map();
    }
}

static void enter_title(void)
{
    int x;
    game_state = 0;
    memset(save_on, 0, sizeof(save_on));
    title_ghost_y = 62;
    R(0, 0, 127, 96, COL_BLUE);
    R(0, 96, 127, 96, COL_BLUE);
    for (x = 0; x < 128; x += 16) {          /* skyline */
        int h = 36 + ((x >> 2) & 15);
        R(x, 150 - h, 14, h, COL_GREEN);
        R(x + 3, 156 - h, 3, 4, COL_YELLOW);
        R(x + 8, 166 - h, 3, 4, COL_YELLOW);
    }
    draw_shape(0, 0, scene_street, 0, 0);
    draw_text_c(18, "GHOSTBUSTERS", COL_RED, 2);
    draw_text_c(16, "GHOSTBUSTERS", COL_YELLOW, 2);
    draw_text_c(36, "MC-1000", COL_GREEN, 1);
    draw_car(18, 158, COL_YELLOW);
    R(20, 166, 8, 3, COL_RED);
    draw_hunter(88, 158, 0);
    draw_hunter(100, 158, 1);
    draw_text_c(140, "MARCELO COELHO SILVA", COL_YELLOW, 1);
}

static void draw_title(void)
{
    erase_entities();
    title_ghost_y = 62 + ((frame_no >> 3) & 7) - 3;
    ENT(0, 58, title_ghost_y, 5, 14, shape_ghost, 0, 0);
    if ((frame_no & 31) == 0) {
        R(4, 182, 120, 8, COL_GREEN);
        if ((frame_no >> 5) & 1)
            draw_text_c(184, "M TECLADO FOGO JOYSTICK", COL_BLUE, 1);
    }
}

static void start_game(void)
{
    money = 10000;
    pk = 20;
    pk_ticks = 0;
    captures = 0; escapes = 0; vacuumed = 0; hits_count = 0;
    traps = 0; has_pack = 0;
    map_x = 1; map_y = 3;
    temple_unlocked = 0;
    dest_final = 0;
    rng_state = (unsigned int)(ticks + 4242U);
    new_haunted();
    mirror_money();
    enter_shop();
}

static void enter_end(int victory)
{
    game_state = victory ? 7 : 6;
    beam_on = 0;
    ay_init();
    mirror_money();
    draw_shape(0, 0, scene_end, 0, 0);
    if (victory) {
        draw_text_c(56, "CIDADE SALVA!", COL_YELLOW, 2);
        draw_text_c(76, "TEMPLO LIMPO", COL_GREEN, 1);
    } else {
        draw_text_c(56, "PK NO LIMITE!", COL_RED, 2);
        draw_text_c(76, "CIDADE TOMADA", COL_GREEN, 1);
    }
    T(30,92,"SALDO $",COL_GREEN);
    N(62,92,money,5,COL_YELLOW);
    draw_text_c(134, "FOGO CONTINUA", COL_YELLOW, 1);
    sfx_start(victory ? 4 : 5);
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
    *MC_JOB = 0xC9;
    *MC_SCOREA = 0;
    *MC_SCOREB = 0;
    *MC_JOBM = 0xC9;
    page[0x39] = page[0x42] = page[0x4B] = page[0x5E] = 0;
    *MC_DSNAM = 0x8000;
    *MC_DENAM = 0x8200;
}

int main(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks;
    money = 0; pk = 0; traps = 0; captures = 0;
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, 0x98);           /* MC6847 CG6, CSS=0 */
    ay_init();
    *(unsigned char *)0x0038 = 0xC3;
    *(unsigned int *)0x0039 = (unsigned int)tick_isr;
    ticks = 0;
    next_frame = 0;
    __asm__("\tei\n");
    enter_title();
    last_ticks = ticks;
    for (;;) {
        int input, edge, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        if (dt < 1) dt = 1;
        if (dt > 3) {
            dt = 3;
            last_ticks = now;
        } else {
            last_ticks += (unsigned int)dt * 12U;
        }
        frame_no++;
        input = read_input();
        edge = input & ~prev_input;
        for (step = 0; step < dt; step++) {
            int e = step == 0 ? edge : 0;
            int st = game_state;
            if (st == 0) {
                if (e & MOVE_FIRE) {
                    control_joystick_mode =
                        input_fire_joy && !input_fire_key;
                    start_game();
                }
            } else if (st == 1) {
                if (step == 0) update_shop(e);
            } else if (st == 2) {
                update_map(input, e);
            } else if (st == 3) {
                update_drive(input);
            } else if (st == 4 || st == 5) {
                update_capture(input, e);
            } else if (st == 8) {
                if (step == 0) update_banner(e);
            } else {
                if (e & MOVE_FIRE)
                    enter_title();
            }
            if (game_state != st)
                break;
        }
        prev_input = input;
        if (game_state == 0) draw_title();
        else if (game_state == 1) draw_shop();
        else if (game_state == 2) draw_map();
        else if (game_state == 3) draw_drive();
        else if (game_state == 4 || game_state == 5) draw_capture();
        sfx_tick(dt);
        frame_wait();
    }
    return 0;
}

/*
 * VANGUARD MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da nave que atravessa tuneis de
 * rolagem atirando nas 4 direcoes: trechos horizontais, verticais
 * e diagonais, zonas de energia que dao escudo temporario,
 * combustivel drenando sem parar e o chefao Gond no fim do
 * percurso. Nenhum codigo, grafico ou som do cartucho original
 * foi copiado; desenhos, regras numericas e sons sao originais,
 * feitos para o hardware do MC-1000. Credito: Marcelo Coelho Silva.
 *
 * Conjunto MC 1000 Software (conversoes dos 100 principais jogos
 * do Atari 2600). Motor reaproveitado dos portes anteriores
 * (Freeway/H.E.R.O./Beamrider MC-1000, provados no MAME4droid):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6 porque a cor e informacao de jogo: parede amarela de
 *    borda vermelha, zona de energia verde, inimigos e Gond
 *    vermelhos, nave verde/amarela sobre o interior azul. Em
 *    RG6 (256x192, 2 cores) o tunel seria mais fino, mas zona de
 *    energia (entrar!), inimigo (atirar) e parede (evitar)
 *    virariam o mesmo branco. Custo declarado: tunel em
 *    escadinha e sprites mais grossos.
 *  - Rolagem incremental acumulada: a cada 4 passos a VRAM da
 *    area de jogo desloca 4 px em assembly no sentido do trecho
 *    (byte p/ esquerda no horizontal/diagonal, 4 linhas no
 *    vertical, 2 linhas na diagonal) e so a faixa nova de 4 px
 *    e desenhada; entidades apagam so a caixa anterior,
 *    repintando o fundo procedural por segmentos nela.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (Q sobe, A desce, O/P
 *    lados, M/espaco fogo). Sem isso Q geraria sobe+desce.
 *  - Tiro nas 4 direcoes: segurar o fogo e apertar uma direcao
 *    atira naquela direcao (a nave para de se mover enquanto
 *    mira); fogo sozinho atira na direcao para onde a nave
 *    aponta (ultima direcao de movimento).
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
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
#define SEG_LEN     480
#define NEN         6
#define NSHOT       6
#define NESHOT      4

static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* plot/rect_fast em assembly, reaproveitados do Freeway v2;
 * deslocamentos de VRAM p/ a rolagem dos tuneis (area y>=20). */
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

; coluna vertical de 1 px: vspan(x, y, h, cor) direto na VRAM
_vspan:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    and 3
    ld (vs_c),a
    ld a,(ix+6)         ; h
    or a
    jr z,vs_done
    ld (vs_h),a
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
    ld b,a
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld a,b
    and 3
    add a,a
    ld b,a
    ld a,6
    sub b
    ld b,a
    ld a,3
    ld c,a
    ld a,(vs_c)
    inc b
vs_shift:
    dec b
    jr z,vs_ready
    sla c
    sla a
    jr vs_shift
vs_ready:
    ld b,a              ; padrao
    ld a,c
    cpl
    ld c,a              ; mascara invertida
    ld a,(vs_h)
    ld d,a
vs_loop:
    ld a,(hl)
    and c
    or b
    ld (hl),a
    push de
    ld de,32
    add hl,de
    pop de
    dec d
    jr nz,vs_loop
vs_done:
    pop ix
    ret
vs_c: db 0
vs_h: db 0

; desloca a area de jogo (linhas 20..191) 4 px p/ esquerda
; (1 byte por linha; rolagem acumulada a cada 4 passos)
_shift_left_4px:
    ld hl,$8280         ; 0x8000 + 20*32
    ld b,172
sl_row:
    push bc
    push hl
    ld d,h
    ld e,l
    inc hl
    ld bc,31
    ldir
    pop hl
    ld de,32
    add hl,de
    pop bc
    djnz sl_row
    ret

; desloca a area de jogo 4 linhas p/ baixo (20..187 -> 24..191)
_shift_down_4rows:
    ld hl,$977F         ; fim da linha 187
    ld de,$97FF         ; fim da linha 191
    ld bc,168*32
    lddr
    ret

; desloca a area de jogo 4 linhas p/ cima (24..191 -> 20..187)
_shift_up_4rows:
    ld hl,$8300         ; inicio da linha 24
    ld de,$8280         ; inicio da linha 20
    ld bc,168*32
    ldir
    ret

; desloca 2 linhas p/ baixo (diagonal NE, inclinacao 1/2)
_shift_down_2rows:
    ld hl,$97BF         ; fim da linha 189
    ld de,$97FF
    ld bc,170*32
    lddr
    ret

; desloca 2 linhas p/ cima (diagonal SE)
_shift_up_2rows:
    ld hl,$82C0         ; inicio da linha 22
    ld de,$8280
    ld bc,170*32
    ldir
    ret
#endasm

extern void vspan(int x, int y, int h, unsigned char c);
extern void shift_left_4px(void);
extern void shift_down_4rows(void);
extern void shift_up_4rows(void);
extern void shift_down_2rows(void);
extern void shift_up_2rows(void);

/* ---------------- fonte 3x5 original ---------------- */

/* fonte 3x5 original: 5 linhas de 3 bits empacotadas por glifo */
static const char font_chars[] = " 0123456789ACDEFGHILMNOPQRSTVY-UBJKZ+";
static const unsigned int font_rows[] = {
    0,31599,29874,31183,29391,5101,29671,31719,9359,31727,29679,23530,14627,27502,31143,18855,15203,23533,29847,31012,23549,24573,11114,18862,15722,23470,25251,9367,11117,9389,448,31597,27566,10825,23469,30863,1488
};

static void draw_text(int x, int y, const char *s, unsigned char c, int scale)
{
    int r, col, idx;
    unsigned int rows;
    const char *p;
    for (; *s; s++) {
        idx = 0;
        for (p = font_chars; *p && *p != *s; p++)
            idx++;
        rows = font_rows[idx];
        for (r = 0; r < 5; r++, rows >>= 3)
            for (col = 0; col < 3; col++)
                if (rows & (4 >> col)) {
                    if (scale == 1)
                        vspan(x + col, y + r, 1, c);
                    else
                        rect_fast(x + (col << 1), y + (r << 1), 2, 2, c);
                }
        x += scale == 1 ? 4 : 8;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    int n = 0;
    const char *p = s;
    while (*p++) n++;
    draw_text((128 - (n * 4 * scale - scale)) >> 1, y, s, c, scale);
}

static const unsigned int pow10[5] = {10000U, 1000U, 100U, 10U, 1U};
static void draw_num(int x, int y, unsigned int value, int digits, unsigned char c)
{
    char buf[7];
    int i = 0, d;
    if (digits > 5) {
        buf[i++] = '0';
        digits = 5;
    }
    for (; digits > 0; digits--) {
        unsigned int p = pow10[5 - digits];
        d = 0;
        while (value >= p) {
            value -= p;
            d++;
        }
        buf[i++] = (char)('0' + d);
    }
    buf[i] = 0;
    draw_text(x, y, buf, c, 1);
}

#define AY_MIXER 0x5C
/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08
 * Teclado (QAOP): Q sobe (o mesmo ponto e o "desce" do joystick,
 * por isso quem comeca escolhe o modo), A desce, O/P lados. */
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
static int input_fire_joy, input_fire_key;

static int key_down(unsigned char latch, unsigned char mask)
{
    return (scan_line(latch) & mask) != 0;
}

static int read_input(void)
{
    int input = 0;
    unsigned char y1 = scan_line(0xFD);
    if (y1 & 0x02) input |= MOVE_UP;      /* joystick sobe ou I */
    if (y1 & 0x04)                        /* Q: sobe no teclado, */
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;    /* A */
    if (y1 & 0x08) input |= MOVE_LEFT;    /* joystick esq ou Y */
    if (y1 & 0x10) input |= MOVE_RIGHT;   /* joystick dir ou 1 */
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou 9 */
    if (key_down(0x7F, 0x02)) input |= MOVE_LEFT;    /* O */
    if (key_down(0xFE, 0x04)) input |= MOVE_RIGHT;   /* P */
    input_fire_key = key_down(0xDF, 0x02) ||         /* M */
                     key_down(0xEF, 0x08);           /* espaco */
    if (input_fire_joy || input_fire_key)
        input |= MOVE_FIRE;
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
    next_frame += 12;                   /* ~30 fps */
    if ((int)(ticks - next_frame) > 12)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0)
        ;
}

/* ---------------- som: efeitos originais no AY ----------------
 * Canal A: tons. Ruido no canal C: explosoes.
 * 1 tiro 2 explosao 3 escudo 4 morte 5 trecho 6 Gond explode
 * 7 impacto sem dano */
static int sfx_frames, sfx_kind;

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

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static const unsigned char sfx_dur[8] =
    {0, 6, 20, 30, 44, 40, 70, 6};
static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_dur[kind];
}

static const int sfx_base[8] =
    {0, 420, 680, 160, 790, 320, 720, 900};
static const signed char sfx_slope[8] =
    {0, -50, -22, 4, -15, -6, -9, 0};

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
    if (sfx_kind == 2 || sfx_kind == 4 || sfx_kind == 6)
        ay_noise(sfx_kind == 2 ? 16 - (sfx_frames >> 1) :
                 sfx_kind == 4 ? 9 : 5, 13);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
int ship_x, ship_y;
unsigned int score;
int lives;
int level;
int segment;                /* 0..5 trechos, 6 = Gond */
int phase;                  /* 0 tunel, 1 Gond */
int progress;               /* px rolados no trecho (0..SEG_LEN) */
int fuel;
int fuel_timer;
int shield;                 /* passos restantes de escudo */
int kills;
int shots_fired;
int last_shot_dx, last_shot_dy;
int enemy_count;
int enemy0_x, enemy0_y;
int zone_on, zone_x, zone_y, zone_timer;
int gond_hp, gond_x, gond_y, gond_kills;

static unsigned int rng;
static int frame_no;
static int scroll_px;
static int cur_half;
static int facing_dx, facing_dy;
static unsigned char invuln;
static unsigned char fire_cooldown;
static unsigned char spawn_timer;
static unsigned char zone_used;
static unsigned char ship_hidden;
static unsigned char boss_dead_timer;
static unsigned char gond_timer;

struct ent {
    unsigned char on, kind, hp, drawn, timer;
    signed char x, px;
    unsigned char y, py;
};
static struct ent enemies[NEN];

struct shot {
    unsigned char on, drawn;
    signed char x, px, vx, vy;
    unsigned char y, py;
};
static struct shot shots[NSHOT];
static struct shot eshots[NESHOT];

static int ship_px, ship_py;
static unsigned char ship_drawn;
static int gond_px, gond_py;
static unsigned char gond_drawn;
static unsigned char expl_on, expl_t;
static int expl_x, expl_y, expl_px, expl_py, expl_pw;
static unsigned char expl_drawn;

static int iabs(int v) { return v < 0 ? -v : v; }
static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}
/* anda 1 em direcao ao alvo (com zona morta opcional) */
static int approach(int cur, int target, int dead)
{
    return target > cur + dead ? cur + 1 :
           target < cur - dead ? cur - 1 : cur;
}

/* aleatorio 0..mask (mask = 2^k-1), sem modulo */
static int rnd(int mask)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)((rng >> 8) & (unsigned int)mask);
}

/* onda triangular -32..32, periodo 128 */
static int tri(int p)
{
    p &= 127;
    return p < 64 ? p - 32 : 96 - p;
}

/* tipo do trecho (= segment): 0 horiz. 1 vertical p/ cima
 * 2 diagonal NE 3 horiz. estreito 4 vertical p/ baixo
 * 5 diagonal SE 6 Gond */
static const unsigned char half_tab[7] = {44,33,42,40,33,42,0};
static void set_half(void)
{
    int narrow = (level - 1) * 2;
    if (narrow > 8) narrow = 8;
    cur_half = half_tab[segment];
    cur_half -= narrow;
}

/* centro do tunel: a=x nos trechos horizontais/diagonais
 * (devolve y), a=y nos verticais (devolve x) */
static int center_at(int a)
{
    if (segment == 1 || segment == 4) {
        if (segment == 1) a = 191 - a;
        return 64 + ((tri((a + scroll_px) >> 1) * 3) >> 2);
    }
    if (segment == 2 || segment == 5)
        return 106 + (((segment == 2 ? 64 - a : a - 64)) >> 1) +
               (tri((a + scroll_px) >> 1) >> 2);
    return 106 + tri((a + scroll_px) >> 1);
}

static int is_wall(int x, int y)
{
    int vert;
    if (phase == 1)
        return x < 3 || x > 124 || y < HUD_H + 3 || y > 188;
    vert = (segment == 1 || segment == 4);
    return iabs((vert ? x : y) - center_at(vert ? y : x)) > cur_half;
}

/* Repinta uma caixa com o fundo procedural do tunel, por
 * segmentos (parede amarela, borda vermelha, interior azul ou
 * zona verde) em retangulos: por coluna nos trechos
 * horizontais/diagonais, por linha nos verticais. E o
 * apagamento incremental das entidades e tambem desenha o
 * fundo inteiro e as faixas novas da rolagem. */
static int clip_a, clip_a1, clip_vert;
static void span(int p, int a, int b, unsigned char c)
{
    if (a < clip_a) a = clip_a;
    if (b > clip_a1) b = clip_a1;
    if (b <= a)
        return;
    if (clip_vert)
        rect_fast(a, p, b - a, 1, c);
    else
        vspan(p, a, b - a, c);
}

static void erase_box(int x, int y, int w, int h)
{
    int x1, y1, p, p1, a, a1, lo, hi, vert, zp;
    unsigned char inside;
    x1 = clampi(x + w, 0, 128);
    y1 = clampi(y + h, HUD_H, 192);
    x = clampi(x, 0, 128);
    y = clampi(y, HUD_H, 192);
    if (x1 <= x || y1 <= y)
        return;
    if (phase == 1) {               /* arena do Gond */
        rect_fast(x, y, x1 - x, y1 - y, COL_BLUE);
        if (x < 3 || x1 > 124 || y < HUD_H + 3 || y1 > 188) {
            rect_fast(0, HUD_H, 128, 3, COL_YELLOW);
            rect_fast(0, 188, 128, 4, COL_YELLOW);
            rect_fast(0, HUD_H, 3, 192 - HUD_H, COL_YELLOW);
            rect_fast(124, HUD_H, 4, 192 - HUD_H, COL_YELLOW);
        }
        return;
    }
    vert = (segment == 1 || segment == 4);
    if (!zone_on || (vert ? (y1 <= zone_y || y >= zone_y + 10)
                          : (x1 <= zone_x || x >= zone_x + 10))) {
        int c = center_at(vert ? (y + y1) >> 1 : (x + x1) >> 1);
        int margin = vert ? ((y1 - y) >> 2) + 2
                          : ((x1 - x) >> 1) + ((x1 - x) >> 3) + 2;
        int a0 = vert ? x : y;
        int a1b = vert ? x1 : y1;
        if (a0 >= c - cur_half + margin &&
            a1b <= c + cur_half + 1 - margin) {
            rect_fast(x, y, x1 - x, y1 - y, COL_BLUE);
            return;
        }
    }
    p = vert ? y : x;
    p1 = vert ? y1 : x1;
    a = vert ? x : y;
    a1 = vert ? x1 : y1;
    clip_a = a;
    clip_a1 = a1;
    clip_vert = vert;
    for (; p < p1; p++) {
        int c = center_at(p);
        lo = c - cur_half;
        hi = c + cur_half;
        inside = COL_BLUE;
        if (zone_on) {
            zp = vert ? p - zone_y : p - zone_x;
            if (zp >= 0 && zp < 10)
                inside = (zp == 4 || zp == 5) ? COL_YELLOW : COL_GREEN;
        }
        if (a >= lo && a1 <= hi + 1) {
            span(p, a, a1, inside);
            continue;
        }
        span(p, a, lo - 3, COL_YELLOW);
        span(p, lo - 3, lo, COL_RED);
        span(p, lo, hi + 1, inside);
        span(p, hi + 1, hi + 4, COL_RED);
        span(p, hi + 4, a1, COL_YELLOW);
    }
}

static void draw_bg_full(void)
{
    erase_box(0, HUD_H, 128, 192 - HUD_H);
}

/* faixa nova que entra na rolagem */
static void draw_strip_col(int x)
{
    erase_box(x, HUD_H, 1, 192 - HUD_H);
}

static void draw_strip_row(int y)
{
    erase_box(0, y, 128, 1);
}

static unsigned char mirror_a, mirror_b;

static int hud_score, hud_lives, hud_fuel, hud_shield;

static void hud_num(int x, int y, int w, unsigned int v, int digits,
                    unsigned char c)
{
    rect_fast(x, y, w, 5, COL_BLUE);
    draw_num(x, y, v, digits, c);
}

static void draw_seg_text(void)
{
    rect_fast(80, 11, 48, 5, COL_BLUE);
    draw_text(80, 11, shield > 0 ? "ESCUDO" :
              phase == 1 ? "GOND" :
              segment == 1 || segment == 4 ? "VERT" :
              segment == 2 || segment == 5 ? "DIAG" : "HORIZ",
              shield > 0 ? COL_GREEN :
              phase == 1 ? COL_RED : COL_YELLOW, 1);
}

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 11, "COMB", COL_GREEN, 1);
        hud_num(96, 2, 10, (unsigned int)level, 2, COL_YELLOW);
        draw_seg_text();
        hud_score = hud_lives = hud_fuel = hud_shield = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        hud_num(2, 2, 28, score, 6, COL_YELLOW);
        *(volatile unsigned char *)0x0123 = mirror_a;
        *(volatile unsigned char *)0x0124 = mirror_b;
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(114, 2, 14, 5, COL_BLUE);
        for (i = 0; i < lives && i < 3; i++)
            rect_fast(115 + i * 5, 2, 3, 4, COL_GREEN);
    }
    if (fuel != hud_fuel) {
        int w = (fuel * 3) >> 3;    /* ~38 px com tanque cheio */
        hud_fuel = fuel;
        rect_fast(22, 11, 40, 5, COL_RED);
        if (w > 0)
            rect_fast(22, 11, w > 38 ? 38 : w, 5,
                      fuel < 20 ? COL_YELLOW : COL_GREEN);
        hud_num(64, 11, 12, (unsigned int)(fuel < 0 ? 0 : fuel), 2,
                fuel < 20 ? COL_RED : COL_YELLOW);
    }
    if ((shield > 0) != (hud_shield > 0)) {
        hud_shield = shield;
        draw_seg_text();
    }
}

/* ---------------- desenho das entidades (formas originais) -------
 * Tabelas de retangulos {dx,dy,larg,alt,cor}; larg=0 termina. */
struct rectdef { signed char dx, dy; unsigned char w, h, c; };
static void draw_rects(int cx, int cy, const struct rectdef *t)
{
    for (; t->w; t++)
        rect_fast(cx + t->dx, cy + t->dy, t->w, t->h, t->c);
}

static const struct rectdef ship_r[] = {
    {-5,-3,10,7,0},{5,-1,4,3,1},{-7,-6,4,3,3},{-7,4,4,3,3},
    {-9,-1,2,3,1},{0,0,0,0,0}};
static const struct rectdef ship_l[] = {
    {-5,-3,10,7,0},{-8,-1,4,3,1},{4,-6,4,3,3},{4,4,4,3,3},
    {8,-1,2,3,1},{0,0,0,0,0}};
static const struct rectdef ship_u[] = {
    {-3,-5,7,10,0},{-1,-8,3,4,1},{-6,3,3,4,3},{4,3,3,4,3},
    {-1,6,3,2,1},{0,0,0,0,0}};
static const struct rectdef ship_d[] = {
    {-3,-5,7,10,0},{-1,5,3,4,1},{-6,-6,3,4,3},{4,-6,3,4,3},
    {-1,-8,3,2,1},{0,0,0,0,0}};
static const struct rectdef shield_r[] = {
    {-9,-8,19,1,0},{-9,8,19,1,0},{-9,-8,1,17,0},{9,-8,1,17,0},
    {0,0,0,0,0}};

static void draw_ship_at(int cx, int cy)
{
    draw_rects(cx, cy, facing_dx > 0 ? ship_r :
               facing_dx < 0 ? ship_l :
               facing_dy < 0 ? ship_u : ship_d);
    if (shield > 0 && (shield >= 60 || (frame_no & 4)))
        draw_rects(cx, cy, shield_r);
}

static const struct rectdef drone_r[] = {
    {-5,-3,11,7,3},{-2,-5,5,2,1},{-1,-1,3,3,1},
    {-5,4,3,2,0},{3,4,3,2,0},{0,0,0,0,0}};
static const struct rectdef hunter_r[] = {
    {-6,-4,13,9,3},{-3,-7,7,3,1},{-2,-2,5,5,1},{0,0,1,1,0},
    {-6,5,3,2,0},{4,5,3,2,0},{0,0,0,0,0}};
static const struct rectdef mine_r[] = {
    {-4,-4,9,9,1},{-1,-1,3,3,2},{-6,0,13,1,3},
    {0,-6,1,13,3},{0,0,0,0,0}};

static void draw_enemy(struct ent *e)
{
    draw_rects(e->x, e->y, e->kind == 1 ? hunter_r :
               e->kind == 2 ? mine_r : drone_r);
}

static const struct rectdef gond_r[] = {
    {-16,-18,34,37,3},{-10,-24,22,6,1},{12,-12,6,25,1},{-17,-7,11,15,0},{-14,-3,5,7,1},
    {-12,0,1,1,3},{-8,-15,4,4,2},{-8,11,4,4,2},
    {2,-15,4,4,1},{2,11,4,4,1},{-16,19,10,3,1},{0,0,0,0,0}};

static void draw_gond(void)
{
    draw_rects(gond_x, gond_y, gond_r);
    /* barra de vida do Gond sob o HUD */
    rect_fast(44, HUD_H + 2, 40, 3, COL_BLUE);
    if (gond_hp > 0)
        rect_fast(44, HUD_H + 2,
                  gond_hp * 2 > 40 ? 40 : gond_hp * 2, 3, COL_RED);
}

static void erase_shots(struct shot *sh, int n)
{
    for (; n > 0; n--, sh++)
        if (sh->drawn) {
            erase_box(sh->px - 2, sh->py - 2, 5, 5);
            sh->drawn = 0;
        }
}

static void erase_entities(void)
{
    int i;
    struct ent *e;
    if (ship_drawn) {
        erase_box(ship_px - 10, ship_py - 9, 21, 19);
        ship_drawn = 0;
    }
    for (e = enemies, i = NEN; i > 0; i--, e++)
        if (e->drawn) {
            erase_box(e->px - 8, e->py - 8, 17, 17);
            e->drawn = 0;
        }
    erase_shots(shots, NSHOT);
    erase_shots(eshots, NESHOT);
    if (gond_drawn) {
        erase_box(gond_px - 19, gond_py - 30, 40, 54);
        gond_drawn = 0;
    }
    if (expl_drawn) {
        erase_box(expl_px, expl_py, expl_pw, expl_pw);
        expl_drawn = 0;
    }
}

static void draw_shots(struct shot *sh, int n, unsigned char c)
{
    for (; n > 0; n--, sh++)
        if (sh->on) {
            if (c == COL_RED)
                rect_fast(sh->x - 1, sh->y - 1, 3, 3, c);
            else if (sh->vx != 0)
                rect_fast(sh->x - 2, sh->y, 5, 2, c);
            else
                rect_fast(sh->x, sh->y - 2, 2, 5, c);
            sh->px = sh->x; sh->py = sh->y; sh->drawn = 1;
        }
}

static void draw_entities(void)
{
    int i;
    struct ent *e;
    for (e = enemies, i = NEN; i > 0; i--, e++)
        if (e->on) {
            draw_enemy(e);
            e->px = e->x; e->py = e->y; e->drawn = 1;
        }
    draw_shots(eshots, NESHOT, COL_RED);
    draw_shots(shots, NSHOT, COL_YELLOW);
    if (phase == 1 && boss_dead_timer == 0) {
        draw_gond();
        gond_px = gond_x; gond_py = gond_y; gond_drawn = 1;
    }
    if (expl_on) {
        int r = 3 + (expl_t >> 1);
        rect_fast(expl_x - r, expl_y - (r >> 1), r * 2, r, COL_RED);
        expl_px = expl_x - r - 1;
        expl_py = expl_y - (r >> 1) - 1;
        expl_pw = r * 2 + 2;
        expl_drawn = 1;
    }
    if (!ship_hidden && (invuln == 0 || shield > 0 || (frame_no & 4))) {
        draw_ship_at(ship_x, ship_y);
        ship_px = ship_x; ship_py = ship_y; ship_drawn = 1;
    }
}

static void start_explosion(int x, int y)
{
    expl_on = 1;
    expl_x = x;
    expl_y = y;
    expl_t = 0;
}

static int score_rem;
static void add_fuel(int n)
{
    fuel += n;
    if (fuel > 99) fuel = 99;
}

static void add_score(unsigned int pts)
{
    score += pts;
    score_rem += (int)pts;
    while (score_rem >= 100) {
        score_rem -= 100;
        if (mirror_a < 255) mirror_a++;
    }
}

static void clear_entities(void)
{
    memset(enemies, 0, sizeof(enemies));
    memset(shots, 0, sizeof(shots));
    memset(eshots, 0, sizeof(eshots));
    expl_on = enemy_count = 0;
    ship_drawn = gond_drawn = expl_drawn = 0;
}

/* posicao segura da nave no inicio/respawn de cada trecho */
static void place_ship(void)
{
    ship_hidden = 0;
    if (phase == 1) {
        ship_x = 24; ship_y = 106;
        facing_dx = 1; facing_dy = 0;
    } else if (segment == 1 || segment == 4) {
        ship_y = segment == 1 ? 160 : 52;
        ship_x = center_at(ship_y);
        facing_dx = 0;
        facing_dy = segment == 1 ? -1 : 1;
    } else {
        ship_x = 24;
        ship_y = center_at(ship_x);
        facing_dx = 1; facing_dy = 0;
    }
}

static void finish_setup(void)
{
    clear_entities();
    zone_on = zone_used = progress = scroll_px = fire_cooldown = 0;
    zone_timer = 170;
    spawn_timer = 45;
    invuln = 60;
    place_ship();
    draw_bg_full();
    draw_hud(1);
}

static void setup_segment(void)
{
    set_half();
    finish_setup();
}

static void start_boss(void)
{
    phase = 1;
    segment = 6;
    set_half();
    boss_dead_timer = 0;
    gond_timer = 50;
    gond_hp = 16 + level * 4;
    gond_x = 102;
    gond_y = 106;
    finish_setup();
    spawn_timer = 120;
    sfx_start(5);
}

static void spawn_zone(void)
{
    int i;
    zone_on = 1;
    zone_used = 0;
    if (segment == 1)      { zone_y = HUD_H; zone_x = 0; }
    else if (segment == 4) { zone_y = 182; zone_x = 0; }
    else                   { zone_x = 118; zone_y = 0; }
    for (i = 0; i < 10; i++) {
        if (segment == 1 || segment == 4)
            draw_strip_row(zone_y + i);
        else if (zone_x + i < 128)
            draw_strip_col(zone_x + i);
    }
    zone_timer = 300 + rnd(127);
}

static const unsigned int enemy_pts[3] = {100, 200, 50};

static void spawn_enemy(void)
{
    int i, off, lim, x, y;
    struct ent *e;
    for (e = enemies, i = NEN; i > 0; i--, e++)
        if (!e->on)
            break;
    if (i == 0)
        return;
    i = rnd(3);
    e->on = 1;
    e->kind = phase == 1 ? 0 : i == 1 ? 1 : i == 2 ? 2 : 0;
    e->hp = e->kind == 1 ? 2 : 1;
    e->timer = 70 + rnd(63);
    lim = clampi(cur_half - 14, 4, 40);
    off = clampi(rnd(63) - 32, -lim, lim);
    if (phase == 1)      { x = gond_x - 24; y = gond_y + off; }
    else if (segment == 1) { y = HUD_H + 8; x = center_at(y) + off; }
    else if (segment == 4) { y = 184; x = center_at(y) + off; }
    else                   { x = 122; y = center_at(x) + off; }
    e->x = clampi(x, 8, 120);
    e->y = clampi(y, HUD_H + 8, 184);
}

static struct shot *find_shot(struct shot *sh, int n)
{
    for (; n > 0; n--, sh++)
        if (!sh->on)
            return sh;
    return 0;
}

static void fire_shot(int dx, int dy)
{
    struct shot *sh = find_shot(shots, NSHOT);
    if (sh) {
            sh->on = 1;
            sh->x = ship_x + dx * 9;
            sh->y = ship_y + dy * 9;
            sh->vx = (signed char)(dx * 5);
            sh->vy = (signed char)(dy * 5);
            shots_fired++;
            last_shot_dx = dx;
            last_shot_dy = dy;
            fire_cooldown = 8;
            sfx_start(1);
    }
}

/* rolagem acumulada: a cada 4 passos a VRAM desloca 4 px
 * (byte/linhas em assembly) e a faixa nova de 4 px e desenhada;
 * entre deslocamentos a geometria anda 1 px/passo e a imagem da
 * parede fica no maximo 3 px atrasada em relacao a ela. */
static void scroll_step(void)
{
    progress++;
    scroll_px = progress;
    if (progress & 3)
        return;
    if (segment == 1) {                     /* subindo: mundo desce */
        shift_down_4rows();
        if (zone_on) zone_y += 4;
        erase_box(0, HUD_H, 128, 4);
    } else if (segment == 4) {              /* descendo: mundo sobe */
        shift_up_4rows();
        if (zone_on) zone_y -= 4;
        erase_box(0, 188, 128, 4);
    } else {                                /* horizontal/diagonal */
        shift_left_4px();
        if (zone_on) zone_x -= 4;
        erase_box(124, HUD_H, 4, 192 - HUD_H);
        if (segment == 2) {
            shift_down_2rows();
            erase_box(0, HUD_H, 128, 2);
        } else if (segment == 5) {
            shift_up_2rows();
            erase_box(0, 190, 128, 2);
        }
    }
    if (zone_on && ((segment == 1 || segment == 4) ?
                    (zone_y < HUD_H - 10 || zone_y > 192) :
                    zone_x < -10))
        zone_on = 0;
}

/* um passo de jogo (~1/30 s); devolve 1 se a nave morreu */
static int update_step(int input, int prev_input)
{
    int i, j, dx, dy, nb, max_en;
    struct ent *e;
    struct shot *sh;

    if (boss_dead_timer > 0) {
        if (--boss_dead_timer == 0) {
            level++;
            add_fuel(40);
            phase = 0;
            segment = 0;
            setup_segment();
            sfx_start(5);
        }
        if (expl_on && ++expl_t > 24)
            expl_on = 0;
        return 0;
    }

    /* combustivel: o relogio do percurso */
    if (++fuel_timer >= 50) {
        fuel_timer = 0;
        --fuel;
        if (fuel <= 0) {
            fuel = 0;
            return 1;
        }
    }
    if (shield > 0) shield--;
    if (invuln > 0) invuln--;
    if (fire_cooldown > 0) fire_cooldown--;

    /* movimento e mira: fogo segurado + direcao = tiro naquela
     * direcao (nave parada); fogo sozinho = tiro p/ onde aponta */
    dx = dy = 0;
    if (input & MOVE_RIGHT) dx++;
    if (input & MOVE_LEFT) dx--;
    if (input & MOVE_DOWN) dy++;
    if (input & MOVE_UP) dy--;
    if (input & MOVE_FIRE) {
        nb = input & ~prev_input;   /* direcao recem-apertada manda */
        if (nb & MOVE_RIGHT)      { facing_dx = 1; facing_dy = 0; }
        else if (nb & MOVE_LEFT)  { facing_dx = -1; facing_dy = 0; }
        else if (nb & MOVE_DOWN)  { facing_dx = 0; facing_dy = 1; }
        else if (nb & MOVE_UP)    { facing_dx = 0; facing_dy = -1; }
        else if (dx != 0 && dy == 0) { facing_dx = dx; facing_dy = 0; }
        else if (dy != 0 && dx == 0) { facing_dx = 0; facing_dy = dy; }
        if (fire_cooldown == 0)
            fire_shot(facing_dx, facing_dy);
    } else {
        if (dx != 0)      { facing_dx = dx; facing_dy = 0; }
        else if (dy != 0) { facing_dx = 0; facing_dy = dy; }
        ship_x = clampi(ship_x + dx * 2, 9, 119);
        ship_y = clampi(ship_y + dy * 2, HUD_H + 9, 183);
    }

    if (phase == 0) {
        scroll_step();
        if (progress >= SEG_LEN) {
            segment++;
            if (segment >= 6)
                start_boss();
            else {
                setup_segment();
                sfx_start(5);
            }
            return 0;
        }
        /* zona de energia */
        if (!zone_on) {
            if (--zone_timer <= 0)
                spawn_zone();
        } else if (!zone_used) {
            int inside = (segment == 1 || segment == 4) ?
                (ship_y >= zone_y && ship_y < zone_y + 10) :
                (ship_x >= zone_x && ship_x < zone_x + 10);
            if (inside && !is_wall(ship_x, ship_y)) {
                zone_used = 1;
                shield = 240;               /* ~8 s de escudo */
                add_fuel(12);
                sfx_start(3);
            }
        }
    } else {
        /* Gond oscila e atira em leque */
        gond_y = 106 + tri(frame_no >> 1);
        gond_x = 102 + (tri((frame_no >> 2) + 32) >> 3);
        if (--gond_timer == 0 && gond_hp > 0) {
            gond_timer = 40;
            sh = find_shot(eshots, NESHOT);
            if (sh) {
                sh->on = 1;
                sh->x = gond_x - 20;
                sh->y = gond_y;
                sh->vx = -3;
                sh->vy = (signed char)approach(0, ship_y - gond_y, 4);
            }
        }
    }

    /* surgimento de inimigos */
    max_en = clampi(3 + level, 0, NEN);
    if (spawn_timer > 0)
        spawn_timer--;
    else if (enemy_count < max_en) {
        spawn_enemy();
        spawn_timer = clampi(62 - level * 5, 30, 62) + rnd(31) +
                      (phase == 1 ? 70 : 0);
    }

    /* inimigos: rolagem + voo proprio */
    enemy_count = 0;
    enemy0_x = enemy0_y = -1;
    for (e = enemies, i = NEN; i > 0; i--, e++) {
        if (!e->on)
            continue;
        if (phase == 0) {
            if (segment == 1) e->y++;
            else if (segment == 4) e->y--;
            else e->x--;
        }
        if (e->kind == 1) {                 /* cacador persegue */
            if (((frame_no + i) & 1) == 0) {
                e->x = approach(e->x, ship_x, 3);
                e->y = approach(e->y, ship_y, 3);
            }
        } else if (e->kind == 0) {          /* drone segue o tunel */
            int vert = (segment == 1 || segment == 4);
            if (phase == 0 && vert)
                e->y += segment == 1 ? 1 : -1;
            else
                e->x--;
            if (((frame_no + i) & 1) == 0) {
                if (phase == 0 && vert)
                    e->x = approach(e->x, center_at(e->y), 0);
                else
                    e->y = approach(e->y,
                        phase == 1 ? ship_y : center_at(e->x), 0);
            }
        }
        if (e->x < -12 || e->x > 140 || e->y < HUD_H - 4 || e->y > 204) {
            e->on = 0;
            continue;
        }
        enemy_count++;
        if (enemy0_x < 0) {
            enemy0_x = e->x;
            enemy0_y = e->y;
        }
        /* tiro inimigo mirado (8 direcoes) */
        if (e->timer > 0)
            e->timer--;
        else if (e->x > 4 && e->x < 124 &&
                 e->y > HUD_H + 4 && e->y < 188) {
            e->timer = clampi(95 + rnd(63) - level * 5, 50, 158);
            sh = find_shot(eshots, NESHOT);
            if (sh) {
                sh->on = 1;
                sh->x = e->x;
                sh->y = e->y;
                sh->vx = (signed char)(approach(0, ship_x - e->x, 4) * 2);
                sh->vy = (signed char)(approach(0, ship_y - e->y, 4) * 2);
                if (sh->vx == 0 && sh->vy == 0)
                    sh->vx = -2;
            }
        }
        /* contato com a nave */
        if (iabs(e->x - ship_x) < 10 && iabs(e->y - ship_y) < 9) {
            if (shield > 0) {
                e->on = 0;
                enemy_count--;
                kills++;
                add_score(enemy_pts[e->kind]);
                start_explosion(e->x, e->y);
                sfx_start(2);
            } else if (invuln == 0) {
                return 1;
            }
        }
    }

    /* tiros da nave */
    for (sh = shots, i = NSHOT; i > 0; i--, sh++) {
        if (!sh->on)
            continue;
        sh->x += sh->vx;
        sh->y += sh->vy;
        if (sh->x < 2 || sh->x > 125 || sh->y < HUD_H + 2 || sh->y > 189 ||
            is_wall(sh->x, sh->y)) {
            sh->on = 0;
            continue;
        }
        for (e = enemies, j = NEN; j > 0; j--, e++)
            if (e->on && iabs(sh->x - e->x) < 8 &&
                iabs(sh->y - e->y) < 7) {
                sh->on = 0;
                if (--e->hp <= 0) {
                    e->on = 0;
                    kills++;
                    add_score(enemy_pts[e->kind]);
                    start_explosion(e->x, e->y);
                    sfx_start(2);
                } else
                    sfx_start(7);
                break;
            }
        if (sh->on && phase == 1 && gond_hp > 0 &&
            sh->x >= gond_x - 18 && sh->x <= gond_x + 18 &&
            sh->y >= gond_y - 20 && sh->y <= gond_y + 20) {
            sh->on = 0;
            if (sh->x <= gond_x - 5 &&
                iabs(sh->y - gond_y) <= 8) {    /* nucleo: dano */
                if (--gond_hp <= 0) {
                    gond_kills++;
                    add_score(2000U + (unsigned int)fuel * 10U);
                    boss_dead_timer = 70;
                    clear_entities();
                    start_explosion(gond_x, gond_y);
                    sfx_start(6);
                } else
                    sfx_start(7);
            } else
                sfx_start(7);                   /* casco: so faisca */
        }
    }

    /* tiros inimigos */
    for (sh = eshots, i = NESHOT; i > 0; i--, sh++) {
        if (!sh->on)
            continue;
        sh->x += sh->vx;
        sh->y += sh->vy;
        if (sh->x < 1 || sh->x > 126 || sh->y < HUD_H + 1 || sh->y > 190 ||
            is_wall(sh->x, sh->y)) {
            sh->on = 0;
            continue;
        }
        if (iabs(sh->x - ship_x) < 7 && iabs(sh->y - ship_y) < 6) {
            sh->on = 0;
            if (shield == 0 && invuln == 0) {
                return 1;
            }
        }
    }


    /* parede do tunel (o escudo nao atravessa parede) */
    if (phase == 0 && invuln == 0 &&
        (is_wall(ship_x - 5, ship_y) || is_wall(ship_x + 5, ship_y) ||
         is_wall(ship_x, ship_y - 5) || is_wall(ship_x, ship_y + 5))) {
        return 1;
    }

    if (expl_on && ++expl_t > 16)
        expl_on = 0;
    return 0;
}

static void death_animation(void)
{
    int i;
    ship_hidden = 1;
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

static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;

    score = score_rem = mirror_a = kills = shots_fired = 0;
    gond_kills = gond_hp = shield = fuel_timer = boss_dead_timer = 0;
    lives = 3;
    level = 1;
    segment = phase = 0;
    fuel = 99;
    last_shot_dx = 1;
    last_shot_dy = 0;
    rng ^= ticks | 1U;
    setup_segment();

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
            died = update_step(input, step == 0 ? prev_input : input);
        }
        prev_input = input;
        if (died) {
            lives--;
            draw_hud(0);
            death_animation();
            if (lives <= 0)
                return 0;
            clear_entities();
            zone_on = 0;
            zone_timer = 200;
            shield = 0;
            if (fuel < 45)
                fuel = 45;
            invuln = 90;
            place_ship();
            if (phase == 1) {
                gond_y = 106;
            }
            draw_bg_full();
            draw_hud(1);
            prev_input = 0xFFFF;
            last_ticks = ticks;
            continue;
        }
        draw_entities();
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
    score = 0; score_rem = 0; mirror_a = 0;
    lives = 3; level = 1; fuel = 99; shield = 0;
    segment = 0; phase = 0; progress = 140; scroll_px = 140;
    set_half();
    zone_on = 1; zone_x = 104; zone_y = 0; zone_used = 1;
    clear_entities();
    draw_bg_full();
    draw_hud(1);
    facing_dx = 1; facing_dy = 0;
    /* caixas de texto sobre o interior do tunel */
    rect_fast(6, 34, 116, 84, COL_BLUE);
    rect_fast(8, 178, 112, 10, COL_BLUE);
    shadow_text(40, "VANGUARD", 2);
    draw_text_c(58, "ZONA VERDE ESCUDO", COL_GREEN, 1);
    draw_text_c(70, "QAOP MOVE M ATIRA", COL_YELLOW, 1);
    draw_text_c(80, "M+DIR MIRA 4 LADOS", COL_GREEN, 1);
    draw_text_c(96, "MARCELO COELHO SILVA", COL_YELLOW, 1);
}

/* espera o fogo (borda de subida); devolve 1 se veio do joystick */
static int wait_fire(int blink)
{
    int input, prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return input_fire_joy && !input_fire_key;
        prev = input;
        frame_wait();
        frame_no++;
        if (blink && (frame_no & 15) == 0) {
            rect_fast(8, 178, 112, 10, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(180, "M TECLADO - FOGO JOY", COL_YELLOW, 1);
        }
    }
}

static void title_screen(void)
{
    draw_title();
    control_joystick_mode = wait_fire(1);
}

static void over_row(int y, const char *label, unsigned int v)
{
    draw_text(26, y, label, COL_GREEN, 1);
    draw_num(62, y, v, y == 86 || y == 116 ? 6 : 2, COL_YELLOW);
}

static void game_over_screen(void)
{
    rect_fast(14, 52, 100, 84, COL_GREEN);
    rect_fast(16, 54, 96, 80, COL_BLUE);
    shadow_text(60, "FIM DE JOGO", 2);
    over_row(86, "PONTOS", score);
    over_row(96, "NIVEL", (unsigned int)level);
    draw_text_c(136, "FOGO VOLTA", COL_GREEN, 1);
    wait_fire(0);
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
    memset((void *)page, 0xFF, 256);   /* musica/shape desligados */
    page[0x04] = 0x01;                 /* MC_PLAY */
    page[0x05] = 0x01;                 /* MC_PLAYMX */
    page[0x06] = 0x00;                 /* MC_HEAD */
    page[0x09] = 0x0B;                 /* MC_RCRDPT = 0x010B */
    page[0x0A] = 0x01;
    memset((void *)(page + 0x0B), 0, 16);      /* MC_RECORD */
    page[0x20] = 0xC9;                 /* MC_JOB = RET */
    page[0x23] = 0;                    /* MC_SCOREA */
    page[0x24] = 0;                    /* MC_SCOREB */
    page[0x30] = 0xC9;                 /* MC_JOBM = RET */
    page[0x39] = 0;
    page[0x42] = 0;
    page[0x4B] = 0;
    page[0x5E] = 0;
    page[0x63] = 0x00;                 /* MC_DSNAM = 0x8000 */
    page[0x64] = 0x80;
    page[0x65] = 0x00;                 /* MC_DENAM = 0x8200 */
    page[0x66] = 0x82;
}

int main(void)
{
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
        if (mirror_a > mirror_b)
            mirror_b = mirror_a;
        *(volatile unsigned char *)0x0123 = mirror_a;
        *(volatile unsigned char *)0x0124 = mirror_b;
        game_over_screen();
    }
    return 0;
}

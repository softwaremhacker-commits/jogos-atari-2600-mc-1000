/*
 * MISSILE COMMAND MC-1000 - porte homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica de defesa antimissil: defender
 * 6 cidades e 3 bases na base da tela, mover a mira e disparar
 * contramisseis da base mais proxima, que explodem numa nuvem
 * que cresce e encolhe. Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos e sons sao originais,
 * feitos para o hardware do MC-1000.
 *
 * Motor reaproveitado do Freeway/HERO/River Raid MC-1000 (que
 * funcionaram no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000 (regra do Marcelo): fita principal
 *    com -subtype=gaming (TLOAD, origem 0x0100, entrada 0x0200),
 *    pagina de variaveis 0x0100-0x01FF reinicializada na partida
 *    (musica/shape desligados com 0xFF, MC_JOB/MC_JOBM = RET,
 *    placar espelhado em MC_SCOREA/MC_SCOREB) e IRQ da ROM NAO
 *    encadeada. IRQ propria de 368 Hz so contando ticks.
 *  - AY-3-8910 direto (0x20 endereco, 0x40 leitura, 0x60
 *    escrita), reg7 reescrito a cada varredura da matriz
 *    (IOA saida = seletor de linha, IOB entrada = dados, tons
 *    e ruido preservados no mesmo valor do mixer).
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o
 *    modo: fogo do joystick = modo joystick (Q = desce);
 *    M/espaco = modo teclado (Q sobe, A desce, O/P lados,
 *    M fogo). Sem isso Q geraria sobe+desce e cancelaria.
 *  - Desenho incremental: rastros dos misseis sao permanentes
 *    ate o fim da onda, explosoes crescem/encolhem por anel,
 *    mira com save-under. Nada de apagar a tela por quadro.
 *  - Temporizacao compensada por dt (passos de ~1/30 s).
 *
 * VIDEO: RG6/HGR do MC6847 - 256x192, 2 cores, 1 bit por pixel,
 * VRAM direta em 0x8000 (32 bytes por linha, 6 KB). Porta
 * 0x80 = 0x9E: bit7 A/G=1 (grafico), bit6 A/S=0, bit5 INT/EXT=0,
 * bits4-2 GM2/GM1/GM0=111 (RG6), bit1 CSS=1 (branco sobre
 * preto; CSS=0 seria verde sobre verde-escuro), bit0=0 (acesso
 * da CPU a VRAM, como no Freeway v2 testado). Conferido contra
 * o EMU1000 local (src/machine.c, tabela de modos: GM=7 ->
 * {256,192,1,32} "RG6 = HGR/HGR2", CSS=1 -> branco/preto).
 * RG6 foi escolhido porque trajetorias finas, o rastro dos
 * misseis e a precisao da mira pedem resolucao horizontal, e a
 * cena e essencialmente linhas sobre fundo escuro. Custo: so
 * 2 cores (branco/preto), sem as 4 cores do CG6 dos anteriores.
 *
 * Controles: direcoes movem a mira; fogo dispara um
 * contramissil da base viva com municao mais proxima da mira.
 * Credito: Marcelo Coelho Silva.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

#define SCR_W   256
#define SCR_H   192
#define GROUND_Y 173            /* linha do solo */
#define SKY_TOP  12             /* abaixo do HUD */
#define MAX_ENEMY   12
#define MAX_COUNTER 4
#define MAX_EXPL    6
#define AMMO_PER_BASE 10

static void plot(int x, int y, unsigned char c);

/* plot em assembly no formato RG6 (1 bit/pixel, 32 bytes/linha) */
#asm
_plot:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor (0/1)
    ld (plot_c),a
    ld l,(ix+6)         ; y
    ld h,(ix+7)
    ld (plot_y),hl
    ld l,(ix+8)         ; x
    ld h,(ix+9)
    ld (plot_x),hl
    pop ix
    ld a,h
    or a
    ret nz              ; x fora de 0..255 (inclui negativos)
    ld hl,(plot_y)
    ld a,h
    or a
    ret nz
    ld a,l
    cp 192
    ret nc
    ; p = $8000 + y*32 + x/8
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
    srl a
    ld e,a
    ld d,0
    add hl,de
    ; mascara = $80 >> (x&7)
    ld a,(plot_x)
    and 7
    ld b,a
    ld a,$80
    inc b
plot_sh:
    dec b
    jr z,plot_msk
    srl a
    jr plot_sh
plot_msk:
    ld b,a
    ld a,(plot_c)
    or a
    jr z,plot_off
    ld a,b
    or (hl)
    ld (hl),a
    ret
plot_off:
    ld a,b
    cpl
    and (hl)
    ld (hl),a
    ret
plot_x: dw 0
plot_y: dw 0
plot_c: db 0
#endasm

static int iabs(int v) { return v < 0 ? -v : v; }

/* linha horizontal em assembly (1 bit/pixel, com recorte) */
static void hline(int x, int y, int w, unsigned char c);
#asm
_hline:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    or a
    ld a,0
    jr z,hl_fill
    ld a,$FF
hl_fill:
    ld (hl_pat),a
    ld l,(ix+6)         ; w
    ld h,(ix+7)
    ld (hl_w),hl
    ld a,(ix+8)         ; y
    ld (hl_y),a
    ld a,(ix+9)
    or a
    jp nz,hl_ret        ; y fora de 0..255
    ld a,(hl_y)
    cp 192
    jp nc,hl_ret
    ld l,(ix+10)        ; x
    ld h,(ix+11)
    ld (hl_x),hl
    pop ix
    ; recorte a esquerda
    ld hl,(hl_x)
    bit 7,h
    jr z,hl_xok
    ld de,(hl_w)
    add hl,de
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ld (hl_w),hl
    ld hl,0
    ld (hl_x),hl
hl_xok:
    ld a,(hl_x+1)
    or a
    ret nz              ; x >= 256
    ld hl,(hl_w)
    bit 7,h
    ret nz              ; w negativo
    ld a,h
    or l
    ret z               ; w = 0
    ; recorte a direita: x+w <= 256
    ld de,(hl_x)
    add hl,de
    ld a,h
    or a
    jr z,hl_wok
    ld a,0              ; 256-x (x>0 aqui se estourou)
    ld hl,(hl_x)
    ld a,l
    neg
    ld l,a
    ld h,0
    ld (hl_w),hl
hl_wok:
    ; x2 = x+w-1, b1 = x/8, b2 = x2/8, n = b2-b1
    ld hl,(hl_x)
    ld de,(hl_w)
    add hl,de
    dec hl
    ld a,l
    srl a
    srl a
    srl a
    ld (hl_b2),a
    ld a,(hl_x)
    srl a
    srl a
    srl a
    ld (hl_b1),a
    ld b,a
    ld a,(hl_b2)
    sub b
    ld (hl_n),a
    ; mascaras das bordas
    ld a,(hl_x)
    and 7
    ld e,a
    ld d,0
    ld hl,hl_m1tab
    add hl,de
    ld a,(hl)
    ld (hl_m1),a
    ld hl,(hl_x)
    ld de,(hl_w)
    add hl,de
    dec hl
    ld a,l
    and 7
    ld e,a
    ld d,0
    ld hl,hl_m2tab
    add hl,de
    ld a,(hl)
    ld (hl_m2),a
    ; p = $8000 + y*32 + b1
    ld a,(hl_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(hl_b1)
    ld e,a
    ld d,0
    add hl,de
    ld a,(hl_n)
    or a
    jr z,hl_single
    ; primeiro byte
    ld a,(hl_m1)
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(hl_pat)
    and b
    or c
    ld (hl),a
    inc hl
    ld a,(hl_n)
    dec a
    jr z,hl_last
    ld b,a
    ld a,(hl_pat)
hl_mid:
    ld (hl),a
    inc hl
    djnz hl_mid
hl_last:
    ld a,(hl_m2)
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(hl_pat)
    and b
    or c
    ld (hl),a
    ret
hl_single:
    ld a,(hl_m1)
    ld b,a
    ld a,(hl_m2)
    and b
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(hl_pat)
    and b
    or c
    ld (hl),a
    ret
hl_ret:
    pop ix
    ret
hl_m1tab: db $FF,$7F,$3F,$1F,$0F,$07,$03,$01
hl_m2tab: db $80,$C0,$E0,$F0,$F8,$FC,$FE,$FF
hl_x: dw 0
hl_w: dw 0
hl_y: db 0
hl_pat: db 0
hl_b1: db 0
hl_b2: db 0
hl_n: db 0
hl_m1: db 0
hl_m2: db 0
#endasm

/* retangulo cheio em assembly (1 bit/pixel, com recorte),
 * no espirito do rect_fast do Freeway/HERO */
static void rect_fill(int x, int y, int w, int h, unsigned char c);
#asm
_rect_fill:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    or a
    ld a,0
    jr z,rf_fill
    ld a,$FF
rf_fill:
    ld (rf_pat),a
    ld a,(ix+6)         ; h
    ld (rf_h),a
    ld a,(ix+7)
    or a
    jp nz,rf_ret
    ld a,(rf_h)
    or a
    jp z,rf_ret
    ld l,(ix+8)         ; w
    ld h,(ix+9)
    ld (rf_w),hl
    ld a,(ix+10)        ; y
    ld (rf_y),a
    ld a,(ix+11)
    or a
    jp nz,rf_ret
    ld a,(rf_y)
    cp 192
    jp nc,rf_ret
    ld l,(ix+12)        ; x
    ld h,(ix+13)
    ld (rf_x),hl
    pop ix
    ; recorte vertical: y+h <= 192
    ld a,(rf_y)
    ld b,a
    ld a,(rf_h)
    add a,b
    jr nc,rf_hok
    ld a,192
    sub b
    ld (rf_h),a
rf_hok:
    ld a,b
    ld c,a
    ld a,(rf_h)
    add a,c
    cp 193
    jr c,rf_hok2
    ld a,192
    sub c
    ld (rf_h),a
rf_hok2:
    ; recorte a esquerda
    ld hl,(rf_x)
    bit 7,h
    jr z,rf_xok
    ld de,(rf_w)
    add hl,de
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ld (rf_w),hl
    ld hl,0
    ld (rf_x),hl
rf_xok:
    ld a,(rf_x+1)
    or a
    ret nz
    ld hl,(rf_w)
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ld de,(rf_x)
    add hl,de
    ld a,h
    or a
    jr z,rf_wok
    ld hl,(rf_x)
    ld a,l
    neg
    ld l,a
    ld h,0
    ld (rf_w),hl
rf_wok:
    ld hl,(rf_x)
    ld de,(rf_w)
    add hl,de
    dec hl
    ld a,l
    srl a
    srl a
    srl a
    ld (rf_b2),a
    ld a,(rf_x)
    srl a
    srl a
    srl a
    ld (rf_b1),a
    ld b,a
    ld a,(rf_b2)
    sub b
    ld (rf_n),a
    ld a,(rf_x)
    and 7
    ld e,a
    ld d,0
    ld hl,rf_m1tab
    add hl,de
    ld a,(hl)
    ld (rf_m1),a
    ld hl,(rf_x)
    ld de,(rf_w)
    add hl,de
    dec hl
    ld a,l
    and 7
    ld e,a
    ld d,0
    ld hl,rf_m2tab
    add hl,de
    ld a,(hl)
    ld (rf_m2),a
    ; p = $8000 + y*32 + b1
    ld a,(rf_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(rf_b1)
    ld e,a
    ld d,0
    add hl,de
    ld (rf_p),hl
    ld a,(rf_h)
    ld (rf_rows),a
rf_row:
    ld hl,(rf_p)
    ld a,(rf_n)
    or a
    jr z,rf_single
    ld a,(rf_m1)
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(rf_pat)
    and b
    or c
    ld (hl),a
    inc hl
    ld a,(rf_n)
    dec a
    jr z,rf_last
    ld b,a
    ld a,(rf_pat)
rf_mid:
    ld (hl),a
    inc hl
    djnz rf_mid
rf_last:
    ld a,(rf_m2)
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(rf_pat)
    and b
    or c
    ld (hl),a
    jr rf_next
rf_single:
    ld a,(rf_m1)
    ld b,a
    ld a,(rf_m2)
    and b
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(rf_pat)
    and b
    or c
    ld (hl),a
rf_next:
    ld hl,(rf_p)
    ld de,32
    add hl,de
    ld (rf_p),hl
    ld a,(rf_rows)
    dec a
    ld (rf_rows),a
    jr nz,rf_row
    ret
rf_ret:
    pop ix
    ret
rf_m1tab: db $FF,$7F,$3F,$1F,$0F,$07,$03,$01
rf_m2tab: db $80,$C0,$E0,$F0,$F8,$FC,$FE,$FF
rf_x: dw 0
rf_w: dw 0
rf_p: dw 0
rf_y: db 0
rf_h: db 0
rf_pat: db 0
rf_b1: db 0
rf_b2: db 0
rf_n: db 0
rf_m1: db 0
rf_m2: db 0
rf_rows: db 0
#endasm

static void clear_screen(void)
{
    memset((void *)0x8000, 0, 6144);
}

/* linha de Bresenham (rastros e trajetorias) */
static void draw_line(int x0, int y0, int x1, int y1, unsigned char c)
{
    int dx = iabs(x1 - x0), dy = -iabs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    for (;;) {
        plot(x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

/* disco cheio (explosao): meia-largura por linha de tabela,
 * uma hline em assembly por linha */
static const unsigned char disc_hw[15][15] = {
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {1,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {2,1,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {3,2,2,0,0,0,0,0,0,0,0,0,0,0,0},
    {4,3,3,2,0,0,0,0,0,0,0,0,0,0,0},
    {5,4,4,4,3,0,0,0,0,0,0,0,0,0,0},
    {6,5,5,5,4,3,0,0,0,0,0,0,0,0,0},
    {7,6,6,6,5,4,3,0,0,0,0,0,0,0,0},
    {8,7,7,7,6,6,5,3,0,0,0,0,0,0,0},
    {9,8,8,8,8,7,6,5,4,0,0,0,0,0,0},
    {10,9,9,9,9,8,8,7,6,4,0,0,0,0,0},
    {11,10,10,10,10,9,9,8,7,6,4,0,0,0,0},
    {12,11,11,11,11,10,10,9,8,7,6,4,0,0,0},
    {13,12,12,12,12,12,11,10,10,9,8,6,5,0,0},
    {14,13,13,13,13,13,12,12,11,10,9,8,7,5,0},
};
static void draw_disc(int cx, int cy, int r, unsigned char c)
{
    int dy, dx;
    if (r <= 0) {
        plot(cx, cy, c);
        return;
    }
    if (r > 14) r = 14;
    for (dy = -r; dy <= r; dy++) {
        dx = disc_hw[r][dy < 0 ? -dy : dy];
        hline(cx - dx, cy + dy, 2 * dx + 1, c);
    }
}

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
    {'J', {1,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,5,5,5}}, {'N', {5,6,7,3,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'W', {5,5,7,7,5}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}},
    {'+', {0,2,7,2,0}}, {'-', {0,0,7,0,0}}, {'.', {0,0,0,0,2}},
    {'!', {2,2,2,0,2}}, {':', {0,2,0,2,0}}, {'/', {1,1,2,4,4}},
    {0, {0,0,0,0,0}}
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    int r, col, start;
    const struct glyph *g;
    for (; *s; s++) {
        g = font;
        while (g->ch && g->ch != *s) g++;
        for (r = 0; r < 5; r++) {
            if (scale == 1) {
                for (col = 0; col < 3; col++)
                    if (g->rows[r] & (4 >> col))
                        plot(x + col, y + r, c);
            } else {
                col = 0;
                while (col < 3) {
                    if (g->rows[r] & (4 >> col)) {
                        start = col;
                        while (col < 3 && (g->rows[r] & (4 >> col)))
                            col++;
                        rect_fill(x + start * scale, y + r * scale,
                                  (col - start) * scale, scale, c);
                    } else {
                        col++;
                    }
                }
            }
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
    draw_text((SCR_W - text_w(s, scale)) / 2, y, s, c, scale);
}

static void draw_num(int x, int y, long value, int digits,
                     unsigned char c)
{
    char buf[8];
    int i;
    if (value < 0) value = 0;
    if (value <= 65535L) {
        unsigned int v = (unsigned int)value;
        for (i = digits - 1; i >= 0; i--) {
            buf[i] = (char)('0' + v % 10);
            v /= 10;
        }
    } else {
        for (i = digits - 1; i >= 0; i--) {
            buf[i] = (char)('0' + (int)(value % 10));
            value /= 10;
        }
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

struct txt { unsigned char y, c, scale; const char *s; };
static void draw_texts_c(const struct txt *t, int n)
{
    for (; n > 0; n--, t++)
        draw_text_c(t->y, t->s, t->c, t->scale);
}

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Ruido no canal C: explosoes. Mixer 0x5C:
 * IOA saida (bit6=1), IOB entrada (bit7=0), tons A/B ligados,
 * tom C desligado, ruido so no C. A varredura da matriz
 * reescreve este mesmo valor no reg7, entao som e entrada nao
 * brigam. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 lancamento 2 explosao 3 perda
                           4 bonus 5 clique vazio 6 cidade extra */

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
    sfx_frames = (kind == 1) ? 10 : (kind == 2) ? 18 :
                 (kind == 3) ? 36 : (kind == 4) ? 8 :
                 (kind == 6) ? 48 : 5;
}

static void sfx_tick(int dt, int exploding)
{
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else if (sfx_kind == 1) {
            ay_tone(0, 300 - sfx_frames * 24, 10);  /* sobe */
        } else if (sfx_kind == 2) {
            ay_tone(0, 500 - sfx_frames * 10, 8);
        } else if (sfx_kind == 3) {
            ay_tone(0, 160 + (36 - sfx_frames) * 14, 12);
        } else if (sfx_kind == 4) {
            ay_tone(0, 95, 9);
        } else if (sfx_kind == 6) {
            static const int notes[6] = { 255, 191, 152, 127, 95, 76 };
            ay_tone(0, notes[(48 - sfx_frames) / 8], 11);
        } else {
            ay_tone(0, 700, 7);                     /* clique */
        }
    }
    /* ruido enquanto houver nuvem de explosao ativa */
    if (exploding)
        ay_noise(8, 12);
    else
        ay_noise(8, 0);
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

/* ---------------- estado do jogo ----------------
 * Posicoes dos misseis em ponto fixo de 4 bits (1/16 de pixel
 * por passo de ~1/30 s); velocidades idem. */

struct enemy {
    char active, can_mirv, mirv_done;
    int x, y, vx, vy;           /* ponto fixo 1/16 */
    int px, py;                 /* ultimo pixel do rastro */
};
struct counter {
    char active;
    int x, y, vx, vy, steps;
    int sx, sy, tx, ty;         /* origem e alvo (pixels) */
    int px, py;
};
struct expl {
    char active, has_trail;
    int x, y, r, t;
    int sx, sy;                 /* origem do rastro a apagar */
};

static struct enemy enemies[MAX_ENEMY];
static struct counter counters[MAX_COUNTER];
static struct expl expls[MAX_EXPL];

static const int city_x[6] = { 52, 76, 100, 156, 180, 204 };
static const int base_x[3] = { 20, 128, 236 };

int cross_x, cross_y;
long score, hi_score;
int wave, city_mask, shots_fired, kills, enemies_alive;
int ammo[3];
int dbg_enemy_x, dbg_enemy_y;   /* 1o inimigo ativo (smoke) */
static int base_alive[3];
static int multiplier, spawned, wave_total, spawn_timer;
static int fire_cool, plane_done, hud_dirty, frame_no;
static long next_extra;
static unsigned int rng_state;

struct plane { char active, dir; int x, y, px; };
static struct plane plane;

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)((score / 10) & 0xFF);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)((hi_score / 10) & 0xFF);
}

static void add_score(long points)
{
    score += points;
    hud_dirty = 1;
    mirror_score();
    if (score >= next_extra) {
        int i;
        next_extra += 10000L;
        for (i = 0; i < 6; i++) {
            if (!(city_mask & (1 << i))) {
                city_mask |= (1 << i);  /* cidade extra restaura */
                sfx_start(6);
                break;
            }
        }
    }
}

/* ---------------- cenario: solo, cidades, bases ---------------- */

static void draw_city(int i, unsigned char c)
{
    int x = city_x[i];
    rect_fill(x - 7, 166, 14, 7, c);        /* quarteirao */
    rect_fill(x - 7, 162, 3, 4, c);         /* torres */
    rect_fill(x - 1, 160, 3, 6, c);
    rect_fill(x + 4, 163, 3, 3, c);
    if (c) {                                /* janelas */
        plot(x - 5, 168, 0); plot(x - 2, 170, 0);
        plot(x + 1, 168, 0); plot(x + 4, 170, 0);
        plot(x, 162, 0);
    }
}

static void draw_rubble(int x)
{
    int i;
    for (i = 0; i < 8; i++)
        plot(x - 7 + i * 2, GROUND_Y - 1 - (i & 1), 1);
}

static void draw_base(int i)
{
    int x = base_x[i], r;
    if (!base_alive[i]) {
        draw_rubble(x);
        return;
    }
    for (r = 0; r < 9; r++)                 /* monte */
        hline(x - 2 - r, 165 + r, 5 + 2 * r, 1);
    rect_fill(x - 1, 160, 3, 5, 1);         /* lancador */
    plot(x, 159, 1);
    plot(x - 4, 170, 0);                    /* detalhe */
    plot(x + 4, 170, 0);
}

static void draw_ammo_pips(int i)
{
    int x = base_x[i], n;
    rect_fill(x - 10, 177, 21, 12, 0);
    for (n = 0; n < ammo[i]; n++)
        rect_fill(x - 10 + (n % 5) * 4, 178 + (n / 5) * 6, 2, 3, 1);
}

static void draw_ground(void)
{
    int i;
    hline(0, GROUND_Y, SCR_W, 1);
    for (i = 0; i < SCR_W; i += 8)          /* hachura do solo */
        plot(i + ((i >> 3) & 1) * 3, GROUND_Y + 3, 1);
    for (i = 0; i < 6; i++) {
        if (city_mask & (1 << i))
            draw_city(i, 1);
        else
            draw_rubble(city_x[i]);
    }
    for (i = 0; i < 3; i++) {
        draw_base(i);
        draw_ammo_pips(i);
    }
}

static void draw_hud(void)
{
    rect_fill(0, 0, SCR_W, 10, 0);
    draw_text(2, 2, "PONTOS", 1, 1);
    draw_num(28, 2, score, 6, 1);
    draw_text(96, 2, "ONDA", 1, 1);
    draw_num(114, 2, wave, 2, 1);
    draw_text(126, 2, "X", 1, 1);
    draw_num(130, 2, multiplier, 1, 1);
    draw_text(168, 2, "RECORDE", 1, 1);
    draw_num(198, 2, hi_score, 6, 1);
    hline(0, 10, SCR_W, 1);
    hud_dirty = 0;
}

/* ---------------- mira com save-under ----------------
 * Cruz com vao no centro; guarda os pixels sob os bracos e
 * restaura ao mover (o rastro por baixo nao e danificado). */
static const signed char cross_off[16][2] = {
    {-5,0},{-4,0},{-3,0},{-2,0},{2,0},{3,0},{4,0},{5,0},
    {0,-5},{0,-4},{0,-3},{0,-2},{0,2},{0,3},{0,4},{0,5}
};
static unsigned char cross_saved[16];
static int cross_drawn, cross_dx, cross_dy;

static unsigned char get_pixel(int x, int y)
{
    unsigned char b = ((unsigned char *)0x8000)[y * 32 + (x >> 3)];
    return (unsigned char)((b >> (7 - (x & 7))) & 1);
}

static void cross_erase(void)
{
    int i;
    if (!cross_drawn)
        return;
    for (i = 0; i < 16; i++)
        plot(cross_dx + cross_off[i][0], cross_dy + cross_off[i][1],
             cross_saved[i]);
    cross_drawn = 0;
}

static void cross_draw(void)
{
    int i;
    cross_dx = cross_x;
    cross_dy = cross_y;
    for (i = 0; i < 16; i++) {
        int x = cross_dx + cross_off[i][0];
        int y = cross_dy + cross_off[i][1];
        cross_saved[i] = get_pixel(x, y);
        plot(x, y, 1);
    }
    cross_drawn = 1;
}

/* ---------------- explosoes ---------------- */

static int expl_radius(int t)
{
    if (t < 26) return t / 2 + 1;           /* cresce ate 14 */
    if (t < 34) return 14;                  /* segura */
    return 14 - (t - 34) / 2;               /* encolhe */
}

static void start_explosion(int x, int y, int has_trail,
                            int sx, int sy)
{
    int i;
    for (i = 0; i < MAX_EXPL; i++) {
        if (!expls[i].active) {
            expls[i].active = 1;
            expls[i].x = x;
            expls[i].y = y;
            expls[i].t = 0;
            expls[i].r = 1;
            expls[i].has_trail = (char)has_trail;
            expls[i].sx = sx;
            expls[i].sy = sy;
            draw_disc(x, y, 1, 1);
            sfx_start(2);
            return;
        }
    }
}

static int any_explosion(void)
{
    int i;
    for (i = 0; i < MAX_EXPL; i++)
        if (expls[i].active)
            return 1;
    return 0;
}

/* avanca 1 passo; redesenha so quando o raio muda (anel) */
static void update_explosions(void)
{
    int i, nr;
    for (i = 0; i < MAX_EXPL; i++) {
        struct expl *e = &expls[i];
        if (!e->active)
            continue;
        e->t++;
        if (e->t >= 62) {
            draw_disc(e->x, e->y, e->r, 0);
            if (e->has_trail)       /* rastro do contramissil some */
                draw_line(e->sx, e->sy, e->x, e->y, 0);
            e->active = 0;
            continue;
        }
        nr = expl_radius(e->t);
        if (nr != e->r) {
            if (nr > e->r) {
                draw_disc(e->x, e->y, nr, 1);
            } else {
                draw_disc(e->x, e->y, e->r, 0);
                draw_disc(e->x, e->y, nr, 1);
            }
            e->r = nr;
        }
    }
}

static int inside_explosion(int x, int y)
{
    int i, dx, dy;
    for (i = 0; i < MAX_EXPL; i++) {
        if (!expls[i].active)
            continue;
        dx = x - expls[i].x;
        dy = y - expls[i].y;
        if (dx * dx + dy * dy <= expls[i].r * expls[i].r)
            return 1;
    }
    return 0;
}

/* ---------------- aviao bonus ---------------- */

static const char *plane_spr[4] = {
    ".....##.......",
    "...#######....",
    ".############.",
    "..#...##...#.."
};

static void draw_plane(unsigned char c)
{
    int r, col;
    for (r = 0; r < 4; r++)
        for (col = 0; col < 14; col++)
            if (plane_spr[r][col] == '#')
                plot(plane.x + (plane.dir > 0 ? col : 13 - col),
                     plane.y + r, c);
}

static void update_plane(void)
{
    if (!plane.active) {
        if (!plane_done && spawned > wave_total / 2 &&
            enemies_alive > 0 && (rnd() & 0x3F) == 0) {
            plane.active = 1;
            plane_done = 1;
            plane.dir = (rnd() & 1) ? 1 : -1;
            plane.x = plane.dir > 0 ? -14 : SCR_W;
            plane.y = 24 + (rnd() & 15);
            draw_plane(1);
        }
        return;
    }
    draw_plane(0);
    plane.x += plane.dir;
    if (plane.x < -16 || plane.x > SCR_W) {
        plane.active = 0;
        return;
    }
    if (inside_explosion(plane.x + 7, plane.y + 2)) {
        plane.active = 0;
        add_score(100L * multiplier);
        start_explosion(plane.x + 7, plane.y + 2, 0, 0, 0);
        return;
    }
    draw_plane(1);
}

/* ---------------- misseis inimigos ---------------- */

static void spawn_enemy(int from_x, int from_y)
{
    int i, tx, vy;
    for (i = 0; i < MAX_ENEMY; i++) {
        struct enemy *e = &enemies[i];
        if (e->active)
            continue;
        tx = 8 + (int)(rnd() % 240);
        vy = 4 + wave;                      /* 1/16 px/passo */
        if (vy > 15) vy = 15;
        vy += (int)(rnd() & 1);
        e->active = 1;
        e->x = from_x << 4;
        e->y = from_y << 4;
        e->vy = vy;
        e->vx = (tx - from_x) * vy / (GROUND_Y - from_y);
        e->px = from_x;
        e->py = from_y;
        e->can_mirv = (wave >= 3 && (rnd() % 100) < 30);
        e->mirv_done = 0;
        plot(from_x, from_y, 1);
        enemies_alive++;
        return;
    }
}

static void ground_hit(int tx)
{
    int i;
    start_explosion(tx, GROUND_Y - 4, 0, 0, 0);
    for (i = 0; i < 3; i++) {
        if (base_alive[i] && iabs(tx - base_x[i]) <= 11) {
            base_alive[i] = 0;
            ammo[i] = 0;
            rect_fill(base_x[i] - 11, 158, 23, 15, 0);
            draw_rubble(base_x[i]);
            draw_ammo_pips(i);
            sfx_start(3);
            return;
        }
    }
    for (i = 0; i < 6; i++) {
        if ((city_mask & (1 << i)) && iabs(tx - city_x[i]) <= 8) {
            city_mask &= ~(1 << i);
            rect_fill(city_x[i] - 8, 158, 17, 15, 0);
            draw_rubble(city_x[i]);
            sfx_start(3);
            return;
        }
    }
    hline(0, GROUND_Y, SCR_W, 1);           /* recompoe a linha */
}

static void update_enemies(void)
{
    int i, nx, ny;
    for (i = 0; i < MAX_ENEMY; i++) {
        struct enemy *e = &enemies[i];
        if (!e->active)
            continue;
        e->x += e->vx;
        e->y += e->vy;
        nx = e->x >> 4;
        ny = e->y >> 4;
        if (nx != e->px || ny != e->py) {
            draw_line(e->px, e->py, nx, ny, 1);    /* rastro */
            e->px = nx;
            e->py = ny;
        }
        if (inside_explosion(nx, ny)) {
            e->active = 0;
            enemies_alive--;
            kills++;
            add_score(25L * multiplier);
            start_explosion(nx, ny, 0, 0, 0);       /* cadeia */
            continue;
        }
        if (e->can_mirv && !e->mirv_done && ny > 64 &&
            ny < 112 && (rnd() & 0x1F) == 0) {
            e->mirv_done = 1;                       /* MIRV */
            spawn_enemy(nx, ny);
            spawn_enemy(nx, ny);
        }
        if (ny >= GROUND_Y - 1) {
            e->active = 0;
            enemies_alive--;
            ground_hit(nx);
        }
    }
}

/* ---------------- contramisseis ---------------- */

static void fire_counter(void)
{
    int i, best = -1, best_d = 9999, d, dx, dy, steps;
    struct counter *c = 0;
    if (fire_cool > 0)
        return;
    for (i = 0; i < MAX_COUNTER; i++)
        if (!counters[i].active) {
            c = &counters[i];
            break;
        }
    if (!c)
        return;
    for (i = 0; i < 3; i++) {               /* base mais proxima */
        if (!base_alive[i] || ammo[i] <= 0)
            continue;
        d = iabs(cross_x - base_x[i]);
        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    if (best < 0) {
        sfx_start(5);                       /* sem municao/base */
        fire_cool = 8;
        return;
    }
    ammo[best]--;
    draw_ammo_pips(best);
    shots_fired++;
    fire_cool = 6;
    c->active = 1;
    c->sx = base_x[best];
    c->sy = 158;
    c->tx = cross_x;
    c->ty = cross_y;
    c->x = c->sx << 4;
    c->y = c->sy << 4;
    c->px = c->sx;
    c->py = c->sy;
    dx = c->tx - c->sx;
    dy = c->ty - c->sy;
    steps = iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy);
    steps = steps / 3;                      /* ~3 px/passo */
    if (steps < 4) steps = 4;
    c->steps = steps;
    c->vx = (dx << 4) / steps;
    c->vy = (dy << 4) / steps;
    sfx_start(1);
}

static void update_counters(void)
{
    int i, nx, ny;
    for (i = 0; i < MAX_COUNTER; i++) {
        struct counter *c = &counters[i];
        if (!c->active)
            continue;
        c->x += c->vx;
        c->y += c->vy;
        nx = c->x >> 4;
        ny = c->y >> 4;
        draw_line(c->px, c->py, nx, ny, 1);
        c->px = nx;
        c->py = ny;
        if (--c->steps <= 0) {
            c->active = 0;
            draw_line(c->px, c->py, c->tx, c->ty, 1);
            start_explosion(c->tx, c->ty, 1, c->sx, c->sy);
        }
    }
}

/* ---------------- onda ---------------- */

static void setup_wave(void)
{
    int i;
    memset(enemies, 0, sizeof(enemies));
    memset(counters, 0, sizeof(counters));
    memset(expls, 0, sizeof(expls));
    plane.active = 0;
    plane_done = 0;
    enemies_alive = 0;
    spawned = 0;
    wave_total = 10 + wave * 2;
    if (wave_total > 30) wave_total = 30;
    spawn_timer = 40;
    fire_cool = 0;
    multiplier = 1 + (wave - 1) / 2;
    if (multiplier > 6) multiplier = 6;
    for (i = 0; i < 3; i++) {
        base_alive[i] = 1;                  /* bases reconstruidas */
        ammo[i] = AMMO_PER_BASE;
    }
    cross_x = 128;
    cross_y = 84;
    cross_drawn = 0;
    clear_screen();
    draw_hud();
    draw_ground();
    cross_draw();
}

static int cities_alive(void)
{
    int i, n = 0;
    for (i = 0; i < 6; i++)
        if (city_mask & (1 << i))
            n++;
    return n;
}

/* bonus de fim de onda: 100/cidade, 5/missil, x multiplicador */
static void bonus_tally(void)
{
    int cities = cities_alive(), missiles = 0, i, prev = 0xFFFF;
    for (i = 0; i < 3; i++)
        missiles += ammo[i];
    rect_fill(58, 62, 140, 56, 0);
    rect_fill(58, 62, 140, 1, 1);
    rect_fill(58, 117, 140, 1, 1);
    rect_fill(58, 62, 1, 56, 1);
    rect_fill(197, 62, 1, 56, 1);
    draw_text_c(68, "BONUS", 1, 2);
    draw_text(74, 86, "CIDADES", 1, 1);
    draw_num(108, 86, cities, 1, 1);
    draw_text(74, 96, "MISSEIS", 1, 1);
    draw_num(108, 96, missiles, 2, 1);
    for (i = 0; i < cities + missiles; i++) {
        int input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            break;                          /* fogo pula a contagem */
        prev = input;
        if (i < cities)
            add_score(100L * multiplier);
        else
            add_score(5L * multiplier);
        draw_num(140, 86, score, 6, 1);
        sfx_start(4);
        sfx_tick(1, 0);
        frame_wait();
        frame_wait();
        frame_wait();
    }
    /* se pulou, credita o resto */
    while (i < cities + missiles) {
        add_score(i < cities ? 100L * multiplier : 5L * multiplier);
        i++;
    }
    draw_num(140, 86, score, 6, 1);
    for (i = 0; i < 30; i++) {
        frame_wait();
        sfx_tick(1, 0);
    }
}

/* joga uma onda; retorna 0 se todas as cidades cairam */
static int play_wave(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    setup_wave();
    for (;;) {
        int input, dt, step;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        cross_erase();
        if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE))
            fire_counter();
        prev_input = input;
        if (fire_cool > 0) fire_cool -= dt;
        for (step = 0; step < dt; step++) {
            if (input & MOVE_LEFT)  cross_x -= 3;
            if (input & MOVE_RIGHT) cross_x += 3;
            if (input & MOVE_UP)    cross_y -= 3;
            if (input & MOVE_DOWN)  cross_y += 3;
            if (cross_x < 6) cross_x = 6;
            if (cross_x > 249) cross_x = 249;
            if (cross_y < 18) cross_y = 18;
            if (cross_y > 166) cross_y = 166;
            if (spawned < wave_total) {
                int cap = 4 + wave;
                if (cap > 10) cap = 10;
                if (--spawn_timer <= 0 && enemies_alive < cap) {
                    spawn_enemy(8 + (int)(rnd() % 240), SKY_TOP);
                    spawned++;
                    spawn_timer = 55 - wave * 4;
                    if (spawn_timer < 18) spawn_timer = 18;
                }
            }
            update_counters();
            update_explosions();
            update_enemies();
            update_plane();
        }
        cross_draw();
        dbg_enemy_x = -1;
        dbg_enemy_y = -1;
        {
            int i;
            for (i = 0; i < MAX_ENEMY; i++)
                if (enemies[i].active) {
                    dbg_enemy_x = enemies[i].px;
                    dbg_enemy_y = enemies[i].py;
                    break;
                }
        }
        if (hud_dirty) {
            rect_fill(28, 2, 24, 5, 0);
            draw_num(28, 2, score, 6, 1);
            hud_dirty = 0;
        }
        sfx_tick(dt, any_explosion());
        if (city_mask == 0)
            return 0;
        if (spawned >= wave_total && enemies_alive == 0 &&
            !any_explosion()) {
            cross_erase();
            bonus_tally();
            return 1;
        }
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo ---------------- */

static void draw_title(void)
{
    int i;
    city_mask = 0x3F;
    for (i = 0; i < 3; i++) {
        base_alive[i] = 1;
        ammo[i] = AMMO_PER_BASE;
    }
    clear_screen();
    for (i = 0; i < 60; i++)                /* estrelas */
        plot((i * 47 + 13) & 255, 8 + (i * 29) % 90, 1);
    draw_text_c(10, "MISSILE", 1, 5);
    draw_text_c(40, "COMMAND", 1, 5);
    draw_text_c(72, "MC-1000", 1, 2);
    /* cena: misseis descendo, nuvem de explosao e a mira */
    draw_line(30, 110, 46, 140, 1);
    draw_line(96, 108, 112, 134, 1);
    draw_line(214, 110, 196, 138, 1);
    draw_line(164, 110, 176, 132, 1);
    draw_disc(128, 128, 9, 1);
    draw_line(128, 158, 128, 137, 1);
    cross_x = 182;
    cross_y = 122;
    cross_drawn = 0;
    draw_ground();
    cross_draw();
    {
        static const struct txt lines[] = {
            {104, 1, 1, "DEFENDA AS 6 CIDADES"},
            {144, 1, 1, "DIRECOES MOVEM A MIRA"},
            {152, 1, 1, "FOGO DISPARA DA BASE PERTO"}
        };
        draw_texts_c(lines, 3);
    }
    if (hi_score > 0) {
        draw_text(96, 182, "RECORDE", 1, 1);
        draw_num(126, 182, hi_score, 6, 1);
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
            rng_state ^= (unsigned int)ticks;
            sound_off();
            return;
        }
        prev = input;
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {         /* prompt piscando */
            rect_fill(28, 90, 200, 7, 0);
            if ((frame_no >> 4) & 1)
                draw_text_c(90, "M TECLADO - FOGO JOYSTICK", 1, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF, i;
    /* explosao final sobre as cidades caidas */
    for (i = 0; i < 6; i++)
        draw_disc(city_x[i], GROUND_Y - 6, 10, 1);
    sfx_start(3);
    for (i = 0; i < 45; i++) {
        frame_wait();
        sfx_tick(1, 1);
    }
    sound_off();
    rect_fill(48, 52, 160, 76, 0);
    rect_fill(48, 52, 160, 1, 1);
    rect_fill(48, 127, 160, 1, 1);
    rect_fill(48, 52, 1, 76, 1);
    rect_fill(207, 52, 1, 76, 1);
    draw_text_c(62, "FIM DE JOGO", 1, 3);
    draw_text(84, 92, "PONTOS", 1, 1);
    draw_num(112, 92, score, 6, 1);
    draw_text(84, 102, "RECORDE", 1, 1);
    draw_num(116, 102, hi_score, 6, 1);
    if (score >= hi_score && score > 0)
        draw_text_c(112, "NOVO RECORDE!", 1, 1);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fill(88, 118, 80, 7, 0);
            if ((frame_no >> 4) & 1)
                draw_text_c(118, "FOGO VOLTA", 1, 1);
        }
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
    rng_state = 0xACE1;
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, 0x9E);           /* MC6847 RG6, CSS=1 */
    ay_init();
    *(unsigned char *)0x0038 = 0xC3;
    *(unsigned int *)0x0039 = (unsigned int)tick_isr;
    ticks = 0;
    next_frame = 0;
    __asm__("\tei\n");
    for (;;) {
        title_screen();
        score = 0;
        wave = 1;
        city_mask = 0x3F;
        shots_fired = 0;
        kills = 0;
        next_extra = 10000L;
        mirror_score();
        while (play_wave()) {
            wave++;
            if (wave > 99)
                wave = 99;
        }
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

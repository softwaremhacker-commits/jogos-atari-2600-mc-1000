/*
 * DIG DUG MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do escavador: cavar tuneis em
 * camadas de terra coloridas, inflar monstros com a bomba de ar
 * (arpao + bomba; soltar o fogo desinfla), derrubar pedras sobre
 * quem estiver embaixo, legume bonus no centro apos 2 pedras e
 * o ultimo monstro fugindo para a superficie. Nenhum codigo,
 * desenho ou som do cartucho original foi copiado; sprites, sons
 * e fases sao originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva. No 25 do catalogo Top 100 do
 * conjunto MC 1000 Software.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall! MC-1000, provados no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e o
 *    modo certo aqui (e nao o RG6/HGR 256x192 de 2 cores): as
 *    camadas de terra coloridas sao a identidade do jogo e a
 *    pontuacao por profundidade precisa ser lida de relance;
 *    em 2 cores as camadas virariam listras indistinguiveis.
 *    Azul = ceu e interior dos tuneis, verde = grama e 2a camada,
 *    amarelo = 1a camada, vermelho = 3a camada e a 4a camada e
 *    listras amarelas sobre vermelho (5o tom por padrao).
 *  - Desenho incremental: cena desenhada uma vez por fase; a
 *    escavacao redesenha so a celula cavada; entidades usam
 *    save-under (bytes da VRAM sob o sprite guardados antes de
 *    desenhar e restaurados ao apagar). Nada de apagar a tela
 *    toda a cada quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (O/P lados, Q sobe,
 *    A desce, M/espaco bomba). Sem isso Q geraria sobe+desce.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Grade: 15 colunas x 12 linhas de terra (celula 8x12), mais a
 * superficie. Posicoes das entidades sao o centro em pixels.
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
#define COLS        15
#define ROWS        12
#define EARTH_X     4
#define EARTH_Y     48
#define SURF_Y      42          /* centro do escavador na superficie */
#define MAXMON      5
#define MAXROCK     3

#define DIR_NONE 0
#define DIR_R 1
#define DIR_L 2
#define DIR_D 3
#define DIR_U 4

/* estados do monstro */
#define MON_TUNNEL 0
#define MON_GHOST  1
#define MON_INFLATE 2           /* inflando ou desinflando, parado */
#define MON_DEAD   3
#define MON_FLEE   4
#define MON_FIRE   5            /* Fygar soltando fogo, parado */

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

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
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}},
    {'-', {0,0,7,0,0}},
    {0, {0,0,0,0,0}}
};

static unsigned char txt_scale = 1;
static void draw_text(int x, int y, const char *str, unsigned char c)
{
    static int r, col;
    const struct glyph *g;
    for (; *str; str++) {
        g = font;
        while (g->ch && g->ch != *str) g++;
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++)
                if (g->rows[r] & (4 >> col)) {
                    if (txt_scale == 1)
                        plot(x + col, y + r, c);
                    else
                        rect_fast(x + col * txt_scale,
                                  y + r * txt_scale,
                                  txt_scale, txt_scale, c);
                }
        x += 4 * txt_scale;
    }
}



static void draw_text_c(int y, const char *str, unsigned char c)
{
    draw_text((128 - ((int)strlen(str) * 4 * txt_scale
                      - txt_scale)) / 2, y, str, c);
}

static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
{
    static char buf[7];
    static int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c);
}

/* ---------------- sprites originais (mascara+dados) ---------- */
static const unsigned char spr_digger1[] = { 0x3F,0x15,0xC0,0x40,0xFF,0x55,0xF0,0x50,0xFF,0x5A,0xF0,0x50,0x3F,0x15,0xF0,0x70,0x3F,0x3F,0xC0,0xC0,0xFF,0xFF,0xFC,0xFC,0x3F,0x00,0xC0,0x00,0x3C,0x00,0xF0,0x00,0x3C,0x00,0x3C,0x00,0xF0,0xF0,0x0F,0x0F }; /* 8x10 wb=2 */
static const unsigned char spr_pooka[] = { 0x0F,0x0F,0xF0,0xF0,0x3F,0x3F,0xFC,0xFC,0xFF,0xF5,0xFF,0x5F,0xFF,0xD9,0xFF,0x67,0xFF,0xF5,0xFF,0x5F,0x3F,0x3F,0xFC,0xFC,0xFF,0xFF,0xFF,0xFF,0x33,0x33,0xCC,0xCC,0xF0,0x50,0x0F,0x05 }; /* 8x9 wb=2 */
static const unsigned char spr_fygar[] = { 0x03,0x00,0x30,0x00,0x0F,0x00,0xF0,0x00,0x3F,0x01,0xC0,0x00,0x3F,0x00,0xFC,0x00,0xFF,0x00,0xFC,0x50,0xF3,0x00,0xF0,0x50,0x3F,0x00,0xC0,0x00,0x3C,0x00,0xF0,0x00,0xF0,0x00,0x3C,0x00 }; /* 8x9 wb=2 */
static const unsigned char spr_ghost[] = { 0x3C,0x14,0x3C,0x14,0xFF,0x69,0xFF,0x69,0xFF,0x69,0xFF,0x69,0x3C,0x14,0x3C,0x14 }; /* 8x4 wb=2 */
static const unsigned char spr_rock[] = { 0x0F,0x0A,0xF0,0xA0,0x3F,0x2A,0xFC,0xA8,0xFF,0xA9,0xFF,0xAA,0xFF,0xAA,0xFF,0x6A,0xFF,0xA6,0xFF,0xAA,0xFF,0xAA,0xFF,0xA6,0x3F,0x2A,0xFC,0xA8,0x3F,0x26,0xFC,0xA8,0x0F,0x0A,0xF0,0xA0 }; /* 8x9 wb=2 */
static const unsigned char spr_veg[] = { 0x33,0x00,0x30,0x00,0x3F,0x00,0xF0,0x00,0x0F,0x00,0xC0,0x00,0x0F,0x0F,0xC0,0xC0,0x3F,0x3F,0xF0,0xF0,0x3F,0x37,0xF0,0xF0,0x0F,0x0F,0xC0,0xC0,0x0F,0x0F,0x00,0x00,0x03,0x03,0x00,0x00 }; /* 8x9 wb=2 */
static const unsigned char spr_pooka_big[] = { 0x00,0x00,0xFF,0xFF,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0xFF,0xF5,0xFF,0x55,0xFF,0x5F,0xFF,0xD9,0xFF,0x55,0xFF,0x67,0xFF,0xF5,0xFF,0x55,0xFF,0x5F,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x3F,0x3F,0xFF,0xFF,0xFC,0xFC,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x00,0x00,0xFF,0xFF,0x00,0x00 }; /* 12x11 wb=3 */
static const unsigned char spr_fygar_big[] = { 0x00,0x00,0xFF,0x00,0x00,0x00,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x3F,0x00,0xFF,0x00,0xFC,0x00,0xFF,0x05,0xFF,0x55,0xFF,0x50,0xFF,0x19,0xFF,0x55,0xFF,0x64,0xFF,0x05,0xFF,0x55,0xFF,0x50,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00,0x3F,0x00,0xFF,0x00,0xFC,0x00,0x0F,0x00,0xFF,0x00,0xF0,0x00,0x00,0x00,0xFF,0x00,0x00,0x00 }; /* 12x11 wb=3 */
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
    srl a
    dec b
    dec b
    ret z
    srl a
    srl a
    dec b
    dec b
    ret z
    srl a
    srl a
    ret
bs_shl:
    sla a
    sla a
    dec b
    dec b
    ret z
    sla a
    sla a
    dec b
    dec b
    ret z
    sla a
    sla a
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
    static int input;
    static unsigned char y1;
    input = 0;
    y1 = scan_line(0xFD);
    if (y1 & 0x02) input |= MOVE_UP;      /* joystick sobe ou I */
    if (y1 & 0x04)                        /* Q = desce do joystick */
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;    /* A */
    if (y1 & 0x08) input |= MOVE_LEFT;    /* joystick esq ou Y */
    if (y1 & 0x10) input |= MOVE_RIGHT;   /* joystick dir ou 1 */
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou 9 */
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;   /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;  /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||      /* M */
                     (scan_line(0xEF) & 0x08);        /* espaco */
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

/* ---------------- som (AY-3-8910), efeitos originais ----------
 * Canal A: tons. Ruido no canal C: estouro/pedra/fogo.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tom A
 * ligado, tons B/C desligados, ruido so no C. A varredura da
 * matriz reescreve este mesmo valor no reg7. */
static int sfx_frames;
static int sfx_kind; /*1 escavar 2 bomba 3 estouro 4 morte
                        5 pedra 6 legume 7 fase 8 fogo 9 arpao*/

static void ay_write(unsigned char reg, unsigned char val)
{
    z80_outp(0x20, reg);
    z80_outp(0x60, val);
}

static void ay_tone(int period, int vol)
{
    ay_write(0, (unsigned char)(period & 0xFF));
    ay_write(1, (unsigned char)((period >> 8) & 0x0F));
    ay_write(8, (unsigned char)vol);
}

static void ay_noise(int period, int vol)
{
    ay_write(6, (unsigned char)(period & 0x1F));
    ay_write(10, (unsigned char)vol);
}

static void ay_init(void)
{
    ay_write(7, AY_MIXER);
    ay_tone(0, 0);
    ay_write(9, 0);
    ay_write(10, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void sound_off(void)
{
    ay_tone(0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static const unsigned char sfx_dur[11] =
    {0, 5, 8, 20, 44, 18, 36, 64, 24, 8, 48};

static void sfx_start(int kind)
{
    if (kind == 1 && sfx_frames > 2)
        return;                         /* escavar nao atropela */
    sfx_kind = kind;
    sfx_frames = sfx_dur[kind];
}

static void sfx_tick(int dt)
{
    static int t;
    static const unsigned char noise_per[11] =
        {0, 24, 0, 6, 0, 18, 0, 0, 10, 0, 0};
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        sound_off();
        return;
    }
    t = sfx_dur[sfx_kind] - sfx_frames; /* tempo decorrido */
    if (noise_per[sfx_kind])
        ay_noise(noise_per[sfx_kind], 12);
    if (sfx_kind == 3 || sfx_kind == 5)
        ay_tone(120 + t * 14, 9);       /* estouro/pedra */
    else if (sfx_kind == 2 || sfx_kind == 9)
        ay_tone(300 - t * 24, 11);      /* bomba/arpao */
    else if (sfx_kind == 4)
        ay_tone(110 + t * 13, 12);      /* morte */
    else if (sfx_kind >= 6 && sfx_kind != 8)
        ay_tone(250 - (t / 7) * 28, 11);/* legume/fase/vida */
}

/* ---------------- estado exposto (smoke test le pelo .map) --- */
unsigned char hero_x, hero_y;   /* centro em pixels */
unsigned char hero_dir, hero_facing;
unsigned int score;
unsigned char lives;
unsigned char level_no;
unsigned char monsters_alive;
unsigned char monsters_total;
int dug_count;
unsigned char kills;
unsigned char deaths;
unsigned char rocks_dropped;
unsigned char veg_on;
unsigned char pump_state;       /* 0 nada 1 arpao 2 grudado 3 volta */
unsigned char flame_on;
unsigned char mon_x[MAXMON], mon_y[MAXMON];
unsigned char mon_state[MAXMON], mon_type[MAXMON]; /* 0 Pooka 1 Fygar */
unsigned char mon_dir[MAXMON], mon_inflate[MAXMON];
int mon_ghost_timer[MAXMON];
unsigned char rock_col[MAXROCK], rock_row[MAXROCK];
unsigned char rock_state[MAXROCK]; /* 0 parada 1 tremendo 2 caindo 3 foi */
unsigned char rock_y[MAXROCK];

static unsigned int hi_score;
static unsigned char score100, hi100;
static unsigned int frame_no;
static unsigned char invuln;
static unsigned int rng_state;
static unsigned char dug_bits[ROWS][2]; /* tuneis, 1 bit/celula */
static unsigned char mon_acc[MAXMON];
static unsigned char mon_cool[MAXMON];
static unsigned char mon_timer[MAXMON]; /* fogo/desinflar/fantasma */
static unsigned char rock_timer[MAXROCK];
static unsigned char veg_timer, veg_spawned, veg_drawn;
static unsigned char pump_dir, pump_len, pump_timer;
static signed char pump_mon;
static signed char flame_mon;
static unsigned char flame_len;
static unsigned char dig_slow;
static unsigned char flee_started;
/* rascunho global: locais no stack custam caro no sdcc */
static int g_x, g_y, g_col, g_row, g_tx, g_ty, g_i, g_j;
static unsigned char g_b;
static int m_x, m_y, m_tx, m_ty, m_best, m_dist;
static unsigned char m_i, m_dir, m_state;

static unsigned char rng(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (unsigned char)(rng_state >> 8);
}

#define col_cx(col) (EARTH_X + (col) * 8 + 4)
#define row_cy(row) (EARTH_Y + (row) * 12 + 6)
#define cell_col(px) (((px) - EARTH_X) >> 3)
static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}
static int iabs(int v) { return v < 0 ? -v : v; }
static const signed char DX[5] = {0, 1, -1, 0, 0};
static const signed char DY[5] = {0, 0, 0, 1, -1};
static const unsigned char OPP[5] = {0, DIR_L, DIR_R, DIR_U, DIR_D};

static int cell_row(int py)
{
    int row = -1;
    while (py >= EARTH_Y) {
        py -= 12;
        row++;
    }
    return row;
}

static int rock_at(int col, int row)
{
    int i;
    for (i = 0; i < MAXROCK; i++)
        if (rock_state[i] != 3 && rock_col[i] == col &&
            rock_row[i] == row && rock_state[i] != 2)
            return i;
    return -1;
}

static int dug_at(int col, int row)
{
    return (dug_bits[row][col >> 3] >> (col & 7)) & 1;
}

static void dug_set(int col, int row)
{
    dug_bits[row][col >> 3] |= (unsigned char)(1 << (col & 7));
}

static int is_dug(int col, int row)
{
    if (row < 0)
        return 1;                       /* superficie */
    if (col < 0 || col >= COLS || row >= ROWS)
        return 0;
    return dug_at(col, row);
}

/* ---------------- fundo: camadas e celulas ------------------- */


static void draw_cell(int col, int row)
{
    static int x, y;
    x = EARTH_X + col * 8;
    y = EARTH_Y + row * 12;
    if (dug_at(col, row)) {
        rect_fast(x, y, 8, 12, COL_BLUE);       /* tunel */
        return;
    }
    rect_fast(x, y, 8, 12,
              row < 3 ? COL_YELLOW : row < 6 ? COL_GREEN : COL_RED);
    if (row >= 9)               /* camada profunda: listra */
        rect_fast(x, y + 5, 8, 2, COL_YELLOW);
}



static int hud_score;
static signed char hud_lives, hud_level;

static void hud_num(int x, int y, unsigned int value, int digits)
{
    rect_fast(x, y, digits * 4, 5, COL_BLUE);
    draw_num(x, y, value, digits, COL_YELLOW);
}

static void draw_hud(int force)
{
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN);
        draw_text(74, 2, "FASE", COL_GREEN);
        draw_text(74, 8, "VIDAS", COL_GREEN);
        hud_score = -1;
        hud_lives = hud_level = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        hud_num(28, 2, score, 6);
        *(volatile unsigned char *)0x0123 = score100;
        *(volatile unsigned char *)0x0124 = hi100;
    }
    if (level_no != hud_level) {
        hud_level = level_no;
        hud_num(94, 2, level_no, 2);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        hud_num(98, 8, lives, 1);
    }
}

/* cena inteira: so na troca de fase (transicao) */
static void draw_scene(void)
{
    draw_hud(1);
    rect_fast(0, HUD_H, 128, EARTH_Y - HUD_H, COL_BLUE);  /* ceu */
    rect_fast(0, 42, 128, 6, COL_GREEN);                  /* grama */
    rect_fast(0, EARTH_Y, 128, ROWS * 12, COL_BLUE);
    for (g_row = 0; g_row < ROWS; g_row++)
        for (g_col = 0; g_col < COLS; g_col++)
            draw_cell(g_col, g_row);
    for (g_i = 0; g_i < MAXROCK; g_i++)
        if (rock_state[g_i] != 3)
            blit_sprite(col_cx(rock_col[g_i]) - 4,
                        row_cy(rock_row[g_i]) - 4, 2, 9,
                        spr_rock, 0);
    veg_drawn = 0;
}

/* save-under: bytes da VRAM sob cada entidade, restaurados ao
 * apagar (desenho incremental, sem repintar o fundo).
 * Slots: 0 escavador, 1-5 monstros, 7 legume, 8-10 pedras. */
#define NSAVE 10
static unsigned char save_buf[NSAVE][36];
static unsigned char save_bx[NSAVE], save_y[NSAVE], save_h[NSAVE],
                     save_on[NSAVE];

static void copy3(unsigned char *dst, const unsigned char *src,
                  int h);
static void copy3r(unsigned char *dst, const unsigned char *src,
                   int h);
#asm
_copy3:
    push ix
    ld ix,0
    add ix,sp
    ld b,(ix+4)         ; h
    ld l,(ix+6)         ; src
    ld h,(ix+7)
    ld e,(ix+8)         ; dst
    ld d,(ix+9)
    pop ix
copy3_row:
    ld a,(hl)
    ld (de),a
    inc hl
    inc de
    ld a,(hl)
    ld (de),a
    inc hl
    inc de
    ld a,(hl)
    ld (de),a
    inc de
    ld a,l
    add a,30
    ld l,a
    jr nc,copy3_nc
    inc h
copy3_nc:
    djnz copy3_row
    ret
_copy3r:
    push ix
    ld ix,0
    add ix,sp
    ld b,(ix+4)         ; h
    ld l,(ix+6)         ; src (buffer)
    ld h,(ix+7)
    ld e,(ix+8)         ; dst (VRAM)
    ld d,(ix+9)
    pop ix
copy3r_row:
    ld a,(hl)
    ld (de),a
    inc hl
    inc de
    ld a,(hl)
    ld (de),a
    inc hl
    inc de
    ld a,(hl)
    ld (de),a
    inc hl
    ld a,e
    add a,30
    ld e,a
    jr nc,copy3r_nc
    inc d
copy3r_nc:
    djnz copy3r_row
    ret
#endasm

static void save_under(int slot, int x, int y, int h)
{
    save_bx[slot] = (unsigned char)(x >> 2);
    save_y[slot] = (unsigned char)y;
    save_h[slot] = (unsigned char)h;
    save_on[slot] = 1;
    copy3(save_buf[slot],
          (const unsigned char *)(0x8000 + y * 32 + (x >> 2)), h);
}

static void restore_under(int slot)
{
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    copy3r((unsigned char *)(0x8000 + save_y[slot] * 32 +
                             save_bx[slot]),
           save_buf[slot], save_h[slot]);
}

static void draw_sprite_c(int cx, int cy, int w, int h, int wb,
                          const unsigned char *spr, int mirror,
                          int slot)
{
    static int x, y;
    x = (cx - w / 2) & ~1;
    if (w > 8)
        x &= ~3;                /* cabe no save-under de 3 bytes */
    y = cy - h / 2;
    save_under(slot, x, y, h);
    blit_sprite(x, y, wb, h, spr, mirror);
}

/* arpao e fogo: desenhados sobre o tunel; apagar repinta as
 * celulas cavadas sob eles (fundo conhecido). */
static int harpoon_drawn, flame_drawn;
static int harpoon_tip(void)
{
    g_tx = hero_x + DX[pump_dir] * pump_len;
    g_ty = hero_y + DY[pump_dir] * pump_len;
    return pump_state != 0;
}

static void repaint_span(int x0, int y0, int x1, int y1)
{
    static int c0, c1, r0, r1, col, row, xa, xb;
    xa = clampi(x0 < x1 ? x0 : x1, 0, 127);
    xb = clampi(x0 < x1 ? x1 : x0, 0, 127);
    c0 = clampi(cell_col(xa), 0, COLS - 1);
    c1 = clampi(cell_col(xb), 0, COLS - 1);
    r0 = cell_row(y0 < y1 ? y0 : y1);
    r1 = clampi(cell_row(y0 < y1 ? y1 : y0), 0, ROWS - 1);
    if (r0 < 0) {               /* trecho na superficie */
        rect_fast(xa, HUD_H, xb - xa + 1, 42 - HUD_H, COL_BLUE);
        rect_fast(xa, 42, xb - xa + 1, 6, COL_GREEN);
        r0 = 0;
    }
    for (row = r0; row <= r1; row++)
        for (col = c0; col <= c1; col++)
            draw_cell(col, row);
}

static void erase_harpoon_flame(void)
{
    if (harpoon_drawn) {
        harpoon_drawn = 0;
        if (harpoon_tip())
            repaint_span(hero_x, hero_y, g_tx, g_ty);
    }
    if (flame_drawn && flame_mon >= 0) {
        flame_drawn = 0;
        repaint_span(mon_x[flame_mon], mon_y[flame_mon],
                     mon_x[flame_mon] +
                     (mon_dir[flame_mon] == DIR_R ? flame_len
                                                  : -flame_len),
                     mon_y[flame_mon]);
    }
}

static void draw_harpoon_flame(void)
{
    if (flame_on && flame_mon >= 0) {
        g_x = mon_dir[flame_mon] == DIR_R
              ? mon_x[flame_mon] + 4
              : mon_x[flame_mon] - flame_len;
        rect_fast(g_x, mon_y[flame_mon] - 3, flame_len - 4, 7,
                  COL_RED);
        rect_fast(g_x, mon_y[flame_mon] - 1, flame_len - 4, 3,
                  COL_YELLOW);
        flame_drawn = 1;
    }
    if (harpoon_tip()) {
        if (g_ty == hero_y)
            rect_fast(g_tx < hero_x ? g_tx : hero_x, hero_y - 1,
                      iabs(g_tx - hero_x) + 1, 2, COL_YELLOW);
        else
            rect_fast(hero_x - 1, g_ty < hero_y ? g_ty : hero_y,
                      2, iabs(g_ty - hero_y) + 1, COL_YELLOW);
        rect_fast(g_tx - 1, g_ty - 1, 3, 3, COL_RED);
        harpoon_drawn = 1;
    }
}

static void erase_entities(void)
{
    restore_under(0);
    for (g_i = MAXMON - 1; g_i >= 0; g_i--)
        restore_under(1 + g_i);
    for (g_i = MAXROCK - 1; g_i >= 0; g_i--)
        if (rock_state[g_i] == 2)
            restore_under(8 + g_i);
    if (!veg_on && veg_drawn) {
        restore_under(7);
        veg_drawn = 0;
    }
    erase_harpoon_flame();
}

static void draw_entities(void)
{
    draw_harpoon_flame();
    if (veg_on && !veg_drawn) {
        draw_sprite_c(col_cx(7), row_cy(4), 8, 9, 2, spr_veg, 0, 7);
        veg_drawn = 1;
    }
    for (g_i = 0; g_i < MAXROCK; g_i++) {
        if (rock_state[g_i] == 0 || rock_state[g_i] == 3)
            continue;           /* parada ja esta na cena */
        g_x = col_cx(rock_col[g_i]) +
              (rock_state[g_i] == 1 ? ((frame_no & 2) ? 1 : -1) : 0);
        g_y = rock_state[g_i] == 2 ? rock_y[g_i]
                                   : row_cy(rock_row[g_i]);
        draw_sprite_c(g_x, g_y, 8, 9, 2, spr_rock, 0, 8 + g_i);
    }
    for (g_i = 0; g_i < MAXMON; g_i++) {
        static const unsigned char *sprs[4] = {
            spr_pooka, spr_fygar, spr_pooka_big, spr_fygar_big
        };
        if (mon_state[g_i] == MON_DEAD)
            continue;
        if (mon_state[g_i] == MON_GHOST ||
            (mon_state[g_i] == MON_FLEE && mon_y[g_i] >= EARTH_Y)) {
            draw_sprite_c(mon_x[g_i], mon_y[g_i], 8, 4, 2,
                          spr_ghost, 0, 1 + g_i);
        } else if (mon_inflate[g_i] >= 2) {
            draw_sprite_c(mon_x[g_i], mon_y[g_i], 12, 11, 3,
                          sprs[2 + mon_type[g_i]], 0, 1 + g_i);
        } else {
            draw_sprite_c(mon_x[g_i], mon_y[g_i], 8, 9, 2,
                          sprs[mon_type[g_i]],
                          mon_type[g_i] && mon_dir[g_i] == DIR_L,
                          1 + g_i);
        }
    }
    draw_sprite_c(hero_x, hero_y, 8, 10, 2, spr_digger1,
                  hero_facing == DIR_L, 0);
}

/* ---------------- fase, pontos, posicoes --------------------- */
static void add_score(int points)
{
    score += (unsigned int)points;
    while (points >= 100) {             /* pontos sao multiplos */
        score100++;                     /* de 100: sem divisao */
        points -= 100;
    }
    if (score > hi_score) {
        hi_score = score;
        hi100 = score100;
    }
}

static void dig_cell(int col, int row)
{
    if (col < 0 || col >= COLS || row < 0 || row >= ROWS)
        return;
    if (!dug_at(col, row)) {
        dug_set(col, row);
        dug_count++;
        draw_cell(col, row);
    }
}

static const signed char mon_home_col[MAXMON] = {2, 12, 2, 12, 4};
static const signed char mon_home_row[MAXMON] = {1, 1, 7, 8, 10};
static const signed char rock_patterns[2][MAXROCK][2] = {
    {{5, 2}, {9, 6}, {6, 9}},
    {{9, 2}, {4, 6}, {8, 10}}
};

static void reset_positions(void)
{
    hero_x = col_cx(7);
    hero_y = row_cy(4);
    hero_dir = DIR_NONE;
    hero_facing = DIR_R;
    pump_state = 0;
    pump_mon = -1;
    flame_on = 0;
    flame_mon = -1;
    for (g_i = 0; g_i < MAXMON; g_i++) {
        mon_x[g_i] = col_cx(mon_home_col[g_i]);
        mon_y[g_i] = row_cy(mon_home_row[g_i]);
        mon_dir[g_i] = mon_home_col[g_i] < 7 ? DIR_R : DIR_L;
        mon_state[g_i] = g_i < monsters_total ? MON_TUNNEL
                                              : MON_DEAD;
        mon_inflate[g_i] = 0;
        mon_acc[g_i] = 0;
        mon_cool[g_i] = 90 + g_i * 40;
        mon_timer[g_i] = 0;
        mon_ghost_timer[g_i] = 320 + g_i * 90 - level_no * 15;
    }
    flee_started = 0;
    invuln = 75;
}

static void setup_level(void)
{
    memset(dug_bits, 0, sizeof(dug_bits));
    dug_count = 0;
    monsters_total = 4;
    if (level_no > 1)
        monsters_total++;       /* 5 da fase 2 em diante */
    rng_state = 12345U + (unsigned int)level_no * 777U;
    for (g_col = 5; g_col <= 9; g_col++)        /* cruz central */
        dug_set(g_col, 4);
    for (g_row = 2; g_row <= 6; g_row++)
        dug_set(7, g_row);
    for (g_i = 0; g_i < MAXMON; g_i++) {
        mon_type[g_i] = g_i & 1;        /* Pooka, Fygar, ... */
        if (g_i < monsters_total) {
            dug_set(mon_home_col[g_i], mon_home_row[g_i]);
            dug_set(mon_home_col[g_i] +
                    (mon_home_col[g_i] < 7 ? 1 : -1),
                    mon_home_row[g_i]);
        }
    }
    g_b = (level_no - 1) & 1;
    for (g_i = 0; g_i < MAXROCK; g_i++) {
        rock_col[g_i] = rock_patterns[g_b][g_i][0];
        rock_row[g_i] = rock_patterns[g_b][g_i][1];
        rock_state[g_i] = 0;
        rock_y[g_i] = row_cy(rock_row[g_i]);
        rock_timer[g_i] = 0;
    }
    dug_count = 9 + monsters_total * 2; /* cruz + bolsos */
    rocks_dropped = 0;
    veg_on = 0;
    veg_spawned = 0;
    veg_timer = 0;
    reset_positions();
    draw_scene();
}

static void kill_monster(int i, int points)
{
    mon_state[i] = MON_DEAD;
    mon_inflate[i] = 0;
    kills++;
    if (points > 0)
        add_score(points);
    if (pump_mon == i) {
        pump_state = 3;
        pump_mon = -1;
    }
    if (flame_mon == i) {
        flame_on = 0;
        flame_mon = -1;
    }
}


/* devolve 1 se o escavador morreu neste passo.
 * Perseguicao gulosa pelos tuneis (vizinho cavado que mais
 * aproxima do escavador, com um pouco de imprevisto); sem
 * caminho ou com o relogio vencido, o monstro vira fantasma
 * e atravessa a terra ate um tunel. */
static int update_monsters(void)
{
    for (m_i = 0; m_i < MAXMON; m_i++) {
        m_state = mon_state[m_i];
        if (m_state == MON_DEAD)
            continue;
        m_x = mon_x[m_i];
        m_y = mon_y[m_i];
        m_dir = mon_dir[m_i];
        if (mon_cool[m_i] > 0)
            mon_cool[m_i]--;
        if (m_state != MON_INFLATE && invuln == 0 &&
            iabs(m_x - hero_x) < 7 && iabs(m_y - hero_y) < 9)
            return 1;
        if (m_state == MON_INFLATE) {
            if (pump_state != 2 || pump_mon != (signed char)m_i) {
                if (++mon_timer[m_i] >= 16) {   /* desinfla */
                    mon_timer[m_i] = 0;
                    if (mon_inflate[m_i] > 0)
                        mon_inflate[m_i]--;
                    if (mon_inflate[m_i] == 0) {
                        m_state = MON_TUNNEL;
                        mon_ghost_timer[m_i] = 240;
                    }
                }
            }
        } else if (m_state == MON_FIRE) {
            if (--mon_timer[m_i] == 0) {
                flame_on = 0;
                flame_mon = -1;
                m_state = MON_TUNNEL;
                mon_cool[m_i] = 175 - level_no * 10;
            }
        } else if (m_state == MON_GHOST || m_state == MON_FLEE) {
            if (m_state == MON_FLEE && m_y <= SURF_Y) {
                m_tx = m_x < 64 ? col_cx(0) - 6 : col_cx(14) + 6;
                m_ty = SURF_Y;
                if (m_x <= col_cx(0) + 2 || m_x >= col_cx(14) - 2)
                    m_state = MON_DEAD;         /* escapou */
            } else if (m_state == MON_FLEE) {
                m_tx = m_x;
                m_ty = SURF_Y;
            } else {
                m_tx = hero_x;
                m_ty = hero_y;
            }
            if (m_state != MON_DEAD) {
                mon_acc[m_i] += m_state == MON_FLEE ? 62 : 36;
                while (mon_acc[m_i] >= 100) {
                    mon_acc[m_i] -= 100;
                    if (iabs(m_tx - m_x) > iabs(m_ty - m_y))
                        m_x += m_tx > m_x ? 1 : -1;
                    else if (m_ty != m_y)
                        m_y += m_ty > m_y ? 1 : -1;
                    else if (m_tx != m_x)
                        m_x += m_tx > m_x ? 1 : -1;
                    m_dir = m_tx >= m_x ? DIR_R : DIR_L;
                }
                m_x = clampi(m_x, col_cx(0), col_cx(COLS - 1));
                m_y = clampi(m_y, SURF_Y, row_cy(ROWS - 1));
                if (m_state == MON_GHOST &&
                    ++mon_timer[m_i] > 55) {
                    g_col = cell_col(m_x);
                    g_row = cell_row(m_y);
                    if (g_row >= 0 && is_dug(g_col, g_row) &&
                        m_x == col_cx(g_col) &&
                        m_y == row_cy(g_row)) {
                        m_state = MON_TUNNEL;   /* materializa */
                        mon_ghost_timer[m_i] =
                            280 + (rng() & 127) - level_no * 14;
                        mon_timer[m_i] = 0;
                    }
                }
            }
        } else {                                /* MON_TUNNEL */
            if (mon_ghost_timer[m_i] > 0)
                mon_ghost_timer[m_i]--;
            g_col = cell_col(m_x);
            g_row = cell_row(m_y);
            if (m_x == col_cx(g_col) && m_y == row_cy(g_row)) {
                if (mon_ghost_timer[m_i] <= 0 &&
                    iabs(m_x - hero_x) + iabs(m_y - hero_y) > 30) {
                    m_state = MON_GHOST;
                    mon_timer[m_i] = 0;
                } else {
                    m_best = 1000;
                    g_b = DIR_NONE;
                    g_tx = cell_col(hero_x);
                    g_ty = clampi(cell_row(hero_y), 0, ROWS - 1);
                    for (g_i = 1; g_i <= 4; g_i++) {
                        if (g_row + DY[g_i] < 0 ||
                            !is_dug(g_col + DX[g_i],
                                    g_row + DY[g_i]))
                            continue;
                        m_dist = iabs(g_col + DX[g_i] - g_tx) +
                                 iabs(g_row + DY[g_i] - g_ty);
                        if (g_i == OPP[m_dir])
                            m_dist += 3;
                        if (m_dist < m_best) {
                            m_best = m_dist;
                            g_b = (unsigned char)g_i;
                        }
                    }
                    if (g_b == DIR_NONE) {
                        m_state = MON_GHOST;    /* encurralado */
                        mon_timer[m_i] = 0;
                    } else {
                        m_dir = g_b;
                        /* Fygar cospe fogo na horizontal */
                        if (mon_type[m_i] == 1 &&
                            mon_cool[m_i] == 0 &&
                            m_y == hero_y && hero_y >= EARTH_Y &&
                            iabs(hero_x - m_x) >= 16 &&
                            iabs(hero_x - m_x) <= 34) {
                            g_j = hero_x > m_x ? 1 : -1;
                            g_x = g_col;
                            g_b = 1;
                            while (g_x != cell_col(hero_x)) {
                                g_x += g_j;
                                if (g_x < 0 || g_x >= COLS ||
                                    !dug_at(g_x, g_row)) {
                                    g_b = 0;
                                    break;
                                }
                            }
                            if (g_b) {
                                m_dir = g_j > 0 ? DIR_R : DIR_L;
                                m_state = MON_FIRE;
                                mon_timer[m_i] = 20;
                                flame_mon = (signed char)m_i;
                                flame_len = (unsigned char)
                                    (iabs(hero_x - m_x) + 4);
                                flame_on = 1;
                                sfx_start(8);
                            }
                        }
                    }
                }
            }
            if (m_state == MON_TUNNEL) {
                mon_acc[m_i] += level_no > 7 ? 78
                                             : 46 + level_no * 4;
                while (mon_acc[m_i] >= 100) {
                    mon_acc[m_i] -= 100;
                    m_x += DX[m_dir];
                    m_y += DY[m_dir];
                }
                m_x = clampi(m_x, col_cx(0), col_cx(COLS - 1));
                m_y = clampi(m_y, row_cy(0), row_cy(ROWS - 1));
            }
        }
        mon_x[m_i] = (unsigned char)m_x;
        mon_y[m_i] = (unsigned char)m_y;
        mon_dir[m_i] = m_dir;
        mon_state[m_i] = m_state;
    }
    if (flame_mon >= 0 && mon_state[flame_mon] == MON_FIRE) {
        if (invuln == 0 &&
            hero_y == mon_y[flame_mon]) {
            g_x = mon_x[flame_mon];
            g_y = g_x + (mon_dir[flame_mon] == DIR_R
                         ? flame_len : -flame_len);
            if ((hero_x > g_x && hero_x < g_y) ||
                (hero_x < g_x && hero_x > g_y))
                return 1;
        }
    }
    return 0;
}

/* devolve 1 se o escavador foi esmagado */
static int update_rocks(void)
{
    for (g_i = 0; g_i < MAXROCK; g_i++) {
        if (rock_state[g_i] == 0) {
            if (rock_row[g_i] + 1 < ROWS &&
                dug_at(rock_col[g_i], rock_row[g_i] + 1)) {
                rock_state[g_i] = 1;            /* vai cair */
                rock_timer[g_i] = 20;
                sfx_start(5);
            }
        } else if (rock_state[g_i] == 1) {
            if (--rock_timer[g_i] == 0) {
                rock_state[g_i] = 2;
                dig_cell(rock_col[g_i], rock_row[g_i]);
                rock_y[g_i] = row_cy(rock_row[g_i]);
            }
        } else if (rock_state[g_i] == 2) {
            rock_y[g_i] += 2;
            g_x = col_cx(rock_col[g_i]);
            if (iabs(g_x - hero_x) < 7 &&
                iabs(rock_y[g_i] - hero_y) < 10 && invuln == 0)
                return 1;
            for (g_j = 0; g_j < MAXMON; g_j++)
                if (mon_state[g_j] != MON_DEAD &&
                    mon_state[g_j] != MON_GHOST &&
                    iabs(g_x - mon_x[g_j]) < 7 &&
                    iabs(rock_y[g_i] - mon_y[g_j]) < 10) {
                    kill_monster(g_j, 1000);
                    sfx_start(3);
                }
            g_row = cell_row(rock_y[g_i] + 8);
            if (rock_y[g_i] >= row_cy(ROWS - 1) ||
                (g_row < ROWS && g_row > rock_row[g_i] &&
                 !dug_at(rock_col[g_i], g_row) &&
                 rock_y[g_i] >= row_cy(g_row - 1))) {
                rock_state[g_i] = 3;            /* quebra */
                rocks_dropped++;
                sfx_start(5);
                if (rocks_dropped >= 2 && !veg_spawned) {
                    veg_spawned = 1;    /* legume no centro */
                    veg_on = 1;
                    veg_timer = 210;
                }
            }
        }
    }
    return 0;
}

/* ---------------- escavador e bomba de ar -------------------- */
static void update_pump(int input, int fire_edge)
{
    if (pump_state == 0) {
        if (fire_edge) {
            pump_state = 1;
            pump_dir = hero_facing;
            pump_len = 4;
            pump_mon = -1;
            pump_timer = 0;
            hero_dir = DIR_NONE;
            sfx_start(9);
        }
        return;
    }
    if (pump_state == 3) {              /* arpao voltando */
        if (pump_len <= 5) {
            pump_len = 0;
            pump_state = 0;
        } else {
            pump_len -= 5;
        }
        return;
    }
    if (pump_state == 2) {              /* grudado: bombear */
        if (!(input & MOVE_FIRE) || pump_mon < 0 ||
            mon_state[pump_mon] == MON_DEAD) {
            pump_state = 3;             /* soltou: desinfla */
            pump_mon = -1;
            return;
        }
        pump_len = (unsigned char)
            (iabs(mon_x[pump_mon] - hero_x) +
             iabs(mon_y[pump_mon] - hero_y));
        if (++pump_timer >= 11) {
            pump_timer = 0;
            mon_inflate[pump_mon]++;
            sfx_start(2);
            if (mon_inflate[pump_mon] >= 4) {   /* estourou! */
                g_row = clampi(cell_row(mon_y[pump_mon]),
                               0, ROWS - 1);
                g_i = g_row < 3 ? 0 : g_row < 6 ? 1 :
                      g_row < 9 ? 2 : 3;
                kill_monster(pump_mon,
                             (mon_type[pump_mon]
                              ? 4 + g_i * 2 : 2 + g_i) * 100);
                sfx_start(3);
            }
        }
        return;
    }
    /* pump_state == 1: arpao voando pelo tunel */
    if (!(input & MOVE_FIRE)) {
        pump_state = 3;
        return;
    }
    pump_len += 4;
    harpoon_tip();
    if (g_ty >= EARTH_Y) {
        g_col = cell_col(g_tx);
        g_row = cell_row(g_ty);
        if (g_col < 0 || g_col >= COLS || g_row >= ROWS ||
            !is_dug(g_col, g_row)) {
            pump_state = 3;
            return;
        }
    }
    if (g_tx < col_cx(0) - 4 || g_tx > col_cx(COLS - 1) + 4 ||
        g_ty < SURF_Y - 2 || g_ty > row_cy(ROWS - 1) + 4 ||
        pump_len >= (pump_dir == DIR_R || pump_dir == DIR_L
                     ? 30 : 38)) {
        pump_state = 3;                 /* nao alcancou ninguem */
        return;
    }
    for (g_i = 0; g_i < MAXMON; g_i++) {
        if (mon_state[g_i] == MON_DEAD ||
            mon_state[g_i] == MON_GHOST)
            continue;
        if (iabs(mon_x[g_i] - g_tx) <= 5 &&
            iabs(mon_y[g_i] - g_ty) <= 7) {
            pump_state = 2;
            pump_mon = (signed char)g_i;
            pump_timer = 0;
            mon_state[g_i] = MON_INFLATE;
            mon_timer[g_i] = 0;
            if (flame_mon == g_i) {
                flame_on = 0;
                flame_mon = -1;
            }
            sfx_start(2);
            return;
        }
    }
}

static void update_hero(int input)
{
    static unsigned char want;
    if (pump_state != 0) {
        hero_dir = DIR_NONE;
        return;
    }
    {
        static const unsigned char want_tab[16] = {
            0, 1, 2, 1, 3, 1, 2, 1, 4, 1, 2, 1, 3, 1, 2, 1
        };
        want = want_tab[input & 15];
    }
    g_col = cell_col(hero_x);
    g_row = cell_row(hero_y);
    if (want != DIR_NONE) {
        if (hero_dir == DIR_NONE || want == OPP[hero_dir] ||
            want == hero_dir ||
            (hero_x == col_cx(g_col) &&
             (hero_y == SURF_Y ||
              (g_row >= 0 && hero_y == row_cy(g_row)))))
            hero_dir = want;
        if (hero_dir == want)
            hero_facing = want;
    } else {
        hero_dir = DIR_NONE;
    }
    if (hero_dir == DIR_NONE)
        return;
    if (hero_dir == DIR_R || hero_dir == DIR_L) {
        if (hero_y != SURF_Y && g_row >= 0 &&
            hero_y != row_cy(g_row)) {
            hero_y += hero_y < row_cy(g_row) ? 1 : -1;
            return;
        }
    } else if (hero_x != col_cx(g_col)) {
        hero_x += hero_x < col_cx(g_col) ? 1 : -1;
        return;
    }
    g_x = hero_x + DX[hero_dir];
    g_y = hero_y + DY[hero_dir];
    if (g_x < col_cx(0) || g_x > col_cx(COLS - 1) ||
        g_y < SURF_Y || g_y > row_cy(ROWS - 1))
        return;
    g_col = cell_col(g_x + DX[hero_dir] * 3);
    g_row = cell_row(g_y + DY[hero_dir] * 5);
    g_b = 0;                            /* cavando terra nova? */
    if (g_row >= 0 && g_row < ROWS && g_col >= 0 &&
        g_col < COLS && !dug_at(g_col, g_row)) {
        if (rock_at(g_col, g_row) >= 0)
            return;                     /* pedra barra */
        g_b = 1;
    }
    if (g_b) {                          /* cavar e mais lento */
        dig_slow ^= 1;
        if (dig_slow) {
            sfx_start(1);
            return;
        }
    }
    hero_x = (unsigned char)g_x;
    hero_y = (unsigned char)g_y;
    g_col = cell_col(hero_x);
    g_row = cell_row(hero_y);
    if (g_row >= 0 && !dug_at(g_col, g_row)) {
        dig_cell(g_col, g_row);
        sfx_start(1);
    }
}

/* um passo de jogo; devolve 1 = morreu, 2 = fase vencida */
static int game_step(int input, int fire_edge)
{
    static unsigned char alive, last;
    if (invuln > 0)
        invuln--;
    update_hero(input);
    update_pump(input, fire_edge);
    if (update_monsters() || update_rocks())
        return 1;
    if (veg_on) {                       /* legume no centro */
        if (--veg_timer == 0) {
            veg_on = 0;
        } else if (iabs(hero_x - col_cx(7)) < 7 &&
                   iabs(hero_y - row_cy(4)) < 9) {
            g_i = 400 + (level_no - 1) * 200;
            veg_on = 0;
            add_score(g_i > 2000 ? 2000 : g_i);
            sfx_start(6);
        }
    }
    alive = 0;
    last = 0;
    for (g_i = 0; g_i < MAXMON; g_i++) {
        if (mon_state[g_i] == MON_DEAD)
            continue;
        alive++;
        last = (unsigned char)g_i;
    }
    monsters_alive = alive;
    if (alive == 0)
        return 2;
    if (alive == 1 && monsters_total > 1 && !flee_started &&
        mon_state[last] != MON_INFLATE) {
        flee_started = 1;               /* ultimo foge */
        mon_state[last] = MON_FLEE;
        if (flame_mon == last) {
            flame_on = 0;
            flame_mon = -1;
        }
    }
    return 0;
}

static void pause_frames(int n)
{
    for (g_i = 0; g_i < n; g_i++) {
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}



static int play_game(void)
{
    static int prev_input, input, dt, step, result;
    static unsigned int last_ticks, now;
    prev_input = 0xFFFF;
    last_ticks = ticks;
    score = 0;
    score100 = 0;
    lives = 3;
    level_no = 1;
    kills = 0;
    deaths = 0;
    setup_level();
    while (lives > 0) {
        now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        dt = clampi(dt, 1, 2);
        frame_no++;
        input = read_input();
        erase_entities();
        result = 0;
        for (step = 0; step < dt && result == 0; step++)
            result = game_step(input, step == 0 &&
                (input & MOVE_FIRE) && !(prev_input & MOVE_FIRE));
        prev_input = input;
        if (result == 1) {              /* morreu */
            lives--;
            deaths++;
            draw_entities();
            draw_hud(0);
            sfx_start(4);
            pause_frames(40);
            erase_entities();
            if (lives == 0)
                return 0;
            reset_positions();          /* tuneis ficam cavados */
            draw_scene();
        } else if (result == 2) {       /* fase vencida */
            draw_entities();
            draw_hud(0);
            sfx_start(7);
            pause_frames(56);
            level_no++;
            setup_level();
        } else {
            draw_entities();
            draw_hud(0);
            sfx_tick(dt);
            frame_wait();
            continue;
        }
        prev_input = 0xFFFF;
        last_ticks = ticks;
    }
    return 0;
}

/* ---------------- titulo e fim de jogo ----------------------- */
static void draw_title(void)
{
    level_no = 1;
    score = 0;
    score100 = 0;
    lives = 3;
    setup_level();
    invuln = 0;
    rect_fast(8, 56, 112, 84, COL_BLUE);
    txt_scale = 3;
    draw_text_c(64, "DIG DUG", COL_RED);
    draw_text_c(62, "DIG DUG", COL_YELLOW);
    txt_scale = 2;
    draw_text_c(82, "MC-1000", COL_GREEN);
    txt_scale = 1;
    blit_sprite(44, 96, 2, 9, spr_pooka, 0);
    blit_sprite(60, 96, 2, 9, spr_digger1, 0);
    blit_sprite(76, 96, 2, 9, spr_fygar, 0);
    draw_text_c(112, "ESCAVE E INFLE", COL_YELLOW);
    draw_text_c(120, "PEDRA ESMAGA - LEGUME 2A", COL_GREEN);
    draw_text_c(128, "MARCELO COELHO SILVA", COL_YELLOW);
    draw_text_c(148, "O P LADOS Q SOBE A DESCE", COL_YELLOW);
    draw_text_c(156, "M SEGURA A BOMBA", COL_GREEN);
}

/* espera o fogo (quem comeca escolhe teclado x joystick) */
static void wait_fire(int title)
{
    static int input, prev;
    prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            if (title)
                control_joystick_mode =
                    input_fire_joy && !input_fire_key;
            return;
        }
        prev = input;
        frame_wait();
        frame_no++;
        if (title && (frame_no & 15) == 0) {
            rect_fast(8, 180, 112, 7, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(181, "M TECLA - FOGO STICK",
                            COL_YELLOW);
        }
    }
}

static void game_over_screen(void)
{
    rect_fast(14, 62, 100, 66, COL_BLUE);
    txt_scale = 2;
    draw_text_c(74, "FIM DE JOGO", COL_RED);
    draw_text_c(72, "FIM DE JOGO", COL_YELLOW);
    txt_scale = 1;
    draw_text(30, 94, "PONTOS", COL_GREEN);
    draw_num(58, 94, score, 6, COL_YELLOW);
    draw_text(30, 114, "RECORDE", COL_GREEN);
    draw_num(62, 114, hi_score, 6, COL_YELLOW);
    draw_text_c(124, "FOGO VOLTA", COL_GREEN);
    wait_fire(0);
}

/* ---------------- modo de jogo e partida --------------------- */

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
    memset((void *)page, 0xFF, 256);    /* musica/shape desligados */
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
        if (score > hi_score) {
            hi_score = score;
            hi100 = score100;
        }
        *(volatile unsigned char *)0x0123 = score100;
        *(volatile unsigned char *)0x0124 = hi100;
        game_over_screen();
    }
    return 0;
}

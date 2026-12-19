/*
 * KUNG-FU MASTER MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do lutador que avanca pelos
 * andares do templo (Kung-Fu Master, Atari 2600/Activision,
 * conjunto MC 1000 Software): rolagem lateral, soco e chute em
 * pe e agachado, chute voador, inimigos que agarram e drenam a
 * energia, arremessadores de facas, anoes, mariposas, chefe no
 * fim de cada andar, energia e relogio, 5 andares em ciclo com
 * dificuldade crescente. Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos, regras numericas e
 * sons sao originais. Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores do conjunto
 * (Freeway/Moon Patrol/Boxing MC-1000, provados no MAME4droid):
 * modo de jogo (gaming mode, TLOAD, pagina 0x0100 reinicializada,
 * placar espelhado, IRQ da ROM nao encadeada, IRQ propria de
 * 368 Hz, dt compensado), rolagem por faixas da VRAM em assembly
 * (passos de 4 px, so a coluna nova da direita), desenho
 * incremental com fundo procedural deterministico, matriz direta
 * pelo AY-3-8910 (reg7 reescrito a cada varredura) e modo de
 * entrada por quem comeca (fogo = joystick, M/espaco = teclado;
 * Q e o "baixo" do joystick 1).
 *
 * VIDEO: CG6 do MC6847, 128x192, 4 cores, VRAM em 0x8000, porta
 * 0x80 = 0x9A (CSS=1: buff/ciano/magenta/laranja). Parede buff,
 * piso e pilares laranja, heroi ciano, inimigos magenta, facas
 * ciano. CG6 e nao RG6/HGR porque a leitura deste jogo e por
 * cor: heroi, agarrador, arremessador, anao, mariposa e chefe
 * precisam se distinguir num relance, e a faca voando tem de
 * saltar da parede; em RG6 (256x192, 2 cores) tudo seria branco
 * sobre preto e o anao se confundiria com o agarrador agachado.
 * Custo declarado do CG6: rolagem em passos de 4 px e sprites
 * mais grossos.
 *
 * CONTROLES (um botao de fogo, como no 2600): esquerda/direita
 * anda, cima salta, baixo agacha, fogo soca; direcao para onde
 * o heroi olha + fogo chuta; baixo+fogo soco agachado;
 * baixo+direcao+fogo chute agachado (rasteira); fogo no ar =
 * chute voador. Agarrado, sacuda esquerda/direita alternando
 * para se soltar.
 */

#include <stdint.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

/* cores CG6 CSS=1: 0 buff (parede) 1 ciano (heroi/facas)
 *                  2 magenta (inimigos) 3 laranja (piso/pele) */
#define C_BUFF 0
#define C_CYAN 1
#define C_MAG  2
#define C_ORG  3

#define HUD_H     26
#define FLOOR_Y   166          /* pes no piso */
#define FLOOR_LEN 1380         /* wx que chama o chefe */
#define CAM_MAX   1332
#define NENEMY    5
#define NPROJ     4

#define EN_GRAB  0
#define EN_KNIFE 1
#define EN_DWARF 2
#define EN_MOTH  3
#define EN_BOSS  4

/* poses do lutador */
#define PO_STAND 0
#define PO_WALK  1
#define PO_CROUCH 2
#define PO_PUNCH 3
#define PO_KICK  4
#define PO_CPUNCH 5
#define PO_CKICK 6
#define PO_JUMP  7
#define PO_FLYKICK 8
#define PO_HURT  9
#define PO_FALL  10
#define PO_GRAB  11
#define PO_POKE  12

static void rect_fast(int x, int y, int w, int h, unsigned char c);
static void shift_band(int y0, int y1);
static void col4(int x, int y, int h, unsigned char c);
static void draw_segs(int x, int y0, int y1,
                      const unsigned char *p) __z88dk_callee;
static void draw_table(int cx, int feet, int f,
                       const signed char *t, int big) __z88dk_callee;

/* rect_fast/shift_band/col4 em assembly, reaproveitados
 * do Freeway v2/Moon Patrol (CG6, VRAM em 0x8000);
 * draw_segs/draw_table em assembly pelo custo do quadro */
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

; _draw_segs(x, y0, y1, p): segmentos {ya,yb,cor} de uma coluna
; de 4 px, recortados a y0..y1, escritos direto na VRAM.
; Custo do quadro: apagar entidades passa por aqui.
_draw_segs:
    push ix
    ld ix,0
    add ix,sp
    ld l,(ix+4)
    ld h,(ix+5)
    ld (segs_p),hl
    ld a,(ix+6)
    ld (segs_y1),a
    ld a,(ix+8)
    ld (segs_y0),a
    ld a,(ix+10)
    ld (segs_x),a
    pop ix
segs_loop:
    ld hl,(segs_p)
    ld a,(hl)
    ld (segs_ya),a
    inc hl
    ld a,(hl)
    or a
    jp z,segs_done
    ld (segs_yb),a
    inc hl
    ld a,(hl)
    ld (segs_c),a
    inc hl
    ld (segs_p),hl
    ld a,(segs_y0)
    ld b,a
    ld a,(segs_yb)
    cp b
    jr c,segs_loop
    jr z,segs_loop
    ld a,(segs_y1)
    ld b,a
    ld a,(segs_ya)
    cp b
    jr nc,segs_loop
    ld a,(segs_ya)
    ld b,a
    ld a,(segs_y0)
    cp b
    jr c,segs_ya_ok
    ld (segs_ya),a
segs_ya_ok:
    ld a,(segs_yb)
    ld b,a
    ld a,(segs_y1)
    cp b
    jr nc,segs_yb_ok
    ld (segs_yb),a
segs_yb_ok:
    ld a,(segs_ya)
    ld b,a
    ld a,(segs_yb)
    cp b
    jr c,segs_loop
    jr z,segs_loop
    ld a,(segs_c)
    call rect_set_pat
    ld a,(rect_pat)
    ld c,a
    ld a,(segs_yb)
    ld hl,segs_ya
    sub (hl)
    ld b,a
    ld a,(segs_ya)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(segs_x)
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld de,32
segs_row:
    ld (hl),c
    add hl,de
    djnz segs_row
    jp segs_loop
segs_done:
    pop de
    ld hl,8
    add hl,sp
    ld sp,hl
    ex de,hl
    jp (hl)
segs_p: dw 0
segs_x: db 0
segs_y0: db 0
segs_y1: db 0
segs_ya: db 0
segs_yb: db 0
segs_c: db 0

; _draw_table(cx, feet, f, t, big): retangulos {dx,dy,w|cor<<5,h}
; espelhados pelo sentido, via span_small do rect_fast.
_draw_table:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)
    ld (dt_big),a
    ld l,(ix+6)
    ld h,(ix+7)
    ld (dt_t),hl
    ld a,(ix+8)
    ld (dt_f),a
    ld l,(ix+10)
    ld h,(ix+11)
    ld (dt_feet),hl
    ld l,(ix+12)
    ld h,(ix+13)
    ld (dt_cx),hl
    pop ix
dt_loop:
    ld hl,(dt_t)
    ld a,(hl)
    ld (dt_dx),a
    inc hl
    ld a,(hl)
    ld (dt_dy),a
    inc hl
    ld a,(hl)
    ld (dt_wc),a
    inc hl
    ld a,(hl)
    ld (dt_h),a
    inc hl
    ld (dt_t),hl
    ld a,(dt_wc)
    and 31
    jp z,dt_done
    ld (span_w),a
    ld a,(dt_wc)
    rlca
    rlca
    rlca
    and 7
    ld e,a
    ld d,0
    ld hl,_d_col
    add hl,de
    ld a,(hl)
    call rect_set_pat
    ld a,(dt_dy)
    ld l,a
    add a,a
    sbc a,a
    ld h,a
    ld a,(dt_big)
    or a
    jr z,dt_dy_ok
    push hl
    sra h
    rr l
    sra h
    rr l
    pop de
    add hl,de
dt_dy_ok:
    ld de,(dt_feet)
    add hl,de
    ld a,l
    ld (span_y),a
    ld a,(dt_h)
    ld b,a
    ld a,(dt_big)
    or a
    jr z,dt_h_ok
    ld a,b
    srl a
    srl a
    add a,b
    ld b,a
dt_h_ok:
    ld a,b
    ld (span_h),a
    ld a,(dt_dx)
    ld l,a
    add a,a
    sbc a,a
    ld h,a
    ld a,(dt_f)
    bit 7,a
    jr nz,dt_left
    ld de,(dt_cx)
    add hl,de
    jr dt_x_ok
dt_left:
    ex de,hl
    ld hl,(dt_cx)
    or a
    sbc hl,de
    ld a,(span_w)
    ld e,a
    ld d,0
    or a
    sbc hl,de
    inc hl
dt_x_ok:
    ld (span_x),hl
    call span_small
    jp dt_loop
dt_done:
    pop de
    ld hl,10
    add hl,sp
    ld sp,hl
    ex de,hl
    jp (hl)
dt_t: dw 0
dt_cx: dw 0
dt_feet: dw 0
dt_f: db 0
dt_big: db 0
dt_dx: db 0
dt_dy: db 0
dt_wc: db 0
dt_h: db 0
#endasm

/* ---------------- fonte 3x5 original --------------------------- */
struct glyph { char ch; unsigned char rows[5]; };
static const struct glyph font[] = {
    {'0', {7,5,5,5,7}}, {'1', {2,6,2,2,7}}, {'2', {7,1,7,4,7}},
    {'3', {7,1,3,1,7}}, {'4', {5,5,7,1,1}}, {'5', {7,4,7,1,7}},
    {'6', {7,4,7,5,7}}, {'7', {7,1,2,2,2}}, {'8', {7,5,7,5,7}},
    {'9', {7,5,7,1,7}},
    {'A', {2,5,7,5,5}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'J', {1,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,5,5,5}}, {'N', {5,6,7,3,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}},
    {'-', {0,0,7,0,0}},
    {0, {0,0,0,0,0}}
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale) __z88dk_callee
{
    static const unsigned char pixmask[4] = {192, 48, 12, 3};
    static const unsigned char pixval[16] = {
        0, 0, 0, 0, 64, 16, 4, 1, 128, 32, 8, 2, 192, 48, 12, 3
    };
    int r, col;
    const struct glyph *g;
    for (; *s; s++) {
        g = font;
        while (g->ch && g->ch != *s) g++;
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++)
                if (g->rows[r] & (4 >> col)) {
                    if (scale == 1) {
                        int px = x + col;
                        unsigned char *p = (unsigned char *)0x8000 +
                            ((y + r) << 5) + (px >> 2);
                        int idx = px & 3;
                        *p = (unsigned char)((*p & ~pixmask[idx]) |
                             pixval[c * 4 + idx]);
                    } else
                        rect_fast(x + col + col, y + r + r, 2, 2, c);
                }
        x += 4 * scale;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c,
                        int scale)
{
    int n = 0;
    while (s[n]) n++;
    draw_text((128 - n * 4 * scale + scale) >> 1, y, s, c, scale);
}

/* placar de 6 digitos: buffer folgado (buf[8]) */
static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c) __z88dk_callee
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

#define AY_MIXER 0x5C
/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08
 * No modo teclado Q salta e A agacha; no modo joystick o mesmo
 * ponto eletrico do Q e o "baixo" do joystick 1 (agacha). */
static unsigned char scan_line(unsigned char latch) __z88dk_fastcall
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
    if (y1 & 0x01) input |= MOVE_DOWN;    /* A: agacha */
    if (y1 & 0x08) input |= MOVE_LEFT;    /* joystick esq ou Y */
    if (y1 & 0x10) input |= MOVE_RIGHT;   /* joystick dir ou 1 */
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou 9 */
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;    /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;   /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||       /* M */
                     (scan_line(0xEF) & 0x08);         /* espaco */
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

/* ---------------- som: efeitos originais no AY ------------------
 * Canal A: tom. Ruido no canal C: golpes. Tabela por efeito:
 * duracao, periodo base, inclinacao, ruido.
 * 1 golpe(vento) 2 acerto 3 dor/dreno 4 faca
 * 5 chefe atingido 6 andar limpo 7 morte 8 salto/soltou
 * 9 chefe surge (tambor) */
static int sfx_frames;
static int sfx_kind;
static const unsigned char sfx_dur[10] =
    {0, 8, 9, 12, 10, 10, 64, 48, 12, 40};
static const int sfx_base[10] =
    {0, 90, 150, 320, 900, 110, 70, 800, 300, 0};
static const signed char sfx_slope[10] =
    {0, 8, 16, 22, -70, 10, 3, -12, -16, 0};
static const unsigned char sfx_noise[10] =
    {0, 9, 11, 8, 0, 12, 0, 10, 0, 12};

static void ay_write(unsigned char reg, unsigned char val)
    __z88dk_callee
{
    z80_outp(0x20, reg);
    z80_outp(0x60, val);
}

static void ay_tone(int period, int vol) __z88dk_callee
{
    ay_write(0, (unsigned char)(period & 0xFF));
    ay_write(1, (unsigned char)((period >> 8) & 0x0F));
    ay_write(8, (unsigned char)vol);
}

static void sound_off(void)
{
    ay_tone(0, 0);
    ay_write(9, 0);
    ay_write(6, 16);
    ay_write(10, 0);
    sfx_frames = 0;
}

static void sfx_start(int kind) __z88dk_fastcall
{
    int k = kind;
    sfx_kind = k;
    sfx_frames = sfx_dur[k];
}

static void sfx_tick(int dt) __z88dk_fastcall
{
    int period = 0, noise = 0, k = sfx_kind;
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames > 0) {
            period = sfx_base[k] + sfx_slope[k] * sfx_frames;
            noise = sfx_noise[k];
        }
    }
    ay_tone(period, period ? 11 : 0);
    ay_write(6, 9);
    ay_write(10, (unsigned char)noise);
}

/* ---------------- estado exposto (smoke test le pelo .map) ----- */
unsigned int score;
int lives;
int floor_no;               /* andar 1..5 */
int loop_no;                /* volta, a partir de 1 */
int energy;                 /* 0..100 */
int time_left;              /* segundos */
int hero_x;                 /* x do heroi na tela */
int hero_wx;                /* x do heroi no andar */
int hero_wx16;              /* idem, /16 px (smoke posiciona) */
int cam_x;                  /* camera (rolagem) */
int kills;
int punches, kicks, crouch_attacks, flykicks, jumps;
int grabs, escapes;         /* vezes agarrado / que se soltou */
int knives_thrown;
int dwarfs_seen, moths_seen;
int boss_active, boss_hp, boss_x;
int floors_cleared, deaths;
int enemy_count;
int grabbed;                /* heroi agarrado agora */
int spawn_timer;
int force_spawn;            /* gancho do smoke: -1 nada, senao tipo */

static unsigned int hi_score;
static unsigned int rng;
static int frame_no;
static int banner_t;        /* passos restantes do aviso */

static int rnd(int n) __z88dk_fastcall
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)(rng % (unsigned int)n);
}

static int iabs(int v) __z88dk_fastcall
{
    return v < 0 ? -v : v;
}

/* ---------------- fundo do templo (procedural) ------------------
 * Deterministico pelo x do mundo (wx = cam_x + x da tela):
 * viga magenta no topo, parede buff com pilares laranja a cada
 * 64 px, janelas ciano com moldura magenta, rodape magenta e
 * piso de tabuas laranja. Segmentos minimos sem sobreposicao
 * por classe de coluna (apagar entidade e o custo do quadro).
 * Apagar entidade = repintar as colunas da caixa; rolar =
 * deslocar a faixa e desenhar so a coluna nova da direita. */
/* segmentos {ya,yb,cor} sem sobreposicao, por classe de coluna:
 * parede lisa, pilar, moldura de janela, vidro, piso, junta */
static const unsigned char bg_plain[] = {
    26,34,C_MAG, 34,36,C_ORG, 36,158,C_BUFF, 0,0,0
};
static const unsigned char bg_pillar[] = {
    26,34,C_MAG, 34,36,C_ORG, 36,42,C_MAG, 42,146,C_ORG,
    146,158,C_MAG, 0,0,0
};
static const unsigned char bg_winframe[] = {
    26,34,C_MAG, 34,36,C_ORG, 36,50,C_BUFF, 50,90,C_MAG,
    90,158,C_BUFF, 0,0,0
};
static const unsigned char bg_winglass[] = {
    26,34,C_MAG, 34,36,C_ORG, 36,50,C_BUFF, 50,54,C_MAG,
    54,86,C_CYAN, 86,90,C_MAG,
    90,158,C_BUFF, 0,0,0
};
static const unsigned char bg_floor[] = {
    158,167,C_MAG, 167,176,C_ORG, 176,177,C_MAG, 177,192,C_ORG,
    0,0,0
};
static const unsigned char bg_seam[] = {
    158,192,C_MAG, 0,0,0
};

static void draw_column_range(int x, int y0, int y1) __z88dk_callee
{
    int wx = cam_x + x;
    int m = wx & 63;
    const unsigned char *wall;
    if (m < 8)
        wall = bg_pillar;
    else if (m >= 28 && m < 40)
        wall = bg_winglass;
    else if (m >= 24 && m < 44)
        wall = bg_winframe;
    else
        wall = bg_plain;
    draw_segs(x, y0, y1, wall);
    draw_segs(x, y0, y1, (wx & 31) == 0 ? bg_seam : bg_floor);
}

static void draw_background(void)
{
    int x;
    for (x = 0; x < 128; x += 4)
        draw_column_range(x, HUD_H, 192);
}

/* repinta o fundo procedural numa caixa (apaga entidade/aviso) */
static void erase_box(int x, int y, int w, int h) __z88dk_callee
{
    int cx;
    if (x < 0) { w += x; x = 0; }
    if (x + w > 128) w = 128 - x;
    if (w <= 0)
        return;
    for (cx = x & ~3; cx < x + w; cx += 4)
        draw_column_range(cx, y, y + h);
}

/* rola a faixa do templo ate a camera alvo (passos de 4 px);
 * salto grande (reinicio) redesenha o fundo inteiro */
static void scroll_to(int target) __z88dk_fastcall
{
    if (target < 0) target = 0;
    if (target > CAM_MAX) target = CAM_MAX;
    target &= ~3;
    if (target < cam_x || target - cam_x > 64) {
        cam_x = target;
        draw_background();
        return;
    }
    while (cam_x < target) {
        cam_x += 4;
        shift_band(HUD_H, 192);
        draw_column_range(124, HUD_H, 192);
    }
}

/* ---------------- HUD -------------------------------------------
 * Rotulos desenhados uma vez (force); depois so o campo que
 * mudou e redesenhado (tempo, placar, forca, vidas, chefe). */
static int hud_score, hud_energy, hud_time, hud_lives, hud_boss;

static void draw_hud(int force) __z88dk_fastcall
{
    if (force) {
        rect_fast(0, 0, 128, HUD_H, C_MAG);
        rect_fast(0, HUD_H - 1, 128, 1, C_ORG);
        hud_score = hud_energy = hud_time = hud_lives = -1;
        hud_boss = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        rect_fast(28, 2, 24, 5, C_MAG);
        draw_num(28, 2, score, 6, C_BUFF);
        *(volatile unsigned char *)0x0123 =
            (unsigned char)(score / 100 > 255 ? 255 : score / 100);
        *(volatile unsigned char *)0x0124 =
            (unsigned char)(hi_score / 100 > 255 ? 255 : hi_score / 100);
    }
    if (energy != hud_energy) {
        hud_energy = energy;
        rect_fast(34, 9, 44, 5, C_MAG);
        if (energy > 0)
            rect_fast(34, 9, (energy >> 1) - (energy >> 4), 5,
                      energy > 25 ? C_CYAN : C_ORG);
    }
    if (time_left != hud_time) {
        hud_time = time_left;
        rect_fast(116, 9, 12, 5, C_MAG);
        draw_num(116, 9, (unsigned int)time_left, 3,
                 time_left > 10 ? C_BUFF : C_ORG);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(26, 17, 4, 5, C_MAG);
        draw_num(26, 17, (unsigned int)lives, 1, C_CYAN);
    }
    if (boss_active) {
        if (boss_hp != hud_boss) {
            int mx = 12 + floor_no * 4 + (loop_no - 1) * 6;
            hud_boss = boss_hp;
            rect_fast(60, 17, 64, 5, C_MAG);
            rect_fast(84, 17, 40, 5, C_MAG);
            if (boss_hp > 0)
                rect_fast(84, 17, boss_hp * 40 / mx, 5, C_ORG);
        }
    } else if (hud_boss != -1) {
        hud_boss = -1;
        rect_fast(60, 17, 64, 5, C_MAG);
    }
}

/* ---------------- desenho dos lutadores --------------------------
 * Tabelas de retangulos {dx,dy,w|cor<<5,h} relativos aos pes,
 * espelhadas pelo sentido. Cor: 0 roupa, 1 detalhe, 2 pele,
 * 3 cabelo, 4 ciano fixo (faca/barba). Desenhos originais. */
static const signed char pose_stand[] = {
    -3,-44,71,7, -3,-44,103,2, -3,-42,39,1, -4,-37,9,14,
    -4,-25,41,3, -5,-22,11,22, 4,-35,4,11,
    -8,-35,4,11, -8,-27,68,3,
    0,0,0,0};
static const signed char pose_crouch[] = {
    -3,-31,71,7, -3,-31,103,2, -3,-29,39,1, -5,-24,10,10,
    -5,-16,42,2, -8,-14,7,6, 2,-14,7,6, -8,-8,4,10,
    5,-8,4,10, 4,-22,4,11, -8,-22,4,11,
    -8,-14,68,3,
    0,0,0,0};
static const signed char pose_punch[] = {
    -3,-44,71,7, -3,-44,103,2, -3,-42,39,1, -4,-37,9,14,
    -4,-25,41,3, -5,-22,11,22, 4,-35,11,4,
    14,-35,68,4, -8,-35,4,9,
    0,0,0,0};
static const signed char pose_kick[] = {
    -3,-44,71,7, -3,-44,103,2, -3,-42,39,1, -4,-37,9,14,
    -4,-25,41,3, 3,-22,15,5, 17,-22,68,3, -4,-22,5,22,
    4,-35,4,11, -8,-35,4,11, -8,-27,68,3,
    0,0,0,0};
static const signed char pose_cpunch[] = {
    -3,-31,71,7, -3,-31,103,2, -3,-29,39,1, -5,-24,10,10,
    -5,-16,42,2, -8,-14,7,6, 2,-14,7,6, -8,-8,4,10,
    5,-8,4,10, 4,-21,11,4, 14,-21,68,4, -8,-21,4,8,
    0,0,0,0};
static const signed char pose_ckick[] = {
    -3,-31,71,7, -3,-31,103,2, -3,-29,39,1, -5,-24,10,10,
    -5,-16,42,2, 4,-7,15,5, 18,-7,68,3, -7,-14,6,16,
    4,-22,4,11, -8,-22,4,11, -8,-14,68,3,
    0,0,0,0};
static const signed char pose_flykick[] = {
    -3,-44,71,7, -3,-44,103,2, -3,-42,39,1, -4,-37,9,14,
    -4,-25,41,3, 3,-28,16,5, 18,-28,68,3, -6,-22,6,5,
    -8,-18,4,6, 4,-35,4,11, -8,-35,4,11,
    -8,-27,68,3,
    0,0,0,0};
static const signed char pose_fall[] = {
    -16,-6,26,6, 10,-8,71,7, 10,-8,103,2, -4,-7,36,7,
    -20,-4,69,3,
    0,0,0,0};
static const signed char *pose_tab[13] = {
    pose_stand, pose_stand, pose_crouch, pose_punch, pose_kick,
    pose_cpunch, pose_ckick, pose_stand, pose_flykick, pose_stand,
    pose_fall, pose_stand, pose_punch
};
static const signed char dwarf_stand[] = {
    -3,-24,71,7, -3,-24,103,2, -4,-17,9,8,
    -4,-11,41,2, -4,-9,4,9, 1,-9,4,9, 4,-16,3,7,
    -7,-16,3,7,
    0,0,0,0};
static const signed char moth_tab[] = {
    -11,-9,42,6, 2,-9,42,6, -9,2,40,4, 2,2,40,4,
    -2,-5,5,12,
    0,0,0,0};

static unsigned char d_col[5];

static void draw_fighter(int cx, int feet, int f, unsigned char gi,
                         unsigned char accent, int pose, int big) __z88dk_callee
{
    d_col[0] = gi;
    d_col[1] = accent;
    d_col[3] = C_MAG;
    draw_table(cx, feet, f, pose_tab[pose], big);
}

/* ---------------- entidades -------------------------------------- */
struct enemy {
    unsigned char on, type;
    int state;          /* 0 anda 1 cai 2 agarra 3 golpe do chefe */
    int wx16, y;        /* posicao no andar (/16) e y (mariposa) */
    int hp, timer;
};
static struct enemy enemies[NENEMY];

struct proj {
    unsigned char on, kind;  /* 0 faca 1 bumerangue 2 fogo */
    int x16, y, vx, timer;
};
static struct proj projs[NPROJ];

static int hero_y16, hero_vy, hero_vx;
static int hero_facing, hero_air, hero_pose;
static int attack_kind;     /* 0 nada 1 soco 2 chute 3 soco agach.
                               4 rasteira 5 chute voador */
static int attack_t, attack_hit;
static int hero_invuln;
static struct enemy *grab_e;
static int wiggle_count, wiggle_last, drain_t;
static int spawn_count, clear_t, time_steps;
static struct enemy *boss_e;


static void show_banner(const char *txt) __z88dk_fastcall;

static void clear_entities(void)
{
    struct enemy *e;
    struct proj *p;
    for (e = enemies; e < enemies + NENEMY; e++)
        e->on = 0;
    for (p = projs; p < projs + NPROJ; p++)
        p->on = 0;
    enemy_count = 0;
    boss_e = 0;
    grabbed = 0;
    grab_e = 0;
}

static void spawn_enemy(int type, int wx, int hp) __z88dk_callee
{
    struct enemy *e;
    for (e = enemies; e < enemies + NENEMY; e++)
        if (!e->on) {
            e->on = 1;
            e->type = (unsigned char)type;
            e->state = 0;
            e->wx16 = wx << 4;
            e->y = FLOOR_Y - 38;
            e->hp = hp;
            e->timer = 50 + rnd(60);
            if (type == EN_DWARF) dwarfs_seen++;
            if (type == EN_MOTH) moths_seen++;
            if (type == EN_BOSS) boss_e = e;
            return;
        }
}

static void maybe_spawn(void)
{
    int type, roll, wx, t0, t1, t2;
    if (boss_active || clear_t > 0)
        return;
    if (spawn_timer > 0) {
        spawn_timer--;
        return;
    }
    if (enemy_count >= (floor_no >= 3 ? 4 : 3)) {
        spawn_timer = 30;
        return;
    }
    if (force_spawn >= 0) {
        type = force_spawn;
        force_spawn = -1;
    } else if (floor_no == 1 && loop_no == 1 && spawn_count < 4) {
        /* primeiros encontros apresentam os quatro tipos,
         * na ordem do enum: agarrador, faca, anao, mariposa */
        type = spawn_count;
    } else {
        /* mistura por andar: mais anao/mariposa nos altos */
        t0 = floor_no == 1 ? 65 : floor_no == 2 ? 45 : 38;
        t1 = floor_no == 1 ? 100 : floor_no == 2 ? 65 : 58;
        t2 = floor_no == 2 ? 85 : 80;
        roll = rnd(100);
        if (roll < t0) type = EN_GRAB;
        else if (roll < t1) type = EN_KNIFE;
        else if (roll < t2) type = EN_DWARF;
        else type = EN_MOTH;
    }
    wx = cam_x + 142;
    if (cam_x > 120 && rnd(100) < 20)
        wx = cam_x - 16;                /* vem por tras */
    if (wx > FLOOR_LEN + 20)
        wx = FLOOR_LEN + 20;
    spawn_enemy(type, wx, type == EN_KNIFE ? 2 : 1);
    spawn_count++;
    spawn_timer = 150 - floor_no * 10 - (loop_no - 1) * 18
                  - rnd(50);
    if (spawn_timer < 55) spawn_timer = 55;
}

static void throw_proj(int kind, int wx, int y, int vx) __z88dk_callee
{
    struct proj *p;
    for (p = projs; p < projs + NPROJ; p++)
        if (!p->on) {
            p->on = 1;
            p->kind = (unsigned char)kind;
            p->timer = 0;
            p->x16 = wx << 4;
            p->y = y;
            p->vx = vx;
            if (kind == 0) knives_thrown++;
            sfx_start(4);
            return;
        }
}

/* ---------------- apagar / desenhar entidades -------------------- */
static void erase_entities(void)
{
    struct enemy *e;
    struct proj *p;
    int feet = hero_y16 >> 4;
    /* apaga pela posicao atual (a camera ainda nao rolou),
     * caixa justa por pose/tipo */
    if (hero_pose == PO_FALL)
        erase_box(hero_x - 22, feet - 10, 46, 12);
    else if (hero_pose == PO_CROUCH || hero_pose == PO_CPUNCH ||
             hero_pose == PO_CKICK)
        erase_box(hero_x - 18, feet - 34, 36, 36);
    else if (hero_pose == PO_PUNCH || hero_pose == PO_KICK ||
             hero_pose == PO_FLYKICK)
        erase_box(hero_x - 18, feet - 46, 36, 48);
    else
        erase_box(hero_x - 12, feet - 46, 24, 48);
    for (e = enemies; e < enemies + NENEMY; e++)
        if (e->on) {
            int sx = (e->wx16 >> 4) - cam_x;
            if (e->type == EN_MOTH)
                erase_box(sx - 12, e->y - 10, 24, 20);
            else if (e->type == EN_DWARF)
                erase_box(sx - 12, FLOOR_Y - 26, 24, 28);
            else if (e->type == EN_BOSS)
                erase_box(sx - 18, FLOOR_Y - 58, 48, 60);
            else if (e->state == 1)
                erase_box(sx - 22, FLOOR_Y - 10, 46, 12);
            else
                erase_box(sx - 18, FLOOR_Y - 46, 36, 48);
        }
    for (p = projs; p < projs + NPROJ; p++)
        if (p->on)
            erase_box((p->x16 >> 4) - cam_x - 2, p->y - 3, 14, 9);
}

static void draw_entities(void)
{
    struct enemy *e;
    struct proj *p;
    int sx, pose, phase;
    phase = (frame_no >> 3) & 1;
    for (e = enemies; e < enemies + NENEMY; e++) {
        if (!e->on)
            continue;
        sx = (e->wx16 >> 4) - cam_x;
        if (sx < -30 || sx > 158)
            continue;
        if (e->type == EN_MOTH) {
            d_col[0] = C_MAG;
            d_col[1] = C_ORG;
            draw_table(sx, e->y + (e->state == 1 ||
                       !((frame_no >> 2) & 1) ? 4 : 0),
                       1, moth_tab, 0);
        } else if (e->type == EN_DWARF) {
            d_col[0] = C_MAG;
            d_col[1] = C_ORG;
            d_col[2] = C_ORG;
            d_col[3] = C_CYAN;          /* chapeu */
            d_col[4] = C_BUFF;
            draw_table(sx, FLOOR_Y, sx < hero_x ? 1 : -1,
                       dwarf_stand, 0);
        } else {
            unsigned char gi = e->type == EN_BOSS &&
                               floor_no == 5 ? C_ORG : C_MAG;
            unsigned char accent = e->type == EN_GRAB ?
                                   C_ORG : C_CYAN;
            if (e->state == 1)
                pose = PO_FALL;
            else if (e->state == 2)
                pose = PO_GRAB;
            else if (e->state == 3)
                pose = e->timer > 8 ? PO_HURT :
                       (floor_no == 1 ? PO_POKE : PO_PUNCH);
            else if (e->type == EN_KNIFE && e->timer < 12)
                pose = PO_HURT;         /* braco recuado c/ faca */
            else
                pose = phase ? PO_WALK : PO_STAND;
            draw_fighter(sx, FLOOR_Y, sx < hero_x ? 1 : -1,
                         gi, accent, pose, e->type == EN_BOSS);
            if (pose == PO_POKE)
                rect_fast(sx + (sx < hero_x ? 4 : -29),
                          FLOOR_Y - 42, 26, 3, C_ORG);
        }
    }
    for (p = projs; p < projs + NPROJ; p++) {
        if (!p->on)
            continue;
        sx = (p->x16 >> 4) - cam_x;
        if (p->kind == 0) {             /* faca */
            rect_fast(sx, p->y, 8, 2, C_CYAN);
            rect_fast(sx + (p->vx > 0 ? 0 : 6), p->y, 2, 2, C_MAG);
        } else if (p->kind == 1) {      /* bumerangue girando */
            if ((frame_no >> 1) & 1)
                rect_fast(sx, p->y - 3, 3, 8, C_ORG);
            else
                rect_fast(sx - 3, p->y, 9, 3, C_ORG);
        } else {                        /* bola de fogo */
            rect_fast(sx, p->y - 2, 7, 5, C_ORG);
            rect_fast(sx + 2, p->y - 1, 3, 3, C_MAG);
        }
    }
    /* heroi por cima de todos */
    if (hero_invuln == 0 || (frame_no & 4) || grabbed)
        draw_fighter(hero_x + (grabbed && (frame_no & 2) ? 1 : 0),
                     hero_y16 >> 4, hero_facing,
                     C_CYAN, C_ORG, hero_pose, 0);
}

/* ---------------- combate ---------------------------------------- */
static void hurt_hero(int dmg, int from_wx) __z88dk_callee
{
    if (hero_invuln > 0 || clear_t > 0)
        return;
    energy -= dmg;
    if (energy < 0) energy = 0;
    hero_invuln = 36;
    hero_vx = hero_wx < from_wx ? -14 : 14;
    sfx_start(3);
}

static void kill_enemy(struct enemy *e) __z88dk_fastcall
{
    e->state = 1;
    e->timer = 20;
    kills++;
    if (e->type == EN_BOSS) {
        score += 1500U + (unsigned int)floor_no * 500U;
        boss_hp = 0;
        clear_t = 45;
        sfx_start(6);
    } else {
        score += e->type == EN_DWARF ? 300U :
                 e->type == EN_GRAB ? 100U : 200U;
        sfx_start(2);
    }
    if (grabbed && grab_e == e) {
        grabbed = 0;
        grab_e = 0;
    }
}

static void start_grab(struct enemy *e) __z88dk_fastcall
{
    e->state = 2;
    grabbed = 1;
    grab_e = e;
    wiggle_count = 0;
    wiggle_last = 0;
    drain_t = 0;
    grabs++;
    sfx_start(3);
}

static void resolve_attack(void)
{
    int k = attack_kind, reach, dmg, dx;
    struct enemy *e;
    if (k == 0 || attack_hit)
        return;
    /* janela ativa: socos cedo, chutes tarde, voador sempre */
    if (k == 1 || k == 3) {
        if (attack_t < 3 || attack_t > 7) return;
    } else if (k != 5) {
        if (attack_t < 5 || attack_t > 11) return;
    }
    reach = k == 1 ? 16 : k == 3 ? 14 : k == 5 ? 18 : 20;
    dmg = k == 5 ? 2 : (k & 1) ? 1 : 2;
    for (e = enemies; e < enemies + NENEMY; e++) {
        if (!e->on || e->state == 1)
            continue;
        dx = (e->wx16 >> 4) - hero_wx;
        if (hero_facing > 0) {
            if (dx < -4 || dx > reach + 8) continue;
        } else {
            if (dx > 4 || dx < -reach - 8) continue;
        }
        /* altura importa: soco em pe passa sobre o anao;
         * golpe agachado nao pega a mariposa */
        if (e->type == EN_DWARF && (k == 1 || k == 2))
            continue;
        if (e->type == EN_MOTH &&
            ((k == 3 || k == 4) ||
             iabs(e->y - ((hero_y16 >> 4) - 34)) > 22))
            continue;
        e->hp -= dmg;
        attack_hit = 1;
        e->wx16 += hero_facing * (e->type == EN_BOSS ? 20 : 90);
        if (e->type == EN_BOSS) {
            boss_hp = e->hp > 0 ? e->hp : 0;
            sfx_start(5);
        } else {
            if (e->state == 2) {        /* soltou o heroi */
                e->state = 0;
                grabbed = 0;
                grab_e = 0;
            }
            sfx_start(2);
        }
        if (e->hp <= 0)
            kill_enemy(e);
        break;                          /* um alvo por golpe */
    }
}

static void start_attack(int kind)
{
    attack_kind = kind;
    attack_hit = 0;
    attack_t = kind == 5 ? 30 : (kind & 1) ? 10 : 16;
    if (kind == 5)
        flykicks++;
    else {
        if (kind & 1) punches++;
        else kicks++;
        if (kind > 2) crouch_attacks++;
    }
    sfx_start(1);
}

/* ---------------- um passo de jogo (~1/30 s) ---------------------
 * Devolve 0 normal, 1 heroi morreu, 2 andar limpo. */
static int update_step(int input, int up_edge, int fire_edge)
{
    int i, toward, dir, crouch = 0;
    struct enemy *e;

    if (clear_t == 0 && ++time_steps >= 30) {
        time_steps = 0;
        if (time_left > 0)
            time_left--;
    }
    if (hero_invuln > 0) hero_invuln--;

    maybe_spawn();
    if (!boss_active && clear_t == 0 && hero_wx >= FLOOR_LEN) {
        clear_entities();               /* chefe luta sozinho */
        spawn_enemy(EN_BOSS, FLOOR_LEN + 60,
                    12 + floor_no * 4 + (loop_no - 1) * 6);
        boss_active = 1;
        boss_hp = boss_e->hp;
        show_banner("CHEFE");
        sfx_start(9);
    }

    /* ----- heroi ----- */
    dir = 0;
    if (input & MOVE_LEFT) dir = -1;
    if (input & MOVE_RIGHT) dir = 1;
    toward = dir != 0 && dir == hero_facing;

    if (grabbed) {
        /* sacudir esquerda/direita alternando para se soltar */
        hero_pose = PO_HURT;
        if (dir != 0 && dir != wiggle_last) {
            wiggle_last = dir;
            if (++wiggle_count >= 6) {
                e = grab_e;
                e->state = 0;
                e->wx16 += (hero_wx < (e->wx16 >> 4) ? 1 : -1)
                           * 160;
                e->timer = 40;
                grabbed = 0;
                grab_e = 0;
                escapes++;
                hero_invuln = 40;
                sfx_start(8);
            }
        }
        if (++drain_t >= 16) {          /* dreno de energia */
            drain_t = 0;
            energy -= grab_e->type == EN_BOSS ? 3 : 2;
            if (energy < 0) energy = 0;
            sfx_start(3);
        }
    } else if (clear_t > 0) {
        hero_pose = PO_STAND;
    } else {
        if (attack_t > 0 && --attack_t == 0 && attack_kind != 5)
            attack_kind = 0;
        if (fire_edge && attack_kind == 0)
            start_attack(hero_air ? 5 :        /* chute voador */
                         (input & MOVE_DOWN) ? (toward ? 4 : 3) :
                         (toward ? 2 : 1));
        crouch = !hero_air && attack_kind == 0 &&
                      (input & MOVE_DOWN) ? 1 : 0;
        if (up_edge && !hero_air && attack_kind == 0 &&
            !crouch) {
            hero_air = 1;
            hero_vy = -76;
            jumps++;
            sfx_start(8);
        }
        if (!hero_air && attack_kind == 0 && !crouch &&
            dir != 0) {
            hero_facing = dir;
            hero_wx16 += dir * 26;      /* ~1,6 px/passo */
            hero_pose = (frame_no >> 3) & 1 ? PO_WALK : PO_STAND;
        } else if (hero_air) {
            if (attack_kind == 5)
                hero_wx16 += hero_facing * 34;
            else if (dir != 0)
                hero_wx16 += dir * 18;
            hero_pose = attack_kind == 5 ? PO_FLYKICK : PO_JUMP;
        } else if (attack_kind != 0)
            hero_pose = attack_kind == 5 ? PO_FLYKICK :
                        attack_kind + 2;
        else if (crouch)
            hero_pose = PO_CROUCH;
        else
            hero_pose = hero_invuln > 26 ? PO_HURT : PO_STAND;
        if (hero_vx != 0 && !hero_air) {    /* empurrao sofrido */
            hero_wx16 += hero_vx;
            hero_vx += hero_vx > 0 ? -2 : 2;
            if (iabs(hero_vx) < 2) hero_vx = 0;
        }
    }
    if (hero_air) {
        hero_y16 += hero_vy;
        hero_vy += 6;
        if (hero_y16 >= (FLOOR_Y << 4)) {
            hero_y16 = FLOOR_Y << 4;
            hero_air = 0;
            hero_vy = 0;
            if (attack_kind == 5) {
                attack_kind = 0;
                attack_t = 0;
            }
        }
    }
    hero_wx = hero_wx16 >> 4;
    if (hero_wx < cam_x + 12) hero_wx = cam_x + 12;
    if (hero_wx > cam_x + 116) hero_wx = cam_x + 116;
    hero_wx16 = hero_wx << 4;
    resolve_attack();

    /* ----- inimigos ----- */
    enemy_count = 0;
    boss_x = -999;
    for (e = enemies; e < enemies + NENEMY; e++) {
        int ewx, dx, speed;
        if (!e->on)
            continue;
        ewx = e->wx16 >> 4;
        dx = hero_wx - ewx;
        if (e->state == 1) {            /* caindo */
            e->timer--;
            if (e->type == EN_MOTH && e->y < FLOOR_Y - 6)
                e->y += 3;
            if (e->timer <= 0)
                e->on = 0;
            continue;
        }
        enemy_count++;
        if (e->type == EN_BOSS)
            boss_x = ewx - cam_x;
        if (e->type != EN_BOSS &&
            (ewx < cam_x - 60 || ewx > cam_x + 220)) {
            e->on = 0;                  /* ficou para tras */
            continue;
        }
        if (e->state == 2) {            /* agarrando o heroi */
            e->wx16 = (hero_wx + (dx >= 0 ? -11 : 11)) << 4;
            continue;
        }
        if (clear_t > 0)
            continue;
        speed = 12 + loop_no * 2 + floor_no;
        if (e->type == EN_GRAB || e->type == EN_DWARF) {
            int sp = e->type == EN_DWARF ? speed + 7 : speed;
            if (iabs(dx) <= 11 && !hero_air && !grabbed &&
                hero_invuln == 0)
                start_grab(e);          /* agarra (anao: a perna) */
            else if (iabs(dx) > 9)
                e->wx16 += dx > 0 ? sp : -sp;
        } else if (e->type == EN_KNIFE) {
            if (e->timer > 0) e->timer--;
            if (iabs(dx) > 82)
                e->wx16 += dx > 0 ? speed - 4 : -speed + 4;
            else if (e->timer == 0 && !grabbed) {
                throw_proj(0, ewx, FLOOR_Y - 30,
                           dx > 0 ? 52 : -52);
                e->timer = 105 - floor_no * 6 - loop_no * 5
                           + rnd(40);
                if (e->timer < 45) e->timer = 45;
            }
        } else if (e->type == EN_MOTH) {
            e->wx16 += dx > 0 ? speed + 5 : -speed - 5;
            if (iabs(dx) <= 9 &&
                iabs(e->y - ((hero_y16 >> 4) - 30)) <= 16 &&
                hero_invuln == 0) {
                hurt_hero(6, ewx);
                e->hp = 0;
                kill_enemy(e);          /* morre no impacto */
            }
        } else {                        /* chefe do andar */
            int fl = fl;
            if (e->timer > 0) e->timer--;
            if (e->state == 3) {        /* golpe em curso */
                if (e->timer == 8 && !hero_air && !grabbed &&
                    iabs(dx) <= (fl == 1 ? 38 : 24))
                    hurt_hero(fl == 3 ? 14 : 10, ewx);
                if (e->timer <= 0) {
                    e->state = 0;
                    e->timer = fl == 5 ? 34 : 55;
                }
            } else if ((fl == 2 || fl == 4) &&
                       e->timer == 0 && iabs(dx) > 32 &&
                       iabs(dx) < 115) {
                /* bumerangue (2) ou bola de fogo (4) */
                throw_proj(fl == 2 ? 1 : 2, ewx,
                           FLOOR_Y - 31, dx > 0 ? 42 : -42);
                e->timer = fl == 2 ? 95 : 85;
            } else if (e->timer == 0 && !grabbed &&
                       iabs(dx) <= (fl == 1 ? 34 : 20)) {
                if (fl == 3 && iabs(dx) <= 12 &&
                    !hero_air && hero_invuln == 0 &&
                    rnd(100) < 45)
                    start_grab(e);      /* gigante agarra */
                else {
                    e->state = 3;
                    e->timer = 16;
                }
            } else if (iabs(dx) > 16) {
                int bs = speed + (fl == 5 ? 6 : 0);
                e->wx16 += dx > 0 ? bs : -bs;
            }
        }
    }

    /* ----- projeteis ----- */
    {
        struct proj *p;
        for (p = projs; p < projs + NPROJ; p++) {
        int pwx, feet, top;
        if (!p->on)
            continue;
        p->x16 += p->vx;
        pwx = p->x16 >> 4;
        if (pwx < cam_x - 20 || pwx > cam_x + 150) {
            p->on = 0;
            continue;
        }
        feet = hero_y16 >> 4;
        top = crouch || attack_kind == 3 || attack_kind == 4 ?
              feet - 28 : feet - 42;
        if (hero_invuln == 0 && !grabbed && clear_t == 0 &&
            iabs(pwx - hero_wx) <= 7 &&
            p->y >= top && p->y <= feet - 4) {
            hurt_hero(p->kind == 0 ? 8 : 10, pwx);
            p->on = 0;
        }
        }
    }

    hero_x = hero_wx - cam_x;
    if (clear_t > 0) {
        if (--clear_t == 0)
            return 2;
        return 0;
    }
    if (energy <= 0 || time_left <= 0)
        return 1;
    return 0;
}

/* ---------------- partida ---------------------------------------- */
static void show_banner(const char *txt) __z88dk_fastcall
{
    rect_fast(14, 58, 100, 15, C_MAG);
    rect_fast(14, 58, 100, 1, C_ORG);
    rect_fast(14, 72, 100, 1, C_ORG);
    draw_text_c(63, txt, C_BUFF, 1);
    banner_t = 80;
}

static void setup_floor(void)
{
    static char buf[] = "VOLTA1 ANDAR1";
    clear_entities();
    cam_x = 0;
    hero_wx16 = 40 << 4;
    hero_wx = hero_x = 40;
    hero_y16 = FLOOR_Y << 4;
    hero_vy = hero_vx = hero_air = 0;
    attack_kind = attack_t = time_steps = 0;
    hero_facing = 1;
    hero_pose = PO_STAND;
    hero_invuln = 30;
    energy = 100;
    time_left = 80 + floor_no * 10 - (loop_no - 1) * 5;
    if (time_left < 60) time_left = 60;
    boss_active = boss_hp = clear_t = spawn_count = 0;
    boss_x = -999;
    spawn_timer = 45;
    draw_background();
    draw_hud(1);
    buf[5] = (char)('0' + loop_no);
    buf[12] = (char)('0' + floor_no);
    show_banner(buf);
}

static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;

    score = 0;
    lives = 3;
    floor_no = loop_no = 1;
    kills = punches = kicks = crouch_attacks = flykicks = 0;
    jumps = grabs = escapes = knives_thrown = 0;
    dwarfs_seen = moths_seen = floors_cleared = deaths = 0;
    force_spawn = -1;
    rng ^= ticks | 1U;
    setup_floor();

    while (lives > 0) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 3) dt = 3;
        frame_no++;
        input = read_input();
        erase_entities();
        for (step = 0; step < dt && result == 0; step++) {
            int up_edge = step == 0 &&
                (input & MOVE_UP) && !(prev_input & MOVE_UP);
            int fire_edge = step == 0 &&
                (input & MOVE_FIRE) && !(prev_input & MOVE_FIRE);
            result = update_step(input, up_edge, fire_edge);
        }
        prev_input = input;
        scroll_to(hero_wx - 56);
        hero_x = hero_wx - cam_x;
        draw_entities();
        if (banner_t > 0 && (banner_t -= dt) <= 0) {
            erase_entities();
            erase_box(4, 58, 120, 15);
            draw_entities();
        }
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();

        if (result == 1) {              /* morreu */
            lives--;
            deaths++;
            grabbed = 0;
            sfx_start(7);
            if (lives <= 0)
                return 0;
            setup_floor();              /* recomeca o andar */
            prev_input = 0xFFFF;
            last_ticks = ticks;
        } else if (result == 2) {       /* andar limpo */
            floors_cleared++;
            score += (unsigned int)(time_left * 10 + energy * 5);
            if (++floor_no > 5) {
                floor_no = 1;
                loop_no++;
            }
            setup_floor();
            prev_input = 0xFFFF;
            last_ticks = ticks;
        }
    }
    return 0;
}

/* ---------------- titulo e fim de jogo --------------------------- */
static void draw_title(void)
{
    score = 0; lives = 3; floor_no = loop_no = 1;
    energy = 100; time_left = 90;
    cam_x = 0;
    hero_wx = hero_x = 34;
    hero_y16 = FLOOR_Y << 4;
    hero_facing = 1;
    hero_pose = PO_PUNCH;
    hero_invuln = grabbed = boss_active = 0;
    clear_entities();
    frame_no = 8;
    draw_background();
    draw_hud(1);
    draw_text_c(30, "KUNG-FU", C_CYAN, 2);
    draw_text_c(44, "MASTER", C_CYAN, 2);
    draw_text_c(99, "O P ANDA  Q SALTA  A AGACHA", C_MAG, 1);
    draw_text_c(107, "M SOCO  DIR M CHUTE", C_MAG, 1);
    draw_text_c(117, "MARCELO COELHO SILVA", C_MAG, 1);
    draw_fighter(34, FLOOR_Y, 1, C_CYAN, C_ORG, PO_PUNCH, 0);
    draw_fighter(92, FLOOR_Y, -1, C_MAG, C_ORG, PO_GRAB, 0);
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
    }
}

static void title_screen(void)
{
    draw_title();
    draw_text_c(183, "M TECLADO OU FOGO", C_MAG, 1);
    wait_fire_press();
    control_joystick_mode = input_fire_joy && !input_fire_key;
}

static void game_over_screen(void)
{
    sound_off();
    rect_fast(14, 52, 100, 84, C_CYAN);
    rect_fast(16, 54, 96, 80, C_MAG);
    draw_text_c(60, "FIM DE JOGO", C_CYAN, 2);
    draw_text(26, 86, "PONTOS", C_BUFF, 1);
    draw_num(66, 86, score, 6, C_ORG);
    draw_text(26, 96, "RECORDE", C_BUFF, 1);
    draw_num(66, 96, hi_score, 6, C_ORG);
    if (score >= hi_score && score > 0)
        draw_text_c(126, "NOVO RECORDE", C_ORG, 1);
    wait_fire_press();
}

int main(void)
{
    hi_score = 0;
    d_col[2] = C_ORG;                   /* pele */
    d_col[4] = C_CYAN;
    rng = 0xACE1U;
    force_spawn = -1;
    __asm__("\tdi\n");
    {
        volatile unsigned char *page =
            (volatile unsigned char *)0x0100;
        int i;
        for (i = 0; i < 256; i++)
            page[i] = 0xFF;         /* servicos desligados */
        for (i = 0; i < 16; i++)
            page[0x0B + i] = 0;     /* MC_RECORD */
        page[0x04] = 1;             /* MC_PLAY */
        page[0x05] = 1;             /* MC_PLAYMX */
        page[0x06] = 0;             /* MC_HEAD */
        page[0x09] = 0x0B;          /* MC_RCRDPT */
        page[0x0A] = 0x01;
        page[0x20] = 0xC9;          /* MC_JOB = RET */
        page[0x23] = 0;             /* MC_SCOREA */
        page[0x24] = 0;             /* MC_SCOREB */
        page[0x30] = 0xC9;          /* MC_JOBM = RET */
        page[0x39] = page[0x42] = page[0x4B] = page[0x5E] = 0;
        page[0x63] = 0;             /* MC_DSNAM = 0x8000 */
        page[0x64] = 0x80;
        page[0x65] = 0;             /* MC_DENAM = 0x8200 */
        page[0x66] = 0x82;
    }
    z80_outp(0x80, 0x9A);           /* MC6847 CG6, CSS=1 */
    ay_write(7, AY_MIXER);
    sound_off();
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
        game_over_screen();
    }
    return 0;
}

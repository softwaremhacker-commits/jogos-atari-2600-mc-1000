/*
 * ASTEROIDS MC-1000 - porte homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do Asteroids (Atari 2600, no 9
 * do catalogo Top 100 do conjunto MC 1000 Software): nave que
 * gira, acelera com inercia e atravessa as bordas, asteroides
 * que se dividem em dois ao serem atingidos, discos voadores,
 * hiperespaco arriscado, vidas e ondas crescentes. Nenhum
 * codigo, grafico ou som do cartucho original foi copiado;
 * desenhos (contornos) e sons sao originais, feitos para o
 * hardware do MC-1000.
 *
 * Motor reaproveitado do Freeway/HERO/River Raid/Missile Command
 * MC-1000: modo de jogo (gaming mode, regra do Marcelo) com
 * -subtype=gaming/TLOAD, pagina 0x0100-0x01FF reinicializada,
 * placar espelhado em MC_SCOREA/MC_SCOREB, IRQ da ROM nao
 * encadeada, IRQ propria de 368 Hz so contando ticks, matriz do
 * teclado/joystick lida direto pelo AY-3-8910 (reg7 reescrito a
 * cada varredura), desenho incremental (so o objeto que mudou
 * de pixel e apagado/redesenhado, nunca a tela toda; contornos
 * em bitmaps originais com blit em assembly, asteroides em
 * quadros alternados) e temporizacao compensada por dt
 * (passos de ~1/30 s, ate 6 por quadro).
 *
 * VIDEO: RG6/HGR do MC6847 - 256x192, 2 cores, 1 bit por pixel,
 * VRAM direta em 0x8000 (32 bytes por linha, 6 KB), porta
 * 0x80 = 0x9E (CSS=1: branco sobre preto). Escolhido porque o
 * jogo e feito de contornos finos sobre fundo escuro (nave,
 * asteroides, disco) que giram e derivam: a resolucao
 * horizontal de 256 (contra 128 do CG6) da angulos de giro e
 * trajetorias legiveis e espaco para muitos objetos pequenos.
 * Custo declarado: so 2 cores, sem as 4 cores do CG6.
 *
 * Posicoes/velocidades em ponto fixo de 4 bits (1/16 de pixel
 * por passo): x em 0..4095, y no campo 160..3071, velocidades
 * limitadas a +-80 - tudo bem dentro do int de 16 bits, sem
 * overflow. Colisoes testam |dx|/|dy| antes de elevar ao
 * quadrado, pelo mesmo motivo.
 *
 * Controles (quem comeca escolhe o modo, pois Q e o mesmo ponto
 * eletrico do "baixo" do joystick 1): esquerda/direita giram,
 * cima = propulsao, baixo = hiperespaco, fogo = tiro. Teclado:
 * O/P giram, Q propulsao, A hiperespaco, M/espaco tiro.
 * Joystick: direcoes + fogo. Credito: Marcelo Coelho Silva.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

#define SCR_W    256
#define SCR_H    192
#define TOP_Y    10             /* abaixo do HUD */
#define FIELD_H  182            /* 192-10 */
#define MAX_AST  20
#define MAX_BUL  6
#define MAX_PART 6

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

/* blit de bitmap 1 bit/pixel com deslocamento de bits e
 * recorte, em assembly: desenhar os contornos linha a linha
 * custava ~0,35 s por quadro no Z80; o blit por linhas/bytes
 * e uma ordem de grandeza mais rapido. c=1 OR, c=0 AND ~bits. */
static void blit(const unsigned char *data, int left, int top,
                 int wbytes, int h, unsigned char c);
#asm
_blit:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; c
    ld (bl_c),a
    ld a,(ix+6)         ; h
    ld (bl_h),a
    ld a,(ix+8)         ; wbytes
    ld (bl_w),a
    ld l,(ix+10)        ; top
    ld h,(ix+11)
    ld (bl_top),hl
    ld l,(ix+12)        ; left
    ld h,(ix+13)
    ld (bl_left),hl
    ld l,(ix+14)        ; data
    ld h,(ix+15)
    ld (bl_data),hl
    pop ix
    ld a,(bl_left)
    and 7
    ld (bl_shift),a
    ld c,a
    ld hl,(bl_left)
    sra h
    rr l
    sra h
    rr l
    sra h
    rr l
    ld a,l
    ld (bl_bx),a
    ld (bl_p),hl
    ld hl,(bl_top)
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld de,(bl_p)
    add hl,de
    ld (bl_p),hl
bl_row:
    ld a,(bl_h)
    or a
    ret z
    dec a
    ld (bl_h),a
    ld a,(bl_top+1)
    or a
    jp nz,bl_skip
    ld a,(bl_top)
    cp 192
    ret nc
    ld ix,(bl_data)
    ld hl,(bl_p)
    ld a,(bl_bx)
    ld e,a              ; E = coluna (byte)
    ld a,(bl_w)
    inc a
    ld (bl_n),a
    ld d,0              ; D = byte anterior
bl_colloop:
    ld a,(bl_n)
    or a
    jr z,bl_rowdone
    dec a
    ld (bl_n),a
    or a
    jr z,bl_cur0
    ld a,(ix+0)
    jr bl_cur
bl_cur0:
    xor a
bl_cur:
    inc ix
    ld (bl_curv),a
    ; bits = ((prev<<8)|cur) >> shift, byte baixo
    push hl
    ld h,d
    ld l,a
    ld a,c
    or a
    jr z,bl_noshift
    ld b,c
bl_shiftloop:
    srl h
    rr l
    djnz bl_shiftloop
bl_noshift:
    ld a,l
    pop hl
    ld (bl_bits),a
    ld a,(bl_curv)
    ld d,a              ; prev = cur
    ld a,e
    bit 7,a
    jr nz,bl_next
    cp 32
    jr nc,bl_next
    ld a,(bl_c)
    or a
    jr z,bl_and
    ld a,(bl_bits)
    or (hl)
    ld (hl),a
    jr bl_next
bl_and:
    ld a,(bl_bits)
    cpl
    and (hl)
    ld (hl),a
bl_next:
    inc hl
    inc e
    jr bl_colloop
bl_rowdone:
bl_skip:
    ld a,(bl_w)
    ld e,a
    ld d,0
    ld hl,(bl_data)
    add hl,de
    ld (bl_data),hl
    ld hl,(bl_p)
    ld de,32
    add hl,de
    ld (bl_p),hl
    ld hl,(bl_top)
    inc hl
    ld (bl_top),hl
    jp bl_row
bl_data: dw 0
bl_left: dw 0
bl_top: dw 0
bl_p: dw 0
bl_w: db 0
bl_h: db 0
bl_c: db 0
bl_shift: db 0
bl_bx: db 0
bl_n: db 0
bl_curv: db 0
bl_bits: db 0
#endasm



static int iabs(int v) { return v < 0 ? -v : v; }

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

/* linha de Bresenham (contornos da nave/asteroides/disco);
 * cor em line_c. Em assembly, com ponteiro/mascara da VRAM
 * avancando junto com x/y: a versao em C do sdcc gastava
 * ~0,5 s por quadro redesenhando os contornos. */
static unsigned char line_c;
static void draw_line(int x0, int y0, int x1, int y1);
#asm
_draw_line:
    push ix
    ld ix,0
    add ix,sp
    ld l,(ix+4)         ; y1
    ld h,(ix+5)
    ld (dl_y1),hl
    ld l,(ix+6)         ; x1
    ld h,(ix+7)
    ld (dl_x1),hl
    ld l,(ix+8)         ; y0
    ld h,(ix+9)
    ld (dl_y0),hl
    ld l,(ix+10)        ; x0
    ld h,(ix+11)
    ld (dl_x0),hl
    pop ix
    ; dx = abs(x1-x0), sx = sinal
    ld hl,(dl_x1)
    ld de,(dl_x0)
    or a
    sbc hl,de
    ld a,1
    bit 7,h
    jr z,dl_dxpos
    ld a,-1
    ld de,0
    ex de,hl
    or a
    sbc hl,de
dl_dxpos:
    ld (dl_sx),a
    ld (dl_dx),hl
    ; dy = -abs(y1-y0), sy = sinal
    ld hl,(dl_y1)
    ld de,(dl_y0)
    or a
    sbc hl,de
    ld a,1
    bit 7,h
    jr z,dl_dypos
    ld a,-1
    ld de,0
    ex de,hl
    or a
    sbc hl,de
dl_dypos:
    ld (dl_sy),a
    ld de,0
    ex de,hl
    or a
    sbc hl,de           ; dy = -abs(...)
    ld (dl_dy),hl
    ld de,(dl_dx)
    add hl,de
    ld (dl_err),hl      ; err = dx+dy
    ; p = $8000 + y0*32 + x0/8 ; mascara = $80 >> (x0&7)
    ld hl,(dl_y0)
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld (dl_p),hl
    ld hl,(dl_x0)
    ld a,l
    and 7
    ld b,a
    ld a,$80
    inc b
dl_msh:
    dec b
    jr z,dl_mdone
    srl a
    jr dl_msh
dl_mdone:
    ld (dl_mask),a
    ld hl,(dl_x0)
    sra h
    rr l
    sra h
    rr l
    sra h
    rr l
    ld de,(dl_p)
    add hl,de
    ld (dl_p),hl
    ld hl,(dl_p)
    ld a,(dl_mask)
    ld b,a
    ld a,(_line_c)
    ld c,a
    ld de,(dl_err)
dl_loop:
    ; plot se 0<=x0<256 e 0<=y0<192 (HL=p B=mascara C=cor DE=err)
    ld a,(dl_x0+1)
    or a
    jr nz,dl_noplot
    ld a,(dl_y0+1)
    or a
    jr nz,dl_noplot
    ld a,(dl_y0)
    cp 192
    jr nc,dl_noplot
    ld a,c
    or a
    jr z,dl_off
    ld a,b
    or (hl)
    ld (hl),a
    jr dl_noplot
dl_off:
    ld a,b
    cpl
    and (hl)
    ld (hl),a
dl_noplot:
    push hl
    ld hl,(dl_x0)
    ld a,(dl_x1)
    cp l
    jr nz,dl_step
    ld a,(dl_x1+1)
    cp h
    jr nz,dl_step
    ld hl,(dl_y0)
    ld a,(dl_y1)
    cp l
    jr nz,dl_step
    ld a,(dl_y1+1)
    cp h
    jr nz,dl_step
    pop hl
    ret
dl_step:
    pop hl
    ; e2 = 2*err
    ld a,e
    add a,a
    ld (dl_e2),a
    ld a,d
    adc a,a
    ld (dl_e2+1),a
    ; se e2 >= dy: err += dy; x0 += sx; mascara anda
    push de
    push hl
    ld hl,(dl_e2)
    ld de,(dl_dy)
    or a
    sbc hl,de
    bit 7,h
    pop hl
    pop de
    jr nz,dl_ytest
    push hl
    ld hl,(dl_dy)
    add hl,de
    ex de,hl
    ld hl,(dl_x0)
    ld a,(dl_sx)
    bit 7,a
    jr nz,dl_xdec
    inc hl
    ld (dl_x0),hl
    pop hl
    srl b
    jr nz,dl_ytest
    ld b,$80
    inc hl
    jr dl_ytest
dl_xdec:
    dec hl
    ld (dl_x0),hl
    pop hl
    sla b
    jr nz,dl_ytest
    ld b,$01
    dec hl
dl_ytest:
    ; se e2 <= dx: err += dx; y0 += sy; p += sy*32
    push de
    push hl
    ld hl,(dl_dx)
    ld de,(dl_e2)
    or a
    sbc hl,de
    bit 7,h
    pop hl
    pop de
    jp nz,dl_loop
    push hl
    ld hl,(dl_dx)
    add hl,de
    ex de,hl
    ld hl,(dl_y0)
    ld a,(dl_sy)
    bit 7,a
    jr nz,dl_ydec
    inc hl
    ld (dl_y0),hl
    pop hl
    push bc
    ld bc,32
    add hl,bc
    pop bc
    jp dl_loop
dl_ydec:
    dec hl
    ld (dl_y0),hl
    pop hl
    push bc
    ld bc,32
    or a
    sbc hl,bc
    pop bc
    jp dl_loop
dl_x0: dw 0
dl_y0: dw 0
dl_x1: dw 0
dl_y1: dw 0
dl_dx: dw 0
dl_dy: dw 0
dl_err: dw 0
dl_e2: dw 0
dl_p: dw 0
dl_sx: db 0
dl_sy: db 0
dl_mask: db 0
#endasm

/* ---------------- fonte 3x5 original ---------------- */

struct glyph { char ch; unsigned int bits; };
static const struct glyph font[] = {
    {' ', 0x0000},
    {'0', 0x7B6F},
    {'1', 0x2C97},
    {'2', 0x73E7},
    {'3', 0x72CF},
    {'4', 0x5BC9},
    {'5', 0x79CF},
    {'6', 0x79EF},
    {'7', 0x7292},
    {'8', 0x7BEF},
    {'9', 0x7BCF},
    {'A', 0x2BED},
    {'B', 0x6BAE},
    {'C', 0x3923},
    {'D', 0x6B6E},
    {'E', 0x79A7},
    {'F', 0x79A4},
    {'G', 0x396B},
    {'H', 0x5BED},
    {'I', 0x7497},
    {'J', 0x126A},
    {'K', 0x5BAD},
    {'L', 0x4927},
    {'M', 0x5F6D},
    {'N', 0x5DDD},
    {'O', 0x2B6A},
    {'P', 0x6BA4},
    {'Q', 0x2B73},
    {'R', 0x6BAD},
    {'S', 0x388E},
    {'T', 0x7492},
    {'U', 0x5B6F},
    {'V', 0x5B6A},
    {'W', 0x5BFD},
    {'X', 0x5AAD},
    {'Y', 0x5A92},
    {'Z', 0x72A7},
    {'+', 0x05D0},
    {'-', 0x01C0},
    {'.', 0x0002},
    {'!', 0x2482},
    {':', 0x0410},
    {'/', 0x12A4},
    {0, 0}
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    int r, col;
    const struct glyph *g;
    for (; *s; s++) {
        g = font;
        while (g->ch && g->ch != *s) g++;
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++)
                if (g->bits & (1 << (14 - r * 3 - col))) {
                    if (scale == 1)
                        plot(x + col, y + r, c);
                    else
                        rect_fill(x + col * scale, y + r * scale,
                                  scale, scale, c);
                }
        x += 4 * scale;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((SCR_W - ((int)strlen(s) * 4 - 1) * scale) >> 1,
              y, s, c, scale);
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

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Canal B: batimento cardiaco / disco.
 * Ruido no canal C: explosoes e propulsao. Mixer 0x5C: IOA
 * saida (bit6=1), IOB entrada (bit7=0), tons A/B ligados, tom C
 * desligado, ruido so no C. A varredura da matriz reescreve
 * este mesmo valor no reg7, entao som e entrada nao brigam. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 tiro 2 explosao 3 morte da nave
                           4 vida extra 5 hiperespaco 6 disco */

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

static const unsigned char sfx_total[7] = { 0, 8, 16, 40, 48, 20, 24 };

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_total[kind];
}

static int sfx_phase;

static void sfx_tick(int dt, int thrusting, int saucer_on)
{
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else if (sfx_kind == 4) {
            static const int notes[6] = { 255, 191, 152, 127, 95, 76 };
            ay_tone(0, notes[(48 - sfx_frames) >> 3], 11);
        } else if (sfx_kind == 6) {
            ay_tone(0, 300 + ((sfx_frames >> 2) & 1) * 160, 10);
        } else {
            static const int base[6] = { 0, 140, 300, 150, 0, 100 };
            static const signed char slope[6] =
                { 0, 45, 8, 13, 0, 30 };
            ay_tone(0, base[sfx_kind] +
                    slope[sfx_kind] * (sfx_total[sfx_kind] - sfx_frames),
                    10);
        }
    }
    /* canal B: sirene do disco voador */
    if (saucer_on) {
        ay_tone(1, ((sfx_phase >> 3) & 1) ? 210 : 300, 7);
        sfx_phase += dt;
    } else {
        ay_tone(1, 0, 0);
    }
    /* ruido: explosao forte, propulsao fraca */
    if (sfx_frames > 0 && (sfx_kind == 2 || sfx_kind == 3 ||
                           sfx_kind == 6))
        ay_noise(9, 13);
    else if (thrusting)
        ay_noise(22, 5);
    else
        ay_noise(9, 0);
}

/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-cima=02 Q/joy-baixo=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08
 * No modo teclado Q = cima (propulsao) e A = baixo
 * (hiperespaco); no modo joystick o mesmo ponto de Q e o
 * "baixo" (hiperespaco) e I e o "cima" (propulsao). */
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
    if (y1 & 0x02) input |= MOVE_UP;      /* joystick cima ou I */
    if (y1 & 0x04)                        /* Q = baixo do joystick */
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;    /* A */
    if (y1 & 0x08) input |= MOVE_LEFT;    /* joystick esq ou Y */
    if (y1 & 0x10) input |= MOVE_RIGHT;   /* joystick dir ou 1 */
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou 9 */
    if (input_fire_joy) input |= MOVE_FIRE;
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;    /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;   /* P */
    input_fire_key = ((scan_line(0xDF) & 0x02) ||      /* M */
                      (scan_line(0xEF) & 0x08)) != 0;  /* espaco */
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
 * Direcoes: 32 angulos, 0 = leste, crescendo no sentido horario
 * (y cresce para baixo); 24 = norte. Vetores em escala 16. */
static const signed char dir_x[32] = {
    16,16,15,13,11,9,6,3,0,-3,-6,-9,-11,-13,-15,-16,
    -16,-16,-15,-13,-11,-9,-6,-3,0,3,6,9,11,13,15,16
};
static const signed char dir_y[32] = {
    0,3,6,9,11,13,15,16,16,16,15,13,11,9,6,3,
    0,-3,-6,-9,-11,-13,-15,-16,-16,-16,-15,-13,-11,-9,-6,-3
};

/* objetos com o mesmo layout de 16 bytes, para o desenho
 * incremental generico: extra[] guarda, por tipo,
 * asteroide: tamanho/forma/angulo; tiro: inimigo/vida;
 * particula: vida. Posicoes em ponto fixo 1/16. */
struct obj {
    char active, drawn;
    char extra[4];
    int x, y, vx, vy;
    unsigned char px, py;
};

static struct obj asts[MAX_AST];
static struct obj buls[MAX_BUL];
static struct obj parts[MAX_PART];

long score, hi_score;
int wave, lives, kills, shots_fired, ast_alive;
int ship_x, ship_y, ship_vx, ship_vy, ship_angle;
int ship_state;                 /* 0 viva 1 explodindo 2 renascer */
int ship_invuln, hyperspace_count;
int saucer_active, saucer_kind, saucer_timer; /* kind 1 grande 2 pequeno */
int dbg_ast_x, dbg_ast_y;       /* 1o asteroide ativo (smoke) */
static int ship_px, ship_py, ship_drawn, ship_drawn_ang, ship_flame;
static int ship_drawn_flame;
static int ship_timer, fire_cool, rot_acc, frame_no, hud_dirty;
static int saucer_x, saucer_y, saucer_vx, saucer_vy;
static int saucer_px, saucer_py, saucer_drawn;
static int saucer_shoot, saucer_turn;
static long next_extra;
static unsigned int rng_state;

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
    while (score >= next_extra) {
        next_extra += 10000L;
        if (lives < 9)
            lives++;
        sfx_start(4);
    }
    mirror_score();
}

/* atravessa as bordas do campo (wrap-around) */
static void wrap_pos(int *x, int *y)
{
    if (*x < 0) *x += SCR_W * 16;
    else if (*x >= SCR_W * 16) *x -= SCR_W * 16;
    if (*y < TOP_Y * 16) *y += FIELD_H * 16;
    else if (*y >= SCR_H * 16) *y -= FIELD_H * 16;
}

static int ast_radius(int size)
{
    static const unsigned char rad[4] = { 0, 4, 7, 11 };
    return rad[size];
}

/* ---------------- desenho dos objetos ----------------
 * Contornos originais. Perto das bordas o objeto e desenhado
 * tambem na copia do outro lado (wrap visual). */

static const unsigned char ast_bmp0_1[18] = {
    0x18,0x00,0x26,0x00,0x41,0x00,0x41,0x00,0x80,0x80,0x81,0x00,0x42,0x00,0x34,0x00,0x08,0x00
};
static const unsigned char ast_bmp0_2[30] = {
    0x06,0x00,0x09,0xC0,0x10,0x30,0x20,0x08,0x20,0x08,0x40,0x04,0x40,0x04,0x40,0x02,0x80,0x04,0x80,0x08,0x40,0x08,0x20,0x10,0x18,0x20,0x06,0x40,0x01,0x80
};
static const unsigned char ast_bmp0_3[69] = {
    0x00,0x00,0x00,0x00,0xE0,0x00,0x01,0x1E,0x00,0x06,0x01,0xC0,0x08,0x00,0x20,0x10,0x00,0x20,0x10,0x00,0x10,0x20,0x00,0x08,0x20,0x00,0x08,0x20,0x00,0x04,0x40,0x00,0x04,0x40,0x00,0x02,0x40,0x00,0x04,0x80,0x00,0x04,0x80,0x00,0x08,0x40,0x00,0x08,0x20,0x00,0x10,0x10,0x00,0x10,0x08,0x00,0x20,0x06,0x00,0xC0,0x01,0xE3,0x00,0x00,0x1C,0x00,0x00,0x00,0x00
};
static const unsigned char ast_bmp1_1[18] = {
    0x3C,0x00,0x43,0x00,0x40,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x61,0x00,0x1E,0x00
};
static const unsigned char ast_bmp1_2[30] = {
    0x01,0xC0,0x0E,0x20,0x10,0x10,0x20,0x08,0x40,0x04,0x80,0x04,0x80,0x04,0x80,0x02,0x80,0x02,0x80,0x02,0x80,0x02,0x80,0x04,0x60,0x18,0x18,0xE0,0x07,0x00
};
static const unsigned char ast_bmp1_3[69] = {
    0x00,0x3E,0x00,0x03,0xC1,0x00,0x04,0x00,0x80,0x08,0x00,0x40,0x10,0x00,0x20,0x10,0x00,0x10,0x20,0x00,0x08,0x40,0x00,0x04,0x80,0x00,0x04,0x80,0x00,0x04,0x80,0x00,0x04,0x80,0x00,0x02,0x80,0x00,0x02,0x40,0x00,0x02,0x40,0x00,0x02,0x40,0x00,0x02,0x40,0x00,0x04,0x40,0x00,0x08,0x30,0x00,0x30,0x08,0x00,0x40,0x04,0x00,0x80,0x03,0x0F,0x00,0x00,0xF0,0x00
};
static const unsigned char ship_bmp0[30] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x00,0x17,0x00,0x08,0xC0,0x08,0x38,0x04,0x06,0x04,0x38,0x08,0xC0,0x0F,0x00,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00
};
static const unsigned char ship_bmp1[30] = {
    0x00,0x00,0x04,0x00,0x06,0x00,0x05,0x00,0x04,0x80,0x04,0x40,0x04,0x40,0x18,0x20,0x20,0x10,0x7F,0x08,0x00,0xFC,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00
};
static const unsigned char ship_bmp2[30] = {
    0x00,0x00,0x01,0x00,0x01,0x00,0x01,0x80,0x02,0x80,0x02,0x40,0x0E,0x40,0x70,0x20,0x18,0x20,0x06,0x10,0x01,0x90,0x00,0x68,0x00,0x18,0x00,0x00,0x00,0x00
};
static const unsigned char ship_bmp3[30] = {
    0x00,0x00,0x00,0x40,0x00,0xC0,0x00,0xC0,0x01,0x40,0x7E,0x40,0x20,0x40,0x10,0x20,0x08,0x20,0x06,0x20,0x01,0x20,0x00,0xA0,0x00,0x60,0x00,0x20,0x00,0x00
};
static const unsigned char ship_bmp4[30] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x10,0x30,0x1C,0xD0,0x0B,0x20,0x08,0x20,0x08,0x20,0x04,0x40,0x04,0x40,0x02,0x80,0x02,0x80,0x02,0x80,0x01,0x00,0x01,0x00
};
static const unsigned char ship_bmp5[30] = {
    0x00,0x00,0x04,0x00,0x06,0x00,0x05,0x00,0x05,0x00,0x04,0xFC,0x04,0x08,0x04,0x10,0x08,0x20,0x08,0xC0,0x09,0x00,0x0A,0x00,0x0C,0x00,0x08,0x00,0x00,0x00
};
static const unsigned char ship_bmp6[30] = {
    0x00,0x00,0x01,0x00,0x01,0x00,0x03,0x00,0x02,0x80,0x04,0x80,0x04,0xE0,0x08,0x1C,0x08,0x30,0x10,0xC0,0x13,0x00,0x2C,0x00,0x30,0x00,0x00,0x00,0x00,0x00
};
static const unsigned char ship_bmp7[30] = {
    0x00,0x00,0x00,0x40,0x00,0xC0,0x01,0x40,0x02,0x40,0x04,0x40,0x04,0x40,0x08,0x20,0x10,0x18,0x20,0xFC,0x7F,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00
};
static const unsigned char ship_bmp8[30] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x30,0x01,0xE0,0x06,0x20,0x38,0x40,0xC0,0x40,0x38,0x20,0x06,0x20,0x01,0xD0,0x00,0x30,0x00,0x00,0x00,0x00,0x00,0x00
};
static const unsigned char ship_bmp9[30] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x7E,0x00,0x21,0xFC,0x10,0x08,0x08,0x30,0x04,0x40,0x04,0x40,0x02,0x40,0x01,0x40,0x00,0xC0,0x00,0x40,0x00,0x00
};
static const unsigned char ship_bmp10[30] = {
    0x00,0x00,0x00,0x00,0x30,0x00,0x2C,0x00,0x13,0x00,0x10,0xC0,0x08,0x30,0x08,0x1C,0x04,0xE0,0x04,0x80,0x02,0x80,0x03,0x00,0x01,0x00,0x01,0x00,0x00,0x00
};
static const unsigned char ship_bmp11[30] = {
    0x00,0x00,0x08,0x00,0x0C,0x00,0x0A,0x00,0x09,0x00,0x08,0xC0,0x08,0x20,0x08,0x10,0x04,0x08,0x04,0xFC,0x05,0x00,0x06,0x00,0x06,0x00,0x04,0x00,0x00,0x00
};
static const unsigned char ship_bmp12[30] = {
    0x01,0x00,0x01,0x00,0x02,0x80,0x02,0x80,0x02,0x80,0x04,0x40,0x04,0x40,0x08,0x20,0x08,0x20,0x09,0xA0,0x16,0x70,0x18,0x10,0x00,0x00,0x00,0x00,0x00,0x00
};
static const unsigned char ship_bmp13[30] = {
    0x00,0x00,0x00,0x20,0x00,0x60,0x00,0xA0,0x01,0x20,0x06,0x20,0x08,0x20,0x10,0x40,0x20,0x40,0x7E,0x40,0x01,0x40,0x01,0x40,0x00,0xC0,0x00,0x40,0x00,0x00
};
static const unsigned char ship_bmp14[30] = {
    0x00,0x00,0x00,0x00,0x00,0x18,0x00,0x68,0x01,0x90,0x06,0x10,0x18,0x20,0x70,0x20,0x0E,0x40,0x02,0x40,0x02,0x80,0x01,0x80,0x01,0x00,0x01,0x00,0x00,0x00
};
static const unsigned char ship_bmp15[30] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0xFC,0x7E,0x08,0x30,0x10,0x08,0x20,0x04,0x40,0x04,0x40,0x04,0x80,0x05,0x00,0x06,0x00,0x04,0x00,0x00,0x00
};
static const unsigned char saucer_bmp1[33] = {
    0x00,0x38,0x00,0x07,0xFF,0x80,0x08,0x00,0x60,0x30,0x00,0x10,0x40,0x00,0x0C,0xFF,0xFF,0xFE,0x40,0x00,0x0C,0x30,0x00,0x10,0x08,0x00,0x60,0x07,0xFF,0x80,0x00,0x00,0x00
};
static const unsigned char saucer_bmp2[18] = {
    0x03,0x00,0x1F,0xE0,0x20,0x10,0x40,0x0C,0xFF,0xFE,0x40,0x04,0x20,0x18,0x1F,0xE0,0x00,0x00
};

static const unsigned char *ast_bmp[2][3] = {
    { ast_bmp0_1, ast_bmp0_2, ast_bmp0_3 },
    { ast_bmp1_1, ast_bmp1_2, ast_bmp1_3 }
};
static const unsigned char *ship_bmp[16] = {
    ship_bmp0, ship_bmp1, ship_bmp2, ship_bmp3,
    ship_bmp4, ship_bmp5, ship_bmp6, ship_bmp7,
    ship_bmp8, ship_bmp9, ship_bmp10, ship_bmp11,
    ship_bmp12, ship_bmp13, ship_bmp14, ship_bmp15
};

static void draw_ast_at(int cx, int cy, int size, int shape,
                        unsigned char c)
{
    int r = ast_radius(size);
    blit(ast_bmp[shape][size - 1], cx - r, cy - r,
         size == 3 ? 3 : 2, 2 * r + 1, c);
}

static void draw_ship_at(int cx, int cy, int ang, int flame,
                         unsigned char c)
{
    blit(ship_bmp[(ang >> 1) & 15], cx - 7, cy - 7, 2, 15, c);
    if (flame) {
        line_c = c;
        draw_line(cx - (dir_x[ang] >> 2), cy - (dir_y[ang] >> 2),
                  cx - ((dir_x[ang] * 3) >> 2),
                  cy - ((dir_y[ang] * 3) >> 2));
    }
}

static void draw_saucer_at(int cx, int cy, int kind, unsigned char c)
{
    if (kind == 1)
        blit(saucer_bmp1, cx - 11, cy - 5, 3, 11, c);
    else
        blit(saucer_bmp2, cx - 7, cy - 4, 2, 9, c);
}

/* desenha/apaga com copias nas bordas (wrap visual):
 * kind 0 asteroide (a=tamanho b=forma), 1 nave (a=angulo
 * b=chama), 2 disco (a=tipo) */
static void draw_wrap(int kind, int px, int py, int a, int b,
                      unsigned char c)
{
    int ox, oy;
    for (ox = -SCR_W; ox <= SCR_W; ox += SCR_W)
        for (oy = -FIELD_H; oy <= FIELD_H; oy += FIELD_H)
            if (px + ox > -14 && px + ox < SCR_W + 14 &&
                py + oy > TOP_Y - 14 && py + oy < SCR_H + 14) {
                if (kind == 0)
                    draw_ast_at(px + ox, py + oy, a, b, c);
                else if (kind == 1)
                    draw_ship_at(px + ox, py + oy, a, b, c);
                else
                    draw_saucer_at(px + ox, py + oy, a, c);
            }
}

static void draw_hud(void)
{
    int i;
    rect_fill(0, 0, SCR_W, 9, 0);
    draw_text(2, 2, "PONTOS", 1, 1);
    draw_num(28, 2, score, 6, 1);
    draw_text(62, 2, "ONDA", 1, 1);
    draw_num(80, 2, wave, 2, 1);
    line_c = 1;
    for (i = 0; i + 1 < lives && i < 6; i++) {
        int x = 104 + i * 12;
        draw_line(x, 1, x - 3, 8);
        draw_line(x - 3, 8, x + 3, 8);
        draw_line(x + 3, 8, x, 1);
    }
    hud_dirty = 0;
}

/* desenho incremental, numa passada so apos a simulacao: apaga
 * e redesenha apenas o objeto que mudou de pixel (ou nasceu/
 * morreu); objeto no mesmo pixel nao e tocado. Nunca apaga a
 * tela toda. Devolve 1 se algo esta perto do HUD. */
static void draw_obj(int kind, struct obj *o, int px, int py,
                     unsigned char c)
{
    if (kind == 0)
        draw_wrap(0, px, py, o->extra[0], o->extra[1], c);
    else if (kind == 1)
        rect_fill(px, py, 2, 2, c);
    else
        plot(px, py, c);
}

static int dyn_objs(struct obj *o, int n, int kind)
{
    int near_hud = 0, px, py;
    for (; n > 0; n--, o++) {
        if (o->active) {
            px = o->x >> 4;
            py = o->y >> 4;
            if (py < 26) near_hud = 1;
            if (!o->drawn || px != o->px || py != o->py) {
                if (o->drawn)
                    draw_obj(kind, o, o->px, o->py, 0);
                o->px = (unsigned char)px;
                o->py = (unsigned char)py;
                draw_obj(kind, o, px, py, 1);
                o->drawn = 1;
            }
        } else if (o->drawn) {
            draw_obj(kind, o, o->px, o->py, 0);
            o->drawn = 0;
        }
    }
    return near_hud;
}

static int dynamics(void)
{
    /* asteroides redesenhados em quadros alternados (o blit de
     * todos eles a cada quadro derruba a taxa de quadros);
     * fisica/colisao rodam em todos os passos */
    int near_hud = ((frame_no & 1) ? 0 : dyn_objs(asts, MAX_AST, 0)) |
                   dyn_objs(buls, MAX_BUL, 1) |
                   dyn_objs(parts, MAX_PART, 2);
    int px, py;
    if (saucer_active) {
        px = saucer_x >> 4;
        py = saucer_y >> 4;
        if (py < 20) near_hud = 1;
        if (!saucer_drawn || px != saucer_px || py != saucer_py) {
            if (saucer_drawn)
                draw_wrap(2, saucer_px, saucer_py, saucer_kind, 0, 0);
            saucer_px = px;
            saucer_py = py;
            draw_wrap(2, px, py, saucer_kind, 0, 1);
            saucer_drawn = 1;
        }
    } else if (saucer_drawn) {
        draw_wrap(2, saucer_px, saucer_py, saucer_kind, 0, 0);
        saucer_drawn = 0;
    }
    if (ship_state == 0 &&
        (ship_invuln == 0 || (frame_no & 4) == 0)) {
        px = ship_x >> 4;
        py = ship_y >> 4;
        if (py < 20) near_hud = 1;
        if (!ship_drawn || px != ship_px || py != ship_py ||
            ship_angle != ship_drawn_ang ||
            ship_flame != ship_drawn_flame) {
            if (ship_drawn)
                draw_wrap(1, ship_px, ship_py, ship_drawn_ang,
                          ship_drawn_flame, 0);
            ship_px = px;
            ship_py = py;
            ship_drawn_ang = ship_angle;
            ship_drawn_flame = ship_flame;
            draw_wrap(1, px, py, ship_angle, ship_flame, 1);
            ship_drawn = 1;
        }
    } else if (ship_drawn) {
        draw_wrap(1, ship_px, ship_py, ship_drawn_ang,
                  ship_drawn_flame, 0);
        ship_drawn = 0;
    }
    return near_hud;
}

/* ---------------- entidades ---------------- */

static void spawn_particles(int x, int y, int n)
{
    struct obj *q;
    int ang;
    for (q = parts; q < parts + MAX_PART && n > 0; q++)
        if (!q->active) {
            ang = rnd() & 31;
            q->active = 1;
            q->drawn = 0;
            q->x = x;
            q->y = y;
            q->vx = (dir_x[ang] * (1 + (rnd() & 3))) >> 1;
            q->vy = (dir_y[ang] * (1 + (rnd() & 3))) >> 1;
            q->extra[0] = 18 + (rnd() & 15);
            n--;
        }
}

static int spawn_ast(int x, int y, int size, int ang, int speed)
{
    struct obj *a;
    for (a = asts; a < asts + MAX_AST; a++)
        if (!a->active) {
            a->active = 1;
            a->drawn = 0;
            a->extra[0] = (char)size;
            a->extra[1] = (char)(rnd() & 1);
            a->extra[2] = (char)ang;
            a->x = x;
            a->y = y;
            a->vx = (dir_x[ang] * speed) >> 4;
            a->vy = (dir_y[ang] * speed) >> 4;
            ast_alive++;
            return 1;
        }
    return 0;
}

static void kill_ast(struct obj *a, int award)
{
    int size = a->extra[0], ang = a->extra[2];
    int x = a->x, y = a->y;
    a->active = 0;
    ast_alive--;
    kills++;
    spawn_particles(x, y, size * 2 + 2);
    if (award)
        add_score(size == 3 ? 20L : size == 2 ? 50L : 100L);
    sfx_start(2);
    if (size > 1) {
        int speed = (size == 3 ? 10 : 13) + (wave > 6 ? 6 : wave)
                    + (rnd() & 3);
        spawn_ast(x, y, size - 1, (ang + 5 + (rnd() & 3)) & 31, speed);
        spawn_ast(x, y, size - 1, (ang - 5 - (rnd() & 3)) & 31, speed);
    }
}

static void ship_die(void)
{
    spawn_particles(ship_x, ship_y, 12);
    lives--;
    hud_dirty = 1;
    ship_state = 1;
    ship_timer = 45;
    ship_flame = 0;
    sfx_start(3);
}

static void kill_saucer(int award)
{
    spawn_particles(saucer_x, saucer_y, 10);
    saucer_active = 0;
    if (award)
        add_score(saucer_kind == 1 ? 200L : 1000L);
    sfx_start(6);
    saucer_timer = 620 - (wave > 6 ? 6 : wave) * 40 + (rnd() & 127);
}

static void spawn_saucer(void)
{
    int small_chance = 0;
    if (wave >= 3 || score >= 8000L)
        small_chance = 25 + wave * 8;
    if (small_chance > 75) small_chance = 75;
    saucer_kind = ((rnd() & 127) < small_chance) ? 2 : 1;
    saucer_active = 1;
    saucer_drawn = 0;
    if (rnd() & 1) {
        saucer_x = -12 * 16;
        saucer_vx = 20;
    } else {
        saucer_x = (SCR_W + 12) * 16;
        saucer_vx = -20;
    }
    saucer_y = (34 + (rnd() & 127)) * 16;
    saucer_vy = 0;
    saucer_shoot = 40;
    saucer_turn = 40;
}

static void fire_bullet(int foe, int x, int y, int vx, int vy)
{
    struct obj *b;
    for (b = buls; b < buls + MAX_BUL; b++)
        if (!b->active) {
            b->active = 1;
            b->extra[0] = (char)foe;
            b->drawn = 0;
            b->x = x;
            b->y = y;
            b->vx = vx;
            b->vy = vy;
            b->extra[1] = foe ? 55 : 42;
            return;
        }
}

static int ship_bullets(void)
{
    struct obj *b;
    int n = 0;
    for (b = buls; b < buls + MAX_BUL; b++)
        if (b->active && !b->extra[0])
            n++;
    return n;
}

/* distancia ao quadrado em pixels, com guarda anti-overflow:
 * so eleva ao quadrado depois de confirmar |dx|,|dy| pequenos */
static int hit(int ax, int ay, int bx, int by, int r)
{
    int dx = (ax >> 4) - (bx >> 4);
    int dy = (ay >> 4) - (by >> 4);
    if (dx > r || dx < -r || dy > r || dy < -r)
        return 0;
    return dx * dx + dy * dy <= r * r;
}

static void reset_ship(void)
{
    ship_x = 128 * 16;
    ship_y = 101 * 16;
    ship_vx = 0;
    ship_vy = 0;
    ship_angle = 24;
    ship_invuln = 60;
    ship_state = 0;
}

/* ---------------- passo de simulacao (~1/30 s) ---------------- */

static void step_saucer(void)
{
    int j;
/* disco voador */
if (!saucer_active) {
    if (--saucer_timer <= 0)
        spawn_saucer();
} else {
    saucer_x += saucer_vx;
    saucer_y += saucer_vy;
    if (saucer_y < 24 * 16) { saucer_y = 24 * 16; saucer_vy = 12; }
    if (saucer_y > 178 * 16) { saucer_y = 178 * 16; saucer_vy = -12; }
    if (saucer_x < -20 * 16 || saucer_x > (SCR_W + 20) * 16) {
        saucer_active = 0;          /* atravessou e foi embora */
        saucer_timer = 620 - (wave > 6 ? 6 : wave) * 40
                       + (rnd() & 127);
    } else {
        if (--saucer_turn <= 0) {
            saucer_turn = 35 + (rnd() & 31);
            saucer_vy = (((rnd() & 3) == 3 ? 0 : (rnd() & 3)) - 1) * 12;
        }
        if (--saucer_shoot <= 0 && ship_state == 0) {
            int ang;
            saucer_shoot = saucer_kind == 1 ? 48 : 38;
            if (saucer_kind == 1) {
                ang = rnd() & 31;   /* tiro impreciso */
            } else {                /* tiro mirado, com erro */
                int dx = (ship_x >> 4) - (saucer_x >> 4);
                int dy = (ship_y >> 4) - (saucer_y >> 4);
                int best = -32767, err;
                ang = 0;
                for (j = 0; j < 32; j++) {
                    int dot = dx * dir_x[j] + dy * dir_y[j];
                    if (dot > best) { best = dot; ang = j; }
                }
                err = 3 - (wave > 9 ? 3 : wave / 3);
                if (err > 0)
                    ang = (ang + (rnd() % (2 * err + 1)) - err) & 31;
            }
            fire_bullet(1, saucer_x, saucer_y,
                        (dir_x[ang] * 7) >> 1, (dir_y[ang] * 7) >> 1);
        }
    }
}

}

static void step_collisions(void)
{
    struct obj *a;
    struct obj *b;
/* colisoes: tiros x asteroides/disco/nave */
for (b = buls; b < buls + MAX_BUL; b++) {
    if (!b->active)
        continue;
    for (a = asts; a < asts + MAX_AST; a++)
        if (a->active &&
            hit(b->x, b->y, a->x, a->y,
                ast_radius(a->extra[0]) - 1)) {
            b->active = 0;
            kill_ast(a, !b->extra[0]);
            break;
        }
    if (!b->active)
        continue;
    if (!b->extra[0] && saucer_active &&
        hit(b->x, b->y, saucer_x, saucer_y,
            saucer_kind == 1 ? 10 : 7)) {
        b->active = 0;
        kill_saucer(1);
        continue;
    }
    if (b->extra[0] && ship_state == 0 && ship_invuln == 0 &&
        hit(b->x, b->y, ship_x, ship_y, 6)) {
        b->active = 0;
        ship_die();
    }
}

/* colisoes: nave x asteroides/disco */
if (ship_state == 0 && ship_invuln == 0) {
    for (a = asts; a < asts + MAX_AST; a++)
        if (a->active &&
            hit(ship_x, ship_y, a->x, a->y,
                ast_radius(a->extra[0]) + 4)) {
            kill_ast(a, 0);
            ship_die();
            break;
        }
    if (ship_state == 0 && saucer_active &&
        hit(ship_x, ship_y, saucer_x, saucer_y, 14)) {
        kill_saucer(0);
        ship_die();
    }
}
}

static void step_ship(int input, int hyper_edge)
{
    struct obj *a;
/* nave */
ship_flame = 0;
if (ship_state == 0) {
    if (input & (MOVE_LEFT | MOVE_RIGHT)) {
        if (++rot_acc >= 2) {
            rot_acc = 0;
            if (input & MOVE_LEFT)
                ship_angle = (ship_angle + 31) & 31;
            if (input & MOVE_RIGHT)
                ship_angle = (ship_angle + 1) & 31;
        }
    } else {
        rot_acc = 1;
    }
    if (input & MOVE_UP) {
        ship_vx += dir_x[ship_angle] >> 2;
        ship_vy += dir_y[ship_angle] >> 2;
        ship_flame = (frame_no & 2) != 0;
    }
    if (ship_vx > 64) ship_vx = 64;
    if (ship_vx < -64) ship_vx = -64;
    if (ship_vy > 64) ship_vy = 64;
    if (ship_vy < -64) ship_vy = -64;
    ship_vx -= ship_vx >> 7;       /* arrasto minimo */
    ship_vy -= ship_vy >> 7;
    ship_x += ship_vx;
    ship_y += ship_vy;
    wrap_pos(&ship_x, &ship_y);
    if (ship_invuln > 0)
        ship_invuln--;
    if (fire_cool > 0)
        fire_cool--;
    if ((input & MOVE_FIRE) && fire_cool == 0 &&
        ship_bullets() < 4) {
        fire_bullet(0,
                    ship_x + dir_x[ship_angle] * 8,
                    ship_y + dir_y[ship_angle] * 8,
                    ship_vx + dir_x[ship_angle] * 5,
                    ship_vy + dir_y[ship_angle] * 5);
        shots_fired++;
        fire_cool = 7;
        sfx_start(1);
    }
    if (hyper_edge) {
        hyperspace_count++;
        ship_x = (20 + (rnd() & 127) + (rnd() & 63)) * 16;
        ship_y = (30 + (rnd() & 127)) * 16;
        ship_vx = 0;
        ship_vy = 0;
        if ((rnd() & 7) == 0) {     /* risco: 1 em 8 explode */
            ship_die();
        } else {
            ship_invuln = 8;
            sfx_start(5);
        }
    }
    
} else if (ship_state == 1) {
    if (--ship_timer <= 0) {
        ship_state = 2;
        ship_timer = 0;
    }
} else {                            /* aguardando renascer */
    int clear = 1;
    ship_timer++;
    for (a = asts; a < asts + MAX_AST; a++)
        if (a->active &&
            hit(a->x, a->y, 128 * 16, 101 * 16, 38))
            clear = 0;
    if (saucer_active &&
        hit(saucer_x, saucer_y, 128 * 16, 101 * 16, 38))
        clear = 0;
    if (clear || ship_timer > 300)
        reset_ship();
}

}

static void step_game(int input, int hyper_edge)
{
    int j;
    struct obj *a;
    struct obj *b;
    struct obj *q;

    step_ship(input, hyper_edge);

    /* asteroides derivam e atravessam as bordas */
    for (a = asts; a < asts + MAX_AST; a++)
        if (a->active) {
            a->x += a->vx;
            a->y += a->vy;
            wrap_pos(&a->x, &a->y);
        }

    step_saucer();

    /* tiros (alcance limitado pela vida) */
    for (b = buls; b < buls + MAX_BUL; b++)
        if (b->active) {
            b->x += b->vx;
            b->y += b->vy;
            wrap_pos(&b->x, &b->y);
            if (--b->extra[1] <= 0)
                b->active = 0;
        }

    /* particulas */
    for (q = parts; q < parts + MAX_PART; q++)
        if (q->active) {
            q->x += q->vx;
            q->y += q->vy;
            wrap_pos(&q->x, &q->y);
            if (--q->extra[0] <= 0)
                q->active = 0;
        }

    step_collisions();
}

/* ---------------- onda ---------------- */

static void setup_wave(void)
{
    int i, n = 3 + wave;
    if (n > 8) n = 8;
    memset(asts, 0, sizeof(asts));
    memset(buls, 0, sizeof(buls));
    memset(parts, 0, sizeof(parts));
    ast_alive = 0;
    saucer_active = 0;
    saucer_drawn = 0;
    saucer_timer = 900 - (wave > 6 ? 6 : wave) * 60;
    reset_ship();
    ship_drawn = 0;
    fire_cool = 0;
    for (i = 0; i < n; i++) {
        int x, y, tries = 0;
        do {
            x = (rnd() & 255) * 16;
            y = (TOP_Y + (rnd() & 127) + (rnd() & 31)) * 16;
            tries++;
        } while (tries < 20 && hit(x, y, ship_x, ship_y, 70));
        spawn_ast(x, y, 3, rnd() & 31,
                  6 + (wave > 6 ? 6 : wave) + (rnd() & 3));
    }
    hud_dirty = 1;
}

/* devolve 1 se a onda foi limpa, 0 se acabaram as vidas */
static int play_wave(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    int i, near_hud_prev = 0;
    setup_wave();
    clear_screen();
    dynamics();
    draw_hud();
    last_ticks = ticks;
    for (;;) {
        int input, dt, s, near_hud;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 6) dt = 6;
        input = read_input();
        for (s = 0; s < dt; s++)
            step_game(input, s == 0 && (input & MOVE_DOWN) &&
                      !(prev_input & MOVE_DOWN));
        prev_input = input;
        frame_no++;
        near_hud = dynamics();
        if (hud_dirty || (near_hud_prev && !near_hud))
            draw_hud();
        near_hud_prev = near_hud;
        dbg_ast_x = dbg_ast_y = -1;
        {
            struct obj *a;
            for (a = asts; a < asts + MAX_AST; a++)
                if (a->active) {
                    dbg_ast_x = a->x >> 4;
                    dbg_ast_y = a->y >> 4;
                    break;
                }
        }
        sfx_tick(dt, (input & MOVE_UP) && ship_state == 0,
                 saucer_active);
        if (lives <= 0 && ship_state == 0)
            return 0;
        if (ship_state != 1 && lives <= 0)
            return 0;
        if (ast_alive <= 0)
            return 1;
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo ---------------- */

static void draw_title(void)
{
    int i;
    clear_screen();
    for (i = 0; i < 50; i++)                /* estrelas */
        plot((i * 53 + 17) & 255, 6 + (i * 37) % 180, 1);
    draw_text_c(14, "ASTEROIDS", 1, 4);
    draw_text_c(42, "MC-1000", 1, 2);
    draw_ast_at(42, 92, 3, 0, 1);
    draw_ast_at(214, 84, 3, 1, 1);
    draw_ast_at(196, 128, 2, 2, 1);
    draw_ast_at(60, 134, 2, 1, 1);
    draw_ast_at(160, 66, 1, 0, 1);
    draw_ship_at(128, 104, 24, 1, 1);
    draw_saucer_at(128, 140, 1, 1);
    draw_text_c(156, "GIRE ACELERE E ATIRE", 1, 1);
    draw_text_c(164, "CIMA PROPULSAO BAIXO HIPERESPACO", 1, 1);
    if (hi_score > 0) {
        draw_text(96, 184, "RECORDE", 1, 1);
        draw_num(126, 184, hi_score, 6, 1);
    }
}

/* espera o fogo com prompt piscando (titulo e fim de jogo) */
static void blink_wait(int y, const char *prompt)
{
    int input, prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fill(28, y, 200, 7, 0);
            if ((frame_no >> 4) & 1)
                draw_text_c(y, prompt, 1, 1);
        }
    }
}

static void title_screen(void)
{
    draw_title();
    blink_wait(148, "M TECLADO - FOGO JOYSTICK");
    control_joystick_mode = input_fire_joy && !input_fire_key;
    rng_state ^= (unsigned int)ticks;
    sound_off();
}

static void game_over_screen(void)
{
    int i;
    sfx_start(3);
    for (i = 0; i < 40; i++) {
        frame_wait();
        sfx_tick(1, 0, 0);
    }
    sound_off();
    rect_fill(48, 52, 160, 76, 0);
    line_c = 1;
    draw_line(48, 52, 207, 52);
    draw_line(207, 52, 207, 127);
    draw_line(207, 127, 48, 127);
    draw_line(48, 127, 48, 52);
    draw_text_c(62, "FIM DE JOGO", 1, 3);
    draw_text(84, 92, "PONTOS", 1, 1);
    draw_num(112, 92, score, 6, 1);
    draw_text(84, 102, "RECORDE", 1, 1);
    draw_num(116, 102, hi_score, 6, 1);
    if (score >= hi_score && score > 0)
        draw_text_c(112, "NOVO RECORDE!", 1, 1);
    blink_wait(118, "FOGO VOLTA");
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
    memset((void *)page, 0xFF, 256); /* musica/shape desligados */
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
        lives = 3;
        kills = 0;
        shots_fired = 0;
        hyperspace_count = 0;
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

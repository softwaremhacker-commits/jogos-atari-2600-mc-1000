/*
 * MAZE CRAZE MC-1000 - conversao homebrew para o CCE MC-1000
 * ----------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da corrida no labirinto: voce e
 * um rival entram pelo lado esquerdo de um labirinto gerado por
 * procedimento e correm ate a saida do lado direito; criminosos
 * vagam pelos corredores e capturam quem encostar (o capturado
 * volta ao ponto de partida). O botao paralisa os criminosos
 * proximos por alguns segundos (cargas limitadas por rodada).
 * Labirintos maiores, mais criminosos e rival mais rapido a cada
 * rodada; vence a partida quem ganhar 5 rodadas. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; desenhos,
 * labirintos e sons sao originais, feitos para o MC-1000.
 * Preparado por Marcelo Coelho Silva.
 *
 * DOIS MODOS DE VIDEO, MESMO CODIGO (duvida real entre eles;
 * Marcelo decidiu em 2026-12-19 ficar com as duas versoes,
 * como jogos distintos):
 *  - Padrao (sem define): CG6, 128x192, 4 cores (porta 0x80=0x98,
 *    CSS=0: verde/amarelo/azul/vermelho). Fundo azul, paredes
 *    amarelas, jogador verde, rival e criminosos vermelhos (o
 *    rival de chapeu amarelo e mais alto; o criminoso de mascara).
 *    Labirinto de ate 15x12 celulas.
 *  - Com -DVIDEO_RG6: RG6/HGR, 256x192, 2 cores (porta 0x80=0x9E,
 *    CSS=1: branco sobre preto). Labirinto de ate 18x11 celulas,
 *    bem maior e mais fino; jogador, rival e criminosos se
 *    distinguem so pelo desenho (chapeu, listras, mascara).
 *
 * Motor reaproveitado dos portes anteriores do conjunto MC 1000
 * Software (Freeway/H.E.R.O./Berzerk, provados no MAME4droid):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - Desenho incremental: o labirinto e desenhado uma vez por
 *    rodada; dentro dela so as entidades sao apagadas
 *    (save-under dos bytes da VRAM sob cada sprite) e
 *    redesenhadas, nunca a tela toda a cada quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick (Q desce); M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco paralisa). Sem isso Q geraria
 *    sobe+desce e cancelaria.
 *  - IRQ propria de 368 Hz so contando ticks; movimento
 *    compensado por dt (passos por quadro).
 *
 * Movimento por corredores: cada entidade atravessa de celula em
 * celula com interpolacao suave; a direcao pedida fica guardada
 * e vale na proxima esquina (e inverter o sentido vale na hora).
 * O rival segue o caminho mais curto (busca em largura a partir
 * da saida) com uma taxa de erro que cai a cada rodada; metade
 * dos criminosos vaga ao acaso e metade persegue o jogador
 * (distancia de Manhattan, contornando paredes quando da).
 */

#pragma output nostreams
#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

#ifdef VIDEO_RG6
#define SW          256
#define CELLW       10
#define MAXCOLS     18
#define BASECOLS    15
#define COLSTEP     1
#define MAXROB      8
#define VIDEO_PORT  0x9E        /* RG6, CSS=1: branco/preto */
#define COL_BG      0
#define COL_WALL    1
#define COL_PLAYER  1
#define COL_RIVAL   1
#define COL_ROBBER  1
#define COL_TEXT    1
#define COL_ACCENT  1
#define COL_STUN    1
#else
#define SW          128
#define CELLW       8
#define MAXCOLS     15
#define BASECOLS    11
#define COLSTEP     1
#define MAXROB      6
#define VIDEO_PORT  0x98        /* CG6, CSS=0 */
#define COL_BG      2           /* azul */
#define COL_WALL    1           /* amarelo */
#define COL_PLAYER  0           /* verde */
#define COL_RIVAL   3           /* vermelho, chapeu amarelo */
#define COL_ROBBER  3           /* vermelho, mascara azul */
#define COL_TEXT    0           /* verde */
#define COL_ACCENT  1           /* amarelo */
#define COL_STUN    1           /* amarelo piscando */
#endif

#ifdef VIDEO_RG6
#define CELLH       15
#define MAXROWS     11
#else
#define CELLH       14
#define MAXROWS     12
#endif
#define BASEROWS    9
#define HUD_H       20
#define MAZE_Y0     22
#define WIN_ROUNDS  5
#define STUN_RANGE  2
#define STUN_TIME   100         /* quadros (~3,3 s) */
#define START_CHARGES 3

/* direcoes: 0 direita, 1 esquerda, 2 baixo, 3 cima */
static const signed char dir_dx[4] = {1, -1, 0, 0};
static const signed char dir_dy[4] = {0, 0, 1, -1};
static const signed char dir_opp[4] = {1, 0, 3, 2};
/* avanco por passo (prog 0..255 por celula), ~1,4 px/quadro */
#define INC_H  (358 / CELLW)
#define INC_V  (358 / CELLH)

static void rect_fast(int x, int y, int w, int h, unsigned char c);

#ifdef VIDEO_RG6
/* RG6: 1 bit por pixel, 32 bytes por linha. Span em assembly
 * (x/y/w/h ja recortados pelo wrapper) + wrapper em C. */
static void rect_span(int x, int y, int w, int h, unsigned char c);
#asm
_rect_span:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    or a
    jr z,rg_pat0
    ld a,$FF
rg_pat0:
    ld (rg_pat),a
    ld a,(ix+6)
    ld (rg_h),a
    ld a,(ix+8)
    ld (rg_w),a
    ld a,(ix+10)
    ld (rg_y),a
    ld a,(ix+12)
    ld (rg_x),a
    pop ix
    ld a,(rg_x)
    ld b,a
    ld a,(rg_w)
    add a,b
    dec a
    ld (rg_x2),a
    ld a,b
    srl a
    srl a
    srl a
    ld (rg_bx),a
    ld a,(rg_x2)
    srl a
    srl a
    srl a
    ld c,a
    ld a,(rg_bx)
    ld b,a
    ld a,c
    sub b
    ld (rg_n),a
    ld a,(rg_x)
    and 7
    ld e,a
    ld d,0
    ld hl,rg_m1tab
    add hl,de
    ld a,(hl)
    ld (rg_m1),a
    ld a,(rg_x2)
    and 7
    ld e,a
    ld d,0
    ld hl,rg_m2tab
    add hl,de
    ld a,(hl)
    ld (rg_m2),a
    ld a,(rg_m1)
    ld b,a
    cpl
    ld (rg_nm1),a
    ld a,(rg_pat)
    and b
    ld (rg_pat1),a
    ld a,(rg_m2)
    ld b,a
    cpl
    ld (rg_nm2),a
    ld a,(rg_pat)
    and b
    ld (rg_pat2),a
    ld a,(rg_m1)
    ld b,a
    ld a,(rg_m2)
    and b
    ld b,a
    cpl
    ld (rg_nm),a
    ld a,(rg_pat)
    and b
    ld (rg_patm),a
    ld a,(rg_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(rg_bx)
    ld e,a
    ld d,0
    add hl,de
    ld a,(rg_h)
    ld (rg_rows),a
rg_row:
    push hl
    ld a,(rg_n)
    or a
    jr z,rg_single
    ld a,(rg_nm1)
    and (hl)
    ld b,a
    ld a,(rg_pat1)
    or b
    ld (hl),a
    inc hl
    ld a,(rg_n)
    dec a
    jr z,rg_last
    ld b,a
    ld a,(rg_pat)
rg_mid:
    ld (hl),a
    inc hl
    djnz rg_mid
rg_last:
    ld a,(rg_nm2)
    and (hl)
    ld b,a
    ld a,(rg_pat2)
    or b
    ld (hl),a
    jr rg_next
rg_single:
    ld a,(rg_nm)
    and (hl)
    ld b,a
    ld a,(rg_patm)
    or b
    ld (hl),a
rg_next:
    pop hl
    ld de,32
    add hl,de
    ld a,(rg_rows)
    dec a
    ld (rg_rows),a
    jr nz,rg_row
    ret
rg_pat: db 0
rg_pat1: db 0
rg_pat2: db 0
rg_patm: db 0
rg_m1: db 0
rg_m2: db 0
rg_nm1: db 0
rg_nm2: db 0
rg_nm: db 0
rg_m1tab: db $FF,$7F,$3F,$1F,$0F,$07,$03,$01
rg_m2tab: db $80,$C0,$E0,$F0,$F8,$FC,$FE,$FF
rg_x: db 0
rg_x2: db 0
rg_y: db 0
rg_w: db 0
rg_h: db 0
rg_bx: db 0
rg_n: db 0
rg_rows: db 0
#endasm

static void rect_fast(int x, int y, int w, int h, unsigned char c)
{
    if (y < 0) { h += y; y = 0; }
    if (y + h > 192) h = 192 - y;
    if (x < 0) { w += x; x = 0; }
    if (x + w > 256) w = 256 - x;
    if (w <= 0 || h <= 0) return;
    while (w > 0) {
        int chunk = w > 128 ? 128 : w;
        rect_span(x, y, chunk, h, c);
        x += chunk;
        w -= chunk;
    }
}
#else
/* CG6: plot/rect_fast em assembly, reaproveitados do Freeway v2 */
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
#endif

#define plot(x, y, c) rect_fast(x, y, 1, 1, c)

/* ---------------- fonte 3x5 original (15 bits por glifo) ---- */
static const char font_chars[] = " 0123456789ABCDEFGHIJKLMNOPRSTUVYZ-!";
static const unsigned int font_bits[] = {
    0x0000, 0xF6DE, 0x592E, 0xE7CE, 0xE59E, 0xB792, 0xF39E, 0xF3DE, 0xE524, 0xF7DE, 0xF79E, 0x57DA, 0xD75C, 0x7246, 0xD6DC, 0xF34E, 0xF348, 0x72D6, 0xB7DA, 0xE92E, 0x24D4, 0xB75A, 0x924E, 0xBFDA, 0xBFFA, 0x56D4, 0xD748, 0xD75A, 0x711C, 0xE924, 0xB6DE, 0xB6D4, 0xB524, 0xE54E, 0x0380, 0x4904
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    int r, col, idx;
    unsigned int bits;
    for (; *s; s++) {
        idx = 0;
        while (font_chars[idx] && font_chars[idx] != *s)
            idx++;
        bits = font_bits[idx];
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++) {
                if (bits & 0x8000)
                    rect_fast(x + col * scale, y + r * scale,
                              scale, scale, c);
                bits <<= 1;
            }
        x += 4 * scale;
    }
}

static void draw_center(int y, const char *s, unsigned char c,
                        int scale)
{
    int n = 0;
    while (s[n]) n++;
    draw_text((SW - (n * 4 * scale - scale)) / 2, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c, int scale)
{
    char buf[8];                /* placar de 6 digitos nao estoura */
    int i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, scale);
}

/* ---------------- sprites originais 7x11 ------------------- */
/* Cada sprite e uma lista de retangulos (dx, dy, largura) em
 * relacao ao centro, terminada em dx=99; os dois primeiros
 * retangulos sao o chapeu/bone (cor de destaque). Jogador:
 * chapeu de aba larga. Rival: bone e camisa listrada.
 * Criminoso: mascara nos olhos. Desenhos originais. */
static const signed char spr_player[] = {
    -2,-5,5, -3,-4,7,                 /* chapeu */
    -2,-3,5, -2,-2,1, 0,-2,1, 2,-2,1, -2,-1,5,
    -3,0,7, -2,1,5, -2,2,5,
    -2,3,1, 0,3,1, 2,3,1, -2,4,1, 0,4,1, 2,4,1,
    -3,5,2, 2,5,2, 99
};
static const signed char spr_rival[] = {
    -1,-5,3, -2,-4,5,                 /* bone */
    -2,-3,5, -2,-2,1, 0,-2,1, 2,-2,1, -2,-1,5,
    -2,0,1, 0,0,1, 2,0,1, -2,1,5,
    -2,2,1, 0,2,1, 2,2,1, -2,3,5,
    -2,4,1, 0,4,1, 2,4,1, -3,5,2, 2,5,2, 99
};
static const signed char spr_robber[] = {
    -2,-5,5, -3,-4,7,                 /* cabeca e mascara */
    -3,-3,3, 1,-3,3, -3,-2,7, -2,-1,5,
    -3,0,7, -2,1,5, -2,2,1, 2,2,1,
    -2,3,1, 0,3,1, 2,3,1, -2,4,1, 0,4,1, 2,4,1,
    -3,5,2, 2,5,2, 99
};

static void draw_sprite(int px, int py, const signed char *spr,
                        unsigned char c, unsigned char hat)
{
    int i = 0;
    while (spr[i] != 99) {
        rect_fast(px + spr[i], py + spr[i + 1], spr[i + 2], 1,
                  i < 6 ? hat : c);
        i += 3;
    }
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
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;   /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;  /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) != 0 ||  /* M */
                     (scan_line(0xEF) & 0x08) != 0;    /* espaco */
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

/* ---------------- som (AY-3-8910), sons originais ------------- */
static int sfx_frames;
static int sfx_kind;

static void ay_write(unsigned char reg, unsigned char val)
{
    z80_outp(0x20, reg);
    z80_outp(0x60, val);
}

static void ay_tone(int period, int vol)
{
    ay_write(0, (unsigned char)period);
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
    int reg;
    ay_write(7, AY_MIXER);
    for (reg = 0; reg < 14; reg++)
        if (reg != 7)
            ay_write((unsigned char)reg, 0);
    sfx_frames = 0;
}

/* 1 paralisia 2 captura 3 vitoria 4 derrota 5 largada */
static void sfx_start(int kind)
{
    static const unsigned char dur[6] = {0, 16, 30, 50, 50, 14};
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static void sfx_tick(int dt)
{
    int el;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0);
        ay_noise(16, 0);
        return;
    }
    el = sfx_frames;
    if (sfx_kind == 1) {                /* zap descendente */
        ay_tone(60 + (16 - el) * 30, 11);
    } else if (sfx_kind == 2) {         /* captura: tom grave */
        ay_tone(380 - (30 - el) * 6, 12);
        ay_noise(14, 5);
    } else if (sfx_kind == 3) {         /* vitoria: sobe em degraus */
        ay_tone(286 - ((50 - el) / 10) * 38, 11);
    } else if (sfx_kind == 4) {         /* derrota: desce */
        ay_tone(150 + ((50 - el) / 10) * 44, 11);
    } else if (sfx_kind == 5) {         /* largada */
        ay_tone(191, 10);
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ---- */
int player_x, player_y, rival_x, rival_y;
int player_cx, player_cy, rival_cx, rival_cy;
int round_no, wins_player, wins_rival;
unsigned int score;
int charges, robbers_active, game_state;  /* 0 titulo 1 jogo 2 fim 3 banner */
int maze_cols, maze_rows, exit_row;
int captures_player, captures_rival, stuns_used;
int last_winner, last_bonus, robber_stride;
int frame_no;

/* Entidade: cx,cy celula atual; tx,ty celula destino (tx pode ser
 * maze_cols, a saida); prog 0..255 entre as duas; dir -1 parado;
 * px,py centro em pixels. Tudo em byte (layout fixo p/ o
 * smoke test: cx0 cy1 tx2 ty3 prog4 dir5 px6 py7 active8
 * stunned9 invuln10 speed11 inc_h12 inc_v13 kind14). */
struct Ent {
    unsigned char cx, cy, tx, ty, prog;
    signed char dir;
    unsigned char px, py, active, stunned, invuln, speed;
    unsigned char inc_h, inc_v, kind;
};
struct Ent ents[2 + MAXROB];
#define player_ent ents[0]
#define rival_ent ents[1]
#define robbers (ents + 2)
/* paredes: vwall[c*MAXROWS+r] entre (c,r) e (c+1,r);
 *          hwall[c*(MAXROWS-1)+r] entre (c,r) e (c,r+1) */
unsigned char vwall[(MAXCOLS - 1) * MAXROWS];
unsigned char hwall[MAXCOLS * (MAXROWS - 1)];

static int maze_x0;
static int rival_err_pct, robber_speed_pct;
static int round_frames;
static int prev_input;
static unsigned int rng_state, base_seed;
static unsigned char dist_exit[MAXCOLS * MAXROWS];
static unsigned int bfs_queue[64];

static int iabs(int v) { return v < 0 ? -v : v; }
static int cap_hi(int v, int hi) { return v > hi ? hi : v; }

static unsigned int rng_next(void)
{
    unsigned int x = rng_state;
    x ^= x << 7;
    x ^= x >> 9;
    x ^= x << 8;
    rng_state = x ? x : 1;
    return rng_state;
}

static int rand_below(int n)
{
    return (int)(((rng_next() >> 8) * (unsigned int)n) >> 8);
}

#ifdef VIDEO_RG6
#define cell_px(c) (maze_x0 + ((c) << 3) + ((c) << 1) + 5)
#else
#define cell_px(c) (maze_x0 + ((c) << 3) + 4)
#endif
#ifdef VIDEO_RG6
#define cell_py(r) (MAZE_Y0 + ((r) << 4) - (r) + 7)
#else
#define cell_py(r) (MAZE_Y0 + ((r) << 4) - ((r) << 1) + 7)
#endif

static void ent_sync_px(struct Ent *e)
{
#ifdef VIDEO_RG6
    static const unsigned char off_v[16] =
        {0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14};
#else
    static const unsigned char off_v[16] =
        {0,0,1,2,3,4,5,6,7,7,8,9,10,11,12,13};
#endif
#ifdef VIDEO_RG6
    static const unsigned char off_h[16] =
        {0,0,1,1,2,3,3,4,5,5,6,6,7,8,8,9};
#else
    static const unsigned char off_h[16] =
        {0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7};
#endif
    e->px = (unsigned char)cell_px(e->cx);
    e->py = (unsigned char)cell_py(e->cy);
    if (e->dir >= 0) {
        e->px = (unsigned char)(e->px +
                dir_dx[e->dir] * off_h[e->prog >> 4]);
        e->py = (unsigned char)(e->py +
                dir_dy[e->dir] * off_v[e->prog >> 4]);
    }
}

/* pode ir de (c,r) na direcao dir? allow_exit: sair pela direita */
static int can_move(int c, int r, int dir, int allow_exit)
{
    int nc = c + dir_dx[dir], nr = r + dir_dy[dir];
    if (dir == 0 && c == maze_cols - 1)
        return allow_exit && r == exit_row;
    if (nc < 0 || nc >= maze_cols || nr < 0 || nr >= maze_rows)
        return 0;
    if (dir == 0) return !vwall[c * MAXROWS + r];
    if (dir == 1) return !vwall[(c - 1) * MAXROWS + r];
    if (dir == 2) return !hwall[c * (MAXROWS - 1) + r];
    return !hwall[c * (MAXROWS - 1) + (r - 1)];
}

/* busca em largura: distancia de cada celula ate (tc,tr),
 * em byte (255 = nao alcancada; caminho real fica bem abaixo) */
static void bfs(int tc, int tr, unsigned char *dist)
{
    int i, head = 0, tail = 0, count = 0;
    for (i = 0; i < MAXCOLS * MAXROWS; i++)
        dist[i] = 255;
    dist[tc * MAXROWS + tr] = 0;
    bfs_queue[tail] = (unsigned int)(tc * 16 + tr);
    tail = (tail + 1) & 63;
    count++;
    while (count > 0) {
        unsigned int v = bfs_queue[head];
        int c, r, d, nd;
        head = (head + 1) & 63;
        count--;
        c = (int)(v >> 4); r = (int)(v & 15);
        nd = dist[c * MAXROWS + r] + 1;
        if (nd > 250)
            continue;
        for (d = 0; d < 4; d++) {
            int nc, nr;
            if (!can_move(c, r, d, 0))
                continue;
            nc = c + dir_dx[d];
            nr = r + dir_dy[d];
            if (dist[nc * MAXROWS + nr] != 255)
                continue;
            dist[nc * MAXROWS + nr] = (unsigned char)nd;
            if (count < 64) {
                bfs_queue[tail] = (unsigned int)(nc * 16 + nr);
                tail = (tail + 1) & 63;
                count++;
            }
        }
    }
}

/* ---------------- geracao do labirinto ------------------------ */

/* Divisao recursiva: cada parede nova nasce com uma passagem,
 * entao toda celula continua alcancavel (labirinto perfeito) e
 * sao poucas chamadas ao gerador aleatorio: gera num instante. */
static void gen_divide(int c0, int r0, int w, int h)
{
    int i, wall, gap;
    if (w < 2 && h < 2)
        return;
    if (w >= h && w >= 2) {             /* parede vertical */
        wall = c0 + rand_below(w - 1);
        gap = r0 + rand_below(h);
        for (i = 0; i < h; i++)
            if (r0 + i != gap)
                vwall[wall * MAXROWS + r0 + i] = 1;
        gen_divide(c0, r0, wall - c0 + 1, h);
        gen_divide(wall + 1, r0, c0 + w - wall - 1, h);
    } else {                            /* parede horizontal */
        wall = r0 + rand_below(h - 1);
        gap = c0 + rand_below(w);
        for (i = 0; i < w; i++)
            if (c0 + i != gap)
                hwall[(c0 + i) * (MAXROWS - 1) + wall] = 1;
        gen_divide(c0, r0, w, wall - r0 + 1);
        gen_divide(c0, wall + 1, w, r0 + h - wall - 1);
    }
}

static void gen_maze_once(void)
{
    int i;
    for (i = 0; i < (MAXCOLS - 1) * MAXROWS; i++) vwall[i] = 0;
    for (i = 0; i < MAXCOLS * (MAXROWS - 1); i++) hwall[i] = 0;
    gen_divide(0, 0, maze_cols, maze_rows);
    /* abre atalhos: remove parte das paredes internas */
    for (i = maze_cols * maze_rows / 6; i > 0; i--) {
        if (rand_below(2))
            vwall[rand_below(maze_cols - 1) * MAXROWS +
                  rand_below(maze_rows)] = 0;
        else
            hwall[rand_below(maze_cols) * (MAXROWS - 1) +
                  rand_below(maze_rows - 1)] = 0;
    }
}

static int start_row_player(void) { return 1; }
static int start_row_rival(void) { return maze_rows - 2; }

static void gen_maze(void)
{
    int attempt;
    exit_row = maze_rows / 3 + rand_below(maze_rows / 3 + 1);
    for (attempt = 0; attempt < 14; attempt++) {
        int d1, d2, diff, tol;
        gen_maze_once();
        bfs(maze_cols - 1, exit_row, dist_exit);
        d1 = dist_exit[0 * MAXROWS + start_row_player()];
        d2 = dist_exit[0 * MAXROWS + start_row_rival()];
        diff = iabs(d1 - d2);
        tol = 5 + (d1 < d2 ? d1 : d2) / 5;
        if (diff <= tol)
            break;              /* corrida justa o bastante */
    }
}

static void ent_place(struct Ent *e, int c, int r, int speed,
                      int kind)
{
    e->cx = e->tx = (unsigned char)c;
    e->cy = e->ty = (unsigned char)r;
    e->prog = 0;
    e->dir = -1;
    e->active = 1;
    e->stunned = 0;
    e->invuln = 0;
    e->speed = (unsigned char)speed;
    e->inc_h = (unsigned char)(INC_H * speed / 100);
    e->inc_v = (unsigned char)(INC_V * speed / 100);
    e->kind = (unsigned char)kind;
    ent_sync_px(e);
}

static void setup_round(int round)
{
    int i, nrob;
    maze_cols = cap_hi(BASECOLS + (round - 1) * COLSTEP, MAXCOLS);
    maze_rows = cap_hi(BASEROWS + (round - 1) / 2, MAXROWS);
    maze_x0 = (SW - maze_cols * CELLW) / 2;
    rng_state = (unsigned int)(base_seed + round * 0x9E37U);
    if (!rng_state) rng_state = 1;
    gen_maze();
    rival_err_pct = 26 - round * 3;
    if (rival_err_pct < 6) rival_err_pct = 6;
    robber_speed_pct = cap_hi(62 + round * 2, 80);
    ent_place(&player_ent, 0, start_row_player(), 100, 0);
    ent_place(&rival_ent, 0, start_row_rival(),
              cap_hi(82 + round * 3, 97), 1);
    nrob = cap_hi(1 + round, MAXROB);
    robbers_active = nrob;
    for (i = 0; i < MAXROB; i++) {
        int c = 3, r = 0, tries;
        robbers[i].active = 0;
        if (i >= nrob)
            continue;
        for (tries = 0; tries < 80; tries++) {
            c = 2 + rand_below(maze_cols - 2);
            r = rand_below(maze_rows);
            if (dist_exit[c * MAXROWS + r] >= 3 &&
                c + iabs(r - start_row_player()) >= 5 &&
                c + iabs(r - start_row_rival()) >= 5)
                break;
        }
        ent_place(&robbers[i], c, r, robber_speed_pct, 2);
    }
    charges = START_CHARGES;
    round_frames = 0;
    prev_input = 0xFFFF;
}

/* ---------------- desenho ------------------------ */
static int hud_val[6];

static void hud_num(int idx, int x, int y, int digits, int value,
                    int scale)
{
    if (value == hud_val[idx])
        return;
    hud_val[idx] = value;
    rect_fast(x, y, digits * 4 * scale, 5 * scale, COL_BG);
    draw_num(x, y, (unsigned int)value, digits, COL_ACCENT, scale);
}

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect_fast(0, 0, SW, HUD_H, COL_BG);
        rect_fast(0, HUD_H - 1, SW, 1, COL_TEXT);
        for (i = 0; i < 6; i++) hud_val[i] = -1;
#ifdef VIDEO_RG6
        draw_text(8, 1, "VOCE", COL_TEXT, 2);
        draw_text(104, 1, "RODADA", COL_TEXT, 2);
        draw_text(196, 1, "RIVAL", COL_TEXT, 2);
        draw_text(8, 12, "PTS", COL_TEXT, 1);
        draw_text(104, 12, "PARALISA", COL_TEXT, 1);
        draw_text(216, 12, "SAIDA", COL_TEXT, 1);
        plot(238, 14, COL_ACCENT);
        plot(239, 13, COL_ACCENT);
        plot(239, 15, COL_ACCENT);
#else
        draw_text(2, 2, "VOCE", COL_TEXT, 1);
        draw_text(42, 2, "RODADA", COL_TEXT, 1);
        draw_text(92, 2, "RIVAL", COL_TEXT, 1);
        draw_text(2, 12, "PTS", COL_TEXT, 1);
        draw_text(44, 12, "PARALISA", COL_TEXT, 1);
        draw_text(102, 12, "SAIDA", COL_TEXT, 1);
#endif
    }
#ifdef VIDEO_RG6
    hud_num(0, 44, 1, 1, wins_player, 2);
    hud_num(1, 156, 1, 2, round_no, 2);
    hud_num(2, 240, 1, 1, wins_rival, 2);
    hud_num(3, 24, 12, 5, (int)score, 1);
#else
    hud_num(0, 20, 2, 1, wins_player, 1);
    hud_num(1, 68, 2, 2, round_no, 1);
    hud_num(2, 114, 2, 1, wins_rival, 1);
    hud_num(3, 16, 12, 5, (int)score, 1);
#endif
    if (force || charges != hud_val[5]) {
        hud_val[5] = charges;
#ifdef VIDEO_RG6
        rect_fast(150, 12, START_CHARGES * 6, 5, COL_BG);
        for (i = 0; i < charges; i++)
            rect_fast(150 + i * 6, 12, 4, 5, COL_ACCENT);
#else
        rect_fast(78, 12, START_CHARGES * 6, 5, COL_BG);
        for (i = 0; i < charges; i++)
            rect_fast(78 + i * 6, 12, 4, 5, COL_ACCENT);
#endif
    }
}

/* desenha as 4 bordas de uma celula (paredes internas, moldura
 * com as entradas a esquerda e a saida a direita) */
static void vseg(int x, int y)
{
    rect_fast(x, y, 2, CELLH, COL_WALL);
}

static void draw_cell_walls(int c, int r)
{
    int x = maze_x0 + c * CELLW;
    int y = MAZE_Y0 + r * CELLH;
    if (c == 0) {
        if (r != start_row_player() && r != start_row_rival())
            vseg(x - 1, y);
    } else if (vwall[(c - 1) * MAXROWS + r]) {
        vseg(x - 1, y);
    }
    if (c == maze_cols - 1) {
        if (r != exit_row)
            vseg(x + CELLW - 1, y);
        else
            rect_fast(x + CELLW - 1, y + 3, 2, CELLH - 6,
                      COL_ACCENT);
    } else if (vwall[c * MAXROWS + r]) {
        vseg(x + CELLW - 1, y);
    }
    if (r == 0 || hwall[c * (MAXROWS - 1) + (r - 1)])
        rect_fast(x, y - 1, CELLW, 2, COL_WALL);
    if (r == maze_rows - 1 || hwall[c * (MAXROWS - 1) + r])
        rect_fast(x, y + CELLH - 1, CELLW, 2, COL_WALL);
}

static void draw_maze(void)
{
    int c, r;
    rect_fast(0, HUD_H, SW, 192 - HUD_H, COL_BG);
    for (c = 0; c < maze_cols; c++)
        for (r = 0; r < maze_rows; r++)
            draw_cell_walls(c, r);
    /* setas de entrada na margem esquerda, se couber */
    if (maze_x0 >= 7) {
        int rows2[2], i;
        rows2[0] = start_row_player();
        rows2[1] = start_row_rival();
        for (i = 0; i < 2; i++) {
            int cy = cell_py(rows2[i]);
            int x = maze_x0 - 6;
            rect_fast(x, cy - 1, 4, 2, COL_ACCENT);
            plot(x + 4, cy - 2, COL_ACCENT);
            plot(x + 4, cy + 1, COL_ACCENT);
            plot(x + 5, cy - 1, COL_ACCENT);
            plot(x + 5, cy, COL_ACCENT);
        }
    }
}

/* save-under: guarda os bytes da VRAM sob cada sprite antes de
 * desenhar e restaura ao apagar (rapido, sem redesenhar parede) */
#ifdef VIDEO_RG6
#define SAVE_WB 2
#else
#define SAVE_WB 3
#endif
#define SAVE_H 11
static unsigned char save_buf[(2 + MAXROB) * SAVE_WB * SAVE_H];
static unsigned char save_bx[2 + MAXROB], save_y[2 + MAXROB];
static unsigned char save_on[2 + MAXROB];

static void save_under(int slot, int x, int y)
{
    int r;
    unsigned char *dst = save_buf + slot * SAVE_WB * SAVE_H;
    unsigned char *p;
#ifdef VIDEO_RG6
    save_bx[slot] = (unsigned char)(x >> 3);
#else
    save_bx[slot] = (unsigned char)(x >> 2);
#endif
    save_y[slot] = (unsigned char)y;
    save_on[slot] = 1;
    p = (unsigned char *)(0x8000 + y * 32 + save_bx[slot]);
    for (r = 0; r < SAVE_H; r++, p += 32, dst += SAVE_WB)
        memcpy(dst, p, SAVE_WB);
}

static void restore_under(int slot)
{
    int r;
    unsigned char *srcp = save_buf + slot * SAVE_WB * SAVE_H;
    unsigned char *p;
    if (!save_on[slot])
        return;
    save_on[slot] = 0;
    p = (unsigned char *)(0x8000 + save_y[slot] * 32 +
                          save_bx[slot]);
    for (r = 0; r < SAVE_H; r++, p += 32, srcp += SAVE_WB)
        memcpy(p, srcp, SAVE_WB);
}

static void draw_ent(int slot)
{
    struct Ent *e = &ents[slot];
    if (!e->active)
        return;
    if (e->kind != 2 && e->invuln && (frame_no & 2))
        return;                 /* piscando apos captura */
    save_under(slot, e->px - 4, e->py - 5);
    if (e->kind == 0) {
        draw_sprite(e->px, e->py, spr_player, COL_PLAYER,
                    COL_ACCENT);
    } else if (e->kind == 1) {
        draw_sprite(e->px, e->py, spr_rival, COL_RIVAL,
                    COL_ACCENT);
    } else {
        unsigned char c = e->stunned ? COL_STUN : COL_ROBBER;
        draw_sprite(e->px, e->py, spr_robber, c, c);
        if (e->stunned && (frame_no & 4)) {
            /* estrelinhas da paralisia */
            plot(e->px - 4, e->py - 5, COL_ACCENT);
            plot(e->px + 4, e->py - 5, COL_ACCENT);
        }
    }
}

static void erase_entities(void)
{
    int i;
    for (i = 1 + MAXROB; i >= 0; i--)
        restore_under(i);
}

static void draw_entities(void)
{
    int i;
    for (i = 1 + MAXROB; i >= 0; i--)
        draw_ent(i);
}

static void draw_scene(void)
{
    draw_hud(1);
    draw_maze();
    draw_entities();
}

static void mirror_score(void)
{
    unsigned int s = score / 10;
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(s > 255 ? 255 : s);       /* MC_SCOREA */
    s = (unsigned int)wins_rival;
    *(volatile unsigned char *)0x0124 =
        (unsigned char)s;                          /* MC_SCOREB */
}

static void sync_mirrors(void)
{
    player_x = player_ent.px;
    player_y = player_ent.py;
    player_cx = player_ent.cx;
    player_cy = player_ent.cy;
    rival_x = rival_ent.px;
    rival_y = rival_ent.py;
    rival_cx = rival_ent.cx;
    rival_cy = rival_ent.cy;
}

/* ---------------- IA e movimento ------------------------ */
/* Escolhe a proxima direcao de uma entidade da IA: mode 1 segue
 * o caminho mais curto ate a saida (busca em largura; a saida
 * vale -1), mode 2 persegue o jogador por distancia de
 * Manhattan, mode 0 vaga ao acaso. err_pct = chance de escolher
 * qualquer direcao. avoid_rev = nao volta pelo caminho que
 * veio, salvo beco. */
static int choose_dir(struct Ent *e, int mode,
                      int err_pct, int allow_exit, int avoid_rev)
{
    int opts[4], n = 0, d, best, bestd;
    for (d = 0; d < 4; d++) {
        if (!can_move(e->cx, e->cy, d, allow_exit))
            continue;
        if (avoid_rev && e->dir >= 0 && d == dir_opp[e->dir])
            continue;
        opts[n++] = d;
    }
    if (n == 0) {
        if (e->dir >= 0 &&
            can_move(e->cx, e->cy, dir_opp[e->dir], allow_exit))
            return dir_opp[e->dir];
        return -1;
    }
    if (!mode || rand_below(100) < err_pct)
        return opts[rand_below(n)];
    best = opts[0];
    bestd = 10000;
    for (d = 0; d < n; d++) {
        int dir = opts[d], dd;
        if (mode == 1 && dir == 0 && e->cx == maze_cols - 1)
            dd = -1;                    /* a saida */
        else if (mode == 1)
            dd = dist_exit[(e->cx + dir_dx[dir]) * MAXROWS +
                           (e->cy + dir_dy[dir])];
        else
            dd = iabs(e->cx + dir_dx[dir] - player_ent.cx) +
                 iabs(e->cy + dir_dy[dir] - player_ent.cy);
        if (dd < bestd) {
            bestd = dd;
            best = dir;
        }
    }
    return best;
}

static int ai_dir(struct Ent *e, int idx)
{
    if (e->kind == 1)                  /* rival: rumo a saida */
        return choose_dir(e, 1, rival_err_pct, 1, 0);
    if ((idx & 1) && rand_below(100) < 72)
        return choose_dir(e, 2, 0, 0, 1);  /* persegue */
    return choose_dir(e, 0, 0, 0, 1);               /* vaga */
}

/* avanca uma entidade um passo; desired = direcao pedida ou -1.
 * Devolve 1 se cruzou a saida. */
static int ent_step(struct Ent *e, int desired, int idx)
{
    int inc, np, d;
    if (!e->active || e->stunned)
        return 0;
    if (e->dir >= 0 && desired >= 0 &&
        desired == dir_opp[e->dir] && e->tx < maze_cols) {
        if (e->prog == 0) {
            e->dir = -1;                /* recomeca do centro */
            e->tx = e->cx;
            e->ty = e->cy;
        } else {
            /* inverte no meio do corredor */
            unsigned char tc = e->cx, tr = e->cy;
            e->cx = e->tx; e->cy = e->ty;
            e->tx = tc; e->ty = tr;
            e->prog = (unsigned char)(256 - e->prog);
            e->dir = (signed char)desired;
        }
    }
    if (e->dir < 0) {
        d = desired;
        if (d < 0 && e->kind) d = ai_dir(e, idx);
        if (d < 0 || !can_move(e->cx, e->cy, d, e->kind != 2)) {
            ent_sync_px(e);
            return 0;
        }
        e->dir = (signed char)d;
        e->tx = (unsigned char)(e->cx + dir_dx[d]);
        e->ty = (unsigned char)(e->cy + dir_dy[d]);
        e->prog = 0;
    }
    inc = e->dir < 2 ? e->inc_h : e->inc_v;
    if (inc < 4) inc = 4;
    np = e->prog + inc;
    if (e->tx >= maze_cols && np >= 110) {
        e->prog = (unsigned char)np;
        ent_sync_px(e);
        return 1;                       /* saiu! */
    }
    if (np >= 256) {
        e->cx = e->tx;
        e->cy = e->ty;
        e->prog = (unsigned char)(np - 256);
        e->dir = -1;
        d = e->kind ? ai_dir(e, idx) : desired;
        if (d >= 0 && can_move(e->cx, e->cy, d, e->kind != 2)) {
            e->dir = (signed char)d;
            e->tx = (unsigned char)(e->cx + dir_dx[d]);
            e->ty = (unsigned char)(e->cy + dir_dy[d]);
        } else {
            e->tx = e->cx;
            e->ty = e->cy;
            e->prog = 0;
        }
    } else {
        e->prog = (unsigned char)np;
    }
    ent_sync_px(e);
    return 0;
}

static void capture(struct Ent *victim, struct Ent *robber,
                    int is_player)
{
    int r = is_player ? start_row_player() : start_row_rival();
    ent_place(victim, 0, r, victim->speed, victim->kind);
    victim->invuln = 75;
    robber->stunned = 50;
    if (is_player) captures_player++;
    else captures_rival++;
    sfx_start(2);
}

static void check_captures(void)
{
    int i;
    for (i = 0; i < MAXROB; i++) {
        struct Ent *rb = &robbers[i];
        if (!rb->active || rb->stunned)
            continue;
        if (!player_ent.invuln &&
            iabs(rb->px - player_ent.px) < 6 &&
            iabs(rb->py - player_ent.py) < 8)
            capture(&player_ent, rb, 1);
        else if (!rival_ent.invuln &&
                 iabs(rb->px - rival_ent.px) < 6 &&
                 iabs(rb->py - rival_ent.py) < 8)
            capture(&rival_ent, rb, 0);
    }
}

static void try_stun(void)
{
    int i, hit = 0;
    if (charges <= 0)
        return;
    for (i = 0; i < MAXROB; i++) {
        struct Ent *rb = &robbers[i];
        if (!rb->active)
            continue;
        if (iabs(rb->cx - player_ent.cx) +
            iabs(rb->cy - player_ent.cy) <= STUN_RANGE ||
            iabs(rb->tx - player_ent.cx) +
            iabs(rb->ty - player_ent.cy) <= STUN_RANGE) {
            if (rb->stunned < STUN_TIME)
                rb->stunned = STUN_TIME;
            hit = 1;
        }
    }
    if (!hit)
        return;                 /* sem alvo: nao gasta a carga */
    charges--;
    stuns_used++;
    sfx_start(1);
}

/* ---------------- rodada e partida ------------------------ */
static int input_dir(int input)
{
    if (input & MOVE_RIGHT) return 0;
    if (input & MOVE_LEFT) return 1;
    if (input & MOVE_DOWN) return 2;
    if (input & MOVE_UP) return 3;
    return -1;
}

static int play_round(void)
{
    unsigned int last_ticks = ticks;
    int winner = 0;
    sfx_start(5);
    while (!winner) {
        int input, dt, step, desired;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 6) dt = 6;
        frame_no++;
        round_frames += dt;

        erase_entities();
        input = read_input();
        desired = input_dir(input);
        if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE))
            try_stun();
        prev_input = input;

        for (step = 0; step < dt && !winner; step++) {
            int i;
            for (i = 0; i < 2 + MAXROB && !winner; i++)
                if (ent_step(&ents[i], i == 0 ? desired : -1, i))
                    winner = i + 1;
            if (!winner)
                check_captures();
        }
        {
            int i;
            for (i = 0; i < 2 + MAXROB; i++) {
                if (ents[i].invuln > dt)
                    ents[i].invuln -= (unsigned char)dt;
                else
                    ents[i].invuln = 0;
                if (ents[i].stunned > dt)
                    ents[i].stunned -= (unsigned char)dt;
                else
                    ents[i].stunned = 0;
            }
        }
        sync_mirrors();
        draw_entities();
        draw_hud(0);
        sfx_tick(dt);
        frame_wait();
    }
    return winner;
}

static void draw_box(int x, int y, int w, int h)
{
    rect_fast(x, y, w, h, COL_TEXT);
    rect_fast(x + 2, y + 2, w - 4, h - 4, COL_BG);
}

static void banner(int winner)
{
    int bw = SW - 24, bx = 12, by = 62, bh = 62;
    int scale = SW > 128 ? 3 : 2;
    int i;
    game_state = 3;
    erase_entities();
    draw_box(bx, by, bw, bh);
    if (winner == 1)
        draw_center(by + 8, "VOCE VENCEU!", COL_ACCENT, scale);
    else
        draw_center(by + 8, "RIVAL VENCEU", COL_ACCENT, scale);
    if (winner == 1) {
        draw_text(SW / 2 - 34, by + 8 + 5 * scale + 6, "BONUS",
                  COL_TEXT, 1);
        draw_num(SW / 2 + 2, by + 8 + 5 * scale + 6,
                 (unsigned int)last_bonus, 4, COL_ACCENT, 1);
    }
    draw_text(SW / 2 - 40, by + bh - 16, "VOCE", COL_TEXT, 1);
    draw_num(SW / 2 - 20, by + bh - 16,
             (unsigned int)wins_player, 1, COL_ACCENT, 1);
    draw_text(SW / 2 - 10, by + bh - 16, "-", COL_TEXT, 1);
    draw_num(SW / 2 - 2, by + bh - 16,
             (unsigned int)wins_rival, 1, COL_ACCENT, 1);
    draw_text(SW / 2 + 8, by + bh - 16, "RIVAL", COL_TEXT, 1);
    for (i = 0; i < 75; i++) {
        frame_no++;
        sfx_tick(1);
        frame_wait();
    }
    game_state = 1;
}

static void play_game(void)
{
    game_state = 1;
    score = 0;
    wins_player = 0;
    wins_rival = 0;
    captures_player = 0;
    captures_rival = 0;
    stuns_used = 0;
    round_no = 1;
    while (wins_player < WIN_ROUNDS && wins_rival < WIN_ROUNDS) {
        int winner, secs;
        setup_round(round_no);
        draw_scene();
        sync_mirrors();
        mirror_score();
        winner = play_round();
        last_winner = winner;
        secs = round_frames / 30;
        last_bonus = 0;
        if (winner == 1) {
            wins_player++;
            last_bonus = 100 + charges * 15 +
                         (secs < 45 ? (45 - secs) * 2 : 0);
            score += (unsigned int)last_bonus;
            sfx_start(3);
        } else {
            wins_rival++;
            sfx_start(4);
        }
        mirror_score();
        draw_hud(0);
        banner(winner);
        round_no++;
    }
}

/* ---------------- titulo e fim de jogo ------------------------ */
static int fire_pressed(int *prev)
{
    int input = read_input();
    int edge = (input & MOVE_FIRE) && !(*prev & MOVE_FIRE);
    *prev = input;
    return edge;
}

static void title_screen(void)
{
    int prev = 0xFFFF;
    int bw = SW - 16, bx = 8;
    int tscale = SW > 128 ? 4 : 2;
    game_state = 0;
    base_seed = 0xC0DE;
    round_no = 3;
    wins_player = 0;
    wins_rival = 0;
    score = 0;
    setup_round(3);
    rect_fast(0, 0, SW, 192, COL_BG);
    draw_maze();
    draw_entities();
    draw_box(bx, 26, bw, 88);
    draw_center(34, "MAZE CRAZE", COL_ACCENT, tscale);
    draw_center(34 + 5 * tscale + 8, "FUJA PARA A SAIDA",
                COL_TEXT, 1);
    draw_center(34 + 5 * tscale + 17, "ANTES DO RIVAL",
                COL_TEXT, 1);
    draw_center(34 + 5 * tscale + 30, "CRIMINOSO PEGA VOCE",
                COL_TEXT, 1);
    draw_center(34 + 5 * tscale + 39, "FOGO PARALISA ELE",
                COL_TEXT, 1);
    draw_center(100, "MARCELO COELHO SILVA", COL_ACCENT, 1);
    draw_box(bx, 122, bw, 30);
    for (;;) {
        if (fire_pressed(&prev)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return;
        }
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(bx + 3, 132, bw - 6, 12, COL_BG);
            if ((frame_no >> 4) & 1)
                draw_center(135, "M TECLADO FOGO JOYSTICK",
                            COL_ACCENT, 1);
        }
    }
}

static void game_over_screen(void)
{
    int prev = 0xFFFF;
    int bw = SW - 24, bx = 12;
    int scale = SW > 128 ? 3 : 2;
    game_state = 2;
    erase_entities();
    draw_box(bx, 52, bw, 84);
    draw_center(62, "FIM DE JOGO", COL_ACCENT, scale);
    if (wins_player > wins_rival)
        draw_center(62 + 5 * scale + 8, "VOCE VENCEU A PARTIDA!",
                    COL_TEXT, 1);
    else
        draw_center(62 + 5 * scale + 8, "O RIVAL VENCEU A PARTIDA",
                    COL_TEXT, 1);
    draw_text(SW / 2 - 34, 108, "PTS", COL_TEXT, 1);
    draw_num(SW / 2 - 16, 108, score, 5, COL_ACCENT, 1);
    draw_center(122, "FOGO VOLTA", COL_TEXT, 1);
    for (;;) {
        if (fire_pressed(&prev))
            return;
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
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    { int i; for (i = 0; i < 256; i++) page[i] = 0xFF; }
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    { int i; for (i = 0; i < 16; i++) MC_RECORD[i] = 0; }
    { int i; for (i = 0; i < 4; i++) MC_KEY0[i] = 0xFF; }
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
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, VIDEO_PORT);
    ay_init();
    *(unsigned char *)0x0038 = 0xC3;
    *(unsigned int *)0x0039 = (unsigned int)tick_isr;
    ticks = 0;
    next_frame = 0;
    frame_no = 0;
    robber_stride = (int)sizeof(struct Ent);
    __asm__("\tei\n");
    for (;;) {
        title_screen();
        base_seed = (unsigned int)(ticks ^ 0x5A5A);
        if (base_seed == 0)
            base_seed = 1;
        play_game();
        game_over_screen();
    }
    return 0;
}

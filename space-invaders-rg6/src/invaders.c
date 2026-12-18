/*
 * SPACE INVADERS MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do canhao contra a formacao de
 * invasores (Space Invaders, Atari 2600, no 7 do catalogo dos 100
 * principais do conjunto MC 1000 Software, pedido de Marcelo
 * Coelho Silva em 2026-12-18): formacao 6x6 marchando de lado a
 * lado e descendo (acelerando conforme e destruida), um tiro do
 * jogador por vez, 4 escudos que se desgastam com tiros dos dois
 * lados, tiros invasores retos e em zigue-zague, nave-mae bonus
 * cruzando o topo, pontos por fileira, vidas, onda seguinte mais
 * baixa e derrota se os invasores chegarem ao canhao. Nenhum
 * codigo, grafico ou som do cartucho original foi copiado;
 * desenhos e sons sao originais, feitos para o MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * VIDEO - DUVIDA REAL, DUAS VERSOES DA MESMA FONTE:
 * Este titulo e o caso de duvida CG6 x RG6 do conjunto, entao a
 * mesma fonte compila nos dois modos (build.sh gera as duas) para
 * o Marcelo escolher pelas imagens antes de publicar:
 *  - CG6 (-DVIDEO_RG6=0): 128x192, 4 cores, porta 0x80=0x98,
 *    CSS=0 (verde/amarelo/azul/vermelho). Fundo azul (o CG6 nao
 *    tem preto) e fileiras coloridas como no 2600: vermelho,
 *    amarelo e verde se repetindo, escudos amarelos, canhao
 *    verde, nave-mae vermelha. Custo: formacao de 107 px numa
 *    tela de 128, marcha lateral curta (~15 px por travessia).
 *  - RG6/HGR (-DVIDEO_RG6=1): 256x192, 2 cores, porta 0x80=0x9E,
 *    CSS=1 (branco sobre preto). Fundo preto de espaco, invasores
 *    maiores e mais detalhados (16x10 contra 12x8), formacao de
 *    176 px com marcha longa (~68 px), escudos maiores e tiro
 *    mais preciso. Custo: monocromatico, sem as fileiras
 *    coloridas que sao a assinatura da versao do 2600.
 * A mecanica e identica; mudam geometria, sprites e cores.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Pitfall!/Missile Command MC-1000):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada. IRQ propria
 *    de 368 Hz so contando ticks; temporizacao compensada por dt.
 *  - Desenho incremental: a cena e desenhada uma vez por onda;
 *    dentro da onda so o que muda e apagado (pela propria mascara
 *    do sprite, com a cor de fundo) e redesenhado. A formacao so
 *    e redesenhada no passo da marcha, e o intervalo entre passos
 *    cresce com o numero de invasores vivos - o custo de desenho
 *    e o ritmo se compensam como no original.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *    Mixer 0x5A: tom A (efeitos), tom B (marcha/nave-mae), ruido
 *    no C (explosoes), IOA saida (linha), IOB entrada (dados).
 *  - Joystick 1 em paralelo a linha Y1 (esquerda=Y, direita=1,
 *    fogo=9; sobe=I e desce=Q nao sao usados aqui). Quem comeca
 *    escolhe o modo: fogo = joystick; M/espaco = teclado
 *    (O/P lados, M/espaco atira). Nao misturar os modos.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#ifndef VIDEO_RG6
#define VIDEO_RG6 0
#endif

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

#if VIDEO_RG6
#define SCR_W       256
#define VIDEO_PORT  0x9E        /* RG6, CSS=1 branco/preto */
#define COL_BG      0
#define COL_A       1
#define COL_B       1
#define COL_C       1
#define COL_CANNON  1
#define COL_SHIELD  1
#define COL_MOTH    1
#define COL_SHOT    1
#define COL_ESHOT   1
#define COL_TEXT    1
#define COL_TEXT2   1
#define INV_W       16
#define INV_H       10
#define COL_SP      32
#define ROW_SP      15
#define FORM_X0     40
#define FORM_MARGIN 6
#define MARCH_STEP  4
#define CANNON_W    18
#define CANNON_H    9
#define CANNON_SPEED 3
#define MOTH_W      24
#define MOTH_H      8
#define SHIELD_W    28
#define SHIELD_H    16
#define SHIELD_COLS 14
#define SHIELD_ROWS 8
#define TITLE_SCALE 5
#define HUD_WAVE_X  176
#define HUD_WAVE_NUM_X 196
#define HUD_LIVES_X 216
#define TITLE_Y1 10
#define TITLE_Y2 34
#define TITLE_MC_Y 64
#else
#define SCR_W       128
#define VIDEO_PORT  0x98        /* CG6, CSS=0 verde/amarelo/azul/vermelho */
#define COL_GREEN   0
#define COL_YELLOW  1
#define COL_BLUE    2
#define COL_RED     3
#define COL_BG      COL_BLUE
#define COL_A       COL_RED
#define COL_B       COL_YELLOW
#define COL_C       COL_GREEN
#define COL_CANNON  COL_GREEN
#define COL_SHIELD  COL_YELLOW
#define COL_MOTH    COL_RED
#define COL_SHOT    COL_YELLOW
#define COL_ESHOT   COL_RED
#define COL_TEXT    COL_YELLOW
#define COL_TEXT2   COL_GREEN
#define INV_W       12
#define INV_H       8
#define COL_SP      19
#define ROW_SP      12
#define FORM_X0     8
#define FORM_MARGIN 2
#define MARCH_STEP  1
#define CANNON_W    14
#define CANNON_H    8
#define CANNON_SPEED 2
#define MOTH_W      16
#define MOTH_H      7
#define SHIELD_W    16
#define SHIELD_H    12
#define SHIELD_COLS 8
#define SHIELD_ROWS 6
#define TITLE_SCALE 3
#define HUD_WAVE_X  52
#define HUD_WAVE_NUM_X 70
#define HUD_LIVES_X 86
#define TITLE_Y1 12
#define TITLE_Y2 30
#define TITLE_MC_Y 52
#endif

#define SCR_H       192
#define HUD_H       12
#define MOTH_Y      16
#define FORM_Y0     30
#define COLS        6
#define ROWS        6
#define DROP        6           /* descida a cada travessia */
#define SHIELD_Y    138
#define CANNON_Y    166
#define GROUND_Y    178
#define MAX_ESHOT   3
#define SHOT_W      2
#define SHOT_H      6
#define SHOT_SPEED  4

static void rect(int x, int y, int w, int h, unsigned char c);

/* retangulo cheio em assembly (span por linha, sem recorte -
 * o wrapper em C recorta antes). O rect em C com plot por pixel
 * custava ~2000 ciclos/pixel no sdcc: titulo levava >2 s e o
 * passo da marcha travaria o jogo. */
static void rect_asm(int x, int y, int w, int h, unsigned char c);
#if VIDEO_RG6
#asm
_rect_asm:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    or a
    ld a,0
    jr z,ra_pat_ok
    ld a,$FF
ra_pat_ok:
    ld (ra_pat),a
    ld a,(ix+6)
    ld (ra_h),a
    ld a,(ix+8)
    ld (ra_w),a
    ld a,(ix+10)
    ld (ra_y),a
    ld a,(ix+12)
    ld (ra_x),a
    pop ix
    ; mascara da primeira e da ultima coluna de bytes
    ld a,(ra_x)
    and 7
    ld e,a
    ld d,0
    ld hl,ra_m1tab
    add hl,de
    ld a,(hl)
    ld (ra_m1),a
    ld a,(ra_x)
    ld b,a
    ld a,(ra_w)
    add a,b
    dec a
    ld (ra_x2),a
    and 7
    ld e,a
    ld d,0
    ld hl,ra_m2tab
    add hl,de
    ld a,(hl)
    ld (ra_m2),a
    ld a,(ra_x2)
    srl a
    srl a
    srl a
    ld b,a
    ld a,(ra_x)
    srl a
    srl a
    srl a
    ld (ra_bx),a
    ld c,a
    ld a,b
    sub c
    ld (ra_n),a
    ; p = $8000 + y*32 + x/8
    ld a,(ra_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ra_bx)
    ld e,a
    ld d,0
    add hl,de
    ld (ra_p),hl
ra_row:
    ld hl,(ra_p)
    ld a,(ra_n)
    or a
    jr z,ra_single
    ld a,(ra_m1)
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(ra_pat)
    and b
    or c
    ld (hl),a
    inc hl
    ld a,(ra_n)
    dec a
    jr z,ra_last
    ld b,a
    ld a,(ra_pat)
ra_mid:
    ld (hl),a
    inc hl
    djnz ra_mid
ra_last:
    ld a,(ra_m2)
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(ra_pat)
    and b
    or c
    ld (hl),a
    jr ra_next
ra_single:
    ld a,(ra_m1)
    ld b,a
    ld a,(ra_m2)
    and b
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(ra_pat)
    and b
    or c
    ld (hl),a
ra_next:
    ld hl,(ra_p)
    ld de,32
    add hl,de
    ld (ra_p),hl
    ld a,(ra_h)
    dec a
    ld (ra_h),a
    jr nz,ra_row
    ret
ra_m1tab: db $FF,$7F,$3F,$1F,$0F,$07,$03,$01
ra_m2tab: db $80,$C0,$E0,$F0,$F8,$FC,$FE,$FF
ra_p: dw 0
ra_x: db 0
ra_x2: db 0
ra_y: db 0
ra_w: db 0
ra_h: db 0
ra_pat: db 0
ra_m1: db 0
ra_m2: db 0
ra_bx: db 0
ra_n: db 0
#endasm
#else
#asm
_rect_asm:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor: padrao repetido nos 4 pixels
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
    ld (ra_pat),a
    ld a,(ix+6)
    ld (ra_h),a
    ld a,(ix+8)
    ld (ra_w),a
    ld a,(ix+10)
    ld (ra_y),a
    ld a,(ix+12)
    ld (ra_x),a
    pop ix
    ld a,(ra_x)
    and 3
    ld e,a
    ld d,0
    ld hl,ra_m1tab
    add hl,de
    ld a,(hl)
    ld (ra_m1),a
    ld a,(ra_x)
    ld b,a
    ld a,(ra_w)
    add a,b
    dec a
    ld (ra_x2),a
    and 3
    ld e,a
    ld d,0
    ld hl,ra_m2tab
    add hl,de
    ld a,(hl)
    ld (ra_m2),a
    ld a,(ra_x2)
    srl a
    srl a
    ld b,a
    ld a,(ra_x)
    srl a
    srl a
    ld (ra_bx),a
    ld c,a
    ld a,b
    sub c
    ld (ra_n),a
    ; p = $8000 + y*32 + x/4
    ld a,(ra_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ra_bx)
    ld e,a
    ld d,0
    add hl,de
    ld (ra_p),hl
ra_row:
    ld hl,(ra_p)
    ld a,(ra_n)
    or a
    jr z,ra_single
    ld a,(ra_m1)
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(ra_pat)
    and b
    or c
    ld (hl),a
    inc hl
    ld a,(ra_n)
    dec a
    jr z,ra_last
    ld b,a
    ld a,(ra_pat)
ra_mid:
    ld (hl),a
    inc hl
    djnz ra_mid
ra_last:
    ld a,(ra_m2)
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(ra_pat)
    and b
    or c
    ld (hl),a
    jr ra_next
ra_single:
    ld a,(ra_m1)
    ld b,a
    ld a,(ra_m2)
    and b
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(ra_pat)
    and b
    or c
    ld (hl),a
ra_next:
    ld hl,(ra_p)
    ld de,32
    add hl,de
    ld (ra_p),hl
    ld a,(ra_h)
    dec a
    ld (ra_h),a
    jr nz,ra_row
    ret
ra_m1tab: db $FF,$3F,$0F,$03
ra_m2tab: db $C0,$F0,$FC,$FF
ra_p: dw 0
ra_x: db 0
ra_x2: db 0
ra_y: db 0
ra_w: db 0
ra_h: db 0
ra_pat: db 0
ra_m1: db 0
ra_m2: db 0
ra_bx: db 0
ra_n: db 0
#endasm
#endif

static void rect(int x, int y, int w, int h, unsigned char c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    if (w <= 0 || h <= 0)
        return;
    rect_asm(x, y, w, h, c);
}


static void clear_screen(void)
{
#if VIDEO_RG6
    memset((void *)0x8000, 0x00, 6144);         /* preto */
#else
    memset((void *)0x8000, 0xAA, 6144);         /* azul (2,2,2,2) */
#endif
}

/* ---------------- fonte 3x5 original (dos portes anteriores) --- */

struct glyph { char ch; unsigned char rows[5]; };
static const struct glyph font[] = {
    {' ', {0,0,0,0,0}},
    {'0', {7,5,5,5,7}}, {'1', {2,6,2,2,7}}, {'2', {7,1,7,4,7}},
    {'3', {7,1,3,1,7}}, {'4', {5,5,7,1,1}}, {'5', {7,4,7,1,7}},
    {'6', {7,4,7,5,7}}, {'7', {7,1,2,2,2}}, {'8', {7,5,7,5,7}},
    {'9', {7,5,7,1,7}},
    {'A', {2,5,7,5,5}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'H', {5,5,7,5,5}}, {'I', {7,2,2,2,7}},
    {'J', {7,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {':', {0,2,0,2,0}},
    {'=', {0,7,0,7,0}}, {'?', {7,1,3,0,2}},
    {0, {0,0,0,0,0}}
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      unsigned char scale)
{
    unsigned char r, col;
    const struct glyph *g;
    for (; *s; s++) {
        g = font;
        while (g->ch && g->ch != *s) g++;
        for (r = 0; r < 5; r++) {
            signed char run = -1;
            for (col = 0; col <= 3; col++) {
                int on = col < 3 && (g->rows[r] & (4 >> col));
                if (on && run < 0)
                    run = col;
                if (!on && run >= 0) {
                    if (scale == 1)
                        rect(x + run, y + r, col - run, 1, c);
                    else
                        rect(x + run * scale, y + r * scale,
                             (col - run) * scale, scale, c);
                    run = -1;
                }
            }
        }
        x += 4 * scale;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((SCR_W - ((int)strlen(s) * 4 * scale - scale)) / 2,
              y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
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

/* ---------------- sprites originais (mascaras em bytes) -------- */
/* 3 tipos de invasor (pares de fileiras), 2 quadros de animacao
 * (pernas alternadas a cada passo da marcha). Desenhos proprios,
 * nao copiados do cartucho nem do arcade. */

#if VIDEO_RG6
#define SPR_WB 3
static const unsigned char spr_inv[3][2][INV_H*2] = {
    {   /* tipo A */
        { 0x07, 0xE0, 0x1F, 0xF8, 0x37, 0xEC, 0x67, 0xE6, 0xFF, 0xFF, 0xFF, 0xFF, 0x67, 0x98, 0x24, 0x90, 0x43, 0x08, 0x80, 0x04 },
        { 0x07, 0xE0, 0x1F, 0xF8, 0x37, 0xEC, 0x67, 0xE6, 0xFF, 0xFF, 0xFF, 0xFF, 0x37, 0xB0, 0x13, 0x20, 0x23, 0x10, 0x40, 0x08 },
    },
    {   /* tipo B */
        { 0x80, 0x01, 0x40, 0x02, 0x3F, 0xFC, 0x6F, 0xF6, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F, 0xFF, 0x40, 0x02, 0x4C, 0x32, 0x18, 0x18 },
        { 0x80, 0x01, 0x40, 0x02, 0x3F, 0xFC, 0x6F, 0xF6, 0xFF, 0xFF, 0xFF, 0xFF, 0xBF, 0xFD, 0x50, 0x0A, 0x8C, 0x31, 0x04, 0x20 },
    },
    {   /* tipo C */
        { 0x1F, 0xF8, 0x7F, 0xFE, 0xDF, 0xFB, 0xFF, 0xFF, 0xFF, 0xFF, 0x19, 0x98, 0x31, 0x8C, 0x41, 0x82, 0x81, 0x81, 0x00, 0x00 },
        { 0x1F, 0xF8, 0x7F, 0xFE, 0xDF, 0xFB, 0xFF, 0xFF, 0xFF, 0xFF, 0x33, 0xCC, 0x61, 0x86, 0x21, 0x84, 0x41, 0x82, 0x80, 0x01 },
    },
};
static const unsigned char spr_cannon[CANNON_H*SPR_WB] = { 0x00, 0xC0, 0x00, 0x00, 0xC0, 0x00, 0x01, 0xE0, 0x00, 0x01, 0xE0, 0x00, 0x3F, 0xFF, 0x00, 0x7F, 0xFF, 0x80, 0xFF, 0xFF, 0xC0, 0xFF, 0xFF, 0xC0, 0xFF, 0xFF, 0xC0 };
static const unsigned char spr_moth[MOTH_H*SPR_WB] = { 0x01, 0xFF, 0x80, 0x0F, 0xFF, 0xF0, 0x36, 0xDB, 0x6C, 0xFF, 0xFF, 0xFF, 0x7F, 0xFF, 0xFE, 0x11, 0x11, 0x10, 0x08, 0x88, 0x80, 0x04, 0x04, 0x00 };
static const unsigned char spr_boom[INV_H*2] = { 0x01, 0x80, 0x81, 0x81, 0x41, 0x82, 0x21, 0x84, 0x0F, 0xF0, 0x0F, 0xF0, 0x21, 0x84, 0x41, 0x82, 0x81, 0x81, 0x01, 0x80 };
#else
#define SPR_WB 2
static const unsigned char spr_inv[3][2][INV_H*SPR_WB] = {
    {   /* tipo A */
        { 0x0F, 0x00, 0x3F, 0xC0, 0x6F, 0x60, 0xCF, 0x30, 0xFF, 0xF0, 0x66, 0x60, 0x26, 0x40, 0x40, 0x20 },
        { 0x0F, 0x00, 0x3F, 0xC0, 0x6F, 0x60, 0xCF, 0x30, 0xFF, 0xF0, 0x36, 0xC0, 0x16, 0x80, 0x20, 0x40 },
    },
    {   /* tipo B */
        { 0x40, 0x20, 0x20, 0x40, 0x3F, 0xC0, 0x6F, 0x60, 0xFF, 0xF0, 0xBF, 0xD0, 0xA0, 0x50, 0x19, 0x80 },
        { 0x40, 0x20, 0x20, 0x40, 0x3F, 0xC0, 0x6F, 0x60, 0xFF, 0xF0, 0x7F, 0xE0, 0x50, 0xA0, 0x20, 0x40 },
    },
    {   /* tipo C */
        { 0x1F, 0x80, 0x7F, 0xE0, 0xDF, 0xB0, 0xFF, 0xF0, 0x19, 0x80, 0x36, 0xC0, 0x46, 0x20, 0x80, 0x10 },
        { 0x1F, 0x80, 0x7F, 0xE0, 0xDF, 0xB0, 0xFF, 0xF0, 0x19, 0x80, 0x66, 0x60, 0x26, 0x40, 0x40, 0x20 },
    },
};
static const unsigned char spr_cannon[CANNON_H*SPR_WB] = { 0x03, 0x00, 0x03, 0x00, 0x07, 0x80, 0x07, 0x80, 0x7F, 0xF8, 0xFF, 0xFC, 0xFF, 0xFC, 0xFF, 0xFC };
static const unsigned char spr_moth[MOTH_H*SPR_WB] = { 0x07, 0xE0, 0x1F, 0xF8, 0x6D, 0xB6, 0xFF, 0xFF, 0x3F, 0xFC, 0x12, 0x48, 0x08, 0x10 };
static const unsigned char spr_boom[INV_H*SPR_WB] = { 0x86, 0x10, 0x46, 0x20, 0x26, 0x40, 0x0F, 0x00, 0x0F, 0x00, 0x26, 0x40, 0x46, 0x20, 0x86, 0x10 };
#endif

/* blit de sprite em assembly: mascara em bytes (SPR_WB por linha,
 * bit mais significativo = esquerda), cor unica. Cada byte da
 * mascara e expandido/deslocado de uma vez para os bytes da VRAM
 * (CG6: tabela nibble->pares de bits, 8 pixels = 3 bytes da VRAM
 * com o deslocamento; RG6: deslocamento de 1 byte em 2). Sem
 * recorte horizontal - o wrapper em C usa o caminho lento (plot)
 * quando o sprite sai da tela, o que so acontece com a nave-mae
 * nas bordas. Apagar e desenhar com c=COL_BG pela mesma mascara.
 * (A versao bit a bit custava ~0,2 s por passo da formacao.) */
static void sprite_asm(int x, int y, const unsigned char *rows,
                       int wb, int h, unsigned char c);
#if VIDEO_RG6
#asm
_sprite_asm:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor 0/1
    ld (ds_color),a
    ld a,(ix+6)
    ld (ds_h),a
    ld a,(ix+8)
    ld (ds_wb),a
    ld l,(ix+10)
    ld h,(ix+11)
    ld (ds_src),hl
    ld a,(ix+12)
    ld (ds_y),a
    ld a,(ix+14)
    ld (ds_x),a
    pop ix
    and 7
    ld (ds_shift),a
    ld a,(ds_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ds_x)
    srl a
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld (ds_dst),hl
    ld de,(ds_src)      ; de = fonte, hl = destino da linha
ds_row:
    ld hl,(ds_dst)
    ld a,(ds_wb)
    ld (ds_bytes),a
    ld a,(ds_shift)
    or a
    jr z,ds_fast_byte   ; x multiplo de 8: sem deslocamento
ds_byte:
    ld a,(de)
    inc de
    or a
    jr z,ds_skip
    ld b,0
    ld c,a
    ld a,(ds_shift)
ds_shloop:
    srl c
    rr b
    dec a
    jr nz,ds_shloop
    push hl
    ld a,(ds_color)
    or a
    jr z,ds_clear1
    ld a,c
    or (hl)
    ld (hl),a
    inc hl
    ld a,b
    or (hl)
    ld (hl),a
    jr ds_done
ds_clear1:
    ld a,c
    cpl
    and (hl)
    ld (hl),a
    inc hl
    ld a,b
    cpl
    and (hl)
    ld (hl),a
ds_done:
    pop hl
ds_skip:
    inc hl
    ld a,(ds_bytes)
    dec a
    ld (ds_bytes),a
    jp nz,ds_byte
    jr ds_next_row
ds_fast_byte:
    ld a,(de)
    inc de
    ld c,a
    ld a,(ds_color)
    or a
    jr z,ds_fast_clear
    ld a,c
    or (hl)
    ld (hl),a
    jr ds_fast_next
ds_fast_clear:
    ld a,c
    cpl
    and (hl)
    ld (hl),a
ds_fast_next:
    inc hl
    ld a,(ds_bytes)
    dec a
    ld (ds_bytes),a
    jp nz,ds_fast_byte
ds_next_row:
    ld hl,(ds_dst)
    ld bc,32
    add hl,bc
    ld (ds_dst),hl
    ld a,(ds_h)
    dec a
    ld (ds_h),a
    jp nz,ds_row
    ret
ds_src: dw 0
ds_dst: dw 0
ds_x: db 0
ds_y: db 0
ds_h: db 0
ds_color: db 0
ds_shift: db 0
ds_bytes: db 0
ds_wb: db 0
#endasm
#else
#asm
_sprite_asm:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor: padrao repetido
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
    ld (ds_pat),a
    ld a,(ix+6)
    ld (ds_h),a
    ld a,(ix+8)
    ld (ds_wb),a
    ld l,(ix+10)
    ld h,(ix+11)
    ld (ds_src),hl
    ld a,(ix+12)
    ld (ds_y),a
    ld a,(ix+14)
    ld (ds_x),a
    pop ix
    and 3
    add a,a
    ld (ds_shift),a     ; 0,2,4,6
    ld a,(ds_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ds_x)
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld (ds_dst),hl
ds_row:
    ld hl,(ds_dst)
    ld a,(ds_wb)
    ld (ds_bytes),a
ds_byte:
    push hl
    ld hl,(ds_src)
    ld a,(hl)
    inc hl
    ld (ds_src),hl
    ld (ds_m),a
    pop hl
    or a
    jr z,ds_skip
    ; expande os dois nibbles para pares de bits (b=alto, c=baixo)
    push hl
    ld a,(ds_m)
    srl a
    srl a
    srl a
    srl a
    ld e,a
    ld d,0
    ld hl,ds_exp
    add hl,de
    ld b,(hl)
    ld a,(ds_m)
    and $0F
    ld e,a
    ld d,0
    ld hl,ds_exp
    add hl,de
    ld c,(hl)
    pop hl
    ld d,0
    ld a,(ds_shift)
    or a
    jr z,ds_merge
    ld e,a
ds_shloop:
    srl b
    rr c
    rr d
    dec e
    jr nz,ds_shloop
ds_merge:
    ld a,b
    ld e,a
    cpl
    and (hl)
    ld b,a
    ld a,(ds_pat)
    and e
    or b
    ld (hl),a
    inc hl
    ld a,c
    ld e,a
    cpl
    and (hl)
    ld c,a
    ld a,(ds_pat)
    and e
    or c
    ld (hl),a
    inc hl
    ld a,d
    ld e,a
    cpl
    and (hl)
    ld d,a
    ld a,(ds_pat)
    and e
    or d
    ld (hl),a
    dec hl              ; proximo byte comeca 2 bytes adiante
    jr ds_next
ds_skip:
    inc hl
    inc hl
ds_next:
    ld a,(ds_bytes)
    dec a
    ld (ds_bytes),a
    jp nz,ds_byte
    ld hl,(ds_dst)
    ld de,32
    add hl,de
    ld (ds_dst),hl
    ld a,(ds_h)
    dec a
    ld (ds_h),a
    jp nz,ds_row
    ret
ds_exp: db $00,$03,$0C,$0F,$30,$33,$3C,$3F
        db $C0,$C3,$CC,$CF,$F0,$F3,$FC,$FF
ds_src: dw 0
ds_dst: dw 0
ds_x: db 0
ds_y: db 0
ds_h: db 0
ds_pat: db 0
ds_shift: db 0
ds_bytes: db 0
ds_wb: db 0
ds_m: db 0
ds_a: db 0
ds_b: db 0
ds_c: db 0
#endasm
#endif

static void draw_sprite(int x, int y, const unsigned char *rows,
                        int w, int h, unsigned char c)
{
    int r, b, bit;
    int wb = (w + 7) >> 3;
    if (x >= 0 && x + w <= SCR_W) {
        sprite_asm(x, y, rows, wb, h, c);
        return;
    }
    /* caminho lento com recorte (nave-mae nas bordas): desenha
     * trechos horizontais de bits ligados com rect (que recorta).
     * Sem divisao/modulo: o sdcc chamaria biblioteca por bit. */
    for (r = 0; r < h; r++) {
        int run = -1, pos = 0;
        for (b = 0; b < wb; b++) {
            unsigned char v = rows[r * wb + b];
            for (bit = 0; bit < 8; bit++, pos++) {
                if ((v & 0x80) && run < 0)
                    run = pos;
                if (!(v & 0x80) && run >= 0) {
                    rect(x + run, y + r, pos - run, 1, c);
                    run = -1;
                }
                v = (unsigned char)(v << 1);
            }
        }
        if (run >= 0)
            rect(x + run, y + r, pos - run, 1, c);
    }
}

/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08
 * Mixer 0x5A: IOA saida, IOB entrada, tom A+B ligados, ruido C. */
#define AY_MIXER 0x5A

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
    if ((int)(ticks - next_frame) >= 0)
        next_frame = ticks + 12;        /* atrasado: nao espera */
    while ((int)(ticks - next_frame) < 0) {
        if (++guard > 20000U) {
            next_frame = ticks;
            break;
        }
    }
}

/* ---------------- som (AY-3-8910, original) ---------------------
 * Canal A: efeitos. Canal B: marcha da formacao (4 notas graves
 * em ciclo, uma por passo) e o zumbido da nave-mae. Ruido no
 * canal C: explosoes. */
static int sfx_frames;
static int sfx_kind; /*1 tiro 2 invasor 3 canhao 4 nave-mae
                        5 vida extra 6 escudo 7 onda limpa*/
static int march_frames;
static int march_note;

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
    march_frames = 0;
    march_note = 0;
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_tone(1, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
    march_frames = 0;
}

static void sfx_start(int kind)
{
    static const unsigned char dur[8] = { 0, 8, 12, 45, 36, 48, 6, 60 };
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static void march_thump(void)
{
    static const int notes[4] = { 900, 1000, 1100, 1200 };
    ay_tone(1, notes[march_note & 3], 12);
    march_note++;
    march_frames = 5;
}

static void sfx_tick(int dt, int mothership_on, int frame_no)
{
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
            ay_noise(16, 0);
        } else if (sfx_kind == 1) {
            ay_tone(0, 90 + (8 - sfx_frames) * 45, 10);   /* tiro */
        } else if (sfx_kind == 2) {
            ay_noise(6, 12);                              /* invasor */
            ay_tone(0, 500 - sfx_frames * 20, 8);
        } else if (sfx_kind == 3) {
            ay_noise(14, 13);                             /* canhao */
            ay_tone(0, 200 + (45 - sfx_frames) * 16, 10);
        } else if (sfx_kind == 4) {
            ay_tone(0, 160 - ((36 - sfx_frames) / 9) * 24, 11);
        } else if (sfx_kind == 5) {
            ay_tone(0, 240 - ((48 - sfx_frames) / 12) * 36, 11);
        } else if (sfx_kind == 6) {
            ay_tone(0, 650, 9);                           /* escudo */
        } else {
            ay_tone(0, 255 - ((60 - sfx_frames) / 12) * 40, 11);
        }
    }
    if (mothership_on) {
        /* zumbido oscilante da nave-mae no canal B */
        ay_tone(1, 320 + ((frame_no >> 2) & 3) * 60, 8);
        march_frames = 0;
    } else if (march_frames > 0) {
        march_frames -= dt;
        if (march_frames <= 0)
            ay_tone(1, 0, 0);
    }
}

/* ---------------- estado exposto (smoke test le pelo .map) ------ */
unsigned int score;
int lives;
int wave;
int invaders_alive;
int cannon_x;
int formation_x, formation_y;
int march_interval;
int march_steps;
int kills;
int shots_fired;
int enemy_shots;                /* tiros invasores ativos agora */
int enemy_fire_timer;
int mothership_active;
int mothership_x;
int mothership_timer;
int mothership_kills;
int shield_cells;               /* celulas de escudo restantes */
int game_state;                 /* 0 titulo 1 jogando 2 fim */
int invasion;                   /* 1 = fim por invasao */
int eshot_active[MAX_ESHOT];
int eshot_x[MAX_ESHOT];
int eshot_y[MAX_ESHOT];
int eshot_type[MAX_ESHOT];      /* 0 reto 1 zigue-zague */

static unsigned int hi_score;
static unsigned char grid[ROWS][COLS];
static int form_dir;
static int form_frame;
static int march_timer;
static int shot_active, shot_x, shot_y;
static int eshot_phase[MAX_ESHOT];
static int eshot_count;         /* contador p/ tipo do proximo tiro */
static int moth_dir;
static int cannon_drawn_x;
static int invuln;
static int frame_no;
static int extra_life_given;
static unsigned int rng_state;
static int boom_x, boom_y, boom_frames;         /* explosao invasor */
static int moth_pts_x, moth_pts_val, moth_pts_frames;

static unsigned int rnd(void)
{
    rng_state ^= (unsigned int)(rng_state << 7);
    rng_state ^= (unsigned int)(rng_state >> 9);
    rng_state ^= (unsigned int)(rng_state << 8);
    return rng_state;
}

static void mirror_score(void)
{
    unsigned int a = score / 10, b = hi_score / 10;
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(a > 255 ? 255 : a);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(b > 255 ? 255 : b);
}

static void add_score(int points)
{
    score += (unsigned int)points;
    if (score > 65530U)         /* placar de 16 bits */
        score = 65530U;
    if (!extra_life_given && score >= 1500) {
        extra_life_given = 1;
        lives++;
        sfx_start(5);
    }
    mirror_score();
}

/* ---------------- escudos --------------------------------------- */
/* 4 bunkers de celulas 2x2; tiros dos dois lados comem celulas. */
#if VIDEO_RG6
static const unsigned int shield_shape[SHIELD_ROWS] = {
    0x0FFC, 0x1FFE, 0x3FFF, 0x3FFF, 0x3FFF, 0x3FFF, 0x3E1F, 0x3C0F
};
static const int shield_x[4] = { 26, 82, 138, 194 };
#else
static const unsigned int shield_shape[SHIELD_ROWS] = {
    0x007E, 0x00FF, 0x00FF, 0x00FF, 0x00E7, 0x00C3
};
static const int shield_x[4] = { 12, 40, 72, 100 };
#endif
static unsigned char shield_cell[4][SHIELD_ROWS][SHIELD_COLS];

static void shields_reset(void)
{
    int s, r, c;
    shield_cells = 0;
    for (s = 0; s < 4; s++)
        for (r = 0; r < SHIELD_ROWS; r++)
            for (c = 0; c < SHIELD_COLS; c++) {
                shield_cell[s][r][c] =
                    (unsigned char)((shield_shape[r] >> (SHIELD_COLS - 1 - c)) & 1);
                shield_cells += shield_cell[s][r][c];
            }
}

static void draw_shield(int s)
{
    unsigned char r, c;
    rect(shield_x[s], SHIELD_Y, SHIELD_W, SHIELD_H, COL_BG);
    for (r = 0; r < SHIELD_ROWS; r++) {
        signed char run = -1;
        for (c = 0; c <= SHIELD_COLS; c++) {
            int on = c < SHIELD_COLS && shield_cell[s][r][c];
            if (on && run < 0)
                run = c;
            if (!on && run >= 0) {
                rect(shield_x[s] + run * 2, SHIELD_Y + r * 2,
                     (c - run) * 2, 2, COL_SHIELD);
                run = -1;
            }
        }
    }
}

/* ponto (px,py) dentro de celula viva de escudo? devolve s+1 */
static int shield_at(int px, int py, int *out_r, int *out_c)
{
    int s, r, c;
    if (py < SHIELD_Y || py >= SHIELD_Y + SHIELD_H)
        return 0;
    r = (py - SHIELD_Y) / 2;
    for (s = 0; s < 4; s++) {
        if (px < shield_x[s] || px >= shield_x[s] + SHIELD_W)
            continue;
        c = (px - shield_x[s]) / 2;
        if (shield_cell[s][r][c]) {
            *out_r = r;
            *out_c = c;
            return s + 1;
        }
    }
    return 0;
}

/* come um bloco de celulas ao redor de (r,c) e redesenha */
static void shield_damage(int s, int r, int c, int big)
{
    int dr, dc;
    for (dr = -1; dr <= 1; dr++)
        for (dc = -1; dc <= 1; dc++) {
            int rr = r + dr, cc = c + dc;
            if (!big && dr != 0 && dc != 0)
                continue;               /* cruz p/ tiro invasor */
            if (rr < 0 || rr >= SHIELD_ROWS ||
                cc < 0 || cc >= SHIELD_COLS)
                continue;
            if (shield_cell[s][rr][cc]) {
                shield_cell[s][rr][cc] = 0;
                shield_cells--;
            }
        }
    draw_shield(s);
}

/* invasores descendo comem as celulas sob eles (so os invasores
 * na faixa dos escudos, retangulo de celulas por invasor - a
 * versao celula x invasor custava ~1 s por passo da marcha) */
static void shields_eaten_by_formation(void)
{
    int row, col, sh, r, c;
    for (row = 0; row < ROWS; row++) {
        int iy = formation_y + row * ROW_SP;
        int r0, r1;
        if (iy + INV_H <= SHIELD_Y || iy >= SHIELD_Y + SHIELD_H)
            continue;
        r0 = (iy - SHIELD_Y) / 2;
        r1 = (iy + INV_H - 1 - SHIELD_Y) / 2;
        if (r0 < 0) r0 = 0;
        if (r1 >= SHIELD_ROWS) r1 = SHIELD_ROWS - 1;
        for (col = 0; col < COLS; col++) {
            int ix, c0, c1;
            if (!grid[row][col])
                continue;
            ix = formation_x + col * COL_SP;
            for (sh = 0; sh < 4; sh++) {
                if (ix + INV_W <= shield_x[sh] ||
                    ix >= shield_x[sh] + SHIELD_W)
                    continue;
                c0 = (ix - shield_x[sh]) / 2;
                c1 = (ix + INV_W - 1 - shield_x[sh]) / 2;
                if (c0 < 0) c0 = 0;
                if (c1 >= SHIELD_COLS) c1 = SHIELD_COLS - 1;
                for (r = r0; r <= r1; r++)
                    for (c = c0; c <= c1; c++)
                        if (shield_cell[sh][r][c]) {
                            shield_cell[sh][r][c] = 0;
                            shield_cells--;
                        }
            }
        }
    }
}

/* ---------------- desenho da cena ------------------------------- */

static const unsigned char row_color[ROWS] = {
    COL_A, COL_A, COL_B, COL_B, COL_C, COL_C
};
static const unsigned char row_points[ROWS] = {
    30, 30, 20, 20, 10, 10
};

static void draw_formation(int erase)
{
    int row, col, ix, iy;
    iy = formation_y;
    for (row = 0; row < ROWS; row++, iy += ROW_SP) {
        ix = formation_x;
        for (col = 0; col < COLS; col++, ix += COL_SP)
            if (grid[row][col])
                draw_sprite(ix, iy, spr_inv[row / 2][form_frame],
                            INV_W, INV_H,
                            erase ? COL_BG : row_color[row]);
    }
}

static void draw_cannon(int erase)
{
    draw_sprite(cannon_drawn_x, CANNON_Y, spr_cannon, CANNON_W, CANNON_H,
                erase ? COL_BG : COL_CANNON);
}

static unsigned int hud_score;
static int hud_lives, hud_wave;

static void draw_hud(int force)
{
    int i;
    if (force) {
        rect(0, HUD_H - 1, SCR_W, 1, COL_TEXT2);
        draw_text(2, 3, "PONTOS", COL_TEXT2, 1);
#if VIDEO_RG6
        draw_text(96, 3, "RECORDE", COL_TEXT2, 1);
#endif
        draw_text(HUD_WAVE_X, 3, "ONDA", COL_TEXT2, 1);
        hud_score = 0xFFFFU;
        hud_lives = -1;
        hud_wave = -1;
    }
    if (score != hud_score) {
        hud_score = score;
        rect(28, 3, 22, 5, COL_BG);
        draw_num(28, 3, score, 5, COL_TEXT);
#if VIDEO_RG6
        rect(128, 3, 22, 5, COL_BG);
        draw_num(128, 3, hi_score > score ? hi_score : score, 5,
                 COL_TEXT);
#endif
    }
    if (wave != hud_wave) {
        hud_wave = wave;
        rect(HUD_WAVE_NUM_X, 3, 10, 5, COL_BG);
        draw_num(HUD_WAVE_NUM_X, 3, (unsigned int)wave, 2, COL_TEXT);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect(HUD_LIVES_X, 2, 40, 7, COL_BG);
        for (i = 0; i < lives && i < 4; i++) {
            rect(HUD_LIVES_X + 2 + i * 10, 5, 8, 3, COL_CANNON);
            rect(HUD_LIVES_X + 5 + i * 10, 3, 2, 2, COL_CANNON);
        }
    }
}

static void draw_scene(void)
{
    int s;
    clear_screen();
    draw_hud(1);
    rect(0, GROUND_Y, SCR_W, 1, COL_CANNON);
    rect(0, GROUND_Y + 3, SCR_W, 1, COL_TEXT2);
    for (s = 0; s < 4; s++)
        draw_shield(s);
    draw_formation(0);
    cannon_drawn_x = cannon_x;
    draw_cannon(0);
}

/* ---------------- mecanica -------------------------------------- */

static int bottom_row(void)
{
    int row, col;
    for (row = ROWS - 1; row >= 0; row--)
        for (col = 0; col < COLS; col++)
            if (grid[row][col])
                return row;
    return -1;
}

static void setup_wave(void)
{
    int lower;
    memset(grid, 1, sizeof(grid));
    invaders_alive = ROWS * COLS;
    formation_x = FORM_X0;
    lower = (wave - 1) * 7;
    if (lower > 35)
        lower = 35;
    formation_y = FORM_Y0 + lower;      /* onda seguinte mais baixa */
    form_dir = 1;
    form_frame = 0;
    march_interval = 15;
    march_timer = march_interval;
    shot_active = 0;
    memset(eshot_active, 0, sizeof(eshot_active));
    enemy_shots = 0;
    enemy_fire_timer = 90;
    mothership_active = 0;
    mothership_timer = 600 + (int)(rnd() % 300);
    boom_frames = 0;
    moth_pts_frames = 0;
    shields_reset();
    cannon_x = (SCR_W - CANNON_W) / 2;
    invuln = 0;
    draw_scene();
}

/* um passo da marcha; devolve 1 se houve invasao */
static int march_step(void)
{
    int row, col, minc = COLS, maxc = -1, left, right, descend = 0;
    for (col = 0; col < COLS; col++)
        for (row = 0; row < ROWS; row++)
            if (grid[row][col]) {
                if (col < minc) minc = col;
                if (col > maxc) maxc = col;
            }
    if (maxc < 0)
        return 0;
    left = formation_x + minc * COL_SP;
    right = formation_x + maxc * COL_SP + INV_W;
    if (form_dir > 0 && right + MARCH_STEP > SCR_W - FORM_MARGIN)
        descend = 1;
    if (form_dir < 0 && left - MARCH_STEP < FORM_MARGIN)
        descend = 1;
    draw_formation(1);                  /* apaga na posicao velha */
    if (descend) {
        formation_y += DROP;
        form_dir = -form_dir;
    } else {
        formation_x += form_dir * MARCH_STEP;
    }
    form_frame ^= 1;
    draw_formation(0);
    march_steps++;
    march_thump();
    if (formation_y + bottom_row() * ROW_SP + INV_H >= SHIELD_Y)
        shields_eaten_by_formation();
    /* derrota: invasores no nivel do canhao */
    if (formation_y + bottom_row() * ROW_SP + INV_H >= CANNON_Y)
        return 1;
    return 0;
}

static void erase_shot(void)
{
    rect(shot_x, shot_y, SHOT_W, SHOT_H, COL_BG);
}

static void erase_eshot(int i)
{
    rect(eshot_x[i] - 1, eshot_y[i], SHOT_W + 2, 7, COL_BG);
}

static void draw_eshot(int i)
{
    if (eshot_type[i] == 0) {
        rect(eshot_x[i], eshot_y[i], SHOT_W, 7, COL_ESHOT);
    } else {
        /* zigue-zague: tres segmentos alternados */
        int off = ((eshot_phase[i] >> 2) & 1) ? 1 : -1;
        rect(eshot_x[i] + off, eshot_y[i], 1, 1, COL_ESHOT);
        rect(eshot_x[i] + off, eshot_y[i] + 1, 1, 1, COL_ESHOT);
        rect(eshot_x[i], eshot_y[i] + 2, SHOT_W, 3, COL_ESHOT);
        rect(eshot_x[i] - off, eshot_y[i] + 5, 1, 1, COL_ESHOT);
        rect(eshot_x[i] - off, eshot_y[i] + 6, 1, 1, COL_ESHOT);
    }
}

static void spawn_eshot(void)
{
    int i, col, row, kind, off;
    for (i = 0; i < MAX_ESHOT; i++)
        if (!eshot_active[i])
            break;
    if (i >= MAX_ESHOT)
        return;
    kind = eshot_count % 3;     /* reto, zigue-zague, mirado */
    eshot_count++;
    if (kind == 2) {
        /* mirado: coluna sobre o canhao (aproximada) */
        col = (cannon_x + CANNON_W / 2 - formation_x) / COL_SP;
        if (col < 0) col = 0;
        if (col >= COLS) col = COLS - 1;
    } else {
        col = (int)(rnd() % COLS);
    }
    /* procura coluna com invasor vivo a partir da escolhida */
    row = -1;
    for (off = 0; off < COLS && row < 0; off++) {
        int c = (col + off) % COLS;
        for (row = ROWS - 1; row >= 0; row--)
            if (grid[row][c]) {
                col = c;
                break;
            }
    }
    if (row < 0)
        return;
    eshot_active[i] = 1;
    eshot_type[i] = (kind == 1) ? 1 : 0;
    eshot_x[i] = formation_x + col * COL_SP + INV_W / 2 - 1;
    eshot_y[i] = formation_y + row * ROW_SP + INV_H;
    eshot_phase[i] = 0;
    enemy_shots++;
    draw_eshot(i);
}

/* tiro do jogador contra invasor/nave-mae/escudo; 1 = tiro morreu */
static int player_shot_hits(void)
{
    int row, col, r, c, s, py;
    /* nave-mae */
    if (mothership_active &&
        shot_x + SHOT_W > mothership_x &&
        shot_x < mothership_x + MOTH_W &&
        shot_y < MOTH_Y + MOTH_H && shot_y + SHOT_H > MOTH_Y) {
        static const int pts[5] = { 50, 100, 150, 200, 300 };
        int p = pts[rnd() % 5];
        draw_sprite(mothership_x, MOTH_Y, spr_moth, MOTH_W, MOTH_H, COL_BG);
        mothership_active = 0;
        mothership_kills++;
        mothership_timer = 700 + (int)(rnd() % 400);
        moth_pts_x = mothership_x;
        moth_pts_val = p;
        moth_pts_frames = 45;
        draw_num(moth_pts_x, MOTH_Y, (unsigned int)p, 3, COL_TEXT);
        add_score(p);
        sfx_start(4);
        return 1;
    }
    /* invasores: testa a celula da grade sob a ponta do tiro */
    col = (shot_x + 1 - formation_x) / COL_SP;
    row = (shot_y - formation_y) / ROW_SP;
    {
        int rr, cc;
        for (rr = row - 1; rr <= row + 1; rr++)
            for (cc = col - 1; cc <= col + 1; cc++) {
                int ix, iy;
                if (rr < 0 || rr >= ROWS || cc < 0 || cc >= COLS)
                    continue;
                if (!grid[rr][cc])
                    continue;
                ix = formation_x + cc * COL_SP;
                iy = formation_y + rr * ROW_SP;
                if (shot_x + SHOT_W > ix && shot_x < ix + INV_W &&
                    shot_y < iy + INV_H &&
                    shot_y + SHOT_H > iy) {
                    grid[rr][cc] = 0;
                    invaders_alive--;
                    kills++;
                    draw_sprite(ix, iy, spr_inv[rr / 2][form_frame],
                                INV_W, INV_H, COL_BG);
                    boom_x = ix;
                    boom_y = iy;
                    boom_frames = 7;
                    draw_sprite(boom_x, boom_y, spr_boom, INV_W, INV_H,
                                row_color[rr]);
                    add_score(row_points[rr]);
                    sfx_start(2);
                    return 1;
                }
            }
    }
    /* escudo (ponta e caminho do tiro) */
    for (py = shot_y; py < shot_y + SHOT_SPEED; py++) {
        s = shield_at(shot_x + 1, py, &r, &c);
        if (s) {
            shield_damage(s - 1, r, c, 1);
            sfx_start(6);
            return 1;
        }
    }
    return 0;
}

/* atualiza um passo de 1/30 s; devolve 0 normal, 1 canhao
 * atingido, 2 invasao, 3 onda limpa */
static int update_step(int input)
{
    int i, r, c, s, py;
    if (formation_y + (ROWS - 1) * ROW_SP + INV_H >= CANNON_Y &&
        formation_y + bottom_row() * ROW_SP + INV_H >= CANNON_Y)
        return 2;                       /* invasao */
    if (enemy_shots < 0)
        enemy_shots = 0;

    /* canhao */
    if (input & MOVE_LEFT)
        cannon_x -= CANNON_SPEED;
    if (input & MOVE_RIGHT)
        cannon_x += CANNON_SPEED;
    if (cannon_x < 2)
        cannon_x = 2;
    if (cannon_x > SCR_W - CANNON_W - 2)
        cannon_x = SCR_W - CANNON_W - 2;
    if (cannon_x != cannon_drawn_x) {
        draw_cannon(1);
        cannon_drawn_x = cannon_x;
        if (!(invuln > 0 && ((frame_no >> 2) & 1)))
            draw_cannon(0);
    } else if (invuln > 0 && ((frame_no & 7) == 0)) {
        /* pisca durante a invulnerabilidade */
        if ((frame_no >> 3) & 1)
            draw_cannon(1);
        else
            draw_cannon(0);
    }
    if (invuln > 0)
        invuln--;

    /* tiro do jogador: um por vez, segurar refaz ao terminar */
    if (!shot_active && (input & MOVE_FIRE)) {
        shot_active = 1;
        shot_x = cannon_x + CANNON_W / 2 - 1;
        shot_y = CANNON_Y - SHOT_H;
        shots_fired++;
        rect(shot_x, shot_y, SHOT_W, SHOT_H, COL_SHOT);
        sfx_start(1);
    } else if (shot_active) {
        erase_shot();
        shot_y -= SHOT_SPEED;
        if (shot_y <= HUD_H + 1) {
            shot_active = 0;
        } else if (player_shot_hits()) {
            shot_active = 0;
        } else {
            rect(shot_x, shot_y, SHOT_W, SHOT_H, COL_SHOT);
        }
    }
    if (invaders_alive <= 0)
        return 3;

    /* marcha da formacao: intervalo cai com os vivos */
    if (--march_timer <= 0) {
        march_interval = 3 + invaders_alive / 3 - (wave - 1);
        if (march_interval < 3)
            march_interval = 3;
        march_timer = march_interval;
        if (march_step())
            return 2;
    }

    /* tiros invasores */
    if (--enemy_fire_timer <= 0) {
        int max_now = (wave >= 3) ? 3 : 2;
        enemy_fire_timer = 38 - wave * 2;
        if (enemy_fire_timer < 16)
            enemy_fire_timer = 16;
        enemy_fire_timer += (int)(rnd() % 24);
        if (enemy_shots < max_now)
            spawn_eshot();
    }
    for (i = 0; i < MAX_ESHOT; i++) {
        int speed;
        if (!eshot_active[i])
            continue;
        erase_eshot(i);
        speed = 2 + (wave > 4 ? 1 : 0);
        eshot_y[i] += speed;
        eshot_phase[i]++;
        if (eshot_type[i] == 1 && (eshot_phase[i] & 3) == 0)
            eshot_x[i] += ((eshot_phase[i] >> 2) & 1) ? 1 : -1;
        /* tiro contra tiro: anulam-se */
        if (shot_active &&
            eshot_x[i] + SHOT_W > shot_x &&
            eshot_x[i] < shot_x + SHOT_W &&
            eshot_y[i] + 7 > shot_y && eshot_y[i] < shot_y + SHOT_H) {
            erase_shot();
            shot_active = 0;
            eshot_active[i] = 0;
            enemy_shots--;
            sfx_start(6);
            continue;
        }
        /* escudo */
        s = 0;
        for (py = eshot_y[i] + 7 - speed; py <= eshot_y[i] + 7; py++) {
            s = shield_at(eshot_x[i] + 1, py, &r, &c);
            if (s)
                break;
        }
        if (s) {
            shield_damage(s - 1, r, c, 0);
            eshot_active[i] = 0;
            enemy_shots--;
            sfx_start(6);
            continue;
        }
        /* canhao */
        if (invuln <= 0 &&
            eshot_x[i] + SHOT_W > cannon_x + 1 &&
            eshot_x[i] < cannon_x + CANNON_W - 1 &&
            eshot_y[i] + 7 > CANNON_Y &&
            eshot_y[i] < CANNON_Y + CANNON_H) {
            eshot_active[i] = 0;
            enemy_shots--;
            return 1;
        }
        if (eshot_y[i] + 7 >= GROUND_Y) {
            eshot_active[i] = 0;
            enemy_shots--;
            continue;
        }
        draw_eshot(i);
    }

    /* nave-mae */
    if (mothership_active) {
        draw_sprite(mothership_x, MOTH_Y, spr_moth, MOTH_W, MOTH_H, COL_BG);
        mothership_x += moth_dir;
        if (mothership_x < -MOTH_W || mothership_x > SCR_W) {
            mothership_active = 0;
            mothership_timer = 700 + (int)(rnd() % 400);
        } else {
            draw_sprite(mothership_x, MOTH_Y, spr_moth, MOTH_W, MOTH_H,
                        COL_MOTH);
        }
    } else if (--mothership_timer <= 0) {
        mothership_active = 1;
        moth_dir = (rnd() & 1) ? 1 : -1;
        mothership_x = (moth_dir > 0) ? -MOTH_W + 2 : SCR_W - 2;
        draw_sprite(mothership_x, MOTH_Y, spr_moth, MOTH_W, MOTH_H,
                    COL_MOTH);
    }
    if (moth_pts_frames > 0 && --moth_pts_frames == 0)
        rect(moth_pts_x, MOTH_Y, 14, 5, COL_BG);

    /* explosao do invasor */
    if (boom_frames > 0 && --boom_frames == 0)
        draw_sprite(boom_x, boom_y, spr_boom, INV_W, INV_H, COL_BG);

    return 0;
}

static void cannon_death(void)
{
    int i;
    sfx_start(3);
    draw_cannon(1);
    for (i = 0; i < 40; i++) {
        if ((i & 7) == 0)
            draw_sprite(cannon_x, CANNON_Y, spr_boom, INV_W, CANNON_H,
                        (i & 8) ? COL_BG : COL_MOTH);
        sfx_tick(1, 0, frame_no);
        frame_wait();
        frame_no++;
    }
    draw_sprite(cannon_x, CANNON_Y, spr_boom, INV_W, CANNON_H, COL_BG);
    sound_off();
}

/* joga uma partida; devolve 1 se terminou por invasao */
static int play_game(void)
{
    unsigned int last_ticks = ticks;
    int tick_acc = 0;
    score = 0;
    lives = 3;
    wave = 1;
    kills = 0;
    shots_fired = 0;
    march_steps = 0;
    mothership_kills = 0;
    eshot_count = 0;
    extra_life_given = 0;
    invasion = 0;
    game_state = 1;
    rng_state ^= (unsigned int)(ticks | 1);
    mirror_score();
    setup_wave();

    for (;;) {
        int input, dt, step, result = 0;
        unsigned int now = ticks;
        /* dt com acumulador: a velocidade media nao depende da
         * taxa de quadros nem do truncamento de cada quadro */
        tick_acc += (int)(now - last_ticks);
        last_ticks = now;
        dt = tick_acc / 12;
        if (dt > 3) {
            dt = 3;
            tick_acc = 0;
        } else {
            tick_acc -= dt * 12;
        }
        if (dt < 1) {
            dt = 1;
            tick_acc = 0;
        }
        frame_no++;
        input = read_input();
        for (step = 0; step < dt && result == 0; step++)
            result = update_step(input);
        draw_hud(0);
        sfx_tick(dt, mothership_active, frame_no);

        if (result == 3) {              /* onda limpa */
            int i;
            sfx_start(7);
            draw_text_c(96, "ONDA LIMPA!", COL_TEXT, 2);
            for (i = 0; i < 55; i++) {
                sfx_tick(1, 0, frame_no);
                frame_wait();
                frame_no++;
            }
            sound_off();
            wave++;
            setup_wave();               /* mais baixa, escudos novos */
            last_ticks = ticks;
            tick_acc = 0;
            continue;
        }
        if (result == 2) {              /* invasao: fim imediato */
            invasion = 1;
            game_state = 2;
            sound_off();
            return 1;
        }
        if (result == 1) {              /* canhao atingido */
            int i;
            lives--;
            draw_hud(0);
            cannon_death();
            if (lives <= 0) {
                game_state = 2;
                return 0;
            }
            /* renasce no centro; formacao fica onde estava */
            for (i = 0; i < MAX_ESHOT; i++)
                if (eshot_active[i]) {
                    erase_eshot(i);
                    eshot_active[i] = 0;
                }
            enemy_shots = 0;
            if (shot_active) {
                erase_shot();
                shot_active = 0;
            }
            enemy_fire_timer = 70;
            cannon_x = (SCR_W - CANNON_W) / 2;
            cannon_drawn_x = cannon_x;
            invuln = 90;
            draw_cannon(0);
            last_ticks = ticks;
            tick_acc = 0;
            continue;
        }
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo -------------------------- */

static void draw_title(void)
{
    int row;
    game_state = 0;
    clear_screen();
    draw_text_c(TITLE_Y1 + 2, "SPACE", COL_MOTH, TITLE_SCALE);
    draw_text_c(TITLE_Y1, "SPACE", COL_TEXT, TITLE_SCALE);
    draw_text_c(TITLE_Y2, "INVADERS", COL_TEXT, TITLE_SCALE);
        draw_text_c(TITLE_MC_Y, "MC-1000", COL_TEXT2, 2);
    /* tabela de pontos com os desenhos */
    formation_x = SCR_W / 2 - (INV_W + 30) / 2;
    form_frame = 0;
    for (row = 0; row < 3; row++) {
        int y = 78 + row * (INV_H + 5);
        draw_sprite(formation_x, y, spr_inv[row][0], INV_W, INV_H,
                    row_color[row * 2]);
        draw_text(formation_x + INV_W + 8, y + 2, "= ", COL_TEXT2, 1);
        draw_num(formation_x + INV_W + 20, y + 2,
                 (unsigned int)row_points[row * 2], 2, COL_TEXT);
    }
    draw_sprite(formation_x, 78 + 3 * (INV_H + 5), spr_moth, MOTH_W, MOTH_H,
                COL_MOTH);
    draw_text(formation_x + MOTH_W + 8, 80 + 3 * (INV_H + 5),
              "= ?", COL_TEXT2, 1);
    draw_text_c(146, "O P MOVE  M ATIRA", COL_TEXT2, 1);
    draw_text_c(156, "ESCUDOS PROTEGEM VOCE", COL_TEXT2, 1);
    draw_text_c(168, "MARCELO COELHO SILVA", COL_TEXT, 1);
    if (hi_score > 0) {
        draw_text(SCR_W / 2 - 30, 180, "RECORDE", COL_TEXT2, 1);
        draw_num(SCR_W / 2 + 2, 180, hi_score, 5, COL_TEXT);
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
        if ((frame_no & 15) == 0) {
            rect(8, 186, SCR_W - 16, 6, COL_BG);
            if ((frame_no >> 4) & 1)
                draw_text_c(186, "M TECLADO - FOGO JOYSTICK",
                            COL_TEXT, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    int bx = SCR_W / 2 - 52;
    rect(bx, 52, 104, 84, COL_TEXT2);
    rect(bx + 2, 54, 100, 80, COL_BG);
    if (invasion) {
        draw_text_c(64, "INVASAO!", COL_MOTH, 2);
        draw_text_c(62, "INVASAO!", COL_TEXT, 2);
    } else {
        draw_text_c(64, "FIM DE JOGO", COL_MOTH, 2);
        draw_text_c(62, "FIM DE JOGO", COL_TEXT, 2);
    }
    draw_text(bx + 16, 86, "PONTOS", COL_TEXT2, 1);
    draw_num(bx + 44, 86, score, 5, COL_TEXT);
    draw_text(bx + 16, 96, "ONDA", COL_TEXT2, 1);
    draw_num(bx + 44, 96, (unsigned int)wave, 2, COL_TEXT);
    draw_text(bx + 16, 106, "RECORDE", COL_TEXT2, 1);
    draw_num(bx + 48, 106, hi_score, 5, COL_TEXT);
    if (score >= hi_score && score > 0)
        draw_text_c(118, "NOVO RECORDE!", COL_MOTH, 1);
    draw_text_c(126, "FOGO VOLTA", COL_TEXT2, 1);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
        frame_no++;
    }
}

/* ---------------- modo de jogo e partida ------------------------ */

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
    memset((void *)page, 0xFF, 256); /* musica/shape desligados */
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
    rng_state = 0xACE1;
    game_state = 0;
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, VIDEO_PORT);     /* MC6847 CG6 ou RG6 */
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

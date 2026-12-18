/*
 * FREEWAY MC-1000 - porte homebrew para o CCE MC-1000
 * ---------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica de atravessar a pista com a galinha:
 * 10 pistas de trafego (5 em cada sentido), a galinha so sobe e desce,
 * 1 ponto ao alcancar a calcada de cima, cronometro de 2:16.
 * Nenhum codigo, grafico ou som do cartucho original foi copiado;
 * desenhos e sons sao originais, feitos para o hardware do MC-1000.
 *
 * Modo de jogo do MC-1000 (regra do Marcelo para os jogos):
 * a fita principal e compilada com -subtype=gaming (startup=2,
 * TLOAD, origem 0x0100, entrada 0x0200) e o cabecalho de
 * variaveis de sistema em 0x0100-0x01FF do crt0. Na partida o
 * jogo reinicializa essa pagina nos valores seguros do cabecalho
 * (musica/shape desligados com 0xFF, MC_JOB/MC_JOBM = RET,
 * placares zerados) e espelha o placar em MC_SCOREA/MC_SCOREB.
 * Os servicos da IRQ da ROM (musica, shape, teclado) NAO sao
 * encadeados: eles mexem no AY e na tela no meio do quadro e
 * foram contribuintes da piscada/entrada morta da v1. Em vez
 * disso a IRQ de 368 Hz e propria (so conta ticks) e entrada,
 * som e desenho sao diretos no hardware. O modo de jogo fica
 * assim usado no carregamento/TLOAD e nas variaveis, sem a IRQ
 * da ROM interferindo.
 *
 * Hardware usado diretamente:
 *  - MC6847 em modo CG6 (128x192, 4 cores), VRAM em 0x8000,
 *    modo selecionado escrevendo 0x98 na porta 0x80
 *    (A/G=1, GM2=1, GM1=1, GM0=0, CSS=0, bit0=0 = VRAM acessivel).
 *    Paleta CSS=0: 0=verde, 1=amarelo, 2=azul, 3=vermelho.
 *  - AY-3-8910 acessado diretamente (portas 0x20 endereco,
 *    0x40 leitura, 0x60 escrita), incluindo o registrador 7:
 *    IOA como saida (seletor de linha da matriz) e IOB como
 *    entrada (dados da matriz). Sem isso a varredura nao le nada.
 *  - Joystick 1 e teclado lidos diretamente da matriz, linha a
 *    linha. O joystick 1 esta ligado em paralelo a linha Y1
 *    (sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9): a tecla Q
 *    e eletricamente o mesmo ponto do "desce" do joystick, e na
 *    v1 isso cancelava o movimento (QAOP dizia sobe, o bit do
 *    joystick dizia desce, chick_y-- e chick_y++ no mesmo quadro).
 *    Resolucao: quem comeca o jogo escolhe o modo. Comecar pelo
 *    fogo do joystick = modo joystick (bit Q = desce); comecar
 *    por M/espaco = modo teclado (Q = sobe, A = desce, sem bit
 *    de desce fantasma). I sobe nos dois modos.
 *  - Interrupt de 368 Hz (NE555) com rotina propria, sem encadear
 *    a rotina da ROM/BASIC (que varre o teclado pelo mesmo AY e
 *    mexia no estado do chip no meio do quadro).
 *  - Desenho incremental: carro so e redesenhado quando muda de
 *    pixel, e so a faixa exposta atras dele e apagada. Nada de
 *    apagar e redesenhar os 24 carros todo quadro (era o flicker).
 *
 * Controles:
 *  - Teclado (comecar por M/espaco): Q sobe, A desce (I tambem sobe)
 *  - Joystick 1 (comecar pelo fogo): cima/baixo, esquerda/direita
 *    e fogo; Y/1 valem como esquerda/direita, 9 como fogo
 *  - Titulo: esquerda/direita ou O/P/Y/1 escolhe a dificuldade
 *    Dificuldade A: batida devolve a galinha a calcada de baixo
 *    Dificuldade B: batida devolve a galinha uma pista
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

/* mesmos bits de games.h / retorno ---FUDLR do joystick.asm do
 * z88dk (conferidos), mas nenhum caminho da biblioteca e usado:
 * a leitura e direta na matriz, abaixo */
#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

/* ---------------- video ---------------- */

#define VRAM        ((unsigned char *)0x8000)
#define ROWBYTES    32          /* 128 pixels / 4 pixels por byte */
#define COL_GREEN   0
#define COL_YELLOW  1
#define COL_BLUE    2           /* asfalto */
#define COL_RED     3

#define HEADER_H    14
#define CURB_TOP_Y  14
#define CURB_H      8
#define LANES_Y     22
#define LANE_H      16
#define NLANES      10
#define CURB_BOT_Y  (LANES_Y + NLANES * LANE_H)   /* 182 */

#define CHICK_X     28
#define CHICK_W     8
#define CHICK_H     12
#define CHICK_START_Y 179
#define CHICK_SCORE_Y 17

/* plot e rect em assembly: sao as funcoes mais chamadas do jogo
 * e a versao em C do sccz80 custava milhares de T-states por
 * chamada (quadro a ~3 fps). Convencao smallc: argumentos na
 * pilha da esquerda para a direita, ultimo argumento no topo,
 * abaixo do endereco de retorno; quem chama limpa a pilha. */
static void plot(int x, int y, unsigned char c);
static void rect(int x, int y, int w, int h, unsigned char c);
/* faixa pequena ja dentro da tela em y/h (carros): caminho rapido */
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

_rect:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    call rect_set_pat
    ld l,(ix+6)         ; h
    ld h,(ix+7)
    ld (rect_h),hl
    ld l,(ix+8)         ; w
    ld h,(ix+9)
    ld (rect_w),hl
    ld l,(ix+10)        ; y
    ld h,(ix+11)
    ld (rect_y),hl
    ld l,(ix+12)        ; x
    ld h,(ix+13)
    ld (rect_x),hl
    pop ix
rect_core:
    ; w<=0 ou h<=0: nada
    ld hl,(rect_w)
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ld hl,(rect_h)
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ; x<0: w+=x, x=0
    ld hl,(rect_x)
    bit 7,h
    jr z,rect_xok
    ld de,(rect_w)
    add hl,de
    ld (rect_w),hl
    ld hl,0
    ld (rect_x),hl
rect_xok:
    ; y<0: h+=y, y=0
    ld hl,(rect_y)
    bit 7,h
    jr z,rect_yok
    ld de,(rect_h)
    add hl,de
    ld (rect_h),hl
    ld hl,0
    ld (rect_y),hl
rect_yok:
    ; w<=0 ou h<=0 apos recorte
    ld hl,(rect_w)
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ld hl,(rect_h)
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ; x+w>128: w=128-x
    ld hl,(rect_x)
    ld de,(rect_w)
    add hl,de
    ld de,129
    or a
    sbc hl,de
    jr c,rect_wok
    ld hl,128
    ld de,(rect_x)
    or a
    sbc hl,de
    ld (rect_w),hl
rect_wok:
    ; y+h>192: h=192-y
    ld hl,(rect_y)
    ld de,(rect_h)
    add hl,de
    ld de,193
    or a
    sbc hl,de
    jr c,rect_hok
    ld hl,192
    ld de,(rect_y)
    or a
    sbc hl,de
    ld (rect_h),hl
rect_hok:
    ld hl,(rect_w)
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ld hl,(rect_h)
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ; daqui em diante x,y,w,h cabem em 8 bits (w<=128, h<=192)
    ld a,(rect_x)
    ld b,a
    ld a,(rect_w)
    add a,b
    dec a
    ld (rect_x2),a      ; x2 = x+w-1
    ld a,b
    srl a
    srl a
    ld (rect_bx),a      ; bx = x/4
    ld a,(rect_x2)
    srl a
    srl a
    ld c,a              ; bx2
    ld a,(rect_bx)
    ld b,a
    ld a,c
    sub b
    ld (rect_n),a       ; n = bx2-bx
    ; m1 = $FF >> ((x&3)*2)
    ld a,(rect_x)
    and 3
    add a,a
    ld b,a
    ld a,$FF
    inc b
rect_m1:
    dec b
    jr z,rect_m1d
    srl a
    jr rect_m1
rect_m1d:
    ld (rect_m1v),a
    ; m2 = $FF << (6-(x2&3)*2)
    ld a,(rect_x2)
    and 3
    add a,a
    ld b,a
    ld a,6
    sub b
    ld b,a
    ld a,$FF
    inc b
rect_m2:
    dec b
    jr z,rect_m2d
    sla a
    jr rect_m2
rect_m2d:
    ld (rect_m2v),a
    ; precomputa padrao mascarado e mascaras invertidas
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
    ; p = $8000 + y*32 + bx
    ld a,(rect_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(rect_bx)
    ld e,a
    ld d,0
    add hl,de
    ld (rect_p),hl
    ld a,(rect_h)
    ld (rect_rows),a
rect_row:
    ld hl,(rect_p)
    ld a,(rect_n)
    or a
    jr z,rect_single
    ld a,(rect_nm1)
    and (hl)
    ld b,a
    ld a,(rect_pat1)
    or b
    ld (hl),a
    inc hl
    ld a,(rect_n)
    dec a
    jr z,rect_last
    ld b,a
    ld a,(rect_pat)
rect_mid:
    ld (hl),a
    inc hl
    djnz rect_mid
rect_last:
    ld a,(rect_nm2)
    and (hl)
    ld b,a
    ld a,(rect_pat2)
    or b
    ld (hl),a
    jr rect_next
rect_single:
    ld a,(rect_nm)
    and (hl)
    ld b,a
    ld a,(rect_patm)
    or b
    ld (hl),a
rect_next:
    ld hl,(rect_p)
    ld de,32
    add hl,de
    ld (rect_p),hl
    ld a,(rect_rows)
    dec a
    ld (rect_rows),a
    jr nz,rect_row
    ret
rect_x: dw 0
rect_y: dw 0
rect_w: dw 0
rect_h: dw 0
rect_p: dw 0
rect_pat: db 0
rect_pat1: db 0
rect_pat2: db 0
rect_patm: db 0
rect_m1v: db 0
rect_m2v: db 0
rect_nm1: db 0
rect_nm2: db 0
rect_nm: db 0
rect_bx: db 0
rect_x2: db 0
rect_n: db 0
rect_rows: db 0

; draw_car_at(c, x): desenha o carro inteiro numa chamada so,
; reaproveitando rect_core/plot_core. Campos de struct car:
; x=0 speed=2 drawn_x=4 lane=6 w=7 color=8.
_draw_car_at:
    push ix
    ld ix,0
    add ix,sp
    ld l,(ix+4)         ; x
    ld h,(ix+5)
    ld (car_x),hl
    ld e,(ix+6)         ; c
    ld d,(ix+7)
    push de
    pop iy
    ld a,(iy+3)         ; sinal da velocidade
    bit 7,a
    ld a,1
    jr z,car_dir_ok
    xor a
car_dir_ok:
    ld (car_dir),a
    ld a,(iy+6)         ; lane -> y = 25 + lane*16
    add a,a
    add a,a
    add a,a
    add a,a
    add a,25
    ld (car_y),a
    ld a,(iy+7)
    ld (car_w),a
    ld a,(iy+8)
    ld (car_color),a
    pop ix
    ; carroceria
    ld a,0
    ld (car_dx),a
    ld a,2
    ld (car_dy),a
    ld a,(car_w)
    ld (car_sw),a
    ld a,6
    ld (car_sh),a
    ld a,(car_color)
    ld (car_sc),a
    call car_span
    ; cabine
    ld a,(car_dir)
    or a
    ld a,3
    jr nz,car_cab_dx
    ld a,7
car_cab_dx:
    ld (car_dx),a
    ld a,0
    ld (car_dy),a
    ld a,(car_w)
    sub 10
    ld (car_sw),a
    ld a,3
    ld (car_sh),a
    ld a,(car_color)
    ld (car_sc),a
    call car_span
    ; vidros
    ld a,(car_dir)
    or a
    ld a,5
    jr nz,car_win_dx
    ld a,9
car_win_dx:
    ld (car_dx),a
    ld a,1
    ld (car_dy),a
    ld a,(car_w)
    sub 14
    ld (car_sw),a
    ld a,2
    ld (car_sh),a
    ld a,2
    ld (car_sc),a
    call car_span
    ; farois
    ld hl,(car_x)
    ld a,(car_dir)
    or a
    jr z,car_head_x
    ld a,(car_w)
    dec a
    ld e,a
    ld d,0
    add hl,de
car_head_x:
    ld (plot_x),hl
    ld a,(car_y)
    add a,4
    ld l,a
    ld h,0
    ld (plot_y),hl
    ld a,1
    ld (plot_c),a
    call plot_core
    ld a,(car_y)
    add a,6
    ld l,a
    ld h,0
    ld (plot_y),hl
    call plot_core
    ; base/rodas
    ld a,2
    ld (car_dx),a
    ld a,8
    ld (car_dy),a
    ld a,(car_w)
    sub 4
    ld (car_sw),a
    ld a,2
    ld (car_sh),a
    ld a,0
    ld (car_sc),a
    jp car_span

car_span:
    ld hl,(car_x)
    ld a,(car_dx)
    ld e,a
    ld d,0
    add hl,de
    ld (span_x),hl
    ld a,(car_y)
    ld b,a
    ld a,(car_dy)
    add a,b
    ld (span_y),a
    ld a,(car_sw)
    ld (span_w),a
    ld a,(car_sh)
    ld (span_h),a
    ld a,(car_sc)
    call rect_set_pat
    jp span_small

car_x: dw 0
car_y: db 0
car_w: db 0
car_color: db 0
car_dir: db 0
car_dx: db 0
car_dy: db 0
car_sw: db 0
car_sh: db 0
car_sc: db 0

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
    {'J', {1,1,1,5,2}}, {'L', {4,4,4,4,7}}, {'M', {5,7,7,5,5}},
    {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}}, {'P', {6,5,6,4,4}}, {'K', {5,5,6,5,5}}, {'Q', {2,5,5,6,3}},
    {'R', {6,5,6,5,5}}, {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}},
    {'U', {5,5,5,5,7}}, {'V', {5,5,5,5,2}}, {'W', {5,5,5,7,5}},
    {'Y', {5,5,2,2,2}},
    {':', {0,2,0,2,0}}, {'-', {0,0,7,0,0}}, {'<', {1,2,4,2,1}},
    {'>', {4,2,1,2,4}}, {'!', {2,2,2,0,2}},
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
                        rect(x + col * scale, y + r * scale,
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

/* ---------------- som (AY-3-8910) ---------------- */
/* Canal A: efeitos. Canal B: ronco grave do transito. */

static int sfx_frames;      /* >0 enquanto um efeito toca no canal A */
static int sfx_kind;        /* 1 = piado da batida, 2 = apito do ponto */

/* reg7: tons A e B ligados, tom C e ruidos desligados,
 * IOA saida (bit6=1, seletor da matriz), IOB entrada (bit7=0) */
#define AY_MIXER 0x7C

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

/* Chamado uma vez na partida: garante direcao das portas do AY
 * (para a varredura de entrada funcionar ja no titulo) e silencio. */
static void ay_init(void)
{
    ay_write(7, AY_MIXER);
    ay_tone(0, 0, 0);
    ay_tone(1, 0, 0);
    ay_tone(2, 0, 0);
    sfx_frames = 0;
}

static void sound_init(void)
{
    ay_write(7, AY_MIXER);
    ay_tone(1, 700, 3);     /* ronco do transito */
    ay_tone(0, 0, 0);
    sfx_frames = 0;
}

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_tone(1, 0, 0);
    ay_tone(2, 0, 0);
}

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 14 : 16;
}

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0) return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        return;
    }
    if (sfx_kind == 1) {
        /* piado descendente */
        ay_tone(0, 90 + sfx_frames * 14, 12);
    } else {
        /* apito de ponto: duas notas */
        ay_tone(0, sfx_frames > 8 ? 127 : 85, 11);
    }
}

/* ---------------- jogo ---------------- */

struct car {
    int x;                  /* posicao em ponto fixo 8.7 */
    int speed;              /* com sinal, ponto fixo 8.7 */
    int drawn_x;            /* x inteiro desenhado na tela */
    unsigned char lane;
    unsigned char w;
    unsigned char color;
};

#define MAXCARS 24
static struct car cars[MAXCARS];
static int ncars;

/* velocidades por pista (de cima para baixo): lentas perto das
 * calcadas, rapidas no centro, como no jogo 1 original */
static const int lane_speed[NLANES] = {
    45, 70, 102, 135, 167,    /* metade de cima: esquerda -> direita */
    167, 135, 102, 70, 45     /* metade de baixo: direita -> esquerda */
};
static const unsigned char lane_count[NLANES] = {
    2, 3, 2, 3, 2, 2, 3, 2, 3, 2
};

static int score;
static int difficulty_a;    /* 0 = B (uma pista), 1 = A (calcada) */
static int chick_y;
static int invuln;          /* quadros de invulnerabilidade/piscada */

#define lane_y(lane) (LANES_Y + ((lane) << 4))

static void init_cars(void)
{
    int lane, i, n, spacing, x;
    ncars = 0;
    for (lane = 0; lane < NLANES; lane++) {
        n = lane_count[lane];
        spacing = 160 / n;
        for (i = 0; i < n; i++) {
            struct car *c = &cars[ncars++];
            c->lane = (unsigned char)lane;
            c->w = (unsigned char)(16 + ((lane * 7 + i * 11) % 3) * 4);
            c->color = (unsigned char)(((lane + i) % 3 == 0) ? COL_RED :
                       ((lane + i) % 3 == 1) ? COL_YELLOW : COL_GREEN);
            x = -24 + i * spacing + ((lane * 37) % 29);
            c->x = x << 7;
            c->drawn_x = x;
            c->speed = (lane < 5) ? lane_speed[lane] : -lane_speed[lane];
        }
    }
}

static void draw_background(void)
{
    int lane, x;
    rect(0, 0, 128, HEADER_H, COL_GREEN);
    rect(0, CURB_TOP_Y, 128, CURB_H, COL_YELLOW);
    rect(0, LANES_Y, 128, NLANES * LANE_H, COL_BLUE);
    rect(0, CURB_BOT_Y, 128, 192 - CURB_BOT_Y, COL_YELLOW);
    /* faixas tracejadas entre as pistas */
    for (lane = 1; lane < NLANES; lane++) {
        int y = lane_y(lane) - 1;
        if (lane == 5) {
            rect(0, y, 128, 2, COL_YELLOW);   /* faixa central continua */
        } else {
            for (x = 2; x < 128; x += 12)
                rect(x, y, 6, 1, COL_YELLOW);
        }
    }
    draw_text(4, 4, "PONTOS", COL_YELLOW, 1);
    draw_text(70, 4, "TEMPO", COL_YELLOW, 1);
}

static void draw_score(int visible)
{
    char buf[4];
    *(volatile unsigned char *)0x0123 = (unsigned char)score; /* MC_SCOREA */
    *(volatile unsigned char *)0x0124 = 0;                    /* MC_SCOREB */
    rect(30, 1, 24, 11, COL_GREEN);
    if (!visible) return;
    buf[0] = (char)('0' + (score / 10) % 10);
    buf[1] = (char)('0' + score % 10);
    buf[2] = 0;
    draw_text(32, 1, buf, COL_RED, 2);
}

static void draw_time(int seconds_left)
{
    char buf[6];
    int m = seconds_left / 60;
    int s = seconds_left % 60;
    rect(97, 1, 31, 11, COL_GREEN);
    buf[0] = (char)('0' + m);
    buf[1] = ':';
    buf[2] = (char)('0' + s / 10);
    buf[3] = (char)('0' + s % 10);
    buf[4] = 0;
    draw_text(97, 1, buf, COL_RED, 2);
}

/* desenho do carro em assembly (ver _draw_car_at acima) */
static void draw_car_at(struct car *c, int x);

/* Desenho incremental: se o carro nao mudou de pixel, nao toca na
 * VRAM. Se mudou, desenha na posicao nova e apaga so a faixa que
 * ficou exposta atras dele. E isso que mata o flicker: na v1 os
 * 24 carros eram apagados (azul) e redesenhados todo quadro. */
static void update_car(struct car *c)
{
    int x = c->x >> 7;
    int dx = x - c->drawn_x;
    int y;
    if (dx == 0) return;
    y = lane_y(c->lane) + 3;
    if (dx > 16 || dx < -16) {
        /* deu a volta na pista: apaga onde estava, desenha onde chegou */
        rect_fast(c->drawn_x, y, c->w, 10, COL_BLUE);
        draw_car_at(c, x);
    } else {
        draw_car_at(c, x);
        if (dx > 0)
            rect_fast(c->drawn_x, y, dx, 10, COL_BLUE);
        else
            rect_fast(x + c->w, y, -dx, 10, COL_BLUE);
    }
    c->drawn_x = x;
}

/* galinha original, 8x12, precomputada em mascara/padrao por byte
 * (CHICK_X=28 e multiplo de 4: sprite ocupa exatamente 2 bytes por
 * linha). Cores: amarelo=1, azul=2 (olho), vermelho=3. */
static const unsigned char chick_mask[CHICK_H][2] = {
    {0x0F,0x00},{0x3F,0xC0},{0x3F,0xF0},{0x0F,0xFC},
    {0x3F,0xFC},{0xFF,0xFF},{0xFF,0xFF},{0x3F,0xFC},
    {0x0F,0xF0},{0x3C,0x3C},{0x0C,0x30},{0x0C,0x30}
};
static const unsigned char chick_pat[CHICK_H][2] = {
    {0x0F,0x00},{0x15,0x40},{0x16,0x50},{0x05,0x5C},
    {0x15,0x54},{0x55,0x55},{0x55,0x55},{0x15,0x54},
    {0x05,0x50},{0x14,0x14},{0x0C,0x30},{0x0C,0x30}
};

/* fundo salvo sob a galinha, para restaurar ao mover */
static unsigned char chick_bg[CHICK_H][2];
static int chick_bg_y = -1;

static void chick_save_bg(void)
{
    int r;
    unsigned char *p = VRAM + (chick_y << 5) + (CHICK_X >> 2);
    for (r = 0; r < CHICK_H; r++) {
        chick_bg[r][0] = p[0];
        chick_bg[r][1] = p[1];
        p += ROWBYTES;
    }
    chick_bg_y = chick_y;
}

static void chick_restore_bg(void)
{
    int r;
    unsigned char *p;
    if (chick_bg_y < 0) return;
    p = VRAM + (chick_bg_y << 5) + (CHICK_X >> 2);
    for (r = 0; r < CHICK_H; r++) {
        p[0] = chick_bg[r][0];
        p[1] = chick_bg[r][1];
        p += ROWBYTES;
    }
    chick_bg_y = -1;
}

static void draw_chicken(void)
{
    int r;
    unsigned char *p = VRAM + (chick_y << 5) + (CHICK_X >> 2);
    for (r = 0; r < CHICK_H; r++) {
        p[0] = (unsigned char)((p[0] & ~chick_mask[r][0]) | chick_pat[r][0]);
        p[1] = (unsigned char)((p[1] & ~chick_mask[r][1]) | chick_pat[r][1]);
        p += ROWBYTES;
    }
}

/* ---------------- entrada: matriz direta pelo AY ----------------
 * IOA (reg 14) seleciona a linha (bit da linha em 0), IOB (reg 15)
 * devolve os bits da linha, ativos em 0. Linhas e bits conferidos
 * no driver do MAME (mc1000) e no joystick.asm do z88dk:
 *   Y1 (0xFD): A=01  I/joy-sobe=02  Q/joy-desce=04  Y/joy-esq=08
 *              1/joy-dir=10  9/fogo=20
 *   Y0 (0xFE): P=04        Y5 (0xDF): M=02
 *   Y7 (0x7F): O=02        Y4 (0xEF): espaco=08
 * O registrador 7 e reescrito a cada varredura para garantir
 * IOA=saida/IOB=entrada sem desligar os tons A/B. */
static unsigned char scan_line(unsigned char latch)
{
    z80_outp(0x20, 7);
    z80_outp(0x60, AY_MIXER);
    z80_outp(0x20, 14);
    z80_outp(0x60, latch);
    z80_outp(0x20, 15);
    return (unsigned char)~z80_inp(0x40);
}

/* 1 = modo joystick (bit Q da linha Y1 e o desce do joystick),
 * 0 = modo teclado (Q sobe, A desce). Escolhido no titulo pela
 * forma de comecar: fogo do joystick ou M/espaco. */
static int control_joystick_mode;
static int input_fire_joy;      /* fogo veio do bit do joystick/9 */
static int input_fire_key;      /* fogo veio de M/espaco */

static int read_input(void)
{
    int input = 0;
    unsigned char y1 = scan_line(0xFD);
    if (y1 & 0x02) input |= MOVE_UP;      /* joystick sobe ou tecla I */
    if (y1 & 0x04)                        /* tecla Q = desce do joystick */
        input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (y1 & 0x01) input |= MOVE_DOWN;    /* tecla A */
    if (y1 & 0x08) input |= MOVE_LEFT;    /* joystick esquerda ou Y */
    if (y1 & 0x10) input |= MOVE_RIGHT;   /* joystick direita ou 1 */
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou tecla 9 */
    if (input_fire_joy) input |= MOVE_FIRE;
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;   /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;  /* P */
    input_fire_key = ((scan_line(0xDF) & 0x02) != 0) ||  /* M */
                     ((scan_line(0xEF) & 0x08) != 0);    /* espaco */
    if (input_fire_key) input |= MOVE_FIRE;
    return input;
}

/* Ritmo do jogo pelo interrupt de 368 Hz do NE555 do MC-1000:
 * espera 12 ticks por quadro (~30 fps). A rotina e propria e NAO
 * encadeia a da ROM: a do BASIC varre o teclado pelo mesmo AY
 * (mexendo em reg7/reg14 no meio da nossa varredura) e era uma
 * das causas do joystick nao responder e da tela piscar. */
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
    next_frame += 12;
    if ((int)(ticks - next_frame) > 12)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0) {
        if (++guard > 20000U) {
            next_frame = ticks;
            break;
        }
    }
}

static void draw_difficulty(void);

static void draw_title(void)
{
    int lane;
    rect(0, 0, 128, 192, COL_BLUE);
    rect(0, 0, 128, 34, COL_GREEN);
    draw_text_c(6, "FREEWAY", COL_YELLOW, 3);
    draw_text_c(24, "MC-1000", COL_RED, 1);
    /* mini pista decorativa */
    for (lane = 0; lane < 5; lane++) {
        int y = 44 + lane * 16;
        rect(0, y + 15, 128, 1, COL_YELLOW);
        rect(10 + lane * 22, y + 3, 20, 10,
             (unsigned char)(lane % 2 ? COL_RED : COL_YELLOW));
    }
    rect(0, 124, 128, 68, COL_GREEN);
    draw_text_c(130, "DIFICULDADE", COL_YELLOW, 1);
    draw_difficulty();
    draw_text_c(168, "O P Y 1 MUDA DIFICULDADE", COL_YELLOW, 1);
    draw_text_c(180, "FOGO JOY - M TECLADO Q A", COL_YELLOW, 1);
}

/* So a faixa da dificuldade e redesenhada ao trocar A/B;
 * redesenhar a tela toda piscava. */
static void draw_difficulty(void)
{
    rect(0, 138, 128, 26, COL_GREEN);
    draw_text_c(140, difficulty_a ? "< A >" : "< B >", COL_RED, 2);
    draw_text_c(156, difficulty_a ? "BATIDA VOLTA AO INICIO"
                                  : "BATIDA VOLTA UMA PISTA", COL_YELLOW, 1);
}

static int title_screen(void)
{
    int input, prev = 0xFFFF;   /* exige soltar e apertar de novo */
    draw_title();
    for (;;) {
        input = read_input();
        if ((input & MOVE_LEFT) && !(prev & MOVE_LEFT)) {
            difficulty_a = !difficulty_a;
            draw_difficulty();
        }
        if ((input & MOVE_RIGHT) && !(prev & MOVE_RIGHT)) {
            difficulty_a = !difficulty_a;
            draw_difficulty();
        }
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return 1;
        }
        prev = input;
        frame_wait();
    }
}

static void game_over_screen(void)
{
    char buf[4];
    int input, prev = 0xFFFF;
    rect(24, 70, 80, 52, COL_GREEN);
    draw_text_c(78, "FIM DE JOGO", COL_YELLOW, 1);
    buf[0] = (char)('0' + (score / 10) % 10);
    buf[1] = (char)('0' + score % 10);
    buf[2] = 0;
    draw_text_c(88, buf, COL_RED, 3);
    draw_text_c(108, "PONTOS - FOGO VOLTA", COL_YELLOW, 1);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        frame_wait();
    }
}

static void play_game(void)
{
    int frame, dt, seconds_left, input, i, hit, chick_dirty;
    int last_flash = -1;
    int chick_drawn_y, chick_visible, desired_visible;
    unsigned int start_ticks, last_ticks, elapsed, next_second;
    struct car *c;

    score = 0;
    chick_y = CHICK_START_Y;
    invuln = 0;
    init_cars();
    draw_background();
    draw_score(1);
    draw_time(136);
    for (i = 0, c = cars; i < ncars; i++, c++)
        draw_car_at(c, c->drawn_x);
    chick_bg_y = -1;
    chick_save_bg();
    draw_chicken();
    chick_drawn_y = chick_y;
    chick_visible = 1;
    sound_init();
    seconds_left = 136;
    start_ticks = ticks;
    last_ticks = start_ticks;
    next_second = 368;

    /* 2:16 = 136 s pelos ticks de 368 Hz. dt compensa quadros
     * mais lentos que 1/30 s: se o desenho levou 3 quadros de
     * tempo real, transito e galinha andam 3 passos de uma vez,
     * para a velocidade do jogo nao depender da taxa de quadros. */
    for (frame = 0; frame < 136 * 60; frame++) {
        unsigned int now = ticks;
        int second_changed = 0;
        int invuln_active;
        elapsed = now - start_ticks;
        if (elapsed >= 136U * 368U)
            break;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 5) dt = 5;

        while (elapsed >= next_second && seconds_left > 0) {
            seconds_left--;
            next_second += 368;
            second_changed = 1;
        }
        if (second_changed) {
            draw_time(seconds_left);
            if (seconds_left <= 5 && seconds_left > 0)
                sfx_start(2);
        }
        /* placar pisca nos ultimos 8 segundos */
        if (seconds_left <= 8) {
            int flash = (int)((elapsed / 144U) & 1U);
            if (flash != last_flash) {
                last_flash = flash;
                draw_score(last_flash == 0);
            }
        }

        /* move a galinha */
        input = read_input();
        if (input & MOVE_UP) chick_y -= 2 * dt;
        if (input & MOVE_DOWN) chick_y += 2 * dt;
        if (chick_y > CHICK_START_Y) chick_y = CHICK_START_Y;

        /* chegou a calcada de cima: ponto! */
        if (chick_y <= CHICK_SCORE_Y) {
            score++;
            if (score > 99) score = 99;
            draw_score(1);
            sfx_start(2);
            chick_y = CHICK_START_Y;
            invuln = 30;
        }

        invuln_active = invuln > 0;
        if (invuln_active) {
            invuln -= dt;
            if (invuln < 0) invuln = 0;
        }
        desired_visible = !(invuln > 0 && ((elapsed / 48U) & 1U) == 0);
        chick_dirty = (chick_y != chick_drawn_y) ||
                      (desired_visible != chick_visible);

        /* um passo so pelo transito: move, testa colisao e ve se
         * algum carro que se mexeu passa pela area da galinha */
        hit = 0;
        for (i = 0, c = cars; i < ncars; i++, c++) {
            int cx, cy;
            c->x += (dt == 1) ? c->speed : c->speed * dt;
            if (c->x > (128 << 7)) c->x -= (160 << 7);
            if (c->x < (-32 << 7)) c->x += (160 << 7);
            cx = c->x >> 7;
            cy = lane_y(c->lane) + 3;
            if (!invuln_active && !hit &&
                CHICK_X + 6 >= cx && CHICK_X + 1 <= cx + c->w - 1 &&
                chick_y + 10 >= cy && chick_y + 2 <= cy + 9)
                hit = 1;
            if (!chick_dirty && cx != c->drawn_x &&
                cx + c->w > CHICK_X - 4 && cx < CHICK_X + 12 &&
                cy + 10 > chick_y && cy < chick_y + CHICK_H)
                chick_dirty = 1;
        }
        if (hit) {
            sfx_start(1);
            if (difficulty_a)
                chick_y = CHICK_START_Y;
            else {
                chick_y += LANE_H;
                if (chick_y > CHICK_START_Y)
                    chick_y = CHICK_START_Y;
            }
            invuln = 45;
            chick_dirty = 1;
        }

        /* A galinha so e apagada/redesenhada se mudou de lugar, se
         * a piscada de invulnerabilidade trocou, ou se algum carro
         * que se mexeu passa pela area dela. Fora isso ela fica
         * intocada na VRAM, sem piscar. Os carros idem: desenho
         * incremental, so quem mudou de pixel. */
        if (chick_dirty)
            chick_restore_bg();
        for (i = 0, c = cars; i < ncars; i++, c++)
            update_car(c);
        if (chick_dirty) {
            chick_save_bg();
            chick_visible = !(invuln > 0 && ((elapsed / 48U) & 1U) == 0);
            if (chick_visible)
                draw_chicken();
            chick_drawn_y = chick_y;
        }

        sfx_tick(dt);
        frame_wait();
    }

    /* tempo esgotado: transito para, placar final */
    draw_score(1);
    draw_time(0);
    sound_off();
    sfx_start(2);
    for (i = 0; i < 30; i++) { sfx_tick(1); frame_wait(); }
    sound_off();
    game_over_screen();
}

/* Variaveis de sistema do modo de jogo (cabecalho em 0x0100 do
 * crt0 gaming). Reinicializa a pagina nos valores seguros do
 * cabecalho: servicos da ROM desligados (0xFF), ganchos MC_JOB e
 * MC_JOBM como RET, placares zerados. Chamado com interrupcoes
 * desligadas, antes de instalar a nossa IRQ. */
#define MC_MUSIC   ((volatile unsigned char *)0x0103)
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
    *MC_HEAD = 0x00;                /* valor do cabecalho do crt0 */
    *MC_RCRDPT = 0x010B;            /* MC_RECORD */
    for (i = 0; i < 16; i++)
        MC_RECORD[i] = 0;
    for (i = 0; i < 4; i++)
        MC_KEY0[i] = 0xFF;          /* nenhuma tecla da ROM pendente */
    *MC_JOB = 0xC9;                 /* RET: sem gancho da IRQ da ROM */
    *MC_SCOREA = 0;
    *MC_SCOREB = 0;
    *MC_SHAPE0 = 0xFF;              /* sem shape da ROM */
    *MC_JOBM = 0xC9;                /* RET: sem gancho de musica */
    page[0x39] = 0;                 /* MC_AVALUE */
    page[0x42] = 0;                 /* MC_BVALUE */
    page[0x4B] = 0;                 /* MC_CVALUE */
    page[0x5E] = 0;                 /* MC_CHECK */
    *MC_DSNAM = 0x8000;
    *MC_DENAM = 0x8200;
}

int main(void)
{
    difficulty_a = 0;               /* padrao: dificuldade B */
    __asm__("\tdi\n");
    gaming_mode_init();             /* pagina 0x0100 do modo de jogo */
    z80_outp(0x80, 0x98);           /* MC6847 modo CG6, CSS=0 */
    ay_init();                      /* AY: IOA saida, IOB entrada, silencio */
    /* vetor IM1 (0x0038: JP handler) apontando para a nossa rotina,
     * sem encadear a varredura de teclado da ROM */
    *(unsigned char *)0x0038 = 0xC3;
    *(unsigned int *)0x0039 = (unsigned int)tick_isr;
    ticks = 0;
    next_frame = 0;
    __asm__("\tei\n");   /* interrupt de 368 Hz ativo, so o nosso */
    for (;;) {
        title_screen();
        play_game();
    }
    return 0;
}

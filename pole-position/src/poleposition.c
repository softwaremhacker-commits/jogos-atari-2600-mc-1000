/*
 * POLE POSITION MC-1000 - conversao homebrew para o CCE MC-1000
 * -------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da corrida de Formula 1 atras do
 * carro: volta de classificacao contra o relogio, corrida com
 * rivais, curvas que empurram o carro para fora, placas e pocos
 * de oleo nas laterais, cambio baixo/alto, tempo extra a cada
 * volta e bonus por ultrapassagem. Nenhum codigo, grafico ou som
 * do cartucho original foi copiado; desenhos e sons sao originais.
 * Reaproveita o motor pseudo-3D do porte Enduro MC-1000 do mesmo
 * conjunto (pista em assembly, desenho incremental, matriz direta
 * pelo AY, IRQ propria, modo de jogo inicializado).
 *
 * Video CG6 (128x192, 4 cores, CSS=0: verde, amarelo, azul,
 * vermelho): a cor e essencial aqui - ceu azul, grama e montanhas
 * verdes, bordas vermelho/amarelo, placas vermelhas, pocos
 * amarelos e carros de cores distintas. Em RG6/HGR (256x192,
 * 2 cores) a pista ganharia resolucao mas perderia todas essas
 * referencias, por isso o CG6 foi o modo escolhido.
 *
 * Modo de jogo do MC-1000: fita principal com -subtype=gaming
 * (TLOAD, origem 0x0100, entrada 0x0200); a pagina de variaveis
 * em 0x0100-0x01FF e reinicializada nos valores seguros, o placar
 * e espelhado em MC_SCOREA (pontos, byte baixo) e MC_SCOREB
 * (volta), e os servicos da IRQ da ROM nao sao encadeados - a IRQ
 * de 368 Hz e propria e entrada, som e desenho sao diretos.
 *
 * Controles (quem comeca escolhe o modo, porque a tecla Q e o
 * mesmo ponto eletrico do "baixo" do joystick 1):
 *  - Teclado (comecar por M/espaco): O/P direcao, Q acelera,
 *    A freia, M/espaco troca a marcha (baixa/alta)
 *  - Joystick 1 (comecar pelo fogo): esquerda/direita direcao,
 *    cima acelera, baixo freia, fogo troca a marcha
 *
 * Regras: classificacao de 1 volta em 60 s (sem rivais); o tempo
 * define a posicao de largada (1 a 4) e um bonus de pontos. Na
 * corrida sao 4 voltas com rivais, 60 s iniciais e +34 s a cada
 * volta completada; ultrapassar vale 50 pontos. Batida em rival
 * ou placa derruba a velocidade; poco de oleo faz derrapar;
 * fora da pista o carro fica segurado. Marcha baixa acelera
 * forte ate ~155 km/h; a alta chega a ~285 km/h.
 */

#include <stdint.h>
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

#define TOP_H       12          /* faixa superior: volta/tempo/posicao */
#define SKY_Y       12
#define ROAD_Y      78          /* horizonte */
#define ROAD_ROWS   90          /* linhas 78..167 */
#define PLAYER_ROW  84          /* linha do carro do jogador */
#define DASH_Y      168         /* painel inferior 168..191 */

#define MAXOPP      6
#define MAXOBJ      6           /* placas e pocos de oleo */
#define LAP_LEN     24000       /* comprimento da volta (unidades) */
#define RACE_LAPS   4
#define QUAL_TIME   60
#define RACE_TIME   60
#define LAP_BONUS_TIME 34

/* plot, rect e rect_fast em assembly, reaproveitados do Freeway
 * MC-1000 (convencao smallc: argumentos na pilha da esquerda para
 * a direita, ultimo argumento no topo, abaixo do endereco de
 * retorno; quem chama limpa a pilha). */
static void plot(int x, int y, unsigned char c);
static void rect(int x, int y, int w, int h, unsigned char c);
/* faixa pequena ja dentro da tela em y/h: caminho rapido */
static void rect_fast(int x, int y, int w, int h, unsigned char c);
/* faixa da pista inteira, a partir das tabelas rd_* abaixo */
static void draw_road_asm(void);
static void draw_car_asm(void);
static void fill_rows_asm(void);
static void fill_col_asm(void);

/* entradas da rotina assembly da pista, montadas a cada quadro */
int rd_center16, rd_step16;
unsigned char rd_far_i, rd_mid_until, rd_band, rd_dash_on;
/* entradas da rotina assembly do carro */
int car_cx, car_base_y, car_w, car_lean;
unsigned char car_body, car_glass, car_dark, car_light, car_spoiler;
/* entradas dos preenchimentos do ceu */
unsigned char fill_y, fill_h, fill_pat;
unsigned char col_x, col_y, col_h, col_pat;

#asm
; ---------- plot ----------
; plot(x, y, cor): convencao smallc. Tabelas de mascara/padrao
; evitam lacos de deslocamento.
_plot:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    ld (plot_c),a
    ld a,(ix+6)         ; y (byte baixo; y fora de 0..191 nao ocorre
    ld (plot_y),a       ;  nos chamadores, exceto y>=192 que recorta)
    ld a,(ix+7)
    or a
    jr nz,plot_ret
    ld l,(ix+8)         ; x
    ld h,(ix+9)
    ld a,h
    or a
    jr nz,plot_ret
    ld a,l
    cp 128
    jr nc,plot_ret
    ld a,(plot_y)
    cp 192
    jr nc,plot_ret
    ld b,a              ; b = y
    ld a,l
    and 3
    ld (plot_off),a
    ld a,l
    srl a
    srl a
    ld e,a              ; e = x/4
    ld l,b
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld bc,$8000
    add hl,bc
    ld d,0
    add hl,de           ; hl = VRAM + y*32 + x/4
    ld a,(plot_off)
    ld e,a
    ld d,0
    push hl
    ld hl,plot_masktab
    add hl,de
    ld a,(hl)
    cpl
    ld b,a              ; b = ~mascara
    ld a,(plot_c)
    and 3
    add a,a
    add a,a
    ld e,a
    ld a,(plot_off)
    add a,e
    ld e,a
    ld hl,plot_pattab
    add hl,de
    ld c,(hl)           ; c = padrao
    pop hl
    ld a,(hl)
    and b
    or c
    ld (hl),a
plot_ret:
    pop ix
    ret
plot_masktab: db $C0,$30,$0C,$03
plot_pattab:
    db $00,$00,$00,$00
    db $40,$10,$04,$01
    db $80,$20,$08,$02
    db $C0,$30,$0C,$03
plot_c: db 0
plot_y: db 0
plot_off: db 0
pat_tab: db $00,$55,$AA,$FF

; ---------- span_regs ----------
; Retangulo pequeno com registradores: hl=x (com sinal), c=y,
; d=w, e=h, a=cor. y/h ja dentro da tela; recorta so em x.
; Mascaras/padroes ficam nos registradores alternativos.
span_regs:
    ld (span_h),a       ; guarda cor temporariamente em span_h
    ld a,e
    or a
    ret z
    ld (span_rows),a
    ld a,d
    or a
    ret z
    ld (span_w),a
    ld a,c
    ld (span_y),a
    bit 7,h
    jr z,span_xok
    ld a,(span_w)
    ld e,a
    ld d,0
    add hl,de           ; w += x (x negativo)
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ld a,l
    ld (span_w),a
    ld hl,0
span_xok:
    ld a,l
    cp 128
    ret nc
    ld (span_x),a
    ld b,a
    ld a,(span_w)
    add a,b
    cp 129
    jr c,span_wok
    ld a,128
    sub b
    ld (span_w),a
span_wok:
    ; padrao da cor
    ld a,(span_h)
    and 3
    ld e,a
    ld d,0
    push hl
    ld hl,pat_tab
    add hl,de
    ld a,(hl)
    ld (span_pat),a
    pop hl
    ; bx, x2, bx2, n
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
    ; mascaras
    ld a,(span_x)
    and 3
    ld e,a
    ld d,0
    ld hl,span_m1tab
    add hl,de
    ld a,(hl)
    ld (span_m1),a
    ld a,(span_x2)
    and 3
    ld e,a
    ld hl,span_m2tab
    add hl,de
    ld a,(hl)
    ld (span_m2),a
    ; registradores alternativos: b'=nm1 c'=pat1 d'=nm2 e'=pat2
    ; h'=nm l'=patm
    exx
    ld a,(span_m1)
    ld b,a
    cpl
    ld b,a              ; nm1 (b' temporario via a)
    ld a,(span_m1)
    ld c,a
    ld a,(span_pat)
    and c
    ld c,a              ; pat1
    ld a,(span_m2)
    ld d,a
    cpl
    ld d,a              ; nm2
    ld a,(span_m2)
    ld e,a
    ld a,(span_pat)
    and e
    ld e,a              ; pat2
    ld a,(span_m1)
    ld h,a
    ld a,(span_m2)
    and h
    ld h,a
    cpl
    ld h,a              ; nm
    ld a,(span_m1)
    ld l,a
    ld a,(span_m2)
    and l
    ld l,a
    ld a,(span_pat)
    and l
    ld l,a              ; patm
    exx
    ; ponteiro da primeira linha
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
span_row:
    push hl
    ld a,(span_n)
    or a
    jr z,span_single
    exx
    ld a,b              ; nm1
    exx
    and (hl)
    ld b,a
    exx
    ld a,c              ; pat1
    exx
    or b
    ld (hl),a
    inc hl
    ld a,(span_n)
    dec a
    jr z,span_last
    ld b,a
    ld a,(span_pat)
span_mid:
    ld (hl),a
    inc hl
    djnz span_mid
span_last:
    exx
    ld a,d              ; nm2
    exx
    and (hl)
    ld b,a
    exx
    ld a,e              ; pat2
    exx
    or b
    ld (hl),a
    jr span_next
span_single:
    exx
    ld a,h              ; nm
    exx
    and (hl)
    ld b,a
    exx
    ld a,l              ; patm
    exx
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
span_x: db 0
span_x2: db 0
span_y: db 0
span_w: db 0
span_h: db 0
span_pat: db 0
span_bx: db 0
span_n: db 0
span_rows: db 0
span_m1: db 0
span_m2: db 0

; rect e rect_fast tem a mesma assinatura e, neste jogo, todos os
; chamadores de rect ja passam x/y/w/h dentro da tela.
_rect:
_rect_fast:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    ld e,(ix+6)         ; h
    ld d,(ix+8)         ; w
    ld c,(ix+10)        ; y
    ld l,(ix+12)        ; x
    ld h,(ix+13)
    pop ix
    jp span_regs

; ---------- pista ----------
; draw_road_asm: calcula e desenha a pista em 45 linhas logicas
; duplicadas (y=78..167) direto na VRAM. Estado em registradores
; ponteiros, HL'/DE' centro/passo), preenchimento desenrolado.
; Entradas em C: _rd_center16, _rd_step16, _rd_far_i,
; _rd_mid_until, _rd_band, _rd_dash_on; padroes em _cache_*;
; meia largura em _halfw; centros escritos em _center_px.
draw_fill:
    ; a=padrao, de=destino, b=quantidade (1..32); volta com de
    ; avancado. Salta para dentro do bloco desenrolado.
    push hl
    ld hl,draw_fill_end
    push bc
    ld c,b
    ld b,0
    sla c
    rl b
    or a
    sbc hl,bc
    pop bc
    jp (hl)
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
    ld (de),a
    inc de
draw_fill_end:
    pop hl
    ret

_draw_road_asm:
    push ix
    push iy
    ld ix,_halfw
    ld iy,_center_px
    ld hl,$8000+78*32
    ld (dr_vram),hl
    xor a
    ld (dr_i),a
    ld (dr_band_count),a
    ld (dr_dash_count),a
    ld a,(_rd_band)
    ld (dr_band),a
    ld a,(_rd_dash_on)
    ld (dr_dash_on),a
    exx
    ld hl,(_rd_center16)
    ld de,(_rd_step16)
    exx
dr_row:
    ; centro = center16 >> 4; center16 -= step16 (registradores alternativos)
    exx
    ld a,l
    srl a
    srl a
    srl a
    srl a
    ld b,a
    ld a,h
    sla a
    sla a
    sla a
    sla a
    or b
    ld c,a              ; c' = centro
    or a
    sbc hl,de
    exx
    ; centro e meia largura
    exx
    ld a,c
    exx
    ld (iy+0),a
    ld (iy+1),a
    inc iy
    inc iy
    ld (dr_center),a
    ld a,(ix+0)
    inc ix
    inc ix
    ld (dr_halfw),a
    ld b,a
    ld a,(dr_center)
    sub b
    ld (dr_left),a
    ld a,(dr_center)
    add a,b
    ld (dr_right),a
    ; padroes da linha
    ld a,(dr_i)
    ld b,a
    ld a,(_rd_far_i)
    cp b
    jr z,dr_visible
    jr c,dr_visible
    ld a,(_cache_far)
    ld (dr_gpat),a
    ld (dr_rpat),a
    ld (dr_lpat),a
    ld (dr_epat),a
    ld a,255
    ld (dr_dash),a
    jr dr_write
dr_visible:
    ld a,(dr_band)
    ld e,a
    ld d,0
    ld hl,_cache_ground
    add hl,de
    ld a,(hl)
    ld (dr_gpat),a
    ld a,(dr_i)
    ld b,a
    ld a,(_rd_mid_until)
    cp b
    jr z,dr_roadpat
    jr c,dr_roadpat
    ld a,(_cache_mid)
    jr dr_rpat_done
dr_roadpat:
    ld a,(_cache_road)
dr_rpat_done:
    ld (dr_rpat),a
    ld a,(dr_band)
    add a,a
    add a,a
    ld b,a
    ld a,(dr_left)
    and 3
    add a,b
    ld e,a
    ld d,0
    ld hl,_cache_edge_l
    add hl,de
    ld a,(hl)
    ld (dr_lpat),a
    ld a,(dr_right)
    and 3
    add a,b
    ld e,a
    ld hl,_cache_edge_r
    add hl,de
    ld a,(hl)
    ld (dr_epat),a
    ld a,255
    ld (dr_dash),a
    ld a,(dr_halfw)
    cp 10
    jr c,dr_write
    ld a,(dr_dash_on)
    or a
    jr z,dr_write
    ld a,(dr_center)
    srl a
    srl a
    ld (dr_dash),a
dr_write:
    ld hl,(dr_vram)
    call dr_write_row
    ld hl,(dr_vram)
    ld de,32
    add hl,de
    call dr_write_row
    ld hl,(dr_vram)
    ld de,64
    add hl,de
    ld (dr_vram),hl
    jr dr_advance
dr_write_row:
    push hl
    ld a,(dr_left)
    srl a
    srl a
    ld (dr_left_bx),a
    ld a,(dr_right)
    srl a
    srl a
    ld (dr_right_bx),a
    pop hl
    push hl
    ex de,hl            ; de = destino
    ld a,(dr_left_bx)
    or a
    jr z,dr_edge1
    ld b,a
    ld a,(dr_gpat)
    call draw_fill
dr_edge1:
    ld a,(dr_lpat)
    ld (de),a
    inc de
    ld a,(dr_right_bx)
    ld b,a
    ld a,(dr_left_bx)
    inc a
    sub b
    jr nc,dr_edge2
    neg
    ld b,a
    ld a,(dr_rpat)
    call draw_fill
dr_edge2:
    pop hl
    push hl
    ld a,(dr_right_bx)
    ld e,a
    ld d,0
    add hl,de
    ex de,hl
    ld a,(dr_epat)
    ld (de),a
    inc de
    ld a,(dr_right_bx)
    cp 31
    jr nc,dr_dashw
    ld b,a
    ld a,31
    sub b
    ld b,a
    ld a,(dr_gpat)
    call draw_fill
dr_dashw:
    ld a,(dr_dash)
    cp 32
    jr nc,dr_next
    pop hl
    push hl
    ld e,a
    ld d,0
    add hl,de
    ld a,(_cache_dash)
    ld (hl),a
dr_next:
    pop hl
    ret
dr_advance:
    ld a,(dr_band_count)
    inc a
    cp 2
    jr nz,dr_band_ok
    xor a
    ld (dr_band_count),a
    ld a,(dr_band)
    xor 1
    ld (dr_band),a
    jr dr_dash_cnt
dr_band_ok:
    ld (dr_band_count),a
dr_dash_cnt:
    ld a,(dr_dash_count)
    inc a
    cp 4
    jr nz,dr_dash_ok
    xor a
    ld (dr_dash_count),a
    ld a,(dr_dash_on)
    xor 1
    ld (dr_dash_on),a
    jr dr_i_next
dr_dash_ok:
    ld (dr_dash_count),a
dr_i_next:
    ld a,(dr_i)
    inc a
    ld (dr_i),a
    cp 45
    jp nz,dr_row
    pop iy
    pop ix
    ret
dr_vram: dw 0
dr_i: db 0
dr_band: db 0
dr_band_count: db 0
dr_dash_on: db 0
dr_dash_count: db 0
dr_center: db 0
dr_halfw: db 0
dr_left: db 0
dr_right: db 0
dr_left_bx: db 0
dr_right_bx: db 0
dr_gpat: db 0
dr_rpat: db 0
dr_lpat: db 0
dr_epat: db 0
dr_dash: db 0

; ---------- carro ----------
; draw_car_asm: vista traseira escalada, a partir das globais
; _car_cx/_car_base_y/_car_w (int), _car_body/_car_glass/
; _car_dark/_car_light (cor), _car_lean (int), _car_spoiler.
; Cada parte e um span_fill; sem chamadas C por parte.
car_span:
    ; entrada: hl=x, c=y, d=w, e=h, cor em car_span_color
    ld a,(car_span_color)
    jp span_regs
car_span_color: db 0

_draw_car_asm:
    ld a,(_car_w)
    ld (car_w),a
    ld e,a
    ld d,0
    ld hl,car_htab
    add hl,de
    ld a,(hl)
    ld (car_h),a
    ld hl,(_car_cx)
    ld a,(_car_w)
    srl a
    ld e,a
    ld d,0
    or a
    sbc hl,de
    ld (car_x),hl
    ld a,(_car_base_y)
    ld b,a
    ld a,(car_h)
    ld c,a
    ld a,b
    sub c
    ld (car_y),a
    ld a,(car_w)
    cp 7
    jr nc,car_big
    ; carro longe: bloco simples com lanternas
    ld a,(_car_body)
    ld (car_span_color),a
    ld hl,(car_x)
    ld a,(car_y)
    ld c,a
    ld a,(car_w)
    ld d,a
    ld a,(car_h)
    ld e,a
    call car_span
    ld a,(_car_light)
    ld (plot_c),a
    ld hl,(car_x)
    ld a,(_car_base_y)
    dec a
    ld (plot_y),a
    call car_plot
    ld hl,(car_x)
    ld a,(car_w)
    dec a
    ld e,a
    ld d,0
    add hl,de
    call car_plot
    ret
car_big:
    ld a,(car_w)
    srl a
    srl a
    ld (car_w5),a
    ld a,(car_w)
    srl a
    srl a
    srl a
    inc a
    ld (car_w6),a
    ld a,(car_h)
    srl a
    srl a
    ld (car_h3),a
    ; rodas (so carros grandes; medios sao simplificados)
    ld a,(car_w)
    cp 16
    jr c,car_body
    ld a,(_car_dark)
    ld (car_span_color),a
    ld hl,(car_x)
    ld a,(_car_base_y)
    ld b,a
    ld a,(car_h3)
    ld c,a
    ld a,b
    sub c
    ld c,a
    ld a,(car_w6)
    ld d,a
    ld a,(car_h3)
    ld e,a
    call car_span
    ld hl,(car_x)
    ld a,(car_w)
    ld e,a
    ld d,0
    add hl,de
    ld a,(car_w6)
    ld e,a
    or a
    sbc hl,de
    ld a,(_car_base_y)
    ld b,a
    ld a,(car_h3)
    ld c,a
    ld a,b
    sub c
    ld c,a
    ld a,(car_w6)
    ld d,a
    ld a,(car_h3)
    ld e,a
    call car_span
car_body:
    ; carroceria
    ld a,(_car_body)
    ld (car_span_color),a
    ld hl,(car_x)
    ld a,(car_y)
    ld b,a
    ld a,(car_h3)
    add a,b
    ld c,a
    ld a,(car_w)
    ld d,a
    ld a,(car_h)
    ld b,a
    ld a,(car_h3)
    ld e,a
    ld a,b
    sub e
    ld e,a
    call car_span
    ; cabine
    ld hl,(car_x)
    ld a,(car_w5)
    ld e,a
    ld d,0
    add hl,de
    ld de,(_car_lean)
    add hl,de
    ld a,(car_y)
    ld c,a
    ld a,(car_w5)
    add a,a
    ld b,a
    ld a,(car_w)
    sub b
    ld d,a
    ld a,(car_h3)
    inc a
    ld e,a
    call car_span
    ; vidro traseiro
    ld a,(car_w)
    cp 16
    jr c,car_stripe
    ld a,(car_h3)
    cp 2
    jr c,car_stripe
    ld a,(_car_glass)
    ld (car_span_color),a
    ld hl,(car_x)
    ld a,(car_w5)
    add a,2
    ld e,a
    ld d,0
    add hl,de
    ld de,(_car_lean)
    add hl,de
    ld a,(car_y)
    inc a
    ld c,a
    ld a,(car_w5)
    add a,a
    add a,4
    ld b,a
    ld a,(car_w)
    sub b
    ld d,a
    ld a,(car_h3)
    dec a
    ld e,a
    call car_span
car_stripe:
    ; faixa central
    ld a,(_car_light)
    ld (car_span_color),a
    ld hl,(_car_cx)
    dec hl
    ld de,(_car_lean)
    add hl,de
    ld a,(car_y)
    ld b,a
    ld a,(car_h3)
    add a,b
    ld c,a
    ld d,2
    ld a,(car_h)
    ld b,a
    ld a,(car_h3)
    ld e,a
    ld a,b
    sub e
    ld e,a
    call car_span
    ; lanternas
    ld hl,(car_x)
    inc hl
    ld a,(_car_base_y)
    ld b,a
    ld a,(car_h3)
    ld c,a
    ld a,b
    sub c
    ld c,a
    ld a,(car_w6)
    ld d,a
    ld e,2
    call car_span
    ld hl,(car_x)
    ld a,(car_w)
    ld e,a
    ld d,0
    add hl,de
    ld a,(car_w6)
    inc a
    ld e,a
    or a
    sbc hl,de
    ld a,(_car_base_y)
    ld b,a
    ld a,(car_h3)
    ld c,a
    ld a,b
    sub c
    ld c,a
    ld a,(car_w6)
    ld d,a
    ld e,2
    call car_span
    ; para-choque
    ld a,(car_w)
    cp 16
    jr c,car_spoiler
    ld a,(_car_dark)
    ld (car_span_color),a
    ld hl,(car_x)
    inc hl
    ld a,(_car_base_y)
    sub 2
    ld c,a
    ld a,(car_w)
    sub 2
    ld d,a
    ld e,2
    call car_span
car_spoiler:
    ; aerofolio do jogador
    ld a,(_car_light)
    ld (car_span_color),a
    ld a,(_car_spoiler)
    or a
    ret z
    ld hl,(_car_cx)
    ld a,(car_w)
    srl a
    ld e,a
    ld d,0
    or a
    sbc hl,de
    ld de,(_car_lean)
    add hl,de
    ld a,(_car_base_y)
    sub 23
    ld c,a
    ld a,(car_w)
    ld d,a
    ld e,3
    call car_span
    ld hl,(_car_cx)
    ld de,12
    or a
    sbc hl,de
    ld a,(_car_base_y)
    sub 20
    ld c,a
    ld d,3
    ld e,3
    call car_span
    ld hl,(_car_cx)
    ld de,9
    add hl,de
    ld a,(_car_base_y)
    sub 20
    ld c,a
    ld d,3
    ld e,3
    jp car_span

; car_plot: hl=x, plot_y=y, plot_c=cor (x dentro da tela)
car_plot:
    ld a,h
    or a
    ret nz
    ld a,l
    cp 128
    ret nc
    ld a,(plot_y)
    cp 192
    ret nc
    ld b,a
    ld a,l
    and 3
    ld (plot_off),a
    ld a,l
    srl a
    srl a
    ld e,a
    ld l,b
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld bc,$8000
    add hl,bc
    ld d,0
    add hl,de
    ld a,(plot_off)
    ld e,a
    ld d,0
    push hl
    ld hl,plot_masktab
    add hl,de
    ld a,(hl)
    cpl
    ld b,a
    ld a,(plot_c)
    and 3
    add a,a
    add a,a
    ld e,a
    ld a,(plot_off)
    add a,e
    ld e,a
    ld hl,plot_pattab
    add hl,de
    ld c,(hl)
    pop hl
    ld a,(hl)
    and b
    or c
    ld (hl),a
    ret

car_htab: db 3,3,3,3,3,3,3,4,4,5,6,6,7,7,8,9
          db 9,10,10,11,12,12,13,13,14,15,15,16,16,17,18
          db 18,19,19,20,21,21
; fill_rows_asm: linhas cheias _fill_y/_fill_h com _fill_pat
_fill_rows_asm:
    ld a,(_fill_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(_fill_h)
    ld (fill_rows_left),a
fill_rows_loop:
    push hl
    ex de,hl
    ld a,(_fill_pat)
    ld b,32
    call draw_fill
    pop hl
    ld de,32
    add hl,de
    ld a,(fill_rows_left)
    dec a
    ld (fill_rows_left),a
    jr nz,fill_rows_loop
    ret
fill_rows_left: db 0

; fill_col_asm: coluna de bytes _col_x/_col_y/_col_h/_col_pat
_fill_col_asm:
    ld a,(_col_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(_col_x)
    ld e,a
    ld d,0
    add hl,de
    ld a,(_col_h)
    ld b,a
    ld a,(_col_pat)
    ld de,32
fill_col_loop:
    ld (hl),a
    add hl,de
    djnz fill_col_loop
    ret

car_w: db 0
car_h: db 0
car_x: dw 0
car_y: db 0
car_w5: db 0
car_w6: db 0
car_h3: db 0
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
    {'J', {1,1,1,5,2}}, {'K', {5,5,6,5,5}}, {'L', {4,4,4,4,7}},
    {'M', {5,7,7,5,5}}, {'N', {5,7,7,7,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'Q', {2,5,5,6,3}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'W', {5,5,5,7,5}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}}, {'Z', {7,1,2,4,7}},
    {':', {0,2,0,2,0}}, {'-', {0,0,7,0,0}}, {'<', {1,2,4,2,1}},
    {'>', {4,2,1,2,4}}, {'!', {2,2,2,0,2}}, {'.', {0,0,0,0,2}},
    {'/', {1,1,2,4,4}}, {'+', {0,2,7,2,0}},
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
    int n = 0;
    while (s[n]) n++;
    return n * 4 * scale - scale;
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((128 - text_w(s, scale)) / 2, y, s, c, scale);
}

/* inteiro decimal com largura minima (zeros a esquerda se pad) */
static void draw_num(int x, int y, int v, int digits, int pad,
                     unsigned char c, int scale)
{
    char buf[8];
    int i, n = 0;
    if (v < 0) v = 0;
    if (v == 0) buf[n++] = '0';
    while (v > 0 && n < 7) {
        buf[n++] = (char)('0' + v % 10);
        v /= 10;
    }
    while (n < digits) buf[n++] = pad ? '0' : ' ';
    for (i = 0; i < n / 2; i++) {
        char t = buf[i];
        buf[i] = buf[n - 1 - i];
        buf[n - 1 - i] = t;
    }
    buf[n] = 0;
    draw_text(x, y, buf, c, scale);
}

/* ---------------- som (AY-3-8910) ---------------- */
/* Canal A: efeitos. Canal B: motor, altura conforme a velocidade. */

/* reg7: tons A e B ligados, tom C e ruidos desligados,
 * IOA saida (bit6=1, seletor da matriz), IOB entrada (bit7=0) */
#define AY_MIXER_TONE  0x7C
/* batida: ruido no canal A (bit3=0), tom A desligado (bit0=1) */
#define AY_MIXER_NOISE 0x75

static unsigned char ay_mixer = AY_MIXER_TONE;
static int sfx_frames;      /* >0 enquanto um efeito toca no canal A */
static int sfx_kind;        /* 1 batida, 2 ultrapassagem, 3 volta/
                               largada, 4 fim, 5 derrapagem/acostamento,
                               6 troca de marcha */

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
    ay_mixer = AY_MIXER_TONE;
    ay_write(7, ay_mixer);
    ay_tone(0, 0, 0);
    ay_tone(1, 0, 0);
    ay_tone(2, 0, 0);
    sfx_frames = 0;
}

static void sound_off(void)
{
    ay_mixer = AY_MIXER_TONE;
    ay_write(7, ay_mixer);
    ay_tone(0, 0, 0);
    ay_tone(1, 0, 0);
    ay_tone(2, 0, 0);
    sfx_frames = 0;
}

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 22 : (kind == 2) ? 10 :
                 (kind == 3) ? 36 : (kind == 4) ? 60 :
                 (kind == 6) ? 8 : 6;
}

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0) return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_mixer = AY_MIXER_TONE;
        ay_write(7, ay_mixer);
        ay_tone(0, 0, 0);
        return;
    }
    if (sfx_kind == 1) {
        /* batida: ruido grave caindo */
        ay_mixer = AY_MIXER_NOISE;
        ay_write(7, ay_mixer);
        ay_write(6, (unsigned char)(6 + (22 - sfx_frames)));
        ay_write(8, 13);
    } else if (sfx_kind == 5) {
        /* acostamento: ruido curto e baixo */
        ay_mixer = AY_MIXER_NOISE;
        ay_write(7, ay_mixer);
        ay_write(6, 18);
        ay_write(8, 7);
    } else if (sfx_kind == 2) {
        /* ultrapassagem: sopro ascendente rapido */
        ay_tone(0, 60 + sfx_frames * 16, 9);
    } else if (sfx_kind == 6) {
        /* troca de marcha: blip curto */
        ay_tone(0, 140, 10);
    } else if (sfx_kind == 3) {
        /* volta/largada: tres notas subindo */
        ay_tone(0, sfx_frames > 24 ? 191 : sfx_frames > 12 ? 143 : 95, 11);
    } else {
        /* fim: notas descendo */
        ay_tone(0, sfx_frames > 40 ? 191 : sfx_frames > 20 ? 227 : 286, 11);
    }
}

int gear;                   /* 0 = marcha baixa, 1 = marcha alta */

/* motor no canal B: a rotacao sobe com a velocidade dentro da
 * marcha; ao engatar a alta o som cai e volta a subir */
static void engine_sound(int speed_kmh)
{
    int period = gear ? 720 - speed_kmh * 2 : 620 - speed_kmh * 3;
    if (period < 90) period = 90;
    ay_tone(1, period, speed_kmh > 0 ? 5 : 3);
}

/* ---------------- entrada: matriz direta pelo AY ----------------
 * IOA (reg 14) seleciona a linha (bit da linha em 0), IOB (reg 15)
 * devolve os bits da linha, ativos em 0. Linhas e bits conferidos
 * no driver do MAME (mc1000) e no joystick.asm do z88dk:
 *   Y1 (0xFD): A=01  I/joy-sobe=02  Q/joy-desce=04  Y/joy-esq=08
 *              1/joy-dir=10  9/fogo=20
 *   Y0 (0xFE): P=04        Y5 (0xDF): M=02
 *   Y7 (0x7F): O=02        Y4 (0xEF): espaco=08
 * O registrador 7 e reescrito a cada varredura (com o mixer atual,
 * para nao matar o ruido da batida) garantindo IOA=saida e
 * IOB=entrada sem desligar os tons. */
static unsigned char scan_line(unsigned char latch)
{
    z80_outp(0x20, 7);
    z80_outp(0x60, ay_mixer);
    z80_outp(0x20, 14);
    z80_outp(0x60, latch);
    z80_outp(0x20, 15);
    return (unsigned char)~z80_inp(0x40);
}

/* 1 = modo joystick (bit Q da linha Y1 e o desce/freio do
 * joystick), 0 = modo teclado (Q acelera, A freia). Escolhido no
 * titulo pela forma de comecar: fogo do joystick ou M/espaco. */
int control_joystick_mode;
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
 * espera 24 ticks por quadro (~15 fps; a pista em perspectiva
 * nao cabe em 30 fps no CG6, e o dt compensa o passo do jogo).
 * A rotina e propria e NAO
 * encadeia a da ROM: a do BASIC varre o teclado pelo mesmo AY
 * (mexendo em reg7/reg14 no meio da nossa varredura). */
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
    next_frame += 24;
    if ((int)(ticks - next_frame) > 24)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0) {
        if (++guard > 20000U) {
            next_frame = ticks;
            break;
        }
    }
}

/* ---------------- cores (CG6 CSS=0) ----------------
 * 0 verde (grama/montanhas), 1 amarelo (faixa/oleo/texto),
 * 2 azul (ceu/asfalto/painel), 3 vermelho (bordas/placas/carro).
 * Padroes de byte da pista, lidos pela rotina assembly: */
unsigned char cache_ground[2] = { 0x00, 0x00 };
unsigned char cache_road = 0xAA, cache_far = 0x00;
unsigned char cache_mid = 0x88, cache_dash = 0x96;
unsigned char cache_edge_l[2][4] = {
    { 0xFF, 0x3F, 0x0F, 0x03 }, { 0x55, 0x15, 0x05, 0x01 }
};
unsigned char cache_edge_r[2][4] = {
    { 0xC0, 0xF0, 0xFC, 0xFF }, { 0x40, 0x50, 0x54, 0x55 }
};
static const unsigned char opp_colors[3] = { 1, 3, 0 };

/* ---------------- estado do jogo ----------------
 * Variaveis principais sem static de proposito: o smoke test le
 * e ajusta algumas pelos enderecos do .map. */
int race_state;             /* 0 = classificacao, 1 = corrida */
int lap_no;                 /* volta atual da corrida, 1..4 */
int lap_pos;                /* posicao na volta, 0..LAP_LEN-1 */
int time_left;              /* segundos restantes */
int score;                  /* pontos */
int grid_pos;               /* posicao de largada, 1..4 */
int qual_time;              /* tempo da volta de classificacao */
int qual_elapsed;           /* segundos decorridos na classificacao */
int passed_total;           /* ultrapassagens na corrida */
int countdown_ticks;        /* largada: ticks ate liberar o carro */
int skid;                   /* quadros derrapando no oleo */
int speed16;                /* velocidade em km/h x 16 */
int speed_kmh;
int player_x16;             /* centro do carro do jogador, px x 16 */
int player_x;
int curve16;                /* curvatura atual x 16 (-48..48) */
int frames_rendered;        /* quadros desenhados na corrida */

static int curve_target16;
static int time_frac;       /* ticks acumulados p/ o relogio */
static int skid_dir;
static int prev_input;
static int result_kind;     /* 0 nao classificou, 1 tempo esgotado, 2 completou */
static int invuln;          /* quadros sem nova batida */
static int shake;           /* quadros de tremida apos batida */
static int banner_frames;   /* quadros do aviso central */
static const char *banner_text;
static int banner_drawn;
static int sky_redrawn;
static int band_acc;        /* distancia p/ faixas da pista */
static int band_phase, dash_phase;
static int mount_frac;      /* deslocamento das montanhas */
static int mount_off_px;
static int mount_off_shown;
static unsigned int rng_state;

static int rand16(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (int)((rng_state >> 8) & 0x7FFF);
}

/* adversarios: z = distancia a frente (0 = ao lado do jogador,
 * ~620 = horizonte), lane = posicao lateral na pista (-42..42) */
int opp_z16[MAXOPP];
int opp_z[MAXOPP];
int opp_lane[MAXOPP];
static unsigned char opp_speed[MAXOPP];
static unsigned char opp_color[MAXOPP];
static unsigned char opp_counted[MAXOPP];

static void spawn_opp(int i, int z)
{
    static const int lanes[4] = { -40, -14, 14, 40 };
    opp_z16[i] = z << 4;
    opp_z[i] = z;
    opp_lane[i] = lanes[rand16() & 3] + (rand16() & 7) - 3;
    opp_speed[i] = (unsigned char)(118 + (rand16() & 63) + lap_no * 4);
    if (opp_speed[i] > 208) opp_speed[i] = 208;
    opp_color[i] = (unsigned char)(rand16() % 3);
    opp_counted[i] = 0;
}

/* placas (kind 0, fora da pista) e pocos de oleo (kind 1, na
 * borda da pista): objetos parados que vem ao encontro do carro */
int obj_z16[MAXOBJ];
int obj_z[MAXOBJ];
int obj_lane[MAXOBJ];
int obj_kind[MAXOBJ];
static unsigned char obj_counted[MAXOBJ];

static void spawn_obj(int i, int z)
{
    obj_z16[i] = z << 4;
    obj_z[i] = z;
    obj_kind[i] = rand16() & 1;
    if (obj_kind[i] == 0)
        obj_lane[i] = (rand16() & 1) ? 68 : -68;    /* placa */
    else
        obj_lane[i] = (rand16() & 1) ? 44 : -44;    /* oleo */
    obj_counted[i] = 0;
}

/* ---------------- geometria da pista ----------------
 * halfw[i]: meia largura da pista na linha i (3 px no horizonte,
 * 57 px embaixo). center_px[i]: centro da pista na linha, com a
 * curva deslocando o horizonte para o lado da curva. */
unsigned char halfw[ROAD_ROWS];
unsigned char center_px[ROAD_ROWS];

static void init_geometry(void)
{
    int i;
    /* (i*i/16)*54 nao estoura o int de 16 bits; i*i*54 estouraria */
    for (i = 0; i < ROAD_ROWS; i++)
        halfw[i] = (unsigned char)(3 + ((i * i / 16) * 54) / 495);
}

/* linha da tela (y) da base de um carro a distancia z */
static int y_of_z(int z)
{
    if (z < 0) z = 0;
    return 167 - (89 * (z / 10)) / ((z + 110) / 10);
}
/* perspectiva de um carro a distancia z: 256 ao lado do jogador,
 * caindo com a distancia; uma divisao so por carro */
static int persp_of_z(int z)
{
    if (z < 0) z = 0;
    return (110 << 8) / (z + 110);
}

/* monta as entradas da pista e chama a rotina assembly, que
 * calcula centro/bordas/padroes e escreve as linhas direto na
 * VRAM (em C esse laco custava ~440 mil T-states por quadro). */
static void build_and_draw_road(void)
{
    int curve_shift = curve16 * 34 / 48;
    int far_i = y_of_z(650) - ROAD_Y;
    if (far_i < 0) far_i = 0;
    if (far_i > ROAD_ROWS) far_i = ROAD_ROWS;
    rd_center16 = (64 + curve_shift) << 4;
    rd_step16 = (curve_shift << 5) / (ROAD_ROWS - 1);
    rd_far_i = (unsigned char)(far_i / 2);
    rd_mid_until = (unsigned char)(far_i / 2);
    if (rd_mid_until > ROAD_ROWS / 2) rd_mid_until = ROAD_ROWS / 2;
    rd_band = (unsigned char)band_phase;
    rd_dash_on = (unsigned char)dash_phase;
    draw_road_asm();
}

/* ---------------- ceu e montanhas ----------------
 * So redesenha quando a fase muda ou as montanhas andaram pelo
 * menos 2 px (a curva desloca a paisagem devagar). */
static const unsigned char mount_profile[32] = {
    8,10,14,18,24,30,26,20,15,11,9,12,17,23,28,32,
    27,21,16,12,10,13,19,25,29,24,18,13,10,8,11,16
};

static void draw_sky(int force)
{
    int mount_off = mount_off_px;
    int x;
    mount_off &= 63;
    if (!force) {
        int d = mount_off - mount_off_shown;
        if (d < 0) d = -d;
        if (d < 4 && d < 60) return;
    }
    mount_off_shown = mount_off;
    sky_redrawn = 1;
    fill_y = SKY_Y;
    fill_h = ROAD_Y - SKY_Y;
    fill_pat = 0xAA;
    fill_rows_asm();
    rect(92, 15, 12, 10, 1);    /* sol */
    rect(90, 17, 16, 6, 1);
    /* montanhas em colunas de 4 px, com topo claro nas altas */
    for (x = 0; x < 128; x += 4) {
        int h = mount_profile[((x >> 2) + mount_off) & 31];
        col_x = (unsigned char)(x >> 2);
        col_y = (unsigned char)(ROAD_Y - h);
        col_h = (unsigned char)h;
        col_pat = 0x00;
        fill_col_asm();
        if (h >= 24) {
            col_h = 3;
            col_pat = 0x55;
            fill_col_asm();
        }
    }
}

/* ---------------- carros ----------------
 * Desenho proprio, vista traseira: carroceria, cabine com vidro,
 * rodas, lanternas e faixa. Adversario escala com a distancia;
 * o do jogador e fixo embaixo, inclinando a cabine ao virar. */
static void draw_car(int cx, int base_y, int w,
                     unsigned char body, unsigned char glass,
                     unsigned char dark, unsigned char light,
                     int lean, int spoiler)
{
    car_cx = cx;
    car_base_y = base_y;
    car_w = w;
    car_body = body;
    car_glass = glass;
    car_dark = dark;
    car_light = light;
    car_lean = lean;
    car_spoiler = (unsigned char)spoiler;
    draw_car_asm();
}

static void draw_opponents(void)
{
    int i;
    if (race_state == 0) return;    /* classificacao: pista livre */
    for (i = MAXOPP - 1; i >= 0; i--) {
        int z = opp_z[i];
        int y, row, cx, w, persp;
        if (z < -14 || z > 650) continue;
        persp = persp_of_z(z);
        y = ROAD_Y + ((89 * persp) >> 8);
        row = y - ROAD_Y;
        if (row >= ROAD_ROWS) row = ROAD_ROWS - 1;
        cx = center_px[row] + opp_lane[i] * halfw[row] / 64;
        w = (30 * persp) >> 8;
        if (w < 4) w = 4;
        draw_car(cx, y, w, opp_colors[opp_color[i]], 2, 2, 1, 0, 0);
    }
}

/* placas e pocos de oleo nas laterais da pista */
static void draw_objects(void)
{
    int i;
    for (i = MAXOBJ - 1; i >= 0; i--) {
        int z = obj_z[i];
        int y, row, cx, persp, w;
        if (z < -14 || z > 650) continue;
        persp = persp_of_z(z);
        y = ROAD_Y + ((89 * persp) >> 8);
        row = y - ROAD_Y;
        if (row >= ROAD_ROWS) row = ROAD_ROWS - 1;
        cx = center_px[row] + obj_lane[i] * halfw[row] / 64;
        if (obj_kind[i] == 0) {
            int bh;
            w = (24 * persp) >> 8;
            if (w < 4) w = 4;
            bh = w * 2 / 3;
            if (bh < 3) bh = 3;
            rect(cx - 1, y - bh, 2, bh, 0);          /* poste */
            rect(cx - w / 2, y - bh - bh / 2, w, bh, 3);
            if (w >= 12)
                rect(cx - w / 2 + 2, y - bh - bh / 2 + 2, w - 4, bh - 4, 1);
        } else {
            int h = 1 + ((5 * persp) >> 8);
            w = (20 * persp) >> 8;
            if (w < 4) w = 4;
            rect(cx - w / 2, y - h, w, h, 1);        /* oleo */
        }
    }
}

static void draw_player(int steer)
{
    int cx = player_x;
    int base_y = 167;
    if (shake > 0)
        cx += (shake & 1) ? 2 : -2;
    /* sombra */
    rect_fast(cx - 19, base_y - 3, 38, 3, 0);   /* sombra verde */
    draw_car(cx, base_y, 36, 3, 1, 2,
             1, steer * 2, 1);
}

/* ---------------- HUD ---------------- */
static int hud_speed_shown, hud_score_shown, hud_gear_shown;
static int hud_top_state, hud_top_lap, hud_top_time, hud_top_pos;

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 = (unsigned char)score;
    *(volatile unsigned char *)0x0124 = (unsigned char)lap_no;
}

static void draw_top(int force)
{
    if (!force && race_state == hud_top_state && lap_no == hud_top_lap &&
        time_left == hud_top_time && grid_pos == hud_top_pos)
        return;
    hud_top_state = race_state;
    hud_top_lap = lap_no;
    hud_top_time = time_left;
    hud_top_pos = grid_pos;
    rect(0, 0, 128, TOP_H, 2);
    if (race_state == 0) {
        draw_text(3, 3, "CLASSIF", 1, 1);
    } else {
        draw_text(3, 3, "VOLTA", 1, 1);
        draw_num(25, 3, lap_no, 1, 0, 1, 1);
        draw_text(29, 3, "/4", 1, 1);
    }
    draw_text(52, 3, "TEMPO", 1, 1);
    draw_num(74, 3, time_left, 2, 0,
             time_left <= 10 ? (unsigned char)3 : 1, 1);
    draw_text(96, 3, "POS", 1, 1);
    draw_num(110, 3, grid_pos, 1, 0, 1, 1);
    mirror_score();
}

static void draw_dash(int force)
{
    if (force) {
        rect(0, DASH_Y, 128, 192 - DASH_Y, 2);
        draw_text(3, DASH_Y + 2, "VEL", 1, 1);
        draw_text(40, DASH_Y + 2, "MARCHA", 1, 1);
        draw_text(88, DASH_Y + 2, "PONTOS", 1, 1);
        hud_speed_shown = -1;
        hud_score_shown = -1;
        hud_gear_shown = -1;
    }
    if (speed_kmh != hud_speed_shown &&
        (force || (frames_rendered % 3) == 0)) {
        int place, div;
        for (place = 0, div = 100; place < 3; place++, div /= 10) {
            int digit = (speed_kmh / div) % 10;
            int old = (hud_speed_shown < 0) ? -1
                      : (hud_speed_shown / div) % 10;
            if (digit != old) {
                rect(3 + place * 8, DASH_Y + 9, 8, 11, 2);
                draw_num(3 + place * 8, DASH_Y + 9, digit, 1, 0,
                         1, 2);
            }
        }
        hud_speed_shown = speed_kmh;
    }
    if (gear != hud_gear_shown) {
        hud_gear_shown = gear;
        rect(48, DASH_Y + 9, 24, 11, 2);
        draw_text(48, DASH_Y + 9, gear ? "ALTA" : "BAIXA",
                  gear ? (unsigned char)3 : 1, 1);
    }
    if (score != hud_score_shown) {
        hud_score_shown = score;
        rect(88, DASH_Y + 9, 38, 11, 2);
        draw_num(88, DASH_Y + 9, score, 4, 1, 1, 1);
        mirror_score();
    }
}

static void draw_banner(void)
{
    if (banner_frames <= 0 || !banner_text) return;
    rect(14, 30, 100, 16, 2);
    draw_text_c(35, banner_text, 1, 1);
}

static void show_banner(const char *text, int frames)
{
    banner_text = text;
    banner_frames = frames;
    banner_drawn = 0;
}

/* ---------------- fases e telas ---------------- */
static int sky_force;
static int dash_force;

static void apply_phase(void)
{
    z80_outp(0x80, 0x98);       /* CG6, CSS=0 */
    sky_force = 1;
    dash_force = 1;
    hud_top_state = -1;
}

static void draw_scene(int steer)
{
    sky_redrawn = 0;
    draw_sky(sky_force);
    sky_force = 0;
    if (sky_redrawn) banner_drawn = 0;
    build_and_draw_road();
    draw_objects();
    draw_opponents();
    draw_player(steer);
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;   /* exige soltar e apertar de novo */
    int blink = -1, i;
    race_state = 1;             /* cena de fundo com rivais */
    lap_no = 1;
    lap_pos = 0;
    time_left = RACE_TIME;
    score = 0;
    gear = 0;
    grid_pos = 1;
    qual_time = 0;
    passed_total = 0;
    countdown_ticks = 0;
    skid = 0;
    curve16 = 0;
    speed_kmh = 0;
    speed16 = 0;
    player_x = 64;
    player_x16 = 64 << 4;
    banner_frames = 0;
    rng_state = 22222U;
    for (i = 0; i < MAXOPP; i++)
        spawn_opp(i, 700);
    opp_z16[0] = 60 << 4; opp_z[0] = 60; opp_lane[0] = -28;
    opp_z16[1] = 150 << 4; opp_z[1] = 150; opp_lane[1] = 26;
    opp_z16[2] = 280 << 4; opp_z[2] = 280; opp_lane[2] = -14;
    opp_z16[3] = 460 << 4; opp_z[3] = 460; opp_lane[3] = 30;
    for (i = 0; i < MAXOBJ; i++)
        spawn_obj(i, 700);
    obj_z16[0] = 90 << 4; obj_z[0] = 90; obj_kind[0] = 0; obj_lane[0] = -68;
    obj_z16[1] = 200 << 4; obj_z[1] = 200; obj_kind[1] = 1; obj_lane[1] = 44;
    obj_z16[2] = 340 << 4; obj_z[2] = 340; obj_kind[2] = 0; obj_lane[2] = 68;
    apply_phase();
    draw_scene(0);
    rect(0, 0, 128, 38, 2);
    draw_text_c(3, "POLE", 1, 3);
    draw_text_c(20, "POSITION", (unsigned char)3, 2);
    draw_text_c(32, "MC-1000", 1, 1);
    rect(0, 146, 128, 46, 2);
    draw_text_c(149, "CLASSIFIQUE E CORRA 4 VOLTAS", 1, 1);
    draw_text_c(158, "O/P DIRECAO Q ACELERA A FREIA", 1, 1);
    draw_text_c(167, "FOGO/M TROCA A MARCHA B/A", 1, 1);
    for (;;) {
        int b = (int)((ticks / 184U) & 1U);
        if (b != blink) {
            blink = b;
            rect(0, 178, 128, 10, 2);
            if (blink)
                draw_text_c(180, "M TECLADO - FOGO JOYSTICK",
                            (unsigned char)3, 1);
        }
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            return;
        }
        prev = input;
        frame_wait();
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    rect(14, 46, 100, 100, 2);
    if (result_kind == 2) {
        draw_text_c(54, "FIM DA CORRIDA!", 1, 1);
        draw_text_c(66, "4 VOLTAS COMPLETAS", (unsigned char)3, 1);
    } else if (result_kind == 1) {
        draw_text_c(54, "TEMPO ESGOTADO", 1, 1);
        draw_text_c(66, "FIM DE JOGO", (unsigned char)3, 1);
    } else {
        draw_text_c(54, "NAO CLASSIFICOU", 1, 1);
        draw_text_c(66, "FIM DE JOGO", (unsigned char)3, 1);
    }
    draw_text(30, 82, "POSICAO", 1, 1);
    draw_num(62, 82, grid_pos, 1, 0, 1, 1);
    draw_text(30, 92, "CLASSIF", 1, 1);
    draw_num(62, 92, qual_time, 2, 0, 1, 1);
    draw_text(78, 92, "S", 1, 1);
    draw_text(30, 102, "CARROS", 1, 1);
    draw_num(58, 102, passed_total, 3, 0, 1, 1);
    draw_text(30, 112, "PONTOS", 1, 1);
    draw_num(58, 112, score, 4, 1, 1, 1);
    draw_text_c(130, "FOGO VOLTA", (unsigned char)3, 1);
    sound_off();
    sfx_start(result_kind == 2 ? 3 : 4);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return;
        prev = input;
        sfx_tick(1);
        frame_wait();
    }
}

/* ---------------- corrida ---------------- */
/* curva alvo por trecho da pista (12 trechos de 2000 unidades):
 * reta, curva a direita, reta, curva forte a esquerda, reta,
 * curva a direita e reta final - o mesmo circuito toda volta */
static const int track_curve[12] = {
    0, 24, 40, 24, 0, -24, -44, -24, 0, 36, 36, 0
};

static void start_countdown(void)
{
    countdown_ticks = 3 * 368;
    speed16 = 0;
    speed_kmh = 0;
    gear = 0;
    player_x16 = 64 << 4;
    player_x = 64;
    skid = 0;
    prev_input = 0xFFFF;
}

static void play_game(void)
{
    int i, input, steer, game_over;
    unsigned int last_ticks;

    rng_state = (unsigned int)(ticks | 1U);
    race_state = 0;             /* comeca na classificacao */
    lap_no = 1;
    lap_pos = 0;
    time_left = QUAL_TIME;
    time_frac = 0;
    score = 0;
    grid_pos = 4;
    qual_time = 0;
    qual_elapsed = 0;
    passed_total = 0;
    curve16 = 0;
    curve_target16 = 0;
    invuln = 0;
    shake = 0;
    band_acc = 0;
    band_phase = 0;
    dash_phase = 0;
    mount_frac = 0;
    mount_off_px = 0;
    frames_rendered = 0;
    result_kind = 0;
    for (i = 0; i < MAXOPP; i++)
        spawn_opp(i, 700);
    for (i = 0; i < MAXOBJ; i++)
        spawn_obj(i, 160 + i * 85);
    apply_phase();
    show_banner("CLASSIFICACAO!", 75);
    start_countdown();
    sound_off();
    engine_sound(0);
    last_ticks = ticks;
    game_over = 0;

    while (!game_over) {
        unsigned int now = ticks;
        int dt_ticks = (int)(now - last_ticks);
        int dt, offroad;
        last_ticks = now;
        if (dt_ticks < 1) dt_ticks = 1;
        if (dt_ticks > 48) dt_ticks = 48;
        dt = dt_ticks / 12;
        if (dt < 1) dt = 1;
        if (dt > 4) dt = 4;

        input = read_input();
        steer = 0;
        if (input & MOVE_LEFT) steer = -1;
        if (input & MOVE_RIGHT) steer = 1;

        /* fogo/M troca a marcha (so na borda do aperto) */
        if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE) &&
            countdown_ticks <= 0) {
            gear ^= 1;
            sfx_start(6);
        }
        prev_input = input;

        if (countdown_ticks > 0) {
            countdown_ticks -= dt_ticks;
            speed16 = 0;
            speed_kmh = 0;
        } else {
            /* relogio da classificacao/corrida */
            time_frac += dt_ticks;
            while (time_frac >= 368) {
                time_frac -= 368;
                time_left--;
                if (race_state == 0) qual_elapsed++;
            }
            if (time_left <= 0) {
                time_left = 0;
                result_kind = race_state;   /* 0 ou 1 */
                game_over = 1;
                break;
            }

            /* velocidade conforme a marcha: baixa acelera forte
             * ate ~155, alta chega a ~285 mas pede embalo */
            if (input & MOVE_UP) {
                int accel;
                if (gear == 0)
                    accel = (155 * 16 - speed16) / 70 + 6;
                else {
                    accel = (285 * 16 - speed16) / 160 + 3;
                    if (speed_kmh < 90) accel /= 2;
                }
                if (accel < 0) accel = 0;
                speed16 += accel * dt;
            } else {
                speed16 -= (speed16 / 300 + 1) * dt;  /* freio motor */
            }
            if (gear == 0 && speed_kmh > 155)
                speed16 -= 26 * dt;        /* reduziu em alta */
            if (input & MOVE_DOWN)
                speed16 -= 42 * dt;        /* freio */
            speed16 -= (speed16 / 700) * dt;           /* arrasto */
            if (speed16 < 0) speed16 = 0;
            if (speed16 > 285 * 16) speed16 = 285 * 16;
            speed_kmh = speed16 >> 4;

            /* direcao: mais rapida com a velocidade; no oleo a
             * resposta cai e o carro desliza para o lado */
            if (steer != 0 && speed_kmh > 5) {
                int step = 90 + speed_kmh * 3 / 4;
                if (skid > 0) step /= 2;
                player_x16 += steer * step * dt / 16;
            }
            if (skid > 0) {
                player_x16 += skid_dir * 22 * dt;
                skid -= dt;
            }
            /* a curva empurra o carro para fora */
            player_x16 -= (curve16 * speed_kmh / 100) * dt / 6;
            if (player_x16 < 14 * 16) player_x16 = 14 * 16;
            if (player_x16 > 114 * 16) player_x16 = 114 * 16;
            player_x = player_x16 >> 4;

            /* curva do trecho atual do circuito */
            curve_target16 = track_curve[(lap_pos / 2000) % 12];
            if (curve16 < curve_target16) {
                curve16 += dt * 2;
                if (curve16 > curve_target16) curve16 = curve_target16;
            } else if (curve16 > curve_target16) {
                curve16 -= dt * 2;
                if (curve16 < curve_target16) curve16 = curve_target16;
            }

            /* avanco na volta, faixas da pista e paisagem */
            lap_pos += speed_kmh * dt_ticks / 96;
            band_acc += speed_kmh * dt_ticks;
            while (band_acc >= 8192) {
                band_acc -= 8192;
                band_phase ^= 1;
                if (!band_phase) dash_phase ^= 1;
            }
            mount_frac -= (curve16 * speed_kmh / 12) * dt / 4;
            while (mount_frac >= 1000) {
                mount_frac -= 1000;
                mount_off_px++;
            }
            while (mount_frac <= -1000) {
                mount_frac += 1000;
                mount_off_px--;
            }

            /* fim da volta */
            if (lap_pos >= LAP_LEN) {
                lap_pos -= LAP_LEN;
                if (race_state == 0) {
                    /* classificou: posicao pelo tempo da volta */
                    qual_time = qual_elapsed;
                    grid_pos = qual_time <= 36 ? 1 :
                               qual_time <= 41 ? 2 :
                               qual_time <= 47 ? 3 : 4;
                    score += (5 - grid_pos) * 200;
                    race_state = 1;
                    lap_no = 1;
                    lap_pos = 0;
                    time_left = RACE_TIME;
                    time_frac = 0;
                    for (i = 0; i < MAXOPP; i++)
                        spawn_opp(i, 110 + i * 85);
                    show_banner(grid_pos == 1 ? "POLE POSITION!" : "POSICAO DE LARGADA", 90);
                    sfx_start(3);
                    start_countdown();
                } else if (lap_no >= RACE_LAPS) {
                    score += time_left * 20;
                    result_kind = 2;
                    game_over = 1;
                    break;
                } else {
                    lap_no++;
                    time_left += LAP_BONUS_TIME;
                    score += 100;
                    show_banner("TEMPO EXTRA!", 75);
                    sfx_start(3);
                }
            }

            /* rivais (so na corrida) */
            if (race_state == 1) {
                for (i = 0; i < MAXOPP; i++) {
                    int dz16 = (speed_kmh - opp_speed[i]) * dt * 2 / 5;
                    opp_z16[i] -= dz16;
                    opp_z[i] = opp_z16[i] >> 4;
                    if (opp_z[i] < -24) {
                        if (!opp_counted[i]) {
                            passed_total++;
                            score += 50;    /* bonus de ultrapassagem */
                            sfx_start(2);
                        }
                        spawn_opp(i, 600 + (rand16() & 63));
                    } else if (opp_z[i] > 700) {
                        spawn_opp(i, 600 + (rand16() & 63));
                    } else if (!opp_counted[i] && invuln <= 0 &&
                               opp_z[i] >= -18 && opp_z[i] <= 14) {
                        int cx = center_px[PLAYER_ROW] +
                                 opp_lane[i] * halfw[PLAYER_ROW] / 64;
                        int d = player_x - cx;
                        if (d < 0) d = -d;
                        if (d < 21) {
                            if (speed16 > 60 * 16) speed16 = 60 * 16;
                            speed_kmh = speed16 >> 4;
                            invuln = 90;
                            shake = 8;
                            opp_counted[i] = 1;
                            opp_z16[i] = 70 << 4;
                            opp_z[i] = 70;
                            player_x16 += (player_x < cx) ? -6 * 16 : 6 * 16;
                            player_x = player_x16 >> 4;
                            sfx_start(1);
                        }
                    }
                }
            }

            /* placas e pocos de oleo */
            for (i = 0; i < MAXOBJ; i++) {
                obj_z16[i] -= speed_kmh * dt * 2 / 5;
                obj_z[i] = obj_z16[i] >> 4;
                if (obj_z[i] < -24) {
                    spawn_obj(i, 560 + (rand16() & 63));
                } else if (!obj_counted[i] &&
                           obj_z[i] >= -20 && obj_z[i] <= 14) {
                    int cx = center_px[PLAYER_ROW] +
                             obj_lane[i] * halfw[PLAYER_ROW] / 64;
                    int d = player_x - cx;
                    if (d < 0) d = -d;
                    if (obj_kind[i] == 0 && d < 15 && invuln <= 0) {
                        /* placa: batida derruba a velocidade */
                        if (speed16 > 45 * 16) speed16 = 45 * 16;
                        speed_kmh = speed16 >> 4;
                        invuln = 90;
                        shake = 8;
                        obj_counted[i] = 1;
                        sfx_start(1);
                    } else if (obj_kind[i] == 1 && d < 17) {
                        /* oleo: derrapa para o lado da poca */
                        skid = 55;
                        skid_dir = obj_lane[i] > 0 ? 1 : -1;
                        speed16 -= speed16 / 8;
                        speed_kmh = speed16 >> 4;
                        obj_counted[i] = 1;
                        show_banner("OLEO!", 40);
                        sfx_start(5);
                    }
                }
            }

            /* fora da pista: segura o carro e treme */
            offroad = (player_x - 9 < center_px[PLAYER_ROW] - halfw[PLAYER_ROW]) ||
                      (player_x + 9 > center_px[PLAYER_ROW] + halfw[PLAYER_ROW]);
            if (offroad && speed_kmh > 95) {
                speed16 -= 30 * dt;
                if (speed16 < 95 * 16) speed16 = 95 * 16;
                speed_kmh = speed16 >> 4;
            }
            if (offroad && speed_kmh > 40 && sfx_frames <= 0)
                sfx_start(5);
            if (invuln > 0) invuln -= dt;
            if (shake > 0) shake -= dt;
        }

        draw_scene(speed_kmh > 20 ? steer : 0);
        draw_top(0);
        draw_dash(dash_force);
        dash_force = 0;
        if (countdown_ticks > 0) {
            rect(44, 34, 40, 22, 2);
            draw_num(58, 38, countdown_ticks / 368 + 1, 1, 0,
                     (unsigned char)3, 2);
            sky_force = 1;          /* apaga ao liberar */
        } else if (banner_frames > 0) {
            if (!banner_drawn) {
                draw_banner();
                banner_drawn = 1;
            }
            banner_frames -= dt;
            if (banner_frames <= 0)
                sky_force = 1;      /* apaga o aviso redesenhando o ceu */
        }
        frames_rendered++;
        engine_sound(speed_kmh);
        sfx_tick(dt);
        frame_wait();
    }
    draw_scene(0);
    draw_top(1);
    draw_dash(1);
    game_over_screen();
}

/* Variaveis de sistema do modo de jogo (cabecalho em 0x0100 do
 * crt0 gaming). Reinicializa a pagina nos valores seguros do
 * cabecalho: servicos da ROM desligados (0xFF), ganchos MC_JOB e
 * MC_JOBM como RET, placares zerados. Chamado com interrupcoes
 * desligadas, antes de instalar a nossa IRQ. */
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
    init_geometry();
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
    hud_top_state = -1;
    __asm__("\tei\n");   /* interrupt de 368 Hz ativo, so o nosso */
    for (;;) {
        title_screen();
        play_game();
    }
    return 0;
}

/*
 * ENDURO MC-1000 - porte homebrew para o CCE MC-1000
 * --------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da corrida de resistencia em
 * primeira pessoa: pista com curvas em perspectiva, carros para
 * ultrapassar, cota de ultrapassagens por dia e o ciclo
 * dia/entardecer/noite/neve/neblina mudando visibilidade e
 * aderencia. Nenhum codigo, grafico ou som do cartucho original
 * foi copiado; desenhos e sons sao originais, feitos para o
 * hardware do MC-1000. Reaproveita o motor dos portes Freeway e
 * H.E.R.O. MC-1000 (desenho incremental, matriz direta pelo AY,
 * IRQ propria, modo de jogo inicializado).
 *
 * Modo de jogo do MC-1000 (regra do Marcelo para os jogos):
 * a fita principal e compilada com -subtype=gaming (startup=2,
 * TLOAD, origem 0x0100, entrada 0x0200) e o cabecalho de
 * variaveis de sistema em 0x0100-0x01FF do crt0. Na partida o
 * jogo reinicializa essa pagina nos valores seguros do cabecalho
 * (musica/shape desligados com 0xFF, MC_JOB/MC_JOBM = RET,
 * placares zerados) e espelha o placar (carros restantes do dia
 * e dia atual) em MC_SCOREA/MC_SCOREB. Os servicos da IRQ da ROM
 * (musica, shape, teclado) NAO sao encadeados: eles mexem no AY
 * e na tela no meio do quadro. Em vez disso a IRQ de 368 Hz e
 * propria (so conta ticks) e entrada, som e desenho sao diretos
 * no hardware.
 *
 * Hardware usado diretamente:
 *  - MC6847 em modo CG6 (128x192, 4 cores), VRAM em 0x8000,
 *    modo selecionado pela porta 0x80: 0x98 = CSS=0 (verde,
 *    amarelo, azul, vermelho) e 0x9A = CSS=1 (buff, ciano,
 *    magenta, laranja). A paleta muda com a fase do dia: dia e
 *    noite em CSS=0, entardecer, neve e neblina em CSS=1.
 *  - AY-3-8910 acessado diretamente (portas 0x20 endereco,
 *    0x40 leitura, 0x60 escrita), incluindo o registrador 7:
 *    IOA como saida (seletor de linha da matriz) e IOB como
 *    entrada (dados da matriz). Sem isso a varredura nao le nada.
 *  - Joystick 1 e teclado lidos diretamente da matriz, linha a
 *    linha. O joystick 1 esta ligado em paralelo a linha Y1
 *    (sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9): a tecla Q
 *    e eletricamente o mesmo ponto do "desce" do joystick.
 *    Resolucao (padrao Freeway/H.E.R.O.): quem comeca o jogo
 *    escolhe o modo. Comecar pelo fogo do joystick = modo
 *    joystick (bit Q = freio); comecar por M/espaco = modo
 *    teclado (Q = acelera, A = freia, sem bit fantasma).
 *  - Interrupt de 368 Hz (NE555) com rotina propria, sem encadear
 *    a rotina da ROM/BASIC.
 *  - Desenho sem piscada: a faixa da pista e reescrita no lugar,
 *    linha a linha em assembly, ja com as cores finais (nunca
 *    apaga para o fundo e redesenha); ceu/montanhas e HUD so sao
 *    redesenhados quando mudam. Os carros sao desenhados sobre a
 *    pista recem-desenhada, do mais longe para o mais perto, e o
 *    carro do jogador por ultimo.
 *
 * Controles:
 *  - Teclado (comecar por M/espaco): O/P (ou Y/1) direcao,
 *    Q acelera, A freia (I tambem acelera)
 *  - Joystick 1 (comecar pelo fogo): esquerda/direita direcao,
 *    cima ou fogo acelera, baixo freia
 *
 * Regras reproduzidas (adaptadas aos limites do MC-1000):
 *  - Ultrapasse a cota de carros antes de o ciclo do dia acabar
 *    (dia, entardecer, noite, neve, neblina). Cota do dia 1: 25
 *    carros; +10 por dia, ate 65. Sem cumprir a cota ao amanhecer
 *    seguinte, fim de jogo. (No original a cota e 200/300 e o dia
 *    e mais longo; aqui o ciclo inteiro dura cerca de 2 minutos.)
 *  - Batida derruba a velocidade; sair da pista tambem segura o
 *    carro. Curva empurra o carro para fora (forca centrifuga).
 *  - Noite e neblina encurtam a visibilidade (na noite so os
 *    farois e as lanternas dos adversarios aparecem longe); neve
 *    reduz a aderencia da direcao e do freio.
 *  - Painel com velocimetro, odometro em km, carros restantes
 *    para a cota e dia atual.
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

#define TOP_H       12          /* faixa superior: dia/fase/cota */
#define SKY_Y       12
#define ROAD_Y      78          /* horizonte */
#define ROAD_ROWS   90          /* linhas 78..167 */
#define PLAYER_ROW  84          /* linha do carro do jogador */
#define DASH_Y      168         /* painel inferior 168..191 */

/* fases do dia */
#define PHASE_DAY   0
#define PHASE_DUSK  1
#define PHASE_NIGHT 2
#define PHASE_SNOW  3
#define PHASE_FOG   4
#define NPHASES     5
#define PHASE_TICKS (26 * 368)  /* ~26 s por fase, ~130 s por dia */

#define MAXOPP      6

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
    {'Y', {5,5,2,2,2}},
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
static int sfx_kind;        /* 1 batida, 2 ultrapassagem, 3 cota/dia,
                               4 fim de jogo, 5 acostamento */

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
                 (kind == 3) ? 36 : (kind == 4) ? 60 : 6;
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
    } else if (sfx_kind == 3) {
        /* cota/dia novo: tres notas subindo */
        ay_tone(0, sfx_frames > 24 ? 191 : sfx_frames > 12 ? 143 : 95, 11);
    } else {
        /* fim de jogo: notas descendo */
        ay_tone(0, sfx_frames > 40 ? 191 : sfx_frames > 20 ? 227 : 286, 11);
    }
}

/* motor no canal B: periodo cai (som sobe) com a velocidade */
static void engine_sound(int speed_kmh)
{
    int period = 520 - speed_kmh * 2;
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

/* ---------------- paletas por fase ----------------
 * CG6 tem 4 cores por vez; CSS troca o conjunto inteiro:
 * CSS=0: 0 verde, 1 amarelo, 2 azul, 3 vermelho
 * CSS=1: 0 buff,  1 ciano,   2 magenta, 3 laranja
 * Dia/noite usam CSS=0; entardecer/neve/neblina, CSS=1. Tons
 * intermediarios vem de padrao xadrez de duas cores (dither). */
struct palette {
    unsigned char css_port;     /* 0x98 ou 0x9A */
    unsigned char sky, sun, mount, cap;
    unsigned char ground_a, ground_b;
    unsigned char road, road_b, stripe, edge_a, edge_b;
    unsigned char panel, ptext, player, player2, dark, far;
    unsigned char opp[3];
};
static const struct palette palettes[NPHASES] = {
    /* DIA: ceu azul, sol amarelo, montanhas e acostamento verdes,
       asfalto azul com faixa amarela, bordas vermelho/amarelo */
    { 0x98, 2,1,0,1,  0,0, 2,2,1,3,1,  0,1,3,1,2,0, {1,0,3} },
    /* TARDE (entardecer): ceu laranja, sol buff, montanhas e
       asfalto magenta, faixa buff, bordas laranja/buff */
    { 0x9A, 3,0,2,0,  2,3, 2,2,0,3,0,  2,0,3,0,2,3, {1,0,3} },
    /* NOITE: tudo azul escuro, lua e faixa amarelas, farol alcanca
       so a parte perto da pista */
    { 0x98, 2,1,0,1,  0,0, 2,2,1,3,1,  2,1,3,1,0,2, {1,0,3} },
    /* NEVE: ceu e acostamento buff, pista de gelo ciano/buff,
       faixa magenta, bordas laranja/magenta */
    { 0x9A, 0,3,1,0,  0,1, 1,0,2,3,2,  1,2,3,2,2,0, {2,3,0} },
    /* NEBLINA: ceu buff, pista ciano/magenta apagada, longe some
       no branco da neblina */
    { 0x9A, 0,0,1,0,  1,0, 1,2,0,3,0,  1,2,3,0,2,0, {2,3,1} }
};
static const char *phase_names[NPHASES] = {
    "DIA", "TARDE", "NOITE", "NEVE", "NEBLINA"
};
/* alcance da visibilidade (unidades de distancia) e aderencia
 * da direcao (16 = normal) por fase */
static const int phase_vis[NPHASES] = { 650, 540, 270, 400, 180 };
static const unsigned char phase_grip[NPHASES] = { 16, 16, 16, 9, 16 };

static unsigned char pat_of(unsigned char c)
{
    return (unsigned char)(c * 0x55);
}
static unsigned char dither_of(unsigned char a, unsigned char b)
{
    return (unsigned char)((a << 6) | (b << 4) | (a << 2) | b);
}
/* byte de borda: pixels a partir de off com a cor da borda, o
 * resto com o padrao do acostamento (borda esquerda); na direita,
 * pixels ate off com a cor da borda */
/* esquerda: pixels off..3 sao borda; direita: pixels 0..off */
static unsigned char edge_byte(unsigned char ground_pat,
                               unsigned char edge, int off, int right)
{
    unsigned char p = ground_pat;
    int k;
    for (k = 0; k < 4; k++) {
        int sh = 6 - k * 2;
        if (right ? k <= off : k >= off)
            p = (unsigned char)((p & ~(3 << sh)) | (edge << sh));
    }
    return p;
}

/* padroes derivados da fase atual, recalculados na troca de fase */
unsigned char cache_ground[2];
unsigned char cache_road, cache_far, cache_mid, cache_dash;
unsigned char cache_edge_l[2][4];
unsigned char cache_edge_r[2][4];

static void build_palette_cache(int phase)
{
    const struct palette *p = &palettes[phase];
    int band, off;
    cache_ground[0] = pat_of(p->ground_a);
    cache_ground[1] = dither_of(p->ground_a, p->ground_b);
    cache_road = (p->road == p->road_b) ? pat_of(p->road)
                                         : dither_of(p->road, p->road_b);
    cache_far = (phase == PHASE_FOG) ? dither_of(0, 1) : pat_of(p->far);
    cache_mid = dither_of(p->road, p->far);
    /* faixa central: 2 pixels da cor da faixa sobre o asfalto */
    cache_dash = (unsigned char)((cache_road & 0xC3) |
                                 (p->stripe << 4) | (p->stripe << 2));
    for (band = 0; band < 2; band++) {
        unsigned char edge = band ? p->edge_b : p->edge_a;
        for (off = 0; off < 4; off++) {
            cache_edge_l[band][off] =
                edge_byte(cache_ground[band], edge, off, 0);
            cache_edge_r[band][off] =
                edge_byte(cache_ground[band], edge, off, 1);
        }
    }
}

/* ---------------- estado do jogo ----------------
 * Variaveis principais sem static de proposito: o smoke test le
 * e ajusta algumas pelos enderecos do .map. */
int day_no;                 /* dia atual, a partir de 1 */
int phase;                  /* PHASE_* */
int quota;                  /* cota de ultrapassagens do dia */
int passed_day;             /* ultrapassagens neste dia */
int passed_total;           /* ultrapassagens na corrida */
int cars_left;              /* faltam para a cota (nunca negativo) */
int speed16;                /* velocidade em km/h x 16 */
int speed_kmh;
int player_x16;             /* centro do carro do jogador, px x 16 */
int player_x;
int curve16;                /* curvatura atual x 16 (-48..48) */
int frames_rendered;        /* quadros desenhados na corrida */
int km_x10;                 /* odometro em decimos de km */

static int curve_target16;
static int phase_ticks_left;
static int invuln;          /* quadros sem nova batida */
static int shake;           /* quadros de tremida apos batida */
static int banner_frames;   /* quadros do aviso central */
static const char *banner_text;
static int banner_drawn;
static int sky_redrawn;
static int band_acc;        /* distancia p/ faixas da pista */
static int band_phase, dash_phase;
static unsigned int km_frac; /* distancia p/ odometro (escala /4) */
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
    opp_lane[i] = lanes[rand16() & 3] + (rand16() % 9) - 4;
    opp_speed[i] = (unsigned char)(88 + (rand16() % 52) + day_no * 2);
    if (opp_speed[i] > 152) opp_speed[i] = 152;
    opp_color[i] = (unsigned char)(rand16() % 3);
    opp_counted[i] = 0;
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
    int far_i = y_of_z(phase_vis[phase]) - ROAD_Y;
    if (far_i < 0) far_i = 0;
    if (far_i > ROAD_ROWS) far_i = ROAD_ROWS;
    rd_center16 = (64 + curve_shift) << 4;
    rd_step16 = (curve_shift << 5) / (ROAD_ROWS - 1);
    rd_far_i = (unsigned char)(far_i / 2);
    rd_mid_until = (unsigned char)(phase >= PHASE_NIGHT
                                   ? far_i / 2 + 5 : far_i / 2);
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
    const struct palette *p = &palettes[phase];
    int mount_off = mount_off_px;
    int x, i;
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
    fill_pat = pat_of(p->sky);
    fill_rows_asm();
    if (phase == PHASE_NIGHT) {
        /* estrelas deterministicas */
        unsigned int s = 12345U;
        for (i = 0; i < 40; i++) {
            s = s * 25173U + 13849U;
            plot((int)((s >> 8) & 127), SKY_Y + 2 + (int)((s >> 3) % 34),
                 p->sun);
        }
    }
    if (phase != PHASE_FOG) {
        /* sol/lua: posicao e tamanho por fase */
        int sx = (phase == PHASE_DUSK) ? 22 : (phase == PHASE_NIGHT)
                 ? 96 : 98;
        int sy = (phase == PHASE_DUSK) ? 48 : (phase == PHASE_NIGHT)
                 ? 20 : 18;
        int r = (phase == PHASE_DUSK) ? 9 : 6;
        int dy;
        for (dy = -r; dy <= r; dy++) {
            int w = r - (dy < 0 ? -dy : dy) / 2;
            rect(sx - w, sy + dy, w * 2, 1, p->sun);
        }
        if (phase == PHASE_NIGHT)
            rect(sx + 2, sy - r, r, r * 2 + 1, p->sky);  /* crescente */
    }
    /* montanhas em colunas de 4 px, com topo claro nas altas */
    for (x = 0; x < 128; x += 4) {
        int h = mount_profile[((x >> 2) + mount_off) & 31];
        if (phase == PHASE_FOG) h = h / 2;
        col_x = (unsigned char)(x >> 2);
        col_y = (unsigned char)(ROAD_Y - h);
        col_h = (unsigned char)h;
        col_pat = pat_of(p->mount);
        fill_col_asm();
        if (h >= 24) {
            col_h = 3;
            col_pat = pat_of(p->cap);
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
    const struct palette *p = &palettes[phase];
    static int order[MAXOPP] = { 0, 1, 2, 3, 4, 5 };
    int i;
    /* longe para perto: uma passada de bolha por quadro basta,
     * as distancias mudam devagar entre quadros */
    for (i = 0; i < MAXOPP - 1; i++)
        if (opp_z[order[i + 1]] > opp_z[order[i]]) {
            int t = order[i]; order[i] = order[i + 1]; order[i + 1] = t;
        }
    for (i = 0; i < MAXOPP; i++) {
        int k = order[i];
        int z = opp_z[k];
        int y, row, cx, w, persp;
        if (z < -14) continue;
        persp = persp_of_z(z);
        y = ROAD_Y + ((89 * persp) >> 8);
        row = y - ROAD_Y;
        if (row < 0) row = 0;
        if (row >= ROAD_ROWS) row = ROAD_ROWS - 1;
        cx = center_px[row] + opp_lane[k] * halfw[row] / 64;
        if (z > phase_vis[phase]) {
            /* fora do alcance: na noite so as lanternas aparecem */
            if (phase == PHASE_NIGHT && z <= 650) {
                plot(cx - 2, y - 2, 3);
                plot(cx + 2, y - 2, 3);
            }
            continue;
        }
        w = (30 * persp) >> 8;
        if (w < 4) w = 4;
        draw_car(cx, y, w, p->opp[opp_color[k]], p->dark, p->dark,
                 (phase == PHASE_NIGHT || phase == PHASE_FOG)
                 ? (unsigned char)3 : p->stripe, 0, 0);
    }
}

static void draw_player(int steer)
{
    const struct palette *p = &palettes[phase];
    int cx = player_x;
    int base_y = 167;
    if (shake > 0)
        cx += (shake & 1) ? 2 : -2;
    /* sombra */
    rect_fast(cx - 19, base_y - 3, 38, 3, p->dark);
    draw_car(cx, base_y, 36, p->player, p->player2, p->dark,
             p->player2, steer * 2, 1);
}

/* ---------------- HUD ---------------- */
static int hud_speed_shown, hud_km_shown, hud_left_shown;
static int hud_top_phase, hud_top_day, hud_top_quota;

static void draw_top(int force)
{
    const struct palette *p = &palettes[phase];
    if (!force && phase == hud_top_phase && day_no == hud_top_day &&
        quota == hud_top_quota)
        return;
    hud_top_phase = phase;
    hud_top_day = day_no;
    hud_top_quota = quota;
    rect(0, 0, 128, TOP_H, p->panel);
    draw_text(3, 3, "DIA", p->ptext, 1);
    draw_num(17, 3, day_no, 2, 0, p->ptext, 1);
    draw_text_c(3, phase_names[phase], p->ptext, 1);
    draw_text(92, 3, "COTA", p->ptext, 1);
    draw_num(110, 3, quota, 2, 0, p->ptext, 1);
    /* espelha no modo de jogo: SCOREA = faltam, SCOREB = dia */
    *(volatile unsigned char *)0x0123 = (unsigned char)cars_left;
    *(volatile unsigned char *)0x0124 = (unsigned char)day_no;
}

static void draw_dash(int force)
{
    const struct palette *p = &palettes[phase];
    if (force) {
        rect(0, DASH_Y, 128, 192 - DASH_Y, p->panel);
        draw_text(3, DASH_Y + 2, "VEL", p->ptext, 1);
        draw_text(44, DASH_Y + 2, "KM", p->ptext, 1);
        draw_text(88, DASH_Y + 2, "FALTAM", p->ptext, 1);
        hud_speed_shown = -1;
        hud_km_shown = -1;
        hud_left_shown = -1;
    }
    if (speed_kmh != hud_speed_shown &&
        (force || (frames_rendered % 3) == 0)) {
        int place, div;
        for (place = 0, div = 100; place < 3; place++, div /= 10) {
            int digit = (speed_kmh / div) % 10;
            int old = (hud_speed_shown < 0) ? -1
                      : (hud_speed_shown / div) % 10;
            if (digit != old) {
                rect(3 + place * 8, DASH_Y + 9, 8, 11, p->panel);
                draw_num(3 + place * 8, DASH_Y + 9, digit, 1, 0,
                         p->ptext, 2);
            }
        }
        hud_speed_shown = speed_kmh;
    }
    if (km_x10 != hud_km_shown) {
        hud_km_shown = km_x10;
        rect(40, DASH_Y + 9, 44, 11, p->panel);
        draw_num(40, DASH_Y + 9, km_x10 / 10, 3, 1, p->ptext, 2);
        draw_text(64, DASH_Y + 9, ".", p->ptext, 2);
        draw_num(72, DASH_Y + 9, km_x10 % 10, 1, 0, p->ptext, 2);
    }
    if (cars_left != hud_left_shown) {
        hud_left_shown = cars_left;
        rect(96, DASH_Y + 9, 24, 11, p->panel);
        draw_num(100, DASH_Y + 9, cars_left, 2, 0,
                 cars_left == 0 ? p->player2 : p->ptext, 2);
        *(volatile unsigned char *)0x0123 = (unsigned char)cars_left;
        *(volatile unsigned char *)0x0124 = (unsigned char)day_no;
    }
}

static void draw_banner(void)
{
    const struct palette *p = &palettes[phase];
    if (banner_frames <= 0 || !banner_text) return;
    rect(14, 30, 100, 16, p->panel);
    draw_text_c(35, banner_text, p->ptext, 1);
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
    build_palette_cache(phase);
    z80_outp(0x80, palettes[phase].css_port);
    sky_force = 1;
    dash_force = 1;
    hud_top_phase = -1;
}

static void update_cars_left(void)
{
    cars_left = quota - passed_day;
    if (cars_left < 0) cars_left = 0;
}

static void draw_scene(int steer)
{
    sky_redrawn = 0;
    draw_sky(sky_force);
    sky_force = 0;
    if (sky_redrawn) banner_drawn = 0;
    build_and_draw_road();
    draw_opponents();
    draw_player(steer);
}

static void title_screen(void)
{
    const struct palette *p;
    int input, prev = 0xFFFF;   /* exige soltar e apertar de novo */
    int blink = -1, i;
    phase = PHASE_DAY;
    day_no = 1;
    quota = 25;
    passed_day = 0;
    update_cars_left();
    curve16 = 0;
    speed_kmh = 0;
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
    apply_phase();
    p = &palettes[phase];
    draw_scene(0);
    rect(0, 0, 128, 36, p->panel);
    draw_text_c(4, "ENDURO", p->ptext, 3);
    draw_text_c(25, "MC-1000", p->player2, 1);
    rect(0, 146, 128, 46, p->panel);
    draw_text_c(150, "ULTRAPASSE A COTA DO DIA", p->ptext, 1);
    draw_text_c(159, "DIA TARDE NOITE NEVE NEBLINA", p->ptext, 1);
    draw_text_c(168, "O P DIRECAO - Q ACELERA A FREIA", p->ptext, 1);
    for (;;) {
        int b = (int)((ticks / 184U) & 1U);
        if (b != blink) {
            blink = b;
            rect(0, 178, 128, 10, p->panel);
            if (blink)
                draw_text_c(180, "M TECLADO - FOGO JOYSTICK",
                            p->player2, 1);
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
    const struct palette *p = &palettes[phase];
    int input, prev = 0xFFFF;
    rect(18, 52, 92, 88, p->panel);
    draw_text_c(60, "FIM DE JOGO", p->ptext, 1);
    draw_text_c(72, "COTA NAO CUMPRIDA", p->ptext, 1);
    draw_text(34, 86, "DIA", p->ptext, 1);
    draw_num(58, 86, day_no, 2, 0, p->ptext, 1);
    draw_text(34, 96, "CARROS", p->ptext, 1);
    draw_num(62, 96, passed_total, 3, 0, p->ptext, 1);
    draw_text(34, 106, "KM", p->ptext, 1);
    draw_num(50, 106, km_x10 / 10, 3, 1, p->ptext, 1);
    draw_text(62, 106, ".", p->ptext, 1);
    draw_num(66, 106, km_x10 % 10, 1, 0, p->ptext, 1);
    draw_text_c(124, "FOGO VOLTA", p->player2, 1);
    sound_off();
    sfx_start(4);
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
static void play_game(void)
{
    int i, input, steer, game_over;
    int curve_ticks_left;
    unsigned int last_ticks;
    static const int curve_choices[7] = { -48, -32, -16, 0, 16, 32, 48 };

    rng_state = (unsigned int)(ticks | 1U);
    day_no = 1;
    quota = 25;
    passed_day = 0;
    passed_total = 0;
    update_cars_left();
    phase = PHASE_DAY;
    phase_ticks_left = PHASE_TICKS;
    speed16 = 0;
    speed_kmh = 0;
    player_x16 = 64 << 4;
    player_x = 64;
    curve16 = 0;
    curve_target16 = 0;
    curve_ticks_left = 4 * 368;
    invuln = 0;
    shake = 0;
    band_acc = 0;
    band_phase = 0;
    dash_phase = 0;
    km_frac = 0;
    mount_frac = 0;
    mount_off_px = 0;
    km_x10 = 0;
    frames_rendered = 0;
    for (i = 0; i < MAXOPP; i++)
        spawn_opp(i, 140 + i * 95);
    apply_phase();
    show_banner("BOA CORRIDA!", 75);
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

        /* velocidade: acelera com cima/fogo, freia com baixo */
        if (input & (MOVE_UP | MOVE_FIRE)) {
            int accel = (210 * 16 - speed16) / 120 + 4;
            if (phase == PHASE_SNOW) accel = accel * 3 / 4;
            speed16 += accel * dt;
        } else {
            speed16 -= (speed16 / 300 + 1) * dt;   /* freio motor */
        }
        if (input & MOVE_DOWN) {
            int brake = (phase == PHASE_SNOW) ? 24 : 38;
            speed16 -= brake * dt;
        }
        speed16 -= (speed16 / 600) * dt;           /* arrasto */
        if (speed16 < 0) speed16 = 0;
        if (speed16 > 210 * 16) speed16 = 210 * 16;
        speed_kmh = speed16 >> 4;

        /* direcao: mais rapida com a velocidade, menos aderencia
         * na neve; a curva empurra o carro para fora */
        if (steer != 0 && speed_kmh > 5) {
            int step = (140 + speed_kmh * 2) * phase_grip[phase] / 16;
            player_x16 += steer * step * dt / 16;
        }
        player_x16 -= (curve16 * speed_kmh / 100) * dt / 4;
        if (player_x16 < 18 * 16) player_x16 = 18 * 16;
        if (player_x16 > 110 * 16) player_x16 = 110 * 16;
        player_x = player_x16 >> 4;

        /* curva da pista muda de tempos em tempos */
        curve_ticks_left -= dt_ticks;
        if (curve_ticks_left <= 0) {
            curve_ticks_left = (5 + rand16() % 5) * 368;
            curve_target16 = curve_choices[rand16() % 7];
        }
        if (curve16 < curve_target16) {
            curve16 += dt;
            if (curve16 > curve_target16) curve16 = curve_target16;
        } else if (curve16 > curve_target16) {
            curve16 -= dt;
            if (curve16 < curve_target16) curve16 = curve_target16;
        }

        /* distancia, odometro e paisagem (sem aritmetica long:
         * as rotinas de divisao 32 bits nao cabem nos 16 KB) */
        band_acc += speed_kmh * dt_ticks;
        while (band_acc >= 8192) {
            band_acc -= 8192;
            band_phase ^= 1;
            if (!band_phase) dash_phase ^= 1;
        }
        km_frac += (unsigned int)(speed_kmh * dt_ticks / 4);
        while (km_frac >= 33120U) {
            km_frac -= 33120U;
            km_x10++;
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

        /* adversarios */
        for (i = 0; i < MAXOPP; i++) {
            int dz16 = (speed_kmh - opp_speed[i]) * dt * 2 / 5;
            opp_z16[i] -= dz16;
            opp_z[i] = opp_z16[i] >> 4;
            if (opp_z[i] < -12) {
                if (!opp_counted[i]) {
                    passed_day++;
                    passed_total++;
                    update_cars_left();
                    if (passed_day == quota) {
                        show_banner("COTA CUMPRIDA!", 90);
                        sfx_start(3);
                    } else {
                        sfx_start(2);
                    }
                }
                spawn_opp(i, 600 + rand16() % 60);
            } else if (opp_z[i] > 700) {
                /* fugiu na frente: entra outro carro longe */
                spawn_opp(i, 600 + rand16() % 60);
            } else if (!opp_counted[i] && invuln <= 0 &&
                       opp_z[i] >= -4 && opp_z[i] <= 14) {
                int cx = center_px[PLAYER_ROW] + opp_lane[i] * halfw[PLAYER_ROW] / 64;
                int d = player_x - cx;
                if (d < 0) d = -d;
                if (d < 21) {
                    /* batida: velocidade cai, carro balanca */
                    if (speed16 > 35 * 16) speed16 = 35 * 16;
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

        /* fora da pista: segura o carro e treme */
        offroad = (player_x - 9 < center_px[PLAYER_ROW] - halfw[PLAYER_ROW]) ||
                  (player_x + 9 > center_px[PLAYER_ROW] + halfw[PLAYER_ROW]);
        if (offroad && speed_kmh > 85) {
            speed16 -= 30 * dt;
            if (speed16 < 85 * 16) speed16 = 85 * 16;
            speed_kmh = speed16 >> 4;
        }
        if (offroad && speed_kmh > 40 && sfx_frames <= 0)
            sfx_start(5);
        if (invuln > 0) invuln -= dt;
        if (shake > 0) shake -= dt;

        /* ciclo do dia */
        phase_ticks_left -= dt_ticks;
        if (phase_ticks_left <= 0) {
            phase_ticks_left = PHASE_TICKS;
            phase++;
            if (phase >= NPHASES) {
                if (passed_day >= quota) {
                    day_no++;
                    quota += 10;
                    if (quota > 65) quota = 65;
                    passed_day = 0;
                    update_cars_left();
                    phase = PHASE_DAY;
                    apply_phase();
                    show_banner("NOVO DIA!", 90);
                    sfx_start(3);
                } else {
                    game_over = 1;
                    break;
                }
            } else {
                apply_phase();
                show_banner(phase_names[phase], 60);
            }
        }

        draw_scene(speed_kmh > 20 ? steer : 0);
        draw_top(0);
        draw_dash(dash_force);
        dash_force = 0;
        if (banner_frames > 0) {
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
    hud_top_phase = -1;
    __asm__("\tei\n");   /* interrupt de 368 Hz ativo, so o nosso */
    for (;;) {
        title_screen();
        play_game();
    }
    return 0;
}

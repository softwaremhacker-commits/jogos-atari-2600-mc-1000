/*
 * DRAGSTER MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica da arrancada de quarto de milha
 * contra o computador: arvore de largada com ambares e verde,
 * queimar a largada desclassifica, embreagem e acelerador na
 * saida, tacometro e troca das 4 marchas no ponto certo sem
 * fundir o motor na zona vermelha, tempo final com centesimos,
 * melhor tempo da sessao e revanche com a IA mais rapida.
 * Nenhum codigo, grafico ou som do cartucho original foi copiado;
 * desenhos e sons sao originais. Reaproveita a infraestrutura do
 * conjunto MC 1000 Software (motor do Pole Position MC-1000):
 * desenho incremental, matriz direta pelo AY-3-8910, IRQ propria
 * e modo de jogo inicializado.
 *
 * Video CG6 (128x192, 4 cores, CSS=0: verde, amarelo, azul,
 * vermelho): a cor e a informacao central deste jogo - os
 * ambares, o verde e o vermelho da arvore de largada, a zona
 * vermelha do tacometro e os dois carros de cores distintas.
 * Em RG6/HGR (256x192, 2 cores) o tacometro ganharia resolucao,
 * mas a arvore perderia justamente as cores que o jogador le
 * para largar; por isso o CG6 foi o modo escolhido, sem duvida.
 *
 * Modo de jogo do MC-1000: fita principal com -subtype=gaming
 * (TLOAD, origem 0x0100, entrada 0x0200); a pagina de variaveis
 * em 0x0100-0x01FF e reinicializada nos valores seguros, o
 * melhor tempo e espelhado em MC_SCOREA (segundos) e o nivel em
 * MC_SCOREB, e os servicos da IRQ da ROM nao sao encadeados - a
 * IRQ de 368 Hz e propria e entrada, som e desenho sao diretos.
 *
 * Controles (quem comeca escolhe o modo, porque a tecla Q e o
 * mesmo ponto eletrico do "baixo" do joystick 1):
 *  - Teclado (comecar por M/espaco): Q acelera, A embreagem
 *    (segurar para girar o motor, soltar para largar), M/espaco
 *    troca a marcha para cima
 *  - Joystick 1 (comecar pelo fogo): cima acelera, baixo
 *    embreagem, fogo troca a marcha para cima
 *
 * Regras: segure a embreagem e gire o motor na faixa de largada;
 * solte a embreagem no verde (antes = queimou, desclassificado;
 * giro baixo = sai morto, giro alto = patina). Na pista, troque
 * as 4 marchas perto do fim da faixa amarela do tacometro;
 * ficar na zona vermelha esquenta o motor ate fundir. Vence
 * quem cruzar os 402 m primeiro (reacao + tempo de pista).
 * A revanche sobe o nivel: a IA reage mais rapido e troca as
 * marchas mais perto do ponto ideal.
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

/* cenario lateral: arquibancada, faixa da IA, faixa do jogador,
 * barra de progresso e painel com tacometro */
#define STAND_Y     12          /* arquibancada 12..43 */
#define AI_LANE_Y   48          /* asfalto da IA 48..71 */
#define AI_CAR_Y    51
#define PL_LANE_Y   82          /* asfalto do jogador 82..105 */
#define PL_CAR_Y    85
#define PROG_Y      116         /* barra de progresso 116..121 */
#define PANEL_Y     124         /* painel 124..191 */
#define CAR_W       56
#define CAR_H       19
#define PLAYER_X    20          /* camera segue o jogador */

#define TRACK_M     402         /* quarto de milha, em metros */
#define FINISH16    (TRACK_M * 16)

#define ST_TREE     0           /* alinhado, arvore acendendo */
#define ST_RACE     1
#define ST_RESULT   2

/* plot e rect em assembly, reaproveitados do Freeway/Pole
 * Position MC-1000 (convencao smallc: argumentos na pilha da
 * esquerda para a direita, ultimo argumento no topo, abaixo do
 * endereco de retorno; quem chama limpa a pilha). */
static void plot(int x, int y, unsigned char c);
static void rect(int x, int y, int w, int h, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);
/* glifo 3x5 em assembly (escala 1): entradas nos globais abaixo.
 * Desenhar texto pixel a pixel em C custava segundos na tela de
 * titulo; esta rotina reaproveita as tabelas do plot. */
static void draw_glyph1(void);
unsigned char dg_x, dg_y, dg_c;
int dg_ptr;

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
    ; registradores alternativos: b-alt=nm1 c-alt=pat1 d-alt=nm2 e-alt=pat2
    ; h-alt=nm l-alt=patm
    exx
    ld a,(span_m1)
    ld b,a
    cpl
    ld b,a              ; nm1 (b-alt temporario via a)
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
; ---------- draw_glyph1 ----------
; Desenha um glifo 3x5 (escala 1) em (_dg_x,_dg_y) com a cor
; _dg_c; _dg_ptr aponta para as 5 linhas do glifo (bits 4,2,1).
; Pressupoe o glifo inteiro dentro da tela (todos os chamadores).
_draw_glyph1:
    ld a,(_dg_c)
    ld (plot_c),a
    ld hl,(_dg_ptr)
    ld b,5
    ld a,(_dg_y)
    ld (dg_cy),a
dg_row_loop:
    ld a,(hl)
    ld (dg_row),a
    inc hl
    push hl
    push bc
    ld a,(_dg_x)
    ld (dg_cx),a
    ld a,(dg_row)
    and 4
    call nz,dg_plot
    ld a,(dg_cx)
    inc a
    ld (dg_cx),a
    ld a,(dg_row)
    and 2
    call nz,dg_plot
    ld a,(dg_cx)
    inc a
    ld (dg_cx),a
    ld a,(dg_row)
    and 1
    call nz,dg_plot
    pop bc
    pop hl
    ld a,(dg_cy)
    inc a
    ld (dg_cy),a
    djnz dg_row_loop
    ret
dg_plot:
    ld a,(dg_cx)
    and 3
    ld (plot_off),a
    ld a,(dg_cx)
    srl a
    srl a
    ld e,a
    ld a,(dg_cy)
    ld l,a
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
dg_cx: db 0
dg_cy: db 0
dg_row: db 0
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
    {',', {0,0,0,2,4}}, {'=', {0,7,0,7,0}},
    {0, {0,0,0,0,0}}
};

static const struct glyph *find_glyph(char ch)
{
    const struct glyph *g;
    if (ch >= '0' && ch <= '9') return &font[1 + ch - '0'];
    if (ch >= 'A' && ch <= 'Z') return &font[11 + ch - 'A'];
    g = font;
    while (g->ch && g->ch != ch) g++;
    return g;
}

static void draw_text(int x, int y, const char *s, unsigned char c, int scale)
{
    int r, col;
    const struct glyph *g;
    for (; *s; s++) {
        g = find_glyph(*s);
        if (scale == 1) {
            dg_x = (unsigned char)x;
            dg_y = (unsigned char)y;
            dg_c = c;
            dg_ptr = (int)g->rows;
            draw_glyph1();
        } else {
            for (r = 0; r < 5; r++)
                for (col = 0; col < 3; col++)
                    if (g->rows[r] & (4 >> col))
                        rect(x + col * scale, y + r * scale,
                             scale, scale, c);
        }
        x += 4 * scale;
    }
}

/* inteiro decimal com largura minima (zeros a esquerda se pad).
 * Buffer folgado de proposito: placar/tempo de 6 digitos nao pode
 * escrever o terminador fora do buffer. */
static void draw_num(int x, int y, int v, int digits, int pad,
                     unsigned char c, int scale)
{
    char buf[10];
    int i, n = 0;
    if (v < 0) v = 0;
    if (v == 0) buf[n++] = '0';
    while (v > 0 && n < 9) {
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

/* tempo em centesimos como S.CC (ou --.-- se ainda nao ha) */
static void draw_time_cs(int x, int y, int cs, unsigned char c, int scale)
{
    if (cs < 0) {
        draw_text(x, y, "-.--", c, scale);
        return;
    }
    draw_num(x, y, cs / 100, 1, 0, c, scale);
    draw_text(x + 4 * scale, y, ".", c, scale);
    draw_num(x + 8 * scale, y, cs % 100, 2, 1, c, scale);
}

/* ---------------- som (AY-3-8910) ---------------- */
/* Canal A: efeitos e bips da arvore. Canal B: motor, altura
 * conforme o giro (rpm) - e o tacometro sonoro da largada. */

/* reg7: tons A e B ligados, tom C e ruidos desligados,
 * IOA saida (bit6=1, seletor da matriz), IOB entrada (bit7=0) */
#define AY_MIXER_TONE  0x7C
/* ruido no canal A (bit3=0), tom A desligado (bit0=1) */
#define AY_MIXER_NOISE 0x75

static unsigned char ay_mixer = AY_MIXER_TONE;
static int sfx_frames;      /* >0 enquanto um efeito toca no canal A */
static int sfx_kind;        /* 1 ambar, 2 verde, 3 queimou,
                               4 troca, 5 troca perfeita, 6 fundiu,
                               7 vitoria, 8 derrota */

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
    sfx_frames = (kind == 1) ? 90 : (kind == 2) ? 220 :
                 (kind == 3) ? 300 : (kind == 4) ? 60 :
                 (kind == 5) ? 160 : (kind == 6) ? 500 :
                 (kind == 7) ? 700 : 500;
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
    if (sfx_kind == 3) {
        /* queimou a largada: buzina grave */
        ay_tone(0, 700, 12);
    } else if (sfx_kind == 6) {
        /* motor fundiu: ruido grave caindo */
        ay_mixer = AY_MIXER_NOISE;
        ay_write(7, ay_mixer);
        ay_write(6, (unsigned char)(8 + (500 - sfx_frames) / 16));
        ay_write(8, 13);
    } else if (sfx_kind == 1) {
        ay_tone(0, 382, 11);            /* ambar: bip curto */
    } else if (sfx_kind == 2) {
        ay_tone(0, 191, 12);            /* verde: bip agudo longo */
    } else if (sfx_kind == 4) {
        ay_tone(0, 140, 9);             /* troca de marcha */
    } else if (sfx_kind == 5) {
        ay_tone(0, sfx_frames > 80 ? 143 : 95, 10);
    } else if (sfx_kind == 7) {
        /* vitoria: notas subindo */
        ay_tone(0, sfx_frames > 520 ? 191 : sfx_frames > 340 ? 143 :
                sfx_frames > 160 ? 114 : 95, 11);
    } else {
        /* derrota: notas descendo */
        ay_tone(0, sfx_frames > 340 ? 191 : sfx_frames > 170 ? 227 : 286, 11);
    }
}

/* motor no canal B: o periodo cai quando o giro sobe */
static void engine_sound(int rpm_v, int throttle, int dead)
{
    int period;
    if (dead) {
        ay_tone(1, 0, 0);
        return;
    }
    period = 1000 - ((rpm_v >> 3) - (rpm_v >> 5));
    if (period < 120) period = 120;
    ay_tone(1, period, throttle ? 7 : 4);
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
 * para nao matar o ruido) garantindo IOA=saida e IOB=entrada sem
 * desligar os tons.
 *
 * Neste jogo: acelerador = MOVE_UP (Q/I no teclado, cima no
 * joystick), embreagem = MOVE_DOWN (A no teclado, baixo no
 * joystick) e troca de marcha = MOVE_FIRE (M/espaco ou fogo). */
static unsigned char scan_line(unsigned char latch)
{
    z80_outp(0x20, 7);
    z80_outp(0x60, ay_mixer);
    z80_outp(0x20, 14);
    z80_outp(0x60, latch);
    z80_outp(0x20, 15);
    return (unsigned char)~z80_inp(0x40);
}

/* 1 = modo joystick (bit Q da linha Y1 e o desce/embreagem do
 * joystick), 0 = modo teclado (Q acelera, A embreagem). Escolhido
 * no titulo pela forma de comecar: fogo do joystick ou M/espaco. */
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
 * espera 12 ticks por quadro (~30 fps; a cena e simples e o
 * desenho e incremental). O passo do jogo e compensado pelo
 * tempo real (dt em ticks), entao a fisica nao depende da taxa
 * de quadros. A rotina e propria e NAO encadeia a da ROM: a do
 * BASIC varre o teclado pelo mesmo AY (mexendo em reg7/reg14 no
 * meio da nossa varredura). */
volatile unsigned int ticks;
static unsigned int next_frame;
static unsigned int last_frame_tick;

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

/* dt do quadro em ticks (1..48), para compensar a fisica */
static int frame_dt(void)
{
    int dt = (int)(ticks - last_frame_tick);
    last_frame_tick = ticks;
    if (dt < 1) dt = 1;
    if (dt > 48) dt = 48;
    return dt;
}

/* ---------------- estado do jogo ----------------
 * Variaveis principais sem static de proposito: o smoke test le
 * e ajusta algumas pelos enderecos do .map. Distancias e
 * velocidades em x16 (metros e m/s); tempos em centesimos. */
int game_state;             /* ST_TREE, ST_RACE, ST_RESULT */
int tree_state;             /* 0 alinhado, 1..3 ambares, 4 verde,
                               5 vermelho (queimou) */
int gear;                   /* marcha do jogador, 1..4 */
int rpm;                    /* giro do motor do jogador */
int speed16;                /* velocidade do jogador, m/s x16 */
int dist16;                 /* distancia do jogador, m x16 */
int ai_gear;
int ai_rpm;
int ai_speed16;
int ai_dist16;
int level;                  /* nivel da IA, sobe na revanche */
int reaction_cs;            /* reacao do jogador (-1 = nao largou) */
int et_cs;                  /* tempo de pista do jogador */
int ai_reaction_cs;
int ai_et_cs;
int best_cs;                /* melhor tempo de pista da sessao */
int heat;                   /* 0..1000: zona vermelha esquenta */
int launched;               /* jogador ja soltou a embreagem */
int foul;                   /* queimou a largada */
int blown;                  /* motor fundiu */
int result_kind;            /* 0 venceu, 1 perdeu, 2 queimou,
                               3 motor fundiu */
int frames_rendered;

static unsigned int race_tick0;     /* ticks no alinhamento */
static unsigned int green_tick;     /* ticks do verde */
static unsigned int launch_tick;    /* ticks da largada */
static unsigned int cross_tick;     /* ticks da chegada */
static unsigned int ai_launch_tick;
static unsigned int ai_cross_tick;
static int ai_launched;
static int green_done;
static int ai_crossed;
static int crossed;
static int bog_ticks;       /* saida morta / troca cedo demais */
static int spin_ticks;      /* patinando na largada */
static int boost_ticks;     /* largada/troca perfeita */
static int ai_shift_target; /* rpm alvo da proxima troca da IA */
static unsigned int rng_state;
static int prev_input;
static int back_to_title;
static const char *msg_text;
static int msg_ticks;
static int msg_drawn;

static int rand16(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (int)((rng_state >> 8) & 0x7FFF);
}

/* ticks (368 Hz) para centesimos, so com int: os tempos da
 * corrida cabem folgados e a biblioteca de 32 bits fica fora */
static int cs_of(int elapsed_ticks)
{
    if (elapsed_ticks < 0) return -cs_of(-elapsed_ticks);
    return elapsed_ticks / 368 * 100 + elapsed_ticks % 368 * 25 / 92;
}

static void show_msg(const char *text, int ticks_v)
{
    msg_text = text;
    msg_ticks = ticks_v;
    msg_drawn = 0;
}

/* aceleracao por marcha (m/s2 x16) e giro por velocidade:
 * rpm = 2400 + (speed16/4) * k[gear] / 4, com teto de giro
 * (8500) nas velocidades de 28/48/72/100 m/s por marcha */
static const int gear_accel[4] = { 576, 416, 288, 192 };
static const int gear_rpm_k[4] = { 218, 127, 85, 61 };
static const int gear_top16[4] = { 480, 800, 1200, 1632 };

static int rpm_of(int spd16, int gr)
{
    int r = 2400 + (spd16 / 4) * gear_rpm_k[gr - 1] / 4;
    if (r > 9000) r = 9000;
    return r;
}

/* rendimento do motor conforme o giro, em % */
static int rpm_factor(int r)
{
    if (r < 3500) return 55;
    if (r < 5500) return 80;
    if (r <= 8200) return 100;
    return 25;              /* limitador na zona vermelha */
}

/* percentual sem divisao (categorias usadas no jogo) */
static int apply_pct(int dv, int pct)
{
    if (pct == 100) return dv;
    if (pct == 25) return dv >> 2;
    if (pct == 50) return dv >> 1;
    if (pct == 45) return (dv >> 1) - (dv >> 4);
    if (pct == 55) return (dv >> 1) + (dv >> 4);
    if (pct == 80) return dv - (dv >> 2) + (dv >> 4);
    if (pct == 112) return dv + (dv >> 3);
    return dv + ((dv * (pct - 100)) >> 7);   /* potencia da IA */
}

/* um passo de fisica de um carro; devolve a nova velocidade.
 * extra = % combinada (potencia da IA, bog/patinada/boost do
 * jogador; 100 = normal). Aritmetica dimensionada para nao
 * estourar int16 com dt de ate 48 ticks, e sem divisoes: o
 * quadro precisa ser leve para o tacometro responder. */
static int car_step(int spd16, int gr, int throttle, int clutch,
                    int extra, int dt)
{
    int dv, v, u;
    if (throttle) {
        if (clutch) {
            dv = 0;         /* embreagem apertada: nao traciona */
        } else {
            dv = (gear_accel[gr - 1] >> 3) * dt;
            dv = (dv >> 5) - (dv >> 7) - (dv >> 9);
            dv = apply_pct(dv, rpm_factor(rpm_of(spd16, gr)));
            dv = apply_pct(dv, extra);
        }
    } else {
        dv = -(dt >> 2);        /* freio motor */
    }
    v = spd16 / 16;             /* arrasto aerodinamico */
    u = ((v * v) >> 4) * dt;
    dv -= (u >> 12) + (u >> 14);
    spd16 += dv;
    if (spd16 < 0) spd16 = 0;
    if (throttle) {
        if (!clutch) {
            if (spd16 > gear_top16[gr - 1])
                spd16 = gear_top16[gr - 1];   /* limitador */
        }
    }
    return spd16;
}

static int ai_power(void)
{
    int p = 92 + level * 3;
    if (p > 112) p = 112;
    return p;
}

static int ai_reaction_ticks(void)
{
    int t = 122 - level * 12;
    if (t < 32) t = 32;
    return t;
}

static void ai_new_shift_target(void)
{
    int base = 7100 + level * 70;
    int err;
    if (base > 7950) base = 7950;
    err = 320 - level * 30;
    if (err < 60) err = 60;
    ai_shift_target = base + (rand16() % (2 * err)) - err;
}

/* ---------------- desenho incremental ----------------
 * Cores CG6 CSS=0: 0 verde, 1 amarelo, 2 azul, 3 vermelho.
 * A cena estatica e desenhada uma vez por corrida; por quadro
 * so mudam os carros (quando andam ou a chama muda), as faixas
 * da pista (rolagem), a arvore (quando acende), o tacometro e
 * os numeros do painel. */
static int tree_drawn;
static int ai_car_x_drawn;
static int ai_flame_drawn;
static int pl_flame_drawn;
static int dash_off_drawn;
static int finish_x_drawn;
static int tach_w_drawn;
static int tach_c_drawn;
static int heat_w_drawn;
static int gear_drawn;
static int speed_drawn;
static int prog_pl_drawn;
static int prog_ai_drawn;
static int gap_drawn;
static int hud_cs_drawn;

/* padroes de byte da faixa tracejada (amarelo sobre azul) para
 * cada rolagem par de 0..14 px; escrever bytes direto e bem
 * mais leve que 16 retangulos por quadro */
static const unsigned char dash_pat[8][4] = {
    {0x55,0x55,0xAA,0xAA}, {0x55,0x5A,0xAA,0xA5},
    {0x55,0xAA,0xAA,0x55}, {0x5A,0xAA,0xA5,0x55},
    {0xAA,0xAA,0x55,0x55}, {0xAA,0xA5,0x55,0x5A},
    {0xAA,0x55,0x55,0xAA}, {0xA5,0x55,0x5A,0xAA}
};

static void draw_dashes(int y, int off)
{
    unsigned char *row = VRAM + y * ROWBYTES + 4;
    const unsigned char *pat = dash_pat[(off >> 1) & 7];
    int i;
    for (i = 0; i < 28; i++) {
        row[i] = pat[i & 3];
        row[i + ROWBYTES] = pat[i & 3];
    }
}

/* segmento da faixa tracejada sob um carro apagado: redesenha
 * so os trechos acesos (segmentos de 8 px a cada 16) */
static void redraw_dash_seg(int x, int w, int y, int off)
{
    int px = x;
    int end = x + w;
    if (px < 16) px = 16;
    if (end > 128) end = 128;
    while (px < end) {
        int phase = (px - 16 + off) & 15;
        if (phase < 8) {
            int seg = 8 - phase;
            if (px + seg > end) seg = end - px;
            rect(px, y, seg, 2, 1);
            px += seg;
        } else {
            px += 16 - phase;
        }
    }
}

static void draw_tree(void)
{
    int i;
    /* poste e caixa da arvore, fixa a esquerda do cenario */
    rect(2, 14, 12, 74, 2);
    rect(2, 14, 12, 2, 1);
    rect(2, 86, 12, 2, 1);
    rect(2, 14, 2, 74, 1);
    rect(12, 14, 2, 74, 1);
    rect(7, 88, 2, 20, 2);
    rect(5, 18, 6, 4, 1);               /* luz de alinhamento */
    for (i = 0; i < 3; i++)             /* tres ambares */
        rect(4, 26 + i * 12, 8, 8,
             (tree_state >= 1 + i && tree_state <= 3) ? 1 : 2);
    rect(4, 62, 8, 8, tree_state == 4 ? 0 : 2);   /* verde */
    rect(4, 74, 8, 8, tree_state == 5 ? 3 : 2);   /* vermelho */
    tree_drawn = tree_state;
}

/* dragster de perfil, bico para a direita, caixa 56x19.
 * Tabela de retangulos: dx, dy, w, h, cor (0 carroceria,
 * 1 detalhe, 2 verde/pneu, 3 azul/visor). */
static const unsigned char car_parts[][5] = {
    {0,0,12,3,0}, {4,3,3,7,1},          /* aerofolio e suporte */
    {3,9,10,10,2}, {6,12,4,4,1},        /* roda traseira */
    {10,11,26,4,0}, {34,13,16,3,0},     /* carroceria e bico */
    {48,14,5,2,1},
    {16,7,10,5,0}, {20,3,6,5,1},        /* cockpit e capacete */
    {23,5,3,2,3},
    {13,5,2,6,1}, {16,5,2,6,1},         /* escapamentos */
    {45,13,7,7,2}, {47,15,3,3,1},       /* roda dianteira */
    {12,13,22,1,1},                     /* faixa lateral */
    {255,0,0,0,0}
};

static void draw_car(int x, int y, unsigned char body,
                     unsigned char accent, int flame, int smoke)
{
    const unsigned char *pp = car_parts[0];
    unsigned char cols[4];
    cols[0] = body; cols[1] = accent; cols[2] = 0; cols[3] = 2;
    if (smoke) {
        rect(x - 2, y + 10, 7, 7, 1);
        rect(x + 1, y + 6, 6, 6, 1);
    }
    while (*pp != 255) {
        rect(x + pp[0], y + pp[1], pp[2], pp[3], cols[pp[4]]);
        pp += 5;
    }
    if (flame) {
        rect(x + 12, y + 1, 3, 4, 1);
        rect(x + 16, y, 3, 5, 3);
    }
}

static void erase_car(int x, int y, int lane_y)
{
    rect(x - 3, y - 1, CAR_W + 4, CAR_H + 1, 2);
    redraw_dash_seg(x - 3, CAR_W + 4, lane_y + 22, dash_off_drawn);
}

/* retangulos do cenario: x, y, w, h, cor (w=128 vira 0) */
static const unsigned char scene_rects[][5] = {
    {0,0,0,192,2},                       /* fundo azul */
    {16,16,112,3,1}, {16,22,112,3,3},   /* arquibancada */
    {16,28,112,3,0}, {16,34,112,3,1},
    {16,42,112,2,1},                     /* muro */
    {0,44,0,4,0},                        /* grama */
    {16,AI_LANE_Y,112,24,2},             /* asfalto da IA */
    {0,72,0,10,0},                       /* grama entre faixas */
    {16,PL_LANE_Y,112,24,2},             /* asfalto do jogador */
    {0,106,0,8,0},                       /* grama inferior */
    {16,AI_LANE_Y,112,2,1},              /* bordas amarelas */
    {16,PL_LANE_Y,112,2,1},
    {0,114,0,10,2},                      /* barra de progresso */
    {16,118,104,2,1},
    {0,PANEL_Y,0,68,2},                  /* painel */
    {18,126,106,10,1},                   /* moldura do tacometro */
    {19,127,104,8,2},
    {79,136,2,3,0},                      /* marca de largada */
    {113,136,2,3,3},                     /* marca da zona vermelha */
    {26,166,52,7,1},                     /* moldura do calor */
    {27,167,50,5,2},
    {255,0,0,0,0}
};

static void draw_static_scene(void)
{
    const unsigned char *pp = scene_rects[0];
    while (*pp != 255) {
        rect(pp[0], pp[1], pp[2] ? pp[2] : 128, pp[3], pp[4]);
        pp += 5;
    }
    draw_dashes(AI_LANE_Y + 22, 0);
    draw_dashes(PL_LANE_Y + 22, 0);
    dash_off_drawn = 0;
    draw_text(0, 116, "0", 1, 1);
    draw_text(112, 116, "402", 1, 1);
    draw_text(2, 127, "RPM", 1, 1);
    draw_text(2, 142, "MARCHA", 1, 1);
    draw_text(34, 142, "KM/H", 1, 1);
    draw_text(2, 166, "MOTOR", 1, 1);
    draw_text(84, 166, "IA", 1, 1);
    draw_text(2, 3, "NV", 1, 1);
    draw_num(10, 3, level, 1, 0, 1, 1);
    draw_text(22, 3, "TEMPO", 1, 1);
    draw_text(66, 3, "MELHOR", 1, 1);
    draw_time_cs(94, 3, best_cs, 1, 1);
    tree_drawn = -1;
    ai_car_x_drawn = -999;
    ai_flame_drawn = -1;
    pl_flame_drawn = -1;
    finish_x_drawn = -999;
    tach_w_drawn = -1;
    tach_c_drawn = -1;
    heat_w_drawn = -1;
    gear_drawn = -1;
    speed_drawn = -1;
    prog_pl_drawn = -1;
    prog_ai_drawn = -1;
    gap_drawn = -9999;
    hud_cs_drawn = -9999;
    msg_drawn = 0;
}

static void draw_hud(void)
{
    int cs;
    if (launched && !crossed)
        cs = cs_of((int)(ticks - launch_tick));
    else if (crossed)
        cs = et_cs;
    else
        cs = 0;
    if (cs != hud_cs_drawn && ((frames_rendered % 3) == 0 || crossed)) {
        rect(44, 3, 20, 5, 2);
        draw_time_cs(44, 3, cs, (unsigned char)(foul ? 3 : 1), 1);
        hud_cs_drawn = cs;
    }
}

static void draw_panel(int throttle)
{
    int w, kmh, gap_m;
    unsigned char c;
    /* tacometro: largura conforme o giro, cor conforme a zona */
    w = (rpm >> 6) - (rpm >> 8);
    if (w > 104) w = 104;
    c = rpm > 8200 ? 3 : (rpm >= 7000 ? 1 : 0);
    if (w != tach_w_drawn || c != tach_c_drawn) {
        if (tach_w_drawn < 0 || c != tach_c_drawn) {
            if (w > 0) rect(19, 127, w, 8, c);
            if (w < 104) rect(19 + w, 127, 104 - w, 8, 2);
        } else if (w > tach_w_drawn) {
            rect(19 + tach_w_drawn, 127, w - tach_w_drawn, 8, c);
        } else {
            rect(19 + w, 127, tach_w_drawn - w, 8, 2);
        }
        tach_w_drawn = w;
        tach_c_drawn = c;
    }
    if (gear != gear_drawn) {
        rect(4, 150, 14, 16, 2);
        draw_num(4, 150, gear, 1, 0, 1, 3);
        gear_drawn = gear;
    }
    if ((frames_rendered % 3) != 0 && speed_drawn >= 0) {
        /* numeros atualizam a cada 3 quadros */
    } else {
    kmh = (speed16 >> 2) - (speed16 >> 5);
    if (kmh != speed_drawn) {
        rect(34, 150, 30, 12, 2);
        draw_num(34, 150, kmh, 3, 0, 1, 2);
        speed_drawn = kmh;
    }
    /* temperatura do motor */
    w = (heat >> 4) - (heat >> 6);
    if (w != heat_w_drawn) {
        if (heat_w_drawn < 0) {
            if (w > 0) rect(27, 167, w, 5, heat > 650 ? 3 : 1);
            if (w < 50) rect(27 + w, 167, 50 - w, 5, 2);
        } else if (w > heat_w_drawn) {
            rect(27 + heat_w_drawn, 167, w - heat_w_drawn, 5,
                 heat > 650 ? 3 : 1);
        } else {
            rect(27 + w, 167, heat_w_drawn - w, 5, 2);
        }
        heat_w_drawn = w;
    }
    /* distancia para a IA, em metros (+ = IA na frente) */
    gap_m = (ai_dist16 - dist16) / 16;
    if (gap_m == gap_drawn) {
        /* sem mudanca: nao redesenha */
    } else {
    gap_drawn = gap_m;
    rect(92, 166, 34, 7, 2);
    if (gap_m >= 0) {
        draw_text(92, 166, "+", 1, 1);
        draw_num(96, 166, gap_m, 2, 0, 3, 1);
    } else {
        draw_text(92, 166, "-", 1, 1);
        draw_num(96, 166, -gap_m, 2, 0, 0, 1);
    }
    draw_text(108, 166, "M", 1, 1);
    }
    }
    /* mensagem central do painel */
    if (msg_ticks > 0 && !msg_drawn) {
        rect(0, 178, 128, 12, 2);
        {
            int mx = 64;
            const char *mp = msg_text;
            while (*mp++) mx -= 2;
            draw_text(mx, 181, msg_text, 1, 1);
        }
        msg_drawn = 1;
    }
    if (msg_ticks <= 0 && msg_drawn) {
        rect(0, 178, 128, 12, 2);
        msg_drawn = 0;
    }
    (void)throttle;
}

static void draw_progress(void)
{
    int px = 16 + (dist16 >> 6);
    int ax = 16 + (ai_dist16 >> 6);
    if (px > 118) px = 118;
    if (ax > 118) ax = 118;
    if (px != prog_pl_drawn) {
        if (prog_pl_drawn >= 0) {
            rect(prog_pl_drawn, 116, 3, 2, 2);
            rect(prog_pl_drawn, 118, 3, 2, 1);
            rect(prog_pl_drawn, 120, 3, 2, 2);
        }
        prog_pl_drawn = px;
    }
    if (ax != prog_ai_drawn) {
        if (prog_ai_drawn >= 0) {
            rect(prog_ai_drawn, 116, 3, 2, 2);
            rect(prog_ai_drawn, 118, 3, 2, 1);
            rect(prog_ai_drawn, 120, 3, 2, 2);
        }
        prog_ai_drawn = ax;
    }
    rect(prog_ai_drawn, 116, 3, 6, 1);  /* IA amarelo */
    rect(prog_pl_drawn, 116, 3, 6, 3);  /* jogador vermelho */
}

static void draw_scene(int throttle)
{
    int off, ai_x, flame, ai_flame, fx;
    if (tree_state != tree_drawn)
        draw_tree();
    /* rolagem das faixas conforme a distancia do jogador */
    off = ((dist16 / 8) % 16) & ~1;
    if (off != dash_off_drawn) {
        draw_dashes(AI_LANE_Y + 22, off);
        draw_dashes(PL_LANE_Y + 22, off);
        dash_off_drawn = off;
        ai_car_x_drawn = -999;      /* faixas passaram sob os carros */
        pl_flame_drawn = -1;
    }
    /* linha de chegada, quando perto */
    fx = (PLAYER_X + (FINISH16 - dist16) / 8) & ~1;
    if (fx < 16 || fx > 124) fx = -999;
    if (fx != finish_x_drawn) {
        int yy;
        if (finish_x_drawn > 0) {
            rect(finish_x_drawn, AI_LANE_Y + 2, 4, 20, 2);
            rect(finish_x_drawn, PL_LANE_Y + 2, 4, 20, 2);
            ai_car_x_drawn = -999;
            pl_flame_drawn = -1;
        }
        if (fx > 0) {
            rect(fx, AI_LANE_Y + 2, 2, 20, 1);
            rect(fx + 2, AI_LANE_Y + 2, 2, 20, 0);
            rect(fx, PL_LANE_Y + 2, 2, 20, 1);
            rect(fx + 2, PL_LANE_Y + 2, 2, 20, 0);
        }
        finish_x_drawn = fx;
    }
    /* carro da IA, posicao relativa a camera do jogador */
    ai_x = (PLAYER_X + (ai_dist16 - dist16) / 8) & ~3;
    if (ai_x < 18) ai_x = 18;
    if (ai_x > 68) ai_x = 68;
    ai_flame = 0;
    if (ai_launched) {
        if (!ai_crossed) ai_flame = 1;
    }
    if (ai_x != ai_car_x_drawn || ai_flame != ai_flame_drawn) {
        if (ai_car_x_drawn > -100)
            erase_car(ai_car_x_drawn, AI_CAR_Y, AI_LANE_Y);
        draw_car(ai_x, AI_CAR_Y, 1, 3, ai_flame, 0);
        ai_car_x_drawn = ai_x;
        ai_flame_drawn = ai_flame;
    }
    /* carro do jogador, fixo na camera */
    flame = 0;
    if (throttle) {
        if (!blown) {
            if (!foul) flame = (rpm > 3000) ? 1 : 0;
        }
    }
    if (flame != pl_flame_drawn || spin_ticks > 0) {
        erase_car(PLAYER_X, PL_CAR_Y, PL_LANE_Y);
        draw_car(PLAYER_X, PL_CAR_Y, 3, 1, flame, spin_ticks > 0);
        pl_flame_drawn = flame;
    }
    if ((frames_rendered % 3) == 0) draw_progress();
    draw_hud();
    draw_panel(throttle);
    frames_rendered++;
}

/* ---------------- corrida ---------------- */

#define MC_SCOREA  ((volatile unsigned char *)0x0123)
#define MC_SCOREB  ((volatile unsigned char *)0x0124)

static void mirror_score(void)
{
    *MC_SCOREA = (unsigned char)(best_cs > 0 ? best_cs / 100 : 0);
    *MC_SCOREB = (unsigned char)level;
}

static void reset_race(void)
{
    game_state = ST_TREE;
    tree_state = 0;
    gear = 1;
    rpm = 1200;
    speed16 = 0;
    dist16 = 0;
    ai_gear = 1;
    ai_rpm = 1200;
    ai_speed16 = 0;
    ai_dist16 = 0;
    reaction_cs = -1;
    et_cs = -1;
    ai_reaction_cs = -1;
    ai_et_cs = -1;
    heat = 0;
    launched = 0;
    foul = 0;
    blown = 0;
    crossed = 0;
    ai_launched = 0;
    ai_crossed = 0;
    green_done = 0;
    bog_ticks = 0;
    spin_ticks = 0;
    boost_ticks = 0;
    result_kind = 1;
    race_tick0 = ticks;
    green_tick = 0;
    launch_tick = 0;
    cross_tick = 0;
    ai_launch_tick = 0;
    ai_cross_tick = 0;
    msg_ticks = 0;
    msg_text = "";
    ai_new_shift_target();
    mirror_score();
    draw_static_scene();
    draw_scene(0);
    race_tick0 = ticks;     /* a arvore conta a partir daqui */
    show_msg(control_joystick_mode ?
             "BAIXO EMBREAGEM - CIMA ACELERA" :
             "A EMBREAGEM - Q ACELERA", 900);
}

static void do_launch(void)
{
    launched = 1;
    launch_tick = ticks;
    if (tree_state < 4) {
        foul = 1;
        tree_state = 5;
        reaction_cs = -cs_of((int)(race_tick0 + 920 - ticks));
        sfx_start(3);
        show_msg("QUEIMOU A LARGADA!", 1200);
        return;
    }
    reaction_cs = cs_of((int)(ticks - green_tick));
    if (rpm < 3800) {
        bog_ticks = 440;
        show_msg("SAIU MORTO!", 700);
    } else if (rpm > 7200) {
        spin_ticks = 370;
        show_msg("PATINOU!", 700);
    } else if (rpm >= 5200) {
        boost_ticks = 370;
        show_msg("LARGADA PERFEITA!", 700);
        sfx_start(5);
    } else {
        show_msg("LARGOU!", 400);
    }
}

static void do_shift(void)
{
    if (gear >= 4) {
        sfx_start(4);
        return;
    }
    if (rpm < 6000) {
        bog_ticks = 260;
        show_msg("TROCOU CEDO!", 600);
        sfx_start(4);
    } else if (rpm > 8150) {
        heat += 140;
        show_msg("TROCOU TARDE!", 600);
        sfx_start(4);
    } else if (rpm >= 7000) {
        boost_ticks = 220;
        show_msg("TROCA PERFEITA!", 600);
        sfx_start(5);
    } else {
        show_msg("TROCOU", 300);
        sfx_start(4);
    }
    gear++;
    gear_drawn = -1;
}

static void finish_race(void)
{
    game_state = ST_RESULT;
    if (foul)
        result_kind = 2;
    else if (blown)
        result_kind = 3;
    else if (crossed) {
        if (!ai_crossed)
            result_kind = 0;
        else
            result_kind = cross_tick <= ai_cross_tick ? 0 : 1;
    } else
        result_kind = 1;
    if (crossed) {
        if (!foul) {
            if (best_cs < 0 || et_cs < best_cs)
                best_cs = et_cs;
        }
    }
    mirror_score();
    sfx_start(result_kind == 0 ? 7 : 8);
}

/* avanca a IA (largada, trocas, chegada) */
static void ai_step(int dt)
{
    if (!ai_launched) {
        if (green_done) {
            if (ticks - green_tick >= (unsigned int)ai_reaction_ticks()) {
                ai_launched = 1;
                ai_launch_tick = ticks;
                ai_reaction_cs = cs_of((int)(ticks - green_tick));
                ai_rpm = 6200;
            }
        }
        if (!ai_launched) {
            /* girando o motor alinhada, como o jogador */
            if (tree_state >= 1) {
                ai_rpm += 260 * dt / 37;
                if (ai_rpm > 6200) ai_rpm = 6200;
            }
            return;
        }
    }
    if (ai_crossed) {
        ai_speed16 = car_step(ai_speed16, ai_gear, 0, 0, 100, dt);
    } else {
        if (ai_gear < 4) {
            if (ai_rpm >= ai_shift_target) {
                ai_gear++;
                ai_new_shift_target();
            }
        }
        ai_speed16 = car_step(ai_speed16, ai_gear, 1, 0,
                              ai_power(), dt);
    }
    ai_rpm = rpm_of(ai_speed16, ai_gear);
    ai_dist16 += (ai_speed16 >> 2) * dt / 92;
    if (!ai_crossed) {
        if (ai_dist16 >= FINISH16) {
            ai_crossed = 1;
            ai_cross_tick = ticks;
            ai_et_cs = cs_of((int)(ticks - ai_launch_tick));
        }
    }
}

/* um quadro da corrida; devolve 1 quando entra no resultado */
static int race_frame(int input, int dt)
{
    int throttle = (input & MOVE_UP) ? 1 : 0;
    int clutch = (input & MOVE_DOWN) ? 1 : 0;
    int shift_edge = 0;
    int factor = 100;
    unsigned int elapsed = ticks - race_tick0;

    if (input & MOVE_FIRE) {
        if (!(prev_input & MOVE_FIRE)) shift_edge = 1;
    }
    if (msg_ticks > 0) msg_ticks -= dt;
    if (bog_ticks > 0) bog_ticks -= dt;
    if (spin_ticks > 0) spin_ticks -= dt;
    if (boost_ticks > 0) boost_ticks -= dt;

    /* arvore: ambares a 1.0/1.5/2.0 s, verde a 2.5 s. Se o
     * jogador queimou, o vermelho fica aceso, mas o verde
     * acontece para a IA fazer a passagem sozinha. */
    if (!foul) {
        if (tree_state == 0 && elapsed >= 368) {
            tree_state = 1;
            sfx_start(1);
        } else if (tree_state == 1 && elapsed >= 552) {
            tree_state = 2;
            sfx_start(1);
        } else if (tree_state == 2 && elapsed >= 736) {
            tree_state = 3;
            sfx_start(1);
        }
    }
    if (!green_done && elapsed >= 920) {
        green_done = 1;
        green_tick = ticks;
        game_state = ST_RACE;
        if (!foul) {
            tree_state = 4;
            sfx_start(2);
            show_msg("VERDE! SOLTE!", 500);
        }
    }

    /* largada: soltar a embreagem com o motor girando, ou
     * acelerar sem embreagem, move o carro */
    if (!launched) {
        if (clutch) {
            if (throttle) {
                rpm += 340 * dt / 37;
                if (rpm > 9000) rpm = 9000;
            } else {
                rpm -= 520 * dt / 37;
                if (rpm < 1200) rpm = 1200;
            }
        } else if (throttle) {
            if (rpm < 3000) rpm = 3000;
            do_launch();
        } else if (rpm > 2600) {
            do_launch();
        } else {
            rpm -= 520 * dt / 37;
            if (rpm < 1200) rpm = 1200;
        }
    }

    if (launched && !crossed) {
        if (shift_edge) {
            if (!foul) {
                if (!blown) do_shift();
            }
        }
        if (bog_ticks > 0) factor = 45;
        if (spin_ticks > 0) factor = 50;
        if (boost_ticks > 0) factor = 112;
        if (foul || blown) {
            speed16 = car_step(speed16, gear, 0, 0, 100, dt);
            rpm -= 400 * dt / 37;
            if (rpm < 0) rpm = 0;
        } else if (clutch) {
            /* embreagem apertada na pista: corta a tracao */
            speed16 = car_step(speed16, gear, 1, 1, 100, dt);
            if (throttle) {
                rpm += 340 * dt / 37;
                if (rpm > 9000) rpm = 9000;
            } else {
                rpm = rpm_of(speed16, gear);
            }
        } else {
            speed16 = car_step(speed16, gear, throttle, 0,
                               factor, dt);
            rpm = rpm_of(speed16, gear);
        }
        dist16 += (speed16 >> 2) * dt / 92;
        if (dist16 >= FINISH16) {
            crossed = 1;
            cross_tick = ticks;
            et_cs = cs_of((int)(ticks - launch_tick));
            show_msg("CHEGOU!", 900);
        }
        /* zona vermelha prolongada funde o motor */
        if (!blown) {
            if (!foul) {
                if (rpm > 8200) {
                    heat += dt * 2;
                    if (heat > 650 && msg_ticks <= 0)
                        show_msg("MOTOR ESQUENTANDO!", 300);
                } else if (rpm < 7800) {
                    heat -= dt * 2;
                    if (heat < 0) heat = 0;
                }
                if (heat >= 1000) {
                    blown = 1;
                    heat = 1000;
                    sfx_start(6);
                    show_msg("MOTOR FUNDIU!", 1400);
                }
            }
        }
    } else if (crossed) {
        speed16 = car_step(speed16, gear, 0, 0, 100, dt);
        dist16 += (speed16 >> 2) * dt / 92;
        rpm = rpm_of(speed16, gear);
    }

    ai_step(dt);

    engine_sound(rpm, throttle, blown || foul);
    sfx_tick(dt);
    draw_scene(throttle);

    /* fim: os dois cruzaram, ou desclassificado/fundido e a IA
     * ja cruzou (ou o carro parou), ou tempo esgotado */
    if (crossed && ai_crossed) return 1;
    if (ai_crossed && !launched) return 1;
    if (foul && ai_crossed) return 1;
    if (blown && ai_crossed) return 1;
    if (blown && speed16 < 32 && elapsed > 368U * 6U) return 1;
    if (elapsed > 368U * 20U) return 1;
    return 0;
}

static void result_screen(void)
{
    int input;
    rect(14, 36, 100, 84, 2);
    rect(14, 36, 100, 2, 1);
    rect(14, 118, 100, 2, 1);
    if (result_kind == 0)
        draw_text(17, 42, "VOCE VENCEU!", 0, 2);
    else if (result_kind == 2)
        draw_text(33, 42, "QUEIMOU!", 3, 2);
    else if (result_kind == 3)
        draw_text(17, 42, "MOTOR FUNDIU", 3, 2);
    else
        draw_text(21, 42, "A IA VENCEU", 3, 2);
    {
        static const char *labels[4] =
            { "REACAO", "SEU TEMPO", "TEMPO IA", "MELHOR" };
        int *vals[4];
        int i;
        vals[0] = &reaction_cs; vals[1] = &et_cs;
        vals[2] = &ai_et_cs;    vals[3] = &best_cs;
        for (i = 0; i < 4; i++) {
            draw_text(24, 60 + i * 10, labels[i], 1, 1);
            draw_time_cs(66, 60 + i * 10, *vals[i], 1, 1);
        }
    }
    draw_text(24, 100, "NIVEL", 1, 1);
    draw_num(50, 100, level, 1, 0, 1, 1);
    draw_text(14, 108, "FOGO/M REVANCHE  O TITULO", 1, 1);
    prev_input = 0xFFFF;
    for (;;) {
        input = read_input();
        engine_sound(1200, 0, 0);
        sfx_tick(12);
        if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE)) {
            if (level < 12) level++;
            back_to_title = 0;
            return;
        }
        if ((input & MOVE_LEFT) && !(prev_input & MOVE_LEFT)) {
            level = 1;
            back_to_title = 1;
            return;
        }
        prev_input = input;
        frame_wait();
        last_frame_tick = ticks;
    }
}

/* devolve 1 se o jogador pediu para voltar ao titulo */
static int play_race(void)
{
    int input, dt;
    reset_race();
    prev_input = 0xFFFF;
    for (;;) {
        input = read_input();
        dt = frame_dt();
        if (race_frame(input, dt)) {
            finish_race();
            draw_scene(0);
            break;
        }
        prev_input = input;
        frame_wait();
    }
    result_screen();
    return back_to_title;
}

/* ---------------- titulo ---------------- */

static void title_screen(void)
{
    int input, prev = 0xFFFF;   /* exige soltar e apertar de novo */
    int blink = -1;
    game_state = ST_TREE;
    tree_state = 3;
    gear = 1;
    rpm = 6200;
    speed16 = 0;
    dist16 = 0;
    ai_gear = 1;
    ai_rpm = 6200;
    ai_speed16 = 0;
    ai_dist16 = 0;
    launched = 0;
    foul = 0;
    blown = 0;
    crossed = 0;
    ai_launched = 0;
    ai_crossed = 0;
    heat = 0;
    spin_ticks = 0;
    msg_ticks = 0;
    draw_static_scene();
    draw_scene(1);
    rect(16, 12, 112, 30, 2);
    draw_text(24, 15, "DRAGSTER", 1, 3);
    draw_text(50, 33, "MC-1000", 3, 1);
    rect(0, PANEL_Y, 128, 68, 2);
    {
        static const struct { unsigned char x, y; const char *s; }
        lines[6] = {
            {16,127,"ARRANCADA 402M CONTRA IA"},
            {8,137,"SEGURE EMBREAGEM, GIRE MOTOR"},
            {12,147,"SOLTE NO VERDE! ANTES=FORA"},
            {8,157,"TROQUE AS MARCHAS NO AMARELO"},
            {4,167,"Q ACELERA A EMBREAGEM M MARCHA"},
            {16,177,"POR MARCELO COELHO SILVA"},
        };
        int i;
        for (i = 0; i < 6; i++)
            draw_text(lines[i].x, lines[i].y, lines[i].s, 1, 1);
    }
    for (;;) {
        int b = (int)((ticks / 184U) & 1U);
        if (b != blink) {
            blink = b;
            rect(0, 184, 128, 8, 2);
            if (blink)
                draw_text(14, 185, "M TECLADO - FOGO JOYSTICK", 3, 1);
        }
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            sound_off();
            return;
        }
        prev = input;
        frame_wait();
        last_frame_tick = ticks;
    }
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
#define MC_SCOREA2 ((volatile unsigned char *)0x0123)
#define MC_SCOREB2 ((volatile unsigned char *)0x0124)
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
    *MC_SCOREA2 = 0;
    *MC_SCOREB2 = 0;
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
    level = 1;
    best_cs = -1;
    frames_rendered = 0;
    rng_state = 22222U;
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
    last_frame_tick = 0;
    __asm__("\tei\n");   /* interrupt de 368 Hz ativo, so o nosso */
    for (;;) {
        title_screen();
        level = 1;
        while (!play_race()) {
            /* revanche: nivel ja subiu na tela de resultado */
        }
    }
    return 0;
}

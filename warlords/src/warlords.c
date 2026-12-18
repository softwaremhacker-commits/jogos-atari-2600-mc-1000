/*
 * WARLORDS MC-1000 - conversao homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica dos quatro castelos nos cantos:
 * cada rei fica protegido por uma muralha de blocos em L e o
 * escudo/pá desliza pelas duas paredes rebatendo a bola de fogo;
 * segurar o fogo captura a bola e soltar lanca com efeito.
 * Nenhum codigo, grafico ou som do cartucho original foi copiado;
 * desenhos e sons sao originais, feitos para o MC-1000.
 * Numero 13 do catalogo Top 100 do conjunto MC 1000 Software,
 * pedido de Marcelo Coelho Silva. Credito: Marcelo Coelho Silva.
 *
 * 1 jogador (castelo vermelho, canto inferior esquerdo) contra
 * 3 castelos controlados por IA. Partida de ate 5 rodadas; quem
 * vencer 3 rodadas antes encerra. Rei atingido = castelo fora
 * da rodada. A bola acelera com o tempo e a cada bloco quebrado.
 *
 * Motor reaproveitado dos portes anteriores (Freeway, H.E.R.O.,
 * Pitfall!, Missile Command), provados no MAME4droid do Marcelo:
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
 *    M/espaco fogo). Sem isso Q geraria sobe+desce e cancelaria.
 *  - Desenho incremental: arena desenhada uma vez por rodada;
 *    bola e escudos com save-under (bytes da VRAM sob o sprite
 *    guardados e restaurados), blocos apagados ao quebrar.
 *    Nada de apagar a tela toda a cada quadro.
 *  - Temporizacao compensada por dt (passos de ~1/30 s).
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, 2 bits por pixel,
 * VRAM direta em 0x8000 (32 bytes por linha, 6 KB). Porta
 * 0x80 = 0x98: bit7 A/G=1 (grafico), bit6 A/S=0, bit5 INT/EXT=0,
 * bits4-2 GM2/GM1/GM0=110 (CG6), bit1 CSS=0 (verde, amarelo,
 * azul, vermelho), bit0=0 (acesso da CPU a VRAM, como nos
 * portes testados no aparelho).
 * CG6 e o modo certo aqui (e nao o RG6/HGR de 256x192 em
 * 2 cores): Warlords e um jogo de identidade por cor - quatro
 * castelos, quatro reis, quatro escudos e um placar de quatro
 * cores precisam se distinguir de relance; em branco/preto os
 * castelos virariam quatro desenhos iguais e o jogador perderia
 * quem e quem no meio da bola. A arena e quase quadrada e os
 * blocos sao grandes, entao os 128 pixels de largura do CG6
 * bastam; a resolucao extra do RG6 nao compraria nada que
 * compensasse perder as cores. Com fundo azul (campo noturno),
 * os castelos sao verde (superior esquerdo), amarelo (superior
 * direito), vermelho (jogador, inferior esquerdo) e padrao
 * listrado verde/amarelo (inferior direito) - a quarta
 * identidade sai do padrao, ja que o fundo ocupa uma cor.
 *
 * Controles: direcoes deslizam o escudo pelas duas paredes
 * (direita/cima avancam em direcao a parede vertical;
 * esquerda/baixo voltam). Segurar fogo quando a bola encosta
 * no escudo captura; soltar lanca com efeito conforme o
 * movimento do escudo.
 */

#include <stdint.h>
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
#define COL_BG      COL_BLUE

#define SCR_W 128
#define SCR_H 192
#define PLAYER 2                /* castelo inferior esquerdo */
#define NBLOCK 10               /* 5 horizontais + 5 verticais */
#define TRACK_MAX 68            /* comprimento da trilha do escudo */
#define ROUND_SECONDS 90
#define MAX_ROUNDS 5
#define WINS_TO_TAKE 3

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* plot/rect_fast em assembly CG6, reaproveitados do Pitfall! */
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

#define iabs(v) ((v) < 0 ? -(v) : (v))
#define clampi(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))

/* azul = cor 2 = 10b por pixel -> 0xAA em todo byte da VRAM */
static void clear_screen_bg(void);
#asm
_clear_screen_bg:
    ld hl,$8000
    ld de,$8001
    ld bc,6143
    ld (hl),$AA
    ldir
    ret
#endasm

/* save-under em assembly: guarda/restaura os bytes da VRAM sob
 * um retangulo (bola e escudos, todo quadro). Estrutura:
 * bx, y, wb, h, valid (bytes) + buf[24] (max: escudo diagonal
 * 3 bytes x 8 linhas). */
struct saveunder {
    unsigned char bx, y, wb, h, valid;
    unsigned char buf[24];
};
static void save_under(struct saveunder *s, int x, int y, int w, int h);
static void restore_under(struct saveunder *s);
#asm
_save_under:
    push ix
    ld ix,0
    add ix,sp
    ld l,(ix+12)        ; s
    ld h,(ix+13)
    ld (su_s),hl
    ld a,(ix+10)        ; x
    srl a
    srl a
    ld (su_bx),a
    ld (hl),a           ; s->bx
    inc hl
    ld a,(ix+8)         ; y
    ld (hl),a           ; s->y
    ld (su_y),a
    inc hl
    ld a,(ix+10)        ; x+w-1
    add a,(ix+6)
    dec a
    srl a
    srl a
    ld b,a
    ld a,(su_bx)
    ld c,a
    ld a,b
    sub c
    inc a
    ld (hl),a           ; s->wb
    ld (su_wb),a
    inc hl
    ld a,(ix+4)         ; h
    ld (hl),a           ; s->h
    ld (su_rows),a
    inc hl
    ld (hl),1           ; s->valid
    pop ix
    ; su_src = $8000 + y*32 + bx ; su_dst = s+5
    ld a,(su_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(su_bx)
    ld e,a
    ld d,0
    add hl,de
    ld (su_src),hl
    ld hl,(su_s)
    ld de,5
    add hl,de
    ld (su_dst),hl
    ld a,32
    ld (su_sstride),a
    ld a,(su_wb)
    ld (su_dstride),a
    jp su_copy
_restore_under:
    push ix
    ld ix,0
    add ix,sp
    ld l,(ix+4)         ; s
    ld h,(ix+5)
    ld (su_s),hl
    pop ix
    ld de,4
    add hl,de
    ld a,(hl)           ; valid
    or a
    ret z
    ld (hl),0
    ld hl,(su_s)
    ld a,(hl)           ; bx
    ld (su_bx),a
    inc hl
    ld a,(hl)           ; y
    ld (su_y),a
    inc hl
    ld a,(hl)           ; wb
    ld (su_wb),a
    inc hl
    ld a,(hl)           ; h
    ld (su_rows),a
    ld a,(su_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(su_bx)
    ld e,a
    ld d,0
    add hl,de
    ld (su_dst),hl
    ld hl,(su_s)
    ld de,5
    add hl,de
    ld (su_src),hl
    ld a,(su_wb)
    ld (su_sstride),a
    ld a,32
    ld (su_dstride),a
su_copy:
    ld hl,(su_src)
    ld de,(su_dst)
    ld a,(su_rows)
    ld b,a
    ld a,(su_wb)
    ld c,a
su_row:
    push bc
    push hl
    push de
    ld b,c
su_byte:
    ld a,(hl)
    ld (de),a
    inc hl
    inc de
    djnz su_byte
    pop hl              ; dst da linha
    ld a,(su_dstride)
    ld c,a
    ld b,0
    add hl,bc
    ex de,hl            ; de = proximo dst
    pop hl              ; src da linha
    ld a,(su_sstride)
    ld c,a
    ld b,0
    add hl,bc
    pop bc
    djnz su_row
    ret
su_s: dw 0
su_src: dw 0
su_dst: dw 0
su_bx: db 0
su_y: db 0
su_wb: db 0
su_rows: db 0
su_sstride: db 0
su_dstride: db 0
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
    {'M', {5,7,7,5,5}}, {'N', {5,6,7,3,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'R', {6,5,6,5,5}},
    {'S', {3,4,2,1,6}}, {'T', {7,2,2,2,2}}, {'U', {5,5,5,5,7}},
    {'V', {5,5,5,5,2}}, {'W', {5,5,7,5,2}}, {'Y', {5,5,2,2,2}}, {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}}, {':', {0,2,0,2,0}}, {'/', {1,1,2,4,4}},
    {0, {0,0,0,0,0}}
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    int r, col, px, py;
    unsigned char mask;
    const struct glyph *g;
    for (; *s; s++) {
        g = font;
        while (g->ch && g->ch != *s) g++;
        py = y;
        for (r = 0; r < 5; r++) {
            px = x;
            mask = 4;
            for (col = 0; col < 3; col++) {
                if (g->rows[r] & mask) {
                    if (scale == 1)
                        plot(px, py, c);
                    else
                        rect_fast(px, py, scale, scale, c);
                }
                px += scale;
                mask >>= 1;
            }
            py += scale;
        }
        x += 4 * scale;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    int n = 0;
    while (s[n])
        n++;
    draw_text((SCR_W - (n * 4 * scale - scale)) / 2, y, s, c, scale);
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


/* ---------------- som (AY-3-8910), efeitos originais ----------
 * Canal A: efeitos. Ruido no canal C: bloco quebrado e rei caido.
 * Mixer 0x5C: IOA saida (bit6=1), IOB entrada (bit7=0), tons A/B
 * ligados, tom C desligado, ruido so no C. A varredura da matriz
 * reescreve este mesmo valor no reg7, entao som e entrada nao
 * brigam. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 ricochete 2 bloco 3 escudo 4 captura
                           5 lancamento 6 rei caido 7 fanfarra
                           8 saque */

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


static const unsigned char sfx_len[9] =
    { 0, 4, 10, 6, 8, 12, 40, 56, 8 };

#define sfx_start(kind) do { sfx_kind = (kind); \
    sfx_frames = sfx_len[kind]; } while (0)

static void sfx_tick(int dt)
{
    /* periodo base e passo por tipo de efeito (originais) */
    static const int base[9] =
        { 0, 420, 240, 190, 520, 640, 150, 0, 320 };
    static const signed char stepv[9] =
        { 0, 0, 40, 0, -45, -48, 16, 0, 0 };
    static const unsigned char notes[7] =
        { 255, 191, 152, 127, 152, 127, 95 };
    int done;
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    done = sfx_len[sfx_kind] - sfx_frames;
    if (sfx_kind == 7)
        ay_tone(0, notes[done / 8], 11);
    else
        ay_tone(0, base[sfx_kind] + stepv[sfx_kind] * done,
                sfx_kind == 1 ? 7 : 11);
    if (sfx_kind == 2 || sfx_kind == 6)
        ay_noise(sfx_kind == 2 ? 6 : 10, 12);
}

/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08 */
static unsigned char scan_line(unsigned char latch);
#asm
_scan_line:
    push ix
    ld ix,0
    add ix,sp
    ld a,7
    out ($20),a
    ld a,$5C            ; AY_MIXER: IOA saida, IOB entrada
    out ($60),a
    ld a,14
    out ($20),a
    ld a,(ix+4)         ; latch da linha
    out ($60),a
    ld a,15
    out ($20),a
    in a,($40)
    cpl
    ld l,a
    ld h,0
    pop ix
    ret
#endasm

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
    if (scan_line(0x7F) & 0x02) input |= MOVE_LEFT;    /* O */
    if (scan_line(0xFE) & 0x04) input |= MOVE_RIGHT;   /* P */
    input_fire_key = (scan_line(0xDF) & 0x02) ||      /* M */
                     (scan_line(0xEF) & 0x08);        /* espaco */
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
 * Castelos: 0 superior esquerdo (verde), 1 superior direito
 * (amarelo), 2 inferior esquerdo (vermelho, o jogador),
 * 3 inferior direito (listrado verde/amarelo).
 * Bola em ponto fixo de 8 bits (1/256 de pixel, unsigned p/
 * caber y ate 191); velocidades em
 * 1/256 de pixel por passo de ~1/30 s. Escudos: posicao t ao
 * longo da trilha em L (0..68), em ponto fixo de 4 bits. */

int alive_mask;                 /* bit c = rei c vivo na rodada */
int blocks_mask[4];             /* bit i = bloco i de pe */
int shield_t[4];                /* posicao do escudo (pixels) */
int points[4];
int wins[4];
int round_no;
int score;                      /* pontos do jogador (espelho) */
int hi_score;
int ball_x, ball_y;             /* centro da bola (pixels) */
unsigned int ball_fx, ball_fy;  /* centro da bola (1/256) */
int ball_vx, ball_vy;           /* velocidade (1/256 por passo) */
int ball_speed;                 /* modulo alvo da velocidade */
int ball_state;                 /* 0 livre, 1 capturada */
int captured_by;                /* castelo que segura, ou -1 */
int last_touch;                 /* ultimo escudo que tocou, ou -1 */
int blocks_destroyed;
int kings_dead;
int captures_count;
int launches_count;
int game_state;                 /* 0 titulo, 1 rodada, 2 fim */

static int shield_tf[4];        /* t em 1/16 */
static signed char shield_vel[4];       /* dt por passo (1/16), p/ efeito */
static unsigned char shield_cool[4];      /* anti-retoque apos rebater */
static signed char ai_error[4];
static unsigned char ai_want_catch[4];
static unsigned char ai_catch_cool[4];
static int hold_timer;
static int speed_timer;
static int round_timer;         /* passos restantes */
static int frame_no;
static unsigned int rng_state;

static int grx, gry, grw, grh;  /* retangulo corrente */
static unsigned char sh_cx[4], sh_cy[4], sh_or[4];
static unsigned char sh_rx[4], sh_ry[4], sh_rw[4], sh_rh[4];
static signed char drawn_t[4];  /* t do escudo ja desenhado */
static int gcx, gcy, gor;       /* centro/orientacao do escudo */
static int gnx, gny;            /* normal externa do escudo */
static struct saveunder ball_save;
static struct saveunder shield_save[4];
static int ball_drawn;
static unsigned char shield_drawn[4];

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

#define castle_left(c) (!((c) & 1))
#define castle_top(c) ((c) < 2)

/* cor principal do castelo (3 = listrado usa verde/amarelo) */
static const unsigned char castle_color_tab[4] =
    { COL_GREEN, COL_YELLOW, COL_RED, COL_GREEN };
#define castle_color(c) castle_color_tab[c]
static const unsigned char king_color_tab[4] =
    { COL_YELLOW, COL_RED, COL_YELLOW, COL_RED };
#define king_color(c) king_color_tab[c]
static const char *castle_names[4] =
    { "VERDE", "AMARELO", "VOCE", "LISTRADO" };
#define castle_name(c) castle_names[c]

/* retangulo do bloco i do castelo c, em grx/gry/grw/grh.
 * i 0..4: parede horizontal (8x6); i 5..9: parede vertical (6x8,
 * o ultimo 6x6 junto ao canto). Geometria espelhada nos cantos. */
static void block_rect(int c, int i)
{
    if (i < 5) {
        grx = castle_left(c) ? (i << 3) : 88 + (i << 3);
        gry = castle_top(c) ? 50 : 148;
        grw = 8; grh = 6;
    } else {
        int j = i - 5;
        grx = castle_left(c) ? 34 : 88;
        grw = 6;
        grh = (j == 4) ? 6 : 8;
        gry = castle_top(c) ? 12 + (j << 3) : 204 - (12 + (j << 3)) - grh;
    }
}

static void king_rect(int c)
{
    grx = castle_left(c) ? 8 : 110;
    gry = castle_top(c) ? 22 : 168;
    grw = 10; grh = 14;
}

/* centro e orientacao do escudo na trilha em L, em gcx/gcy/gor.
 * Canonico (castelo superior esquerdo): t 0..28 desliza na
 * parede horizontal, 28..36 faz a diagonal do canto, 36..68
 * sobe a parede vertical. Espelhado para os outros cantos.
 * orient: 0 horizontal, 1 diagonal, 2 vertical. */
static void shield_center(int c, int t)
{
    int x, y;
    if (t <= 28)      { x = 6 + t;         y = 58;            gor = 0; }
    else if (t <= 36) { x = 34 + (t - 28); y = 58 - (t - 28); gor = 1; }
    else              { x = 42;            y = 50 - (t - 36); gor = 2; }
    gcx = castle_left(c) ? x : 127 - x;
    gcy = castle_top(c) ? y : 203 - y;
}

static void shield_cache(int c)
{
    shield_center(c, shield_t[c]);
    sh_cx[c] = gcx; sh_cy[c] = gcy; sh_or[c] = gor;
    if (gor == 0)      { sh_rw[c] = 10; sh_rh[c] = 4; }
    else if (gor == 2) { sh_rw[c] = 4;  sh_rh[c] = 10; }
    else               { sh_rw[c] = 8;  sh_rh[c] = 8; }
    sh_rx[c] = gcx - sh_rw[c] / 2;
    sh_ry[c] = gcy - sh_rh[c] / 2;
}

/* normal externa do escudo (aponta para o centro da arena) */
static void shield_normal(int c)
{
    gcx = sh_cx[c]; gcy = sh_cy[c]; gor = sh_or[c];
    gnx = 0; gny = 0;
    if (gor != 2)
        gny = castle_top(c) ? 1 : -1;
    if (gor != 0)
        gnx = castle_left(c) ? 1 : -1;
}

/* ---------------- desenho da arena ---------------- */

/* retangulo na cor do castelo (listrado p/ o castelo 3) */
static void fill_castle(int c, int x, int y, int w, int h)
{
    if (c == 3) {
        int r;
        for (r = 0; r < h; r++)
            rect_fast(x, y + r, w, 1, (r & 1) ? COL_YELLOW : COL_GREEN);
    } else {
        rect_fast(x, y, w, h, castle_color(c));
    }
}

static void draw_block(int c, int i)
{
    int k;
    block_rect(c, i);
    if (!(blocks_mask[c] & (1 << i))) {
        rect_fast(grx, gry, grw, grh, COL_BG);
        return;
    }
    if (!(alive_mask & (1 << c))) {
        /* ruina: so pontinhos, sem solidez */
        rect_fast(grx, gry, grw, grh, COL_BG);
        for (k = 0; k < grw; k += 3)
            plot(grx + k, gry + grh - 1, castle_color(c));
        return;
    }
    fill_castle(c, grx, gry, grw, grh);
    /* junta de tijolo: filete do fundo embaixo e na direita */
    rect_fast(grx, gry + grh - 1, grw, 1, COL_BG);
    rect_fast(grx + grw - 1, gry, 1, grh, COL_BG);
    plot(grx + 2, gry + 2, COL_BG);
}

static void draw_king(int c)
{
    int x, y;
    unsigned char col = king_color(c);
    king_rect(c);
    x = grx; y = gry;
    if (!(alive_mask & (1 << c))) {
        /* monte de escombros */
        rect_fast(x, y, 10, 14, COL_BG);
        rect_fast(x + 1, y + 11, 8, 3, castle_color(c));
        plot(x + 3, y + 10, castle_color(c));
        plot(x + 6, y + 9, castle_color(c));
        return;
    }
    {
        /* coroa, cabeca e manto: dx, dy, w, h */
        static const unsigned char parts[][4] = {
            {2,0,1,1},{5,0,1,1},{8,0,1,1},{1,1,8,2},
            {2,3,6,4},{3,7,4,2},{2,9,6,2},{1,11,8,3}
        };
        int i;
        for (i = 0; i < 8; i++)
            rect_fast(x + parts[i][0], y + parts[i][1],
                      parts[i][2], parts[i][3], col);
    }
    plot(x + 3, y + 5, COL_BG);
    plot(x + 6, y + 5, COL_BG);
    plot(x + 5, y + 9, COL_BG);
    plot(x + 5, y + 12, COL_BG);
}

/* HUD: quatro placares coloridos no topo + relogio da rodada */
static void draw_hud(void)
{
    int c;
    rect_fast(0, 0, SCR_W, 11, COL_BG);
    for (c = 0; c < 4; c++) {
        int x = 2 + c * 32;
        int k;
        fill_castle(c, x, 2, 5, 4);
        draw_num(x + 7, 2, (unsigned int)points[c], 4, COL_YELLOW);
        /* rodadas vencidas: risquinhos sob o placar */
        for (k = 0; k < wins[c]; k++)
            plot(x + 7 + k * 3, 9, castle_color(c));
    }
}


static void draw_arena(void)
{
    int c, i;
    clear_screen_bg();
    for (c = 0; c < 4; c++) {
        for (i = 0; i < NBLOCK; i++)
            draw_block(c, i);
        draw_king(c);
    }
    draw_hud();
    ball_drawn = 0;
    for (c = 0; c < 4; c++) {
        shield_drawn[c] = 0;
        drawn_t[c] = -1;
    }
}

/* escudo: barra da cor do castelo com faixa central clara */
static void draw_shield(int c)
{
    if (!(alive_mask & (1 << c)) || drawn_t[c] == shield_t[c])
        return;
    grx = sh_rx[c]; gry = sh_ry[c]; grw = sh_rw[c]; grh = sh_rh[c];
    save_under(&shield_save[c], grx, gry, grw, grh);
    drawn_t[c] = shield_t[c];
    shield_drawn[c] = 1;
    /* castelo 3: base verde com faixa amarela (identidade listrada) */
    rect_fast(grx, gry, grw, grh, castle_color(c));
    if (grw > grh)
        rect_fast(grx + 2, gry + 1, grw - 4, 1, king_color(c));
    else if (grh > grw)
        rect_fast(grx + 1, gry + 2, 1, grh - 4, king_color(c));
    else
        rect_fast(grx + 2, gry + 2, 4, 4, king_color(c));
}

static void erase_shields_ball(void)
{
    int c;
    if (ball_drawn) {
        restore_under(&ball_save);
        ball_drawn = 0;
    }
    for (c = 3; c >= 0; c--) {
        if (shield_drawn[c] && drawn_t[c] != shield_t[c]) {
            restore_under(&shield_save[c]);
            shield_drawn[c] = 0;
        }
    }
}

/* bola de fogo: losango amarelo com nucleo vermelho */
static void draw_ball(void)
{
    int r;
    ball_x = ball_fx >> 8;
    ball_y = ball_fy >> 8;
    save_under(&ball_save, ball_x - 2, ball_y - 2, 5, 5);
    ball_drawn = 1;
    for (r = 0; r < 5; r++) {
        int hw = 2 - iabs(r - 2);
        rect_fast(ball_x - hw, ball_y - 2 + r, 2 * hw + 1, 1,
                  COL_YELLOW);
    }
    plot(ball_x, ball_y, COL_RED);
}

static void draw_shields_ball(void)
{
    int c;
    for (c = 0; c < 4; c++)
        draw_shield(c);
    draw_ball();
}

/* ---------------- fisica da bola ---------------- */

static void add_points(int c, int pts)
{
    if (c < 0)
        return;
    points[c] += pts;
    if (c == PLAYER) {
        score = points[PLAYER];
        mirror_score();
    }
    draw_hud();
}

/* modulo aproximado (max + min/2): basta p/ normalizar e mirar,
 * e evita raiz quadrada e estouro do int de 16 bits */
static int mag_approx(int ax, int ay)
{
    ax = iabs(ax); ay = iabs(ay);
    return ax > ay ? ax + ay / 2 : ay + ax / 2;
}


/* renormaliza a velocidade para ball_speed, sem deixar a bola
 * presa num eixo so (minimo de componente nos dois eixos) */
static void normalize_ball(void)
{
    int mag = mag_approx(ball_vx / 16, ball_vy / 16);
    if (mag < 1) {
        ball_vx = ball_speed * 3 / 4;
        ball_vy = ball_speed / 2;
        mag = mag_approx(ball_vx / 16, ball_vy / 16);
        if (mag < 1) mag = 1;
    }
    ball_vx = (ball_vx / 8) * (ball_speed / 16) / mag * 8;
    ball_vy = (ball_vy / 8) * (ball_speed / 16) / mag * 8;
    if (iabs(ball_vx) < 140)
        ball_vx = ball_vx < 0 ? -140 : 140;
    if (iabs(ball_vy) < 140)
        ball_vy = ball_vy < 0 ? -140 : 140;
}

static void serve_ball(void)
{
    ball_fx = 64 * 256;
    ball_fy = 102 * 256;
    ball_state = 0;
    captured_by = -1;
    last_touch = -1;
    ball_vx = (rnd() & 1) ? ball_speed * 3 / 4 : -ball_speed * 3 / 4;
    ball_vy = (rnd() & 1) ? ball_speed / 2 : -ball_speed / 2;
    normalize_ball();
    sfx_start(8);
}

static int alive_count(void)
{
    return (alive_mask & 1) + ((alive_mask >> 1) & 1) +
           ((alive_mask >> 2) & 1) + ((alive_mask >> 3) & 1);
}

/* rei atingido: explosao, castelo vira ruina, bola segue */
static void kill_king(int c)
{
    int kx, ky, i, dy;
    alive_mask &= ~(1 << c);
    kings_dead++;
    if (captured_by == c) {
        ball_state = 0;
        captured_by = -1;
    }
    if (last_touch >= 0 && last_touch != c)
        add_points(last_touch, 100);
    king_rect(c);
    kx = grx + 5; ky = gry + 7;
    sfx_start(6);
    for (i = 0; i < 16; i++) {
        int r = 3 + i / 2;
        for (dy = -r; dy <= r; dy++)
            rect_fast(kx - r + iabs(dy), ky + dy,
                      2 * (r - iabs(dy)) + 1, 1,
                      (i & 1) ? COL_YELLOW : COL_RED);
        sfx_tick(1);
        frame_wait();
    }
    if (c == PLAYER) {
        /* espectador: acelera para a rodada nao arrastar */
        ball_speed += 192;
        if (ball_speed > 1280) ball_speed = 1280;
        normalize_ball();
    }
    draw_arena();
    draw_hud();
}

/* posicao da bola grudada na frente do escudo que a segura */
static void captured_ball_pos(void)
{
    shield_normal(captured_by);
    ball_fx = (unsigned int)(gcx + gnx * 6) << 8;
    ball_fy = (unsigned int)(gcy + gny * 6) << 8;
    ball_x = ball_fx >> 8;
    ball_y = ball_fy >> 8;
}

static void launch_ball(int c)
{
    int nx, ny, spin;
    shield_normal(c);
    nx = gnx; ny = gny;
    if (c == PLAYER) {
        /* efeito: movimento do escudo ao soltar vira curva */
        spin = clampi(shield_vel[c] * 14, -420, 420);
        ball_vx = nx * ball_speed * 7 / 8 - ny * spin;
        ball_vy = ny * ball_speed * 7 / 8 + nx * spin;
    } else {
        /* IA mira num rei rival vivo */
        int best = (c + 1 + (rnd() & 1)) & 3, dx, dy, mag;
        while (best == c || !(alive_mask & (1 << best)))
            best = (best + 1) & 3;
        king_rect(best);
        dx = grx + 5 - ball_x;
        dy = gry + 7 - ball_y;
        mag = mag_approx(dx, dy);
        if (mag < 1) mag = 1;
        ball_vx = dx * (ball_speed / 8) / mag * 8 + nx * ball_speed / 4;
        ball_vy = dy * (ball_speed / 8) / mag * 8 + ny * ball_speed / 4;
        /* erro de mira da IA */
        ball_vx += ai_error[c] * 18;
        ball_vy += ai_error[c] * 11;
    }
    ball_state = 0;
    captured_by = -1;
    last_touch = c;
    shield_cool[c] = 12;
    launches_count++;
    normalize_ball();
    sfx_start(5);
}

/* contato bola x escudo: captura se segurando fogo, senao rebate
 * com efeito do ponto de contato e do movimento do escudo */
static void shield_contact(int c, int fire_held)
{
    int cx, cy, nx, ny, off;
    shield_normal(c);
    cx = gcx; cy = gcy; nx = gnx; ny = gny;
    last_touch = c;
    if (fire_held) {
        ball_state = 1;
        captured_by = c;
        hold_timer = 0;
        captures_count++;
        captured_ball_pos();
        sfx_start(4);
        return;
    }
    /* deslocamento tangencial do contato (-6..6) */
    off = (nx != 0 && ny == 0) ? ball_y - cy : ball_x - cx;
    off = clampi(off, -6, 6);
    if (nx) {
        ball_vx = nx * iabs(ball_vx);
        if (iabs(ball_vx) < ball_speed / 2)
            ball_vx = nx * ball_speed / 2;
        ball_vy += ny ? off * 20 : off * 64 + shield_vel[c] * 14;
    }
    if (ny) {
        ball_vy = ny * iabs(ball_vy);
        if (iabs(ball_vy) < ball_speed / 2)
            ball_vy = ny * ball_speed / 2;
        ball_vx += nx ? off * 20 : off * 64 + shield_vel[c] * 14;
    }
    /* empurra a bola para fora do escudo */
    ball_fx = (unsigned int)(cx + nx * 7 + (nx == 0 ? ball_x - cx : 0)) << 8;
    ball_fy = (unsigned int)(cy + ny * 7 + (ny == 0 ? ball_y - cy : 0)) << 8;
    shield_cool[c] = 10;
    normalize_ball();
    sfx_start(3);
}

#define ball_in_rect(pad) \
    (ball_x >= grx - (pad) && ball_x < grx + grw + (pad) && \
     ball_y >= gry - (pad) && ball_y < gry + grh + (pad))

/* um subpasso da bola livre; devolve 1 se um rei caiu */
static int ball_substep(int fire_held)
{
    int px = ball_x, py = ball_y;
    int c, i, quad_mask;
    ball_fx += ball_vx / 2;
    ball_fy += ball_vy / 2;
    ball_x = ball_fx >> 8;
    ball_y = ball_fy >> 8;

    /* bordas da arena */
    if (ball_x < 3)   { ball_x = 3;   ball_fx = 3 * 256;
                        ball_vx = iabs(ball_vx); sfx_start(1); }
    if (ball_x > 124) { ball_x = 124; ball_fx = 124 * 256;
                        ball_vx = -iabs(ball_vx); sfx_start(1); }
    if (ball_y < 14)  { ball_y = 14;  ball_fy = 14 * 256;
                        ball_vy = iabs(ball_vy); sfx_start(1); }
    if (ball_y > 188) { ball_y = 188; ball_fy = (unsigned int)188 << 8;
                        ball_vy = -iabs(ball_vy); sfx_start(1); }

    /* so os castelos do quadrante da bola podem ser atingidos */
    {
        int quad = 0;
        if (ball_x < 54) quad |= 0x05;          /* esquerda: 0 e 2 */
        if (ball_x > 73) quad |= 0x0A;          /* direita: 1 e 3 */
        if (ball_y < 70) quad &= 0x03;          /* cima: 0 e 1 */
        else if (ball_y > 133) quad &= 0x0C;    /* baixo: 2 e 3 */
        else quad = 0;                          /* centro livre */
        quad_mask = quad;
    }
    if (!quad_mask)
        return 0;

    /* escudos */
    for (c = 0; c < 4; c++) {
        if (!(quad_mask & (1 << c)) || !(alive_mask & (1 << c)) ||
            shield_cool[c] > 0)
            continue;
        grx = sh_rx[c]; gry = sh_ry[c];
        grw = sh_rw[c]; grh = sh_rh[c];
        if (ball_in_rect(2)) {
            shield_contact(c, c == PLAYER ? fire_held
                                          : ai_want_catch[c]);
            return 0;
        }
    }

    /* blocos da muralha */
    for (c = 0; c < 4; c++) {
        if (!(quad_mask & (1 << c)) || !(alive_mask & (1 << c)))
            continue;                   /* ruina nao e solida */
        for (i = 0; i < NBLOCK; i++) {
            int x, y, w, h, hitx, hity;
            if (!(blocks_mask[c] & (1 << i)))
                continue;
            block_rect(c, i);
            x = grx; y = gry; w = grw; h = grh;
            if (!ball_in_rect(2))
                continue;
            blocks_mask[c] &= ~(1 << i);
            blocks_destroyed++;
            draw_block(c, i);
            if (last_touch >= 0 && last_touch != c)
                add_points(last_touch, 10);
            /* ricochete pelo eixo de onde veio */
            hitx = (px < x - 2 || px >= x + w + 2);
            hity = (py < y - 2 || py >= y + h + 2);
            if (hitx || !hity)
                ball_vx = -ball_vx;
            if (hity || !hitx)
                ball_vy = -ball_vy;
            ball_fx = (unsigned int)px << 8;
            ball_fy = (unsigned int)py << 8;
            ball_x = px; ball_y = py;
            if (ball_speed < 1280)
                ball_speed += 16;       /* quebra acelera */
            normalize_ball();
            sfx_start(2);
            return 0;
        }
    }

    /* reis */
    for (c = 0; c < 4; c++) {
        if (!(quad_mask & (1 << c)) || !(alive_mask & (1 << c)))
            continue;
        king_rect(c);
        if (ball_in_rect(1)) {
            kill_king(c);
            return 1;
        }
    }
    return 0;
}

/* ---------------- escudos: jogador e IA ---------------- */

static void move_shield(int c, int delta_tf)
{
    int old = shield_tf[c];
    int t;
    shield_tf[c] += delta_tf;
    if (shield_tf[c] < 0) shield_tf[c] = 0;
    if (shield_tf[c] > TRACK_MAX * 16) shield_tf[c] = TRACK_MAX * 16;
    shield_vel[c] = shield_tf[c] - old;
    t = shield_tf[c] >> 4;
    if (t != shield_t[c]) {
        shield_t[c] = t;
        shield_cache(c);
    }
}

static const unsigned char ai_speed_tf[4] = { 24, 20, 0, 27 }; /* 1/16 px/passo */

static void ai_step(int c)
{
    int target, diff, sp, t;
    int bx = castle_left(c) ? ball_x : 127 - ball_x;
    int by = castle_top(c) ? ball_y : 203 - ball_y;
    if (!(alive_mask & (1 << c)))
        return;
    if (ai_catch_cool[c] > 0)
        ai_catch_cool[c]--;
    /* decide capturar quando a bola vem na direcao do castelo
     * (sem ternario com comparacao: o sccz80 gera booleano errado) */
    {
        int toward = 0;
        if (castle_left(c)) { if (ball_vx < 0) toward = 1; }
        else if (ball_vx > 0) toward = 1;
        if (castle_top(c)) { if (ball_vy < 0) toward = 1; }
        else if (ball_vy > 0) toward = 1;
        if (ball_state == 0 && ai_catch_cool[c] == 0 && toward &&
            bx < 58 && by < 100 && ((frame_no + c) & 7) == 0) {
            ai_want_catch[c] = 1;
            ai_catch_cool[c] = 240;
        }
    }
    if (ball_state == 1 && captured_by == c) {
        if (hold_timer > 22 + c * 5) {
            ai_want_catch[c] = 0;
            ai_catch_cool[c] = 180;
            launch_ball(c);
            return;
        }
    }
    /* alvo na trilha a partir da bola (canonico sup. esquerdo):
     * abaixo da parede horizontal pede o trecho horizontal;
     * a direita da vertical pede o trecho vertical; longe,
     * guarda o canto */
    t = 32;
    if (ball_state == 1 && captured_by == c)
        t = 18 + c * 9;
    else if (by > 54 && bx < 52)
        t = clampi(bx - 6, 0, 28);
    else if (bx > 40 && by < 66)
        t = 36 + clampi(50 - by, 0, 32);
    target = clampi(t + ai_error[c], 0, TRACK_MAX) * 16;
    diff = target - shield_tf[c];
    sp = ai_speed_tf[c];
    if (diff > sp) diff = sp;
    if (diff < -sp) diff = -sp;
    if (iabs(target - shield_tf[c]) < 20)
        diff = 0;                       /* zona morta: IA erra */
    move_shield(c, diff);
}

/* um passo de jogo (~1/30 s) */
static void game_step(int input)
{
    int c, s;
    frame_no++;
    for (c = 0; c < 4; c++) {
        if (shield_cool[c] > 0)
            shield_cool[c]--;
        if (frame_no >= 90)
            ai_error[c] = (int)(rnd() & 31) - 15;
    }
    if (frame_no >= 90)
        frame_no = 0;

    /* jogador: direita/cima avancam na trilha, esquerda/baixo voltam */
    if (alive_mask & (1 << PLAYER)) {
        int delta = 0;
        if (input & (MOVE_RIGHT | MOVE_UP)) delta += 44;
        if (input & (MOVE_LEFT | MOVE_DOWN)) delta -= 44;
        move_shield(PLAYER, delta);
    } else {
        shield_vel[PLAYER] = 0;
    }
    for (c = 0; c < 4; c++)
        if (c != PLAYER)
            ai_step(c);

    if (ball_state == 1) {
        hold_timer++;
        captured_ball_pos();
        if (captured_by == PLAYER) {
            if (!(input & MOVE_FIRE) || hold_timer > 90)
                launch_ball(PLAYER);
        } else if (hold_timer > 90) {
            ai_want_catch[captured_by] = 0;
            launch_ball(captured_by);
        }
        return;
    }

    /* bola acelera com o tempo */
    if (++speed_timer >= 240) {
        speed_timer = 0;
        if (ball_speed < 1280) {
            ball_speed += 48;
            normalize_ball();
        }
    }

    for (s = 0; s < 2; s++) {
        if (ball_substep((input & MOVE_FIRE) != 0))
            break;                      /* rei caiu: redesenhou */
        if (ball_state == 1)
            break;                      /* capturada no contato */
    }
    ball_x = ball_fx >> 8;
    ball_y = ball_fy >> 8;
}

/* ---------------- rodada, partida, telas ---------------- */

static void setup_round(void)
{
    int c;
    alive_mask = 0x0F;
    for (c = 0; c < 4; c++) {
        blocks_mask[c] = (1 << NBLOCK) - 1;
        shield_tf[c] = 512;
        shield_t[c] = 32;
        shield_cache(c);
        shield_vel[c] = shield_cool[c] = ai_want_catch[c] = 0;
        ai_catch_cool[c] = 90;
        ai_error[c] = (int)(rnd() & 31) - 15;
    }
    ball_speed = 640;
    speed_timer = 0;
    round_timer = ROUND_SECONDS * 30;
    serve_ball();
    draw_arena();
}


static void draw_box(int y, int h)
{
    rect_fast(14, y, 100, h, COL_BG);
    rect_fast(14, y, 100, 1, COL_YELLOW);
    rect_fast(14, y + h - 1, 100, 1, COL_YELLOW);
    rect_fast(14, y, 1, h, COL_YELLOW);
    rect_fast(113, y, 1, h, COL_YELLOW);
}

static void banner(const char *line1, const char *line2, int frames)
{
    int prev = 0xFFFF, i;
    draw_box(76, 40);
    draw_text_c(84, line1, COL_YELLOW, 1);
    if (line2)
        draw_text_c(96, line2, COL_RED, 1);
    for (i = 0; i < frames; i++) {
        int input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE) && i > 12)
            break;
        prev = input;
        sfx_tick(1);
        frame_wait();
    }
}

/* joga uma rodada; devolve o castelo vencedor */
static int play_round(void)
{
    int round_winner = PLAYER;
    int timer_next = ROUND_SECONDS * 30;
    int tick_acc = 0;
    unsigned int last_ticks = ticks;
    setup_round();
    draw_shields_ball();
    banner("RODADA", "PROTEJA O REI!", 55);
    draw_arena();
    last_ticks = ticks;

    for (;;) {
        int input, dt, step;
        unsigned int now = ticks;
        tick_acc += (int)(now - last_ticks);
        last_ticks = now;
        dt = tick_acc / 12;
        tick_acc %= 12;
        if (dt < 1) dt = 1;
        if (dt > 3) { dt = 3; tick_acc = 0; }
        input = read_input();
        erase_shields_ball();
        for (step = 0; step < dt; step++) {
            game_step(input);
            if (round_timer > 0)
                round_timer--;
            if (alive_count() <= 1 || round_timer <= 0)
                break;
        }
        step = alive_count();
        if (round_timer <= timer_next) {
            rect_fast(56, 13, 16, 6, COL_BG);
            draw_num(58, 13, (unsigned int)(timer_next / 30), 2,
                     COL_YELLOW);
            timer_next -= 30;
        }
        draw_shields_ball();
        sfx_tick(dt);
        if (step <= 1) {
            int c;
            round_winner = PLAYER;
            for (c = 0; c < 4; c++)
                if (alive_mask & (1 << c))
                    round_winner = c;
            break;
        }
        if (round_timer <= 0) {
            /* tempo esgotado: mais blocos de pe; empate, pontos */
            int c, best_blocks = -1, best_pts = -1;
            round_winner = PLAYER;
            for (c = 0; c < 4; c++) {
                int i, n = 0;
                if (!(alive_mask & (1 << c)))
                    continue;
                for (i = 0; i < NBLOCK; i++)
                    if (blocks_mask[c] & (1 << i))
                        n++;
                if (n > best_blocks ||
                    (n == best_blocks && points[c] > best_pts)) {
                    round_winner = c;
                    best_blocks = n;
                    best_pts = points[c];
                }
            }
            break;
        }
        frame_wait();
    }

    wins[round_winner]++;
    add_points(round_winner, 50);
    draw_arena();
    draw_shields_ball();
    if (round_winner == PLAYER) {
        sfx_start(7);
        banner("VOCE VENCEU", "A RODADA!", 95);
    } else {
        sfx_start(6);
        banner("RODADA DO", castle_name(round_winner), 95);
    }
    return round_winner;
}

static void draw_title(void)
{
    int c;
    alive_mask = 0x0F;
    for (c = 0; c < 4; c++) {
        blocks_mask[c] = (1 << NBLOCK) - 1;
        shield_t[c] = 32;
        shield_tf[c] = 32 * 16;
        shield_cache(c);
    }
    ball_fx = 64 * 256;
    ball_fy = 144 * 256;
    round_timer = ROUND_SECONDS * 30;
    draw_arena();
    draw_shields_ball();
    draw_text_c(64, "WARLORDS", COL_YELLOW, 3);
    draw_text_c(82, "MC-1000", COL_RED, 2);
    draw_text_c(100, "VOCE E O VERMELHO", COL_YELLOW, 1);
    draw_text_c(110, "DIRECOES MOVEM ESCUDO", COL_YELLOW, 1);
    draw_text_c(120, "SEGURE FOGO: CAPTURA", COL_YELLOW, 1);
    draw_text_c(130, "SOLTE: LANCA C/ EFEITO", COL_YELLOW, 1);
}

/* espera fogo com prompt piscando; devolve 1 se foi fogo do joystick */
static int wait_fire_prompt(int y, const char *text)
{
    int input, prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE))
            return input_fire_joy && !input_fire_key;
        prev = input;
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(8, y, 112, 7, COL_BG);
            if ((frame_no >> 4) & 1)
                draw_text_c(y, text, COL_YELLOW, 1);
        }
    }
}

static void title_screen(void)
{
    draw_title();
    control_joystick_mode =
        wait_fire_prompt(158, "M TECLADO/FOGO JOYSTICK");
    rng_state ^= (unsigned int)ticks;
    ay_init();
}

static void game_over_screen(int champion)
{
    int c;
    draw_arena();
    draw_shields_ball();
    draw_box(52, 88);
    draw_text_c(58, champion == PLAYER ? "VOCE VENCEU!" :
                "FIM DA PARTIDA", COL_YELLOW, 2);
    draw_text_c(84, castle_name(champion),
                champion == 3 ? COL_GREEN : castle_color(champion), 2);
    for (c = 0; c < 4; c++) {
        int y = 102 + c * 9;
        fill_castle(c, 30, y, 5, 4);
        draw_text(38, y, castle_name(c), COL_YELLOW, 1);
        draw_num(76, y, (unsigned int)points[c], 4, COL_YELLOW);
        draw_num(96, y, (unsigned int)wins[c], 1, COL_RED);
    }
    wait_fire_prompt(156, "FOGO VOLTA");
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
        page[i] = (i >= 0x0B && i < 0x1B) ? 0 : 0xFF;
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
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
    int c;
    hi_score = 0;
    rng_state = 0xACE1;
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
        int champion;
        game_state = 0;
        title_screen();
        for (c = 0; c < 4; c++) {
            points[c] = 0;
            wins[c] = 0;
        }
        score = blocks_destroyed = kings_dead = 0;
        captures_count = launches_count = 0;
        mirror_score();
        game_state = 1;
        for (round_no = 1; round_no <= MAX_ROUNDS; round_no++) {
            int w = play_round();
            if (wins[w] >= WINS_TO_TAKE)
                break;
        }
        if (round_no > MAX_ROUNDS)
            round_no = MAX_ROUNDS;
        /* campeao: mais rodadas; empate, mais pontos */
        champion = 0;
        for (c = 1; c < 4; c++)
            if (wins[c] * 4096 + points[c] >
                wins[champion] * 4096 + points[champion])
                champion = c;
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_state = 2;
        game_over_screen(champion);
    }
    return 0;
}

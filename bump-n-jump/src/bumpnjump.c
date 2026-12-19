/*
 * BUMP 'N' JUMP MC-1000 - conversao homebrew para o CCE MC-1000
 * -------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do carro que sobe a pista:
 * rolagem vertical, acelerar/frear, empurrar os rivais para fora
 * da pista ou contra obstaculos (pontos), pular por cima de vaos
 * de agua e ilhas com o botao (so acima de certa velocidade),
 * pista que estreita e faz curvas, fases com distancia e
 * combustivel, vidas e placar. Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos, regras numericas e
 * sons sao originais, feitos para o hardware do MC-1000.
 * Credito: Marcelo Coelho Silva.
 *
 * Conjunto MC 1000 Software (conversoes dos principais jogos do
 * Atari 2600). Motor no padrao dos portes anteriores do conjunto
 * (Pole Position/Moon Patrol MC-1000):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de variaveis
 *    0x0100-0x01FF reinicializada na partida, placar espelhado em
 *    MC_SCOREA/MC_SCOREB e IRQ da ROM NAO encadeada.
 *  - MC6847 em CG6: 128x192, 4 cores, VRAM em 0x8000, porta
 *    0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho). CG6 e nao
 *    RG6/HGR porque a leitura deste jogo e por cor: grama verde,
 *    pista de terra amarela, agua azul, bordas vermelhas, carro
 *    do jogador vermelho e rivais azuis/verdes. Em RG6 (256x192,
 *    2 cores) a pista ganharia resolucao, mas agua, grama e
 *    pista virariam o mesmo branco sobre preto e o jogador nao
 *    saberia onde pode cair sem morrer. Sem duvida de modo.
 *  - Rolagem vertical incremental: a faixa da pista na VRAM e
 *    deslocada para baixo em assembly (LDDR) conforme a
 *    distancia anda, e so as linhas novas do topo sao desenhadas
 *    (a pista e funcao deterministica da distancia). Entidades
 *    sao apagadas repintando o fundo procedural da caixa. Nada
 *    de apagar a tela inteira a cada quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura da matriz.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o modo:
 *    fogo = joystick; M/espaco = teclado (O/P direcao, Q acelera,
 *    A freia, M/espaco pula). Sem isso Q geraria sobe+desce.
 *  - IRQ propria de 368 Hz so contando ticks; passo do jogo
 *    compensado pelo tempo real (dt). Ritmo medido no smoke:
 *    ~9 quadros/s dirigindo (o deslocamento da VRAM e a parte
 *    cara do quadro); a geometria da pista anda em faixas de
 *    6 px para baratear desenho e apagamento.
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
#define PLAYER_Y    150
#define SEG_LEN     256
#define PHASE_LEN   3200
#define FUEL_MAX    1500
#define NRIV        4
#define NROCK       4
#define SPEED_MAX   36          /* em 1/8 px por passo: 4,5 px */
#define JUMP_MIN    24          /* salto so a partir de 3 px/passo */

/* tipos de trecho da pista */
#define SEG_NORMAL  0
#define SEG_NARROW  1
#define SEG_WATER   2           /* agua dos dois lados */
#define SEG_GAP     3           /* vao de agua: tem de pular */
#define SEG_CURVE   4
#define SEG_ISLAND  5           /* agua com ilha de grama ao lado */

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);
static void shift_down(int n);

/* plot/rect_fast em assembly, no padrao do conjunto;
 * shift_down desloca a faixa da pista n linhas para baixo */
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
    ld b,a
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

; _shift_down(n): faixa da pista (linhas 14..191) anda n linhas
; para baixo, com LDDR a partir do fim da VRAM (0x97FF)
_shift_down:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; n
    pop ix
    or a
    ret z
    cp 178
    ret nc
    ld c,a
    ld b,0
    sla c
    rl b
    sla c
    rl b
    sla c
    rl b
    sla c
    rl b
    sla c
    rl b                ; bc = n*32
    ld hl,$97FF
    or a
    sbc hl,bc           ; hl = fim da origem
    push hl
    ld hl,5696          ; 178*32
    or a
    sbc hl,bc
    ld b,h
    ld c,l              ; bc = bytes a copiar
    pop hl
    ld de,$97FF         ; de = fim do destino
    lddr
    ret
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
    {'V', {5,5,5,5,2}}, {'X', {5,5,2,5,5}},
    {'Y', {5,5,2,2,2}},
    {'-', {0,0,7,0,0}}, {'!', {2,2,2,0,2}},
    {0, {0,0,0,0,0}}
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
                if (g->rows[r] & (4 >> col)) {
                    if (scale == 1)
                        plot(x + col, y + r, c);
                    else
                        rect_fast(x + col * scale, y + r * scale,
                                  scale, scale, c);
                }
        x += 4 * scale;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c,
                        int scale)
{
    draw_text((128 - (int)strlen(s) * 4 * scale + scale) / 2,
              y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
{
    char buf[10];               /* folga p/ 6 digitos + terminador */
    int i;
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
 * Y4 (0xEF): espaco=08 */
extern unsigned char scan_line(unsigned char latch);
#asm
_scan_line:
    ld hl,2
    add hl,sp
    ld c,(hl)           ; latch da linha
    ld a,7
    out ($20),a
    ld a,$5C            ; AY_MIXER: IOA saida, IOB entrada
    out ($60),a
    ld a,14
    out ($20),a
    ld a,c
    out ($60),a
    ld a,15
    out ($20),a
    in a,($40)
    cpl
    ld l,a
    ld h,0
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
    if (y1 & 0x01) input |= MOVE_DOWN;    /* A: freia */
    if (y1 & 0x08) input |= MOVE_LEFT;    /* joystick esq ou Y */
    if (y1 & 0x10) input |= MOVE_RIGHT;   /* joystick dir ou 1 */
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou 9 */
    if (input_fire_joy) input |= MOVE_FIRE;
    {
        static const unsigned char keys[4][3] = {
            {0x7F, 0x02, MOVE_LEFT},   /* O: esquerda */
            {0xFE, 0x04, MOVE_RIGHT},  /* P: direita */
            {0xDF, 0x02, MOVE_FIRE},   /* M: pula */
            {0xEF, 0x08, MOVE_FIRE}    /* espaco: pula */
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
    next_frame += 18;                   /* ~20 fps */
    if ((int)(ticks - next_frame) > 18)
        next_frame = ticks;
    if ((int)(ticks - next_frame) >= 0)
        return;                         /* quadro longo: sem espera */
    while ((int)(ticks - next_frame) < 0) {
        if (++guard > 20000U) {
            next_frame = ticks;
            break;
        }
    }
}

/* ---------------- som: efeitos originais no AY ----------------
 * Canal A: efeitos. Canal B: ronco do motor (segue a velocidade).
 * Ruido no canal C: batidas e explosoes.
 * 1 empurrao 2 salto 3 pouso 4 rival destruido 5 morte
 * 6 fase completa 7 vida extra 8 salto negado 9 combustivel */
static int sfx_frames;
static int sfx_kind;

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

static void sound_off(void)
{
    ay_tone(0, 0, 0);
    ay_tone(1, 0, 0);
    ay_noise(16, 0);
    sfx_frames = 0;
}

static void ay_init(void)
{
    ay_write(7, AY_MIXER);
    sound_off();
}

static void sfx_start(int kind)
{
    static const unsigned char dur[10] =
        {0, 8, 16, 6, 22, 40, 44, 40, 8, 30};
    sfx_kind = kind;
    sfx_frames = dur[kind];
}

static const int sfx_base[10] =
    {0, 300, 520, 240, 700, 820, 300, 220, 600, 500};
static const signed char sfx_slope[10] =
    {0, -18, -24, 10, -26, -16, -4, -4, 30, 8};

static void sfx_tick(int dt)
{
    if (sfx_frames <= 0)
        return;
    sfx_frames -= dt;
    if (sfx_frames <= 0) {
        ay_tone(0, 0, 0);
        ay_noise(16, 0);
        return;
    }
    ay_tone(0, sfx_base[sfx_kind] + sfx_slope[sfx_kind] * sfx_frames,
            11);
    if (sfx_kind == 1 || sfx_kind == 4 || sfx_kind == 5)
        ay_noise(12 - sfx_frames / 4, 12);
}

/* ---------------- estado exposto (smoke test le pelo .map) ------- */
unsigned int score;
int lives;
int phase;                  /* fase atual, a partir de 1 */
int fuel;                   /* combustivel restante */
int speed8;                 /* velocidade, 1/8 px por passo */
int player_x;               /* centro do carro, px */
int player_x8;
int air_h8;                 /* altura do salto, 1/8 px */
int airborne;
int jumps;
int jump_denied;
int bumps;                  /* empurroes em rivais */
int kills;                  /* rivais destruidos */
int deaths;
int water_deaths;
int phase_bonus;            /* ultimo bonus de fase */
int dist_px;                /* distancia na fase, px */
unsigned int dist8;         /* distancia na fase, 1/8 px */
int rivals_active;
int rival0_x, rival0_y;     /* espelho do primeiro rival ativo */
int invuln;

/* rivais e pedras em vetores paralelos (o smoke test posiciona
 * rivais/pedras escrevendo neles pelos simbolos do .map) */
int rival_on[NRIV];
int rival_x8[NRIV];
int rival_d8[NRIV];         /* distancia do rival na fase, 1/8 px */
int rival_speed8[NRIV];
int rival_vx8[NRIV];
int rock_on[NROCK];
int rock_d[NROCK];          /* distancia da pedra na fase, px */
int rock_x[NROCK];

static unsigned int hi_score;
static unsigned int rng;
static int frame_no;
static int player_vx8;
static int air_vy8;
static int drawn_dist_px;   /* distancia que o fundo desenhado mostra */
static int need_bg_redraw;
static int spawn_timer;
static int next_rock_d;
static int next_score_dist;
static unsigned int next_extra;
static int rival_lane[NRIV];
static int rival_cool[NRIV];
static int rival_py[NRIV];
static unsigned char rival_drawn[NRIV];
static int rock_py[NROCK];
static unsigned char rock_drawn[NROCK];
static int player_py, player_ph;
static unsigned char player_drawn;
static int expl_on, expl_x, expl_y, expl_t;
static unsigned char expl_drawn;
static unsigned char banner;
static unsigned char banner_drawn;
static char banner_text[24];
static unsigned char banner_dirty;

static int rnd(void)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return (int)(rng >> 8) & 255;
}

static int iabs(int v)
{
    return v < 0 ? -v : v;
}

/* ---------------- a pista como funcao da distancia ----------------
 * Trechos de 256 px em ciclo de 10 tipos, girado a cada fase.
 * Centro e largura interpolam entre trechos (curvas suaves);
 * o tipo (agua/vao/ilha) vale para o trecho inteiro. */
static const unsigned char seg_pattern[10] = {
    SEG_NORMAL, SEG_CURVE, SEG_NARROW, SEG_WATER, SEG_NORMAL,
    SEG_GAP, SEG_ISLAND, SEG_NARROW, SEG_WATER, SEG_CURVE
};

static int seg_type(int seg)
{
    int idx;
    if (seg < 2)
        return SEG_NORMAL;
    idx = seg + (phase - 1) * 3;
    while (idx >= 10)
        idx -= 10;
    return seg_pattern[idx];
}

static int seg_center(int seg)
{
    unsigned int h;
    int off;
    if (seg_type(seg) == SEG_CURVE)
        return (seg & 1) ? 44 : 84;
    h = (unsigned int)(seg * 37 + phase * 61);
    h ^= h >> 4;
    off = (int)(h & 31U) - 16;
    if (h & 32U)
        off += 2;
    return 64 + off;
}

static const signed char half_adj[6] = {0, -9, -6, -4, -3, -6};
static const unsigned char seg_water[6] = {0, 0, 1, 1, 0, 1};

static int seg_half(int seg)
{
    int base = 33 - (phase - 1 > 6 ? 6 : phase - 1) * 2;
    base += half_adj[seg_type(seg)];
    if (base < 15)
        base = 15;
    return base;
}

/* resultado de road_info() */
static int ri_center, ri_half, ri_type, ri_gap, ri_water;
static int ri_frac, ri_seg;

static int ri_cache_seg = -1, ri_cache_phase = -1;
static int ri_c0, ri_c1, ri_h0, ri_h1, ri_ctype;

static int interp256(int a, int b, int frac)
{
    int t = (b - a) * frac;
    if (t >= 0)
        return a + (t >> 8);
    return a - ((-t) >> 8);
}

static void road_info(int d)
{
    if (d < 0)
        d = 0;
    ri_seg = d >> 8;
    ri_frac = d & 255;
    if (ri_seg != ri_cache_seg || phase != ri_cache_phase) {
        ri_cache_seg = ri_seg;
        ri_cache_phase = phase;
        ri_c0 = seg_center(ri_seg);
        ri_c1 = seg_center(ri_seg + 1);
        ri_h0 = seg_half(ri_seg);
        ri_h1 = seg_half(ri_seg + 1);
        ri_ctype = seg_type(ri_seg);
    }
    ri_center = interp256(ri_c0, ri_c1, ri_frac);
    ri_half = interp256(ri_h0, ri_h1, ri_frac);
    if (ri_center - ri_half < 8)
        ri_center = ri_half + 8;
    if (ri_center + ri_half > 120)
        ri_center = 120 - ri_half;
    ri_type = ri_ctype;
    ri_water = seg_water[ri_type];
    ri_gap = 0;
    if (ri_type == SEG_GAP) {
        if (ri_frac >= 106) {
            if (ri_frac < 150)
                ri_gap = 1;
        }
    }
}

/* retangulo recortado na faixa da pista (y >= HUD_H) */
static void crect(int x, int y, int w, int h, unsigned char c)
{
    if (y < HUD_H) {
        h -= HUD_H - y;
        y = HUD_H;
    }
    if (y + h > 192)
        h = 192 - y;
    if (h <= 0 || w <= 0)
        return;
    rect_fast(x, y, w, h, c);
}

/* faixa recortada em x0..x1, com altura h */
static void span_clip(int x, int y, int w, int h, unsigned char c,
                      int x0, int x1)
{
    if (x < x0) {
        w -= x0 - x;
        x = x0;
    }
    if (x + w > x1 + 1)
        w = x1 + 1 - x;
    if (w <= 0)
        return;
    rect_fast(x, y, w, h, c);
}

/* Desenha uma faixa da pista com altura h, usando a geometria
 * do meio da faixa (curva aproxima em degraus de poucos px).
 * Serve para o fundo inteiro, para as linhas novas do topo apos
 * a rolagem e para apagar entidades repintando a caixa: poucas
 * chamadas por faixa em vez de uma por linha. */
static void draw_band(int y, int h, int dist, int x0, int x1)
{
    int d = dist + (PLAYER_Y - (y + h / 2));
    int dd = d < 0 ? 0 : d;
    int side;
    road_info(d);
    side = ri_water ? COL_BLUE : COL_GREEN;
    if (!ri_gap && x1 - x0 < 60) {
        if (x0 >= ri_center - ri_half + 3 &&
            x1 <= ri_center + ri_half - 4) {
            rect_fast(x0, y, x1 - x0 + 1, h, COL_YELLOW);
            if ((dd & 31) < 16) {
                if (ri_center >= x0) {
                    if (ri_center <= x1)
                        span_clip(ri_center - 1, y, 2, h, COL_BLUE,
                                  x0, x1);
                }
            }
            return;
        }
        if (x1 < ri_center - ri_half - 20 ||
            x0 > ri_center + ri_half + 20) {
            rect_fast(x0, y, x1 - x0 + 1, h, (unsigned char)side);
            return;
        }
    }
    span_clip(0, y, 128, h, (unsigned char)side, x0, x1);
    if (ri_type == SEG_ISLAND) {
        /* ilha de grama entre a agua e a pista, de um lado so */
        if (ri_seg & 1)
            span_clip(ri_center + ri_half + 5, y, 13, h, COL_GREEN,
                      x0, x1);
        else
            span_clip(ri_center - ri_half - 18, y, 13, h, COL_GREEN,
                      x0, x1);
    }
    if (ri_gap) {
        /* faixa amarela marca as bordas do vao */
        int ye = y + h / 2 + (ri_frac - 106);
        if (ye >= y && ye < y + h)
            span_clip(0, ye, 128, 1, COL_YELLOW, x0, x1);
        ye = y + h / 2 + (ri_frac - 149);
        if (ye >= y && ye < y + h)
            span_clip(0, ye, 128, 1, COL_YELLOW, x0, x1);
        return;
    }
    span_clip(ri_center - ri_half, y, ri_half * 2, h, COL_YELLOW,
              x0, x1);
    span_clip(ri_center - ri_half, y, 3, h, COL_RED, x0, x1);
    span_clip(ri_center + ri_half - 3, y, 3, h, COL_RED, x0, x1);
    if ((dd & 31) < 16)
        span_clip(ri_center - 1, y, 2, h, COL_BLUE, x0, x1);
}

static void draw_bg_all(int dist)
{
    int y;
    for (y = HUD_H; y < 192; y += 6)
        draw_band(y, y + 6 <= 192 ? 6 : 192 - y, dist, 0, 127);
    drawn_dist_px = dist;
}

/* repinta o fundo procedural numa caixa (apaga entidade) */
static void erase_box(int x, int y, int w, int h, int dist)
{
    if (x < 0) { w += x; x = 0; }
    if (y < HUD_H) { h -= HUD_H - y; y = HUD_H; }
    if (x + w > 128) w = 128 - x;
    if (y + h > 192) h = 192 - y;
    if (w <= 0 || h <= 0)
        return;
    draw_band(y, h, dist, x, x + w - 1);
}

/* ---------------- desenhos originais ---------------- */
/* carro visto de cima, frente para cima; cx,cy = centro.
 * hgt > 0: no ar (sombra no chao, carro maior e mais alto) */
static const signed char car_rects[] = {
    -7, 3, 2, 16, 3,  5, 3, 2, 16, 3,    /* rodas laterais */
    -5, 2, 10, 18, 0,                    /* carroceria */
    -4, 0, 8, 3, 0,                      /* bico */
    -1, 0, 2, 9, 1,                      /* faixa */
    -2, 9, 4, 6, 2,                      /* cabine */
    -6, 19, 12, 2, 1,                    /* aerofolio */
    0, 0, 0, 0, 0
};

static void draw_car(int cx, int cy, unsigned char body,
                     unsigned char stripe, int hgt)
{
    const signed char *t;
    unsigned char cols[4];
    int top = cy - 11 - hgt / 2;
    cols[0] = body;
    cols[1] = stripe;
    cols[2] = body == COL_BLUE ? COL_YELLOW : COL_BLUE;
    cols[3] = COL_BLUE;
    if (hgt > 0)
        crect(cx - 6, cy + 7, 12, 3, COL_BLUE);     /* sombra */
    for (t = car_rects; t[2]; t += 5)
        crect(cx + t[0], top + t[1], t[2], t[3], cols[t[4]]);
}

static void draw_rock(int cx, int cy)
{
    crect(cx - 5, cy - 4, 10, 9, COL_BLUE);
    crect(cx - 3, cy - 6, 6, 3, COL_BLUE);
    crect(cx - 2, cy - 5, 3, 2, COL_YELLOW);
}

static void draw_explosion(int cx, int cy, int t)
{
    int r = 3 + t / 2;
    if (r > 13)
        r = 13;
    crect(cx - r, cy - 2, r * 2, 5, COL_RED);
    crect(cx - 2, cy - r, 5, r * 2, COL_RED);
    crect(cx - r / 2, cy - r / 2, r, r, COL_YELLOW);
}

static void start_explosion(int x, int y)
{
    expl_on = 1;
    expl_x = x;
    expl_y = y;
    expl_t = 0;
}

static void erase_entities(void)
{
    int i;
    for (i = 0; i < NRIV; i++)
        if (rival_drawn[i]) {
            erase_box((rival_x8[i] >> 3) - 8, rival_py[i], 16, 24,
                      drawn_dist_px);
            rival_drawn[i] = 0;
        }
    for (i = 0; i < NROCK; i++)
        if (rock_drawn[i]) {
            erase_box(rock_x[i] - 6, rock_py[i], 12, 14,
                      drawn_dist_px);
            rock_drawn[i] = 0;
        }
    if (expl_drawn) {
        erase_box(expl_x - 14, expl_y - 14, 28, 28,
                  drawn_dist_px);
        expl_drawn = 0;
    }
    if (player_drawn) {
        erase_box(player_x - 8, player_py, 16, player_ph,
                  drawn_dist_px);
        player_drawn = 0;
    }
    if (banner_drawn && banner == 0) {
        erase_box(8, 76, 112, 22, drawn_dist_px);
        banner_drawn = 0;
    }
}

static void draw_entities(void)
{
    int i, rel, sx, sy;
    for (i = 0; i < NROCK; i++) {
        if (!rock_on[i])
            continue;
        rel = rock_d[i] - dist_px;
        sy = PLAYER_Y - rel;
        if (sy < HUD_H - 8 || sy > 196)
            continue;
        draw_rock(rock_x[i], sy);
        if (sy > 68 && sy < 106)
            banner_dirty = 1;
        rock_py[i] = sy - 7;
        rock_drawn[i] = 1;
    }
    rivals_active = 0;
    rival0_x = -1;
    rival0_y = -1;
    for (i = 0; i < NRIV; i++) {
        if (!rival_on[i])
            continue;
        rivals_active++;
        rel = (rival_d8[i] >> 3) - dist_px;
        sy = PLAYER_Y - rel;
        sx = rival_x8[i] >> 3;
        if (rival0_x < 0) {
            rival0_x = sx;
            rival0_y = sy;
        }
        if (sy < HUD_H - 12 || sy > 200)
            continue;
        draw_car(sx, sy, i & 1 ? COL_GREEN : COL_BLUE,
                 COL_RED, 0);
        if (sy > 64 && sy < 110)
            banner_dirty = 1;
        rival_py[i] = sy - 12;
        rival_drawn[i] = 1;
    }
    if (expl_on) {
        draw_explosion(expl_x, expl_y, expl_t);
        expl_drawn = 1;
    }
    /* jogador por cima; pisca durante a invulnerabilidade */
    if (invuln == 0 || (frame_no & 2) == 0) {
        draw_car(player_x, PLAYER_Y, COL_RED, COL_YELLOW,
                 air_h8 >> 3);
        player_py = PLAYER_Y - 12 - (air_h8 >> 4);
        player_ph = 24 + (air_h8 >> 4);
        player_drawn = 1;
    }
}

/* ---------------- painel ---------------- */
static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(score >> 7 > 255 ? 255 : score >> 7);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(phase > 255 ? 255 : phase);
}

static int hud_score, hud_lives, hud_phase, hud_fuelw, hud_speed;

static void hud_num(int x, int y, int w, unsigned int v, int digits)
{
    rect_fast(x, y, w, 5, COL_BLUE);
    draw_num(x, y, v, digits, COL_YELLOW);
}

static void draw_hud(int force)
{
    int i, fw, kmh;
    if (force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        draw_text(2, 2, "PONTOS", COL_GREEN, 1);
        draw_text(54, 2, "FASE", COL_GREEN, 1);
        draw_text(80, 2, "VIDAS", COL_GREEN, 1);
        draw_text(2, 8, "COMB", COL_GREEN, 1);
        rect_fast(19, 8, 46, 5, COL_GREEN);
        draw_text(70, 8, "VEL", COL_GREEN, 1);
        draw_text(100, 8, "KMH", COL_GREEN, 1);
        hud_score = hud_lives = hud_phase = -1;
        hud_fuelw = hud_speed = -1;
    }
    if ((int)score != hud_score) {
        hud_score = (int)score;
        hud_num(27, 2, 24, score, 6);
        mirror_score();
    }
    if (phase != hud_phase) {
        hud_phase = phase;
        hud_num(71, 2, 8, (unsigned int)phase, 2);
        mirror_score();
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        rect_fast(102, 2, 26, 5, COL_BLUE);
        for (i = 0; i < lives && i < 4; i++)
            rect_fast(102 + i * 7, 3, 5, 3, COL_RED);
    }
    fw = fuel >> 5;
    if (fw > 44)
        fw = 44;
    if (fw < 0)
        fw = 0;
    if (fw != hud_fuelw) {
        hud_fuelw = fw;
        rect_fast(20, 9, 44, 3, COL_BLUE);
        if (fw > 0)
            rect_fast(20, 9, fw, 3,
                      fuel < 300 ? COL_RED : COL_YELLOW);
    }
    kmh = speed8 * 5;
    if (kmh - hud_speed >= 10 || hud_speed - kmh >= 10) {
        hud_speed = kmh;
        hud_num(83, 8, 16, (unsigned int)kmh, 3);
    }
}

/* ---------------- regras do jogo ---------------- */
static void add_score(unsigned int pts)
{
    score += pts;
    if (score > 60000U)
        score = 60000U;
    if (score >= next_extra) {
        next_extra += 5000U;
        if (lives < 5) {
            lives++;
            strcpy(banner_text, "VIDA EXTRA!");
            banner = 50;
            sfx_start(7);
        }
    }
}

static void clear_entities(void)
{
    int i;
    for (i = 0; i < NRIV; i++) {
        rival_on[i] = 0;
        rival_drawn[i] = 0;
        rock_on[i] = 0;
        rock_drawn[i] = 0;
    }
    expl_on = 0;
    expl_drawn = 0;
    player_drawn = 0;
    banner_drawn = 0;
}

static void setup_phase(void)
{
    dist8 = 0;
    dist_px = 0;
    speed8 = 0;
    player_vx8 = 0;
    airborne = 0;
    air_h8 = 0;
    fuel = FUEL_MAX;
    clear_entities();
    spawn_timer = 30;
    next_rock_d = 520;
    next_score_dist = 80;
    road_info(0);
    player_x = ri_center;
    player_x8 = player_x << 3;
    need_bg_redraw = 1;
}

static void spawn_rival(void)
{
    int i, d, maxriv;
    maxriv = 2 + phase;
    if (maxriv > NRIV)
        maxriv = NRIV;
    if (rivals_active >= maxriv)
        return;
    d = dist_px + 185;
    if (d > PHASE_LEN - 40)
        return;
    road_info(d);
    if (ri_gap)
        return;
    for (i = 0; i < NRIV; i++) {
        if (rival_on[i])
            continue;
        rival_on[i] = 1;
        rival_lane[i] = (rnd() & 31) - 16;
        rival_x8[i] = (ri_center + rival_lane[i]) << 3;
        rival_d8[i] = d << 3;
        rival_speed8[i] = 14 + phase + (rnd() & 7);
        if (rival_speed8[i] > 26)
            rival_speed8[i] = 26;
        rival_vx8[i] = 0;
        rival_cool[i] = 0;
        rivals_active++;
        return;
    }
}

static void spawn_rock(void)
{
    int i;
    road_info(next_rock_d);
    if (!ri_gap) {
        for (i = 0; i < NROCK; i++) {
            if (rock_on[i])
                continue;
            rock_on[i] = 1;
            rock_d[i] = next_rock_d;
            rock_x[i] = ri_center + (rnd() & 63) - 32;
            if (rock_x[i] < ri_center - ri_half + 8)
                rock_x[i] = ri_center - ri_half + 8;
            if (rock_x[i] > ri_center + ri_half - 8)
                rock_x[i] = ri_center + ri_half - 8;
            break;
        }
    }
    next_rock_d += 400 + rnd() - phase * 12;
    if (next_rock_d < dist_px + 240)
        next_rock_d = dist_px + 240;
}

static void kill_rival(int i, unsigned int pts)
{
    int rel = (rival_d8[i] >> 3) - dist_px;
    start_explosion(rival_x8[i] >> 3, PLAYER_Y - rel);
    rival_on[i] = 0;
    kills++;
    add_score(pts);
    sfx_start(4);
}

/* um passo do jogo (1/20 s nominal). Devolve 1 se o jogador morreu. */
static int update_step(int input, int jump_edge)
{
    int i, rel, dx, steer, offroad;

    /* ---- velocidade e distancia ---- */
    if (input & MOVE_UP) {
        if (speed8 < SPEED_MAX) {
            if (speed8 < 28 || (frame_no & 1) == 0)
                speed8++;
        }
    } else if (input & MOVE_DOWN) {
        speed8 -= 3;
        if (speed8 < 0)
            speed8 = 0;
    } else if (speed8 > 22) {
        if ((frame_no & 3) == 0)
            speed8--;               /* arrasto leve em alta */
    }
    road_info(dist_px);
    offroad = 0;
    if (!airborne) {
        if (player_x < ri_center - ri_half + 2)
            offroad = 1;
        if (player_x > ri_center + ri_half - 2)
            offroad = 1;
    }
    if (offroad) {
        if (!ri_water) {
            if (speed8 > 20)
                speed8 -= 2;        /* grama segura o carro */
        }
    }
    dist8 += (unsigned int)speed8;
    dist_px = (int)(dist8 >> 3);
    player_x = player_x8 >> 3;

    if (dist_px >= next_score_dist) {
        next_score_dist += 80;
        add_score(10);              /* pontos pela distancia */
    }

    /* ---- direcao ---- */
    steer = 0;
    if (input & MOVE_LEFT)
        steer = -1;
    if (input & MOVE_RIGHT)
        steer = 1;
    if (steer != 0) {
        player_vx8 += steer * (airborne ? 2 : 3);
        if (player_vx8 > 16)
            player_vx8 = 16;
        if (player_vx8 < -16)
            player_vx8 = -16;
    } else {
        if (player_vx8 > 1)
            player_vx8 -= 2;
        else if (player_vx8 < -1)
            player_vx8 += 2;
        else
            player_vx8 = 0;
    }
    if (speed8 == 0 && !airborne)
        player_vx8 = 0;
    player_x8 += player_vx8;
    if (player_x8 < 8 << 3)
        player_x8 = 8 << 3;
    if (player_x8 > 120 << 3)
        player_x8 = 120 << 3;
    player_x = player_x8 >> 3;

    /* ---- salto ---- */
    if (jump_edge) {
        if (!airborne) {
            if (speed8 >= JUMP_MIN) {
                airborne = 1;
                air_h8 = 0;
                air_vy8 = 22;
                jumps++;
                sfx_start(2);
            } else {
                jump_denied++;
                sfx_start(8);       /* devagar demais p/ pular */
            }
        }
    }
    if (airborne) {
        air_h8 += air_vy8;
        air_vy8 -= 2;
        if (air_h8 <= 0) {
            air_h8 = 0;
            airborne = 0;
            sfx_start(3);           /* pouso: perigos valem abaixo */
        }
    }

    /* ---- combustivel ---- */
    if (speed8 > 0) {
        fuel--;
        if (input & MOVE_UP) {
            if ((frame_no & 3) == 0)
                fuel--;
        }
    }
    if (fuel <= 0) {
        fuel = 0;
        sfx_start(9);
        return 1;                   /* sem combustivel: perde o carro */
    }

    /* ---- fim da fase ---- */
    if (dist_px >= PHASE_LEN) {
        phase_bonus = fuel >> 3;
        add_score((unsigned int)phase_bonus);
        phase++;
        setup_phase();
        strcpy(banner_text, "FASE COMPLETA!");
        banner = 60;
        sfx_start(6);
        return 0;
    }

    /* ---- surgimento de rivais e pedras ---- */
    if (speed8 > 0) {
        spawn_timer--;
        if (spawn_timer <= 0) {
            spawn_timer = 70 + (rnd() & 63);
            spawn_rival();
        }
        if (next_rock_d < dist_px + 200)
            spawn_rock();
    }

    /* ---- rivais ---- */
    for (i = 0; i < NRIV; i++) {
        int rd, rx, target;
        if (!rival_on[i])
            continue;
        if (rival_cool[i] > 0)
            rival_cool[i]--;
        rd = rival_d8[i] >> 3;
        road_info(rd);
        rx = rival_x8[i] >> 3;
        /* fora da pista: agua ou longe na grama destroi */
        if (rx < ri_center - ri_half - 6 ||
            rx > ri_center + ri_half + 6) {
            if (ri_water || ri_gap) {
                kill_rival(i, 200);
                continue;
            }
            if (rx < ri_center - ri_half - 20 ||
                rx > ri_center + ri_half + 20) {
                kill_rival(i, 150);
                continue;
            }
            if (rival_speed8[i] > 10)
                rival_speed8[i]--;  /* grama segura o rival */
        }
        /* pedra no caminho do rival */
        {
            int j, hit = 0;
            for (j = 0; j < NROCK; j++) {
                if (!rock_on[j])
                    continue;
                if (iabs(rock_d[j] - rd) < 9) {
                    if (iabs(rock_x[j] - rx) < 9)
                        hit = j + 1;
                }
            }
            if (hit) {
                rock_on[hit - 1] = 0;
                kill_rival(i, 200);
                continue;
            }
        }
        rival_d8[i] += rival_speed8[i];
        /* direcao: volta para a faixa, empurrao decai */
        target = (ri_center + rival_lane[i]) << 3;
        if (rival_vx8[i] > 2)
            rival_vx8[i]--;
        else if (rival_vx8[i] < -2)
            rival_vx8[i]++;
        else if (rival_x8[i] < target - 8)
            rival_vx8[i] = 2;
        else if (rival_x8[i] > target + 8)
            rival_vx8[i] = -2;
        else
            rival_vx8[i] = 0;
        rival_x8[i] += rival_vx8[i];
        if (rival_x8[i] < 6 << 3)
            rival_x8[i] = 6 << 3;
        if (rival_x8[i] > 122 << 3)
            rival_x8[i] = 122 << 3;
        rel = rd - dist_px;
        if (rel < -35) {
            rival_on[i] = 0;
            add_score(10);          /* ultrapassagem limpa */
        } else if (rel > 260) {
            rival_on[i] = 0;        /* fugiu na frente */
        }
    }

    /* ---- pedras que ficaram para tras ---- */
    for (i = 0; i < NROCK; i++)
        if (rock_on[i] && rock_d[i] - dist_px < -30)
            rock_on[i] = 0;

    /* ---- empurroes jogador x rival ---- */
    if (air_h8 < 32) {              /* baixo ou no chao: encosta */
        for (i = 0; i < NRIV; i++) {
            if (!rival_on[i])
                continue;
            rel = (rival_d8[i] >> 3) - dist_px;
            dx = (rival_x8[i] >> 3) - player_x;
            if (iabs(rel) < 15) {
                if (iabs(dx) < 11) {
                    if (rival_cool[i] == 0) {
                        rival_cool[i] = 18;
                        bumps++;
                        sfx_start(1);
                        if (dx >= 5) {
                            rival_vx8[i] += 11;
                            player_vx8 -= 3;
                        } else if (dx <= -5) {
                            rival_vx8[i] -= 11;
                            player_vx8 += 3;
                        } else if (rel > 0) {
                            /* batida atras: rival embala */
                            rival_speed8[i] += 6;
                            if (rival_speed8[i] > 30)
                                rival_speed8[i] = 30;
                            if (speed8 > rival_speed8[i] - 2)
                                speed8 = rival_speed8[i] - 2;
                        } else {
                            rival_vx8[i] += dx >= 0 ? 8 : -8;
                        }
                    }
                }
            }
        }
    }

    /* ---- perigos no chao ---- */
    if (!airborne && invuln == 0) {
        road_info(dist_px);
        if (ri_gap) {
            water_deaths++;
            return 1;               /* caiu no vao de agua */
        }
        if (ri_water) {
            if (player_x < ri_center - ri_half - 2 ||
                player_x > ri_center + ri_half + 2) {
                water_deaths++;
                return 1;           /* saiu para a agua */
            }
        }
        for (i = 0; i < NROCK; i++) {
            if (!rock_on[i])
                continue;
            if (iabs(rock_d[i] - dist_px) < 9) {
                if (iabs(rock_x[i] - player_x) < 9)
                    return 1;       /* bateu na pedra */
            }
        }
    }
    if (invuln > 0)
        invuln--;
    if (expl_on) {
        expl_t++;
        if (expl_t > 24)
            expl_on = 0;
    }
    return 0;
}

static void death_animation(void)
{
    int i;
    start_explosion(player_x, PLAYER_Y);
    sfx_start(5);
    ay_tone(1, 0, 0);               /* motor para */
    for (i = 0; i < 36; i++) {
        erase_entities();
        if (expl_on) {
            expl_t++;
            if (expl_t > 24)
                expl_on = 0;
        }
        draw_entities();
        sfx_tick(1);
        frame_wait();
        frame_no++;
    }
    sound_off();
}

static int play_game(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    int acc = 0;

    score = 0;
    lives = 3;
    phase = 1;
    jumps = 0;
    jump_denied = 0;
    bumps = 0;
    kills = 0;
    deaths = 0;
    water_deaths = 0;
    phase_bonus = 0;
    next_extra = 5000U;
    rng ^= ticks | 1U;
    invuln = 40;
    setup_phase();
    strcpy(banner_text, "FASE 1");
    banner = 55;
    draw_bg_all(0);
    draw_hud(1);

    while (lives > 0) {
        int input, dt, step, died = 0, n;
        unsigned int now = ticks;
        acc += (int)(now - last_ticks);
        last_ticks = now;
        dt = acc / 18;
        acc %= 18;
        if (dt < 1) {
            dt = 1;
            acc = 0;
        }
        if (dt > 4)
            dt = 4;
        frame_no++;
        input = read_input();
        erase_entities();
        for (step = 0; step < dt && !died; step++) {
            int jump_edge = 0;
            if (step == 0) {
                if (input & MOVE_FIRE) {
                    if (!(prev_input & MOVE_FIRE))
                        jump_edge = 1;
                }
            }
            died = update_step(input, jump_edge);
        }
        prev_input = input;
        if (died) {
            int i;
            lives--;
            deaths++;
            draw_hud(0);
            death_animation();
            if (lives <= 0)
                return 0;
            /* renasce um pouco atras, no centro da pista */
            if (dist8 > 70U << 3)
                dist8 -= 70U << 3;
            else
                dist8 = 0;
            dist_px = (int)(dist8 >> 3);
            speed8 = 0;
            player_vx8 = 0;
            airborne = 0;
            air_h8 = 0;
            if (fuel < 450)
                fuel = 450;
            road_info(dist_px);
            player_x = ri_center;
            player_x8 = player_x << 3;
            for (i = 0; i < NRIV; i++)
                if (rival_on[i] &&
                    (rival_d8[i] >> 3) - dist_px < 110)
                    rival_on[i] = 0;
            for (i = 0; i < NROCK; i++)
                if (rock_on[i] && rock_d[i] - dist_px < 110)
                    rock_on[i] = 0;
            invuln = 70;
            draw_bg_all(dist_px);
            draw_hud(1);
            prev_input = 0xFFFF;
            last_ticks = ticks;
            acc = 0;
            continue;
        }
        /* rolagem incremental do fundo */
        if (need_bg_redraw) {
            need_bg_redraw = 0;
            draw_bg_all(dist_px);
            draw_hud(1);
        } else {
            n = dist_px - drawn_dist_px;
            if (n < 0 || n > 60) {
                draw_bg_all(dist_px);
            } else if (n >= 2) {
                int y = HUD_H;
                shift_down(n);
                while (y < HUD_H + n) {
                    int bh = HUD_H + n - y;
                    if (bh > 6)
                        bh = 6;
                    draw_band(y, bh, dist_px, 0, 127);
                    y += bh;
                }
                drawn_dist_px = dist_px;
            }
        }
        draw_entities();
        if (banner > 0) {
            if (!banner_drawn || banner_dirty) {
                int w = (int)strlen(banner_text) * 4 + 12;
                rect_fast((128 - w) / 2, 78, w, 17, COL_BLUE);
                draw_text_c(84, banner_text, COL_YELLOW, 1);
                banner_drawn = 1;
                banner_dirty = 0;
            }
            if (banner <= dt)
                banner = 0;
            else
                banner -= dt;
        }
        draw_hud(0);
        ay_tone(1, speed8 > 0 ? 430 - speed8 * 8 : 0,
                speed8 > 0 ? 5 : 0);   /* ronco do motor */
        sfx_tick(dt);
        frame_wait();
    }
    return 0;
}

/* ---------------- titulo e fim de jogo -------------------------- */
static void draw_title(void)
{
    score = 0;
    lives = 3;
    phase = 1;
    fuel = FUEL_MAX;
    speed8 = 0;
    dist8 = 0;
    dist_px = 0;
    airborne = 0;
    air_h8 = 0;
    invuln = 0;
    banner = 0;
    clear_entities();
    road_info(0);
    player_x = ri_center;
    player_x8 = player_x << 3;
    /* cena: trecho de agua ao fundo, carros na pista */
    draw_bg_all(3 * SEG_LEN + 60);
    draw_hud(1);
    rect_fast(6, 20, 116, 30, COL_BLUE);
    draw_text_c(29, "BUMP N JUMP", COL_RED, 2);
    draw_text_c(27, "BUMP N JUMP", COL_YELLOW, 2);
    rect_fast(6, 84, 116, 34, COL_BLUE);
    draw_text_c(88, "EMPURRE RIVAIS P FORA", COL_YELLOW, 1);
    draw_text_c(96, "PULE A AGUA RAPIDO", COL_GREEN, 1);
    draw_text_c(104, "O P DIRECAO Q ACELERA", COL_GREEN, 1);
    draw_text_c(112, "A FREIA  M PULA", COL_GREEN, 1);
    draw_car(46, 152, COL_RED, COL_YELLOW, 0);
    draw_car(82, 128, COL_BLUE, COL_RED, 0);
    rect_fast(6, 164, 116, 12, COL_BLUE);
    draw_text_c(167, "MARCELO COELHO SILVA", COL_YELLOW, 1);
}

static void wait_fire_press(void)
{
    int input, prev = 0xFFFF;
    for (;;) {
        input = read_input();
        if (input & MOVE_FIRE) {
            if (!(prev & MOVE_FIRE))
                return;
        }
        prev = input;
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {     /* pisca o aviso */
            rect_fast(6, 178, 116, 11, COL_BLUE);
            if ((frame_no >> 4) & 1)
                draw_text_c(181, "M TECLADO - FOGO JOYSTICK",
                            COL_RED, 1);
        }
    }
}

static void title_screen(void)
{
    draw_title();
    wait_fire_press();
    control_joystick_mode = input_fire_joy && !input_fire_key;
}

static void over_row(int y, const char *label, unsigned int v,
                     int digits)
{
    draw_text(26, y, label, COL_GREEN, 1);
    draw_num(70, y, v, digits, COL_YELLOW);
}

static void game_over_screen(void)
{
    sound_off();
    rect_fast(14, 50, 100, 88, COL_GREEN);
    rect_fast(16, 52, 96, 84, COL_BLUE);
    draw_text_c(60, "FIM DE JOGO", COL_RED, 2);
    draw_text_c(58, "FIM DE JOGO", COL_YELLOW, 2);
    over_row(80, "PONTOS", score, 6);
    over_row(90, "FASE", (unsigned int)phase, 2);
    over_row(100, "RECORDE", hi_score, 6);
    if (score >= hi_score && score > 0)
        draw_text_c(112, "NOVO RECORDE!", COL_RED, 1);
    draw_text_c(124, "FOGO VOLTA", COL_GREEN, 1);
    banner = 0;
    wait_fire_press();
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
    volatile unsigned char *p = page;
    do {
        *p++ = 0xFF;                /* musica/shape/etc. desligados */
    } while (p != page + 256);
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    for (p = MC_RECORD; p != MC_RECORD + 16; p++)
        *p = 0;
    for (p = MC_KEY0; p != MC_KEY0 + 4; p++)
        *p = 0xFF;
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
    rng = 0xACE1U;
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
        title_screen();
        play_game();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

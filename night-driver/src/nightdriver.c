/*
 * NIGHT DRIVER MC-1000 - porte homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica do Night Driver
 * (Atari 2600, do catalogo Top 100 do conjunto MC 1000
 * Software): dirigir a noite em primeira pessoa guiado so
 * pelos postes refletores das bordas de uma estrada sinuosa,
 * com acelerador, freio e cambio manual de 4 marchas, contra
 * o relogio, em pistas cada vez mais sinuosas. Nenhum codigo,
 * grafico ou som do cartucho original foi copiado; o desenho
 * dos postes, o painel e os sons sao originais, feitos para o
 * hardware do MC-1000.
 *
 * Motor reaproveitado do Battlezone/Pole Position MC-1000 do
 * mesmo conjunto: modo de jogo (gaming mode, regra do
 * Marcelo) com -subtype=gaming/TLOAD, pagina 0x0100-0x01FF
 * reinicializada, placar espelhado em MC_SCOREA/MC_SCOREB,
 * IRQ da ROM nao encadeada, IRQ propria de 368 Hz so contando
 * ticks, matriz do teclado/joystick lida direto pelo
 * AY-3-8910 (reg7 reescrito a cada varredura) e temporizacao
 * compensada por dt (passos de ~1/30 s, ate 10 por quadro).
 * O desenho e incremental: a cena (postes, morros, estrelas,
 * capo e volante) e uma lista de segmentos desenhada em XOR;
 * a cada quadro redesenha-se a lista anterior para apaga-la
 * e desenha-se a nova (nunca a tela toda), e o painel so e
 * redesenhado quando um valor muda.
 *
 * VIDEO: RG6/HGR do MC6847 - 256x192, 2 cores, 1 bit por
 * pixel, VRAM direta em 0x8000 (32 bytes por linha, 6 KB),
 * porta 0x80 = 0x9E (CSS=1: branco sobre preto). Escolhido
 * sem duvida real de modo: a cena e noite fechada com postes
 * refletores finos em perspectiva - o fundo preto e os 256
 * pixels de largura dao a leitura da curva a distancia, e as
 * 4 cores do CG6 (128 de largura, paleta clara) nao trariam
 * nada que a cena peca, so postes mais grossos e um fundo que
 * nao e noite. Custo declarado: so 2 cores.
 *
 * Estrada: o centro da pista e uma soma de dois senos da
 * distancia percorrida (tabela de 64 entradas com
 * interpolacao), com amplitudes que crescem a cada pista; os
 * postes ficam a +-110 unidades do centro, de 25 em 25 m, e
 * sao projetados por perspectiva simples (escala ~ 1/(d+12)).
 * Posicoes em ponto fixo de 4 bits (1/16), tudo dentro do
 * int de 16 bits.
 *
 * Controles (quem comeca escolhe o modo, pois Q e o mesmo
 * ponto eletrico do "baixo" do joystick 1): O/P (ou
 * esquerda/direita) dirigem, Q (ou cima) acelera, A (ou
 * baixo) freia, M/espaco (ou fogo) sobe a marcha e
 * freio+M/fogo desce a marcha.
 * Credito: Marcelo Coelho Silva.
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
#define HORIZON  84             /* linha do horizonte */
#define VIEW_TOP 28             /* topo da janela da estrada */
#define DASH_Y   160            /* topo do painel inferior */
#define AY_MIXER 0x5C
#define ROAD_HALF 100           /* meia largura da pista (unid.) */
#define POST_LAT 110            /* postes a +-110 do centro */
#define POST_EVERY 25           /* um par de postes a cada 25 m */

static int sfx_frames;
static int sfx_kind;    /* 1 sobe marcha 2 desce 3 batida
                           4 pista completa 5 fim de jogo */
static void plot(int x, int y, unsigned char c);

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

static int iabs(int v) { return v < 0 ? -v : v; }

/* retangulo cheio por bytes inteiros da VRAM (memset por
 * linha): as bordas arredondam para o byte, o que basta para
 * apagar painel/mensagem */
static void rect_fill(int x, int y, int w, int h, unsigned char c)
{
    int x0 = x >> 3, n = ((x + w - 1) >> 3) - x0 + 1, i;
    for (i = 0; i < h; i++)
        memset((void *)(0x8000 + (y + i) * 32 + x0), c ? 0xFF : 0, n);
}

/* linha DDA em assembly (motor do Battlezone MC-1000): cor em
 * line_c (0 apaga, 1 desenha, 2 XOR pulando o primeiro pixel,
 * para vertices nao se cancelarem). Os chamadores recortam os
 * extremos para a tela. */
static unsigned char line_c;
static void draw_line(int x0, int y0, int x1, int y1);
#asm
_draw_line:
    push ix
    ld ix,0
    add ix,sp
    ld l,(ix+4)
    ld h,(ix+5)
    ld (dl_y1),hl
    ld l,(ix+6)
    ld h,(ix+7)
    ld (dl_x1),hl
    ld l,(ix+8)
    ld h,(ix+9)
    ld (dl_y0),hl
    ld l,(ix+10)
    ld h,(ix+11)
    ld (dl_x0),hl
    pop ix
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
    ld a,l
    ld (dl_adx),a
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
    ld a,l
    ld (dl_ady),a
    ld a,(dl_adx)
    ld b,a
    ld a,(dl_ady)
    cp b
    jr c,dl_xmaj
    ld (dl_major),a
    ld a,b
    ld (dl_minor),a
    xor a
    ld (dl_xmajor),a
    jr dl_setup
dl_xmaj:
    ld a,b
    ld (dl_major),a
    ld a,(dl_ady)
    ld (dl_minor),a
    ld a,1
    ld (dl_xmajor),a
dl_setup:
    ld hl,(dl_y0)
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld (dl_p),hl
    ld a,(dl_x0)
    srl a
    srl a
    srl a
    ld e,a
    ld d,0
    ld hl,(dl_p)
    add hl,de
    ld (dl_p),hl
    ld a,(dl_x0)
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
    exx
    ld de,0
    ld a,(dl_major)
    ld l,a
    ld h,0
    ld a,(dl_minor)
    ld b,a
    ld a,(dl_major)
    inc a
    ld c,a
    exx
    ld hl,(dl_p)
    ld a,(dl_mask)
    ld b,a
    ld a,(_line_c)
    ld c,a
    cp 2
    jp z,dl_after
dl_loop:
    ld a,c
    or a
    jr z,dl_off
    cp 2
    jr z,dl_xor
    ld a,b
    or (hl)
    ld (hl),a
    jr dl_after
dl_xor:
    ld a,b
    xor (hl)
    ld (hl),a
    jr dl_after
dl_off:
    ld a,b
    cpl
    and (hl)
    ld (hl),a
dl_after:
    exx
    dec c
    jr z,dl_done
    ld a,e
    add a,b
    ld e,a
    jr nc,dl_accok
    inc d
dl_accok:
    ld a,d
    cp h
    jr c,dl_nominor
    jr nz,dl_dominor
    ld a,e
    cp l
    jr c,dl_nominor
dl_dominor:
    ld a,e
    sub l
    ld e,a
    ld a,d
    sbc a,h
    ld d,a
    exx
    ld a,(dl_xmajor)
    or a
    jr z,dl_minor_x
    call dl_ystep
    jr dl_major_step
dl_minor_x:
    call dl_xstep
dl_major_step:
    ld a,(dl_xmajor)
    or a
    jr z,dl_major_y
    call dl_xstep
    jp dl_loop
dl_major_y:
    call dl_ystep
    jp dl_loop
dl_nominor:
    exx
    jr dl_major_step
dl_done:
    exx
    ret
dl_xstep:
    ld a,(dl_sx)
    or a
    jp p,dl_xright
    sla b
    ret nz
    ld b,1
    dec hl
    ret
dl_xright:
    srl b
    ret nz
    ld b,$80
    inc hl
    ret
dl_ystep:
    ld a,(dl_sy)
    or a
    jp p,dl_ydown
    ld a,l
    sub 32
    ld l,a
    ret nc
    dec h
    ret
dl_ydown:
    ld a,l
    add a,32
    ld l,a
    ret nc
    inc h
    ret
dl_x0: dw 0
dl_y0: dw 0
dl_x1: dw 0
dl_y1: dw 0
dl_p: dw 0
dl_adx: db 0
dl_ady: db 0
dl_sx: db 0
dl_sy: db 0
dl_major: db 0
dl_minor: db 0
dl_xmajor: db 0
dl_mask: db 0
#endasm

/* ---------------- fonte 3x5 original ---------------- */

struct glyph { char ch; unsigned int bits; };
static const struct glyph font[] = {
    {' ', 0x0000},
    {'0', 0x7B6F}, {'1', 0x2C97}, {'2', 0x73E7}, {'3', 0x72CF},
    {'4', 0x5BC9}, {'5', 0x79CF}, {'6', 0x79EF}, {'7', 0x7292},
    {'8', 0x7BEF}, {'9', 0x7BCF},
    {'A', 0x2BED}, {'B', 0x6BAE}, {'C', 0x3923}, {'D', 0x6B6E},
    {'E', 0x79A7}, {'F', 0x79A4}, {'G', 0x396B}, {'H', 0x5BED},
    {'I', 0x7497}, {'J', 0x126A}, {'K', 0x5BAD}, {'L', 0x4927},
    {'M', 0x5F6D}, {'N', 0x5DDD}, {'O', 0x2B6A}, {'P', 0x6BA4},
    {'Q', 0x2B51}, {'R', 0x6BAD}, {'S', 0x388E}, {'T', 0x7492},
    {'U', 0x5B6F}, {'V', 0x5B6A}, {'W', 0x5B7D}, {'X', 0x5AAD},
    {'Y', 0x5A92}, {'Z', 0x72A7},
    {'-', 0x01C0}, {'!', 0x2482}, {'/', 0x12A4}, {'+', 0x5D0},
    {':', 0x0410},
    {0, 0}
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    int r, col, i, j;
    const struct glyph *g;
    for (; *s; s++) {
        unsigned int mask = 0x4000;
        g = font;
        while (g->ch && g->ch != *s) g++;
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++) {
                if (g->bits & mask)
                    for (i = 0; i < scale; i++)
                        for (j = 0; j < scale; j++)
                            plot(x + col * scale + j,
                                 y + r * scale + i, c);
                mask >>= 1;
            }
        x += 4 * scale;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((SCR_W - ((int)strlen(s) * 4 - 1) * scale) >> 1,
              y, s, c, scale);
}

/* buf[8]: placar de 6 digitos nao estoura (defeito conhecido
 * do sccz80 com buffer pequeno) */
static void draw_num(int x, int y, int value, int digits,
                     unsigned char c, int scale)
{
    char buf[8];
    int i;
    if (value < 0) value = 0;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, scale);
}

/* som AY: escrita direta, mixer 0x5C (IOA saida, IOB entrada) */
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

static void ay_init(void)
{
    int i;
    ay_write(7, AY_MIXER);
    for (i = 0; i < 3; i++)
        ay_tone(i, 0, 0);
    ay_write(6, 16); ay_write(10, 0);
    sfx_frames = 0;
}

/* entrada: matriz direta pelo AY-3-8910.
 * Y1 (0xFD): A=01 I/joy-cima=02 Q/joy-baixo=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08
 * No modo teclado Q = acelerar e A = frear; no modo joystick
 * o mesmo ponto de Q e o "baixo" (frear) e I e o "cima"
 * (acelerar). */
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
    next_frame += 12;                   /* ~30 fps */
    if ((int)(ticks - next_frame) > 12)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0)
        ;
}

/* ---------------- som de efeitos (original) ----------------
 * Canal A: efeitos. Canal B: motor (altura pela rotacao da
 * marcha). Ruido no canal C: batida e acostamento. */
static const unsigned char sfx_total[6] = { 0, 7, 7, 26, 42, 60 };

static void sfx_start(int kind)
{
    int k = kind;
    sfx_kind = kind;
    sfx_frames = sfx_total[k];
}

static int engine_period(int speed, int gear);

static void sfx_tick(int dt, int speed, int gear, int rumble)
{
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else if (sfx_kind == 4) {
            static const int notes[6] = { 255, 191, 152, 127, 95, 76 };
            int idx = (42 - sfx_frames) / 7;
            if (idx > 5) idx = 5;
            ay_tone(0, notes[idx], 11);
        } else if (sfx_kind == 5) {
            static const int notes_down[6] = { 152, 191, 255, 320, 420, 560 };
            int idx = (60 - sfx_frames) / 10;
            if (idx > 5) idx = 5;
            ay_tone(0, notes_down[idx], 11);
        } else {
            static const int base[6] = { 0, 300, 160, 420, 0, 0 };
            static const signed char slope[6] =
                { 0, -28, 26, 12, 0, 0 };
            int k = sfx_kind;
            ay_tone(0, base[k] + slope[k] * (sfx_total[k] - sfx_frames),
                    10);
        }
    }
    /* motor: so com o carro em jogo (speed >= 0) */
    if (speed >= 0)
        ay_tone(1, engine_period(speed, gear), 6);
    else
        ay_tone(1, 0, 0);
    ay_write(6, 12);
    ay_write(10, (sfx_frames > 0 && sfx_kind == 3) ? 13 :
                 (rumble ? 5 : 0));
}

/* ---------------- estado do jogo ----------------
 * dist_fp: distancia na pista atual, em 1/16 de metro.
 * car_lat_fp: posicao lateral do carro, em 1/16 de unidade
 * (a pista tem 200 unidades de largura). speed_fp: km/h em
 * 1/16. Os inteiros expostos (speed_kmh etc.) sao espelhos
 * para o painel e para o smoke test. */
static const signed char sin64[64] = {
    0,6,12,19,24,30,36,41,
    45,49,53,56,59,61,63,64,
    64,64,63,61,59,56,53,49,
    45,41,36,30,24,19,12,6,
    0,-6,-12,-19,-24,-30,-36,-41,
    -45,-49,-53,-56,-59,-61,-63,-64,
    -64,-64,-63,-61,-59,-56,-53,-49,
    -45,-41,-36,-30,-24,-19,-12,-6
};

int score, hi_score;            /* pontos */
int track_no;                   /* pista atual, 1.. */
int speed_kmh, gear;            /* 1..4 */
int dist_m, goal_m;             /* distancia na pista / meta */
int time_left;                  /* passos de 1/30 s restantes */
int time_left_s;
int crashes, offroad;
int car_lat;                    /* unidades */
int road_center;                /* centro da pista no carro */
int post_lat_next;              /* lateral do poste direito a frente */
int frames_rendered;

static int dist_fp, car_lat_fp, speed_fp;
static int amp1, amp2;          /* amplitudes atuais da curva */
static int amp1_tgt, amp2_tgt;  /* alvo pela pista */
static int amp_timer;
static int shake, banner_timer, banner_code;
static int steer_vis;           /* -2..2, para o volante */
static int prev_input, hud_dirty, frame_no, msg_code;
static int last_score_m;        /* ultimo metro pontuado */
static int next_post_m;         /* proxima linha de postes */
static unsigned int rng_state;

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 = (unsigned char)score;
    *(volatile unsigned char *)0x0124 = (unsigned char)track_no;
}

/* seno interpolado: fase em 1/32 de entrada da tabela */
static int sin_interp(int phase32)
{
    int idx = (phase32 >> 5) & 63;
    int idx2 = (idx + 1) & 63;
    int frac = phase32 & 31;
    int a = sin64[idx];
    int b = sin64[idx2];
    return a + ((b - a) * frac >> 5);
}

/* centro da pista a dist metros do inicio da partida (a
 * distancia total nao zera entre pistas: a estrada continua,
 * so fica mais sinuosa). Dois senos: periodo ~2048 m e
 * ~1024 m. */
static int total_m;             /* distancia total da partida */
static int base_m;              /* total_m no inicio da pista */
/* centro da pista tabelado a cada 8 m (periodo 2048 m):
 * center_at vira uma leitura, sem seno nem multiplicacao no
 * quadro; a tabela e refeita quando a sinuosidade muda */
static int center_tab[256];
static int center_tab_amp1, center_tab_amp2;
static void rebuild_center_tab(void)
{
    int i;
    for (i = 0; i < 256; i++) {
        int s_m = i << 3;
        int v1 = sin_interp(s_m);
        int v2 = sin_interp(s_m * 2 + 512);
        center_tab[i] = (v1 * amp1 >> 6) + (v2 * amp2 >> 6);
    }
    center_tab_amp1 = amp1;
    center_tab_amp2 = amp2;
}
static int center_at(int s_m)
{
    return center_tab[(s_m >> 3) & 255];
}

/* faixas das marchas: [minima util, teto] em km/h */
static const unsigned char gear_lo[4] = { 0, 32, 72, 112 };
static const unsigned char gear_hi[4] = { 52, 96, 146, 205 };
static const unsigned char gear_acc[4] = { 16, 12, 9, 6 }; /* km/h*16 por passo */

static const unsigned int gear_period_k[4] = { 369, 300, 259, 206 };
static int engine_period(int speed, int g)
{
    int gi = g - 1;
    int diff = speed - gear_lo[gi];
    int period;
    if (diff < 0) diff = 0;
    if (diff > gear_hi[gi] - gear_lo[gi] + 10)
        diff = gear_hi[gi] - gear_lo[gi] + 10;
    period = 400 - (diff * (int)gear_period_k[gi] >> 6);
    if (period < 58) period = 58;
    return period;
}

static void setup_track(int n)
{
    track_no = n;
    goal_m = 1800 + (n - 1) * 400;
    if (goal_m > 4200) goal_m = 4200;
    amp1_tgt = 55 + n * 18;
    if (amp1_tgt > 165) amp1_tgt = 165;
    amp2_tgt = 24 + n * 10;
    if (amp2_tgt > 85) amp2_tgt = 85;
    dist_fp = 0;
    dist_m = 0;
    if (total_m > 12000)
        total_m -= 8192;    /* multiplo do periodo: mesma estrada */
    base_m = total_m;
    last_score_m = 0;
    banner_code = n;
    banner_timer = 75;                  /* ~2,5 s */
    hud_dirty = 1;
}

/* ---------------- logica (passos de ~1/30 s) ---------------- */
static void step_game(int input)
{
    int gi, cap, acc, ds_fp, steer;
    int fire_edge = 0;

    if (input & MOVE_FIRE) {
        if (!(prev_input & MOVE_FIRE)) fire_edge = 1;
    }
    prev_input = input;

    /* cambio: fogo sobe; freio+fogo desce */
    if (fire_edge) {
        if (input & MOVE_DOWN) {
            if (gear > 1) {
                gear--;
                sfx_start(2);
                hud_dirty = 1;
            }
        } else if (gear < 4) {
            gear++;
            sfx_start(1);
            hud_dirty = 1;
        }
    }

    gi = gear - 1;
    cap = gear_hi[gi];
    if (input & MOVE_UP) {
        /* aceleracao da marcha, fraca se engatada cedo demais
         * e minguando perto do teto (limitador de giro) */
        acc = gear_acc[gi];
        if (speed_kmh < gear_lo[gi])
            acc = (acc >> 2) + 1;
        if (speed_kmh > cap - 14)
            acc >>= 2;
        if (speed_kmh < cap)
            speed_fp += acc;
    } else if (input & MOVE_DOWN) {
        speed_fp -= 31;                 /* freio forte */
    } else {
        speed_fp -= 3 + (speed_kmh >> 4);
    }
    if (speed_kmh > cap + 6)
        speed_fp -= 18;                 /* freio motor */
    if (offroad && speed_kmh > 62)
        speed_fp -= 21;                 /* acostamento segura */
    if (speed_fp < 0) speed_fp = 0;
    if (speed_fp > 212 * 16) speed_fp = 212 * 16;
    speed_kmh = speed_fp >> 4;

    /* direcao: a velocidade lateral cresce com a velocidade;
     * parado, o volante nao vira o carro */
    steer = 0;
    if (input & MOVE_LEFT) steer = -1;
    if (input & MOVE_RIGHT) steer = 1;
    steer_vis = steer * 2;
    if (steer != 0 && speed_kmh > 4) {
        int lat_rate = 14 + speed_kmh;  /* unidades/s, teto ~219 */
        if (lat_rate > 150) lat_rate = 150;
        car_lat_fp += steer * (lat_rate * 137 >> 8);
    }
    car_lat = car_lat_fp >> 4;

    /* avanco: km/h -> m por passo, em 1/16 de metro */
    ds_fp = speed_kmh * 38 >> 8;    /* (v/3,6)/30*16 */
    dist_fp += ds_fp;
    dist_m = dist_fp >> 4;
    total_m = base_m + dist_m;
    if (dist_m - last_score_m >= 10) {
        score += (dist_m - last_score_m) / 10;
        last_score_m = dist_m - (dist_m % 10);
        mirror_score();
    }

    road_center = center_at(total_m);
    /* nao deixa o carro se perder no escuro */
    if (car_lat > road_center + 270) {
        car_lat = road_center + 270;
        car_lat_fp = car_lat << 4;
    }
    if (car_lat < road_center - 270) {
        car_lat = road_center - 270;
        car_lat_fp = car_lat << 4;
    }
    offroad = iabs(car_lat - road_center) > ROAD_HALF;

    /* poste a frente e batida ao cruzar a linha dos postes */
    {
        int c = center_at(next_post_m);
        post_lat_next = c + POST_LAT;
        if (total_m >= next_post_m) {
            int crossed = next_post_m;
            int cc = c;
            next_post_m += POST_EVERY;
            if (speed_kmh > 18) {
            int dl = iabs(car_lat - (cc - POST_LAT));
            int dr = iabs(car_lat - (cc + POST_LAT));
            if (dl < 13 || dr < 13) {
                crashes++;
                speed_fp = speed_fp / 3;
                speed_kmh = speed_fp >> 4;
                gear = 1;
                shake = 16;
                time_left -= 60;        /* -2 s de penalidade */
                if (time_left < 0) time_left = 0;
                banner_code = -1;       /* BATEU NO POSTE! */
                banner_timer = 45;
                sfx_start(3);
                hud_dirty = 1;
            }
            }
        }
    }

    /* a sinuosidade alcanca o alvo devagar, sem salto da pista */
    if (++amp_timer >= 12) {
        amp_timer = 0;
        if (amp1 < amp1_tgt) amp1++;
        if (amp2 < amp2_tgt) amp2++;
        if (amp1 - center_tab_amp1 >= 6 ||
            amp2 - center_tab_amp2 >= 6)
            rebuild_center_tab();
    }

    if (shake > 0) shake--;
    if (banner_timer > 0) banner_timer--;

    /* relogio e fim de pista */
    if (time_left > 0) time_left--;
    if (dist_m >= goal_m) {
        int bonus = time_left_s * 20;
        score += bonus;
        sfx_start(4);
        setup_track(track_no + 1);
        time_left = (58 + track_no * 2) * 30;
        if (time_left > 75 * 30) time_left = 75 * 30;
        mirror_score();
        hud_dirty = 1;
    }
}

/* ---------------- desenho da cena ----------------
 * Lista de segmentos em XOR: apaga a anterior, desenha a nova. */
#define MAX_SEG 128
struct seg { unsigned char x0, y0, x1, y1, kind; };
static struct seg seg_list[MAX_SEG];
static int seg_n;

static void add_seg(int x0, int y0, int x1, int y1)
{
    struct seg *s;
    if (seg_n >= MAX_SEG) return;
    if ((x0 < -16 && x1 < -16) || (x0 > 272 && x1 > 272)) return;
    if ((y0 < VIEW_TOP && y1 < VIEW_TOP) ||
        (y0 > DASH_Y + 31 && y1 > DASH_Y + 31))
        return;
    s = &seg_list[seg_n++];
    s->x0 = (unsigned char)(x0 < 0 ? 0 : (x0 > 255 ? 255 : x0));
    s->y0 = (unsigned char)(y0 < VIEW_TOP ? VIEW_TOP :
                            (y0 > 191 ? 191 : y0));
    s->x1 = (unsigned char)(x1 < 0 ? 0 : (x1 > 255 ? 255 : x1));
    s->y1 = (unsigned char)(y1 < VIEW_TOP ? VIEW_TOP :
                            (y1 > 191 ? 191 : y1));
    s->kind = 0;
}

static void add_vline(int x, int y_top, int y_bottom)
{
    struct seg *s;
    if (seg_n >= MAX_SEG || x < 0 || x > 255) return;
    if (y_top < VIEW_TOP) y_top = VIEW_TOP;
    if (y_bottom > DASH_Y - 1) y_bottom = DASH_Y - 1;
    if (y_bottom < y_top) return;
    s = &seg_list[seg_n++];
    s->x0 = (unsigned char)x;
    s->y0 = (unsigned char)y_top;
    s->x1 = (unsigned char)x;
    s->y1 = (unsigned char)y_bottom;
    s->kind = 1;
}

static void add_hline(int x0, int x1, int y)
{
    struct seg *s;
    if (seg_n >= MAX_SEG || y < VIEW_TOP || y > DASH_Y - 1) return;
    if (x1 < 0 || x0 > 255) return;
    if (x0 < 0) x0 = 0;
    if (x1 > 255) x1 = 255;
    s = &seg_list[seg_n++];
    s->x0 = (unsigned char)x0;
    s->y0 = (unsigned char)y;
    s->x1 = (unsigned char)x1;
    s->y1 = (unsigned char)y;
    s->kind = 2;
}

/* linha diagonal aproximada por degraus de hline/vline em
 * assembly: o DDA generico custava ~320 ciclos/pixel e era
 * o gargalo do quadro (morros, capo e volante) */
static void add_step_line(int x0, int y0, int x1, int y1)
{
    int dx = x1 - x0, dy = y1 - y0;
    int adx = iabs(dx), ady = iabs(dy);
    int n, i, x_fp, y_fp, dx_fp, dy_fp, x_prev, y_prev;
    if (adx >= ady) {
        n = (adx >> 3) + 1;
        dx_fp = (dx << 4) / n;
        dy_fp = (dy << 4) / n;
        x_fp = x0 << 4;
        y_fp = y0 << 4;
        x_prev = x0;
        for (i = 0; i < n; i++) {
            int xe;
            x_fp += dx_fp;
            xe = x_fp >> 4;
            if (xe >= x_prev) add_hline(x_prev, xe, y_fp >> 4);
            else add_hline(xe, x_prev, y_fp >> 4);
            x_prev = xe;
            y_fp += dy_fp;
        }
    } else {
        n = (ady >> 3) + 1;
        dx_fp = (dx << 4) / n;
        dy_fp = (dy << 4) / n;
        x_fp = x0 << 4;
        y_fp = y0 << 4;
        y_prev = y0;
        for (i = 0; i < n; i++) {
            int ye;
            y_fp += dy_fp;
            ye = y_fp >> 4;
            if (ye >= y_prev) add_vline(x_fp >> 4, y_prev, ye);
            else add_vline(x_fp >> 4, ye, y_prev);
            y_prev = ye;
            x_fp += dx_fp;
        }
    }
}

/* haste vertical e topo horizontal dos postes em assembly,
 * sempre XOR (apagar = redesenhar): muito mais barato que o
 * DDA generico, que era o gargalo do quadro */
static void draw_vline(int x, int y_top, int y_bottom);
#asm
_draw_vline:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; y_bottom
    ld (vl_yb),a
    ld a,(ix+6)         ; y_top
    ld (vl_yt),a
    ld l,a
    ld h,0
    ld a,(ix+8)         ; x
    ld (vl_x),a
    pop ix
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(vl_x)
    srl a
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld a,(vl_x)
    and 7
    ld b,a
    ld a,$80
    inc b
vl_sh:
    dec b
    jr z,vl_msk
    srl a
    jr vl_sh
vl_msk:
    ld b,a
    ld a,(vl_yb)
    ld c,a
    ld a,(vl_yt)
    ld d,a
    ld a,c
    sub d
    inc a
    ld c,a              ; c = numero de linhas
vl_loop:
    ld a,b
    xor (hl)
    ld (hl),a
    ld de,32
    add hl,de
    dec c
    jr nz,vl_loop
    ret
vl_x: db 0
vl_yb: db 0
vl_yt: db 0
#endasm

static void draw_hline(int x0, int x1, int y);
#asm
_draw_hline:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; y
    ld l,a
    ld h,0
    ld a,(ix+6)         ; x1
    ld (hl_x1),a
    ld a,(ix+8)         ; x0
    ld (hl_x),a
    pop ix
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(hl_x)
    srl a
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld a,(hl_x)
    and 7
    ld b,a
    ld a,$80
    inc b
hl_sh:
    dec b
    jr z,hl_msk
    srl a
    jr hl_sh
hl_msk:
    ld b,a
    ld a,(hl_x1)
    ld c,a
    ld a,(hl_x)
    ld d,a
    ld a,c
    sub d
    inc a
    ld c,a              ; c = numero de pixels
hl_loop:
    ld a,b
    xor (hl)
    ld (hl),a
    srl b
    jr nz,hl_next
    ld b,$80
    inc hl
hl_next:
    dec c
    jr nz,hl_loop
    ret
hl_x: db 0
hl_x1: db 0
#endasm

static void draw_segs(void)
{
    struct seg *p = seg_list;
    struct seg *end = seg_list + seg_n;
    line_c = 2;
    while (p < end) {
        if (p->kind == 1)
            draw_vline(p->x0, p->y0, p->y1);
        else if (p->kind == 2)
            draw_hline(p->x0, p->x1, p->y0);
        else
            draw_line(p->x0, p->y0, p->x1, p->y1);
        p++;
    }
}

/* um poste refletor: haste vertical com topo largo; perto,
 * ganha largura (varias hastes) */
static void draw_post(int cx, int y_base, int h, int w)
{
    if (h < 2) h = 2;
    if (w == 0) {
        add_vline(cx, y_base - h, y_base);
    } else {
        add_vline(cx - w, y_base - h, y_base);
        add_vline(cx + w, y_base - h, y_base);
    }
    add_hline(cx - w - 1, cx + w + 1, y_base - h);
    if (h > 22)
        add_hline(cx - w - 1, cx + w + 1, y_base - h + 3);
}

static const unsigned char star_x[18] = {
    12, 38, 61, 87, 104, 129, 151, 176, 198, 221, 240, 26,
    73, 118, 164, 209, 46, 190
};
static const unsigned char star_y[18] = {
    36, 52, 41, 63, 47, 38, 58, 44, 66, 50, 39, 71,
    33, 69, 35, 61, 59, 72
};
static const unsigned char q_tab[76] = {
    73, 56, 46, 39, 34, 30, 26, 24, 22, 20, 18, 17, 16, 15, 14, 13, 13, 12, 11, 11, 10, 10, 10, 9, 9, 8, 8, 8, 8, 7, 7, 7, 7, 7, 6, 6, 6, 6, 6, 6, 5, 5, 5, 5, 5, 5, 5, 5, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3
};
static const unsigned char peaks[16] = {
    5, 12, 19, 9, 3, 14, 21, 10, 6, 16, 8, 20, 7, 13, 17, 5
};

static int view_ox;             /* deslocamento da tremida */
static int show_cockpit;        /* capo/volante: so no jogo */

/* estrelas e lua: estaticos, desenhados uma vez por tela
 * (fora da lista XOR, para nao custar quadro a quadro) */
static void draw_sky(void)
{
    int i;
    for (i = 0; i < 18; i++)
        plot(star_x[i], star_y[i], 1);
    line_c = 1;
    draw_line(210, 44, 222, 44);
    draw_line(208, 48, 224, 48);
    draw_line(208, 52, 224, 52);
    draw_line(210, 56, 222, 56);
}

static void build_scene(void)
{
    int i, k, px, py, sx, sy;
    int shift = (car_lat >> 5) + view_ox;
    /* morros no horizonte, com paralaxe lateral */
    px = -8;
    py = HORIZON - peaks[((total_m >> 6) + 15) & 15];
    for (i = 0; i <= 6; i++) {
        sx = i * 42 - ((total_m >> 4) & 31) - shift;
        sy = HORIZON - peaks[((total_m >> 6) + i) & 15];
        add_step_line(px, py, sx, sy);
        px = sx;
        py = sy;
    }
    /* postes: pares a cada 25 m, ate ~320 m a frente. A
     * projecao usa d+12 para o poste proximo nao explodir. */
    {
        int first = (total_m / POST_EVERY) * POST_EVERY;
        for (k = 0; k < 12; k++) {
            int post_s = first + k * POST_EVERY;
            int d = post_s - total_m;
            int c, y_base, h, w, xl, xr;
            if (d < 3) continue;
            if (d > 290) break;
            c = center_at(post_s);
            {
                int q = q_tab[d >> 2];
                y_base = HORIZON + (462 * q >> 8);
                if (y_base > DASH_Y - 1) y_base = DASH_Y - 1;
                h = 237 * q >> 8;
                if (h > 44) h = 44;
                w = 47 * q >> 8;
                if (w > 3) w = 3;
                {
                    int vl = (c - POST_LAT - car_lat) * q >> 6;
                    int vr = (c + POST_LAT - car_lat) * q >> 6;
                    xl = 128 + view_ox + vl + (vl >> 1) + (vl >> 3);
                    xr = 128 + view_ox + vr + (vr >> 1) + (vr >> 3);
                }
            }
            draw_post(xl, y_base, h, w);
            draw_post(xr, y_base, h, w);
        }
    }
    if (!show_cockpit) return;
    /* capo do carro */
    sx = 128 + view_ox - steer_vis * 2;
    add_step_line(sx - 62, DASH_Y - 1, sx - 34, DASH_Y - 13);
    add_hline(sx - 34, sx + 34, DASH_Y - 13);
    add_step_line(sx + 34, DASH_Y - 13, sx + 62, DASH_Y - 1);
    add_step_line(sx - 20, DASH_Y - 13, sx - 14, DASH_Y - 1);
    add_step_line(sx + 20, DASH_Y - 13, sx + 14, DASH_Y - 1);
    /* volante no painel, virando com a direcao */
    {
        int wx = 128 + steer_vis * 7, wy = DASH_Y + 17, r = 13;
        static const signed char circ[16] = {
            13,0, 9,-9, 0,-13, -9,-9, -13,0, -9,9, 0,13, 9,9
        };
        for (i = 0; i < 8; i++) {
            int j = (i + 1) & 7;
            int a = i * 2, b = j * 2;
            add_step_line(wx + circ[a], wy + circ[a + 1],
                          wx + circ[b], wy + circ[b + 1]);
        }
        add_hline(wx - r, wx + r, wy);
        add_step_line(wx, wy, wx + steer_vis * 4, wy + r);
    }
}

/* painel: rotulos e molduras uma vez; depois so os campos
 * que mudaram (redesenhar tudo a cada quadro derrubava o
 * ritmo para menos de 1 quadro/s no smoke) */
static int hud_speed, hud_time, hud_dist, hud_score, hud_gear,
           hud_track, hud_blink;

static void draw_gear_boxes(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        int x = 168 + i * 20;
        line_c = 1;
        draw_line(x, DASH_Y + 12, x + 15, DASH_Y + 12);
        draw_line(x + 15, DASH_Y + 12, x + 15, DASH_Y + 24);
        draw_line(x + 15, DASH_Y + 24, x, DASH_Y + 24);
        draw_line(x, DASH_Y + 24, x, DASH_Y + 12);
        rect_fill(x + 1, DASH_Y + 13, 14, 11, gear == i + 1);
        draw_num(x + 6, DASH_Y + 15, i + 1, 1,
                 (unsigned char)(gear == i + 1 ? 0 : 1), 1);
    }
}

static void draw_hud_static(void)
{
    draw_text(2, 2, "PISTA", 1, 1);
    draw_text(48, 2, "TEMPO", 1, 1);
    draw_text(104, 2, "DIST", 1, 1);
    draw_text(142, 2, "/", 1, 1);
    draw_text(176, 2, "PONTOS", 1, 1);
    draw_text(4, DASH_Y + 3, "VEL KM/H", 1, 1);
    draw_text(168, DASH_Y + 3, "MARCHA", 1, 1);
    line_c = 1;
    draw_line(44, DASH_Y + 13, 100, DASH_Y + 13);
    draw_line(44, DASH_Y + 19, 100, DASH_Y + 19);
    draw_line(44, DASH_Y + 13, 44, DASH_Y + 19);
    draw_line(100, DASH_Y + 13, 100, DASH_Y + 19);
    hud_speed = hud_time = hud_dist = hud_score = -1;
    hud_gear = hud_track = -1;
    hud_blink = -1;
}

static void update_hud(void)
{
    if (hud_track != track_no) {
        rect_fill(24, 2, 16, 7, 0);
        draw_num(24, 2, track_no, 2, 1, 1);
        rect_fill(144, 2, 24, 7, 0);
        draw_text(142, 2, "/", 1, 1);
        draw_num(148, 2, goal_m, 4, 1, 1);
        hud_track = track_no;
    }
    if (hud_time != time_left_s) {
        rect_fill(72, 2, 24, 12, 0);
        draw_num(72, 2, time_left_s, 2, 1, 2);
        hud_time = time_left_s;
    }
    if (time_left_s <= 10) {
        int blink = (frame_no >> 3) & 1;
        if (blink != hud_blink) {
            hud_blink = blink;
            rect_fill(48, 12, 48, 7, 0);
            if (blink) draw_text(48, 12, "TEMPO!", 1, 1);
        }
    } else if (hud_blink != -1) {
        hud_blink = -1;
        rect_fill(48, 12, 48, 7, 0);
    }
    if (hud_dist / 10 != dist_m / 10) {
        rect_fill(120, 2, 24, 7, 0);
        draw_num(124, 2, dist_m, 4, 1, 1);
        draw_text(142, 2, "/", 1, 1);
        hud_dist = dist_m;
    }
    if (hud_score != score) {
        rect_fill(200, 2, 32, 7, 0);
        draw_num(204, 2, score, 6, 1, 1);
        hud_score = score;
    }
    if (hud_speed != speed_kmh && (frame_no & 1) == 0) {
        rect_fill(4, DASH_Y + 12, 32, 12, 0);
        draw_num(4, DASH_Y + 12, speed_kmh, 3, 1, 2);
        rect_fill(45, DASH_Y + 14, 54, 5, 0);
        rect_fill(45, DASH_Y + 14, speed_kmh * 54 / 212, 5, 1);
        hud_speed = speed_kmh;
    }
    if (hud_gear != gear) {
        draw_gear_boxes();
        hud_gear = gear;
    }
    hud_dirty = 0;
}

static void draw_message(void)
{
    int code = 0;
    const char *txt = "";
    if (banner_timer > 0) {
        if (banner_code < 0) {
            code = 90;
            txt = "BATEU NO POSTE! -2S";
        } else {
            code = banner_code;
            txt = "PISTA NOVA - MAIS CURVAS!";
        }
    } else if (offroad && speed_kmh > 10) {
        code = 80 + ((frame_no >> 3) & 1) * 10;
        txt = (frame_no & 8) ? "FORA DA PISTA!" : "";
    }
    if (code != msg_code) {
        msg_code = code;
        rect_fill(24, DASH_Y - 24, 208, 9, 0);
        if (txt[0]) draw_text_c(DASH_Y - 22, txt, 1, 1);
    }
}

static void render(void)
{
    view_ox = 0;
    if (shake > 0) view_ox = (frame_no & 1) ? 3 : -3;
    else if (offroad && speed_kmh > 30)
        view_ox = (frame_no & 1) ? 1 : -1;
    draw_segs();                /* apaga a cena anterior (XOR) */
    seg_n = 0;
    build_scene();
    draw_segs();                /* desenha a cena nova (XOR) */
    draw_message();
    update_hud();
    frames_rendered++;
}

static int play_game(void)
{
    unsigned int last_ticks;
    total_m = 0;
    next_post_m = POST_EVERY;
    dist_fp = 0;
    speed_fp = 0;
    speed_kmh = 0;
    gear = 1;
    crashes = 0;
    offroad = 0;
    shake = 0;
    steer_vis = 0;
    prev_input = 0;
    amp1 = 40;
    amp2 = 16;
    amp_timer = 0;
    setup_track(1);
    amp1 = amp1_tgt;
    amp2 = amp2_tgt;
    rebuild_center_tab();
    car_lat = center_at(0);
    car_lat_fp = car_lat << 4;
    road_center = car_lat;
    time_left = 62 * 30;
    time_left_s = 62;
    msg_code = -1;
    memset((void *)0x8000, 0, 6144);
    seg_n = 0;
    hud_dirty = 1;
    line_c = 1;
    draw_line(0, VIEW_TOP - 2, 255, VIEW_TOP - 2);
    draw_line(0, DASH_Y, 255, DASH_Y);
    draw_hud_static();
    show_cockpit = 1;
    draw_sky();
    render();
    last_ticks = ticks;
    for (;;) {
        int input, dt, s;
        unsigned int now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 10) dt = 10;
        input = read_input();
        for (s = 0; s < dt; s++)
            step_game(input);
        frame_no++;
        time_left_s = (time_left + 29) / 30;
        render();
        sfx_tick(dt, speed_kmh, gear,
                 offroad && speed_kmh > 20);
        if (time_left <= 0)
            return 0;
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo ---------------- */
static void draw_title(void)
{
    memset((void *)0x8000, 0, 6144);
    seg_n = 0;
    draw_text_c(8, "NIGHT", 1, 4);
    draw_text_c(30, "DRIVER", 1, 4);
    draw_text_c(52, "MC-1000", 1, 2);
    /* estrada de postes com a mesma projecao do jogo */
    total_m = 400;
    amp1 = 110;
    amp2 = 50;
    rebuild_center_tab();
    car_lat = center_at(total_m);
    speed_kmh = 0;
    gear = 1;
    offroad = 0;
    shake = 0;
    steer_vis = 0;
    view_ox = 0;
    show_cockpit = 0;
    draw_sky();
    build_scene();
    draw_segs();
    seg_n = 0;
    draw_text_c(166, "SIGA OS POSTES NO ESCURO", 1, 1);
    draw_text_c(175, "O/P DIRECAO Q ACELERA A FREIA", 1, 1);
    draw_text_c(184, "M SOBE MARCHA - A+M DESCE", 1, 1);
    if (hi_score > 0) {
        draw_text(84, 70, "RECORDE", 1, 1);
        draw_num(116, 70, hi_score, 6, 1, 1);
    }
}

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
    draw_text_c(146, "MARCELO COELHO SILVA", 1, 1);
    blink_wait(155, "M TECLADO - FOGO JOYSTICK");
    control_joystick_mode = input_fire_joy && !input_fire_key;
    rng_state ^= (unsigned int)ticks;
    ay_init();
}

static void game_over_screen(void)
{
    int i;
    sfx_start(5);
    for (i = 0; i < 66; i++) {
        frame_wait();
        sfx_tick(1, -1, 1, 0);
    }
    ay_init();
    rect_fill(40, 46, 176, 84, 0);
    line_c = 1;
    draw_line(40, 46, 215, 46);
    draw_line(215, 46, 215, 129);
    draw_line(215, 129, 40, 129);
    draw_line(40, 129, 40, 46);
    draw_text_c(54, "TEMPO ESGOTADO", 1, 2);
    draw_text_c(70, "FIM DE JOGO", 1, 2);
    draw_text(76, 88, "PISTA", 1, 1);
    draw_num(100, 88, track_no, 2, 1, 1);
    draw_text(76, 97, "BATIDAS", 1, 1);
    draw_num(108, 97, crashes, 2, 1, 1);
    draw_text(76, 106, "PONTOS", 1, 1);
    draw_num(104, 106, score, 6, 1, 1);
    draw_text(76, 115, "RECORDE", 1, 1);
    draw_num(108, 115, hi_score, 6, 1, 1);
    blink_wait(121, "FOGO VOLTA");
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
    rng_state = 0x4E44;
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
        mirror_score();
        play_game();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

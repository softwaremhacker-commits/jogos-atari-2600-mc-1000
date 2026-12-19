/*
 * STAR WARS: THE ARCADE GAME MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica do cartucho de
 * Atari 2600 (Parker Bros., catalogo Top 100 do conjunto
 * MC 1000 Software): o ataque em tres fases - cacas TIE no
 * espaco, torres e passagens na superficie e a trincheira
 * com barreiras e o orificio de exaustao para o tiro final.
 * Codigo, desenhos e sons sao originais; nenhum codigo,
 * grafico ou som do cartucho nem arte do filme foi copiado.
 *
 * Motor no padrao do conjunto (Battlezone/Beamrider MC-1000):
 * modo de jogo (gaming mode, regra do Marcelo) com
 * -subtype=gaming/TLOAD, pagina 0x0100-0x01FF reinicializada,
 * placar espelhado em MC_SCOREA/MC_SCOREB, IRQ da ROM nao
 * encadeada, IRQ propria de 368 Hz so contando ticks, matriz
 * do teclado/joystick lida direto pelo AY-3-8910 (reg7
 * reescrito a cada varredura) e temporizacao compensada por
 * dt (passos de ~1/30 s, ate 10 por quadro). Desenho
 * incremental: a cena e uma lista de segmentos em XOR - a
 * cada quadro a lista anterior e redesenhada para apagar e a
 * nova e desenhada, nunca a tela toda; HUD so quando muda.
 *
 * VIDEO: RG6/HGR do MC6847 - 256x192, 2 cores, 1 bit por
 * pixel, VRAM direta em 0x8000 (32 bytes por linha, 6 KB),
 * porta 0x80 = 0x9E (CSS=1: branco sobre preto). Escolhido
 * porque o jogo e, na origem, vetorial em primeira pessoa:
 * a resolucao horizontal de 256 (contra 128 do CG6) da mira,
 * cacas, torres e trincheira legiveis a distancia e linhas
 * finas de perspectiva. Custo declarado: so 2 cores.
 *
 * Controles (quem comeca escolhe o modo, pois Q e o mesmo
 * ponto eletrico do "baixo" do joystick 1): as direcoes
 * movem a mira pela tela, fogo atira onde a mira esta.
 * Teclado: O/P esquerda/direita, Q cima, A baixo, M/espaco
 * atira. Joystick: direcoes + fogo.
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
#define SCR_H    192
#define VIEW_TOP 28
#define CX       128
#define CY       110
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;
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



static int iabs(int v) { return v < 0 ? -v : v; }

/* retangulo cheio por bytes inteiros da VRAM (memset por
 * linha): as bordas arredondam para o byte, o que basta para
 * apagar HUD/radar/mensagem (a moldura e redesenhada depois) */
static void rect_fill(int x, int y, int w, int h, unsigned char c)
{
    int x0 = x >> 3, n = ((x + w - 1) >> 3) - x0 + 1, i;
    for (i = 0; i < h; i++)
        memset((void *)(0x8000 + (y + i) * 32 + x0), c ? 0xFF : 0, n);
}


/* linha de Bresenham (contornos da nave/asteroides/disco);
 * cor em line_c. Em assembly, com ponteiro/mascara da VRAM
 * avancando junto com x/y: a versao em C do sdcc gastava
 * ~0,5 s por quadro redesenhando os contornos. */
static unsigned char line_c;
/* linha DDA em assembly: passo no eixo maior, acumulador no
 * menor; cor em line_c (0 apaga, 1 desenha, 2 XOR pulando o
 * primeiro pixel, para vertices nao se cancelarem). Os
 * chamadores recortam os extremos para a tela. Registradores:
 * HL=VRAM, B=mascara, C=cor; sombra: DE'=acumulador,
 * HL'=eixo maior, B'=eixo menor, C'=pontos restantes. */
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
    {'I', 0x7497},
    {'J', 0x126A},
    {'K', 0x5BAD},
    {'L', 0x4927},
    {'M', 0x5F6D},
    {'N', 0x5DDD},
    {'O', 0x2B6A},
    {'P', 0x6BA4},
    {'R', 0x6BAD},
    {'S', 0x388E},
    {'T', 0x7492},
    {'U', 0x5B6F},
    {'V', 0x5B6A},
    {'Y', 0x5A92},
    {'H', 0x5BED},
    {'W', 0x5B7D},
    {'-', 0x01C0},
    {'!', 0x2482},
    {0, 0}
};

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    int r, col, i, j;
    const struct glyph *g;
    for (; *s; s++) {
        g = font;
        while (g->ch && g->ch != *s) g++;
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++)
                if (g->bits & (1 << (14 - r * 3 - col)))
                    for (i = 0; i < scale; i++)
                        for (j = 0; j < scale; j++)
                            plot(x + col * scale + j,
                                 y + r * scale + i, c);
        x += 4 * scale;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    draw_text((SCR_W - ((int)strlen(s) * 4 - 1) * scale) >> 1,
              y, s, c, scale);
}

static void draw_num(int x, int y, int value, int digits,
                     unsigned char c)
{
    char buf[10]; /* placar de 6 digitos + terminador, com folga */
    static const int pow10[6] = { 10000, 1000, 100, 10, 1, 0 };
    int i, p;
    if (value < 0) value = 0;
    p = 5 - digits;
    for (i = 0; i < digits; i++, p++) {
        int d = 0;
        while (value >= pow10[p]) {
            value -= pow10[p];
            d++;
        }
        buf[i] = (char)('0' + d);
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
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
 * No modo teclado Q = cima (avancar) e A = baixo (recuar);
 * no modo joystick o mesmo ponto de Q e o "baixo" (recuar)
 * e I e o "cima" (avancar). */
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
 * Canal A: efeitos. Ruido no canal C: explosoes e impacto. */
static const unsigned char sfx_total[8] = { 0, 7, 18, 30, 44, 60, 8, 14 };

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_total[kind];
}

static void sfx_tick(int dt)
{
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
            ay_write(10, 0);
        } else if (sfx_kind == 4 || sfx_kind == 5) {
            static const int notes[8] =
                { 255, 191, 152, 127, 95, 76, 64, 51 };
            int idx = (sfx_total[sfx_kind] - sfx_frames) >> 3;
            if (idx > 7) idx = 7;
            ay_tone(0, notes[idx], 11);
            ay_write(10, sfx_kind == 5 ? 9 : 0);
        } else {
            static const int base[8] =
                { 0, 90, 300, 160, 0, 0, 520, 200 };
            static const signed char slope[8] =
                { 0, 60, 12, 16, 0, 0, -45, -10 };
            ay_tone(0, base[sfx_kind] +
                    slope[sfx_kind] * (sfx_total[sfx_kind] - sfx_frames),
                    10);
            ay_write(6, 10);
            ay_write(10, (sfx_kind == 2 || sfx_kind == 3) ? 13 : 0);
        }
    }
}

/* ---------------- estado do jogo ----------------
 * Profundidade z: 240 = longe, 0 = junto do jogador. A escala
 * de perspectiva cresce quando z diminui. Posicoes do mundo
 * sao deslocamentos em relacao ao centro da vista. */
#define MAX_EN   4
#define MAX_BOLT 3
#define MAX_SEG  72

int score, hi_score;    /* em dezenas de pontos */
int shields, loop_no, phase, quota_left, barriers_left;
int kills, shots_fired, hits_taken, barriers_passed;
int cross_x, cross_y;
int port_active, port_z;
int gate_active, gate_z, gate_gap;
int bar_active, bar_z, bar_gap;   /* gap: 0 esq 1 dir 2 cima 3 baixo */
int frames_rendered;
int en_active[MAX_EN], en_kind[MAX_EN];   /* 1 caca 2 torre */
int en_sx[MAX_EN], en_sy[MAX_EN], en_r[MAX_EN], en_z[MAX_EN];

static int en_wx[MAX_EN], en_wy[MAX_EN], en_vx[MAX_EN];
static int en_fire[MAX_EN], en_weave[MAX_EN];
static int bo_active[MAX_BOLT], bo_x[MAX_BOLT], bo_y[MAX_BOLT];
static int bo_tx[MAX_BOLT], bo_ty[MAX_BOLT], bo_t[MAX_BOLT];
static int bo_sx[MAX_BOLT], bo_sy[MAX_BOLT], bo_r[MAX_BOLT];
static int state;               /* 0 jogando 1 faixa de fase */
static int banner_timer, spawn_timer, fire_cool, invuln;
static int tracer_timer, tracer_x, tracer_y;
static int expl_timer, expl_x, expl_y, expl_r;
static int hud_dirty, frame_no, msg_code, next_extra, step_no;
static int scroll;              /* avanco do cenario (grade) */
static unsigned int rng_state;

static unsigned int rnd(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (rng_state >> 8) & 0xFF;
}

static void mirror_score(void)
{
    *(volatile unsigned char *)0x0123 = (unsigned char)score;
    *(volatile unsigned char *)0x0124 = (unsigned char)hi_score;
}

static void add_score(int tens)
{
    score += tens;
    if (score > 32000) score = 32000;
    hud_dirty = 1;
    while (score >= next_extra) {
        next_extra += 1000;             /* escudo a cada 10.000 */
        if (shields < 9) {
            shields++;
            sfx_start(4);
        }
    }
    mirror_score();
}

/* escala de perspectiva: z=240 -> 3, z=0 -> 15 */
static int persp(int z)
{
    static const unsigned char tab[16] =
        { 15, 13, 11, 10, 9, 8, 7, 7, 6, 6, 5, 5, 4, 4, 4, 3 };
    if (z < 0) z = 0;
    if (z > 240) z = 240;
    return tab[z >> 4];
}

/* segmentos da cena: apaga os do quadro anterior, desenha os
 * novos (desenho incremental, nunca a tela toda) */
struct seg { unsigned char x0, y0, x1, y1; };
static struct seg seg_list[MAX_SEG];
static int seg_n;

static void add_seg(int x0, int y0, int x1, int y1)
{
    struct seg *s;
    if (seg_n >= MAX_SEG) return;
    if ((x0 < 0 && x1 < 0) || (x0 > 255 && x1 > 255)) return;
    if ((y0 < VIEW_TOP && y1 < VIEW_TOP) || (y0 > 191 && y1 > 191))
        return;
    s = &seg_list[seg_n++];
    s->x0 = (unsigned char)(x0 < 1 ? 1 : (x0 > 254 ? 254 : x0));
    s->y0 = (unsigned char)(y0 < VIEW_TOP + 1 ? VIEW_TOP + 1 :
                            (y0 > 190 ? 190 : y0));
    s->x1 = (unsigned char)(x1 < 1 ? 1 : (x1 > 254 ? 254 : x1));
    s->y1 = (unsigned char)(y1 < VIEW_TOP + 1 ? VIEW_TOP + 1 :
                            (y1 > 190 ? 190 : y1));
}

static void draw_segs(void)
{
    int i;
    line_c = 2;                 /* XOR: desenha ou apaga */
    for (i = 0; i < seg_n; i++)
        draw_line(seg_list[i].x0, seg_list[i].y0,
                  seg_list[i].x1, seg_list[i].y1);
}

static void add_rect(int x0, int y0, int x1, int y1)
{
    add_seg(x0, y0, x1, y0);
    add_seg(x1, y0, x1, y1);
    add_seg(x1, y1, x0, y1);
    add_seg(x0, y1, x0, y0);
}

/* octogono (bola do caca, orificio, explosao) */
static void add_oct(int cx, int cy, int r)
{
    int d = (r * 3) >> 3;
    add_seg(cx - d, cy - r, cx + d, cy - r);
    add_seg(cx + d, cy - r, cx + r, cy - d);
    add_seg(cx + r, cy - d, cx + r, cy + d);
    add_seg(cx + r, cy + d, cx + d, cy + r);
    add_seg(cx + d, cy + r, cx - d, cy + r);
    add_seg(cx - d, cy + r, cx - r, cy + d);
    add_seg(cx - r, cy + d, cx - r, cy - d);
    add_seg(cx - r, cy - d, cx - d, cy - r);
}

/* caca em arame: bola central e dois paineis hexagonais */
static void add_tie(int cx, int cy, int r)
{
    int pc = r - (r >> 3);      /* centro do painel */
    int pw = (r >> 2) + 2;      /* meia-largura do painel */
    int ph = r - (r >> 3);      /* meia-altura do painel */
    int s;
    if (r < 4) r = 4;
    add_oct(cx, cy, (r >> 2) + 1);
    for (s = -1; s <= 1; s += 2) {
        int px = cx + s * pc;
        add_seg(px - pw, cy - (ph >> 1), px, cy - ph);
        add_seg(px, cy - ph, px + pw, cy - (ph >> 1));
        add_seg(px + pw, cy - (ph >> 1), px + pw, cy + (ph >> 1));
        add_seg(px + pw, cy + (ph >> 1), px, cy + ph);
        add_seg(px, cy + ph, px - pw, cy + (ph >> 1));
        add_seg(px - pw, cy + (ph >> 1), px - pw, cy - (ph >> 1));
        add_seg(cx, cy, px, cy);        /* haste */
    }
}

/* torre da superficie: base, corpo e cupula com canhao */
static void add_tower(int cx, int base, int s)
{
    int hw = s + 2;             /* meia-largura */
    int h = s * 3 + 6;          /* altura */
    int top = base - h;
    add_rect(cx - hw, top + s, cx + hw, base);
    add_seg(cx - (hw >> 1), top + s, cx, top);
    add_seg(cx, top, cx + (hw >> 1), top + s);
    add_seg(cx, top, cx, top - (s >> 1) - 2);   /* canhao */
    add_seg(cx - hw, base - s, cx + hw, base - s);
}

/* ---------------- fases ---------------- */
static void clear_entities(void)
{
    int i;
    for (i = 0; i < MAX_EN; i++) en_active[i] = 0;
    for (i = 0; i < MAX_BOLT; i++) bo_active[i] = 0;
    gate_active = bar_active = port_active = 0;
    expl_timer = tracer_timer = 0;
}

static void draw_hud(void);

static void static_rect(int x0, int y0, int x1, int y1)
{
    line_c = 1;
    draw_line(x0, y0, x1, y0);
    draw_line(x1, y0, x1, y1);
    draw_line(x1, y1, x0, y1);
    draw_line(x0, y1, x0, y0);
}

static void start_phase(int p)
{
    phase = p;
    clear_entities();
    state = 1;
    banner_timer = 45;                  /* ~1,5 s de faixa */
    spawn_timer = 10;
    msg_code = -1;
    if (p == 1) quota_left = 6 + loop_no * 2;
    if (p == 2) quota_left = 5 + loop_no;
    if (p == 3) {
        barriers_left = 3 + loop_no;
        if (barriers_left > 9) barriers_left = 9;
    }
    memset((void *)0x8000, 0, 6144);
    seg_n = 0;
    hud_dirty = 1;
    draw_hud();
    static_rect(0, VIEW_TOP, 255, 191); /* moldura da janela */
    if (p == 2) {               /* superficie: horizonte e radiais */
        int i;
        draw_line(1, 116, 254, 116);
        for (i = -2; i <= 2; i++)
            draw_line(CX + i * 14, 116, CX + i * 62, 190);
        static_rect(206, 96, 238, 116);
    } else if (p == 3) {        /* trincheira: paredes e torres */
        static_rect(8, 36, 248, 188);
        static_rect(96, 84, 160, 140);
        draw_line(8, 36, 96, 84);
        draw_line(248, 36, 160, 84);
        draw_line(8, 188, 96, 140);
        draw_line(248, 188, 160, 140);
        static_rect(24, 52, 40, 72);
        static_rect(216, 150, 232, 170);
    }
}

static void shield_hit(void)
{
    if (invuln > 0 || shields <= 0) return;
    shields--;
    hits_taken++;
    invuln = 90;
    hud_dirty = 1;
    expl_x = cross_x;
    expl_y = cross_y;
    expl_r = 16;
    expl_timer = 22;
    sfx_start(3);
}

static void start_explosion(int x, int y, int r)
{
    expl_x = x;
    expl_y = y;
    expl_r = r;
    expl_timer = 26;
    sfx_start(2);
}

static int max_enemies(void)
{
    int m = 2;
    if (loop_no > 1) m++;
    if (loop_no > 3) m++;
    return m > MAX_EN ? MAX_EN : m;
}

static void spawn_enemy(void)
{
    int i;
    for (i = 0; i < MAX_EN; i++) {
        if (en_active[i]) continue;
        en_active[i] = 1;
        en_kind[i] = (phase == 1) ? 1 : 2;
        en_z[i] = 225;
        en_fire[i] = 90 + (rnd() & 63);
        en_weave[i] = rnd() & 31;
        if (phase == 1) {
            en_wx[i] = (int)(rnd() & 127) - 64;
            en_wy[i] = (int)(rnd() & 63) - 32;
            en_vx[i] = (rnd() & 1) ? 1 : -1;
        } else {
            en_wx[i] = (int)(rnd() & 127) - 64;
            en_wy[i] = 0;
            en_vx[i] = 0;
        }
        return;
    }
}

static void fire_bolt(int x, int y)
{
    int i;
    for (i = 0; i < MAX_BOLT; i++) {
        if (bo_active[i]) continue;
        bo_active[i] = 1;
        bo_x[i] = x;
        bo_y[i] = y;
        bo_tx[i] = cross_x;     /* mira travada na posicao atual */
        bo_ty[i] = cross_y;
        bo_t[i] = 0;
        sfx_start(6);
        return;
    }
}

/* posicao de tela de um inimigo (para desenho e acerto) */
static void enemy_screen(int i)
{
    int s = persp(en_z[i]);
    if (en_kind[i] == 1) {
        en_sx[i] = CX + ((en_wx[i] * s) >> 4);
        en_sy[i] = CY + ((en_wy[i] * s) >> 4);
        en_r[i] = s * 2 + 3;
    } else {
        int base = 116 + ((225 - en_z[i]) >> 2);
        en_sx[i] = CX + ((en_wx[i] * s) >> 4);
        en_sy[i] = base - s - (s >> 1);
        en_r[i] = s + 6;
    }
}

static void shoot(void)
{
    int i, best = -1, best_z = 999;
    shots_fired++;
    fire_cool = 14;
    tracer_timer = 5;
    tracer_x = cross_x;
    tracer_y = cross_y;
    sfx_start(1);
    /* orificio de exaustao: o tiro final */
    if (port_active) {
        int r = 4 + ((225 - port_z) >> 4);
        if (iabs(cross_x - CX) <= r + 6 &&
            iabs(cross_y - CY) <= r + 6) {
            port_active = 0;
            add_score(500);             /* 5.000 pontos */
            start_explosion(CX, CY, 42);
            sfx_start(5);
            loop_no++;
            if (shields < 9) shields++; /* escudo da volta */
            hud_dirty = 1;
            start_phase(1);
            return;
        }
    }
    /* inimigo mais proximo sob a mira */
    for (i = 0; i < MAX_EN; i++) {
        if (!en_active[i]) continue;
        enemy_screen(i);
        if (iabs(cross_x - en_sx[i]) <= en_r[i] + 4 &&
            iabs(cross_y - en_sy[i]) <= en_r[i] + 4 &&
            en_z[i] < best_z) {
            best = i;
            best_z = en_z[i];
        }
    }
    if (best >= 0) {
        en_active[best] = 0;
        kills++;
        add_score(en_kind[best] == 1 ? 20 : 30);
        start_explosion(en_sx[best], en_sy[best], en_r[best] + 6);
        if (--quota_left <= 0)
            start_phase(phase + 1);
        return;
    }
    /* tiro inimigo sob a mira pode ser abatido */
    for (i = 0; i < MAX_BOLT; i++) {
        if (bo_active[i] &&
            iabs(cross_x - bo_sx[i]) <= bo_r[i] + 5 &&
            iabs(cross_y - bo_sy[i]) <= bo_r[i] + 5) {
            bo_active[i] = 0;
            add_score(5);               /* 50 pontos */
            start_explosion(bo_sx[i], bo_sy[i], 10);
            return;
        }
    }
}

/* ---------------- logica (passos de ~1/30 s) ---------------- */
static void step_cross(int input)
{
    if (input & MOVE_LEFT) cross_x -= 2;
    if (input & MOVE_RIGHT) cross_x += 2;
    if (input & MOVE_UP) cross_y -= 2;
    if (input & MOVE_DOWN) cross_y += 2;
    if (cross_x < 16) cross_x = 16;
    if (cross_x > 240) cross_x = 240;
    if (cross_y < 40) cross_y = 40;
    if (cross_y > 182) cross_y = 182;
}

static void step_bolts(void)
{
    int i;
    for (i = 0; i < MAX_BOLT; i++) {
        if (!bo_active[i]) continue;
        bo_t[i] += 3;
        if (loop_no > 2) bo_t[i]++;
        bo_sx[i] = bo_x[i] + (((bo_tx[i] - bo_x[i]) * bo_t[i]) >> 7);
        bo_sy[i] = bo_y[i] + (((bo_ty[i] - bo_y[i]) * bo_t[i]) >> 7);
        bo_r[i] = 2 + (bo_t[i] >> 4);
        if (bo_t[i] >= 128) {
            bo_active[i] = 0;
            /* so acerta se a mira continuou no ponto travado */
            if (iabs(cross_x - bo_tx[i]) < 20 &&
                iabs(cross_y - bo_ty[i]) < 18)
                shield_hit();
        }
    }
}

static void step_enemies(void)
{
    int i, active = 0;
    for (i = 0; i < MAX_EN; i++)
        if (en_active[i]) active++;
    if (phase < 3 && active < max_enemies()) {
        if (--spawn_timer <= 0) {
            spawn_enemy();
            spawn_timer = 55;
        }
    }
    for (i = 0; i < MAX_EN; i++) {
        if (!en_active[i]) continue;
        if (en_kind[i] == 1) {
            en_z[i] -= 1;
            if ((step_no & 1) && loop_no > 1) en_z[i]--;
            if ((step_no & 1) == 0) en_z[i]--;  /* aproxima */
            en_weave[i]++;
            if ((en_weave[i] & 15) == 0)
                en_vx[i] = -en_vx[i];
            if ((step_no & 3) == 0) {
                en_wx[i] += en_vx[i] * 2;
                if (en_wx[i] > 72) en_wx[i] = 72;
                if (en_wx[i] < -72) en_wx[i] = -72;
            }
        } else {
            en_z[i] -= 1;
        }
        enemy_screen(i);
        if (en_z[i] < 175 && --en_fire[i] <= 0) {
            fire_bolt(en_sx[i], en_sy[i]);
            en_fire[i] = 150 - loop_no * 12 + (rnd() & 63);
            if (en_fire[i] < 70) en_fire[i] = 70;
        }
        if (en_z[i] <= 6) {             /* passou pelo jogador */
            en_active[i] = 0;
            if (en_kind[i] == 1) {
                if (iabs(en_sx[i] - CX) < 42 &&
                    iabs(en_sy[i] - CY) < 36)
                    shield_hit();       /* colisao frontal */
            } else if (iabs(cross_x - en_sx[i]) < 26) {
                shield_hit();           /* raspou na torre */
            }
        }
    }
}

/* passagem da superficie: parede com abertura para atravessar */
static void step_gate(void)
{
    if (phase != 2) return;
    if (!gate_active) {
        if ((step_no & 511) == 200) {
            gate_active = 1;
            gate_z = 225;
            gate_gap = (int)(rnd() & 127) - 64;
        }
        return;
    }
    gate_z -= 2;
    if (gate_z <= 4) {
        int s = persp(4);
        int gx = CX + ((gate_gap * s) >> 4);
        gate_active = 0;
        if (iabs(cross_x - gx) < 36 && cross_y > 58 &&
            cross_y < 164) {
            add_score(10);              /* atravessou: 100 pts */
            sfx_start(7);
        } else {
            shield_hit();
        }
    }
}

/* trincheira: barreiras com abertura e o orificio final */
static void step_trench(void)
{
    if (phase != 3) return;
    if (port_active) {
        port_z -= 1;
        if (port_z <= 4) {              /* passou sem o tiro */
            port_active = 0;
            shield_hit();
            spawn_timer = 80;           /* nova tentativa */
        }
        return;
    }
    if (bar_active) {
        bar_z -= 2 + (loop_no > 2);
        if (bar_z <= 4) {
            int ok;
            bar_active = 0;
            if (bar_gap == 0) ok = cross_x < CX - 10;
            else if (bar_gap == 1) ok = cross_x > CX + 10;
            else if (bar_gap == 2) ok = cross_y < CY - 8;
            else ok = cross_y > CY + 8;
            if (ok) {
                barriers_passed++;
                add_score(10);
                sfx_start(7);
            } else {
                shield_hit();
            }
            barriers_left--;
            hud_dirty = 1;
            spawn_timer = 45;
        }
        return;
    }
    if (--spawn_timer <= 0) {
        if (barriers_left > 0) {
            bar_active = 1;
            bar_z = 225;
            bar_gap = rnd() & 3;
        } else {
            port_active = 1;
            port_z = 225;
            hud_dirty = 1;
            sfx_start(4);
        }
        spawn_timer = 45;
    }
    /* torres da parede da trincheira atiram de tempos em tempos */
    if ((step_no & 255) == 100)
        fire_bolt((rnd() & 1) ? 34 : 222, 60 + (rnd() & 63));
}

static void step_game(int input)
{
    step_no++;
    scroll++;
    if (invuln > 0) invuln--;
    if (expl_timer > 0) expl_timer--;
    if (tracer_timer > 0) tracer_timer--;
    if (fire_cool > 0) fire_cool--;
    step_cross(input);
    if (state == 1) {                   /* faixa de fase */
        if (--banner_timer <= 0) state = 0;
        return;
    }
    if ((input & MOVE_FIRE) && fire_cool == 0)
        shoot();
    if (state == 1) return;             /* tiro final trocou a fase */
    step_enemies();
    step_gate();
    step_trench();
    step_bolts();
}

/* ---------------- desenho da cena ---------------- */
static const unsigned char star_x[28] = {
    12, 44, 78, 110, 150, 188, 224, 244, 28, 64, 96, 132,
    168, 204, 236, 18, 56, 88, 120, 142, 176, 212, 240, 36,
    70, 104, 138, 160
};
static const unsigned char star_y[28] = {
    40, 66, 48, 84, 42, 74, 52, 92, 118, 140, 104, 156,
    122, 148, 110, 168, 176, 132, 62, 170, 88, 164, 178, 96,
    158, 126, 58, 142
};

static void build_background(void)
{
    int i;
    if (phase == 2) {
        /* transversais da superficie descem com o avanco;
         * horizonte/radiais sao estaticos (start_phase) */
        for (i = 0; i < 4; i++) {
            int y = 118 + (((scroll >> 1) + i * 19) & 63);
            int w = 30 + (y - 116) * 2;
            add_seg(CX - w, y, CX + w, y);
        }
    } else if (phase == 3) {
        /* transversais da trincheira avancam em perspectiva;
         * paredes/torres sao estaticas (start_phase) */
        for (i = 0; i < 2; i++) {
            int t = ((scroll >> 1) + i * 32) & 63;
            int ix = 96 - t, iy = 84 - (t >> 1);
            int jx = 160 + t, jy = 140 + (t >> 1);
            if (ix > 10)
                add_rect(ix, iy, jx, jy);
        }
    }
}

static void build_scene(void)
{
    int i;
    /* mira (em XOR, como a cena; a moldura e estatica) */
    if (invuln == 0 || (frame_no & 2)) {
        add_seg(cross_x - 14, cross_y, cross_x - 5, cross_y);
        add_seg(cross_x + 5, cross_y, cross_x + 14, cross_y);
        add_seg(cross_x, cross_y - 14, cross_x, cross_y - 5);
        add_seg(cross_x, cross_y + 5, cross_x, cross_y + 14);
        add_rect(cross_x - 3, cross_y - 3, cross_x + 3, cross_y + 3);
    }
    build_background();
    /* passagem da superficie */
    if (gate_active) {
        int s = persp(gate_z);
        int gx = CX + ((gate_gap * s) >> 4);
        int ix = 110 - s * 6, iy = 104 - s * 4;
        int jx = 146 + s * 6, jy = 120 + s * 4;
        if (ix < 4) ix = 4;
        if (jx > 251) jx = 251;
        if (iy < VIEW_TOP + 2) iy = VIEW_TOP + 2;
        if (jy > 189) jy = 189;
        add_rect(ix, iy, jx, jy);
        add_rect(gx - 6 - s * 2, CY - 14 - s * 3,
                 gx + 6 + s * 2, CY + 14 + s * 3);
        add_seg(ix, iy, gx - 6 - s * 2, CY - 14 - s * 3);
        add_seg(jx, jy, gx + 6 + s * 2, CY + 14 + s * 3);
    }
    /* barreira da trincheira: painel com abertura de um lado */
    if (bar_active) {
        int s = persp(bar_z);
        int ix = 100 - s * 6, iy = 88 - s * 3;
        int jx = 156 + s * 6, jy = 136 + s * 3;
        if (ix < 10) ix = 10;
        if (jx > 246) jx = 246;
        if (iy < 38) iy = 38;
        if (jy > 186) jy = 186;
        add_rect(ix, iy, jx, jy);
        if (bar_gap == 0) {             /* abertura a esquerda */
            add_rect(CX - 10, iy, jx, jy);
            add_seg(CX - 10, iy, CX - 10, jy);
        } else if (bar_gap == 1) {
            add_rect(ix, iy, CX + 10, jy);
            add_seg(CX + 10, iy, CX + 10, jy);
        } else if (bar_gap == 2) {      /* abertura em cima */
            add_rect(ix, CY - 8, jx, jy);
            add_seg(ix, CY - 8, jx, CY - 8);
        } else {
            add_rect(ix, iy, jx, CY + 8);
            add_seg(ix, CY + 8, jx, CY + 8);
        }
    }
    /* orificio de exaustao no fundo da trincheira */
    if (port_active) {
        int r = 4 + ((225 - port_z) >> 4);
        add_oct(CX, CY, r);
        add_oct(CX, CY, (r >> 1) + 1);
        add_seg(CX - r - 8, CY, CX - r, CY);
        add_seg(CX + r, CY, CX + r + 8, CY);
        add_seg(CX, CY - r - 8, CX, CY - r);
        add_seg(CX, CY + r, CX, CY + r + 8);
    }
    /* inimigos */
    for (i = 0; i < MAX_EN; i++) {
        if (!en_active[i]) continue;
        enemy_screen(i);
        if (en_kind[i] == 1) {
            add_tie(en_sx[i], en_sy[i], en_r[i]);
        } else {
            int base = 116 + ((225 - en_z[i]) >> 2);
            add_tower(en_sx[i], base, persp(en_z[i]));
        }
    }
    /* tiros inimigos: losangos que crescem ao aproximar */
    for (i = 0; i < MAX_BOLT; i++) {
        int r;
        if (!bo_active[i]) continue;
        r = bo_r[i];
        add_seg(bo_sx[i], bo_sy[i] - r, bo_sx[i] + r, bo_sy[i]);
        add_seg(bo_sx[i] + r, bo_sy[i], bo_sx[i], bo_sy[i] + r);
        add_seg(bo_sx[i], bo_sy[i] + r, bo_sx[i] - r, bo_sy[i]);
        add_seg(bo_sx[i] - r, bo_sy[i], bo_sx[i], bo_sy[i] - r);
    }
    /* explosao: raios expandindo */
    if (expl_timer > 0) {
        int r = expl_r + (26 - expl_timer);
        int h = r >> 1;
        add_seg(expl_x - r, expl_y, expl_x + r, expl_y);
        add_seg(expl_x, expl_y - r, expl_x, expl_y + r);
        add_seg(expl_x - h, expl_y - h, expl_x + h, expl_y + h);
        add_seg(expl_x - h, expl_y + h, expl_x + h, expl_y - h);
    }
    /* tracantes dos canhoes do jogador ate a mira */
    if (tracer_timer > 0) {
        add_seg(28, 191, tracer_x, tracer_y);
        add_seg(228, 191, tracer_x, tracer_y);
    }
}

static void draw_hud(void)
{
    int i;
    rect_fill(0, 0, 256, 27, 0);
    draw_text(2, 2, "PONTOS", 1, 1);
    draw_num(2, 10, score, 5, 1);
    draw_text(22, 10, "0", 1, 1);
    draw_text(2, 19, "FASE", 1, 1);
    draw_num(22, 19, phase, 1, 1);
    draw_text(34, 19, "VOLTA", 1, 1);
    draw_num(58, 19, loop_no, 2, 1);
    if (phase < 3) {
        draw_text(96, 10, "FALTAM", 1, 1);
        draw_num(124, 10, quota_left, 2, 1);
    } else if (port_active) {
        draw_text(100, 10, "ORIFICIO!", 1, 1);
    } else {
        draw_text(92, 10, "BARREIRAS", 1, 1);
        draw_num(132, 10, barriers_left, 2, 1);
    }
    draw_text(196, 2, "ESCUDOS", 1, 1);
    for (i = 0; i < shields && i < 9; i++) {
        int x = 198 + i * 6;
        line_c = 1;
        draw_line(x, 12, x + 4, 12);
        draw_line(x, 12, x + 2, 18);
        draw_line(x + 4, 12, x + 2, 18);
    }
    hud_dirty = 0;
}

/* faixa de fase / aviso: so redesenha quando muda */
static void draw_message(void)
{
    int code = 0;
    const char *txt = "";
    if (state == 1) {
        code = phase;
        txt = phase == 1 ? "FASE 1 - CACAS" :
              phase == 2 ? "FASE 2 - SUPERFICIE" :
                           "FASE 3 - TRINCHEIRA";
    } else if (port_active) {
        code = 9;
        txt = "ATIRE NO ORIFICIO!";
    }
    if (code != msg_code) {
        msg_code = code;
        rect_fill(8, 176, 240, 9, 0);
        if (txt[0]) draw_text_c(178, txt, 1, 1);
    }
}

static void render(void)
{
    int i;
    draw_segs();                /* apaga a cena anterior (XOR) */
    seg_n = 0;
    draw_message();             /* faixa antes da cena: sem fantasma XOR */
    build_scene();
    draw_segs();                /* desenha a cena nova (XOR) */
    if (phase == 1)
        for (i = 0; i < 28; i++)
            plot(star_x[i], star_y[i], 1);
    if (hud_dirty) draw_hud();
    frames_rendered++;
}

static int play_game(void)
{
    unsigned int last_ticks = ticks;
    cross_x = CX;
    cross_y = CY;
    invuln = 60;
    fire_cool = 0;
    step_no = 0;
    scroll = 0;
    start_phase(1);
    render();
    last_ticks = ticks;
    for (;;) {
        int input, dt, s;
        unsigned int now = ticks;
        dt = 0;
        while ((int)(now - last_ticks) >= 12) {
            last_ticks += 12;
            dt++;
        }
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 10) dt = 10;
        input = read_input();
        for (s = 0; s < dt; s++)
            step_game(input);
        frame_no++;
        render();
        sfx_tick(dt);
        if (shields <= 0)
            return 0;
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo ---------------- */
static void draw_title(void)
{
    int i;
    memset((void *)0x8000, 0, 6144);
    seg_n = 0;
    for (i = 0; i < 28; i++)
        plot(star_x[i], star_y[i], 1);
    draw_text_c(8, "STAR WARS", 1, 4);
    draw_text_c(34, "THE ARCADE GAME", 1, 2);
    /* caca em arame e esfera-estacao, desenhos originais */
    phase = 1;
    add_tie(70, 104, 42);
    add_oct(192, 100, 34);
    add_oct(192, 100, 12);
    add_seg(158, 100, 226, 100);
    draw_segs();
    seg_n = 0;
    draw_text_c(150, "MOVA A MIRA E ATIRE", 1, 1);
    draw_text_c(160, "MARCELO COELHO SILVA", 1, 1);
    if (hi_score > 0) {
        draw_text(92, 184, "RECORDE", 1, 1);
        draw_num(124, 184, hi_score, 5, 1);
        draw_text(144, 184, "0", 1, 1);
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
    blink_wait(172, "M TECLADO - FOGO JOYSTICK");
    control_joystick_mode = input_fire_joy && !input_fire_key;
    rng_state ^= (unsigned int)ticks;
    ay_init();
}

static void game_over_screen(void)
{
    int i;
    sfx_start(3);
    for (i = 0; i < 40; i++) {
        frame_wait();
        sfx_tick(1);
    }
    ay_init();
    draw_segs();                /* apaga a cena (XOR) */
    seg_n = 0;
    rect_fill(48, 52, 160, 76, 0);
    line_c = 1;
    draw_line(48, 52, 207, 52);
    draw_line(207, 52, 207, 127);
    draw_line(207, 127, 48, 127);
    draw_line(48, 127, 48, 52);
    draw_text_c(62, "FIM DE JOGO", 1, 3);
    draw_text(84, 92, "PONTOS", 1, 1);
    draw_num(112, 92, score, 5, 1);
    draw_text(132, 92, "0", 1, 1);
    draw_text(84, 102, "RECORDE", 1, 1);
    draw_num(116, 102, hi_score, 5, 1);
    draw_text(136, 102, "0", 1, 1);
    draw_text(84, 112, "VOLTA", 1, 1);
    draw_num(112, 112, loop_no, 2, 1);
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
    rng_state = 0x5A17;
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
        shields = 6;
        loop_no = 1;
        kills = 0;
        shots_fired = 0;
        hits_taken = 0;
        barriers_passed = 0;
        next_extra = 1000;
        mirror_score();
        play_game();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

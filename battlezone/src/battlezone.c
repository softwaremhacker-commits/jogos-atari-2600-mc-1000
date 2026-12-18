/*
 * BATTLEZONE MC-1000 - porte homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do Battlezone (Atari 2600, do
 * catalogo Top 100 do conjunto MC 1000 Software): tanque em
 * primeira pessoa sobre uma planicie com piramides e blocos,
 * radar, tanques e supertanques inimigos que se aproximam e
 * atiram, missel guiado, disco voador de bonus, mira central,
 * vidas e dificuldade crescente. Nenhum codigo, grafico ou som
 * do cartucho original foi copiado; o desenho em arame
 * (wireframe), os modelos 3D e os sons sao originais, feitos
 * para o hardware do MC-1000.
 *
 * Motor reaproveitado do Asteroids/Missile Command MC-1000:
 * modo de jogo (gaming mode, regra do Marcelo) com
 * -subtype=gaming/TLOAD, pagina 0x0100-0x01FF reinicializada,
 * placar espelhado em MC_SCOREA/MC_SCOREB, IRQ da ROM nao
 * encadeada, IRQ propria de 368 Hz so contando ticks, matriz do
 * teclado/joystick lida direto pelo AY-3-8910 (reg7 reescrito a
 * cada varredura) e temporizacao compensada por dt (passos de
 * ~1/30 s, ate 10 por quadro). O desenho e incremental: a cena
 * vetorial e uma lista de segmentos desenhada em XOR; a cada
 * quadro redesenha-se a lista anterior para apaga-la e desenha-
 * se a nova (nunca a tela toda), e o HUD so e redesenhado
 * quando muda. A projecao dos modelos e afim por objeto
 * (coeficientes de perspectiva uma vez por modelo).
 *
 * VIDEO: RG6/HGR do MC6847 - 256x192, 2 cores, 1 bit por pixel,
 * VRAM direta em 0x8000 (32 bytes por linha, 6 KB), porta
 * 0x80 = 0x9E (CSS=1: branco sobre preto). Escolhido porque o
 * Battlezone e, na origem, um jogo de vetores em arame sobre
 * fundo escuro: a resolucao horizontal de 256 (contra 128 do
 * CG6) da a perspectiva, a mira e o radar legiveis e linhas
 * finas de tanque/piramide a distancia. Custo declarado: so
 * 2 cores, sem as 4 cores do CG6 - nao houve duvida real de
 * modo, a cena pede resolucao, nao cor.
 *
 * Mundo: planicie toroidal de 4096x4096 unidades, posicoes em
 * ponto fixo de 2 bits (1/4 de unidade, 0..16383, dentro do
 * int de 16 bits), 64 direcoes de giro com tabela de seno em
 * escala 64. A multiplicacao/divisao de 32 bits da projecao e
 * uma rotina propria em assembly (muldiv), sem biblioteca long.
 *
 * Controles (quem comeca escolhe o modo, pois Q e o mesmo ponto
 * eletrico do "baixo" do joystick 1): esquerda/direita giram o
 * tanque, cima avanca, baixo recua, fogo atira pela mira
 * central. Teclado: O/P giram, Q avanca, A recua, M/espaco
 * atira. Joystick: direcoes + fogo. As duas esteiras do
 * original sao simplificadas para direcao + acelerador.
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
#define HORIZON  104            /* linha do horizonte */
#define VIEW_TOP 30             /* topo da janela da planicie */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 tiro 2 explosao 3 morte do tanque
                           4 vida extra 5 tiro inimigo 6 bonus */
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
    {'Z', 0x72A7},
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
    char buf[8];
    int i;
    if (value < 0) value = 0;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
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

/* ---------------- estado do jogo ----------------
 * Direcoes: 32 angulos, 0 = leste, crescendo no sentido horario

/* ---------------- som de efeitos (original) ----------------
 * Canal A: efeitos. Canal B: apito do missel guiado.
 * Ruido no canal C: explosoes e motor das esteiras. */
static const unsigned char sfx_total[7] = { 0, 8, 16, 44, 48, 8, 24 };

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_total[kind];
}

static int sfx_phase;

static void sfx_tick(int dt, int moving, int missile_beep)
{
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else if (sfx_kind == 4) {
            static const int notes[6] = { 255, 191, 152, 127, 95, 76 };
            ay_tone(0, notes[(48 - sfx_frames) >> 3], 11);
        } else {
            static const int base[7] = { 0, 120, 320, 150, 0, 220, 460 };
            static const signed char slope[7] =
                { 0, 55, 10, 14, 0, 40, -18 };
            ay_tone(0, base[sfx_kind] +
                    slope[sfx_kind] * (sfx_total[sfx_kind] - sfx_frames),
                    10);
        }
    }
    /* canal B: apito do missel, mais rapido quando perto */
    if (missile_beep > 0) {
        sfx_phase += dt;
        ay_tone(1, ((sfx_phase / missile_beep) & 1) ? 140 : 0,
                ((sfx_phase / missile_beep) & 1) ? 8 : 0);
    } else {
        ay_tone(1, 0, 0);
    }
    /* ruido: explosao forte, motor fraco */
    ay_write(6, moving ? 26 : 9);
    ay_write(10, (sfx_frames > 0 &&
                  (sfx_kind == 2 || sfx_kind == 3)) ? 13 :
                 (moving ? 4 : 0));
}

/* ---------------- estado do jogo ----------------
 * Posicoes em ponto fixo 1/4 de unidade num mundo toroidal de
 * 4096x4096 (0..16383). Direcoes: 64 angulos, 0 = leste,
 * crescendo no sentido horario visto de cima (y cresce para
 * o sul); 48 = norte. Seno em escala 64. */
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

#define MAX_OBS 12
#define MAX_SEG 64

int score, hi_score;   /* em dezenas de pontos */
int lives, kills, shots_fired, spawn_no;
int player_x, player_y;         /* ponto fixo 1/4 */
int player_heading;             /* 0..63 */
int player_state;               /* 0 vivo 1 explodindo */
int player_invuln;
int enemy_active, enemy_type;   /* tipo 1 tanque 2 supertanque */
int enemy_x, enemy_y, enemy_heading;
int missile_active, saucer_active;
int missile_timer, saucer_timer;
int frames_rendered;

static int player_speed, turn_acc, fire_cool;
static int player_timer, hud_dirty, frame_no, msg_code;
static int enemy_fire_timer, enemy_turn_acc;
static int shell_active, shell_x, shell_y, shell_vx, shell_vy;
static int shell_life;
static int eshell_active, eshell_x, eshell_y, eshell_vx, eshell_vy;
static int eshell_life;
static int missile_x, missile_y, missile_vx, missile_vy;
static int missile_life, missile_dist;
static int saucer_x, saucer_y, saucer_vx, saucer_vy, saucer_life;
static int expl_x, expl_y, expl_timer, expl_big;
static int next_extra;
static unsigned int rng_state;

static int obs_x[MAX_OBS], obs_y[MAX_OBS];
#define OBS_R 48                /* raio fixo do obstaculo */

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

static void add_score(int points)
{
    score += points;
    hud_dirty = 1;
    while (score >= next_extra) {
        next_extra += 1500;
        if (lives < 9) {
            lives++;
            sfx_start(4);
        }
    }
    mirror_score();
}

/* diferenca toroidal em unidades (a - b), -2048..2047 */
static int wrap_diff(int a, int b)
{
    int d = (a - b) & 16383;
    if (d >= 8192) d -= 16384;
    return d >> 2;
}

static int dist_approx(int dx, int dy)
{
    int ax = iabs(dx), ay = iabs(dy);
    return (ax > ay) ? ax + (ay >> 1) : ay + (ax >> 1);
}

static int near_pt(int ax, int ay, int bx, int by, int r)
{
    int dx = wrap_diff(ax, bx), dy = wrap_diff(ay, by);
    if (iabs(dx) > r || iabs(dy) > r) return 0;
    return dx * dx + dy * dy <= r * r;
}

/* a*b/d com produto de 32 bits, em assembly: evita puxar a
 * biblioteca long inteira so para a projecao. d != 0 e o
 * quociente cabe no int (garantido nos usos). */
static int muldiv(int a, int b, int d);
#asm
_muldiv:
    push ix
    ld ix,0
    add ix,sp
    ld l,(ix+8)
    ld h,(ix+9)
    ld (md_a),hl
    ld l,(ix+6)
    ld h,(ix+7)
    ld (md_b),hl
    ld l,(ix+4)
    ld h,(ix+5)
    ld (md_d),hl
    pop ix
    ld a,(md_a+1)
    ld hl,md_b+1
    xor (hl)
    ld hl,md_d+1
    xor (hl)
    and $80
    ld (md_sign),a
    ld hl,md_a
    call md_abs
    ld hl,md_b
    call md_abs
    ld hl,md_d
    call md_abs
    ; produto DEHL = a*b, bit a bit do mais significativo
    ld de,0
    ld hl,0
    ld bc,(md_a)
    ld a,16
md_mloop:
    push hl
    ld hl,(md_b)
    add hl,hl
    ld (md_b),hl
    pop hl
    jr c,md_madd
    add hl,hl
    rl e
    rl d
    jr md_mnext
md_madd:
    add hl,hl
    rl e
    rl d
    add hl,bc
    jr nc,md_mnext
    inc de
md_mnext:
    dec a
    jr nz,md_mloop
    ; divisao DEHL / d -> quociente entra em HL, resto em BC
    ld bc,0
    ld a,32
md_dloop:
    add hl,hl
    rl e
    rl d
    rl c
    rl b
    push de
    push hl
    ld h,b
    ld l,c
    ld de,(md_d)
    or a
    sbc hl,de
    jr c,md_dno
    ld b,h
    ld c,l
    pop hl
    pop de
    inc hl              ; bit do quociente (bit0 veio 0 do shift)
    jr md_dnext
md_dno:
    pop hl
    pop de
md_dnext:
    dec a
    jr nz,md_dloop
    ld a,(md_sign)
    or a
    ret z
    ld a,h
    cpl
    ld h,a
    ld a,l
    cpl
    ld l,a
    inc hl
    ret
md_abs:
    inc hl
    ld a,(hl)
    dec hl
    bit 7,a
    ret z
    ld a,(hl)
    cpl
    ld (hl),a
    inc hl
    ld a,(hl)
    cpl
    ld (hl),a
    dec hl
    inc (hl)
    ret nz
    inc hl
    inc (hl)
    ret
md_a: dw 0
md_b: dw 0
md_d: dw 0
md_sign: db 0
#endasm

/* (dx*hx + dy*hy) >> 6, com dx/dy em unidades e h em escala 64 */
static int dot64(int dx, int hx, int dy, int hy)
{
    return ((dx >> 3) * hx + (dy >> 3) * hy) >> 3;
}

/* vetor da direcao h (escala 64) */
#define head_x(h) sin64[((h) + 16) & 63]
#define head_y(h) sin64[(h) & 63]

/* ---------------- projecao em perspectiva ----------------
 * Camera no tanque do jogador, olho a 26 unidades do solo.
 * fwd/side em unidades; tela: x = 128 + side*170/fwd,
 * y = HORIZON + (26 - z)*140/fwd. */
static int proj_fwd;

static int project(int wx, int wy, int z, int *sx, int *sy)
{
    int dx = wrap_diff(wx, player_x);
    int dy = wrap_diff(wy, player_y);
    int hx = head_x(player_heading), hy = head_y(player_heading);
    int fwd = dot64(dx, hx, dy, hy);
    int side = dot64(dy, hx, -dx, hy);
    proj_fwd = fwd;
    if (fwd < 24 || fwd > 1400) return 0;
    if (side > fwd + 200 || side < -fwd - 200) return 0;
    *sx = 128 + muldiv(side, 170, fwd);
    *sy = HORIZON + muldiv(26 - z, 140, fwd);
    return 1;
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
    if ((x0 < -8 && x1 < -8) || (x0 > 264 && x1 > 264)) return;
    if ((y0 < VIEW_TOP && y1 < VIEW_TOP) || (y0 > 191 && y1 > 191))
        return;
    s = &seg_list[seg_n++];
    s->x0 = (unsigned char)(x0 < 0 ? 0 : (x0 > 255 ? 255 : x0));
    s->y0 = (unsigned char)(y0 < VIEW_TOP ? VIEW_TOP :
                            (y0 > 191 ? 191 : y0));
    s->x1 = (unsigned char)(x1 < 0 ? 0 : (x1 > 255 ? 255 : x1));
    s->y1 = (unsigned char)(y1 < VIEW_TOP ? VIEW_TOP :
                            (y1 > 191 ? 191 : y1));
}

/* desenha (ou apaga, redesenhando) a lista em XOR */
static void draw_segs(void)
{
    int i;
    line_c = 2;
    for (i = 0; i < seg_n; i++)
        draw_line(seg_list[i].x0, seg_list[i].y0,
                  seg_list[i].x1, seg_list[i].y1);
}

/* modelos 3D originais: pontos (direita, frente, altura) e
 * arestas, projetados e virados segmentos */
static unsigned char mdl_px[13], mdl_py[13];

static void draw_model(int cx, int cy, int heading,
                       const signed char *pts, int npts,
                       const unsigned char *edges, int nedges,
                       int scale_pct)
{
    int i, dx = wrap_diff(cx, player_x), dy = wrap_diff(cy, player_y);
    int fwd = dot64(dx, head_x(player_heading),
                    dy, head_y(player_heading));
    int side = dot64(dy, head_x(player_heading),
                     -dx, head_y(player_heading));
    int rel, cosd, sind, sxc, syc, kx, kz, kd, kcross;
    if (fwd < 30 || fwd > 1150 || side > fwd + 160 ||
        side < -fwd - 160)
        return;
    rel = (heading - player_heading) & 63;
    cosd = head_x(rel);
    sind = head_y(rel);
    sxc = 128 + muldiv(side, 170, fwd);
    syc = HORIZON + muldiv(26, 140, fwd);
    kx = muldiv(170, 64, fwd);
    kz = muldiv(140, 64, fwd);
    kd = muldiv(muldiv(3640, 16, fwd), 16, fwd);
    kcross = muldiv(muldiv(side, 170, fwd), 64, fwd);
    if (kd > 512) kd = 512;
    for (i = 0; i < npts; i++, pts += 3) {
        int r = pts[0] * scale_pct >> 7;
        int f = pts[1] * scale_pct >> 7;
        int z = pts[2] * scale_pct >> 7;
        int ds = (f * sind + r * cosd) >> 6;
        int df = (f * cosd - r * sind) >> 6;
        int sx = sxc + (ds * kx >> 6) - (df * kcross >> 6);
        int sy = syc - (z * kz >> 6) - (df * kd >> 8);
        mdl_px[i] = (unsigned char)(sx < 0 ? 0 :
                                    (sx > 255 ? 255 : sx));
        mdl_py[i] = (unsigned char)(sy < 0 ? 0 :
                                    (sy > 255 ? 255 : sy));
    }
    for (i = 0; i < nedges; i++, edges += 2)
        add_seg(mdl_px[edges[0]], mdl_py[edges[0]],
                mdl_px[edges[1]], mdl_py[edges[1]]);
}

/* tanque: casco, torre e canhao (13 pontos) */
static const signed char tank_pts[39] = {
    -22,-30,0,  22,-30,0,  22,30,0,  -22,30,0,      /* base */
    -17,-24,14, 17,-24,14, 17,24,14, -17,24,14,     /* topo casco */
    -11,-8,26,  11,-8,26,  11,12,26, -11,12,26,     /* torre */
    0,50,22                                          /* ponta canhao */
};
static const unsigned char tank_edges[34] = {
    2,3, 4,5, 5,6, 6,7, 7,4,
    0,4, 1,5, 2,6, 3,7, 8,9, 9,10, 10,11, 11,8,
    10,6, 11,7, 10,12, 11,12
};
/* piramide (5 pontos) e bloco (8 pontos), tamanho unitario
 * escalado pelo raio do obstaculo via scale_pct = raio*2 */
static const signed char pyr_pts[15] = {
    -50,-50,0, 50,-50,0, 50,50,0, -50,50,0, 0,0,58
};
static const unsigned char pyr_edges[12] = {
    2,3, 3,0, 0,4, 1,4, 2,4, 3,4
};
static const signed char blk_pts[24] = {
    -50,-50,0, 50,-50,0, 50,50,0, -50,50,0,
    -50,-50,52, 50,-50,52, 50,50,52, -50,50,52
};
static const unsigned char blk_edges[18] = {
    2,3, 4,5, 5,6, 6,7, 7,4,
    0,4, 1,5, 2,6, 3,7
};

/* ---------------- geracao do campo ---------------- */
static void setup_field(void)
{
    int i;
    for (i = 0; i < MAX_OBS; i++) {
        /* grade 4x3 com jitter: espalhamento garantido */
        obs_x[i] = ((i & 3) * 4096 + (rnd() << 4)) & 16383;
        obs_y[i] = ((i >> 2) * 5461 + (rnd() << 4)) & 16383;
        if (near_pt(obs_x[i], obs_y[i], player_x, player_y, 320))
            obs_x[i] = (obs_x[i] + 2048) & 16383;
    }
}

static void spawn_enemy(void)
{
    int h = rnd() & 63, d = 700 + (rnd() & 127);
    spawn_no++;
    enemy_type = (spawn_no % 5 == 0) ? 2 : 1;
    enemy_x = (player_x + head_x(h) * d / 16) & 16383;
    enemy_y = (player_y + head_y(h) * d / 16) & 16383;
    enemy_heading = (h + 32) & 63;
    enemy_active = 1;
    enemy_fire_timer = 150;
}

static void start_explosion(int x, int y, int big)
{
    expl_x = x;
    expl_y = y;
    expl_timer = 36;
    expl_big = big;
    sfx_start(2);
}

/* ---------------- logica (passos de ~1/30 s) ---------------- */
static int blocked_by_obstacle(int x, int y, int r)
{
    int i;
    for (i = 0; i < MAX_OBS; i++)
        if (near_pt(x, y, obs_x[i], obs_y[i], OBS_R + r))
            return 1;
    return 0;
}

static void player_die(void)
{
    if (player_invuln > 0 || player_state != 0) return;
    player_state = 1;
    player_timer = 70;
    lives--;
    hud_dirty = 1;
    start_explosion(player_x, player_y, 1);
    sfx_start(3);
}

static void enemy_die(int points)
{
    enemy_active = 0;
    kills++;
    add_score(points);
    start_explosion(enemy_x, enemy_y, enemy_type == 2);
}

static void step_player(int input)
{
    int target, nx, ny, hx, hy;
    if (player_state != 0) return;
    if (input & MOVE_LEFT) {
        if (++turn_acc >= 4) {
            turn_acc = 0;
            player_heading = (player_heading - 1) & 63;
        }
    } else if (input & MOVE_RIGHT) {
        if (++turn_acc >= 4) {
            turn_acc = 0;
            player_heading = (player_heading + 1) & 63;
        }
    } else {
        turn_acc = 3;           /* resposta imediata ao girar */
    }
    target = (input & MOVE_UP) ? 6 : ((input & MOVE_DOWN) ? -4 : 0);
    if (player_speed < target) player_speed++;
    else if (player_speed > target) player_speed--;
    /* aceleracao suave das esteiras, 1 passo de cada vez */
    if (player_speed != 0) {
        hx = head_x(player_heading);
        hy = head_y(player_heading);
        nx = (player_x + hx * player_speed / 16) & 16383;
        ny = (player_y + hy * player_speed / 16) & 16383;
        if (!blocked_by_obstacle(nx, ny, 26) &&
            !(enemy_active &&
              near_pt(nx, ny, enemy_x, enemy_y, 70))) {
            player_x = nx;
            player_y = ny;
        } else {
            player_speed = 0;   /* obstaculo barra a passagem */
        }
    }
    if (fire_cool > 0) fire_cool--;
    if ((input & MOVE_FIRE) && !shell_active && fire_cool == 0) {
        hx = head_x(player_heading);
        hy = head_y(player_heading);
        shell_active = 1;
        shell_x = (player_x + hx * 3) & 16383;
        shell_y = (player_y + hy * 3) & 16383;
        shell_vx = hx * 3 / 2;  /* 24 unidades/passo, em 1/4 */
        shell_vy = hy * 3 / 2;
        shell_life = 46;
        shots_fired++;
        sfx_start(1);
    }
}

static void step_shell(void)
{
    if (!shell_active) return;
    shell_x = (shell_x + shell_vx) & 16383;
    shell_y = (shell_y + shell_vy) & 16383;
    if (--shell_life <= 0) {
        shell_active = 0;
        fire_cool = 6;
        return;
    }
    if (blocked_by_obstacle(shell_x, shell_y, -6)) {
        shell_active = 0;       /* piramide/bloco serve de cobertura */
        fire_cool = 6;
        start_explosion(shell_x, shell_y, 0);
        return;
    }
    if (enemy_active &&
        near_pt(shell_x, shell_y, enemy_x, enemy_y,
                enemy_type == 2 ? 58 : 50)) {
        shell_active = 0;
        fire_cool = 10;
        enemy_die(enemy_type == 2 ? 300 : 100);
        return;
    }
    if (missile_active &&
        near_pt(shell_x, shell_y, missile_x, missile_y, 34)) {
        shell_active = 0;
        missile_active = 0;
        fire_cool = 10;
        add_score(200);
        start_explosion(missile_x, missile_y, 0);
        return;
    }
    if (saucer_active &&
        near_pt(shell_x, shell_y, saucer_x, saucer_y, 52)) {
        shell_active = 0;
        saucer_active = 0;
        fire_cool = 10;
        add_score(500);
        sfx_start(6);
        start_explosion(saucer_x, saucer_y, 0);
    }
}

static void step_enemy(void)
{
    int dx, dy, dist, speed, want_x, want_y, cross, dot;
    int nx, ny, diff;
    if (!enemy_active) return;
    dx = wrap_diff(player_x, enemy_x);
    dy = wrap_diff(player_y, enemy_y);
    dist = dist_approx(dx, dy);
    /* rumo desejado: para o jogador; na faixa de tiro, tangente
     * (orbita o jogador em vez de ficar parado de frente) */
    if (dist < 340) {
        want_x = -dy;
        want_y = dx;
    } else {
        want_x = dx;
        want_y = dy;
    }
    cross = dot64(want_y, head_x(enemy_heading),
                  -want_x, head_y(enemy_heading));
    dot = dot64(want_x, head_x(enemy_heading),
                want_y, head_y(enemy_heading));
    diff = (enemy_type == 2) ? 2 : 3;
    if (++enemy_turn_acc >= diff) {
        enemy_turn_acc = 0;
        if (cross > 12)
            enemy_heading = (enemy_heading + 1) & 63;
        else if (cross < -12)
            enemy_heading = (enemy_heading - 1) & 63;
    }
    speed = (enemy_type == 2) ? 4 : 3;
    if (dist < 190)
        speed = -2;
    if (kills >= 8 && speed > 0) speed++;
    if (speed != 0 && dot > -dist / 2) {
        nx = (enemy_x + head_x(enemy_heading) * speed / 16) & 16383;
        ny = (enemy_y + head_y(enemy_heading) * speed / 16) & 16383;
        if (!blocked_by_obstacle(nx, ny, 30)) {
            enemy_x = nx;
            enemy_y = ny;
        } else {
            enemy_heading = (enemy_heading + 8) & 63;
        }
    }
    /* tiro inimigo: so de frente e em alcance, com erro que
     * diminui com a dificuldade */
    if (enemy_fire_timer > 0) enemy_fire_timer--;
    if (!eshell_active && enemy_fire_timer == 0 && dist < 780 &&
        player_state == 0) {
        int err = 90 - kills * 6;
        int tx, ty, td;
        if (err < 18) err = 18;
        if (enemy_type == 2) err /= 2;
        tx = dx + (((int)rnd() - 128) * err >> 7);
        ty = dy + (((int)rnd() - 128) * err >> 7);
        td = dist_approx(tx, ty);
        if (td < 40) td = 40;
        eshell_active = 1;
        eshell_x = enemy_x;
        eshell_y = enemy_y;
        eshell_vx = muldiv(tx, 72, td);  /* 18 unid/passo */
        eshell_vy = muldiv(ty, 72, td);
        eshell_life = 60;
        enemy_fire_timer = (enemy_type == 2 ? 95 : 150) -
                           (kills > 10 ? 40 : kills * 4);
        sfx_start(5);
    }
}

static void step_eshell(void)
{
    if (!eshell_active) return;
    eshell_x = (eshell_x + eshell_vx) & 16383;
    eshell_y = (eshell_y + eshell_vy) & 16383;
    if (--eshell_life <= 0) {
        eshell_active = 0;
        return;
    }
    if (blocked_by_obstacle(eshell_x, eshell_y, -6)) {
        eshell_active = 0;
        start_explosion(eshell_x, eshell_y, 0);
        return;
    }
    if (near_pt(eshell_x, eshell_y, player_x, player_y, 38)) {
        eshell_active = 0;
        player_die();
    }
}

static void step_missile(void)
{
    int dx, dy, dist;
    if (!missile_active) {
        if (missile_timer > 0 && --missile_timer == 0 &&
            player_state == 0 && kills >= 2) {
            int h = rnd() & 63;
            missile_active = 1;
            missile_x = (player_x + head_x(h) * 56) & 16383;
            missile_y = (player_y + head_y(h) * 56) & 16383;
            missile_vx = missile_vy = 0;
            missile_life = 900;
        }
        return;
    }
    dx = wrap_diff(player_x, missile_x);
    dy = wrap_diff(player_y, missile_y);
    dist = dist_approx(dx, dy);
    missile_dist = dist;
    if (dist > 0) {
        /* guiado: velocidade persegue o jogador (5 unid/passo) */
        missile_vx += muldiv(dx, 20, dist) > missile_vx ? 1 : -1;
        missile_vy += muldiv(dy, 20, dist) > missile_vy ? 1 : -1;
        if (missile_vx > 22) missile_vx = 22;
        if (missile_vx < -22) missile_vx = -22;
        if (missile_vy > 22) missile_vy = 22;
        if (missile_vy < -22) missile_vy = -22;
    }
    missile_x = (missile_x + missile_vx) & 16383;
    missile_y = (missile_y + missile_vy) & 16383;
    if (--missile_life <= 0) {
        missile_active = 0;
        missile_timer = 1400 + (rnd() << 2);
        return;
    }
    if (near_pt(missile_x, missile_y, player_x, player_y, 38)) {
        missile_active = 0;
        missile_timer = 1400 + (rnd() << 2);
        player_die();
    }
}

static void step_saucer(void)
{
    if (!saucer_active) {
        if (saucer_timer > 0 && --saucer_timer == 0 &&
            player_state == 0) {
            int h = rnd() & 63;
            saucer_active = 1;
            saucer_x = (player_x + head_x(h) * 44) & 16383;
            saucer_y = (player_y + head_y(h) * 44) & 16383;
            saucer_vx = -head_y(h) / 4;    /* cruza a planicie */
            saucer_vy = head_x(h) / 4;
            saucer_life = 700;
        }
        return;
    }
    saucer_x = (saucer_x + saucer_vx) & 16383;
    saucer_y = (saucer_y + saucer_vy) & 16383;
    if (--saucer_life <= 0) {
        saucer_active = 0;
        saucer_timer = 1800 + (rnd() << 3);
    }
}

static void step_game(int input)
{
    if (player_invuln > 0) player_invuln--;
    if (expl_timer > 0) expl_timer--;
    if (player_state == 1) {
        if (--player_timer <= 0 && lives > 0) {
            player_state = 0;
            player_invuln = 120;
            player_speed = 0;
            eshell_active = 0;
            missile_active = 0;
            missile_timer = 900;
            spawn_enemy();      /* inimigo novo, longe */
        }
        return;
    }
    step_player(input);
    step_shell();
    step_enemy();
    step_eshell();
    step_missile();
    step_saucer();
    if (!enemy_active && expl_timer == 0)
        spawn_enemy();
}

/* ---------------- desenho da cena ---------------- */
static const unsigned char peaks[16] = {
    6, 15, 24, 12, 4, 18, 27, 13, 7, 21, 10, 25, 9, 16, 22, 6
};

static void build_scene(void)
{
    int i, sx, sy, px, py;
    /* montanhas no horizonte, com paralaxe pelo giro */
    px = -8;
    py = HORIZON - peaks[((player_heading >> 2) + 15) & 15];
    for (i = 0; i <= 6; i++) {
        sx = i * 42 - ((player_heading & 3) << 3);
        sy = HORIZON - peaks[((player_heading >> 2) + i) & 15];
        add_seg(px, py, sx, sy);
        px = sx;
        py = sy;
    }
    /* tanque inimigo */
    if (enemy_active) {
        draw_model(enemy_x, enemy_y, enemy_heading, tank_pts, 13,
                   tank_edges, 17, enemy_type == 2 ? 185 : 150);
    }
    /* missel guiado: losango com rastro */
    if (missile_active && project(missile_x, missile_y, 16, &sx, &sy)) {
        int r = 900 / (proj_fwd + 60);
        if (r < 2) r = 2;
        add_seg(sx, sy - r, sx + r, sy);
        add_seg(sx + r, sy, sx, sy + r);
        add_seg(sx, sy + r, sx - r, sy);
        add_seg(sx - r, sy, sx, sy - r);
    }
    /* disco voador: elipse em arame a 64 unidades de altura */
    if (saucer_active && project(saucer_x, saucer_y, 64, &sx, &sy)) {
        int r = 5200 / (proj_fwd + 80);
        if (r < 3) r = 3;
        if (r > 42) r = 42;
        add_seg(sx - r, sy, sx, sy - r / 4);
        add_seg(sx, sy - r / 4, sx + r, sy);
        add_seg(sx + r, sy, sx, sy + r / 4);
        add_seg(sx, sy + r / 4, sx - r, sy);
        add_seg(sx - r / 2, sy - r / 4, sx, sy - r / 2);
        add_seg(sx, sy - r / 2, sx + r / 2, sy - r / 4);
    }
    /* tiros: ponto com rastro curto */
    if (shell_active && project(shell_x, shell_y, 18, &sx, &sy)) {
        add_seg(sx - 1, sy, sx + 1, sy);
        add_seg(sx, sy - 1, sx, sy + 1);
    }
    if (eshell_active && project(eshell_x, eshell_y, 18, &sx, &sy)) {
        add_seg(sx - 2, sy - 2, sx + 2, sy + 2);
        add_seg(sx - 2, sy + 2, sx + 2, sy - 2);
    }
    /* obstaculos */
    for (i = 0; i < MAX_OBS; i++) {
        if (i & 1)
            draw_model(obs_x[i], obs_y[i], 0, blk_pts, 8,
                       blk_edges, 9, 120);
        else
            draw_model(obs_x[i], obs_y[i], 0, pyr_pts, 5,
                       pyr_edges, 6, 120);
    }
    /* explosao: raios expandindo do ponto do impacto */
    if (expl_timer > 0 && project(expl_x, expl_y, 16, &sx, &sy)) {
        int r = (36 - expl_timer) * (expl_big ? 3 : 2);
        int j;
        if (r > 70) r = 70;
        for (j = 0; j < 5; j++) {
            int a = j * 12 + expl_timer;
            add_seg(sx + sin64[(a + 16) & 63] * r / 128,
                    sy + sin64[a & 63] * r / 128,
                    sx + sin64[(a + 16) & 63] * r / 64,
                    sy + sin64[a & 63] * r / 64);
        }
    }
}

static const unsigned char frame_segs[32] = {
    0, VIEW_TOP, 255, VIEW_TOP,  0, 191, 255, 191,
    0, VIEW_TOP, 0, 191,         255, VIEW_TOP, 255, 191,
    112, HORIZON, 122, HORIZON,  134, HORIZON, 144, HORIZON,
    128, HORIZON - 14, 128, HORIZON - 5,
    128, HORIZON + 5, 128, HORIZON + 14
};

static void draw_frame(int first, int count)
{
    int i;
    line_c = 1;
    for (i = first; i < first + count; i++)
        draw_line(frame_segs[i * 4], frame_segs[i * 4 + 1],
                  frame_segs[i * 4 + 2], frame_segs[i * 4 + 3]);
}

static void draw_hud(void)
{
    int i;
    rect_fill(0, 0, 104, 28, 0);
    rect_fill(152, 0, 104, 28, 0);
    draw_text(2, 2, "PONTOS", 1, 1);
    draw_num(2, 10, score, 5, 1);
    draw_text(22, 10, "0", 1, 1);
    draw_text(206, 2, "VIDAS", 1, 1);
    for (i = 0; i < lives && i < 6; i++) {
        int x = 208 + i * 8;
        line_c = 1;
        draw_line(x, 16, x + 6, 16);
        draw_line(x + 1, 13, x + 5, 13);
        draw_line(x + 1, 16, x + 1, 13);
        draw_line(x + 5, 16, x + 5, 13);
        draw_line(x + 3, 13, x + 3, 9);
    }
    hud_dirty = 0;
}

/* radar: caixa 108..148 x 1..27, rumo do jogador para cima */
static void radar_dot(int wx, int wy, int big)
{
    int dx = wrap_diff(wx, player_x);
    int dy = wrap_diff(wy, player_y);
    int fwd = dot64(dx, head_x(player_heading),
                    dy, head_y(player_heading));
    int side = dot64(dy, head_x(player_heading),
                     -dx, head_y(player_heading));
    int x, y;
    if (!big && (fwd > 900 || fwd < -900 || side > 900 ||
                 side < -900))
        return;
    x = 128 + (side >> 5);
    y = 14 - (fwd >> 5);
    if (x < 112) x = 112;
    if (x > 143) x = 143;
    if (y < 3) y = 3;
    if (y > 25) y = 25;
    plot(x, y, 1);
    if (big) {
        plot(x + 1, y, 1);
        plot(x, y + 1, 1);
        plot(x + 1, y + 1, 1);
    }
}

static void draw_radar(void)
{
    int i;
    rect_fill(112, 2, 32, 25, 0);
    line_c = 1;
    draw_line(128, 3, 128, 7);          /* rumo */
    plot(128, 14, 1);                   /* jogador */
    for (i = 0; i < MAX_OBS; i++)
        radar_dot(obs_x[i], obs_y[i], 0);
    if (saucer_active) radar_dot(saucer_x, saucer_y, 0);
    if (missile_active && (frame_no & 2))
        radar_dot(missile_x, missile_y, 1);
    if (enemy_active && (frame_no & 4))
        radar_dot(enemy_x, enemy_y, 1);
}

/* aviso na base da janela: so redesenha quando muda */
static void draw_message(void)
{
    int code = 0;
    const char *txt = "";
    if (player_state == 1) {
        code = 5;
        txt = "TANQUE DESTRUIDO";
    } else if (missile_active) {
        code = 4 + ((frame_no >> 3) & 1) * 10;
        txt = (frame_no & 8) ? "MISSEL GUIADO!" : "";
    }
    if (code != msg_code) {
        msg_code = code;
        rect_fill(8, 181, 240, 9, 0);
        if (txt[0]) draw_text_c(183, txt, 1, 1);
    }
}

static void render(void)
{
    draw_segs();                /* apaga a cena anterior (XOR) */
    seg_n = 0;
    build_scene();
    draw_segs();                /* desenha a cena nova (XOR) */
    draw_message();
    draw_frame(4, 4);           /* mira central */
    plot(128, HORIZON, 1);
    draw_radar();
    if (hud_dirty) draw_hud();
    frames_rendered++;
}

static int play_game(void)
{
    unsigned int last_ticks = ticks;
    player_x = player_y = 8192;
    player_heading = 48;                /* norte */
    player_state = 0;
    player_speed = 0;
    player_invuln = 90;
    enemy_active = 0;
    shell_active = eshell_active = 0;
    missile_active = saucer_active = 0;
    missile_timer = 1500;
    saucer_timer = 1200;
    expl_timer = 0;
    spawn_no = 0;
    msg_code = -1;
    setup_field();
    spawn_enemy();
    memset((void *)0x8000, 0, 6144);
    seg_n = 0;
    hud_dirty = 1;
    draw_frame(0, 4);           /* moldura da janela */
    line_c = 1;                 /* moldura do radar */
    draw_line(108, 1, 148, 1);
    draw_line(148, 1, 148, 27);
    draw_line(148, 27, 108, 27);
    draw_line(108, 27, 108, 1);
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
        render();
        sfx_tick(dt, player_speed != 0 && player_state == 0,
                 missile_active ?
                     (missile_dist < 300 ? 3 :
                      (missile_dist < 600 ? 6 : 10)) : 0);
        if (lives <= 0 && player_state == 1 && player_timer <= 0)
            return 0;
        if (lives <= 0 && player_state != 1)
            return 0;
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo ---------------- */
static void draw_title(void)
{
    memset((void *)0x8000, 0, 6144);
    seg_n = 0;
    draw_text_c(12, "BATTLEZONE", 1, 4);
    draw_text_c(38, "MC-1000", 1, 2);
    /* tanque e piramide em arame, com a mesma projecao do jogo */
    player_x = player_y = 8192;
    player_heading = 48;
    draw_model(player_x + 120, player_y - 800, 44, tank_pts, 13,
               tank_edges, 17, 160);
    draw_model(player_x - 900, player_y - 1600, 0, pyr_pts, 5,
               pyr_edges, 6, 140);
    add_seg(0, 128, 255, 128);
    draw_segs();
    seg_n = 0;
    draw_text_c(162, "GIRE AVANCE E ATIRE PELA MIRA", 1, 1);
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
    blink_wait(176, "M TECLADO - FOGO JOYSTICK");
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
        sfx_tick(1, 0, 0);
    }
    ay_init();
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
    rng_state = 0xB17E;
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
        lives = 3;
        kills = 0;
        shots_fired = 0;
        next_extra = 1500;
        mirror_score();
        play_game();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

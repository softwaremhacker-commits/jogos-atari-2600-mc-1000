/*
 * DODGE 'EM MC-1000 - conversao homebrew para o CCE MC-1000
 * ---------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica de arena de pistas
 * concentricas (Dodge 'Em, Atari 2600, conjunto MC 1000
 * Software): quatro pistas retangulares ligadas por passagens
 * nas paredes divisoras, pontos para coletar em todas as
 * pistas, carros inimigos andando no sentido contrario e
 * trocando de pista para interceptar, botao que acelera.
 * Nenhum codigo, desenho ou som do cartucho original foi
 * copiado; arena, carros e sons sao originais.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Combat/Indy 500 MC-1000):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de
 *    variaveis 0x0100-0x01FF reinicializada na partida,
 *    placar espelhado em MC_SCOREA/MC_SCOREB e IRQ da ROM
 *    NAO encadeada. IRQ propria de 368 Hz so contando ticks;
 *    movimento compensado por dt (30 passos/s em media).
 *  - Desenho incremental: arena e pontos desenhados uma vez
 *    por nivel; carros com save-under (bytes da VRAM sob o
 *    carro guardados e restaurados ao apagar); ponto comido
 *    apagado na hora. Nada de apagar a tela por quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o
 *    modo: fogo = joystick; M/espaco = teclado (Q sobe,
 *    A desce, O/P lados, M/espaco acelera).
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, VRAM em 0x8000,
 * porta 0x80 = 0x98 (CSS=0: verde/amarelo/azul/vermelho).
 * Verde = paredes, pontos e fundo; amarelo = superficie das
 * pistas; azul = voce; vermelho = inimigos. CG6 e nao RG6
 * porque o jogo vive de distinguir voce, os inimigos, os
 * pontos e as paredes por cor no meio da perseguicao; em
 * RG6/HGR (256x192, 2 cores) carros e pontos seriam todos
 * brancos sobre preto. Custo declarado: metade da resolucao
 * horizontal - os carros sao silhuetas de blocos.
 *
 * REGRAS REPRODUZIDAS (declaradas no README): voce anda no
 * sentido horario e os inimigos no anti-horario, sem parar e
 * sem re; a direcao apertada troca de pista somente nas
 * passagens das paredes; o botao acelera; coletar os 100
 * pontos limpa a arena e avanca de nivel (inimigos mais
 * rapidos e, nos niveis 2 e 3, mais numerosos); 3 vidas;
 * limpar a arena sem morrer no nivel da bonus de 500 pontos.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

#define C0 0
#define C1 1
#define C2 2
#define C3 3

#define SCR_W 128
#define SCR_H 192
#define CX 64
#define CY 104
#define NLANES 4
#define NCARS 4
#define NDOTS 100
#define DOT_POINTS 10
#define CLEAR_BONUS 500
#define START_LIVES 3
#define PLAYER_BASE_SPEED 34    /* 1/16 de pixel por passo */
#define PLAYER_MAX_SPEED 56

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* plot/rect_fast em assembly CG6, reaproveitados do Freeway v2 */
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
    ld de,08000h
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
    ld de,08000h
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
span_m1tab: db 0FFh,03Fh,00Fh,003h
span_m2tab: db 0C0h,0F0h,0FCh,0FFh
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

/* ---------------- fonte 3x5 original ----------------
 * Linhas por glifo, indexadas: A-Z, 0-9 e pontuacao. */
static const unsigned char font_rows[][5] = {
    {2,5,7,5,5},{6,5,6,5,6},{3,4,4,4,3},{6,5,5,5,6},{7,4,6,4,7},
    {7,4,6,4,4},{3,4,5,5,3},{5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,2},
    {5,5,6,5,5},{4,4,4,4,7},{5,7,5,5,5},{5,7,7,5,5},{2,5,5,5,2},
    {6,5,6,4,4},{2,5,5,6,3},{6,5,6,5,5},{3,4,2,1,6},{7,2,2,2,2},
    {5,5,5,5,7},{5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5},{5,5,2,2,2},
    {7,1,2,4,7},
    {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,3,1,7},{5,5,7,1,1},
    {7,4,7,1,1},{7,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,7},
    {0,0,7,0,0},{0,2,0,2,0},{1,1,2,4,4},{2,2,2,0,2},
    {1,2,4,2,1},{4,2,1,2,4},{0,0,0,0,2},{0,2,7,2,0}
};
static const char font_punct[] = "-:/!<>.+";

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    int r, col, idx;
    const unsigned char *rows;
    for (; *s; s++) {
        if (*s >= 'A' && *s <= 'Z')
            idx = *s - 'A';
        else if (*s >= '0' && *s <= '9')
            idx = 26 + *s - '0';
        else {
            idx = -1;
            for (r = 0; font_punct[r]; r++)
                if (font_punct[r] == *s)
                    idx = 36 + r;
        }
        if (idx >= 0) {
            rows = font_rows[idx];
            for (r = 0; r < 5; r++)
                for (col = 0; col < 3; col++)
                    if (rows[r] & (4 >> col)) {
                        if (scale == 1)
                            plot(x + col, y + r, c);
                        else
                            rect_fast(x + col * scale,
                                      y + r * scale,
                                      scale, scale, c);
                    }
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
    draw_text((SCR_W - text_w(s, scale)) / 2, y, s, c, scale);
}

/* Numero com largura fixa e zeros a esquerda. O buffer tem
 * 12 posicoes de proposito: placar de 6 digitos (e ate mais)
 * cabe com o terminador dentro do buffer. */
static void draw_num(int x, int y, int value, int digits,
                     unsigned char c, int scale)
{
    char buf[12];
    int i;
    if (value < 0) value = 0;
    if (digits > 10) digits = 10;
    buf[digits] = 0;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + value % 10);
        value /= 10;
    }
    draw_text(x, y, buf, c, scale);
}

static void panel(int x, int y, int w, int h,
                  unsigned char bg, unsigned char bd)
{
    rect_fast(x, y, w, h, bg);
    rect_fast(x, y, w, 1, bd);
    rect_fast(x, y + h - 1, w, 1, bd);
    rect_fast(x, y, 1, h, bd);
    rect_fast(x + w - 1, y, 1, h, bd);
}
/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Canal B: motor baixo. Ruido no canal C:
 * explosao. Mixer 0x5C: IOA saida, IOB entrada, tons A/B
 * ligados, tom C desligado, ruido so no C; a varredura da
 * matriz reescreve o mesmo valor, som e entrada nao brigam. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* ver sfx_start abaixo */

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
    ay_tone(2, 0, 0);
    sound_off();
}
/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08 */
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
    input_fire_key = (scan_line(0xDF) & 0x02) ||       /* M */
                     (scan_line(0xEF) & 0x08);         /* espaco */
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

static int iabs(int v) { return v < 0 ? -v : v; }

static void clear_screen(unsigned char c)
{
    memset((void *)0x8000, c * 0x55, 6144);
}

/* efeitos: 1 ponto 2 batida 3 arena limpa 4 comeco
 * 5 fim de jogo 6 pronto 7 troca de pista */
static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 5 : (kind == 2) ? 30 :
                 (kind == 3) ? 60 : (kind == 4) ? 10 :
                 (kind == 5) ? 60 : (kind == 6) ? 8 : 6;
}

static void sfx_tick(int dt, int engine, int noise_vol)
{
    if (sfx_frames > 0) {
        int period, vol = 10;
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else {
            if (sfx_kind == 1)
                period = 95;                    /* ponto */
            else if (sfx_kind == 2)
                period = 700 - sfx_frames * 18; /* batida */
            else if (sfx_kind == 3) {
                static const int notes[8] = {
                    255, 191, 152, 127, 95, 76, 64, 57
                };
                period = notes[(60 - sfx_frames) >> 3];
                vol = 11;
            } else if (sfx_kind == 5)
                period = 160 + (60 - sfx_frames) * 10;
            else if (sfx_kind == 6)
                period = 140;                   /* pronto */
            else if (sfx_kind == 7)
                period = 300;                   /* troca de pista */
            else
                period = 120;                   /* comeco */
            ay_tone(0, period, vol);
        }
    }
    ay_noise(9, noise_vol);
    ay_tone(1, engine, engine ? 4 : 0); /* ronco do motor */
}

/* ---------------- estado do jogo ----------------
 * Quatro pistas retangulares concentricas (0 = externa,
 * 3 = interna), linhas centrais a 12 pixels uma da outra.
 * Voce anda no sentido horario, os inimigos no anti-horario.
 * Posicoes em ponto fixo de 4 bits (1/16 de pixel); passo de
 * ~1/30 s. Direcoes: 0 leste, 1 sul, 2 oeste, 3 norte.
 * Lados: 0 topo, 1 direita, 2 baixo, 3 esquerda. */
static const unsigned char lane_hx[NLANES] = { 56, 44, 32, 20 };
static const unsigned char lane_hy[NLANES] = { 80, 68, 56, 44 };
static const signed char dir_dx[4] = { 1, 0, -1, 0 };
static const signed char dir_dy[4] = { 0, 1, 0, -1 };
/* direcao que aponta para dentro em cada lado */
static const unsigned char inward_dir[4] = { 1, 2, 3, 0 };
/* deslocamento do centro da passagem de cada parede divisora
 * (0 entre as pistas 0-1, 1 entre 1-2, 2 entre 2-3): as
 * passagens sao desencontradas de proposito, para nao dar
 * para atravessar duas pistas em linha reta. */
static const signed char gap_off[3] = { -16, 0, 16 };

int game_state;         /* 0 titulo, 1 jogo, 2 fim de jogo */
int score10, hi_score10;  /* placar em unidades de 10 pontos:
                           * int de 16 bits sem biblioteca long;
                           * na tela, 5 digitos + zero final */
int lives, level;
int dots_left, dots_eaten;
int crashes, deaths_level;
int bonus_last;
int enemies_active;
int pause_kind;         /* 0 nenhum, 1 explosao, 2 pronto,
                           3 arena limpa */
int player_x, player_y, player_lane, player_speed;
int enemy_x, enemy_y, enemy_lane;
int car_x16[NCARS], car_y16[NCARS];
int car_lane[NCARS], car_dir[NCARS];

static int car_speed[NCARS];
static int car_change[NCARS];   /* pista alvo, -1 = andando */
static int car_chdx[NCARS], car_chdy[NCARS];
static int car_chto[NCARS];     /* coordenada da linha alvo */
static int enemy_cool[NCARS];
static int pause_timer, cars_hidden, game_over_pending;
static int crash_x, crash_y;
static int hud_dirty;
int frame_no;
static unsigned int rng_state;

static unsigned char dot_on[NDOTS];

static void mirror_score(void)
{
    unsigned int pts = (unsigned int)score10 * 10U;
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(pts & 0xFF);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)((pts >> 8) & 0xFF);
}

static int rand100(void)
{
    rng_state = rng_state * 25173U + 13849U;
    return (int)((rng_state >> 8) % 100);
}

static void sync_globals(void)
{
    player_x = car_x16[0] >> 4;
    player_y = car_y16[0] >> 4;
    player_lane = car_lane[0];
    player_speed = car_speed[0];
    enemy_x = car_x16[1] >> 4;
    enemy_y = car_y16[1] >> 4;
    enemy_lane = car_lane[1];
}

/* lado da arena em que o carro esta, pelo sentido de marcha */
static int side_of(int i)
{
    static const unsigned char ccw_side[4] = { 2, 3, 0, 1 };
    if (i == 0)
        return car_dir[i];      /* horario: leste=topo etc. */
    return ccw_side[car_dir[i]];
}

static int gap_center(int divider, int side)
{
    if (side == 0) return CX + gap_off[divider];        /* topo */
    if (side == 2) return CX - gap_off[divider];        /* baixo */
    if (side == 3) return CY + gap_off[divider];        /* esq. */
    return CY - gap_off[divider];                       /* direita */
}

/* Da para trocar de pista agora? So na passagem da parede
 * divisora, longe da esquina da frente. delta +1 = para
 * dentro, -1 = para fora. */
static int can_change(int i, int delta)
{
    int target = car_lane[i] + delta;
    int divider, side, coord, ahead;
    int x = car_x16[i] >> 4, y = car_y16[i] >> 4;
    if (target < 0) return 0;
    if (target >= NLANES) return 0;
    if (car_change[i] >= 0) return 0;
    divider = car_lane[i] < target ? car_lane[i] : target;
    side = side_of(i);
    coord = (side == 0 || side == 2) ? x : y;
    if (iabs(coord - gap_center(divider, side)) > 8)
        return 0;
    if (car_dir[i] == 0)
        ahead = CX + lane_hx[car_lane[i]] - x;
    else if (car_dir[i] == 2)
        ahead = x - (CX - lane_hx[car_lane[i]]);
    else if (car_dir[i] == 1)
        ahead = CY + lane_hy[car_lane[i]] - y;
    else
        ahead = y - (CY - lane_hy[car_lane[i]]);
    return ahead > 14;
}

static void start_change(int i, int delta)
{
    int side = side_of(i);
    int d = delta > 0 ? inward_dir[side]
                      : (inward_dir[side] + 2) & 3;
    car_change[i] = car_lane[i] + delta;
    car_chdx[i] = dir_dx[d];
    car_chdy[i] = dir_dy[d];
    if (side == 0)
        car_chto[i] = CY - lane_hy[car_change[i]];
    else if (side == 2)
        car_chto[i] = CY + lane_hy[car_change[i]];
    else if (side == 3)
        car_chto[i] = CX - lane_hx[car_change[i]];
    else
        car_chto[i] = CX + lane_hx[car_change[i]];
    if (i == 0)
        sfx_start(7);
}

/* ---------------- desenho da arena ---------------- */

/* parede divisora d: retangulo entre as pistas d e d+1, com
 * uma passagem no meio de cada lado (desencontradas). */
static void hwall(int y, int gap, int left, int right)
{
    rect_fast(left, y, gap - 9 - left, 2, C0);
    rect_fast(gap + 10, y, right - gap - 9, 2, C0);
}

static void vwall(int x, int gap, int top, int bottom)
{
    rect_fast(x, top, 2, gap - 9 - top, C0);
    rect_fast(x, gap + 10, 2, bottom - gap - 9, C0);
}

static void draw_divider(int d)
{
    int hx = (lane_hx[d] + lane_hx[d + 1]) >> 1;
    int hy = (lane_hy[d] + lane_hy[d + 1]) >> 1;
    hwall(CY - hy, gap_center(d, 0), CX - hx, CX + hx);
    hwall(CY + hy - 1, gap_center(d, 2), CX - hx, CX + hx);
    vwall(CX - hx, gap_center(d, 3), CY - hy, CY + hy);
    vwall(CX + hx - 1, gap_center(d, 1), CY - hy, CY + hy);
}

static void draw_infield(int ready)
{
    rect_fast(50, 66, 29, 77, C0);
    rect_fast(50, 66, 29, 1, C1);
    rect_fast(50, 142, 29, 1, C1);
    rect_fast(50, 66, 1, 77, C1);
    rect_fast(78, 66, 1, 77, C1);
    draw_text_c(82, "NIVEL", C1, 1);
    draw_num(57, 92, level, 2, C3, 2);
    if (ready)
        draw_text_c(118, "PRONTO", C2, 1);
    else {
        rect_fast(56, 120, 3, 3, C1);
        rect_fast(63, 120, 3, 3, C1);
        rect_fast(70, 120, 3, 3, C1);
    }
}

static void draw_arena(void)
{
    int d;
    rect_fast(2, 18, 124, 173, C1);     /* superficie das pistas */
    rect_fast(2, 18, 124, 2, C0);       /* parede externa */
    rect_fast(2, 189, 124, 2, C0);
    rect_fast(2, 18, 2, 173, C0);
    rect_fast(124, 18, 2, 173, C0);
    for (d = 0; d < 3; d++)
        draw_divider(d);
    draw_infield(0);
}

/* posicao do ponto i, calculada: pistas com 34/28/22/16
 * pontos a cada 16 pixels da linha central (100 no total).
 * Sem arrays de posicao, para caber nos 16 KB. */
static int dot_pos(int i)
{
    static const unsigned char lane_start[NLANES] = { 0, 34, 62, 84 };
    int lane = i >= 84 ? 3 : i >= 62 ? 2 : i >= 34 ? 1 : 0;
    int hx = lane_hx[lane], hy = lane_hy[lane];
    int t = 8 + (i - lane_start[lane]) * 16;
    int x, y;
    if (t < 2 * hx) {
        x = CX - hx + t; y = CY - hy;
    } else if (t < 2 * hx + 2 * hy) {
        x = CX + hx; y = CY - hy + t - 2 * hx;
    } else if (t < 4 * hx + 2 * hy) {
        x = CX + hx - (t - 2 * hx - 2 * hy); y = CY + hy;
    } else {
        x = CX - hx; y = CY + hy - (t - 4 * hx - 2 * hy);
    }
    return (x << 8) | y;
}

static void draw_dots(void)
{
    int i;
    for (i = 0; i < NDOTS; i++)
        if (dot_on[i]) {
            int pos = dot_pos(i);
            rect_fast((pos >> 8) - 1, (pos & 0xFF) - 1, 3, 3, C0);
        }
}

static void draw_hud(void)
{
    int i;
    rect_fast(0, 0, SCR_W, 16, C0);
    draw_text(2, 3, "PTS", C1, 1);
    draw_num(16, 3, score10, 5, C2, 1);
    draw_text(36, 3, "0", C2, 1);
    draw_text(46, 3, "NIV", C1, 1);
    draw_num(60, 3, level, 2, C3, 1);
    rect_fast(74, 4, 3, 3, C1);
    draw_num(80, 3, dots_left, 3, C1, 1);
    for (i = 0; i < lives && i < 5; i++) {
        rect_fast(98 + i * 10, 4, 8, 4, C2);
        plot(101 + i * 10, 5, C1);
        plot(102 + i * 10, 5, C1);
    }
    hud_dirty = 0;
}

/* atualizacao parcial do HUD (placar, contagem, vidas): o HUD
 * inteiro a cada ponto comido derrubava o ritmo do quadro */
static void draw_hud_partial(void)
{
    int i;
    rect_fast(16, 3, 19, 5, C0); /* preserva o zero final */
    draw_num(16, 3, score10, 5, C2, 1);
    rect_fast(80, 3, 11, 5, C0);
    draw_num(80, 3, dots_left, 3, C1, 1);
    rect_fast(98, 3, 30, 6, C0);
    for (i = 0; i < lives && i < 5; i++) {
        rect_fast(98 + i * 10, 4, 8, 4, C2);
        plot(101 + i * 10, 5, C1);
        plot(102 + i * 10, 5, C1);
    }
    hud_dirty = 0;
}

/* ---------------- save-under dos carros ---------------- */
struct under {
    unsigned char bx, y, bw, h, drawn;
    unsigned char data[5 * 15]; /* largura max. 5 bytes, alt. 15 */
};
static struct under unders[NCARS];

static void under_capture(struct under *u, int cx, int cy, int half)
{
    int x0 = cx - half, y0 = cy - half;
    int x1 = cx + half, y1 = cy + half, r;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= SCR_W) x1 = SCR_W - 1;
    if (y1 >= SCR_H) y1 = SCR_H - 1;
    u->bx = x0 >> 2;
    u->bw = (x1 >> 2) - u->bx + 1;
    u->y = y0;
    u->h = y1 - y0 + 1;
    for (r = 0; r < u->h; r++)
        memcpy(u->data + r * 5,
               (unsigned char *)0x8000 + (y0 + r) * 32 + u->bx,
               u->bw);
    u->drawn = 1;
}

static void under_restore(struct under *u)
{
    int r;
    if (!u->drawn)
        return;
    for (r = 0; r < u->h; r++)
        memcpy((unsigned char *)0x8000 + (u->y + r) * 32 + u->bx,
               u->data + r * 5, u->bw);
    u->drawn = 0;
}

/* carro original de blocos {x,y,larg,alt,cor} na orientacao
 * leste (0=casco, 1=destaque, 2=roda escura), rotacionado
 * para os 4 sentidos cardeais: casco, bico, cabine e rodas */
static const signed char car_blocks[] = {
    -5,-3,11,7,0,  4,-2,2,5,1,  -2,-2,4,4,1,
    -4,-4,3,1,2,  2,-4,3,1,2,  -4,4,3,1,2,  2,4,3,1,2,
    127
};

static void draw_car(int cx, int cy, int dir,
                     unsigned char main_c, unsigned char acc_c)
{
    const signed char *t = car_blocks;
    for (; *t != 127; t += 5) {
        int x = t[0], y = t[1], w = t[2], h = t[3];
        int rx, ry, rw, rh;
        unsigned char c = t[4] == 0 ? main_c :
                          t[4] == 1 ? acc_c : C0;
        if (dir == 0) { rx = x; ry = y; rw = w; rh = h; }
        else if (dir == 1) { rx = -y - h + 1; ry = x; rw = h; rh = w; }
        else if (dir == 2) { rx = -x - w + 1; ry = -y - h + 1; rw = w; rh = h; }
        else { rx = y; ry = -x - w + 1; rw = h; rh = w; }
        rect_fast(cx + rx, cy + ry, rw, rh, c);
    }
}

static int car_active(int i)
{
    if (i == 0) return 1;
    return i <= enemies_active;
}

/* ordem de desenho: inimigos primeiro, voce por cima;
 * apagar na ordem inversa restaura o save-under certo */
static const unsigned char draw_order[NCARS] = { 1, 2, 3, 0 };

static void draw_cars(void)
{
    int k, i;
    if (cars_hidden)
        return;
    for (k = 0; k < NCARS; k++) {
        i = draw_order[k];
        if (!car_active(i))
            continue;
        under_capture(&unders[i], car_x16[i] >> 4,
                      car_y16[i] >> 4, 7);
        draw_car(car_x16[i] >> 4, car_y16[i] >> 4, car_dir[i],
                 i == 0 ? C2 : C3, C1);
    }
}

static void erase_cars(void)
{
    int k;
    for (k = NCARS - 1; k >= 0; k--)
        under_restore(&unders[draw_order[k]]);
}

/* ---------------- montagem do nivel ---------------- */

static void build_dots(void)
{
    memset(dot_on, 1, NDOTS);
    dots_left = NDOTS;
}

static void place_car(int i, int lane, int x, int y, int dir)
{
    car_lane[i] = lane;
    car_x16[i] = x << 4;
    car_y16[i] = y << 4;
    car_dir[i] = dir;
    car_change[i] = -1;
    enemy_cool[i] = 0;
}

static void spawn_cars(void)
{
    int base, i;
    place_car(0, 0, 24, CY - lane_hy[0], 0);    /* voce: topo, leste */
    car_speed[0] = PLAYER_BASE_SPEED;
    base = 26 + (level - 1) * 3;
    if (base > 44) base = 44;
    place_car(1, 2, 40, CY + lane_hy[2], 0);    /* baixo, leste */
    place_car(2, 1, CX - lane_hx[1], 64, 1);    /* esquerda, sul */
    place_car(3, 3, CX + lane_hx[3], 144, 3);   /* direita, norte */
    for (i = 1; i < NCARS; i++)
        car_speed[i] = base + (i - 1) * 2;
    sync_globals();
}

static void setup_level(void)
{
    int i;
    enemies_active = level >= 3 ? 3 : level;
    deaths_level = 0;
    bonus_last = 0;
    build_dots();
    spawn_cars();
    for (i = 0; i < NCARS; i++)
        unders[i].drawn = 0;
    cars_hidden = 0;
    clear_screen(C0);
    draw_arena();
    draw_dots();
    draw_hud();
    draw_infield(1);
    pause_kind = 2;                     /* pronto */
    pause_timer = 36;
    sfx_start(6);
    mirror_score();
}

/* ---------------- movimento ---------------- */

static void move_car(int i)
{
    int x16 = car_x16[i], y16 = car_y16[i];
    int lane = car_lane[i], dir = car_dir[i];
    int change = car_change[i];
    int x, y;
    if (change >= 0) {
        /* atravessando a passagem: avanca devagar e anda
         * para o lado ate a linha central da pista alvo */
        int chdx = car_chdx[i], chdy = car_chdy[i];
        int to = car_chto[i], done = 0;
        x16 += dir_dx[dir] * 12 + chdx * 32;
        y16 += dir_dy[dir] * 12 + chdy * 32;
        x = x16 >> 4;
        y = y16 >> 4;
        if (chdx > 0 && x >= to) { x16 = to << 4; done = 1; }
        if (chdx < 0 && x <= to) { x16 = to << 4; done = 1; }
        if (chdy > 0 && y >= to) { y16 = to << 4; done = 1; }
        if (chdy < 0 && y <= to) { y16 = to << 4; done = 1; }
        if (done) {
            lane = change;
            change = -1;
        }
    } else {
        int speed = car_speed[i];
        int left = CX - lane_hx[lane], right = CX + lane_hx[lane];
        int top = CY - lane_hy[lane], bottom = CY + lane_hy[lane];
        x16 += dir_dx[dir] * speed;
        y16 += dir_dy[dir] * speed;
        x = x16 >> 4;
        y = y16 >> 4;
        /* esquina: vira sozinho, no sentido do carro
         * (voce horario, inimigos anti-horario) */
        if (dir == 0 && x >= right) {
            x16 = right << 4;
            dir = i == 0 ? 1 : 3;
        }
        if (dir == 1 && y >= bottom) {
            y16 = bottom << 4;
            dir = i == 0 ? 2 : 0;
        }
        if (dir == 2 && x <= left) {
            x16 = left << 4;
            dir = i == 0 ? 3 : 1;
        }
        if (dir == 3 && y <= top) {
            y16 = top << 4;
            dir = i == 0 ? 0 : 2;
        }
    }
    car_x16[i] = x16;
    car_y16[i] = y16;
    car_lane[i] = lane;
    car_dir[i] = dir;
    car_change[i] = change;
}

/* direcao apertada: se aponta para dentro, tenta entrar;
 * se aponta para fora, tenta sair. Sem passagem, a parede
 * segura o carro na pista (sem batida na parede). */
static void player_steer(int input)
{
    int side = side_of(0);
    int in_d = inward_dir[side];
    int out_d = (in_d + 2) & 3;
    int pressed[4];
    pressed[0] = (input & MOVE_RIGHT) != 0;
    pressed[1] = (input & MOVE_DOWN) != 0;
    pressed[2] = (input & MOVE_LEFT) != 0;
    pressed[3] = (input & MOVE_UP) != 0;
    if (pressed[in_d] && can_change(0, 1))
        start_change(0, 1);
    if (pressed[out_d] && can_change(0, -1))
        start_change(0, -1);
}

/* IA: mira a pista do jogador (os inimigos 2 e 3 miram uma
 * pista ao lado, para cercar) e troca de pista na passagem
 * com probabilidade que sobe com o nivel. Na mesma pista,
 * fica: o encontro de frente e garantido. */
static void enemy_ai(int i)
{
    static const signed char target_off[NCARS] = { 0, 0, -1, 1 };
    int target, delta, aggression;
    if (enemy_cool[i] > 0)
        enemy_cool[i]--;
    if (car_change[i] >= 0)
        return;
    target = car_lane[0] + target_off[i];
    if (target < 0) target = 0;
    if (target >= NLANES) target = NLANES - 1;
    delta = target > car_lane[i] ? 1 :
            target < car_lane[i] ? -1 : 0;
    if (delta == 0)
        return;
    if (!can_change(i, delta))
        return;
    if (enemy_cool[i] > 0)
        return;
    enemy_cool[i] = 40;         /* uma decisao por passagem */
    aggression = 70 + level * 5;
    if (aggression > 95) aggression = 95;
    if (rand100() < aggression)
        start_change(i, delta);
}

/* Coleta: so os pontos vizinhos na pista do jogador (e na
 * pista alvo, durante a troca) sao testados - calcular a
 * posicao dos 100 pontos a cada passo derrubava o ritmo. */
static void collect_lane(int lane)
{
    static const unsigned char lane_start[NLANES] = { 0, 34, 62, 84 };
    static const unsigned char lane_count[NLANES] = { 34, 28, 22, 16 };
    int hx = lane_hx[lane], hy = lane_hy[lane];
    int px = car_x16[0] >> 4, py = car_y16[0] >> 4;
    int side = side_of(0);
    int s, k, dk;
    if (side == 0)
        s = px - (CX - hx);
    else if (side == 1)
        s = 2 * hx + py - (CY - hy);
    else if (side == 2)
        s = 2 * hx + 2 * hy + (CX + hx - px);
    else
        s = 4 * hx + 2 * hy + (CY + hy - py);
    k = s >> 4;
    for (dk = -1; dk <= 1; dk++) {
        int kk = k + dk, idx, pos;
        if (kk < 0) kk += lane_count[lane];
        if (kk >= lane_count[lane]) kk -= lane_count[lane];
        idx = lane_start[lane] + kk;
        if (!dot_on[idx])
            continue;
        pos = dot_pos(idx);
        if (iabs(px - (pos >> 8)) > 5)
            continue;
        if (iabs(py - (pos & 0xFF)) > 5)
            continue;
        dot_on[idx] = 0;
        dots_left--;
        dots_eaten++;
        score10 += DOT_POINTS / 10;
        rect_fast((pos >> 8) - 1, (pos & 0xFF) - 1, 3, 3, C1);
        hud_dirty = 1;
        mirror_score();
        sfx_start(1);
    }
}

static void collect_dots(void)
{
    collect_lane(car_lane[0]);
    if (car_change[0] >= 0)
        collect_lane(car_change[0]);
}

static void draw_burst(int cx, int cy)
{
    rect_fast(cx - 7, cy - 1, 15, 3, C3);
    rect_fast(cx - 1, cy - 7, 3, 15, C3);
    rect_fast(cx - 5, cy - 5, 3, 3, C1);
    rect_fast(cx + 3, cy - 5, 3, 3, C1);
    rect_fast(cx - 5, cy + 3, 3, 3, C1);
    rect_fast(cx + 3, cy + 3, 3, 3, C1);
    rect_fast(cx - 2, cy - 2, 5, 5, C2);
}

static void start_crash(int enemy)
{
    lives--;
    crashes++;
    deaths_level++;
    crash_x = ((car_x16[0] >> 4) + (car_x16[enemy] >> 4)) >> 1;
    crash_y = ((car_y16[0] >> 4) + (car_y16[enemy] >> 4)) >> 1;
    cars_hidden = 1;
    draw_burst(crash_x, crash_y);
    pause_kind = 1;
    pause_timer = 36;
    hud_dirty = 1;
    sfx_start(2);
}

static void start_level_clear(void)
{
    bonus_last = deaths_level == 0 ? CLEAR_BONUS : 0;
    score10 += bonus_last / 10;
    mirror_score();
    cars_hidden = 1;
    panel(12, 70, 104, 54, C0, C1);
    draw_text_c(78, "ARENA LIMPA!", C2, 2);
    if (bonus_last > 0) {
        draw_text(38, 98, "BONUS", C1, 1);
        draw_num(62, 98, bonus_last, 3, C3, 1);
    } else {
        draw_text_c(98, "SEM BONUS", C1, 1);
    }
    draw_text(34, 110, "VEM O NIVEL", C1, 1);
    draw_num(82, 110, level + 1, 2, C3, 1);
    pause_kind = 3;
    pause_timer = 90;
    hud_dirty = 1;
    sfx_start(3);
}

static void pause_step(void)
{
    if (--pause_timer > 0)
        return;
    if (pause_kind == 1) {              /* explosao acabou */
        if (lives <= 0) {
            game_over_pending = 1;
            pause_kind = 0;
            return;
        }
        spawn_cars();                   /* pontos ficam comidos */
        cars_hidden = 0;
        clear_screen(C0);
        draw_arena();
        draw_dots();
        draw_hud();
        draw_infield(1);
        pause_kind = 2;
        pause_timer = 36;
        sfx_start(6);
    } else if (pause_kind == 3) {       /* arena limpa */
        level++;
        setup_level();
    } else {                            /* pronto: valendo */
        pause_kind = 0;
        draw_infield(0);
    }
}

static void game_step(int input, int accel)
{
    int i;
    if (pause_kind != 0) {
        pause_step();
        return;
    }
    if (accel) {
        car_speed[0] += 2;
        if (car_speed[0] > PLAYER_MAX_SPEED)
            car_speed[0] = PLAYER_MAX_SPEED;
    } else {
        car_speed[0] -= 1;
        if (car_speed[0] < PLAYER_BASE_SPEED)
            car_speed[0] = PLAYER_BASE_SPEED;
    }
    player_steer(input);
    move_car(0);
    for (i = 1; i < NCARS; i++) {
        if (!car_active(i))
            continue;
        enemy_ai(i);
        move_car(i);
    }
    collect_dots();
    sync_globals();
    for (i = 1; i < NCARS; i++) {
        int dx, dy;
        if (!car_active(i))
            continue;
        dx = player_x - (car_x16[i] >> 4);
        dy = player_y - (car_y16[i] >> 4);
        if (dx * dx + dy * dy < 72) {
            start_crash(i);
            return;
        }
    }
    if (dots_left <= 0)
        start_level_clear();
}

static void play_game(void)
{
    unsigned int last_ticks = ticks;
    int tick_acc = 0;
    score10 = 0;
    lives = START_LIVES;
    level = 1;
    crashes = 0;
    dots_eaten = 0;
    game_over_pending = 0;
    game_state = 1;
    pause_kind = 2;     /* setup_level desenha a arena */
    setup_level();
    for (;;) {
        int input, accel, dt, step;
        unsigned int now = ticks;
        tick_acc += (int)(now - last_ticks);
        last_ticks = now;
        dt = tick_acc / 12;     /* media exata de 30 passos/s */
        tick_acc -= dt * 12;
        if (dt < 1) dt = 1;
        if (dt > 3) {
            dt = 3;
            tick_acc = 0;
        }
        frame_no++;
        input = read_input();
        accel = control_joystick_mode ? input_fire_joy
                                      : input_fire_key;
        erase_cars();
        for (step = 0; step < dt; step++)
            game_step(input, accel);
        draw_cars();
        if (hud_dirty && (frame_no & 7) == 0)
            draw_hud_partial();
        sfx_tick(dt,
                 pause_kind == 0 ?
                     680 - car_speed[0] * 7 : 0,
                 pause_kind == 1 ? 12 : 0);
        if (game_over_pending)
            return;
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo ---------------- */

static void draw_title(void)
{
    game_state = 0;
    z80_outp(0x80, 0x98);               /* CG6 CSS=0 */
    level = 1;
    build_dots();
    clear_screen(C0);
    draw_arena();
    draw_dots();
    draw_car(24, CY - lane_hy[0], 0, C2, C1);   /* voce no topo */
    draw_car(104, CY + lane_hy[0], 2, C3, C1);  /* inimigo embaixo */
    draw_car(CX + lane_hx[0], 64, 3, C3, C1);   /* inimigo na direita */
    rect_fast(0, 0, SCR_W, 16, C0);
    draw_text_c(5, "DODGE EM", C1, 2);
    panel(14, 52, 100, 96, C0, C1);
    draw_text_c(58, "MC-1000", C2, 2);
    draw_text_c(76, "COLETE OS 100 PONTOS", C1, 1);
    draw_text_c(85, "FUJA DOS CARROS", C1, 1);
    draw_text_c(94, "DIRECAO TROCA DE PISTA", C1, 1);
    draw_text_c(103, "NAS PASSAGENS", C1, 1);
    draw_text_c(112, "BOTAO ACELERA", C1, 1);
    draw_text_c(122, "MARCELO COELHO SILVA", C1, 1);
    if (hi_score10 > 0) {
        panel(24, 152, 80, 11, C0, C1);
        draw_text(30, 155, "RECORDE", C3, 1);
        draw_num(62, 155, hi_score10, 5, C3, 1);
        draw_text(82, 155, "0", C3, 1);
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
            rng_state ^= (unsigned int)ticks;
            sound_off();
            sfx_start(4);
            return;
        }
        prev = input;
        sfx_tick(1, 0, 0);
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(20, 133, 88, 9, C0);
            if ((frame_no >> 4) & 1)
                draw_text_c(134, "M TECLADO FOGO JOY", C1, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    game_state = 2;
    if (score10 > hi_score10)
        hi_score10 = score10;
    clear_screen(C0);
    draw_arena();
    draw_dots();
    draw_hud();
    panel(14, 58, 100, 84, C0, C1);
    draw_text_c(66, "FIM DE JOGO", C3, 2);
    draw_text(34, 86, "PONTOS", C1, 1);
    draw_num(62, 86, score10, 5, C2, 1);
    draw_text(82, 86, "0", C2, 1);
    draw_text(34, 96, "NIVEL", C1, 1);
    draw_num(62, 96, level, 2, C3, 1);
    draw_text(34, 106, "RECORDE", C1, 1);
    draw_num(66, 106, hi_score10, 5, C3, 1);
    draw_text(86, 106, "0", C3, 1);
    draw_text_c(122, "MARCELO COELHO SILVA", C1, 1);
    sfx_start(5);
    for (;;) {
        input = read_input();
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            sound_off();
            return;
        }
        prev = input;
        sfx_tick(1, 0, 0);
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(34, 130, 60, 7, C0);
            if ((frame_no >> 4) & 1)
                draw_text_c(122, "FOGO VOLTA", C1, 1);
        }
    }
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
    memset((void *)page, 0xFF, 256);    /* servicos desligados */
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    memset((void *)MC_RECORD, 0, 16);
    memset((void *)MC_KEY0, 0xFF, 4);
    *MC_JOB = 0xC9;                     /* RET */
    *MC_SCOREA = 0;
    *MC_SCOREB = 0;
    *MC_SHAPE0 = 0xFF;
    *MC_JOBM = 0xC9;                    /* RET */
    page[0x39] = 0;
    page[0x42] = 0;
    page[0x4B] = 0;
    page[0x5E] = 0;
    *MC_DSNAM = 0x8000;
    *MC_DENAM = 0x8200;
}

int main(void)
{
    hi_score10 = 0;
    level = 1;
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
        title_screen();
        play_game();
        game_over_screen();
    }
    return 0;
}

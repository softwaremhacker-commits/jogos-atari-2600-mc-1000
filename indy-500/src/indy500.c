/*
 * INDY 500 MC-1000 - conversao homebrew para o CCE MC-1000
 * --------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo
 * +mc1000), inspirada na mecanica classica de corrida vista
 * de cima (Indy 500, Atari 2600, conjunto MC 1000 Software):
 * pistas fechadas variadas (oval, oito e circuito), carro com
 * direcao rotativa e aceleracao, derrapagem nas pistas de
 * gelo, voltas contadas e relogio. Nenhum codigo, desenho ou
 * som do cartucho original foi copiado; pistas, carros e sons
 * sao originais. O original e para 2 jogadores (controles
 * giratorios); aqui e 1 jogador contra a IA (declarado no
 * README), que segue a pista pelos pontos de controle.
 * Credito: Marcelo Coelho Silva.
 *
 * Motor reaproveitado dos portes anteriores (Freeway/H.E.R.O./
 * Combat MC-1000):
 *  - Modo de jogo do MC-1000: fita principal -subtype=gaming
 *    (TLOAD, origem 0x0100, entrada 0x0200), pagina de
 *    variaveis 0x0100-0x01FF reinicializada na partida,
 *    voltas espelhadas em MC_SCOREA/MC_SCOREB e IRQ da ROM
 *    NAO encadeada. IRQ propria de 368 Hz so contando ticks;
 *    movimento compensado por dt (30 passos/s em media).
 *  - Desenho incremental: pista desenhada uma vez por corrida;
 *    carros com save-under (bytes da VRAM sob o carro guardados
 *    e restaurados ao apagar). Nada de apagar a tela por quadro.
 *  - AY-3-8910 direto, reg7 reescrito a cada varredura.
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o
 *    modo: fogo = joystick (Q freia); M/espaco = teclado
 *    (Q acelera, A freia/re, O/P giram o volante).
 *
 * VIDEO: CG6 do MC6847 - 128x192, 4 cores, VRAM em 0x8000.
 * Pistas normais porta 0x80 = 0x98 (CSS=0: verde/amarelo/
 * azul/vermelho - grama verde, pista amarela, voce azul,
 * IA vermelha); gelo porta 0x9A (CSS=1: buff/ciano/magenta/
 * laranja - neve buff, gelo ciano, voce magenta, IA laranja).
 * CG6 e nao RG6 porque a corrida vive de distinguir os dois
 * carros e a pista do entorno por cor; em RG6/HGR (256x192,
 * 2 cores) carros, pista e grama seriam branco sobre preto.
 * Custo declarado: metade da resolucao horizontal.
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
#define ARENA_TOP 16
#define RACE_LAPS 5
#define TIME_CAP_STEPS (150 * 30)   /* teto de 2:30 */
#define TRACK_HALF_W 11

/* selecoes do titulo: 0 oval, 1 oito, 2 circuito,
 * 3 gelo oval, 4 gelo oito */
#define NSEL 5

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

static void draw_num(int x, int y, int value, int digits,
                     unsigned char c)
{
    char buf[3];
    if (value < 0) value = 0;
    if (digits == 2) {
        buf[0] = (char)('0' + value / 10);
        buf[1] = (char)('0' + value % 10);
        buf[2] = 0;
    } else {
        buf[0] = (char)('0' + value);
        buf[1] = 0;
    }
    draw_text(x, y, buf, c, 1);
}

struct txt { unsigned char y, c, scale; const char *s; };
static void draw_texts_c(const struct txt *t, int n)
{
    for (; n > 0; n--, t++)
        draw_text_c(t->y, t->s, t->c, t->scale);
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
static int sfx_kind;    /* 1 tiro 2 ricochete 3 explosao
                           4 selecao 5 vitoria 6 derrota */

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

static void draw_line(int x0, int y0, int x1, int y1, unsigned char c)
{
    int dx = iabs(x1 - x0), dy = -iabs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    for (;;) {
        plot(x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

/* disco: octogono de 3 retangulos (carimbos da pista) */
static void draw_disc(int cx, int cy, int r, unsigned char c)
{
    int q = r >> 1;
    rect_fast(cx - r, cy - q, 2 * r + 1, 2 * q + 1, c);
    rect_fast(cx - q, cy - r, 2 * q + 1, r, c);
    rect_fast(cx - q, cy + q + 1, 2 * q + 1, r - q, c);
}

/* efeitos: 1 checkpoint 2 batida 3 volta 4 selecao
 * 5 vitoria 6 derrota 7 contagem 8 largada 9 buzina */
static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 6 : (kind == 2) ? 10 :
                 (kind == 3) ? 24 : (kind == 4) ? 6 :
                 (kind == 5) ? 60 : (kind == 6) ? 45 :
                 (kind == 9) ? 12 : 10;
}

static void sfx_tick(int dt, int skid, int engine)
{
    if (sfx_frames > 0) {
        int period, vol = 10;
        sfx_frames -= dt;
        if (sfx_frames <= 0) {
            ay_tone(0, 0, 0);
        } else {
            if (sfx_kind == 1)
                period = 160;                   /* checkpoint */
            else if (sfx_kind == 2)
                period = 500 - sfx_frames * 20; /* batida */
            else if (sfx_kind == 3) {
                static const int lap_notes[4] = { 255, 191, 152, 127 };
                period = lap_notes[(24 - sfx_frames) >> 3 > 3 ? 3 :
                               (24 - sfx_frames) >> 3];
                vol = 11;
            } else if (sfx_kind == 5) {
                static const int notes[8] = {
                    255, 191, 152, 127, 95, 76, 64, 57
                };
                period = notes[(60 - sfx_frames) >> 3];
                vol = 11;
            } else if (sfx_kind == 6)
                period = 200 + (45 - sfx_frames) * 12;
            else if (sfx_kind == 7)
                period = 320;                   /* contagem */
            else if (sfx_kind == 8)
                period = 140;                   /* largada */
            else if (sfx_kind == 9)
                period = 210;                   /* buzina */
            else
                period = 120;                   /* selecao */
            ay_tone(0, period, vol);
        }
    }
    ay_noise(9, skid ? 9 : 0);          /* derrapagem */
    ay_tone(1, engine, engine ? 4 : 0); /* ronco do motor */
}

/* ---------------- estado do jogo ----------------
 * Posicoes/velocidades em ponto fixo de 4 bits (1/16 de pixel
 * por passo de ~1/30 s). Angulo em 16 direcoes (0 = leste,
 * cresce no sentido horario, y para baixo). A velocidade e
 * um vetor proprio: no gelo ela demora a acompanhar o volante
 * (derrapagem); no asfalto a componente lateral morre rapido
 * (aderencia). */

static const signed char dir_x[16] = {
    16, 15, 11, 6, 0, -6, -11, -15,
    -16, -15, -11, -6, 0, 6, 11, 15
};
static const signed char dir_y[16] = {
    0, 6, 11, 15, 16, 15, 11, 6,
    0, -6, -11, -15, -16, -15, -11, -6
};

int sel_idx;            /* pista escolhida no titulo */
int track_idx;          /* 0 oval, 1 oito, 2 circuito */
int ice_mode;           /* 1 = pista de gelo */
int game_state;         /* 0 titulo, 1 corrida, 2 fim */
int lap_p, lap_e;       /* voltas completadas */
int cp_p, cp_e;         /* proximo checkpoint (0..3) */
int race_time_steps;    /* relogio da corrida (passos) */
int countdown_steps;
int winner;             /* 0 voce, 1 IA, 2 empate */
int player_x, player_y, player_angle;
int enemy_x, enemy_y, enemy_angle;
int player_x16, player_y16, player_vx, player_vy;
int enemy_x16, enemy_y16, enemy_vx, enemy_vy;
int player_speed;       /* componente p/ frente (1/16 px/passo) */
int enemy_wp;           /* proximo ponto da pista da IA */
int bumps;              /* batidas entre os carros */
int off_track_p;        /* 1 = voce fora da pista (grama/neve) */
int difficulty, wins;   /* sobe a cada corrida vencida */

static int p_turn_t, e_turn_t;
static int ai_t, ai_steer, ai_thrust, ai_brake;
static int bump_cool, hud_dirty, hud_t, frame_no;
static int lat_p;
static unsigned int rng_state;

static void mirror_laps(void)
{
    *(volatile unsigned char *)0x0123 = (unsigned char)lap_p;
    *(volatile unsigned char *)0x0124 = (unsigned char)lap_e;
}

/* ---------------- pistas ----------------
 * Linha central por pontos {x,y} em volta fechada, originais.
 * A mesma geometria desenha a pista (carimbos), diz se o carro
 * esta nela (distancia ao segmento), guia a IA (segue os
 * pontos) e conta voltas (checkpoints nos quartos do tracado,
 * em ordem: cortar caminho pela grama nao conta volta). */
static const unsigned char pts_oval[] = {
    64,168, 86,160, 102,136, 108,104, 102,72, 86,48,
    64,40, 42,48, 26,72, 20,104, 26,136, 42,160
};
static const unsigned char pts_oito[] = {
    64,104, 88,88, 100,64, 88,40, 64,32, 40,40, 28,64, 40,88,
    64,104, 40,120, 28,144, 40,168, 64,176, 88,168, 100,144, 88,120
};
static const unsigned char pts_circuito[] = {
    64,176, 96,168, 108,128, 104,72, 88,40,
    64,60, 40,40, 24,72, 20,128, 32,168
};
static const unsigned char *const track_pts[3] = {
    pts_oval, pts_oito, pts_circuito
};
static const unsigned char track_n[3] = { 12, 16, 10 };

static int pt_x(int i)
{
    return track_pts[track_idx][(i % track_n[track_idx]) * 2];
}
static int pt_y(int i)
{
    return track_pts[track_idx][(i % track_n[track_idx]) * 2 + 1];
}

/* checkpoint k (0..3): ponto no k-esimo quarto do tracado */
static int cp_pt(int k)
{
    return (k * track_n[track_idx]) >> 2;
}

/* distancia^2 a um ponto da pista ja expandido em cur_x/cur_y
 * (definidos abaixo, preenchidos na largada) */
static unsigned char cur_x[17], cur_y[17];
static int dist2_cur(int x, int y, int i)
{
    int dx = x - cur_x[i], dy = y - cur_y[i];
    return dx * dx + dy * dy;
}

/* Segmentos pre-calculados na largada: sem divisao longa por
 * passo (o teste de distancia usa produto cruzado comparado a
 * 11*|segmento|, com rejeicao rapida pela caixa do segmento). */
static int seg_cmax[16];

static int isqrt_int(int v)
{
    int r = 0;
    while ((r + 1) * (r + 1) <= v)
        r++;
    return r;
}

static void build_segments(void)
{
    int i, n = track_n[track_idx];
    for (i = 0; i <= n; i++) {
        cur_x[i] = (unsigned char)pt_x(i);
        cur_y[i] = (unsigned char)pt_y(i);
    }
    for (i = 0; i < n; i++) {
        int dx = cur_x[i + 1] - cur_x[i];
        int dy = cur_y[i + 1] - cur_y[i];
        seg_cmax[i] = TRACK_HALF_W * isqrt_int(dx * dx + dy * dy);
    }
}

static int on_seg(int i, int x, int y)
{
    int ax = cur_x[i], ay = cur_y[i];
    int bx = cur_x[i + 1], by = cur_y[i + 1];
    int dx = bx - ax, dy = by - ay;
    int apx, apy, dot, cross;
    if (x < (ax < bx ? ax : bx) - TRACK_HALF_W ||
        x > (ax > bx ? ax : bx) + TRACK_HALF_W ||
        y < (ay < by ? ay : by) - TRACK_HALF_W ||
        y > (ay > by ? ay : by) + TRACK_HALF_W)
        return 0;
    apx = x - ax;
    apy = y - ay;
    dot = apx * dx + apy * dy;
    if (dot <= 0)
        return apx * apx + apy * apy <= TRACK_HALF_W * TRACK_HALF_W;
    if (dot >= dx * dx + dy * dy) {
        int bpx = x - bx, bpy = y - by;
        return bpx * bpx + bpy * bpy <= TRACK_HALF_W * TRACK_HALF_W;
    }
    cross = apx * dy - apy * dx;
    if (cross < 0)
        cross = -cross;
    return cross <= seg_cmax[i];
}

/* dica: o carro anda devagar, o segmento dele quase sempre e
 * o mesmo ou o vizinho; so varre a pista toda se sair dela */
static int p_seg, e_seg;
static int on_track_hint(int x, int y, int owner)
{
    int i, n = track_n[track_idx];
    int hint = owner ? e_seg : p_seg;
    for (i = -1; i <= 1; i++) {
        int j = hint + i;
        if (j < 0) j += n;
        if (j >= n) j -= n;
        if (on_seg(j, x, y)) {
            if (owner) e_seg = j; else p_seg = j;
            return 1;
        }
    }
    for (i = 0; i < n; i++)
        if (on_seg(i, x, y)) {
            if (owner) e_seg = i; else p_seg = i;
            return 1;
        }
    return 0;
}

static int angle_to(int dx, int dy)
{
    int i, best = 0;
    int best_dot = -10000;
    for (i = 0; i < 16; i++) {
        int dot = dx * dir_x[i] + dy * dir_y[i];
        if (dot > best_dot) {
            best_dot = dot;
            best = i;
        }
    }
    return best;
}

/* ---------------- cenario e HUD ----------------
 * Normal (CSS=0): grama C0, pista C1, borda/IA C3, voce C2.
 * Gelo (CSS=1): neve C0, gelo C1, borda/IA C3, voce C2. */

static void draw_hud(void)
{
    int sec = race_time_steps / 30;
    rect_fast(0, 0, SCR_W, 13, C0);
    draw_text(2, 3, "VOCE", C2, 1);
    draw_text(20, 3, "V", C2, 1);
    draw_num(24, 3, lap_p >= RACE_LAPS ? RACE_LAPS : lap_p + 1, 1, C2);
    draw_text(28, 3, "/", C2, 1);
    draw_num(32, 3, RACE_LAPS, 1, C2);
    if (countdown_steps > 0) {
        draw_num(62, 3, countdown_steps / 15 + 1, 1, C3);
    } else if (countdown_steps > -30) {
        draw_text(56, 3, "VAI!", C3, 1);
    } else {
        draw_num(52, 3, sec / 60, 1, C3);
        draw_text(56, 3, ":", C3, 1);
        draw_num(60, 3, sec % 60, 2, C3);
    }
    draw_text(92, 3, "IA", C3, 1);
    draw_text(102, 3, "V", C3, 1);
    draw_num(106, 3, lap_e >= RACE_LAPS ? RACE_LAPS : lap_e + 1, 1, C3);
    draw_text(110, 3, "/", C3, 1);
    draw_num(114, 3, RACE_LAPS, 1, C3);
    hud_dirty = 0;
}

/* carimba discos ao longo da linha central */
static void stamp_track(int r, unsigned char c)
{
    int i, s, steps, n = track_n[track_idx];
    for (i = 0; i < n; i++) {
        int ax = pt_x(i), ay = pt_y(i);
        int bx = pt_x(i + 1), by = pt_y(i + 1);
        int dx = bx - ax, dy = by - ay;
        steps = (iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy)) / 3 + 1;
        for (s = 0; s < steps; s++)
            draw_disc(ax + dx * s / steps, ay + dy * s / steps, r, c);
    }
}

static void draw_track(void)
{
    int i, s, steps, n = track_n[track_idx];
    unsigned int seed = 0xACE1;
    clear_screen(C0);
    /* textura da grama/neve: pontinhos deterministicos */
    for (i = 0; i < 220; i++) {
        seed = seed * 25173U + 13849U;
        plot((seed >> 8) & 127, ARENA_TOP + ((seed >> 3) % 174), C1);
    }
    stamp_track(TRACK_HALF_W + 2, C3);  /* borda */
    stamp_track(TRACK_HALF_W, C1);      /* pista */
    /* tracejado central */
    for (i = 0; i < n; i++) {
        int ax = pt_x(i), ay = pt_y(i);
        int bx = pt_x(i + 1), by = pt_y(i + 1);
        steps = (iabs(bx - ax) > iabs(by - ay) ?
                 iabs(bx - ax) : iabs(by - ay)) / 9 + 1;
        for (s = 0; s < steps; s += 2)
            rect_fast(ax + (bx - ax) * s / steps - 1,
                      ay + (by - ay) * s / steps - 1, 2, 2, C0);
    }
    /* linha de largada quadriculada, perpendicular ao tracado */
    {
        int ang = angle_to(pt_x(1) - pt_x(0), pt_y(1) - pt_y(0));
        int px = dir_x[(ang + 4) & 15], py = dir_y[(ang + 4) & 15];
        int off;
        for (off = -10; off <= 10; off += 3)
            rect_fast(pt_x(0) + px * off / 16 - 1,
                      pt_y(0) + py * off / 16 - 1, 3, 3,
                      ((off + 10) / 3) & 1 ? C2 : C3);
    }
    draw_hud();
}

/* ---------------- save-under dos carros ---------------- */
struct under {
    int bx, y, bw, h, drawn;
    unsigned char data[8 * 27];
};
static struct under under_p, under_e;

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
        memcpy(u->data + r * 8,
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
               u->data + r * 8, u->bw);
    u->drawn = 0;
}

/* carro original por blocos {frente, lado, tamanho, cor 0/1}:
 * casco alongado, bico, cockpit e 4 rodas no destaque */
static const signed char blk_car[] = {
    -6,0,5,0, -1,0,6,0, 4,0,5,0, 8,0,3,0,
    -4,-5,3,1, 4,-5,3,1, -4,5,3,1, 4,5,3,1,
    127
};

static void draw_car(int cx, int cy, int ang,
                     unsigned char main_c, unsigned char acc_c)
{
    const signed char *t = blk_car;
    int dx = dir_x[ang], dy = dir_y[ang];
    for (; *t != 127; t += 4) {
        int bx = cx + ((dx * t[0] - dy * t[1]) >> 4);
        int by = cy + ((dy * t[0] + dx * t[1]) >> 4);
        rect_fast(bx - (t[2] >> 1), by - (t[2] >> 1),
                  t[2], t[2], t[3] ? acc_c : main_c);
    }
    plot(cx, cy, acc_c);                /* cockpit */
}

static void draw_cars(void)
{
    under_capture(&under_p, player_x, player_y, 11);
    draw_car(player_x, player_y, player_angle, C2, C0);
    under_capture(&under_e, enemy_x, enemy_y, 11);
    draw_car(enemy_x, enemy_y, enemy_angle, C3, C0);
}

static void erase_cars(void)
{
    under_restore(&under_e);
    under_restore(&under_p);
}

/* ---------------- fisica do carro ----------------
 * owner 0 = voce, 1 = IA. steer -1/0/1 gira o volante nas 16
 * direcoes; thrust acelera p/ frente do volante; brake freia
 * e, parado, engata a re. A velocidade e vetor: decompoe em
 * frente/lateral do volante, a lateral e retida conforme a
 * aderencia (asfalto 6/16 por passo, gelo 15/16: derrapa) e
 * recompõe. Fora da pista (grama/neve) o teto cai e arrasta. */
static void move_car(int owner, int steer, int thrust, int brake,
                     int max_speed)
{
    int x16 = owner ? enemy_x16 : player_x16;
    int y16 = owner ? enemy_y16 : player_y16;
    int vx = owner ? enemy_vx : player_vx;
    int vy = owner ? enemy_vy : player_vy;
    int ang = owner ? enemy_angle : player_angle;
    int turn_t = owner ? e_turn_t : p_turn_t;
    int dx, dy, fwd, lat, off, cap;

    if (steer && --turn_t <= 0) {
        ang = (ang + (steer > 0 ? 1 : 15)) & 15;
        turn_t = ice_mode ? 4 : 3;
    }
    if (!steer)
        turn_t = 0;
    dx = dir_x[ang];
    dy = dir_y[ang];
    fwd = (vx * dx + vy * dy) >> 4;
    lat = (-vx * dy + vy * dx) >> 4;
    lat = lat * (ice_mode ? 15 : 6) >> 4;       /* aderencia */
    off = !on_track_hint(x16 >> 4, y16 >> 4, owner);
    if (thrust)
        fwd += ice_mode ? 1 : 2;                /* gelo patina */
    if (brake) {
        if (fwd > 0) {
            fwd -= ice_mode ? 2 : 4;
            if (fwd < 0) fwd = 0;
        } else {
            fwd -= 1;                           /* re */
        }
    }
    fwd -= fwd >> 6;                            /* arrasto */
    if (off)
        fwd -= fwd >> 3;                        /* grama/neve */
    cap = off ? 18 : max_speed;
    if (fwd > cap)
        fwd -= (fwd - cap + 3) >> 2;
    if (fwd < -16)
        fwd = -16;
    vx = (dx * fwd - dy * lat) >> 4;
    vy = (dy * fwd + dx * lat) >> 4;
    if (iabs(dx) == 11) {       /* compensa a diagonal 11,11 */
        vx += vx >> 4;
        vy += vy >> 4;
    }
    x16 += vx;
    y16 += vy;
    if (x16 < 6 * 16)   { x16 = 6 * 16;   vx = -(vx >> 1); }
    if (x16 > 121 * 16) { x16 = 121 * 16; vx = -(vx >> 1); }
    if (y16 < 22 * 16)  { y16 = 22 * 16;  vy = -(vy >> 1); }
    if (y16 > 185 * 16) { y16 = 185 * 16; vy = -(vy >> 1); }

    if (owner) {
        enemy_x16 = x16; enemy_y16 = y16;
        enemy_vx = vx; enemy_vy = vy;
        enemy_angle = ang; e_turn_t = turn_t;
    } else {
        player_x16 = x16; player_y16 = y16;
        player_vx = vx; player_vy = vy;
        player_angle = ang; p_turn_t = turn_t;
        player_speed = fwd;
        lat_p = lat;
        off_track_p = off;
    }
}

/* ---------------- IA ----------------
 * Segue os pontos da linha central: mira o proximo ponto,
 * gira o volante para ele, acelera alinhada e freia nas
 * curvas fechadas. Dificuldade (corridas vencidas por voce):
 * teto de velocidade maior. Mesma fisica e gelo que voce. */
static void ai_step(void)
{
    if (dist2_cur(enemy_x, enemy_y, enemy_wp) < 15 * 15)
        enemy_wp = (enemy_wp + 1) % track_n[track_idx];
    if (--ai_t <= 0) {
        int diff, spd;
        ai_t = 3;
        diff = (angle_to(cur_x[enemy_wp] - enemy_x,
                         cur_y[enemy_wp] - enemy_y) -
                enemy_angle) & 15;
        if (diff > 8) diff -= 16;
        ai_steer = diff > 0 ? 1 : diff < 0 ? -1 : 0;
        spd = iabs(enemy_vx) > iabs(enemy_vy) ?
              iabs(enemy_vx) : iabs(enemy_vy);
        ai_brake = iabs(diff) >= 5 && spd > 24;
        ai_thrust = iabs(diff) <= 3 && !ai_brake;
    }
    move_car(1, ai_steer, ai_thrust, ai_brake,
             39 + difficulty * 2);
}

/* checkpoint em ordem; fechar o checkpoint 0 completa a volta.
 * Retorna 1 se esse carro completou a corrida. */
static int check_checkpoint(int owner)
{
    int *cp = owner ? &cp_e : &cp_p;
    int *lap = owner ? &lap_e : &lap_p;
    int x = owner ? enemy_x : player_x;
    int y = owner ? enemy_y : player_y;
    if (dist2_cur(x, y, cp_pt(*cp)) > 20 * 20)
        return 0;
    if (*cp == 0) {
        (*lap)++;
        *cp = 1;
        mirror_laps();
        hud_dirty = 1;
        if (!owner)
            sfx_start(3);               /* volta sua */
        return *lap >= RACE_LAPS;
    }
    *cp = (*cp + 1) & 3;
    if (!owner)
        sfx_start(1);
    return 0;
}

static int progress_of(int lap, int cp)
{
    return lap * 4 + (cp == 0 ? 3 : cp - 1);
}

/* batida entre os carros: empurra, iguala velocidades, som */
static void car_collision(void)
{
    int dx = player_x - enemy_x, dy = player_y - enemy_y;
    int tvx, tvy;
    if (bump_cool > 0) {
        bump_cool--;
        return;
    }
    if (dx * dx + dy * dy >= 81)
        return;
    bump_cool = 20;
    bumps++;
    sfx_start(2);
    player_x16 += (dx >= 0 ? 32 : -32);
    enemy_x16 -= (dx >= 0 ? 32 : -32);
    player_y16 += (dy >= 0 ? 32 : -32);
    enemy_y16 -= (dy >= 0 ? 32 : -32);
    tvx = (player_vx + enemy_vx) >> 1;
    tvy = (player_vy + enemy_vy) >> 1;
    player_vx = tvx; enemy_vx = tvx;
    player_vy = tvy; enemy_vy = tvy;
}

/* ---------------- corrida ---------------- */

static void setup_race(void)
{
    int ang, fx, fy, px, py;
    track_idx = sel_idx == 3 ? 0 : sel_idx == 4 ? 1 : sel_idx;
    ice_mode = sel_idx >= 3;
    z80_outp(0x80, ice_mode ? 0x9A : 0x98);     /* CSS */
    lap_p = 0; lap_e = 0;
    cp_p = 1; cp_e = 1;         /* 1o alvo: quarto da pista */
    race_time_steps = 0;
    countdown_steps = 45;       /* 3-2-1 no HUD */
    winner = 2;
    bumps = 0;
    bump_cool = 0;
    hud_t = 30;
    lat_p = 0;
    player_speed = 0;
    off_track_p = 0;
    ai_t = 0; ai_steer = 0; ai_thrust = 0; ai_brake = 0;
    p_turn_t = 0; e_turn_t = 0;
    /* largada escalonada atras da linha, rumo ao ponto 1 */
    ang = angle_to(pt_x(1) - pt_x(0), pt_y(1) - pt_y(0));
    fx = dir_x[ang]; fy = dir_y[ang];
    px = dir_x[(ang + 4) & 15]; py = dir_y[(ang + 4) & 15];
    player_angle = ang;
    enemy_angle = ang;
    player_x16 = (pt_x(0) << 4) - fx * 6 + px * 5;
    player_y16 = (pt_y(0) << 4) - fy * 6 + py * 5;
    enemy_x16 = (pt_x(0) << 4) - fx * 11 - px * 5;
    enemy_y16 = (pt_y(0) << 4) - fy * 11 - py * 5;
    player_vx = 0; player_vy = 0;
    enemy_vx = 0; enemy_vy = 0;
    enemy_wp = 1;
    p_seg = 0; e_seg = 0;
    player_x = player_x16 >> 4; player_y = player_y16 >> 4;
    enemy_x = enemy_x16 >> 4; enemy_y = enemy_y16 >> 4;
    under_p.drawn = 0;
    under_e.drawn = 0;
    mirror_laps();
    build_segments();
    draw_track();
    draw_cars();
    game_state = 1;
}

/* um passo de ~1/30 s; retorna 0 quando a corrida acaba */
static int race_step(int input, int prev_input)
{
    int steer, thrust, brake;
    if (countdown_steps > -30) {
        if (countdown_steps == 45 || countdown_steps == 30 ||
            countdown_steps == 15)
            sfx_start(7);
        if (countdown_steps == 0)
            sfx_start(8);                       /* VAI! */
        countdown_steps--;
        if (countdown_steps % 15 == 0)
            hud_dirty = 1;
        if (countdown_steps >= 0)
            return 1;           /* carros parados na largada */
    }
    race_time_steps++;
    if (--hud_t <= 0) {
        hud_t = 30;
        hud_dirty = 1;
    }
    steer = (input & MOVE_RIGHT) ? 1 :
            (input & MOVE_LEFT) ? -1 : 0;
    thrust = (input & MOVE_UP) != 0;
    brake = (input & MOVE_DOWN) != 0;
    move_car(0, steer, thrust, brake, 46);
    ai_step();
    player_x = player_x16 >> 4; player_y = player_y16 >> 4;
    enemy_x = enemy_x16 >> 4; enemy_y = enemy_y16 >> 4;
    car_collision();
    player_x = player_x16 >> 4; player_y = player_y16 >> 4;
    enemy_x = enemy_x16 >> 4; enemy_y = enemy_y16 >> 4;
    if ((input & MOVE_FIRE) && !(prev_input & MOVE_FIRE))
        sfx_start(9);                           /* buzina */
    if (check_checkpoint(0)) {
        winner = 0;
        return 0;
    }
    if (check_checkpoint(1)) {
        winner = 1;
        return 0;
    }
    if (race_time_steps >= TIME_CAP_STEPS) {
        int pp = progress_of(lap_p, cp_p);
        int pe = progress_of(lap_e, cp_e);
        winner = pp > pe ? 0 : pe > pp ? 1 : 2;
        return 0;
    }
    return 1;
}

static void play_race(void)
{
    int prev_input = 0xFFFF;
    unsigned int last_ticks = ticks;
    int tick_acc = 0;
    setup_race();
    for (;;) {
        int input, dt, step, alive = 1;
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
        erase_cars();
        for (step = 0; step < dt; step++) {
            if (!race_step(input, prev_input)) {
                alive = 0;
                break;
            }
            prev_input = input;
        }
        prev_input = input;
        draw_cars();
        if (hud_dirty)
            draw_hud();
        sfx_tick(dt, iabs(lat_p) > 10,
                 alive ? 680 - iabs(player_speed) * 7 : 0);
        if (!alive)
            return;
        frame_wait();
    }
}

/* ---------------- titulo e fim de corrida ---------------- */

static const char sel_names[NSEL][11] = {
    "OVAL", "OITO", "CIRCUITO", "GELO OVAL", "GELO OITO"
};

static void draw_selection(void)
{
    panel(14, 92, 100, 20, C0, C1);
    draw_text(20, 98, "<", C1, 2);
    draw_text(100, 98, ">", C1, 2);
    draw_text_c(97, sel_names[sel_idx], C1, 2);
}

static void draw_title(void)
{
    game_state = 0;
    z80_outp(0x80, 0x98);               /* CG6 CSS=0 */
    track_idx = 0;
    ice_mode = 0;
    clear_screen(C0);
    stamp_track(TRACK_HALF_W + 2, C3);  /* oval de fundo */
    stamp_track(TRACK_HALF_W, C1);
    rect_fast(0, 0, SCR_W, 3, C1);
    rect_fast(0, 189, SCR_W, 3, C1);
    draw_text_c(8, "INDY 500", C1, 3);
    draw_text_c(28, "MC-1000", C2, 2);
    if (wins > 0) {
        draw_text(24, 46, "VITORIAS", C2, 1);
        draw_num(58, 46, wins, 2, C2);
        draw_text(70, 46, "NIVEL", C2, 1);
        draw_num(92, 46, difficulty + 1, 1, C2);
    }
    draw_car(24, 76, 12, C2, C0);      /* nas retas laterais */
    draw_car(104, 76, 12, C3, C0);
    draw_selection();
    panel(14, 118, 100, 52, C0, C1);
    draw_text_c(123, "5 VOLTAS CONTRA A IA", C1, 1);
    draw_text_c(132, "O/P OU LADOS ESCOLHEM", C1, 1);
    draw_text_c(141, "CIMA ACELERA BAIXO FREIA", C1, 1);
    draw_text_c(150, "MARCELO COELHO SILVA", C1, 1);
}

static void title_screen(void)
{
    int input, prev = 0xFFFF;
    draw_title();
    for (;;) {
        input = read_input();
        if ((input & MOVE_LEFT) && !(prev & MOVE_LEFT)) {
            sel_idx = sel_idx ? sel_idx - 1 : NSEL - 1;
            draw_selection();
            sfx_start(4);
        }
        if ((input & MOVE_RIGHT) && !(prev & MOVE_RIGHT)) {
            sel_idx = sel_idx < NSEL - 1 ? sel_idx + 1 : 0;
            draw_selection();
            sfx_start(4);
        }
        if ((input & MOVE_FIRE) && !(prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            rng_state ^= (unsigned int)ticks;
            sound_off();
            return;
        }
        prev = input;
        sfx_tick(1, 0, 0);
        frame_wait();
        frame_no++;
        if ((frame_no & 15) == 0) {
            rect_fast(20, 159, 88, 7, C0);
            if ((frame_no >> 4) & 1)
                draw_text_c(159, "M TECLADO FOGO JOY",
                            C1, 1);
        }
    }
}

static void game_over_screen(void)
{
    int input, prev = 0xFFFF;
    int sec = race_time_steps / 30;
    game_state = 2;
    erase_cars();
    if (winner == 0) {
        wins++;
        difficulty = wins > 5 ? 5 : wins;
        sfx_start(5);
    } else {
        sfx_start(6);
    }
    panel(14, 52, 100, 84, C0, C1);
    if (winner == 0)
        draw_text_c(66, "VOCE VENCEU!", C2, 2);
    else if (winner == 1)
        draw_text_c(66, "IA VENCEU", C3, 2);
    else
        draw_text_c(66, "EMPATE", C1, 2);
    draw_text(30, 86, "VOLTAS", C1, 1);
    draw_num(56, 86, lap_p, 1, C2);
    draw_text(62, 86, "X", C1, 1);
    draw_num(68, 86, lap_e, 1, C3);
    draw_text(30, 96, "TEMPO", C1, 1);
    draw_num(54, 96, sec / 60, 1, C1);
    draw_text(58, 96, ":", C1, 1);
    draw_num(62, 96, sec % 60, 2, C1);
    if (winner == 0) {
        draw_text_c(108, "IA MAIS RAPIDA", C3, 1);
        draw_text(40, 116, "NIVEL", C1, 1);
        draw_num(62, 116, difficulty + 1, 1, C3);
    }
    draw_hud();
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
            rect_fast(34, 126, 60, 7, C0);
            if ((frame_no >> 4) & 1)
                draw_text_c(126, "FOGO VOLTA", C1, 1);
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
    sel_idx = 0;
    difficulty = 0;
    wins = 0;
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
        play_race();
        game_over_screen();
    }
    return 0;
}

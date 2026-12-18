/*
 * RIVER RAID MC-1000 - porte homebrew para o CCE MC-1000
 * -----------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do voo sobre o rio: aviao sobe
 * um rio que rola, desvia das margens irregulares e das ilhas,
 * atira em barcos, helicopteros, avioes e tanques nas margens,
 * drena combustivel e reabastece passando sobre os postos, e
 * destroi a ponte para avancar de fase. Nenhum codigo, grafico
 * ou som do cartucho original foi copiado; desenhos, rio e sons
 * sao originais, feitos para o hardware do MC-1000.
 *
 * Motor reaproveitado do Freeway MC-1000 v2 / HERO MC-1000 (que
 * funcionaram no MAME4droid do Marcelo):
 *  - Modo de jogo do MC-1000 (regra do Marcelo): fita principal
 *    com -subtype=gaming (startup=2, TLOAD, origem 0x0100,
 *    entrada 0x0200), pagina de variaveis 0x0100-0x01FF
 *    reinicializada na partida (musica/shape desligados com
 *    0xFF, MC_JOB/MC_JOBM = RET, placar espelhado em
 *    MC_SCOREA/MC_SCOREB) e IRQ da ROM NAO encadeada.
 *  - MC6847 em modo de video CG6: 128x192, 4 cores, 2 bits por
 *    pixel, VRAM direta em 0x8000 (32 bytes por linha, 6 KB).
 *    Porta 0x80 = 0x98 (CG6, CSS=0). CSS=0 escolhido de
 *    proposito para o rio: 0=verde (margens e ilhas), 1=amarelo
 *    (aviao, posto, HUD), 2=azul (agua), 3=vermelho (inimigos,
 *    ponte, explosoes). O CSS=1 (buff/ciano/magenta/laranja)
 *    nao tem verde nem azul de verdade para margem e agua.
 *  - Desenho incremental: o rio rola deslocando a VRAM da
 *    faixa de jogo (24..175) com LDDR em passos acumulados de
 *    4 px e desenhando so as linhas novas do topo com um
 *    renderizador de spans em assembly (margem / agua / ilha /
 *    agua / margem por linha); entidades apagam restaurando o
 *    fundo salvo sob elas (save-under) antes do deslocamento.
 *    Redesenhar a faixa inteira custava ~600 mil ciclos por
 *    quadro e derrubava o jogo a ~3 fps no emulador. A
 *    geometria das margens fica em vetores por linha que rolam
 *    com memmove; so as linhas novas do topo sao calculadas.
 *    A ponte e parte do fundo: entra pelas linhas do topo e,
 *    ao ser destruida, so as linhas do tabuleiro sao refeitas.
 *  - AY-3-8910 direto (0x20 endereco, 0x40 leitura, 0x60
 *    escrita), reg7 reescrito a cada varredura da matriz
 *    (IOA saida = seletor de linha, IOB entrada = dados, tons
 *    e ruido preservados no mesmo valor do mixer).
 *  - Joystick 1 em paralelo a linha Y1 (sobe=I, desce=Q,
 *    esquerda=Y, direita=1, fogo=9). Quem comeca escolhe o
 *    modo: fogo do joystick = modo joystick (cima acelera,
 *    baixo freia); M/espaco = modo teclado (Q acelera, A
 *    freia, O/P lados, M fogo). Sem isso Q geraria
 *    acelera+freia e cancelaria.
 *  - IRQ propria de 368 Hz (NE555) so contando ticks; quadro
 *    de ~20 fps (18 ticks) com compensacao por dt, para a
 *    velocidade nao depender da taxa de quadros.
 *
 * Regras reproduzidas (um jogador):
 *  - Velocidade controlada: cima acelera (rola ate 5 px/quadro
 *    e o aviao sobe na tela), baixo freia (1 px/quadro, aviao
 *    desce), neutro 2 px/quadro.
 *  - Colisao com margem, ilha, inimigo ou a ponte intacta =
 *    perde uma vida e volta ao inicio da fase
 *    (logo depois da ponte anterior), combustivel cheio.
 *  - Combustivel drena com o tempo; passar sobre o posto
 *    reabastece enquanto sobrevoa. Acabar = perde vida. Atirar
 *    no posto o destroi (80 pontos, mas fica sem reabastecer).
 *  - Pontos: barco 30, helicoptero 60, posto 80, aviao 100,
 *    tanque 250, ponte 500. Vida extra a cada 10000 pontos.
 *  - A ponte fecha cada fase: so passa destruindo-a. Fases
 *    seguintes tem inimigos mais densos e rapidos e drenagem
 *    um pouco maior. 3 vidas iniciais.
 */

#include <stdint.h>
#include <string.h>
#include <arch/z80.h>

#define MOVE_RIGHT 1
#define MOVE_LEFT  2
#define MOVE_DOWN  4
#define MOVE_UP    8
#define MOVE_FIRE  16

#define COL_GREEN   0           /* margens e ilhas */
#define COL_YELLOW  1           /* aviao, posto, HUD */
#define COL_BLUE    2           /* agua */
#define COL_RED     3           /* inimigos, ponte */

#define HUD_H       24          /* painel superior */
#define PLAY_Y0     24          /* faixa do rio: 24..175 */
#define PLAY_H      152
#define PLAY_Y1     176
#define MAP_Y       160         /* y da distancia scroll_dist */
#define FUEL_Y      176         /* painel do combustivel */

#define PLANE_W     12
#define PLANE_H     12
#define PHASE_LEN   2688        /* distancia ate a ponte */
#define SEG_LEN     64          /* trecho do rio p/ geometria */

static void plot(int x, int y, unsigned char c);
static void rect_fast(int x, int y, int w, int h, unsigned char c);

/* estado exposto (o smoke test le pelo .map) */
int plane_x, plane_y;
int score;
int lives;
int fuel;
int phase_no;
int scroll_dist;
int speed_level;
int shots_fired;
int kills;
int deaths;
int refuels;
int bridge_down;
int invuln_timer;

static int hi_score;
static int frame_no;
static int next_extra;          /* proximo limiar de vida extra */
/* rect_fast em assembly, reaproveitado do Freeway v2; plot e
 * um rect_fast 1x1 (economia de codigo p/ caber nos 16 KB) */
#asm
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

static void plot(int x, int y, unsigned char c)
{
    rect_fast(x, y, 1, 1, c);
}

/* ---------------- fonte 3x5 original ---------------- */

struct glyph { char ch; unsigned int bits; };
/* fonte 3x5 original, 15 bits por glifo (linha a linha) */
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
    {'C', 0x3923},
    {'D', 0x6B6E},
    {'E', 0x79A7},
    {'F', 0x79A4},
    {'G', 0x396B},
    {'I', 0x7497},
    {'J', 0x126A},
    {'K', 0x5BAD},
    {'L', 0x4927},
    {'M', 0x5FED},
    {'N', 0x5FFD},
    {'O', 0x2B6A},
    {'P', 0x6BA4},
    {'Q', 0x2B73},
    {'R', 0x6BAD},
    {'S', 0x388E},
    {'T', 0x7492},
    {'V', 0x5B6A},
    {'Y', 0x5A92},
    {'-', 0x01C0},
    {'!', 0x2482},
    {'B', 0x6BAE},
    {'U', 0x5B6F},
    {0, 0}
};

static int dt_x, dt_y, dt_r, dt_col, dt_scale;
static unsigned int dt_mask;
static unsigned char dt_c;
static const char *dt_s;
static const struct glyph *dt_g;
static char dn_buf[6];
static int dn_i;

static void draw_text(int x, int y, const char *str,
                      unsigned char c, int scale)
{
    dt_x = x; dt_y = y; dt_s = str; dt_c = c; dt_scale = scale;
    for (; *dt_s; dt_s++) {
        dt_g = font;
        while (dt_g->ch && dt_g->ch != *dt_s) dt_g++;
        dt_mask = 0x4000;
        for (dt_r = 0; dt_r < 5; dt_r++)
            for (dt_col = 0; dt_col < 3; dt_col++, dt_mask >>= 1)
                if (dt_g->bits & dt_mask) {
                    if (dt_scale == 1)
                        plot(dt_x + dt_col, dt_y + dt_r, dt_c);
                    else
                        rect_fast(dt_x + dt_col * dt_scale,
                                  dt_y + dt_r * dt_scale,
                                  dt_scale, dt_scale, dt_c);
                }
        dt_x += dt_scale << 2;
    }
}

static void draw_text_c(int y, const char *str, unsigned char c,
                        int scale)
{
    draw_text((128 - ((int)strlen(str) * 4 * scale - scale)) >> 1,
              y, str, c, scale);
}

static void draw_num(int x, int y, int value, int digits,
                     unsigned char c)
{
    for (dn_i = digits - 1; dn_i >= 0; dn_i--) {
        dn_buf[dn_i] = (char)('0' + value % 10);
        value /= 10;
    }
    dn_buf[digits] = 0;
    draw_text(x, y, dn_buf, c, 1);
}

/* textos estaticos em tabela (economiza codigo): x=255 centra */
struct txt { unsigned char x, y, c, scale; const char *s; };
static const struct txt *dt_t;
static int dt_n;

static void draw_texts(const struct txt *t, int n)
{
    dt_t = t;
    for (dt_n = n; dt_n > 0; dt_n--, dt_t++) {
        if (dt_t->x == 255)
            draw_text_c(dt_t->y, dt_t->s, dt_t->c, dt_t->scale);
        else
            draw_text(dt_t->x, dt_t->y, dt_t->s, dt_t->c,
                      dt_t->scale);
    }
}

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Canal B: zumbido do motor (altura segue a
 * velocidade). Ruido no canal C: motor/explosao. Mixer 0x5C:
 * IOA saida (bit6=1), IOB entrada (bit7=0), tons A/B ligados,
 * tom C desligado, ruido so no C. A varredura da matriz
 * reescreve este mesmo valor no reg7, entao som e entrada nao
 * brigam. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 tiro 2 explosao 3 morte 4 fanfarra 5 bip */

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
    /* explosao/morte/ponte nao sao cortadas por bip/tiro */
    if (sfx_frames > 0 && sfx_kind >= 2 && sfx_kind <= 4 &&
        kind != 4)
        return;
    sfx_kind = kind;
    sfx_frames = (kind == 1) ? 7 : (kind == 2) ? 22 :
                 (kind == 3) ? 34 : (kind == 4) ? 44 : 6;
}

/* engine: 0 desligado, senao velocidade 1..5 */
static int sfx_period, sfx_vol;

static void sfx_tick(int dt, int engine)
{
    if (sfx_frames > 0) {
        sfx_period = 95; sfx_vol = 9;
        sfx_frames -= dt;
        if (sfx_kind == 1) { sfx_period = 60 + sfx_frames * 26; sfx_vol = 10; }
        else if (sfx_kind == 2) { sfx_period = 640 - sfx_frames * 14; sfx_vol = 12; }
        else if (sfx_kind == 3) { sfx_period = 110 + (34 - sfx_frames) * 15; sfx_vol = 12; }
        else if (sfx_kind == 4) {
            static const int notes4[6] = { 255, 191, 152, 127, 95, 95 };
            sfx_period = notes4[(44 - sfx_frames) >> 3]; sfx_vol = 11;
        }
        ay_tone(0, sfx_frames <= 0 ? 0 : sfx_period,
                sfx_frames <= 0 ? 0 : sfx_vol);
    }
    if ((sfx_kind == 2 || sfx_kind == 3) && sfx_frames > 0) {
        ay_noise(7, 13);
        ay_tone(1, 0, 0);
    } else {
        ay_noise(16, 0);
        ay_tone(1, 340 - engine * 36, engine ? 3 : 0);
    }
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
static int ri_input;
static unsigned char ri_y1;
static const unsigned char *ri_kp;

static int read_input(void)
{
    static const unsigned char keys[12] = {
        0x7F, 0x02, MOVE_LEFT,      /* O */
        0xFE, 0x04, MOVE_RIGHT,     /* P */
        0xDF, 0x02, MOVE_FIRE,      /* M */
        0xEF, 0x08, MOVE_FIRE       /* espaco */
    };
    ri_input = 0;
    ri_y1 = scan_line(0xFD);
    if (ri_y1 & 0x02) ri_input |= MOVE_UP;   /* joystick sobe ou I */
    if (ri_y1 & 0x04)                /* Q = desce do joystick */
        ri_input |= control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    if (ri_y1 & 0x01) ri_input |= MOVE_DOWN; /* A */
    if (ri_y1 & 0x08) ri_input |= MOVE_LEFT; /* joystick esq ou Y */
    if (ri_y1 & 0x10) ri_input |= MOVE_RIGHT;/* joystick dir ou 1 */
    input_fire_joy = (ri_y1 & 0x20) != 0;   /* fogo ou 9 */
    if (input_fire_joy) ri_input |= MOVE_FIRE;
    input_fire_key = 0;
    for (ri_kp = keys; ri_kp < keys + 12; ri_kp += 3)
        if (scan_line(ri_kp[0]) & ri_kp[1]) {
            ri_input |= ri_kp[2];
            if (ri_kp[2] == MOVE_FIRE)
                input_fire_key = 1;
        }
    if (input_fire_key) ri_input |= MOVE_FIRE;
    return ri_input;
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

static unsigned int fw_guard;

static void frame_wait(void)
{
    fw_guard = 0;
    next_frame += 18;                   /* ~20 fps */
    if ((int)(ticks - next_frame) > 18)
        next_frame = ticks;
    while ((int)(ticks - next_frame) < 0) {
        if (++fw_guard > 20000U) {
            next_frame = ticks;
            break;
        }
    }
}

/* sprites bitmap 2bpp com mascara (pares mascara,dados por
 * byte), desenhos originais gerados dos mapas de caracteres
 * em tests/gen_sprites.py. blit_sprite aceita espelhamento
 * horizontal; origem x >= 0 e sprite inteiro na tela. */
static const unsigned char spr_plane[] = {
    0x00,0x00,0x3C,0x14,0x00,0x00,0x00,0x00,0xFF,0x7D,0x00,0x00,
    0x00,0x00,0xFF,0x7D,0x00,0x00,0x03,0x01,0xFF,0x55,0xC0,0x40,
    0x0F,0x05,0xFF,0x55,0xF0,0x50,0x3F,0x17,0xFF,0x55,0xFC,0xD4,
    0xFF,0x55,0xFF,0x55,0xFF,0x55,0x00,0x00,0xFF,0x55,0x00,0x00,
    0x03,0x01,0xFF,0x55,0xC0,0x40,0x0F,0x05,0x3C,0x14,0xF0,0x50,
    0x00,0x00,0xC3,0x41,0x00,0x00,
};
static const unsigned char spr_boat[] = { /* 16x8 wb=4 */
    0x00,0x00,0x3C,0x3C,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0xFF,
    0x0F,0x05,0x00,0x00,0x03,0x01,0xFF,0x55,0xFF,0x55,0xC0,0x40,
    0x3F,0x3F,0xFF,0xFF,0xFF,0xFF,0xF0,0xF0,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFC,0xFC,0x3F,0x3F,0xFF,0xFF,0xFF,0xFF,0xF0,0xF0,
    0x0F,0x05,0xFF,0x55,0xFF,0x55,0xC0,0x40,0x00,0x00,0xFF,0x00,
    0xFC,0x00,0x00,0x00,
};
static const unsigned char spr_heli[] = {
    0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0x00,0x00,0x03,0x01,
    0xC0,0x40,0x00,0x00,0x00,0x00,0x3F,0x3F,0xF0,0xF0,0xC0,0x40,
    0x03,0x03,0xFF,0xFF,0xFF,0xFF,0xF0,0x50,0x0F,0x0F,0xFF,0x7F,
    0xFC,0xFC,0x00,0x00,0x0F,0x0F,0xFF,0xFF,0xF0,0xF0,0x00,0x00,
    0x03,0x03,0xFF,0xFF,0x00,0x00,0x00,0x00,0x00,0x00,0xC3,0x41,
    0x00,0x00,0x00,0x00,0x03,0x01,0xFF,0x55,0xC0,0x40,0x00,0x00,
};
static const unsigned char spr_jet[] = { /* 16x8 wb=4 */
    0x00,0x00,0x03,0x03,0xC0,0xC0,0x00,0x00,0x00,0x00,0x0F,0x0F,
    0xF0,0xF0,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFC,0xF4,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xF0,0xF0,0x00,0x00,0x0F,0x0F,
    0xF0,0xF0,0x00,0x00,0x00,0x00,0x03,0x03,0xC0,0xC0,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,
};
static const unsigned char spr_tank[] = { /* 12x8 wb=3 */
    0x03,0x00,0xFC,0x00,0x00,0x00,0x0F,0x05,0xFF,0x55,0x00,0x00,
    0x3F,0x1F,0xFF,0xFF,0xC0,0x40,0xFF,0x7F,0xFF,0xFF,0xFF,0xD5,
    0x3F,0x1F,0xFF,0xFF,0xF0,0xD0,0x0F,0x05,0xFF,0x55,0x00,0x00,
    0x03,0x03,0x0C,0x0C,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
};
static const unsigned char spr_fuel[] = {
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xD5,0xFF,0x55,0xFF,0x57,
    0xFF,0xDF,0xFF,0xFD,0xFF,0x57,0xFF,0xDD,0xFF,0x55,0xFF,0x57,
    0xFF,0xDF,0xFF,0xF5,0xFF,0x57,0xFF,0xDD,0xFF,0x55,0xFF,0x57,
    0xFF,0xDD,0xFF,0x55,0xFF,0x57,0xFF,0xDD,0xFF,0x55,0xFF,0x57,
    0xFF,0xDD,0xFF,0x55,0xFF,0x57,0xFF,0xDD,0xFF,0x55,0xFF,0x57,
    0xFF,0xD5,0xFF,0x55,0xFF,0x57,0xFF,0xD5,0xFF,0x55,0xFF,0x57,
    0xFF,0xDF,0xFF,0xFF,0xFF,0xF7,0xFF,0xD5,0xFF,0x55,0xFF,0x57,
};
static const unsigned char spr_expl1[] = {
    0x0C,0x04,0x03,0x01,0xC0,0x40,0x30,0x10,0x03,0x01,0x0F,0x0F,
    0xF0,0xF0,0xC0,0x40,0x00,0x00,0xFF,0xF5,0xFF,0x5F,0x00,0x00,
    0x33,0x13,0xCF,0x45,0xCF,0x47,0x30,0x10,0x0F,0x0D,0xFF,0x55,
    0xFF,0x57,0x0C,0x04,0x0F,0x0D,0xFF,0x55,0xFF,0x57,0x0C,0x04,
    0x33,0x13,0xCF,0x45,0xCF,0x47,0x30,0x10,0x00,0x00,0xFF,0xF5,
    0xFF,0x5F,0x00,0x00,0x03,0x01,0x0F,0x0F,0xF0,0xF0,0xC0,0x40,
    0x0C,0x04,0x03,0x01,0xC0,0x40,0x30,0x10,
};
static void blit_sprite(int x, int y, int wb, int h,
                        const unsigned char *spr, int mirror);
#asm
_blit_sprite:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; mirror
    ld (bs_mirror),a
    ld l,(ix+6)         ; spr
    ld h,(ix+7)
    ld (bs_spr),hl
    ld a,(ix+8)         ; h
    ld (bs_h),a
    ld a,(ix+10)        ; wb
    ld (bs_wb),a
    ld l,(ix+12)        ; y
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(ix+14)        ; x
    ld b,a
    srl a
    srl a
    ld e,a
    ld d,0
    add hl,de
    ld (bs_dst),hl
    ld a,b
    and 3
    add a,a
    ld (bs_shift),a
    pop ix
bs_row:
    xor a
    ld (bs_pm),a
    ld (bs_pd),a
    ld (bs_col),a
bs_col_loop:
    xor a
    ld (bs_m),a
    ld (bs_d),a
    ld a,(bs_col)
    ld b,a
    ld a,(bs_wb)
    cp b
    jr z,bs_have
    jr c,bs_have
    ld a,(bs_mirror)
    or a
    jr z,bs_idx_ok
    ld a,(bs_wb)
    dec a
    sub b
    ld b,a
bs_idx_ok:
    ld a,b
    add a,a
    ld e,a
    ld d,0
    ld hl,(bs_spr)
    add hl,de
    ld a,(hl)
    ld (bs_m),a
    inc hl
    ld a,(hl)
    ld (bs_d),a
    ld a,(bs_mirror)
    or a
    jr z,bs_have
    ld a,(bs_m)
    call bs_mirror_byte
    ld (bs_m),a
    ld a,(bs_d)
    call bs_mirror_byte
    ld (bs_d),a
bs_have:
    ld a,(bs_shift)
    or a
    jr z,bs_noshift
    ld b,a
    ld a,(bs_m)
    call bs_shr
    ld c,a
    ld a,(bs_shift)
    ld b,a
    ld a,8
    sub b
    ld b,a
    ld a,(bs_pm)
    call bs_shl
    or c
    ld (bs_om),a
    ld a,(bs_shift)
    ld b,a
    ld a,(bs_d)
    call bs_shr
    ld c,a
    ld a,(bs_shift)
    ld b,a
    ld a,8
    sub b
    ld b,a
    ld a,(bs_pd)
    call bs_shl
    or c
    ld (bs_od),a
    jr bs_write
bs_noshift:
    ld a,(bs_m)
    ld (bs_om),a
    ld a,(bs_d)
    ld (bs_od),a
bs_write:
    ld a,(bs_om)
    or a
    jr z,bs_next
    ld hl,(bs_dst)
    ld a,(bs_col)
    ld e,a
    ld d,0
    add hl,de
    ld a,(bs_om)
    cpl
    and (hl)
    ld b,a
    ld a,(bs_od)
    or b
    ld (hl),a
bs_next:
    ld a,(bs_m)
    ld (bs_pm),a
    ld a,(bs_d)
    ld (bs_pd),a
    ld a,(bs_col)
    inc a
    ld (bs_col),a
    ld b,a
    ld a,(bs_wb)
    cp b
    jp nc,bs_col_loop
    ld hl,(bs_spr)
    ld a,(bs_wb)
    add a,a
    ld e,a
    ld d,0
    add hl,de
    ld (bs_spr),hl
    ld hl,(bs_dst)
    ld de,32
    add hl,de
    ld (bs_dst),hl
    ld a,(bs_h)
    dec a
    ld (bs_h),a
    jp nz,bs_row
    ret
bs_mirror_byte:
    ld b,a
    srl a
    srl a
    and $33
    ld c,a
    ld a,b
    sla a
    sla a
    and $CC
    or c
    rlca
    rlca
    rlca
    rlca
    ret
bs_shr:
    srl a
    djnz bs_shr
    ret
bs_shl:
    sla a
    djnz bs_shl
    ret
bs_dst: dw 0
bs_spr: dw 0
bs_wb: db 0
bs_h: db 0
bs_shift: db 0
bs_mirror: db 0
bs_col: db 0
bs_m: db 0
bs_d: db 0
bs_pm: db 0
bs_pd: db 0
bs_om: db 0
bs_od: db 0
#endasm
/* ---------------- rio: geometria e renderizador ----------------
 * Margens por linha da faixa de jogo (160 linhas): esquerda,
 * direita e ilha (il==ir quando nao ha ilha). O renderizador em
 * assembly pinta cada linha em 5 spans (margem/agua/ilha/agua/
 * margem) com preenchimento por bytes inteiros desenrolado. */
unsigned char river_left[PLAY_H];
unsigned char river_right[PLAY_H];
unsigned char river_il[PLAY_H];
unsigned char river_ir[PLAY_H];
unsigned char river_start_idx;
unsigned char river_count;

static void draw_river(void);
#asm
_draw_river:
    ld a,(_river_start_idx)
    ld (rr_idx),a
    ld a,(_river_count)
    ld (rr_rows),a
    ld a,(_river_start_idx)
    add a,24
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld (rr_base),hl
rr_row:
    ld a,(rr_idx)
    ld e,a
    ld d,0
    ld hl,_river_left
    add hl,de
    ld a,(hl)
    ld (rr_l),a
    ld hl,_river_right
    add hl,de
    ld a,(hl)
    ld (rr_r),a
    ld hl,_river_il
    add hl,de
    ld a,(hl)
    ld (rr_il),a
    ld hl,_river_ir
    add hl,de
    ld a,(hl)
    ld (rr_ir),a
    ld b,0
    ld a,(rr_l)
    ld c,a
    xor a
    call span_fill
    ld a,(rr_l)
    ld b,a
    ld a,(rr_il)
    ld c,a
    ld a,$AA
    call span_fill
    ld a,(rr_il)
    ld b,a
    ld a,(rr_ir)
    ld c,a
    xor a
    call span_fill
    ld a,(rr_ir)
    ld b,a
    ld a,(rr_r)
    ld c,a
    ld a,$AA
    call span_fill
    ld a,(rr_r)
    ld b,a
    ld c,128
    xor a
    call span_fill
    ld hl,(rr_base)
    ld de,32
    add hl,de
    ld (rr_base),hl
    ld a,(rr_idx)
    inc a
    ld (rr_idx),a
    ld a,(rr_rows)
    dec a
    ld (rr_rows),a
    jp nz,rr_row
    ret
; span_fill: B=x0 C=x1 A=padrao do byte; usa rr_base
span_fill:
    ld (sf_pat),a
    ld a,b
    ld (sf_x0),a
    ld a,c
    ld (sf_x1),a
    ld a,b
    cp c
    ret nc
    srl a
    srl a
    ld (sf_first),a
    ld a,c
    dec a
    srl a
    srl a
    ld (sf_last),a
    ld a,(sf_first)
    ld b,a
    ld a,(sf_last)
    cp b
    jr nz,sf_multi
    ld a,(sf_x0)
    and 3
    ld e,a
    ld d,0
    ld hl,sf_mstart
    add hl,de
    ld a,(hl)
    ld b,a
    ld a,(sf_x1)
    dec a
    and 3
    ld e,a
    ld hl,sf_mend
    add hl,de
    ld a,(hl)
    and b
    ld (sf_mask),a
    ld a,(sf_first)
    jp sf_apply
sf_multi:
    ld a,(sf_x0)
    and 3
    jr z,sf_full
    ld e,a
    ld d,0
    ld hl,sf_mstart
    add hl,de
    ld a,(hl)
    ld (sf_mask),a
    ld a,(sf_first)
    call sf_apply
    ld a,(sf_first)
    inc a
    ld (sf_first),a
sf_full:
    ld a,(sf_x1)
    srl a
    srl a
    ld (sf_fend),a
    ld a,(sf_first)
    ld b,a
    ld a,(sf_fend)
    sub b
    jr z,sf_tail
    jr c,sf_tail
    ld (sf_cnt),a
    ld hl,(rr_base)
    ld a,(sf_first)
    ld e,a
    ld d,0
    add hl,de
sf_fill4:
    ld a,(sf_cnt)
    cp 4
    jr c,sf_fillrem
    ld a,(sf_pat)
    ld (hl),a
    inc hl
    ld (hl),a
    inc hl
    ld (hl),a
    inc hl
    ld (hl),a
    inc hl
    ld a,(sf_cnt)
    sub 4
    ld (sf_cnt),a
    jr sf_fill4
sf_fillrem:
    ld a,(sf_cnt)
    or a
    jr z,sf_tail
    ld b,a
    ld a,(sf_pat)
sf_fr:
    ld (hl),a
    inc hl
    djnz sf_fr
sf_tail:
    ld a,(sf_x1)
    and 3
    ret z
    ld a,(sf_x1)
    dec a
    and 3
    ld e,a
    ld d,0
    ld hl,sf_mend
    add hl,de
    ld a,(hl)
    ld (sf_mask),a
    ld a,(sf_x1)
    srl a
    srl a
    jp sf_apply
; sf_apply: A=indice do byte, sf_mask/sf_pat, rr_base
sf_apply:
    ld e,a
    ld d,0
    ld hl,(rr_base)
    add hl,de
    ld a,(sf_mask)
    cpl
    and (hl)
    ld b,a
    ld a,(sf_pat)
    ld c,a
    ld a,(sf_mask)
    and c
    or b
    ld (hl),a
    ret
sf_mstart: db $FF,$3F,$0F,$03
sf_mend:   db $C0,$F0,$FC,$FF
rr_base: dw 0
rr_idx: db 0
rr_rows: db 0
rr_l: db 0
rr_r: db 0
rr_il: db 0
rr_ir: db 0
sf_pat: db 0
sf_x0: db 0
sf_x1: db 0
sf_first: db 0
sf_last: db 0
sf_fend: db 0
sf_cnt: db 0
sf_mask: db 0
#endasm

static unsigned int hh;

static unsigned int hash16(unsigned int n)
{
    hh = n * 40503U;
    hh ^= hh >> 8;
    hh *= 251U;
    hh ^= hh >> 7;
    return hh;
}

/* parametros de um trecho do rio, em globais (codigo menor no
 * sccz80 que parametros por ponteiro) */
static int seg_center, seg_hw, seg_isl_c, seg_isl_hw;
static int rv_l, rv_r, rv_il, rv_ir;
static int rv_seg, rv_frac, rv_c0, rv_w0, rv_ic0, rv_iw0, geo_i;

static void seg_params(int seg)
{
    if (seg < 2 || seg >= PHASE_LEN / SEG_LEN - 3) {
        seg_center = 64; seg_hw = 34;
        seg_isl_c = 64; seg_isl_hw = 0;
        return;                     /* reto na saida e na ponte */
    }
    hash16((unsigned int)(seg + (phase_no - 1) * 131));
    seg_center = 54 + (int)(hh & 15U) + (int)((hh >> 4) & 7U);
    seg_hw = 27 + (int)((hh >> 7) & 7U);
    seg_isl_hw = ((hh >> 10) & 3U) == 0U ? 6 : 0;
    seg_isl_c = seg_center + (int)((hh >> 12) & 7U) - 4;
}

#define LERP(v0, v1) ((v0) + (((v1) - (v0)) * rv_frac >> 6))

/* margens na distancia d da fase, em rv_l/rv_r/rv_il/rv_ir.
 * A interpolacao usa shift aritmetico: o sccz80 gera sra. */
static void river_at(int d)
{
    if (d < 0)
        d = 0;
    if (d >= PHASE_LEN) {
        rv_l = 30; rv_r = 98; rv_il = rv_ir = 30;
        return;
    }
    rv_seg = d >> 6;
    rv_frac = d & 63;
    seg_params(rv_seg);
    rv_c0 = seg_center; rv_w0 = seg_hw;
    rv_ic0 = seg_isl_c; rv_iw0 = seg_isl_hw;
    seg_params(rv_seg + 1);
    seg_center = LERP(rv_c0, seg_center);
    seg_hw = LERP(rv_w0, seg_hw);
    seg_isl_c = LERP(rv_ic0, seg_isl_c);
    seg_isl_hw = LERP(rv_iw0, seg_isl_hw);
    rv_l = seg_center - seg_hw;
    rv_r = seg_center + seg_hw;
    if (seg_isl_hw > 0) {
        rv_il = seg_isl_c - seg_isl_hw;
        rv_ir = seg_isl_c + seg_isl_hw;
    } else {
        rv_il = rv_ir = rv_l;
    }
}

static void geometry_row(int i)
{
    river_at(scroll_dist + (MAP_Y - PLAY_Y0) - i);
    river_left[i] = (unsigned char)rv_l;
    river_right[i] = (unsigned char)rv_r;
    river_il[i] = (unsigned char)rv_il;
    river_ir[i] = (unsigned char)rv_ir;
}

static void fill_geometry(void)
{
    for (geo_i = 0; geo_i < PLAY_H; geo_i++)
        geometry_row(geo_i);
}

static void scroll_geometry(int s)
{
    if (s <= 0)
        return;
    if (s >= PLAY_H) {
        fill_geometry();
        return;
    }
    memmove(river_left + s, river_left, PLAY_H - s);
    memmove(river_right + s, river_right, PLAY_H - s);
    memmove(river_il + s, river_il, PLAY_H - s);
    memmove(river_ir + s, river_ir, PLAY_H - s);
    for (geo_i = 0; geo_i < s; geo_i++)
        geometry_row(geo_i);
}

/* ---------------- entidades ---------------- */

#define ENT_BOAT   1
#define ENT_HELI   2
#define ENT_JET    3
#define ENT_TANK   4
#define ENT_FUEL   5
#define ENT_BRIDGE 6
#define ENT_EXPL   7
#define MAXENT     7

struct ent { int type, x, dist, dir, timer, alive; };
static struct ent ents[MAXENT];
struct bullet { int x, y, alive; };
static struct bullet bullets[2];
static struct bullet *bp;

/* Desenho incremental (como no Freeway v2/HERO): o rio rola
 * deslocando a VRAM da faixa de jogo com LDDR e desenhando so
 * as linhas novas do topo; entidades apagam restaurando o
 * fundo salvo sob elas (save-under) antes do deslocamento.
 * Redesenhar a faixa inteira a cada quadro custava ~600 mil
 * ciclos no renderizador de spans e derrubava o jogo a ~3 fps. */
static unsigned char *sv_src, *sv_dst;
static int sv_count;
static void scroll_vram(void);
#asm
_scroll_vram:
    ld hl,(_sv_src)
    ld de,(_sv_dst)
    ld bc,(_sv_count)
    lddr
    ret
#endasm

static unsigned char *su_buf, *su_vram;
static int su_bw, su_h, su_dir, su_rows;
static void save_under_asm(void);
#asm
_save_under_asm:
    ld hl,(_su_vram)
    ld de,(_su_buf)
    ld a,(_su_h)
    ld (_su_rows),a
su_row:
    ld a,(_su_rows)
    or a
    ret z
    dec a
    ld (_su_rows),a
    push hl
    push de
    ld a,(_su_bw)
    ld c,a
    ld b,0
    ld a,(_su_dir)
    or a
    jr z,su_save
    ex de,hl
su_save:
    ldir
    pop de
    pop hl
    ld bc,32
    add hl,bc
    ld a,(_su_bw)
    add a,e
    ld e,a
    jr nc,su_row
    inc d
    jr su_row
#endasm

#define POOL_SLOTS 5
#define POOL_SIZE  64
static unsigned char under_pool[POOL_SLOTS][POOL_SIZE];
static unsigned char plane_under[68];
static int pool_used, full_redraw, bridge_dirty, ds_scroll;
static int scroll_accum;

struct prev { unsigned char x, y, bw, h, slot, active; };
static struct prev prev_ents[MAXENT];
static struct prev prev_bullets[2];
static struct prev prev_plane;
static struct prev *cur_prev;

static void copy_under(struct prev *pv, int dir)
{
    su_buf = pv->slot == 255 ? plane_under : under_pool[pv->slot];
    su_vram = (unsigned char *)(0x8000 + pv->y * 32 + (pv->x >> 2));
    su_bw = pv->bw;
    su_h = pv->h;
    su_dir = dir;
    save_under_asm();
}

static void restore_prev(struct prev *pv)
{
    if (!pv->active)
        return;
    pv->active = 0;
    copy_under(pv, 1);
}

static void save_prev(struct prev *pv, int x, int y, int w, int h,
                      int slot)
{
    pv->x = (unsigned char)(x & ~3);
    pv->y = (unsigned char)y;
    pv->bw = (unsigned char)(((x & 3) + w + 3) >> 2);
    pv->h = (unsigned char)h;
    pv->slot = (unsigned char)slot;
    pv->active = 1;
    copy_under(pv, 0);
}

static int alloc_slot(void)
{
    return pool_used < POOL_SLOTS ? pool_used++ : -1;
}

static int next_spawn, next_fuel, bridge_spawned;
static struct ent *bridge_e;
static int fire_cooldown, fuel_counter, speed_counter;
static int refueling, was_refueling;

static const unsigned char ent_ws[8] =
    { 0, 16, 16, 16, 12, 12, 16, 16 };
static const unsigned char ent_hs[8] =
    { 0, 8, 9, 8, 8, 14, 8, 10 };
#define ent_w(t) ent_ws[t]
#define ent_h(t) ent_hs[t]

/* entidade corrente em global: parametros e locais na pilha
 * custam caro no sccz80, globais sao acesso direto */
static struct ent *cur_e;
static int cur_y;

static int ent_y(void)
{
    return MAP_Y - (cur_e->dist - scroll_dist) -
           (ent_h(cur_e->type) >> 1);
}

static struct ent *sp_e;
static int sp_type, sp_x, sp_dist, sp_dir, cx_lo, cx_hi;

static struct ent *spawn_ent(int type, int x, int dist, int dir)
{
    sp_type = type; sp_x = x; sp_dist = dist; sp_dir = dir;
    for (sp_e = ents; sp_e < ents + MAXENT; sp_e++)
        if (!sp_e->alive) {
            sp_e->type = sp_type;
            sp_e->x = sp_x;
            sp_e->dist = sp_dist;
            sp_e->dir = sp_dir;
            sp_e->timer = 0;
            sp_e->alive = 1;
            return sp_e;
        }
    return 0;
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* x dentro de um canal do rio na distancia d, p/ largura w;
 * usa o hash corrente hh */
static int channel_x(int d, int w)
{
    river_at(d);
    if (rv_ir > rv_il && (hh & 1U)) {   /* canal da esquerda */
        cx_lo = rv_l + 2; cx_hi = rv_il - w - 2;
    } else if (rv_ir > rv_il) {         /* canal da direita */
        cx_lo = rv_ir + 2; cx_hi = rv_r - w - 2;
    } else {
        cx_lo = rv_l + 2; cx_hi = rv_r - w - 2;
    }
    if (cx_hi < cx_lo)
        cx_hi = cx_lo;
    return cx_lo + (int)(((hh >> 4) & 255U) *
                         (unsigned int)(cx_hi - cx_lo + 1) >> 8);
}

static int se_roll, se_type, se_dir, se_x, us_interval;

static void spawn_enemy(int d)
{
    hash16((unsigned int)(d * 3 + phase_no * 911));
    se_roll = (int)(hh & 63U);
    se_dir = (hh & 0x40U) ? 1 : -1;
    if (se_roll < 20)
        se_type = ENT_BOAT;
    else if (se_roll < 37)
        se_type = ENT_HELI;
    else if (se_roll < 47)
        se_type = ENT_TANK;
    else if (se_roll < (phase_no >= 2 ? 56 : 51))
        se_type = ENT_JET;
    else
        se_type = ENT_BOAT;
    river_at(d);
    if (se_type == ENT_TANK) {
        se_x = se_dir > 0 ? rv_l - 14 : rv_r + 2;
        if (se_x >= 0 && se_x <= 116) {
            spawn_ent(se_type, se_x, d, se_dir);
            return;
        }
        se_type = ENT_BOAT;
    }
    if (se_type == ENT_JET) {
        spawn_ent(se_type, se_dir > 0 ? rv_l : rv_r - 16, d, se_dir);
        return;
    }
    hh >>= 3;
    spawn_ent(se_type, channel_x(d, 16), d, se_dir);
}

static void update_spawns(void)
{
    while (next_spawn < scroll_dist + 142) {
        if (next_spawn >= PHASE_LEN - 140) {
            next_spawn = PHASE_LEN;
            break;
        }
        if (next_spawn >= next_fuel) {
            if (next_fuel < PHASE_LEN - 200) {
                hash16((unsigned int)(next_fuel + phase_no * 57));
                spawn_ent(ENT_FUEL, channel_x(next_fuel, 12) & ~3,
                          next_fuel, 1);
            }
            next_fuel += 760 + (int)(hash16((unsigned int)next_fuel)
                                     & 127U);
        } else {
            spawn_enemy(next_spawn);
        }
        us_interval = 78 - phase_no * 4;
        if (us_interval < 52)
            us_interval = 52;
        us_interval += (int)(hash16((unsigned int)(next_spawn + 7))
                             & 23U);
        next_spawn += us_interval;
    }
    if (!bridge_spawned && PHASE_LEN - scroll_dist < 145) {
        bridge_e = spawn_ent(ENT_BRIDGE, 0, PHASE_LEN, 1);
        bridge_spawned = 1;
    }
}

/* ---------------- placar, HUD e painel de combustivel ---------------- */

static int hud_score, hud_lives, hud_phase, hud_i;
static int hud_fuel, hud_force;

static void mirror_score(void)
{
    int a = score / 10, b = hi_score / 10;
    *(volatile unsigned char *)0x0123 =
        (unsigned char)(a > 255 ? 255 : a);
    *(volatile unsigned char *)0x0124 =
        (unsigned char)(b > 255 ? 255 : b);
}

static void add_score(int points)
{
    score += points;
    if (score > 30000)              /* int de 16 bits */
        score = 30000;
    if (score >= next_extra) {
        next_extra = next_extra >= 30000 ? 32767
                                         : next_extra + 10000;
        if (lives < 6)
            lives++;
        sfx_start(4);
    }
}

static void hud_num(int x, int y, int value, int digits)
{
    rect_fast(x, y, digits << 2, 5, COL_BLUE);
    draw_num(x, y, value, digits, COL_YELLOW);
}

static void draw_hud(void)
{
    if (hud_force) {
        rect_fast(0, 0, 128, HUD_H, COL_BLUE);
        rect_fast(0, HUD_H - 1, 128, 1, COL_GREEN);
        {
            static const struct txt labels[] = {
                {2, 9, COL_GREEN, 1, "PONTOS"},
                {54, 9, COL_GREEN, 1, "FASE"},
                {84, 9, COL_GREEN, 1, "VIDAS"}
            };
            draw_texts(labels, 3);
        }
        hud_score = hud_lives = hud_phase = -1;
    }
    if (score != hud_score) {
        hud_score = score;
        hud_num(28, 9, score, 5);
        mirror_score();
    }
    if (phase_no != hud_phase) {
        hud_phase = phase_no;
        hud_num(72, 9, phase_no > 99 ? 99 : phase_no, 2);
    }
    if (lives != hud_lives) {
        hud_lives = lives;
        hud_num(108, 9, lives, 1);
    }
}

static void draw_fuel_panel(void)
{
    if (hud_force) {
        rect_fast(0, FUEL_Y, 128, 16, COL_BLUE);
        rect_fast(0, FUEL_Y, 128, 1, COL_GREEN);
        draw_text(2, FUEL_Y + 5, "COMBUSTIVEL", COL_GREEN, 1);
        rect_fast(50, FUEL_Y + 4, 64, 7, COL_GREEN);
        hud_fuel = -1;
    }
    if (fuel != hud_fuel) {
        hud_fuel = fuel;
        hud_i = (fuel * 5) >> 3;
        if (hud_i > 62)
            hud_i = 62;
        rect_fast(51, FUEL_Y + 5, 62, 5, COL_BLUE);
        if (hud_i > 0)
            rect_fast(51, FUEL_Y + 5, hud_i, 5,
                      fuel > 25 ? COL_YELLOW : COL_RED);
    }
}

/* ---------------- desenho das entidades ---------------- */

static int br_y, br_h, br_y0, br_y1;

static void bridge_span(int x, int w)
{
    rect_fast(x, br_y, w, br_h, COL_RED);
    rect_fast(x, br_y + (br_h >> 1) - 1, w, 2, COL_YELLOW);
}

static void draw_bridge(struct ent *e)
{
    br_y = MAP_Y - 5 - (e->dist - scroll_dist);
    br_h = 10;
    if (br_y + br_h <= br_y0 || br_y >= br_y1)
        return;
    if (br_y < br_y0) { br_h -= br_y0 - br_y; br_y = br_y0; }
    if (br_y + br_h > br_y1)
        br_h = br_y1 - br_y;
    if (!bridge_down) {
        bridge_span(0, 128);
    } else {
        bridge_span(0, 44);
        bridge_span(84, 44);
    }
}

static const unsigned char *const ent_spr[8] = {
    0, spr_boat, spr_heli, spr_jet, spr_tank, spr_fuel, 0, spr_expl1
};
static int de_x, de_y, de_w, de_h;

static int de_slot;

static void draw_ent(void)
{
    de_y = ent_y();
    de_w = ent_w(cur_e->type);
    de_h = ent_h(cur_e->type);
    de_x = clampi(cur_e->x, 0, 128 - de_w);
    if (cur_e->type == ENT_BRIDGE)
        return;                     /* ponte e fundo do rio */
    if (de_y < PLAY_Y0 || de_y + de_h > PLAY_Y1)
        return;
    if (cur_e->type == ENT_HELI)
        de_y += (frame_no >> 2) & 1;
    de_slot = alloc_slot();
    if (de_slot < 0)
        return;                     /* pool cheio: pula o quadro */
    save_prev(cur_prev, de_x, de_y, de_w, de_h, de_slot);
    blit_sprite(de_x, de_y, de_w >> 2, de_h, ent_spr[cur_e->type],
                cur_e->type == ENT_EXPL ? ((cur_e->timer & 2) ? 1 : 0) :
                cur_e->type == ENT_FUEL ? 0 : cur_e->dir < 0);
}

static int dp_flame, ds_plane;

static void draw_plane(void)
{
    if (invuln_timer > 0 && ((frame_no >> 2) & 1))
        return;                     /* piscada pos-morte */
    blit_sprite(plane_x, plane_y, 3, 11, spr_plane, 0);
    dp_flame = 1 + speed_level + ((frame_no >> 1) & 1);
    rect_fast(plane_x + 5, plane_y + 11, 2, dp_flame, COL_RED);
}

static int ds_i;

static void draw_bridge_range(int y0, int y1)
{
    if (bridge_e && bridge_e->alive) {
        br_y0 = y0;
        br_y1 = y1;
        draw_bridge(bridge_e);
    }
}

static void draw_scene(void)
{
    /* apaga entidades do quadro anterior restaurando o fundo */
    for (ds_i = 0; ds_i < MAXENT; ds_i++)
        restore_prev(&prev_ents[ds_i]);
    restore_prev(&prev_bullets[0]);
    restore_prev(&prev_bullets[1]);
    restore_prev(&prev_plane);
    pool_used = 0;
    if (full_redraw) {
        river_start_idx = 0;
        river_count = PLAY_H;
        draw_river();
        draw_bridge_range(PLAY_Y0, PLAY_Y1);
        full_redraw = 0;
        bridge_dirty = 0;
    } else {
        /* rola a VRAM em passos de 4 px: o LDDR da faixa inteira
         * custa ~10 ticks, metade do quadro; acumular 2 quadros
         * de rolagem normal corta esse custo pela metade */
        scroll_accum += ds_scroll;
        if (scroll_accum >= 4) {
            sv_dst = (unsigned char *)(0x8000 + PLAY_Y1 * 32 - 1);
            sv_src = sv_dst - scroll_accum * 32;
            sv_count = (PLAY_H - scroll_accum) * 32;
            scroll_vram();
            river_start_idx = 0;
            river_count = (unsigned char)scroll_accum;
            draw_river();
            draw_bridge_range(PLAY_Y0, PLAY_Y0 + scroll_accum);
            scroll_accum = 0;
        }
        if (bridge_dirty) {
            /* ponte destruida: redesenha as linhas do tabuleiro */
            if (bridge_e && bridge_e->alive) {
                ds_i = MAP_Y - (bridge_e->dist - scroll_dist);
                river_start_idx =
                    (unsigned char)(ds_i - 7 - PLAY_Y0);
                river_count = 14;
                draw_river();
                draw_bridge_range(ds_i - 7, ds_i + 7);
            }
            bridge_dirty = 0;
        }
    }
    for (ds_i = 0; ds_i < MAXENT; ds_i++) {
        cur_e = &ents[ds_i];
        cur_prev = &prev_ents[ds_i];
        if (cur_e->alive)
            draw_ent();
    }
    for (ds_i = 0; ds_i < 2; ds_i++) {
        bp = &bullets[ds_i];
        if (bp->alive) {
            de_slot = alloc_slot();
            if (de_slot >= 0) {
                save_prev(&prev_bullets[ds_i], bp->x, bp->y - 1,
                          2, 7, de_slot);
                rect_fast(bp->x, bp->y, 2, 6, COL_YELLOW);
                plot(bp->x, bp->y - 1, COL_RED);
            }
        }
    }
    if (ds_plane) {
        save_prev(&prev_plane, plane_x, plane_y, PLANE_W, 17, 255);
        draw_plane();
    }
    draw_hud();
    draw_fuel_panel();
}

/* ---------------- atualizacao ---------------- */

static int be_cy, be_w, ex_cx;

static void bounce_ent(void)
{
    be_cy = MAP_Y - (cur_e->dist - scroll_dist);
    be_w = ent_w(cur_e->type);
    if (be_cy >= PLAY_Y0 && be_cy < PLAY_Y1) {
        int idx = be_cy - PLAY_Y0;
        rv_l = river_left[idx]; rv_r = river_right[idx];
        rv_il = river_il[idx]; rv_ir = river_ir[idx];
    } else {
        river_at(cur_e->dist);
    }
    if (cur_e->x < rv_l + 1) { cur_e->x = rv_l + 1; cur_e->dir = 1; }
    if (cur_e->x + be_w > rv_r - 1) {
        cur_e->x = rv_r - be_w - 1; cur_e->dir = -1;
    }
    if (rv_ir > rv_il && cur_e->x + be_w > rv_il &&
        cur_e->x < rv_ir) {
        if (cur_e->dir > 0) { cur_e->x = rv_il - be_w; cur_e->dir = -1; }
        else { cur_e->x = rv_ir; cur_e->dir = 1; }
    }
}

static void explode_ent(int points)
{
    ex_cx = cur_e->x + (ent_w(cur_e->type) >> 1);
    cur_e->type = ENT_EXPL;
    cur_e->x = clampi(ex_cx - 8, 0, 112);
    cur_e->timer = 14;
    if (points > 0)
        add_score(points);
    sfx_start(2);
}

/* atualizacao do mundo; entrada em uw_input/uw_dt, devolve
 * uw_died. Globais no lugar de locais: ver cur_e. */
static int uw_input, uw_dt, uw_died;
static int uw_step, uw_i, uw_j, uw_scroll, uw_target, uw_ty, uw_cy;
static int uw_type, uw_x, uw_dir, uw_bx, uw_by, uw_balive;

static void update_world(void)
{
    uw_died = 0;
    uw_scroll = 0;
    uw_target = (uw_input & MOVE_UP) ? 5 :
                (uw_input & MOVE_DOWN) ? 1 : 2;
    for (uw_step = 0; uw_step < uw_dt; uw_step++) {
        frame_no++;
        /* velocidade sobe/desce um nivel a cada 5 quadros */
        if (speed_level != uw_target && ++speed_counter >= 5) {
            speed_counter = 0;
            speed_level += speed_level < uw_target ? 1 : -1;
        }
        if (uw_input & MOVE_LEFT)
            plane_x -= 3;
        if (uw_input & MOVE_RIGHT)
            plane_x += 3;
        plane_x = clampi(plane_x, 0, 128 - PLANE_W);
        uw_ty = 152 - speed_level * 6;
        if (plane_y < uw_ty) plane_y++;
        else if (plane_y > uw_ty) plane_y--;
        scroll_dist += speed_level;
        uw_scroll += speed_level;
        if (fire_cooldown > 0)
            fire_cooldown--;
        if (invuln_timer > 0)
            invuln_timer--;
        /* entidades */
        for (cur_e = ents; cur_e < ents + MAXENT; cur_e++) {
            if (!cur_e->alive)
                continue;
            uw_type = cur_e->type;
            cur_y = ent_y();
            if (cur_y > PLAY_Y1 + 4) {
                cur_e->alive = 0;
                continue;
            }
            if (uw_type == ENT_BOAT) {
                if (frame_no & 1) {
                    cur_e->x += cur_e->dir;
                    bounce_ent();
                }
            } else if (uw_type == ENT_HELI) {
                cur_e->x += cur_e->dir * (phase_no >= 5 ? 2 : 1);
                bounce_ent();
            } else if (uw_type == ENT_JET) {
                cur_e->x += cur_e->dir * (phase_no >= 3 ? 5 : 4);
                if (cur_e->x < 0 || cur_e->x > 112)
                    cur_e->alive = 0;
            } else if (uw_type == ENT_EXPL) {
                if (--cur_e->timer <= 0)
                    cur_e->alive = 0;
            }
        }
        /* tiros do aviao */
        for (bp = bullets; bp < bullets + 2; bp++) {
            if (!bp->alive)
                continue;
            uw_bx = bp->x;
            uw_by = bp->y - 9;
            bp->y = uw_by;
            if (uw_by < PLAY_Y0) {
                bp->alive = 0;
                continue;
            }
            uw_balive = 1;
            for (cur_e = ents; cur_e < ents + MAXENT && uw_balive;
                 cur_e++) {
                if (!cur_e->alive || cur_e->type == ENT_EXPL)
                    continue;
                uw_type = cur_e->type;
                uw_x = cur_e->x;
                cur_y = ent_y();
                if (uw_type == ENT_BRIDGE) {
                    uw_cy = MAP_Y - (cur_e->dist - scroll_dist);
                    if (!bridge_down &&
                        uw_by < uw_cy + 5 && uw_cy - 5 < uw_by + 6) {
                        struct ent *ex;
                        uw_balive = 0;
                        bridge_down = 1;
                        bridge_dirty = 1;
                        kills++;
                        add_score(500);
                        ex = spawn_ent(ENT_EXPL,
                            clampi(uw_bx - 8, 0, 112),
                            cur_e->dist, 1);
                        if (ex)
                            ex->timer = 14;
                        sfx_start(4);
                    }
                    continue;
                }
                if (uw_bx < uw_x + ent_w(uw_type) &&
                    uw_x < uw_bx + 2 &&
                    uw_by < cur_y + ent_h(uw_type) &&
                    cur_y < uw_by + 6) {
                    uw_balive = 0;
                    if (uw_type == ENT_FUEL) {
                        explode_ent(80);
                    } else {
                        kills++;
                        explode_ent(uw_type == ENT_BOAT ? 30 :
                                    uw_type == ENT_HELI ? 60 :
                                    uw_type == ENT_JET ? 100 : 250);
                    }
                }
            }
            bp->alive = uw_balive;
        }
        /* combustivel drena com o tempo */
        if (++fuel_counter >= (phase_no >= 4 ? 7 : 8)) {
            fuel_counter = 0;
            if (fuel > 0)
                fuel--;
        }
    }
    scroll_geometry(uw_scroll);
    update_spawns();

    /* reabastecimento sobre o posto */
    refueling = 0;
    for (cur_e = ents; cur_e < ents + MAXENT; cur_e++) {
        if (!cur_e->alive || cur_e->type != ENT_FUEL)
            continue;
        cur_y = ent_y();
        if (plane_x < cur_e->x + 12 && cur_e->x < plane_x + PLANE_W &&
            plane_y < cur_y + 14 && cur_y < plane_y + PLANE_H) {
            if (!was_refueling && fuel < 100) {
                refuels++;
                sfx_start(5);
            }
            refueling = 1;
            fuel += 6 * uw_dt;
            if (fuel > 100)
                fuel = 100;
        }
    }
    was_refueling = refueling;
    if (fuel <= 0) {
        fuel = 0;
        uw_died = 1;
    }
    if (fuel <= 25 && fuel > 0 && (frame_no % 24) == 0)
        sfx_start(5);

    /* colisao com margem/ilha (amostra nariz, asas e cauda) */
    {
        static const unsigned char pts[5][2] = {
            {6, 1}, {2, 8}, {9, 8}, {6, 10}, {5, 6}
        };
        for (uw_i = 0; uw_i < 5 && !uw_died; uw_i++) {
            uw_j = plane_x + pts[uw_i][0];
            uw_cy = clampi(plane_y + pts[uw_i][1] - PLAY_Y0,
                           0, PLAY_H - 1);
            if (uw_j < river_left[uw_cy] + 1 ||
                uw_j >= river_right[uw_cy] - 1 ||
                (uw_j >= river_il[uw_cy] && uw_j < river_ir[uw_cy]))
                uw_died = 1;
        }
    }
    /* colisao com inimigos e com a ponte intacta */
    for (cur_e = ents; cur_e < ents + MAXENT && !uw_died; cur_e++) {
        if (!cur_e->alive)
            continue;
        if (cur_e->type == ENT_BRIDGE) {
            uw_cy = MAP_Y - (cur_e->dist - scroll_dist);
            if (!bridge_down &&
                plane_y < uw_cy + 5 && uw_cy - 5 < plane_y + PLANE_H)
                uw_died = 1;
        } else if (cur_e->type != ENT_FUEL &&
                   cur_e->type != ENT_EXPL && invuln_timer <= 0) {
            cur_y = ent_y();
            if (plane_x + 2 < cur_e->x + ent_w(cur_e->type) - 2 &&
                cur_e->x + 2 < plane_x + PLANE_W - 2 &&
                plane_y + 2 < cur_y + ent_h(cur_e->type) - 1 &&
                cur_y + 1 < plane_y + PLANE_H - 2)
                uw_died = 1;
        }
    }
}

static void clear_world(void)
{
    memset(ents, 0, sizeof(ents));
    memset(bullets, 0, sizeof(bullets));
    bridge_spawned = 0;
    bridge_e = 0;
    bridge_down = 0;
    refueling = 0;
    fire_cooldown = 0;
}

/* inicio de fase (ou respawn depois da morte) */
static void reset_phase(int fuel_full)
{
    clear_world();
    scroll_dist = 0;
    plane_x = 58;
    plane_y = 140;
    speed_level = 2;
    speed_counter = 0;
    if (fuel_full)
        fuel = 100;
    fuel_counter = 0;
    next_spawn = 240;
    next_fuel = fuel_full ? 820 : 520;
    invuln_timer = 40;
    fill_geometry();
    memset(prev_ents, 0, sizeof(prev_ents));
    memset(prev_bullets, 0, sizeof(prev_bullets));
    memset(&prev_plane, 0, sizeof(prev_plane));
    pool_used = 0;
    full_redraw = 1;
    bridge_dirty = 0;
    scroll_accum = 0;
    hud_force = 1;
    draw_hud();
    draw_fuel_panel();
    hud_force = 0;
}

static int pg_i;
static unsigned int pg_last, pg_now;

static struct prev prev_expl;

static void death_animation(void)
{
    memset(&prev_expl, 0, sizeof(prev_expl));
    sfx_start(3);
    for (pg_i = 0; pg_i < 34; pg_i++) {
        restore_prev(&prev_expl);
        ds_plane = 0;
        ds_scroll = 0;
        draw_scene();
        de_slot = alloc_slot();
        if (de_slot >= 0) {
            save_prev(&prev_expl, clampi(plane_x - 2, 0, 112),
                      clampi(plane_y - 1, PLAY_Y0, PLAY_Y1 - 10),
                      16, 10, de_slot);
            blit_sprite(clampi(plane_x - 2, 0, 112),
                        clampi(plane_y - 1, PLAY_Y0, PLAY_Y1 - 10),
                        4, 10, spr_expl1, (pg_i & 2) ? 1 : 0);
        }
        sfx_tick(1, 0);
        frame_wait();
        frame_no++;
    }
    restore_prev(&prev_expl);
    sound_off();
}

/* joga ate acabarem as vidas */
static void play_game(void)
{
    pg_last = ticks;
    reset_phase(1);
    while (lives > 0) {
        pg_now = ticks;
        uw_dt = (int)((pg_now - pg_last + 9U) / 18U);
        pg_last = pg_now;
        if (uw_dt < 1) uw_dt = 1;
        if (uw_dt > 3) uw_dt = 3;

        uw_input = read_input();
        if ((uw_input & MOVE_FIRE) && fire_cooldown <= 0) {
            for (bp = bullets; bp < bullets + 2; bp++)
                if (!bp->alive) {
                    bp->alive = 1;
                    bp->x = plane_x + 5;
                    bp->y = plane_y - 6;
                    fire_cooldown = 7;
                    shots_fired++;
                    sfx_start(1);
                    break;
                }
        }
        update_world();
        ds_plane = 1;
        ds_scroll = uw_scroll;
        draw_scene();
        sfx_tick(uw_dt, speed_level);
        frame_wait();

        if (uw_died) {
            lives--;
            deaths++;
            draw_hud();
            death_animation();
            if (lives <= 0)
                return;
            reset_phase(1);
            pg_last = ticks;
            continue;
        }
        /* atravessou a ponte destruida: proxima fase */
        if (bridge_down && scroll_dist >= PHASE_LEN - 16) {
            phase_no++;
            reset_phase(0);
            pg_last = ticks;
        }
    }
}

/* ---------------- titulo e fim de jogo ---------------- */

static void draw_title(void)
{
    rect_fast(0, 0, 128, 50, COL_BLUE);
    rect_fast(0, 49, 128, 1, COL_GREEN);
    draw_text_c(3, "RIVER", COL_YELLOW, 3);
    draw_text_c(21, "RAID", COL_RED, 3);
    rect_fast(0, FUEL_Y, 128, 16, COL_BLUE);
    rect_fast(0, FUEL_Y, 128, 1, COL_GREEN);
    draw_text_c(FUEL_Y + 2, "M TECLADO - FOGO JOYSTICK",
                COL_YELLOW, 1);
    draw_text_c(FUEL_Y + 9, "Q ACELERA A FREIA O P M TIRO",
                COL_GREEN, 1);
}

static int scr_input, scr_prev;

static void title_screen(void)
{
    scr_prev = 0xFFFF;
    phase_no = 1;
    scroll_dist = 0;
    speed_level = 2;
    invuln_timer = 0;
    refueling = 0;
    clear_world();
    fill_geometry();
    draw_title();
    river_start_idx = 26;           /* rio abaixo do logo (y=50) */
    river_count = PLAY_H - 26;
    draw_river();
    rect_fast(0, 56, 128, 8, COL_RED);      /* ponte */
    rect_fast(0, 59, 128, 2, COL_YELLOW);
    blit_sprite(58, 98, 3, 14, spr_fuel, 0);
    memset(&prev_plane, 0, sizeof(prev_plane));
    plane_x = 58;
    plane_y = 146;
    save_prev(&prev_plane, plane_x, plane_y, PLANE_W, 17, 255);
    draw_plane();
    for (;;) {
        scr_input = read_input();
        if ((scr_input & MOVE_FIRE) && !(scr_prev & MOVE_FIRE)) {
            control_joystick_mode = input_fire_joy && !input_fire_key;
            sound_off();
            return;
        }
        scr_prev = scr_input;
        if ((frame_no & 15) == 0) { /* aviao balancando */
            restore_prev(&prev_plane);
            plane_y = 146 + ((frame_no >> 4) & 1);
            save_prev(&prev_plane, plane_x, plane_y, PLANE_W, 17,
                      255);
            draw_plane();
        }
        frame_wait();
        frame_no++;
    }
}

static void game_over_screen(void)
{
    scr_prev = 0xFFFF;
    rect_fast(14, 58, 100, 76, COL_GREEN);
    rect_fast(16, 60, 96, 72, COL_BLUE);
    {
        static const struct txt lines[] = {
            {255, 68, COL_YELLOW, 2, "FIM DE JOGO"},
            {30, 94, COL_GREEN, 1, "PONTOS"},
            {30, 104, COL_GREEN, 1, "RECORDE"},
            {255, 124, COL_GREEN, 1, "FOGO VOLTA"}
        };
        draw_texts(lines, 4);
    }
    draw_num(58, 94, score, 5, COL_YELLOW);
    draw_num(58, 104, hi_score, 5, COL_YELLOW);
    for (;;) {
        scr_input = read_input();
        if ((scr_input & MOVE_FIRE) && !(scr_prev & MOVE_FIRE))
            return;
        scr_prev = scr_input;
        frame_wait();
        frame_no++;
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

static int gm_i;
static volatile unsigned char *gm_page;

static void gaming_mode_init(void)
{
    gm_page = (volatile unsigned char *)0x0100;
    for (gm_i = 0; gm_i < 256; gm_i++)
        gm_page[gm_i] = 0xFF;       /* musica/shape/etc. desligados */
    *MC_PLAY = 0x01;
    *MC_PLAYMX = 0x01;
    *MC_HEAD = 0x00;
    *MC_RCRDPT = 0x010B;
    for (gm_i = 0; gm_i < 16; gm_i++)
        MC_RECORD[gm_i] = 0;
    for (gm_i = 0; gm_i < 4; gm_i++)
        MC_KEY0[gm_i] = 0xFF;
    *MC_JOB = 0xC9;                 /* RET */
    *MC_SCOREA = 0;
    *MC_SCOREB = 0;
    *MC_SHAPE0 = 0xFF;
    *MC_JOBM = 0xC9;                /* RET */
    gm_page[0x39] = 0;
    gm_page[0x42] = 0;
    gm_page[0x4B] = 0;
    gm_page[0x5E] = 0;
    *MC_DSNAM = 0x8000;
    *MC_DENAM = 0x8200;
}

int main(void)
{
    hi_score = 0;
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
        score = 0;
        lives = 3;
        phase_no = 1;
        next_extra = 10000;
        shots_fired = 0;
        kills = 0;
        deaths = 0;
        refuels = 0;
        play_game();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

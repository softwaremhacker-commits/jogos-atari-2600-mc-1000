/*
 * GRAVITAR MC-1000 - porte homebrew para o CCE MC-1000
 * ------------------------------------------------------------
 * Recriacao original, escrita do zero em C (z88dk, alvo +mc1000),
 * inspirada na mecanica classica do Gravitar (Atari 2600, do
 * catalogo Top 100 do conjunto MC 1000 Software): mapa de um
 * sistema solar com o sol puxando a nave, planetas para entrar,
 * superficie com gravidade, bunkers que atiram, reatores para
 * destruir e combustivel que gasta com o motor e se repoe com o
 * feixe trator nos tanques. Limpar os planetas avanca de sistema,
 * com gravidade mais forte. Nenhum codigo, grafico ou som do
 * cartucho original foi copiado; desenhos e sons sao originais,
 * feitos para o hardware do MC-1000.
 *
 * Motor reaproveitado do Asteroids MC-1000 (mesmo conjunto): modo
 * de jogo (gaming mode, regra do Marcelo) com -subtype=gaming/
 * TLOAD, pagina 0x0100-0x01FF reinicializada, placar espelhado em
 * MC_SCOREA/MC_SCOREB, IRQ da ROM nao encadeada, IRQ propria de
 * 368 Hz so contando ticks, matriz do teclado/joystick lida direto
 * pelo AY-3-8910 (reg7 reescrito a cada varredura), desenho
 * incremental (so o objeto que mudou de pixel e apagado/
 * redesenhado, nunca a tela toda) e temporizacao compensada por
 * dt (passos de ~1/30 s, ate 6 por quadro). Diferenca: nave, tiros
 * e particulas sao desenhados em XOR, para apagar restaurando o
 * terreno/planeta por baixo sem redesenhar a cena estatica.
 *
 * VIDEO: RG6/HGR do MC6847 - 256x192, 2 cores, 1 bit por pixel,
 * VRAM direta em 0x8000 (32 bytes por linha, 6 KB), porta
 * 0x80 = 0x9E (CSS=1: branco sobre preto). Escolhido porque o
 * jogo e de vetores finos sobre fundo escuro - contorno do
 * terreno, circulos dos planetas e do sol, nave que gira em 32
 * direcoes - e a resolucao horizontal de 256 (contra 128 do CG6)
 * da relevo e angulos legiveis e espaco para o mapa inteiro.
 * Custo declarado: so 2 cores, sem as 4 cores do CG6.
 *
 * Posicoes/velocidades em ponto fixo de 4 bits (1/16 de pixel
 * por passo de ~1/30 s), tudo bem dentro do int de 16 bits.
 * Colisoes testam |dx|/|dy| antes de elevar ao quadrado.
 *
 * Controles (quem comeca escolhe o modo, pois Q e o mesmo ponto
 * eletrico do "baixo" do joystick 1): esquerda/direita giram,
 * cima = propulsao, baixo = feixe trator (na superficie),
 * fogo = tiro. Teclado: O/P giram, Q propulsao, A feixe,
 * M/espaco tiro. Joystick: direcoes + fogo.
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
#define TOP_Y    10             /* abaixo do HUD */
#define MAX_BUL  8
#define MAX_PART 6
#define NPLANETS 4
#define MAX_TGT  10             /* bunkers+reatores+tanques */
#define FUEL_MAX 10000
#define ST_MAP   0
#define ST_SURF  1

/* direcoes: 32 angulos, 0 = leste, crescendo no sentido horario
 * (y cresce para baixo); 24 = norte. Vetores em escala 16. */
static const signed char dir_x[32] = {
    16,16,15,13,11,9,6,3,0,-3,-6,-9,-11,-13,-15,-16,
    -16,-16,-15,-13,-11,-9,-6,-3,0,3,6,9,11,13,15,16
};
static const signed char dir_y[32] = {
    0,3,6,9,11,13,15,16,16,16,15,13,11,9,6,3,
    0,-3,-6,-9,-11,-13,-15,-16,-16,-16,-15,-13,-11,-9,-6,-3
};

/* tiros e particulas com o mesmo layout, para o desenho
 * incremental generico; extra[]: tiro = inimigo/vida,
 * particula = vida. Posicoes em ponto fixo 1/16. */
struct obj {
    char active, drawn;
    char extra[4];
    int x, y, vx, vy;
    unsigned char px, py;
};

static struct obj buls[MAX_BUL];
static struct obj parts[MAX_PART];

unsigned int score, hi_score;
int lives, system_no, game_state, planet_idx, planets_cleared;
int fuel, tractor_count, beam_on;
int targets_left, bunkers_left, reactors_left, kills, shots_fired;
int enemy_shots, ship_state;    /* 0 viva 1 explodindo */
int ship_x, ship_y, ship_vx, ship_vy, ship_angle, ship_invuln;
int dbg_planet_x, dbg_planet_y; /* 1o planeta nao limpo (smoke) */
int dbg_bunker_x, dbg_bunker_y; /* 1o bunker ativo (smoke) */
int dbg_reactor_x, dbg_reactor_y;
int dbg_tank_x, dbg_tank_y;
static unsigned char ship_px, ship_py, ship_drawn;
static unsigned char ship_drawn_ang, ship_flame;
static unsigned char ship_drawn_flame, ship_timer;
static unsigned char fire_cool, rot_acc;
static unsigned char frame_no, hud_dirty, beam_drawn;
static signed char fuel_bar_w;
static unsigned char beam_x, beam_y0, beam_y1, beam_dy1;
static unsigned char full_dirty;
static unsigned char pend_n;
static int pend_x[2], pend_y[2];
static unsigned int next_extra;
static unsigned int rng_state;

static void sfx_start(int kind);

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

static void add_score(unsigned int points)
{
    score += points;
    hud_dirty = 1;
    if (score >= next_extra) {
        next_extra += 10000;
        if (lives < 9)
            lives++;
        sfx_start(4);
    }
    mirror_score();
}

static void plot(int x, int y, unsigned char c);

/* plot em assembly RG6 (1 bit/pixel, 32 bytes/linha); c: 0 apaga, 1 acende, 2 XOR */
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
    cp 2
    jr z,plot_xor
    or a
    jr z,plot_off
    ld a,b
    or (hl)
    ld (hl),a
    ret
plot_xor:
    ld a,b
    xor (hl)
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



/* retangulo cheio em assembly (1 bit/pixel, com recorte),
 * no espirito do rect_fast do Freeway/HERO */
static void rect_fill(int x, int y, int w, int h, unsigned char c);
#asm
_rect_fill:
    push ix
    ld ix,0
    add ix,sp
    ld a,(ix+4)         ; cor
    or a
    ld a,0
    jr z,rf_fill
    ld a,$FF
rf_fill:
    ld (rf_pat),a
    ld a,(ix+6)         ; h
    ld (rf_h),a
    ld a,(ix+7)
    or a
    jp nz,rf_ret
    ld a,(rf_h)
    or a
    jp z,rf_ret
    ld l,(ix+8)         ; w
    ld h,(ix+9)
    ld (rf_w),hl
    ld a,(ix+10)        ; y
    ld (rf_y),a
    ld a,(ix+11)
    or a
    jp nz,rf_ret
    ld a,(rf_y)
    cp 192
    jp nc,rf_ret
    ld l,(ix+12)        ; x
    ld h,(ix+13)
    ld (rf_x),hl
    pop ix
    ; recorte vertical: y+h <= 192
    ld a,(rf_y)
    ld b,a
    ld a,(rf_h)
    add a,b
    jr nc,rf_hok
    ld a,192
    sub b
    ld (rf_h),a
rf_hok:
    ld a,b
    ld c,a
    ld a,(rf_h)
    add a,c
    cp 193
    jr c,rf_hok2
    ld a,192
    sub c
    ld (rf_h),a
rf_hok2:
    ; recorte a esquerda
    ld hl,(rf_x)
    bit 7,h
    jr z,rf_xok
    ld de,(rf_w)
    add hl,de
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ld (rf_w),hl
    ld hl,0
    ld (rf_x),hl
rf_xok:
    ld a,(rf_x+1)
    or a
    ret nz
    ld hl,(rf_w)
    bit 7,h
    ret nz
    ld a,h
    or l
    ret z
    ld de,(rf_x)
    add hl,de
    ld a,h
    or a
    jr z,rf_wok
    ld hl,(rf_x)
    ld a,l
    neg
    ld l,a
    ld h,0
    ld (rf_w),hl
rf_wok:
    ld hl,(rf_x)
    ld de,(rf_w)
    add hl,de
    dec hl
    ld a,l
    srl a
    srl a
    srl a
    ld (rf_b2),a
    ld a,(rf_x)
    srl a
    srl a
    srl a
    ld (rf_b1),a
    ld b,a
    ld a,(rf_b2)
    sub b
    ld (rf_n),a
    ld a,(rf_x)
    and 7
    ld e,a
    ld d,0
    ld hl,rf_m1tab
    add hl,de
    ld a,(hl)
    ld (rf_m1),a
    ld hl,(rf_x)
    ld de,(rf_w)
    add hl,de
    dec hl
    ld a,l
    and 7
    ld e,a
    ld d,0
    ld hl,rf_m2tab
    add hl,de
    ld a,(hl)
    ld (rf_m2),a
    ; p = $8000 + y*32 + b1
    ld a,(rf_y)
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld a,(rf_b1)
    ld e,a
    ld d,0
    add hl,de
    ld (rf_p),hl
    ld a,(rf_h)
    ld (rf_rows),a
rf_row:
    ld hl,(rf_p)
    ld a,(rf_n)
    or a
    jr z,rf_single
    ld a,(rf_m1)
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(rf_pat)
    and b
    or c
    ld (hl),a
    inc hl
    ld a,(rf_n)
    dec a
    jr z,rf_last
    ld b,a
    ld a,(rf_pat)
rf_mid:
    ld (hl),a
    inc hl
    djnz rf_mid
rf_last:
    ld a,(rf_m2)
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(rf_pat)
    and b
    or c
    ld (hl),a
    jr rf_next
rf_single:
    ld a,(rf_m1)
    ld b,a
    ld a,(rf_m2)
    and b
    ld b,a
    cpl
    and (hl)
    ld c,a
    ld a,(rf_pat)
    and b
    or c
    ld (hl),a
rf_next:
    ld hl,(rf_p)
    ld de,32
    add hl,de
    ld (rf_p),hl
    ld a,(rf_rows)
    dec a
    ld (rf_rows),a
    jr nz,rf_row
    ret
rf_ret:
    pop ix
    ret
rf_m1tab: db $FF,$7F,$3F,$1F,$0F,$07,$03,$01
rf_m2tab: db $80,$C0,$E0,$F0,$F8,$FC,$FE,$FF
rf_x: dw 0
rf_w: dw 0
rf_p: dw 0
rf_y: db 0
rf_h: db 0
rf_pat: db 0
rf_b1: db 0
rf_b2: db 0
rf_n: db 0
rf_m1: db 0
rf_m2: db 0
rf_rows: db 0
#endasm


static void clear_screen(void)
{
    memset((void *)0x8000, 0, 6144);
}

/* linha de Bresenham (contornos da nave/asteroides/disco);
 * cor em line_c. Em assembly, com ponteiro/mascara da VRAM
 * avancando junto com x/y: a versao em C do sdcc gastava
 * ~0,5 s por quadro redesenhando os contornos. */
static unsigned char line_c;
static void draw_line(int x0, int y0, int x1, int y1);
#asm
_draw_line:
    push ix
    ld ix,0
    add ix,sp
    ld l,(ix+4)         ; y1
    ld h,(ix+5)
    ld (dl_y1),hl
    ld l,(ix+6)         ; x1
    ld h,(ix+7)
    ld (dl_x1),hl
    ld l,(ix+8)         ; y0
    ld h,(ix+9)
    ld (dl_y0),hl
    ld l,(ix+10)        ; x0
    ld h,(ix+11)
    ld (dl_x0),hl
    pop ix
    ; dx = abs(x1-x0), sx = sinal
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
    ld (dl_dx),hl
    ; dy = -abs(y1-y0), sy = sinal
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
    ld de,0
    ex de,hl
    or a
    sbc hl,de           ; dy = -abs(...)
    ld (dl_dy),hl
    ld de,(dl_dx)
    add hl,de
    ld (dl_err),hl      ; err = dx+dy
    ; p = $8000 + y0*32 + x0/8 ; mascara = $80 >> (x0&7)
    ld hl,(dl_y0)
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld de,$8000
    add hl,de
    ld (dl_p),hl
    ld hl,(dl_x0)
    ld a,l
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
    ld hl,(dl_x0)
    sra h
    rr l
    sra h
    rr l
    sra h
    rr l
    ld de,(dl_p)
    add hl,de
    ld (dl_p),hl
    ld hl,(dl_p)
    ld a,(dl_mask)
    ld b,a
    ld a,(_line_c)
    ld c,a
    ld de,(dl_err)
dl_loop:
    ; plot se 0<=x0<256 e 0<=y0<192 (HL=p B=mascara C=cor DE=err)
    ld a,(dl_x0+1)
    or a
    jr nz,dl_noplot
    ld a,(dl_y0+1)
    or a
    jr nz,dl_noplot
    ld a,(dl_y0)
    cp 192
    jr nc,dl_noplot
    ld a,c
    cp 2
    jr z,dl_xor
    or a
    jr z,dl_off
    ld a,b
    or (hl)
    ld (hl),a
    jr dl_noplot
dl_xor:
    ld a,b
    xor (hl)
    ld (hl),a
    jr dl_noplot
dl_off:
    ld a,b
    cpl
    and (hl)
    ld (hl),a
dl_noplot:
    push hl
    ld hl,(dl_x0)
    ld a,(dl_x1)
    cp l
    jr nz,dl_step
    ld a,(dl_x1+1)
    cp h
    jr nz,dl_step
    ld hl,(dl_y0)
    ld a,(dl_y1)
    cp l
    jr nz,dl_step
    ld a,(dl_y1+1)
    cp h
    jr nz,dl_step
    pop hl
    ret
dl_step:
    pop hl
    ; e2 = 2*err
    ld a,e
    add a,a
    ld (dl_e2),a
    ld a,d
    adc a,a
    ld (dl_e2+1),a
    ; se e2 >= dy: err += dy; x0 += sx; mascara anda
    push de
    push hl
    ld hl,(dl_e2)
    ld de,(dl_dy)
    or a
    sbc hl,de
    bit 7,h
    pop hl
    pop de
    jr nz,dl_ytest
    push hl
    ld hl,(dl_dy)
    add hl,de
    ex de,hl
    ld hl,(dl_x0)
    ld a,(dl_sx)
    bit 7,a
    jr nz,dl_xdec
    inc hl
    ld (dl_x0),hl
    pop hl
    srl b
    jr nz,dl_ytest
    ld b,$80
    inc hl
    jr dl_ytest
dl_xdec:
    dec hl
    ld (dl_x0),hl
    pop hl
    sla b
    jr nz,dl_ytest
    ld b,$01
    dec hl
dl_ytest:
    ; se e2 <= dx: err += dx; y0 += sy; p += sy*32
    push de
    push hl
    ld hl,(dl_dx)
    ld de,(dl_e2)
    or a
    sbc hl,de
    bit 7,h
    pop hl
    pop de
    jp nz,dl_loop
    push hl
    ld hl,(dl_dx)
    add hl,de
    ex de,hl
    ld hl,(dl_y0)
    ld a,(dl_sy)
    bit 7,a
    jr nz,dl_ydec
    inc hl
    ld (dl_y0),hl
    pop hl
    push bc
    ld bc,32
    add hl,bc
    pop bc
    jp dl_loop
dl_ydec:
    dec hl
    ld (dl_y0),hl
    pop hl
    push bc
    ld bc,32
    or a
    sbc hl,bc
    pop bc
    jp dl_loop
dl_x0: dw 0
dl_y0: dw 0
dl_x1: dw 0
dl_y1: dw 0
dl_dx: dw 0
dl_dy: dw 0
dl_err: dw 0
dl_e2: dw 0
dl_p: dw 0
dl_sx: db 0
dl_sy: db 0
dl_mask: db 0
#endasm


/* ---------------- fonte 3x5 original ---------------- */

static const char font_chars[] = " 0123456789ABCDEFGHIJKLMNOPRSTUVXY+-.!:/";
static const unsigned int font_bits[] = { 0x0000, 0x7B6F, 0x2C97, 0x73E7, 0x72CF, 0x5BC9, 0x79CF, 0x79EF, 0x7292, 0x7BEF, 0x7BCF, 0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396B, 0x5BED, 0x7497, 0x126A, 0x5BAD, 0x4927, 0x5F6D, 0x5DDD, 0x2B6A, 0x6BA4, 0x6BAD, 0x388E, 0x7492, 0x5B6F, 0x5B6A, 0x5AAD, 0x5A92, 0x05D0, 0x01C0, 0x0002, 0x2482, 0x0410, 0x12A4 };

static void draw_text(int x, int y, const char *s, unsigned char c,
                      int scale)
{
    static unsigned char r, col;
    static int gi;
    for (; *s; s++) {
        gi = 0;
        while (font_chars[gi] && font_chars[gi] != *s) gi++;
        for (r = 0; r < 5; r++)
            for (col = 0; col < 3; col++)
                if (font_bits[gi] & (1 << (14 - r * 3 - col))) {
                    if (scale == 1)
                        plot(x + col, y + r, c);
                    else
                        rect_fill(x + col * scale, y + r * scale,
                                  scale, scale, c);
                }
        x += 4 * scale;
    }
}

static void draw_text_c(int y, const char *s, unsigned char c, int scale)
{
    static int n;
    n = 0;
    while (s[n]) n++;
    draw_text((SCR_W - (n * 4 - 1) * scale) >> 1, y, s, c, scale);
}

static void draw_num(int x, int y, unsigned int value, int digits,
                     unsigned char c)
{
    static char buf[8];
    static signed char i;
    for (i = digits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + (int)(value % 10U));
        value /= 10;
    }
    buf[digits] = 0;
    draw_text(x, y, buf, c, 1);
}

/* ---------------- som (AY-3-8910) ----------------
 * Canal A: efeitos. Canal B: feixe trator / alerta de combustivel.
 * Ruido no canal C: explosoes e propulsao. Mixer 0x5C: IOA
 * saida (bit6=1), IOB entrada (bit7=0), tons A/B ligados, tom C
 * desligado, ruido so no C. A varredura da matriz reescreve
 * este mesmo valor no reg7, entao som e entrada nao brigam. */
#define AY_MIXER 0x5C

static int sfx_frames;
static int sfx_kind;    /* 1 tiro 2 explosao 3 morte da nave
                           4 vida extra 5 entrada no planeta
                           6 reator/planeta limpo */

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

static const unsigned char sfx_total[7] = { 0, 8, 16, 40, 48, 20, 24 };

static void sfx_start(int kind)
{
    sfx_kind = kind;
    sfx_frames = sfx_total[kind];
}

static int sfx_phase;

static void sfx_tick(int dt, int thrusting, int beam_on)
{
    static const int base[7] = { 0, 140, 300, 150, 560, 420, 200 };
    static const signed char slope[7] =
        { 0, 45, 8, 13, -9, -14, 6 };
    if (sfx_frames > 0) {
        sfx_frames -= dt;
        if (sfx_frames <= 0)
            ay_tone(0, 0, 0);
        else
            ay_tone(0, base[sfx_kind] +
                    slope[sfx_kind] * (sfx_total[sfx_kind] -
                                       sfx_frames), 10);
    }
    /* canal B: zumbido do feixe trator */
    if (beam_on) {
        ay_tone(1, 90 + ((sfx_phase >> 2) & 1) * 40, 8);
        sfx_phase += dt;
    } else {
        ay_tone(1, 0, 0);
    }
    /* ruido: explosao forte, propulsao fraca */
    if (sfx_frames > 0 && (sfx_kind == 2 || sfx_kind == 3 ||
                           sfx_kind == 6))
        ay_noise(9, 13);
    else if (thrusting)
        ay_noise(22, 5);
    else
        ay_noise(9, 0);
}

/* ---------------- entrada: matriz direta pelo AY ----------------
 * Y1 (0xFD): A=01 I/joy-cima=02 Q/joy-baixo=04 Y/joy-esq=08
 *            1/joy-dir=10 9/fogo=20
 * Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
 * Y4 (0xEF): espaco=08
 * No modo teclado Q = cima (propulsao) e A = baixo (feixe
 * trator); no modo joystick o mesmo ponto de Q e o "baixo"
 * (feixe trator) e I e o "cima" (propulsao). */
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
    static const unsigned char lk[4] = { 0x7F, 0xFE, 0xDF, 0xEF };
    static const unsigned char mk[4] = { 0x02, 0x04, 0x02, 0x08 };
    static int input;
    static unsigned char k;
    static unsigned char y1;
    /* Y1: I/cima, Q/baixo, A, Y/esq, 1/dir (Q muda com o modo) */
    static const unsigned char bit[5] = { 2, 4, 1, 8, 16 };
    static unsigned char act[5] =
        { MOVE_UP, MOVE_UP, MOVE_DOWN, MOVE_LEFT, MOVE_RIGHT };
    input = 0;
    y1 = scan_line(0xFD);
    act[1] = control_joystick_mode ? MOVE_DOWN : MOVE_UP;
    for (k = 0; k < 5; k++)
        if (y1 & bit[k])
            input |= act[k];
    input_fire_joy = (y1 & 0x20) != 0;    /* fogo ou 9 */
    if (input_fire_joy) input |= MOVE_FIRE;
    input_fire_key = 0;
    for (k = 0; k < 4; k++)               /* O, P, M, espaco */
        if (scan_line(lk[k]) & mk[k]) {
            if (k == 0) input |= MOVE_LEFT;
            else if (k == 1) input |= MOVE_RIGHT;
            else input_fire_key = 1;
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
    static unsigned int guard;
    guard = 0;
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


/* ---------------- sistema solar e planetas ----------------
 * Mapa fixo de 4 planetas em volta do sol (128,100); o que muda
 * de sistema para sistema e a gravidade e o numero de alvos.
 * Arrays paralelos (sem struct) para o codigo caber nos 16 KB.
 * O estado dos alvos de cada planeta (destruidos, combustivel
 * restante nos tanques) fica guardado: sair, morrer e voltar ao
 * planeta nao ressuscita bunker nem reator. */
#define SUN_X 128
#define SUN_Y 100
#define SUN_R 12

static const unsigned char planet_x[NPLANETS] = { 50, 202, 56, 206 };
static const unsigned char planet_y[NPLANETS] = { 50, 46, 152, 150 };
static const unsigned char planet_r[NPLANETS] = { 9, 11, 10, 12 };
static unsigned char planet_cleared[NPLANETS];
static unsigned char planet_visited[NPLANETS];
static unsigned char saved_active[NPLANETS * MAX_TGT];
static unsigned char saved_amt[NPLANETS * MAX_TGT];

/* alvos da superficie atual: tipo 0 bunker, 1 reator, 2 tanque;
 * x/y em pixels (y = base, sobre o terreno) */
static unsigned char tgt_active[MAX_TGT], tgt_type[MAX_TGT];
static unsigned char tgt_x[MAX_TGT], tgt_y[MAX_TGT];
static unsigned char tgt_timer[MAX_TGT];
static int tgt_amt[MAX_TGT];
static unsigned char terrain_h[17];

static int terrain_y(int x)
{
    static int seg;
    seg = x >> 4;
    return terrain_h[seg] +
           (((terrain_h[seg + 1] - terrain_h[seg]) * (x & 15)) >> 4);
}

/* gera terreno e alvos do planeta (deterministico por planeta e
 * sistema, para sair/voltar encontrar a mesma superficie) */
static void setup_planet(int idx)
{
    static const unsigned char perm[9] = { 0, 4, 8, 3, 7, 2, 6, 1, 5 };
    static unsigned int save;
    static unsigned char i, nb, nr, pi;
    save = rng_state;
    rng_state = 0x9E37U + (unsigned int)idx * 0x2545U +
                (unsigned int)system_no * 0x1111U;
    for (i = 0; i < 17; i++) {
        static unsigned char h;
        h = 128 + (rnd() & 47);
        if (i > 0) {                /* relevo sem degrau brusco */
            if (h > terrain_h[i - 1] + 16) h = terrain_h[i - 1] + 16;
            if (h < terrain_h[i - 1] - 16) h = terrain_h[i - 1] - 16;
        }
        terrain_h[i] = (unsigned char)h;
    }
    terrain_h[16] = terrain_h[0];   /* borda esquerda = direita */
    nb = 3 + (idx >> 1) + system_no - 1;
    if (nb > 6) nb = 6;
    nr = (idx == 3 || system_no >= 3) ? 2 : 1;
    if (nb + nr > 7) nb = 7 - nr;
    pi = (idx * 2 + system_no) & 7;
    for (i = 0; i < MAX_TGT; i++) {
        if (i < nb + nr + 2) {
            tgt_type[i] = (unsigned char)
                (i < nb ? 0 : i < nb + nr ? 1 : 2);
            tgt_x[i] = (unsigned char)(30 + perm[pi] * 24);
            if (++pi >= 9) pi = 0;
            tgt_y[i] = (unsigned char)terrain_y(tgt_x[i]);
            tgt_active[i] = 1;
            tgt_timer[i] = (unsigned char)(70 + (rnd() & 63));
            tgt_amt[i] = tgt_type[i] == 2 ? 3000 : 0;
        } else {
            tgt_active[i] = 0;
        }
    }
    bunkers_left = reactors_left = 0;
    for (i = 0; i < MAX_TGT; i++) {
        if (planet_visited[idx]) {  /* restaura o que ja foi feito */
            tgt_active[i] = saved_active[idx * MAX_TGT + i];
            tgt_amt[i] = saved_amt[idx * MAX_TGT + i] * 50;
        }
        if (tgt_active[i]) {
            if (tgt_type[i] == 0) bunkers_left++;
            if (tgt_type[i] == 1) reactors_left++;
        }
    }
    targets_left = bunkers_left + reactors_left;
    rng_state = save;
}

static void save_planet(void)
{
    static unsigned char i;
    planet_visited[planet_idx] = 1;
    for (i = 0; i < MAX_TGT; i++) {
        saved_active[planet_idx * MAX_TGT + i] = tgt_active[i];
        saved_amt[planet_idx * MAX_TGT + i] =
            (unsigned char)(tgt_amt[i] / 50);
    }
}

/* ---------------- desenho estatico ---------------- */

static void draw_circle(int cx, int cy, int r)
{
    static unsigned char a, x0, y0, x1, y1;
    x0 = cx + r;
    y0 = cy;
    line_c = 1;
    for (a = 2; a <= 32; a += 2) {
        static unsigned char ang;
        ang = a & 31;
        x1 = cx + ((dir_x[ang] * r) >> 4);
        y1 = cy + ((dir_y[ang] * r) >> 4);
        draw_line(x0, y0, x1, y1);
        x0 = x1;
        y0 = y1;
    }
}

/* formas dos alvos: segmentos relativos (x0,y0,x1,y1) */
static const signed char seg_bunker[20] = {
    -7,0,-4,-6, -4,-6,4,-6, 4,-6,7,0, -7,0,7,0, 0,-6,3,-11
};
static const signed char seg_reactor[24] = {
    -5,0,-5,-14, -5,-14,5,-14, 5,-14,5,0,
    -5,0,5,0, -5,-14,5,0, 5,-14,-5,0
};
static const signed char seg_tank[16] = {
    -6,0,-6,-10, -6,-10,6,-10, 6,-10,6,0, -6,0,6,0
};

static void draw_target(int i)
{
    static const signed char *s;
    static unsigned char n, j, x, y;
    s = tgt_type[i] == 0 ? seg_bunker :
        tgt_type[i] == 1 ? seg_reactor : seg_tank;
    n = tgt_type[i] == 1 ? 24 : tgt_type[i] == 0 ? 20 : 16;
    x = tgt_x[i];
    y = tgt_y[i];
    line_c = 1;
    for (j = 0; j < n; j += 4)
        draw_line(x + s[j], y + s[j + 1], x + s[j + 2], y + s[j + 3]);
    if (tgt_type[i] == 0)
        plot(x, y - 3, 1);
    else if (tgt_type[i] == 1)
        rect_fill(x - 1, y - 9, 3, 3, 1);
    else
        draw_text(x - 1, y - 8, "F", 1, 1);
}

static void draw_stars(int n, int ymax)
{
    static unsigned char i, x, y;
    for (i = 0; i < n; i++) {
        x = (unsigned char)rnd();
        y = (unsigned char)(14 + (rnd() & 127) + (rnd() & 63));
        if (y >= ymax) y -= (unsigned char)(ymax - 14);
        plot(x, y, 1);
    }
}

static void draw_rays(int cx, int cy, int r1, int r2)
{
    static unsigned char i;
    line_c = 1;
    for (i = 0; i < 32; i += 4)
        draw_line(cx + ((dir_x[i] * r1) >> 4),
                  cy + ((dir_y[i] * r1) >> 4),
                  cx + ((dir_x[i] * r2) >> 4),
                  cy + ((dir_y[i] * r2) >> 4));
}

static void draw_terrain_seg(int s)
{
    line_c = 1;
    draw_line(s * 16, terrain_h[s], (s + 1) * 16, terrain_h[s + 1]);
    draw_line(s * 16, terrain_h[s] + 1, s * 16 - 4, terrain_h[s] + 7);
}

static void draw_static(void)
{
    static unsigned char i;
    if (game_state == ST_MAP) {
        draw_stars(46, 186);
        draw_circle(SUN_X, SUN_Y, SUN_R);           /* sol */
        draw_rays(SUN_X, SUN_Y, SUN_R + 2, SUN_R + 7);
        for (i = 0; i < NPLANETS; i++) {
            draw_circle(planet_x[i], planet_y[i], planet_r[i]);
            if (planet_cleared[i]) {        /* planeta limpo: X */
                line_c = 1;
                draw_line(planet_x[i] - 4, planet_y[i] - 4,
                          planet_x[i] + 4, planet_y[i] + 4);
                draw_line(planet_x[i] + 4, planet_y[i] - 4,
                          planet_x[i] - 4, planet_y[i] + 4);
            } else {
                plot(planet_x[i], planet_y[i], 1);
            }
            draw_text(planet_x[i] - 3,
                      planet_y[i] + planet_r[i] + 3,
                      i == 0 ? "P1" : i == 1 ? "P2" :
                      i == 2 ? "P3" : "P4", 1, 1);
        }
    } else {
        draw_stars(26, 106);
        for (i = 0; i < 16; i++)            /* terreno */
            draw_terrain_seg(i);
        for (i = 0; i < MAX_TGT; i++)
            if (tgt_active[i])
                draw_target(i);
    }
}

static void draw_fuel_bar(void)
{
    static int w;
    w = fuel / 175;
    if (w > 56) w = 56;
    if (w == fuel_bar_w)
        return;
    rect_fill(196, 3, 56, 4, 0);
    if (w > 0)
        rect_fill(196, 3, w, 4, 1);
    fuel_bar_w = w;
}

static void draw_hud(void)
{
    rect_fill(0, 0, SCR_W, 9, 0);
    draw_text(2, 2, "PONTOS", 1, 1);
    draw_num(28, 2, score, 6, 1);
    draw_text(62, 2, game_state == ST_MAP ? "SISTEMA" : "PLANETA",
              1, 1);
    draw_num(92, 2, game_state == ST_MAP ? system_no :
             planet_idx + 1, game_state == ST_MAP ? 2 : 1, 1);
    if (game_state != ST_MAP) {
        draw_text(100, 2, "ALVOS", 1, 1);
        draw_num(122, 2, targets_left, 2, 1);
    }
    draw_text(138, 2, "VIDAS", 1, 1);
    draw_num(160, 2, lives, 1, 1);
    draw_text(172, 2, "COMB", 1, 1);
    rect_fill(195, 2, 58, 6, 1);
    rect_fill(196, 3, 56, 4, 0);
    fuel_bar_w = -1;
    draw_fuel_bar();
    hud_dirty = 0;
}

/* ---------------- desenho incremental (XOR) ----------------
 * Nave/tiros/particulas/feixe em XOR: desenhar de novo no mesmo
 * lugar apaga restaurando o fundo (terreno, planeta, HUD). A nave
 * e vetorial (4 segmentos), nos 32 angulos da fisica. */

static void draw_ship_at(int cx, int cy, int ang, int flame,
                         unsigned char c)
{
    static const unsigned char off[3] = { 0, 10, 22 };
    static const unsigned char rad[3] = { 8, 6, 6 };
    static int pt[8];
    static unsigned char k, a;
    for (k = 0; k < 3; k++) {
        a = (ang + off[k]) & 31;
        pt[k * 2] = cx + ((dir_x[a] * rad[k]) >> 4);
        pt[k * 2 + 1] = cy + ((dir_y[a] * rad[k]) >> 4);
    }
    pt[6] = cx - (dir_x[ang] >> 2);
    pt[7] = cy - (dir_y[ang] >> 2);
    {
        static const unsigned char idx[8] = { 0, 2, 2, 6, 6, 4, 4, 0 };
        static unsigned char a, b;
        line_c = c;
        for (k = 0; k < 8; k += 2) {
            a = idx[k];
            b = idx[k + 1];
            draw_line(pt[a], pt[a + 1], pt[b], pt[b + 1]);
        }
    }
    if (flame)
        draw_line(pt[6], pt[7], cx - ((dir_x[ang] * 3) >> 2),
                  cy - ((dir_y[ang] * 3) >> 2));
}

static void draw_obj_xor(int kind, int px, int py)
{
    plot(px, py, 2);
    if (kind == 0) {                /* tiro 2x2 */
        plot(px + 1, py, 2);
        plot(px, py + 1, 2);
        plot(px + 1, py + 1, 2);
    }
}

static void dyn_objs(struct obj *o, int n, int kind)
{
    static unsigned char px, py;
    for (; n > 0; n--, o++) {
        if (o->active) {
            px = o->x >> 4;
            py = o->y >> 4;
            if (!o->drawn || px != o->px || py != o->py) {
                if (o->drawn)
                    draw_obj_xor(kind, o->px, o->py);
                o->px = (unsigned char)px;
                o->py = (unsigned char)py;
                draw_obj_xor(kind, px, py);
                o->drawn = 1;
            }
        } else if (o->drawn) {
            draw_obj_xor(kind, o->px, o->py);
            o->drawn = 0;
        }
    }
}

static void erase_beam(void)
{
    if (beam_drawn) {
        line_c = 2;
        draw_line(beam_x, beam_y0, beam_x, beam_dy1);
        beam_drawn = 0;
    }
}

static void erase_ship(void)
{
    if (ship_drawn) {
        erase_beam();
        draw_ship_at(ship_px, ship_py, ship_drawn_ang,
                     ship_drawn_flame, 2);
        ship_drawn = 0;
    }
}

static void erase_objs(struct obj *o, int n, int kind)
{
    for (; n > 0; n--, o++)
        if (o->drawn) {
            draw_obj_xor(kind, o->px, o->py);
            o->drawn = 0;
        }
}

static void erase_movers(void)
{
    erase_beam();
    erase_ship();
    erase_objs(buls, MAX_BUL, 0);
    erase_objs(parts, MAX_PART, 1);
}

static void dynamics(void)
{
    static unsigned char i, px, py;
    if (full_dirty) {               /* troca de cena/mensagem */
        erase_movers();
        clear_screen();
        draw_static();
        draw_hud();
        full_dirty = 0;
        pend_n = 0;
    } else if (pend_n > 0) {        /* alvo destruido: apaga a
                                       caixa e repoe o terreno */
        erase_movers();
        for (i = 0; i < pend_n; i++) {
            static signed char s;
            rect_fill(pend_x[i], pend_y[i], 19, 18, 0);
            for (s = (pend_x[i] >> 4) - 1;
                 s <= ((pend_x[i] + 19) >> 4) + 1; s++)
                if (s >= 0 && s < 16)
                    draw_terrain_seg(s);
        }
        pend_n = 0;
    }
    dyn_objs(buls, MAX_BUL, 0);
    dyn_objs(parts, MAX_PART, 1);
    if (ship_state == 0 &&
        (ship_invuln == 0 || (frame_no & 4) == 0)) {
        px = ship_x >> 4;
        py = ship_y >> 4;
        if (!ship_drawn || px != ship_px || py != ship_py ||
            ship_angle != ship_drawn_ang ||
            ship_flame != ship_drawn_flame) {
            erase_ship();
            ship_px = px;
            ship_py = py;
            ship_drawn_ang = ship_angle;
            ship_drawn_flame = ship_flame;
            draw_ship_at(px, py, ship_angle, ship_flame, 2);
            ship_drawn = 1;
        }
    } else {
        erase_ship();
    }
    /* feixe trator (linha vertical sob a nave) */
    if (beam_on && ship_state == 0) {
        static unsigned char bx, by0;
        bx = ship_x >> 4;
        by0 = (ship_y >> 4) + 6;
        if (!beam_drawn || bx != beam_x || by0 != beam_y0 ||
            beam_y1 != beam_dy1) {
            erase_beam();
            beam_x = bx;
            beam_y0 = by0;
            beam_dy1 = beam_y1;
            line_c = 2;
            draw_line(beam_x, beam_y0, beam_x, beam_dy1);
            beam_drawn = 1;
        }
    } else {
        erase_beam();
    }
    if (hud_dirty)
        draw_hud();
    else
        draw_fuel_bar();
}

/* ---------------- entidades e transicoes ---------------- */

static void spawn_particles(int x, int y, int n)
{
    static struct obj *q;
    static unsigned char ang;
    for (q = parts; q < parts + MAX_PART && n > 0; q++)
        if (!q->active) {
            ang = rnd() & 31;
            q->active = 1;
            q->drawn = 0;
            q->x = x;
            q->y = y;
            q->vx = (dir_x[ang] * (1 + (ang & 3))) >> 1;
            q->vy = (dir_y[ang] * (1 + ((ang >> 2) & 3))) >> 1;
            q->extra[0] = 18 + (ang & 15);
            n--;
        }
}

static void clear_movers(void)
{
    memset(buls, 0, sizeof(buls));
    memset(parts, 0, sizeof(parts));
    beam_on = 0;
}

static void scene_start(void)
{
    clear_movers();
    ship_state = 0;
    ship_invuln = 45;
    ship_flame = 0;
    full_dirty = 1;
    hud_dirty = 1;
}

static void reset_planets(void)
{
    static unsigned char i;
    for (i = 0; i < NPLANETS; i++)
        planet_cleared[i] = planet_visited[i] = 0;
    planets_cleared = 0;
}

static void enter_map(int from_planet)
{
    game_state = ST_MAP;
    scene_start();
    if (from_planet >= 0) {
        static signed char sx, sy;
        static unsigned char px, py, pr;
        px = planet_x[from_planet];
        py = planet_y[from_planet];
        pr = planet_r[from_planet];
        sx = px >= SUN_X ? 1 : -1;
        sy = py >= SUN_Y ? 1 : -1;
        ship_x = (px + sx * (pr + 13)) * 16;
        ship_y = (py + sy * (pr + 9)) * 16;
        ship_vx = sx * 20;
        ship_vy = sy * 14;
        ship_angle = sx > 0 ? 0 : 16;
    } else {
        ship_x = 26 * 16;
        ship_y = SUN_Y * 16;
        ship_vx = 0;
        ship_vy = -16;
        ship_angle = 0;
    }
}

static void enter_surface(int idx)
{
    planet_idx = idx;
    game_state = ST_SURF;
    setup_planet(idx);
    scene_start();
    ship_x = 128 * 16;
    ship_y = 28 * 16;
    ship_vx = 0;
    ship_vy = 0;
    ship_angle = 24;
    sfx_start(5);
}

static void ship_die(void)
{
    spawn_particles(ship_x, ship_y, 12);
    lives--;
    hud_dirty = 1;
    ship_state = 1;
    ship_timer = 50;
    ship_flame = 0;
    beam_on = 0;
    if (game_state == ST_SURF)
        save_planet();              /* morrer nao ressuscita alvo */
    sfx_start(3);
}

static void clear_planet(void)
{
    planet_cleared[planet_idx] = 1;
    save_planet();
    planets_cleared++;
    add_score(1000);
    sfx_start(6);
    if (planets_cleared >= NPLANETS) {
        system_no++;
        reset_planets();
        enter_map(-1);
    } else {
        enter_map(planet_idx);
    }
}

static void kill_target(int i)
{
    tgt_active[i] = 0;
    kills++;
    spawn_particles(tgt_x[i] * 16, (tgt_y[i] - 6) * 16, 8);
    if (pend_n < 2) {
        pend_x[pend_n] = tgt_x[i] - 9;
        pend_y[pend_n] = tgt_y[i] - 17;
        pend_n++;
    }
    {
        static const unsigned int pts[3] = { 100, 500, 0 };
        static int ty;
        ty = tgt_type[i];
        if (ty == 0) bunkers_left--;
        if (ty == 1) reactors_left--;
        if (ty < 2) targets_left--;
        add_score(pts[ty]);         /* tanque: 0, perde a fonte */
        sfx_start(ty == 1 ? 6 : 2);
    }
    hud_dirty = 1;
}

static void fire_bullet(int foe, int x, int y, int vx, int vy)
{
    static struct obj *b, *free_slot;
    static int mine;
    mine = 0;
    free_slot = 0;
    for (b = buls; b < buls + MAX_BUL; b++)
        if (b->active) {
            if (!b->extra[0]) mine++;
        } else if (!free_slot) {
            free_slot = b;
        }
    if (!free_slot || (!foe && mine >= 4))
        return;
    b = free_slot;
    b->active = 1;
    b->extra[0] = (char)foe;
    b->drawn = 0;
    b->x = x;
    b->y = y;
    b->vx = vx;
    b->vy = vy;
    b->extra[1] = foe ? 70 : 40;
}

/* distancia ao quadrado em pixels, com guarda anti-overflow */
static int hit(int ax, int ay, int bx, int by, int r)
{
    static int dx, dy;
    dx = (ax >> 4) - (bx >> 4);
    dy = (ay >> 4) - (by >> 4);
    if (dx > r || dx < -r || dy > r || dy < -r)
        return 0;
    return dx * dx + dy * dy <= r * r;
}

static int clamp_vel(int v)
{
    if (v > 72) return 72;
    if (v < -72) return -72;
    return v;
}

static int wrap_x(int x)
{
    if (x < 0) x += SCR_W * 16;
    if (x >= SCR_W * 16) x -= SCR_W * 16;
    return x;
}

/* ---------------- passo de simulacao (~1/30 s) ---------------- */

static void step_ship(int input)
{
    static unsigned char px, py, i;
    static signed char fx, fy;
    ship_flame = 0;
    beam_on = 0;
    if (ship_state != 0) {
        if (--ship_timer <= 0 && lives > 0) {
            if (fuel < 3000)
                fuel = 3000;        /* renasce com o minimo */
            if (game_state == ST_MAP)
                enter_map(-1);
            else
                enter_surface(planet_idx);
        }
        return;
    }
    if (input & (MOVE_LEFT | MOVE_RIGHT)) {
        if (++rot_acc >= 2) {
            rot_acc = 0;
            if (input & MOVE_LEFT)
                ship_angle = (ship_angle + 31) & 31;
            if (input & MOVE_RIGHT)
                ship_angle = (ship_angle + 1) & 31;
        }
    } else {
        rot_acc = 1;
    }
    fx = dir_x[ship_angle];
    fy = dir_y[ship_angle];
    if ((input & MOVE_UP) && fuel > 0) {
        ship_vx += (fx * 3) >> 3;
        ship_vy += (fy * 3) >> 3;
        fuel -= 6;
        if (fuel < 0) fuel = 0;
        ship_flame = (frame_no & 2) != 0;
    }
    if (game_state == ST_MAP) {
        /* gravidade do sol: puxa para o centro, mais forte
         * perto dele e nos sistemas avancados */
        static int dx, dy, dist2, grav;
        dx = SUN_X - (ship_x >> 4);
        dy = SUN_Y - (ship_y >> 4);
        dist2 = dx * dx + dy * dy;
        grav = 110 + (system_no - 1) * 40;
        if (grav > 240) grav = 240;
        if (dist2 < 400) dist2 = 400;
        ship_vx += (dx * grav) / dist2;
        ship_vy += (dy * grav) / dist2;
    } else {
        {
            static int g;
            g = 2;
            if (system_no > 2) g++;
            if (system_no > 4) g++;
            ship_vy += g;
        }
    }
    ship_vx = clamp_vel(ship_vx);   /* inercia pura, sem arrasto */
    ship_vy = clamp_vel(ship_vy);
    ship_x = wrap_x(ship_x + ship_vx);
    ship_y += ship_vy;
    if (ship_invuln > 0)
        ship_invuln--;
    if (fire_cool > 0)
        fire_cool--;
    if ((input & MOVE_FIRE) && fire_cool == 0) {
        fire_bullet(0, ship_x + fx * 8, ship_y + fy * 8,
                    ship_vx + fx * 5, ship_vy + fy * 5);
        shots_fired++;
        fire_cool = 7;
        sfx_start(1);
    }
    px = ship_x >> 4;
    py = ship_y >> 4;
    if (game_state == ST_MAP) {
        if (ship_y < TOP_Y * 16) ship_y += (SCR_H - TOP_Y) * 16;
        if (ship_y >= SCR_H * 16) ship_y -= (SCR_H - TOP_Y) * 16;
        if (ship_invuln == 0 &&
            hit(ship_x, ship_y, SUN_X * 16, SUN_Y * 16, SUN_R + 3)) {
            ship_die();             /* caiu no sol */
            return;
        }
        for (i = 0; i < NPLANETS; i++)
            if (!planet_cleared[i] &&
                hit(ship_x, ship_y, planet_x[i] * 16,
                    planet_y[i] * 16, planet_r[i] + 3)) {
                enter_surface(i);   /* pousou/entrou no planeta */
                return;
            }
    } else {
        if (py < 14) {              /* escapou pelo topo */
            save_planet();
            enter_map(planet_idx);
            return;
        }
        /* feixe trator: baixo, sobre um tanque, repoe combustivel */
        if (input & MOVE_DOWN) {
            static signed char best;
            best = -1;
            beam_on = 1;
            beam_y1 = terrain_y(px);
            for (i = 0; i < MAX_TGT; i++)
                if (tgt_active[i] && tgt_type[i] == 2 &&
                    tgt_amt[i] > 0) {
                    static int dx;
                    dx = px - tgt_x[i];
                    if (dx < 0) dx = -dx;
                    if (dx <= 11 && py < tgt_y[i] - 14)
                        best = i;
                }
            if (best >= 0) {
                static unsigned char take;
                take = 28;
                beam_y1 = tgt_y[best] - 10;
                if (take > tgt_amt[best]) take = tgt_amt[best];
                if (take > FUEL_MAX - fuel) take = FUEL_MAX - fuel;
                if (take > 0) {
                    tgt_amt[best] -= take;
                    fuel += take;
                }
                tractor_count++;
            }
        }
        if (ship_invuln == 0 && py + 5 >= terrain_y(px)) {
            ship_die();             /* bateu no terreno */
            return;
        }
    }
}

static void step_bunkers(void)
{
    static unsigned char i, j;
    if (game_state != ST_SURF || ship_state != 0)
        return;
    for (i = 0; i < MAX_TGT; i++) {
        static int dx, dy, best;
        static unsigned char ang;
        if (!tgt_active[i] || tgt_type[i] != 0)
            continue;
        if (--tgt_timer[i] > 0)
            continue;
        tgt_timer[i] = (unsigned char)(105 + (rnd() & 63) -
                                       system_no * 6);
        if (tgt_timer[i] < 55) tgt_timer[i] = 55;
        dx = (ship_x >> 4) - tgt_x[i];
        dy = (ship_y >> 4) - (tgt_y[i] - 8);
        if (dx > 150 || dx < -150 || dy > -12)
            continue;               /* longe ou nave baixa demais */
        best = -32767;
        ang = 24;
        for (j = 0; j < 32; j++) {
            static int dot;
            dot = dx * dir_x[j] + dy * dir_y[j];
            if (dot > best) { best = dot; ang = j; }
        }
        ang = (ang + (rnd() & 3) - 1) & 31;    /* erro de mira */
        fire_bullet(1, tgt_x[i] * 16, (tgt_y[i] - 10) * 16,
                    dir_x[ang] * 3, dir_y[ang] * 3);
        enemy_shots++;
    }
}

static void step_collisions(void)
{
    static struct obj *b;
    static unsigned char i;
    for (b = buls; b < buls + MAX_BUL; b++) {
        static unsigned char px, py;
        if (!b->active)
            continue;
        px = b->x >> 4;
        py = b->y >> 4;
        if (game_state == ST_SURF && py >= terrain_y(px)) {
            b->active = 0;          /* tiro no terreno */
            continue;
        }
        if (!b->extra[0] && game_state == ST_SURF) {
            for (i = 0; i < MAX_TGT; i++) {
                static const unsigned char hw_t[3] = { 8, 6, 8 };
                static const unsigned char hh_t[3] = { 11, 15, 11 };
                static unsigned char hw, hh, ty;
                ty = tgt_type[i];
                hw = hw_t[ty];
                hh = hh_t[ty];
                if (tgt_active[i] && px >= tgt_x[i] - hw &&
                    px <= tgt_x[i] + hw && py >= tgt_y[i] - hh &&
                    py <= tgt_y[i]) {
                    b->active = 0;
                    kill_target(i);
                    break;
                }
            }
            if (!b->active)
                continue;
        }
        if (b->extra[0] && ship_state == 0 && ship_invuln == 0 &&
            hit(b->x, b->y, ship_x, ship_y, 6)) {
            b->active = 0;
            ship_die();
        }
    }
    /* nave contra alvo (superficie) */
    if (game_state == ST_SURF && ship_state == 0 &&
        ship_invuln == 0) {
        static unsigned char px, py;
        px = ship_x >> 4;
        py = ship_y >> 4;
        for (i = 0; i < MAX_TGT; i++)
            if (tgt_active[i] && px >= tgt_x[i] - 8 &&
                px <= tgt_x[i] + 8 && py + 5 >= tgt_y[i] - 13 &&
                py - 5 <= tgt_y[i]) {
                ship_die();
                return;
            }
    }
}

static void move_objs(struct obj *o, int n, int kind)
{
    for (; n > 0; n--, o++)
        if (o->active) {
            o->x = wrap_x(o->x + o->vx);
            o->y += o->vy;
            if (kind == 0) {        /* tiro */
                if (game_state == ST_MAP) {
                    if (o->y < TOP_Y * 16)
                        o->y += (SCR_H - TOP_Y) * 16;
                    if (o->y >= SCR_H * 16)
                        o->y -= (SCR_H - TOP_Y) * 16;
                } else if (o->y < 0) {
                    o->active = 0;
                }
                if (--o->extra[1] <= 0)
                    o->active = 0;
            } else if (--o->extra[0] <= 0) {
                o->active = 0;
            }
        }
}

static void step_game(int input)
{
    step_ship(input);
    step_bunkers();
    move_objs(buls, MAX_BUL, 0);
    move_objs(parts, MAX_PART, 1);
    step_collisions();
    if (game_state == ST_SURF && targets_left <= 0 &&
        ship_state == 0)
        clear_planet();
}

static void update_dbg(void)
{
    static unsigned char i;
    dbg_planet_x = dbg_planet_y = -1;
    for (i = 0; i < NPLANETS; i++)
        if (!planet_cleared[i]) {
            dbg_planet_x = planet_x[i];
            dbg_planet_y = planet_y[i];
            break;
        }
    dbg_bunker_x = dbg_reactor_x = dbg_tank_x = -1;
    dbg_bunker_y = dbg_reactor_y = dbg_tank_y = -1;
    if (game_state == ST_SURF)
        for (i = 0; i < MAX_TGT; i++)
            if (tgt_active[i]) {
                if (tgt_type[i] == 0 && dbg_bunker_x < 0) {
                    dbg_bunker_x = tgt_x[i];
                    dbg_bunker_y = tgt_y[i];
                }
                if (tgt_type[i] == 1 && dbg_reactor_x < 0) {
                    dbg_reactor_x = tgt_x[i];
                    dbg_reactor_y = tgt_y[i];
                }
                if (tgt_type[i] == 2 && dbg_tank_x < 0) {
                    dbg_tank_x = tgt_x[i];
                    dbg_tank_y = tgt_y[i];
                }
            }
}

/* devolve 0 quando acabam as vidas */
static int play_game(void)
{
    static unsigned int last_ticks;
    reset_planets();
    fuel = 8000;
    enter_map(-1);
    dynamics();
    last_ticks = ticks;
    for (;;) {
        static unsigned char input, dt, s;
        static unsigned int now;
        now = ticks;
        dt = (int)((now - last_ticks) / 12U);
        last_ticks = now;
        if (dt < 1) dt = 1;
        if (dt > 6) dt = 6;
        input = read_input();
        for (s = 0; s < dt; s++)
            step_game(input);
        frame_no++;
        dynamics();
        update_dbg();
        sfx_tick(dt, (input & MOVE_UP) && ship_state == 0 &&
                 fuel > 0, beam_on);
        if (lives <= 0 && ship_state != 0 && ship_timer <= 5)
            return 0;
        if (lives <= 0 && ship_state == 0)
            return 0;
        frame_wait();
    }
}

/* ---------------- titulo e fim de jogo ---------------- */

static void draw_title(void)
{
    static unsigned char i;
    clear_screen();
    draw_stars(40, 126);
    draw_text_c(12, "GRAVITAR", 1, 4);
    draw_text_c(40, "MC-1000", 1, 2);
    draw_circle(214, 66, 13);               /* planeta */
    draw_circle(40, 70, 9);                 /* sol */
    draw_ship_at(128, 84, 24, 1, 1);
    draw_text_c(104, "ENTRE NUM PLANETA E LIMPE OS ALVOS", 1, 1);
    draw_text_c(113, "BUNKER 100 REATOR 500 PLANETA 1000", 1, 1);
    draw_text_c(122, "BAIXO FEIXE TRATOR - FUJA PELO TOPO", 1, 1);
    for (i = 0; i < 17; i++)                /* relevo */
        terrain_h[i] = (unsigned char)(156 + ((i * 11) & 15));
    terrain_h[16] = terrain_h[0];
    for (i = 0; i < 16; i++)
        draw_terrain_seg(i);
    draw_text_c(178, "MARCELO COELHO SILVA", 1, 1);
}

/* espera o fogo com prompt piscando (titulo e fim de jogo) */
static void blink_wait(int y, const char *prompt)
{
    static unsigned char input, prev;
    prev = 0xFF;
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
    blink_wait(144, "M TECLADO - FOGO JOYSTICK");
    control_joystick_mode = input_fire_joy && !input_fire_key;
    rng_state ^= (unsigned int)ticks;
    sound_off();
}

static void game_over_screen(void)
{
    static unsigned char i;
    sfx_start(3);
    for (i = 0; i < 40; i++) {
        frame_wait();
        sfx_tick(1, 0, 0);
    }
    sound_off();
    rect_fill(48, 52, 160, 76, 0);
    draw_text_c(62, "FIM DE JOGO", 1, 3);
    draw_text(84, 92, "PONTOS", 1, 1);
    draw_num(112, 92, score, 6, 1);
    draw_text(84, 102, "RECORDE", 1, 1);
    draw_num(116, 102, hi_score, 6, 1);
    if (score >= hi_score && score > 0)
        draw_text_c(112, "NOVO RECORDE!", 1, 1);
    blink_wait(118, "FOGO VOLTA");
}

/* ---------------- modo de jogo e partida ---------------- */

static void gaming_mode_init(void)
{
    static unsigned char i;
    volatile unsigned char *page = (volatile unsigned char *)0x0100;
    memset((void *)page, 0xFF, 256); /* musica/shape desligados */
    page[0x04] = 0x01;              /* MC_PLAY */
    page[0x05] = 0x01;              /* MC_PLAYMX */
    page[0x06] = 0x00;              /* MC_HEAD */
    page[0x09] = 0x0B;              /* MC_RCRDPT = 0x010B */
    page[0x0A] = 0x01;
    for (i = 0; i < 16; i++)
        page[0x0B + i] = 0;         /* MC_RECORD */
    page[0x20] = 0xC9;              /* MC_JOB = RET */
    page[0x23] = 0;                 /* MC_SCOREA */
    page[0x24] = 0;                 /* MC_SCOREB */
    page[0x30] = 0xC9;              /* MC_JOBM = RET */
    page[0x39] = 0;
    page[0x42] = 0;
    page[0x4B] = 0;
    page[0x5E] = 0;
    page[0x63] = 0x00;              /* MC_DSNAM = 0x8000 */
    page[0x64] = 0x80;
    page[0x65] = 0x00;              /* MC_DENAM = 0x8200 */
    page[0x66] = 0x82;
}

int main(void)
{
    rng_state = 0xACE1;
    __asm__("\tdi\n");
    gaming_mode_init();
    z80_outp(0x80, 0x9E);           /* MC6847 RG6, CSS=1 */
    ay_init();
    *(unsigned char *)0x0038 = 0xC3;
    *(unsigned int *)0x0039 = (unsigned int)tick_isr;
    __asm__("\tei\n");
    for (;;) {
        title_screen();
        score = 0;
        lives = 3;
        system_no = 1;
        kills = shots_fired = enemy_shots = 0;
        tractor_count = 0;
        next_extra = 10000;
        mirror_score();
        play_game();
        if (score > hi_score)
            hi_score = score;
        mirror_score();
        game_over_screen();
    }
    return 0;
}

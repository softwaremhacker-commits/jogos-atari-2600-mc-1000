#!/usr/bin/env python3
"""Smoke test do binario do Indy 500 num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192, 2 bits/pixel, 32 bytes/linha).
Variaveis do jogo sao lidas da memoria pelos enderecos do .map.

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF (IOA entrada, IOB saida): o latch de
linha (reg 14) so e aceito com IOA saida e a leitura da matriz
(reg 15) so devolve dados com IOB entrada. Se o jogo nao
reescrever o reg7 a cada varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo (CG6 CSS=0), selecao gira e volta, M comeca a oval
     no modo teclado: contagem 3-2-1, Q acelera, P gira o
     volante, A freia/engata re, IA anda seguindo a pista e
     avanca de ponto, volta forcada (checkpoint 0 na 5a volta)
     vence, dificuldade sobe e fogo volta ao titulo.
     Previews daqui.
  2. fogo do joystick comeca (modo joystick): gira, acelera
     com cima, freia com baixo (bit Q).
  3. gelo oito (P x4 + M): CSS=1, ice_mode, acelera e a
     velocidade lateral persiste ao girar (derrapagem).
  4. circuito (P x2 + M) e gelo oval (O + fogo) conferem selecao.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "indy500"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/indy500-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_sel_idx", "_track_idx", "_ice_mode", "_game_state",
             "_lap_p", "_lap_e", "_cp_p", "_race_time_steps",
             "_countdown_steps", "_winner",
             "_player_x", "_player_y", "_player_angle",
             "_player_x16", "_player_y16",
             "_player_vx", "_player_vy", "_player_speed",
             "_enemy_x", "_enemy_y", "_enemy_wp",
             "_difficulty", "_wins", "_control_joystick_mode",
             "_ticks"):
    if name not in symbols:
        print("SMOKE TEST: FALHOU (sem simbolo", name,
              "no .map; rode ./build.sh)")
        sys.exit(1)


class Sim:
    def __init__(self):
        self.m = z80.Z80Machine()
        self.m.set_memory_block(0x0100, open(BIN, "rb").read())
        self.m.set_memory_block(0x0038, bytes([0xC3, 0x3B, 0x00, 0xED, 0x4D]))
        self.m.pc = 0x0200
        self.m.sp = 0x3FFF
        self.ay_reg = 0
        self.ay_regs = [0] * 16
        self.ay_regs[7] = 0xFF      # direcao errada de proposito
        self.keylatch = 0xFF
        self.video_mode = None
        self.pressed = {line: 0 for line in range(8)}
        self.reg7_writes = 0
        self.latches_seen = set()
        self.direction_violations = 0
        self.m.set_output_callback(self.on_output)
        self.m.set_input_callback(self.on_input)

    def on_output(self, port, value):
        port &= 0xFF
        if port == 0x80:
            self.video_mode = value
        elif port == 0x20:
            self.ay_reg = value & 0x0F
        elif port == 0x60:
            reg = self.ay_reg
            if reg == 7:
                self.reg7_writes += 1
            if reg == 14:
                if self.ay_regs[7] & 0x40:
                    self.keylatch = value
                    self.latches_seen.add(value)
                else:
                    self.direction_violations += 1
            self.ay_regs[reg] = value

    def on_input(self, port):
        port &= 0xFF
        if port == 0x40:
            if self.ay_reg == 15:
                if self.ay_regs[7] & 0x80:
                    self.direction_violations += 1
                    return self.ay_regs[15]
                data = 0xFF
                for line, mask in self.pressed.items():
                    if not (self.keylatch >> line) & 1:
                        data &= ~mask
                return data & 0xFF
            return self.ay_regs[self.ay_reg]
        return 0xFF

    def run(self, sec, sample=None):
        steps = int(sec * 368)
        for i in range(steps):
            self.m.ticks_to_stop = 3579545 // 368
            self.m.run()
            self.m.on_handle_active_int()
            if sample is not None and i % 6 == 0:
                sample(self)

    def press(self, line, mask, sec=0.3):
        self.pressed[line] = mask
        self.run(sec)
        self.pressed[line] = 0
        self.run(0.3)

    def hold(self, line, mask, sec):
        self.pressed[line] = mask
        self.run(sec)
        self.pressed[line] = 0

    def var(self, name):
        addr = symbols[name]
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def pixel(self, x, y):
        b = self.m.memory[0x8000 + y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3

    def count_color(self, color, y0=0, y1=192):
        return sum(1 for y in range(y0, y1) for x in range(128)
                   if self.pixel(x, y) == color)


# paletas CG6: CSS=0 verde/amarelo/azul/vermelho;
# CSS=1 buff/ciano/magenta/laranja
PAL0 = [(0, 200, 0), (240, 220, 0), (0, 60, 220), (220, 30, 30)]


def save_images(sim, ppm_path, png="preview.png", palette=PAL0):
    with open(ppm_path, "wb") as f:
        f.write(b"P6\n128 192\n255\n")
        for y in range(192):
            for x in range(128):
                f.write(bytes(palette[sim.pixel(x, y)]))
    try:
        from PIL import Image
    except ImportError:
        return False
    img = Image.new("RGB", (128, 192))
    img.putdata([palette[sim.pixel(x, y)]
                 for y in range(192) for x in range(128)])
    img = img.resize((512, 768), Image.NEAREST)
    img.save(png)
    return True


checks = []


def check(name, ok, detail=""):
    checks.append(ok)
    print(("OK  " if ok else "FALHA"), name, detail)


def poke_hold(sim, values, sec=0.25):
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
    sim.run(sec, sample=sample)


# ---------- cenario 1: titulo, selecao, oval no teclado
sim = Sim()
sim.run(2.5)
check("video CG6 CSS=0 no titulo (porta 0x80=0x98)",
      sim.video_mode == 0x98, hex(sim.video_mode or 0))
check("reg7 configurado no titulo (IOA saida, IOB entrada)",
      (sim.ay_regs[7] & 0xC0) == 0x40, hex(sim.ay_regs[7]))
check("sem violacao de direcao do AY", sim.direction_violations == 0,
      str(sim.direction_violations))
check("linhas varridas Y0/Y1/Y4/Y5/Y7",
      {0xFE, 0xFD, 0xEF, 0xDF, 0x7F} <= sim.latches_seen,
      str(sorted(hex(x) for x in sim.latches_seen)))
mem = sim.m.memory
check("modo de jogo: variaveis 0x0100 inicializadas",
      mem[0x103] == 0xFF and mem[0x104] == 0x01 and mem[0x106] == 0x00
      and mem[0x11B] == 0xFF and mem[0x120] == 0xC9
      and mem[0x125] == 0xFF and mem[0x130] == 0xC9
      and mem[0x163] == 0x00 and mem[0x164] == 0x80
      and mem[0x165] == 0x00 and mem[0x166] == 0x82)
check("vetor IM1 aponta para a IRQ propria",
      mem[0x38] == 0xC3 and (mem[0x39] | (mem[0x3A] << 8)) != 0x003B,
      hex(mem[0x39] | (mem[0x3A] << 8)))
check("titulo com oval desenhada (pista amarela, carros)",
      sim.count_color(1) > 3000 and sim.count_color(2) > 50
      and sim.count_color(3) > 500,
      "amarelo=%d azul=%d vermelho=%d" % (
          sim.count_color(1), sim.count_color(2), sim.count_color(3)))
save_images(sim, "/tmp/indy500-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(7, 0x02)                  # O: selecao gira p/ gelo oito
check("O gira a selecao (oval -> gelo oito)",
      sim.var("_sel_idx") == 4, str(sim.var("_sel_idx")))
sim.press(0, 0x04)                  # P: volta p/ oval
check("P gira a selecao de volta (gelo oito -> oval)",
      sim.var("_sel_idx") == 0, str(sim.var("_sel_idx")))

sim.press(5, 0x02)                  # M comeca (teclado)
for _ in range(200):                # espera desenhar a pista
    if sim.var("_game_state") == 1:
        break
    sim.run(0.05)
check("M comeca oval no modo teclado, contagem rodando",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1 and sim.var("_track_idx") == 0
      and sim.var("_ice_mode") == 0
      and sim.var("_lap_p") == 0 and sim.var("_lap_e") == 0,
      "estado=%d contagem=%d" % (sim.var("_game_state"),
                                 sim.var("_countdown_steps")))
for _ in range(300):                # espera pista + largada
    if sim.count_color(1, 16) > 3000 and \
            sim.var("_countdown_steps") < -29:
        break
    sim.run(0.05)
check("pista oval desenhada (amarela, carros azul/vermelho)",
      sim.count_color(1, 16) > 3000 and sim.count_color(2, 16) > 20
      and sim.count_color(3, 16) > 500,
      "amarelo=%d azul=%d vermelho=%d" % (
          sim.count_color(1, 16), sim.count_color(2, 16),
          sim.count_color(3, 16)))
x0, y0 = sim.var("_player_x"), sim.var("_player_y")
ex0, ey0 = sim.var("_enemy_x"), sim.var("_enemy_y")
sim.hold(1, 0x04, 1.2)              # Q acelera (modo teclado)
check("Q acelera e o carro anda",
      sim.var("_player_speed") > 15
      and (sim.var("_player_x"), sim.var("_player_y")) != (x0, y0),
      "vel=%d pos=(%d,%d)" % (sim.var("_player_speed"),
                              sim.var("_player_x"),
                              sim.var("_player_y")))
check("relogio da corrida anda", sim.var("_race_time_steps") > 10,
      str(sim.var("_race_time_steps")))
check("IA anda seguindo a pista",
      (sim.var("_enemy_x"), sim.var("_enemy_y")) != (ex0, ey0)
      and sim.var("_enemy_wp") >= 1,
      "IA (%d,%d) -> (%d,%d) ponto=%d" % (
          ex0, ey0, sim.var("_enemy_x"), sim.var("_enemy_y"),
          sim.var("_enemy_wp")))
for _ in range(200):                # espera os carros desenhados
    sim.run(0.01)
    ex, ey = sim.var("_enemy_x"), sim.var("_enemy_y")
    ia_px = sum(1 for yy in range(ey - 6, ey + 7)
                for xx in range(ex - 6, ex + 7)
                if 0 <= xx < 128 and 0 <= yy < 192
                and sim.pixel(xx, yy) == 3)
    if sim.count_color(2, 16) > 50 and ia_px > 40:
        break
snapshot = bytes(sim.m.memory[0x8000:0x8000 + 6144])
ang0 = sim.var("_player_angle")
sim.hold(0, 0x04, 0.4)              # P gira o volante
check("P gira o volante (direcao rotativa)",
      sim.var("_player_angle") != ang0,
      "angulo %d -> %d" % (ang0, sim.var("_player_angle")))
spd0 = sim.var("_player_speed")
sim.hold(1, 0x01, 1.8)              # A freia e engata a re
check("A freia ate parar e engata a re",
      sim.var("_player_speed") < 0,
      "vel %d -> %d" % (spd0, sim.var("_player_speed")))


class Snap:
    def pixel(self, x, y):
        b = snapshot[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# volta forcada: 4 voltas feitas, proximo checkpoint e a linha
# (64,168); posiciona o carro nela e a 5a volta fecha a corrida
# posicao/velocidade seguradas via sample: um poke unico pode
# cair no meio do move_car e ser sobrescrito pelos locais dele
sim.poke("_lap_p", 4)
poke_hold(sim, {"_cp_p": 0,
                "_player_x16": 64 << 4, "_player_y16": 168 << 4,
                "_player_vx": 0, "_player_vy": 0}, 0.4)
sim.run(1)
check("fechar a 5a volta vence e sobe a dificuldade",
      sim.var("_lap_p") >= 5 and sim.var("_winner") == 0
      and sim.var("_game_state") == 2
      and sim.var("_wins") == 1 and sim.var("_difficulty") == 1,
      "voltas=%d vencedor=%d estado=%d nivel=%d" % (
          sim.var("_lap_p"), sim.var("_winner"),
          sim.var("_game_state"), sim.var("_difficulty")))
check("voltas espelhadas no modo de jogo",
      sim.m.memory[0x123] == sim.var("_lap_p") & 0xFF
      and sim.m.memory[0x124] == sim.var("_lap_e") & 0xFF,
      "%d/%d" % (sim.m.memory[0x123], sim.m.memory[0x124]))
sim.press(5, 0x02)                  # M volta ao titulo
sim.run(4)                          # titulo leva um tempo p/ desenhar
check("fogo volta ao titulo", sim.var("_game_state") == 0,
      "estado=%d" % sim.var("_game_state"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: fogo do joystick comeca (oval)
sim2 = Sim()
sim2.run(2.5)
sim2.press(1, 0x20)                 # fogo / tecla 9
for _ in range(300):                # pista + contagem
    if sim2.var("_game_state") == 1 and \
            sim2.var("_countdown_steps") < -29:
        break
    sim2.run(0.05)
check("fogo comeca no modo joystick",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_game_state") == 1
      and sim2.var("_countdown_steps") < -29)
ang0 = sim2.var("_player_angle")
sim2.hold(1, 0x10, 0.4)             # joystick direita: gira
check("joystick direita gira o volante",
      sim2.var("_player_angle") != ang0,
      "angulo %d -> %d" % (ang0, sim2.var("_player_angle")))
poke_hold(sim2, {"_player_angle": ang0}, 0.1)
sim2.hold(1, 0x02, 0.8)             # joystick cima: acelera
check("joystick cima acelera", sim2.var("_player_speed") > 15,
      "vel=%d" % sim2.var("_player_speed"))
spd0 = sim2.var("_player_speed")
sim2.hold(1, 0x04, 0.8)             # joystick baixo (Q): freia
check("joystick baixo (Q) freia no modo joystick",
      sim2.var("_player_speed") < spd0 - 10,
      "vel %d -> %d" % (spd0, sim2.var("_player_speed")))
check("nao travou (halted=False)", not sim2.m.halted)

# ---------- cenario 3: gelo oito no teclado (derrapagem)
sim3 = Sim()
sim3.run(2.5)
for _ in range(4):
    sim3.press(0, 0x04)             # P x4: gelo oito
check("selecao chega ao gelo oito", sim3.var("_sel_idx") == 4,
      str(sim3.var("_sel_idx")))
sim3.press(5, 0x02)                 # M comeca
for _ in range(300):
    if sim3.var("_game_state") == 1 and \
            sim3.var("_countdown_steps") < -29:
        break
    sim3.run(0.05)
check("gelo oito com CSS=1 (porta 0x80=0x9A) e ice_mode",
      sim3.var("_track_idx") == 1 and sim3.var("_ice_mode") == 1
      and sim3.video_mode == 0x9A
      and sim3.count_color(1, 16) > 2500,
      "video=%s gelo=%d" % (hex(sim3.video_mode or 0),
                            sim3.count_color(1, 16)))
# derrapagem: velocidade p/ leste com volante p/ norte; no gelo
# a componente lateral (leste) persiste em vez de morrer
poke_hold(sim3, {"_player_angle": 12, "_player_vx": 40,
                 "_player_vy": 0}, 0.1)
sim3.run(0.3)
check("no gelo o carro derrapa (velocidade lateral persiste)",
      sim3.var("_player_vx") > 20,
      "vx=%d vy=%d" % (sim3.var("_player_vx"),
                       sim3.var("_player_vy")))

# ---------- cenario 4: circuito e gelo oval
sim4 = Sim()
sim4.run(2.5)
sim4.press(0, 0x04)
sim4.press(0, 0x04)                 # circuito
sim4.press(5, 0x02)
for _ in range(200):
    if sim4.var("_game_state") == 1:
        break
    sim4.run(0.05)
check("circuito comeca", sim4.var("_track_idx") == 2
      and sim4.var("_ice_mode") == 0
      and sim4.var("_game_state") == 1,
      "pista=%d" % sim4.var("_track_idx"))

sim5 = Sim()
sim5.run(2.5)
for _ in range(3):
    sim5.press(0, 0x04)             # gelo oval
sim5.press(1, 0x20)                 # fogo comeca
for _ in range(200):
    if sim5.var("_game_state") == 1:
        break
    sim5.run(0.05)
check("gelo oval comeca pelo fogo (CSS=1)",
      sim5.var("_track_idx") == 0 and sim5.var("_ice_mode") == 1
      and sim5.video_mode == 0x9A
      and sim5.var("_control_joystick_mode") == 1,
      "pista=%d gelo=%d" % (sim5.var("_track_idx"),
                            sim5.var("_ice_mode")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

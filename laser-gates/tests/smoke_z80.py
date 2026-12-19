#!/usr/bin/env python3
"""Smoke test do binario do LASER GATES num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m).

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
Teclado QAOP: Q sobe, A desce, O freia, P acelera, M fogo.

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): tunel rola, QAOP move/freia/
     acelera, M atira gastando energia, inimigo abatido, porta
     surge, abre e fecha no ritmo, feixe fechado drena escudos,
     atravessar aberta pontua, estacao surge, pouso reabastece
     os tres medidores e decolagem; previa.
  2. nivel: 5 portas + atravessar a 6a -> nivel 2, tempo reposto.
  3. fogo do joystick comeca (modo joystick): direcoes e fogo.
  4. parede drena escudos ate destruir; tempo de missao zerado
     com 1 vida -> fim de jogo e fogo volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "laser-gates"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/laser-gates-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_ship_x", "_ship_y", "_score", "_lives", "_level",
             "_gates_passed", "_energy", "_shields", "_mission_time",
             "_time_timer", "_progress", "_gate_on", "_gate_x",
             "_gate_gap_y", "_gate_gap_half", "_gate_phase",
             "_next_gate_in", "_station_on", "_station_x",
             "_station_y", "_next_station_in", "_landed", "_kills",
             "_shots_fired", "_enemy_count", "_enemy0_x",
             "_enemy0_y", "_invuln", "_control_joystick_mode",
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

    def hold(self, line, mask, sec, sample=None):
        self.pressed[line] = mask
        self.run(sec, sample=sample)
        self.pressed[line] = 0

    def var(self, name):
        addr = symbols[name]
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def varu(self, name):
        addr = symbols[name]
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def colors(self):
        counts = [0, 0, 0, 0]
        for i in range(0x8000, 0x8000 + 6144):
            b = self.m.memory[i]
            for shift in (6, 4, 2, 0):
                counts[(b >> shift) & 3] += 1
        return counts

    def pixel(self, x, y):
        b = self.m.memory[0x8000 + y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


def save_images(sim, ppm_path, png="preview.png"):
    palette = [(0, 200, 0), (240, 220, 0), (0, 60, 220), (220, 30, 30)]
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


def start_keyboard():
    sim = Sim()
    sim.run(6)                          # desenho do titulo e lento
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(1.0)
    return sim


# ---------- cenario 1: titulo, teclado, porta, estacao
sim = Sim()
sim.run(6)
check("video CG6 (porta 0x80=0x98)", sim.video_mode == 0x98,
      hex(sim.video_mode or 0))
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
check("titulo desenhado (parede amarela, interior azul, feixe vermelho)",
      sim.colors()[1] > 3000 and sim.colors()[2] > 4000
      and sim.colors()[0] > 300 and sim.colors()[3] > 300,
      str(sim.colors()))
save_images(sim, "/tmp/laser-gates-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(1.0)
check("M comeca no teclado: nivel 1, medidores cheios",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_lives") == 3
      and sim.var("_energy") >= 95 and sim.var("_shields") == 99
      and sim.var("_mission_time") >= 95,
      "ene=%d esc=%d tem=%d" % (sim.var("_energy"),
      sim.var("_shields"), sim.var("_mission_time")))
sim.poke("_invuln", 900)                # isola o teste de controles
prog0 = sim.var("_progress")
sim.run(1.0)
check("tunel rola (progress avanca)",
      sim.var("_progress") > prog0 + 5,
      "progress %d -> %d" % (prog0, sim.var("_progress")))
prog0 = sim.var("_progress")
sim.hold(7, 0x02, 0.8)                  # O freia: rolagem para
check("O freia a nave (rolagem para p/ esperar a porta)",
      sim.var("_progress") <= prog0 + 2,
      "progress %d -> %d" % (prog0, sim.var("_progress")))
prog0 = sim.var("_progress")
sim.hold(0, 0x04, 0.8)                  # P acelera
check("P acelera a rolagem",
      sim.var("_progress") >= prog0 + 18,
      "progress %d -> %d" % (prog0, sim.var("_progress")))
y0 = sim.var("_ship_y")
sim.hold(1, 0x04, 0.5)                  # Q sobe (teclado)
check("Q sobe a nave (QAOP)", sim.var("_ship_y") <= y0 - 6,
      "ship_y %d -> %d" % (y0, sim.var("_ship_y")))
y0 = sim.var("_ship_y")
sim.hold(1, 0x01, 0.5)                  # A desce
check("A desce a nave", sim.var("_ship_y") >= y0 + 6,
      "ship_y %d -> %d" % (y0, sim.var("_ship_y")))
# fogo gasta energia
sim.poke("_energy", 50)
shots0 = sim.var("_shots_fired")
sim.hold(5, 0x02, 0.6)                  # M atira
check("M atira e gasta energia",
      sim.var("_shots_fired") > shots0 and sim.var("_energy") < 50,
      "tiros=%d ene=%d" % (sim.var("_shots_fired"),
      sim.var("_energy")))
sim.poke("_energy", 99)
# inimigo surge e e abatido alinhando a nave
for _ in range(60):
    if sim.var("_enemy_count") > 0:
        break
    sim.run(0.25)
check("detrito/criatura surge no tunel", sim.var("_enemy_count") > 0,
      "inimigos=%d pos=(%d,%d)" % (sim.var("_enemy_count"),
      sim.var("_enemy0_x"), sim.var("_enemy0_y")))
kills0, score0 = sim.var("_kills"), sim.varu("_score")
best = [(-1, None)]


def snap(s):
    # quadro com mais vermelho (feixe/inimigo) na area de jogo:
    # evita capturar no meio do apagar incremental
    data = bytes(s.m.memory[0x8000:0x8000 + 6144])
    red = green = 0
    for i, b in enumerate(data[28 * 32:]):
        for shift in (6, 4, 2, 0):
            c = (b >> shift) & 3
            if c == 3:
                red += 1
            elif c == 0 and (i % 32) < 18:
                green += 1      # corpo verde da nave, metade esquerda
    score = red + green * 3 if green > 25 else -1
    if score > best[0][0]:
        best[0] = (score, data)


def align(s):
    if s.var("_enemy0_x") > 45:
        s.poke("_ship_x", s.var("_enemy0_x") - 32)
        s.poke("_ship_y", s.var("_enemy0_y"))
        s.poke("_invuln", 900)
        if s.var("_gate_on"):
            snap(s)


sim.poke("_next_gate_in", 1)            # porta p/ a previa
sim.pressed[5] = 0x02
for _ in range(80):
    sim.run(0.15, sample=align)
    if sim.var("_kills") > kills0:
        break
sim.pressed[5] = 0
check("tiro abate inimigo: kills e pontos",
      sim.var("_kills") > kills0 and sim.varu("_score") > score0,
      "kills=%d pontos=%d" % (sim.var("_kills"), sim.varu("_score")))
sim.run(0.3)
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (sim.m.memory[0x0123],
      sim.varu("_score")))
# porta: ritmo abre/fecha
sim.poke("_invuln", 900)
sim.poke("_next_gate_in", 1)
for _ in range(40):
    if sim.var("_gate_on"):
        break
    sim.run(0.2)
check("porta de laser surge", sim.var("_gate_on") == 1,
      "gate_x=%d abertura=%d" % (sim.var("_gate_x"),
      sim.var("_gate_gap_half")))
sim.poke("_gate_phase", 60)             # fase aberta
sim.run(0.3)
gap_open = sim.var("_gate_gap_half")
sim.poke("_gate_phase", 145)            # fase fechada
sim.run(0.3)
check("porta abre e fecha no ritmo",
      gap_open >= 12 and sim.var("_gate_gap_half") == 0,
      "aberta=%d fechada=%d" % (gap_open, sim.var("_gate_gap_half")))
# feixe fechado drena escudos
sim.poke("_shields", 99)
sim.poke("_gate_phase", 145)
sim.poke("_gate_x", 40)                 # porta chega na nave (x<=64)
sim.poke("_ship_x", 40)
sim.poke("_ship_y", sim.var("_gate_gap_y") + 30)
sim.hold(7, 0x02, 0.8)                  # O: parado no feixe
check("feixe fechado drena os escudos",
      sim.var("_shields") < 95,
      "escudos=%d" % sim.var("_shields"))
# atravessar aberta pontua
gates0, score0 = sim.var("_gates_passed"), sim.varu("_score")


def cross(s):
    if s.var("_gate_on"):
        s.poke("_gate_phase", 60)
        s.poke("_ship_y", s.var("_gate_gap_y"))
        s.poke("_invuln", 900)
        if 40 < s.var("_gate_x") < 115:
            snap(s)


sim.pressed[0] = 0x04                   # P: acelera p/ atravessar
for _ in range(60):
    sim.run(0.15, sample=cross)
    if sim.var("_gates_passed") > gates0:
        break
sim.pressed[0] = 0
check("atravessar a porta aberta pontua",
      sim.var("_gates_passed") == gates0 + 1
      and sim.varu("_score") >= score0 + 250,
      "portas=%d pontos %d -> %d" % (sim.var("_gates_passed"),
      score0, sim.varu("_score")))
# estacao: pouso reabastece os tres medidores
sim.poke("_gate_on", 0)
sim.poke("_next_gate_in", 9999)
sim.poke("_next_station_in", 1)
sim.poke("_station_on", 0)
for _ in range(40):
    if sim.var("_station_on"):
        break
    sim.run(0.2)
check("estacao de reabastecimento surge",
      sim.var("_station_on") == 1,
      "station=(%d,%d)" % (sim.var("_station_x"),
      sim.var("_station_y")))
sim.poke("_energy", 30)
sim.poke("_shields", 30)
sim.poke("_mission_time", 30)


def land(s):
    # espera a estacao rolar ate a faixa da nave (x<=64) e desce nela
    if s.var("_station_on") and not s.var("_landed") \
            and s.var("_station_x") <= 46:
        s.poke("_ship_x", min(60, max(18, s.var("_station_x") + 14)))
        s.poke("_ship_y", s.var("_station_y") - 7)
        s.poke("_invuln", 900)


for _ in range(60):
    sim.run(0.25, sample=land)
    if sim.var("_landed"):
        break
check("pousar na estacao", sim.var("_landed") == 1,
      "landed=%d nave=(%d,%d)" % (sim.var("_landed"),
      sim.var("_ship_x"), sim.var("_ship_y")))
sim.run(5.5)
check("pousado reabastece energia, escudos e tempo",
      sim.var("_energy") > 40 and sim.var("_shields") > 40
      and sim.var("_mission_time") > 40,
      "ene=%d esc=%d tem=%d" % (sim.var("_energy"),
      sim.var("_shields"), sim.var("_mission_time")))
sim.hold(1, 0x04, 0.6)                  # Q decola
check("Q decola da estacao", sim.var("_landed") == 0,
      "landed=%d" % sim.var("_landed"))


class Snap:
    def pixel(self, x, y):
        b = best[0][1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


if best[0][1] is not None:
    save_images(Snap(), PPM)
else:
    save_images(sim, PPM)
print("preview.png atualizado")
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: 6a porta -> nivel 2
sim2 = start_keyboard()
sim2.poke("_invuln", 900)
sim2.poke("_gates_passed", 5)
sim2.poke("_mission_time", 40)
sim2.poke("_next_gate_in", 1)
for _ in range(40):
    if sim2.var("_gate_on"):
        break
    sim2.run(0.2)


def cross2(s):
    if s.var("_gate_on"):
        s.poke("_gate_phase", 60)
        s.poke("_ship_y", s.var("_gate_gap_y"))
        s.poke("_invuln", 900)


sim2.pressed[0] = 0x04
for _ in range(80):
    sim2.run(0.15, sample=cross2)
    if sim2.var("_level") == 2:
        break
sim2.pressed[0] = 0
check("6a porta: nivel 2, contador zera, tempo reposto",
      sim2.var("_level") == 2 and sim2.var("_gates_passed") == 0
      and sim2.var("_mission_time") > 80,
      "nivel=%d portas=%d tem=%d" % (sim2.var("_level"),
      sim2.var("_gates_passed"), sim2.var("_mission_time")))

# ---------- cenario 3: fogo do joystick comeca (modo joystick)
sim3 = Sim()
sim3.run(6)
sim3.press(1, 0x20)                     # fogo / tecla 9
sim3.run(1.0)
check("fogo comeca no modo joystick",
      sim3.var("_control_joystick_mode") == 1
      and sim3.var("_lives") == 3 and sim3.var("_level") == 1)
y0 = sim3.var("_ship_y")
sim3.hold(1, 0x02, 0.5)                 # joystick cima
check("joystick cima move", sim3.var("_ship_y") <= y0 - 6,
      "ship_y %d -> %d" % (y0, sim3.var("_ship_y")))
y0 = sim3.var("_ship_y")
sim3.hold(1, 0x04, 0.5)                 # joystick baixo (ponto do Q)
check("joystick baixo move", sim3.var("_ship_y") >= y0 + 6,
      "ship_y %d -> %d" % (y0, sim3.var("_ship_y")))
shots0 = sim3.var("_shots_fired")
sim3.hold(1, 0x20, 0.6)                 # fogo atira
check("fogo do joystick atira",
      sim3.var("_shots_fired") > shots0,
      "tiros=%d" % sim3.var("_shots_fired"))
check("nao travou (halted=False)", not sim3.m.halted)

# ---------- cenario 4: parede, tempo, fim de jogo
sim4 = start_keyboard()
sim4.run(2.5)                           # invulnerabilidade inicial passa
sim4.poke("_invuln", 0)
sim4.poke("_shields", 3)
sim4.poke("_ship_y", 36)                # dentro da parede de cima
sim4.poke("_ship_x", 40)
lives0 = sim4.var("_lives")
for _ in range(40):
    if sim4.var("_lives") < lives0:
        break
    sim4.poke("_ship_y", 36)
    sim4.run(0.2)
check("raspar na parede drena escudos ate destruir a nave",
      sim4.var("_lives") == lives0 - 1,
      "vidas %d -> %d escudos=%d" % (lives0, sim4.var("_lives"),
      sim4.var("_shields")))
for _ in range(40):                     # espera o respawn (escudos 70)
    sim4.run(0.25)
    if sim4.var("_shields") == 70 and sim4.var("_invuln") > 0:
        break
sim4.poke("_invuln", 900)
sim4.poke("_shields", 99)
sim4.poke("_lives", 1)
sim4.poke("_mission_time", 1)
sim4.poke("_time_timer", 35)
for _ in range(40):
    if sim4.var("_lives") == 0:
        break
    sim4.run(0.5)
check("tempo de missao zerado com 1 vida: fim de jogo",
      sim4.var("_lives") == 0 and sim4.var("_mission_time") == 0,
      "vidas=%d tem=%d" % (sim4.var("_lives"),
      sim4.var("_mission_time")))
for _ in range(40):                     # animacao + tela de fim
    if sim4.pixel(14, 52) == 0:
        break
    sim4.run(0.25)
check("fim de jogo desenhado (caixa verde)",
      sim4.pixel(14, 52) == 0, str(sim4.colors()))
sim4.press(5, 0x02)                     # M volta ao titulo
sim4.run(4.0)
check("fogo volta ao titulo",
      sim4.var("_level") == 1 and sim4.colors()[1] > 3000,
      "nivel=%d cores=%s" % (sim4.var("_level"), sim4.colors()))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

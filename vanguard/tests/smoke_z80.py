#!/usr/bin/env python3
"""Smoke test do binario do VANGUARD num emulador Z80 generico.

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
Teclado QAOP: Q sobe, A desce, O/P lados, M fogo. Segurar o fogo
e apertar uma direcao atira naquela direcao (mira nas 4 direcoes).

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): trecho horizontal rolando,
     QAOP move, M atira p/ frente, M+Q/M+O/M+A miram nas outras
     direcoes, inimigo surge e e abatido alinhando a nave;
     zona de energia surge e da escudo + combustivel; previa.
  2. trechos: poke progress -> vertical, diagonal e Gond;
     nucleo do Gond atingido com hp=1 -> nivel 2, trecho 0.
  3. fogo do joystick comeca (modo joystick): direita/sobe
     movem, fogo+direcao mira, fogo sozinho atira.
  4. parede mata; sem combustivel com 1 vida -> fim de jogo e
     fogo volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "vanguard"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/vanguard-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_ship_x", "_ship_y", "_score", "_lives", "_level",
             "_segment", "_phase", "_progress", "_fuel", "_fuel_timer",
             "_shield", "_kills", "_shots_fired", "_last_shot_dx",
             "_last_shot_dy", "_enemy_count", "_enemy0_x", "_enemy0_y",
             "_zone_on", "_zone_x", "_zone_y", "_zone_timer",
             "_gond_hp", "_gond_x", "_gond_y", "_gond_kills",
             "_control_joystick_mode", "_ticks"):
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


# ---------- cenario 1: titulo, teclado, mover, mirar, abater, zona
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
check("titulo desenhado (tunel amarelo, interior azul, zona verde)",
      sim.colors()[1] > 4000 and sim.colors()[2] > 4000
      and sim.colors()[0] > 400 and sim.colors()[3] > 300,
      str(sim.colors()))
save_images(sim, "/tmp/vanguard-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(1.0)
check("M comeca no teclado: nivel 1, trecho 0, combustivel cheio",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_segment") == 0
      and sim.var("_phase") == 0 and sim.var("_lives") == 3
      and sim.var("_fuel") >= 95,
      "trecho=%d comb=%d vidas=%d" % (sim.var("_segment"),
      sim.var("_fuel"), sim.var("_lives")))
sim.poke("_invuln", 250)                # isola o teste de controles
prog0 = sim.var("_progress")
sim.run(1.0)
check("tunel horizontal rola (progress avanca)",
      sim.var("_progress") > prog0 + 5,
      "progress %d -> %d" % (prog0, sim.var("_progress")))
x0 = sim.var("_ship_x")
sim.hold(0, 0x04, 0.5)                  # P direita
check("P move a nave p/ direita", sim.var("_ship_x") >= x0 + 6,
      "ship_x %d -> %d" % (x0, sim.var("_ship_x")))
y0 = sim.var("_ship_y")
sim.hold(1, 0x04, 0.5)                  # Q sobe (teclado)
check("Q sobe a nave (QAOP)", sim.var("_ship_y") <= y0 - 6,
      "ship_y %d -> %d" % (y0, sim.var("_ship_y")))
y0 = sim.var("_ship_y")
sim.hold(1, 0x01, 0.5)                  # A desce
check("A desce a nave", sim.var("_ship_y") >= y0 + 6,
      "ship_y %d -> %d" % (y0, sim.var("_ship_y")))
x0 = sim.var("_ship_x")
sim.hold(7, 0x02, 0.5)                  # O esquerda
check("O move a nave p/ esquerda", sim.var("_ship_x") <= x0 - 6,
      "ship_x %d -> %d" % (x0, sim.var("_ship_x")))
# mira nas 4 direcoes: segurar M e apertar a direcao
shots0 = sim.var("_shots_fired")
sim.pressed[5] = 0x02                   # M segurado
sim.run(0.4)
check("M sozinho atira p/ onde a nave aponta (esquerda)",
      sim.var("_shots_fired") > shots0
      and sim.var("_last_shot_dx") == -1
      and sim.var("_last_shot_dy") == 0,
      "tiros=%d dir=(%d,%d)" % (sim.var("_shots_fired"),
      sim.var("_last_shot_dx"), sim.var("_last_shot_dy")))
sim.pressed[1] = 0x04                   # M+Q mira p/ cima
sim.run(0.5)
check("M+Q atira p/ cima",
      sim.var("_last_shot_dx") == 0 and sim.var("_last_shot_dy") == -1,
      "dir=(%d,%d)" % (sim.var("_last_shot_dx"),
      sim.var("_last_shot_dy")))
sim.pressed[1] = 0x01                   # M+A mira p/ baixo
sim.run(0.5)
check("M+A atira p/ baixo",
      sim.var("_last_shot_dx") == 0 and sim.var("_last_shot_dy") == 1,
      "dir=(%d,%d)" % (sim.var("_last_shot_dx"),
      sim.var("_last_shot_dy")))
sim.pressed[1] = 0
sim.pressed[0] = 0x04                   # M+P mira p/ direita
sim.run(0.5)
check("M+P atira p/ direita",
      sim.pressed[5] and sim.var("_last_shot_dx") == 1
      and sim.var("_last_shot_dy") == 0,
      "dir=(%d,%d)" % (sim.var("_last_shot_dx"),
      sim.var("_last_shot_dy")))
sim.pressed[0] = 0
sim.pressed[5] = 0
sim.run(0.3)
# inimigo surge e e abatido alinhando a nave (fogo p/ direita)
for _ in range(60):
    if sim.var("_enemy_count") > 0:
        break
    sim.run(0.25)
check("inimigo surge no tunel", sim.var("_enemy_count") > 0,
      "inimigos=%d pos=(%d,%d)" % (sim.var("_enemy_count"),
      sim.var("_enemy0_x"), sim.var("_enemy0_y")))
kills0, score0 = sim.var("_kills"), sim.varu("_score")


def align(s):
    if s.var("_enemy0_x") > 40:
        s.poke("_ship_x", s.var("_enemy0_x") - 30)
        s.poke("_ship_y", s.var("_enemy0_y"))


# aponta p/ direita antes de atirar alinhado
sim.hold(0, 0x04, 0.2)
best = (0, None)
sim.pressed[5] = 0x02
for _ in range(80):
    sim.run(0.15, sample=align)
    if (best[1] is None and sim.var("_enemy_count") > 0
            and 60 < sim.var("_enemy0_x") < 112
            and sim.var("_ship_x") < sim.var("_enemy0_x") - 18):
        best = (1, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    if sim.var("_kills") > kills0 and best[1] is not None:
        break
sim.pressed[5] = 0
check("tiro abate inimigo: kills e pontos",
      sim.var("_kills") > kills0 and sim.varu("_score") > score0,
      "kills=%d pontos=%d" % (sim.var("_kills"), sim.varu("_score")))
sim.run(0.3)                            # HUD espelha no quadro seguinte
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (sim.m.memory[0x0123],
      sim.varu("_score")))
# zona de energia: forca surgimento e entra nela
sim.poke("_invuln", 250)
sim.poke("_zone_timer", 1)
for _ in range(40):
    if sim.var("_zone_on"):
        break
    sim.run(0.2)
check("zona de energia surge", sim.var("_zone_on") == 1,
      "zone_x=%d" % sim.var("_zone_x"))
fuel0 = sim.var("_fuel")


def enter_zone(s):
    if s.var("_zone_on"):
        s.poke("_ship_x", min(115, max(12, s.var("_zone_x") + 5)))
        # y no eixo do tunel naquela coluna: mantem o y atual se
        # estiver no interior; senao centraliza em 106
        if abs(s.var("_ship_y") - 106) > 30:
            s.poke("_ship_y", 106)


sim.run(1.2, sample=enter_zone)
check("entrar na zona da escudo e combustivel",
      sim.var("_shield") > 100 and sim.var("_fuel") >= fuel0,
      "escudo=%d comb %d -> %d" % (sim.var("_shield"), fuel0,
      sim.var("_fuel")))
class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


if best[1] is not None:
    save_images(Snap(), PPM)
else:
    save_images(sim, PPM)
print("preview.png atualizado")
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))



# ---------- cenario 2: trechos vertical/diagonal e o Gond
sim2 = start_keyboard()
sim2.poke("_progress", 479)
sim2.run(2.0)
check("fim do trecho horizontal -> vertical (trecho 1)",
      sim2.var("_segment") == 1 and sim2.var("_phase") == 0,
      "trecho=%d nave=(%d,%d)" % (sim2.var("_segment"),
      sim2.var("_ship_x"), sim2.var("_ship_y")))
sim2.poke("_progress", 479)
sim2.run(2.0)
check("trecho vertical -> diagonal (trecho 2)",
      sim2.var("_segment") == 2,
      "trecho=%d" % sim2.var("_segment"))
for _ in range(4):                      # trechos 3,4,5 -> Gond
    sim2.poke("_progress", 479)
    sim2.run(2.0)
check("fim do percurso -> arena do Gond (fase 1)",
      sim2.var("_phase") == 1 and sim2.var("_segment") == 6
      and sim2.var("_gond_hp") > 0,
      "fase=%d gond_hp=%d gond=(%d,%d)" % (sim2.var("_phase"),
      sim2.var("_gond_hp"), sim2.var("_gond_x"), sim2.var("_gond_y")))
sim2.poke("_gond_hp", 1)
score0 = sim2.varu("_score")


def align_gond(s):
    s.poke("_ship_x", max(12, s.var("_gond_x") - 42))
    s.poke("_ship_y", s.var("_gond_y"))


sim2.hold(0, 0x04, 0.2)                 # aponta p/ direita
sim2.pressed[5] = 0x02
for _ in range(60):
    sim2.run(0.2, sample=align_gond)
    if sim2.var("_gond_kills") > 0:
        break
sim2.pressed[5] = 0
check("tiro no nucleo derruba o Gond e pontua",
      sim2.var("_gond_kills") == 1
      and sim2.varu("_score") >= score0 + 2000,
      "gonds=%d pontos %d -> %d" % (sim2.var("_gond_kills"), score0,
      sim2.varu("_score")))
sim2.run(4.0)
check("apos o Gond: nivel 2, trecho 0, combustivel reabastecido",
      sim2.var("_level") == 2 and sim2.var("_segment") == 0
      and sim2.var("_phase") == 0 and sim2.var("_fuel") > 30,
      "nivel=%d trecho=%d comb=%d" % (sim2.var("_level"),
      sim2.var("_segment"), sim2.var("_fuel")))

# ---------- cenario 3: fogo do joystick comeca (modo joystick)
sim3 = Sim()
sim3.run(6)
sim3.press(1, 0x20)                     # fogo / tecla 9
sim3.run(1.0)
check("fogo comeca no modo joystick",
      sim3.var("_control_joystick_mode") == 1
      and sim3.var("_lives") == 3 and sim3.var("_segment") == 0)
x0 = sim3.var("_ship_x")
sim3.hold(1, 0x10, 0.5)                 # joystick direita
check("joystick direita move", sim3.var("_ship_x") >= x0 + 6,
      "ship_x %d -> %d" % (x0, sim3.var("_ship_x")))
y0 = sim3.var("_ship_y")
sim3.hold(1, 0x02, 0.5)                 # joystick cima
check("joystick cima move", sim3.var("_ship_y") <= y0 - 6,
      "ship_y %d -> %d" % (y0, sim3.var("_ship_y")))
shots0 = sim3.var("_shots_fired")
sim3.hold(1, 0x20 | 0x04, 0.6)          # fogo + baixo: mira p/ baixo
check("fogo+baixo do joystick atira p/ baixo",
      sim3.var("_shots_fired") > shots0
      and sim3.var("_last_shot_dy") == 1
      and sim3.var("_last_shot_dx") == 0,
      "tiros=%d dir=(%d,%d)" % (sim3.var("_shots_fired"),
      sim3.var("_last_shot_dx"), sim3.var("_last_shot_dy")))
check("nao travou (halted=False)", not sim3.m.halted)

# ---------- cenario 4: parede mata, combustivel, fim de jogo
sim4 = start_keyboard()
sim4.run(2.5)                           # invulnerabilidade inicial passa
lives0 = sim4.var("_lives")
sim4.poke("_ship_y", 26)                # dentro da parede de cima
sim4.poke("_ship_x", 64)
sim4.run(1.5)
check("bater na parede do tunel tira uma vida",
      sim4.var("_lives") == lives0 - 1,
      "vidas %d -> %d" % (lives0, sim4.var("_lives")))
sim4.run(2.0)
sim4.poke("_lives", 1)
sim4.poke("_fuel", 1)
sim4.poke("_fuel_timer", 49)
for _ in range(40):
    if sim4.var("_lives") == 0:
        break
    sim4.run(0.5)
check("sem combustivel com 1 vida: fim de jogo",
      sim4.var("_lives") == 0 and sim4.var("_fuel") == 0,
      "vidas=%d comb=%d" % (sim4.var("_lives"), sim4.var("_fuel")))
for _ in range(40):                     # animacao + tela de fim
    if sim4.pixel(14, 52) == 0:
        break
    sim4.run(0.25)
check("fim de jogo desenhado (caixa verde)",
      sim4.pixel(14, 52) == 0, str(sim4.colors()))
sim4.press(5, 0x02)                     # M volta ao titulo
sim4.run(4.0)
check("fogo volta ao titulo (trecho 0 de apresentacao)",
      sim4.var("_segment") == 0 and sim4.colors()[1] > 4000,
      "trecho=%d cores=%s" % (sim4.var("_segment"), sim4.colors()))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

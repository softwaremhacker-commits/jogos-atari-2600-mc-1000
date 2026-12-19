#!/usr/bin/env python3
"""Smoke test do binario do SUBTERRANEA num emulador Z80 generico.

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

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): nivel 1, oxigenio cheio,
     O/P/Q/A navegam, M atira torpedo, mergulho rola a camera,
     oxigenio gasta no fundo e recarrega na superficie; previa.
  2. tesouro coletado, barreira destruida a torpedos, criatura
     abatida alinhando o submarino e atirando.
  3. chave coletada abre o portao; camara do tesouro avanca ao
     nivel 2 com oxigenio renovado.
  4. fogo do joystick comeca (modo joystick): direita/baixo
     navegam, fogo atira.
  5. morte por falta de oxigenio: com 1 vida, fim de jogo e
     fogo volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "subterranea"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/subterranea-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_sub_x", "_sub_y", "_cam_y", "_facing", "_score",
             "_lives", "_level", "_oxygen", "_oxygen_max",
             "_has_key", "_gate_open", "_gate_y", "_kills",
             "_treasures", "_barriers_destroyed", "_shots_fired",
             "_levels_done", "_creatures_alive", "_creature0_x",
             "_creature0_y", "_treasure_x", "_treasure_y",
             "_key_x", "_key_y", "_barrier_x", "_barrier_y",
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
    sim.run(4)                          # desenho do titulo e lento
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


# ---------- cenario 1: titulo, teclado, navegar, mergulhar
sim = Sim()
sim.run(4)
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
check("titulo desenhado (agua azul, rocha verde, amarelo, vermelho)",
      sim.colors()[2] > 6000 and sim.colors()[0] > 1500
      and sim.colors()[1] > 800 and sim.colors()[3] > 100,
      str(sim.colors()))
save_images(sim, "/tmp/subterranea-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: nivel 1, 3 vidas, ar cheio",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_lives") == 3
      and sim.var("_oxygen") == sim.var("_oxygen_max")
      and sim.var("_has_key") == 0 and sim.var("_gate_open") == 0
      and sim.var("_creatures_alive") >= 8,
      "nivel=%d vidas=%d o2=%d/%d criaturas=%d" % (
          sim.var("_level"), sim.var("_lives"), sim.var("_oxygen"),
          sim.var("_oxygen_max"), sim.var("_creatures_alive")))
x0 = sim.var("_sub_x")
sim.hold(0, 0x04, 0.9)                  # P direita
check("P navega para a direita", sim.var("_sub_x") >= x0 + 10,
      "sub_x %d -> %d" % (x0, sim.var("_sub_x")))
x0 = sim.var("_sub_x")
sim.hold(7, 0x02, 0.5)                  # O esquerda
check("O navega para a esquerda", sim.var("_sub_x") <= x0 - 10,
      "sub_x %d -> %d" % (x0, sim.var("_sub_x")))
y0, cam0 = sim.var("_sub_y"), sim.var("_cam_y")
sim.hold(1, 0x01, 2.6)                  # A desce (mergulho)
check("A mergulha e a camera rola atras",
      sim.var("_sub_y") >= y0 + 60 and sim.var("_cam_y") > cam0 + 20,
      "sub_y %d -> %d cam_y %d -> %d" % (
          y0, sim.var("_sub_y"), cam0, sim.var("_cam_y")))
o2 = sim.var("_oxygen")
sim.run(1.0)
check("oxigenio gasta no mergulho", sim.var("_oxygen") < o2,
      "o2 %d -> %d" % (o2, sim.var("_oxygen")))
y0 = sim.var("_sub_y")
sim.hold(1, 0x04, 1.0)                  # Q sobe (modo teclado)
check("Q sobe no modo teclado", sim.var("_sub_y") <= y0 - 25,
      "sub_y %d -> %d" % (y0, sim.var("_sub_y")))
shots0 = sim.var("_shots_fired")
sim.hold(5, 0x02, 0.8)                  # M atira torpedo
check("M dispara torpedos", sim.var("_shots_fired") >= shots0 + 2,
      "tiros %d -> %d" % (shots0, sim.var("_shots_fired")))
sim.poke("_oxygen", 300)
sim.poke("_sub_y", 40)                  # superficie
sim.run(1.0)
check("oxigenio recarrega na superficie", sim.var("_oxygen") > 520,
      "o2=%d" % sim.var("_oxygen"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
# previa: submarino junto ao primeiro tesouro, na caverna
sim.run(4.0)                            # banner do nivel expira
sim.poke("_oxygen", 1400)
sim.poke("_sub_x", max(16, sim.var("_treasure_x") - 24))
sim.poke("_sub_y", sim.var("_treasure_y") - 26)
sim.poke("_facing", 1)
sim.run(1.2)
save_images(sim, PPM)
print("preview.png atualizado")
check("previa da caverna (agua, rocha, amarelo)",
      sim.colors()[2] > 5000 and sim.colors()[0] > 2000
      and sim.colors()[1] > 200, str(sim.colors()))

# ---------- cenario 2: tesouro, barreira e criatura
sim2 = start_keyboard()
score0 = sim2.varu("_score")
sim2.poke("_sub_x", sim2.var("_treasure_x"))
sim2.poke("_sub_y", sim2.var("_treasure_y"))
sim2.run(0.5)
check("tesouro coletado pontua",
      sim2.var("_treasures") == 1 and sim2.varu("_score") > score0,
      "tesouros=%d pontos=%d" % (sim2.var("_treasures"),
                                 sim2.varu("_score")))
sim2.run(0.6)
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim2.m.memory[0x0123] == min(255, sim2.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (sim2.m.memory[0x0123],
                                  sim2.varu("_score")))
sim2.poke("_sub_x", max(14, sim2.var("_barrier_x") - 26))
sim2.poke("_sub_y", sim2.var("_barrier_y"))
sim2.poke("_facing", 1)
sim2.poke("_oxygen", 1400)
sim2.hold(5, 0x02, 3.0)                 # torpedos na barreira
check("barreira de rocha destruida a torpedos",
      sim2.var("_barriers_destroyed") >= 1,
      "barreiras=%d tiros=%d" % (sim2.var("_barriers_destroyed"),
                                 sim2.var("_shots_fired")))


def align_creature(s):
    if s.var("_creature0_x") >= 0:
        s.poke("_sub_x", max(14, s.var("_creature0_x") - 24))
        s.poke("_sub_y", s.var("_creature0_y"))
        s.poke("_facing", 1)
        s.poke("_oxygen", 1400)


kills0 = sim2.var("_kills")
sim2.hold(5, 0x02, 5.0, sample=align_creature)
check("torpedo abate criatura", sim2.var("_kills") > kills0,
      "kills %d -> %d" % (kills0, sim2.var("_kills")))

# ---------- cenario 3: chave, portao e nivel seguinte
sim3 = start_keyboard()
sim3.poke("_sub_x", sim3.var("_key_x"))
sim3.poke("_sub_y", sim3.var("_key_y"))
sim3.run(0.5)
check("chave coletada", sim3.var("_has_key") == 1,
      "chave=%d" % sim3.var("_has_key"))
sim3.poke("_sub_y", sim3.var("_gate_y") - 16)
sim3.run(1.5)
check("chave abre o portao do fundo",
      sim3.var("_gate_open") == 1 and sim3.var("_has_key") == 0,
      "portao=%d chave=%d" % (sim3.var("_gate_open"),
                              sim3.var("_has_key")))
sim3.poke("_sub_y", 730)                # camara do tesouro
sim3.run(4.5)
check("camara do tesouro avanca ao nivel 2 com ar renovado",
      sim3.var("_level") == 2 and sim3.var("_levels_done") == 1
      and sim3.var("_oxygen") > 1000 and sim3.var("_gate_open") == 0,
      "nivel=%d feitos=%d o2=%d" % (sim3.var("_level"),
      sim3.var("_levels_done"), sim3.var("_oxygen")))

# ---------- cenario 4: fogo do joystick comeca (modo joystick)
sim4 = Sim()
sim4.run(4)
sim4.press(1, 0x20)                     # fogo / tecla 9
sim4.run(0.5)
check("fogo comeca no modo joystick",
      sim4.var("_control_joystick_mode") == 1
      and sim4.var("_lives") == 3 and sim4.var("_level") == 1)
x0 = sim4.var("_sub_x")
sim4.hold(1, 0x10, 0.9)                 # joystick direita
check("joystick direita navega", sim4.var("_sub_x") >= x0 + 10,
      "sub_x %d -> %d" % (x0, sim4.var("_sub_x")))
y0 = sim4.var("_sub_y")
sim4.hold(1, 0x04, 1.0)                 # joystick baixo (Q eletrico)
check("joystick baixo mergulha", sim4.var("_sub_y") >= y0 + 25,
      "sub_y %d -> %d" % (y0, sim4.var("_sub_y")))
shots0 = sim4.var("_shots_fired")
sim4.hold(1, 0x20, 0.8)                 # fogo atira
check("fogo do joystick atira torpedo",
      sim4.var("_shots_fired") > shots0,
      "tiros %d -> %d" % (shots0, sim4.var("_shots_fired")))
check("nao travou (halted=False)", not sim4.m.halted)

# ---------- cenario 5: morte sem oxigenio, fim de jogo, titulo
sim5 = start_keyboard()
sim5.poke("_lives", 1)
sim5.poke("_sub_y", 400)
sim5.poke("_oxygen", 3)
for _ in range(40):
    if sim5.var("_lives") == 0:
        break
    sim5.run(0.5)
check("sem oxigenio perde a vida", sim5.var("_lives") == 0,
      "vidas=%d o2=%d" % (sim5.var("_lives"), sim5.var("_oxygen")))
for _ in range(40):                     # animacao + tela de fim
    if sim5.pixel(14, 56) == 0:
        break
    sim5.run(0.25)
check("fim de jogo desenhado (caixa verde sobre a caverna)",
      sim5.pixel(14, 56) == 0 and sim5.pixel(64, 60) == 2,
      str(sim5.colors()))
sim5.press(5, 0x02)                     # M volta ao titulo
sim5.run(3.5)
check("fogo volta ao titulo (nivel de apresentacao)",
      sim5.var("_level") == 1 and sim5.colors()[2] > 6000,
      "nivel=%d" % sim5.var("_level"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

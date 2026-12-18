#!/usr/bin/env python3
"""Smoke test do binario do DONKEY KONG MC-1000 (conjunto
MC 1000 Software) num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): correr, pular, barris rolam,
     subir escada.
  2. martelo: poke junto ao martelo -> pega (tempo > 0).
  3. tela das vigas: subir a escada do topo -> tela dos rebites,
     bonus somado.
  4. tela dos rebites: tirar rebite pontua; ultimo rebite
     derruba o gorila -> nivel 2, volta as vigas.
  5. fogo do joystick comeca (modo joystick): direita, cima
     pula, baixo desce escada.
  6. bonus zerado mata.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "donkey-kong-atari"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/donkey-kong-atari-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_hero_girder", "_hero_state",
             "_stage_screen", "_level", "_lives", "_score",
             "_bonus", "_rivets_left", "_hammer_time",
             "_jumps_count", "_barrels_active",
             "_barrels_smashed", "_screens_cleared",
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

    def hold(self, line, mask, sec):
        self.pressed[line] = mask
        self.run(sec)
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


def poke_hold(sim, values, sec=0.25):
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
    sim.run(sec, sample=sample)


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


# ---------- cenario 1: titulo, M comeca, correr/pular/barris/escada
sim = Sim()
sim.run(2)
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
check("tela de titulo desenhada (vigas vermelhas + fundo azul)",
      sim.colors()[3] > 1500 and sim.colors()[2] > 8000,
      str(sim.colors()))
save_images(sim, "/tmp/donkey-kong-atari-title.ppm",
            "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: nivel 1, 3 vidas, bonus 3000",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_lives") == 3
      and sim.var("_stage_screen") == 0
      and 2800 <= sim.var("_bonus") <= 3000,
      "nivel=%d vidas=%d bonus=%d" % (sim.var("_level"),
      sim.var("_lives"), sim.var("_bonus")))
check("vigas CG6 desenhadas (azul + vermelho + amarelo + verde)",
      sim.colors()[2] > 8000 and sim.colors()[3] > 1500
      and sim.colors()[1] > 500 and sim.colors()[0] > 100,
      str(sim.colors()))
x0, y0 = sim.var("_hero_x"), sim.var("_hero_y")
sim.hold(0, 0x04, 0.8)                  # P direita
check("P corre para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
sim.hold(7, 0x02, 0.4)                  # O volta (longe da escada)
sim.run(0.3)
y_ground = sim.var("_hero_y")
jumps0 = sim.var("_jumps_count")
min_y = [y_ground]
sim.pressed[1] = 0x04                   # Q pula (modo teclado)
sim.run(0.5, sample=lambda s: min_y.__setitem__(
    0, min(min_y[0], s.var("_hero_y"))))
sim.pressed[1] = 0
sim.run(0.8)
check("Q pula sem cancelar (sobe e volta ao chao)",
      sim.var("_jumps_count") > jumps0 and min_y[0] <= y_ground - 8
      and sim.var("_hero_y") == y_ground,
      "hero_y %d -> min %d -> %d" % (y_ground, min_y[0],
      sim.var("_hero_y")))
sim.run(2.0)
check("gorila joga barris que rolam pelas vigas",
      sim.var("_barrels_active") >= 1,
      "barris=%d" % sim.var("_barrels_active"))

# previa de jogo: melhor quadro (mais vermelho = barris/vigas)
best = (0, None)
for _ in range(30):
    sim.run(0.05)
    red = sim.colors()[3]
    if red > best[0]:
        best = (red, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

poke_hold(sim, {"_hero_x": 100, "_hero_girder": 0,
                "_hero_state": 0}, 0.2)
sim.hold(1, 0x04, 1.6)                  # Q sobe a escada
sim.run(0.3)
check("Q sobe a escada para a viga de cima",
      sim.var("_hero_girder") >= 1,
      "viga=%d hero_y=%d" % (sim.var("_hero_girder"),
      sim.var("_hero_y")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: martelo
sim2 = start_keyboard()
poke_hold(sim2, {"_hero_x": 56, "_hero_girder": 2,
                 "_hero_state": 0}, 0.4)
check("pega o martelo (tempo de martelo ativo)",
      sim2.var("_hammer_time") > 0,
      "martelo=%d" % sim2.var("_hammer_time"))

# ---------- cenario 3: subir ate a dama limpa a tela das vigas
sim3 = start_keyboard()
poke_hold(sim3, {"_hero_x": 80, "_hero_girder": 5,
                 "_hero_state": 0}, 0.2)
sim3.hold(1, 0x04, 2.0)                 # Q sobe a escada do topo
sim3.run(2.5)
check("chegar a dama limpa a tela e soma o bonus",
      sim3.var("_stage_screen") == 1
      and sim3.var("_screens_cleared") == 1
      and sim3.varu("_score") >= 2000,
      "tela=%d limpas=%d pontos=%d" % (sim3.var("_stage_screen"),
      sim3.var("_screens_cleared"), sim3.varu("_score")))
check("tela dos rebites com 8 rebites",
      sim3.var("_rivets_left") == 8,
      "rebites=%d" % sim3.var("_rivets_left"))

# ---------- cenario 4: rebites/esteiras, gorila cai, nivel sobe
sim4 = start_keyboard()
poke_hold(sim4, {"_stage_screen": 1}, 0.3)
sim4.run(0.3)
poke_hold(sim4, {"_hero_x": 26, "_hero_girder": 0,
                 "_hero_state": 0}, 0.4)
check("tirar rebite pontua 100 e restam 7",
      sim4.var("_rivets_left") == 7 and sim4.varu("_score") == 100,
      "rebites=%d pontos=%d" % (sim4.var("_rivets_left"),
      sim4.varu("_score")))
poke_hold(sim4, {"_hero_x": 70, "_hero_girder": 0,
                 "_hero_state": 0}, 0.2)
sim4.poke("_rivets_left", 1)
sim4.hold(0, 0x04, 0.8)                 # P ate o rebite da direita
sim4.run(2.5)
check("ultimo rebite derruba o gorila: nivel 2, volta as vigas",
      sim4.var("_level") == 2 and sim4.var("_stage_screen") == 0
      and sim4.var("_screens_cleared") >= 1,
      "nivel=%d tela=%d limpas=%d" % (sim4.var("_level"),
      sim4.var("_stage_screen"), sim4.var("_screens_cleared")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(2)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_lives") == 3 and sim5.var("_level") == 1)
x0 = sim5.var("_hero_x")
sim5.hold(1, 0x10, 0.8)                 # joystick direita
check("joystick direita corre", sim5.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim5.var("_hero_x")))
sim5.hold(1, 0x08, 0.4)                 # joystick esquerda
sim5.run(0.3)
jumps0 = sim5.var("_jumps_count")
sim5.press(1, 0x02, 0.2)                # joystick cima pula
sim5.run(0.8)
check("joystick cima pula", sim5.var("_jumps_count") > jumps0,
      "pulos=%d" % sim5.var("_jumps_count"))
poke_hold(sim5, {"_hero_x": 100, "_hero_girder": 1,
                 "_hero_state": 0}, 0.2)
sim5.hold(1, 0x04, 1.6)                 # joystick baixo (bit Q)
sim5.run(0.3)
check("joystick baixo desce a escada no modo joystick",
      sim5.var("_hero_girder") == 0,
      "viga=%d hero_y=%d" % (sim5.var("_hero_girder"),
      sim5.var("_hero_y")))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: bonus zerado mata
sim6 = start_keyboard()
poke_hold(sim6, {"_bonus": 100}, 4.0)
check("bonus zerado perde vida e renasce",
      sim6.var("_lives") < 3,
      "vidas=%d" % sim6.var("_lives"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

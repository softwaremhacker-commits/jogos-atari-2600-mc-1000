#!/usr/bin/env python3
"""Smoke test do binario do DIG DUG num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m); a maioria e byte.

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
  1. titulo -> M comeca (teclado): escava para baixo e para o
     lado, tuneis abrem nas camadas coloridas.
  2. bomba de ar: arpao gruda, infla, soltar desinfla, segurar
     de novo estoura e pontua por profundidade.
  3. pedra: cavar embaixo derruba; 2a pedra faz surgir o legume
     no centro, que pontua ao coletar.
  4. fantasma: relogio vencido vira fantasma atravessando a terra.
  5. Fygar: alinhado na horizontal cospe fogo que mata.
  6. ultimo monstro foge para a superficie e a fase avanca.
  7. fogo do joystick comeca (modo joystick): lados e baixo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "dig-dug"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/dig-dug-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_score", "_lives", "_level_no",
             "_monsters_alive", "_dug_count", "_kills", "_deaths",
             "_rocks_dropped", "_veg_on", "_pump_state",
             "_flame_on", "_mon_inflate",
             "_mon_x", "_mon_y", "_mon_state", "_mon_type",
             "_mon_ghost_timer", "_rock_state",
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

    def var(self, name):            # int de 16 bits
        addr = symbols[name]
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def varu(self, name):
        addr = symbols[name]
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def varb(self, name, idx=0):    # byte (arrays inclusive)
        return self.m.memory[symbols[name] + idx]

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def pokeb(self, name, value, idx=0):
        self.m.memory[symbols[name] + idx] = value & 0xFF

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
            if name.endswith("[]"):
                base, idx = name[:-3].rsplit("[", 1)
                s.pokeb(base, value, int(idx))
            else:
                s.pokeb(name, value)
    sim.run(sec, sample=sample)


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


# ---------- cenario 1: titulo, M comeca, escavar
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
check("titulo sobre as camadas coloridas (4 cores presentes)",
      all(c > 800 for c in sim.colors()), str(sim.colors()))
save_images(sim, "/tmp/dig-dug-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: fase 1, 3 vidas, 4 monstros",
      sim.var("_control_joystick_mode") == 0
      and sim.varb("_lives") == 3 and sim.varb("_level_no") == 1
      and sim.varb("_monsters_alive") == 4
      and sim.varu("_score") == 0,
      "vidas=%d fase=%d monstros=%d" % (sim.varb("_lives"),
      sim.varb("_level_no"), sim.varb("_monsters_alive")))
check("camadas de terra CG6 (amarelo+verde+vermelho+azul)",
      sim.colors()[1] > 2000 and sim.colors()[0] > 2000
      and sim.colors()[3] > 2000 and sim.colors()[2] > 1500,
      str(sim.colors()))
x0, y0, dug0 = sim.varb("_hero_x"), sim.varb("_hero_y"), \
    sim.var("_dug_count")
sim.hold(1, 0x01, 2.6)                  # A escava para baixo
check("A escava para baixo abrindo tunel",
      sim.varb("_hero_y") >= y0 + 12
      and sim.var("_dug_count") > dug0,
      "hero_y %d -> %d, cavadas %d -> %d" % (y0, sim.varb("_hero_y"),
      dug0, sim.var("_dug_count")))
sim.hold(0, 0x04, 1.2)                  # P escava para a direita
check("P escava para a direita",
      sim.varb("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.varb("_hero_x")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: escavador no centro, monstros nos bolsos
poke_hold(sim, {"_hero_x": 64, "_hero_y": 102}, 0.2)
sim.run(0.4)
best = (0, None)
for _ in range(20):
    sim.run(0.02)
    red = sim.colors()[3]
    if red > best[0]:
        best = (red, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# ---------- cenario 2: bomba de ar (infla, desinfla, estoura)
# cruz central cavada (linha 4, y=102): escavador em x=56,
# monstro 0 (Pooka) em x=80, virado para a direita.
sim2 = start_keyboard()
poke_hold(sim2, {"_hero_x": 56, "_hero_y": 102,
                 "_mon_x[0][]": 80, "_mon_y[0][]": 102}, 0.3)
sim2.hold(0, 0x04, 0.15)                # P: vira para a direita
poke_hold(sim2, {"_hero_x": 56, "_hero_y": 102,
                 "_mon_x[0][]": 80, "_mon_y[0][]": 102}, 0.2)
sim2.pressed[5] = 0x02                  # segura M: arpao + bomba
sim2.run(1.0, sample=lambda s: (s.pokeb("_hero_x", 56),
                                s.pokeb("_hero_y", 102),
                                s.pokeb("_mon_x", 80, 0),
                                s.pokeb("_mon_y", 102, 0)))
check("arpao gruda e comeca a inflar",
      sim2.varb("_pump_state") == 2 and sim2.varb("_mon_inflate", 0) >= 1,
      "bomba=%d inflado=%d" % (sim2.varb("_pump_state"),
      sim2.varb("_mon_inflate", 0)))
sim2.pressed[5] = 0                     # solta: desinfla
sim2.run(1.6)
check("soltar a bomba desinfla o monstro",
      sim2.varb("_mon_inflate", 0) == 0
      and sim2.varb("_mon_state", 0) != 3,
      "inflado=%d estado=%d" % (sim2.varb("_mon_inflate", 0),
      sim2.varb("_mon_state", 0)))
# de novo, segurando ate estourar (Pooka na camada 2 = 300)
poke_hold(sim2, {"_hero_x": 56, "_hero_y": 102,
                 "_mon_x[0][]": 80, "_mon_y[0][]": 102}, 0.3)
sim2.hold(0, 0x04, 0.15)
poke_hold(sim2, {"_hero_x": 56, "_hero_y": 102,
                 "_mon_x[0][]": 80, "_mon_y[0][]": 102}, 0.2)
score0 = sim2.varu("_score")
sim2.pressed[5] = 0x02
sim2.run(4.5, sample=lambda s: (s.pokeb("_hero_x", 56),
                                s.pokeb("_hero_y", 102),
                                s.pokeb("_mon_x", 80, 0),
                                s.pokeb("_mon_y", 102, 0)))
sim2.pressed[5] = 0
sim2.run(0.4)
check("segurar a bomba estoura o monstro e pontua",
      sim2.varb("_mon_state", 0) == 3 and sim2.varb("_kills") >= 1
      and sim2.varu("_score") > score0,
      "estado=%d mortes=%d pontos %d -> %d" % (
          sim2.varb("_mon_state", 0), sim2.varb("_kills"),
          score0, sim2.varu("_score")))

# ---------- cenario 3: pedras e legume
# fase 1: pedras em (5,2), (9,6), (6,9). Cavar em (5,3) derruba a 1a.
sim3 = start_keyboard()
poke_hold(sim3, {"_hero_x": 48, "_hero_y": 90}, 0.3)   # col 5, linha 3
sim3.hold(7, 0x02, 0.8)                 # O: sai de baixo da pedra
sim3.run(1.5)
check("cavar embaixo derruba a pedra",
      sim3.varb("_rocks_dropped") >= 1
      and sim3.varb("_rock_state", 0) == 3,
      "pedras=%d estado=%d" % (sim3.varb("_rocks_dropped"),
      sim3.varb("_rock_state", 0)))
# 2a pedra: (9,6); cavar em (9,7) e sair de baixo
poke_hold(sim3, {"_hero_x": 80, "_hero_y": 138}, 0.3)  # col 9, linha 7
sim3.hold(7, 0x02, 0.8)
sim3.run(1.8)
check("segunda pedra faz surgir o legume no centro",
      sim3.varb("_rocks_dropped") >= 2 and sim3.varb("_veg_on") == 1,
      "pedras=%d legume=%d" % (sim3.varb("_rocks_dropped"),
      sim3.varb("_veg_on")))
score0 = sim3.varu("_score")
poke_hold(sim3, {"_hero_x": 64, "_hero_y": 102}, 0.4)
check("coletar o legume pontua",
      sim3.varb("_veg_on") == 0 and sim3.varu("_score") > score0,
      "legume=%d pontos %d -> %d" % (sim3.varb("_veg_on"),
      score0, sim3.varu("_score")))

# ---------- cenario 4: fantasma atravessa a terra
sim4 = start_keyboard()
poke_hold(sim4, {"_hero_x": 8, "_hero_y": 42}, 0.2)  # superficie
sim4.poke("_mon_ghost_timer", 1)        # relogio do monstro 0 vence
seen_ghost = [0]
sim4.run(3.0, sample=lambda s: seen_ghost.__setitem__(
    0, seen_ghost[0] or any(s.varb("_mon_state", i) == 1
                                for i in range(5))))
check("monstro vira fantasma e atravessa a terra",
      seen_ghost[0] == 1, "fantasma visto=%d" % seen_ghost[0])

# ---------- cenario 5: Fygar cospe fogo na horizontal
# monstro 1 (Fygar) em (80,102); escavador a esquerda no tunel.
sim5 = start_keyboard()
seen_flame = [0]
sim5.pressed[0] = 0
for _ in range(90):
    poke_hold(sim5, {"_hero_x": 56, "_hero_y": 102,
                     "_mon_x[1][]": 80, "_mon_y[1][]": 102}, 0.1)
    if sim5.varb("_flame_on"):
        seen_flame[0] = 1
        break
sim5.run(1.0)
check("Fygar alinhado cospe fogo na horizontal",
      seen_flame[0] == 1 or sim5.varb("_deaths") >= 1,
      "fogo=%d mortes=%d" % (seen_flame[0], sim5.varb("_deaths")))

# ---------- cenario 6: ultimo monstro foge e a fase avanca
sim6 = start_keyboard()
for i in (1, 2, 3):
    sim6.pokeb("_mon_state", 3, i)      # so resta o monstro 0
sim6.run(0.5)
check("ultimo monstro entra em fuga",
      sim6.varb("_mon_state", 0) == 4,
      "estado=%d" % sim6.varb("_mon_state", 0))
poke_hold(sim6, {"_hero_x": 64, "_hero_y": 186}, 0.2)
sim6.run(14.0, sample=lambda s: (s.pokeb("_hero_x", 64),
                                s.pokeb("_hero_y", 186)))
check("fugitivo escapa pela superficie e a fase avanca",
      sim6.varb("_level_no") >= 2,
      "fase=%d monstros=%d" % (sim6.varb("_level_no"),
      sim6.varb("_monsters_alive")))

# ---------- cenario 7: fogo do joystick comeca (modo joystick)
sim7 = Sim()
sim7.run(2)
sim7.press(1, 0x20)                     # fogo / tecla 9
sim7.run(0.5)
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.varb("_lives") == 3)
x0, y0 = sim7.varb("_hero_x"), sim7.varb("_hero_y")
sim7.hold(1, 0x10, 0.8)                 # joystick direita
check("joystick direita escava/anda",
      sim7.varb("_hero_x") >= x0 + 6,
      "hero_x %d -> %d" % (x0, sim7.varb("_hero_x")))
sim7.hold(1, 0x04, 1.0)                 # joystick baixo (bit Q)
check("joystick baixo escava no modo joystick",
      sim7.varb("_hero_y") > y0,
      "hero_y %d -> %d" % (y0, sim7.varb("_hero_y")))
check("nao travou (halted=False)", not sim7.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

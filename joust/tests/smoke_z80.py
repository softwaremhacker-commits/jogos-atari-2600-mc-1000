#!/usr/bin/env python3
"""Smoke test do binario do JOUST num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): 3 vidas/onda 1, inimigos
     classe 0, P corre, M repetido bate as asas e sobe, wrap.
  2. justa vencida mais alto (+500, ovo), placar espelhado,
     recolher o ovo (+250).
  3. ovo nao recolhido choca em cavaleiro de classe maior.
  4. justa perdida mais baixo (perde vida); mao da lava agarra
     quem voa baixo sobre a lava.
  5. fogo do joystick comeca (modo joystick): direita corre,
     fogo repetido bate as asas; pterodatilo aparece; onda
     limpa avanca e traz classe mais forte.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "joust"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/joust-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_hero_fx", "_hero_fy", "_hero_vx",
             "_hero_vy", "_score", "_lives", "_wave", "_enemy_count",
             "_egg_count", "_to_spawn", "_flaps_count", "_joust_wins",
             "_deaths", "_eggs_collected", "_hatches", "_hand_state",
             "_ptero_on", "_ptero_x", "_ptero_timer", "_en_state",
             "_en_class", "_en_fx", "_en_fy", "_en_vx", "_en_vy",
             "_egg_state", "_egg_timer", "_egg_fx", "_egg_fy", "_en_inv",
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

    def poke_arr(self, name, idx, value):
        addr = symbols[name] + idx * 2
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def poke_b(self, name, idx, value):
        self.m.memory[symbols[name] + idx] = value & 0xFF

    def arr_b(self, name, idx):
        v = self.m.memory[symbols[name] + idx]
        return v - 256 if v & 0x80 else v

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
            if isinstance(name, tuple):
                s.poke_arr(name[0], name[1], value)
            else:
                s.poke(name, value)
    sim.run(sec, sample=sample)


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


# ---------- cenario 1: titulo, M comeca, correr/bater asas/wrap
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
check("tela de titulo desenhada (ceu azul + lava vermelha)",
      sim.colors()[2] > 8000 and sim.colors()[3] > 200,
      str(sim.colors()))
save_images(sim, "/tmp/joust-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: 3 vidas, onda 1, 0 pontos",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_lives") == 3 and sim.var("_wave") == 1
      and sim.varu("_score") == 0,
      "vidas=%d onda=%d pontos=%d" % (sim.var("_lives"),
      sim.var("_wave"), sim.varu("_score")))
check("arena CG6 desenhada (azul + verde + amarelo + vermelho)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 500
      and sim.colors()[1] > 800 and sim.colors()[3] > 1500,
      str(sim.colors()))
sim.run(1.5)
check("inimigos da onda 1 nasceram (classe 0)",
      sim.var("_enemy_count") >= 2
      and max(sim.arr_b("_en_class", i) for i in range(4)
              if sim.arr_b("_en_state", i)) == 0,
      "inimigos=%d" % sim.var("_enemy_count"))
x0, y0 = sim.var("_hero_x"), sim.var("_hero_y")
sim.hold(0, 0x04, 0.6)                  # P corre na plataforma
check("P corre para a direita", sim.var("_hero_x") >= x0 + 6,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
sim.run(0.3)
y_ground = sim.var("_hero_y")
flaps0 = sim.var("_flaps_count")
min_y = [y_ground]
for _ in range(4):                      # fogo repetido = bater asas
    sim.pressed[5] = 0x02               # M
    sim.run(0.12, sample=lambda s: min_y.__setitem__(
        0, min(min_y[0], s.var("_hero_y"))))
    sim.pressed[5] = 0
    sim.run(0.12, sample=lambda s: min_y.__setitem__(
        0, min(min_y[0], s.var("_hero_y"))))
check("bater as asas (M repetido) faz subir",
      sim.var("_flaps_count") >= flaps0 + 3
      and min_y[0] <= y_ground - 10,
      "asas=%d hero_y %d -> min %d" % (sim.var("_flaps_count"),
      y_ground, min_y[0]))
# wrap lateral: voando para a direita alem da borda
poke_hold(sim, {"_hero_fx": 118 << 4, "_hero_fy": 40 << 4,
                "_hero_vx": 27, "_hero_vy": 0}, 0.05)
seen_wrap = [False]
sim.run(0.8, sample=lambda s: seen_wrap.__setitem__(
    0, seen_wrap[0] or s.var("_hero_x") < 20))
check("wrap lateral (sai pela direita, entra pela esquerda)",
      seen_wrap[0], "hero_x=%d" % sim.var("_hero_x"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: jogador pousado no meio, melhor quadro da janela
poke_hold(sim, {"_hero_fx": 57 << 4, "_hero_fy": 70 << 4,
                "_hero_vx": 0, "_hero_vy": 0}, 0.3)
sim.run(2.5)
best = (0, None)
for _ in range(30):
    sim.run(0.03)
    hx, hy = sim.var("_hero_x"), sim.var("_hero_y")
    score_img = sum(1 for yy in range(hy, hy + 12)
                    for xx in range(hx, hx + 12)
                    if sim.pixel(xx, yy) in (0, 1))
    if score_img > best[0]:
        best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# ---------- cenario 2: justa vencida (mais alto) -> ovo -> recolher
sim2 = start_keyboard()
sim2.run(3)
sim2.poke_b("_en_inv", 0, 0)
poke_hold(sim2, {"_hero_fx": 57 << 4, "_hero_fy": 40 << 4,
                 "_hero_vx": 0, "_hero_vy": 0,
                 ("_en_fx", 0): 57 << 4, ("_en_fy", 0): 48 << 4,
                 ("_en_vx", 0): 0, ("_en_vy", 0): 0}, 0.4)
sim2.run(0.3)
check("justa vencida estando mais alto (+500, vira ovo)",
      sim2.var("_joust_wins") >= 1 and sim2.varu("_score") >= 500
      and (sim2.var("_egg_count") >= 1
           or sim2.var("_eggs_collected") >= 1),
      "vitorias=%d pontos=%d ovos=%d" % (sim2.var("_joust_wins"),
      sim2.varu("_score"), sim2.var("_egg_count")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim2.m.memory[0x123] == sim2.varu("_score") // 100,
      "MC_SCOREA=%d" % sim2.m.memory[0x123])
egg_list = [i for i in range(4) if sim2.arr_b("_egg_state", i)]
if egg_list:
    egg_i = egg_list[0]
    poke_hold(sim2, {"_hero_fx": 57 << 4, "_hero_fy": 60 << 4,
                     "_hero_vx": 0, "_hero_vy": 0,
                     ("_egg_fx", egg_i): 59 << 4,
                     ("_egg_fy", egg_i): 62 << 4}, 0.4)
    sim2.run(0.3)
check("recolher o ovo pontua (+250)",
      sim2.var("_eggs_collected") >= 1 and sim2.varu("_score") >= 750,
      "ovos=%d pontos=%d" % (sim2.var("_eggs_collected"),
      sim2.varu("_score")))

# ---------- cenario 3: ovo choca e vira cavaleiro mais forte
sim3 = start_keyboard()
sim3.run(3)
sim3.poke_b("_en_inv", 0, 0)
poke_hold(sim3, {"_hero_fx": 57 << 4, "_hero_fy": 40 << 4,
                 "_hero_vx": 0, "_hero_vy": 0,
                 ("_en_fx", 0): 57 << 4, ("_en_fy", 0): 48 << 4,
                 ("_en_vx", 0): 0, ("_en_vy", 0): 0}, 0.15)
poke_hold(sim3, {"_hero_fx": 8 << 4, "_hero_fy": 20 << 4,
                 "_hero_vx": 0, "_hero_vy": 0}, 0.4)
sim3.run(0.2)
egg_i = next(i for i in range(4) if sim3.arr_b("_egg_state", i))
en_before = sim3.var("_enemy_count")
sim3.poke_arr("_egg_timer", egg_i, 1)
sim3.run(0.8)
check("ovo nao recolhido choca (novo cavaleiro, classe >= 1)",
      sim3.var("_hatches") >= 1
      and max(sim3.arr_b("_en_class", i) for i in range(4)
              if sim3.arr_b("_en_state", i)) >= 1,
      "eclosoes=%d inimigos %d->%d" % (sim3.var("_hatches"),
      en_before, sim3.var("_enemy_count")))

# ---------- cenario 4: justa perdida (inimigo mais alto) e mao da lava
sim4 = start_keyboard()
sim4.run(3)
sim4.poke_b("_en_inv", 0, 0)
poke_hold(sim4, {"_hero_fx": 57 << 4, "_hero_fy": 52 << 4,
                 "_hero_vx": 0, "_hero_vy": 0,
                 ("_en_fx", 0): 57 << 4, ("_en_fy", 0): 44 << 4,
                 ("_en_vx", 0): 0, ("_en_vy", 0): 0}, 0.4)
sim4.run(0.3)
check("justa perdida estando mais baixo (perde vida)",
      sim4.var("_deaths") >= 1 and sim4.var("_lives") == 2,
      "mortes=%d vidas=%d" % (sim4.var("_deaths"), sim4.var("_lives")))
sim4.run(3.5)                           # renasce
deaths0 = sim4.var("_deaths")
poke_hold(sim4, {"_hero_fx": 6 << 4, "_hero_fy": 148 << 4,
                 "_hero_vx": 0, "_hero_vy": 0}, 1.2)
sim4.run(0.5)
check("mao da lava agarra quem voa baixo",
      sim4.var("_deaths") > deaths0,
      "mortes %d->%d mao=%d" % (deaths0, sim4.var("_deaths"),
      sim4.var("_hand_state")))

# ---------- cenario 5: fogo do joystick comeca; pterodatilo; onda
sim5 = Sim()
sim5.run(2)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_lives") == 3 and sim5.var("_wave") == 1)
x0 = sim5.var("_hero_x")
sim5.hold(1, 0x10, 0.6)                 # joystick direita
check("joystick direita corre", sim5.var("_hero_x") >= x0 + 6,
      "hero_x %d -> %d" % (x0, sim5.var("_hero_x")))
sim5.run(0.3)
flaps0 = sim5.var("_flaps_count")
for _ in range(3):
    sim5.pressed[1] = 0x20              # fogo repetido
    sim5.run(0.12)
    sim5.pressed[1] = 0
    sim5.run(0.12)
check("joystick: fogo repetido bate as asas",
      sim5.var("_flaps_count") >= flaps0 + 2,
      "asas=%d" % sim5.var("_flaps_count"))
sim5.poke("_ptero_timer", 1)
sim5.run(0.6)
check("pterodatilo aparece", sim5.var("_ptero_on") == 1,
      "ptero=%d x=%d" % (sim5.var("_ptero_on"), sim5.var("_ptero_x")))
vals = {"_to_spawn": 0, "_ptero_on": 0}
for i in range(4):
    vals[("_en_state", i)] = 0
    vals[("_egg_state", i)] = 0
for _ in range(40):
    if sim5.var("_wave") >= 2:
        break
    poke_hold(sim5, vals, 0.1)
sim5.run(5)
check("onda limpa avanca para a onda 2",
      sim5.var("_wave") == 2, "onda=%d" % sim5.var("_wave"))
check("onda 2 traz classe mais forte",
      max([sim5.arr_b("_en_class", i) for i in range(4)
           if sim5.arr_b("_en_state", i)] or [0]) >= 1,
      "classes=%s" % [sim5.arr_b("_en_class", i) for i in range(4)])
check("nao travou (halted=False)", not sim5.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

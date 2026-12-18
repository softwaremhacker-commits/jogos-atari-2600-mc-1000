#!/usr/bin/env python3
"""Smoke test do binario do COSMIC ARK num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m).

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF (IOA entrada, IOB saida): se o jogo nao
reescrever o reg7 a cada varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): fase espaco, mira em
     8 direcoes, tiro destroi o primeiro meteoro (de cima).
  2. escudo: sem atirar, meteoro drena a energia.
  3. cota de meteoros -> fase planeta; modulo move, feixe
     iça criatura (resgate), energia regenera, torres atiram.
  4. feixe sobre a torre desativa a torre.
  5. resgatar a segunda criatura avanca o sistema e volta
     ao espaco.
  6. fogo do joystick comeca (modo joystick): mira e atira.
  7. energia zerada com 1 vida -> fim de jogo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "cosmic"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/cosmic-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_system_no", "_phase", "_energy",
             "_aim_dx", "_aim_dy", "_quota", "_meteors_killed",
             "_shots_fired", "_shield_hits", "_creatures_rescued",
             "_rescued_this", "_module_x", "_module_y", "_beam_on",
             "_creature0_x", "_creature0_y", "_tower_shots",
             "_towers_disabled", "_control_joystick_mode", "_ticks"):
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
    sim.run(3.2)                        # banner da fase
    return sim


def goto_planet(sim):
    poke_hold(sim, {"_meteors_killed": sim.var("_quota")}, 0.3)
    sim.run(4.5)                        # banner do planeta
    return sim


# ---------- cenario 1: titulo, M comeca, mira e tiro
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
check("tela de titulo desenhada (ceu azul + arca/planeta)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 1500
      and sim.colors()[1] > 300 and sim.colors()[3] > 100,
      str(sim.colors()))
save_images(sim, "/tmp/cosmic-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(3.2)
check("M comeca no modo teclado: espaco, 3 vidas, energia 100",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_phase") == 0 and sim.var("_lives") == 3
      and sim.var("_energy") == 100 and sim.var("_system_no") == 1
      and sim.var("_quota") == 10,
      "fase=%d vidas=%d energia=%d cota=%d" % (sim.var("_phase"),
      sim.var("_lives"), sim.var("_energy"), sim.var("_quota")))
# primeiro meteoro vem de cima, reto: atirar para cima destroi
sim.hold(5, 0x02, 3.0)                  # M = fogo
check("tiro para cima destroi meteoro e pontua",
      sim.var("_shots_fired") >= 3
      and sim.var("_meteors_killed") >= 1
      and sim.varu("_score") >= 100,
      "tiros=%d mortos=%d pontos=%d" % (sim.var("_shots_fired"),
      sim.var("_meteors_killed"), sim.varu("_score")))
check("placar espelhado em MC_SCOREA (pontos/100)",
      sim.m.memory[0x123] == sim.varu("_score") // 100,
      str(sim.m.memory[0x123]))
sim.pressed[0] = 0x04                   # P direita
sim.pressed[1] = 0x04                   # Q cima (teclado)
sim.run(0.4)
sim.pressed[0] = 0
sim.pressed[1] = 0
check("mira diagonal (P+Q = direita+cima)",
      sim.var("_aim_dx") == 1 and sim.var("_aim_dy") == -1,
      "mira=(%d,%d)" % (sim.var("_aim_dx"), sim.var("_aim_dy")))
sim.hold(1, 0x01, 0.4)                  # A baixo
check("mira para baixo (A)", sim.var("_aim_dy") == 1,
      "mira=(%d,%d)" % (sim.var("_aim_dx"), sim.var("_aim_dy")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: fase espaco com meteoros em volta da arca
best = (0, None)
for _ in range(60):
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

# ---------- cenario 2: escudo drena ao ser atingido
sim2 = start_keyboard()
sim2.run(9)                             # sem atirar
check("meteoro atinge o escudo e drena a energia",
      sim2.var("_shield_hits") >= 1 and sim2.var("_energy") < 100,
      "impactos=%d energia=%d vidas=%d" % (sim2.var("_shield_hits"),
      sim2.var("_energy"), sim2.var("_lives")))

# ---------- cenario 3: planeta, modulo, feixe, resgate, torres
sim3 = goto_planet(start_keyboard())
check("cota cumprida leva ao planeta",
      sim3.var("_phase") == 1 and sim3.var("_rescued_this") == 0,
      "fase=%d" % sim3.var("_phase"))
check("planeta desenhado (chao verde + torres vermelhas)",
      sim3.colors()[0] > 2500 and sim3.colors()[3] > 300,
      str(sim3.colors()))
sim3.poke("_energy", 50)
sim3.run(1.5)
check("energia regenera sem impacto",
      sim3.var("_energy") > 50, "energia=%d" % sim3.var("_energy"))
x0 = sim3.var("_module_x")
sim3.hold(0, 0x04, 0.6)                 # P direita
check("modulo voa para a direita (P)",
      sim3.var("_module_x") >= x0 + 10,
      "module_x %d -> %d" % (x0, sim3.var("_module_x")))
# feixe sobre a criatura 0, seguindo-a, ate resgatar
sim3.pressed[5] = 0x02                  # M = feixe
beam_seen = [0]
def follow(s):
    s.poke("_module_x", max(2, min(112, s.var("_creature0_x") - 2)))
    s.poke("_module_y", 60)
    if s.var("_beam_on"):
        beam_seen[0] = 1
sim3.run(8, sample=follow)
sim3.pressed[5] = 0
check("feixe trator iça e resgata a criatura (+500)",
      beam_seen[0] == 1 and sim3.var("_rescued_this") >= 1
      and sim3.var("_creatures_rescued") >= 1
      and sim3.varu("_score") >= 500,
      "resgatadas=%d pontos=%d" % (sim3.var("_rescued_this"),
      sim3.varu("_score")))
sim3.run(3)
check("torres atiram no modulo", sim3.var("_tower_shots") >= 1,
      "tiros das torres=%d" % sim3.var("_tower_shots"))

# ---------- cenario 4: feixe desativa a torre
sim4 = goto_planet(start_keyboard())
sim4.pressed[5] = 0x02
def over_tower(s):
    s.poke("_module_x", 8)              # feixe sobre a torre 0
    s.poke("_module_y", 60)
sim4.run(2.5, sample=over_tower)
sim4.pressed[5] = 0
check("feixe sobre a torre desativa a torre",
      sim4.var("_towers_disabled") >= 1,
      "desativadas=%d" % sim4.var("_towers_disabled"))

# ---------- cenario 5: segunda criatura avanca o sistema
sim5 = goto_planet(start_keyboard())
sim5.pressed[5] = 0x02
def follow2(s):
    if s.var("_phase") == 1:
        s.poke("_rescued_this", 1)
        s.poke("_module_x",
               max(2, min(112, s.var("_creature0_x") - 2)))
        s.poke("_module_y", 60)
sim5.run(9, sample=follow2)
sim5.pressed[5] = 0
sim5.run(0.5)
check("completar o par avanca o sistema e volta ao espaco",
      sim5.var("_system_no") == 2 and sim5.var("_phase") == 0,
      "sistema=%d fase=%d" % (sim5.var("_system_no"),
      sim5.var("_phase")))

# ---------- cenario 6: fogo do joystick comeca
sim6 = Sim()
sim6.run(2)
sim6.press(1, 0x20)                     # fogo / tecla 9
sim6.run(3.2)
check("fogo comeca no modo joystick",
      sim6.var("_control_joystick_mode") == 1
      and sim6.var("_phase") == 0 and sim6.var("_lives") == 3)
sim6.hold(1, 0x10, 0.4)                 # joystick direita
check("joystick mira para a direita", sim6.var("_aim_dx") == 1,
      "mira=(%d,%d)" % (sim6.var("_aim_dx"), sim6.var("_aim_dy")))
sim6.hold(1, 0x20, 0.8)                 # fogo atira
check("joystick fogo atira", sim6.var("_shots_fired") >= 1,
      "tiros=%d" % sim6.var("_shots_fired"))
sim6.hold(1, 0x04, 0.4)                 # joystick baixo (bit Q)
check("joystick baixo mira para baixo no modo joystick",
      sim6.var("_aim_dy") == 1,
      "mira=(%d,%d)" % (sim6.var("_aim_dx"), sim6.var("_aim_dy")))

# ---------- cenario 7: energia zerada com 1 vida = fim
sim7 = start_keyboard()
sim7.poke("_lives", 1)
def keep_low(s):
    if s.var("_lives") == 1:
        s.poke("_energy", 10)
sim7.run(14, sample=keep_low)
check("energia zerada perde a ultima vida (fim de jogo)",
      sim7.var("_lives") == 0, "vidas=%d" % sim7.var("_lives"))
check("nao travou (halted=False)", not sim7.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

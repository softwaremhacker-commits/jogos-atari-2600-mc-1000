#!/usr/bin/env python3
"""Smoke test do binario do STARMASTER num emulador Z80 generico.

Carrega o binario em 0x0100, entra em 0x0200 (modo gaming/TLOAD
do z88dk), simula AY-3-8910 (reg7 comecando errado de proposito:
latch de linha so com IOA saida, leitura so com IOB entrada),
porta 0x80 e IRQ de 368 Hz; confere a VRAM CG6 (0x8000, 128x192)
e variaveis pelos enderecos do .map.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-cima=02 Q/joy-baixo=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04 H=02   Y2 (0xFB): B=01
  Y5 (0xDF): M=02   Y7 (0x7F): O=02   Y4 (0xEF): espaco=08

Cenarios (maquina fresca cada um):
  1. titulo CG6, dificuldade sobe/desce, M comeca no mapa
     (3 bases, esquadras, energia cheia), cursor anda, warp
     para setor inimigo (poke no cursor) custa energia e entra
     em combate, mira alinhada + M abate nave e pontua;
     previa de combate. B alterna escudos e drena energia;
     H volta ao mapa; warp a base acopla e restaura tudo.
  2. fogo do joystick comeca (modo joystick): cursor anda,
     fogo faz warp, baixo+fogo abre o mapa.
  3. vitoria: ultima nave abatida -> avaliacao -> fogo titulo.
  4. derrota: energia esgotada atirando -> avaliacao.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "starmaster"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/starmaster-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_phase", "_difficulty", "_score", "_energy",
             "_energy_max", "_shields", "_shield_on",
             "_player_sector", "_cursor_sector", "_bases_left",
             "_enemies_left", "_sector_enemies", "_kills",
             "_shots_fired", "_mission_result", "_lose_reason",
             "_cross_x", "_cross_y", "_enemy0_x", "_enemy0_y",
             "_sector_enemy", "_sector_base",
             "_control_joystick_mode", "_ticks"):
    if name not in symbols:
        print("SMOKE TEST: FALHOU (sem simbolo", name,
              "no .map; rode ./build.sh)")
        sys.exit(1)


class Sim:
    def __init__(self):
        self.m = z80.Z80Machine()
        self.m.set_memory_block(0x0100, open(BIN, "rb").read())
        self.m.set_memory_block(0x0038,
                                bytes([0xC3, 0x3B, 0x00, 0xED, 0x4D]))
        self.m.pc = 0x0200
        self.m.sp = 0x3FFF
        self.ay_reg = 0
        self.ay_regs = [0] * 16
        self.ay_regs[7] = 0xFF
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

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def sector_enemy(self, s):
        return self.m.memory[symbols["_sector_enemy"] + s]

    def sector_base(self, s):
        return self.m.memory[symbols["_sector_base"] + s]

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
    sim.run(4)
    sim.press(5, 0x02, 0.6)             # M comeca (teclado)
    sim.run(1.5)                        # desenho do mapa inicial
    return sim


def press_until(sim, line, mask, cond, tries=6):
    for _ in range(tries):
        if cond(sim):
            return True
        sim.press(line, mask, 0.6)
        sim.run(0.4)
    return cond(sim)


def enemy_sector(sim):
    for s in range(24):
        if sim.sector_enemy(s) > 0:
            return s
    return -1


def warp_to_enemy(sim):
    target = enemy_sector(sim)
    sim.poke("_cursor_sector", target)
    energy0 = sim.var("_energy")
    press_until(sim, 5, 0x02, lambda s: s.var("_phase") == 1)
    sim.run(0.5)
    return target, energy0


# ---------- cenario 1: titulo, mapa, warp, combate, escudo, base
sim = Sim()
sim.run(4)
check("video CG6 (porta 0x80=0x98)", sim.video_mode == 0x98,
      hex(sim.video_mode or 0))
check("reg7 configurado no titulo (IOA saida, IOB entrada)",
      (sim.ay_regs[7] & 0xC0) == 0x40, hex(sim.ay_regs[7]))
check("sem violacao de direcao do AY", sim.direction_violations == 0,
      str(sim.direction_violations))
check("linhas varridas Y0/Y1/Y2/Y4/Y5/Y7",
      {0xFE, 0xFD, 0xFB, 0xEF, 0xDF, 0x7F} <= sim.latches_seen,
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
check("titulo desenhado (fundo azul, nave vermelha, base verde)",
      sim.colors()[2] > 15000 and sim.colors()[3] > 100
      and sim.colors()[0] > 200 and sim.colors()[1] > 300,
      str(sim.colors()))
save_images(sim, "/tmp/starmaster-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

check("dificuldade inicial 1 (CADETE)", sim.var("_difficulty") == 1)
sim.press(0, 0x04)                      # P sobe dificuldade
check("P sobe a dificuldade para 2", sim.var("_difficulty") == 2,
      str(sim.var("_difficulty")))
sim.press(7, 0x02)                      # O desce
check("O volta a dificuldade para 1", sim.var("_difficulty") == 1)

sim.press(5, 0x02, 0.6)                # M comeca (teclado)
sim.run(1.5)
check("M comeca no mapa: 3 bases, esquadras, energia cheia",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_phase") == 0 and sim.var("_bases_left") == 3
      and sim.var("_enemies_left") >= 10
      and sim.var("_energy") == sim.var("_energy_max")
      and sim.var("_shields") == 100,
      "fase=%d bases=%d inim=%d energia=%d" % (sim.var("_phase"),
      sim.var("_bases_left"), sim.var("_enemies_left"),
      sim.var("_energy")))
check("mapa desenhado (celulas, base verde, inimigo vermelho)",
      sim.colors()[2] > 12000 and sim.colors()[0] > 500
      and sim.colors()[3] > 100, str(sim.colors()))
cursor0 = sim.var("_cursor_sector")
press_until(sim, 0, 0x04,
            lambda s: s.var("_cursor_sector") != cursor0)
check("P move o cursor do mapa",
      sim.var("_cursor_sector") >= cursor0 + 1,
      "cursor %d -> %d" % (cursor0, sim.var("_cursor_sector")))

target, energy0 = warp_to_enemy(sim)
check("warp ao setor inimigo custa energia e entra em combate",
      sim.var("_phase") == 1
      and sim.var("_player_sector") == target
      and sim.var("_sector_enemies") > 0
      and sim.var("_energy") < energy0,
      "setor=%d inim=%d energia %d -> %d" % (target,
      sim.var("_sector_enemies"), energy0, sim.var("_energy")))
best = (0, None)
for _ in range(60):                     # melhor quadro completo
    sim.run(0.05)
    frame_score = sim.colors()[3] + sim.colors()[1]
    if sim.var("_enemy0_x") >= 0 and frame_score > best[0]:
        best = (frame_score, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
check("nave inimiga em cena na primeira pessoa",
      sim.var("_enemy0_x") >= 0 and sim.colors()[3] > 80,
      "enemy0_x=%d cores=%s" % (sim.var("_enemy0_x"), sim.colors()))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap() if best[1] else sim, PPM)
print("preview.png atualizado")
# mira anda com O/P
cx0 = sim.var("_cross_x")
sim.hold(0, 0x04, 0.5)
check("P move a mira para a direita", sim.var("_cross_x") > cx0,
      "cross_x %d -> %d" % (cx0, sim.var("_cross_x")))
# abate alinhando a mira na nave 0
kills0, left0, score0 = (sim.var("_kills"), sim.var("_enemies_left"),
                         sim.var("_score"))
for _ in range(12):
    if sim.var("_kills") > kills0:
        break
    if sim.var("_enemy0_x") >= 0:
        sim.poke("_cross_x", sim.var("_enemy0_x"))
        sim.poke("_cross_y", sim.var("_enemy0_y"))
    sim.press(5, 0x02, 0.35)
check("tiro com mira alinhada abate e pontua",
      sim.var("_kills") > kills0
      and sim.var("_enemies_left") < left0
      and sim.var("_score") > score0
      and sim.var("_shots_fired") > 0,
      "abates=%d inim %d->%d pontos=%d" % (sim.var("_kills"), left0,
      sim.var("_enemies_left"), sim.var("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.var("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (sim.m.memory[0x0123],
      sim.var("_score")))
# escudos com B drenam energia
press_until(sim, 2, 0x01, lambda s: s.var("_shield_on") == 1)
check("B liga os escudos", sim.var("_shield_on") == 1)
energy0 = sim.var("_energy")
sim.run(2.0)
check("escudo ligado drena energia",
      sim.var("_energy") < energy0,
      "energia %d -> %d" % (energy0, sim.var("_energy")))
press_until(sim, 2, 0x01, lambda s: s.var("_shield_on") == 0)
check("B desliga os escudos", sim.var("_shield_on") == 0)
# H abre o mapa; warp a base acopla e restaura
press_until(sim, 0, 0x02, lambda s: s.var("_phase") == 0)
check("H abre o mapa galactico", sim.var("_phase") == 0)
base_sector = next(s for s in range(24) if sim.sector_base(s)
                   and sim.sector_enemy(s) == 0)
sim.poke("_energy", 300)
sim.poke("_shields", 40)
sim.poke("_cursor_sector", base_sector)
press_until(sim, 5, 0x02, lambda s: s.var("_phase") == 2)
sim.run(0.5)
check("warp a base acopla e restaura energia/escudos",
      sim.var("_phase") == 2
      and sim.var("_energy") == sim.var("_energy_max")
      and sim.var("_shields") == 100,
      "fase=%d energia=%d escudos=%d" % (sim.var("_phase"),
      sim.var("_energy"), sim.var("_shields")))
press_until(sim, 5, 0x02, lambda s: s.var("_phase") == 0)
check("fogo apos acoplar volta ao mapa", sim.var("_phase") == 0)
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: joystick
sim2 = Sim()
sim2.run(4)
sim2.press(1, 0x20, 0.6)               # fogo comeca (joystick)
sim2.run(1.5)
check("fogo comeca no modo joystick, no mapa",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_phase") == 0 and sim2.var("_bases_left") == 3)
cursor0 = sim2.var("_cursor_sector")
press_until(sim2, 1, 0x10,
            lambda s: s.var("_cursor_sector") != cursor0)
check("joystick direita move o cursor",
      sim2.var("_cursor_sector") >= cursor0 + 1)
target = enemy_sector(sim2)
sim2.poke("_cursor_sector", target)
press_until(sim2, 1, 0x20, lambda s: s.var("_phase") == 1)
sim2.run(0.5)
check("fogo do joystick faz warp ao combate",
      sim2.var("_phase") == 1
      and sim2.var("_player_sector") == target)
shots0 = sim2.var("_shots_fired")
sim2.press(1, 0x20, 0.35)               # fogo atira
check("fogo do joystick atira no combate",
      sim2.var("_shots_fired") > shots0)
for _ in range(6):
    if sim2.var("_phase") == 0:
        break
    sim2.pressed[1] = 0x04              # baixo segurado
    sim2.run(0.4)
    sim2.pressed[1] = 0x04 | 0x20       # baixo+fogo = mapa
    sim2.run(0.6)
    sim2.pressed[1] = 0
    sim2.run(0.4)
check("baixo+fogo abre o mapa (joystick)", sim2.var("_phase") == 0)
check("nao travou (halted=False)", not sim2.m.halted)

# ---------- cenario 3: vitoria e avaliacao
sim3 = start_keyboard()
target, _ = warp_to_enemy(sim3)
sim3.poke("_enemies_left", 1)
sim3.poke("_sector_enemies", 1)
for _ in range(12):
    if sim3.var("_mission_result") == 1:
        break
    if sim3.var("_enemy0_x") >= 0:
        sim3.poke("_cross_x", sim3.var("_enemy0_x"))
        sim3.poke("_cross_y", sim3.var("_enemy0_y"))
    sim3.press(5, 0x02, 0.35)
sim3.run(3.0)
check("ultima nave abatida: vitoria com avaliacao",
      sim3.var("_mission_result") == 1 and sim3.var("_phase") == 3
      and sim3.var("_score") > 500,
      "resultado=%d pontos=%d" % (sim3.var("_mission_result"),
      sim3.var("_score")))
sim3.press(5, 0x02)                     # M volta ao titulo
sim3.run(3.5)
check("fogo volta ao titulo apos a avaliacao",
      sim3.colors()[2] > 15000 and sim3.var("_difficulty") == 1,
      str(sim3.colors()))

# ---------- cenario 4: derrota sem energia
sim4 = start_keyboard()
target, _ = warp_to_enemy(sim4)
sim4.poke("_energy", 3)
press_until(sim4, 5, 0x02,
            lambda s: s.var("_mission_result") == 2)
sim4.run(3.0)
check("energia esgotada: derrota (sem energia)",
      sim4.var("_mission_result") == 2
      and sim4.var("_lose_reason") == 1
      and sim4.var("_phase") == 3,
      "resultado=%d motivo=%d" % (sim4.var("_mission_result"),
      sim4.var("_lose_reason")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Smoke test do binario do TUTANKHAM num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): camara 1/nivel 1/3 vidas,
     P anda, Q sobe, rolagem horizontal ao avancar, chave pega.
  2. porta trancada barra sem chave; com a chave abre e consome;
     tesouro pontua; saida leva a camara 2.
  3. monstro sai do buraco, tiro horizontal mata, bomba-relampago
     (baixo+fogo) limpa a tela e consome uma carga.
  4. contato com monstro perde vida e renasce.
  5. fogo do joystick comeca: direita anda, cima sobe,
     baixo+fogo dispara o flash.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "tutankham"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/tutankham-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_cam_x", "_chamber", "_level",
             "_score", "_lives", "_keys_held", "_doors_open",
             "_treasures_found", "_flash_count", "_shots_fired",
             "_kills", "_deaths_count", "_monsters_alive",
             "_monster0_x", "_monster0_y", "_invuln",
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
    checks.append(bool(ok))
    print(("OK  " if ok else "FALHA"), name, detail)


def poke_hold(sim, values, sec=0.25):
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
    sim.run(sec, sample=sample)


def start_keyboard():
    sim = Sim()
    sim.run(3)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def wait_monster(sim, sec=12):
    for _ in range(int(sec * 2)):
        if sim.var("_monsters_alive") > 0:
            return True
        sim.run(0.5, sample=lambda s: s.poke("_invuln", 999))
    return sim.var("_monsters_alive") > 0


# ---------- cenario 1: titulo, M comeca, andar/subir/rolagem/chave
sim = Sim()
sim.run(3)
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
check("tela de titulo desenhada (tumba azul + amarelo)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 500,
      str(sim.colors()))
best = (0, None)
for _ in range(30):
    sim.run(0.02)
    yellow = sum(1 for y in range(182, 190) for x in range(116)
                 if sim.pixel(x, y) == 1)
    if yellow > best[0]:
        best = (yellow, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class SnapTitle:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(SnapTitle(), "/tmp/tutankham-title.ppm",
            "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: camara 1, nivel 1, 3 vidas, 2 flash",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_chamber") == 0 and sim.var("_level") == 1
      and sim.var("_lives") == 3 and sim.varu("_score") == 0
      and sim.var("_flash_count") == 2,
      "camara=%d nivel=%d vidas=%d flash=%d" % (sim.var("_chamber"),
      sim.var("_level"), sim.var("_lives"), sim.var("_flash_count")))
check("camara CG6 desenhada (azul + amarelo + vermelho + verde)",
      sim.colors()[2] > 5000 and sim.colors()[1] > 500
      and sim.colors()[3] > 200 and sim.colors()[0] > 20,
      str(sim.colors()))
x0 = sim.var("_hero_x")
sim.hold(0, 0x04, 0.8)                  # P direita
check("P anda para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
poke_hold(sim, {"_hero_x": 35, "_hero_y": 49, "_invuln": 999}, 0.2)
y0 = sim.var("_hero_y")
sim.hold(1, 0x04, 0.8)                  # Q sobe (modo teclado)
check("Q sobe sem cancelar", sim.var("_hero_y") <= y0 - 8,
      "hero_y %d -> %d" % (y0, sim.var("_hero_y")))
poke_hold(sim, {"_hero_x": 150, "_hero_y": 65, "_invuln": 999}, 0.3)
sim.run(0.3)
check("rolagem horizontal acompanha o explorador",
      sim.var("_cam_x") >= 64,
      "cam_x=%d hero_x=%d" % (sim.var("_cam_x"), sim.var("_hero_x")))
poke_hold(sim, {"_hero_x": 19, "_hero_y": 97, "_invuln": 999}, 0.3)
check("pega a chave da camara",
      sim.var("_keys_held") >= 1,
      "chaves=%d pontos=%d" % (sim.var("_keys_held"),
      sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: meio da camara 1, com monstro se houver
poke_hold(sim, {"_hero_x": 131, "_hero_y": 65, "_invuln": 999}, 0.2)
wait_monster(sim, 6)
sim.run(0.4, sample=lambda s: s.poke("_invuln", 999))
best = (0, None)
for _ in range(20):
    sim.run(0.02, sample=lambda s: s.poke("_invuln", 999))
    red = sim.colors()[3]
    if red > best[0]:
        best = (red, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# ---------- cenario 2: porta, tesouro, saida
sim2 = start_keyboard()
poke_hold(sim2, {"_hero_x": 235, "_hero_y": 81, "_keys_held": 0,
                 "_invuln": 999}, 0.2)
sim2.hold(0, 0x04, 1.5)                 # P contra a porta fechada
check("sem a chave, a porta trancada barra a saida",
      sim2.var("_chamber") == 0 and sim2.var("_doors_open") == 0
      and sim2.var("_hero_x") <= 248,
      "camara=%d hero_x=%d" % (sim2.var("_chamber"),
      sim2.var("_hero_x")))
sim2.poke("_keys_held", 1)  # poke unico: a porta consome
sim2.hold(0, 0x04, 1.5)
check("chave abre a porta, e consumida, e a saida leva a camara 2",
      sim2.var("_doors_open") >= 1 and sim2.var("_keys_held") == 0
      and sim2.var("_chamber") == 1,
      "camara=%d chaves=%d portas=%d pontos=%d" %
      (sim2.var("_chamber"), sim2.var("_keys_held"),
       sim2.var("_doors_open"), sim2.varu("_score")))
score0 = sim2.varu("_score")
poke_hold(sim2, {"_hero_x": 19, "_hero_y": 97, "_invuln": 999}, 2.0)
check("tesouro da camara 2 pontua",
      sim2.var("_treasures_found") >= 1
      and sim2.varu("_score") > score0,
      "tesouros=%d pontos=%d" % (sim2.var("_treasures_found"),
      sim2.varu("_score")))

# ---------- cenario 3: monstro do buraco, tiro, flash
sim3 = start_keyboard()
check("monstro sai do buraco", wait_monster(sim3),
      "vivos=%d" % sim3.var("_monsters_alive"))
kills0 = sim3.var("_kills")
for _ in range(6):
    if sim3.var("_kills") > kills0:
        break
    if not wait_monster(sim3, 6):
        break
    mx, my = sim3.var("_monster0_x"), sim3.var("_monster0_y")
    poke_hold(sim3, {"_hero_x": max(19, mx - 44), "_hero_y": my - 2,
                     "_invuln": 999}, 0.15)
    sim3.press(0, 0x04, 0.08)           # encara a direita
    sim3.press(5, 0x02, 0.15)           # M atira (horizontal)
    sim3.run(0.8, sample=lambda s: s.poke("_invuln", 999))
check("tiro horizontal mata o monstro (+100)",
      sim3.var("_kills") > kills0 and sim3.var("_shots_fired") >= 1,
      "mortes=%d tiros=%d pontos=%d" % (sim3.var("_kills"),
      sim3.var("_shots_fired"), sim3.varu("_score")))
wait_monster(sim3)
flash0 = sim3.var("_flash_count")
kills0 = sim3.var("_kills")
alive0 = sim3.var("_monsters_alive")
sim3.pressed[1] = 0x01                  # A (baixo) segurado
sim3.run(0.2, sample=lambda s: s.poke("_invuln", 999))
sim3.pressed[5] = 0x02                  # M: baixo+fogo = flash
sim3.run(0.4, sample=lambda s: s.poke("_invuln", 999))
sim3.pressed[1] = 0
sim3.pressed[5] = 0
sim3.run(0.5, sample=lambda s: s.poke("_invuln", 999))
check("bomba-relampago limpa a tela e consome uma carga",
      alive0 > 0 and sim3.var("_flash_count") == flash0 - 1
      and sim3.var("_monsters_alive") == 0
      and sim3.var("_kills") >= kills0 + alive0,
      "flash %d->%d vivos %d->%d mortes=%d" %
      (flash0, sim3.var("_flash_count"), alive0,
       sim3.var("_monsters_alive"), sim3.var("_kills")))

# ---------- cenario 4: contato com monstro perde vida
sim4 = start_keyboard()
wait_monster(sim4)
sim4.run(1.5, sample=lambda s: (
    s.poke("_invuln", 0),
    s.poke("_hero_x", s.var("_monster0_x")),
    s.poke("_hero_y", s.var("_monster0_y"))))
sim4.run(0.5)
check("encostar no monstro perde vida e renasce",
      sim4.var("_lives") == 2 and sim4.var("_deaths_count") == 1,
      "vidas=%d mortes=%d" % (sim4.var("_lives"),
      sim4.var("_deaths_count")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(3)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_lives") == 3 and sim5.var("_chamber") == 0)
x0 = sim5.var("_hero_x")
sim5.hold(1, 0x10, 0.8)                 # joystick direita
check("joystick direita anda", sim5.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim5.var("_hero_x")))
poke_hold(sim5, {"_hero_x": 35, "_hero_y": 49, "_invuln": 999}, 0.2)
y0 = sim5.var("_hero_y")
sim5.hold(1, 0x02, 0.8)                 # joystick cima
check("joystick cima sobe", sim5.var("_hero_y") <= y0 - 8,
      "hero_y %d -> %d" % (y0, sim5.var("_hero_y")))
flash0 = sim5.var("_flash_count")
sim5.pressed[1] = 0x04 | 0x20           # baixo + fogo do joystick
sim5.run(0.4, sample=lambda s: s.poke("_invuln", 999))
sim5.pressed[1] = 0
sim5.run(0.5, sample=lambda s: s.poke("_invuln", 999))
check("joystick baixo+fogo dispara a bomba-relampago",
      sim5.var("_flash_count") == flash0 - 1,
      "flash %d->%d" % (flash0, sim5.var("_flash_count")))
check("nao travou (halted=False)", not sim5.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

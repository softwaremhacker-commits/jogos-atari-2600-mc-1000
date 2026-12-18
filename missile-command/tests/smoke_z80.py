#!/usr/bin/env python3
"""Smoke test do binario do Missile Command num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, RG6 256x192, 1 bit/pixel, 32 bytes/linha).
Variaveis do jogo sao lidas da memoria pelos enderecos do .map
do build (-m).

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
  1. titulo -> M comeca (teclado): mira anda nos 4 sentidos
     (P/O/Q/A), M dispara contramissil (municao cai), mira
     posicionada sobre um inimigo (poke via dbg_enemy_x/y)
     intercepta e pontua; preview da partida.
  2. fogo do joystick comeca (modo joystick): mira anda com
     direita/cima/baixo (bit Q) e o fogo dispara.
  3. fim de jogo: poke city_mask=0 -> tela de fim, fogo volta
     ao titulo.
  4. fim de onda: poke spawned=wave_total, inimigos resolvem,
     bonus e creditado e a onda 2 comeca com municao cheia.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "missile"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/missile-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_cross_x", "_cross_y", "_score", "_wave", "_city_mask",
             "_shots_fired", "_kills", "_enemies_alive", "_ammo",
             "_control_joystick_mode", "_ticks",
             "_dbg_enemy_x", "_dbg_enemy_y",
             "_spawned", "_wave_total"):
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

    def ammo_total(self):
        addr = symbols["_ammo"]
        return sum(self.m.memory[addr + 2 * i] for i in range(3))

    def white(self, y0=0, y1=192):
        n = 0
        for y in range(y0, y1):
            for i in range(0x8000 + y * 32, 0x8000 + y * 32 + 32):
                n += bin(self.m.memory[i]).count("1")
        return n

    def pixel(self, x, y):
        b = self.m.memory[0x8000 + y * 32 + (x >> 3)]
        return (b >> (7 - (x & 7))) & 1


def save_images(sim, ppm_path, png="preview.png"):
    palette = [(0, 0, 0), (255, 255, 255)]   # RG6 CSS=1
    with open(ppm_path, "wb") as f:
        f.write(b"P6\n256 192\n255\n")
        for y in range(192):
            for x in range(256):
                f.write(bytes(palette[sim.pixel(x, y)]))
    try:
        from PIL import Image
    except ImportError:
        return False
    img = Image.new("RGB", (256, 192))
    img.putdata([palette[sim.pixel(x, y)]
                 for y in range(192) for x in range(256)])
    img = img.resize((768, 576), Image.NEAREST)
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


# ---------- cenario 1: titulo, M comeca, mira, tiro, interceptacao
sim = Sim()
sim.run(2)
check("video RG6 (porta 0x80=0x9E)", sim.video_mode == 0x9E,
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
check("tela de titulo desenhada", sim.white() > 3000, str(sim.white()))
save_images(sim, "/tmp/missile-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado",
      sim.var("_control_joystick_mode") == 0 and sim.var("_wave") == 1
      and sim.var("_city_mask") == 0x3F and sim.ammo_total() == 30,
      "onda=%d cidades=%02x municao=%d" % (sim.var("_wave"),
      sim.var("_city_mask"), sim.ammo_total()))
check("cidades/bases/solo desenhados", sim.white(158, 192) > 800,
      str(sim.white(158, 192)))
x0, y0 = sim.var("_cross_x"), sim.var("_cross_y")
sim.hold(0, 0x04, 0.6)              # P direita
check("P move a mira p/ direita", sim.var("_cross_x") >= x0 + 20,
      "cross_x %d -> %d" % (x0, sim.var("_cross_x")))
sim.hold(7, 0x02, 0.6)              # O esquerda
check("O move a mira p/ esquerda", sim.var("_cross_x") <= x0 + 5,
      "cross_x -> %d" % sim.var("_cross_x"))
sim.hold(1, 0x04, 0.6)              # Q sobe (modo teclado)
check("Q move a mira p/ cima sem cancelar",
      sim.var("_cross_y") <= y0 - 20,
      "cross_y %d -> %d" % (y0, sim.var("_cross_y")))
sim.hold(1, 0x01, 0.6)              # A desce
check("A move a mira p/ baixo", sim.var("_cross_y") >= y0 - 5,
      "cross_y -> %d" % sim.var("_cross_y"))

# espera um inimigo em altitude boa e intercepta
best = (0, None)
for _ in range(200):
    sim.run(0.1)
    w = sim.white(12, 158)
    if w > best[0]:
        best = (w, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    ey = sim.var("_dbg_enemy_y")
    if 40 <= ey <= 100:
        break
check("inimigos descendo com rastro", sim.var("_enemies_alive") >= 1
      and sim.white(12, 158) > 40,
      "vivos=%d pixels_ceu=%d" % (sim.var("_enemies_alive"),
      sim.white(12, 158)))
ex, ey = sim.var("_dbg_enemy_x"), sim.var("_dbg_enemy_y")
poke_hold(sim, {"_cross_x": max(6, min(249, ex)),
                "_cross_y": min(166, ey + 12)}, 0.1)
shots0, ammo0 = sim.var("_shots_fired"), sim.ammo_total()
sim.press(5, 0x02, 0.15)   # M dispara
check("M dispara contramissil e gasta municao",
      sim.var("_shots_fired") == shots0 + 1
      and sim.ammo_total() == ammo0 - 1,
      "tiros=%d municao=%d" % (sim.var("_shots_fired"),
      sim.ammo_total()))
for _ in range(60):
    sim.run(0.1)
    w = sim.white(12, 158)
    if w > best[0]:
        best = (w, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    if sim.var("_kills") >= 1:
        break
# segue amostrando p/ a previa pegar a nuvem no tamanho maximo
for _ in range(25):
    sim.run(0.1)
    w = sim.white(12, 158)
    if w > best[0]:
        best = (w, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
check("explosao intercepta e pontua", sim.var("_kills") >= 1
      and sim.var("_score") >= 25,
      "abates=%d pontos=%d" % (sim.var("_kills"), sim.var("_score")))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 3)]
        return (b >> (7 - (x & 7))) & 1


save_images(Snap(), PPM)
print("preview.png atualizado")
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: fogo do joystick comeca (modo joystick)
sim2 = Sim()
sim2.run(2)
sim2.press(1, 0x20)                 # fogo / tecla 9
sim2.run(0.5)
check("fogo comeca no modo joystick",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_city_mask") == 0x3F)
x0, y0 = sim2.var("_cross_x"), sim2.var("_cross_y")
sim2.hold(1, 0x10, 0.6)             # joystick direita
check("joystick direita move a mira", sim2.var("_cross_x") >= x0 + 20,
      "cross_x %d -> %d" % (x0, sim2.var("_cross_x")))
sim2.hold(1, 0x02, 0.6)             # joystick cima
check("joystick cima move a mira", sim2.var("_cross_y") <= y0 - 20,
      "cross_y %d -> %d" % (y0, sim2.var("_cross_y")))
sim2.hold(1, 0x04, 0.6)             # joystick baixo (bit Q)
check("joystick baixo (Q) desce no modo joystick",
      sim2.var("_cross_y") >= y0 - 5,
      "cross_y -> %d" % sim2.var("_cross_y"))
sim2.press(1, 0x20, 0.15)           # fogo dispara
check("fogo do joystick dispara", sim2.var("_shots_fired") >= 1
      and sim2.ammo_total() == 29,
      "tiros=%d municao=%d" % (sim2.var("_shots_fired"),
      sim2.ammo_total()))
check("nao travou (halted=False)", not sim2.m.halted)

# ---------- cenario 3: todas as cidades caem -> fim -> titulo
sim3 = Sim()
sim3.run(2)
sim3.press(5, 0x02)
sim3.run(1)
sim3.poke("_score", 500)
poke_hold(sim3, {"_city_mask": 0}, 0.2)
sim3.run(3)
check("fim de jogo com painel", sim3.white(52, 128) > 500,
      str(sim3.white(52, 128)))
sim3.press(5, 0x02)
sim3.run(1)
check("fogo volta ao titulo", sim3.white(10, 80) > 2000,
      str(sim3.white(10, 80)))

# ---------- cenario 4: fim da onda -> bonus -> onda 2
sim4 = Sim()
sim4.run(2)
sim4.press(5, 0x02)
sim4.run(1)
poke_hold(sim4, {"_spawned": sim4.var("_wave_total")}, 0.2)
for _ in range(90):
    sim4.run(0.5)
    if sim4.var("_wave") >= 2:
        break
check("bonus de fim de onda avanca p/ onda 2",
      sim4.var("_wave") == 2 and sim4.ammo_total() == 30
      and sim4.var("_score") > 0,
      "onda=%d municao=%d pontos=%d cidades=%02x" % (
      sim4.var("_wave"), sim4.ammo_total(), sim4.var("_score"),
      sim4.var("_city_mask")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

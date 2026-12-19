#!/usr/bin/env python3
"""Smoke test do binario do BMX AIRMASTER num emulador Z80 generico.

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
  1. titulo -> M (teclado) -> rodada: segurar o fogo bombeia e
     faz stall no coping; soltar lanca o aereo; no ar, cima+fogo
     faz a combinacao SEM MAOS e segurar esquerda gira; pouso
     resolve (limpo ou queda); fim do tempo registra recorde,
     espelha o placar e volta ao titulo. Previews saem daqui.
  2. fogo do joystick comeca (modo joystick) e bombeia/stall.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "bmx"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/bmx-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_score", "_best_score", "_time_left",
             "_player_x", "_player_y", "_tricks", "_falls",
             "_air_state", "_speed_v", "_height_v", "_spin_v",
             "_combo_v", "_last_trick_pts",
             "_control_joystick_mode", "_ticks"):
    if name not in symbols:
        print("SMOKE TEST: FALHOU (sem simbolo", name,
              "no .map; rode ./build.sh)")
        sys.exit(1)



BIN = sys.argv[1] if len(sys.argv) > 1 else "california"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/california-screen.ppm"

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

    def press(self, line, mask, sec=0.4):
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

    def ev_score(self, i):
        addr = symbols["_ev_score"] + 2 * i
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def ev_done(self, i):
        return self.m.memory[symbols["_ev_done"] + i]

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


# ---------- cenario 1: titulo e rodada no teclado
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
check("titulo desenhado (ceu azul, parede amarela, chao verde)",
      sim.colors()[2] > 9000 and sim.colors()[1] > 900
      and sim.colors()[0] > 3000 and sim.colors()[3] > 200,
      str(sim.colors()))
best_t = [None, -1]
for _ in range(40):                     # captura com o blink inteiro
    sim.run(0.1)
    yel = sum(1 for yy in range(162, 170) for xx in range(128)
              if sim.pixel(xx, yy) == 1)
    if yel > best_t[1]:
        best_t[1] = yel
        best_t[0] = bytes(sim.m.memory[0x8000:0x8000 + 6144])


class SnapT:
    def pixel(self, x, y):
        b = best_t[0][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(SnapT(), "/tmp/bmx-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M: modo teclado
sim.run(3)                              # fundo + aviso da rodada
check("M comeca no modo teclado e a rodada roda",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1 and sim.var("_time_left") > 1500,
      "estado=%d tempo=%d" % (sim.var("_game_state"),
                              sim.var("_time_left")))
xs = set()


def capture_x(s):
    xs.add(s.var("_player_x"))


sim.hold(5, 0x02, 9, sample=capture_x)   # M segurado: bombeia/stall
check("segurar o fogo bombeia, sobe as paredes e faz stall",
      sim.varu("_score") > 0 and sim.var("_tricks") > 0
      and min(xs) < 30 and max(xs) > 98,
      "pts=%d manobras=%d xs=%d..%d" % (sim.varu("_score"),
      sim.var("_tricks"), min(xs), max(xs)))

# solta o fogo: o proximo encontro com a borda lanca o aereo;
# no ar, cima+fogo juntos fazem a combinacao (SEM MAOS)
air_seen = False
combo_pts = 0
max_height = 0
best = [None, -1]
for _ in range(240):
    sim.run(0.1)
    if sim.var("_air_state") == 1:
        air_seen = True
        max_height = max(max_height, sim.var("_height_v"))
        red = sum(1 for yy in range(14, 170) for xx in range(128)
                  if sim.pixel(xx, yy) == 3)
        if red > best[1] and sim.var("_player_y") < 90:
            best[1] = red
            best[0] = bytes(sim.m.memory[0x8000:0x8000 + 6144])
        if combo_pts < 500 and sim.var("_height_v") > 8:
            sim.pressed[1] = 0x04       # Q (cima no teclado)
            sim.pressed[5] = 0x02       # M (fogo) juntos
            sim.run(0.25)
            sim.pressed[1] = 0
            sim.pressed[5] = 0
            combo_pts = max(combo_pts, sim.var("_last_trick_pts"))
    if air_seen and combo_pts >= 500 and sim.var("_air_state") != 1:
        break
check("soltar o fogo na borda lanca o aereo com altura",
      air_seen and max_height > 10,
      "aereo=%s altura_max=%d" % (air_seen, max_height))
check("cima+fogo no ar faz combinacao pontuando pela altura",
      combo_pts >= 500,
      "ultima_manobra=%d pts combo=%d" % (combo_pts,
                                          sim.var("_combo_v")))
check("pouso resolve o aereo (limpo ou queda)",
      sim.var("_air_state") != 1,
      "estado_ar=%d quedas=%d pts=%d" % (sim.var("_air_state"),
      sim.var("_falls"), sim.varu("_score")))

# giro: bombeia de novo, solta e segura esquerda no ar
sim.hold(5, 0x02, 6)
spin_seen = 0
for _ in range(240):
    sim.run(0.1)
    if sim.var("_air_state") == 1 and sim.var("_height_v") > 8:
        sim.pressed[7] = 0x02           # O: segura e gira
        for _ in range(12):
            sim.run(0.1)
            spin_seen = max(spin_seen, sim.var("_spin_v"))
            if sim.var("_air_state") != 1:
                break
        sim.pressed[7] = 0
        if spin_seen >= 90:
            break
        sim.hold(5, 0x02, 3)            # bombeia para o proximo
check("segurar esquerda no ar gira a bicicleta",
      spin_seen >= 90, "giro=%d graus" % spin_seen)
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))


class Snap:
    def pixel(self, x, y):
        b = best[0][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


if best[0] is not None:
    save_images(Snap(), PPM)
else:
    save_images(sim, PPM)
print("preview.png atualizado")

pts1 = sim.varu("_score")
sim.poke("_time_left", 20)
sim.run(8)                              # fim + aviso + titulo
check("fim do tempo registra recorde e volta ao titulo",
      sim.var("_game_state") == 0
      and sim.varu("_best_score") >= pts1 and pts1 > 0,
      "pts=%d recorde=%d" % (pts1, sim.varu("_best_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, pts1 // 100),
      "MC_SCOREA=%d pts=%d" % (sim.m.memory[0x0123], pts1))

# ---------- cenario 2: joystick comeca e bombeia
sim2 = Sim()
sim2.run(4)
sim2.press(1, 0x20)                     # fogo: modo joystick
sim2.run(3)
check("fogo comeca no modo joystick e a rodada roda",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_game_state") == 1
      and sim2.var("_time_left") > 1500)
sim2.hold(1, 0x20, 9)                   # fogo segurado: stall
check("fogo do joystick bombeia e faz stall",
      sim2.varu("_score") > 0 and sim2.var("_tricks") > 0,
      "pts=%d manobras=%d" % (sim2.varu("_score"),
                              sim2.var("_tricks")))
check("nao travou (halted=False)", not sim2.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

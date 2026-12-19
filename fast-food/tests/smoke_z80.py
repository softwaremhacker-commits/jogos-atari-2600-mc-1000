#!/usr/bin/env python3
"""Smoke test do binario do FAST FOOD num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192, CSS=1). Variaveis do jogo sao lidas
da memoria pelos enderecos do .map do build (-m).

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
No modo teclado Q sobe e A desce; no modo joystick o bit Q e o
descer do joystick e o bit I e o subir.

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): Q/A/O/P movem a boca, comidas
     voam da direita, boca aberta forcada engole e pontua.
  2. boca fechada forcada: a comida rebate nos labios.
  3. picles roxo: com 5 no medidor BURP, engolir o sexto
     encerra o jogo e o medidor aparece cheio.
  4. cota da fase completa: bonus e fase 2.
  5. fogo do joystick comeca (modo joystick): direcoes movem a
     boca e P e ignorado.
  6. a boca abre e fecha sozinha.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "fast-food"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/fast-food-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_level", "_pickles", "_eaten", "_bounced",
             "_missed", "_foods_active", "_mouth_x", "_mouth_y",
             "_mouth_open", "_mouth_timer", "_quota",
             "_eaten_level", "_bonus_total", "_game_state",
             "_dbg_food_x", "_dbg_food_y", "_dbg_food_type",
             "_dbg_pickle_x", "_dbg_pickle_y",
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
    # CSS=1: buff, ciano, magenta (roxo do picles), laranja
    palette = [(245, 240, 220), (0, 200, 220),
               (200, 40, 200), (240, 140, 0)]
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
    sim.run(4)  # desenho do titulo leva ~2,5 s de CPU
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def follow(sim, seconds, target="food", until=None):
    """Alinha a boca com a comida (ou o picles) mais a esquerda,
    usando Q (sobe) e A (desce) da linha Y1."""
    steps = int(seconds / 0.05)
    for _ in range(steps):
        if until is not None and until(sim):
            break
        if target == "pickle":
            fy = sim.var("_dbg_pickle_y")
        else:
            fy = sim.var("_dbg_food_y")
        sim.pressed[1] = 0
        if fy >= 0:
            want = fy + 5               # centro da comida
            have = sim.var("_mouth_y") + 14
            if want < have - 2:
                sim.pressed[1] = 0x04   # Q sobe (teclado)
            elif want > have + 2:
                sim.pressed[1] = 0x01   # A desce
        sim.run(0.05)
    sim.pressed[1] = 0


# ---------- cenario 1: titulo, M comeca, mover, engolir
sim = Sim()
sim.run(4)  # desenho do titulo leva ~2,5 s de CPU
check("video CG6 CSS=1 (porta 0x80=0x9A)", sim.video_mode == 0x9A,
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
check("tela de titulo desenhada (fundo ciano + laranja + magenta)",
      sim.colors()[1] > 12000 and sim.colors()[3] > 300
      and sim.colors()[2] > 300,
      str(sim.colors()))
sim.run(0.23)  # fora do meio do desenho do prompt
save_images(sim, "/tmp/fast-food-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: fase 1, 0 picles, cota 12",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_pickles") == 0
      and sim.varu("_score") == 0 and sim.var("_game_state") == 1
      and sim.var("_quota") == 12,
      "fase=%d picles=%d pontos=%d cota=%d" % (sim.var("_level"),
      sim.var("_pickles"), sim.varu("_score"), sim.var("_quota")))
y0 = sim.var("_mouth_y")
sim.hold(1, 0x04, 0.6)                  # Q sobe
check("Q sobe a boca", sim.var("_mouth_y") <= y0 - 10,
      "mouth_y %d -> %d" % (y0, sim.var("_mouth_y")))
y0 = sim.var("_mouth_y")
sim.hold(1, 0x01, 0.6)                  # A desce
check("A desce a boca", sim.var("_mouth_y") >= y0 + 10,
      "mouth_y %d -> %d" % (y0, sim.var("_mouth_y")))
x0 = sim.var("_mouth_x")
sim.hold(0, 0x04, 0.5)                  # P direita
check("P move a boca para a direita",
      sim.var("_mouth_x") >= x0 + 8,
      "mouth_x %d -> %d" % (x0, sim.var("_mouth_x")))
x0 = sim.var("_mouth_x")
sim.hold(7, 0x02, 0.5)                  # O esquerda
check("O move a boca para a esquerda",
      sim.var("_mouth_x") <= x0 - 8,
      "mouth_x %d -> %d" % (x0, sim.var("_mouth_x")))
sim.run(1)
check("comidas voam da direita em varias alturas",
      sim.var("_foods_active") >= 1 and sim.var("_dbg_food_x") >= 0,
      "ativas=%d dbg_x=%d dbg_y=%d tipo=%d" % (
          sim.var("_foods_active"), sim.var("_dbg_food_x"),
          sim.var("_dbg_food_y"), sim.var("_dbg_food_type")))
# boca bem aberta forcada: alinhar e engolir
sim.poke("_mouth_open", 4)
sim.poke("_mouth_timer", 900)
follow(sim, 15, until=lambda s: s.var('_eaten') >= 1)
check("boca aberta engole comida e pontua",
      sim.var("_eaten") >= 1 and sim.varu("_score") >= 10,
      "engolidas=%d pontos=%d picles=%d" % (
          sim.var("_eaten"), sim.varu("_score"),
          sim.var("_pickles")))
check("placar espelhado no modo de jogo (pontos/10)",
      mem[0x123] == (sim.varu("_score") // 10) & 0xFF,
      "MC_SCOREA=%d pontos=%d" % (mem[0x123], sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: melhor quadro (mais comidas em voo, boca aberta)
sim.poke("_mouth_open", 4)
sim.poke("_mouth_timer", 900)
best = (0, None)
for _ in range(160):
    follow(sim, 0.05)
    # quadro completo tem mais pixels que um apanhado no meio
    # do apagamento/redesenho incremental
    score_frame = sim.colors()[3] + sim.colors()[2] + sim.colors()[0]
    if sim.var("_foods_active") >= 2 and score_frame > best[0]:
        best = (score_frame, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
if best[1] is None:
    best = (0, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# ---------- cenario 2: boca fechada rebate a comida
sim2 = start_keyboard()
sim2.poke("_mouth_open", 0)
sim2.poke("_mouth_timer", 900)
follow(sim2, 15, until=lambda s: s.var('_bounced') >= 1)
check("boca fechada rebate a comida nos labios",
      sim2.var("_bounced") >= 1 and sim2.var("_eaten") == 0
      and sim2.var("_pickles") == 0,
      "rebatidas=%d engolidas=%d picles=%d" % (
          sim2.var("_bounced"), sim2.var("_eaten"),
          sim2.var("_pickles")))

# ---------- cenario 3: sexto picles encerra, BURP cheio
sim3 = start_keyboard()
sim3.poke("_pickles", 5)
sim3.poke("_mouth_open", 4)
sim3.poke("_mouth_timer", 3000)
follow(sim3, 30, target="pickle",
       until=lambda s: s.var('_game_state') == 4)
check("engolir o sexto picles roxo encerra o jogo",
      sim3.var("_pickles") == 6 and sim3.var("_game_state") == 4,
      "picles=%d estado=%d engolidas=%d" % (
          sim3.var("_pickles"), sim3.var("_game_state"),
          sim3.var("_eaten")))
sim3.run(2)                             # tela de fim de jogo
burp_full = all(sim3.pixel(82 + i * 7 + 3, 9) == 2
                for i in range(6))
check("medidor BURP cheio (6 segmentos magenta) no fim",
      burp_full)

# ---------- cenario 4: cota completa da bonus e avanca a fase
sim4 = start_keyboard()
sim4.poke("_eaten_level", 11)           # cota da fase 1 = 12
sim4.poke("_mouth_open", 4)
sim4.poke("_mouth_timer", 1500)
follow(sim4, 25, until=lambda s: s.var('_level') == 2)
check("completar a cota da bonus e avanca para a fase 2",
      sim4.var("_level") == 2 and sim4.var("_bonus_total") >= 50
      and sim4.varu("_score") >= 50,
      "fase=%d bonus=%d pontos=%d" % (sim4.var("_level"),
      sim4.var("_bonus_total"), sim4.varu("_score")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(4)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_level") == 1 and sim5.var("_pickles") == 0)
y0 = sim5.var("_mouth_y")
sim5.hold(1, 0x02, 0.6)                 # joystick sobe (bit I)
check("joystick sobe a boca", sim5.var("_mouth_y") <= y0 - 10,
      "mouth_y %d -> %d" % (y0, sim5.var("_mouth_y")))
y0 = sim5.var("_mouth_y")
sim5.hold(1, 0x04, 0.6)                 # joystick desce (bit Q)
check("joystick desce a boca", sim5.var("_mouth_y") >= y0 + 10,
      "mouth_y %d -> %d" % (y0, sim5.var("_mouth_y")))
x0 = sim5.var("_mouth_x")
sim5.hold(1, 0x10, 0.5)                 # joystick direita
check("joystick direita move a boca",
      sim5.var("_mouth_x") >= x0 + 8,
      "mouth_x %d -> %d" % (x0, sim5.var("_mouth_x")))
x0 = sim5.var("_mouth_x")
sim5.hold(1, 0x08, 0.5)                 # joystick esquerda
check("joystick esquerda move a boca",
      sim5.var("_mouth_x") <= x0 - 8,
      "mouth_x %d -> %d" % (x0, sim5.var("_mouth_x")))
sim5.run(0.3)                           # assenta o quadro em curso
x0 = sim5.var("_mouth_x")
sim5.hold(0, 0x04, 0.6)                 # P ignorado no modo joystick
check("P ignorado no modo joystick",
      abs(sim5.var("_mouth_x") - x0) <= 1,
      "mouth_x %d -> %d" % (x0, sim5.var("_mouth_x")))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: a boca abre e fecha sozinha
sim6 = start_keyboard()
seen = set()
sim6.run(4, sample=lambda s: seen.add(s.var("_mouth_open")))
check("boca abre e fecha sozinha (viu fechada e bem aberta)",
      min(seen) <= 1 and max(seen) >= 3, str(sorted(seen)))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

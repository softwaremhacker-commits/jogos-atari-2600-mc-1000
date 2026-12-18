#!/usr/bin/env python3
"""Smoke test do binario do STAMPEDE num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): nivel 1, 0 perdidos; Q/A
     trocam de pista, O/P aceleram/freiam; boi entra pela
     direita fugindo para a esquerda e e lacado alinhando a
     pista atras dele e jogando o laco; previa de jogo.
  2. boi que escapa pela esquerda conta perdido; com 2
     perdidos, o terceiro encerra: fim de jogo e fogo volta
     ao titulo.
  3. caveira na pista derruba o cavalo (queda registrada).
  4. fogo do joystick comeca (modo joystick): baixo/cima
     trocam de pista, direita move, fogo joga o laco.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "stampede"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/stampede-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_horse_x", "_horse_lane", "_score", "_lost", "_level",
             "_caught", "_lasso_thrown", "_falls", "_steer_count",
             "_steer0_x", "_steer0_lane", "_skull_count",
             "_skull0_x", "_skull0_lane",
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


# ---------- cenario 1: titulo, teclado, pistas, laco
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
check("titulo desenhado (pasto verde, ceu azul, bois vermelhos)",
      sim.colors()[0] > 12000 and sim.colors()[2] > 1500
      and sim.colors()[3] > 300 and sim.colors()[1] > 800,
      str(sim.colors()))
save_images(sim, "/tmp/stampede-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: nivel 1, 0 perdidos, pista 1",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_lost") == 0
      and sim.var("_horse_lane") == 1 and sim.varu("_score") == 0,
      "nivel=%d perdidos=%d pista=%d" % (sim.var("_level"),
      sim.var("_lost"), sim.var("_horse_lane")))
sim.press(1, 0x04, 0.15)                # Q sobe de pista (teclado)
check("Q sobe para a pista 0", sim.var("_horse_lane") == 0,
      "pista=%d" % sim.var("_horse_lane"))
sim.press(1, 0x01, 0.15)                # A desce de pista
sim.press(1, 0x01, 0.15)
check("A desce para a pista 2", sim.var("_horse_lane") == 2,
      "pista=%d" % sim.var("_horse_lane"))
x0 = sim.var("_horse_x")
sim.hold(0, 0x04, 0.5)                  # P direita
check("P acelera o cavalo para a direita",
      sim.var("_horse_x") >= x0 + 8,
      "horse_x %d -> %d" % (x0, sim.var("_horse_x")))
x0 = sim.var("_horse_x")
sim.hold(7, 0x02, 0.5)                  # O esquerda
check("O avanca o cavalo para a esquerda",
      sim.var("_horse_x") <= x0 - 8,
      "horse_x %d -> %d" % (x0, sim.var("_horse_x")))
# boi entra pela direita e foge para a esquerda
for _ in range(40):
    if sim.var("_steer_count") > 0 and sim.var("_steer0_x") < 115:
        break
    sim.run(0.25)
sx0 = sim.var("_steer0_x")
sim.run(0.5)
check("boi foge para a esquerda (x diminui)",
      sim.var("_steer_count") > 0 and sim.var("_steer0_x") < sx0
      and 0 <= sim.var("_steer0_lane") <= 3,
      "pista=%d x %d -> %d" % (sim.var("_steer0_lane"), sx0,
      sim.var("_steer0_x")))


def align_behind(s):
    # cavalo atras do boi (a direita dele), na mesma pista
    if s.var("_steer0_x") > -100:
        s.poke("_horse_lane", s.var("_steer0_lane"))
        hx = s.var("_steer0_x") + 34
        s.poke("_horse_x", max(34, min(108, hx)))


caught0, score0 = sim.var("_caught"), sim.varu("_score")
best = (0, None)
for _ in range(30):
    sim.run(0.4, sample=align_behind)
    sim.press(5, 0x02, 0.15)           # M joga o laco
    frame_score = sim.colors()[3] + sim.colors()[1]
    if sim.var("_steer_count") >= 2 and frame_score > best[0]:
        best = (frame_score,
                bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    if sim.var("_caught") > caught0:
        break
check("laco pega o boi alinhado: lacados e pontos da fileira",
      sim.var("_caught") > caught0 and sim.varu("_score") > score0
      and sim.var("_lasso_thrown") >= 1,
      "lacados=%d pontos=%d lacos=%d" % (sim.var("_caught"),
      sim.varu("_score"), sim.var("_lasso_thrown")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (sim.m.memory[0x0123],
      sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


# previa: tela cheia capturada no inicio da varredura de
# entrada (quadro anterior completo, antes de apagar/desenhar
# o proximo); no meio do desenho incremental ela nao serve
lane_ys = [60, 92, 124, 156]
best = (0, None)
orig_output = sim.on_output


def snapshot_on_scan(port, value):
    global best
    if (port & 0xFF) == 0x60 and sim.ay_reg == 7 \
            and sim.var("_steer_count") >= 3 \
            and sim.m.memory[symbols["_fall_timer"]] == 0:
        hx = sim.var("_horse_x")
        hy = lane_ys[sim.var("_horse_lane")]
        horse_yellow = sum(
            1 for yy in range(hy - 18, min(176, hy + 12))
            for xx in range(max(0, hx - 18), min(128, hx + 16))
            if sim.pixel(xx, yy) == 1)
        if horse_yellow > 140:
            frame_score = sim.colors()[3] + horse_yellow
            if frame_score > best[0]:
                best = (frame_score,
                        bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    orig_output(port, value)


sim.m.set_output_callback(snapshot_on_scan)
for _ in range(40):
    sim.poke("_lost", 0)
    sim.m.memory[symbols["_invuln"]] = 0     # cavalo sempre visivel
    sim.run(0.25)                           # cavalo parado, rebanho passa
    if best[1] is not None and sim.var("_steer_count") >= 4:
        break
sim.m.set_output_callback(orig_output)
if best[1] is not None:
    save_images(Snap(), PPM)
else:
    save_images(sim, PPM)
print("preview.png atualizado")

# ---------- cenario 2: escape conta perdido; 3 encerram
sim2 = start_keyboard()
sim2.poke("_lost", 2)
for _ in range(80):
    if sim2.var("_lost") >= 3:
        break
    sim2.run(0.5)
check("boi que escapa pela esquerda e o 3o perdido",
      sim2.var("_lost") >= 3, "perdidos=%d" % sim2.var("_lost"))
def over_box(s):
    return (s.pixel(14, 52) == 0 and s.pixel(20, 58) == 2
            and s.pixel(108, 58) == 2 and s.pixel(20, 130) == 2
            and s.pixel(108, 130) == 2)


for _ in range(80):                     # aviso + tela de fim
    if over_box(sim2):
        break
    sim2.run(0.25)
check("fim de jogo desenhado (caixa verde sobre o pasto)",
      over_box(sim2),
      str(sim2.colors()))
sim2.run(2.0)                           # desenho da caixa termina
sim2.press(5, 0x02)                     # M volta ao titulo
sim2.run(3.5)
check("fogo volta ao titulo (nivel/perdidos de apresentacao)",
      sim2.var("_level") == 1 and sim2.var("_lost") == 0
      and sim2.colors()[0] > 12000,
      "nivel=%d perdidos=%d" % (sim2.var("_level"),
      sim2.var("_lost")))

# ---------- cenario 3: caveira derruba o cavalo
sim3 = start_keyboard()
for _ in range(120):
    sim3.poke("_lost", 0)               # nao encerrar por escape
    if sim3.var("_skull_count") > 0 and sim3.var("_skull0_x") < 110:
        break
    sim3.run(0.5)
check("caveira surge no chao vindo da direita",
      sim3.var("_skull_count") > 0,
      "caveiras=%d x=%d pista=%d" % (sim3.var("_skull_count"),
      sim3.var("_skull0_x"), sim3.var("_skull0_lane")))


def align_skull(s):
    s.poke("_lost", 0)
    if s.var("_skull0_x") > -100:
        s.poke("_horse_lane", s.var("_skull0_lane"))
        s.poke("_horse_x",
               max(34, min(108, s.var("_skull0_x"))))


for _ in range(40):
    if sim3.var("_falls") > 0:
        break
    sim3.run(0.3, sample=align_skull)
check("caveira na pista derruba o cavalo",
      sim3.var("_falls") >= 1, "quedas=%d" % sim3.var("_falls"))

# ---------- cenario 4: fogo do joystick comeca (modo joystick)
sim4 = Sim()
sim4.run(4)
sim4.press(1, 0x20)                     # fogo / tecla 9
sim4.run(0.5)
check("fogo comeca no modo joystick",
      sim4.var("_control_joystick_mode") == 1
      and sim4.var("_level") == 1 and sim4.var("_horse_lane") == 1)
sim4.press(1, 0x04, 0.15)               # joystick baixo
check("joystick baixo desce de pista",
      sim4.var("_horse_lane") == 2,
      "pista=%d" % sim4.var("_horse_lane"))
sim4.press(1, 0x02, 0.15)               # joystick cima
check("joystick cima sobe de pista",
      sim4.var("_horse_lane") == 1,
      "pista=%d" % sim4.var("_horse_lane"))
x0 = sim4.var("_horse_x")
sim4.hold(1, 0x10, 0.5)                 # joystick direita
check("joystick direita move o cavalo",
      sim4.var("_horse_x") >= x0 + 8,
      "horse_x %d -> %d" % (x0, sim4.var("_horse_x")))
sim4.press(1, 0x20, 0.2)                # fogo joga o laco
check("fogo do joystick joga o laco",
      sim4.var("_lasso_thrown") >= 1,
      "lacos=%d" % sim4.var("_lasso_thrown"))
check("nao travou (halted=False)", not sim4.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

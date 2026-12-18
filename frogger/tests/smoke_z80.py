#!/usr/bin/env python3
"""Smoke test do binario do FROGGER num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): pulos O/P/Q/A e pontos de avanco.
  2. atropelo: sapo parado na pista morre e perde vida.
  3. rio: tronco carrega o sapo; sem apoio, afoga.
  4. tartarugas carregam; grupo que mergulha submerge.
  5. casa com mosca pontua bonus; jacare na casa mata;
     completar as 5 casas sobe de fase.
  6. tempo esgotado mata.
  7. fogo do joystick comeca (modo joystick): 4 direcoes pulam.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "frogger"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/frogger-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_frog_x", "_frog_x16", "_frog_row", "_score", "_lives",
             "_level", "_homes_mask", "_homes_filled", "_time_left",
             "_deaths", "_hops_count", "_frog_state", "_fly_home",
             "_gator_home", "_turtle_submerged", "_lane_off",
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

    def poke_lane(self, row, value):
        addr = symbols["_lane_off"] + row * 2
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


def poke_hold(sim, values, sec=0.25, lanes=None):
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
        for row, value in (lanes or {}).items():
            s.poke_lane(row, value)
    sim.run(sec, sample=sample)


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def frog_at(sim, row, x, lanes=None, extra=None, sec=0.25):
    values = {"_frog_row": row, "_frog_x": x, "_frog_x16": x * 16}
    values.update(extra or {})
    poke_hold(sim, values, sec, lanes=lanes)


# ---------- cenario 1: titulo, M comeca, pulos no teclado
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
check("tela de titulo desenhada (rio azul, margem verde, pista vermelha)",
      sim.colors()[2] > 4000 and sim.colors()[0] > 2000
      and sim.colors()[3] > 1500 and sim.colors()[1] > 500,
      str(sim.colors()))
save_images(sim, "/tmp/frogger-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: 0 pts, 3 vidas, fase 1, margem",
      sim.var("_control_joystick_mode") == 0
      and sim.varu("_score") == 0 and sim.var("_lives") == 3
      and sim.var("_level") == 1 and sim.var("_frog_row") == 12
      and sim.var("_frog_x") == 59
      and 1200 <= sim.var("_time_left") <= 1350,
      "pontos=%d vidas=%d fase=%d linha=%d x=%d tempo=%d" % (
          sim.varu("_score"), sim.var("_lives"), sim.var("_level"),
          sim.var("_frog_row"), sim.var("_frog_x"),
          sim.var("_time_left")))
check("cena CG6 desenhada (verde + amarelo + azul + vermelho)",
      sim.colors()[0] > 2500 and sim.colors()[1] > 1000
      and sim.colors()[2] > 3000 and sim.colors()[3] > 3000,
      str(sim.colors()))
sim.press(0, 0x04, 0.2)                 # P direita
check("P pula para a direita", sim.var("_frog_x") == 67,
      "x=%d" % sim.var("_frog_x"))
sim.press(7, 0x02, 0.2)                 # O esquerda
check("O pula para a esquerda", sim.var("_frog_x") == 59,
      "x=%d" % sim.var("_frog_x"))
sim.press(1, 0x04, 0.2)                 # Q sobe (modo teclado)
check("Q pula para cima e avanco pontua 10",
      sim.var("_frog_row") == 11 and sim.varu("_score") == 10,
      "linha=%d pontos=%d" % (sim.var("_frog_row"), sim.varu("_score")))
check("placar espelhado no modo de jogo (0x0123/0x0124)",
      mem[0x123] == 10 and mem[0x124] == 0,
      "%d/%d" % (mem[0x123], mem[0x124]))
sim.press(1, 0x01, 0.2)                 # A desce
check("A pula para baixo de volta a margem",
      sim.var("_frog_row") == 12 and sim.var("_lives") == 3,
      "linha=%d vidas=%d" % (sim.var("_frog_row"), sim.var("_lives")))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: sapo na faixa central, cena completa
frog_at(sim, 6, 59)
sim.run(0.4)
save_images(sim, PPM, "preview.png")
print("preview.png atualizado")

# ---------- cenario 2: atropelo na pista
sim2 = start_keyboard()
frog_at(sim2, 11, 59)
for _ in range(28):
    if sim2.var("_deaths") >= 1:
        break
    sim2.run(0.25)
sim2.run(2)
check("carro atropela sapo parado na pista e perde vida",
      sim2.var("_deaths") >= 1 and sim2.var("_lives") == 2
      and sim2.var("_frog_row") == 12,
      "mortes=%d vidas=%d linha=%d" % (sim2.var("_deaths"),
      sim2.var("_lives"), sim2.var("_frog_row")))

# ---------- cenario 3: tronco carrega; sem apoio afoga
sim3 = start_keyboard()
# faixa 3: troncos de 32 a cada 56; offset 0 -> troncos em
# x=-32, 24, 80. Sapo em x=30 esta sobre o tronco do meio.
frog_at(sim3, 3, 30, lanes={3: 0})
sim3.run(1)
check("tronco carrega o sapo rio abaixo",
      sim3.var("_frog_x") >= 38 and sim3.var("_frog_row") == 3
      and sim3.var("_lives") == 3,
      "x=%d linha=%d vidas=%d" % (sim3.var("_frog_x"),
      sim3.var("_frog_row"), sim3.var("_lives")))
# sapo em x=64 cai no vao entre os troncos (56..80)
frog_at(sim3, 3, 64, lanes={3: 0}, sec=0.3)
sim3.run(2)
check("cair na agua sem apoio afoga e perde vida",
      sim3.var("_deaths") >= 1 and sim3.var("_lives") == 2,
      "mortes=%d vidas=%d" % (sim3.var("_deaths"), sim3.var("_lives")))

# ---------- cenario 4: tartarugas carregam e mergulham
sim4 = start_keyboard()
# faixa 4: tartarugas de 24 a cada 56, para a esquerda;
# offset 32px -> grupos em x=0, 56, 112. Sapo em x=59 apoiado.
frog_at(sim4, 4, 59, lanes={4: 32 * 16})
sim4.run(1)
check("tartarugas carregam o sapo para a esquerda",
      sim4.var("_frog_x") <= 50 and sim4.var("_lives") == 3,
      "x=%d vidas=%d" % (sim4.var("_frog_x"), sim4.var("_lives")))
seen_submerged = False
for _ in range(44):
    if sim4.var("_turtle_submerged") > 0:
        seen_submerged = True
        break
    sim4.run(0.25)
check("grupo de tartarugas mergulha e submerge", seen_submerged,
      "submersos=%d" % sim4.var("_turtle_submerged"))

# ---------- cenario 5: casa com mosca, jacare, completar fase
sim5 = start_keyboard()
# faixa 1: troncos de 44 a cada 80; offset 60px -> x=28, 108.
# Sapo em x=59 apoiado, alinhado com a casa do meio (2).
frog_at(sim5, 1, 59, lanes={1: 60 * 16}, extra={"_fly_home": 2})
sim5.press(1, 0x04, 0.2)                # Q entra na casa
sim5.run(0.5)
check("casa com mosca preenche e pontua bonus (>=250)",
      sim5.var("_homes_filled") == 1 and sim5.varu("_score") >= 250
      and sim5.var("_frog_row") == 12 and sim5.var("_lives") == 3,
      "casas=%d pontos=%d linha=%d" % (sim5.var("_homes_filled"),
      sim5.varu("_score"), sim5.var("_frog_row")))
frog_at(sim5, 1, 59, lanes={1: 60 * 16},
        extra={"_gator_home": 2, "_fly_home": -1})
sim5.press(1, 0x04, 0.2)                # Q entra na casa do jacare
sim5.run(2)
check("jacare na casa mata quem entra",
      sim5.var("_deaths") >= 1 and sim5.var("_lives") == 2
      and sim5.var("_homes_filled") == 1,
      "mortes=%d vidas=%d casas=%d" % (sim5.var("_deaths"),
      sim5.var("_lives"), sim5.var("_homes_filled")))

sim5b = start_keyboard()
frog_at(sim5b, 1, 59, lanes={1: 60 * 16},
        extra={"_homes_mask": 0x1B, "_homes_filled": 4,
               "_fly_home": -1, "_gator_home": -1})
sim5b.press(1, 0x04, 0.2)               # quinta casa
sim5b.run(0.5)
check("completar as 5 casas sobe de fase e limpa as casas",
      sim5b.var("_level") == 2 and sim5b.var("_homes_filled") == 0
      and sim5b.varu("_score") >= 1000,
      "fase=%d casas=%d pontos=%d" % (sim5b.var("_level"),
      sim5b.var("_homes_filled"), sim5b.varu("_score")))

# ---------- cenario 6: tempo esgotado
sim6 = start_keyboard()
poke_hold(sim6, {"_time_left": 15}, 0.2)
sim6.run(3.5)
check("tempo esgotado mata e perde vida",
      sim6.var("_deaths") >= 1 and sim6.var("_lives") == 2,
      "mortes=%d vidas=%d" % (sim6.var("_deaths"), sim6.var("_lives")))

# ---------- cenario 7: fogo do joystick comeca (modo joystick)
sim7 = Sim()
sim7.run(2)
sim7.press(1, 0x20)                     # fogo / tecla 9
sim7.run(0.5)
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var("_lives") == 3 and sim7.var("_frog_row") == 12)
sim7.press(1, 0x10, 0.2)                # joystick direita
check("joystick direita pula", sim7.var("_frog_x") == 67,
      "x=%d" % sim7.var("_frog_x"))
sim7.press(1, 0x08, 0.2)                # joystick esquerda
check("joystick esquerda pula", sim7.var("_frog_x") == 59,
      "x=%d" % sim7.var("_frog_x"))
sim7.press(1, 0x02, 0.2)                # joystick cima
check("joystick cima pula para a pista",
      sim7.var("_frog_row") == 11,
      "linha=%d" % sim7.var("_frog_row"))
sim7.press(1, 0x04, 0.2)                # joystick baixo (bit Q)
check("joystick baixo (bit Q) pula de volta",
      sim7.var("_frog_row") == 12 and sim7.var("_lives") == 3,
      "linha=%d vidas=%d" % (sim7.var("_frog_row"), sim7.var("_lives")))
check("sem violacao de direcao do AY no jogo",
      sim7.direction_violations == 0, str(sim7.direction_violations))
check("nao travou (halted=False)", not sim7.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

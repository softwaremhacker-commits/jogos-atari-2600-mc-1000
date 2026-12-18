#!/usr/bin/env python3
"""Smoke test do binario do Pitfall II num emulador Z80 generico.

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

Cenarios:
  1. titulo -> M comeca (teclado): placar descendo, P corre,
     M pula, O volta, Q/A sobe e desce a escada da superficie.
  2. cai para a tela do rio (poke de transicao): nada com Q/A.
  3. tela do balao: pega o balao e sobe com ele.
  4. cruz vermelha vira ponto de retorno; morcego atinge,
     perde 500 pontos e volta a cruz; tesouro soma pontos;
     completar 8 tesouros (poke em 7) avanca a expedicao.
  5. previa do jogo capturada na tela do rio.
  6. fogo do joystick comeca (modo joystick): direita corre,
     fogo pula, esquerda volta, baixo desce a escada.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "pitfall2"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/pitfall2-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_harry_x", "_harry_y", "_screen_no", "_score",
             "_treasures_found", "_checkpoint_screen", "_hits",
             "_jumps", "_swimming", "_on_balloon", "_balloon_x",
             "_balloon_y", "_expedition", "_control_joystick_mode",
             "_map_off", "_ticks"):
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

    def poke_all(self, values):
        for name, value in values.items():
            self.poke(name, value)

    def goto_screen(self, scr, x):
        """Forca a transicao para a tela scr caindo pela abertura
        da tela anterior (enter_screen de verdade, com desenho)."""
        self.poke_all({"_screen_no": scr - 1, "_map_off": (scr - 1) * 44,
                       "_harry_x": x, "_harry_y": 180,
                       "_on_balloon": 0, "_swimming": 0})
        self.run(0.4)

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


def poke_hold(sim, values, sec=0.35):
    """Mantem os pokes por um tempo: o poke pode cair no meio de
    um quadro, com o jogo ja tendo lido a entrada antiga."""
    def sample(s):
        s.poke_all(values)
    sim.run(sec, sample=sample)


checks = []


def check(name, ok, detail=""):
    checks.append(ok)
    print(("OK  " if ok else "FALHA"), name, detail)


# ---------- cenario 1: titulo, M comeca, correr/pular/escada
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
check("tela de titulo desenhada", sim.colors()[0] > 1000, str(sim.colors()))
for _ in range(40):                 # espera o prompt piscando aceso
    if sum(1 for x in range(128) for y in range(182, 190)
           if sim.pixel(x, y) == 1) > 40:
        break
    sim.run(0.05)
sim.run(0.15)                       # termina de desenhar o prompt
save_images(sim, "/tmp/pitfall2-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_screen_no") == 0
      and sim.var("_treasures_found") == 0
      and sim.var("_expedition") == 1
      and 4900 < sim.var("_score") <= 5000,
      "tela=%d pontos=%d" % (sim.var("_screen_no"), sim.var("_score")))
check("superficie CG6 desenhada (rocha verde + ceu azul + sol)",
      sim.colors()[0] > 1500 and sim.colors()[2] > 8000
      and sim.colors()[1] > 200, str(sim.colors()))
score0 = sim.var("_score")
sim.run(2)
check("placar desce com o tempo", sim.var("_score") <= score0 - 2,
      "pontos %d -> %d" % (score0, sim.var("_score")))
x0 = sim.var("_harry_x")
sim.hold(0, 0x04, 0.7)              # P direita
check("P corre para a direita", sim.var("_harry_x") >= x0 + 10,
      "harry_x %d -> %d" % (x0, sim.var("_harry_x")))
sim.run(0.3)
y_ground = sim.var("_harry_y")
min_y = [y_ground]
sim.pressed[5] = 0x02               # M pula
sim.run(0.5, sample=lambda s: min_y.__setitem__(
    0, min(min_y[0], s.var("_harry_y"))))
sim.pressed[5] = 0
sim.run(0.8)
check("M pula (sobe e volta ao chao)",
      sim.var("_jumps") >= 1 and min_y[0] <= y_ground - 8
      and abs(sim.var("_harry_y") - y_ground) <= 2,
      "pulos=%d y %d -> min %d -> %d" % (sim.var("_jumps"),
      y_ground, min_y[0], sim.var("_harry_y")))
x1 = sim.var("_harry_x")
sim.hold(7, 0x02, 0.5)              # O esquerda
check("O corre para a esquerda", sim.var("_harry_x") <= x1 - 8,
      "harry_x %d -> %d" % (x1, sim.var("_harry_x")))

# escada da superficie (coluna 9, x=72): poke no poco e sobe/desce
poke_hold(sim, {"_harry_x": 70, "_harry_y": 150})
y_ladder = sim.var("_harry_y")
sim.hold(1, 0x04, 0.9)              # Q sobe a escada
check("Q sobe a escada", sim.var("_harry_y") <= y_ladder - 12,
      "harry_y %d -> %d" % (y_ladder, sim.var("_harry_y")))
y_top = sim.var("_harry_y")
sim.hold(1, 0x01, 0.6)              # A desce a escada
check("A desce a escada", sim.var("_harry_y") >= y_top + 12,
      "harry_y %d -> %d" % (y_top, sim.var("_harry_y")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: rio subterraneo (tela 4), nadar
sim.goto_screen(3, 88)              # cai na tela do rio
sim.run(3.0)                        # cai na agua
check("cai na tela do rio e esta nadando",
      sim.var("_screen_no") == 3 and sim.var("_swimming") == 1,
      "tela=%d nadando=%d harry=(%d,%d)" % (sim.var("_screen_no"),
      sim.var("_swimming"), sim.var("_harry_x"), sim.var("_harry_y")))
check("agua azul desenhada", sim.colors()[2] > 10000, str(sim.colors()))
y_swim = sim.var("_harry_y")
sim.hold(1, 0x04, 0.8)              # Q nada para cima
check("Q nada para cima", sim.var("_harry_y") <= y_swim - 6,
      "harry_y %d -> %d" % (y_swim, sim.var("_harry_y")))
y_up = sim.var("_harry_y")
sim.hold(1, 0x01, 0.8)              # A mergulha
check("A mergulha", sim.var("_harry_y") >= y_up + 6,
      "harry_y %d -> %d" % (y_up, sim.var("_harry_y")))
x_swim = sim.var("_harry_x")
sim.hold(7, 0x02, 0.8)              # O nada para a esquerda
check("O nada para a esquerda", sim.var("_harry_x") <= x_swim - 6,
      "harry_x %d -> %d" % (x_swim, sim.var("_harry_x")))

# ---------- cenario 3: balao (tela 5)
sim.goto_screen(4, 40)
sim.run(0.8)
check("tela do balao", sim.var("_screen_no") == 4,
      "tela=%d balao=(%d,%d)" % (sim.var("_screen_no"),
      sim.var("_balloon_x"), sim.var("_balloon_y")))
for _ in range(60):                 # espera o balao na faixa boa
    if 90 <= sim.var("_balloon_y") <= 130:
        break
    sim.run(0.1)
for _ in range(40):                 # poke no cesto ate pegar
    if sim.var("_on_balloon"):
        break
    sim.poke_all({"_harry_x": sim.var("_balloon_x") + 1,
                  "_harry_y": sim.var("_balloon_y") + 18})
    sim.run(0.05)
check("pega o balao", sim.var("_on_balloon") == 1,
      "no_balao=%d" % sim.var("_on_balloon"))
y_balloon = sim.var("_harry_y")
sim.run(0.8)
check("balao sobe com Harry",
      sim.var("_screen_no") == 3 or sim.var("_harry_y") <= y_balloon - 8,
      "harry_y %d -> %d tela=%d" % (y_balloon, sim.var("_harry_y"),
      sim.var("_screen_no")))

# ---------- cenario 4: cruz, acerto, tesouro, expedicao
sim.goto_screen(1, 72)              # tela 2, cai no piso da cruz
sim.run(0.8)
sim.hold(7, 0x02, 1.8)              # anda ate a cruz (x=40)
check("cruz vermelha vira ponto de retorno",
      sim.var("_checkpoint_screen") == 1,
      "checkpoint tela=%d tela=%d acertos=%d harry=(%d,%d)" % (
      sim.var("_checkpoint_screen"), sim.var("_screen_no"),
      sim.var("_hits"), sim.var("_harry_x"), sim.var("_harry_y")))
score_before = sim.var("_score")
for _ in range(60):                 # paira no caminho do morcego
    if sim.var("_hits") >= 1:
        break
    sim.poke_all({"_harry_x": 88, "_harry_y": 58})
    sim.run(0.05)
sim.run(1.8)                        # pausa do acerto + retorno
check("atingido: perde 500 e volta a cruz, sem perder vida",
      sim.var("_hits") >= 1
      and sim.var("_score") <= score_before - 400
      and sim.var("_screen_no") == 1
      and abs(sim.var("_harry_x") - 41) <= 8,
      "acertos=%d pontos %d -> %d harry=(%d,%d)" % (sim.var("_hits"),
      score_before, sim.var("_score"), sim.var("_harry_x"),
      sim.var("_harry_y")))
score_before = sim.var("_score")
poke_hold(sim, {"_harry_x": 40, "_harry_y": 40})  # tesouro tela 2
sim.run(0.5)
check("tesouro soma pontos",
      sim.var("_treasures_found") >= 1
      and sim.var("_score") >= score_before + 400,
      "tesouros=%d pontos %d -> %d" % (sim.var("_treasures_found"),
      score_before, sim.var("_score")))
sim.goto_screen(2, 24)              # tela 3
sim.run(0.8)
sim.poke("_treasures_found", 7)
poke_hold(sim, {"_harry_x": 64, "_harry_y": 40,
                "_treasures_found": 7})          # ultimo tesouro
sim.run(4)                          # bonus + nova expedicao
check("8 tesouros avancam a expedicao",
      sim.var("_expedition") == 2 and sim.var("_treasures_found") == 0
      and sim.var("_screen_no") == 0,
      "exped=%d tesouros=%d tela=%d" % (sim.var("_expedition"),
      sim.var("_treasures_found"), sim.var("_screen_no")))

# ---------- cenario 5: previa na tela do rio
sim_p = Sim()
sim_p.run(2)
sim_p.press(5, 0x02)
sim_p.run(0.5)
sim_p.goto_screen(3, 88)
sim_p.run(0.8)
poke_hold(sim_p, {"_harry_x": 44, "_harry_y": 82})  # plataforma cruz
best = (0, None)
for _ in range(60):
    sim_p.run(0.02)
    harry_red = sum(1 for x in range(44, 56) for y in range(80, 98)
                    if sim_p.pixel(x, y) == 3)
    red = sim_p.colors()[3]
    if harry_red > 15 and red > best[0]:
        best = (red, bytes(sim_p.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
check("previa da tela do rio capturada", best[0] > 60,
      "pixels vermelhos=%d" % best[0])

# ---------- cenario 6: fogo do joystick comeca (modo joystick)
sim4 = Sim()
sim4.run(2)
sim4.press(1, 0x20)                 # fogo / tecla 9
sim4.run(0.5)
check("fogo comeca no modo joystick",
      sim4.var("_control_joystick_mode") == 1
      and sim4.var("_screen_no") == 0)
x0 = sim4.var("_harry_x")
sim4.hold(1, 0x10, 0.7)             # joystick direita
check("joystick direita corre", sim4.var("_harry_x") >= x0 + 10,
      "harry_x %d -> %d" % (x0, sim4.var("_harry_x")))
sim4.run(0.3)
sim4.press(1, 0x20, 0.2)            # fogo pula
sim4.run(0.8)
check("joystick fogo pula", sim4.var("_jumps") >= 1,
      "pulos=%d" % sim4.var("_jumps"))
x1 = sim4.var("_harry_x")
sim4.hold(1, 0x08, 0.5)             # joystick esquerda
check("joystick esquerda corre", sim4.var("_harry_x") <= x1 - 8,
      "harry_x %d -> %d" % (x1, sim4.var("_harry_x")))
poke_hold(sim4, {"_harry_x": 70, "_harry_y": 130})
y_ladder = sim4.var("_harry_y")
sim4.hold(1, 0x04, 0.4)             # joystick baixo (bit Q)
check("joystick baixo desce a escada no modo joystick",
      sim4.var("_harry_y") >= y_ladder + 10,
      "harry_y %d -> %d" % (y_ladder, sim4.var("_harry_y")))
check("nao travou (halted=False)", not sim4.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

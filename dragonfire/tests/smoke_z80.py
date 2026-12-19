#!/usr/bin/env python3
"""Smoke test do binario do DRAGONFIRE num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): ponte, nivel 1, 8 tesouros,
     P/O andam, Q pula, A abaixa, dragao cospe bola de fogo;
     previa da ponte.
  2. chegar a porta entra no castelo (sala, +200); na sala Q/P
     sobem e andam.
  3. pegar os 8 tesouros abre a porta; sair avanca ao nivel 2
     de volta a ponte, com placar espelhado.
  4. fogo do joystick comeca (modo joystick): direita anda,
     fogo pula, baixo abaixa.
  5. bola de fogo acertando com 1 vida: fim de jogo e fogo
     volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "dragonfire"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/dragonfire-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_prince_x", "_prince_y", "_score", "_lives",
             "_level", "_phase", "_treasures_left", "_collected",
             "_balls_count", "_balls_spawned", "_ball0_x",
             "_ball0_y", "_ducking", "_jumping", "_door_open",
             "_dragon_x", "_dragon_y",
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


# ---------- cenario 1: titulo, teclado, andar, pular, abaixar, fogo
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
check("titulo desenhado (ceu azul, castelo amarelo, dragao vermelho)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 1500
      and sim.colors()[3] > 300 and sim.colors()[0] > 1000,
      str(sim.colors()))
save_images(sim, "/tmp/dragonfire-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: ponte, nivel 1, 3 vidas, 8 tesouros",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_phase") == 0 and sim.var("_level") == 1
      and sim.var("_lives") == 3 and sim.var("_treasures_left") == 8
      and sim.varu("_score") == 0,
      "fase=%d nivel=%d vidas=%d tesouros=%d" % (sim.var("_phase"),
      sim.var("_level"), sim.var("_lives"),
      sim.var("_treasures_left")))
x0 = sim.var("_prince_x")
sim.hold(0, 0x04, 0.5)                  # P direita
check("P anda para a direita na ponte", sim.var("_prince_x") >= x0 + 12,
      "prince_x %d -> %d" % (x0, sim.var("_prince_x")))
x0 = sim.var("_prince_x")
sim.hold(7, 0x02, 0.5)                  # O esquerda
check("O anda para a esquerda na ponte", sim.var("_prince_x") <= x0 - 12,
      "prince_x %d -> %d" % (x0, sim.var("_prince_x")))
seen = {"min_y": 999, "jump": 0, "duck": 0}


def watch(s):
    seen["min_y"] = min(seen["min_y"], s.var("_prince_y"))
    seen["jump"] = max(seen["jump"], s.var("_jumping"))
    seen["duck"] = max(seen["duck"], s.var("_ducking"))


sim.hold(1, 0x01, 0.5, sample=watch)    # A abaixa
check("A abaixa sob a bola alta", seen["duck"] == 1,
      "ducking=%d vidas=%d" % (seen["duck"], sim.var("_lives")))
sim.run(0.3)
sim.hold(1, 0x04, 0.5, sample=watch)    # Q pula (modo teclado)
sim.run(1.2)
check("Q pula (sobe e pousa na ponte)",
      seen["jump"] == 1 and seen["min_y"] <= 136 - 12
      and sim.var("_prince_y") == 136,
      "min_y=%d y=%d" % (seen["min_y"], sim.var("_prince_y")))
# previa: principe no meio da ponte com bola de fogo em voo
sim.poke("_prince_x", 40)
best = (0, None)
for _ in range(60):
    sim.run(0.12)
    if (sim.var("_balls_count") > 0 and sim.var("_lives") == 3
            and 15 < sim.var("_ball0_x") < 80):
        prince_green = sum(1 for yy in range(132, 152)
                           for xx in range(30, 56)
                           if sim.pixel(xx, yy) == 0)
        frame_score = sim.colors()[3] + prince_green * 20
        if frame_score > best[0]:
            best = (frame_score,
                    bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    if best[1] is not None and sim.var("_balls_spawned") >= 2:
        break
check("dragao cospe bolas de fogo na ponte",
      sim.var("_balls_spawned") >= 1,
      "bolas cuspidas=%d em voo=%d" % (sim.var("_balls_spawned"),
      sim.var("_balls_count")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


if best[1] is not None:
    save_images(Snap(), PPM)
else:
    save_images(sim, PPM)
print("preview.png atualizado")

# ---------- cenario 2: entrar no castelo e andar na sala
sim2 = start_keyboard()
sim2.poke("_prince_x", 98)
sim2.hold(0, 0x04, 0.5)                 # P ate a porta
sim2.run(1.2)                           # desenho da sala
check("chegar a porta entra na sala do tesouro (+200)",
      sim2.var("_phase") == 1 and sim2.varu("_score") >= 200
      and sim2.var("_treasures_left") >= 7,
      "fase=%d pontos=%d" % (sim2.var("_phase"), sim2.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim2.m.memory[0x0123] == min(255, sim2.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d hud=%s page=%s" % (sim2.m.memory[0x0123],
      sim2.varu("_score"), sim2.var("_hud_score") if "_hud_score" in symbols else "?",
      list(sim2.m.memory[0x120:0x128])))
y0 = sim2.var("_prince_y")
sim2.hold(1, 0x04, 0.6)                 # Q sobe na sala
check("na sala, cima sobe pelas plataformas",
      sim2.var("_prince_y") <= y0 - 12,
      "prince_y %d -> %d" % (y0, sim2.var("_prince_y")))
x0 = sim2.var("_prince_x")
sim2.hold(0, 0x04, 0.5)                 # P direita na sala
check("na sala, P anda para a direita", sim2.var("_prince_x") >= x0 + 10,
      "prince_x %d -> %d" % (x0, sim2.var("_prince_x")))

# ---------- cenario 3: 8 tesouros, porta aberta, nivel 2
sim3 = start_keyboard()
sim3.poke("_prince_x", 98)
sim3.hold(0, 0x04, 0.5)
sim3.run(0.2)
treasures = [(20, 50), (52, 50), (84, 50), (28, 94),
             (60, 94), (92, 94), (14, 156), (106, 156)]
for tx, ty in treasures:
    sim3.poke("_prince_x", tx)
    sim3.poke("_prince_y", ty)
    sim3.run(0.25)
check("pegar os 8 tesouros abre a porta e pontua",
      sim3.var("_treasures_left") == 0 and sim3.var("_collected") == 8
      and sim3.var("_door_open") == 1
      and sim3.varu("_score") >= 1000,
      "faltam=%d pegos=%d porta=%d pontos=%d" % (
      sim3.var("_treasures_left"), sim3.var("_collected"),
      sim3.var("_door_open"), sim3.varu("_score")))
sim3.poke("_prince_x", 108)
sim3.poke("_prince_y", 36)
sim3.run(0.5)
check("sair pela porta avanca ao nivel 2, de volta a ponte",
      sim3.var("_level") == 2 and sim3.var("_phase") == 0
      and sim3.var("_treasures_left") == 8
      and sim3.varu("_score") >= 1500,
      "nivel=%d fase=%d pontos=%d" % (sim3.var("_level"),
      sim3.var("_phase"), sim3.varu("_score")))

# ---------- cenario 4: fogo do joystick comeca (modo joystick)
sim4 = Sim()
sim4.run(4)
sim4.press(1, 0x20)                     # fogo / tecla 9
sim4.run(0.5)
check("fogo comeca no modo joystick",
      sim4.var("_control_joystick_mode") == 1
      and sim4.var("_lives") == 3 and sim4.var("_phase") == 0)
x0 = sim4.var("_prince_x")
sim4.hold(1, 0x10, 0.6)                 # joystick direita
check("joystick direita anda", sim4.var("_prince_x") >= x0 + 12,
      "prince_x %d -> %d" % (x0, sim4.var("_prince_x")))
seen4 = {"min_y": 999, "jump": 0, "duck": 0}


def watch4(s):
    seen4["min_y"] = min(seen4["min_y"], s.var("_prince_y"))
    seen4["jump"] = max(seen4["jump"], s.var("_jumping"))
    seen4["duck"] = max(seen4["duck"], s.var("_ducking"))


sim4.hold(1, 0x20, 0.4, sample=watch4)  # fogo pula
sim4.run(0.6)
check("fogo do joystick pula",
      seen4["jump"] == 1 and seen4["min_y"] <= 136 - 12,
      "min_y=%d" % seen4["min_y"])
sim4.hold(1, 0x04, 0.5, sample=watch4)  # joystick baixo abaixa
check("joystick baixo abaixa", seen4["duck"] == 1,
      "ducking=%d" % seen4["duck"])
check("nao travou (halted=False)", not sim4.m.halted)

# ---------- cenario 5: morte por bola de fogo, fim de jogo, titulo
sim5 = start_keyboard()
sim5.poke("_lives", 1)
sim5.run(2.5)                           # invulnerabilidade inicial passa


def align_ball(s):
    if s.var("_ball0_x") >= 0:
        s.poke("_prince_x", max(2, s.var("_ball0_x")))
        s.poke("_prince_y", s.var("_ball0_y"))


for _ in range(60):
    if sim5.var("_lives") == 0:
        break
    sim5.run(0.25, sample=align_ball)
check("bola de fogo acertando tira a vida",
      sim5.var("_lives") == 0,
      "vidas=%d bolas=%d" % (sim5.var("_lives"),
      sim5.var("_balls_spawned")))
for _ in range(40):                     # animacao + tela de fim
    if sim5.pixel(14, 56) == 0:
        break
    sim5.run(0.25)
check("fim de jogo desenhado (caixa verde sobre a ponte)",
      sim5.pixel(14, 56) == 0 and sim5.pixel(64, 60) == 2,
      str(sim5.colors()))
sim5.press(5, 0x02)                     # M volta ao titulo
sim5.run(3.5)
check("fogo volta ao titulo (nivel/tesouros de apresentacao)",
      sim5.var("_level") == 1 and sim5.var("_treasures_left") == 8
      and sim5.colors()[2] > 8000,
      "nivel=%d tesouros=%d" % (sim5.var("_level"),
      sim5.var("_treasures_left")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

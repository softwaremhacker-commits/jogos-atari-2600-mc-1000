#!/usr/bin/env python3
"""Smoke test do binario do HERO num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): P anda p/ direita, Q voa,
     soltar cai (gravidade), M atira laser, A+M solta dinamite
     (contagem cai), O anda p/ esquerda.
  2. troca de tela: posiciona o heroi sobre a abertura do chao
     da tela 0 (poke em hero_x/hero_y) e deixa cair -> tela 1;
     idem de volta para cima voando com Q.
  3. resgate: poke para a tela 6 junto ao mineiro -> nivel 2.
  4. fogo do joystick comeca (modo joystick): direita anda,
     cima voa, baixo (bit Q) desce.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "hero"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/hero-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_screen_no", "_score", "_lives",
             "_dynamite", "_energy", "_level_no", "_shots_fired",
             "_rescued_count", "_control_joystick_mode", "_ticks"):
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
    """Mantem os pokes por um tempo: o poke pode cair no meio de
    um frame, com o jogo ja tendo lido o valor antigo."""
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
    sim.run(sec, sample=sample)


# ---------- cenario 1: titulo, M comeca, andar/voar/atirar/dinamite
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
save_images(sim, "/tmp/hero-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado",
      sim.var("_control_joystick_mode") == 0 and sim.var("_lives") == 3
      and sim.var("_level_no") == 1 and sim.var("_dynamite") == 6,
      "vidas=%d nivel=%d din=%d" % (sim.var("_lives"),
      sim.var("_level_no"), sim.var("_dynamite")))
check("caverna CG6 desenhada (rocha verde + fundo azul + destaques)",
      sim.colors()[0] > 2000 and sim.colors()[2] > 8000
      and sim.colors()[1] > 200, str(sim.colors()))
x0, y0 = sim.var("_hero_x"), sim.var("_hero_y")
sim.hold(0, 0x04, 0.8)              # P direita
check("P anda para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
sim.run(0.3)
y_ground = sim.var("_hero_y")
sim.hold(1, 0x04, 0.8)              # Q voa (modo teclado)
y_air = sim.var("_hero_y")
check("Q voa para cima sem cancelar", y_air <= y_ground - 5,
      "hero_y %d -> %d" % (y_ground, y_air))
sim.run(1.2)                        # solta: gravidade
check("soltar cai (gravidade)", sim.var("_hero_y") >= y_air + 10,
      "hero_y %d -> %d" % (y_air, sim.var("_hero_y")))
best = (0, None)                    # melhor quadro p/ a previa
for _ in range(30):
    sim.run(0.02)
    red = sim.colors()[3]
    if red > best[0]:
        best = (red, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
sim.press(7, 0x02, 0.5)             # O esquerda
x1 = sim.var("_hero_x")
sim.press(5, 0x02, 0.2)             # M laser
check("M atira laser", sim.var("_shots_fired") >= 1,
      "tiros=%d" % sim.var("_shots_fired"))
dyn0 = sim.var("_dynamite")
sim.pressed[1] = 0x01               # A (baixo) ...
sim.pressed[5] = 0x02               # ... + M (fogo) = dinamite
sim.run(0.4)
sim.pressed[1] = 0
sim.pressed[5] = 0
sim.run(0.3)
check("A+M solta dinamite", sim.var("_dynamite") == dyn0 - 1,
      "din %d -> %d" % (dyn0, sim.var("_dynamite")))
sim.run(2.5)                        # explosao acontece
check("explosao nao travou e heroi vivo ou respawn",
      not sim.m.halted and sim.var("_lives") >= 2,
      "vidas=%d" % sim.var("_lives"))
check("energia decrescendo", 0 < sim.var("_energy") < 100,
      str(sim.var("_energy")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: troca de tela descendo e subindo
sim2 = Sim()
sim2.run(2)
sim2.press(5, 0x02)
sim2.run(0.5)
poke_hold(sim2, {"_hero_x": 88, "_hero_y": 170})  # sobre a abertura
reached = []
sim2.run(1.5, sample=lambda s: reached.append(s.var("_screen_no")))
check("cai pela abertura para a tela 1", 1 in reached,
      "telas=%s hero=(%d,%d)" % (sorted(set(reached)),
      sim2.var("_hero_x"), sim2.var("_hero_y")))
poke_hold(sim2, {"_screen_no": 1, "_hero_x": 88, "_hero_y": 24})
sim2.hold(1, 0x04, 1.2)             # Q voa de volta
check("voa de volta para a tela 0", sim2.var("_screen_no") == 0,
      "tela=%d hero=(%d,%d)" % (sim2.var("_screen_no"),
      sim2.var("_hero_x"), sim2.var("_hero_y")))

# ---------- cenario 3: resgate do mineiro avanca o nivel
sim3 = Sim()
sim3.run(2)
sim3.press(5, 0x02)
sim3.run(0.5)
poke_hold(sim3, {"_screen_no": 6, "_hero_x": 96, "_hero_y": 164}, 0.15)
sim3.run(3)
check("resgate avanca para o nivel 2",
      sim3.var("_level_no") >= 2 and sim3.var("_rescued_count") >= 1
      and sim3.var("_score") >= 500,
      "nivel=%d resgates=%d pontos=%d" % (sim3.var("_level_no"),
      sim3.var("_rescued_count"), sim3.var("_score")))

# ---------- cenario 4: fogo do joystick comeca (modo joystick)
sim4 = Sim()
sim4.run(2)
sim4.press(1, 0x20)                 # fogo / tecla 9
sim4.run(0.5)
check("fogo comeca no modo joystick",
      sim4.var("_control_joystick_mode") == 1 and sim4.var("_lives") == 3)
x0 = sim4.var("_hero_x")
sim4.hold(1, 0x10, 0.8)             # joystick direita
check("joystick direita anda", sim4.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim4.var("_hero_x")))
sim4.run(0.3)
y_ground = sim4.var("_hero_y")
sim4.hold(1, 0x02, 0.8)             # joystick cima voa
y_air = sim4.var("_hero_y")
check("joystick cima voa", y_air <= y_ground - 5,
      "hero_y %d -> %d" % (y_ground, y_air))
sim4.hold(1, 0x04, 0.8)             # joystick baixo (bit Q) desce
check("joystick baixo desce no modo joystick",
      sim4.var("_hero_y") >= y_air + 8,
      "hero_y %d -> %d" % (y_air, sim4.var("_hero_y")))
check("nao travou (halted=False)", not sim4.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

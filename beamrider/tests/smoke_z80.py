#!/usr/bin/env python3
"""Smoke test do binario do BEAMRIDER num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): setor 1, cota 12, 3 torpedos,
     P/O deslizam, M atira, inimigo desce pelo feixe e e abatido
     alinhando a nave e atirando; detrito surge; previa de jogo.
  2. Q lanca torpedo no teclado (gasta 1 dos 3).
  3. cota cumprida (poke quota_left=0) -> capitania cruza o
     horizonte; tiro normal nao derruba; torpedo derruba, pontua
     e avanca para o setor 2 com cota/torpedos renovados.
  4. fogo do joystick comeca (modo joystick): direita desliza,
     fogo atira, cima lanca torpedo.
  5. morte: nave alinhada sob o inimigo que chega a base perde
     vida; com 1 vida, fim de jogo e fogo volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "beamrider"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/beamrider-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_ship_x", "_score", "_lives", "_sector", "_phase",
             "_quota_left", "_torpedoes", "_kills", "_shots_fired",
             "_torpedoes_fired", "_mothership_x", "_mothership_hits",
             "_enemy_count", "_debris_count", "_escapes",
             "_enemy0_x", "_enemy0_z", "_enemy0_beam",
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


# ---------- cenario 1: titulo, teclado, deslizar, atirar, abater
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
check("titulo desenhado (ceu azul, feixes amarelos, inimigo vermelho)",
      sim.colors()[2] > 12000 and sim.colors()[1] > 800
      and sim.colors()[3] > 150 and sim.colors()[0] > 300,
      str(sim.colors()))
save_images(sim, "/tmp/beamrider-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: setor 1, cota 12, 3 torpedos, 3 vidas",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_sector") == 1 and sim.var("_phase") == 0
      and sim.var("_quota_left") == 12 and sim.var("_torpedoes") == 3
      and sim.var("_lives") == 3 and sim.varu("_score") == 0,
      "setor=%d cota=%d torp=%d vidas=%d" % (sim.var("_sector"),
      sim.var("_quota_left"), sim.var("_torpedoes"), sim.var("_lives")))
x0 = sim.var("_ship_x")
sim.hold(0, 0x04, 0.6)                  # P direita
check("P desliza a nave para a direita", sim.var("_ship_x") >= x0 + 12,
      "ship_x %d -> %d" % (x0, sim.var("_ship_x")))
x0 = sim.var("_ship_x")
sim.hold(7, 0x02, 0.6)                  # O esquerda
check("O desliza a nave para a esquerda", sim.var("_ship_x") <= x0 - 12,
      "ship_x %d -> %d" % (x0, sim.var("_ship_x")))
kills0, quota0, score0 = (sim.var("_kills"), sim.var("_quota_left"),
                          sim.varu("_score"))
shots0 = sim.var("_shots_fired")
sim.hold(5, 0x02, 0.8)                  # M atira (segurado)
check("M dispara tiro normal ilimitado",
      sim.var("_shots_fired") >= shots0 + 2,
      "tiros %d -> %d" % (shots0, sim.var("_shots_fired")))
# espera inimigo descer e abate alinhando a nave sob ele
for _ in range(40):
    if sim.var("_enemy_count") > 0 and sim.var("_enemy0_z") > 500:
        break
    sim.run(0.25)
z0 = sim.var("_enemy0_z")
sim.run(0.5)
check("inimigo desce pelo feixe (z cresce)",
      sim.var("_enemy_count") > 0 and sim.var("_enemy0_z") > z0
      and 0 <= sim.var("_enemy0_beam") <= 4,
      "feixe=%d z %d -> %d x=%d" % (sim.var("_enemy0_beam"), z0,
      sim.var("_enemy0_z"), sim.var("_enemy0_x")))
def align(s):
    # nave na base do feixe do inimigo: o tiro sobe pelo feixe
    if s.var("_enemy0_x") >= 0:
        s.poke("_ship_x", 12 + s.var("_enemy0_beam") * 26)


sim.hold(5, 0x02, 6.0, sample=align)    # atira alinhado
check("tiro abate inimigo: kills, cota e pontos",
      sim.var("_kills") > kills0
      and sim.var("_quota_left") < quota0
      and sim.varu("_score") > score0,
      "kills=%d cota %d->%d pontos=%d" % (sim.var("_kills"), quota0,
      sim.var("_quota_left"), sim.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (sim.m.memory[0x0123],
      sim.varu("_score")))
# detrito surge com o tempo; previa com mais vermelho na tela
best = (0, None)
sim.pressed[5] = 0x02                   # atirando alinhado ao feixe
for _ in range(80):
    sim.run(0.15, sample=align)
    ship_green = sum(1 for yy in range(164, 186) for xx in range(128)
                     if sim.pixel(xx, yy) == 0)
    score_frame = sim.colors()[3] + ship_green
    if (sim.var("_debris_count") > 0 and ship_green > 20
            and score_frame > best[0]):
        best = (score_frame,
                bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    if best[1] is not None and sim.var("_enemy0_z") > 850:
        break
sim.pressed[5] = 0
check("detrito indestrutivel surge descendo um feixe",
      sim.var("_debris_count") > 0 or best[1] is not None,
      "detritos=%d" % sim.var("_debris_count"))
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

# ---------- cenario 2: Q lanca torpedo no teclado
sim2 = start_keyboard()
sim2.run(1.5)
sim2.press(1, 0x04, 0.4)                # Q = torpedo (modo teclado)
sim2.run(0.3)
check("Q lanca torpedo e gasta 1 dos 3",
      sim2.var("_torpedoes_fired") == 1 and sim2.var("_torpedoes") == 2,
      "lancados=%d restam=%d" % (sim2.var("_torpedoes_fired"),
      sim2.var("_torpedoes")))

# ---------- cenario 3: capitania so cai com torpedo
sim3 = start_keyboard()
sim3.poke("_quota_left", 0)             # cota cumprida
sim3.run(1.0)
check("cota cumprida: capitania cruza o horizonte",
      sim3.var("_phase") == 1,
      "fase=%d capitania_x=%d" % (sim3.var("_phase"),
      sim3.var("_mothership_x")))


def hold_mother_center(s):
    s.poke("_mothership_x", 64)
    s.poke("_ship_x", 64)


sim3.hold(5, 0x02, 1.2, sample=hold_mother_center)   # tiro normal
check("tiro normal nao derruba a capitania",
      sim3.var("_mothership_hits") == 0 and sim3.var("_phase") == 1,
      "acertos=%d fase=%d" % (sim3.var("_mothership_hits"),
      sim3.var("_phase")))
score0 = sim3.varu("_score")
sim3.pressed[1] = 0x04                  # Q torpedo
sim3.run(0.5, sample=hold_mother_center)
sim3.pressed[1] = 0
sim3.run(3.5, sample=hold_mother_center)
check("torpedo derruba a capitania e pontua com bonus",
      sim3.var("_mothership_hits") == 1
      and sim3.varu("_score") >= score0 + 1000,
      "acertos=%d pontos %d -> %d" % (sim3.var("_mothership_hits"),
      score0, sim3.varu("_score")))
sim3.run(5.0)
check("avanca ao setor 2 com cota e torpedos renovados",
      sim3.var("_sector") == 2 and sim3.var("_phase") == 0
      and sim3.var("_quota_left") == 14
      and sim3.var("_torpedoes") == 3,
      "setor=%d cota=%d torp=%d" % (sim3.var("_sector"),
      sim3.var("_quota_left"), sim3.var("_torpedoes")))

# ---------- cenario 4: fogo do joystick comeca (modo joystick)
sim4 = Sim()
sim4.run(4)
sim4.press(1, 0x20)                     # fogo / tecla 9
sim4.run(0.5)
check("fogo comeca no modo joystick",
      sim4.var("_control_joystick_mode") == 1
      and sim4.var("_lives") == 3 and sim4.var("_sector") == 1)
x0 = sim4.var("_ship_x")
sim4.hold(1, 0x10, 0.6)                 # joystick direita
check("joystick direita desliza", sim4.var("_ship_x") >= x0 + 12,
      "ship_x %d -> %d" % (x0, sim4.var("_ship_x")))
shots0 = sim4.var("_shots_fired")
sim4.press(1, 0x20, 0.3)                # fogo atira
check("fogo do joystick atira", sim4.var("_shots_fired") > shots0,
      "tiros %d -> %d" % (shots0, sim4.var("_shots_fired")))
sim4.press(1, 0x02, 0.2)                # joystick cima = torpedo
sim4.run(0.3)
check("joystick cima lanca torpedo",
      sim4.var("_torpedoes_fired") == 1 and sim4.var("_torpedoes") == 2,
      "lancados=%d restam=%d" % (sim4.var("_torpedoes_fired"),
      sim4.var("_torpedoes")))
check("nao travou (halted=False)", not sim4.m.halted)

# ---------- cenario 5: morte na base, fim de jogo, volta ao titulo
sim5 = start_keyboard()
sim5.poke("_lives", 1)
sim5.run(2.5)                           # invulnerabilidade inicial passa
for _ in range(40):
    if sim5.var("_lives") == 0:
        break
    sim5.run(0.5, sample=align)         # fica sob o inimigo
check("inimigo que chega a base sobre a nave tira a vida",
      sim5.var("_lives") == 0,
      "vidas=%d escapes=%d" % (sim5.var("_lives"), sim5.var("_escapes")))
for _ in range(40):                     # animacao + tela de fim
    if sim5.pixel(14, 56) == 0:
        break
    sim5.run(0.25)
check("fim de jogo desenhado (caixa verde sobre a grade)",
      sim5.pixel(14, 56) == 0 and sim5.pixel(64, 60) == 2,
      str(sim5.colors()))
sim5.press(5, 0x02)                     # M volta ao titulo
sim5.run(3.5)
check("fogo volta ao titulo (setor/cota de apresentacao)",
      sim5.var("_sector") == 1 and sim5.var("_quota_left") == 12
      and sim5.colors()[2] > 12000,
      "setor=%d cota=%d" % (sim5.var("_sector"),
      sim5.var("_quota_left")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

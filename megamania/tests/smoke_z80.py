#!/usr/bin/env python3
"""Smoke test do binario do MEGAMANIA num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m); os arrays de
entidades sao bytes, lidos/escritos byte a byte.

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
  1. titulo -> M comeca (teclado): onda 1 de hamburgueres com 15
     objetos, energia caindo, nave move com O/P, M atira e o
     tiro e guiavel (segurar P desvia o missil para a direita).
  2. tiro seguindo um objeto derruba pelo menos um e pontua.
  3. fechar a onda (1 objeto restante, energia segurada em 50)
     rende bonus pela energia e abre a onda 2 (biscoitos).
  4. energia zerada perde a nave e reinicia a onda; formacao
     descida ate a nave (poke na descida) mata por colisao.
  5. fogo do joystick comeca (modo joystick): lados movem, fogo
     atira e o tiro guia para a esquerda.
  6. fim de jogo com 1 vida (energia zerada) e volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "megamania"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/megamania-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_ship_x", "_score", "_lives", "_wave", "_wave_type",
             "_energy", "_obj_alive", "_killed", "_shots_fired",
             "_missile_on", "_missile_x", "_missile_y", "_missile_vx",
             "_deaths", "_bonus_last", "_obj_descend", "_obj_x",
             "_obj_y", "_obj_on", "_control_joystick_mode", "_ticks"):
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
    checks.append(ok)
    print(("OK  " if ok else "FALHA"), name, detail)


def var8(sim, name, idx=0):
    return sim.m.memory[symbols[name] + idx]


def poke8(sim, name, idx, value):
    sim.m.memory[symbols[name] + idx] = value & 0xFF


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(1.8)                        # faixa da onda sai
    return sim


# ---------- cenario 1: titulo, M comeca, mover/atirar/guiar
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
check("tela de titulo desenhada (espaco azul + cores)",
      sim.colors()[2] > 12000 and sim.colors()[1] > 500
      and sim.colors()[3] > 300 and sim.colors()[0] > 500,
      str(sim.colors()))
save_images(sim, "/tmp/megamania-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(2.4)
check("M comeca no modo teclado: onda 1 hamburgueres, 15 objetos",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_wave") == 1 and sim.var("_wave_type") == 0
      and sim.var("_lives") == 3 and sim.var("_obj_alive") == 15
      and sim.varu("_score") == 0,
      "onda=%d tipo=%d vidas=%d objetos=%d" % (sim.var("_wave"),
      sim.var("_wave_type"), sim.var("_lives"), sim.var("_obj_alive")))
check("energia caindo durante a onda", 0 < sim.var("_energy") < 100,
      "energia=%d" % sim.var("_energy"))
x0 = sim.var("_ship_x")
sim.hold(0, 0x04, 0.7)                  # P direita
check("P move a nave para a direita", sim.var("_ship_x") >= x0 + 10,
      "ship_x %d -> %d" % (x0, sim.var("_ship_x")))
x0 = sim.var("_ship_x")
sim.hold(7, 0x02, 0.7)                  # O esquerda
check("O move a nave para a esquerda", sim.var("_ship_x") <= x0 - 10,
      "ship_x %d -> %d" % (x0, sim.var("_ship_x")))

# tiro guiavel: dispara e segura P, o missil desvia p/ a direita
sim.pressed[5] = 0x02                   # M atira
sim.run(0.3)
sim.pressed[5] = 0
check("M atira (missil no ar)", sim.var("_missile_on") == 1
      and sim.var("_shots_fired") >= 1,
      "tiros=%d missil=%d" % (sim.var("_shots_fired"),
      sim.var("_missile_on")))
mx0 = sim.var("_missile_x")
sim.pressed[0] = 0x04                   # P guia o tiro
best = (0, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
for _k in range(48):
    sim.run(0.008 + (_k % 7) * 0.004)   # fatias variadas: quadro inteiro
    # prefere quadro completo: nave e tiro visiveis na parte baixa
    low = sum(1 for yy in range(120, 182) for xx in range(128)
              if sim.pixel(xx, yy) != 2)
    form = sum(1 for yy in range(16, 95) for xx in range(128)
               if sim.pixel(xx, yy) != 2)
    score_img = form * 10 + low * 20
    if score_img > best[0]:
        best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
sim.pressed[0] = 0
check("tiro guiavel: segurar P desvia o missil p/ a direita",
      sim.var("_missile_vx") > 0 or sim.var("_missile_x") > mx0 + 4,
      "missil_x %d -> %d vx=%d" % (mx0, sim.var("_missile_x"),
      sim.var("_missile_vx")))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))

# ---------- cenario 2: derrubar objeto da formacao
sim2 = start_keyboard()


def track_obj(s):
    s.poke("_ship_x", max(0, min(114, var8(s, "_obj_x", 2))))
    s.poke("_lives", 3)


sim2.pressed[5] = 0x02                  # M atirando sem parar
sim2.run(8, sample=track_obj)
sim2.pressed[5] = 0
check("tiro derruba objeto e pontua (10 na onda 1)",
      sim2.var("_killed") >= 1 and sim2.varu("_score") >= 10,
      "derrubados=%d pontos=%d" % (sim2.var("_killed"),
      sim2.varu("_score")))

# ---------- cenario 3: fechar a onda rende bonus e avanca
sim3 = start_keyboard()
for i in range(15):
    if i != 2:
        poke8(sim3, "_obj_on", i, 0)
sim3.poke("_obj_alive", 1)
score0 = sim3.varu("_score")


def last_obj(s):
    track_obj(s)
    s.poke("_energy", 50)               # energia segurada p/ o bonus
    if s.var("_wave") == 1 and var8(s, "_obj_on", 2):
        s.poke("_obj_alive", 1)


sim3.pressed[5] = 0x02
for _ in range(40):                     # para assim que a onda fecha
    sim3.run(0.25, sample=last_obj)
    if sim3.var("_wave") == 2:
        break
sim3.pressed[5] = 0
check("fechar a onda: bonus pela energia e onda 2 (biscoitos)",
      sim3.var("_wave") == 2 and sim3.var("_wave_type") == 1
      and sim3.var("_bonus_last") == 50 * 2
      and sim3.varu("_score") >= score0 + 100,
      "onda=%d tipo=%d bonus=%d pontos=%d" % (sim3.var("_wave"),
      sim3.var("_wave_type"), sim3.var("_bonus_last"),
      sim3.varu("_score")))

# ---------- cenario 4: energia zero mata; colisao mata
sim4 = start_keyboard()
sim4.poke("_energy", 1)
sim4.run(1.0)
check("energia zerada perde a nave",
      sim4.var("_deaths") >= 1 and sim4.var("_lives") == 2,
      "vidas=%d mortes=%d energia=%d" % (sim4.var("_lives"),
      sim4.var("_deaths"), sim4.var("_energy")))
sim4.run(2.0)                           # renasce, mesma onda
check("apos a morte a onda reinicia com energia cheia",
      sim4.var("_wave") == 1 and sim4.var("_obj_alive") == 15
      and sim4.var("_energy") > 80,
      "onda=%d objetos=%d energia=%d" % (sim4.var("_wave"),
      sim4.var("_obj_alive"), sim4.var("_energy")))


def descend_on_ship(s):
    s.poke("_obj_descend", 115)         # formacao em cima da nave


sim4.run(3.5)                           # banner + invulnerabilidade
sim4.run(0.8, sample=descend_on_ship)
check("formacao descida ate a nave mata por colisao",
      sim4.var("_deaths") >= 2,
      "mortes=%d vidas=%d" % (sim4.var("_deaths"), sim4.var("_lives")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(2)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(1.8)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_lives") == 3 and sim5.var("_wave") == 1)
x0 = sim5.var("_ship_x")
sim5.hold(1, 0x10, 0.7)                 # joystick direita
check("joystick direita move a nave", sim5.var("_ship_x") >= x0 + 10,
      "ship_x %d -> %d" % (x0, sim5.var("_ship_x")))
x0 = sim5.var("_ship_x")
sim5.hold(1, 0x08, 0.7)                 # joystick esquerda
check("joystick esquerda move a nave", sim5.var("_ship_x") <= x0 - 10,
      "ship_x %d -> %d" % (x0, sim5.var("_ship_x")))
shots0 = sim5.var("_shots_fired")
sim5.pressed[1] = 0x20                  # fogo atira
sim5.run(0.3)
sim5.pressed[1] = 0x08                  # esquerda guia o tiro
sim5.run(0.4)
sim5.pressed[1] = 0
check("fogo do joystick atira e o tiro guia p/ a esquerda",
      sim5.var("_shots_fired") > shots0
      and sim5.var("_missile_vx") < 0,
      "tiros %d -> %d vx=%d" % (shots0, sim5.var("_shots_fired"),
      sim5.var("_missile_vx")))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: fim de jogo e volta ao titulo
sim6 = start_keyboard()
sim6.poke("_lives", 1)
sim6.poke("_energy", 1)
sim6.run(2.5)
check("ultima vida: fim de jogo", sim6.var("_lives") == 0,
      "vidas=%d mortes=%d" % (sim6.var("_lives"), sim6.var("_deaths")))
sim6.press(5, 0x02)                     # M volta ao titulo
sim6.run(0.5)
check("fogo/M volta ao titulo apos o fim de jogo",
      sim6.varu("_score") == 0 and sim6.var("_lives") == 3,
      "pontos=%d vidas=%d" % (sim6.varu("_score"), sim6.var("_lives")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

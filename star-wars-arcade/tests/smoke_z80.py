#!/usr/bin/env python3
"""Smoke test do binario do Star Wars MC-1000 num emulador Z80.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, RG6 256x192, 1 bit/pixel, 32 bytes/linha).
Variaveis do jogo sao lidas da memoria pelos enderecos do .map
do build (-m). O placar interno e em dezenas de pontos.

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF (IOA entrada, IOB saida): o latch de
linha (reg 14) so e aceito com IOA saida e a leitura da matriz
(reg 15) so devolve dados com IOB entrada. Se o jogo nao
reescrever o reg7 a cada varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-cima=02 Q/joy-baixo=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): mira anda nos 4 sentidos,
     tiro derruba caca (fase 1), torre (fase 2), passagem
     atravessada, barreira atravessada e outra batida (fase 3),
     tiro final no orificio -> volta 2, fase 1.
  2. fogo do joystick comeca (modo joystick): mira anda e atira.
  3. escudos acabam -> fim de jogo -> titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "starwars"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/starwars-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_shields", "_loop_no", "_phase",
             "_quota_left", "_barriers_left", "_kills",
             "_shots_fired", "_hits_taken", "_barriers_passed",
             "_cross_x", "_cross_y", "_port_active", "_gate_active",
             "_gate_z", "_gate_gap", "_bar_active", "_bar_z",
             "_bar_gap", "_control_joystick_mode",
             "_frames_rendered", "_en_active", "_en_sx", "_en_sy",
             "_en_z"):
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

    def run(self, sec):
        steps = int(sec * 368)
        for _ in range(steps):
            self.m.ticks_to_stop = 3579545 // 368
            self.m.run()
            self.m.on_handle_active_int()

    def press(self, line, mask, sec=0.3):
        self.pressed[line] = mask
        self.run(sec)
        self.pressed[line] = 0
        self.run(0.3)

    def hold(self, line, mask, sec):
        self.pressed[line] = mask
        self.run(sec)
        self.pressed[line] = 0

    def var(self, name, idx=0):
        addr = symbols[name] + idx * 2
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def poke(self, name, value, idx=0):
        addr = symbols[name] + idx * 2
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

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


def wait_enemy(sim):
    for _ in range(40):
        for i in range(4):
            if sim.var("_en_active", i):
                return i
        sim.run(0.2)
    return -1


def shoot_enemy(sim, kills_before):
    """Mira (poke na mira) num inimigo ativo e atira com M."""
    for _ in range(6):
        i = wait_enemy(sim)
        if i < 0:
            return False
        sim.poke("_cross_x", max(16, min(240, sim.var("_en_sx", i))))
        sim.poke("_cross_y", max(40, min(182, sim.var("_en_sy", i))))
        sim.press(5, 0x02, 0.6)        # M atira (segura: leitura por quadro)
        if sim.var("_kills") > kills_before:
            return True
    return sim.var("_kills") > kills_before


# ---------- cenario 1: titulo, teclado, tres fases
sim = Sim()
sim.run(6)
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
check("tela de titulo desenhada", sim.white() > 900, str(sim.white()))
for _ in range(30):                 # espera o prompt piscando acender
    if sim.white(170, 180) > 60:
        break
    sim.run(0.1)
sim.run(0.15)                       # termina de desenhar o prompt
save_images(sim, "/tmp/starwars-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(3)                          # faixa da fase 1
check("M comeca no modo teclado, fase 1, 6 escudos",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_phase") == 1 and sim.var("_shields") == 6
      and sim.var("_quota_left") == 8,
      "fase=%d escudos=%d faltam=%d" % (sim.var("_phase"),
      sim.var("_shields"), sim.var("_quota_left")))
sim.poke("_shields", 9)
x0, y0 = sim.var("_cross_x"), sim.var("_cross_y")
sim.hold(0, 0x04, 0.5)              # P: mira p/ direita
check("P move a mira p/ direita", sim.var("_cross_x") > x0 + 8,
      "x %d -> %d" % (x0, sim.var("_cross_x")))
sim.hold(7, 0x02, 0.5)              # O: mira p/ esquerda
check("O move a mira p/ esquerda",
      sim.var("_cross_x") < 160 - 8,
      "x -> %d" % sim.var("_cross_x"))
sim.hold(1, 0x04, 0.5)              # Q: mira p/ cima (teclado)
check("Q move a mira p/ cima", sim.var("_cross_y") < y0 - 8,
      "y %d -> %d" % (y0, sim.var("_cross_y")))
sim.hold(1, 0x01, 0.5)              # A: mira p/ baixo
check("A move a mira p/ baixo",
      abs(sim.var("_cross_y") - y0) <= 12,
      "y -> %d" % sim.var("_cross_y"))

# preview: caca perto, mira no centro
i = wait_enemy(sim)
if i >= 0:
    sim.poke("_en_z", 80, i)
sim.poke("_cross_x", 128)
sim.poke("_cross_y", 110)
best = (0, None)
for _ in range(40):
    sim.run(0.05)
    w = sim.white(28, 192)
    if w > best[0]:
        best = (w, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 3)]
        return (b >> (7 - (x & 7))) & 1


save_images(Snap(), PPM)
print("preview.png atualizado")
frames0 = sim.var("_frames_rendered")
sim.run(3)
fps = (sim.var("_frames_rendered") - frames0) / 3.0
print("quadros/s medidos no smoke: %.1f" % fps)

shots0 = sim.var("_shots_fired")
hit = shoot_enemy(sim, sim.var("_kills"))
check("M atira e derruba caca na fase 1 (200 pontos)",
      hit and sim.var("_shots_fired") > shots0
      and sim.var("_score") >= 20,
      "tiros=%d pontos=%d" % (sim.var("_shots_fired"),
      sim.var("_score") * 10))

# fase 2: zera a cota e derruba o ultimo caca
sim.poke("_quota_left", 1)
hit = shoot_enemy(sim, sim.var("_kills"))
sim.run(0.5)
check("cota da fase 1 cumprida -> fase 2 (superficie)",
      hit and sim.var("_phase") == 2 and sim.var("_quota_left") == 6,
      "fase=%d faltam=%d" % (sim.var("_phase"),
      sim.var("_quota_left")))
sim.run(4.5)                        # faixa da fase 2
hit = shoot_enemy(sim, sim.var("_kills"))
check("tiro derruba torre na fase 2 (300 pontos)",
      hit and sim.var("_quota_left") == 5,
      "faltam=%d pontos=%d" % (sim.var("_quota_left"),
      sim.var("_score") * 10))

# passagem da superficie atravessada pela abertura
score0 = sim.var("_score")
sim.poke("_gate_active", 1)
sim.poke("_gate_z", 6)
sim.poke("_gate_gap", 0)
sim.poke("_cross_x", 128)
sim.poke("_cross_y", 110)
sim.run(0.6)
check("passagem atravessada pela abertura (100 pontos)",
      sim.var("_gate_active") == 0 and sim.var("_score") >= score0 + 10,
      "pontos %d -> %d" % (score0 * 10, sim.var("_score") * 10))

# fase 3: zera a cota e derruba a ultima torre
sim.poke("_quota_left", 1)
hit = shoot_enemy(sim, sim.var("_kills"))
sim.run(0.5)
check("cota da fase 2 cumprida -> fase 3 (trincheira)",
      hit and sim.var("_phase") == 3
      and sim.var("_barriers_left") == 4,
      "fase=%d barreiras=%d" % (sim.var("_phase"),
      sim.var("_barriers_left")))
sim.run(4.5)                        # faixa da fase 3

# barreira atravessada pela abertura da esquerda
passed0 = sim.var("_barriers_passed")
sim.poke("_bar_active", 1)
sim.poke("_bar_z", 6)
sim.poke("_bar_gap", 0)
sim.poke("_cross_x", 60)
sim.poke("_cross_y", 110)
sim.run(1.2)
check("barreira atravessada pela abertura",
      sim.var("_barriers_passed") == passed0 + 1,
      "atravessadas=%d" % sim.var("_barriers_passed"))

# barreira batida: abertura a esquerda, mira a direita
shields0 = sim.var("_shields")
for _ in range(5):                  # espera a invulnerabilidade passar
    sim.poke("_barriers_left", 5)
    sim.poke("_bar_active", 1)
    sim.poke("_bar_z", 6)
    sim.poke("_bar_gap", 0)
    sim.poke("_cross_x", 220)
    sim.poke("_cross_y", 110)
    sim.run(1.2)
    if sim.var("_shields") < shields0:
        break
    sim.run(2)
check("barreira batida custa um escudo",
      sim.var("_shields") == shields0 - 1
      and sim.var("_hits_taken") >= 1,
      "escudos %d -> %d" % (shields0, sim.var("_shields")))

# orificio de exaustao: sem barreiras, ele aparece; tiro final
sim.poke("_barriers_left", 0)
sim.poke("_bar_active", 0)
for _ in range(30):
    if sim.var("_port_active"):
        break
    sim.run(0.2)
check("orificio de exaustao aparece no fim da trincheira",
      sim.var("_port_active") == 1)
score0 = sim.var("_score")
sim.poke("_cross_x", 128)
sim.poke("_cross_y", 110)
for _try in range(8):
    sim.poke("_cross_x", 128)
    sim.poke("_cross_y", 110)
    sim.press(5, 0x02, 0.5)    # M: tiro final
    if sim.var("_loop_no") == 2:
        break
check("tiro no orificio fecha a volta (5.000 pontos, volta 2)",
      sim.var("_loop_no") == 2 and sim.var("_phase") == 1
      and sim.var("_score") >= score0 + 500,
      "volta=%d fase=%d pontos=%d tiros=%d orificio=%d mira=%d,%d"
      % (sim.var("_loop_no"), sim.var("_phase"),
         sim.var("_score") * 10, sim.var("_shots_fired"),
         sim.var("_port_active"), sim.var("_cross_x"),
         sim.var("_cross_y")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: fogo do joystick comeca (modo joystick)
sim2 = Sim()
sim2.run(6)
sim2.press(1, 0x20)                 # fogo / tecla 9
sim2.run(3)
check("fogo comeca no modo joystick, fase 1",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_phase") == 1)
sim2.poke("_shields", 9)
x0, y0 = sim2.var("_cross_x"), sim2.var("_cross_y")
sim2.hold(1, 0x10, 0.5)             # joystick direita
check("joystick direita move a mira",
      sim2.var("_cross_x") > x0 + 8,
      "x %d -> %d" % (x0, sim2.var("_cross_x")))
sim2.hold(1, 0x02, 0.5)             # joystick cima
check("joystick cima move a mira", sim2.var("_cross_y") < y0 - 8,
      "y %d -> %d" % (y0, sim2.var("_cross_y")))
sim2.press(1, 0x20, 0.2)            # fogo atira
check("fogo do joystick atira", sim2.var("_shots_fired") >= 1,
      "tiros=%d" % sim2.var("_shots_fired"))
y1 = sim2.var("_cross_y")
sim2.hold(1, 0x04, 0.5)             # joystick baixo (bit Q)
check("joystick baixo (Q) move a mira p/ baixo",
      sim2.var("_cross_y") > y1 + 8,
      "y %d -> %d" % (y1, sim2.var("_cross_y")))
check("nao travou (halted=False)", not sim2.m.halted)

# ---------- cenario 3: escudos acabam -> fim -> titulo
sim3 = Sim()
sim3.run(6)
sim3.press(5, 0x02)
sim3.run(3)
sim3.poke("_score", 500)
sim3.poke("_shields", 0)
sim3.run(4)
check("fim de jogo com painel", sim3.white(52, 128) > 300,
      str(sim3.white(52, 128)))
sim3.press(5, 0x02)
sim3.run(1.5)
check("fogo volta ao titulo", sim3.white(8, 60) > 400,
      str(sim3.white(8, 60)))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

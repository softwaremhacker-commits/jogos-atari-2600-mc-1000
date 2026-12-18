#!/usr/bin/env python3
"""Smoke test do binario do SEAQUEST num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): navegar nas 4 direcoes e na
     diagonal, atirar torpedo.
  2. resgate: encostar no mergulhador poe 1 a bordo; com 6 a
     bordo nao resgata mais.
  3. entrega: subir com 3 a bordo entrega, pontua (50/mergulhador
     + bonus de oxigenio), espelha o placar e reabastece o ar.
  4. subir sem mergulhador custa 1 vida (regra declarada).
  5. oxigenio zerado custa 1 vida e renasce com ar cheio.
  6. torpedo acerta o tubarao e pontua.
  7. colisao com inimigo (sem invulnerabilidade) custa 1 vida.
  8. entregar o 6o mergulhador avanca para a fase 2.
  9. fogo do joystick comeca (modo joystick): direita, baixo
     (bit Q), cima e tiro.
 10. fim de jogo e volta ao titulo/reinicio.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "seaquest"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/seaquest-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_sub_x", "_sub_y", "_score", "_lives", "_aboard",
             "_oxygen", "_level", "_delivered_total",
             "_rescued_total", "_kills", "_shots",
             "_surf_penalties", "_enemy_x", "_enemy_y",
             "_diver_x", "_diver_y", "_invuln",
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

    def var(self, name, idx=0):
        addr = symbols[name] + idx * 2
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


def poke_hold(sim, values, sec=0.25):
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
    sim.run(sec, sample=sample)


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def touch_diver(sim, sec=0.5):
    def sample(s):
        if s.var("_diver_x", 0) >= 0:
            s.poke("_sub_x", s.var("_diver_x", 0))
            s.poke("_sub_y", s.var("_diver_y", 0))
    sim.run(sec, sample=sample)


# ---------- cenario 1: titulo, M comeca, navegar e atirar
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
check("tela de titulo desenhada (mar azul + ceu/areia amarelos)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 2000
      and sim.colors()[3] > 200,
      str(sim.colors()))
save_images(sim, "/tmp/seaquest-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: 3 vidas, ar 100, fase 1",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_lives") == 3 and sim.var("_oxygen") >= 95
      and sim.var("_level") == 1 and sim.var("_aboard") == 0,
      "vidas=%d ar=%d fase=%d" % (sim.var("_lives"),
      sim.var("_oxygen"), sim.var("_level")))
check("mar CG6 desenhado (azul + amarelo + verde + vermelho)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 1500
      and sim.colors()[0] > 300 and sim.colors()[3] > 100,
      str(sim.colors()))

# previa de jogo: melhor quadro de uma janela curta (sem piscar)
sim.poke("_invuln", 0)
best = (0, None)
for _ in range(20):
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

x0, y0 = sim.var("_sub_x"), sim.var("_sub_y")
sim.hold(0, 0x04, 0.8)                  # P direita
check("P navega para a direita", sim.var("_sub_x") >= x0 + 12,
      "sub_x %d -> %d" % (x0, sim.var("_sub_x")))
sim.hold(1, 0x04, 0.6)                  # Q sobe (modo teclado)
check("Q sobe sem cancelar", sim.var("_sub_y") <= y0 - 10,
      "sub_y %d -> %d" % (y0, sim.var("_sub_y")))
y1 = sim.var("_sub_y")
sim.hold(1, 0x01, 0.6)                  # A desce
check("A desce", sim.var("_sub_y") >= y1 + 10,
      "sub_y %d -> %d" % (y1, sim.var("_sub_y")))
x1, y2 = sim.var("_sub_x"), sim.var("_sub_y")
sim.pressed[7] = 0x02                   # O esquerda
sim.pressed[1] = 0x04                   # + Q sobe = diagonal
sim.run(0.5)
sim.pressed[7] = 0
sim.pressed[1] = 0
check("diagonal O+Q navega nos dois eixos",
      sim.var("_sub_x") <= x1 - 8 and sim.var("_sub_y") <= y2 - 8,
      "pos (%d,%d) -> (%d,%d)" % (x1, y2, sim.var("_sub_x"),
      sim.var("_sub_y")))
shots0 = sim.var("_shots")
sim.press(5, 0x02, 0.2)                 # M atira
check("M dispara torpedo", sim.var("_shots") > shots0,
      "tiros=%d" % sim.var("_shots"))
check("oxigenio caindo sob o mar", sim.var("_oxygen") < 100,
      "ar=%d" % sim.var("_oxygen"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: resgate e teto de 6 a bordo
sim2 = start_keyboard()
touch_diver(sim2)
check("encostar resgata o mergulhador (1 a bordo)",
      sim2.var("_aboard") >= 1 and sim2.var("_rescued_total") >= 1,
      "a bordo=%d resgates=%d" % (sim2.var("_aboard"),
      sim2.var("_rescued_total")))
sim3 = start_keyboard()
sim3.poke("_aboard", 6)
touch_diver(sim3)
check("com 6 a bordo nao resgata mais",
      sim3.var("_aboard") == 6 and sim3.var("_diver_x", 0) >= 0,
      "a bordo=%d mergulhador_x=%d" % (sim3.var("_aboard"),
      sim3.var("_diver_x", 0)))

# ---------- cenario 3: entrega na superficie + reabastecer
sim4 = start_keyboard()
sim4.poke("_aboard", 3)
sim4.poke("_oxygen", 50)
poke_hold(sim4, {"_sub_x": 54, "_sub_y": 20}, 0.9)
sim4.run(0.3)
check("subir com 3 entrega e pontua (3x50 + bonus de ar)",
      sim4.var("_aboard") == 0 and sim4.var("_delivered_total") == 3
      and sim4.varu("_score") >= 150 and sim4.var("_lives") == 3,
      "entregues=%d pontos=%d" % (sim4.var("_delivered_total"),
      sim4.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA=pontos/100)",
      sim4.m.memory[0x123] == sim4.varu("_score") // 100,
      "MC_SCOREA=%d pontos=%d" % (sim4.m.memory[0x123],
      sim4.varu("_score")))
oxy0 = sim4.var("_oxygen")
poke_hold(sim4, {"_sub_x": 54, "_sub_y": 20}, 1.0)
check("superficie reabastece o oxigenio",
      sim4.var("_oxygen") > oxy0,
      "ar %d -> %d" % (oxy0, sim4.var("_oxygen")))

# ---------- cenario 4: subir sem mergulhador custa 1 vida
sim5 = start_keyboard()
poke_hold(sim5, {"_sub_x": 54, "_sub_y": 20}, 0.9)
sim5.run(2.5)
check("subir sem mergulhador perde 1 vida e renasce",
      sim5.var("_surf_penalties") == 1 and sim5.var("_lives") == 2
      and sim5.var("_sub_y") > 60,
      "penalidades=%d vidas=%d sub_y=%d" % (
      sim5.var("_surf_penalties"), sim5.var("_lives"),
      sim5.var("_sub_y")))

# ---------- cenario 5: oxigenio zerado
sim6 = start_keyboard()
sim6.poke("_oxygen", 2)
sim6.run(3.5)
check("oxigenio zerado perde 1 vida e renasce com ar cheio",
      sim6.var("_lives") == 2 and sim6.var("_oxygen") >= 95,
      "vidas=%d ar=%d" % (sim6.var("_lives"), sim6.var("_oxygen")))

# ---------- cenario 6: torpedo acerta o tubarao
sim7 = start_keyboard()
ex, ey = sim7.var("_enemy_x", 0), sim7.var("_enemy_y", 0)
poke_hold(sim7, {"_sub_x": ex - 46, "_sub_y": ey}, 0.15)
sim7.press(5, 0x02, 0.15)               # M atira p/ direita
sim7.run(1.2)
check("torpedo acerta o tubarao e pontua",
      sim7.var("_kills") >= 1 and sim7.varu("_score") >= 25,
      "abates=%d pontos=%d" % (sim7.var("_kills"),
      sim7.varu("_score")))

# ---------- cenario 7: colisao com inimigo
sim8 = start_keyboard()
sim8.poke("_invuln", 0)


def touch_enemy(s):
    if s.var("_enemy_x", 0) >= 0:
        s.poke("_sub_x", s.var("_enemy_x", 0))
        s.poke("_sub_y", s.var("_enemy_y", 0))
    s.poke("_invuln", 0)


sim8.run(0.6, sample=touch_enemy)
sim8.run(2.5)
check("colisao com inimigo perde 1 vida",
      sim8.var("_lives") == 2,
      "vidas=%d" % sim8.var("_lives"))

# ---------- cenario 8: 6o entregue avanca a fase
sim9 = start_keyboard()
sim9.poke("_delivered_total", 5)
sim9.poke("_aboard", 1)
poke_hold(sim9, {"_sub_x": 54, "_sub_y": 20}, 0.9)
sim9.run(2.0)
check("entregar o 6o mergulhador avanca para a fase 2",
      sim9.var("_level") == 2 and sim9.var("_delivered_total") == 6,
      "fase=%d entregues=%d" % (sim9.var("_level"),
      sim9.var("_delivered_total")))

# ---------- cenario 9: fogo do joystick comeca (modo joystick)
sim10 = Sim()
sim10.run(2)
sim10.press(1, 0x20)                    # fogo / tecla 9
sim10.run(0.5)
check("fogo comeca no modo joystick",
      sim10.var("_control_joystick_mode") == 1
      and sim10.var("_lives") == 3)
x0, y0 = sim10.var("_sub_x"), sim10.var("_sub_y")
sim10.hold(1, 0x10, 0.8)                # joystick direita
check("joystick direita navega", sim10.var("_sub_x") >= x0 + 12,
      "sub_x %d -> %d" % (x0, sim10.var("_sub_x")))
sim10.hold(1, 0x04, 0.6)                # joystick baixo (bit Q)
check("joystick baixo desce no modo joystick",
      sim10.var("_sub_y") >= y0 + 10,
      "sub_y %d -> %d" % (y0, sim10.var("_sub_y")))
y1 = sim10.var("_sub_y")
sim10.hold(1, 0x02, 0.6)                # joystick cima
check("joystick cima sobe", sim10.var("_sub_y") <= y1 - 10,
      "sub_y %d -> %d" % (y1, sim10.var("_sub_y")))
shots0 = sim10.var("_shots")
sim10.press(1, 0x20, 0.2)               # fogo atira
check("fogo do joystick dispara torpedo",
      sim10.var("_shots") > shots0,
      "tiros=%d" % sim10.var("_shots"))
check("nao travou (halted=False)", not sim10.m.halted)

# ---------- cenario 10: fim de jogo e reinicio
sim11 = start_keyboard()
sim11.poke("_lives", 1)
sim11.poke("_oxygen", 1)
sim11.run(4)
check("ultima vida perdida: fim de jogo", sim11.var("_lives") == 0,
      "vidas=%d" % sim11.var("_lives"))
sim11.press(5, 0x02)                    # M volta ao titulo
sim11.run(0.5)
sim11.press(5, 0x02)                    # M comeca de novo
sim11.run(0.5)
check("reinicia apos o fim de jogo",
      sim11.var("_lives") == 3 and sim11.var("_level") == 1,
      "vidas=%d fase=%d" % (sim11.var("_lives"),
      sim11.var("_level")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

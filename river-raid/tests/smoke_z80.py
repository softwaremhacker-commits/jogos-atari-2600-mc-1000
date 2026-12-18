#!/usr/bin/env python3
"""Smoke test do binario do River Raid num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m). Entidades sao
lidas/escritas no vetor _ents (struct de 6 ints: type, x, dist,
dir, timer, alive).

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
  1. titulo -> M comeca (teclado): P/O movem, Q acelera, A
     freia, M atira, geometria do rio sana, combustivel drena.
  2. barco plantado na frente do tiro morre e pontua; posto
     plantado reabastece ao sobrevoar.
  3. ponte: salta a distancia para perto dela, atira, destroi
     (500 pontos) e atravessa para a fase 2.
  4. colisao com a margem perde vida; combustivel zerado tambem.
  5. fogo do joystick comeca (modo joystick): direita move,
     cima acelera, baixo freia.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "river"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/river-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_plane_x", "_plane_y", "_score", "_lives", "_fuel",
             "_phase_no", "_scroll_dist", "_speed_level",
             "_shots_fired", "_kills", "_deaths", "_refuels",
             "_bridge_down", "_control_joystick_mode", "_ticks",
             "_ents", "_river_left", "_river_right",
             "_river_il", "_river_ir"):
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

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def ent(self, slot):
        base = symbols["_ents"] + slot * 12
        out = []
        for k in range(6):
            v = self.m.memory[base + k * 2] | \
                (self.m.memory[base + k * 2 + 1] << 8)
            out.append(v - 0x10000 if v & 0x8000 else v)
        return out          # type, x, dist, dir, timer, alive

    def poke_ent(self, slot, typ, x, dist, direction=1):
        base = symbols["_ents"] + slot * 12
        for k, v in enumerate((typ, x, dist, direction, 0, 1)):
            self.m.memory[base + k * 2] = v & 0xFF
            self.m.memory[base + k * 2 + 1] = (v >> 8) & 0xFF

    def free_slot(self):
        for slot in range(8):
            if self.ent(slot)[5] == 0:
                return slot
        return 0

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


def center_plane(sim):
    """piloto automatico: mantem o aviao no centro do rio"""
    idx = sim.var("_plane_y") + 6 - 24
    idx = max(0, min(159, idx))
    left = sim.m.memory[symbols["_river_left"] + idx]
    right = sim.m.memory[symbols["_river_right"] + idx]
    il = sim.m.memory[symbols["_river_il"] + idx]
    ir = sim.m.memory[symbols["_river_ir"] + idx]
    cx = (left + right) // 2
    if il < cx < ir:               # ilha no centro: desvia p/ canal
        cx = (left + il) // 2 if il - left > right - ir \
            else (ir + right) // 2
    cx = max(left + 8, min(right - 8, cx))
    sim.poke("_plane_x", cx - 6)
    sim.poke("_invuln_timer", 90)   # piloto nao morre p/ inimigo


# ---------- cenario 1: titulo, M comeca, mover/acelerar/frear/atirar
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
check("tela de titulo desenhada (margem verde + agua azul)",
      sim.colors()[0] > 3000 and sim.colors()[2] > 3000,
      str(sim.colors()))
save_images(sim, "/tmp/river-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado",
      sim.var("_control_joystick_mode") == 0 and sim.var("_lives") == 3
      and sim.var("_phase_no") == 1 and sim.var("_fuel") > 90,
      "vidas=%d fase=%d comb=%d" % (sim.var("_lives"),
      sim.var("_phase_no"), sim.var("_fuel")))
check("rio CG6 desenhado (verde + azul + amarelo)",
      sim.colors()[0] > 4000 and sim.colors()[2] > 6000
      and sim.colors()[1] > 200, str(sim.colors()))
geo_ok = True
for i in range(152):
    l = mem[symbols["_river_left"] + i]
    r = mem[symbols["_river_right"] + i]
    il = mem[symbols["_river_il"] + i]
    ir = mem[symbols["_river_ir"] + i]
    if not (0 <= l < r <= 128 and r - l >= 40 and
            (il == ir or l < il < ir < r)):
        geo_ok = False
check("geometria do rio sana (margens e ilhas)", geo_ok)
x0 = sim.var("_plane_x")
sim.hold(0, 0x04, 0.3)              # P direita
check("P move para a direita", sim.var("_plane_x") >= x0 + 6,
      "plane_x %d -> %d" % (x0, sim.var("_plane_x")))
x1 = sim.var("_plane_x")
sim.hold(7, 0x02, 0.3)              # O esquerda
check("O move para a esquerda", sim.var("_plane_x") <= x1 - 6,
      "plane_x %d -> %d" % (x1, sim.var("_plane_x")))
sim.hold(1, 0x04, 1.6, sample=center_plane)   # Q acelera
check("Q acelera (velocidade sobe, aviao sobe na tela)",
      sim.var("_speed_level") >= 4 and sim.var("_plane_y") <= 140,
      "vel=%d plane_y=%d" % (sim.var("_speed_level"),
                             sim.var("_plane_y")))
sim.hold(1, 0x01, 1.6, sample=center_plane)   # A freia
check("A freia (velocidade cai)", sim.var("_speed_level") <= 2,
      "vel=%d" % sim.var("_speed_level"))
sim.hold(5, 0x02, 0.6, sample=center_plane)   # M atira
check("M atira", sim.var("_shots_fired") >= 1,
      "tiros=%d" % sim.var("_shots_fired"))
check("combustivel drenando", sim.var("_fuel") < 100,
      "comb=%d" % sim.var("_fuel"))
check("rio rolou", sim.var("_scroll_dist") > 200,
      "dist=%d" % sim.var("_scroll_dist"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("nao travou (halted=False)", not sim.m.halted)

# previa do jogo (maquina separada): inimigo na tela
simp = Sim()
simp.run(2)
simp.press(5, 0x02)
simp.run(0.5)
best = (0, None)
for _ in range(160):
    simp.run(0.05, sample=center_plane)
    if simp.var("_lives") != 3:
        continue
    on_screen = any(
        simp.ent(i)[5] and 1 <= simp.ent(i)[0] <= 4 and
        40 < simp.var("_scroll_dist") - simp.ent(i)[2] + 160 < 130
        for i in range(7))
    red = simp.colors()[3]
    if on_screen and 15 < red < 140 and red > best[0]:
        best = (red, bytes(simp.m.memory[0x8000:0x8000 + 6144]))
if best[1] is None:                 # reserva: quadro atual
    best = (simp.colors()[3],
            bytes(simp.m.memory[0x8000:0x8000 + 6144]))

class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado (vermelho=%d)" % best[0])
# ---------- cenario 2: barco plantado morre; posto reabastece
sim2 = Sim()
sim2.run(2)
sim2.press(5, 0x02)
sim2.run(0.5)
sim2.poke_ent(sim2.free_slot(), 1, 56,
              sim2.var("_scroll_dist") + 80, 1)   # barco na frente
sim2.hold(5, 0x02, 1.5, sample=lambda s: s.poke("_plane_x", 58))
check("tiro destroi barco e pontua",
      sim2.var("_kills") >= 1 and sim2.var("_score") >= 30,
      "kills=%d pontos=%d" % (sim2.var("_kills"), sim2.var("_score")))
sim2.run(0.6)                       # tiro residual sai da tela
sim2.poke("_fuel", 40)
sim2.poke_ent(sim2.free_slot(), 5, 58,
              sim2.var("_scroll_dist") + 70, 1)   # posto na frente
sim2.run(2.5, sample=lambda s: s.poke("_plane_x", 58))
check("sobrevoar o posto reabastece",
      sim2.var("_refuels") >= 1 and sim2.var("_fuel") > 40,
      "reabastecimentos=%d comb=%d" % (sim2.var("_refuels"),
                                       sim2.var("_fuel")))

# ---------- cenario 3: ponte destruida avanca a fase
sim3 = Sim()
sim3.run(2)
sim3.press(5, 0x02)
sim3.run(0.5)
sim3.poke("_scroll_dist", 2500)
sim3.poke("_fuel", 100)
sim3.pressed[5] = 0x02
sim3.run(3, sample=center_plane)
sim3.pressed[5] = 0
check("tiro destroi a ponte (500 pontos)",
      sim3.var("_bridge_down") == 1 and sim3.var("_score") >= 500,
      "bridge_down=%d pontos=%d" % (sim3.var("_bridge_down"),
                                    sim3.var("_score")))
sim3.run(4, sample=center_plane)
check("atravessar a ponte avanca para a fase 2",
      sim3.var("_phase_no") >= 2,
      "fase=%d dist=%d" % (sim3.var("_phase_no"),
                           sim3.var("_scroll_dist")))

# ---------- cenario 4: margem e combustivel zerado tiram vida
sim4 = Sim()
sim4.run(2)
sim4.press(5, 0x02)
sim4.run(0.5)
sim4.run(1.5, sample=lambda s: s.poke("_plane_x", 0))
check("colisao com a margem perde vida",
      sim4.var("_deaths") >= 1 and sim4.var("_lives") <= 2,
      "mortes=%d vidas=%d" % (sim4.var("_deaths"), sim4.var("_lives")))
sim4.run(1, sample=center_plane)
deaths0 = sim4.var("_deaths")
sim4.poke("_fuel", 1)
sim4.run(3, sample=center_plane)
check("combustivel zerado perde vida",
      sim4.var("_deaths") > deaths0,
      "mortes %d -> %d" % (deaths0, sim4.var("_deaths")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(2)
sim5.press(1, 0x20)                 # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_lives") == 3)
x0 = sim5.var("_plane_x")
sim5.hold(1, 0x10, 0.3)             # joystick direita
check("joystick direita move", sim5.var("_plane_x") >= x0 + 6,
      "plane_x %d -> %d" % (x0, sim5.var("_plane_x")))
sim5.hold(1, 0x02, 1.2, sample=center_plane)  # joystick cima
check("joystick cima acelera", sim5.var("_speed_level") >= 3,
      "vel=%d" % sim5.var("_speed_level"))
sim5.hold(1, 0x04, 1.6, sample=center_plane)  # joystick baixo
check("joystick baixo freia no modo joystick",
      sim5.var("_speed_level") <= 2,
      "vel=%d" % sim5.var("_speed_level"))
check("nao travou no joystick (halted=False)", not sim5.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

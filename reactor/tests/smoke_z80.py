#!/usr/bin/env python3
"""Smoke test do binario do Reactor num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192, 2 bits/pixel, 32 bytes/linha).
Variaveis do jogo sao lidas da memoria pelos enderecos do .map
do build (-m).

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
  1. titulo -> M comeca (teclado): Q acelera com inercia, M solta
     isca, particula empurrada contra a parede morre e pontua,
     particula na haste resfria o nucleo, camara encolhe com o
     tempo, empurrao da nave acelera a particula, vida extra aos
     10.000, nucleo mata a nave, fase limpa avanca; previews.
  2. fogo do joystick comeca (modo joystick): direita acelera,
     fogo solta isca.
  3. ultima vida no nucleo -> fim de jogo -> fogo volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "reactor"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/reactor-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_phase", "_particles_left",
             "_decoys_left", "_decoy_active", "_rods_hit", "_kills",
             "_deaths", "_game_state", "_ship_x", "_ship_y",
             "_ship_vx", "_ship_vy", "_wall_r", "_core_r",
             "_part_x", "_part_y", "_part_vx", "_part_vy", "_part_on",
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

    def var(self, name):
        addr = symbols[name]
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def var_arr(self, name, idx):
        addr = symbols[name] + idx * 2
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def poke_arr(self, name, idx, value):
        addr = symbols[name] + idx * 2
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def poke_byte(self, name, idx, value):
        self.m.memory[symbols[name] + idx] = value & 0xFF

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


def freeze_particles(sim):
    """Particulas paradas num canto seguro da camara."""
    for i in range(10):
        sim.poke_arr("_part_x", i, -28 * 16)
        sim.poke_arr("_part_y", i, -28 * 16)
        sim.poke_arr("_part_vx", i, 0)
        sim.poke_arr("_part_vy", i, 0)


def park_ship(sim):
    sim.poke("_ship_x", 0)
    sim.poke("_ship_y", 34 * 16)
    sim.poke("_ship_vx", 0)
    sim.poke("_ship_vy", 0)


# ---------- cenario 1: titulo, teclado, mecanicas
sim = Sim()
sim.run(6)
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
cols = sim.colors()
check("titulo desenhado (azul/verde/amarelo/vermelho)",
      cols[2] > 10000 and cols[0] > 300 and cols[1] > 200
      and cols[3] > 100, str(cols))
for _ in range(40):                 # espera o prompt piscando acender
    prompt_px = sum(1 for y in range(178, 188) for x in range(128)
                    if sim.pixel(x, y) == 1)
    if prompt_px > 40:
        break
    sim.run(0.1)
sim.run(0.3)  # termina de desenhar o prompt
save_images(sim, "/tmp/reactor-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(1.6)
check("M comeca no modo teclado, fase 1 com 4 particulas",
      sim.var("_control_joystick_mode") == 0 and sim.var("_phase") == 1
      and sim.var("_lives") == 3 and sim.var("_particles_left") == 4
      and sim.var("_wall_r") == 58 and sim.var("_core_r") == 10
      and sim.var("_decoys_left") == 3,
      "fase=%d vidas=%d particulas=%d parede=%d nucleo=%d" % (
          sim.var("_phase"), sim.var("_lives"),
          sim.var("_particles_left"), sim.var("_wall_r"),
          sim.var("_core_r")))
cols = sim.colors()
check("camara desenhada (parede/nucleo/particulas)",
      cols[0] > 300 and cols[3] > 100 and cols[1] > 50, str(cols))

best = (0, None)
for _ in range(12):
    sim.run(0.15)
    nonblue = 128 * 192 - sim.colors()[2]
    if nonblue > best[0]:
        best = (nonblue, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# inercia: Q acelera para cima e a nave continua derivando
freeze_particles(sim)
park_ship(sim)
y0 = sim.var("_ship_y")
sim.hold(1, 0x04, 0.4)              # Q cima (modo teclado)
check("Q acelera a nave para cima com inercia",
      sim.var("_ship_y") < y0 - 20 and sim.var("_ship_vy") < 0,
      "y %d -> %d vy=%d" % (y0, sim.var("_ship_y"), sim.var("_ship_vy")))
park_ship(sim)

# isca: M solta, estoque cai, isca ativa (retry: o quadro de
# reparo da camara pode engolir um toque curto)
for _ in range(4):
    if sim.var("_decoy_active") == 1:
        break
    sim.press(5, 0x02, 0.4)
check("M solta a isca (estoque 3->2, ativa)",
      sim.var("_decoys_left") == 2 and sim.var("_decoy_active") == 1,
      "iscas=%d ativa=%d" % (sim.var("_decoys_left"),
                             sim.var("_decoy_active")))
sim.poke("_decoy_active", 0)

# particula contra a parede (diagonal, longe das hastes): morre, +100
freeze_particles(sim)
park_ship(sim)
score0, kills0 = sim.var("_score"), sim.var("_kills")
# contato lento com a parede rebate, nao destroi
sim.poke_arr("_part_x", 0, 40 * 16)
sim.poke_arr("_part_y", 0, 40 * 16)
sim.poke_arr("_part_vx", 0, 8)
sim.poke_arr("_part_vy", 0, 8)
sim.run(1.0)
check("contato lento com a parede rebate (nao destroi)",
      sim.var("_kills") == kills0 and sim.var("_particles_left") == 4,
      "kills=%d restantes=%d" % (sim.var("_kills"),
                                 sim.var("_particles_left")))
sim.poke_arr("_part_x", 0, 38 * 16)
sim.poke_arr("_part_y", 0, 38 * 16)
sim.poke_arr("_part_vx", 0, 28)
sim.poke_arr("_part_vy", 0, 28)
sim.run(1.2)
check("particula na parede e destruida (+100)",
      sim.var("_kills") > kills0 and sim.var("_score") >= score0 + 100
      and sim.var("_particles_left") == 3,
      "kills=%d pontos=%d restantes=%d" % (sim.var("_kills"),
      sim.var("_score"), sim.var("_particles_left")))

# particula na haste direita: resfria o nucleo, +250
freeze_particles(sim)
park_ship(sim)
core0, score0 = sim.var("_core_r"), sim.var("_score")
sim.poke_arr("_part_x", 1, (sim.var("_wall_r") - 9) * 16)
sim.poke_arr("_part_y", 1, 0)
sim.poke_arr("_part_vx", 1, 40)
sim.run(1.2)
check("particula na haste resfria o nucleo (+250)",
      sim.var("_rods_hit") >= 1 and sim.var("_core_r") == max(8, core0 - 3)
      and sim.var("_score") >= score0 + 250,
      "hastes=%d nucleo %d->%d pontos=%d" % (sim.var("_rods_hit"),
      core0, sim.var("_core_r"), sim.var("_score")))

# empurrao: nave sobe e acelera a particula parada a frente
for _ in range(4):
    freeze_particles(sim)
    park_ship(sim)
    sim.poke_arr("_part_x", 2, 0)
    sim.poke_arr("_part_y", 2, 29 * 16)
    sim.hold(1, 0x04, 0.3)          # Q cima, rumo a particula
    if sim.var_arr("_part_vy", 2) < -8:
        break
check("empurrao da nave acelera a particula",
      sim.var_arr("_part_vy", 2) < -8,
      "vy da particula=%d" % sim.var_arr("_part_vy", 2))
park_ship(sim)

# camara encolhe com o tempo
freeze_particles(sim)
park_ship(sim)
wall0 = sim.var("_wall_r")
for _ in range(40):
    sim.run(0.25)
    park_ship(sim)
    if sim.var("_wall_r") < wall0:
        break
check("camara encolhe com o tempo", sim.var("_wall_r") < wall0,
      "parede %d -> %d nucleo=%d" % (wall0, sim.var("_wall_r"),
                                     sim.var("_core_r")))

# vida extra aos 10.000: parede com placar em 9.900
freeze_particles(sim)
park_ship(sim)
sim.poke("_lives", 3)
sim.poke("_score", 9900)
sim.poke_arr("_part_x", 3, 38 * 16)
sim.poke_arr("_part_y", 3, 38 * 16)
sim.poke_arr("_part_vx", 3, 28)
sim.poke_arr("_part_vy", 3, 28)
sim.run(1.2)
check("vida extra aos 10.000 pontos",
      sim.var("_lives") == 4 and sim.var("_score") >= 10000,
      "vidas=%d pontos=%d" % (sim.var("_lives"), sim.var("_score")))

# nucleo mata a nave e a fase recomeca
lives0, deaths0 = sim.var("_lives"), sim.var("_deaths")
sim.poke("_ship_x", 0)
sim.poke("_ship_y", 0)
sim.poke("_ship_vx", 0)
sim.poke("_ship_vy", 0)
sim.run(3.5)
check("tocar o nucleo mata a nave (fase recomeca)",
      sim.var("_lives") == lives0 - 1 and sim.var("_deaths") > deaths0
      and sim.var("_particles_left") == 4 and sim.var("_wall_r") == 58,
      "vidas %d->%d mortes=%d particulas=%d" % (lives0,
      sim.var("_lives"), sim.var("_deaths"),
      sim.var("_particles_left")))

# fase limpa avanca: 5 particulas, nucleo maior
for i in range(10):
    sim.poke_byte("_part_on", i, 0)
sim.poke("_particles_left", 0)
sim.run(5)
check("fase limpa avanca p/ fase 2 (5 particulas, nucleo 11)",
      sim.var("_phase") == 2 and sim.var("_particles_left") == 5
      and sim.var("_core_r") == 11,
      "fase=%d particulas=%d nucleo=%d" % (sim.var("_phase"),
      sim.var("_particles_left"), sim.var("_core_r")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: fogo do joystick comeca (modo joystick)
sim2 = Sim()
sim2.run(6)
sim2.press(1, 0x20)                 # fogo / tecla 9
sim2.run(1.6)
check("fogo comeca no modo joystick",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_particles_left") == 4)
freeze_particles(sim2)
park_ship(sim2)
x0 = sim2.var("_ship_x")
for _ in range(6):
    sim2.hold(1, 0x10, 0.4)         # joystick direita
    if sim2.var("_ship_x") > x0 + 80:
        break
    park_ship(sim2)
check("joystick direita acelera a nave",
      sim2.var("_ship_x") > x0 + 80,
      "x %d -> %d" % (x0, sim2.var("_ship_x")))
park_ship(sim2)
sim2.press(1, 0x20, 0.3)            # fogo solta isca
check("fogo do joystick solta a isca",
      sim2.var("_decoy_active") == 1 and sim2.var("_decoys_left") == 2,
      "iscas=%d ativa=%d" % (sim2.var("_decoys_left"),
                             sim2.var("_decoy_active")))
check("nao travou (halted=False)", not sim2.m.halted)

# ---------- cenario 3: ultima vida -> fim -> titulo
sim3 = Sim()
sim3.run(6)
sim3.press(5, 0x02)
sim3.run(1.6)
sim3.poke("_lives", 1)
sim3.poke("_ship_x", 0)
sim3.poke("_ship_y", 0)
sim3.poke("_ship_vx", 0)
sim3.poke("_ship_vy", 0)
sim3.run(6)
check("fim de jogo apos a ultima vida",
      sim3.var("_game_state") == 2 and sim3.colors()[3] > 100,
      "estado=%d cores=%s" % (sim3.var("_game_state"), sim3.colors()))
sim3.press(5, 0x02)
sim3.run(2)
check("fogo volta ao titulo", sim3.var("_game_state") == 0,
      "estado=%d" % sim3.var("_game_state"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

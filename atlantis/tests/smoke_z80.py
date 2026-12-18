#!/usr/bin/env python3
"""Smoke test do binario do ATLANTIS num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): dia 1, 7 instalacoes, comando
     vivo; O/P/Q escolhem o canhao e M atira com cada um; nave
     abatida mirando pela trajetoria; previa de jogo.
  2. raio da morte surge (poke ray_timer) e e interrompido a
     tiro mirando no segmento do raio.
  3. raio nao interrompido destroi uma instalacao.
  4. fim do dia (poke to_spawn=0): bonus de 500 por instalacao
     sobrevivente e avanco ao dia 2.
  5. fogo do joystick comeca (modo joystick): esquerda/direita/
     cima escolhem o canhao, fogo atira.
  6. so o comando de pe: o raio o destroi, a cidade cai, tela de
     fim e fogo volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "atlantis"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/atlantis-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_day", "_phase", "_installations_alive",
             "_command_alive", "_cannons_alive", "_selected_cannon",
             "_ships_left", "_ship_count", "_kills", "_shots_fired",
             "_rays_destroyed", "_installations_lost", "_ray_active",
             "_ray_target", "_enemy0_x", "_enemy0_y",
             "_control_joystick_mode", "_ticks", "_ray_timer",
             "_to_spawn", "_ray_x0", "_ray_y0", "_ray_x1", "_ray_y1",
             "_ray_t", "_ray_dur", "_inst_alive"):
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


# trajetorias dos tiros: (x inicial, y inicial, dx por passo, dy)
CANNON_SHOT = [(22, 154, 2, -4), (64, 142, 0, -5), (106, 154, -2, -4)]
DIR_KEY = [(7, 0x02), (1, 0x04), (0, 0x04)]   # O, Q, P no teclado


def best_cannon_for(sim, tx, ty):
    """canhao cuja trajetoria passa mais perto do ponto (tx, ty)"""
    best = (0, 1e9)
    for c, (x, y, dx, dy) in enumerate(CANNON_SHOT):
        for _ in range(40):
            x += dx
            y += dy
            d = abs(x - tx) + abs(y - ty)
            if d < best[1]:
                best = (c, d)
    return best[0]


def aim_and_fire(sim, get_target, seconds):
    """segura M + direcao do canhao cuja trajetoria cruza o alvo"""
    steps = int(seconds / 0.15)
    for _ in range(steps):
        target = get_target(sim)
        for line in sim.pressed:
            sim.pressed[line] = 0
        if target is not None:
            c = best_cannon_for(sim, target[0], target[1])
            line, mask = DIR_KEY[c]
            sim.pressed[line] |= mask
            sim.pressed[5] |= 0x02     # M
        sim.run(0.15)
    for line in sim.pressed:
        sim.pressed[line] = 0


# ---------- cenario 1: titulo, teclado, canhoes, abater nave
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
check("titulo desenhado (mar azul, cupulas verdes, naves vermelhas)",
      sim.colors()[2] > 12000 and sim.colors()[0] > 800
      and sim.colors()[3] > 150 and sim.colors()[1] > 300,
      str(sim.colors()))
save_images(sim, "/tmp/atlantis-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: dia 1, 7 instalacoes, comando vivo",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_day") == 1 and sim.var("_phase") == 0
      and sim.var("_installations_alive") == 7
      and sim.var("_command_alive") == 1
      and sim.var("_cannons_alive") == 3
      and sim.varu("_score") == 0,
      "dia=%d inst=%d naves=%d" % (sim.var("_day"),
      sim.var("_installations_alive"), sim.var("_ships_left")))
shots0 = sim.var("_shots_fired")
sim.hold(7, 0x02, 0.3)                  # O escolhe o canhao esquerdo
check("O escolhe o canhao esquerdo", sim.var("_selected_cannon") == 0,
      "canhao=%d" % sim.var("_selected_cannon"))
sim.press(5, 0x02, 0.3)                 # M atira
check("M atira com o canhao esquerdo",
      sim.var("_shots_fired") > shots0,
      "tiros %d -> %d" % (shots0, sim.var("_shots_fired")))
shots0 = sim.var("_shots_fired")
sim.hold(0, 0x04, 0.3)                  # P escolhe o direito
sel_r = sim.var("_selected_cannon")
sim.press(5, 0x02, 0.3)
check("P escolhe o canhao direito e M atira",
      sel_r == 2 and sim.var("_shots_fired") > shots0,
      "canhao=%d tiros=%d" % (sel_r, sim.var("_shots_fired")))
shots0 = sim.var("_shots_fired")
sim.hold(1, 0x04, 0.3)                  # Q escolhe o central
sel_c = sim.var("_selected_cannon")
sim.press(5, 0x02, 0.3)
check("Q escolhe o canhao central e M atira",
      sel_c == 1 and sim.var("_shots_fired") > shots0,
      "canhao=%d tiros=%d" % (sel_c, sim.var("_shots_fired")))
# esquadrilha cruza e uma nave e abatida mirando pela trajetoria
for _ in range(40):
    if sim.var("_ship_count") > 0:
        break
    sim.run(0.25)
check("esquadrilha cruzando (naves em tela)",
      sim.var("_ship_count") > 0 and sim.var("_enemy0_x") >= 0,
      "naves=%d x=%d y=%d" % (sim.var("_ship_count"),
      sim.var("_enemy0_x"), sim.var("_enemy0_y")))
best = (0, None)


def ship_target(s):
    global best
    frame_score = s.colors()[3] + s.var("_ship_count") * 50
    if s.var("_ship_count") >= 2 and frame_score > best[0]:
        best = (frame_score, bytes(s.m.memory[0x8000:0x8000 + 6144]))
    if s.var("_enemy0_x") < 0:
        return None
    return (s.var("_enemy0_x"), s.var("_enemy0_y"))


kills0, score0 = sim.var("_kills"), sim.varu("_score")
aim_and_fire(sim, ship_target, 12.0)
check("tiro abate nave: kills e pontos",
      sim.var("_kills") > kills0 and sim.varu("_score") > score0,
      "kills=%d pontos=%d" % (sim.var("_kills"), sim.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (sim.m.memory[0x0123],
      sim.varu("_score")))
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

# ---------- cenario 2: raio da morte interrompido a tiro
sim2 = start_keyboard()
sim2.poke("_ray_timer", 1)
for _ in range(40):
    if sim2.var("_ray_active"):
        break
    sim2.run(0.25)
check("raio da morte surge mirando uma instalacao",
      sim2.var("_ray_active") == 1
      and 0 <= sim2.var("_ray_target") < 7,
      "alvo=%d" % sim2.var("_ray_target"))


def ray_target(s):
    if not s.var("_ray_active"):
        return None
    t, dur = s.var("_ray_t"), s.var("_ray_dur")
    if dur <= 0:
        return None
    # ponto a 60% do caminho da ponta: onde o tiro deve cruzar
    frac = min(1.0, (t + 45) / dur)
    tx = s.var("_ray_x0") + (s.var("_ray_x1") - s.var("_ray_x0")) * frac
    ty = s.var("_ray_y0") + (s.var("_ray_y1") - s.var("_ray_y0")) * frac
    return (tx, ty)


score0 = sim2.varu("_score")
aim_and_fire(sim2, ray_target, 8.0)
check("tiro interrompe o raio da morte e pontua",
      sim2.var("_rays_destroyed") >= 1
      and sim2.varu("_score") >= score0 + 250,
      "raios=%d pontos %d -> %d" % (sim2.var("_rays_destroyed"),
      score0, sim2.varu("_score")))

# ---------- cenario 3: raio nao interrompido destroi instalacao
sim3 = start_keyboard()
sim3.poke("_ray_timer", 1)
for _ in range(80):
    if sim3.var("_installations_lost") >= 1:
        break
    sim3.run(0.25)
check("raio que chega destroi a instalacao",
      sim3.var("_installations_lost") >= 1
      and sim3.var("_installations_alive") == 6,
      "perdidas=%d vivas=%d" % (sim3.var("_installations_lost"),
      sim3.var("_installations_alive")))

# ---------- cenario 4: bonus do fim do dia e dia 2
sim4 = start_keyboard()
sim4.poke("_to_spawn", 0)               # nenhuma nave a mais no dia
for _ in range(120):
    if sim4.var("_day") == 2 and sim4.var("_phase") == 0:
        break
    sim4.run(0.25)
check("bonus de 500 por instalacao e avanco ao dia 2",
      sim4.var("_day") == 2 and sim4.var("_phase") == 0
      and sim4.varu("_score") == 3500
      and sim4.var("_installations_alive") == 7,
      "dia=%d pontos=%d inst=%d" % (sim4.var("_day"),
      sim4.varu("_score"), sim4.var("_installations_alive")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(4)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_day") == 1
      and sim5.var("_installations_alive") == 7)
sim5.hold(1, 0x08, 0.3)                 # joystick esquerda
check("joystick esquerda escolhe o canhao esquerdo",
      sim5.var("_selected_cannon") == 0,
      "canhao=%d" % sim5.var("_selected_cannon"))
shots0 = sim5.var("_shots_fired")
sim5.press(1, 0x20, 0.3)                # fogo atira
check("fogo do joystick atira", sim5.var("_shots_fired") > shots0,
      "tiros %d -> %d" % (shots0, sim5.var("_shots_fired")))
sim5.hold(1, 0x10, 0.3)                 # joystick direita
sel_r = sim5.var("_selected_cannon")
sim5.hold(1, 0x02, 0.3)                 # joystick cima = central
check("joystick direita/cima escolhem direito/central",
      sel_r == 2 and sim5.var("_selected_cannon") == 1,
      "direito=%d central=%d" % (sel_r, sim5.var("_selected_cannon")))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: comando destruido, cidade cai, volta
sim6 = start_keyboard()
addr = symbols["_inst_alive"]
for i in range(7):
    sim6.m.memory[addr + i] = 1 if i == 3 else 0
for _ in range(40):                     # raio so pode mirar o comando
    if sim6.var("_ray_active"):
        break
    sim6.poke("_ray_timer", 1)
    sim6.run(0.25)
for _ in range(80):
    if sim6.var("_phase") == 2:
        break
    sim6.run(0.25)
check("raio destroi o posto de comando e a cidade cai",
      sim6.var("_phase") == 2 and sim6.var("_command_alive") == 0,
      "fase=%d comando=%d" % (sim6.var("_phase"),
      sim6.var("_command_alive")))
for _ in range(40):                     # animacao + tela de fim
    if sim6.pixel(14, 52) == 0:
        break
    sim6.run(0.25)
check("fim de jogo desenhado (caixa verde sobre o mar)",
      sim6.pixel(14, 52) == 0 and sim6.pixel(64, 56) == 2,
      str(sim6.colors()))
sim6.run(2.0)                           # desenho da tela de fim
sim6.press(5, 0x02)                     # M volta ao titulo
sim6.run(4.0)
check("fogo volta ao titulo (dia/instalacoes de apresentacao)",
      sim6.var("_day") == 1
      and sim6.var("_installations_alive") == 7
      and sim6.colors()[2] > 12000,
      "dia=%d inst=%d" % (sim6.var("_day"),
      sim6.var("_installations_alive")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

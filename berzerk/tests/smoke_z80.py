#!/usr/bin/env python3
"""Smoke test do binario do BERZERK num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m). Os robos sao a
struct Robot (10 bytes: fx,fy int; x,y,state,smart,cooldown,
dying bytes); vwall/hwall sao os segmentos do labirinto.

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
  1. titulo -> M comeca (teclado): sala 1, 3 vidas, robos;
     move nas 4 direcoes e diagonal; atira parado.
  2. tiro do jogador mata robo (+50) num corredor livre.
  3. robo burro morre na parede eletrificada.
  4. jogador encosta na parede e morre, renasce na mesma sala.
  5. sair pela porta com a sala limpa paga bonus e avanca.
  6. Otto entra pelo temporizador e mata ao encostar.
  7. fogo do joystick comeca (modo joystick): direita, baixo
     (bit Q) e tiro parado.
  8. sala 2: tiro de robo mata outro robo (fogo amigo);
     sala 6 tem mais robos e Otto mais cedo (dificuldade).
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "berzerk"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/berzerk-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_player_x", "_player_y", "_player_fx", "_player_fy",
             "_room_no", "_score", "_lives", "_robots_alive",
             "_robots_total", "_otto_active", "_otto_x", "_otto_y",
             "_otto_fx", "_otto_fy", "_otto_timer",
             "_player_bullet_active", "_shots_fired",
             "_robots_killed", "_bonus_last", "_death_cause",
             "_entry_side", "_game_state", "_robots", "_vwall",
             "_hwall", "_invuln", "_control_joystick_mode",
             "_ticks"):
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

    def poke_player(self, x, y):
        self.poke("_player_x", x)
        self.poke("_player_y", y)
        self.poke("_player_fx", x << 4)
        self.poke("_player_fy", y << 4)

    def poke_otto(self, x, y):
        self.poke("_otto_x", x)
        self.poke("_otto_y", y)
        self.poke("_otto_fx", x << 4)
        self.poke("_otto_fy", y << 4)

    def robot_addr(self, i):
        return symbols["_robots"] + i * 10

    def robot_state(self, i):
        return self.m.memory[self.robot_addr(i) + 6]

    def poke_robot(self, i, x, y, state=1, smart=1, cooldown=200):
        addr = self.robot_addr(i)
        for off, val in ((0, x << 4), (2, y << 4)):
            self.m.memory[addr + off] = val & 0xFF
            self.m.memory[addr + off + 1] = (val >> 8) & 0xFF
        self.m.memory[addr + 4] = x
        self.m.memory[addr + 5] = y
        self.m.memory[addr + 6] = state
        self.m.memory[addr + 7] = smart
        self.m.memory[addr + 8] = cooldown
        self.m.memory[addr + 9] = 0

    def only_robots(self, keep):
        for i in range(8):
            if i not in keep:
                self.m.memory[self.robot_addr(i) + 6] = 0
        self.poke("_robots_alive", len(keep))

    def vwall(self, c, r):
        return self.m.memory[symbols["_vwall"] + c * 5 + r]

    def hwall(self, c, r):
        return self.m.memory[symbols["_hwall"] + c * 4 + r]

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
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def find_corridor(sim, walls_needed):
    """linha r sem paredes verticais entre as colunas pedidas"""
    for r in range(5):
        if all(sim.vwall(c, r) == 0 for c in walls_needed):
            return r
    return None


def settle_player(sim, x, y):
    # poke repetido ate o quadro em andamento terminar
    def sample(s):
        s.poke_player(x, y)
        s.poke("_invuln", 60)
        s.poke("_otto_timer", 9999)
    sim.run(0.3, sample=sample)


def find_cell(sim, direction):
    # celula cujo lado na direcao nao tem parede; devolve x,y sprite
    for c in range(6):
        for r in range(5):
            if direction == "right" and (c > 4 or sim.vwall(c, r)):
                continue
            if direction == "left" and (c < 1 or sim.vwall(c - 1, r)):
                continue
            if direction == "up" and (r < 1 or sim.hwall(c, r - 1)):
                continue
            if direction == "down" and (r > 3 or sim.hwall(c, r)):
                continue
            return 12 + 21 * c - 4, 34 + 34 * r - 6
    return 50, 96


def find_vwall(sim):
    for c in range(5):
        for r in range(5):
            if sim.vwall(c, r):
                return c, r
    return None


# ---------- cenario 1: titulo, M comeca, mover e atirar parado
sim = Sim()
sim.run(1.6)
best = (0, None)
for _ in range(20):
    sim.run(0.02)
    score_img = sim.colors()[0] * 3 + sim.colors()[1] + sim.colors()[3]
    if score_img > best[0]:
        best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class SnapTitle:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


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
check("tela de titulo desenhada (fundo azul + paredes amarelas)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 500,
      str(sim.colors()))
save_images(SnapTitle(), "/tmp/berzerk-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: sala 1, 3 vidas, robos",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_room_no") == 1 and sim.var("_lives") == 3
      and sim.var("_robots_total") >= 4
      and sim.var("_robots_alive") >= 3
      and sim.var("_game_state") == 1,
      "sala=%d vidas=%d robos=%d" % (sim.var("_room_no"),
      sim.var("_lives"), sim.var("_robots_alive")))
check("labirinto CG6 desenhado (azul + amarelo + vermelho + verde)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 500
      and sim.colors()[3] > 200 and sim.colors()[0] > 100,
      str(sim.colors()))
walls = sum(sim.vwall(c, r) for c in range(5) for r in range(5)) + \
        sum(sim.hwall(c, r) for c in range(6) for r in range(4))
check("sala gerada com paredes internas", walls >= 4,
      "paredes=%d" % walls)

sim.only_robots([])
sim.poke("_otto_timer", 9999)
for name, line, mask, axis, delta, direction in (
        ("P move para a direita", 0, 0x04, "_player_x", 1, "right"),
        ("O move para a esquerda", 7, 0x02, "_player_x", -1, "left"),
        ("Q move para cima (teclado)", 1, 0x04, "_player_y", -1, "up"),
        ("A move para baixo", 1, 0x01, "_player_y", 1, "down")):
    px, py = find_cell(sim, direction)
    settle_player(sim, px, py)
    before = sim.var(axis)
    sim.hold(line, mask, 0.4)
    moved = (sim.var(axis) - before) * delta
    check(name, moved >= 4, "%s %d -> %d" % (axis, before,
          sim.var(axis)))
px, py = 50, 96
for c in range(5):
    for r in range(1, 5):
        if sim.vwall(c, r) == 0 and sim.hwall(c, r - 1) == 0:
            px, py = 12 + 21 * c - 4, 34 + 34 * r - 6
            break
    else:
        continue
    break
settle_player(sim, px, py)
x0, y0 = sim.var("_player_x"), sim.var("_player_y")
sim.pressed[0] = 0x04                   # P
sim.pressed[1] = 0x04                   # Q (diagonal)
sim.run(0.4)
sim.pressed[0] = sim.pressed[1] = 0
check("diagonal P+Q move nos dois eixos",
      sim.var("_player_x") >= x0 + 3 and sim.var("_player_y") <= y0 - 3,
      "pos (%d,%d) -> (%d,%d)" % (x0, y0, sim.var("_player_x"),
      sim.var("_player_y")))

px, py = find_cell(sim, "right")
settle_player(sim, px, py)
shots0 = sim.var("_shots_fired")
saw_bullet = [False]
sim.pressed[5] = 0x02                   # M fogo
sim.pressed[0] = 0x04                   # P apontando p/ direita
sim.run(0.6, sample=lambda s: saw_bullet.__setitem__(
    0, saw_bullet[0] or s.var("_player_bullet_active") == 1))
sim.pressed[5] = sim.pressed[0] = 0
check("atira parado (fogo + direcao nao move)",
      sim.var("_shots_fired") > shots0 and saw_bullet[0]
      and sim.var("_player_x") == px,
      "tiros=%d player_x=%d" % (sim.var("_shots_fired"),
      sim.var("_player_x")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 50,
      str(sim.reg7_writes))

# previa de jogo: Otto entrando e perseguindo
sim.poke("_room_no", 3)
sim.run(0.5)
sim.poke_player(8, 160)
sim.poke("_otto_timer", 20)


def preview_hold(s):
    s.poke_player(8, 160)
    s.poke("_invuln", 60)


sim.run(0.9, sample=preview_hold)
sim.poke("_invuln", 0)
best = (0, None)
for _ in range(30):
    sim.run(0.02)
    score_img = sim.colors()[0] * 3 + sim.colors()[1] + sim.colors()[3]
    if score_img > best[0]:
        best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado (Otto ativo=%d)" % sim.var("_otto_active"))

# ---------- cenario 2: tiro do jogador mata robo (+50)
sim2 = start_keyboard()
r = find_corridor(sim2, [1, 2, 3])
check("corredor livre p/ teste de tiro", r is not None, "linha=%s" % r)
if r is not None:
    y = 34 + 34 * r - 6
    sim2.only_robots([0])
    sim2.poke_player(29, y)
    sim2.poke_robot(0, 92, y, smart=1)
    sim2.run(0.2)
    sim2.pressed[5] = 0x02              # M fogo
    sim2.pressed[0] = 0x04              # P direita
    sim2.run(1.5)
    sim2.pressed[5] = sim2.pressed[0] = 0
    check("tiro mata robo e pontua 50",
          sim2.var("_robots_killed") >= 1
          and sim2.varu("_score") >= 50
          and sim2.var("_robots_alive") == 0,
          "mortos=%d pontos=%d vivos=%d" % (
              sim2.var("_robots_killed"), sim2.varu("_score"),
              sim2.var("_robots_alive")))
    check("placar espelhado no modo de jogo (pontos/10)",
          sim2.m.memory[0x123] == min(sim2.varu("_score") // 10, 255),
          "MC_SCOREA=%d" % sim2.m.memory[0x123])

# ---------- cenario 3: robo burro morre na parede
sim3 = start_keyboard()
found = find_vwall(sim3)
check("parede vertical p/ teste", found is not None, str(found))
if found:
    c, r = found
    wx = 21 + 21 * c
    y = 34 + 34 * r - 6
    sim3.only_robots([0])
    sim3.poke_robot(0, wx - 14, y, smart=0)
    sim3.poke_player(wx + 10, y)
    sim3.run(2.5)
    check("robo burro encosta na parede e morre (+50)",
          sim3.robot_state(0) != 1
          and sim3.var("_robots_alive") == 0
          and sim3.varu("_score") >= 50,
          "estado=%d vivos=%d pontos=%d" % (sim3.robot_state(0),
          sim3.var("_robots_alive"), sim3.varu("_score")))

# ---------- cenario 4: jogador morre na parede e renasce
sim4 = start_keyboard()
found = find_vwall(sim4)
if found:
    c, r = found
    wx = 21 + 21 * c
    y = 34 + 34 * r - 6
    sim4.only_robots([])
    sim4.poke_player(wx - 12, y)
    sim4.run(0.2)
    sim4.hold(0, 0x04, 0.8)             # P contra a parede
    sim4.run(4.0)
    check("encostar na parede mata e renasce na mesma sala",
          sim4.var("_lives") == 2 and sim4.var("_death_cause") == 1
          and sim4.var("_room_no") == 1
          and sim4.var("_robots_alive") >= 1,
          "vidas=%d causa=%d sala=%d robos=%d" % (
              sim4.var("_lives"), sim4.var("_death_cause"),
              sim4.var("_room_no"), sim4.var("_robots_alive")))

# ---------- cenario 5: porta com sala limpa paga bonus
sim5 = start_keyboard()
total1 = sim5.var("_robots_total")
sim5.only_robots([])
sim5.poke_player(112, 96)
sim5.run(0.2)
sim5.hold(0, 0x04, 1.0)                 # sai pela porta direita
sim5.run(0.5)
check("sair com sala limpa paga bonus e avanca de sala",
      sim5.var("_room_no") == 2
      and sim5.var("_bonus_last") == 10 * total1
      and sim5.varu("_score") >= 10 * total1
      and sim5.var("_entry_side") == 0
      and sim5.var("_player_x") < 20,
      "sala=%d bonus=%d pontos=%d entrada=%d x=%d" % (
          sim5.var("_room_no"), sim5.var("_bonus_last"),
          sim5.varu("_score"), sim5.var("_entry_side"),
          sim5.var("_player_x")))

# ---------- cenario 6: Otto entra e mata
sim6 = start_keyboard()
sim6.poke_player(50, 96)
sim6.poke("_otto_timer", 10)
saw_otto = [False]
sim6.run(1.0, sample=lambda s: saw_otto.__setitem__(
    0, saw_otto[0] or s.var("_otto_active") == 1))
check("Otto entra quando o tempo acaba", saw_otto[0],
      "ativo=%d" % sim6.var("_otto_active"))
sim6.poke("_invuln", 0)
sim6.poke_otto(sim6.var("_player_x"), sim6.var("_player_y"))
sim6.run(4.0)
check("Otto encosta e mata (invencivel)",
      sim6.var("_lives") == 2 and sim6.var("_death_cause") == 4,
      "vidas=%d causa=%d" % (sim6.var("_lives"),
      sim6.var("_death_cause")))

# ---------- cenario 7: fogo do joystick comeca
sim7 = Sim()
sim7.run(2)
sim7.press(1, 0x20)                     # fogo / tecla 9
sim7.run(0.5)
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var("_lives") == 3 and sim7.var("_room_no") == 1)
sim7.only_robots([])
px, py = find_cell(sim7, "right")
settle_player(sim7, px, py)
x0 = sim7.var("_player_x")
sim7.hold(1, 0x10, 0.4)                 # joystick direita
check("joystick direita move", sim7.var("_player_x") >= x0 + 4,
      "player_x %d -> %d" % (x0, sim7.var("_player_x")))
px, py = find_cell(sim7, "down")
settle_player(sim7, px, py)
y0 = sim7.var("_player_y")
sim7.hold(1, 0x04, 0.4)                 # joystick baixo (bit Q)
check("joystick baixo desce no modo joystick",
      sim7.var("_player_y") >= y0 + 4,
      "player_y %d -> %d" % (y0, sim7.var("_player_y")))
px, py = find_cell(sim7, "right")
settle_player(sim7, px, py)
shots0 = sim7.var("_shots_fired")
sim7.pressed[1] = 0x20 | 0x10           # fogo + direita
sim7.run(0.6)
sim7.pressed[1] = 0
check("joystick atira parado",
      sim7.var("_shots_fired") > shots0
      and sim7.var("_player_x") == px,
      "tiros=%d player_x=%d" % (sim7.var("_shots_fired"),
      sim7.var("_player_x")))
check("nao travou (halted=False)", not sim7.m.halted)

# ---------- cenario 8: fogo amigo e dificuldade
sim8 = start_keyboard()
sim8.poke("_room_no", 2)                # sala 2: robos atiram
sim8.run(0.5)
plan = None
for r in range(5):
    for c0 in range(4):
        if sim8.vwall(c0, r) == 0 and sim8.vwall(c0 + 1, r) == 0:
            plan = (c0, r)
            break
    if plan:
        break
check("corredor livre p/ fogo amigo", plan is not None, str(plan))
if plan:
    c0, r = plan
    y = 34 + 34 * r - 6
    sim8.only_robots([0, 1])
    sim8.poke_robot(0, 12 + 21 * c0 - 4, y, smart=1, cooldown=0)
    sim8.poke_robot(1, 12 + 21 * (c0 + 1) - 4, y, smart=1,
                    cooldown=200)
    sim8.poke_player(12 + 21 * (c0 + 2) - 4, y)

    def keep(s):
        s.poke("_invuln", 60)
        s.m.memory[s.robot_addr(0) + 8] = 0     # cooldown do atirador
    sim8.run(4.0, sample=keep)
    check("tiro de robo mata outro robo (fogo amigo)",
          sim8.robot_state(1) != 1
          and sim8.var("_robots_killed") >= 1,
          "alvo estado=%d mortos=%d" % (sim8.robot_state(1),
          sim8.var("_robots_killed")))
total2 = sim8.var("_robots_total")
sim8.poke("_room_no", 6)
sim8.run(0.5)
check("dificuldade sobe: sala 6 tem mais robos e Otto mais cedo",
      sim8.var("_robots_total") > total2
      and sim8.var("_otto_timer") <= 16 * 30,
      "robos sala2=%d sala6=%d otto_timer=%d" % (
          total2, sim8.var("_robots_total"), sim8.var("_otto_timer")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

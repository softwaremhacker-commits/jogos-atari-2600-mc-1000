#!/usr/bin/env python3
"""Smoke test do binario do DARK CAVERN num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m). Os monstros sao a
struct Monster (11 bytes: fx,fy int; x,y,state,type,hp,cooldown,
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
  1. titulo -> M comeca (teclado): caverna 1, 3 vidas, municao,
     monstros; move nas 4 direcoes e diagonal; parede bloqueia
     sem matar; atira andando gastando municao; sem municao nao
     atira; recarga repoe municao.
  2. tiro mata aranha (+100, placar espelhado) e a reposicao da
     cota nasce; bolha aguenta o 1o tiro e morre no 2o (+200).
  3. monstro persegue, encosta e mata; renasce na mesma caverna.
  4. sair pela porta sem limpar nao paga bonus; com a cota
     limpa paga bonus e avanca de caverna.
  5. robo nao atira na caverna 1 e atira na 4; dificuldade sobe.
  6. fogo do joystick comeca (modo joystick): direita, baixo
     (bit Q) e tiro gastando municao.
  7. perder a ultima vida leva a tela de fim de jogo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "darkcavern"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/darkcavern-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_player_x", "_player_y", "_player_fx", "_player_fy",
             "_level_no", "_score", "_lives", "_ammo",
             "_monsters_alive", "_monsters_total", "_monsters_left",
             "_pickup_active", "_pickup_x", "_pickup_y",
             "_pickups_taken", "_pickup_timer", "_spawned_count",
             "_player_bullet_active", "_shots_fired",
             "_enemy_shots_fired", "_monsters_killed",
             "_bonus_last", "_death_cause", "_entry_side",
             "_game_state", "_monsters", "_vwall", "_hwall",
             "_invuln", "_control_joystick_mode", "_ticks"):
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

    def monster_addr(self, i):
        return symbols["_monsters"] + i * 11

    def monster_state(self, i):
        return self.m.memory[self.monster_addr(i) + 6]

    def monster_hp(self, i):
        return self.m.memory[self.monster_addr(i) + 8]

    def poke_monster(self, i, x, y, state=1, mtype=0, hp=1,
                     cooldown=200):
        addr = self.monster_addr(i)
        for off, val in ((0, x << 4), (2, y << 4)):
            self.m.memory[addr + off] = val & 0xFF
            self.m.memory[addr + off + 1] = (val >> 8) & 0xFF
        self.m.memory[addr + 4] = x
        self.m.memory[addr + 5] = y
        self.m.memory[addr + 6] = state
        self.m.memory[addr + 7] = mtype
        self.m.memory[addr + 8] = hp
        self.m.memory[addr + 9] = cooldown
        self.m.memory[addr + 10] = 0

    def only_monsters(self, keep, left=None, spawned=None):
        for i in range(7):
            if i not in keep:
                self.m.memory[self.monster_addr(i) + 6] = 0
        self.poke("_monsters_alive", len(keep))
        if left is not None:
            self.poke("_monsters_left", left)
        if spawned is not None:
            self.poke("_spawned_count", spawned)

    def no_pickup(self):
        self.poke("_pickup_active", 0)
        self.poke("_pickup_timer", 9999)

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
    palette = [(0, 200, 0), (240, 220, 0), (0, 40, 160), (220, 30, 30)]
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


def wait_title(sim):
    # titulo leva ~2 s simulados p/ desenhar; espera a varredura
    for _ in range(60):
        if sim.reg7_writes > 30:
            return
        sim.run(0.1)


def wait_frames(sim, frames=10):
    # espera a cena desenhar e o laco do jogo rodar quadros
    target = sim.reg7_writes + frames * 5
    for _ in range(80):
        if sim.reg7_writes >= target:
            return
        sim.run(0.1)


def press_start(sim, line, mask):
    # segura o fogo ate o jogo comecar (titulo desenha texto
    # piscante entre varreduras; toque curto pode passar)
    sim.pressed[line] = mask
    for _ in range(40):
        if sim.var("_game_state") == 1:
            break
        sim.run(0.1)
    sim.pressed[line] = 0
    sim.run(0.3)
    wait_frames(sim)


def start_keyboard():
    sim = Sim()
    wait_title(sim)
    press_start(sim, 5, 0x02)           # M comeca (teclado)
    return sim


def find_corridor(sim, walls_needed):
    for r in range(5):
        if all(sim.vwall(c, r) == 0 for c in walls_needed):
            return r
    return None


def settle_player(sim, x, y):
    def sample(s):
        s.poke_player(x, y)
        s.poke("_invuln", 60)
    sim.run(0.3, sample=sample)


def find_cell(sim, direction):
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
            return 12 + 21 * c - 4, 28 + 34 * r
    return 50, 96


def find_vwall(sim):
    for c in range(5):
        for r in range(5):
            if sim.vwall(c, r):
                return c, r
    return None


def best_frame(sim, frames=24, sample=None):
    best = (0, None)
    for _ in range(frames):
        sim.run(0.02, sample=sample)
        counts = sim.colors()
        score_img = counts[0] * 2 + counts[1] * 3 + counts[3] * 3
        if score_img > best[0]:
            best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    snap = best[1]

    class Snap:
        def pixel(self, x, y):
            b = snap[y * 32 + (x >> 2)]
            return (b >> (6 - (x & 3) * 2)) & 3
    return Snap()


# ---------- cenario 1: titulo, M comeca, mover, parede, municao
sim = Sim()
wait_title(sim)
snap = best_frame(sim)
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
check("tela de titulo desenhada (fundo azul + paredes verdes)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 800
      and sim.colors()[1] > 300,
      str(sim.colors()))
save_images(snap, "/tmp/darkcavern-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

press_start(sim, 5, 0x02)               # M comeca (teclado)
check("M comeca no modo teclado: caverna 1, 3 vidas, municao, monstros",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level_no") == 1 and sim.var("_lives") == 3
      and sim.var("_ammo") >= 6
      and sim.var("_monsters_total") == 6
      and sim.var("_monsters_alive") == 3
      and sim.var("_monsters_left") == 6
      and sim.var("_pickup_active") == 1
      and sim.var("_game_state") == 1,
      "cav=%d vidas=%d mun=%d vivos=%d cota=%d" % (
          sim.var("_level_no"), sim.var("_lives"), sim.var("_ammo"),
          sim.var("_monsters_alive"), sim.var("_monsters_left")))
check("labirinto CG6 desenhado (azul + verde + amarelo)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 800
      and sim.colors()[1] > 100,
      str(sim.colors()))
walls = sum(sim.vwall(c, r) for c in range(5) for r in range(5)) + \
        sum(sim.hwall(c, r) for c in range(6) for r in range(4))
check("caverna gerada com paredes internas", walls >= 4,
      "paredes=%d" % walls)

sim.only_monsters([], left=0, spawned=6)
sim.no_pickup()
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
            px, py = 12 + 21 * c - 4, 28 + 34 * r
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

found = find_vwall(sim)
check("parede vertical p/ teste de bloqueio", found is not None,
      str(found))
if found:
    c, r = found
    wx = 21 + 21 * c
    settle_player(sim, wx - 12, 28 + 34 * r)
    sim.hold(0, 0x04, 0.8)              # P contra a parede
    check("parede bloqueia sem matar",
          sim.var("_lives") == 3 and sim.var("_player_x") < wx - 4,
          "vidas=%d x=%d parede=%d" % (sim.var("_lives"),
          sim.var("_player_x"), wx))

px, py = find_cell(sim, "right")
settle_player(sim, px, py)
sim.poke("_ammo", 6)
shots0 = sim.var("_shots_fired")
saw_bullet = [False]
sim.pressed[5] = 0x02                   # M fogo
sim.pressed[0] = 0x04                   # P andando p/ direita
sim.run(0.6, sample=lambda s: saw_bullet.__setitem__(
    0, saw_bullet[0] or s.var("_player_bullet_active") == 1))
sim.pressed[5] = sim.pressed[0] = 0
check("atira andando e gasta municao",
      sim.var("_shots_fired") > shots0 and saw_bullet[0]
      and sim.var("_player_x") > px and sim.var("_ammo") < 6,
      "tiros=%d x %d->%d mun=%d" % (sim.var("_shots_fired"), px,
      sim.var("_player_x"), sim.var("_ammo")))

sim.run(0.4)
sim.poke("_ammo", 0)
sim.no_pickup()
shots0 = sim.var("_shots_fired")
sim.hold(5, 0x02, 0.6)                  # M sem municao
check("sem municao nao atira",
      sim.var("_shots_fired") == shots0 and sim.var("_ammo") == 0,
      "tiros=%d mun=%d" % (sim.var("_shots_fired"), sim.var("_ammo")))

sim.poke("_ammo", 1)
sim.poke("_pickup_active", 1)
sim.poke("_pickup_x", sim.var("_player_x"))
sim.poke("_pickup_y", sim.var("_player_y"))
sim.run(0.5)
check("recarga repoe 6 de municao",
      sim.var("_ammo") == 7 and sim.var("_pickups_taken") >= 1
      and sim.var("_pickup_active") == 0,
      "mun=%d recargas=%d" % (sim.var("_ammo"),
      sim.var("_pickups_taken")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 50,
      str(sim.reg7_writes))

# previa de jogo: caverna 3 com os 4 monstros e recarga
sim.poke("_level_no", 3)
wait_frames(sim)


def preview_hold(s):
    s.poke_player(7, 96)
    s.poke("_invuln", 60)
    s.poke("_ammo", 9)
    s.poke_monster(0, 49, 62, mtype=0)   # aranha
    s.poke_monster(1, 91, 62, mtype=1)   # morcego
    s.poke_monster(2, 49, 130, mtype=2, hp=2)  # bolha
    s.poke_monster(3, 91, 130, mtype=3)  # robo
    s.only_monsters([0, 1, 2, 3])
    s.poke("_pickup_active", 1)
    s.poke("_pickup_x", 112)
    s.poke("_pickup_y", 96)


preview_hold(sim)
sim.poke("_invuln", 0)
sim.run(0.4)
# captura so quadro completo: caçador inteiro na VRAM
best = (0, None)
for _ in range(60):
    sim.run(0.01)
    hunter_px = sum(1 for yy in range(94, 108)
                    for xx in range(5, 17)
                    if sim.pixel(xx, yy) == 1)
    counts = sim.colors()
    score_img = counts[0] * 2 + counts[1] * 3 + counts[3] * 3
    if hunter_px >= 12 and score_img > best[0]:
        best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
snap_data = best[1]


class SnapGame:
    def pixel(self, x, y):
        b = snap_data[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


snap = SnapGame()
save_images(snap, PPM)
print("preview.png atualizado (caverna=%d)" % sim.var("_level_no"))

# ---------- cenario 2: tiro mata aranha, reposicao, bolha 2 tiros
sim2 = start_keyboard()
r = find_corridor(sim2, [1, 2, 3])
check("corredor livre p/ teste de tiro", r is not None, "linha=%s" % r)
if r is not None:
    y = 28 + 34 * r
    sim2.only_monsters([0], left=6, spawned=1)
    sim2.no_pickup()
    sim2.poke("_ammo", 12)
    sim2.poke_player(29, y)
    sim2.poke_monster(0, 92, y, mtype=0)
    sim2.run(0.2)
    sim2.hold(5, 0x02, 1.2)             # M: atira p/ direita (face)
    check("tiro mata aranha e pontua 100",
          sim2.var("_monsters_killed") >= 1
          and sim2.varu("_score") >= 100
          and sim2.var("_monsters_left") == 5,
          "mortos=%d pontos=%d restam=%d" % (
              sim2.var("_monsters_killed"), sim2.varu("_score"),
              sim2.var("_monsters_left")))
    check("placar espelhado no modo de jogo (pontos/10)",
          sim2.m.memory[0x123] == min(sim2.varu("_score") // 10, 255),
          "MC_SCOREA=%d" % sim2.m.memory[0x123])
    sim2.run(3.0)
    check("reposicao da cota nasce apos a morte",
          sim2.var("_spawned_count") >= 2
          and sim2.var("_monsters_alive") >= 1,
          "nascidos=%d vivos=%d" % (sim2.var("_spawned_count"),
          sim2.var("_monsters_alive")))

    sim2.only_monsters([0], left=1, spawned=6)
    sim2.no_pickup()
    sim2.poke("_ammo", 12)
    sim2.poke_player(29, y)
    sim2.poke_monster(0, 92, y, mtype=2, hp=2)
    sim2.run(0.2)
    score0 = sim2.varu("_score")
    saw_wounded = [False]
    sim2.pressed[5] = 0x02
    sim2.run(2.5, sample=lambda s: saw_wounded.__setitem__(
        0, saw_wounded[0] or
        (s.monster_state(0) == 1 and s.monster_hp(0) == 1)))
    sim2.pressed[5] = 0
    check("bolha aguenta o 1o tiro e morre no 2o (+200)",
          saw_wounded[0] and sim2.monster_state(0) != 1
          and sim2.varu("_score") >= score0 + 200,
          "ferida=%s estado=%d pontos %d->%d" % (
              saw_wounded[0], sim2.monster_state(0), score0,
              sim2.varu("_score")))

# ---------- cenario 3: monstro persegue e mata ao encostar
sim3 = start_keyboard()
r = find_corridor(sim3, [1, 2, 3])
if r is not None:
    y = 28 + 34 * r
    sim3.only_monsters([0], left=1, spawned=6)
    sim3.no_pickup()
    sim3.poke_player(92, y)
    sim3.poke_monster(0, 40, y, mtype=0)
    sim3.poke("_invuln", 0)
    x_start = 40
    sim3.run(1.0)
    approached = sim3.m.memory[sim3.monster_addr(0) + 4] > x_start
    sim3.run(6.0)
    check("aranha persegue o cacador", approached,
          "x %d -> %d" % (x_start,
          sim3.m.memory[sim3.monster_addr(0) + 4]))
    check("encostar em monstro mata e renasce na mesma caverna",
          sim3.var("_lives") == 2 and sim3.var("_death_cause") == 3
          and sim3.var("_level_no") == 1
          and sim3.var("_monsters_alive") >= 1
          and sim3.var("_ammo") >= 6,
          "vidas=%d causa=%d cav=%d vivos=%d mun=%d" % (
              sim3.var("_lives"), sim3.var("_death_cause"),
              sim3.var("_level_no"), sim3.var("_monsters_alive"),
              sim3.var("_ammo")))

# ---------- cenario 4: portas e bonus
sim4 = start_keyboard()
sim4.only_monsters([], left=3, spawned=3)
sim4.poke_player(112, 96)
sim4.run(0.2)
sim4.hold(0, 0x04, 1.0)                 # sai sem limpar a cota
sim4.run(0.5)
check("sair sem limpar avanca sem bonus",
      sim4.var("_level_no") == 2 and sim4.var("_bonus_last") == 0
      and sim4.var("_entry_side") == 0 and sim4.var("_player_x") < 20,
      "cav=%d bonus=%d entrada=%d x=%d" % (sim4.var("_level_no"),
      sim4.var("_bonus_last"), sim4.var("_entry_side"),
      sim4.var("_player_x")))
sim4.only_monsters([], left=0, spawned=7)
sim4.poke_player(112, 96)
sim4.run(0.2)
sim4.hold(0, 0x04, 1.0)                 # sai com a cota limpa
sim4.run(0.5)
check("sair com cota limpa paga bonus e avanca",
      sim4.var("_level_no") == 3 and sim4.var("_bonus_last") == 200
      and sim4.varu("_score") >= 200,
      "cav=%d bonus=%d pontos=%d" % (sim4.var("_level_no"),
      sim4.var("_bonus_last"), sim4.varu("_score")))

# ---------- cenario 5: robo atira so nos niveis altos; dificuldade
sim5 = start_keyboard()
r = find_corridor(sim5, [1, 2, 3])
if r is not None:
    y = 28 + 34 * r
    sim5.only_monsters([0], left=1, spawned=6)
    sim5.no_pickup()
    sim5.poke_player(92, y)
    sim5.poke_monster(0, 40, y, mtype=3, cooldown=0)

    def keep_robot(s):
        s.poke_player(92, y)
        s.poke("_invuln", 60)
        s.poke_monster(0, 40, y, mtype=3, cooldown=0)
    sim5.run(1.5, sample=keep_robot)
    check("robo nao atira na caverna 1",
          sim5.var("_enemy_shots_fired") == 0,
          "tiros inimigos=%d" % sim5.var("_enemy_shots_fired"))
    sim5.poke("_level_no", 4)
    wait_frames(sim5)
    r4 = find_corridor(sim5, [1, 2, 3])
    if r4 is not None:
        y = 28 + 34 * r4
        sim5.only_monsters([0], left=1, spawned=9)
        sim5.no_pickup()
        sim5.run(3.0, sample=keep_robot)
        check("robo atira na caverna 4",
              sim5.var("_enemy_shots_fired") >= 1,
              "tiros inimigos=%d" % sim5.var("_enemy_shots_fired"))
total4 = sim5.var("_monsters_total")
sim5.poke("_level_no", 6)
wait_frames(sim5)
check("dificuldade sobe: caverna 6 tem cota e simultaneos maiores",
      sim5.var("_monsters_total") > total4
      and sim5.var("_monsters_alive") >= 5,
      "cota cav4=%d cav6=%d vivos=%d" % (total4,
      sim5.var("_monsters_total"), sim5.var("_monsters_alive")))

# ---------- cenario 6: fogo do joystick comeca
sim6 = Sim()
wait_title(sim6)
press_start(sim6, 1, 0x20)              # fogo / tecla 9
check("fogo comeca no modo joystick",
      sim6.var("_control_joystick_mode") == 1
      and sim6.var("_lives") == 3 and sim6.var("_level_no") == 1)
sim6.only_monsters([], left=0, spawned=6)
sim6.no_pickup()
px, py = find_cell(sim6, "right")
settle_player(sim6, px, py)
x0 = sim6.var("_player_x")
sim6.hold(1, 0x10, 0.4)                 # joystick direita
check("joystick direita move", sim6.var("_player_x") >= x0 + 4,
      "player_x %d -> %d" % (x0, sim6.var("_player_x")))
px, py = find_cell(sim6, "down")
settle_player(sim6, px, py)
y0 = sim6.var("_player_y")
sim6.hold(1, 0x04, 0.4)                 # joystick baixo (bit Q)
check("joystick baixo desce no modo joystick",
      sim6.var("_player_y") >= y0 + 4,
      "player_y %d -> %d" % (y0, sim6.var("_player_y")))
sim6.poke("_ammo", 6)
shots0 = sim6.var("_shots_fired")
sim6.pressed[1] = 0x20 | 0x10           # fogo + direita
sim6.run(0.6)
sim6.pressed[1] = 0
check("joystick atira gastando municao",
      sim6.var("_shots_fired") > shots0 and sim6.var("_ammo") < 6,
      "tiros=%d mun=%d" % (sim6.var("_shots_fired"),
      sim6.var("_ammo")))
check("nao travou (halted=False)", not sim6.m.halted)

# ---------- cenario 7: fim de jogo
sim7 = start_keyboard()
sim7.only_monsters([0], left=1, spawned=6)
sim7.poke("_lives", 1)
sim7.poke_player(60, 96)
sim7.poke_monster(0, 60, 96, mtype=0)
sim7.poke("_invuln", 0)
sim7.run(4.0)
check("perder a ultima vida leva ao fim de jogo",
      sim7.var("_lives") == 0 and sim7.var("_game_state") == 2,
      "vidas=%d estado=%d" % (sim7.var("_lives"),
      sim7.var("_game_state")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

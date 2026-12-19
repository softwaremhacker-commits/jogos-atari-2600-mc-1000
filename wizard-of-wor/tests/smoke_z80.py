#!/usr/bin/env python3
"""Smoke test do binario do WIZARD OF WOR num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m). Os monstros sao a
struct Monster (10 bytes: fx,fy int; x,y,state,type,cooldown,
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
  1. titulo -> M comeca (teclado): caverna 1 simetrica e
     conectada, 3 vidas, monstros, radar; move nas 4 direcoes;
     parede bloqueia sem matar; atira; portas laterais
     teleportam para o lado oposto.
  2. tiro mata burwor (+100, placar espelhado) e a reposicao
     da cota nasce.
  3. caverna 3: garwor/thorwor invisiveis no labirinto e
     visiveis no radar; tiro mata garwor (+200) e thorwor (+500).
  4. monstro persegue, encosta e mata; renasce na mesma caverna.
  5. Worluk foge e escapa pela porta: proxima caverna sem
     pontos dobrados.
  6. matar o Worluk (+1000) arma pontos dobrados e chama o
     mago, que se teleporta e atira; matar o mago (+2500)
     avanca para a caverna dobrada (burwor vale 200).
  7. fogo do joystick comeca (modo joystick): direita, baixo
     (bit Q) e tiro.
  8. perder a ultima vida leva a tela de fim de jogo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "wizardofwor"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/wizardofwor-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_player_x", "_player_y", "_player_fx", "_player_fy",
             "_level_no", "_score", "_lives",
             "_monsters_alive", "_monsters_total", "_monsters_left",
             "_player_bullet_active", "_shots_fired",
             "_enemy_shots_fired", "_monsters_killed",
             "_death_cause", "_game_state", "_monsters",
             "_vwall", "_hwall", "_invuln", "_phase",
             "_double_points", "_double_next", "_special_active",
             "_special_kind", "_special_x", "_special_y",
             "_special_fx", "_special_fy", "_special_state",
             "_special_timer", "_worluk_killed", "_wizard_killed",
             "_worluk_escaped", "_wizard_teleports",
             "_invisible_alive", "_radar_dots", "_spawned_count",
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
        return symbols["_monsters"] + i * 10

    def monster_state(self, i):
        return self.m.memory[self.monster_addr(i) + 6]

    def poke_monster(self, i, x, y, state=1, mtype=0, cooldown=200):
        addr = self.monster_addr(i)
        for off, val in ((0, x << 4), (2, y << 4)):
            self.m.memory[addr + off] = val & 0xFF
            self.m.memory[addr + off + 1] = (val >> 8) & 0xFF
        self.m.memory[addr + 4] = x
        self.m.memory[addr + 5] = y
        self.m.memory[addr + 6] = state
        self.m.memory[addr + 7] = mtype
        self.m.memory[addr + 8] = cooldown
        self.m.memory[addr + 9] = 0

    def only_monsters(self, keep, left=None, spawned=None):
        for i in range(5):
            if i not in keep:
                self.m.memory[self.monster_addr(i) + 6] = 0
        self.poke("_monsters_alive", len(keep))
        if left is not None:
            self.poke("_monsters_left", left)
        if spawned is not None:
            self.poke("_spawned_count", spawned)

    def poke_special(self, x, y):
        self.poke("_special_x", x)
        self.poke("_special_y", y)
        self.poke("_special_fx", x << 4)
        self.poke("_special_fy", y << 4)

    def vwall(self, c, r):
        return self.m.memory[symbols["_vwall"] + c * 4 + r]

    def hwall(self, c, r):
        return self.m.memory[symbols["_hwall"] + c * 3 + r]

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
    for _ in range(60):
        if sim.reg7_writes > 30:
            return
        sim.run(0.1)


def wait_frames(sim, frames=10):
    target = sim.reg7_writes + frames * 5
    for _ in range(80):
        if sim.reg7_writes >= target:
            return
        sim.run(0.1)


def press_start(sim, line, mask):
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


def find_corridor(sim):
    for r in range(4):
        if all(sim.vwall(c, r) == 0 for c in (1, 2, 3)):
            return r
    return None


def settle_player(sim, x, y):
    def sample(s):
        s.poke_player(x, y)
        s.poke("_invuln", 600)
    sim.run(0.3, sample=sample)


def hold_safe(sim, line, mask, sec):
    sim.pressed[line] = mask
    sim.run(sec, sample=lambda s: s.poke("_invuln", 600))
    sim.pressed[line] = 0


def find_cell(sim, direction):
    for c in range(6):
        for r in range(4):
            if direction == "right" and (c > 4 or sim.vwall(c, r)):
                continue
            if direction == "left" and (c < 1 or sim.vwall(c - 1, r)):
                continue
            if direction == "up" and (r < 1 or sim.hwall(c, r - 1)):
                continue
            if direction == "down" and (r > 2 or sim.hwall(c, r)):
                continue
            return 7 + 21 * c, 22 + 34 * r
    return 49, 56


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


def maze_symmetric_connected(sim):
    for c in range(5):
        for r in range(4):
            if sim.vwall(c, r) != sim.vwall(4 - c, r):
                return False
    for c in range(6):
        for r in range(3):
            if sim.hwall(c, r) != sim.hwall(5 - c, r):
                return False
    seen = {(0, 1)}
    stack = [(0, 1)]
    while stack:
        c, r = stack.pop()
        for nc, nr, wall in (
                (c + 1, r, sim.vwall(c, r) if c < 5 else 1),
                (c - 1, r, sim.vwall(c - 1, r) if c > 0 else 1),
                (c, r + 1, sim.hwall(c, r) if r < 3 else 1),
                (c, r - 1, sim.hwall(c, r - 1) if r > 0 else 1)):
            if 0 <= nc < 6 and 0 <= nr < 4 and not wall \
                    and (nc, nr) not in seen:
                seen.add((nc, nr))
                stack.append((nc, nr))
    return len(seen) == 24


# ---------- cenario 1: titulo, M comeca, mover, parede, portas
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
save_images(snap, "/tmp/wizardofwor-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

press_start(sim, 5, 0x02)               # M comeca (teclado)
check("M comeca no modo teclado: caverna 1, 3 vidas, monstros, radar",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level_no") == 1 and sim.var("_lives") == 3
      and sim.var("_monsters_total") == 6
      and sim.var("_monsters_alive") == 4
      and sim.var("_monsters_left") == 6
      and sim.var("_phase") == 0 and sim.var("_double_points") == 1
      and sim.var("_game_state") == 1,
      "cav=%d vidas=%d vivos=%d cota=%d" % (
          sim.var("_level_no"), sim.var("_lives"),
          sim.var("_monsters_alive"), sim.var("_monsters_left")))
check("labirinto simetrico e conectado", maze_symmetric_connected(sim))
check("labirinto CG6 + radar desenhados (azul + verde + amarelo)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 800
      and sim.colors()[1] > 100,
      str(sim.colors()))
saw_radar = [False]
def radar_sample(s):
    s.poke("_invuln", 600)
    saw_radar[0] = saw_radar[0] or s.var("_radar_dots") >= 5
sim.run(0.6, sample=radar_sample)
check("radar mostra guerreiro + monstros", saw_radar[0],
      "pontos=%d" % sim.var("_radar_dots"))

sim.only_monsters([], left=0, spawned=6)
# impede a fase do Worluk durante os testes de movimento
sim.poke("_monsters_left", 1)
for name, line, mask, axis, delta, direction in (
        ("P move para a direita", 0, 0x04, "_player_x", 1, "right"),
        ("O move para a esquerda", 7, 0x02, "_player_x", -1, "left"),
        ("Q move para cima (teclado)", 1, 0x04, "_player_y", -1, "up"),
        ("A move para baixo", 1, 0x01, "_player_y", 1, "down")):
    px, py = find_cell(sim, direction)
    settle_player(sim, px, py)
    before = sim.var(axis)
    hold_safe(sim, line, mask, 0.4)
    moved = (sim.var(axis) - before) * delta
    check(name, moved >= 4, "%s %d -> %d" % (axis, before,
          sim.var(axis)))

found = None
for c in range(5):
    for r in range(4):
        if sim.vwall(c, r):
            found = (c, r)
            break
    if found:
        break
check("parede vertical p/ teste de bloqueio", found is not None,
      str(found))
if found:
    c, r = found
    wx = 21 + 21 * c
    settle_player(sim, wx - 12, 22 + 34 * r)
    hold_safe(sim, 0, 0x04, 0.8)        # P contra a parede
    check("parede bloqueia sem matar",
          sim.var("_lives") == 3 and sim.var("_player_x") < wx - 4,
          "vidas=%d x=%d parede=%d" % (sim.var("_lives"),
          sim.var("_player_x"), wx))

settle_player(sim, 7, 79)
hold_safe(sim, 0, 0x04, 0.2)            # encara a direita no corredor
shots0 = sim.var("_shots_fired")
saw_bullet = [False]
sim.pressed[5] = 0x02                   # M fogo no corredor das portas
def fire_sample(s):
    s.poke("_invuln", 600)
    saw_bullet[0] = saw_bullet[0] or s.var("_player_bullet_active") == 1
sim.run(0.6, sample=fire_sample)
sim.pressed[5] = 0
check("fogo atira", sim.var("_shots_fired") > shots0 and saw_bullet[0],
      "tiros=%d" % sim.var("_shots_fired"))

settle_player(sim, 8, 79)
hold_safe(sim, 7, 0x02, 0.35)                 # O: sai pela porta esquerda
check("porta esquerda teleporta para a direita",
      sim.var("_player_x") > 90, "x=%d" % sim.var("_player_x"))
settle_player(sim, 114, 79)
hold_safe(sim, 0, 0x04, 0.35)                 # P: sai pela porta direita
check("porta direita teleporta para a esquerda",
      sim.var("_player_x") < 30, "x=%d" % sim.var("_player_x"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 50,
      str(sim.reg7_writes))

# previa de jogo: caverna 3, burwor visivel, invisiveis no radar
sim.poke("_level_no", 3)
wait_frames(sim)


def preview_hold(s):
    s.poke_player(7, 79)
    s.poke("_invuln", 600)
    s.poke_monster(0, 49, 56, mtype=0)   # burwor visivel
    s.poke_monster(1, 91, 56, mtype=1)   # garwor invisivel
    s.poke_monster(2, 49, 124, mtype=2)  # thorwor invisivel
    s.poke_monster(3, 91, 124, mtype=0)  # burwor
    s.only_monsters([0, 1, 2, 3])


preview_hold(sim)
sim.run(0.4, sample=lambda s: s.poke("_invuln", 600))
best = (0, None)
for _ in range(60):
    sim.run(0.01)
    hunter_px = sum(1 for yy in range(77, 91)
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


save_images(SnapGame(), PPM)
print("preview.png atualizado (caverna=%d)" % sim.var("_level_no"))

# ---------- cenario 2: tiro mata burwor, reposicao nasce
sim2 = start_keyboard()
r = find_corridor(sim2)
check("corredor livre p/ teste de tiro", r is not None, "linha=%s" % r)
if r is not None:
    y = 22 + 34 * r
    sim2.only_monsters([0], left=6, spawned=1)
    sim2.poke_player(29, y)
    sim2.poke_monster(0, 92, y, mtype=0)
    sim2.run(0.2)
    hold_safe(sim2, 5, 0x02, 1.2)             # M: atira p/ direita (face)
    check("tiro mata burwor e pontua 100",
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

# ---------- cenario 3: invisiveis so no radar; garwor/thorwor
sim3 = start_keyboard()
sim3.poke("_level_no", 3)
wait_frames(sim3)
check("caverna 3 tem garwor/thorwor invisiveis vivos",
      sim3.var("_invisible_alive") >= 2
      and sim3.var("_monsters_alive") == 5,
      "invisiveis=%d vivos=%d" % (sim3.var("_invisible_alive"),
      sim3.var("_monsters_alive")))
r = find_corridor(sim3)
if r is not None:
    y = 22 + 34 * r
    sim3.only_monsters([0], left=10, spawned=5)
    sim3.poke_player(29, y)
    sim3.poke_monster(0, 92, y, mtype=1)    # garwor
    seen = {"maze_blue": False, "radar_green": False}

    def sample_invisible(s):
        mx = s.m.memory[s.monster_addr(0) + 4]
        my = s.m.memory[s.monster_addr(0) + 5]
        if s.monster_state(0) == 1 and s.pixel(mx + 4, my + 5) == 2:
            seen["maze_blue"] = True
        rx = 8 + ((mx + 4) * 7 >> 3)
        ry = 162 + ((my - 9) >> 3)
        if s.pixel(rx, ry) == 0 or s.pixel(rx + 1, ry) == 0:
            seen["radar_green"] = True
    sim3.run(0.8, sample=sample_invisible)
    check("garwor invisivel no labirinto e verde no radar",
          seen["maze_blue"] and seen["radar_green"], str(seen))
    score0 = sim3.varu("_score")
    sim3.poke_player(29, y)
    sim3.poke_monster(0, 92, y, mtype=1)
    sim3.run(0.2)
    hold_safe(sim3, 5, 0x02, 1.2)
    check("tiro mata garwor invisivel (+200)",
          sim3.monster_state(0) != 1
          and sim3.varu("_score") >= score0 + 200,
          "estado=%d pontos %d->%d" % (sim3.monster_state(0),
          score0, sim3.varu("_score")))
    sim3.only_monsters([0], left=9, spawned=6)
    sim3.poke_player(29, y)
    sim3.poke_monster(0, 92, y, mtype=2)    # thorwor
    sim3.run(0.2)
    score0 = sim3.varu("_score")
    hold_safe(sim3, 5, 0x02, 1.2)
    check("tiro mata thorwor invisivel (+500)",
          sim3.monster_state(0) != 1
          and sim3.varu("_score") >= score0 + 500,
          "estado=%d pontos %d->%d" % (sim3.monster_state(0),
          score0, sim3.varu("_score")))

# ---------- cenario 4: monstro persegue e mata ao encostar
sim4 = start_keyboard()
r = find_corridor(sim4)
if r is not None:
    y = 22 + 34 * r
    sim4.only_monsters([0], left=1, spawned=6)
    sim4.poke_player(92, y)
    sim4.poke_monster(0, 40, y, mtype=0, cooldown=255)
    sim4.poke("_invuln", 0)
    x_start = 40

    def keep_cooldown(s):
        s.m.memory[s.monster_addr(0) + 8] = 255
    sim4.run(1.0, sample=keep_cooldown)
    approached = sim4.m.memory[sim4.monster_addr(0) + 4] > x_start
    sim4.run(6.0, sample=keep_cooldown)
    check("burwor persegue o guerreiro", approached,
          "x %d -> %d" % (x_start,
          sim4.m.memory[sim4.monster_addr(0) + 4]))
    check("encostar em monstro mata e renasce na mesma caverna",
          sim4.var("_lives") == 2 and sim4.var("_death_cause") == 3
          and sim4.var("_level_no") == 1
          and sim4.var("_monsters_alive") >= 1,
          "vidas=%d causa=%d cav=%d vivos=%d" % (
              sim4.var("_lives"), sim4.var("_death_cause"),
              sim4.var("_level_no"), sim4.var("_monsters_alive")))

# ---------- cenario 5: Worluk escapa pela porta
sim5 = start_keyboard()
sim5.only_monsters([], left=0, spawned=6)
sim5.run(1.0)
check("limpar a cota chama o Worluk",
      sim5.var("_phase") == 1 and sim5.var("_special_kind") == 1
      and sim5.var("_special_active") == 1,
      "fase=%d tipo=%d" % (sim5.var("_phase"),
      sim5.var("_special_kind")))
sim5.run(6.0)
check("Worluk escapa: proxima caverna sem pontos dobrados",
      sim5.var("_worluk_escaped") == 1
      and sim5.var("_level_no") == 2
      and sim5.var("_double_points") == 1
      and sim5.var("_phase") == 0,
      "escapou=%d cav=%d x2=%d" % (sim5.var("_worluk_escaped"),
      sim5.var("_level_no"), sim5.var("_double_points")))

# ---------- cenario 6: matar Worluk -> mago -> caverna dobrada
sim6 = start_keyboard()
sim6.only_monsters([], left=0, spawned=6)
sim6.run(1.0)
sim6.poke_player(29, 79)
sim6.poke("_invuln", 600)
sim6.poke_special(92, 79)
sim6.run(0.2)
sim6.hold(5, 0x02, 1.5)                 # atira no Worluk fugindo
check("matar o Worluk (+1000) arma x2 e chama o mago",
      sim6.var("_worluk_killed") == 1
      and sim6.var("_double_next") == 1
      and sim6.varu("_score") >= 1000
      and sim6.var("_phase") == 2 and sim6.var("_special_kind") == 2,
      "worluk=%d x2prox=%d pontos=%d fase=%d" % (
          sim6.var("_worluk_killed"), sim6.var("_double_next"),
          sim6.varu("_score"), sim6.var("_phase")))

def keep_invuln(s):
    s.poke("_invuln", 600)
sim6.run(4.0, sample=keep_invuln)
check("mago se teleporta e atira",
      sim6.var("_wizard_teleports") >= 1
      and sim6.var("_enemy_shots_fired") >= 1,
      "teleportes=%d tiros inimigos=%d" % (
          sim6.var("_wizard_teleports"),
          sim6.var("_enemy_shots_fired")))
sim6.poke_player(29, 79)
sim6.poke("_invuln", 600)
sim6.poke_special(92, 79)
sim6.poke("_special_timer", 9999)
sim6.run(0.2)
score0 = sim6.varu("_score")
sim6.hold(5, 0x02, 1.5)                 # atira no mago
sim6.run(1.0, sample=keep_invuln)
check("matar o mago (+2500) avanca p/ caverna dobrada",
      sim6.var("_wizard_killed") == 1
      and sim6.varu("_score") >= score0 + 2500
      and sim6.var("_level_no") == 2
      and sim6.var("_double_points") == 2
      and sim6.var("_phase") == 0,
      "mago=%d pontos %d->%d cav=%d x2=%d" % (
          sim6.var("_wizard_killed"), score0, sim6.varu("_score"),
          sim6.var("_level_no"), sim6.var("_double_points")))
r = find_corridor(sim6)
if r is not None:
    y = 22 + 34 * r
    sim6.only_monsters([0], left=8, spawned=1)
    sim6.poke_player(29, y)
    sim6.poke_monster(0, 92, y, mtype=0)
    sim6.run(0.2)
    score0 = sim6.varu("_score")
    hold_safe(sim6, 5, 0x02, 1.2)
    check("na caverna dobrada burwor vale 200",
          sim6.varu("_score") >= score0 + 200,
          "pontos %d->%d" % (score0, sim6.varu("_score")))

# ---------- cenario 7: fogo do joystick comeca
sim7 = Sim()
wait_title(sim7)
press_start(sim7, 1, 0x20)              # fogo / tecla 9
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var("_lives") == 3 and sim7.var("_level_no") == 1)
sim7.only_monsters([], left=1, spawned=6)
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
shots0 = sim7.var("_shots_fired")
sim7.pressed[1] = 0x20 | 0x10           # fogo + direita
sim7.run(0.6)
sim7.pressed[1] = 0
check("joystick atira", sim7.var("_shots_fired") > shots0,
      "tiros=%d" % sim7.var("_shots_fired"))
check("nao travou (halted=False)", not sim7.m.halted)

# ---------- cenario 8: fim de jogo
sim8 = start_keyboard()
sim8.only_monsters([0], left=1, spawned=6)
sim8.poke("_lives", 1)
sim8.poke_player(60, 79)
sim8.poke_monster(0, 60, 79, mtype=0)
sim8.poke("_invuln", 0)
sim8.run(4.0)
check("perder a ultima vida leva ao fim de jogo",
      sim8.var("_lives") == 0 and sim8.var("_game_state") == 2,
      "vidas=%d estado=%d" % (sim8.var("_lives"),
      sim8.var("_game_state")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Smoke test do SPACE INVADERS MC-1000 num emulador Z80 generico.

Uso: python3 tests/smoke_z80.py cg6|rg6 [binario]
Roda a versao escolhida (CG6 128x192 4 cores ou RG6 256x192
branco/preto) e salva preview-<modo>.png e
preview-title-<modo>.png no diretorio corrente.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000). Variaveis do jogo sao lidas da memoria pelos
enderecos do .map do build (-m).

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF (IOA entrada, IOB saida): o latch de
linha (reg 14) so e aceito com IOA saida e a leitura da matriz
(reg 15) so devolve dados com IOB entrada. Se o jogo nao
reescrever o reg7 a cada varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): Y/joy-esq=08 1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): marcha da formacao, O/P movem
     o canhao, aceleracao com poucos invasores, tiros invasores
     retos e em zigue-zague, tiro mata invasor e pontua (com vida
     extra aos 1500), escudo desgasta com tiro do jogador,
     nave-mae aparece e e derrubada, tiro invasor mata o canhao,
     onda limpa avanca para a onda 2 mais baixa com escudos novos.
  2. fogo do joystick comeca (modo joystick): lados e fogo
     funcionam; invasao (formacao no nivel do canhao) encerra a
     partida e o fogo volta ao titulo.
"""
import os
import re
import sys

sys.path.insert(0, os.path.expanduser(
    "~/.local/lib/python3.12/site-packages"))
import z80  # noqa: E402

MODE = sys.argv[1] if len(sys.argv) > 1 else "cg6"
BIN = sys.argv[2] if len(sys.argv) > 2 else "invaders-" + MODE
RG6 = MODE == "rg6"
SCR_W = 256 if RG6 else 128
INV_W = 16 if RG6 else 12
COL_SP = 32 if RG6 else 19
CANNON_W = 18 if RG6 else 14
MOTH_W = 24 if RG6 else 16
SHIELD_X = [26, 82, 138, 194] if RG6 else [12, 40, 72, 100]
SHIELD_W = 28 if RG6 else 16
SHIELD_CELLS_FULL = 384 if RG6 else 160
VIDEO_PORT = 0x9E if RG6 else 0x98

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_wave", "_invaders_alive",
             "_cannon_x", "_formation_x", "_formation_y",
             "_march_interval", "_march_steps", "_kills",
             "_shots_fired", "_enemy_shots", "_enemy_fire_timer",
             "_mothership_active", "_mothership_x",
             "_mothership_timer", "_mothership_kills",
             "_shield_cells", "_game_state", "_invasion",
             "_eshot_active", "_eshot_x", "_eshot_y", "_eshot_type",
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

    def arr(self, name, i):
        addr = symbols[name] + 2 * i
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def poke(self, name, value, i=0):
        addr = symbols[name] + 2 * i
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def colors(self):
        counts = [0, 0, 0, 0]
        for i in range(0x8000, 0x8000 + 6144):
            b = self.m.memory[i]
            if RG6:
                counts[1] += bin(b).count("1")
                counts[0] += 8 - bin(b).count("1")
            else:
                for shift in (6, 4, 2, 0):
                    counts[(b >> shift) & 3] += 1
        return counts

    def pixel(self, x, y):
        if RG6:
            b = self.m.memory[0x8000 + y * 32 + (x >> 3)]
            return (b >> (7 - (x & 7))) & 1
        b = self.m.memory[0x8000 + y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


def save_image(sim, png):
    if RG6:
        palette = [(0, 0, 0), (255, 255, 255)]
        scale = 3
    else:
        palette = [(0, 200, 0), (240, 220, 0), (0, 60, 220),
                   (220, 30, 30)]
        scale = 4
    try:
        from PIL import Image
    except ImportError:
        return False
    img = Image.new("RGB", (SCR_W, 192))
    img.putdata([palette[sim.pixel(x, y)]
                 for y in range(192) for x in range(SCR_W)])
    img = img.resize((SCR_W * scale, 192 * scale), Image.NEAREST)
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


def wait_title(sim):
    # titulo RG6 (texto escala 5) demora mais p/ desenhar
    for _ in range(24):
        sim.run(0.25)
        if 0xFD in sim.latches_seen:
            break
    sim.run(0.3)


# ---------- cenario 1: titulo, teclado, mecanicas centrais
sim = Sim()
wait_title(sim)
check("video %s (porta 0x80=0x%02X)" % (MODE.upper(), VIDEO_PORT),
      sim.video_mode == VIDEO_PORT, hex(sim.video_mode or 0))
check("reg7 configurado no titulo (IOA saida, IOB entrada)",
      (sim.ay_regs[7] & 0xC0) == 0x40, hex(sim.ay_regs[7]))
check("sem violacao de direcao do AY",
      sim.direction_violations == 0, str(sim.direction_violations))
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
if RG6:
    check("titulo RG6 desenhado (branco sobre preto)",
          sim.colors()[1] > 1500, str(sim.colors()))
else:
    check("titulo CG6 desenhado (azul + fileiras coloridas)",
          sim.colors()[2] > 15000 and sim.colors()[3] > 200
          and sim.colors()[0] > 300 and sim.colors()[1] > 300,
          str(sim.colors()))
save_image(sim, "preview-title-%s.png" % MODE)
print("preview-title-%s.png atualizado" % MODE)

sim.press(5, 0x02, 0.8)                 # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: 3 vidas, onda 1, 36 invasores",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_lives") == 3 and sim.var("_wave") == 1
      and sim.var("_invaders_alive") == 36
      and sim.varu("_score") == 0 and sim.var("_game_state") == 1,
      "vidas=%d onda=%d vivos=%d" % (sim.var("_lives"),
      sim.var("_wave"), sim.var("_invaders_alive")))
form_y0 = sim.var("_formation_y")

# previa da partida: nave-mae cruzando, tiro invasor e tiro do jogador
sim.poke("_mothership_timer", 1)
sim.poke("_enemy_fire_timer", 1)
sim.run(0.8)
sim.poke("_mothership_x", SCR_W // 3)
sim.pressed[5] = 0x02                   # M atira
sim.run(0.2)
sim.pressed[5] = 0
# melhor quadro de uma janela (evita capturar no meio do passo
# da marcha, com a formacao parcialmente apagada)
best = (0, None)
for _ in range(25):
    sim.run(0.02)
    c = sim.colors()
    n = c[1] if RG6 else c[0] + c[1] + c[3]
    if n > best[0]:
        best = (n, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        if RG6:
            return (best[1][y * 32 + (x >> 3)] >> (7 - (x & 7))) & 1
        return (best[1][y * 32 + (x >> 2)] >>
                (6 - (x & 3) * 2)) & 3


save_image(Snap(), "preview-%s.png" % MODE)
print("preview-%s.png atualizado (nave-mae=%d tiros-invasores=%d)"
      % (MODE, sim.var("_mothership_active"),
         sim.var("_enemy_shots")))
sim.run(0.8)
for i in range(3):
    sim.poke("_eshot_active", 0, i)
sim.poke("_enemy_shots", 0)
sim.poke("_enemy_fire_timer", 9999)

x0 = sim.var("_cannon_x")
sim.hold(0, 0x04, 0.6)                  # P direita
check("P move o canhao para a direita",
      sim.var("_cannon_x") >= x0 + 10,
      "cannon_x %d -> %d" % (x0, sim.var("_cannon_x")))
x1 = sim.var("_cannon_x")
sim.hold(7, 0x02, 0.6)                  # O esquerda
check("O move o canhao para a esquerda",
      sim.var("_cannon_x") <= x1 - 10,
      "cannon_x %d -> %d" % (x1, sim.var("_cannon_x")))

steps0 = sim.var("_march_steps")
fx0 = sim.var("_formation_x")
sim.run(3)
check("formacao marcha (passos e deslocamento)",
      sim.var("_march_steps") >= steps0 + 2
      and sim.var("_formation_x") != fx0,
      "passos %d->%d form_x %d->%d" % (steps0,
      sim.var("_march_steps"), fx0, sim.var("_formation_x")))

interval0 = sim.var("_march_interval")
poke_hold(sim, {"_invaders_alive": 6, "_march_timer": 1}, 1.2)
check("formacao acelera com poucos invasores",
      sim.var("_march_interval") < interval0
      and sim.var("_march_interval") <= 6,
      "intervalo %d -> %d" % (interval0, sim.var("_march_interval")))
sim.poke("_invaders_alive", 36)

# tiros invasores: reto e zigue-zague (canhao se mexendo p/ nao morrer)
types_seen = set()
max_eshots = [0]


def sample_eshots(s):
    if "_invuln" in symbols:
        s.poke("_invuln", 90)
    max_eshots[0] = max(max_eshots[0], s.var("_enemy_shots"))
    for i in range(3):
        if s.arr("_eshot_active", i):
            types_seen.add(s.arr("_eshot_type", i))


sim.poke("_enemy_fire_timer", 1)
for k in range(30):
    if types_seen >= {0, 1}:
        break
    sim.hold(0 if k % 2 == 0 else 7, 0x04 if k % 2 == 0 else 0x02,
             0.4, sample=sample_eshots)
check("invasores atiram de volta (reto e zigue-zague)",
      max_eshots[0] >= 1 and types_seen >= {0, 1},
      "max-simultaneos=%d tipos=%s" % (max_eshots[0],
      sorted(types_seen)))

# tiro mata invasor da fileira de baixo (+10) e cruza os 1500
sim.poke("_score", 1490)
gaps = [SHIELD_X[0] - 6] + \
       [(SHIELD_X[i] + SHIELD_W + SHIELD_X[i + 1]) // 2
        for i in range(3)] + [SHIELD_X[3] + SHIELD_W + 6]
aim = None
for _ in range(24):                     # espera alinhamento util
    fx = sim.var("_formation_x")
    for col in range(6):
        ix = fx + col * COL_SP
        for gap in gaps:
            if ix + 2 <= gap <= ix + INV_W - 3:
                aim = gap
    if aim is not None:
        break
    poke_hold(sim, {"_enemy_fire_timer": 9999, "_invuln": 90}, 0.5)
poke_hold(sim, {"_march_timer": 9999, "_enemy_fire_timer": 9999}, 0.1)
if aim is None:                         # mira o centro da coluna 2
    aim = fx + 2 * COL_SP + INV_W // 2
cannon_target = aim - (CANNON_W // 2 - 1)


def aim_sample(s):
    s.poke("_enemy_fire_timer", 9999)
    if "_march_timer" in symbols:
        s.poke("_march_timer", 9999)
    s.poke("_cannon_x", cannon_target)


kills0 = sim.var("_kills")
sim.run(0.3, sample=aim_sample)
sim.pressed[5] = 0x02
sim.run(0.2, sample=aim_sample)
sim.pressed[5] = 0
sim.run(1.2, sample=aim_sample)
check("tiro do jogador mata invasor e pontua",
      sim.var("_kills") > kills0 and sim.varu("_score") >= 1500
      and sim.var("_invaders_alive") == 35,
      "mortes=%d pontos=%d vivos=%d fx=%d aim=%d cannon=%d" % (
          sim.var("_kills"), sim.varu("_score"),
          sim.var("_invaders_alive"), sim.var("_formation_x"), aim,
          sim.var("_cannon_x")))
check("vida extra aos 1500 pontos", sim.var("_lives") == 4,
      "vidas=%d" % sim.var("_lives"))
check("placar espelhado em MC_SCOREA (pontos/10)",
      sim.m.memory[0x123] == min(255, sim.varu("_score") // 10),
      "MC_SCOREA=%d" % sim.m.memory[0x123])

# escudo desgasta com tiro do jogador
cells0 = sim.var("_shield_cells")
cannon_target = SHIELD_X[0] + 3 - (CANNON_W // 2 - 1)
sim.run(0.3, sample=aim_sample)
sim.pressed[5] = 0x02
sim.run(0.2, sample=aim_sample)
sim.pressed[5] = 0
sim.run(0.8, sample=aim_sample)
check("escudo desgasta com tiro do jogador",
      sim.var("_shield_cells") < cells0,
      "celulas %d -> %d" % (cells0, sim.var("_shield_cells")))

# nave-mae: aparece e e derrubada (marcha congelada p/ mira)
score0 = sim.varu("_score")
fx = sim.var("_formation_x")
moth_aim = None
for cand in range(4, SCR_W - 4):
    if any(sx - 2 <= cand < sx + SHIELD_W + 1 for sx in SHIELD_X):
        continue
    if any(fx + col * COL_SP - 2 <= cand
           < fx + col * COL_SP + INV_W + 1 for col in range(6)):
        continue
    if moth_aim is None or \
            abs(cand - SCR_W // 2) < abs(moth_aim - SCR_W // 2):
        moth_aim = cand
cannon_target = moth_aim - (CANNON_W // 2 - 1)


def moth_sample(s):
    aim_sample(s)
    s.poke("_mothership_active", 1)
    s.poke("_mothership_x", moth_aim - MOTH_W // 2)


sim.run(0.3, sample=moth_sample)
sim.pressed[5] = 0x02
sim.run(0.2, sample=moth_sample)
sim.pressed[5] = 0
sim.run(1.8, sample=moth_sample)
sim.poke("_mothership_active", 0)
sim.poke("_mothership_timer", 9999)
check("nave-mae derrubada vale bonus",
      sim.var("_mothership_kills") >= 1
      and sim.varu("_score") >= score0 + 50,
      "naves=%d pontos %d->%d fx=%d moth_aim=%d cannon=%d" % (
          sim.var("_mothership_kills"), score0, sim.varu("_score"),
          sim.var("_formation_x"), moth_aim, sim.var("_cannon_x")))

# tiro invasor mata o canhao (poke do tiro sobre ele)
sim.run(1)                              # invulnerabilidade expira
lives0 = sim.var("_lives")
sim.poke("_cannon_x", gaps[1] - CANNON_W // 2)
sim.run(0.2)
cx = sim.var("_cannon_x")
sim.poke("_eshot_active", 1, 0)
sim.poke("_eshot_type", 0, 0)
sim.poke("_eshot_x", cx + 3, 0)
sim.poke("_eshot_y", 150, 0)
sim.poke("_enemy_shots", 1)
sim.run(2.2)
check("tiro invasor mata o canhao e ele renasce",
      sim.var("_lives") == lives0 - 1
      and sim.var("_game_state") == 1,
      "vidas %d -> %d" % (lives0, sim.var("_lives")))

# onda limpa: onda 2 mais baixa, escudos restaurados
sim.poke("_invaders_alive", 0)
for _ in range(10):
    sim.run(0.5)
    if sim.var("_wave") == 2:
        break
sim.run(0.5)
check("onda limpa avanca: onda 2 mais baixa, escudos novos",
      sim.var("_wave") == 2 and sim.var("_invaders_alive") == 36
      and sim.var("_formation_y") == form_y0 + 7
      and sim.var("_shield_cells") == SHIELD_CELLS_FULL,
      "onda=%d vivos=%d form_y %d->%d celulas=%d" % (
          sim.var("_wave"), sim.var("_invaders_alive"), form_y0,
          sim.var("_formation_y"), sim.var("_shield_cells")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: joystick comeca; invasao encerra
sim2 = Sim()
wait_title(sim2)
sim2.press(1, 0x20, 0.8)                # fogo do joystick
sim2.run(0.5)
check("fogo comeca no modo joystick",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_lives") == 3
      and sim2.var("_invaders_alive") == 36)
sim2.poke("_enemy_fire_timer", 9999)
x0 = sim2.var("_cannon_x")
sim2.hold(1, 0x10, 0.6)                 # joystick direita
check("joystick direita move o canhao",
      sim2.var("_cannon_x") >= x0 + 10,
      "cannon_x %d -> %d" % (x0, sim2.var("_cannon_x")))
x1 = sim2.var("_cannon_x")
sim2.hold(1, 0x08, 0.6)                 # joystick esquerda
check("joystick esquerda move o canhao",
      sim2.var("_cannon_x") <= x1 - 10,
      "cannon_x %d -> %d" % (x1, sim2.var("_cannon_x")))
for i in range(3):
    sim2.poke("_eshot_active", 0, i)
sim2.poke("_enemy_shots", 0)
sim2.press(1, 0x20, 0.5)                # fogo atira
sim2.run(0.5)
check("fogo do joystick atira", sim2.var("_shots_fired") >= 1,
      "tiros=%d" % sim2.var("_shots_fired"))
sim2.poke("_formation_y", 170)          # invasores no nivel do canhao
sim2.run(1.5)
check("invasao encerra a partida",
      sim2.var("_game_state") == 2 and sim2.var("_invasion") == 1,
      "estado=%d invasao=%d" % (sim2.var("_game_state"),
      sim2.var("_invasion")))
sim2.press(1, 0x20)                     # fogo volta ao titulo
sim2.run(0.5)
check("fogo no fim de jogo volta ao titulo",
      sim2.var("_game_state") == 0,
      "estado=%d" % sim2.var("_game_state"))
check("nao travou (halted=False)", not sim2.m.halted)

ok = all(checks)
print("SMOKE TEST %s:" % MODE.upper(), "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

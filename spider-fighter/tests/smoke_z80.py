#!/usr/bin/env python3
"""Smoke test do binario do SPIDER FIGHTER num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): pomar com 6 frutas, O/P/Q/A
     movem, M atira, aranhas descem em zigue-zague.
  2. aranha pega a fruta e sobe; tiro derruba quem carrega e a
     fruta volta ao pomar; outra rouba e a fruta se perde.
  3. fruta bonus apanhada; cota da onda avanca para a onda 2 e
     as aranhas atiram.
  4. morte com 1 vida leva ao fim de jogo e o fogo volta ao
     titulo; perder todas as frutas tambem encerra.
  5. fogo do joystick comeca (modo joystick): lados, sobe e tiro.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "spider-fighter"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/spider-fighter-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_score", "_lives", "_wave",
             "_player_x", "_player_y", "_shot_active", "_kills",
             "_wave_kills", "_spiders_to_kill", "_player_deaths",
             "_enemy_shots_fired", "_fruits_left", "_fruits_stolen",
             "_bonus_active", "_bonus_x", "_bonus_y", "_bonus_caught",
             "_spawn_countdown", "_spiders_alive", "_spider_state",
             "_spider_x", "_spider_y", "_fruit_state",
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

    def sstate(self, i):
        return self.m.memory[symbols["_spider_state"] + i]

    def spos(self, i):
        return (self.m.memory[symbols["_spider_x"] + i],
                self.m.memory[symbols["_spider_y"] + i])

    def fstate(self, i):
        return self.m.memory[symbols["_fruit_state"] + i]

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



# ---------- cenario 1: titulo, M comeca, mover, atirar, zigue-zague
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
check("tela de titulo desenhada (ceu azul, pomar verde, titulo)",
      sim.var("_game_state") == 0 and sim.colors()[2] > 12000
      and sim.colors()[0] > 900 and sim.colors()[1] > 300
      and sim.colors()[3] > 100,
      str(sim.colors()))
save_images(sim, "/tmp/spider-fighter-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: onda 1, 3 vidas, 6 frutas",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1 and sim.var("_wave") == 1
      and sim.var("_lives") == 3 and sim.var("_fruits_left") == 6
      and sim.varu("_score") == 0,
      "onda=%d vidas=%d frutas=%d" % (sim.var("_wave"),
      sim.var("_lives"), sim.var("_fruits_left")))
sim.run(2.0)                            # passa o letreiro ONDA 1
best_colors = [sim.colors()]


def sample_colors(s):
    c = s.colors()
    if c[0] + c[1] + c[3] > sum(best_colors[0]) - best_colors[0][2]:
        best_colors[0] = c


sim.run(0.8, sample=sample_colors)
check("pomar CG6 desenhado (4 cores sobre azul)",
      best_colors[0][2] > 10000 and best_colors[0][0] > 1500
      and best_colors[0][1] > 200 and best_colors[0][3] > 100,
      str(best_colors[0]))
x0 = sim.var("_player_x")
sim.hold(0, 0x04, 0.6)                  # P direita
check("P move a nave para a direita", sim.var("_player_x") >= x0 + 10,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))
x1 = sim.var("_player_x")
sim.hold(7, 0x02, 0.6)                  # O esquerda
check("O move a nave para a esquerda", sim.var("_player_x") <= x1 - 10,
      "player_x %d -> %d" % (x1, sim.var("_player_x")))
y0 = sim.var("_player_y")
sim.hold(1, 0x04, 0.5)                  # Q sobe (teclado)
check("Q sobe a nave no modo teclado", sim.var("_player_y") <= y0 - 5,
      "player_y %d -> %d" % (y0, sim.var("_player_y")))
y1 = sim.var("_player_y")
sim.hold(1, 0x01, 0.5)                  # A desce
check("A desce a nave", sim.var("_player_y") >= y1 + 5,
      "player_y %d -> %d" % (y1, sim.var("_player_y")))
shot_seen = [0]
sim.pressed[5] = 0x02                   # M atira
sim.run(0.4, sample=lambda s: shot_seen.__setitem__(
    0, max(shot_seen[0], s.var("_shot_active"))))
sim.pressed[5] = 0
check("M atira (tiro ativo)", shot_seen[0] >= 1)
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# aranhas descem em zigue-zague (x muda de sentido descendo)
sim.run(1.0, sample=lambda s: s.poke("_spawn_countdown", 1))
xs = []
ys = []


def track_spider(s):
    for i in range(6):
        if s.sstate(i) == 1:
            xs.append(s.spos(i)[0])
            ys.append(s.spos(i)[1])
            return


sim.run(3.0, sample=track_spider)
zigzag = False
if len(xs) > 10:
    dirs = [1 if xs[k + 1] > xs[k] else -1
            for k in range(len(xs) - 1) if xs[k + 1] != xs[k]]
    zigzag = any(dirs[k] != dirs[k + 1] for k in range(len(dirs) - 1))
check("aranha desce em zigue-zague",
      sim.var("_spiders_alive") >= 1 and len(ys) > 5
      and max(ys) > min(ys) + 15 and zigzag,
      "amostras=%d y %s..%s zigzag=%s" % (
          len(xs), min(ys) if ys else -1, max(ys) if ys else -1, zigzag))

# ---------- cenario 2: pega fruta, salvamento e roubo
sim2 = start_keyboard()
sim2.run(2.0)
# espera uma aranha pegar uma fruta (descida completa)
grabbed = [False]
for _ in range(60):
    sim2.run(0.5, sample=lambda s: s.poke("_spawn_countdown", 1))
    if any(sim2.sstate(i) == 2 for i in range(6)):
        grabbed[0] = True
        break
check("aranha pega a fruta e sobe com ela", grabbed[0],
      "estados=%s frutas=%s" % (
          [sim2.sstate(i) for i in range(6)],
          [sim2.fstate(i) for i in range(6)]))
# previa de jogo: volta a uma cena com aranhas descendo bem
# acima do pomar e a nave visivel
sim2b = start_keyboard()
sim2b.run(2.0)
best = None
best_red = -1
for _ in range(120):
    sim2b.poke("_player_x", 40)
    sim2b.poke("_player_y", 168)
    sim2b.run(0.1, sample=lambda s: s.poke("_spawn_countdown", 1))
    low = [sim2b.spos(i)[1] for i in range(6) if sim2b.sstate(i) == 1]
    if len(low) >= 2 and 45 < max(low) < 90:
        # pode cair no meio do apagar incremental: fica com a
        # captura com mais vermelho (aranhas) acima do pomar
        snap = bytes(sim2b.m.memory[0x8000:0x8000 + 6144])
        red = 0
        for yy in range(12, 110):
            for xx in range(128):
                bb = snap[yy * 32 + (xx >> 2)]
                if (bb >> (6 - (xx & 3) * 2)) & 3 == 3:
                    red += 1
        nave = 0
        for yy in range(168, 176):
            for xx in range(40, 52):
                bb = snap[yy * 32 + (xx >> 2)]
                if (bb >> (6 - (xx & 3) * 2)) & 3 == 0:
                    nave += 1
        if nave > 15:
            red += 300          # captura com a nave desenhada
        if red > best_red:
            best_red = red
            best = snap
        if best_red > 420:
            break
if best is None:
    best = bytes(sim2b.m.memory[0x8000:0x8000 + 6144])


class Snap:
    def pixel(self, x, y):
        b = best[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
# derruba quem carrega: fruta cai de volta e retorna ao pomar
carrier = [i for i in range(6) if sim2.sstate(i) == 2]
kills0 = sim2.var("_kills")
score0 = sim2.varu("_score")


# o tiro do jogador nao e exposto; derruba a aranha colocando o
# jogador sob ela e atirando de verdade
saved = [False]
for _ in range(40):
    carriers = [i for i in range(6) if sim2.sstate(i) == 2]
    if not carriers:
        break
    cx, cy = sim2.spos(carriers[0])
    sim2.poke("_player_x", max(2, min(114, cx - 1)) & ~1)
    sim2.poke("_player_y", 160)
    sim2.pressed[5] = 0x02
    sim2.run(0.12)
    sim2.pressed[5] = 0
    sim2.run(0.25)
    if sim2.var("_kills") > kills0:
        saved[0] = True
        break
check("tiro derruba aranha com fruta (+200)",
      saved[0] and sim2.varu("_score") >= score0 + 200,
      "kills=%d pontos=%d" % (sim2.var("_kills"), sim2.varu("_score")))
falling = [i for i in range(6) if sim2.fstate(i) == 3]
check("fruta da aranha derrubada cai de volta", len(falling) >= 1,
      "frutas=%s" % [sim2.fstate(i) for i in range(6)])
sim2.run(3.0)
check("fruta salva volta ao pomar",
      bool(falling) and sim2.fstate(falling[0]) == 0,
      "fruta %s estados=%s" % (falling,
      [sim2.fstate(i) for i in range(6)]))
# agora deixa roubarem: sem atirar, uma fruta se perde
stolen = [False]
for _ in range(80):
    sim2.poke("_player_x", 2)
    sim2.poke("_player_y", 174)
    sim2.run(0.5, sample=lambda s: s.poke("_spawn_countdown", 1))
    if sim2.var("_fruits_stolen") >= 1:
        stolen[0] = True
        break
check("aranha que escapa rouba a fruta",
      stolen[0] and sim2.var("_fruits_left") <= 5,
      "roubadas=%d restantes=%d" % (sim2.var("_fruits_stolen"),
      sim2.var("_fruits_left")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim2.m.memory[0x123] == sim2.varu("_score") // 100,
      str(sim2.m.memory[0x123]))

# ---------- cenario 3: bonus, onda 2 e tiros das aranhas
sim3 = start_keyboard()
sim3.run(2.0)
sim3.poke("_bonus_active", 1)
sim3.poke("_bonus_x", sim3.var("_player_x") + 2)
sim3.poke("_bonus_y", sim3.var("_player_y") - 4)
score0 = sim3.varu("_score")
sim3.run(0.6)
check("fruta bonus apanhada com a nave",
      sim3.var("_bonus_caught") >= 1
      and sim3.varu("_score") >= score0 + 300,
      "bonus=%d pontos=%d" % (sim3.var("_bonus_caught"),
      sim3.varu("_score")))
# cota da onda cumprida -> onda 2 com bonus do pomar
sim3.poke("_wave_kills", sim3.var("_spiders_to_kill"))
sim3.run(0.6)
check("cumprir a cota avanca para a onda 2 com 6 frutas",
      sim3.var("_wave") == 2 and sim3.var("_fruits_left") == 6,
      "onda=%d frutas=%d pontos=%d" % (sim3.var("_wave"),
      sim3.var("_fruits_left"), sim3.varu("_score")))
sim3.run(2.0)                           # passa o letreiro
for _ in range(40):
    sim3.poke("_player_x", 58)
    sim3.poke("_player_y", 174)
    sim3.run(0.5, sample=lambda s: s.poke("_spawn_countdown", 1))
    if sim3.var("_enemy_shots_fired") >= 1:
        break
check("da onda 2 as aranhas atiram",
      sim3.var("_enemy_shots_fired") >= 1,
      "tiros inimigos=%d" % sim3.var("_enemy_shots_fired"))

# ---------- cenario 4: morte, fim de jogo, volta; pomar perdido
sim4 = start_keyboard()
sim4.run(2.0)
sim4.poke("_lives", 1)


# morte deterministica: onda 2, jogador parado sob as aranhas
sim4.poke("_wave", 2)
died = [False]
for _ in range(120):
    sim4.poke("_lives", 1)
    # segue a aranha mais baixa para garantir colisao/tiro
    low = [(sim4.spos(i)[1], sim4.spos(i)[0])
           for i in range(6) if sim4.sstate(i) in (1, 2)]
    if low:
        low.sort(reverse=True)
        sim4.poke("_player_x", max(2, min(114, low[0][1])) & ~1)
        sim4.poke("_player_y", 150)
    sim4.run(0.25, sample=lambda s: s.poke("_spawn_countdown", 1))
    if sim4.var("_player_deaths") >= 1:
        died[0] = True
        break
check("colisao/tiro de aranha perde a ultima vida",
      died[0] and sim4.var("_lives") == 0,
      "mortes=%d vidas=%d" % (sim4.var("_player_deaths"),
      sim4.var("_lives")))
sim4.run(7.0)
check("fim de jogo apos a ultima vida",
      sim4.var("_game_state") == 2,
      "estado=%d" % sim4.var("_game_state"))
sim4.press(5, 0x02)                     # M volta ao titulo
sim4.run(0.5)
check("fogo no fim de jogo volta ao titulo",
      sim4.var("_game_state") == 0,
      "estado=%d" % sim4.var("_game_state"))

# perder todas as frutas tambem encerra (sem atirar, onda alta)
sim4b = start_keyboard()
sim4b.run(2.0)
sim4b.poke("_wave", 6)
over = [False]
for _ in range(160):
    sim4b.poke("_player_x", 2)
    sim4b.poke("_player_y", 174)
    sim4b.poke("_lives", 3)
    sim4b.run(0.5, sample=lambda s: s.poke("_spawn_countdown", 1))
    if sim4b.var("_fruits_stolen") >= 6:
        over[0] = True
        break
sim4b.run(3.0)
check("perder todas as frutas encerra o jogo",
      over[0] and sim4b.var("_game_state") == 2,
      "roubadas=%d estado=%d" % (sim4b.var("_fruits_stolen"),
      sim4b.var("_game_state")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(2)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_game_state") == 1 and sim5.var("_lives") == 3)
sim5.run(2.0)
x0 = sim5.var("_player_x")
sim5.hold(1, 0x10, 0.6)                 # joystick direita
check("joystick direita move a nave", sim5.var("_player_x") >= x0 + 10,
      "player_x %d -> %d" % (x0, sim5.var("_player_x")))
x1 = sim5.var("_player_x")
sim5.hold(1, 0x08, 0.6)                 # joystick esquerda
check("joystick esquerda move a nave", sim5.var("_player_x") <= x1 - 10,
      "player_x %d -> %d" % (x1, sim5.var("_player_x")))
y0 = sim5.var("_player_y")
sim5.hold(1, 0x02, 0.5)                 # joystick sobe
check("joystick sobe a nave", sim5.var("_player_y") <= y0 - 5,
      "player_y %d -> %d" % (y0, sim5.var("_player_y")))
shot_seen = [0]
sim5.pressed[1] = 0x20                  # fogo atira
sim5.run(0.4, sample=lambda s: shot_seen.__setitem__(
    0, max(shot_seen[0], s.var("_shot_active"))))
sim5.pressed[1] = 0
check("fogo do joystick atira", shot_seen[0] >= 1)
check("nao travou (halted=False)", not sim5.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

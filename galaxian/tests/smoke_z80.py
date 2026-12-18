#!/usr/bin/env python3
"""Smoke test do binario do GALAXIAN num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): 46 alienigenas, O/P movem,
     M atira (um tiro), tiro derruba um azul da formacao.
  2. mergulho individual: alienigena sai da formacao, atira
     durante o mergulho e volta pelo topo (estado "volta").
  3. esquadrilha: capitania mergulha escoltada por vermelhos e
     derruba-la com escolta viva paga bonus > 60.
  4. onda limpa avanca para a onda 2; morte com 1 vida leva ao
     fim de jogo e o fogo volta ao titulo.
  5. fogo do joystick comeca (modo joystick): lados e tiro.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "galaxian"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/galaxian-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_score", "_lives", "_wave", "_player_x",
             "_shot_active", "_shot_x", "_shot_y", "_aliens_alive",
             "_divers_count", "_kills", "_player_deaths",
             "_enemy_shots_fired", "_flagship_bonus_last",
             "_dive_countdown", "_form_sway", "_flagship_diving",
             "_alien_state", "_alien_x", "_alien_y",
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

    def astate(self, i):
        return self.m.memory[symbols["_alien_state"] + i]

    def apos(self, i):
        return (self.m.memory[symbols["_alien_x"] + i],
                self.m.memory[symbols["_alien_y"] + i])

    def poke_alien(self, i, state=None, x=None, y=None):
        if state is not None:
            self.m.memory[symbols["_alien_state"] + i] = state
        if x is not None:
            self.m.memory[symbols["_alien_x"] + i] = x & 0xFF
        if y is not None:
            self.m.memory[symbols["_alien_y"] + i] = y & 0xFF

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


# ---------- cenario 1: titulo, M comeca, mover, atirar, derrubar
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
check("tela de titulo desenhada (fundo azul + tabela colorida)",
      sim.var("_game_state") == 0 and sim.colors()[2] > 15000
      and sim.colors()[1] > 300 and sim.colors()[3] > 100,
      str(sim.colors()))
save_images(sim, "/tmp/galaxian-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: onda 1, 3 vidas, 46 alienigenas",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1 and sim.var("_wave") == 1
      and sim.var("_lives") == 3 and sim.var("_aliens_alive") == 46
      and sim.varu("_score") == 0,
      "onda=%d vidas=%d vivos=%d" % (sim.var("_wave"),
      sim.var("_lives"), sim.var("_aliens_alive")))
sim.run(2.0)                            # passa o letreiro ONDA 1
best_colors = [sim.colors()]


def sample_colors(s):
    c = s.colors()
    if c[0] + c[1] + c[3] > sum(best_colors[0]) - best_colors[0][2]:
        best_colors[0] = c


sim.run(0.8, sample=sample_colors)      # evita amostrar no redesenho
check("formacao CG6 desenhada (4 cores sobre azul)",
      best_colors[0][2] > 15000 and best_colors[0][0] > 300
      and best_colors[0][1] > 200 and best_colors[0][3] > 100,
      str(best_colors[0]))
sway_seen = set()
sim.run(1.5, sample=lambda s: sway_seen.add(s.var("_form_sway")))
check("formacao balanca no topo (sway varia)", len(sway_seen) >= 3,
      str(sorted(sway_seen)))
x0 = sim.var("_player_x")
sim.hold(0, 0x04, 0.6)                  # P direita
check("P move a nave para a direita", sim.var("_player_x") >= x0 + 10,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))
x1 = sim.var("_player_x")
sim.hold(7, 0x02, 0.6)                  # O esquerda
check("O move a nave para a esquerda", sim.var("_player_x") <= x1 - 10,
      "player_x %d -> %d" % (x1, sim.var("_player_x")))
shot_seen = [0]
sim.pressed[5] = 0x02                   # M atira
sim.run(0.4, sample=lambda s: shot_seen.__setitem__(
    0, max(shot_seen[0], s.var("_shot_active"))))
sim.pressed[5] = 0
check("M atira (tiro ativo)", shot_seen[0] == 1)
sim.run(1.2)                            # tiro sai de cena


def poke_shot_on_blue(s):
    # azul da ultima fileira, coluna 4: x=15+40+sway, y=24+45
    s.poke("_shot_active", 1)
    s.poke("_shot_x", 15 + 40 + s.var("_form_sway") + 3)
    s.poke("_shot_y", 24 + 45 + 2)


kills0 = sim.var("_kills")
sim.run(0.6, sample=poke_shot_on_blue)
sim.run(0.3)
check("tiro derruba azul da formacao (+30)",
      sim.var("_kills") > kills0 and sim.varu("_score") >= 30
      and sim.var("_aliens_alive") < 46,
      "kills=%d pontos=%d vivos=%d" % (sim.var("_kills"),
      sim.varu("_score"), sim.var("_aliens_alive")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      mem[0x123] == sim.varu("_score") // 100, str(mem[0x123]))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: mergulho individual, tiro e volta pelo topo
sim2 = start_keyboard()
sim2.run(2.0)


def force_dive(s):
    s.poke("_dive_countdown", 1)


sim2.run(1.0, sample=force_dive)
check("alienigena mergulha (sai da formacao)",
      sim2.var("_divers_count") >= 1
      and any(sim2.astate(i) == 2 for i in range(60)),
      "mergulhadores=%d" % sim2.var("_divers_count"))
# previa de jogo: espera um mergulhador bem abaixo da formacao
best = [None]
for _ in range(40):
    sim2.run(0.15)
    low = [sim2.apos(i)[1] for i in range(60) if sim2.astate(i) == 2]
    if low and max(low) > 85:
        best[0] = bytes(sim2.m.memory[0x8000:0x8000 + 6144])
        break
if best[0] is None:
    best[0] = bytes(sim2.m.memory[0x8000:0x8000 + 6144])


class Snap:
    def pixel(self, x, y):
        b = best[0][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
returned = [False]


def watch_return(s):
    if any(s.astate(i) == 3 for i in range(60)):
        returned[0] = True


sim2.run(7.0, sample=watch_return)
check("mergulhador atira durante o mergulho",
      sim2.var("_enemy_shots_fired") >= 1,
      "tiros inimigos=%d" % sim2.var("_enemy_shots_fired"))
check("mergulhador volta a formacao pelo topo",
      returned[0] or sim2.var("_divers_count") == 0,
      "voltou=%s mergulhadores=%d" % (returned[0],
      sim2.var("_divers_count")))

# ---------- cenario 3: capitania escoltada e bonus
sim3 = start_keyboard()
sim3.run(2.0)
if "_dive_serial" in symbols:
    sim3.poke("_dive_serial", 3)        # proximo mergulho = esquadrilha
sim3.run(1.5, sample=force_dive)
escorts = [i for i in range(10, 20) if sim3.astate(i) == 2]
check("capitania mergulha escoltada por vermelhos",
      sim3.var("_flagship_diving") == 1 and len(escorts) >= 1,
      "capitania=%d escoltas=%s" % (sim3.var("_flagship_diving"),
      escorts))
flag = [i for i in (4, 5) if sim3.astate(i) == 2]


def poke_shot_on_flag(s):
    if flag:
        x, y = s.apos(flag[0])
        s.poke("_shot_active", 1)
        s.poke("_shot_x", x + 4)
        s.poke("_shot_y", y + 2)


sim3.run(0.6, sample=poke_shot_on_flag)
sim3.run(0.3)
check("derrubar capitania com escolta viva paga bonus > 60",
      sim3.var("_flagship_bonus_last") > 60,
      "bonus=%d pontos=%d" % (sim3.var("_flagship_bonus_last"),
      sim3.varu("_score")))

# ---------- cenario 4: onda limpa, morte, fim de jogo, volta
sim4 = start_keyboard()
sim4.run(2.0)


def clear_wave(s):
    for i in range(60):
        s.poke_alien(i, state=0)
    s.poke("_aliens_alive", 0)


clear_wave(sim4)
sim4.run(0.8)
check("limpar a onda avanca para a onda 2 com 46 novos",
      sim4.var("_wave") == 2 and sim4.var("_aliens_alive") == 46,
      "onda=%d vivos=%d" % (sim4.var("_wave"),
      sim4.var("_aliens_alive")))
sim4.run(2.0)                           # passa o letreiro
sim4.poke("_lives", 1)


def diver_on_player(s):
    s.poke_alien(59, state=2, x=s.var("_player_x"), y=176)
    s.poke("_divers_count", 1)


sim4.run(0.5, sample=diver_on_player)
check("colisao com mergulhador perde a ultima vida",
      sim4.var("_player_deaths") >= 1 and sim4.var("_lives") == 0,
      "mortes=%d vidas=%d" % (sim4.var("_player_deaths"),
      sim4.var("_lives")))
sim4.run(3.0)
check("fim de jogo apos a ultima vida",
      sim4.var("_game_state") == 2,
      "estado=%d" % sim4.var("_game_state"))
sim4.press(5, 0x02)                     # M volta ao titulo
sim4.run(0.5)
check("fogo no fim de jogo volta ao titulo",
      sim4.var("_game_state") == 0,
      "estado=%d" % sim4.var("_game_state"))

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
shot_seen = [0]
sim5.pressed[1] = 0x20                  # fogo atira
sim5.run(0.4, sample=lambda s: shot_seen.__setitem__(
    0, max(shot_seen[0], s.var("_shot_active"))))
sim5.pressed[1] = 0
check("fogo do joystick atira", shot_seen[0] == 1)
check("nao travou (halted=False)", not sim5.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

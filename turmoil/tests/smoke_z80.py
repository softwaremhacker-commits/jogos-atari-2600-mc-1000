#!/usr/bin/env python3
"""Smoke test do binario do TURMOIL num emulador Z80 generico.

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
  Y1 (0xFD): A=01 (desce) I/joy-sobe=02 Q/joy-desce=04
             Y/joy-esq=08 1/joy-dir=10 9/fogo=20
  Y5 (0xDF): M=02   Y4 (0xEF): espaco=08
  No modo teclado Q sobe e A desce; no modo joystick o mesmo
  ponto eletrico do Q e o "baixo" do manche.

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): onda 1, inimigos nascem nas
     pistas, Q/A movem a nave no corredor, M atira dos dois
     lados, tiro derruba seta, tanque aguenta o 1o tiro,
     trocador muda de pista e premio e coletado no corredor.
  2. previa de jogo com inimigos, premio e tiros na tela.
  3. cota cumprida avanca para a onda 2; colisao com 1 vida
     leva ao fim de jogo e o fogo volta ao titulo.
  4. fogo do joystick comeca (modo joystick): cima/baixo e tiro.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "turmoil"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/turmoil-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_score", "_lives", "_wave", "_player_y",
             "_shot_l_active", "_shot_r_active", "_kills",
             "_quota_left", "_enemies_active", "_prize_active",
             "_prize_y", "_prizes_collected", "_player_deaths",
             "_lane_changes", "_enemy_state", "_enemy_type",
             "_enemy_lane", "_enemy_x", "_enemy_y", "_enemy_dir",
             "_enemy_hp", "_enemy_change_t", "_prize_t", "_prize_life",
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

    def poke_enemy(self, i, state=None, type_=None, lane=None,
                   x=None, y=None, dir_=None, hp=None, change_t=None):
        if state is not None:
            self.m.memory[symbols["_enemy_state"] + i] = state
        if type_ is not None:
            self.m.memory[symbols["_enemy_type"] + i] = type_
        if lane is not None:
            self.m.memory[symbols["_enemy_lane"] + i] = lane
        if dir_ is not None:
            self.m.memory[symbols["_enemy_dir"] + i] = dir_ & 0xFF
        if hp is not None:
            self.m.memory[symbols["_enemy_hp"] + i] = hp
        for name, value in (("_enemy_x", x), ("_enemy_y", y),
                            ("_enemy_change_t", change_t)):
            if value is not None:
                addr = symbols[name] + i * 2
                self.m.memory[addr] = value & 0xFF
                self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def enemy_lane(self, i):
        return self.m.memory[symbols["_enemy_lane"] + i]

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


# ---------- cenario 1: titulo, M comeca, mover, atirar, mecanicas
sim = Sim()
sim.run(2)
check("video CG6 (porta 0x80=0x98)", sim.video_mode == 0x98,
      hex(sim.video_mode or 0))
check("reg7 configurado no titulo (IOA saida, IOB entrada)",
      (sim.ay_regs[7] & 0xC0) == 0x40, hex(sim.ay_regs[7]))
check("sem violacao de direcao do AY", sim.direction_violations == 0,
      str(sim.direction_violations))
check("linhas varridas Y1/Y4/Y5",
      {0xFD, 0xEF, 0xDF} <= sim.latches_seen,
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
      and sim.colors()[1] > 300 and sim.colors()[3] > 50,
      str(sim.colors()))
save_images(sim, "/tmp/turmoil-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: onda 1, 3 vidas, cota 14",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1 and sim.var("_wave") == 1
      and sim.var("_lives") == 3 and sim.var("_quota_left") == 14
      and sim.varu("_score") == 0,
      "onda=%d vidas=%d cota=%d" % (sim.var("_wave"),
      sim.var("_lives"), sim.var("_quota_left")))
sim.run(2.5)                            # passa o letreiro ONDA 1
check("inimigos nascem nas pistas dos dois lados",
      sim.var("_enemies_active") >= 1,
      "ativos=%d" % sim.var("_enemies_active"))
best_colors = [sim.colors()]


def sample_colors(s):
    c = s.colors()
    if c[0] + c[1] + c[3] > sum(best_colors[0]) - best_colors[0][2]:
        best_colors[0] = c


sim.run(0.8, sample=sample_colors)
check("pistas e corredor CG6 desenhados (4 cores sobre azul)",
      best_colors[0][2] > 15000 and best_colors[0][0] > 300
      and best_colors[0][1] > 100,
      str(best_colors[0]))
y0 = sim.var("_player_y")
sim.hold(1, 0x04, 0.5)                  # Q sobe (teclado)
check("Q sobe a nave no corredor", sim.var("_player_y") <= y0 - 10,
      "player_y %d -> %d" % (y0, sim.var("_player_y")))
y1 = sim.var("_player_y")
sim.hold(1, 0x01, 0.5)                  # A desce
check("A desce a nave no corredor", sim.var("_player_y") >= y1 + 10,
      "player_y %d -> %d" % (y1, sim.var("_player_y")))
shots_seen = [0, 0]


def watch_shots(s):
    shots_seen[0] = max(shots_seen[0], s.var("_shot_l_active"))
    shots_seen[1] = max(shots_seen[1], s.var("_shot_r_active"))


sim.pressed[5] = 0x02                   # M atira dos dois lados
sim.run(0.4, sample=watch_shots)
sim.pressed[5] = 0
check("M atira para a esquerda e para a direita",
      shots_seen == [1, 1], str(shots_seen))
sim.run(0.8)

# tiro derruba uma seta alinhada na pista central (pista 3, y=91)
kills0 = sim.var("_kills")
score0 = sim.varu("_score")


def poke_arrow(s):
    s.poke("_player_y", 91)
    s.poke_enemy(0, state=1, type_=0, lane=3, x=24, y=91,
                 dir_=1, hp=1)


sim.pressed[5] = 0x02
sim.run(0.8, sample=poke_arrow)
sim.pressed[5] = 0
sim.run(0.3)
check("tiro derruba seta na pista (+40, cota cai)",
      sim.var("_kills") > kills0 and sim.varu("_score") >= score0 + 40
      and sim.var("_quota_left") < 14,
      "kills=%d pontos=%d cota=%d" % (sim.var("_kills"),
      sim.varu("_score"), sim.var("_quota_left")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      mem[0x123] == sim.varu("_score") // 100, str(mem[0x123]))

# tanque blindado: aguenta o primeiro tiro (hp 2 -> 1)
hp_min = [9]


def poke_tank(s):
    s.poke("_player_y", 91)
    if s.m.memory[symbols["_enemy_state"] + 1]:
        hp_min[0] = min(hp_min[0],
                        s.m.memory[symbols["_enemy_hp"] + 1])
    else:
        s.poke_enemy(1, state=1, type_=1, lane=3, x=92, y=91,
                     dir_=-1, hp=2)


sim.pressed[5] = 0x02
sim.run(1.2, sample=poke_tank)
sim.pressed[5] = 0
check("tanque blindado aguenta o 1o tiro (hp cai a 1)",
      hp_min[0] == 1, "hp_min=%d" % hp_min[0])

# trocador muda de pista fora do corredor
changes0 = sim.var("_lane_changes")
poked = [False]


def poke_changer(s):
    if not poked[0]:
        poked[0] = True
        s.poke_enemy(2, state=1, type_=2, lane=2, x=8, y=67,
                     dir_=1, hp=1, change_t=1)


sim.run(1.0, sample=poke_changer)
check("trocador muda de pista no meio da travessia",
      sim.var("_lane_changes") > changes0
      and sim.enemy_lane(2) != 2,
      "mudancas=%d pista=%d" % (sim.var("_lane_changes"),
      sim.enemy_lane(2)))

# premio no corredor: encostar coleta e pontua
score0 = sim.varu("_score")


def poke_prize(s):
    s.poke("_player_y", 91)
    s.poke("_prize_active", 1)
    s.poke("_prize_y", 92)
    s.poke("_prize_life", 200)


sim.run(0.6, sample=poke_prize)
sim.run(0.2)
check("premio no corredor coletado ao encostar (+200)",
      sim.var("_prizes_collected") >= 1
      and sim.varu("_score") >= score0 + 200,
      "premios=%d pontos=%d" % (sim.var("_prizes_collected"),
      sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: previa de jogo
sim2 = start_keyboard()
sim2.run(2.0)
sim2.poke("_player_y", 55)              # entre as pistas 1 e 2
for _ in range(40):
    sim2.run(0.3)
    if sim2.var("_enemies_active") >= 5:
        break
sim2.poke("_prize_active", 1)
sim2.poke("_prize_y", 124)
sim2.poke("_prize_life", 200)
best = [bytes(sim2.m.memory[0x8000:0x8000 + 6144])]
best_score = [-1]


def snap_shots(s):
    # a amostragem pode cair no meio do quadro (apos apagar e
    # antes de redesenhar); fica com o quadro mais completo
    if s.var("_shot_l_active") and s.var("_shot_r_active"):
        frame = bytes(s.m.memory[0x8000:0x8000 + 6144])
        score = sum(1 for b in frame if b != 0xAA)
        if score > best_score[0]:
            best_score[0] = score
            best[0] = frame


sim2.pressed[5] = 0x02
sim2.run(0.4, sample=snap_shots)
sim2.pressed[5] = 0


class Snap:
    def pixel(self, x, y):
        b = best[0][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
check("previa com inimigos nas pistas", sim2.var("_enemies_active") >= 3,
      "ativos=%d" % sim2.var("_enemies_active"))

# ---------- cenario 3: cota cumprida, morte, fim de jogo, volta
sim3 = start_keyboard()
sim3.run(2.0)
sim3.poke("_quota_left", 0)
sim3.run(0.8)
check("cumprir a cota avanca para a onda 2 (cota 18)",
      sim3.var("_wave") == 2 and sim3.var("_quota_left") == 18,
      "onda=%d cota=%d" % (sim3.var("_wave"),
      sim3.var("_quota_left")))
sim3.run(2.0)                           # passa o letreiro
sim3.poke("_lives", 1)


def enemy_on_player(s):
    s.poke_enemy(0, state=1, type_=0, lane=3, x=58,
                 y=s.var("_player_y"), dir_=1, hp=1)


sim3.run(0.5, sample=enemy_on_player)
check("colisao no corredor perde a ultima vida",
      sim3.var("_player_deaths") >= 1 and sim3.var("_lives") == 0,
      "mortes=%d vidas=%d" % (sim3.var("_player_deaths"),
      sim3.var("_lives")))
sim3.run(3.0)
check("fim de jogo apos a ultima vida",
      sim3.var("_game_state") == 2,
      "estado=%d" % sim3.var("_game_state"))
sim3.press(5, 0x02)                     # M volta ao titulo
sim3.run(0.5)
check("fogo no fim de jogo volta ao titulo",
      sim3.var("_game_state") == 0,
      "estado=%d" % sim3.var("_game_state"))

# ---------- cenario 4: fogo do joystick comeca (modo joystick)
sim4 = Sim()
sim4.run(2)
sim4.press(1, 0x20)                     # fogo / tecla 9
sim4.run(0.5)
check("fogo comeca no modo joystick",
      sim4.var("_control_joystick_mode") == 1
      and sim4.var("_game_state") == 1 and sim4.var("_lives") == 3)
sim4.run(2.0)
y0 = sim4.var("_player_y")
sim4.hold(1, 0x02, 0.5)                 # joystick cima
check("joystick cima sobe a nave", sim4.var("_player_y") <= y0 - 10,
      "player_y %d -> %d" % (y0, sim4.var("_player_y")))
y1 = sim4.var("_player_y")
sim4.hold(1, 0x04, 0.5)                 # joystick baixo (ponto do Q)
check("joystick baixo desce a nave", sim4.var("_player_y") >= y1 + 10,
      "player_y %d -> %d" % (y1, sim4.var("_player_y")))
shots_seen = [0, 0]
sim4.pressed[1] = 0x20                  # fogo atira
sim4.run(0.4, sample=watch_shots)
sim4.pressed[1] = 0
check("fogo do joystick atira dos dois lados",
      shots_seen == [1, 1], str(shots_seen))
check("nao travou (halted=False)", not sim4.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

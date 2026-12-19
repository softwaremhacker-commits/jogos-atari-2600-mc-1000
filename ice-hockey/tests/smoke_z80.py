#!/usr/bin/env python3
"""Smoke test do binario do Ice Hockey num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192, 2 bits/pixel, 32 bytes/linha).
Variaveis do jogo sao lidas da memoria pelos enderecos do .map.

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

Estruturas (offsets em bytes):
  sk[i] 12 bytes: x,y,vx,vy (int, 1/16 px), face,stumble,
                  lunge,cool (signed char)
  puck  18 bytes: x,y,vx,vy,owner,pass_target,shot_by,
                  no_pickup,last_owner (int)
  stats: shots_p,shots_e,saves_p,saves_e,checks_p,checks_e,
         passes_p (int cada)

Cenarios, cada um numa maquina fresca:
  1. titulo (CG6 CSS=1), M comeca no teclado: saida, quadra,
     patinar com inercia (Q sobe, solta e desliza), pegar o
     disco, previa, passe com toque (controle alterna p/ o
     goleiro), chute segurando (gol), body-check roubando da
     IA, defesa do seu goleiro, fogo longe alterna o controle,
     IA chutando, relogio zerado com vitoria sobe a
     dificuldade e fogo volta ao titulo.
  2. fogo do joystick comeca (modo joystick): sobe, desce
     pelo bit Q e desliza p/ o lado.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "ice-hockey"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/ice-hockey-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_phase", "_score_p", "_score_e",
             "_time_left_steps", "_ctrl_idx", "_puck_owner",
             "_puck_x", "_puck_y", "_player_x", "_player_y",
             "_ai_x", "_ai_y", "_stats", "_difficulty", "_wins",
             "_sk", "_puck", "_control_joystick_mode", "_ticks"):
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

    def poke(self, name, value):
        self.poke_at(symbols[name], value)

    def poke_at(self, addr, value):
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def stat(self, idx):
        addr = symbols["_stats"] + idx * 2
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def skater(self, i, x=None, y=None, vx=None, vy=None):
        base = symbols["_sk"] + i * 12
        if x is not None:
            self.poke_at(base + 0, x << 4)
        if y is not None:
            self.poke_at(base + 2, y << 4)
        if vx is not None:
            self.poke_at(base + 4, vx)
        if vy is not None:
            self.poke_at(base + 6, vy)

    def set_puck(self, x=None, y=None, vx=None, vy=None,
                 owner=None, shot_by=None):
        base = symbols["_puck"]
        if x is not None:
            self.poke_at(base + 0, x << 4)
        if y is not None:
            self.poke_at(base + 2, y << 4)
        if vx is not None:
            self.poke_at(base + 4, vx)
        if vy is not None:
            self.poke_at(base + 6, vy)
        if owner is not None:
            self.poke_at(base + 8, owner)
        self.poke_at(base + 10, -1)     # pass_target
        if shot_by is not None:
            self.poke_at(base + 12, shot_by)
        self.poke_at(base + 14, 0)      # no_pickup
        self.poke_at(base + 16, -1)     # last_owner

    def pixel(self, x, y):
        b = self.m.memory[0x8000 + y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3

    def count_color(self, color, y0=0, y1=192):
        return sum(1 for y in range(y0, y1) for x in range(128)
                   if self.pixel(x, y) == color)


# paleta CG6 CSS=1: buff/ciano/magenta/laranja
PAL1 = [(240, 230, 200), (0, 200, 220), (220, 0, 200), (240, 130, 0)]


def save_images(sim, ppm_path, png="preview.png"):
    with open(ppm_path, "wb") as f:
        f.write(b"P6\n128 192\n255\n")
        for y in range(192):
            for x in range(128):
                f.write(bytes(PAL1[sim.pixel(x, y)]))
    try:
        from PIL import Image
    except ImportError:
        return False
    img = Image.new("RGB", (128, 192))
    img.putdata([PAL1[sim.pixel(x, y)]
                 for y in range(192) for x in range(128)])
    img = img.resize((512, 768), Image.NEAREST)
    img.save(png)
    return True


checks = []


def check(name, ok, detail=""):
    checks.append(ok)
    print(("OK  " if ok else "FALHA"), name, detail)


def stage(sim, positions, owner, ctrl):
    for i, (x, y) in enumerate(positions):
        sim.skater(i, x=x, y=y, vx=0, vy=0)
        base = symbols["_sk"] + i * 12
        sim.m.memory[base + 9] = 0      # stumble
        sim.m.memory[base + 10] = 0     # lunge
        sim.m.memory[base + 11] = 0     # cool
    sim.set_puck(owner=owner, shot_by=-1)
    sim.poke("_ctrl_idx", ctrl)
    sim.poke("_phase", 1)
    sim.run(0.25)


def poke_hold(sim, values, sec=0.25):
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
    sim.run(sec, sample=sample)


# ---------- cenario 1: titulo e partida no teclado
sim = Sim()
sim.run(2)
check("video CG6 CSS=1 no titulo (porta 0x80=0x9A)",
      sim.video_mode == 0x9A, hex(sim.video_mode or 0))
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
check("tela de titulo desenhada (ciano/magenta/laranja)",
      sim.count_color(1) > 200 and sim.count_color(2) > 200
      and sim.count_color(3) > 500,
      "ciano=%d magenta=%d laranja=%d" % (
          sim.count_color(1), sim.count_color(2), sim.count_color(3)))
save_images(sim, "/tmp/ice-hockey-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado, relogio de 3 minutos",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1
      and 5300 < sim.var("_time_left_steps") <= 5400
      and sim.var("_score_p") == 0 and sim.var("_score_e") == 0,
      "tempo=%d fase=%d" % (sim.var("_time_left_steps"),
                            sim.var("_phase")))
sim.run(2)                          # saida termina
check("saida termina e o jogo comeca", sim.var("_phase") == 1,
      "fase=%d" % sim.var("_phase"))
for _ in range(200):
    if sim.count_color(3, 16) > 1000:
        break
    sim.run(0.01)
check("quadra desenhada (tabelas laranja, redes ciano/magenta)",
      sim.count_color(3, 16) > 1000 and sim.count_color(1, 16) > 100
      and sim.count_color(2, 16) > 100,
      "laranja=%d ciano=%d magenta=%d" % (
          sim.count_color(3, 16), sim.count_color(1, 16),
          sim.count_color(2, 16)))

# patinar com inercia: Q sobe, soltar continua deslizando
y0 = sim.var("_player_y")
t0 = sim.var("_time_left_steps")
sim.hold(1, 0x04, 0.9)              # Q sobe (modo teclado)
y1 = sim.var("_player_y")
check("Q patina p/ cima", y1 <= y0 - 12,
      "player_y %d -> %d" % (y0, y1))
sim.run(0.4)                        # sem tecla: desliza no gelo
check("inercia: continua deslizando ao soltar",
      sim.var("_player_y") < y1,
      "player_y %d -> %d" % (y1, sim.var("_player_y")))
check("relogio da partida anda", sim.var("_time_left_steps") < t0,
      "%d -> %d" % (t0, sim.var("_time_left_steps")))

# pegar o disco solto
def drop_puck(s):
    s.set_puck(x=s.var("_player_x"), y=s.var("_player_y"),
               vx=0, vy=0, owner=-1, shot_by=-1)
sim.run(0.3, sample=drop_puck)
sim.run(0.4)
check("pega o disco solto", sim.var("_puck_owner") == sim.var("_ctrl_idx"),
      "dono=%d ctrl=%d" % (sim.var("_puck_owner"),
                           sim.var("_ctrl_idx")))

# previa da partida: cena montada com posse sua
sim.skater(0, x=46, y=118, vx=0, vy=0)
sim.skater(1, x=64, y=169, vx=0, vy=0)
sim.skater(2, x=22, y=52, vx=0, vy=0)
sim.skater(3, x=64, y=38, vx=0, vy=0)
sim.set_puck(owner=0, shot_by=-1)
sim.poke("_ctrl_idx", 0)
for _ in range(40):                 # espera um quadro completo
    sim.run(0.05)
    if (sim.count_color(1, 70, 140) > 40
            and sim.count_color(3, 0, 16) > 20
            and sim.count_color(2, 0, 16) > 10):
        break
snapshot = bytes(sim.m.memory[0x8000:0x8000 + 6144])


class Snap:
    def pixel(self, x, y):
        b = snapshot[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# passe com toque no fogo: controle alterna p/ quem recebe
stage(sim, [(46, 118), (64, 169), (22, 52), (64, 38)], 0, 0)
sim.press(5, 0x02, 0.18)            # toque no M
sim.run(1.5)
check("toque no fogo passa ao companheiro",
      sim.stat(6) >= 1, "passes=%d" % sim.stat(6))
check("controle alterna p/ quem pegou o passe",
      sim.var("_ctrl_idx") == 1 and sim.var("_puck_owner") == 1,
      "ctrl=%d dono=%d" % (sim.var("_ctrl_idx"),
                           sim.var("_puck_owner")))

# chute segurando o fogo: gol (goleiro da IA fora do caminho)
stage(sim, [(64, 72), (64, 169), (22, 52), (18, 38)], 0, 0)
sim.hold(5, 0x02, 0.6)              # segura: arma o chute
sim.run(1.0)                        # solta: chuta
check("segurar e soltar chuta", sim.stat(0) >= 1,
      "chutes=%d" % sim.stat(0))
check("chute entra: gol seu", sim.var("_score_p") >= 1,
      "placar %d x %d fase=%d" % (sim.var("_score_p"),
                                  sim.var("_score_e"),
                                  sim.var("_phase")))
check("placar espelhado no modo de jogo",
      sim.m.memory[0x123] == sim.var("_score_p") & 0xFF
      and sim.m.memory[0x124] == sim.var("_score_e") & 0xFF,
      "%d/%d" % (sim.m.memory[0x123], sim.m.memory[0x124]))
sim.run(4)                          # comemoracao + saida
check("depois do gol volta p/ a saida/jogo",
      sim.var("_phase") in (0, 1) and sim.var("_ctrl_idx") == 0,
      "fase=%d ctrl=%d" % (sim.var("_phase"), sim.var("_ctrl_idx")))
sim.run(2)
sim.poke("_phase", 1)

# body-check: IA com o disco perto, fogo rouba
stage(sim, [(64, 117), (64, 169), (64, 100), (64, 38)], 2, 0)
sim.press(5, 0x02, 0.15)
sim.run(0.5)
check("body-check rouba o disco da IA",
      sim.stat(4) >= 1 and sim.var("_puck_owner") != 2,
      "batidas=%d dono=%d" % (sim.stat(4), sim.var("_puck_owner")))

# defesa do seu goleiro automatico
stage(sim, [(30, 110), (64, 169), (90, 60), (64, 38)], -1, 0)
sim.set_puck(x=64, y=148, vx=0, vy=105, owner=-1, shot_by=2)
sim.run(0.8)
check("goleiro automatico defende o chute",
      sim.stat(2) >= 1 and sim.var("_score_e") == 0,
      "defesas=%d placar IA=%d" % (sim.stat(2), sim.var("_score_e")))

# fogo longe do portador alterna o controle manualmente
stage(sim, [(64, 150), (64, 169), (64, 60), (64, 38)], 2, 0)
sim.press(5, 0x02, 0.25)
check("fogo longe alterna p/ o goleiro",
      sim.var("_ctrl_idx") == 1, "ctrl=%d" % sim.var("_ctrl_idx"))

# IA com o disco na zona de chute atira
stage(sim, [(25, 110), (64, 169), (64, 145), (64, 38)], 2, 0)
sim.run(2.5)
check("IA patina e chuta no seu gol", sim.stat(1) >= 1,
      "chutes IA=%d" % sim.stat(1))

# fim da partida com vitoria: dificuldade sobe
sim.poke("_phase", 1)
sim.poke("_score_p", 3)
sim.poke("_score_e", 1)
poke_hold(sim, {"_time_left_steps": 5, "_phase": 1}, 0.3)
sim.run(3)
if sim.var("_game_state") == 1:
    poke_hold(sim, {"_time_left_steps": 5, "_phase": 1}, 0.3)
    sim.run(3)
check("relogio zerado encerra e vitoria sobe a dificuldade",
      sim.var("_game_state") == 2 and sim.var("_wins") == 1
      and sim.var("_difficulty") == 1,
      "estado=%d vitorias=%d nivel=%d" % (
          sim.var("_game_state"), sim.var("_wins"),
          sim.var("_difficulty")))
sim.press(5, 0x02)                  # M volta ao titulo
sim.run(4)
check("fogo volta ao titulo", sim.var("_game_state") == 0,
      "estado=%d" % sim.var("_game_state"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("nao travou (halted=False)", not sim.m.halted)

# ---------- cenario 2: fogo do joystick comeca
sim2 = Sim()
sim2.run(2)
sim2.press(1, 0x20)                 # fogo / tecla 9
sim2.run(2.5)                       # saida termina
check("fogo comeca no modo joystick",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_game_state") == 1 and sim2.var("_phase") == 1,
      "fase=%d" % sim2.var("_phase"))
y0 = sim2.var("_player_y")
sim2.hold(1, 0x02, 0.7)             # joystick cima
y1 = sim2.var("_player_y")
check("joystick cima patina p/ cima", y1 <= y0 - 6,
      "player_y %d -> %d" % (y0, y1))
sim2.hold(1, 0x04, 1.0)             # joystick baixo (bit Q)
check("joystick baixo (Q) patina p/ baixo no modo joystick",
      sim2.var("_player_y") >= y1 + 8,
      "player_y %d -> %d" % (y1, sim2.var("_player_y")))
x0 = sim2.var("_player_x")
sim2.hold(1, 0x08, 0.7)             # joystick esquerda
check("joystick esquerda patina p/ o lado",
      sim2.var("_player_x") <= x0 - 5,
      "player_x %d -> %d" % (x0, sim2.var("_player_x")))
check("nao travou no joystick (halted=False)", not sim2.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

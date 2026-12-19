#!/usr/bin/env python3
"""Smoke test do binario do Video Olympics num emulador Z80 generico.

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
  pad[i] 8 bytes: x,y,vx,vy (int, 1/16 px)
  ball   8 bytes: x,y,vx,vy (int, 1/16 px)
  stats: hits_p,hits_e,wall_hits,baskets,volley_pts,serves

Cenarios, cada um numa maquina fresca:
  1. titulo/menu (O/P ciclam as 5 modalidades), M comeca no
     teclado: tenis (mover, rebater com efeito, IA rebater,
     ponto e placar espelhado), fim aos 21 sobe a dificuldade;
     hoquei (parede lateral ricocheteia, gol pela boca);
     parede (acerto na parede pontua, erro pontua p/ a parede);
     basquete (raquete 2D, rebatida p/ cima, cesta vale 2);
     volei (ponto no chao, rede ricocheteia, rebatida p/ cima).
  2. fogo do joystick comeca (modo joystick): menu pelos lados
     do joystick, sobe e desce pelo bit Q.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "video-olympics"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/video-olympics-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_mode", "_phase", "_score_p",
             "_score_e", "_ball_x", "_ball_y", "_player_x",
             "_player_y", "_ai_x", "_ai_y", "_target_y", "_stats",
             "_difficulty", "_wins", "_pad", "_ball",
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

    def poke(self, name, value):
        self.poke_at(symbols[name], value)

    def poke_at(self, addr, value):
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def stat(self, idx):
        addr = symbols["_stats"] + idx * 2
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def set_pad(self, i, x=None, y=None):
        base = symbols["_pad"] + i * 8
        if x is not None:
            self.poke_at(base + 0, x << 4)
        if y is not None:
            self.poke_at(base + 2, y << 4)
        self.poke_at(base + 4, 0)
        self.poke_at(base + 6, 0)

    def set_ball(self, x, y, vx, vy):
        base = symbols["_ball"]
        self.poke_at(base + 0, x << 4)
        self.poke_at(base + 2, y << 4)
        self.poke_at(base + 4, vx)
        self.poke_at(base + 6, vy)

    def ball_vx(self):
        addr = symbols["_ball"] + 4
        v = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return v - 0x10000 if v & 0x8000 else v

    def ball_vy(self):
        addr = symbols["_ball"] + 6
        v = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return v - 0x10000 if v & 0x8000 else v

    def wait_phase(self, phase, tries=80):
        for _ in range(tries):
            if self.var("_phase") == phase and \
                    self.var("_game_state") == 1:
                return True
            self.run(0.1)
        return self.var("_phase") == phase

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


def stage(sim, pads, ball):
    # encena com a fase pausada (poke repetido): pokear no meio
    # de um passo seria sobrescrito pela CPU ao retomar
    def apply(s):
        s.poke("_phase", 2)
        for i, (x, y) in pads.items():
            s.set_pad(i, x=x, y=y)
        if ball:
            s.set_ball(*ball)
        s.poke("_phase", 2)
    sim.run(0.3, sample=apply)
    apply(sim)
    sim.poke("_phase", 1)


def wait_until(sim, fn, tries=40):
    for _ in range(tries):
        if fn(sim):
            return True
        sim.run(0.05)
    return fn(sim)


def end_and_title(sim, stage_goal):
    """poke 20 pontos, encena o ponto final, volta ao titulo."""
    sim.wait_phase(1)
    sim.poke("_score_p", 20)
    stage_goal(sim)
    sim.run(3.5)
    ok = sim.var("_game_state") == 2
    sim.press(5, 0x02)              # M volta ao titulo
    sim.run(2.5)
    return ok and sim.var("_game_state") == 0


def next_mode_start(sim, expect):
    sim.press(0, 0x04)              # P: proxima modalidade
    ok = sim.var("_mode") == expect
    sim.press(5, 0x02)              # M comeca
    sim.run(0.5)
    return ok and sim.var("_game_state") == 1 and \
        sim.var("_mode") == expect


# ---------- cenario 1: titulo, menu e as 5 modalidades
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
check("titulo/menu desenhado (ciano/magenta/laranja)",
      sim.count_color(1) > 200 and sim.count_color(2) > 200
      and sim.count_color(3) > 500,
      "ciano=%d magenta=%d laranja=%d" % (
          sim.count_color(1), sim.count_color(2), sim.count_color(3)))
save_images(sim, "/tmp/video-olympics-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(0, 0x04)                  # P: proxima (hoquei)
check("menu: P avanca a modalidade", sim.var("_mode") == 1,
      "modo=%d" % sim.var("_mode"))
sim.press(7, 0x02)                  # O: anterior (tenis)
check("menu: O volta a modalidade", sim.var("_mode") == 0,
      "modo=%d" % sim.var("_mode"))

# ----- tenis
sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca tenis no modo teclado",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1 and sim.var("_mode") == 0
      and sim.var("_score_p") == 0 and sim.var("_score_e") == 0)
sim.wait_phase(1)
check("saque termina e o jogo comeca", sim.var("_phase") == 1)
for _ in range(200):
    if sim.count_color(3, 16) > 300 and sim.count_color(1, 16) > 30 \
            and sim.count_color(2, 16) > 30:
        break
    sim.run(0.01)
check("quadra de tenis desenhada",
      sim.count_color(3, 16) > 300 and sim.count_color(1, 16) > 30
      and sim.count_color(2, 16) > 30,
      "laranja=%d ciano=%d magenta=%d" % (
          sim.count_color(3, 16), sim.count_color(1, 16),
          sim.count_color(2, 16)))

y0 = sim.var("_player_y")
sim.hold(1, 0x04, 0.7)              # Q sobe (modo teclado)
y1 = sim.var("_player_y")
check("tenis: Q move a raquete p/ cima", y1 <= y0 - 12,
      "player_y %d -> %d" % (y0, y1))
sim.hold(1, 0x01, 0.7)              # A desce
check("tenis: A move a raquete p/ baixo",
      sim.var("_player_y") >= y1 + 12,
      "player_y %d -> %d" % (y1, sim.var("_player_y")))

# previa: cena de tenis encenada
stage(sim, {0: (14, 92), 1: (114, 118)}, (46, 100, 38, 10))
for _ in range(60):                 # espera um quadro completo
    sim.run(0.02)
    if sim.count_color(1, 16) > 30 and sim.count_color(2, 16) > 30:
        break
snapshot = bytes(sim.m.memory[0x8000:0x8000 + 6144])


class Snap:
    def pixel(self, x, y):
        b = snapshot[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# rebater com efeito: contato abaixo do centro manda p/ baixo
stage(sim, {0: (14, 103)}, (32, 111, -56, 0))
wait_until(sim, lambda s: s.stat(0) >= 1)
check("tenis: rebate a bola", sim.stat(0) >= 1 and sim.ball_vx() > 0,
      "rebatidas=%d vx=%d" % (sim.stat(0), sim.ball_vx()))
check("tenis: efeito pelo ponto de contato (vy p/ baixo)",
      sim.ball_vy() > 8, "vy=%d" % sim.ball_vy())

# IA rebate
he0 = sim.stat(1)
stage(sim, {1: (114, 103)}, (96, 103, 56, 0))
wait_until(sim, lambda s: s.stat(1) > he0)
check("tenis: IA rebate a bola",
      sim.stat(1) > he0 and sim.ball_vx() < 0,
      "rebatidas IA=%d vx=%d" % (sim.stat(1), sim.ball_vx()))

# ponto seu: bola passa da IA
stage(sim, {1: (114, 160)}, (112, 40, 64, 0))
wait_until(sim, lambda s: s.var("_score_p") >= 1)
check("tenis: ponto ao passar da IA", sim.var("_score_p") >= 1,
      "placar %d x %d" % (sim.var("_score_p"), sim.var("_score_e")))
check("placar espelhado no modo de jogo",
      sim.m.memory[0x123] == sim.var("_score_p") & 0xFF
      and sim.m.memory[0x124] == sim.var("_score_e") & 0xFF,
      "%d/%d" % (sim.m.memory[0x123], sim.m.memory[0x124]))


def tennis_goal(s):
    stage(s, {1: (114, 160)}, (112, 40, 64, 0))


check("tenis: 21 encerra e volta ao titulo",
      end_and_title(sim, tennis_goal),
      "vitorias=%d nivel=%d" % (sim.var("_wins"),
                                sim.var("_difficulty")))
check("vitoria sobe a dificuldade",
      sim.var("_wins") == 1 and sim.var("_difficulty") == 1)

# ----- hoquei
check("menu+inicio: hoquei", next_mode_start(sim, 1))
sim.wait_phase(1)
se = sim.var("_score_e")
stage(sim, {0: (14, 160)}, (24, 40, -64, 0))
wait_until(sim, lambda s: s.ball_vx() > 0)
check("hoquei: parede lateral ricocheteia (sem gol)",
      sim.ball_vx() > 0 and sim.var("_score_e") == se,
      "vx=%d placar IA=%d" % (sim.ball_vx(), sim.var("_score_e")))
stage(sim, {1: (114, 40)}, (98, 103, 72, 0))
wait_until(sim, lambda s: s.var("_score_p") >= 1)
check("hoquei: gol pela boca", sim.var("_score_p") >= 1,
      "placar %d x %d" % (sim.var("_score_p"), sim.var("_score_e")))


def hockey_goal(s):
    stage(s, {1: (114, 40)}, (98, 103, 72, 0))


check("hoquei: 21 encerra e volta ao titulo",
      end_and_title(sim, hockey_goal))

# ----- parede
check("menu+inicio: parede", next_mode_start(sim, 2))
sim.wait_phase(1)
sim.poke("_target_y", 94)
stage(sim, {}, (88, 103, 64, 0))
wait_until(sim, lambda s: s.stat(2) >= 1)
check("parede: acerto na parede pontua e ricocheteia",
      sim.stat(2) >= 1 and sim.var("_score_p") >= 1
      and sim.ball_vx() < 0,
      "acertos=%d placar=%d vx=%d" % (
          sim.stat(2), sim.var("_score_p"), sim.ball_vx()))
stage(sim, {0: (14, 160)}, (24, 40, -64, 0))
wait_until(sim, lambda s: s.var("_score_e") >= 1)
check("parede: erro pontua p/ a parede", sim.var("_score_e") >= 1,
      "placar %d x %d" % (sim.var("_score_p"), sim.var("_score_e")))


def wall_goal(s):
    stage(s, {}, (88, 103, 64, 0))


check("parede: 21 encerra e volta ao titulo",
      end_and_title(sim, wall_goal))

# ----- basquete
check("menu+inicio: basquete", next_mode_start(sim, 3))
sim.wait_phase(1)
x0 = sim.var("_player_x")
sim.hold(0, 0x04, 0.6)              # P: raquete 2D p/ a direita
check("basquete: raquete move p/ o lado (2D)",
      sim.var("_player_x") >= x0 + 8,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))
# rebatida p/ cima com gravidade
stage(sim, {0: (32, 150)}, (32, 136, 0, 56))
wait_until(sim, lambda s: s.stat(0) >= 1)
check("basquete: rebate p/ cima (gravidade)",
      sim.stat(0) >= 1 and sim.ball_vy() < 0,
      "rebatidas=%d vy=%d" % (sim.stat(0), sim.ball_vy()))
# cesta no aro direito vale 2
stage(sim, {}, (110, 34, 0, 48))
wait_until(sim, lambda s: s.stat(3) >= 1)
check("basquete: cesta vale 2 pontos",
      sim.stat(3) >= 1 and sim.var("_score_p") >= 2,
      "cestas=%d placar=%d" % (sim.stat(3), sim.var("_score_p")))


def basket_goal(s):
    stage(s, {}, (110, 34, 0, 48))


check("basquete: 21 encerra e volta ao titulo",
      end_and_title(sim, basket_goal))

# ----- volei
check("menu+inicio: volei", next_mode_start(sim, 4))
sim.wait_phase(1)
# rebatida p/ cima
stage(sim, {0: (32, 150)}, (32, 136, 0, 56))
wait_until(sim, lambda s: s.stat(0) >= 1)
check("volei: rebate p/ cima e p/ a rede",
      sim.stat(0) >= 1 and sim.ball_vy() < 0 and sim.ball_vx() > 0,
      "rebatidas=%d vx=%d vy=%d" % (
          sim.stat(0), sim.ball_vx(), sim.ball_vy()))
# rede ricocheteia (raquetes longe do caminho)
stage(sim, {0: (20, 170), 1: (108, 170)}, (52, 130, 64, 0))
wait_until(sim, lambda s: s.ball_vx() < 0)
check("volei: rede ricocheteia a bola baixa",
      sim.ball_vx() < 0, "vx=%d ball_x=%d" % (
          sim.ball_vx(), sim.var("_ball_x")))
# ponto: bola no chao do lado da IA
stage(sim, {}, (92, 176, 0, 56))
wait_until(sim, lambda s: s.var("_score_p") >= 1)
check("volei: ponto com a bola no chao da IA",
      sim.var("_score_p") >= 1 and sim.stat(4) >= 1,
      "placar %d x %d" % (sim.var("_score_p"), sim.var("_score_e")))


def volley_goal(s):
    stage(s, {}, (92, 176, 0, 56))


check("volei: 21 encerra e volta ao titulo",
      end_and_title(sim, volley_goal))
check("cinco vitorias: dificuldade no maximo",
      sim.var("_wins") == 5 and sim.var("_difficulty") == 5,
      "vitorias=%d nivel=%d" % (sim.var("_wins"),
                                sim.var("_difficulty")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("nao travou (halted=False)", not sim.m.halted)

# ---------- cenario 2: fogo do joystick comeca
sim2 = Sim()
sim2.run(2)
sim2.press(1, 0x10)                 # joystick direita: proxima
check("menu: lado do joystick avanca a modalidade",
      sim2.var("_mode") == 1, "modo=%d" % sim2.var("_mode"))
sim2.press(1, 0x08)                 # joystick esquerda: anterior
check("menu: lado do joystick volta a modalidade",
      sim2.var("_mode") == 0, "modo=%d" % sim2.var("_mode"))
sim2.press(1, 0x20)                 # fogo / tecla 9
sim2.run(0.5)
check("fogo comeca no modo joystick",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_game_state") == 1)
sim2.wait_phase(1)
y0 = sim2.var("_player_y")
sim2.hold(1, 0x02, 0.7)             # joystick cima
y1 = sim2.var("_player_y")
check("joystick cima move a raquete p/ cima", y1 <= y0 - 8,
      "player_y %d -> %d" % (y0, y1))
sim2.hold(1, 0x04, 0.9)             # joystick baixo (bit Q)
check("joystick baixo (Q) move p/ baixo no modo joystick",
      sim2.var("_player_y") >= y1 + 8,
      "player_y %d -> %d" % (y1, sim2.var("_player_y")))
check("nao travou no joystick (halted=False)", not sim2.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

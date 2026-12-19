#!/usr/bin/env python3
"""Smoke test do binario do BREAKOUT (classico de 1978) num
emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m). Posicao da bola
em 1/16 de pixel (ball_x16/ball_y16).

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
  1. titulo -> M comeca (teclado): 5 bolas, parede de 108
     tijolos, saque, raquete O/P, lancamento, angulo pelo
     contato, velocidade sobe aos 4 rebotes, teto encolhe a
     raquete, tijolos vermelho/amarelo/verde valem 7/4/1 com
     aceleracao nas fileiras altas, perder as 5 bolas, fim de
     jogo e volta ao titulo.
  2. limpar a parede traz a SEGUNDA parede (108 tijolos, saque);
     limpar a segunda vence o jogo (duas paredes por partida).
  3. fogo do joystick comeca (modo joystick): lados e lancamento.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "breakout78"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/breakout78-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_paddle_x", "_paddle_w",
             "_ball_x16", "_ball_y16", "_ball_vx", "_ball_vy",
             "_bricks_left", "_wall_level", "_walls_cleared",
             "_speed_level", "_hits_count", "_shrunk",
             "_state_serve", "_won",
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



def poke_ball(sim, px, py, vx, vy):
    sim.poke("_ball_x16", px << 4)
    sim.poke("_ball_y16", py << 4)
    sim.poke("_ball_vx", vx)
    sim.poke("_ball_vy", vy)


def start(joystick=False):
    sim = Sim()
    sim.run(2)
    if joystick:
        sim.press(1, 0x20)              # fogo comeca (joystick)
    else:
        sim.press(5, 0x02)              # M comeca (teclado)
    sim.run(0.5)
    return sim


def launch(sim, joystick=False):
    if joystick:
        sim.press(1, 0x20, 0.2)
    else:
        sim.press(5, 0x02, 0.2)
    sim.run(0.2)



def break_one(sim):
    """Roda ate o placar mudar (um tijolo), sem deixar a bola
    quicar e quebrar o tijolo da fileira de cima na mesma janela."""
    score0 = sim.varu("_score")
    for _ in range(40):
        sim.run(0.02)
        if sim.varu("_score") != score0:
            break

# ---------- cenario 1: titulo e partida no teclado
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
check("titulo desenhado (fundo azul + fileiras coloridas)",
      sim.colors()[2] > 15000 and sim.colors()[3] > 500
      and sim.colors()[1] > 500 and sim.colors()[0] > 500,
      str(sim.colors()))
save_images(sim, "/tmp/breakout78-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca: 5 bolas, 108 tijolos, parede 1, saque",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_lives") == 5 and sim.var("_bricks_left") == 108
      and sim.var("_wall_level") == 1
      and sim.var("_state_serve") == 1
      and sim.var("_paddle_w") == 20 and sim.var("_won") == 0,
      "vidas=%d tijolos=%d saque=%d" % (sim.var("_lives"),
      sim.var("_bricks_left"), sim.var("_state_serve")))
x0 = sim.var("_paddle_x")
sim.hold(0, 0x04, 0.6)                  # P direita
check("P move a raquete para a direita",
      sim.var("_paddle_x") >= x0 + 8,
      "paddle_x %d -> %d" % (x0, sim.var("_paddle_x")))
x0 = sim.var("_paddle_x")
sim.hold(7, 0x02, 0.6)                  # O esquerda
check("O move a raquete para a esquerda",
      sim.var("_paddle_x") <= x0 - 8,
      "paddle_x %d -> %d" % (x0, sim.var("_paddle_x")))

launch(sim)
check("M lanca a bola do saque",
      sim.var("_state_serve") == 0 and sim.var("_ball_vy") < 0,
      "vy=%d" % sim.var("_ball_vy"))

# angulo pelo contato: centro reto (e 4o rebote acelera)
sim.poke("_hits_count", 3)
px = sim.var("_paddle_x")
poke_ball(sim, px + 9, 158, 0, 32)
sim.run(0.4)
check("rebote no centro sai quase reto",
      sim.var("_ball_vy") < 0 and abs(sim.var("_ball_vx")) <= 3,
      "vx=%d vy=%d" % (sim.var("_ball_vx"), sim.var("_ball_vy")))
check("velocidade sobe apos 4 rebotes na raquete",
      sim.var("_hits_count") >= 4 and sim.var("_speed_level") >= 1,
      "rebotes=%d nivel=%d" % (sim.var("_hits_count"),
      sim.var("_speed_level")))
# borda abre o angulo
px = sim.var("_paddle_x")
poke_ball(sim, px + sim.var("_paddle_w") - 2, 158, 0, 32)
sim.run(0.4)
check("rebote na borda sai bem aberto",
      sim.var("_ball_vx") >= 10 and sim.var("_ball_vy") < 0,
      "vx=%d vy=%d" % (sim.var("_ball_vx"), sim.var("_ball_vy")))

# teto atras da parede encolhe a raquete
poke_ball(sim, 60, 24, 0, -32)
sim.run(0.4)
check("bola no teto encolhe a raquete (20 -> 10)",
      sim.var("_shrunk") == 1 and sim.var("_paddle_w") == 10,
      "largura=%d" % sim.var("_paddle_w"))
# tijolo vermelho da fileira do topo vale 7 e acelera
score0, bricks0 = sim.varu("_score"), sim.var("_bricks_left")
poke_ball(sim, 11, 34, 0, 32)
break_one(sim)
check("quebrar tijolo vermelho vale 7 pontos",
      sim.varu("_score") == score0 + 7
      and sim.var("_bricks_left") == bricks0 - 1,
      "pontos=%d tijolos=%d" % (sim.varu("_score"),
      sim.var("_bricks_left")))
check("fileira vermelha acelera a bola",
      sim.var("_speed_level") >= 2,
      "nivel=%d" % sim.var("_speed_level"))
# tijolo amarelo vale 4 e acelera de novo
score0 = sim.varu("_score")
poke_ball(sim, 17, 52, 0, 32)
break_one(sim)
check("quebrar tijolo amarelo vale 4 pontos e acelera",
      sim.varu("_score") == score0 + 4
      and sim.var("_speed_level") >= 3,
      "pontos=%d nivel=%d" % (sim.varu("_score"),
      sim.var("_speed_level")))
# tijolo verde vale 1
score0 = sim.varu("_score")
poke_ball(sim, 23, 66, 0, 32)
break_one(sim)
check("quebrar tijolo verde vale 1 ponto",
      sim.varu("_score") == score0 + 1,
      "pontos=%d" % sim.varu("_score"))
check("placar espelhado no modo de jogo (MC_SCOREA=pts/10)",
      sim.m.memory[0x123] == sim.varu("_score") // 10)
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: parede, bola no meio, raquete (melhor quadro,
# para nao pegar o instante entre apagar e redesenhar)
poke_ball(sim, 62, 118, 9, -20)
best = (0, None)
for _ in range(20):
    sim.run(0.02)
    red_low = sum(1 for y in range(100, 192) for x in range(128)
                  if sim.pixel(x, y) == 3)
    if red_low > best[0]:
        best = (red_low, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM, "preview.png")
print("preview.png atualizado")

# perder as 5 bolas: fim de jogo e volta ao titulo
for expected in (4, 3, 2, 1, 0):
    if sim.var("_state_serve"):
        launch(sim)
    poke_ball(sim, 10, 186, 0, 40)
    sim.run(1.6)
    check("perder a bola deixa %d vida(s)" % expected,
          sim.var("_lives") == expected,
          "vidas=%d saque=%d" % (sim.var("_lives"),
          sim.var("_state_serve")))
    if expected == 4:
        check("saque seguinte restaura raquete e velocidade",
              sim.var("_paddle_w") == 20 and sim.var("_shrunk") == 0
              and sim.var("_speed_level") == 0
              and sim.var("_hits_count") == 0,
              "largura=%d nivel=%d" % (sim.var("_paddle_w"),
              sim.var("_speed_level")))
sim.press(5, 0x02)                      # M volta ao titulo
sim.run(0.5)
check("fogo no fim de jogo volta ao titulo",
      sim.colors()[2] > 15000 and sim.var("_lives") == 0,
      str(sim.colors()))

# ---------- cenario 2: duas paredes por partida
sim2 = start()
launch(sim2)
sim2.poke("_bricks_left", 1)
poke_ball(sim2, 23, 66, 0, 32)          # quebra o "ultimo" tijolo
sim2.run(1.2)
check("limpar a parede traz a segunda (108 tijolos, saque)",
      sim2.var("_wall_level") == 2
      and sim2.var("_walls_cleared") == 1
      and sim2.var("_bricks_left") == 108
      and sim2.var("_state_serve") == 1
      and sim2.var("_lives") == 5,
      "parede=%d tijolos=%d vidas=%d" % (sim2.var("_wall_level"),
      sim2.var("_bricks_left"), sim2.var("_lives")))
check("segunda parede comeca um degrau mais rapida",
      sim2.var("_speed_level") == 1,
      "nivel=%d" % sim2.var("_speed_level"))
launch(sim2)
sim2.poke("_bricks_left", 1)
poke_ball(sim2, 23, 66, 0, 32)
sim2.run(2.5)
check("limpar a segunda parede vence o jogo",
      sim2.var("_won") == 1 and sim2.var("_walls_cleared") == 2,
      "venceu=%d limpas=%d" % (sim2.var("_won"),
      sim2.var("_walls_cleared")))

# ---------- cenario 3: fogo do joystick comeca
sim3 = start(joystick=True)
check("fogo comeca no modo joystick",
      sim3.var("_control_joystick_mode") == 1
      and sim3.var("_lives") == 5 and sim3.var("_state_serve") == 1)
x0 = sim3.var("_paddle_x")
sim3.hold(1, 0x10, 0.6)                 # joystick direita
check("joystick direita move a raquete",
      sim3.var("_paddle_x") >= x0 + 8,
      "paddle_x %d -> %d" % (x0, sim3.var("_paddle_x")))
x0 = sim3.var("_paddle_x")
sim3.hold(1, 0x08, 0.6)                 # joystick esquerda
check("joystick esquerda move a raquete",
      sim3.var("_paddle_x") <= x0 - 8,
      "paddle_x %d -> %d" % (x0, sim3.var("_paddle_x")))
launch(sim3, joystick=True)
check("fogo lanca a bola no modo joystick",
      sim3.var("_state_serve") == 0 and sim3.var("_ball_vy") < 0)
check("nao travou (halted=False)", not sim3.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Smoke test do binario do BUMP 'N' JUMP num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): salto negado devagar, Q acelera,
     O/P dirigem, A freia, M pula rapido e pousa; previa de jogo.
  2. empurrao: rival posicionado ao lado e empurrado para fora da
     pista (bumps/kills/pontos).
  3. vao de agua do trecho 5 (distancia 1386..1429): pular por
     cima atravessa sem morrer; sem pular, cai na agua e perde
     a vida.
  4. fim de fase: poke perto de 3200 -> fase 2 com bonus e tanque
     cheio; combustivel zerado perde a vida.
  5. fogo do joystick comeca (modo joystick): cima acelera,
     direita/esquerda dirigem, baixo freia, fogo pula.
  6. morte com 1 vida -> fim de jogo -> M volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "bumpnjump"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/bumpnjump-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_phase", "_fuel", "_speed8",
             "_player_x", "_player_x8", "_air_h8", "_airborne",
             "_jumps", "_jump_denied", "_bumps", "_kills",
             "_dist_px", "_dist8", "_rivals_active", "_rival0_x",
             "_rival0_y", "_invuln", "_rival_on", "_rival_x8",
             "_rival_d8", "_rival_speed8", "_rival_vx8",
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

    def var(self, name, idx=0):
        addr = symbols[name] + idx * 2
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def varu(self, name):
        addr = symbols[name]
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def poke(self, name, value, idx=0):
        addr = symbols[name] + idx * 2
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


def start_keyboard():
    sim = Sim()
    sim.run(4)                          # desenho do titulo e lento
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(2.0)                        # desenho inicial da pista
    return sim


def keep_invuln(s):
    s.m.memory[symbols["_invuln"]] = 200
    s.m.memory[symbols["_invuln"] + 1] = 0


# ---------- cenario 1: titulo, teclado, velocidade, salto
sim = Sim()
sim.run(4)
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
check("titulo desenhado (agua azul, pista amarela, grama verde,"
      " carro vermelho)",
      sim.colors()[2] > 4000 and sim.colors()[1] > 3000
      and sim.colors()[0] > 500 and sim.colors()[3] > 500,
      str(sim.colors()))
save_images(sim, "/tmp/bumpnjump-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(2.0)                            # desenho inicial da pista
check("M comeca no modo teclado: fase 1, 3 vidas, tanque cheio",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_phase") == 1 and sim.var("_lives") == 3
      and sim.var("_fuel") > 1400 and sim.varu("_score") == 0,
      "fase=%d vidas=%d comb=%d" % (sim.var("_phase"),
      sim.var("_lives"), sim.var("_fuel")))
# salto negado parado
sim.press(5, 0x02, 0.5)                 # M tenta pular parado
check("salto negado em baixa velocidade",
      sim.var("_jump_denied") >= 1 and sim.var("_jumps") == 0
      and sim.var("_airborne") == 0,
      "negados=%d" % sim.var("_jump_denied"))
dist0 = sim.var("_dist_px")
sim.hold(1, 0x04, 2.5)                  # Q acelera
check("Q acelera e a pista rola",
      sim.var("_speed8") >= 24
      and sim.var("_dist_px") > dist0 + 40,
      "vel8=%d dist %d -> %d" % (sim.var("_speed8"), dist0,
      sim.var("_dist_px")))
x0 = sim.var("_player_x")
sim.hold(0, 0x04, 0.7)                  # P dirige p/ direita
check("P dirige para a direita", sim.var("_player_x") > x0 + 4,
      "x %d -> %d" % (x0, sim.var("_player_x")))
x0 = sim.var("_player_x")
sim.hold(7, 0x02, 1.2)                  # O dirige p/ esquerda
check("O dirige para a esquerda", sim.var("_player_x") < x0 - 4,
      "x %d -> %d" % (x0, sim.var("_player_x")))
# salto rapido: mantem Q, aperta M
max_h = [0]


def track_h(s):
    if s.var("_air_h8") > max_h[0]:
        max_h[0] = s.var("_air_h8")


sim.pressed[1] = 0x04                   # Q segurado
sim.run(0.5)
sim.pressed[5] = 0x02                   # M pula
sim.run(0.45, sample=track_h)
sim.pressed[5] = 0
sim.run(1.6, sample=track_h)
sim.pressed[1] = 0
check("M pula em velocidade e pousa",
      sim.var("_jumps") == 1 and max_h[0] > 60
      and sim.var("_airborne") == 0 and sim.var("_lives") == 3,
      "saltos=%d h_max8=%d" % (sim.var("_jumps"), max_h[0]))
sp0 = sim.var("_speed8")
sim.hold(1, 0x01, 1.0)                  # A freia
check("A freia", sim.var("_speed8") < sp0 - 8,
      "vel8 %d -> %d" % (sp0, sim.var("_speed8")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.varu("_score") >> 7),
      "MC_SCOREA=%d pontos=%d" % (sim.m.memory[0x0123],
      sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa: trecho de agua (trecho 3) com rival a frente e o carro
# do jogador visivel; captura dentro do laco p/ nao cair no meio
# do desenho do quadro
sim.poke("_dist8", (3 * 256 + 40) * 8)
sim.poke("_speed8", 30)
sim.poke("_player_x8", 64 * 8)
sim.poke("_invuln", 300)
sim.poke("_rival_on", 1, 0)
sim.poke("_rival_x8", 50 * 8, 0)
sim.poke("_rival_d8", (3 * 256 + 40 + 70) * 8, 0)
sim.poke("_rival_speed8", 20, 0)
sim.poke("_rival_vx8", 0, 0)
sim.pressed[1] = 0x04                   # Q: mantem a velocidade
best = [None]


def capture(s):
    if best[0] is not None:
        return
    px = s.var("_player_x")
    red = sum(1 for yy in range(138, 163)
              for xx in range(px - 8, px + 9) if s.pixel(xx, yy) == 3)
    blue = sum(1 for yy in range(14, 80)
               for xx in range(0, 128) if s.pixel(xx, yy) == 2)
    yellow = sum(1 for yy in range(14, 192)
                 for xx in range(0, 128) if s.pixel(xx, yy) == 1)
    stripe = sum(1 for yy in range(140, 148)
                 for xx in range(px - 2, px + 3)
                 if s.pixel(xx, yy) == 1)
    cabin = sum(1 for yy in range(148, 156)
                for xx in range(px - 2, px + 3)
                if s.pixel(xx, yy) == 2)
    if red > 60 and blue > 1500 and yellow > 3000 \
            and stripe > 4 and cabin > 6 \
            and s.var("_dist_px") > 840 \
            and s.var("_rivals_active") > 0:
        best[0] = bytes(s.m.memory[0x8000:0x8000 + 6144])


for _ in range(40):
    sim.run(0.25, sample=capture)
    if best[0] is not None:
        break
sim.pressed[1] = 0


class Snap:
    def pixel(self, x, y):
        b = best[0][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


if best[0] is not None:
    save_images(Snap(), PPM)
else:
    save_images(sim, PPM)
print("preview.png atualizado")
check("previa com agua, pista e carros capturada",
      best[0] is not None,
      "rivais=%d dist=%d" % (sim.var("_rivals_active"),
      sim.var("_dist_px")))

# ---------- cenario 2: empurrao tira o rival da pista
sim2 = start_keyboard()
sim2.poke("_invuln", 300)
sim2.poke("_speed8", 30)
# rival ao lado do jogador, um pouco a frente, devagar
sim2.poke("_rival_on", 1, 0)
sim2.poke("_rival_x8", sim2.var("_player_x8") + 7 * 8, 0)
sim2.poke("_rival_d8", sim2.varu("_dist8") + 10 * 8, 0)
sim2.poke("_rival_speed8", 12, 0)
sim2.poke("_rival_vx8", 0, 0)
score0 = sim2.varu("_score")
sim2.pressed[1] = 0x04                  # Q acelera p/ encostar
sim2.pressed[0] = 0x04                  # P empurra p/ direita
for _ in range(40):
    sim2.run(0.25, sample=keep_invuln)
    if sim2.var("_bumps") > 0:
        break
sim2.pressed[0] = 0
check("encostar empurra o rival (bumps > 0)",
      sim2.var("_bumps") > 0,
      "empurroes=%d rival_vx8=%d" % (sim2.var("_bumps"),
      sim2.var("_rival_vx8", 0)))
# rival jogado para fora, sobre a agua do trecho 3: destruido
sim2.poke("_dist8", (3 * 256 + 60) * 8)
sim2.poke("_rival_on", 1, 0)
sim2.poke("_rival_x8", 118 * 8, 0)
sim2.poke("_rival_d8", (3 * 256 + 90) * 8, 0)
sim2.poke("_rival_speed8", 16, 0)
sim2.poke("_rival_vx8", 8, 0)
kills0 = sim2.var("_kills")
for _ in range(20):
    sim2.run(0.25, sample=keep_invuln)
    if sim2.var("_kills") > kills0:
        break
sim2.pressed[1] = 0
check("rival fora da pista na agua e destruido e pontua",
      sim2.var("_kills") > kills0
      and sim2.varu("_score") >= score0 + 200,
      "destruidos=%d pontos=%d" % (sim2.var("_kills"),
      sim2.varu("_score")))

# ---------- cenario 3: vao de agua (trecho 5, 1386..1429)
sim3 = start_keyboard()
sim3.poke("_invuln", 0)
sim3.poke("_dist8", (1386 - 46) * 8)
sim3.poke("_speed8", 34)
sim3.poke("_player_x8", 64 * 8)
sim3.pressed[1] = 0x04                  # Q a toda
sim3.run(0.3)
sim3.pressed[5] = 0x02                  # M pula o vao
sim3.run(0.45)
sim3.pressed[5] = 0
for _ in range(20):
    sim3.run(0.25)
    if sim3.var("_dist_px") > 1460:
        break
sim3.pressed[1] = 0
check("pular por cima do vao de agua atravessa sem morrer",
      sim3.var("_jumps") >= 1 and sim3.var("_lives") == 3
      and sim3.var("_dist_px") > 1430,
      "saltos=%d vidas=%d dist=%d" % (sim3.var("_jumps"),
      sim3.var("_lives"), sim3.var("_dist_px")))

sim3b = start_keyboard()
sim3b.poke("_invuln", 0)
sim3b.poke("_dist8", (1386 - 46) * 8)
sim3b.poke("_speed8", 34)
sim3b.poke("_player_x8", 64 * 8)
sim3b.pressed[1] = 0x04                 # Q sem pular: cai na agua
for _ in range(30):
    sim3b.run(0.25)
    if sim3b.var("_lives") < 3:
        break
sim3b.pressed[1] = 0
check("sem pular, cair no vao de agua perde a vida",
      sim3b.var("_lives") == 2 and sim3b.var("_water_deaths") >= 1,
      "vidas=%d mortes_agua=%d" % (sim3b.var("_lives"),
      sim3b.var("_water_deaths")))

# ---------- cenario 4: fim de fase e combustivel
sim4 = start_keyboard()
sim4.poke("_dist8", (3200 - 60) * 8)
sim4.poke("_speed8", 34)
sim4.poke("_fuel", 1000)
sim4.pressed[1] = 0x04
for _ in range(30):
    sim4.run(0.25, sample=keep_invuln)
    if sim4.var("_phase") >= 2:
        break
sim4.pressed[1] = 0
check("completar a distancia avanca a fase com bonus e tanque cheio",
      sim4.var("_phase") == 2 and sim4.var("_phase_bonus") > 100
      and sim4.var("_fuel") > 1400,
      "fase=%d bonus=%d comb=%d" % (sim4.var("_phase"),
      sim4.var("_phase_bonus"), sim4.var("_fuel")))
sim4.poke("_fuel", 3)
sim4.poke("_speed8", 30)
lives0 = sim4.var("_lives")
sim4.pressed[1] = 0x04
for _ in range(30):
    sim4.run(0.25, sample=keep_invuln)
    if sim4.var("_lives") < lives0:
        break
sim4.pressed[1] = 0
check("combustivel zerado perde o carro",
      sim4.var("_lives") == lives0 - 1,
      "vidas %d -> %d" % (lives0, sim4.var("_lives")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(4)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(2.0)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_lives") == 3 and sim5.var("_phase") == 1)
sim5.hold(1, 0x02, 2.5)                 # joystick cima acelera
check("joystick cima acelera", sim5.var("_speed8") >= 24,
      "vel8=%d" % sim5.var("_speed8"))
x0 = sim5.var("_player_x")
sim5.hold(1, 0x10, 0.7)                 # joystick direita
check("joystick direita dirige", sim5.var("_player_x") > x0 + 4,
      "x %d -> %d" % (x0, sim5.var("_player_x")))
x0 = sim5.var("_player_x")
sim5.hold(1, 0x08, 1.2)                 # joystick esquerda
check("joystick esquerda dirige", sim5.var("_player_x") < x0 - 4,
      "x %d -> %d" % (x0, sim5.var("_player_x")))
sp0 = sim5.var("_speed8")
sim5.hold(1, 0x04, 1.0)                 # joystick baixo freia (bit Q)
check("joystick baixo freia", sim5.var("_speed8") < sp0 - 8,
      "vel8 %d -> %d" % (sp0, sim5.var("_speed8")))
sim5.poke("_speed8", 32)
sim5.press(1, 0x20, 0.45)               # fogo pula
sim5.run(0.5)
check("fogo do joystick pula em velocidade",
      sim5.var("_jumps") >= 1,
      "saltos=%d" % sim5.var("_jumps"))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: morte, fim de jogo, volta ao titulo
sim6 = start_keyboard()
sim6.poke("_lives", 1)
sim6.poke("_fuel", 3)
sim6.poke("_speed8", 30)
sim6.pressed[1] = 0x04
for _ in range(40):
    sim6.run(0.25)
    if sim6.var("_lives") == 0:
        break
sim6.pressed[1] = 0
check("perder o ultimo carro encerra o jogo",
      sim6.var("_lives") == 0 and sim6.var("_deaths") == 1,
      "vidas=%d mortes=%d" % (sim6.var("_lives"),
      sim6.var("_deaths")))
for _ in range(60):                     # animacao + tela de fim
    if sim6.pixel(14, 50) == 0 and sim6.pixel(20, 54) == 2:
        break
    sim6.run(0.25)
check("fim de jogo desenhado (caixa verde sobre a pista)",
      sim6.pixel(14, 50) == 0 and sim6.pixel(20, 54) == 2,
      str(sim6.colors()))
sim6.press(5, 0x02)                     # M volta ao titulo
sim6.run(3.5)
check("fogo volta ao titulo (fase 1 de apresentacao)",
      sim6.var("_phase") == 1 and sim6.colors()[2] > 4000,
      "fase=%d" % sim6.var("_phase"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

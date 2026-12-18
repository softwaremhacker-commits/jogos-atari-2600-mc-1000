#!/usr/bin/env python3
"""Smoke test do binario do MOON PATROL num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): P acelera, O freia, Q salta e
     pousa, M atira p/ frente e p/ cima ao mesmo tempo, obstaculo
     se aproxima e a pedra e destruida a tiro; previa de jogo.
  2. OVNI surge (poke ufo_timer=0), bombardeia e a bomba abre
     uma cratera no solo.
  3. ponto de controle: poke scroll perto de 700 -> trecho B com
     bonus; poke fim do percurso -> percurso 2, trecho A.
  4. fogo do joystick comeca (modo joystick): direita acelera,
     cima salta, fogo atira nos dois sentidos.
  5. morte: sem pular nem atirar, o buggy bate e perde a vida;
     com 1 vida, fim de jogo e M volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "moonpatrol"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/moonpatrol-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_course", "_section",
             "_checkpoints", "_bonus_last", "_speed_level",
             "_scroll_px", "_buggy_x", "_buggy_y", "_jumps",
             "_shots_fired", "_up_shots_fired", "_kills",
             "_ufo_count", "_obstacle_count", "_bombs_dropped",
             "_craters_made", "_deaths", "_obstacle0_x",
             "_obstacle0_type", "_ufo0_x", "_ufo_timer",
             "_control_joystick_mode", "_ticks", "_invuln"):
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


def start_keyboard():
    sim = Sim()
    sim.run(4)                          # desenho do titulo e lento
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(2.0)                        # desenho inicial do percurso
    return sim


def keep_invuln(s):
    s.m.memory[symbols["_invuln"]] = 200


# ---------- cenario 1: titulo, teclado, velocidade, salto, tiro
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
check("titulo desenhado (ceu azul, solo amarelo, montanhas vermelhas,"
      " colinas verdes)",
      sim.colors()[2] > 6000 and sim.colors()[1] > 3000
      and sim.colors()[3] > 800 and sim.colors()[0] > 800,
      str(sim.colors()))
save_images(sim, "/tmp/moonpatrol-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(2.0)                            # desenho inicial do percurso
check("M comeca no modo teclado: percurso 1, trecho A, 3 vidas",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_course") == 1 and sim.var("_section") == 0
      and sim.var("_lives") == 3 and sim.varu("_score") == 0
      and sim.var("_buggy_y") == 150,
      "percurso=%d trecho=%d vidas=%d" % (sim.var("_course"),
      sim.var("_section"), sim.var("_lives")))
scroll0 = sim.var("_scroll_px")
sim.hold(0, 0x04, 1.2)                  # P acelera
check("P aumenta a velocidade e a rolagem anda",
      sim.var("_speed_level") >= 3
      and sim.var("_scroll_px") > scroll0 + 30,
      "vel=%d scroll %d -> %d" % (sim.var("_speed_level"), scroll0,
      sim.var("_scroll_px")))
sim.hold(7, 0x02, 1.2)                  # O freia
check("O diminui a velocidade", sim.var("_speed_level") <= 1,
      "vel=%d" % sim.var("_speed_level"))
# salto: Q sobe e pousa de volta no solo
min_y = [150]


def track_y(s):
    if s.var("_buggy_y") < min_y[0]:
        min_y[0] = s.var("_buggy_y")


sim.pressed[1] = 0x04                   # Q salta (modo teclado)
sim.run(0.25, sample=track_y)
sim.pressed[1] = 0
sim.run(1.2, sample=track_y)
check("Q salta (buggy sobe) e pousa no solo",
      sim.var("_jumps") == 1 and min_y[0] < 132
      and sim.var("_buggy_y") == 150,
      "saltos=%d y_min=%d y=%d" % (sim.var("_jumps"), min_y[0],
      sim.var("_buggy_y")))
shots0 = sim.var("_shots_fired")
up0 = sim.var("_up_shots_fired")
sim.press(5, 0x02, 0.3)                 # M atira
check("M atira p/ frente e p/ cima ao mesmo tempo",
      sim.var("_shots_fired") > shots0
      and sim.var("_up_shots_fired") > up0,
      "frente %d->%d cima %d->%d" % (shots0, sim.var("_shots_fired"),
      up0, sim.var("_up_shots_fired")))
# obstaculo se aproxima e a pedra cai a tiro (segurando M)
for _ in range(30):
    if sim.var("_obstacle_count") > 0:
        break
    sim.run(0.25)
x0 = sim.var("_obstacle0_x")
sim.run(0.5)
check("obstaculo surge e se aproxima com a rolagem",
      sim.var("_obstacle_count") > 0 and sim.var("_obstacle0_x") < x0,
      "tipo=%d x %d -> %d" % (sim.var("_obstacle0_type"), x0,
      sim.var("_obstacle0_x")))
kills0, score0 = sim.var("_kills"), sim.varu("_score")
sim.pressed[5] = 0x02                   # atirando sem parar
for _ in range(60):
    sim.run(0.25, sample=keep_invuln)
    if sim.var("_kills") > kills0:
        break
sim.pressed[5] = 0
check("tiro p/ frente destroi a pedra e pontua",
      sim.var("_kills") >= 1 and sim.varu("_score") >= 50,
      "kills=%d pontos=%d" % (sim.var("_kills"), sim.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (sim.m.memory[0x0123],
      sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa: OVNI na tela + buggy visivel; captura dentro do laco,
# a cada poucos ticks, para nao cair no meio do desenho do quadro
sim.poke("_ufo_timer", 0)
best = [0, None]


def capture(s):
    if best[1] is not None:
        return
    ux, uy = s.var("_ufo0_x"), s.var("_ufo0_y")
    if s.var("_ufo_count") == 0 or not (28 < ux < 112) or uy <= 0:
        return
    body = sum(1 for yy in range(136, 147)
               for xx in range(10, 60) if s.pixel(xx, yy) == 1)
    ufo_red = sum(1 for yy in range(uy - 4, uy + 6)
                  for xx in range(ux - 9, ux + 10)
                  if s.pixel(xx, yy) == 3)
    if body > 40 and ufo_red > 25 and s.var("_obstacle_count") > 0:
        best[0] = 1
        best[1] = bytes(s.m.memory[0x8000:0x8000 + 6144])


for _ in range(60):
    sim.run(0.5, sample=capture)
    if best[1] is not None:
        break
best = tuple(best)


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


if best[1] is not None:
    save_images(Snap(), PPM)
else:
    save_images(sim, PPM)
print("preview.png atualizado")
check("OVNI atravessa a tela", best[1] is not None,
      "ovnis=%d x=%d" % (sim.var("_ufo_count"), sim.var("_ufo0_x")))

# ---------- cenario 2: OVNI bombardeia e abre cratera
sim2 = start_keyboard()
sim2.poke("_ufo_timer", 0)
for _ in range(80):
    sim2.run(0.25, sample=keep_invuln)
    if sim2.var("_craters_made") > 0:
        break
check("OVNI bombardeia (bombs_dropped > 0)",
      sim2.var("_bombs_dropped") > 0,
      "bombas=%d" % sim2.var("_bombs_dropped"))
check("bomba abre cratera no solo",
      sim2.var("_craters_made") > 0,
      "crateras=%d" % sim2.var("_craters_made"))

# ---------- cenario 3: ponto de controle e fim de percurso
sim3 = start_keyboard()
score0 = sim3.varu("_score")
sim3.poke("_scroll_px", 690)
for _ in range(20):
    sim3.run(0.25, sample=keep_invuln)
    if sim3.var("_section") >= 1:
        break
check("ponto de controle: trecho B com bonus de tempo",
      sim3.var("_section") == 1 and sim3.var("_checkpoints") == 1
      and sim3.varu("_score") >= score0,
      "trecho=%d bonus=%d pontos=%d" % (sim3.var("_section"),
      sim3.var("_bonus_last"), sim3.varu("_score")))
sim3.poke("_section", 9)
sim3.poke("_scroll_px", 6990)
for _ in range(20):
    sim3.run(0.25, sample=keep_invuln)
    if sim3.var("_course") >= 2:
        break
check("fim do percurso: percurso 2 recomeca no trecho A",
      sim3.var("_course") == 2 and sim3.var("_section") == 0,
      "percurso=%d trecho=%d pontos=%d" % (sim3.var("_course"),
      sim3.var("_section"), sim3.varu("_score")))

# ---------- cenario 4: fogo do joystick comeca (modo joystick)
sim4 = Sim()
sim4.run(4)
sim4.press(1, 0x20)                     # fogo / tecla 9
sim4.run(2.0)
check("fogo comeca no modo joystick",
      sim4.var("_control_joystick_mode") == 1
      and sim4.var("_lives") == 3 and sim4.var("_course") == 1)
sim4.hold(1, 0x10, 1.2)                 # joystick direita acelera
check("joystick direita acelera", sim4.var("_speed_level") >= 3,
      "vel=%d" % sim4.var("_speed_level"))
sim4.hold(1, 0x08, 1.2)                 # joystick esquerda freia
min_y[0] = 150
sim4.pressed[1] = 0x02                  # joystick cima salta
sim4.run(0.25, sample=track_y)
sim4.pressed[1] = 0
sim4.run(1.2, sample=track_y)
check("joystick cima salta e pousa",
      sim4.var("_jumps") == 1 and min_y[0] < 132
      and sim4.var("_buggy_y") == 150,
      "saltos=%d y_min=%d" % (sim4.var("_jumps"), min_y[0]))
shots0, up0 = sim4.var("_shots_fired"), sim4.var("_up_shots_fired")
sim4.press(1, 0x20, 0.3)                # fogo atira
check("fogo do joystick atira nos dois sentidos",
      sim4.var("_shots_fired") > shots0
      and sim4.var("_up_shots_fired") > up0,
      "frente=%d cima=%d" % (sim4.var("_shots_fired"),
      sim4.var("_up_shots_fired")))
check("nao travou (halted=False)", not sim4.m.halted)

# ---------- cenario 5: morte, fim de jogo, volta ao titulo
sim5 = start_keyboard()
sim5.poke("_lives", 1)
sim5.run(2.5)                           # invulnerabilidade inicial passa
for _ in range(60):
    if sim5.var("_lives") == 0:
        break
    sim5.run(0.5)
check("bater no obstaculo sem pular tira a vida",
      sim5.var("_lives") == 0 and sim5.var("_deaths") == 1,
      "vidas=%d mortes=%d scroll=%d" % (sim5.var("_lives"),
      sim5.var("_deaths"), sim5.var("_scroll_px")))
for _ in range(40):                     # animacao + tela de fim
    if sim5.pixel(14, 56) == 0:
        break
    sim5.run(0.25)
check("fim de jogo desenhado (caixa verde sobre a paisagem)",
      sim5.pixel(14, 56) == 0 and sim5.pixel(64, 60) == 2,
      str(sim5.colors()))
sim5.press(5, 0x02)                     # M volta ao titulo
sim5.run(3.5)
check("fogo volta ao titulo (trecho A de apresentacao)",
      sim5.var("_section") == 0 and sim5.colors()[2] > 6000,
      "trecho=%d" % sim5.var("_section"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

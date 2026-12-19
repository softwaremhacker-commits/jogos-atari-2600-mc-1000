#!/usr/bin/env python3
"""Smoke test do binario do EMPIRE STRIKES BACK num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): onda 1, escudo, relogio dos
     transportes, voar nas 4 direcoes, atirar, caminhante marcha
     e leva tiros no corpo (HP cai, pontos sobem); previa.
  2. ponto fraco piscante: tiro alinhado derruba com um tiro.
  3. dano 3: descer ate a neve pousa, reparo nivel a nivel ate
     zerar, Q decola.
  4. tiro do caminhante acerta o speeder parado na frente dele.
  5. fogo do joystick comeca (modo joystick): direita, cima, fogo.
  6. relogio zera (poke): transportes escapam e a onda avanca;
     escudo zerado (poke): base perdida, fim de jogo, volta.
  7. dano 4 com 1 vida (poke): speeder cai, fim de jogo, volta.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "empire"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/empire-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_ship_x", "_ship_y", "_ship_dir", "_score", "_lives",
             "_wave", "_damage", "_landed", "_shield",
             "_transport_timer", "_walker_count", "_walker0_x",
             "_walker0_hp", "_walker0_weak_x", "_walker0_weak_y",
             "_kills", "_weak_kills", "_shots_fired", "_hits_taken",
             "_repairs_done", "_over_reason",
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
    palette = [(240, 230, 200), (0, 200, 220), (220, 0, 180), (255, 130, 0)]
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
    sim.run(0.5)
    return sim


# ---------- cenario 1: titulo, teclado, voar, atirar, acertar corpo
sim = Sim()
sim.run(4)
check("video CG6/CSS=1 (porta 0x80=0x9A)", sim.video_mode == 0x9A,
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
check("titulo desenhado (ceu ciano, neve buff, magenta, laranja)",
      sim.colors()[1] > 9000 and sim.colors()[0] > 2500
      and sim.colors()[2] > 2500 and sim.colors()[3] > 200,
      str(sim.colors()))
save_images(sim, "/tmp/empire-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: onda 1, escudo 3, dano 0, relogio",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_wave") == 1 and sim.var("_shield") == 3
      and sim.var("_damage") == 0 and sim.var("_lives") == 3
      and sim.var("_transport_timer") > 2000
      and sim.varu("_score") == 0,
      "onda=%d escudo=%d tempo=%d" % (sim.var("_wave"),
      sim.var("_shield"), sim.var("_transport_timer")))
x0 = sim.var("_ship_x")
sim.hold(0, 0x04, 0.6)                  # P direita
check("P voa para a direita e vira o speeder",
      sim.var("_ship_x") >= x0 + 12 and sim.var("_ship_dir") == 1,
      "ship_x %d -> %d" % (x0, sim.var("_ship_x")))
x0 = sim.var("_ship_x")
sim.hold(7, 0x02, 0.6)                  # O esquerda
check("O voa para a esquerda e vira o speeder",
      sim.var("_ship_x") <= x0 - 12 and sim.var("_ship_dir") == -1,
      "ship_x %d -> %d" % (x0, sim.var("_ship_x")))
y0 = sim.var("_ship_y")
sim.hold(1, 0x04, 0.5)                  # Q sobe (modo teclado)
check("Q sobe no modo teclado", sim.var("_ship_y") <= y0 - 10,
      "ship_y %d -> %d" % (y0, sim.var("_ship_y")))
y0 = sim.var("_ship_y")
sim.hold(1, 0x01, 0.5)                  # A desce
check("A desce", sim.var("_ship_y") >= y0 + 6,
      "ship_y %d -> %d" % (y0, sim.var("_ship_y")))
shots0 = sim.var("_shots_fired")
sim.hold(5, 0x02, 1.4)                  # M atira (segurado)
check("M dispara repetido", sim.var("_shots_fired") >= shots0 + 2,
      "tiros %d -> %d" % (shots0, sim.var("_shots_fired")))
# caminhante surge e marcha para a direita (rumo ao gerador)
for _ in range(40):
    if sim.var("_walker_count") > 0 and sim.var("_walker0_x") > -42:
        break
    sim.run(0.25)
wx0 = sim.var("_walker0_x")
sim.run(2.0)
check("caminhante marcha para o gerador (x cresce)",
      sim.var("_walker_count") > 0 and sim.var("_walker0_x") >= wx0 + 4,
      "walker_x %d -> %d hp=%d" % (wx0, sim.var("_walker0_x"),
      sim.var("_walker0_hp")))
best = (0, None)


def align_body(s):
    # tiro na fileira de cima do corpo: dano normal, sem ponto fraco
    if s.var("_walker0_x") > -100:
        s.poke("_ship_x", max(12, s.var("_walker0_x") - 26))
        s.poke("_ship_y", 103)
        s.poke("_ship_dir", 1)
        frame_score = s.colors()[3] + s.colors()[2]
        if (0 < s.var("_walker0_x") < 55
                and frame_score > best[0]):
            best_local = (frame_score,
                          bytes(s.m.memory[0x8000:0x8000 + 6144]))
            best.__class__  # noqa - mantem referencia simples
            globals()["best"] = best_local


for _ in range(80):                     # espera entrar de vez na tela
    if sim.var("_walker0_x") >= 38:
        break
    sim.run(0.5)
hp0 = sim.var("_walker0_hp")
sim.hold(5, 0x02, 6.0, sample=align_body)
check("tiros no corpo tiram HP e dao pontos",
      sim.varu("_score") > 0
      and (sim.var("_walker0_hp") < hp0 or sim.var("_kills") > 0),
      "hp %d -> %d pontos=%d kills=%d" % (hp0, sim.var("_walker0_hp"),
      sim.varu("_score"), sim.var("_kills")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (sim.m.memory[0x0123],
      sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


sim.poke("_ship_x", 92)
sim.poke("_ship_y", 66)
sim.poke("_ship_dir", -1)
best = (0, None)


def capture(s):
    if s.var("_walker0_x") <= -100:
        return
    frame_score = s.colors()[3] + s.colors()[0]
    if (s.pixel(s.var("_walker0_weak_x") + 2, 111) == 3
            and s.pixel(90, 65) == 3
            and frame_score > best[0]):
        globals()["best"] = (frame_score,
                             bytes(s.m.memory[0x8000:0x8000 + 6144]))


sim.run(3.0, sample=capture)            # melhor quadro da cena
if best[1] is not None:
    save_images(Snap(), PPM)
else:
    save_images(sim, PPM)
print("preview.png atualizado")

# ---------- cenario 2: ponto fraco derruba com um tiro
sim2 = start_keyboard()
for _ in range(120):
    if sim2.var("_walker0_x") > 0:
        break
    sim2.run(0.25)


def align_weak(s):
    # atira da direita para a esquerda, na altura do ponto fraco
    if s.var("_walker0_x") > -100:
        s.poke("_ship_x", min(116, s.var("_walker0_weak_x") + 52))
        s.poke("_ship_y", s.var("_walker0_weak_y") - 1)
        s.poke("_ship_dir", -1)


sim2.hold(5, 0x02, 6.0, sample=align_weak)
check("tiro no ponto fraco piscante derruba com um tiro (+500)",
      sim2.var("_weak_kills") >= 1 and sim2.varu("_score") >= 500,
      "weak_kills=%d pontos=%d" % (sim2.var("_weak_kills"),
      sim2.varu("_score")))

# ---------- cenario 3: pouso na neve repara o dano
sim3 = start_keyboard()
sim3.poke("_damage", 3)
sim3.poke("_ship_x", 100)
sim3.poke("_ship_y", 150)
sim3.hold(1, 0x01, 1.5)                 # A desce ate a neve
check("descer ate a neve pousa o speeder",
      sim3.var("_landed") == 1 and sim3.var("_ship_y") == 162,
      "landed=%d ship_y=%d" % (sim3.var("_landed"),
      sim3.var("_ship_y")))
for _ in range(40):
    if sim3.var("_damage") == 0:
        break
    sim3.run(0.25)
check("pousado, o dano repara nivel a nivel ate zerar",
      sim3.var("_damage") == 0 and sim3.var("_repairs_done") >= 3
      and sim3.var("_landed") == 1,
      "dano=%d reparos=%d" % (sim3.var("_damage"),
      sim3.var("_repairs_done")))
sim3.press(1, 0x04, 0.4)                # Q decola
check("Q decola depois do reparo", sim3.var("_landed") == 0,
      "landed=%d ship_y=%d" % (sim3.var("_landed"),
      sim3.var("_ship_y")))

# ---------- cenario 4: tiro do caminhante acerta o speeder
sim4 = start_keyboard()
for _ in range(60):
    if sim4.var("_walker0_x") > -10:
        break
    sim4.run(0.25)


def hover_front(s):
    if s.var("_walker0_x") > -100:
        s.poke("_ship_x", min(116, s.var("_walker0_x") + 70))
        s.poke("_ship_y", 112)
        s.poke("_ship_dir", -1)


for _ in range(60):
    if sim4.var("_hits_taken") > 0:
        break
    sim4.run(0.25, sample=hover_front)
check("tiro do caminhante acerta e danifica o speeder",
      sim4.var("_hits_taken") >= 1 and sim4.var("_damage") >= 1,
      "acertos=%d dano=%d" % (sim4.var("_hits_taken"),
      sim4.var("_damage")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(4)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_lives") == 3 and sim5.var("_wave") == 1)
x0 = sim5.var("_ship_x")
sim5.hold(1, 0x10, 0.6)                 # joystick direita
check("joystick direita voa", sim5.var("_ship_x") >= x0 + 12,
      "ship_x %d -> %d" % (x0, sim5.var("_ship_x")))
y0 = sim5.var("_ship_y")
sim5.hold(1, 0x02, 0.5)                 # joystick cima
check("joystick cima sobe", sim5.var("_ship_y") <= y0 - 10,
      "ship_y %d -> %d" % (y0, sim5.var("_ship_y")))
y0 = sim5.var("_ship_y")
sim5.hold(1, 0x04, 0.5)                 # joystick baixo (Q eletrico)
check("joystick baixo desce", sim5.var("_ship_y") >= y0 + 10,
      "ship_y %d -> %d" % (y0, sim5.var("_ship_y")))
shots0 = sim5.var("_shots_fired")
sim5.press(1, 0x20, 0.3)                # fogo atira
check("fogo do joystick atira", sim5.var("_shots_fired") > shots0,
      "tiros %d -> %d" % (shots0, sim5.var("_shots_fired")))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: transportes escapam; escudo zerado perde a base
sim6 = start_keyboard()
sim6.poke("_transport_timer", 20)
sim6.run(8.0)
check("relogio zerado: transportes escapam e a onda avanca",
      sim6.var("_wave") == 2 and sim6.var("_shield") == 3
      and sim6.varu("_score") >= 1000,
      "onda=%d escudo=%d pontos=%d" % (sim6.var("_wave"),
      sim6.var("_shield"), sim6.varu("_score")))
sim6.poke("_shield", 0)
sim6.run(5.0)
check("escudo zerado: base perdida e fim de jogo desenhado",
      sim6.var("_over_reason") == 1 and sim6.pixel(14, 52) == 2,
      "motivo=%d" % sim6.var("_over_reason"))
sim6.press(5, 0x02)                     # M volta ao titulo
sim6.run(2.0)
if sim6.var("_wave") != 1:              # borda perdida na animacao
    sim6.press(5, 0x02)
    sim6.run(2.0)
sim6.run(2.0)
check("fogo volta ao titulo apos perder a base",
      sim6.var("_wave") == 1 and sim6.colors()[1] > 9000,
      "onda=%d cores=%s" % (sim6.var("_wave"), sim6.colors()))

# ---------- cenario 7: dano 4 com 1 vida derruba e encerra
sim7 = start_keyboard()
sim7.poke("_lives", 1)
sim7.poke("_damage", 4)
sim7.run(5.0)
check("dano 4 derruba o speeder e encerra sem vidas",
      sim7.var("_lives") == 0 and sim7.var("_over_reason") == 0
      and sim7.pixel(14, 52) == 2,
      "vidas=%d motivo=%d" % (sim7.var("_lives"),
      sim7.var("_over_reason")))
sim7.press(5, 0x02)
sim7.run(2.0)
if sim7.var("_wave") != 1:
    sim7.press(5, 0x02)
    sim7.run(2.0)
sim7.run(2.0)
check("fogo volta ao titulo apos o fim de jogo",
      sim7.var("_wave") == 1 and sim7.colors()[1] > 9000,
      "onda=%d" % sim7.var("_wave"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Smoke test do binario do POLE POSITION num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado) na classificacao: Q acelera na
     marcha baixa, M troca para a alta e passa do teto da baixa,
     P/O dirigem, A freia; volta de classificacao completada
     (poke) vira corrida com posicao/bonus, previa salva.
  2. tempo extra por volta, fim das 4 voltas e volta ao titulo;
     tempo esgotado na classificacao nao classifica.
  3. batida em rival derruba a velocidade; oleo faz derrapar;
     placa derruba a velocidade.
  4. fogo do joystick comeca (modo joystick): cima acelera,
     fogo troca a marcha, direita dirige, baixo (bit Q) freia.

Uso: python3 tests/smoke_z80.py [binario] [preview.ppm]
(requer os modulos z80 e Pillow)
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "poleposition"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/poleposition-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_race_state", "_lap_no", "_lap_pos", "_time_left",
             "_score", "_gear", "_grid_pos", "_qual_time",
             "_qual_elapsed", "_passed_total", "_countdown_ticks",
             "_skid", "_speed16", "_speed_kmh", "_player_x",
             "_player_x16", "_curve16", "_frames_rendered",
             "_opp_z16", "_opp_lane", "_obj_z16", "_obj_lane",
             "_obj_kind", "_control_joystick_mode", "_ticks"):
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

    def hold(self, keys, sec):
        """keys: dict linha->mascara, mantidas juntas."""
        for line, mask in keys.items():
            self.pressed[line] = mask
        self.run(sec)
        for line in keys:
            self.pressed[line] = 0

    def var(self, name, index=0):
        addr = symbols[name] + index * 2
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def poke(self, name, value, index=0):
        addr = symbols[name] + index * 2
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


def save_images(sim, ppm_path, png="preview.png", css1=False):
    if css1:    # buff, ciano, magenta, laranja
        palette = [(240, 240, 220), (0, 200, 220),
                   (220, 0, 180), (240, 130, 0)]
    else:       # verde, amarelo, azul, vermelho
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
    """Mantem os pokes por um tempo: o poke pode cair no meio de
    um frame, com o jogo ja tendo lido o valor antigo.
    values: dict nome->valor ou (nome, indice)->valor."""
    def sample(s):
        for key, value in values.items():
            if isinstance(key, tuple):
                s.poke(key[0], value, key[1])
            else:
                s.poke(key, value)
    sim.run(sec, sample=sample)



def start_keyboard(sim):
    """Titulo -> M comeca; libera a largada (countdown)."""
    sim.run(2)
    sim.press(5, 0x02)              # M comeca (teclado)
    sim.run(0.5)
    sim.poke("_countdown_ticks", 0)
    sim.run(0.3)


def poke_once(sim, values):
    for key, value in values.items():
        if isinstance(key, tuple):
            sim.poke(key[0], value, key[1])
        else:
            sim.poke(key, value)


def to_race(sim, qual_elapsed=35):
    """Completa a classificacao por poke e libera a corrida."""
    poke_once(sim, {"_countdown_ticks": 0, "_qual_elapsed": qual_elapsed,
                    "_lap_pos": 23950, "_speed16": 200 << 4,
                    "_player_x16": 64 << 4, "_curve16": 0})
    for _ in range(100):
        sim.run(0.02)
        if sim.var("_race_state") == 1:
            break
    sim.run(0.5)                    # start_countdown ja executou
    sim.poke("_countdown_ticks", 0)
    sim.run(0.3)


def finish_lap(sim):
    """Cruza a linha de chegada por poke, uma volta so."""
    lap0 = sim.var("_lap_no")
    poke_once(sim, {"_countdown_ticks": 0, "_lap_pos": 23950,
                    "_speed16": 200 << 4, "_gear": 1,
                    "_player_x16": 64 << 4, "_curve16": 0})
    for _ in range(100):
        sim.run(0.02)
        if sim.var("_lap_no") != lap0 or sim.var("_score") == 0:
            break
    sim.run(0.3)


# ---------- cenario 1: titulo, classificacao, cambio, corrida
sim = Sim()
sim.run(2)
check("video CG6 CSS=0 (porta 0x80=0x98)", sim.video_mode == 0x98,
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
check("tela de titulo desenhada", sim.colors()[0] > 1000, str(sim.colors()))
save_images(sim, "/tmp/poleposition-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca na classificacao, marcha baixa, 60 s",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_race_state") == 0 and sim.var("_gear") == 0
      and sim.var("_time_left") == 60,
      "estado=%d marcha=%d tempo=%d" % (sim.var("_race_state"),
      sim.var("_gear"), sim.var("_time_left")))
check("largada segurada pela contagem", sim.var("_countdown_ticks") > 0,
      str(sim.var("_countdown_ticks")))
sim.poke("_countdown_ticks", 0)
sim.run(0.3)
check("pista CG6 desenhada (grama verde + asfalto azul)",
      sim.colors()[0] > 1500 and sim.colors()[2] > 3000,
      str(sim.colors()))

frames0 = sim.var("_frames_rendered")
sim.hold({1: 0x04}, 3.0)            # Q acelera (marcha baixa)
fps = (sim.var("_frames_rendered") - frames0) / 3.0
check("Q acelera sem cancelar", sim.var("_speed_kmh") >= 100,
      "velocidade=%d km/h" % sim.var("_speed_kmh"))
check("ritmo de quadros dirigindo (>=8 fps)", fps >= 8,
      "%.1f fps" % fps)
sim.hold({1: 0x04}, 3.0)
check("marcha baixa segura no teto (~155)",
      120 <= sim.var("_speed_kmh") <= 165,
      "velocidade=%d km/h" % sim.var("_speed_kmh"))
sim.press(5, 0x02)                  # M troca a marcha
check("M engata a marcha alta", sim.var("_gear") == 1,
      "marcha=%d" % sim.var("_gear"))
# acelera em reta forcada (centro/curva por poke) p/ nao bater
sim.pressed[1] = 0x04
sim.run(4.0, sample=lambda s: (s.poke("_player_x16", 64 << 4),
                               s.poke("_curve16", 0)))
sim.pressed[1] = 0
check("marcha alta passa do teto da baixa",
      sim.var("_speed_kmh") >= 190,
      "velocidade=%d km/h" % sim.var("_speed_kmh"))
sim.poke("_player_x16", 64 << 4)
sim.poke("_curve16", 0)
x0 = 64
sim.hold({1: 0x04, 0: 0x04}, 0.8)   # Q + P
check("P dirige para a direita", sim.var("_player_x") >= x0 + 8,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))
sim.poke("_player_x16", 64 << 4)
sim.poke("_curve16", 0)
x0 = 64
sim.hold({1: 0x04, 7: 0x02}, 0.8)   # Q + O
check("O dirige para a esquerda", sim.var("_player_x") <= x0 - 8,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))
v0 = sim.var("_speed_kmh")
sim.hold({1: 0x01}, 1.0)            # A freia
check("A freia", sim.var("_speed_kmh") <= v0 - 30,
      "velocidade %d -> %d" % (v0, sim.var("_speed_kmh")))

# completa a classificacao em 35 s: pole position + bonus
to_race(sim, 35)
check("classificacao vira corrida na pole, com bonus",
      sim.var("_race_state") == 1 and sim.var("_lap_no") == 1
      and sim.var("_grid_pos") == 1 and sim.var("_qual_time") == 35
      and sim.var("_score") >= 800 and sim.var("_time_left") == 60,
      "pos=%d qual=%ds pontos=%d tempo=%d" % (sim.var("_grid_pos"),
      sim.var("_qual_time"), sim.var("_score"), sim.var("_time_left")))

# previa dirigindo na corrida: rivais, placa e oleo em cena
poke_hold(sim, {
    "_countdown_ticks": 0, "_speed16": 215 << 4, "_gear": 1,
    "_player_x16": 64 << 4, "_curve16": 12,
    ("_opp_z16", 0): 90 << 4, ("_opp_lane", 0): -30,
    ("_opp_z16", 1): 200 << 4, ("_opp_lane", 1): 26,
    ("_opp_z16", 2): 340 << 4, ("_opp_lane", 2): -12,
    ("_opp_z16", 3): 500 << 4, ("_opp_lane", 3): 34,
    ("_obj_z16", 0): 130 << 4, ("_obj_lane", 0): -68, ("_obj_kind", 0): 0,
    ("_obj_z16", 1): 250 << 4, ("_obj_lane", 1): 44, ("_obj_kind", 1): 1,
    ("_obj_z16", 2): 410 << 4, ("_obj_lane", 2): 68, ("_obj_kind", 2): 0,
}, 0.4)
sim.hold({1: 0x04}, 0.7)            # painel acompanha a velocidade
sim.pressed[1] = 0x04
frames_before = sim.var("_frames_rendered")
for _ in range(60):
    sim.run(0.01)
    if sim.var("_frames_rendered") != frames_before:
        break
sim.pressed[1] = 0
save_images(sim, PPM)
print("preview.png atualizado (velocidade=%d)" % sim.var("_speed_kmh"))

# ultrapassagem vale bonus de 50 pontos
score0 = sim.var("_score")
passed0 = sim.var("_passed_total")
poke_hold(sim, {
    "_countdown_ticks": 0, "_speed16": 230 << 4, "_gear": 1,
    "_player_x16": 64 << 4,
    ("_opp_z16", 0): 22 << 4, ("_opp_lane", 0): 42,
}, 0.15)
sim.hold({1: 0x04}, 2.0)
check("ultrapassagem conta e da bonus",
      sim.var("_passed_total") > passed0
      and sim.var("_score") >= score0 + 50,
      "ultrapassagens=%d pontos %d -> %d" % (sim.var("_passed_total"),
      score0, sim.var("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: tempo extra, fim da corrida, sem classificar
sim2 = Sim()
start_keyboard(sim2)
to_race(sim2, 44)
check("classificacao lenta larga atras (posicao 3)",
      sim2.var("_grid_pos") == 3 and sim2.var("_race_state") == 1,
      "pos=%d" % sim2.var("_grid_pos"))
sim2.poke("_time_left", 20)
finish_lap(sim2)
check("volta completada da tempo extra e avanca a volta",
      sim2.var("_lap_no") == 2 and sim2.var("_time_left") >= 50,
      "volta=%d tempo=%d" % (sim2.var("_lap_no"), sim2.var("_time_left")))
sim2.poke("_lap_no", 4)
poke_once(sim2, {"_countdown_ticks": 0, "_lap_pos": 23950,
                 "_speed16": 200 << 4, "_gear": 1,
                 "_player_x16": 64 << 4, "_curve16": 0})
sim2.run(2.0)                       # tela de resultado desenhada
sim2.press(5, 0x02)                 # M volta ao titulo
sim2.run(0.5)
check("fim das 4 voltas volta ao titulo",
      sim2.var("_score") == 0 and sim2.var("_speed_kmh") == 0,
      "pontos=%d" % sim2.var("_score"))

sim2b = Sim()
start_keyboard(sim2b)
sim2b.poke("_time_left", 1)
sim2b.run(2.0)
check("tempo esgotado na classificacao nao vira corrida",
      sim2b.var("_race_state") == 0 and sim2b.var("_time_left") == 0,
      "estado=%d tempo=%d" % (sim2b.var("_race_state"),
      sim2b.var("_time_left")))
sim2b.press(5, 0x02)
sim2b.run(0.5)
check("volta ao titulo apos nao classificar",
      sim2b.var("_score") == 0 and sim2b.var("_speed_kmh") == 0)

# ---------- cenario 3: batidas e oleo
sim3 = Sim()
start_keyboard(sim3)
to_race(sim3, 35)
sim3.poke("_speed16", 220 << 4)
sim3.poke("_gear", 1)
sim3.poke("_player_x16", 64 << 4)
sim3.poke("_curve16", 0)
sim3.poke("_opp_z16", 10 << 4, 0)
sim3.poke("_opp_lane", 0, 0)
sim3.run(0.6)
check("batida em rival derruba a velocidade",
      sim3.var("_speed_kmh") < 90,
      "velocidade=%d" % sim3.var("_speed_kmh"))

sim3b = Sim()
start_keyboard(sim3b)
# oleo na borda esquerda, carro sobre ele
poke_hold(sim3b, {"_countdown_ticks": 0, "_speed16": 180 << 4,
                  "_gear": 1, "_player_x16": 29 << 4, "_curve16": 0,
                  ("_obj_z16", 0): 10 << 4, ("_obj_lane", 0): -44,
                  ("_obj_kind", 0): 1}, 0.3)
check("poco de oleo faz derrapar", sim3b.var("_skid") > 0,
      "skid=%d" % sim3b.var("_skid"))

sim3c = Sim()
start_keyboard(sim3c)
# placa fora da pista a esquerda, carro colado nela
poke_once(sim3c, {"_countdown_ticks": 0, "_speed16": 180 << 4,
                  "_gear": 1, "_player_x16": 16 << 4, "_curve16": 0,
                  ("_obj_z16", 0): 10 << 4, ("_obj_lane", 0): -68,
                  ("_obj_kind", 0): 0})
sim3c.run(0.5)
check("batida em placa derruba a velocidade",
      sim3c.var("_speed_kmh") < 90,
      "velocidade=%d" % sim3c.var("_speed_kmh"))

# ---------- cenario 4: fogo do joystick comeca (modo joystick)
sim4 = Sim()
sim4.run(2)
sim4.press(1, 0x20)                 # fogo / tecla 9
sim4.run(0.5)
check("fogo comeca no modo joystick",
      sim4.var("_control_joystick_mode") == 1
      and sim4.var("_race_state") == 0)
sim4.poke("_countdown_ticks", 0)
sim4.run(0.3)
sim4.hold({1: 0x02}, 2.5)           # joystick cima acelera
check("joystick cima acelera", sim4.var("_speed_kmh") >= 80,
      "velocidade=%d" % sim4.var("_speed_kmh"))
sim4.press(1, 0x20)                 # fogo troca a marcha
check("fogo do joystick engata a marcha alta",
      sim4.var("_gear") == 1, "marcha=%d" % sim4.var("_gear"))
x0 = sim4.var("_player_x")
sim4.hold({1: 0x12}, 0.8)           # cima + direita
check("joystick direita dirige", sim4.var("_player_x") >= x0 + 8,
      "player_x %d -> %d" % (x0, sim4.var("_player_x")))
v0 = sim4.var("_speed_kmh")
sim4.hold({1: 0x04}, 1.0)           # joystick baixo (bit Q) freia
check("joystick baixo freia no modo joystick",
      sim4.var("_speed_kmh") <= v0 - 30,
      "velocidade %d -> %d" % (v0, sim4.var("_speed_kmh")))
check("nao travou (halted=False)", not sim4.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Smoke test do binario do Night Driver num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, RG6 256x192, 1 bit/pixel, 32 bytes/linha).
Variaveis do jogo sao lidas da memoria pelos enderecos do .map
do build (-m).

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF (IOA entrada, IOB saida): o latch de
linha (reg 14) so e aceito com IOA saida e a leitura da matriz
(reg 15) so devolve dados com IOB entrada. Se o jogo nao
reescrever o reg7 a cada varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-cima=02 Q/joy-baixo=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): Q acelera ate o teto da 1a
     marcha, M sobe marchas e passa do teto, P/O dirigem, A
     freia, A+M desce a marcha; fora da pista segura o carro;
     batida no poste derruba a velocidade, volta a 1a e tira
     tempo; completar a meta avanca a pista com bonus;
     preview da corrida com os postes.
  2. fogo do joystick comeca (modo joystick): cima acelera,
     fogo sobe a marcha, direita dirige, baixo (bit Q) freia.
  3. tempo esgotado -> tela de fim, fogo volta ao titulo.

Uso: python3 tests/smoke_z80.py [binario] [preview.ppm]
(requer os modulos z80 e Pillow)
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "nightdriver"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/nightdriver-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_track_no", "_speed_kmh", "_gear",
             "_dist_m", "_goal_m", "_time_left", "_time_left_s",
             "_crashes", "_offroad", "_car_lat", "_road_center",
             "_post_lat_next", "_control_joystick_mode",
             "_frames_rendered"):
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

    def run(self, sec):
        steps = int(sec * 368)
        for _ in range(steps):
            self.m.ticks_to_stop = 3579545 // 368
            self.m.run()
            self.m.on_handle_active_int()

    def press(self, line, mask, sec=0.3):
        self.pressed[line] = mask
        self.run(sec)
        self.pressed[line] = 0
        self.run(0.3)

    def hold(self, line, mask, sec):
        self.pressed[line] = mask
        self.run(sec)
        self.pressed[line] = 0

    def hold2(self, pairs, sec):
        for line, mask in pairs:
            self.pressed[line] = mask
        self.run(sec)
        for line, mask in pairs:
            self.pressed[line] = 0

    def var(self, name):
        addr = symbols[name]
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def poke_lat(self, lat):
        self.poke("_car_lat", lat)
        self.poke("_car_lat_fp", lat << 4)

    def white(self, y0=0, y1=192):
        n = 0
        for y in range(y0, y1):
            for i in range(0x8000 + y * 32, 0x8000 + y * 32 + 32):
                n += bin(self.m.memory[i]).count("1")
        return n

    def pixel(self, x, y):
        b = self.m.memory[0x8000 + y * 32 + (x >> 3)]
        return (b >> (7 - (x & 7))) & 1


def save_images(sim, ppm_path, png="preview.png"):
    palette = [(0, 0, 0), (255, 255, 255)]   # RG6 CSS=1
    with open(ppm_path, "wb") as f:
        f.write(b"P6\n256 192\n255\n")
        for y in range(192):
            for x in range(256):
                f.write(bytes(palette[sim.pixel(x, y)]))
    try:
        from PIL import Image
    except ImportError:
        return False
    img = Image.new("RGB", (256, 192))
    img.putdata([palette[sim.pixel(x, y)]
                 for y in range(192) for x in range(256)])
    img = img.resize((768, 576), Image.NEAREST)
    img.save(png)
    return True


checks = []


def check(name, ok, detail=""):
    checks.append(ok)
    print(("OK  " if ok else "FALHA"), name, detail)


# ---------- cenario 1: titulo, teclado, cambio, pista
sim = Sim()
sim.run(6)
check("video RG6 (porta 0x80=0x9E)", sim.video_mode == 0x9E,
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
check("tela de titulo desenhada", sim.white() > 900, str(sim.white()))
for _ in range(60):                 # espera o prompt piscando acender
    if sim.white(155, 162) > 120:
        break
    sim.run(0.05)
sim.run(0.2)
save_images(sim, "/tmp/nightdriver-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(1.2)
check("M comeca no modo teclado, pista 1, 1a marcha, tempo cheio",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_track_no") == 1 and sim.var("_gear") == 1
      and sim.var("_time_left_s") >= 58,
      "pista=%d marcha=%d tempo=%d" % (sim.var("_track_no"),
      sim.var("_gear"), sim.var("_time_left_s")))
check("estrada e painel desenhados", sim.white() > 500,
      str(sim.white()))

# Q acelera ate perto do teto da 1a marcha (52 km/h)
sim.hold(1, 0x04, 3.0)              # Q
v1 = sim.var("_speed_kmh")
check("Q acelera ate o teto da 1a marcha", 36 <= v1 <= 56,
      "vel=%d" % v1)
# M sobe para a 2a e Q passa do teto da 1a
sim.press(5, 0x02, 0.5)             # M sobe marcha
check("M sobe para a 2a marcha", sim.var("_gear") == 2,
      "marcha=%d" % sim.var("_gear"))
sim.hold(1, 0x04, 3.0)
v2 = sim.var("_speed_kmh")
check("2a marcha passa do teto da 1a", v2 > 60, "vel=%d" % v2)
check("distancia e pontos avancam",
      sim.var("_dist_m") > 20 and sim.var("_score") > 0,
      "dist=%d pontos=%d" % (sim.var("_dist_m"), sim.var("_score")))

# direcao: P vai para a direita, O volta
lat0 = sim.var("_car_lat")
sim.hold2([(1, 0x04), (0, 0x04)], 0.8)      # Q + P
lat1 = sim.var("_car_lat")
check("P dirige para a direita", lat1 > lat0 + 15,
      "lat %d -> %d" % (lat0, lat1))
sim.hold2([(1, 0x04), (7, 0x02)], 0.8)      # Q + O
check("O dirige para a esquerda", sim.var("_car_lat") < lat1 - 15,
      "lat -> %d" % sim.var("_car_lat"))

# preview: carro alinhado com a pista, em velocidade
sim.poke_lat(sim.var("_road_center"))
best = (0, None)
for _ in range(30):
    frames_before = sim.var("_frames_rendered")
    sim.pressed[1] = 0x04
    for _ in range(40):             # captura na virada do quadro,
        sim.run(0.02)               # com o painel ja completo
        if sim.var("_frames_rendered") != frames_before:
            break
    sim.pressed[1] = 0
    w = sim.white(28, 160)
    if w > best[0]:
        best = (w, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 3)]
        return (b >> (7 - (x & 7))) & 1


save_images(Snap(), PPM)
print("preview.png atualizado")
frames0 = sim.var("_frames_rendered")
sim.run(3)
fps = (sim.var("_frames_rendered") - frames0) / 3.0
print("quadros/s medidos no smoke: %.1f" % fps)

# A freia
v_before = sim.var("_speed_kmh")
sim.hold(1, 0x01, 1.2)              # A
check("A freia", sim.var("_speed_kmh") < v_before - 15,
      "vel %d -> %d" % (v_before, sim.var("_speed_kmh")))
# A+M desce a marcha
g_before = sim.var("_gear")
sim.hold2([(1, 0x01), (5, 0x02)], 0.6)      # A + M
sim.run(0.3)
check("A+M desce a marcha", sim.var("_gear") == g_before - 1,
      "marcha %d -> %d" % (g_before, sim.var("_gear")))

# fora da pista: poke lateral, velocidade alta, deve segurar
sim.poke("_time_left", 62 * 30)
sim.poke_lat(sim.var("_road_center") + 160)
sim.hold(1, 0x04, 0.5)
check("fora da pista detectado", sim.var("_offroad") == 1,
      "offroad=%d" % sim.var("_offroad"))

# batida no poste: alinha com o poste direito a frente
crashes0 = sim.var("_crashes")
time0 = sim.var("_time_left")
for _ in range(60):
    sim.poke_lat(sim.var("_post_lat_next"))
    sim.hold(1, 0x04, 0.15)
    if sim.var("_crashes") > crashes0:
        break
check("bater no poste conta batida e volta a 1a marcha",
      sim.var("_crashes") > crashes0 and sim.var("_gear") == 1,
      "batidas=%d marcha=%d vel=%d" % (sim.var("_crashes"),
      sim.var("_gear"), sim.var("_speed_kmh")))
check("batida custa tempo (penalidade alem do relogio)",
      sim.var("_time_left") < time0 - 60,
      "tempo %d -> %d passos" % (time0, sim.var("_time_left")))

# completar a meta avanca a pista com bonus
sim.poke("_time_left", 40 * 30)
score0 = sim.var("_score")
sim.poke("_dist_m", sim.var("_goal_m") - 5)
# dist_fp e interno: avanca dirigindo ate cruzar a meta; se o
# poke nao bastar, a meta e cruzada pelo avanco natural abaixo
for _ in range(60):
    sim.hold(1, 0x04, 0.2)
    if sim.var("_track_no") == 2:
        break
    # reposiciona perto da meta a cada volta (dist_fp segue o jogo)
    if sim.var("_dist_m") < sim.var("_goal_m") - 30:
        sim.poke("_goal_m", sim.var("_dist_m") + 20)
check("completar a meta avanca para a pista 2 com bonus",
      sim.var("_track_no") == 2 and sim.var("_score") > score0 + 100,
      "pista=%d pontos %d -> %d tempo=%d" % (sim.var("_track_no"),
      score0, sim.var("_score"), sim.var("_time_left_s")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: fogo do joystick comeca (modo joystick)
sim2 = Sim()
sim2.run(6)
sim2.press(1, 0x20)                 # fogo / tecla 9
sim2.run(1.2)
check("fogo comeca no modo joystick",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_track_no") == 1)
sim2.hold(1, 0x02, 2.5)             # joystick cima acelera
check("joystick cima acelera", sim2.var("_speed_kmh") > 28,
      "vel=%d" % sim2.var("_speed_kmh"))
sim2.press(1, 0x20, 0.5)            # fogo sobe a marcha
check("fogo do joystick sobe a marcha", sim2.var("_gear") == 2,
      "marcha=%d" % sim2.var("_gear"))
lat0 = sim2.var("_car_lat")
sim2.hold(1, 0x12, 0.8)             # cima + direita
check("joystick direita dirige", sim2.var("_car_lat") > lat0 + 15,
      "lat %d -> %d" % (lat0, sim2.var("_car_lat")))
v_before = sim2.var("_speed_kmh")
sim2.hold(1, 0x04, 1.2)             # joystick baixo (bit Q) freia
check("joystick baixo (Q) freia no modo joystick",
      sim2.var("_speed_kmh") < v_before - 20,
      "vel %d -> %d" % (v_before, sim2.var("_speed_kmh")))
check("nao travou (halted=False)", not sim2.m.halted)

# ---------- cenario 3: tempo esgota -> fim -> titulo
sim3 = Sim()
sim3.run(6)
sim3.press(5, 0x02)
sim3.run(1.2)
sim3.poke("_score", 500)
sim3.poke("_time_left", 30)
sim3.run(4)
check("fim de jogo com painel", sim3.white(46, 130) > 300,
      str(sim3.white(46, 130)))
sim3.press(5, 0x02)
sim3.run(1.5)
check("fogo volta ao titulo", sim3.white(8, 70) > 400,
      str(sim3.white(8, 70)))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

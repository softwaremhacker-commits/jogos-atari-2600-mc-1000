#!/usr/bin/env python3
"""Smoke test do binario do CALIFORNIA GAMES num emulador Z80 generico.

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

Cenarios, cada um numa maquina fresca (teclado, salvo o ultimo):
  1. titulo -> M (teclado) -> menu -> skate: vai e volta no U,
     aereo sem fogo, stall/manobras segurando o fogo, previa;
     fim do tempo registra placar da prova e total no menu.
  2. foot bag: O/P movem, toques alinhando sob a bolinha
     pontuam e sobem o combo; fim registra o placar.
  3. surfe: Q sobe a face, M perto da crista faz aereo e
     pontua, O inclina o equilibrio; fim registra o placar.
  4. BMX: P pedala e a distancia anda, Q salta; perto da
     chegada (poke) cruza a linha com bonus e volta ao menu.
  5. fogo do joystick comeca (modo joystick): baixo/cima
     navegam no menu e o fogo entra no skate.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "california"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/california-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_cur_event", "_menu_sel", "_ev_score", "_ev_done",
             "_total_score", "_ev_pts", "_time_left", "_player_x",
             "_player_y", "_ball_x", "_ball_y", "_tricks", "_falls",
             "_air_state", "_distance_v", "_combo_v", "_balance_v",
             "_fb_px16", "_bx_dist16", "_control_joystick_mode",
             "_ticks"):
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

    def press(self, line, mask, sec=0.4):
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

    def ev_score(self, i):
        addr = symbols["_ev_score"] + 2 * i
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def ev_done(self, i):
        return self.m.memory[symbols["_ev_done"] + i]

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


def start_keyboard(event):
    """titulo (M) -> menu -> desce ate a prova -> M comeca."""
    sim = Sim()
    sim.run(4)                          # desenho do titulo
    sim.press(5, 0x02)                  # M: modo teclado
    sim.run(1.5)                        # desenho do menu
    for _ in range(event):
        sim.press(1, 0x01)              # A: desce no menu
        sim.run(1.0)
    sim.press(5, 0x02)                  # M: comeca a prova
    sim.run(5)                          # fundo + aviso da prova
    return sim


def finish_event(sim):
    sim.poke("_time_left", 20)
    sim.run(6)                          # fim + aviso + menu


# ---------- cenario 1: titulo, menu e skate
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
check("titulo desenhado (ceu azul, areia amarela, grama verde)",
      sim.colors()[2] > 9000 and sim.colors()[1] > 4000
      and sim.colors()[0] > 500 and sim.colors()[3] > 200,
      str(sim.colors()))
best_t = [None, -1]
for _ in range(40):                     # captura com o blink inteiro
    sim.run(0.1)
    yel = sum(1 for yy in range(104, 112) for xx in range(128)
              if sim.pixel(xx, yy) == 1)
    if yel > best_t[1]:
        best_t[1] = yel
        best_t[0] = bytes(sim.m.memory[0x8000:0x8000 + 6144])

class SnapT:
    def pixel(self, x, y):
        b = best_t[0][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3

save_images(SnapT(), "/tmp/california-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M: modo teclado -> menu
sim.run(1.5)
check("M comeca no modo teclado e abre o menu de provas",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_cur_event") == 0 and sim.var("_menu_sel") == 0)
sim.press(5, 0x02)                      # M: prova 1 (skate)
sim.run(5)
check("menu entra no skate com relogio rodando",
      sim.var("_cur_event") == 1 and sim.var("_time_left") > 900,
      "prova=%d tempo=%d" % (sim.var("_cur_event"),
                             sim.var("_time_left")))
xs, min_y = set(), 999
best = [None, -1]
def capture(s):
    xs.add(s.var("_player_x"))
    if s.var("_player_y") < 110 and s.varu("_ev_pts") > 0:
        red = sum(1 for yy in range(50, 170) for xx in range(128)
                  if s.pixel(xx, yy) == 3)
        red = red * 10 + sum(1 for yy in range(0, 14)
                             for xx in range(100, 116)
                             if s.pixel(xx, yy) == 1)
        if red > best[1]:
            best[1] = red
            best[0] = bytes(s.m.memory[0x8000:0x8000 + 6144])
sim.hold(5, 0x02, 9, sample=capture)    # M segurado: bombeia/stall
for _ in range(30):
    sim.run(0.1)
    min_y = min(min_y, sim.var("_player_y"))
check("segurar o fogo bombeia, sobe as paredes e faz stall",
      sim.varu("_ev_pts") > 0 and sim.var("_tricks") > 0
      and min(xs) < 30 and max(xs) > 98,
      "pts=%d manobras=%d xs=%d..%d" % (sim.varu("_ev_pts"),
      sim.var("_tricks"), min(xs), max(xs)))
air_seen = False
for i in range(24):                     # solta e tenta manobras
    if i % 6 == 0:
        sim.pressed[5] = 0x02           # bombeia um pouco
        sim.run(0.8)
        sim.pressed[5] = 0
    sim.press(1, 0x04, 0.2)             # Q: manobra no aereo
    sim.run(0.3)
    air_seen = air_seen or sim.var("_air_state") == 1
    if air_seen and sim.var("_tricks") > 1:
        break
check("soltar o fogo na borda lanca o aereo",
      air_seen or min_y < 70,
      "aereo=%s topo_y=%d manobras=%d quedas=%d" % (air_seen, min_y,
      sim.var("_tricks"), sim.var("_falls")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

class Snap:
    def pixel(self, x, y):
        b = best[0][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3

if best[0] is not None:
    save_images(Snap(), PPM)
else:
    save_images(sim, PPM)
print("preview.png atualizado")

pts1 = sim.varu("_ev_pts")
finish_event(sim)
check("fim do skate registra placar da prova e total no menu",
      sim.var("_cur_event") == 0 and sim.ev_done(0) == 1
      and sim.ev_score(0) >= pts1 and sim.varu("_total_score") ==
      sim.ev_score(0),
      "prova1=%d total=%d" % (sim.ev_score(0),
                              sim.varu("_total_score")))
check("total espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.varu("_total_score") // 100),
      "MC_SCOREA=%d total=%d" % (sim.m.memory[0x0123],
                                 sim.varu("_total_score")))

# ---------- cenario 2: foot bag
sim2 = start_keyboard(1)
check("menu desce e entra no foot bag",
      sim2.var("_cur_event") == 2 and sim2.var("_menu_sel") == 1)
x0 = sim2.var("_player_x")
sim2.hold(0, 0x04, 0.6)                 # P direita
check("P move o jogador para a direita",
      sim2.var("_player_x") >= x0 + 8,
      "x %d -> %d" % (x0, sim2.var("_player_x")))
x0 = sim2.var("_player_x")
sim2.hold(7, 0x02, 0.6)                 # O esquerda
check("O move o jogador para a esquerda",
      sim2.var("_player_x") <= x0 - 8,
      "x %d -> %d" % (x0, sim2.var("_player_x")))

def align(s):
    s.poke("_fb_px16", max(30, min(98, s.var("_ball_x"))) << 4)

prev_by = 0
for _ in range(160):
    sim2.run(0.1, sample=align)
    by = sim2.var("_ball_y")
    if by > 124 and by > prev_by:       # caindo na zona do toque
        sim2.press(5, 0x02, 0.2)        # M: toque
        if sim2.var("_tricks") >= 3:
            break
    prev_by = by
check("toques sob a bolinha pontuam e sobem o combo",
      sim2.var("_tricks") >= 2 and sim2.varu("_ev_pts") >= 200,
      "toques=%d pts=%d combo=%d quedas=%d" % (sim2.var("_tricks"),
      sim2.varu("_ev_pts"), sim2.var("_combo_v"),
      sim2.var("_falls")))
finish_event(sim2)
check("fim do foot bag registra o placar e volta ao menu",
      sim2.var("_cur_event") == 0 and sim2.ev_done(1) == 1
      and sim2.ev_score(1) > 0,
      "prova2=%d" % sim2.ev_score(1))

# ---------- cenario 3: surfe
sim3 = start_keyboard(2)
check("menu entra no surfe", sim3.var("_cur_event") == 3)
y0 = sim3.var("_player_y")
sim3.pressed[1] = 0x04                  # Q sobe a face
for _ in range(40):
    sim3.run(0.1)
    if sim3.var("_player_y") <= 74:
        break
sim3.pressed[1] = 0
check("Q sobe a face da onda",
      sim3.var("_player_y") <= y0 - 8,
      "y %d -> %d" % (y0, sim3.var("_player_y")))
sim3.press(5, 0x02, 0.3)                # M perto da crista: aereo
sim3.run(0.5)
check("fogo perto da crista faz aereo e pontua",
      sim3.var("_tricks") >= 1 and sim3.varu("_ev_pts") >= 300,
      "manobras=%d pts=%d" % (sim3.var("_tricks"),
                              sim3.varu("_ev_pts")))
sim3.run(1.5)                           # pousa do aereo
b0 = sim3.var("_balance_v")
sim3.hold(7, 0x02, 0.5)                 # O inclina
check("O inclina o equilibrio para a esquerda",
      sim3.var("_balance_v") <= b0 - 10,
      "equilibrio %d -> %d" % (b0, sim3.var("_balance_v")))
finish_event(sim3)
check("fim do surfe registra o placar e volta ao menu",
      sim3.var("_cur_event") == 0 and sim3.ev_done(2) == 1
      and sim3.ev_score(2) >= 300,
      "prova3=%d" % sim3.ev_score(2))

# ---------- cenario 4: BMX
sim4 = start_keyboard(3)
check("menu entra no BMX", sim4.var("_cur_event") == 4)
sim4.hold(0, 0x04, 3.5)                 # P pedala
check("P pedala e a distancia anda",
      sim4.var("_distance_v") > 25,
      "distancia=%d m" % sim4.var("_distance_v"))
air_seen = False
sim4.pressed[0] = 0x04                  # segue pedalando
sim4.press(1, 0x04, 0.25)               # Q salta (bunny hop)
for _ in range(20):
    sim4.run(0.1)
    air_seen = air_seen or sim4.var("_air_state") == 1 \
        or sim4.var("_player_y") < 160
sim4.pressed[0] = 0
check("Q salta com a bicicleta (bunny hop)", air_seen)
sim4.poke("_bx_dist16", 890 << 4)       # perto da chegada
sim4.hold(0, 0x04, 4)                   # pedala ate cruzar
sim4.run(5)                             # aviso de fim + menu
check("cruza a chegada com bonus e volta ao menu",
      sim4.var("_cur_event") == 0 and sim4.ev_done(3) == 1
      and sim4.ev_score(3) >= 300
      and sim4.var("_distance_v") >= 900,
      "prova4=%d distancia=%d" % (sim4.ev_score(3),
                                  sim4.var("_distance_v")))

# ---------- cenario 5: joystick comeca e navega
sim5 = Sim()
sim5.run(4)
sim5.press(1, 0x20)                     # fogo: modo joystick
sim5.run(1.5)
check("fogo comeca no modo joystick e abre o menu",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_cur_event") == 0)
sim5.press(1, 0x04)                     # joystick baixo
sim5.run(1.0)
check("joystick baixo desce no menu", sim5.var("_menu_sel") == 1,
      "sel=%d" % sim5.var("_menu_sel"))
sim5.press(1, 0x02)                     # joystick cima
sim5.run(1.0)
check("joystick cima sobe no menu", sim5.var("_menu_sel") == 0,
      "sel=%d" % sim5.var("_menu_sel"))
sim5.press(1, 0x20)                     # fogo entra no skate
sim5.run(5)
check("fogo do joystick entra na prova",
      sim5.var("_cur_event") == 1 and sim5.var("_time_left") > 900)
check("nao travou (halted=False)", not sim5.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

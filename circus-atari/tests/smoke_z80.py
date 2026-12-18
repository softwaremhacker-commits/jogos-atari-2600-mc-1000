#!/usr/bin/env python3
"""Smoke test do binario do CIRCUS ATARI num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): gangorra move com O/P, saque
     lanca o palhaco, ele estoura baloes no voo natural.
  2. guia no ar: segurar P acelera o palhaco para a direita.
  3. impulso pelo ponto de queda: cair na ponta lanca mais alto
     e mais vertical do que cair perto do eixo; o lado de quem
     espera troca e a tabua inclina para o outro lado.
  4. cair no lado ocupado quica na tabua, sem lancar.
  5. errar a gangorra e cair no chao perde um palhaco.
  6. fileira limpa: bonus, nivel sobe e fileira nova repoe.
  7. fogo do joystick comeca (modo joystick): gangorra move.
  8. perder o ultimo palhaco mostra o fim de jogo e volta.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "circus"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/circus-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_level", "_game_state",
             "_clown_state", "_board_x", "_tilt", "_wait_side",
             "_fly_x", "_fly_y", "_fly_vx", "_fly_vy",
             "_fly_fx", "_fly_fy", "_pops_count", "_launches_count",
             "_misses_count", "_bounces_count", "_rows_cleared",
             "_balloons_alive", "_row_mask",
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


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(1.0)                        # cena inicial desenhando
    return sim


def wait_flying(sim, timeout=5.0):
    t = 0.0
    while sim.var("_clown_state") != 1 and t < timeout:
        sim.run(0.1)
        t += 0.1
    return sim.var("_clown_state") == 1


# ---------- cenario 1: titulo, M comeca, gangorra, saque e estouros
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
check("tela de titulo desenhada (picadeiro azul + baloes coloridos)",
      sim.colors()[2] > 8000 and sim.colors()[3] > 800
      and sim.colors()[1] > 800 and sim.colors()[0] > 500,
      str(sim.colors()))
check("estado titulo", sim.var("_game_state") == 0)
# espera a fase acesa do aviso piscante para a previa do titulo
for _ in range(20):
    yellow = sum(1 for y in range(133, 141) for x in range(100, 120)
                 if sim.pixel(x, y) == 1)
    if yellow > 25:                     # fim do aviso ja desenhado
        break
    sim.run(0.1)
save_images(sim, "/tmp/circus-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
check("M comeca no modo teclado: 3 vidas, 32 baloes, nivel 1",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1
      and sim.var("_lives") == 3 and sim.varu("_score") == 0
      and sim.var("_balloons_alive") == 32
      and sim.var("_level") == 1,
      "vidas=%d baloes=%d" % (sim.var("_lives"),
      sim.var("_balloons_alive")))
sim.run(1.0)                            # cena inicial desenhando
bx0 = sim.var("_board_x")
sim.hold(0, 0x04, 0.5)                  # P move a gangorra p/ direita
bx1 = sim.var("_board_x")
check("P move a gangorra para a direita", bx1 >= bx0 + 8,
      "board_x %d -> %d" % (bx0, bx1))
sim.hold(7, 0x02, 0.5)                  # O move para a esquerda
check("O move a gangorra para a esquerda",
      sim.var("_board_x") <= bx1 - 8,
      "board_x %d -> %d" % (bx1, sim.var("_board_x")))

best = [None, 999]

def sample_flight(s):
    if s.var("_clown_state") == 1 and s.var("_pops_count") >= 1 \
            and 20 < s.var("_fly_y") < best[1]:
        best[0] = bytes(s.m.memory[0x8000:0x8000 + 6144])
        best[1] = s.var("_fly_y")

sim.run(4.0, sample=sample_flight)
check("saque lanca o palhaco e ele voa",
      sim.var("_launches_count") >= 1,
      "lancamentos=%d estado=%d" % (sim.var("_launches_count"),
      sim.var("_clown_state")))
check("palhaco estoura baloes e pontua no voo",
      sim.var("_pops_count") >= 1 and sim.varu("_score") > 0
      and sim.var("_balloons_alive") < 32,
      "estouros=%d pontos=%d baloes=%d" % (sim.var("_pops_count"),
      sim.varu("_score"), sim.var("_balloons_alive")))
check("placar espelhado no modo de jogo (pontos/10)",
      mem[0x123] == min(255, sim.varu("_score") // 10),
      "MC_SCOREA=%d pontos=%d" % (mem[0x123], sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
if best[0] is not None:
    class Snap:
        def pixel(self, x, y):
            b = best[0][y * 32 + (x >> 2)]
            return (b >> (6 - (x & 3) * 2)) & 3
    save_images(Snap(), PPM)
else:
    save_images(sim, PPM)
print("preview.png atualizado")

# ---------- cenario 2: guia leve no ar
sim2 = start_keyboard()
check("prepara voo para o teste de guia", wait_flying(sim2))
sim2.poke("_fly_fx", 64 * 16)
sim2.poke("_fly_fy", 100 * 16)
sim2.poke("_fly_vx", 0)
sim2.poke("_fly_vy", 0)
sim2.hold(0, 0x04, 0.5)                 # P guia p/ direita
check("segurar P guia o palhaco no ar para a direita",
      sim2.var("_fly_vx") >= 5 and sim2.var("_fly_x") > 64,
      "vx=%d fly_x=%d" % (sim2.var("_fly_vx"), sim2.var("_fly_x")))

# ---------- cenario 3: impulso/angulo pelo ponto de queda
def drop_on_board(offset):
    """Deixa o palhaco cair a 'offset' do eixo, no lado livre."""
    s = start_keyboard()
    wait_flying(s)
    wait_side = s.var("_wait_side")
    target = -wait_side
    launches = s.var("_launches_count")
    s.poke("_fly_fx", (s.var("_board_x") + target * offset) * 16)
    s.poke("_fly_fy", 128 * 16)
    s.poke("_fly_vx", 0)
    s.poke("_fly_vy", 90)
    seen = {"min_vy": 0, "vx": 0}
    def sample(sc):
        if sc.var("_launches_count") > launches \
                and sc.var("_fly_vy") < seen["min_vy"]:
            seen["min_vy"] = sc.var("_fly_vy")
            seen["vx"] = sc.var("_fly_vx")
    s.run(0.8, sample=sample)
    return s, wait_side, launches, seen

sim3, ws3, ln3, tip = drop_on_board(24)     # perto da ponta
check("cair na ponta lanca o outro palhaco",
      sim3.var("_launches_count") > ln3
      and sim3.var("_wait_side") == -ws3,
      "lancamentos=%d espera=%d" % (sim3.var("_launches_count"),
      sim3.var("_wait_side")))
sim3.run(0.6)
check("tabua inclina para o lado de quem caiu",
      (sim3.var("_tilt") > 0) == (sim3.var("_wait_side") > 0)
      and abs(sim3.var("_tilt")) >= 5,
      "tilt=%d espera=%d" % (sim3.var("_tilt"),
      sim3.var("_wait_side")))
sim3b, ws3b, ln3b, pivot = drop_on_board(9)  # perto do eixo
check("cair perto do eixo tambem lanca",
      sim3b.var("_launches_count") > ln3b,
      "lancamentos=%d" % sim3b.var("_launches_count"))
check("ponta lanca mais alto que perto do eixo",
      tip["min_vy"] < pivot["min_vy"] - 15,
      "vy ponta=%d eixo=%d" % (tip["min_vy"], pivot["min_vy"]))
check("ponta lanca mais vertical que perto do eixo",
      abs(tip["vx"]) < abs(pivot["vx"]),
      "vx ponta=%d eixo=%d" % (tip["vx"], pivot["vx"]))

# ---------- cenario 4: cair no lado ocupado quica, sem lancar
sim4 = start_keyboard()
wait_flying(sim4)
ln4 = sim4.var("_launches_count")
sim4.poke("_fly_fx",
          (sim4.var("_board_x") + sim4.var("_wait_side") * 24) * 16)
sim4.poke("_fly_fy", 128 * 16)
sim4.poke("_fly_vx", 0)
sim4.poke("_fly_vy", 90)
sim4.run(0.5)
check("cair no lado ocupado quica na tabua sem lancar",
      sim4.var("_bounces_count") >= 1
      and sim4.var("_launches_count") == ln4,
      "quiques=%d lancamentos=%d" % (sim4.var("_bounces_count"),
      sim4.var("_launches_count")))

# ---------- cenario 5: errar a gangorra perde um palhaco
sim5 = start_keyboard()
wait_flying(sim5)
lives5 = sim5.var("_lives")
far_x = 10 if sim5.var("_board_x") > 64 else 118
sim5.poke("_fly_fx", far_x * 16)
sim5.poke("_fly_fy", 148 * 16)
sim5.poke("_fly_vx", 0)
sim5.poke("_fly_vy", 90)
sim5.run(1.2)
check("cair no chao perde um palhaco",
      sim5.var("_misses_count") >= 1
      and sim5.var("_lives") == lives5 - 1,
      "quedas=%d vidas=%d" % (sim5.var("_misses_count"),
      sim5.var("_lives")))

# ---------- cenario 6: fileira limpa repoe e sobe o nivel
sim6 = start_keyboard()
sim6.m.memory[symbols["_row_mask"] + 3] = 0   # limpa a fileira de baixo
sim6.run(0.5)
check("fileira limpa da bonus, sobe o nivel e repoe os baloes",
      sim6.var("_rows_cleared") >= 1 and sim6.var("_level") >= 2
      and sim6.varu("_score") >= 100
      and sim6.var("_balloons_alive") == 32,
      "fileiras=%d nivel=%d pontos=%d baloes=%d"
      % (sim6.var("_rows_cleared"), sim6.var("_level"),
         sim6.varu("_score"), sim6.var("_balloons_alive")))

# ---------- cenario 7: fogo do joystick comeca (modo joystick)
sim7 = Sim()
sim7.run(2)
sim7.press(1, 0x20)                     # fogo / tecla 9
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var("_game_state") == 1
      and sim7.var("_lives") == 3)
bx7 = sim7.var("_board_x")
sim7.hold(1, 0x10, 0.5)                 # joystick direita
check("joystick direita move a gangorra",
      sim7.var("_board_x") >= bx7 + 8,
      "board_x %d -> %d" % (bx7, sim7.var("_board_x")))
bx7 = sim7.var("_board_x")
sim7.hold(1, 0x08, 0.5)                 # joystick esquerda
check("joystick esquerda move a gangorra",
      sim7.var("_board_x") <= bx7 - 8,
      "board_x %d -> %d" % (bx7, sim7.var("_board_x")))
check("nao travou (halted=False)", not sim7.m.halted)

# ---------- cenario 8: fim de jogo e volta ao titulo
sim8 = start_keyboard()
sim8.poke("_lives", 1)
wait_flying(sim8)
far_x = 10 if sim8.var("_board_x") > 64 else 118
sim8.poke("_fly_fx", far_x * 16)
sim8.poke("_fly_fy", 148 * 16)
sim8.poke("_fly_vx", 0)
sim8.poke("_fly_vy", 90)
sim8.run(5.0)
check("perder o ultimo palhaco mostra o fim de jogo",
      sim8.var("_game_state") == 2 and sim8.var("_lives") == 0,
      "estado=%d vidas=%d" % (sim8.var("_game_state"),
      sim8.var("_lives")))
sim8.run(0.5)
sim8.press(5, 0x02)                     # M volta ao titulo
sim8.run(0.5)
check("fogo/tecla volta do fim de jogo ao titulo",
      sim8.var("_game_state") == 0,
      "estado=%d" % sim8.var("_game_state"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

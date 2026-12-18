#!/usr/bin/env python3
"""Smoke test do binario do Asteroids num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): O/P giram, Q acelera, M atira
     num asteroide grande posicionado via dbg_ast_x/y (pontua e
     divide), wrap-around da nave, hiperespaco com A, disco
     voador (poke no temporizador) e vida extra aos 10.000
     (poke no placar); preview da partida.
  2. fogo do joystick comeca (modo joystick): direita gira,
     cima acelera, fogo atira, baixo (bit Q) hiperespaco.
  3. fim de jogo: poke lives=0 -> tela de fim, fogo volta ao
     titulo.
  4. fim de onda: poke ast_alive=0 -> onda 2 com 5 asteroides.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "asteroids"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/asteroids-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_wave", "_lives", "_kills", "_shots_fired",
             "_ast_alive", "_control_joystick_mode", "_ticks",
             "_ship_x", "_ship_y", "_ship_vx", "_ship_vy",
             "_ship_angle", "_ship_invuln", "_ship_state", "_hyperspace_count",
             "_saucer_active", "_saucer_kind", "_saucer_timer",
             "_dbg_ast_x", "_dbg_ast_y"):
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
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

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


def wait_alive(sim):
    for _ in range(60):
        if sim.var("_ship_state") == 0:
            break
        sim.run(0.1)
    sim.poke("_ship_invuln", 3000)


def shoot_asteroid(sim, kills_before):
    """Posiciona a nave a esquerda do 1o asteroide (dbg_ast_x/y),
    apontando p/ leste, e atira ate acertar (com novas tentativas)."""
    for _ in range(8):
        ax, ay = sim.var("_dbg_ast_x"), sim.var("_dbg_ast_y")
        if ax < 50:
            sim.run(0.5)
            continue
        sim.poke("_ship_invuln", 3000)
        sim.poke("_ship_x", (ax - 42) * 16)
        sim.poke("_ship_y", ay * 16)
        sim.poke("_ship_vx", 0)
        sim.poke("_ship_vy", 0)
        sim.poke("_ship_angle", 0)
        sim.press(5, 0x02, 0.3)         # M atira
        for _ in range(12):
            sim.run(0.1)
            if sim.var("_kills") > kills_before:
                return True
    return sim.var("_kills") > kills_before


# ---------- cenario 1: titulo, teclado, giro/propulsao/tiro/divisao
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
check("tela de titulo desenhada", sim.white() > 1200, str(sim.white()))
for _ in range(30):                 # espera o prompt piscando acender
    if sim.white(148, 156) > 80:
        break
    sim.run(0.1)
save_images(sim, "/tmp/asteroids-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(1.6)
check("M comeca no modo teclado, onda 1 com 4 asteroides",
      sim.var("_control_joystick_mode") == 0 and sim.var("_wave") == 1
      and sim.var("_lives") == 3 and sim.var("_ast_alive") == 4,
      "onda=%d vidas=%d asteroides=%d" % (sim.var("_wave"),
      sim.var("_lives"), sim.var("_ast_alive")))
check("campo desenhado (nave+asteroides+HUD)", sim.white() > 350,
      str(sim.white()))
sim.poke("_lives", 9)
wait_alive(sim)
ang0 = sim.var("_ship_angle")
sim.hold(0, 0x04, 0.7)              # P gira p/ direita
check("P gira a nave p/ direita", sim.var("_ship_angle") != ang0,
      "angulo %d -> %d" % (ang0, sim.var("_ship_angle")))
sim.hold(7, 0x02, 0.7)              # O gira p/ esquerda
check("O gira a nave p/ esquerda",
      abs(sim.var("_ship_angle") - ang0) <= 3,
      "angulo -> %d" % sim.var("_ship_angle"))
x0, y0 = sim.var("_ship_x"), sim.var("_ship_y")
sim.hold(1, 0x04, 1.0)              # Q propulsao (modo teclado)
check("Q acelera com inercia (nave se desloca)",
      abs(sim.var("_ship_x") - x0) + abs(sim.var("_ship_y") - y0) > 160,
      "deslocamento fp=%d" % (abs(sim.var("_ship_x") - x0) +
      abs(sim.var("_ship_y") - y0)))

best = (0, None)
for _ in range(10):
    sim.run(0.1)
    w = sim.white(10, 192)
    if w > best[0]:
        best = (w, bytes(sim.m.memory[0x8000:0x8000 + 6144]))

shots0 = sim.var("_shots_fired")
hit = shoot_asteroid(sim, sim.var("_kills"))
check("M atira e acerta asteroide grande (20 pontos, divide)",
      hit and sim.var("_shots_fired") > shots0
      and sim.var("_score") >= 20 and sim.var("_ast_alive") >= 5,
      "tiros=%d pontos=%d asteroides=%d" % (sim.var("_shots_fired"),
      sim.var("_score"), sim.var("_ast_alive")))
for _ in range(15):
    sim.run(0.1)
    w = sim.white(10, 192)
    if w > best[0]:
        best = (w, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 3)]
        return (b >> (7 - (x & 7))) & 1


save_images(Snap(), PPM)
print("preview.png atualizado")

# wrap-around: nave lancada p/ fora da borda direita volta pela esquerda
sim.poke("_ship_invuln", 3000)
sim.poke("_ship_x", 250 * 16)
sim.poke("_ship_y", 100 * 16)
sim.poke("_ship_vx", 48)
sim.poke("_ship_vy", 0)
sim.run(0.7)
check("nave atravessa a borda (wrap-around)",
      0 <= (sim.var("_ship_x") >> 4) < 80,
      "ship_x px=%d" % (sim.var("_ship_x") >> 4))

# hiperespaco (A = baixo no modo teclado)
sim.poke("_ship_invuln", 3000)
sim.press(1, 0x01, 0.4)
check("A aciona o hiperespaco", sim.var("_hyperspace_count") >= 1,
      "hiper=%d" % sim.var("_hyperspace_count"))
wait_alive(sim)                     # se explodiu, renasce
sim.run(0.5)

# disco voador aparece (poke no temporizador)
sim.poke("_saucer_timer", 1)
sim.run(1)
check("disco voador aparece", sim.var("_saucer_active") == 1,
      "kind=%d" % sim.var("_saucer_kind"))

# vida extra ao cruzar 10.000 pontos
sim.poke("_lives", 3)
lives0 = sim.var("_lives")
sim.poke("_score", 9990)
hit = shoot_asteroid(sim, sim.var("_kills"))
check("vida extra aos 10.000 pontos",
      hit and sim.var("_lives") == lives0 + 1,
      "vidas %d -> %d pontos=%d" % (lives0, sim.var("_lives"),
      sim.var("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: fogo do joystick comeca (modo joystick)
sim2 = Sim()
sim2.run(6)
sim2.press(1, 0x20)                 # fogo / tecla 9
sim2.run(1.6)
check("fogo comeca no modo joystick",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_ast_alive") == 4)
sim2.poke("_lives", 9)
wait_alive(sim2)
ang0 = sim2.var("_ship_angle")
sim2.hold(1, 0x10, 0.7)             # joystick direita gira
check("joystick direita gira a nave", sim2.var("_ship_angle") != ang0,
      "angulo %d -> %d" % (ang0, sim2.var("_ship_angle")))
x0, y0 = sim2.var("_ship_x"), sim2.var("_ship_y")
sim2.hold(1, 0x02, 1.0)             # joystick cima = propulsao
check("joystick cima acelera",
      abs(sim2.var("_ship_x") - x0) + abs(sim2.var("_ship_y") - y0) > 160,
      "deslocamento fp=%d" % (abs(sim2.var("_ship_x") - x0) +
      abs(sim2.var("_ship_y") - y0)))
sim2.press(1, 0x20, 0.4)            # fogo atira
check("fogo do joystick atira", sim2.var("_shots_fired") >= 1,
      "tiros=%d" % sim2.var("_shots_fired"))
wait_alive(sim2)
sim2.press(1, 0x04, 0.4)            # joystick baixo (Q) = hiperespaco
check("joystick baixo (Q) aciona hiperespaco no modo joystick",
      sim2.var("_hyperspace_count") >= 1,
      "hiper=%d" % sim2.var("_hyperspace_count"))
check("nao travou (halted=False)", not sim2.m.halted)

# ---------- cenario 3: vidas acabam -> fim -> titulo
sim3 = Sim()
sim3.run(6)
sim3.press(5, 0x02)
sim3.run(1.6)
sim3.poke("_score", 500)
sim3.poke("_lives", 0)
sim3.run(4)
check("fim de jogo com painel", sim3.white(52, 128) > 400,
      str(sim3.white(52, 128)))
sim3.press(5, 0x02)
sim3.run(1.5)
check("fogo volta ao titulo", sim3.white(10, 80) > 800,
      str(sim3.white(10, 80)))

# ---------- cenario 4: limpar a onda -> onda 2 com mais asteroides
sim4 = Sim()
sim4.run(6)
sim4.press(5, 0x02)
sim4.run(1.6)
sim4.poke("_ast_alive", 0)
sim4.run(6)
check("onda limpa avanca p/ onda 2 com 5 asteroides",
      sim4.var("_wave") == 2 and sim4.var("_ast_alive") == 5,
      "onda=%d asteroides=%d" % (sim4.var("_wave"),
      sim4.var("_ast_alive")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

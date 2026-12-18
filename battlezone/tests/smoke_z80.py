#!/usr/bin/env python3
"""Smoke test do binario do Battlezone num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, RG6 256x192, 1 bit/pixel, 32 bytes/linha).
Variaveis do jogo sao lidas da memoria pelos enderecos do .map
do build (-m). O placar interno e em dezenas de pontos.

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
  1. titulo -> M comeca (teclado): P/O giram, Q avanca, A recua,
     M atira num tanque posicionado a frente (1000 pontos),
     supertanque no 5o spawn, missel guiado e disco voador
     aparecem (poke nos temporizadores), vida extra aos 15.000;
     preview da partida com o inimigo na mira.
  2. fogo do joystick comeca (modo joystick): direita gira,
     cima avanca, fogo atira, baixo (bit Q) recua.
  3. fim de jogo: poke lives=0 -> tela de fim, fogo volta ao
     titulo.
"""
import math
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "battlezone"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/battlezone-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_kills", "_shots_fired", "_spawn_no",
             "_control_joystick_mode", "_ticks", "_player_x",
             "_player_y", "_player_heading", "_player_state",
             "_enemy_active", "_enemy_type", "_enemy_x", "_enemy_y",
             "_enemy_heading",
             "_missile_active", "_missile_timer", "_saucer_active",
             "_saucer_timer", "_frames_rendered"):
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


def place_enemy_ahead(sim, dist=300, heading=None):
    """Posiciona o inimigo a frente do jogador (dist em unidades)."""
    if heading is not None:
        sim.poke("_player_heading", heading)
    h = sim.var("_player_heading")
    hx = round(64 * math.cos(2 * math.pi * h / 64))
    hy = round(64 * math.sin(2 * math.pi * h / 64))
    sim.poke("_enemy_x", (sim.var("_player_x") + hx * dist // 16) & 16383)
    sim.poke("_enemy_y", (sim.var("_player_y") + hy * dist // 16) & 16383)
    sim.poke("_enemy_heading", (h + 32) & 63)
    sim.poke("_enemy_active", 1)


def hold_until_moved(sim, line, mask, threshold):
    """Segura a direcao ate deslocar; tolera morrer e renascer
    no meio (tiro inimigo) repetindo a tentativa."""
    x0, y0 = sim.var("_player_x"), sim.var("_player_y")
    moved = 0
    for _ in range(4):
        if sim.var("_player_state") != 0:
            sim.run(3)
            x0, y0 = sim.var("_player_x"), sim.var("_player_y")
        sim.hold(line, mask, 1.0)
        moved = (abs(sim.var("_player_x") - x0) +
                 abs(sim.var("_player_y") - y0))
        if moved > threshold:
            break
    return moved


def shoot_enemy(sim, kills_before):
    """Atira no inimigo a frente, tentando rumos/distancias
    diferentes se um obstaculo servir de cobertura."""
    for heading, dist in ((48, 300), (0, 260), (16, 260), (32, 260),
                          (48, 200), (8, 200), (40, 200)):
        place_enemy_ahead(sim, dist, heading)
        sim.run(0.4)
        sim.press(5, 0x02, 0.25)        # M atira
        for _ in range(10):
            sim.run(0.1)
            if sim.var("_kills") > kills_before:
                return True
        if sim.var("_player_state") != 0:
            sim.run(3)                  # renasce
    return sim.var("_kills") > kills_before


# ---------- cenario 1: titulo, teclado, giro/avanco/tiro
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
for _ in range(30):                 # espera o prompt piscando acender
    if sim.white(176, 184) > 60:
        break
    sim.run(0.1)
save_images(sim, "/tmp/battlezone-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(1.6)
check("M comeca no modo teclado, 3 vidas e inimigo ativo",
      sim.var("_control_joystick_mode") == 0 and sim.var("_lives") == 3
      and sim.var("_enemy_active") == 1,
      "vidas=%d inimigo=%d" % (sim.var("_lives"),
      sim.var("_enemy_active")))
check("planicie desenhada (horizonte/obstaculos/HUD/radar)",
      sim.white() > 700, str(sim.white()))
sim.poke("_lives", 9)
h0 = sim.var("_player_heading")
sim.hold(0, 0x04, 0.7)              # P gira p/ direita
check("P gira o tanque p/ direita", sim.var("_player_heading") != h0,
      "rumo %d -> %d" % (h0, sim.var("_player_heading")))
sim.hold(7, 0x02, 0.7)              # O gira p/ esquerda
check("O gira o tanque p/ esquerda",
      abs(sim.var("_player_heading") - h0) <= 6,
      "rumo -> %d" % sim.var("_player_heading"))
moved = hold_until_moved(sim, 1, 0x04, 200)   # Q avanca (teclado)
check("Q avanca pela planicie", moved > 200, "deslocamento fp=%d" % moved)
moved = hold_until_moved(sim, 1, 0x01, 100)   # A recua
check("A recua", moved > 100, "deslocamento fp=%d" % moved)

# preview: inimigo a frente, na mira, com a planicie ao redor
place_enemy_ahead(sim, 240, 48)
sim.poke("_saucer_timer", 1)
best = (0, None)
for _ in range(40):
    sim.run(0.05)
    w = sim.white(30, 192)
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

shots0 = sim.var("_shots_fired")
hit = shoot_enemy(sim, sim.var("_kills"))
check("M atira e destroi o tanque (1000 pontos)",
      hit and sim.var("_shots_fired") > shots0
      and sim.var("_score") >= 100,
      "tiros=%d pontos=%d" % (sim.var("_shots_fired"),
      sim.var("_score") * 10))

# supertanque no 5o spawn
sim.poke("_spawn_no", 4)
sim.poke("_enemy_active", 0)
sim.run(2.5)
check("supertanque aparece no 5o spawn",
      sim.var("_enemy_active") == 1 and sim.var("_enemy_type") == 2,
      "tipo=%d" % sim.var("_enemy_type"))

# missel guiado e disco voador (poke nos temporizadores)
sim.poke("_kills", 3)
sim.poke("_missile_timer", 1)
sim.run(1)
check("missel guiado aparece", sim.var("_missile_active") == 1)
sim.poke("_saucer_timer", 1)
sim.run(1)
check("disco voador aparece", sim.var("_saucer_active") == 1)

# vida extra ao cruzar 15.000 pontos
sim.poke("_lives", 3)
lives0 = sim.var("_lives")
sim.poke("_score", 1490)
hit = shoot_enemy(sim, sim.var("_kills"))
check("vida extra aos 15.000 pontos",
      hit and sim.var("_lives") == lives0 + 1,
      "vidas %d -> %d pontos=%d" % (lives0, sim.var("_lives"),
      sim.var("_score") * 10))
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
      and sim2.var("_enemy_active") == 1)
sim2.poke("_lives", 9)
h0 = sim2.var("_player_heading")
sim2.hold(1, 0x10, 0.7)             # joystick direita gira
check("joystick direita gira o tanque",
      sim2.var("_player_heading") != h0,
      "rumo %d -> %d" % (h0, sim2.var("_player_heading")))
moved = hold_until_moved(sim2, 1, 0x02, 200)  # joystick cima
check("joystick cima avanca", moved > 200, "deslocamento fp=%d" % moved)
sim2.press(1, 0x20, 0.4)            # fogo atira
check("fogo do joystick atira", sim2.var("_shots_fired") >= 1,
      "tiros=%d" % sim2.var("_shots_fired"))
moved = hold_until_moved(sim2, 1, 0x04, 100)  # joystick baixo (Q)
check("joystick baixo (Q) recua no modo joystick", moved > 100,
      "deslocamento fp=%d" % moved)
check("nao travou (halted=False)", not sim2.m.halted)

# ---------- cenario 3: vidas acabam -> fim -> titulo
sim3 = Sim()
sim3.run(6)
sim3.press(5, 0x02)
sim3.run(1.6)
sim3.poke("_score", 500)
sim3.poke("_lives", 0)
sim3.run(4)
check("fim de jogo com painel", sim3.white(52, 128) > 300,
      str(sim3.white(52, 128)))
sim3.press(5, 0x02)
sim3.run(1.5)
check("fogo volta ao titulo", sim3.white(10, 60) > 500,
      str(sim3.white(10, 60)))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

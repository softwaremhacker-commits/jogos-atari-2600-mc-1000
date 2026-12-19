#!/usr/bin/env python3
"""Smoke test do binario do Robot Tank num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192, 2 bits/pixel, 32 bytes/linha).
Variaveis sao lidas pelos enderecos do .map do build (-m);
a struct dos robos (_enemies, 11 ints por robo: active, x, y,
heading, fire_timer, turn_acc, bx, by, bw, bh, drawn) e os
arrays de tiro inimigo tambem sao acessados pelo .map.

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF: o latch de linha (reg 14) so e aceito
com IOA saida e a leitura da matriz (reg 15) so devolve dados
com IOB entrada. Se o jogo nao reescrever o reg7 a cada
varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-cima=02 Q/joy-baixo=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): esquadrao de 12, girar,
     avancar, recuar, atirar e destruir robo a frente, dano
     progressivo por tiro inimigo, reparo ao fechar o
     esquadrao, clima mudando e noite reduzindo a visibilidade,
     virada do dia; preview da partida.
  2. fogo do joystick comeca (modo joystick): direita gira,
     cima avanca, fogo atira, baixo (bit Q) recua.
  3. dano total + novo impacto -> fim de jogo -> titulo.
"""
import math
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "robot-tank"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/robot-tank-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_squad", "_squad_left", "_kills",
             "_shots_fired", "_control_joystick_mode", "_ticks",
             "_player_x", "_player_y", "_player_heading",
             "_enemy_active", "_damage_flags", "_weather",
             "_visibility", "_day_count", "_time_of_day",
             "_frames_rendered", "_player_dead", "_enemies",
             "_to_spawn", "_invuln", "_weather_timer",
             "_eshell_active", "_eshell_x", "_eshell_y",
             "_eshell_vx", "_eshell_vy", "_eshell_life"):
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

    def poke_at(self, addr, value):
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def pixel(self, x, y):
        b = self.m.memory[0x8000 + y * 32 + (x >> 2)]
        return (b >> (6 - 2 * (x & 3))) & 3

    def count(self, color, y0=0, y1=192):
        return sum(1 for y in range(y0, y1) for x in range(128)
                   if self.pixel(x, y) == color)


# CG6 CSS=0: verde, amarelo, azul, vermelho
PALETTE = [(0, 176, 0), (255, 235, 0), (0, 0, 200), (230, 0, 0)]


def save_images(sim, ppm_path, png="preview.png"):
    with open(ppm_path, "wb") as f:
        f.write(b"P6\n128 192\n255\n")
        for y in range(192):
            for x in range(128):
                f.write(bytes(PALETTE[sim.pixel(x, y)]))
    try:
        from PIL import Image
    except ImportError:
        return False
    img = Image.new("RGB", (128, 192))
    img.putdata([PALETTE[sim.pixel(x, y)]
                 for y in range(192) for x in range(128)])
    img = img.resize((512, 768), Image.NEAREST)
    img.save(png)
    return True


checks = []


def check(name, ok, detail=""):
    checks.append(ok)
    print(("OK  " if ok else "FALHA"), name, detail)


ENEMY_SIZE = 22     # 11 ints


def place_enemy(sim, idx, dist=280, heading=48, active=1):
    """Posiciona o robo idx a frente do jogador (dist em unidades)."""
    sim.poke("_player_heading", heading)
    hx = round(64 * math.cos(2 * math.pi * heading / 64))
    hy = round(64 * math.sin(2 * math.pi * heading / 64))
    base = symbols["_enemies"] + idx * ENEMY_SIZE
    sim.poke_at(base + 0, active)
    sim.poke_at(base + 2,
                (sim.var("_player_x") + hx * dist // 16) & 16383)
    sim.poke_at(base + 4,
                (sim.var("_player_y") + hy * dist // 16) & 16383)
    sim.poke_at(base + 6, (heading + 32) & 63)
    sim.poke_at(base + 8, 10000)    # nao atira durante o teste


def enemy_shell_hit(sim):
    """Tiro inimigo parado sobre o jogador: impacto certo."""
    sim.poke("_invuln", 0)
    sim.poke_at(symbols["_eshell_active"], 1)
    sim.poke_at(symbols["_eshell_x"], sim.var("_player_x"))
    sim.poke_at(symbols["_eshell_y"], sim.var("_player_y"))
    sim.poke_at(symbols["_eshell_vx"], 0)
    sim.poke_at(symbols["_eshell_vy"], 0)
    sim.poke_at(symbols["_eshell_life"], 50)
    sim.run(1.5)


def hold_until_moved(sim, line, mask, threshold):
    x0, y0 = sim.var("_player_x"), sim.var("_player_y")
    moved = 0
    for _ in range(4):
        sim.poke("_invuln", 10000)
        sim.hold(line, mask, 1.0)
        moved = (abs(sim.var("_player_x") - x0) +
                 abs(sim.var("_player_y") - y0))
        if moved > threshold:
            break
    return moved


def shoot_enemy(sim, kills_before):
    for heading, dist in ((48, 320), (0, 300), (16, 300),
                          (32, 300), (48, 260), (8, 260)):
        place_enemy(sim, 0, dist, heading)
        sim.run(0.4)
        sim.press(5, 0x02, 0.25)        # M atira
        for _ in range(10):
            sim.run(0.1)
            if sim.var("_kills") > kills_before:
                return True
    return sim.var("_kills") > kills_before


# ---------- cenario 1: titulo, teclado, mecanicas
sim = Sim()
sim.run(6)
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
check("tela de titulo desenhada (robo vermelho + texto)",
      sim.count(3) > 400 and sim.count(1) > 200,
      "vermelho=%d amarelo=%d" % (sim.count(3), sim.count(1)))
for _ in range(40):
    if sim.count(1, 176, 184) > 90:
        sim.run(0.3)
        break
    sim.run(0.1)
save_images(sim, "/tmp/robot-tank-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(1.6)
check("M comeca no modo teclado, esquadrao de 12",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_squad") == 1
      and sim.var("_squad_left") == 12
      and sim.var("_enemy_active") >= 1,
      "esq=%d restam=%d ativos=%d" % (sim.var("_squad"),
      sim.var("_squad_left"), sim.var("_enemy_active")))
check("janela + painel desenhados (ceu azul, chao/painel)",
      sim.count(2, 0, 60) > 2000 and sim.count(0, 60, 128) > 2000
      and sim.count(2, 128, 192) > 2000,
      "ceu=%d chao=%d painel=%d" % (sim.count(2, 0, 60),
      sim.count(0, 60, 128), sim.count(2, 128, 192)))
sim.poke("_invuln", 10000)
h0 = sim.var("_player_heading")
sim.hold(0, 0x04, 0.7)              # P gira p/ direita
check("P gira o tanque p/ direita", sim.var("_player_heading") != h0,
      "rumo %d -> %d" % (h0, sim.var("_player_heading")))
sim.hold(7, 0x02, 0.7)              # O gira p/ esquerda
check("O gira o tanque p/ esquerda",
      abs(sim.var("_player_heading") - h0) <= 6,
      "rumo -> %d" % sim.var("_player_heading"))
moved = hold_until_moved(sim, 1, 0x04, 200)   # Q avanca (teclado)
check("Q avanca pela planicie", moved > 200,
      "deslocamento fp=%d" % moved)
moved = hold_until_moved(sim, 1, 0x01, 100)   # A recua
check("A recua", moved > 100, "deslocamento fp=%d" % moved)

# preview: robo a frente, na mira, painel completo
place_enemy(sim, 1, 500, 44)
place_enemy(sim, 0, 230, 48)
sim.poke("_invuln", 10000)
best = (0, None)
for _ in range(40):
    sim.run(0.05)
    r = sim.count(3, 0, 128)
    if r > best[0]:
        best = (r, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - 2 * (x & 3))) & 3


save_images(Snap(), PPM)
print("preview.png atualizado (vermelho na janela=%d)" % best[0])
frames0 = sim.var("_frames_rendered")
sim.run(3)
print("quadros/s medidos no smoke: %.1f" %
      ((sim.var("_frames_rendered") - frames0) / 3.0))

shots0 = sim.var("_shots_fired")
hit = shoot_enemy(sim, sim.var("_kills"))
check("M atira e destroi o robo (100+ pontos)",
      hit and sim.var("_shots_fired") > shots0
      and sim.var("_score") >= 100,
      "tiros=%d pontos=%d restam=%d" % (sim.var("_shots_fired"),
      sim.var("_score"), sim.var("_squad_left")))

# dano progressivo: impacto danifica um sistema
sim.poke("_damage_flags", 0)
enemy_shell_hit(sim)
check("impacto danifica um sistema (radar/canhao/esteiras/video)",
      sim.var("_damage_flags") in (1, 2, 4, 8),
      "flags=%d" % sim.var("_damage_flags"))

# fechar o esquadrao: reparo completo + proximo esquadrao
sim.poke("_damage_flags", 5)        # radar + esteiras
sim.poke("_to_spawn", 0)
place_enemy(sim, 1, 900, 48, active=0)
squad0 = sim.var("_squad")
hit = shoot_enemy(sim, sim.var("_kills"))
sim.run(0.5)
check("fechar o esquadrao repara tudo e traz o proximo",
      hit and sim.var("_squad") == squad0 + 1
      and sim.var("_damage_flags") == 0
      and sim.var("_squad_left") == 12,
      "esq %d->%d dano=%d restam=%d" % (squad0, sim.var("_squad"),
      sim.var("_damage_flags"), sim.var("_squad_left")))

# clima: forca a troca e confere visibilidade reduzida
for _ in range(8):
    sim.poke("_weather", 0)
    sim.poke("_weather_timer", 1)
    sim.run(0.5)
    if sim.var("_weather") != 0:
        break
check("clima muda e reduz a visibilidade",
      sim.var("_weather") != 0 and sim.var("_visibility") < 1150,
      "clima=%d vis=%d" % (sim.var("_weather"),
      sim.var("_visibility")))

# noite: visibilidade cai; virada do dia conta o dia sobrevivido
for _ in range(8):
    sim.poke("_weather", 0)
    sim.poke("_weather_timer", 10000)
    sim.poke("_time_of_day", 3200)  # noite
    sim.run(0.5)
    if sim.var("_visibility") <= 550:
        break
check("noite reduz a visibilidade", sim.var("_visibility") <= 550,
      "vis=%d" % sim.var("_visibility"))
day0 = sim.var("_day_count")
sim.poke("_time_of_day", 3560)
sim.run(6.0)
check("relogio vira o dia sobrevivido",
      sim.var("_day_count") == day0 + 1,
      "dia %d -> %d" % (day0, sim.var("_day_count")))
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
      and sim2.var("_squad_left") == 12)
sim2.poke("_invuln", 10000)
h0 = sim2.var("_player_heading")
for _ in range(4):
    sim2.hold(1, 0x10, 0.7)         # joystick direita gira
    if sim2.var("_player_heading") != h0:
        break
check("joystick direita gira o tanque",
      sim2.var("_player_heading") != h0,
      "rumo %d -> %d" % (h0, sim2.var("_player_heading")))
moved = hold_until_moved(sim2, 1, 0x02, 200)  # joystick cima
check("joystick cima avanca", moved > 200,
      "deslocamento fp=%d" % moved)
for _ in range(4):
    sim2.press(1, 0x20, 0.4)        # fogo atira
    if sim2.var("_shots_fired") >= 1:
        break
check("fogo do joystick atira", sim2.var("_shots_fired") >= 1,
      "tiros=%d" % sim2.var("_shots_fired"))
moved = hold_until_moved(sim2, 1, 0x04, 100)  # joystick baixo (Q)
check("joystick baixo (Q) recua no modo joystick", moved > 100,
      "deslocamento fp=%d" % moved)
check("nao travou (halted=False)", not sim2.m.halted)

# ---------- cenario 3: dano total -> destruido -> fim -> titulo
sim3 = Sim()
sim3.run(6)
sim3.press(5, 0x02)
sim3.run(1.6)
sim3.poke("_score", 500)
sim3.poke("_damage_flags", 15)      # todos os sistemas danificados
enemy_shell_hit(sim3)
check("impacto com tudo danificado destroi o tanque",
      sim3.var("_player_dead") == 1)
sim3.run(4)
check("fim de jogo com painel", sim3.count(2, 44, 128) > 3000,
      str(sim3.count(2, 44, 128)))
sim3.press(5, 0x02)
sim3.run(1.5)
check("fogo volta ao titulo", sim3.count(3, 0, 70) > 200,
      str(sim3.count(3, 0, 70)))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

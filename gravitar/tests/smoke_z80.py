#!/usr/bin/env python3
"""Smoke test do binario do Gravitar num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado) no mapa: girar, propulsao
     gastando combustivel, tiro, gravidade do sol, entrar no
     planeta 1 (poke na posicao), gravidade da superficie,
     propulsao contra ela, feixe trator repondo combustivel
     (preview da superficie), atirar num bunker e num reator
     (vida extra aos 10.000 via poke no placar), bunkers
     atirando de volta, fugir pelo topo e reentrar com os alvos
     destruidos preservados, limpar o planeta (poke em
     targets_left) e avancar de sistema (poke em
     planets_cleared).
  2. fogo do joystick comeca (modo joystick): girar, propulsao,
     tiro, entrar no planeta e feixe trator com o baixo.
  3. cair no sol com 1 vida -> fim de jogo -> titulo.
  4. bater no terreno -> perde vida e renasce na superficie.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "gravitar"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/gravitar-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_system_no", "_game_state",
             "_planet_idx", "_planets_cleared", "_fuel",
             "_tractor_count", "_beam_on", "_targets_left",
             "_bunkers_left", "_reactors_left", "_kills",
             "_shots_fired", "_enemy_shots", "_ship_state",
             "_ship_x", "_ship_y", "_ship_vx", "_ship_vy",
             "_ship_angle", "_ship_invuln",
             "_control_joystick_mode",
             "_dbg_planet_x", "_dbg_planet_y",
             "_dbg_bunker_x", "_dbg_bunker_y",
             "_dbg_reactor_x", "_dbg_reactor_y",
             "_dbg_tank_x", "_dbg_tank_y"):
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


def enter_planet(sim):
    """Posiciona a nave sobre o 1o planeta nao limpo (dbg) e entra."""
    for _ in range(10):
        px, py = sim.var("_dbg_planet_x"), sim.var("_dbg_planet_y")
        if px < 0:
            break
        sim.poke("_ship_invuln", 3000)
        sim.poke("_ship_x", px * 16)
        sim.poke("_ship_y", py * 16)
        sim.poke("_ship_vx", 0)
        sim.poke("_ship_vy", 0)
        sim.run(0.6)
        if sim.var("_game_state") == 1:
            sim.run(0.8)    # redesenho da cena + update_dbg
            return True
    return sim.var("_game_state") == 1


def ensure_surface(sim):
    if sim.var("_game_state") != 1:
        enter_planet(sim)


def shoot_target(sim, dbg_x, dbg_y, kills_before):
    """Posiciona a nave a esquerda do alvo (dbg), apontando p/
    leste, e atira ate acertar (com novas tentativas)."""
    for attempt in range(14):
        tx, ty = sim.var(dbg_x), sim.var(dbg_y)
        if tx < 0:
            break
        sim.poke("_ship_invuln", 3000)
        sim.poke("_ship_x", max(tx - 32 + (attempt % 3) * 4, 4) * 16)
        sim.poke("_ship_y", (ty - 8 + (attempt % 3) * 2 - 2) * 16)
        sim.poke("_ship_vx", 0)
        sim.poke("_ship_vy", 0)
        sim.poke("_ship_angle", 0)
        sim.press(5, 0x02, 0.25)       # M atira
        for _ in range(8):
            sim.run(0.1)
            if sim.var("_kills") > kills_before:
                return True
    return sim.var("_kills") > kills_before


# ---------- cenario 1: titulo, mapa, planeta, superficie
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
check("tela de titulo desenhada", sim.white() > 1000, str(sim.white()))
for _ in range(30):                 # espera o prompt piscando acender
    if sim.white(144, 152) > 60:
        break
    sim.run(0.1)
save_images(sim, "/tmp/gravitar-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(1.6)
check("M comeca no mapa, sistema 1, 3 vidas, combustivel cheio",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 0 and sim.var("_system_no") == 1
      and sim.var("_lives") == 3 and sim.var("_fuel") > 7000,
      "sistema=%d vidas=%d comb=%d" % (sim.var("_system_no"),
      sim.var("_lives"), sim.var("_fuel")))
check("mapa desenhado (sol+planetas+HUD)", sim.white() > 350,
      str(sim.white()))
sim.poke("_ship_invuln", 3000)
ang0 = sim.var("_ship_angle")
sim.hold(0, 0x04, 0.7)              # P gira p/ direita
check("P gira a nave p/ direita", sim.var("_ship_angle") != ang0,
      "angulo %d -> %d" % (ang0, sim.var("_ship_angle")))
sim.hold(7, 0x02, 0.7)              # O gira p/ esquerda
check("O gira a nave p/ esquerda",
      abs(sim.var("_ship_angle") - ang0) <= 3,
      "angulo -> %d" % sim.var("_ship_angle"))
sim.poke("_ship_x", 26 * 16)
sim.poke("_ship_y", 100 * 16)
sim.poke("_ship_vx", 0)
sim.poke("_ship_vy", 0)
sim.poke("_ship_angle", 0)
fuel0 = sim.var("_fuel")
x0 = sim.var("_ship_x")
sim.hold(1, 0x04, 0.9)              # Q propulsao (modo teclado)
check("Q acelera com inercia e gasta combustivel",
      sim.var("_ship_x") - x0 > 160 and sim.var("_fuel") < fuel0,
      "dx fp=%d comb %d -> %d" % (sim.var("_ship_x") - x0, fuel0,
      sim.var("_fuel")))
shots0 = sim.var("_shots_fired")
sim.press(5, 0x02, 0.3)             # M atira no mapa
check("M atira", sim.var("_shots_fired") > shots0,
      "tiros=%d" % sim.var("_shots_fired"))
# gravidade do sol: nave parada a direita do sol e puxada p/ ele
sim.poke("_ship_invuln", 3000)
sim.poke("_ship_x", 185 * 16)
sim.poke("_ship_y", 100 * 16)
sim.poke("_ship_vx", 0)
sim.poke("_ship_vy", 0)
sim.run(0.9)
check("gravidade do sol puxa a nave p/ o centro",
      sim.var("_ship_vx") < 0 and sim.var("_game_state") == 0,
      "vx=%d" % sim.var("_ship_vx"))

check("entrar no planeta leva a superficie", enter_planet(sim),
      "planeta=%d alvos=%d bunkers=%d reatores=%d" %
      (sim.var("_planet_idx") + 1, sim.var("_targets_left"),
      sim.var("_bunkers_left"), sim.var("_reactors_left")))
check("superficie com bunkers, reator e tanque",
      sim.var("_bunkers_left") >= 2 and sim.var("_reactors_left") >= 1
      and sim.var("_dbg_tank_x") > 0 and sim.white() > 300,
      "brancos=%d" % sim.white())
# gravidade da superficie
sim.poke("_ship_invuln", 3000)
sim.poke("_ship_x", 128 * 16)
sim.poke("_ship_y", 55 * 16)
sim.poke("_ship_vx", 0)
sim.poke("_ship_vy", 0)
sim.run(0.6)
check("gravidade da superficie derruba a nave",
      sim.var("_ship_vy") > 0, "vy=%d" % sim.var("_ship_vy"))
sim.poke("_ship_y", 85 * 16)
sim.poke("_ship_vy", 0)
sim.poke("_ship_angle", 24)
fuel0 = sim.var("_fuel")
sim.hold(1, 0x04, 0.8)              # Q propulsao p/ cima
check("propulsao vence a gravidade e gasta combustivel",
      sim.var("_ship_vy") < 0 and sim.var("_fuel") < fuel0,
      "vy=%d comb %d -> %d" % (sim.var("_ship_vy"), fuel0,
      sim.var("_fuel")))
# feixe trator sobre o tanque (+ preview da superficie)
ensure_surface(sim)
sim.poke("_fuel", 4000)
tx, ty = sim.var("_dbg_tank_x"), sim.var("_dbg_tank_y")
sim.poke("_ship_invuln", 3000)
sim.poke("_ship_x", tx * 16)
sim.poke("_ship_y", (ty - 48) * 16)
sim.poke("_ship_vx", 0)
sim.poke("_ship_vy", 0)
sim.poke("_ship_angle", 24)
best = (0, None)
for _ in range(7):                  # A (feixe) + Q (segura a nave)
    sim.hold(1, 0x05, 0.1)
    w = sim.white(10, 150)
    if w > best[0]:
        best = (w, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 3)]
        return (b >> (7 - (x & 7))) & 1


save_images(Snap(), PPM)
print("preview.png atualizado")
check("feixe trator repoe combustivel do tanque",
      sim.var("_fuel") > 4000 and sim.var("_tractor_count") > 0,
      "comb=%d feixe=%d" % (sim.var("_fuel"),
      sim.var("_tractor_count")))
# atirar num bunker
bunk0, kills0, score0 = (sim.var("_bunkers_left"),
                         sim.var("_kills"), sim.var("_score"))
hit = shoot_target(sim, "_dbg_bunker_x", "_dbg_bunker_y", kills0)
check("tiro destroi bunker (100 pontos)",
      hit and sim.var("_bunkers_left") == bunk0 - 1
      and sim.var("_score") >= score0 + 100,
      "bunkers %d -> %d pontos=%d" % (bunk0,
      sim.var("_bunkers_left"), sim.var("_score")))
# bunkers atiram de volta
ensure_surface(sim)
sim.poke("_ship_invuln", 3000)
sim.poke("_ship_x", 128 * 16)
sim.poke("_ship_y", 60 * 16)
sim.poke("_ship_vx", 0)
sim.poke("_ship_vy", 0)
for _ in range(40):
    if sim.var("_enemy_shots") > 0:
        break
    sim.poke("_ship_invuln", 3000)
    sim.poke("_ship_y", 60 * 16)
    sim.poke("_ship_vy", 0)
    sim.run(0.2)
check("bunkers atiram na nave", sim.var("_enemy_shots") > 0,
      "tiros inimigos=%d" % sim.var("_enemy_shots"))
# reator + vida extra aos 10.000
sim.poke("_lives", 3)
sim.poke("_score", 9600)
react0, kills0 = sim.var("_reactors_left"), sim.var("_kills")
hit = shoot_target(sim, "_dbg_reactor_x", "_dbg_reactor_y", kills0)
check("tiro destroi reator (500) e da vida extra aos 10.000",
      hit and sim.var("_reactors_left") == react0 - 1
      and sim.var("_score") >= 10100 and sim.var("_lives") == 4,
      "reatores %d -> %d pontos=%d vidas=%d" % (react0,
      sim.var("_reactors_left"), sim.var("_score"),
      sim.var("_lives")))
# fugir pelo topo e reentrar: alvos destruidos nao voltam
targets0 = sim.var("_targets_left")
sim.poke("_ship_x", 128 * 16)
sim.poke("_ship_y", 26 * 16)
sim.poke("_ship_vx", 0)
sim.poke("_ship_vy", -56)
sim.run(0.8)
check("fugir pelo topo volta ao mapa",
      sim.var("_game_state") == 0)
sim.poke("_dbg_planet_x", 50)       # planeta 1 continua o alvo
check("reentrar no planeta preserva os alvos destruidos",
      enter_planet(sim) and sim.var("_targets_left") == targets0,
      "alvos=%d (era %d)" % (sim.var("_targets_left"), targets0))
# limpar o planeta (poke em targets_left p/ encurtar)
sim.poke("_targets_left", 1)
hit = shoot_target(sim, "_dbg_bunker_x", "_dbg_bunker_y",
                   sim.var("_kills"))
sim.run(0.8)
check("limpar os alvos limpa o planeta e volta ao mapa",
      hit and sim.var("_planets_cleared") == 1
      and sim.var("_game_state") == 0,
      "limpos=%d estado=%d" % (sim.var("_planets_cleared"),
      sim.var("_game_state")))
# avancar de sistema (poke em planets_cleared)
sim.poke("_planets_cleared", 3)
check("entrar no proximo planeta", enter_planet(sim))
sim.poke("_targets_left", 1)
hit = shoot_target(sim, "_dbg_bunker_x", "_dbg_bunker_y",
                   sim.var("_kills"))
sim.run(0.8)
check("limpar o ultimo planeta avanca de sistema",
      hit and sim.var("_system_no") == 2
      and sim.var("_planets_cleared") == 0
      and sim.var("_game_state") == 0,
      "sistema=%d limpos=%d" % (sim.var("_system_no"),
      sim.var("_planets_cleared")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: fogo do joystick comeca (modo joystick)
sim2 = Sim()
sim2.run(6)
sim2.press(1, 0x20)                 # fogo / tecla 9
sim2.run(1.6)
check("fogo comeca no modo joystick, no mapa",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_game_state") == 0)
sim2.poke("_lives", 9)
sim2.poke("_ship_invuln", 3000)
ang0 = sim2.var("_ship_angle")
sim2.hold(1, 0x10, 0.7)             # joystick direita gira
check("joystick direita gira a nave", sim2.var("_ship_angle") != ang0,
      "angulo %d -> %d" % (ang0, sim2.var("_ship_angle")))
sim2.poke("_ship_x", 26 * 16)
sim2.poke("_ship_y", 100 * 16)
sim2.poke("_ship_angle", 0)
sim2.poke("_ship_vx", 0)
sim2.poke("_ship_vy", 0)
x0 = sim2.var("_ship_x")
sim2.hold(1, 0x02, 0.9)             # joystick cima = propulsao
check("joystick cima acelera", sim2.var("_ship_x") - x0 > 120,
      "dx fp=%d" % (sim2.var("_ship_x") - x0))
sim2.press(1, 0x20, 0.3)            # fogo atira
check("fogo do joystick atira", sim2.var("_shots_fired") >= 1,
      "tiros=%d" % sim2.var("_shots_fired"))
check("joystick: entrar no planeta", enter_planet(sim2))
sim2.poke("_fuel", 4000)
tx, ty = sim2.var("_dbg_tank_x"), sim2.var("_dbg_tank_y")
sim2.poke("_ship_invuln", 3000)
sim2.poke("_ship_x", tx * 16)
sim2.poke("_ship_y", (ty - 48) * 16)
sim2.poke("_ship_vx", 0)
sim2.poke("_ship_vy", 0)
sim2.poke("_ship_angle", 24)
sim2.hold(1, 0x06, 0.7)             # baixo (Q) feixe + cima propulsao
check("joystick baixo (Q) aciona o feixe trator",
      sim2.var("_fuel") > 4000 and sim2.var("_tractor_count") > 0,
      "comb=%d" % sim2.var("_fuel"))
check("nao travou (halted=False)", not sim2.m.halted)

# ---------- cenario 3: cair no sol -> fim -> titulo
sim3 = Sim()
sim3.run(6)
sim3.press(5, 0x02)
sim3.run(1.6)
sim3.poke("_score", 500)
sim3.poke("_lives", 1)
sim3.poke("_ship_invuln", 0)
sim3.poke("_ship_x", 128 * 16)
sim3.poke("_ship_y", 100 * 16)
sim3.poke("_ship_vx", 0)
sim3.poke("_ship_vy", 0)
sim3.run(6)
check("cair no sol com 1 vida: fim de jogo com painel",
      sim3.var("_lives") == 0 and sim3.white(52, 128) > 300,
      "vidas=%d brancos=%d" % (sim3.var("_lives"),
      sim3.white(52, 128)))
sim3.press(5, 0x02)
sim3.run(1.5)
check("fogo volta ao titulo", sim3.white(10, 60) > 700,
      str(sim3.white(10, 60)))

# ---------- cenario 4: bater no terreno, renascer na superficie
sim4 = Sim()
sim4.run(6)
sim4.press(5, 0x02)
sim4.run(1.6)
check("cenario 4: entrar no planeta", enter_planet(sim4))
sim4.poke("_ship_invuln", 0)
sim4.poke("_ship_x", 128 * 16)
sim4.poke("_ship_y", 120 * 16)
sim4.poke("_ship_vx", 0)
sim4.poke("_ship_vy", 64)
for _ in range(40):
    sim4.run(0.1)
    if sim4.var("_lives") == 2 and sim4.var("_ship_state") == 0:
        break
check("bater no terreno perde vida e renasce na superficie",
      sim4.var("_lives") == 2 and sim4.var("_game_state") == 1
      and sim4.var("_ship_state") == 0,
      "vidas=%d estado=%d nave=%d" % (sim4.var("_lives"),
      sim4.var("_game_state"), sim4.var("_ship_state")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

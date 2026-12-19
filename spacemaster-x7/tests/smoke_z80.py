#!/usr/bin/env python3
"""Smoke test do binario do SPACEMASTER X-7 num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m). enemy_y/state,
struct_hp/type e proj_state sao bytes; os wx sao ints.

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF (IOA entrada, IOB saida): o latch de
linha (reg 14) so e aceito com IOA saida e a leitura da matriz
(reg 15) so devolve dados com IOB entrada. Se o jogo nao
reescrever o reg7 a cada varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y2 (0xFB): B=01   Y5 (0xDF): M=02
  Y7 (0x7F): O=02   Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): voar, subir/descer, previa da
     partida diante do nucleo, laser derruba caca, bomba destroi
     base de misseis.
  2. escudo: bomba nao fere o nucleo com geradores vivos; sem
     geradores, bomba final destroi o nucleo, bonus e fase 2.
  3. caca nasce e persegue; base lanca missel teleguiado, que
     corrige o rumo para a nave.
  4. energia zerada custa uma vida e renasce com energia cheia.
  5. fogo do joystick comeca (modo joystick): voar, descer com o
     bit Q, laser e bomba com baixo+fogo.
  6. morte com 1 vida: fim de jogo e volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "spacemaster-x7"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/spacemaster-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_phase", "_energy", "_ship_wx",
             "_ship_y", "_cam_x", "_structures_alive",
             "_shields_alive", "_bases_alive", "_core_hp",
             "_kills", "_shots_fired", "_bombs_dropped",
             "_missiles_launched", "_game_state", "_invuln",
             "_struct_wx", "_enemy_wx", "_struct_type",
             "_struct_hp", "_enemy_y", "_enemy_state",
             "_proj_state", "_control_joystick_mode", "_ticks"):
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

    def var(self, name, idx=0):
        addr = symbols[name] + idx * 2
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def varu(self, name):
        addr = symbols[name]
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def var_b(self, name, idx=0):
        return self.m.memory[symbols[name] + idx]

    def poke(self, name, value, idx=0):
        addr = symbols[name] + idx * 2
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def poke_b(self, name, value, idx=0):
        self.m.memory[symbols[name] + idx] = value & 0xFF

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
    sim.run(0.5)
    sim.poke("_invuln", 9999)
    return sim


def clear_enemies(sim):
    for i in range(6):
        sim.poke_b("_enemy_state", 0, i)


# ---------- cenario 1: titulo, M comeca, voar/atirar/bombardear
sim = Sim()
sim.run(2)
check("video CG6 (porta 0x80=0x98)", sim.video_mode == 0x98,
      hex(sim.video_mode or 0))
check("reg7 configurado no titulo (IOA saida, IOB entrada)",
      (sim.ay_regs[7] & 0xC0) == 0x40, hex(sim.ay_regs[7]))
check("sem violacao de direcao do AY", sim.direction_violations == 0,
      str(sim.direction_violations))
check("linhas varridas Y0/Y1/Y2/Y4/Y5/Y7 (inclui B)",
      {0xFE, 0xFD, 0xFB, 0xEF, 0xDF, 0x7F} <= sim.latches_seen,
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
check("titulo desenhado (espaco azul, conves verde, titulo amarelo)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 1500
      and sim.colors()[1] > 300 and sim.var("_game_state") == 0,
      str(sim.colors()))
save_images(sim, "/tmp/spacemaster-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: fase 1, 3 vidas, energia cheia, "
      "11 estruturas, 4 geradores, 6 bases, nucleo com 4 de vida",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1 and sim.var("_lives") == 3
      and sim.var("_phase") == 1 and sim.var("_energy") > 280
      and sim.var("_structures_alive") == 11
      and sim.var("_shields_alive") == 4
      and sim.var("_bases_alive") == 6
      and sim.var("_core_hp") == 4,
      "vidas=%d energia=%d estr=%d esc=%d bases=%d nucleo=%d" % (
          sim.var("_lives"), sim.var("_energy"),
          sim.var("_structures_alive"), sim.var("_shields_alive"),
          sim.var("_bases_alive"), sim.var("_core_hp")))
sim.poke("_invuln", 9999)
wx0, cam0 = sim.var("_ship_wx"), sim.var("_cam_x")
sim.hold(0, 0x04, 1.2)                  # P voa p/ direita
check("P voa para a direita e a superficie rola (camera anda)",
      sim.var("_ship_wx") > wx0 + 20 and sim.var("_cam_x") != cam0,
      "ship_wx %d -> %d, cam %d -> %d" % (
          wx0, sim.var("_ship_wx"), cam0, sim.var("_cam_x")))
sim.run(0.8)                            # inercia desacelera
y0 = sim.var("_ship_y")
sim.hold(1, 0x04, 0.6)                  # Q sobe (modo teclado)
check("Q sobe no modo teclado", sim.var("_ship_y") < y0 - 8,
      "ship_y %d -> %d" % (y0, sim.var("_ship_y")))
y0 = sim.var("_ship_y")
sim.hold(1, 0x01, 0.6)                  # A desce
check("A desce", sim.var("_ship_y") > y0 + 8,
      "ship_y %d -> %d" % (y0, sim.var("_ship_y")))
# previa: nave diante do nucleo com escudo, caca e missel
clear_enemies(sim)
sim.poke("_ship_wx", 480)
sim.poke("_ship_y", 92)
sim.poke("_cam_x", 440)
sim.poke("_invuln", 0)
sim.poke("_enemy_wx", 545, 0)
sim.poke_b("_enemy_y", 70, 0)
sim.poke_b("_enemy_state", 1, 0)        # caca
sim.poke("_enemy_wx", 525, 1)
sim.poke_b("_enemy_y", 130, 1)
sim.poke_b("_enemy_state", 2, 1)        # missel teleguiado
sim.pressed[5] = 0x02                   # M atira laser
best = (0, None)
for _ in range(300):
    sim.run(0.005)
    score_px = 0
    for yy in range(34, 172):
        for xx in range(128):
            if sim.pixel(xx, yy) in (1, 3):
                score_px += 1
    if score_px > best[0]:
        best = (score_px, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        return (best[1][y * 32 + (x >> 2)] >>
                (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
sim.pressed[5] = 0
sim.run(1.2)
sim.poke("_invuln", 9999)
check("M atira laser", sim.var("_shots_fired") >= 1,
      "tiros=%d" % sim.var("_shots_fired"))
# laser derruba caca a frente da nave
clear_enemies(sim)
sim.poke("_ship_wx", 200)
sim.poke("_ship_y", 80)
sim.run(0.5)
kills0, score0 = sim.var("_kills"), sim.varu("_score")
for _ in range(3):
    if sim.var("_kills") > kills0:
        break
    sim.poke("_enemy_wx", (sim.var("_ship_wx") + 50) & 1023, 0)
    sim.poke_b("_enemy_y", sim.var("_ship_y"), 0)
    sim.poke_b("_enemy_state", 1, 0)
    sim.press(5, 0x02, 0.35)
    sim.run(0.8)
check("laser derruba o caca e pontua 150",
      sim.var("_kills") > kills0
      and sim.varu("_score") >= score0 + 150,
      "kills %d -> %d, pontos %d -> %d" % (
          kills0, sim.var("_kills"), score0, sim.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      mem[0x123] == min(255, sim.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (mem[0x123], sim.varu("_score")))
# bomba destroi base de misseis (base 0 em wx=96)
clear_enemies(sim)
sim.poke("_ship_wx", 100)
sim.poke("_ship_y", 80)
sim.run(0.8)                            # para a nave sobre a base
score0 = sim.varu("_score")
sim.press(2, 0x01, 0.35)                 # B solta bomba
sim.run(2.5)
check("B bomba destroi a base de misseis e pontua 200",
      sim.var("_bombs_dropped") >= 1
      and sim.var_b("_struct_hp", 0) == 0
      and sim.var("_bases_alive") == 5
      and sim.varu("_score") >= score0 + 200,
      "bombas=%d base0_hp=%d bases=%d pontos %d -> %d" % (
          sim.var("_bombs_dropped"), sim.var_b("_struct_hp", 0),
          sim.var("_bases_alive"), score0, sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: escudo protege o nucleo; sem escudo, fase vira
sim2 = start_keyboard()
clear_enemies(sim2)
sim2.poke("_ship_wx", 500)              # sobre o nucleo (wx=496)
sim2.poke("_ship_y", 80)
sim2.run(0.8)
sim2.press(2, 0x01, 0.35)                # bomba no nucleo com escudo
sim2.run(2.5)
check("com geradores vivos, bomba nao fere o nucleo",
      sim2.var("_shields_alive") == 4
      and sim2.var("_core_hp") == 4
      and sim2.var_b("_struct_hp", 10) == 4,
      "escudos=%d nucleo_hp=%d" % (sim2.var("_shields_alive"),
                                   sim2.var("_core_hp")))
for i in range(6, 10):                  # geradores destruidos
    sim2.poke_b("_struct_hp", 0, i)
sim2.poke_b("_struct_hp", 1, 10)        # nucleo a um golpe
sim2.run(0.5)
check("sem geradores, escudo cai (shields_alive=0)",
      sim2.var("_shields_alive") == 0,
      "escudos=%d" % sim2.var("_shields_alive"))
clear_enemies(sim2)
sim2.poke("_ship_wx", 500)
sim2.poke("_ship_y", 80)
sim2.run(0.8)
score0 = sim2.varu("_score")
sim2.press(2, 0x01, 0.35)                # bomba final no nucleo
sim2.run(6)
check("nucleo destruido paga bonus e avanca para a fase 2 "
      "com estruturas restauradas",
      sim2.var("_phase") == 2
      and sim2.var("_structures_alive") == 11
      and sim2.var("_shields_alive") == 4
      and sim2.var("_core_hp") == 5
      and sim2.varu("_score") >= score0 + 1000
      and sim2.var("_game_state") == 1,
      "fase=%d estr=%d esc=%d nucleo=%d pontos %d -> %d" % (
          sim2.var("_phase"), sim2.var("_structures_alive"),
          sim2.var("_shields_alive"), sim2.var("_core_hp"),
          score0, sim2.varu("_score")))

# ---------- cenario 3: caca persegue e base lanca missel teleguiado
sim3 = start_keyboard()
sim3.poke("_ship_wx", 140)              # perto da base wx=96
sim3.poke("_ship_y", 80)
sim3.run(8)
fighters = [i for i in range(6) if sim3.var_b("_enemy_state", i) == 1]
check("caca nasce e persegue a nave",
      len(fighters) >= 1,
      "cacas=%s ship_wx=%d" % (fighters, sim3.var("_ship_wx")))
check("base de misseis lanca missel teleguiado",
      sim3.var("_missiles_launched") >= 1,
      "lancados=%d" % sim3.var("_missiles_launched"))
# missel teleguiado corrige o rumo para a nave
clear_enemies(sim3)
sim3.poke("_ship_wx", 300)
sim3.poke("_ship_y", 80)
sim3.poke("_enemy_wx", 380, 0)
sim3.poke_b("_enemy_y", 140, 0)
sim3.poke_b("_enemy_state", 2, 0)
sim3.run(0.3)
d0 = abs(sim3.var("_enemy_wx", 0) - 300) + abs(
    sim3.var_b("_enemy_y", 0) - 80)
sim3.run(1.5)
d1 = abs(sim3.var("_enemy_wx", 0) - 300) + abs(
    sim3.var_b("_enemy_y", 0) - 80)
check("missel teleguiado se aproxima da nave",
      sim3.var_b("_enemy_state", 0) == 2 and d1 < d0 - 10,
      "distancia %d -> %d" % (d0, d1))

# ---------- cenario 4: energia acaba, perde vida e renasce
sim4 = start_keyboard()
sim4.poke("_energy", 3)
sim4.run(3.5)
check("energia zerada custa uma vida e renasce com energia cheia",
      sim4.var("_lives") == 2 and sim4.var("_energy") > 250
      and sim4.var("_game_state") == 1,
      "vidas=%d energia=%d" % (sim4.var("_lives"),
                               sim4.var("_energy")))

# ---------- cenario 5: joystick comeca e joga
sim5 = Sim()
sim5.run(2)
sim5.press(1, 0x20)                     # fogo comeca
sim5.run(0.5)
sim5.poke("_invuln", 9999)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_game_state") == 1 and sim5.var("_lives") == 3)
wx0 = sim5.var("_ship_wx")
sim5.hold(1, 0x10, 1.0)                 # joystick direita
check("joystick direita voa", sim5.var("_ship_wx") > wx0 + 15,
      "ship_wx %d -> %d" % (wx0, sim5.var("_ship_wx")))
sim5.run(0.8)
y0 = sim5.var("_ship_y")
sim5.hold(1, 0x04, 0.6)                 # joystick baixo (bit Q)
check("joystick baixo (bit Q) desce no modo joystick",
      sim5.var("_ship_y") > y0 + 8,
      "ship_y %d -> %d" % (y0, sim5.var("_ship_y")))
sim5.press(1, 0x20, 0.15)               # fogo atira laser
check("fogo do joystick atira laser",
      sim5.var("_shots_fired") >= 1,
      "tiros=%d" % sim5.var("_shots_fired"))
sim5.pressed[1] = 0x04                  # baixo segurado
sim5.run(0.3)
sim5.pressed[1] = 0x04 | 0x20           # baixo+fogo = bomba
sim5.run(0.5)
sim5.pressed[1] = 0
sim5.run(0.5)
check("baixo+fogo no joystick solta bomba",
      sim5.var("_bombs_dropped") == 1,
      "bombas=%d" % sim5.var("_bombs_dropped"))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: morte, fim de jogo, volta ao titulo
sim6 = start_keyboard()
sim6.poke("_lives", 1)
sim6.poke("_invuln", 0)
clear_enemies(sim6)
sim6.poke("_enemy_wx", sim6.var("_ship_wx"), 0)
sim6.poke_b("_enemy_y", sim6.var("_ship_y"), 0)
sim6.poke_b("_enemy_state", 1, 0)       # caca em cima da nave
sim6.run(3.5)
check("colisao com 1 vida leva ao fim de jogo",
      sim6.var("_lives") == 0 and sim6.var("_game_state") == 2,
      "vidas=%d estado=%d" % (sim6.var("_lives"),
                              sim6.var("_game_state")))
sim6.press(5, 0x02)                     # M volta
sim6.run(0.8)
check("fogo no fim de jogo volta ao titulo",
      sim6.var("_game_state") == 0,
      "estado=%d" % sim6.var("_game_state"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

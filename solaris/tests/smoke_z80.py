#!/usr/bin/env python3
"""Smoke test do binario do SOLARIS num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado) -> mapa galactico: cursor anda
     com P/O/A/Q, M viaja ao planeta, voo pseudo-3D: P/Q movem a
     nave, M atira, inimigo se aproxima crescendo e atira de
     volta, alinhar e atirar derruba um (pontua e espelha o
     placar), cota cumprida limpa o setor (bonus, volta ao mapa,
     dificuldade sobe) e combustivel zerado custa uma nave e
     volta ao mapa com o tanque reserva.
  2. resgate: mapa -> quadrante do piloto -> piloto a deriva
     aparece, voar baixo alinhado resgata e pontua.
  3. fogo do joystick comeca (modo joystick): cursor e nave
     respondem ao joystick e o fogo atira.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "solaris"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/solaris-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_fuel", "_sector", "_quadrant",
             "_quadrant_type", "_game_phase", "_ship_x", "_ship_y",
             "_enemies_killed", "_quota", "_pilots_rescued",
             "_shots_fired", "_enemy_bolts_fired", "_difficulty",
             "_enemy_active_count", "_enemy0_x", "_enemy0_y",
             "_enemy0_z", "_pilot_active", "_pilot_x", "_pilot_y",
             "_pilot_z", "_control_joystick_mode", "_ticks"):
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
    sim.run(1.5)                        # mapa desenha
    return sim


def clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


# ---------- cenario 1: titulo, mapa, voo, tiro, setor, combustivel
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
check("titulo desenhado (ceu azul + solo verde/amarelo + vermelho)",
      sim.colors()[2] > 6000 and sim.colors()[0] > 2000
      and sim.colors()[1] > 2000 and sim.colors()[3] > 300,
      str(sim.colors()))
save_images(sim, "/tmp/solaris-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(1.5)                            # mapa desenha
check("M comeca no modo teclado e abre o mapa galactico",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_phase") == 1
      and sim.var("_quadrant") == 0 and sim.var("_lives") == 3
      and sim.var("_fuel") == 100 and sim.varu("_score") == 0,
      "fase=%d quadrante=%d comb=%d" % (sim.var("_game_phase"),
      sim.var("_quadrant"), sim.var("_fuel")))
sim.press(0, 0x04, 0.2)                 # P: cursor p/ direita
check("cursor do mapa anda com P", sim.var("_quadrant") == 1,
      "quadrante=%d" % sim.var("_quadrant"))
sim.press(7, 0x02, 0.2)                 # O: volta
sim.press(1, 0x01, 0.2)                 # A: cursor p/ baixo
check("cursor do mapa desce com A", sim.var("_quadrant") == 4,
      "quadrante=%d" % sim.var("_quadrant"))
sim.press(1, 0x04, 0.2)                 # Q: cursor p/ cima (teclado)
check("cursor do mapa sobe com Q no modo teclado",
      sim.var("_quadrant") == 0, "quadrante=%d" % sim.var("_quadrant"))
sim.press(5, 0x02)                      # M viaja ao planeta
sim.run(0.5)
check("fogo viaja ao planeta e comeca o voo (cota 6)",
      sim.var("_game_phase") == 2 and sim.var("_quadrant_type") == 1
      and sim.var("_quota") == 6 and sim.var("_fuel") == 100,
      "fase=%d tipo=%d cota=%d" % (sim.var("_game_phase"),
      sim.var("_quadrant_type"), sim.var("_quota")))
check("voo CG6 desenhado (ceu + solo em faixas + nave)",
      sim.colors()[2] > 3000 and sim.colors()[0] > 3000
      and sim.colors()[1] > 3000 and sim.colors()[3] > 200,
      str(sim.colors()))
x0, y0 = sim.var("_ship_x"), sim.var("_ship_y")
sim.hold(0, 0x04, 0.8)                  # P direita
check("P move a nave p/ direita", sim.var("_ship_x") >= x0 + 10,
      "ship_x %d -> %d" % (x0, sim.var("_ship_x")))
sim.hold(1, 0x04, 0.6)                  # Q sobe (teclado)
check("Q sobe a nave sem cancelar no modo teclado",
      sim.var("_ship_y") <= y0 - 10,
      "ship_y %d -> %d" % (y0, sim.var("_ship_y")))
shots0 = sim.var("_shots_fired")
sim.hold(5, 0x02, 0.8)                  # M atira
check("M atira", sim.var("_shots_fired") > shots0,
      "tiros=%d" % sim.var("_shots_fired"))

# inimigo se aproxima crescendo e atira de volta (desviando)
z_seen = []
for _ in range(24):
    if sim.var("_enemy_bolts_fired") > 0 and sim.var("_enemy0_z") >= 40:
        break
    sim.hold(7, 0x02, 0.4)              # O
    sim.hold(0, 0x04, 0.4)              # P
    if sim.var("_enemy0_z") >= 0:
        z_seen.append(sim.var("_enemy0_z"))
check("inimigo se aproxima (z cresce) e atira de volta",
      sim.var("_enemy_bolts_fired") > 0
      and (not z_seen or max(z_seen) >= 35),
      "z=%s tiros_inimigos=%d" % (z_seen[-3:],
      sim.var("_enemy_bolts_fired")))
best = (0, None)
for _ in range(20):
    sim.run(0.02)
    red = sim.colors()[3]
    if red > best[0]:
        best = (red, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# alinhar com o inimigo e atirar ate derrubar um
killed0 = sim.var("_enemies_killed")
score0 = sim.varu("_score")
sim.pressed[5] = 0x02                   # M segurado
for _ in range(140):
    if sim.var("_enemies_killed") > killed0:
        break
    if sim.var("_enemy0_x") >= 0:
        sim.poke("_ship_x", clamp(sim.var("_enemy0_x") - 8, 4, 108))
    sim.poke("_ship_y", 150)
    sim.run(0.1)
sim.pressed[5] = 0
sim.run(0.3)
check("alinhar e atirar derruba inimigo e pontua",
      sim.var("_enemies_killed") > killed0
      and sim.varu("_score") > score0,
      "abatidos=%d pontos=%d" % (sim.var("_enemies_killed"),
      sim.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA = pontos/100)",
      sim.m.memory[0x0123] == sim.varu("_score") // 100,
      "espelho=%d pontos=%d" % (sim.m.memory[0x0123],
      sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# cota cumprida: setor limpo, bonus, mapa, dificuldade sobe
score0 = sim.varu("_score")
sim.poke("_enemies_killed", sim.var("_quota"))
sim.run(3.5)
check("cota cumprida limpa o setor e volta ao mapa com bonus",
      sim.var("_game_phase") == 1 and sim.var("_sector") == 1
      and sim.varu("_score") >= score0 + 500,
      "fase=%d setor=%d pontos=%d" % (sim.var("_game_phase"),
      sim.var("_sector"), sim.varu("_score")))
sim.run(2)                              # mapa redesenha
sim.press(5, 0x02)                      # viaja de novo ao planeta
sim.run(0.5)
check("proximo setor e mais dificil",
      sim.var("_game_phase") == 2 and sim.var("_difficulty") == 1,
      "fase=%d dificuldade=%d" % (sim.var("_game_phase"),
      sim.var("_difficulty")))

# combustivel zerado: perde a nave, volta ao mapa com reserva
lives0 = sim.var("_lives")
sim.poke("_fuel", 0)
sim.run(3)
check("sem combustivel perde nave e volta ao mapa (reserva 40)",
      sim.var("_lives") == lives0 - 1 and sim.var("_game_phase") == 1
      and sim.var("_fuel") == 40,
      "vidas %d -> %d fase=%d comb=%d" % (lives0, sim.var("_lives"),
      sim.var("_game_phase"), sim.var("_fuel")))

# ---------- cenario 2: resgate do piloto a deriva
sim2 = start_keyboard()
sim2.press(0, 0x04, 0.2)                # P: quadrante 1
sim2.press(1, 0x01, 0.2)                # A: quadrante 5 (piloto)
sim2.press(5, 0x02)                     # viaja
sim2.run(0.5)
check("quadrante do piloto entra em voo",
      sim2.var("_game_phase") == 2 and sim2.var("_quadrant") == 5
      and sim2.var("_quadrant_type") == 3,
      "fase=%d quadrante=%d tipo=%d" % (sim2.var("_game_phase"),
      sim2.var("_quadrant"), sim2.var("_quadrant_type")))
for _ in range(60):
    if sim2.var("_pilot_active"):
        break
    sim2.run(0.1)
check("piloto a deriva aparece no setor",
      sim2.var("_pilot_active") == 1,
      "piloto=(%d,%d) z=%d" % (sim2.var("_pilot_x"),
      sim2.var("_pilot_y"), sim2.var("_pilot_z")))
score0 = sim2.varu("_score")
for _ in range(220):
    if sim2.var("_pilots_rescued") >= 1:
        break
    sim2.poke("_ship_y", 156)           # voo baixo
    if sim2.var("_pilot_active"):
        sim2.poke("_ship_x",
                  clamp(sim2.var("_pilot_x") - 8, 4, 108))
    sim2.run(0.1)
check("voar baixo sobre o piloto resgata e pontua",
      sim2.var("_pilots_rescued") == 1
      and sim2.varu("_score") >= score0 + 500,
      "resgatados=%d pontos=%d" % (sim2.var("_pilots_rescued"),
      sim2.varu("_score")))

# ---------- cenario 3: fogo do joystick comeca (modo joystick)
sim3 = Sim()
sim3.run(2)
sim3.press(1, 0x20)                     # fogo / tecla 9
sim3.run(1.5)                           # mapa desenha
check("fogo comeca no modo joystick e abre o mapa",
      sim3.var("_control_joystick_mode") == 1
      and sim3.var("_game_phase") == 1)
sim3.hold(1, 0x10, 0.3)                 # joystick direita (cursor)
sim3.run(0.3)
check("joystick move o cursor do mapa", sim3.var("_quadrant") == 1,
      "quadrante=%d" % sim3.var("_quadrant"))
sim3.press(1, 0x20)                     # fogo viaja
sim3.run(0.5)
check("fogo do joystick viaja e comeca o voo",
      sim3.var("_game_phase") == 2,
      "fase=%d tipo=%d" % (sim3.var("_game_phase"),
      sim3.var("_quadrant_type")))
x0, y0 = sim3.var("_ship_x"), sim3.var("_ship_y")
sim3.hold(1, 0x10, 0.8)                 # joystick direita
check("joystick direita move a nave", sim3.var("_ship_x") >= x0 + 10,
      "ship_x %d -> %d" % (x0, sim3.var("_ship_x")))
sim3.hold(1, 0x02, 0.6)                 # joystick cima
check("joystick cima sobe a nave", sim3.var("_ship_y") <= y0 - 10,
      "ship_y %d -> %d" % (y0, sim3.var("_ship_y")))
shots0 = sim3.var("_shots_fired")
sim3.hold(1, 0x20, 0.8)                 # fogo atira
check("fogo do joystick atira", sim3.var("_shots_fired") > shots0,
      "tiros=%d" % sim3.var("_shots_fired"))
check("nao travou (halted=False)", not sim3.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Smoke test do binario do PHOENIX num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m); os arrays de
entidades sao bytes, lidos/escritos byte a byte.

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
  1. titulo -> M comeca (teclado): nave move com O/P, M atira,
     A levanta o escudo (bomba na nave nao mata), escudo expira
     e a recarga impede reativar na hora.
  2. passaro pequeno: atirar seguindo um passaro da formacao
     derruba pelo menos um e pontua.
  3. passaro grande (poke na fase 2): tiro na asa arranca a asa
     e pontua; a asa renasce depois de alguns segundos.
  4. nave-mae (poke na fase 3): tiro quebra bloco do escudo
     rotativo; sem blocos (poke), tiro no alien encerra a fase
     e abre o ciclo 2 na fase 1.
  5. fogo do joystick comeca (modo joystick): direita/esquerda
     movem, fogo atira, baixo (bit Q) levanta o escudo.
  6. morte sem escudo (bomba poke na nave), fim de jogo com
     1 vida e volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "phoenix"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/phoenix-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_ship_x", "_score", "_lives", "_stage", "_cycle_no",
             "_shield_timer", "_shield_cooldown", "_shots_fired",
             "_small_killed", "_big_killed", "_wings_lost",
             "_alien_hp", "_shield_mask", "_mother_x", "_deaths",
             "_birds_alive", "_bird_x", "_big_x", "_big_y",
             "_big_wing_l", "_bomb_x", "_bomb_y", "_bomb_on",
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


def poke_hold(sim, values, sec=0.25):
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
    sim.run(sec, sample=sample)


def var8(sim, name, idx=0):
    return sim.m.memory[symbols[name] + idx]


def poke8(sim, name, idx, value):
    sim.m.memory[symbols[name] + idx] = value & 0xFF


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(1.6)                        # faixa da fase sai
    return sim


# ---------- cenario 1: titulo, M comeca, mover/atirar/escudo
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
check("tela de titulo desenhada (espaco azul + cores)",
      sim.colors()[2] > 12000 and sim.colors()[1] > 500
      and sim.colors()[3] > 300 and sim.colors()[0] > 500,
      str(sim.colors()))
save_images(sim, "/tmp/phoenix-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(1.6)
check("M comeca no modo teclado: fase 1-1, 3 vidas, 8 passaros",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_stage") == 1 and sim.var("_cycle_no") == 1
      and sim.var("_lives") == 3 and sim.var("_birds_alive") == 8
      and sim.varu("_score") == 0,
      "fase=%d-%d vidas=%d passaros=%d" % (sim.var("_cycle_no"),
      sim.var("_stage"), sim.var("_lives"), sim.var("_birds_alive")))
x0 = sim.var("_ship_x")
sim.hold(0, 0x04, 0.7)                  # P direita
check("P move a nave para a direita", sim.var("_ship_x") >= x0 + 10,
      "ship_x %d -> %d" % (x0, sim.var("_ship_x")))
x0 = sim.var("_ship_x")
sim.hold(7, 0x02, 0.7)                  # O esquerda
check("O move a nave para a esquerda", sim.var("_ship_x") <= x0 - 10,
      "ship_x %d -> %d" % (x0, sim.var("_ship_x")))

# previa de jogo: formacao + nave atirando (melhor quadro)
sim.pressed[5] = 0x02                   # M atirando
best = (0, None)
for _ in range(24):
    sim.run(0.05)
    score_img = sim.colors()[3] + sim.colors()[1]
    if score_img > best[0]:
        best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
sim.pressed[5] = 0


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
check("M atira (tiros disparados)", sim.var("_shots_fired") >= 2,
      "tiros=%d" % sim.var("_shots_fired"))

sim.press(1, 0x01, 0.2)                 # A levanta o escudo
check("A levanta o escudo", sim.var("_shield_timer") > 0,
      "escudo=%d" % sim.var("_shield_timer"))
lives0 = sim.var("_lives")
poke8(sim, "_bomb_on", 0, 1)            # bomba bem na nave
poke8(sim, "_bomb_x", 0, sim.var("_ship_x") + 4)
poke8(sim, "_bomb_y", 0, 170)
sim.run(0.4)
check("com escudo, bomba na nave nao mata",
      sim.var("_lives") == lives0 and sim.var("_deaths") == 0,
      "vidas=%d mortes=%d" % (sim.var("_lives"), sim.var("_deaths")))
sim.run(2.6)                            # escudo expira (~2,5 s)
check("escudo expira e entra em recarga",
      sim.var("_shield_timer") == 0 and sim.var("_shield_cooldown") > 0,
      "escudo=%d recarga=%d" % (sim.var("_shield_timer"),
      sim.var("_shield_cooldown")))
sim.press(1, 0x01, 0.2)                 # A de novo, na recarga
check("na recarga, A nao reativa o escudo",
      sim.var("_shield_timer") == 0,
      "escudo=%d recarga=%d" % (sim.var("_shield_timer"),
      sim.var("_shield_cooldown")))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))

# ---------- cenario 2: derrubar passaro pequeno da formacao
sim2 = start_keyboard()


def track_small(s):
    s.poke("_ship_x", max(0, min(116, var8(s, "_bird_x", 0) + 1)))
    s.poke("_lives", 3)


sim2.pressed[5] = 0x02                  # M atirando sem parar
sim2.run(6, sample=track_small)
sim2.pressed[5] = 0
check("tiro derruba passaro pequeno e pontua",
      sim2.var("_small_killed") >= 1 and sim2.varu("_score") >= 20,
      "derrubados=%d pontos=%d" % (sim2.var("_small_killed"),
      sim2.varu("_score")))

# ---------- cenario 3: passaro grande perde a asa (e ela renasce)
sim3 = start_keyboard()
poke_hold(sim3, {"_stage": 2}, 0.3)
sim3.run(1.6)
check("fase 2: passaros grandes em campo",
      sim3.var("_stage") == 2 and sim3.var("_birds_alive") == 4,
      "fase=%d vivos=%d" % (sim3.var("_stage"),
      sim3.var("_birds_alive")))


def track_wing(s):
    poke8(s, "_big_x", 0, 40)
    poke8(s, "_big_y", 0, 100)
    s.poke("_ship_x", 36)
    s.poke("_lives", 3)


sim3.pressed[5] = 0x02
sim3.run(5, sample=track_wing)
sim3.pressed[5] = 0
check("tiro na asa arranca a asa do passaro grande (+50)",
      sim3.var("_wings_lost") >= 1 and sim3.varu("_score") >= 50,
      "asas=%d pontos=%d asa_l=%d" % (sim3.var("_wings_lost"),
      sim3.varu("_score"), var8(sim3, "_big_wing_l", 0)))
sim3.run(6)
check("asa renasce depois de alguns segundos",
      var8(sim3, "_big_wing_l", 0) == 1
      or sim3.var("_big_killed") >= 1,
      "asa_l=%d mortos=%d" % (var8(sim3, "_big_wing_l", 0),
      sim3.var("_big_killed")))

# ---------- cenario 4: nave-mae, escudo rotativo e alien
sim4 = start_keyboard()
poke_hold(sim4, {"_stage": 3}, 0.3)
sim4.run(1.6)
check("fase 3: nave-mae com 16 blocos e alien no centro",
      sim4.var("_stage") == 3 and sim4.varu("_shield_mask") == 0xFFFF
      and sim4.var("_alien_hp") >= 4,
      "fase=%d mascara=%04x alien=%d" % (sim4.var("_stage"),
      sim4.varu("_shield_mask"), sim4.var("_alien_hp")))


def freeze_mother(s):
    s.poke("_mother_x", 32)
    s.poke("_ship_x", 59)
    s.poke("_lives", 3)


sim4.pressed[5] = 0x02
sim4.run(6, sample=freeze_mother)
check("tiro quebra bloco do escudo rotativo (+10)",
      sim4.varu("_shield_mask") != 0xFFFF
      and sim4.varu("_score") >= 10,
      "mascara=%04x pontos=%d" % (sim4.varu("_shield_mask"),
      sim4.varu("_score")))


def open_path(s):
    freeze_mother(s)
    s.poke("_shield_mask", 0)
    s.poke("_alien_hp", 1)


sim4.run(4, sample=open_path)
sim4.pressed[5] = 0
check("sem blocos, tiro no alien fecha o ciclo (volta a fase 1)",
      sim4.var("_stage") == 1 and sim4.var("_cycle_no") == 2
      and sim4.varu("_score") >= 600,
      "fase=%d-%d pontos=%d" % (sim4.var("_cycle_no"),
      sim4.var("_stage"), sim4.varu("_score")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(2)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(1.6)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_lives") == 3 and sim5.var("_stage") == 1)
x0 = sim5.var("_ship_x")
sim5.hold(1, 0x10, 0.7)                 # joystick direita
check("joystick direita move a nave", sim5.var("_ship_x") >= x0 + 10,
      "ship_x %d -> %d" % (x0, sim5.var("_ship_x")))
x0 = sim5.var("_ship_x")
sim5.hold(1, 0x08, 0.7)                 # joystick esquerda
check("joystick esquerda move a nave", sim5.var("_ship_x") <= x0 - 10,
      "ship_x %d -> %d" % (x0, sim5.var("_ship_x")))
shots0 = sim5.var("_shots_fired")
sim5.hold(1, 0x20, 0.6)                 # fogo atira
check("fogo do joystick atira", sim5.var("_shots_fired") > shots0,
      "tiros %d -> %d" % (shots0, sim5.var("_shots_fired")))
sim5.press(1, 0x04, 0.2)                # joystick baixo (bit Q)
check("joystick baixo levanta o escudo no modo joystick",
      sim5.var("_shield_timer") > 0,
      "escudo=%d" % sim5.var("_shield_timer"))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: morte sem escudo, fim de jogo e titulo
sim6 = start_keyboard()
poke8(sim6, "_bomb_on", 0, 1)
poke8(sim6, "_bomb_x", 0, sim6.var("_ship_x") + 4)
poke8(sim6, "_bomb_y", 0, 170)
sim6.run(0.5)
check("sem escudo, bomba na nave perde vida",
      sim6.var("_lives") == 2 and sim6.var("_deaths") == 1,
      "vidas=%d mortes=%d" % (sim6.var("_lives"),
      sim6.var("_deaths")))
sim6.run(1.5)                           # renasce invulneravel
sim6.poke("_lives", 1)
sim6.run(4.5)                           # invulnerabilidade passa


def bomb_on_ship(s):
    poke8(s, "_bomb_on", 0, 1)
    poke8(s, "_bomb_x", 0, s.var("_ship_x") + 4)
    poke8(s, "_bomb_y", 0, 170)


sim6.run(0.6, sample=bomb_on_ship)
sim6.run(2)
check("ultima vida: fim de jogo", sim6.var("_lives") == 0,
      "vidas=%d mortes=%d" % (sim6.var("_lives"),
      sim6.var("_deaths")))
sim6.press(5, 0x02)                     # M volta ao titulo
sim6.run(0.5)
check("fogo/M volta ao titulo apos o fim de jogo",
      sim6.varu("_score") == 0 and sim6.var("_lives") == 3,
      "pontos=%d vidas=%d" % (sim6.varu("_score"),
      sim6.var("_lives")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

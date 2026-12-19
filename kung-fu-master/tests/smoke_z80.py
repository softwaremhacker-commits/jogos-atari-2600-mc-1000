#!/usr/bin/env python3
"""Smoke test do binario do KUNG-FU MASTER num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): soco, chute (direcao+M),
     soco/chute agachados, salto+chute voador, andar p/ direita
     com rolagem da camera; previa de jogo.
  2. combate: avancar e socar ate derrubar o primeiro inimigo.
  3. agarrado: o agarrador pega, drena energia, sacudir
     esquerda/direita solta.
  4. tipos forcados (force_spawn): arremessador joga faca,
     anao e mariposa surgem.
  5. chefe: posiciona perto do fim do andar, chefe surge,
     HP reduzido a 1 por poke, chute derruba e o andar 2 comeca.
  6. fogo do joystick comeca (modo joystick): andar, saltar,
     socar, soco agachado.
  7. relogio zera com 1 vida: morte, fim de jogo, M volta ao
     titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "kung-fu-master"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/kungfu-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_floor_no", "_loop_no",
             "_energy", "_time_left", "_hero_x", "_hero_wx",
             "_hero_wx16", "_cam_x", "_kills", "_punches",
             "_kicks", "_crouch_attacks", "_flykicks", "_jumps",
             "_grabs", "_escapes", "_knives_thrown",
             "_dwarfs_seen", "_moths_seen", "_boss_active",
             "_boss_hp", "_boss_x", "_floors_cleared", "_deaths",
             "_enemy_count", "_grabbed", "_spawn_timer",
             "_force_spawn", "_enemies",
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


# paleta CG6 CSS=1: buff, ciano, magenta, laranja
PALETTE = [(238, 220, 170), (0, 200, 220), (220, 0, 180),
           (240, 130, 0)]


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


def start_keyboard():
    sim = Sim()
    sim.run(4)                          # desenho do titulo e lento
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(1.5)
    return sim


def clear_enemies(sim):
    base = symbols["_enemies"]
    for i in range(5):
        sim.m.memory[base + i * 12] = 0
    sim.poke("_spawn_timer", 3000)
    sim.poke("_grabbed", 0)


def wiggle(sim):
    for _ in range(4):
        sim.press(7, 0x02, 0.2)         # O
        sim.press(0, 0x04, 0.2)         # P


# ---------- cenario 1: titulo, teclado, golpes, rolagem
sim = Sim()
sim.run(4)
check("video CG6 (porta 0x80=0x9A)", sim.video_mode == 0x9A,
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
check("titulo desenhado (parede buff, heroi ciano, inimigo "
      "magenta, piso laranja)",
      sim.colors()[0] > 5000 and sim.colors()[1] > 300
      and sim.colors()[2] > 1500 and sim.colors()[3] > 800,
      str(sim.colors()))
save_images(sim, "/tmp/kungfu-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(1.5)
check("M comeca no modo teclado: andar 1, energia cheia, 3 vidas",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_floor_no") == 1 and sim.var("_energy") == 100
      and sim.var("_lives") == 3 and sim.varu("_score") == 0,
      "andar=%d energia=%d vidas=%d" % (sim.var("_floor_no"),
      sim.var("_energy"), sim.var("_lives")))
clear_enemies(sim)
sim.press(5, 0x02)                      # M soca
check("M soca", sim.var("_punches") >= 1,
      "socos=%d" % sim.var("_punches"))
sim.pressed[0] = 0x04                   # P + M chuta
sim.pressed[5] = 0x02
sim.run(0.5)
sim.pressed[0] = sim.pressed[5] = 0
sim.run(0.5)
check("direcao+M chuta", sim.var("_kicks") >= 1,
      "chutes=%d" % sim.var("_kicks"))
sim.pressed[1] = 0x01                   # A + M soco agachado
sim.pressed[5] = 0x02
sim.run(0.5)
sim.pressed[1] = sim.pressed[5] = 0
sim.run(0.5)
check("A+M soco agachado", sim.var("_crouch_attacks") >= 1,
      "agachados=%d" % sim.var("_crouch_attacks"))
sim.run(1.0)
sim.pressed[1] = 0x01                   # A + P + M rasteira
sim.pressed[0] = 0x04
sim.pressed[5] = 0x02
sim.run(0.7)
sim.pressed[1] = sim.pressed[0] = sim.pressed[5] = 0
sim.run(0.5)
check("A+direcao+M rasteira", sim.var("_crouch_attacks") >= 2
      and sim.var("_kicks") >= 2,
      "agachados=%d chutes=%d" % (sim.var("_crouch_attacks"),
      sim.var("_kicks")))
sim.press(1, 0x04, 0.2)                 # Q salta
sim.press(5, 0x02, 0.2)                 # M no ar: chute voador
sim.run(1.0)
check("Q salta e M no ar vira chute voador",
      sim.var("_jumps") >= 1 and sim.var("_flykicks") >= 1,
      "saltos=%d voadores=%d" % (sim.var("_jumps"),
      sim.var("_flykicks")))
sim.poke("_spawn_timer", 60)
wx0 = sim.var("_hero_wx")
for _ in range(40):
    sim.hold(0, 0x04, 0.5)              # P anda p/ direita
    if sim.var("_cam_x") > 50:
        break
    if sim.var("_grabbed"):
        wiggle(sim)
check("andar p/ direita rola a camera do templo",
      sim.var("_hero_wx") > wx0 + 25 and sim.var("_cam_x") > 20,
      "wx %d->%d cam=%d" % (wx0, sim.var("_hero_wx"),
      sim.var("_cam_x")))


def enemy_visible(s):
    cyan = sum(1 for yy in range(110, 167)
               for xx in range(0, 128) if s.pixel(xx, yy) == 1)
    mag = sum(1 for yy in range(110, 158)
              for xx in range(0, 128) if s.pixel(xx, yy) == 2)
    return cyan > 150 and mag > 550


for _ in range(30):
    if enemy_visible(sim):
        break
    if sim.var("_grabbed"):
        wiggle(sim)
    sim.hold(0, 0x04, 0.3)
save_images(sim, PPM)
print("preview.png atualizado")
check("inimigo em tela ao lado do heroi (previa)",
      enemy_visible(sim),
      "inimigos=%d" % sim.var("_enemy_count"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: combate derruba o primeiro inimigo
sim2 = start_keyboard()
for _ in range(50):
    if sim2.var("_kills") >= 1:
        break
    if sim2.var("_grabbed"):
        wiggle(sim2)
    else:
        sim2.hold(0, 0x04, 0.35)        # aproxima
        sim2.press(5, 0x02, 0.25)       # soca
check("soco derruba inimigo e pontua",
      sim2.var("_kills") >= 1 and sim2.varu("_score") >= 100,
      "abates=%d pontos=%d" % (sim2.var("_kills"),
      sim2.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim2.m.memory[0x0123] ==
      min(255, sim2.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (sim2.m.memory[0x0123],
      sim2.varu("_score")))

# ---------- cenario 3: agarrado drena, sacudir solta
sim3 = start_keyboard()
for _ in range(40):
    if sim3.var("_grabbed"):
        break
    sim3.hold(0, 0x04, 0.4)
check("agarrador pega o heroi", sim3.var("_grabbed") == 1
      and sim3.var("_grabs") >= 1,
      "agarradas=%d" % sim3.var("_grabs"))
energy0 = sim3.var("_energy")
sim3.run(2.0)
check("agarrado drena a energia",
      sim3.var("_energy") < energy0,
      "energia %d->%d" % (energy0, sim3.var("_energy")))
for _ in range(4):
    if not sim3.var("_grabbed"):
        break
    wiggle(sim3)
check("sacudir esquerda/direita solta",
      sim3.var("_grabbed") == 0 and sim3.var("_escapes") >= 1,
      "escapes=%d" % sim3.var("_escapes"))

# ---------- cenario 4: faca, anao, mariposa forcados
sim4 = start_keyboard()
sim4.poke("_force_spawn", 1)            # arremessador
sim4.poke("_spawn_timer", 0)
for _ in range(40):
    if sim4.var("_knives_thrown") >= 1:
        break
    if sim4.var("_grabbed"):
        wiggle(sim4)
    sim4.poke("_energy", 100)
    sim4.run(0.5)
check("arremessador joga faca", sim4.var("_knives_thrown") >= 1,
      "facas=%d" % sim4.var("_knives_thrown"))
sim4b = start_keyboard()
sim4b.poke("_force_spawn", 2)           # anao
sim4b.poke("_spawn_timer", 0)
sim4b.run(1.5)
sim4c = start_keyboard()
sim4c.poke("_force_spawn", 3)           # mariposa
sim4c.poke("_spawn_timer", 0)
sim4c.run(1.5)
check("anao e mariposa surgem",
      sim4b.var("_dwarfs_seen") >= 1
      and sim4c.var("_moths_seen") >= 1,
      "anoes=%d mariposas=%d" % (sim4b.var("_dwarfs_seen"),
      sim4c.var("_moths_seen")))

# ---------- cenario 5: chefe no fim do andar e andar 2
sim5 = start_keyboard()
sim5.poke("_hero_wx16", 1375 << 4)
sim5.poke("_cam_x", 1300)
for _ in range(20):
    if sim5.var("_boss_active"):
        break
    sim5.hold(0, 0x04, 0.4)
sim5.run(0.5)
check("chefe surge no fim do andar",
      sim5.var("_boss_active") == 1 and sim5.var("_boss_hp") > 0,
      "chefe hp=%d x=%d" % (sim5.var("_boss_hp"),
      sim5.var("_boss_x")))
# acha o campo hp do chefe (enemies[0]) e reduz a 1
base = symbols["_enemies"]
hp_addr = None
for off in range(0, 12, 2):
    if (sim5.m.memory[base + off] == sim5.var("_boss_hp")
            and sim5.m.memory[base + off + 1] == 0):
        hp_addr = base + off
        break
check("campo hp do chefe localizado p/ poke", hp_addr is not None,
      "off=%s" % (hp_addr - base if hp_addr else None))
if hp_addr is not None:
    sim5.m.memory[hp_addr] = 1
for _ in range(60):
    if sim5.var("_floors_cleared") >= 1:
        break
    if sim5.var("_grabbed"):
        wiggle(sim5)
    else:
        sim5.poke("_energy", 100)
        sim5.hold(0, 0x04, 0.3)
        sim5.pressed[0] = 0x04          # P + M chute no chefe
        sim5.pressed[5] = 0x02
        sim5.run(0.4)
        sim5.pressed[0] = sim5.pressed[5] = 0
        sim5.run(0.4)
check("derrotar o chefe limpa o andar e comeca o andar 2",
      sim5.var("_floors_cleared") >= 1
      and sim5.var("_floor_no") == 2,
      "limpos=%d andar=%d pontos=%d" % (sim5.var("_floors_cleared"),
      sim5.var("_floor_no"), sim5.varu("_score")))

# ---------- cenario 6: fogo do joystick comeca (modo joystick)
sim6 = Sim()
sim6.run(4)
sim6.press(1, 0x20)                     # fogo / tecla 9
sim6.run(1.5)
check("fogo comeca no modo joystick",
      sim6.var("_control_joystick_mode") == 1
      and sim6.var("_lives") == 3 and sim6.var("_floor_no") == 1)
clear_enemies(sim6)
wx0 = sim6.var("_hero_wx")
sim6.hold(1, 0x10, 2.0)                 # joystick direita anda
check("joystick direita anda", sim6.var("_hero_wx") > wx0 + 20,
      "wx %d->%d" % (wx0, sim6.var("_hero_wx")))
sim6.press(1, 0x02, 0.2)                # joystick cima salta
sim6.run(1.0)
check("joystick cima salta", sim6.var("_jumps") >= 1,
      "saltos=%d" % sim6.var("_jumps"))
sim6.press(1, 0x20, 0.25)               # fogo soca
check("fogo do joystick soca", sim6.var("_punches") >= 1,
      "socos=%d" % sim6.var("_punches"))
sim6.pressed[1] = 0x04 | 0x20           # baixo + fogo agachado
sim6.run(0.5)
sim6.pressed[1] = 0
sim6.run(0.5)
check("baixo+fogo soco agachado no joystick",
      sim6.var("_crouch_attacks") >= 1,
      "agachados=%d" % sim6.var("_crouch_attacks"))
check("nao travou (halted=False)", not sim6.m.halted)

# ---------- cenario 7: relogio zera, fim de jogo, volta ao titulo
sim7 = start_keyboard()
sim7.poke("_lives", 1)
sim7.poke("_time_left", 1)
for _ in range(40):
    if sim7.var("_deaths") >= 1:
        break
    sim7.run(0.5)
check("relogio zerado tira a ultima vida",
      sim7.var("_deaths") == 1 and sim7.var("_lives") == 0,
      "mortes=%d vidas=%d" % (sim7.var("_deaths"),
      sim7.var("_lives")))
sim7.run(4.0)                           # animacao + fim de jogo
sim7.press(5, 0x02)                     # M volta ao titulo
sim7.run(3.5)
check("fogo volta ao titulo",
      sim7.var("_floor_no") == 1 and sim7.colors()[0] > 5000,
      str(sim7.colors()))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

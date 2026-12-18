#!/usr/bin/env python3
"""Smoke test do binario do DEMON ATTACK num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): fase 1, 3 demonios, canhao
     move com O/P, M atira e o tiro abate um demonio pontuando.
  2. vida extra: placar em 9990 + abate = 10000 e 4 vidas.
  3. nave-mae: poke fase=2 -> ela aparece, solta demonio e
     leva tiro (HP cai).
  4. divisao: poke fase=5 -> demonio abatido se divide em dois
     menores (splits_count sobe, ceu continua povoado).
  5. fogo do joystick comeca (modo joystick): direita move,
     fogo atira.
  6. morte: raio no canhao com 1 vida -> fim de jogo -> titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "demon"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/demon-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_cannon_x", "_score", "_lives", "_fase",
             "_demons_alive", "_kills", "_shots_fired",
             "_splits_count", "_mothership_on", "_wave_spawned",
             "_wave_quota", "_demon_x", "_demon_y", "_shot_x",
             "_shot_y", "_shot_on", "_bolt_x", "_bolt_y", "_bolt_on",
             "_mother_x", "_mother_hp", "_control_joystick_mode",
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
        self.poke_at(name, 0, value)

    def poke_at(self, name, index, value):
        addr = symbols[name] + index * 2
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def var_at(self, name, index):
        addr = symbols[name] + index * 2
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def poke8_at(self, name, index, value):
        self.m.memory[symbols[name] + index] = value & 0xFF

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
    sim.run(3)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(2.2)                        # passa o banner da fase
    return sim


def shoot_demon(sim, idx=0):
    """Posiciona um tiro do canhao sobre o demonio idx."""
    dx = sim.var_at("_demon_x", idx) >> 4
    dy = sim.var_at("_demon_y", idx) >> 4
    sim.poke_at("_shot_x", 0, (dx + 7) << 4)
    sim.poke_at("_shot_y", 0, (dy + 6) << 4)
    sim.poke8_at("_shot_on", 0, 1)
    sim.run(0.3)


# ---------- cenario 1: titulo, M comeca, mover/atirar/abater
sim = Sim()
sim.run(3)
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
check("titulo desenhado (ceu azul + lua amarela + demonios)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 1500
      and sim.colors()[3] > 300, str(sim.colors()))
save_images(sim, "/tmp/demon-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(2.2)
check("M comeca no modo teclado: fase 1, 3 vidas, 3 demonios",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1 and sim.var("_fase") == 1
      and sim.var("_lives") == 3 and sim.varu("_score") == 0
      and sim.var("_demons_alive") == 3,
      "fase=%d vidas=%d demonios=%d" % (sim.var("_fase"),
      sim.var("_lives"), sim.var("_demons_alive")))
check("lua CG6 desenhada (azul + amarelo + vermelho + verde)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 1500
      and sim.colors()[3] > 200 and sim.colors()[0] > 100,
      str(sim.colors()))
x0 = sim.var("_cannon_x")
sim.hold(0, 0x04, 0.6)                  # P direita
check("P move o canhao para a direita",
      sim.var("_cannon_x") >= x0 + 8,
      "cannon_x %d -> %d" % (x0, sim.var("_cannon_x")))
x1 = sim.var("_cannon_x")
sim.hold(7, 0x02, 0.6)                  # O esquerda
check("O move o canhao para a esquerda",
      sim.var("_cannon_x") <= x1 - 8,
      "cannon_x %d -> %d" % (x1, sim.var("_cannon_x")))
shots0 = sim.var("_shots_fired")
sim.press(5, 0x02, 0.25)                # M atira
check("M atira o laser", sim.var("_shots_fired") > shots0,
      "tiros=%d" % sim.var("_shots_fired"))
kills0, score0 = sim.var("_kills"), sim.varu("_score")
shoot_demon(sim, 0)
check("tiro abate demonio e pontua (fase 1 = 10 pts)",
      sim.var("_kills") > kills0
      and sim.varu("_score") >= score0 + 10,
      "abates=%d pontos=%d" % (sim.var("_kills"),
      sim.varu("_score")))
sim.run(1.5)
check("onda repoe o demonio (sempre 3 em voo)",
      sim.var("_demons_alive") == 3,
      "demonios=%d gerados=%d/%d" % (sim.var("_demons_alive"),
      sim.var("_wave_spawned"), sim.var("_wave_quota")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: partida fresca, tiro real subindo
sim = start_keyboard()
sim.run(1)
sim.press(5, 0x02, 0.2)                 # M atira
best = (0, None)
for _ in range(40):
    sim.run(0.02)
    green = sum(1 for y in range(150, 192) for x in range(128)
                if sim.pixel(x, y) == 0)
    if green > best[0]:
        best = (green, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# ---------- cenario 2: vida extra aos 10000
sim2 = start_keyboard()
sim2.poke("_score", 9990)
shoot_demon(sim2, 0)
check("vida extra ao cruzar 10000 pontos",
      sim2.varu("_score") >= 10000 and sim2.var("_lives") == 4,
      "pontos=%d vidas=%d" % (sim2.varu("_score"),
      sim2.var("_lives")))

# ---------- cenario 3: nave-mae na fase 2
sim3 = start_keyboard()
sim3.poke("_fase", 2)
sim3.run(4)
check("fase 2: nave-mae no topo soltando demonios",
      sim3.var("_mothership_on") == 1
      and sim3.var("_demons_alive") >= 1,
      "nave=%d demonios=%d gerados=%d/%d" %
      (sim3.var("_mothership_on"), sim3.var("_demons_alive"),
      sim3.var("_wave_spawned"), sim3.var("_wave_quota")))
hp0 = sim3.var("_mother_hp")
mx = sim3.var("_mother_x") >> 4
sim3.poke_at("_shot_x", 0, (mx + 16) << 4)
sim3.poke_at("_shot_y", 0, 26 << 4)
sim3.poke8_at("_shot_on", 0, 1)
sim3.run(0.3)
check("tiro acerta a nave-mae (HP cai)",
      sim3.var("_mother_hp") < hp0,
      "hp %d -> %d" % (hp0, sim3.var("_mother_hp")))

# ---------- cenario 4: divisao na fase 5
sim4 = start_keyboard()
sim4.poke("_fase", 5)
sim4.run(2.2)
kills0, score0 = sim4.var("_kills"), sim4.varu("_score")
shoot_demon(sim4, 0)
sim4.run(0.5)
check("fase 5: demonio abatido se divide em dois menores",
      sim4.var("_kills") > kills0
      and sim4.var("_splits_count") >= 1
      and sim4.var("_demons_alive") >= 3,
      "abates=%d divisoes=%d demonios=%d pontos=%d" %
      (sim4.var("_kills"), sim4.var("_splits_count"),
      sim4.var("_demons_alive"), sim4.varu("_score")))
check("pontos por demonio crescem com a fase (fase 5 = 50)",
      sim4.varu("_score") >= score0 + 50,
      "pontos %d -> %d" % (score0, sim4.varu("_score")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(3)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(2.2)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_game_state") == 1 and sim5.var("_lives") == 3)
x0 = sim5.var("_cannon_x")
sim5.hold(1, 0x10, 0.6)                 # joystick direita
check("joystick direita move o canhao",
      sim5.var("_cannon_x") >= x0 + 8,
      "cannon_x %d -> %d" % (x0, sim5.var("_cannon_x")))
shots0 = sim5.var("_shots_fired")
sim5.press(1, 0x20, 0.25)               # fogo atira
check("fogo do joystick atira", sim5.var("_shots_fired") > shots0,
      "tiros=%d" % sim5.var("_shots_fired"))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: raio mata, fim de jogo, volta ao titulo
sim6 = start_keyboard()
sim6.poke("_lives", 1)
cx = sim6.var("_cannon_x")
sim6.poke_at("_bolt_x", 0, (cx + 5) << 4)
sim6.poke_at("_bolt_y", 0, 166 << 4)
sim6.poke8_at("_bolt_on", 0, 1)
sim6.run(6)
check("raio no canhao com 1 vida: fim de jogo",
      sim6.var("_lives") == 0 and sim6.var("_game_state") == 2,
      "vidas=%d estado=%d" % (sim6.var("_lives"),
      sim6.var("_game_state")))
sim6.press(5, 0x02)                     # M volta ao titulo
sim6.run(0.5)
check("fogo/M volta ao titulo", sim6.var("_game_state") == 0,
      "estado=%d" % sim6.var("_game_state"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

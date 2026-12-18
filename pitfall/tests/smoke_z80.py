#!/usr/bin/env python3
"""Smoke test do binario do PITFALL! num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): 2000 pontos/3 vidas/20:00,
     P corre, Q pula, cruza para a tela seguinte, relogio anda.
  2. tesouro: poke na tela 2 sobre o tesouro -> coleta e pontua.
  3. cipo: poke no ar junto ao cipo da tela 6 -> agarra e solta.
  4. escada/tunel: A desce a escada, corre pelo tunel e sai
     3 telas adiante.
  5. buraco: poke sobre o buraco da tela 14 -> cai no tunel, -100.
  6. fogo do joystick comeca (modo joystick): direita corre,
     cima pula, baixo (bit Q) desce a escada.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "pitfall"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/pitfall-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_screen_no", "_score", "_lives",
             "_time_sec", "_treasures_found", "_feature_type",
             "_ladder_x", "_vine_state", "_hero_state",
             "_jumps_count", "_falls_count",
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


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


# ---------- cenario 1: titulo, M comeca, correr/pular/cruzar tela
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
check("tela de titulo desenhada (selva verde + ceu azul)",
      sim.colors()[0] > 2000 and sim.colors()[2] > 8000,
      str(sim.colors()))
save_images(sim, "/tmp/pitfall-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: 2000 pts, 3 vidas, 20:00",
      sim.var("_control_joystick_mode") == 0
      and sim.varu("_score") == 2000 and sim.var("_lives") == 3
      and 1195 <= sim.var("_time_sec") <= 1200
      and sim.var("_screen_no") == 0,
      "pontos=%d vidas=%d tempo=%d" % (sim.varu("_score"),
      sim.var("_lives"), sim.var("_time_sec")))
check("selva CG6 desenhada (verde + azul + amarelo + vermelho)",
      sim.colors()[0] > 3000 and sim.colors()[2] > 3000
      and sim.colors()[1] > 1000 and sim.colors()[3] > 500,
      str(sim.colors()))
x0, y0 = sim.var("_hero_x"), sim.var("_hero_y")
sim.hold(0, 0x04, 0.8)                  # P direita
check("P corre para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
sim.run(0.3)
y_ground = sim.var("_hero_y")
jumps0 = sim.var("_jumps_count")
min_y = [y_ground]
sim.pressed[1] = 0x04                   # Q pula (modo teclado)
sim.run(0.5, sample=lambda s: min_y.__setitem__(
    0, min(min_y[0], s.var("_hero_y"))))
sim.pressed[1] = 0
sim.run(0.8)
check("Q pula sem cancelar (sobe e volta ao chao)",
      sim.var("_jumps_count") > jumps0 and min_y[0] <= y_ground - 12
      and sim.var("_hero_y") == y_ground,
      "hero_y %d -> min %d -> %d" % (y_ground, min_y[0],
      sim.var("_hero_y")))
sim.hold(0, 0x04, 2.5)                  # cruza p/ tela 1 (troncos)
check("cruza para a tela seguinte na superficie",
      sim.var("_screen_no") >= 1,
      "tela=%d tipo=%d" % (sim.var("_screen_no"),
      sim.var("_feature_type")))
check("relogio de 20 min andando", sim.var("_time_sec") < 1198,
      "tempo=%d" % sim.var("_time_sec"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: tela do cipo (6) com o explorador correndo
poke_hold(sim, {"_screen_no": 6, "_hero_x": 8, "_hero_y": 84}, 0.2)
sim.run(0.6)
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

# ---------- cenario 2: tesouro da tela 2
sim2 = start_keyboard()
poke_hold(sim2, {"_screen_no": 2, "_hero_x": 14, "_hero_y": 84}, 0.3)
sim2.run(0.5)
check("coleta tesouro e pontua (saco = +2000)",
      sim2.var("_treasures_found") == 1
      and sim2.varu("_score") == 4000,
      "tesouros=%d pontos=%d" % (sim2.var("_treasures_found"),
      sim2.varu("_score")))

# ---------- cenario 3: cipo da tela 6 (agarra e solta)
sim3 = start_keyboard()
poke_hold(sim3, {"_screen_no": 6, "_hero_x": 58, "_hero_y": 52}, 2.5)
sim3.run(0.3)
check("agarra o cipo no ar", sim3.var("_vine_state") == 1
      and sim3.var("_hero_state") == 3,
      "cipo=%d estado=%d pos=(%d,%d)" % (sim3.var("_vine_state"),
      sim3.var("_hero_state"), sim3.var("_hero_x"),
      sim3.var("_hero_y")))
x_swing = sim3.var("_hero_x")
sim3.run(0.8)
check("balanca pendurado no cipo",
      abs(sim3.var("_hero_x") - x_swing) >= 4,
      "hero_x %d -> %d" % (x_swing, sim3.var("_hero_x")))
sim3.press(5, 0x02, 0.2)                # M solta o cipo
check("fogo solta o cipo", sim3.var("_vine_state") == 0,
      "cipo=%d estado=%d" % (sim3.var("_vine_state"),
      sim3.var("_hero_state")))

# ---------- cenario 4: escada, tunel e atalho de 3 telas
sim4 = start_keyboard()
ladder = sim4.var("_ladder_x")
poke_hold(sim4, {"_hero_x": ladder - 1, "_hero_y": 84}, 0.2)
sim4.hold(1, 0x01, 1.8)                 # A desce a escada
sim4.run(0.3)
check("A desce a escada ate o tunel",
      sim4.var("_hero_state") == 1 and sim4.var("_hero_y") >= 150,
      "estado=%d hero_y=%d" % (sim4.var("_hero_state"),
      sim4.var("_hero_y")))
sim4.hold(0, 0x04, 3.0)                 # corre pelo tunel p/ direita
check("sair pelo tunel avanca 3 telas",
      sim4.var("_screen_no") == 3 and sim4.var("_hero_state") == 1,
      "tela=%d estado=%d" % (sim4.var("_screen_no"),
      sim4.var("_hero_state")))

# ---------- cenario 5: buraco da tela 14 (-100 e cai no tunel)
sim5 = start_keyboard()
poke_hold(sim5, {"_screen_no": 14, "_hero_x": 59, "_hero_y": 84}, 0.2)
sim5.run(1.5)
check("cai pelo buraco no tunel e perde 100 pontos",
      sim5.var("_falls_count") >= 1 and sim5.varu("_score") == 1900
      and sim5.var("_hero_state") == 1,
      "quedas=%d pontos=%d estado=%d" % (sim5.var("_falls_count"),
      sim5.varu("_score"), sim5.var("_hero_state")))

# ---------- cenario 6: fogo do joystick comeca (modo joystick)
sim6 = Sim()
sim6.run(2)
sim6.press(1, 0x20)                     # fogo / tecla 9
sim6.run(0.5)
check("fogo comeca no modo joystick",
      sim6.var("_control_joystick_mode") == 1
      and sim6.var("_lives") == 3
      and sim6.varu("_score") == 2000)
x0 = sim6.var("_hero_x")
sim6.hold(1, 0x10, 0.8)                 # joystick direita
check("joystick direita corre", sim6.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim6.var("_hero_x")))
sim6.run(0.3)
jumps0 = sim6.var("_jumps_count")
sim6.press(1, 0x02, 0.2)                # joystick cima pula
sim6.run(0.8)
check("joystick cima pula", sim6.var("_jumps_count") > jumps0,
      "pulos=%d" % sim6.var("_jumps_count"))
ladder = sim6.var("_ladder_x")
poke_hold(sim6, {"_hero_x": ladder - 1, "_hero_y": 84}, 0.2)
sim6.hold(1, 0x04, 1.0)                 # joystick baixo (bit Q)
check("joystick baixo desce a escada no modo joystick",
      sim6.var("_hero_y") > 100,
      "hero_y=%d estado=%d" % (sim6.var("_hero_y"),
      sim6.var("_hero_state")))
check("nao travou (halted=False)", not sim6.m.halted)


# ---------- cenario 7: tronco (-100), piche (morte), crocodilos
sim7 = start_keyboard()
poke_hold(sim7, {"_screen_no": 1, "_hero_x": 60, "_hero_y": 84}, 0.2)
sim7.run(1.5)
check("tronco rolante bate e tira 100 pontos",
      sim7.varu("_score") <= 1900 and sim7.var("_lives") == 3,
      "pontos=%d vidas=%d" % (sim7.varu("_score"), sim7.var("_lives")))
poke_hold(sim7, {"_screen_no": 3, "_hero_x": 59, "_hero_y": 84}, 0.2)
sim7.run(3)
check("cair no poco de piche perde vida e renasce na superficie",
      sim7.var("_lives") == 2 and sim7.var("_hero_state") == 0,
      "vidas=%d estado=%d pos=(%d,%d)" % (sim7.var("_lives"),
      sim7.var("_hero_state"), sim7.var("_hero_x"),
      sim7.var("_hero_y")))
poke_hold(sim7, {"_screen_no": 8, "_hero_x": 8, "_hero_y": 84}, 0.3)
sim7.run(0.5)
check("tela 8 e a do poco dos crocodilos",
      sim7.var("_feature_type") == 6 and sim7.colors()[2] > 8000,
      "tipo=%d cores=%s" % (sim7.var("_feature_type"), sim7.colors()))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

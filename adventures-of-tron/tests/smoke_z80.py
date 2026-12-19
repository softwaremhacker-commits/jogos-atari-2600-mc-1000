#!/usr/bin/env python3
"""Smoke test do binario do Adventures of Tron num emulador Z80.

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
  1. titulo -> M comeca (teclado): 3 vidas/nivel 1/bit em cena,
     P corre, Q pula e pousa no andar de cima, A desce pelo
     piso de volta.
  2. elevador: entrar na cabine alinhada, subir com ela e sair
     no andar seguinte.
  3. coletar bit pontua e o proximo aparece (um de cada vez);
     completar o conjunto de 6 avanca para o nivel 2.
  4. saltar por cima do reconhecedor pontua; encostar nele
     custa uma vida e o jogador renasce.
  5. grid bug no mesmo andar atira; o tiro acerta e custa vida.
  6. fogo do joystick comeca (modo joystick): direita corre,
     cima pula para o andar de cima.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "tron"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/tron-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_hero_fx", "_hero_fy", "_hero_vx",
             "_hero_vy", "_score", "_lives", "_level",
             "_bits_collected", "_bit_on", "_bit_floor", "_bit_x",
             "_riding", "_jumps_count", "_drops_count", "_deaths",
             "_bits_total", "_levels_completed", "_elev_rides",
             "_bolts_fired", "_elev_fy", "_elev_dir", "_en_fx",
             "_en_floor", "_en_dir", "_en_type", "_bolt_on",
             "_bolt_fx", "_bolt_fy", "_bolt_vx",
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

    def poke_arr(self, name, idx, value):
        addr = symbols[name] + idx * 2
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def var_b(self, name):
        v = self.m.memory[symbols[name]]
        return v - 256 if v & 0x80 else v

    def poke_b(self, name, idx, value):
        self.m.memory[symbols[name] + idx] = value & 0xFF

    def arr_b(self, name, idx):
        v = self.m.memory[symbols[name] + idx]
        return v - 256 if v & 0x80 else v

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
            if isinstance(name, tuple) and name[0] == "b":
                s.poke_b(name[1], name[2], value)
            elif isinstance(name, tuple):
                s.poke_arr(name[0], name[1], value)
            else:
                s.poke(name, value)
    sim.run(sec, sample=sample)


def start_keyboard():
    sim = Sim()
    sim.run(4)                  # titulo leva ~2-3 s para desenhar
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def arr(sim, name, idx):
    addr = symbols[name] + idx * 2
    v = sim.m.memory[addr] | (sim.m.memory[addr + 1] << 8)
    return v - 0x10000 if v & 0x8000 else v


# estaciona os 4 inimigos no andar de cima, longe do jogador
PARK = {}
for _i in range(4):
    PARK[("b", "_en_floor", _i)] = 0
    PARK[("_en_fx", _i)] = (22 + _i * 12) << 4


def park_sample(s):
    for name, value in PARK.items():
        if name[0] == "b":
            s.poke_b(name[1], name[2], value)
        else:
            s.poke_arr(name[0], name[1], value)


# ---------- cenario 1: titulo, M comeca, correr/pular/descer
sim = Sim()
sim.run(4)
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
check("tela de titulo desenhada (grade azul + andares)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 500
      and sim.colors()[1] > 800,
      str(sim.colors()))
best_t = (0, None)
for _ in range(40):
    sim.run(0.03)
    n = sum(1 for yy in range(179, 185) for xx in range(128)
            if sim.pixel(xx, yy) == 1)
    if n > best_t[0]:
        best_t = (n, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class SnapT:
    def pixel(self, x, y):
        b = best_t[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(SnapT(), "/tmp/tron-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: 3 vidas, nivel 1, 0 bits/pontos",
      sim.var("_control_joystick_mode") == 0
      and sim.var_b("_lives") == 3 and sim.var_b("_level") == 1
      and sim.var_b("_bits_collected") == 0
      and sim.varu("_score") == 0,
      "vidas=%d nivel=%d" % (sim.var_b("_lives"), sim.var_b("_level")))
check("grade CG6 desenhada (azul + verde + amarelo + vermelho)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 500
      and sim.colors()[1] > 800 and sim.colors()[3] > 200,
      str(sim.colors()))
check("um bit de E/S em cena", sim.var_b("_bit_on") == 1,
      "andar=%d x=%d" % (sim.var_b("_bit_floor"), sim.var("_bit_x")))
ex0 = arr(sim, "_en_fx", 0)
sim.run(1)
check("reconhecedor patrulha o andar", arr(sim, "_en_fx", 0) != ex0,
      "en_fx %d -> %d" % (ex0, arr(sim, "_en_fx", 0)))
poke_hold(sim, {**PARK, "_hero_fx": 40 << 4, "_hero_fy": 144 << 4,
                    "_hero_vx": 0, "_hero_vy": 0}, 0.3)
x0 = sim.var("_hero_x")
sim.pressed[0] = 0x04                   # P corre
sim.run(0.6, sample=park_sample)
sim.pressed[0] = 0
check("P corre para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
sim.run(0.5, sample=park_sample)
poke_hold(sim, {**PARK, "_hero_fx": 58 << 4, "_hero_fy": 144 << 4,
                    "_hero_vx": 0, "_hero_vy": 0}, 0.3)
sim.press(1, 0x04)                      # Q pula (teclado: cima)
sim.run(1.2, sample=park_sample)
check("Q pula e pousa no andar de cima",
      sim.var_b("_jumps_count") >= 1 and sim.var("_hero_y") == 108,
      "pulos=%d hero_y=%d" % (sim.var_b("_jumps_count"),
      sim.var("_hero_y")))
sim.press(1, 0x01)                      # A desce pelo piso
sim.run(1.2, sample=park_sample)
check("A desce pelo piso para o andar de baixo",
      sim.var_b("_drops_count") >= 1 and sim.var("_hero_y") == 144,
      "descidas=%d hero_y=%d" % (sim.var_b("_drops_count"),
      sim.var("_hero_y")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: heroi no 3o andar, reconhecedores, bugs, bit
sim = start_keyboard()
scene = {("_en_fx", 0): 30 << 4, ("b", "_en_floor", 0): 0,
         ("_en_fx", 1): 88 << 4, ("b", "_en_floor", 1): 2,
         ("_en_fx", 2): 84 << 4, ("b", "_en_floor", 2): 1,
         ("_en_fx", 3): 24 << 4, ("b", "_en_floor", 3): 3,
         ("_elev_fy", 0): 120 << 4, ("_elev_fy", 1): 84 << 4,
         "_hero_fx": 56 << 4, "_hero_fy": 108 << 4,
         "_hero_vx": 0, "_hero_vy": 0, "_grounded": 2,
         ("b", "_bit_on", 0): 1, ("b", "_bit_floor", 0): 1,
         "_bit_x": 40}
poke_hold(sim, scene, 0.3)
best = (-1, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
for _ in range(40):
    poke_hold(sim, scene, 0.03)
    hx, hy = sim.var("_hero_x"), sim.var("_hero_y")
    score_img = sum(1 for yy in range(hy, hy + 12)
                    for xx in range(hx, hx + 12)
                    if sim.pixel(xx, yy) in (0, 1, 3))
    score_img += sum(1 for yy in range(74, 82) for xx in range(40, 48)
                     if sim.pixel(xx, yy) in (0, 1, 3)) * 4
    if score_img > best[0]:
        best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# ---------- cenario 2: elevador
sim2 = start_keyboard()
sim2.run(2.2, sample=park_sample)       # invulnerabilidade passa
poke_hold(sim2, {**PARK, "_hero_fx": 8 << 4, "_hero_fy": 144 << 4,
                     "_hero_vx": 0, "_hero_vy": 0,
                     ("_elev_fy", 0): 156 << 4,
                     ("b", "_elev_dir", 0): -1}, 0.3)
sim2.run(0.5, sample=park_sample)
check("entrar na cabine alinhada comeca a viagem",
      sim2.var_b("_riding") == 0 and sim2.var_b("_elev_rides") >= 1,
      "riding=%d viagens=%d" % (sim2.var_b("_riding"),
      sim2.var_b("_elev_rides")))
y0 = sim2.var("_hero_y")
sim2.run(1.5, sample=park_sample)
check("cabine sobe levando o jogador",
      sim2.var_b("_riding") == 0 and sim2.var("_hero_y") < y0 - 8,
      "hero_y %d -> %d" % (y0, sim2.var("_hero_y")))
for _ in range(80):                     # espera alinhar no 3o andar
    if abs((arr(sim2, "_elev_fy", 0) >> 4) - 120) <= 3:
        break
    sim2.run(0.05, sample=park_sample)
sim2.press(0, 0x04)                     # P sai da cabine
sim2.run(0.5, sample=park_sample)
check("sair da cabine no andar alinhado",
      sim2.var_b("_riding") == -1 and sim2.var("_hero_y") == 108,
      "riding=%d hero_y=%d" % (sim2.var_b("_riding"),
      sim2.var("_hero_y")))

# ---------- cenario 3: bits e nivel
sim3 = start_keyboard()
poke_hold(sim3, {**PARK, "_hero_fx": 58 << 4, "_hero_fy": 144 << 4,
                     "_hero_vx": 0, "_hero_vy": 0}, 0.3)
sim3.poke_b("_bit_on", 0, 1)            # bit uma vez so (sem
sim3.poke_b("_bit_floor", 0, 3)         # repor a cada amostra,
sim3.poke("_bit_x", 58)                 # senao coleta varias)
sim3.run(0.4, sample=park_sample)
check("coletar o bit pontua (+100)",
      sim3.var_b("_bits_collected") == 1
      and sim3.varu("_score") >= 100,
      "bits=%d pontos=%d" % (sim3.var_b("_bits_collected"),
      sim3.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim3.m.memory[0x123] == sim3.varu("_score") // 100,
      "MC_SCOREA=%d" % sim3.m.memory[0x123])
sim3.run(2.5, sample=park_sample)
check("proximo bit aparece (um de cada vez)",
      sim3.var_b("_bit_on") == 1 and sim3.var_b("_bits_total") == 1,
      "bit_on=%d total=%d" % (sim3.var_b("_bit_on"),
      sim3.var_b("_bits_total")))
sim3.poke_b("_bits_collected", 0, 5)
poke_hold(sim3, {**PARK, "_hero_fx": 58 << 4, "_hero_fy": 144 << 4,
                     "_hero_vx": 0, "_hero_vy": 0}, 0.3)
sim3.poke_b("_bit_on", 0, 1)
sim3.poke_b("_bit_floor", 0, 3)
sim3.poke("_bit_x", 58)
sim3.run(0.5, sample=park_sample)
check("completar o conjunto avanca para o nivel 2 (+1000)",
      sim3.var_b("_level") == 2
      and sim3.var_b("_levels_completed") >= 1
      and sim3.var_b("_bits_collected") == 0
      and sim3.varu("_score") >= 1600,
      "nivel=%d pontos=%d" % (sim3.var_b("_level"),
      sim3.varu("_score")))

# ---------- cenario 4: saltar por cima; encostar custa vida
sim4 = start_keyboard()
sim4.run(2.2, sample=park_sample)
jump_park = dict(PARK)
del jump_park[("_en_fx", 0)]
jump_park[("b", "_en_floor", 0)] = 3
jump_park[("b", "_en_dir", 0)] = -1
poke_hold(sim4, {**jump_park, "_hero_fx": 52 << 4, "_hero_fy": 144 << 4,
                     "_hero_vx": 0, "_hero_vy": 0,
                     ("_en_fx", 0): 66 << 4}, 0.3)


def jump_sample(s):
    for name, value in jump_park.items():
        if name[0] == "b":
            s.poke_b(name[1], name[2], value)
        else:
            s.poke_arr(name[0], name[1], value)


sim4.pressed[1] = 0x04                  # Q pula sobre ele
sim4.run(0.3, sample=jump_sample)
sim4.pressed[1] = 0
sim4.run(1.2, sample=jump_sample)
check("saltar por cima do reconhecedor pontua (+50)",
      sim4.varu("_score") >= 50 and sim4.var_b("_lives") == 3,
      "pontos=%d vidas=%d" % (sim4.varu("_score"),
      sim4.var_b("_lives")))
sim4.press(1, 0x01)                     # A: volta ao andar de baixo
sim4.run(1.2, sample=park_sample)
poke_hold(sim4, {**PARK, "_hero_fx": 58 << 4, "_hero_fy": 144 << 4,
                     "_hero_vx": 0, "_hero_vy": 0}, 0.3)
death_park = dict(PARK)
death_park[("b", "_en_floor", 0)] = 3
death_park[("_en_fx", 0)] = 58 << 4
poke_hold(sim4, death_park, 0.4)
sim4.run(0.3, sample=park_sample)
check("encostar no reconhecedor custa uma vida",
      sim4.var_b("_deaths") >= 1 and sim4.var_b("_lives") == 2,
      "mortes=%d vidas=%d" % (sim4.var_b("_deaths"),
      sim4.var_b("_lives")))
sim4.run(3, sample=park_sample)
check("jogador renasce no andar de baixo",
      sim4.var("_hero_y") == 144 and sim4.var_b("_lives") == 2,
      "hero_y=%d vidas=%d" % (sim4.var("_hero_y"),
      sim4.var_b("_lives")))

# ---------- cenario 5: grid bug atira
sim5 = start_keyboard()
bug_park = dict(PARK)
bug_park[("b", "_en_floor", 3)] = 3
bug_park[("_en_fx", 3)] = 90 << 4
poke_hold(sim5, {**bug_park, "_hero_fx": 40 << 4, "_hero_fy": 144 << 4,
                     "_hero_vx": 0, "_hero_vy": 0}, 0.3)


def bug_sample(s):
    for name, value in bug_park.items():
        if name[0] == "b":
            s.poke_b(name[1], name[2], value)
        else:
            s.poke_arr(name[0], name[1], value)
    s.poke("_hero_fx", 40 << 4)
    s.poke("_hero_fy", 144 << 4)
    s.poke("_hero_vx", 0)
    s.poke("_hero_vy", 0)


for _ in range(28):
    if sim5.var_b("_bolts_fired") >= 1:
        break
    sim5.run(0.25, sample=bug_sample)
check("grid bug no mesmo andar atira",
      sim5.var_b("_bolts_fired") >= 1,
      "tiros=%d" % sim5.var_b("_bolts_fired"))
sim5.run(3, sample=bug_sample)
check("tiro do grid bug acerta e custa uma vida",
      sim5.var_b("_deaths") >= 1 and sim5.var_b("_lives") == 2,
      "mortes=%d vidas=%d" % (sim5.var_b("_deaths"),
      sim5.var_b("_lives")))

# ---------- cenario 6: fogo do joystick comeca
sim6 = Sim()
sim6.run(4)
sim6.press(1, 0x20)                     # fogo / tecla 9
sim6.run(0.5)
check("fogo comeca no modo joystick",
      sim6.var("_control_joystick_mode") == 1
      and sim6.var_b("_lives") == 3 and sim6.var_b("_level") == 1)
poke_hold(sim6, {**PARK, "_hero_fx": 40 << 4, "_hero_fy": 144 << 4,
                     "_hero_vx": 0, "_hero_vy": 0}, 0.3)
x0 = sim6.var("_hero_x")
sim6.pressed[1] = 0x10                  # joystick direita
sim6.run(0.6, sample=park_sample)
sim6.pressed[1] = 0
check("joystick direita corre", sim6.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim6.var("_hero_x")))
sim6.run(0.5, sample=park_sample)
poke_hold(sim6, {**PARK, "_hero_fx": 58 << 4, "_hero_fy": 144 << 4,
                     "_hero_vx": 0, "_hero_vy": 0}, 0.3)
sim6.press(1, 0x02)                     # joystick cima pula
sim6.run(1.2, sample=park_sample)
check("joystick: cima pula para o andar de cima",
      sim6.var("_hero_y") == 108,
      "hero_y=%d" % sim6.var("_hero_y"))
check("nao travou (halted=False)", not sim6.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

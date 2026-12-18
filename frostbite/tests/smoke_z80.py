#!/usr/bin/env python3
"""Smoke test do binario do FROSTBITE num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192, CSS=1). Variaveis do jogo sao lidas
da memoria pelos enderecos do .map do build (-m).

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
  1. titulo -> M comeca (teclado): andar na margem, A salta para
     a 1a fileira (bloco muda de cor, iglu +1), Q pula de volta
     a margem, O anda para a esquerda, termometro cai.
  2. previa de jogo com iglu parcial (preview.png).
  3. peixe: poke do esquimo sobre o peixe -> recolhe e pontua.
  4. ave: poke sobre a ave -> empurrao.
  5. caranguejo: poke sobre ele -> perde vida e renasce.
  6. termometro zerado -> congela, perde vida, renasce.
  7. iglu completo + porta -> bonus e fase 2.
  8. fogo do joystick comeca: baixo salta p/ fileira, direita
     anda sobre o bloco, cima pula p/ margem.
  9. ultima vida na agua -> fim de jogo -> volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "frostbite"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/frostbite-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_score", "_lives", "_level",
             "_temp_left", "_igloo_blocks", "_blocks_mask",
             "_grounded_row", "_jumps_count", "_fish_caught",
             "_deaths_count", "_pushes_count", "_fish_x", "_fish_y",
             "_fish_active", "_bird_x", "_bird_y", "_crab_x",
             "_crab_y", "_control_joystick_mode", "_ticks"):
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
    palette = [(245, 235, 200), (0, 210, 220), (210, 0, 200), (250, 130, 0)]  # CSS=1 buff/ciano/magenta/laranja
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


# ---------- cenario 1: titulo, M comeca, margem/fileira/pulo
sim = Sim()
sim.run(2)
check("video CG6 CSS=1 (porta 0x80=0x9A)", sim.video_mode == 0x9A,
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
check("titulo desenhado (agua ciano + ceu magenta + gelo buff)",
      sim.colors()[1] > 8000 and sim.colors()[2] > 2000
      and sim.colors()[0] > 1500,
      str(sim.colors()))
save_images(sim, "/tmp/frostbite-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
temp0 = sim.var("_temp_left")
check("M comeca no modo teclado: 3 vidas, fase 1, margem, iglu 0",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_lives") == 3 and sim.var("_level") == 1
      and sim.var("_grounded_row") == -1
      and sim.var("_igloo_blocks") == 0
      and 80 <= temp0 <= 90,
      "vidas=%d fase=%d temp=%d" % (sim.var("_lives"),
      sim.var("_level"), temp0))
# A salta para a 1a fileira (bloco sob o ponto de partida)
sim.press(1, 0x01)                # A = baixo (teclado)
sim.run(0.9)
check("A salta p/ 1a fileira: bloco pisado soma ao iglu e pontua",
      sim.var("_grounded_row") == 0
      and sim.var("_igloo_blocks") >= 1
      and sim.var("_blocks_mask") != 0
      and sim.varu("_score") >= 20,
      "fileira=%d iglu=%d mascara=%s pontos=%d" %
      (sim.var("_grounded_row"), sim.var("_igloo_blocks"),
      bin(sim.var("_blocks_mask")), sim.varu("_score")))
x_on_ice = sim.var("_hero_x")
sim.run(1.0)
check("bloco deriva e carrega o esquimo",
      sim.var("_grounded_row") == 0
      and sim.var("_hero_x") != x_on_ice,
      "hero_x %d -> %d" % (x_on_ice, sim.var("_hero_x")))
# Q pula de volta a margem
jumps0 = sim.var("_jumps_count")
sim.press(1, 0x04)                # Q = pula (modo teclado)
sim.run(1.0)
check("Q pula da fileira de volta a margem",
      sim.var("_jumps_count") > jumps0
      and sim.var("_grounded_row") == -1,
      "pulos=%d fileira=%d pos=(%d,%d)" % (sim.var("_jumps_count"),
      sim.var("_grounded_row"), sim.var("_hero_x"),
      sim.var("_hero_y")))
x0 = sim.var("_hero_x")
sim.hold(7, 0x02, 0.4)                  # O esquerda
check("O anda para a esquerda na margem",
      sim.var("_hero_x") <= x0 - 6,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
x0 = sim.var("_hero_x")
sim.hold(0, 0x04, 0.4)                  # P direita
check("P anda para a direita na margem",
      sim.var("_hero_x") >= x0 + 6,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
check("termometro caindo", sim.var("_temp_left") < temp0,
      "temp %d -> %d" % (temp0, sim.var("_temp_left")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: previa de jogo (iglu parcial, 2a fileira)
simp = start_keyboard()
poke_hold(simp, {"_blocks_mask": 0x0AAA, "_igloo_blocks": 8,
                 "_hero_x": 50, "_hero_y": 72, "_grounded_row": 1,
                 "_temp_left": 64, "_score": 1230}, 0.4)
simp.run(0.6)
best = (simp.colors()[3],
        bytes(simp.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
check("previa: cena CG6 completa (4 cores presentes)",
      all(c > 300 for c in simp.colors()), str(simp.colors()))

# ---------- cenario 3: peixe recolhido (pontos)
sim3 = start_keyboard()
for _ in range(40):                     # espera o peixe pular
    if sim3.var("_fish_active"):
        break
    sim3.run(0.2)


def onto_fish(s):
    s.poke("_hero_x", s.var("_fish_x"))
    s.poke("_hero_y", s.var("_fish_y"))
    s.poke("_grounded_row", -2)


sim3.run(0.4, sample=onto_fish)
check("recolhe peixe e pontua (+100)",
      sim3.var("_fish_caught") >= 1 and sim3.varu("_score") >= 100,
      "peixes=%d pontos=%d" % (sim3.var("_fish_caught"),
      sim3.varu("_score")))

# ---------- cenario 4: ave empurra
sim4 = start_keyboard()
for _ in range(60):                     # espera a ave cruzar
    if 20 < sim4.var("_bird_x") < 100:
        break
    sim4.run(0.2)


def onto_bird(s):
    s.poke("_hero_x", s.var("_bird_x"))
    s.poke("_hero_y", s.var("_bird_y"))
    s.poke("_grounded_row", -2)


sim4.run(0.4, sample=onto_bird)
check("ave empurra o esquimo", sim4.var("_pushes_count") >= 1,
      "empurroes=%d" % sim4.var("_pushes_count"))

# ---------- cenario 5: caranguejo mata e renasce
sim5 = start_keyboard()


def onto_crab(s):
    s.poke("_hero_x", s.var("_crab_x"))
    s.poke("_hero_y", s.var("_crab_y"))
    s.poke("_grounded_row", -2)


sim5.run(0.5, sample=onto_crab)
sim5.run(2.5)
check("caranguejo tira vida e esquimo renasce na margem",
      sim5.var("_lives") == 2 and sim5.var("_deaths_count") >= 1
      and sim5.var("_grounded_row") == -1,
      "vidas=%d mortes=%d fileira=%d" % (sim5.var("_lives"),
      sim5.var("_deaths_count"), sim5.var("_grounded_row")))

# ---------- cenario 6: termometro zerado congela
sim6 = start_keyboard()
poke_hold(sim6, {"_temp_left": 1}, 0.8)
sim6.run(2.5)
check("congelar tira vida e termometro reinicia",
      sim6.var("_lives") == 2 and sim6.var("_temp_left") > 30,
      "vidas=%d temp=%d" % (sim6.var("_lives"),
      sim6.var("_temp_left")))

# ---------- cenario 7: iglu completo, entrar, bonus, fase 2
sim7 = start_keyboard()
score0 = sim7.varu("_score")
poke_hold(sim7, {"_igloo_blocks": 12, "_blocks_mask": 0x0FFF,
                 "_hero_x": 103, "_hero_y": 26,
                 "_grounded_row": -1}, 0.4)
sim7.run(3.0)
check("entrar no iglu completo avanca p/ fase 2 com bonus",
      sim7.var("_level") == 2 and sim7.var("_igloo_blocks") == 0
      and sim7.varu("_score") >= score0 + 500
      and sim7.var("_lives") == 3,
      "fase=%d iglu=%d pontos=%d" % (sim7.var("_level"),
      sim7.var("_igloo_blocks"), sim7.varu("_score")))

# ---------- cenario 8: fogo do joystick comeca (modo joystick)
sim8 = Sim()
sim8.run(2)
sim8.press(1, 0x20)                     # fogo / tecla 9
sim8.run(0.5)
check("fogo comeca no modo joystick",
      sim8.var("_control_joystick_mode") == 1
      and sim8.var("_lives") == 3 and sim8.var("_level") == 1)
sim8.press(1, 0x04)               # joystick baixo (bit Q)
sim8.run(0.9)
check("joystick baixo salta p/ 1a fileira e pisa bloco",
      sim8.var("_grounded_row") == 0
      and sim8.var("_igloo_blocks") >= 1,
      "fileira=%d iglu=%d" % (sim8.var("_grounded_row"),
      sim8.var("_igloo_blocks")))
x0 = sim8.var("_hero_x")
sim8.hold(1, 0x10, 0.4)                 # joystick direita
check("joystick direita anda sobre o bloco",
      sim8.var("_hero_x") >= x0 + 6,
      "hero_x %d -> %d" % (x0, sim8.var("_hero_x")))
poke_hold(sim8, {"_hero_x": 20, "_hero_y": 48,
                 "_grounded_row": 0}, 0.2)
jumps0 = sim8.var("_jumps_count")
sim8.press(1, 0x02)               # joystick cima pula
sim8.run(1.0)
check("joystick cima pula de volta a margem",
      sim8.var("_jumps_count") > jumps0
      and sim8.var("_grounded_row") == -1,
      "pulos=%d fileira=%d" % (sim8.var("_jumps_count"),
      sim8.var("_grounded_row")))
check("nao travou (halted=False)", not sim8.m.halted)

# ---------- cenario 9: ultima vida na agua -> fim -> titulo
sim9 = start_keyboard()
sim9.poke("_lives", 1)
poke_hold(sim9, {"_hero_x": 50, "_hero_y": 150,
                 "_grounded_row": -2}, 0.5)
sim9.run(3.0)
check("cair na agua com 1 vida encerra o jogo",
      sim9.var("_lives") == 0 and sim9.var("_deaths_count") >= 1,
      "vidas=%d mortes=%d" % (sim9.var("_lives"),
      sim9.var("_deaths_count")))
sim9.press(5, 0x02)                     # M volta ao titulo
sim9.run(1.0)
check("fogo/M no fim de jogo volta ao titulo",
      sim9.var("_hero_x") == 16 and sim9.var("_igloo_blocks") == 8,
      "hero_x=%d iglu=%d" % (sim9.var("_hero_x"),
      sim9.var("_igloo_blocks")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

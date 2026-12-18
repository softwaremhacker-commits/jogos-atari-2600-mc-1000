#!/usr/bin/env python3
"""Smoke test do binario do JUNGLE HUNT num emulador Z80 generico.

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

Cenarios:
  1. titulo -> M comeca (teclado): balanco no cipo, pulo na
     janela agarra o proximo cipo e pontua; pulo fora da janela
     cai e perde vida.
  2. rio (poke de fase): nadar cima/baixo, ar acabando e
     renovando na superficie, crocodilo surge e morre na faca,
     travessia avanca para a encosta.
  3. encosta: Q pula, P corre, pedra rola e e saltada sem
     perder vida; subida avanca para os canibais.
  4. canibais: clareira com panela (previa), correr e resgatar
     com bonus de tempo, subindo ao nivel 2 e voltando aos cipos.
  5. fogo do joystick comeca (modo joystick) e pula do cipo.
  6. relogio zerado tira a ultima vida, fim de jogo, volta ao
     titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "jungle-hunt"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/jungle-hunt-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_score", "_lives", "_phase",
             "_level", "_time_sec", "_progress", "_goal",
             "_vines_grabbed", "_crocs_killed", "_rocks_dodged",
             "_rescues", "_deaths", "_air", "_swing_phase",
             "_entity_count", "_ent0_x", "_ent0_y", "_ent0_type",
             "_jumps_count", "_knife_count",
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
    sim.run(4)                          # desenho do titulo e lento
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(2.0)                        # banner da fase 1
    return sim


# ---------- cenario 1: titulo e cipos (teclado) ----------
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
check("titulo desenhado (ceu azul, selva verde, titulo amarelo)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 1800
      and sim.colors()[1] > 500 and sim.colors()[3] > 100,
      str(sim.colors()))
save_images(sim, "/tmp/jungle-hunt-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(2.0)                            # banner CIPOS
check("M comeca no teclado: fase cipos, nivel 1, 3 vidas, relogio",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_phase") == 0 and sim.var("_level") == 1
      and sim.var("_lives") == 3 and sim.var("_goal") == 6
      and 100 <= sim.var("_time_sec") <= 120,
      "fase=%d nivel=%d vidas=%d tempo=%d" % (sim.var("_phase"),
      sim.var("_level"), sim.var("_lives"), sim.var("_time_sec")))
xs = set()
for _ in range(30):
    sim.run(0.1)
    xs.add(sim.var("_hero_x"))
check("heroi balanca no cipo (x varia)", len(xs) >= 6, str(sorted(xs)))
sim.poke("_swing_phase", 12)            # balanco a frente, janela boa
sim.press(5, 0x02, 0.2)                 # M pula para o proximo cipo
sim.run(1.2)
check("pulo na janela agarra o proximo cipo e pontua",
      sim.var("_vines_grabbed") >= 1 and sim.varu("_score") >= 100,
      "cipos=%d pontos=%d" % (sim.var("_vines_grabbed"),
      sim.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.varu("_score") // 100),
      "MC_SCOREA=%d" % sim.m.memory[0x0123])
sim.poke("_swing_phase", 44)            # balanco atras: janela ruim
sim.press(5, 0x02, 0.2)
sim.run(3.5)                            # queda, morte, banner
check("pulo fora da janela cai e perde uma vida",
      sim.var("_deaths") == 1 and sim.var("_lives") == 2
      and sim.var("_phase") == 0,
      "mortes=%d vidas=%d" % (sim.var("_deaths"), sim.var("_lives")))

# ---------- cenario 2: rio dos crocodilos ----------
sim.poke("_phase", 1)
sim.run(3.5)                            # banner RIO
check("fase do rio: ar cheio, meta de travessia",
      sim.var("_phase") == 1 and sim.var("_air") > 80
      and sim.var("_goal") == 420,
      "ar=%d meta=%d" % (sim.var("_air"), sim.var("_goal")))
y0 = sim.var("_hero_y")
sim.hold(1, 0x01, 0.5)                  # A nada para baixo
check("A nada para baixo", sim.var("_hero_y") >= y0 + 8,
      "y %d -> %d" % (y0, sim.var("_hero_y")))
y0 = sim.var("_hero_y")
sim.hold(1, 0x02, 0.5)                  # I nada para cima
check("I nada para cima (sem virar faca)",
      sim.var("_hero_y") <= y0 - 8 and sim.var("_knife_count") == 0,
      "y %d -> %d" % (y0, sim.var("_hero_y")))
sim.poke("_hero_x", 2)
sim.poke("_hero_y", 100)
sim.poke("_air", 80)
sim.run(1.5)
air_under = sim.var("_air")
check("ar acaba debaixo d'agua", air_under < 80,
      "ar 80 -> %d" % air_under)
sim.poke("_hero_y", 44)                 # superficie
sim.run(1.0)
check("superficie renova o ar", sim.var("_air") > air_under,
      "ar %d -> %d" % (air_under, sim.var("_air")))
for _ in range(60):                     # espera crocodilo
    if sim.var("_ent0_type") == 1:
        break
    sim.run(0.25)
check("crocodilo surge nadando no rio", sim.var("_ent0_type") == 1,
      "ent0 tipo=%d x=%d y=%d" % (sim.var("_ent0_type"),
      sim.var("_ent0_x"), sim.var("_ent0_y")))


def align_croc(s):
    if s.var("_ent0_type") == 1:
        s.poke("_hero_x", max(2, s.var("_ent0_x") - 20))
        s.poke("_hero_y", s.var("_ent0_y"))
        s.poke("_air", 100)


score0 = sim.varu("_score")
for _ in range(8):
    if sim.var("_crocs_killed") > 0:
        break
    sim.pressed[5] = 0x02               # M = faca
    sim.run(0.25, sample=align_croc)
    sim.pressed[5] = 0
    sim.run(0.35, sample=align_croc)
check("faca mata o crocodilo e pontua",
      sim.var("_crocs_killed") >= 1 and sim.var("_knife_count") >= 1
      and sim.varu("_score") > score0,
      "crocs=%d facadas=%d pontos=%d" % (sim.var("_crocs_killed"),
      sim.var("_knife_count"), sim.varu("_score")))
sim.poke("_hero_y", 44)
sim.poke("_progress", 419)              # fim da travessia
sim.run(2.5)
check("travessia completa avanca para a encosta",
      sim.var("_phase") == 2, "fase=%d" % sim.var("_phase"))

# ---------- cenario 3: encosta das pedras ----------
y0 = sim.var("_hero_y")
sim.pressed[1] = 0x04                   # Q pula (teclado)
ymin = y0
for _ in range(16):
    sim.run(0.05)
    ymin = min(ymin, sim.var("_hero_y"))
sim.pressed[1] = 0
sim.run(0.8)
check("Q pula na encosta", ymin <= y0 - 14 and sim.var("_jumps_count") >= 1,
      "y %d -> min %d" % (y0, ymin))
x0 = sim.var("_hero_x")
sim.hold(0, 0x04, 0.5)                  # P corre para a direita
check("P corre encosta acima", sim.var("_hero_x") >= x0 + 8,
      "x %d -> %d" % (x0, sim.var("_hero_x")))
sim.poke("_hero_x", 20)
for _ in range(80):                     # espera pedra rolar
    if sim.var("_ent0_type") == 2:
        break
    sim.run(0.2)
check("pedra rola encosta abaixo", sim.var("_ent0_type") == 2,
      "ent0 tipo=%d x=%d" % (sim.var("_ent0_type"), sim.var("_ent0_x")))
lives0 = sim.var("_lives")
for _ in range(120):                    # pula quando a pedra chega
    if sim.var("_rocks_dodged") > 0 or sim.var("_lives") < lives0:
        break
    dx = sim.var("_ent0_x") - sim.var("_hero_x")
    if 0 < dx <= 22:
        sim.pressed[1] = 0x04
        sim.run(0.15)
        sim.pressed[1] = 0
    sim.run(0.03)
sim.run(1.0)
check("pulo sobre a pedra conta e pontua, sem perder vida",
      sim.var("_rocks_dodged") >= 1 and sim.var("_lives") == lives0,
      "pedras=%d vidas=%d" % (sim.var("_rocks_dodged"),
      sim.var("_lives")))
sim.poke("_progress", 519)
sim.run(2.5)
check("subida completa avanca para os canibais",
      sim.var("_phase") == 3 and sim.var("_entity_count") >= 2,
      "fase=%d canibais=%d" % (sim.var("_phase"),
      sim.var("_entity_count")))

# ---------- cenario 4: canibais e resgate ----------
best = None
for _ in range(40):                     # previa com heroi visivel
    sim.run(0.1)
    hero_yellow = sum(1 for yy in range(145, 164) for xx in range(0, 40)
                      if sim.pixel(xx, yy) == 1)
    if hero_yellow > 10:
        best = bytes(sim.m.memory[0x8000:0x8000 + 6144])
        break
check("clareira desenhada (panela vermelha, heroi amarelo)",
      best is not None and sim.colors()[3] > 200, str(sim.colors()))


class Snap:
    def pixel(self, x, y):
        b = best[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


if best is not None:
    save_images(Snap(), PPM)
else:
    save_images(sim, PPM)
print("preview.png atualizado")
x0 = sim.var("_hero_x")
sim.hold(0, 0x04, 0.4)                  # P corre p/ a panela
check("P corre na clareira", sim.var("_hero_x") > x0,
      "x %d -> %d" % (x0, sim.var("_hero_x")))
score0 = sim.varu("_score")
time0 = sim.var("_time_sec")
sim.poke("_hero_x", 97)                 # chega a panela
sim.run(4.0)                            # resgate + banner do ciclo
check("resgate pontua com bonus de tempo e sobe o nivel",
      sim.var("_rescues") == 1 and sim.var("_level") == 2
      and sim.var("_phase") == 0
      and sim.varu("_score") >= score0 + 500,
      "resgates=%d nivel=%d fase=%d pontos %d -> %d tempo=%d"
      % (sim.var("_rescues"), sim.var("_level"), sim.var("_phase"),
      score0, sim.varu("_score"), time0))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 5: fogo do joystick comeca ----------
sim4 = Sim()
sim4.run(4)
sim4.press(1, 0x20)                     # fogo / tecla 9
sim4.run(3.0)
check("fogo comeca no modo joystick, fase dos cipos",
      sim4.var("_control_joystick_mode") == 1
      and sim4.var("_phase") == 0 and sim4.var("_lives") == 3)
sim4.poke("_swing_phase", 12)
sim4.press(1, 0x20, 0.2)                # fogo pula do cipo
sim4.run(2.0)
check("fogo do joystick pula e agarra o proximo cipo",
      sim4.var("_vines_grabbed") >= 1,
      "cipos=%d" % sim4.var("_vines_grabbed"))
check("nao travou (halted=False)", not sim4.m.halted)

# ---------- cenario 6: tempo acaba, fim de jogo, volta ao titulo
sim5 = start_keyboard()
sim5.poke("_lives", 1)
sim5.poke("_time_sec", 1)
for _ in range(40):
    if sim5.var("_lives") == 0:
        break
    sim5.run(0.5)
check("relogio zerado tira a ultima vida",
      sim5.var("_lives") == 0, "vidas=%d" % sim5.var("_lives"))
for _ in range(40):                     # animacao + tela de fim
    if sim5.pixel(14, 56) == 0:
        break
    sim5.run(0.25)
check("fim de jogo desenhado (caixa verde)",
      sim5.pixel(14, 56) == 0 and sim5.pixel(64, 60) == 2,
      str(sim5.colors()))
sim5.press(5, 0x02)                     # M volta ao titulo
sim5.run(3.5)
check("fogo volta ao titulo",
      sim5.var("_phase") == 0 and sim5.colors()[2] > 8000,
      "fase=%d" % sim5.var("_phase"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

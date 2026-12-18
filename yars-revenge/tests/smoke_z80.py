#!/usr/bin/env python3
"""Smoke test do binario do YARS' REVENGE num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado), voa nos 4 sentidos, tiro
     normal corroi uma celula do escudo e pontua.
  2. zona neutra: nao atira e o tiro guiado nao mata la dentro.
  3. comer celula carrega o Zorlon; Zorlon mata o Qotile e
     avanca a fase; em outra maquina, o Zorlon mata o proprio
     Yar que ficou na linha.
  4. redemoinho: aviso, voo em direcao ao Yar e morte no choque.
  5. fogo do joystick comeca (modo joystick): 4 direcoes e tiro.
  6. tiro guiado mata fora da zona neutra; vida extra aos
     10.000; fim de jogo e volta ao titulo/nova partida.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "yars"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/yars-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_yar_x", "_yar_y", "_score", "_lives", "_level",
             "_shield_cells_left", "_zorlon_ready", "_zorlon_on",
             "_guided_on", "_guided_x", "_guided_y",
             "_swirl_state", "_swirl_timer", "_swirl_x",
             "_shots_fired", "_cells_eaten", "_cells_shot",
             "_qotile_kills", "_deaths", "_in_neutral",
             "_control_joystick_mode", "_ticks"):
    if name not in symbols:
        print("SMOKE TEST: FALHOU (sem simbolo", name,
              "no .map; rode ./build.sh)")
        sys.exit(1)


class Sim:
    def __init__(self):
        self.m = z80.Z80Machine()
        self.m.set_memory_block(0x0100, open(BIN, "rb").read())
        self.m.set_memory_block(0x0038,
                                bytes([0xC3, 0x3B, 0x00, 0xED, 0x4D]))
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
    palette = [(0, 200, 0), (240, 220, 0), (0, 60, 220),
               (220, 30, 30)]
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


class Snap:
    def __init__(self, vram):
        self.vram = vram

    def pixel(self, x, y):
        b = self.vram[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


def best_frame(sim, score_fn, frames=30):
    best = (-1, None)
    for _ in range(frames):
        sim.run(0.02)
        value = score_fn(sim)
        if value > best[0]:
            best = (value, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    return Snap(best[1])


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


# ---------- cenario 1: titulo, M comeca, voar e atirar no escudo
sim = Sim()
sim.run(2)
check("video CG6 (porta 0x80=0x98)", sim.video_mode == 0x98,
      hex(sim.video_mode or 0))
check("reg7 configurado no titulo (IOA saida, IOB entrada)",
      (sim.ay_regs[7] & 0xC0) == 0x40, hex(sim.ay_regs[7]))
check("sem violacao de direcao do AY",
      sim.direction_violations == 0, str(sim.direction_violations))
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
check("titulo desenhado (fundo azul, zona verde, escudo vermelho)",
      sim.colors()[2] > 15000 and sim.colors()[0] > 500
      and sim.colors()[3] > 1500, str(sim.colors()))
save_images(best_frame(sim, lambda s: s.colors()[1]),
            "/tmp/yars-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: 3 vidas, fase 1, escudo cheio",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_lives") == 3 and sim.var("_level") == 1
      and sim.varu("_score") == 0
      and sim.var("_shield_cells_left") == 84,
      "vidas=%d fase=%d celulas=%d" % (sim.var("_lives"),
      sim.var("_level"), sim.var("_shield_cells_left")))
x0, y0 = sim.var("_yar_x"), sim.var("_yar_y")
sim.hold(0, 0x04, 0.4)                  # P direita
check("P voa para a direita", sim.var("_yar_x") >= x0 + 12,
      "yar_x %d -> %d" % (x0, sim.var("_yar_x")))
sim.hold(7, 0x02, 0.3)                  # O esquerda
check("O voa para a esquerda", sim.var("_yar_x") <= x0 + 12,
      "yar_x -> %d" % sim.var("_yar_x"))
sim.hold(1, 0x04, 0.4)                  # Q sobe (modo teclado)
check("Q sobe no modo teclado", sim.var("_yar_y") <= y0 - 12,
      "yar_y %d -> %d" % (y0, sim.var("_yar_y")))
sim.hold(1, 0x01, 0.4)                  # A desce
check("A desce", sim.var("_yar_y") >= y0 - 6,
      "yar_y -> %d" % sim.var("_yar_y"))
poke_hold(sim, {"_yar_x": 20, "_yar_y": 93}, 0.2)
sim.press(5, 0x02, 0.2)                 # M atira
sim.run(1.2)
check("tiro normal corroi celula do escudo e pontua 70",
      sim.var("_shots_fired") >= 1 and sim.var("_cells_shot") >= 1
      and sim.varu("_score") >= 70
      and sim.var("_shield_cells_left") < 84,
      "tiros=%d celulas=%d pontos=%d" % (sim.var("_shots_fired"),
      sim.var("_cells_shot"), sim.varu("_score")))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))

# previa de jogo: Yar a esquerda, tiro guiado a caminho, Zorlon
# carregado no HUD
simp = start_keyboard()
poke_hold(simp, {"_yar_x": 22, "_yar_y": 66, "_zorlon_ready": 1},
          0.2)
simp.run(3.6)
save_images(best_frame(simp, lambda s: s.colors()[3], 20), PPM)
print("preview.png atualizado (guiado=%d)" % simp.var("_guided_on"))

# ---------- cenario 2: zona neutra protege e impede atirar
sim2 = start_keyboard()
poke_hold(sim2, {"_yar_x": 47, "_yar_y": 93}, 0.3)
check("Yar dentro da zona neutra", sim2.var("_in_neutral") == 1,
      "yar_x=%d" % sim2.var("_yar_x"))
sim2.press(5, 0x02, 0.2)                # M tenta atirar
check("na zona neutra nao atira", sim2.var("_shots_fired") == 0,
      "tiros=%d" % sim2.var("_shots_fired"))
poke_hold(sim2, {"_yar_x": 47, "_yar_y": 93, "_guided_on": 1,
                 "_guided_x": 48, "_guided_y": 95}, 1.2)
check("tiro guiado nao mata na zona neutra",
      sim2.var("_lives") == 3 and sim2.var("_deaths") == 0,
      "vidas=%d mortes=%d" % (sim2.var("_lives"),
      sim2.var("_deaths")))

# ---------- cenario 3: comer, Zorlon mata Qotile / mata o Yar
sim3 = start_keyboard()
poke_hold(sim3, {"_yar_x": 80, "_yar_y": 93}, 0.5)
check("encostar no escudo come celula e carrega o Zorlon",
      sim3.var("_cells_eaten") >= 1
      and sim3.var("_zorlon_ready") == 1
      and sim3.varu("_score") >= 100,
      "comidas=%d zorlon=%d pontos=%d" % (sim3.var("_cells_eaten"),
      sim3.var("_zorlon_ready"), sim3.varu("_score")))
poke_hold(sim3, {"_yar_x": 20, "_yar_y": 93}, 0.2)
sim3.pressed[5] = 0x02                  # M dispara o Zorlon
sim3.run(0.1)
sim3.pressed[5] = 0
poke_hold(sim3, {"_yar_x": 47, "_yar_y": 36}, 0.3)  # sai da linha e se refugia na zona neutra
sim3.run(4.0)
check("Zorlon atravessa o escudo, mata o Qotile e avanca a fase",
      sim3.var("_qotile_kills") == 1 and sim3.var("_level") == 2
      and sim3.varu("_score") >= 1100
      and sim3.var("_shield_cells_left") > 60,
      "mortes_qotile=%d fase=%d pontos=%d celulas=%d" % (
      sim3.var("_qotile_kills"), sim3.var("_level"),
      sim3.varu("_score"), sim3.var("_shield_cells_left")))

sim3b = start_keyboard()
poke_hold(sim3b, {"_yar_x": 80, "_yar_y": 93}, 0.5)
poke_hold(sim3b, {"_yar_x": 20, "_yar_y": 93}, 0.2)
sim3b.press(5, 0x02, 0.15)              # Zorlon...
sim3b.run(1.5)                          # ...e o Yar fica na linha
check("Zorlon tambem mata o Yar que nao saiu da linha",
      sim3b.var("_deaths") >= 1 and sim3b.var("_lives") == 2,
      "mortes=%d vidas=%d" % (sim3b.var("_deaths"),
      sim3b.var("_lives")))

# ---------- cenario 4: redemoinho (aviso, voo, choque)
sim4 = start_keyboard()
sim4.poke("_swirl_timer", 1)
sim4.run(0.4)
check("redemoinho entra em aviso", sim4.var("_swirl_state") == 1,
      "estado=%d" % sim4.var("_swirl_state"))
sim4.run(2.0)
check("redemoinho voa em direcao ao Yar",
      sim4.var("_swirl_state") == 2 and sim4.var("_swirl_x") < 100,
      "estado=%d swirl_x=%d" % (sim4.var("_swirl_state"),
      sim4.var("_swirl_x")))


def chase_swirl(s):
    if s.var("_swirl_state") == 2 and s.var("_swirl_x") > 64:
        s.poke("_yar_x", s.var("_swirl_x"))
        s.poke("_yar_y", s.var("_swirl_y"))
    s.poke("_guided_on", 0)


sim4.run(1.5, sample=chase_swirl)
check("choque com o redemoinho perde vida",
      sim4.var("_deaths") >= 1 and sim4.var("_lives") == 2,
      "mortes=%d vidas=%d" % (sim4.var("_deaths"),
      sim4.var("_lives")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(2)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_lives") == 3 and sim5.var("_level") == 1)
x0, y0 = sim5.var("_yar_x"), sim5.var("_yar_y")
sim5.hold(1, 0x10, 0.4)                 # joystick direita
check("joystick direita voa", sim5.var("_yar_x") >= x0 + 12,
      "yar_x %d -> %d" % (x0, sim5.var("_yar_x")))
sim5.hold(1, 0x02, 0.3)                 # joystick cima
check("joystick cima voa", sim5.var("_yar_y") <= y0 - 8,
      "yar_y %d -> %d" % (y0, sim5.var("_yar_y")))
sim5.hold(1, 0x04, 0.3)                 # joystick baixo (bit Q)
check("joystick baixo (bit Q) desce no modo joystick",
      sim5.var("_yar_y") >= y0 - 4,
      "yar_y -> %d" % sim5.var("_yar_y"))
sim5.hold(1, 0x08, 0.2)                 # joystick esquerda
sim5.press(1, 0x20, 0.2)                # fogo atira
check("joystick esquerda + fogo atira",
      sim5.var("_yar_x") <= x0 + 16
      and sim5.var("_shots_fired") >= 1,
      "yar_x=%d tiros=%d" % (sim5.var("_yar_x"),
      sim5.var("_shots_fired")))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: guiado mata fora da zona, vida extra,
# fim de jogo e nova partida
sim6 = start_keyboard()
sim6.run(1.8)                           # invulnerabilidade acaba
poke_hold(sim6, {"_guided_on": 1, "_guided_x": 10,
                 "_guided_y": 95}, 0.8)
check("tiro guiado mata fora da zona neutra",
      sim6.var("_deaths") >= 1 and sim6.var("_lives") == 2,
      "mortes=%d vidas=%d" % (sim6.var("_deaths"),
      sim6.var("_lives")))

sim7 = start_keyboard()
sim7.poke("_score", 9950)
poke_hold(sim7, {"_yar_x": 80, "_yar_y": 93}, 0.5)
check("vida extra ao passar de 10.000 pontos",
      sim7.varu("_score") >= 10000 and sim7.var("_lives") == 4,
      "pontos=%d vidas=%d" % (sim7.varu("_score"),
      sim7.var("_lives")))
check("placar espelhado em MC_SCOREA (pontos/100)",
      sim7.m.memory[0x0123] == min(255, sim7.varu("_score") // 100),
      "MC_SCOREA=%d" % sim7.m.memory[0x0123])

sim8 = start_keyboard()
sim8.poke("_lives", 1)
sim8.run(1.8)
poke_hold(sim8, {"_guided_on": 1, "_guided_x": 10,
                 "_guided_y": 95}, 0.8)
sim8.run(2.0)                           # explosao -> fim de jogo
check("ultima vida: fim de jogo", sim8.var("_lives") == 0
      and sim8.var("_deaths") >= 1,
      "vidas=%d mortes=%d" % (sim8.var("_lives"),
      sim8.var("_deaths")))
sim8.press(5, 0x02)                     # M volta ao titulo
sim8.run(0.5)
sim8.press(5, 0x02)                     # M comeca de novo
sim8.run(0.5)
check("nova partida depois do fim de jogo",
      sim8.var("_lives") == 3 and sim8.varu("_score") == 0
      and sim8.var("_level") == 1,
      "vidas=%d pontos=%d fase=%d" % (sim8.var("_lives"),
      sim8.varu("_score"), sim8.var("_level")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Smoke test do binario do FRANKENSTEIN'S MONSTER MC-1000
(conjunto MC 1000 Software) num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra
em 0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e
confere a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao
lidas da memoria pelos enderecos do .map do build (-m).

A simulacao do AY impoe a direcao do registrador 7, comecando
de proposito com reg7=0xFF (IOA entrada, IOB saida): o latch
de linha (reg 14) so e aceito com IOA saida e a leitura da
matriz (reg 15) so devolve dados com IOB entrada. Se o jogo
nao reescrever o reg7 a cada varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): pegar pedra na pilha,
     correr carregando, pular, morcego voa, subir escada
     carregando a pedra.
  2. depositar pedras na parede do topo; a sexta completa a
     parede, soma bonus e avanca a rodada.
  3. poco de acido mata.
  4. fantasma mata.
  5. relogio do monstro: metade do tempo = 50% e estagio de
     libertacao; tempo esgotado solta o monstro, perde vida,
     relogio zera e a parede fica.
  6. fogo do joystick comeca (modo joystick): direita, cima
     pula, baixo desce escada.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "frankensteins-monster"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/frankensteins-monster-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_hero_floor", "_hero_state",
             "_level", "_lives", "_score", "_carrying",
             "_stones_placed", "_monster_frames",
             "_monster_total", "_monster_percent",
             "_enemies_active", "_bat_x", "_ghost_x",
             "_jumps_count", "_rounds_won", "_deaths_count",
             "_last_death_cause", "_control_joystick_mode",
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


# ---------- cenario 1: titulo, M comeca, pedra, correr, pular, escada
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
check("tela de titulo desenhada (plataformas vermelhas + fundo azul"
      " + monstro verde)",
      sim.colors()[3] > 1200 and sim.colors()[2] > 6000
      and sim.colors()[0] > 200,
      str(sim.colors()))
save_images(sim, "/tmp/frankensteins-monster-title.ppm",
            "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: nivel 1, 3 vidas, sem pedra,"
      " parede vazia, relogio de 90 s, 3 inimigos",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_lives") == 3
      and sim.var("_carrying") == 0
      and sim.var("_stones_placed") == 0
      and sim.var("_monster_total") == 2700
      and sim.var("_enemies_active") == 3,
      "nivel=%d vidas=%d total=%d inimigos=%d" % (
          sim.var("_level"), sim.var("_lives"),
          sim.var("_monster_total"), sim.var("_enemies_active")))
check("castelo CG6 desenhado (azul + vermelho + amarelo + verde)",
      sim.colors()[2] > 6000 and sim.colors()[3] > 1200
      and sim.colors()[1] > 500 and sim.colors()[0] > 200,
      str(sim.colors()))
sim.hold(7, 0x02, 0.7)                  # O ate a pilha de pedras
sim.run(0.2)
check("pega uma pedra na pilha do nivel inferior",
      sim.var("_carrying") == 1 and sim.varu("_score") >= 50,
      "carregando=%d pontos=%d" % (sim.var("_carrying"),
                                   sim.varu("_score")))
x0 = sim.var("_hero_x")
bat0 = sim.var("_bat_x")
sim.hold(0, 0x04, 0.9)                  # P corre carregando
check("P corre para a direita carregando a pedra",
      sim.var("_hero_x") >= x0 + 10 and sim.var("_carrying") == 1,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
check("morcego voa pelo castelo",
      sim.var("_bat_x") != bat0,
      "bat_x %d -> %d" % (bat0, sim.var("_bat_x")))

# previa de jogo: heroi carregando pedra, inimigos e monstro na tela
best = (0, None)
for _ in range(140):
    sim.run(0.05)
    score_img = sim.colors()[0] + sim.colors()[3]
    if 35 < sim.var("_bat_x") < 72 and sim.var("_ghost_x") > 55 \
            and score_img > best[0]:
        best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

y_ground = sim.var("_hero_y")
jumps0 = sim.var("_jumps_count")
min_y = [y_ground]
sim.pressed[1] = 0x04                   # Q pula (modo teclado)
sim.run(0.5, sample=lambda s: min_y.__setitem__(
    0, min(min_y[0], s.var("_hero_y"))))
sim.pressed[1] = 0
sim.run(0.8)
check("Q pula sem cancelar (sobe e volta ao chao)",
      sim.var("_jumps_count") > jumps0 and min_y[0] <= y_ground - 8
      and sim.var("_hero_y") == y_ground,
      "hero_y %d -> min %d -> %d" % (y_ground, min_y[0],
                                     sim.var("_hero_y")))
poke_hold(sim, {"_hero_x": 100, "_hero_floor": 0,
                "_hero_state": 0}, 0.2)
sim.hold(1, 0x04, 2.4)                  # Q sobe a escada
sim.run(0.3)
check("Q sobe a escada carregando a pedra",
      sim.var("_hero_floor") >= 1 and sim.var("_carrying") == 1,
      "andar=%d hero_y=%d carregando=%d" % (
          sim.var("_hero_floor"), sim.var("_hero_y"),
          sim.var("_carrying")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: depositar pedras e completar a parede
sim2 = start_keyboard()
poke_hold(sim2, {"_stones_placed": 4, "_carrying": 1,
                 "_hero_x": 38, "_hero_floor": 4,
                 "_hero_state": 0}, 0.2)
sim2.hold(0, 0x04, 0.8)                 # P ate a parede
sim2.run(0.2)
check("deposita a pedra na parede do topo (+200)",
      sim2.var("_stones_placed") == 5
      and sim2.var("_carrying") == 0
      and sim2.varu("_score") >= 200,
      "pedras=%d pontos=%d" % (sim2.var("_stones_placed"),
                               sim2.varu("_score")))
poke_hold(sim2, {"_carrying": 1, "_hero_x": 38,
                 "_hero_floor": 4, "_hero_state": 0}, 0.2)
sim2.hold(0, 0x04, 0.8)                 # sexta pedra
sim2.run(4.0)
check("sexta pedra completa a parede: bonus, rodada 2, parede nova",
      sim2.var("_level") == 2 and sim2.var("_rounds_won") == 1
      and sim2.var("_stones_placed") == 0
      and sim2.varu("_score") >= 900,
      "nivel=%d vencidas=%d pedras=%d pontos=%d" % (
          sim2.var("_level"), sim2.var("_rounds_won"),
          sim2.var("_stones_placed"), sim2.varu("_score")))
check("rodada 2 mais rapida: relogio menor e 2o morcego",
      sim2.var("_monster_total") == 2400
      and sim2.var("_enemies_active") == 4,
      "total=%d inimigos=%d" % (sim2.var("_monster_total"),
                                sim2.var("_enemies_active")))

# ---------- cenario 3: poco de acido mata
sim3 = start_keyboard()
poke_hold(sim3, {"_hero_x": 62, "_hero_floor": 1,
                 "_hero_state": 0}, 0.4)
sim3.run(3.5)
check("poco de acido mata e renasce no nivel inferior",
      sim3.var("_lives") == 2 and sim3.var("_last_death_cause") == 2
      and sim3.var("_hero_floor") == 0,
      "vidas=%d causa=%d andar=%d" % (sim3.var("_lives"),
      sim3.var("_last_death_cause"), sim3.var("_hero_floor")))

# ---------- cenario 4: fantasma mata
sim4 = start_keyboard()
sim4.run(2.5)                           # invencibilidade inicial passa


def chase_ghost(s):
    s.poke("_hero_x", max(6, min(114, s.var("_ghost_x"))))
    s.poke("_hero_floor", 3)
    s.poke("_hero_state", 0)


sim4.run(0.6, sample=chase_ghost)
sim4.run(3.5)
check("encostar no fantasma mata",
      sim4.var("_lives") == 2 and sim4.var("_last_death_cause") == 1,
      "vidas=%d causa=%d" % (sim4.var("_lives"),
                             sim4.var("_last_death_cause")))

# ---------- cenario 5: relogio do monstro
sim5 = start_keyboard()
poke_hold(sim5, {"_stones_placed": 3, "_monster_frames": 1350}, 0.3)
check("metade do tempo: monstro 50% liberto",
      48 <= sim5.var("_monster_percent") <= 55,
      "percent=%d" % sim5.var("_monster_percent"))
poke_hold(sim5, {"_monster_frames": 2695}, 0.25)
sim5.run(4.0)
check("tempo esgotado solta o monstro: perde vida, relogio zera,"
      " parede fica",
      sim5.var("_lives") == 2 and sim5.var("_last_death_cause") == 3
      and sim5.var("_stones_placed") == 3
      and sim5.var("_monster_percent") < 10,
      "vidas=%d causa=%d pedras=%d percent=%d" % (
          sim5.var("_lives"), sim5.var("_last_death_cause"),
          sim5.var("_stones_placed"), sim5.var("_monster_percent")))

# ---------- cenario 6: fogo do joystick comeca (modo joystick)
sim6 = Sim()
sim6.run(2)
sim6.press(1, 0x20)                     # fogo / tecla 9
sim6.run(0.5)
check("fogo comeca no modo joystick",
      sim6.var("_control_joystick_mode") == 1
      and sim6.var("_lives") == 3 and sim6.var("_level") == 1)
x0 = sim6.var("_hero_x")
sim6.hold(1, 0x10, 0.8)                 # joystick direita
check("joystick direita corre", sim6.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim6.var("_hero_x")))
sim6.hold(1, 0x08, 0.4)                 # joystick esquerda
sim6.run(0.3)
jumps0 = sim6.var("_jumps_count")
sim6.press(1, 0x02, 0.2)                # joystick cima pula
sim6.run(0.8)
check("joystick cima pula", sim6.var("_jumps_count") > jumps0,
      "pulos=%d" % sim6.var("_jumps_count"))
poke_hold(sim6, {"_hero_x": 100, "_hero_floor": 1,
                 "_hero_state": 0}, 0.2)
sim6.hold(1, 0x04, 2.4)                 # joystick baixo (bit Q)
sim6.run(0.3)
check("joystick baixo desce a escada no modo joystick",
      sim6.var("_hero_floor") == 0,
      "andar=%d hero_y=%d" % (sim6.var("_hero_floor"),
                              sim6.var("_hero_y")))
check("nao travou (halted=False)", not sim6.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Smoke test do binario do PRESSURE COOKER num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): pedidos montados, esteiras
     com ingredientes, P anda, Q sobe de fileira, A desce.
  2. pegar ingrediente da esteira com fogo; colocar o certo no
     balcao pontua; o errado e recusado; estragado na lixeira
     pontua; completar o pedido entrega e sobe de fase.
  3. prazo vencido = falta; estragado caindo da esteira = -25.
  4. fogo do joystick comeca (modo joystick): direita anda,
     cima sobe de fileira, baixo (bit Q) desce.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "pressure"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/pressure-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_level", "_delivered", "_chef_x",
             "_chef_y", "_chef_row", "_carrying", "_carrying_spoiled",
             "_grab_count", "_place_count", "_trash_count",
             "_expired_count", "_ingredient_count", "_recipe",
             "_order_len", "_order_built", "_order_time",
             "_ing_on", "_ing_type", "_ing_spoiled", "_ing_belt",
             "_ing_x", "_control_joystick_mode", "_ticks"):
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


def byte(sim, name, idx):
    return sim.m.memory[symbols[name] + idx]


def poke_byte(sim, name, idx, value):
    sim.m.memory[symbols[name] + idx] = value & 0xFF


def word(sim, name, idx):
    addr = symbols[name] + idx * 2
    value = sim.m.memory[addr] | (sim.m.memory[addr + 1] << 8)
    return value - 0x10000 if value & 0x8000 else value


def poke_word(sim, name, idx, value):
    addr = symbols[name] + idx * 2
    sim.m.memory[addr] = value & 0xFF
    sim.m.memory[addr + 1] = (value >> 8) & 0xFF


ROW_Y = [24, 48, 72, 96, 152]


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


# ---------- cenario 1: titulo, M comeca, andar e trocar de fileira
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
check("tela de titulo desenhada (azul + verde + amarelo + vermelho)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 1000
      and sim.colors()[1] > 500 and sim.colors()[3] > 300,
      str(sim.colors()))
save_images(sim, "/tmp/pressure-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(1.0)
lens = [byte(sim, "_order_len", c) for c in range(3)]
check("M comeca no modo teclado: 3 faltas, fase 1, 0 pontos",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_lives") == 3 and sim.var("_level") == 1
      and sim.varu("_score") == 0,
      "faltas=%d fase=%d pontos=%d" % (sim.var("_lives"),
      sim.var("_level"), sim.varu("_score")))
check("3 pedidos montados (pao embaixo ... pao em cima)",
      all(4 <= n <= 7 for n in lens)
      and all(byte(sim, "_recipe", c * 7) == 0 for c in range(3))
      and all(byte(sim, "_recipe", c * 7 + lens[c] - 1) == 6
              for c in range(3)),
      "tamanhos=%s" % lens)
check("esteiras trazendo ingredientes",
      sim.var("_ingredient_count") >= 3,
      "ingredientes=%d" % sim.var("_ingredient_count"))
check("cozinha CG6 desenhada (4 cores presentes)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 2000
      and sim.colors()[1] > 500 and sim.colors()[3] > 500,
      str(sim.colors()))
x0 = sim.var("_chef_x")
sim.hold(0, 0x04, 0.8)                  # P direita
check("P anda para a direita", sim.var("_chef_x") >= x0 + 8,
      "chef_x %d -> %d" % (x0, sim.var("_chef_x")))
sim.run(0.3)
check("comeca na fileira dos balcoes", sim.var("_chef_row") == 4,
      "fileira=%d" % sim.var("_chef_row"))
sim.hold(1, 0x04, 0.6)                  # Q sobe (modo teclado)
sim.run(0.3)
check("Q sobe de fileira sem cancelar", sim.var("_chef_row") < 4,
      "fileira=%d chef_y=%d" % (sim.var("_chef_row"),
      sim.var("_chef_y")))
sim.hold(1, 0x01, 1.2)                  # A desce ate os balcoes
sim.run(0.3)
check("A desce de volta aos balcoes", sim.var("_chef_row") == 4,
      "fileira=%d" % sim.var("_chef_row"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: cozinheiro com pao na cabeca junto a uma esteira
sim.run(2.0)
poke_hold(sim, {"_chef_x": 56, "_chef_row": 2, "_chef_y": ROW_Y[2],
                "_carrying": 6, "_carrying_spoiled": 0}, 0.2)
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

# ---------- cenario 2: pegar, colocar, errar, lixeira, entregar
sim2 = start_keyboard()
sim2.run(2.0)
slot = next(i for i in range(16) if byte(sim2, "_ing_on", i))
belt = byte(sim2, "_ing_belt", slot)
ix = word(sim2, "_ing_x", slot) >> 4
ix = max(2, min(114, ix))
poke_hold(sim2, {"_chef_x": ix, "_chef_row": belt,
                 "_chef_y": ROW_Y[belt], "_carrying": -1}, 0.25)
sim2.press(5, 0x02, 0.2)                # M pega da esteira
check("fogo pega ingrediente da esteira",
      sim2.var("_carrying") >= 0 and sim2.var("_grab_count") >= 1,
      "carregando=%d pegadas=%d" % (sim2.var("_carrying"),
      sim2.var("_grab_count")))

built0 = byte(sim2, "_order_built", 0)
need = byte(sim2, "_recipe", built0)
sim2.poke("_carrying", need)
sim2.poke("_carrying_spoiled", 0)
poke_hold(sim2, {"_chef_x": 18, "_chef_row": 4, "_chef_y": ROW_Y[4],
                 "_carrying": need, "_carrying_spoiled": 0}, 0.25)
score0 = sim2.varu("_score")
sim2.press(5, 0x02, 0.2)                # M coloca no balcao 1
check("colocar o ingrediente certo pontua e monta a pilha",
      byte(sim2, "_order_built", 0) == built0 + 1
      and sim2.var("_carrying") == -1
      and sim2.varu("_score") == score0 + 10,
      "montados=%d pontos=%d" % (byte(sim2, "_order_built", 0),
      sim2.varu("_score")))

need = byte(sim2, "_recipe", byte(sim2, "_order_built", 0))
wrong = (need + 3) % 7
poke_hold(sim2, {"_chef_x": 18, "_chef_row": 4, "_chef_y": ROW_Y[4],
                 "_carrying": wrong, "_carrying_spoiled": 0}, 0.25)
place0 = sim2.var("_place_count")
sim2.press(5, 0x02, 0.2)
check("ingrediente errado e recusado no balcao",
      sim2.var("_carrying") == wrong
      and sim2.var("_place_count") == place0,
      "carregando=%d" % sim2.var("_carrying"))

poke_hold(sim2, {"_chef_x": 114, "_chef_row": 4, "_chef_y": ROW_Y[4],
                 "_carrying": wrong, "_carrying_spoiled": 1}, 0.25)
score0 = sim2.varu("_score")
sim2.press(5, 0x02, 0.2)                # M joga na lixeira
check("estragado na lixeira esvazia as maos e pontua +5",
      sim2.var("_carrying") == -1 and sim2.var("_trash_count") >= 1
      and sim2.varu("_score") == score0 + 5,
      "lixo=%d pontos=%d" % (sim2.var("_trash_count"),
      sim2.varu("_score")))

# completar o pedido do balcao 1 (4a entrega: sobe de fase)
ln = byte(sim2, "_order_len", 0)
poke_byte(sim2, "_order_built", 0, ln - 1)
sim2.poke("_delivered", 3)
poke_hold(sim2, {"_chef_x": 18, "_chef_row": 4, "_chef_y": ROW_Y[4],
                 "_carrying": 6, "_carrying_spoiled": 0}, 0.25)
score0 = sim2.varu("_score")
sim2.press(5, 0x02, 0.2)
sim2.run(0.3)
check("completar o pedido entrega com gorjeta e sobe de fase",
      sim2.var("_delivered") == 4 and sim2.var("_level") == 2
      and sim2.varu("_score") > score0 + 100
      and byte(sim2, "_order_built", 0) == 0,
      "entregues=%d fase=%d pontos %d -> %d" % (
      sim2.var("_delivered"), sim2.var("_level"), score0,
      sim2.varu("_score")))

# ---------- cenario 3: prazo vencido e estragado caindo
sim3 = start_keyboard()
poke_word(sim3, "_order_time", 1, 3)    # pedido 2 vencendo
sim3.run(0.6)
check("prazo vencido vira falta e novo pedido entra",
      sim3.var("_expired_count") >= 1 and sim3.var("_lives") == 2
      and word(sim3, "_order_time", 1) > 1000,
      "vencidos=%d faltas=%d" % (sim3.var("_expired_count"),
      sim3.var("_lives")))
sim3.poke("_score", 100)
poke_byte(sim3, "_ing_on", 0, 1)
poke_byte(sim3, "_ing_type", 0, 1)
poke_byte(sim3, "_ing_spoiled", 0, 1)
poke_byte(sim3, "_ing_belt", 0, 0)
poke_word(sim3, "_ing_x", 0, 127 * 16)  # na ponta da esteira 0
sim3.run(1.0)
check("estragado caindo da esteira tira 25 pontos",
      sim3.varu("_score") == 75,
      "pontos=%d" % sim3.varu("_score"))

# ---------- cenario 4: fogo do joystick comeca (modo joystick)
sim4 = Sim()
sim4.run(2)
sim4.press(1, 0x20)                     # fogo / tecla 9
sim4.run(0.5)
check("fogo comeca no modo joystick",
      sim4.var("_control_joystick_mode") == 1
      and sim4.var("_lives") == 3 and sim4.var("_level") == 1)
x0 = sim4.var("_chef_x")
sim4.hold(1, 0x10, 0.8)                 # joystick direita
check("joystick direita anda", sim4.var("_chef_x") >= x0 + 8,
      "chef_x %d -> %d" % (x0, sim4.var("_chef_x")))
sim4.run(0.3)
sim4.hold(1, 0x02, 0.6)                 # joystick cima
sim4.run(0.3)
check("joystick cima sobe de fileira", sim4.var("_chef_row") < 4,
      "fileira=%d" % sim4.var("_chef_row"))
sim4.hold(1, 0x04, 1.2)                 # joystick baixo (bit Q)
sim4.run(0.3)
check("joystick baixo desce aos balcoes no modo joystick",
      sim4.var("_chef_row") == 4, "fileira=%d" % sim4.var("_chef_row"))
check("nao travou (halted=False)", not sim4.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

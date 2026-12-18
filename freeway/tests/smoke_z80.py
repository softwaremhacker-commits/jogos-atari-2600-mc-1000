#!/usr/bin/env python3
"""Smoke test do binario do Freeway num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (ponto de entrada do modo gaming/TLOAD do z88dk), simula as
portas do AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz
e confere o que foi desenhado na VRAM (0x8000, modo CG6 128x192).
Variaveis do jogo (chick_y, difficulty_a) sao lidas da memoria
pelos enderecos do arquivo .map gerado pelo build (-m).

A simulacao do AY impoe a direcao das portas do registrador 7,
comecando de proposito com reg7=0xFF (IOA entrada, IOB saida):
o latch de linha (reg 14) so e aceito com IOA como saida
(bit6=1) e a leitura da matriz (reg 15) so devolve dados com
IOB como entrada (bit7=0). Se o jogo nao configurar o reg7 a
cada varredura, nenhuma tecla/joystick aparece -- era o bug da
v1, em que joystick E teclado (Q/A) estavam mortos.

Matriz simulada (bits ativos em 0, como no driver do MAME):
  Y1 (latch 0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
                   1/joy-dir=10 9/fogo=20
  Y0 (latch 0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (latch 0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo: O, P, Y, 1 trocam a dificuldade; M comeca no modo
     teclado: Q sobe sem cancelar (era o bug da v1), A desce fora
     da calcada, I sobe, A desce (chick_y lido da memoria).
  2. espaco comeca o jogo (modo teclado).
  3. fogo do joystick comeca no modo joystick: cima sobe e o
     bit Q/baixo desce.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "freeway"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/freeway-screen.ppm"

# enderecos das variaveis no .map do z88dk
symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_chick_y", "_difficulty_a", "_ticks"):
    if name not in symbols:
        print("SMOKE TEST: FALHOU (sem simbolo", name, "no .map; rode ./build.sh)")
        sys.exit(1)


class Sim:
    def __init__(self):
        self.m = z80.Z80Machine()
        self.m.set_memory_block(0x0100, open(BIN, "rb").read())
        # vetor IM1 como o BASIC deixaria: JP para um RETI em 0x003B.
        # O jogo deve sobrescrever o destino (0x0039) com a rotina dele.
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
                if self.ay_regs[7] & 0x40:      # IOA saida?
                    self.keylatch = value
                    self.latches_seen.add(value)
                else:
                    self.direction_violations += 1
            self.ay_regs[reg] = value

    def on_input(self, port):
        port &= 0xFF
        if port == 0x40:
            if self.ay_reg == 15:
                if self.ay_regs[7] & 0x80:      # IOB saida: nao le matriz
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
        # fatias de 1/368 s de CPU, disparando o interrupt do NE555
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

    def var(self, name):
        addr = symbols[name]
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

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


def save_images(sim, ppm_path):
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
    img.save("preview.png")
    return True


checks = []


def check(name, ok, detail=""):
    checks.append(ok)
    print(("OK  " if ok else "FALHA"), name, detail)


# ---------- cenario 1: titulo O/P/joystick, M comeca, movimentos
sim = Sim()
sim.run(2)                          # desenho do titulo + laco de entrada
title_colors = sim.colors()
check("video CG6 (porta 0x80=0x98)", sim.video_mode == 0x98,
      hex(sim.video_mode or 0))
check("reg7 configurado no titulo (IOA saida, IOB entrada)",
      (sim.ay_regs[7] & 0xC0) == 0x40, hex(sim.ay_regs[7]))
check("sem violacao de direcao do AY", sim.direction_violations == 0,
      str(sim.direction_violations))
check("linhas varridas Y0/Y1/Y4/Y5/Y7",
      {0xFE, 0xFD, 0xEF, 0xDF, 0x7F} <= sim.latches_seen,
      str(sorted(hex(x) for x in sim.latches_seen)))
check("tela de titulo desenhada", title_colors[2] > 1000, str(title_colors))
check("dificuldade inicial B", sim.var("_difficulty_a") == 0)
mem = sim.m.memory
check("modo de jogo: variaveis 0x0100 inicializadas",
      mem[0x103] == 0xFF and mem[0x104] == 0x01 and mem[0x106] == 0x00
      and mem[0x11B] == 0xFF and mem[0x120] == 0xC9
      and mem[0x123] == 0 and mem[0x125] == 0xFF and mem[0x130] == 0xC9
      and mem[0x163] == 0x00 and mem[0x164] == 0x80
      and mem[0x165] == 0x00 and mem[0x166] == 0x82,
      "MUSIC=%02x PLAY=%02x HEAD=%02x JOB=%02x SHAPE=%02x" %
      (mem[0x103], mem[0x104], mem[0x106], mem[0x120], mem[0x125]))
check("vetor IM1 aponta para a IRQ propria, nao a da ROM",
      mem[0x38] == 0xC3 and (mem[0x39] | (mem[0x3A] << 8)) != 0x003B,
      hex(mem[0x39] | (mem[0x3A] << 8)))

sim.press(7, 0x02)                  # O
check("tecla O troca dificuldade", sim.var("_difficulty_a") == 1)
sim.press(0, 0x04)                  # P
check("tecla P troca de volta", sim.var("_difficulty_a") == 0)
sim.press(1, 0x08)                  # Y / joystick esquerda
check("tecla Y troca dificuldade", sim.var("_difficulty_a") == 1)
sim.press(1, 0x10)                  # 1 / joystick direita
check("tecla 1 troca de volta", sim.var("_difficulty_a") == 0)

sim.press(5, 0x02)                  # M comeca
sim.run(0.5)
game_colors = sim.colors()
check("tecla M comeca o jogo", game_colors[2] > 12000, str(game_colors))
check("galinha na calcada de baixo", sim.var("_chick_y") == 179,
      str(sim.var("_chick_y")))


def track(sim, line, mask, sec=0.6):
    ys = [sim.var("_chick_y")]
    sim.pressed[line] = mask
    sim.run(sec, sample=lambda s: ys.append(s.var("_chick_y")))
    sim.pressed[line] = 0
    sim.run(0.2)
    ys.append(sim.var("_chick_y"))
    return min(ys), max(ys), sim.var("_chick_y")


lo, hi, y = track(sim, 1, 0x04)     # Q sobe no modo teclado
check("tecla Q sobe sem cancelar (2 px/quadro)", lo <= 160,
      "min chick_y=%d" % lo)
save_images(sim, PPM)
print("preview.png atualizado")
lo2, hi2, y = track(sim, 1, 0x01)   # A desce fora da calcada
check("tecla A desce fora da calcada", hi2 >= lo + 10,
      "max chick_y=%d (min antes=%d)" % (hi2, lo))
lo3, hi3, y = track(sim, 1, 0x02)   # I sobe
check("tecla I sobe a galinha", lo3 <= hi2 - 10,
      "min chick_y=%d (max antes=%d)" % (lo3, hi2))
lo4, hi4, y = track(sim, 1, 0x01)   # A desce de novo
check("tecla A desce de novo", hi4 >= lo3 + 10,
      "max chick_y=%d (min antes=%d)" % (hi4, lo3))
check("interrupt proprio contando ticks", sim.var("_ticks") > 0,
      str(sim.var("_ticks")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("nao travou (halted=False)", not sim.m.halted)

# ---------- cenario 2: espaco comeca
sim2 = Sim()
sim2.run(2)
sim2.press(4, 0x08)                 # espaco
sim2.run(0.5)
check("espaco comeca o jogo", sim2.colors()[2] > 12000, str(sim2.colors()))

# ---------- cenario 3: fogo do joystick comeca (modo joystick)
sim3 = Sim()
sim3.run(2)
sim3.press(1, 0x20)                 # fogo / tecla 9
sim3.run(0.5)
check("fogo do joystick comeca o jogo", sim3.colors()[2] > 12000,
      str(sim3.colors()))
lo, hi, y = track(sim3, 1, 0x02)    # joystick cima
check("joystick cima sobe a galinha", lo <= 160, "min chick_y=%d" % lo)
lo2, hi2, y = track(sim3, 1, 0x04)  # joystick baixo (bit Q)
check("joystick baixo desce no modo joystick", hi2 >= lo + 10,
      "max chick_y=%d (min antes=%d)" % (hi2, lo))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Smoke test do binario do FANTASTIC VOYAGE num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): rolagem, navegar nas 4
     direcoes e na diagonal, atirar o laser gastando energia.
  2. laser destroi a bacteria, pontua e espelha o placar.
  3. atirar no globulo vermelho bom penaliza pontos e energia.
  4. bolha de O2 reabastece oxigenio e energia.
  5. raspar na parede do vaso gasta energia.
  6. oxigenio zerado custa 1 vida e renasce cheio.
  7. completar trecho avanca; trecho 4 entra no coracao.
  8. destruir o grande coagulo cumpre a missao e sobe o nivel.
  9. fogo do joystick comeca (modo joystick): direita, baixo
     (bit Q), cima e tiro.
 10. fim de jogo e volta ao titulo/reinicio.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "fantastic-voyage"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/fantastic-voyage-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_sub_x", "_sub_y", "_score", "_lives", "_oxygen",
             "_energy", "_level", "_section", "_progress",
             "_phase", "_kills", "_shots", "_cells_hit",
             "_clot_hp", "_mission_wins", "_invuln",
             "_ent_x", "_ent_y", "_ent_kind",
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

    def var(self, name, idx=0):
        addr = symbols[name] + idx * 2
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
    sim.run(3)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def find_ent(sim, kind):
    for i in range(8):
        if sim.var("_ent_kind", i) == kind:
            return i
    return -1


# ---------- cenario 1: titulo, M comeca, navegar e atirar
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
check("titulo desenhado (plasma amarelo + paredes vermelhas)",
      sim.colors()[1] > 8000 and sim.colors()[3] > 3000
      and sim.colors()[2] > 500,
      str(sim.colors()))
save_images(sim, "/tmp/fantastic-voyage-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: 3 vidas, O2/energia cheios, trecho 1",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_lives") == 3 and sim.var("_oxygen") >= 95
      and sim.var("_energy") >= 95 and sim.var("_section") == 1
      and sim.var("_phase") == 0,
      "vidas=%d o2=%d en=%d trecho=%d" % (sim.var("_lives"),
      sim.var("_oxygen"), sim.var("_energy"), sim.var("_section")))
check("vaso CG6 desenhado (amarelo + vermelho + azul + verde)",
      sim.colors()[1] > 8000 and sim.colors()[3] > 3000
      and sim.colors()[2] > 200 and sim.colors()[0] > 200,
      str(sim.colors()))
prog0 = sim.var("_progress")
sim.run(1.0)
check("correnteza rola: progresso avanca sozinho",
      sim.var("_progress") > prog0 + 10,
      "progresso %d -> %d" % (prog0, sim.var("_progress")))

# previa de jogo: melhor quadro de uma janela curta (sem piscar)
sim.poke("_invuln", 0)
best = (0, None)
for _ in range(20):
    sim.run(0.02)
    blue = sim.colors()[2]
    if blue > best[0]:
        best = (blue, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

x0, y0 = sim.var("_sub_x"), sim.var("_sub_y")
sim.hold(0, 0x04, 0.8)                  # P direita
check("P navega para a direita", sim.var("_sub_x") >= x0 + 12,
      "sub_x %d -> %d" % (x0, sim.var("_sub_x")))
sim.hold(1, 0x04, 0.6)                  # Q sobe (modo teclado)
check("Q sobe sem cancelar", sim.var("_sub_y") <= y0 - 10,
      "sub_y %d -> %d" % (y0, sim.var("_sub_y")))
y1 = sim.var("_sub_y")
sim.hold(1, 0x01, 0.6)                  # A desce
check("A desce", sim.var("_sub_y") >= y1 + 10,
      "sub_y %d -> %d" % (y1, sim.var("_sub_y")))
x1, y2 = sim.var("_sub_x"), sim.var("_sub_y")
sim.pressed[7] = 0x02                   # O esquerda
sim.pressed[1] = 0x04                   # + Q sobe = diagonal
sim.run(0.5)
sim.pressed[7] = 0
sim.pressed[1] = 0
check("diagonal O+Q navega nos dois eixos",
      sim.var("_sub_x") <= x1 - 8 and sim.var("_sub_y") <= y2 - 8,
      "pos (%d,%d) -> (%d,%d)" % (x1, y2, sim.var("_sub_x"),
      sim.var("_sub_y")))
shots0 = sim.var("_shots")
en0 = sim.var("_energy")
sim.press(5, 0x02, 0.2)                 # M atira
check("M dispara o laser e gasta energia",
      sim.var("_shots") > shots0 and sim.var("_energy") < en0 + 2,
      "tiros=%d energia %d -> %d" % (sim.var("_shots"), en0,
      sim.var("_energy")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: laser destroi a bacteria e pontua
sim2 = start_keyboard()
i = find_ent(sim2, 0)                   # bacteria inicial
ex, ey = sim2.var("_ent_x", i), sim2.var("_ent_y", i)
poke_hold(sim2, {"_sub_x": ex - 46, "_sub_y": ey - 2}, 0.15)
sim2.press(5, 0x02, 0.15)               # M atira p/ direita
sim2.run(1.2)
check("laser destroi a bacteria e pontua 100",
      sim2.var("_kills") >= 1 and sim2.varu("_score") >= 100,
      "abates=%d pontos=%d" % (sim2.var("_kills"),
      sim2.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA=pontos/100)",
      sim2.m.memory[0x123] == sim2.varu("_score") // 100,
      "MC_SCOREA=%d pontos=%d" % (sim2.m.memory[0x123],
      sim2.varu("_score")))

# ---------- cenario 3: atirar no globulo bom penaliza
sim3 = start_keyboard()
sim3.poke("_score", 500)
i = find_ent(sim3, 3)                   # globulo vermelho inicial
ex, ey = sim3.var("_ent_x", i), sim3.var("_ent_y", i)
poke_hold(sim3, {"_sub_x": ex - 46, "_sub_y": ey - 1}, 0.15)
sim3.press(5, 0x02, 0.15)
sim3.run(1.2)
check("atirar no globulo bom: -200 pontos e energia",
      sim3.var("_cells_hit") >= 1 and sim3.varu("_score") <= 320
      and sim3.var("_energy") < 95,
      "globulos=%d pontos=%d energia=%d" % (sim3.var("_cells_hit"),
      sim3.varu("_score"), sim3.var("_energy")))

# ---------- cenario 4: bolha de O2 reabastece
sim4 = start_keyboard()
sim4.poke("_oxygen", 40)
sim4.poke("_energy", 40)


def touch_o2(s):
    i = find_ent(s, 4)
    if i >= 0:
        s.poke("_sub_x", s.var("_ent_x", i) - 4)
        s.poke("_sub_y", s.var("_ent_y", i))


sim4.run(0.6, sample=touch_o2)
check("encostar na bolha de O2 reabastece oxigenio e energia",
      sim4.var("_oxygen") > 55 and sim4.var("_energy") > 55,
      "o2=%d energia=%d" % (sim4.var("_oxygen"),
      sim4.var("_energy")))

# ---------- cenario 5: raspao na parede gasta energia
sim5 = start_keyboard()
sim5.poke("_invuln", 0)
en0 = sim5.var("_energy")


def press_wall(s):
    s.poke("_sub_y", 18)
    s.poke("_invuln", 0)


sim5.run(1.5, sample=press_wall)
check("raspar na parede do vaso gasta energia",
      sim5.var("_energy") < en0 - 4 and sim5.var("_lives") == 3,
      "energia %d -> %d" % (en0, sim5.var("_energy")))

# ---------- cenario 6: oxigenio zerado custa 1 vida
sim6 = start_keyboard()
sim6.poke("_oxygen", 1)
sim6.run(4.5)
check("oxigenio zerado perde 1 vida e renasce cheio",
      sim6.var("_lives") == 2 and sim6.var("_oxygen") >= 95,
      "vidas=%d o2=%d" % (sim6.var("_lives"), sim6.var("_oxygen")))

# ---------- cenario 7: fim do trecho avanca; trecho 4 leva ao coracao
sim7 = start_keyboard()
sim7.poke("_progress", 690)
sim7.run(3.0)
check("completar o trecho 1 avanca para o trecho 2",
      sim7.var("_section") == 2 and sim7.var("_phase") == 0,
      "trecho=%d fase=%d" % (sim7.var("_section"),
      sim7.var("_phase")))
sim7.poke("_section", 4)
sim7.poke("_progress", 690)
sim7.run(3.5)
check("completar o trecho 4 entra no coracao com o grande coagulo",
      sim7.var("_phase") == 1 and sim7.var("_clot_hp") > 10,
      "fase=%d coagulo_hp=%d" % (sim7.var("_phase"),
      sim7.var("_clot_hp")))

# ---------- cenario 8: destruir o coagulo cumpre a missao
sim7.poke("_clot_hp", 1)
sim7.poke("_oxygen", 90)
poke_hold(sim7, {"_sub_x": 30, "_sub_y": 100}, 0.2)
sim7.press(5, 0x02, 0.15)               # laser no coagulo
sim7.run(4.0)
check("destruir o coagulo cumpre a missao e sobe o nivel",
      sim7.var("_mission_wins") == 1 and sim7.var("_level") == 2
      and sim7.var("_phase") == 0 and sim7.var("_section") == 1,
      "missoes=%d nivel=%d fase=%d trecho=%d" % (
      sim7.var("_mission_wins"), sim7.var("_level"),
      sim7.var("_phase"), sim7.var("_section")))

# ---------- cenario 9: fogo do joystick comeca (modo joystick)
sim8 = Sim()
sim8.run(3)
sim8.press(1, 0x20)                     # fogo / tecla 9
sim8.run(0.5)
check("fogo comeca no modo joystick",
      sim8.var("_control_joystick_mode") == 1
      and sim8.var("_lives") == 3)
x0, y0 = sim8.var("_sub_x"), sim8.var("_sub_y")
sim8.hold(1, 0x10, 0.8)                 # joystick direita
check("joystick direita navega", sim8.var("_sub_x") >= x0 + 12,
      "sub_x %d -> %d" % (x0, sim8.var("_sub_x")))
sim8.hold(1, 0x04, 0.9)                 # joystick baixo (bit Q)
check("joystick baixo desce no modo joystick",
      sim8.var("_sub_y") >= y0 + 10,
      "sub_y %d -> %d" % (y0, sim8.var("_sub_y")))
y1 = sim8.var("_sub_y")
sim8.hold(1, 0x02, 0.6)                 # joystick cima
check("joystick cima sobe", sim8.var("_sub_y") <= y1 - 10,
      "sub_y %d -> %d" % (y1, sim8.var("_sub_y")))
shots0 = sim8.var("_shots")
sim8.press(1, 0x20, 0.2)                # fogo atira
check("fogo do joystick dispara o laser",
      sim8.var("_shots") > shots0,
      "tiros=%d" % sim8.var("_shots"))
check("nao travou (halted=False)", not sim8.m.halted)

# ---------- cenario 10: fim de jogo e reinicio
sim9 = start_keyboard()
sim9.poke("_lives", 1)
sim9.poke("_oxygen", 1)
sim9.run(5)
check("ultima vida perdida: fim de jogo", sim9.var("_lives") == 0,
      "vidas=%d" % sim9.var("_lives"))
sim9.press(5, 0x02)                     # M volta ao titulo
sim9.run(0.5)
sim9.press(5, 0x02)                     # M comeca de novo
sim9.run(0.5)
check("reinicia apos o fim de jogo",
      sim9.var("_lives") == 3 and sim9.var("_level") == 1
      and sim9.var("_section") == 1,
      "vidas=%d nivel=%d trecho=%d" % (sim9.var("_lives"),
      sim9.var("_level"), sim9.var("_section")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Smoke test do binario do SOLAR FOX num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): nave nunca para, O/P/Q/A mudam
     a direcao, M acelera, bater na moldura inverte o rumo.
  2. coletar celula pontua e reduz o restante.
  3. sentinelas patrulham e atiram; tiro acerta e perde vida.
  4. limpar a grade avanca o nivel com mais celulas.
  5. fogo do joystick comeca (modo joystick): direcoes e acelerar.
  6. perder a ultima vida mostra fim de jogo e volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "solar-fox"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/solar-fox-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_player_x", "_player_y", "_player_dir", "_boost_on",
             "_score", "_lives", "_level", "_cells_left",
             "_cells_collected", "_sentinel_shots", "_deaths",
             "_shot_count", "_game_state", "_invuln", "_cells",
             "_sent_x", "_sent_y", "_sent_timer", "_shot_x",
             "_shot_y", "_shot_vx", "_shot_vy", "_shot_on",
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

    def byte(self, name, idx=0):
        return self.m.memory[symbols[name] + idx]

    def sbyte(self, name, idx=0):
        v = self.byte(name, idx)
        return v - 256 if v & 0x80 else v

    def poke_byte(self, name, idx, value):
        self.m.memory[symbols[name] + idx] = value & 0xFF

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
    sim.run(4)                  # titulo leva ~2 s p/ desenhar
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def cell(sim, c, r):
    return sim.byte("_cells", r * 14 + c)


# ---------- cenario 1: titulo, M comeca, nave nunca para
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
check("tela de titulo desenhada (fundo azul + cores)",
      sim.colors()[2] > 10000 and sim.colors()[0] > 500
      and sim.colors()[1] > 200 and sim.colors()[3] > 100,
      str(sim.colors()))
check("estado titulo", sim.var("_game_state") == 0)
save_images(sim, "/tmp/solar-fox-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: 3 vidas, fase 1, 64 celulas",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_lives") == 3 and sim.var("_level") == 1
      and sim.var("_cells_left") == 64
      and sim.var("_game_state") == 1,
      "vidas=%d fase=%d celulas=%d" % (
          sim.var("_lives"), sim.var("_level"), sim.var("_cells_left")))
check("campo CG6 desenhado (4 cores)",
      all(c > 50 for c in sim.colors()), str(sim.colors()))
sim.poke("_invuln", 9999)
x0 = sim.var("_player_x")
sim.run(0.5)                            # sem tecla nenhuma
check("nave nunca para (anda sozinha p/ direita)",
      sim.var("_player_x") >= x0 + 8 and sim.var("_player_dir") == 0,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))
sim.hold(7, 0x02, 0.2)                  # O esquerda
x1 = sim.var("_player_x")
sim.run(0.4)
check("O muda a direcao p/ esquerda",
      sim.var("_player_dir") == 1 and sim.var("_player_x") < x1,
      "dir=%d player_x %d -> %d" % (sim.var("_player_dir"), x1,
                                    sim.var("_player_x")))
sim.hold(1, 0x04, 0.2)                  # Q sobe (modo teclado)
y0 = sim.var("_player_y")
sim.run(0.4)
check("Q muda a direcao p/ cima (modo teclado)",
      sim.var("_player_dir") == 3 and sim.var("_player_y") < y0,
      "dir=%d player_y %d -> %d" % (sim.var("_player_dir"), y0,
                                    sim.var("_player_y")))
sim.hold(1, 0x01, 0.2)                  # A desce
y1 = sim.var("_player_y")
sim.run(0.4)
check("A muda a direcao p/ baixo",
      sim.var("_player_dir") == 2 and sim.var("_player_y") > y1,
      "dir=%d player_y %d -> %d" % (sim.var("_player_dir"), y1,
                                    sim.var("_player_y")))
sim.hold(0, 0x04, 0.2)                  # P direita
check("P muda a direcao p/ direita", sim.var("_player_dir") == 0)
# acelerar: deslocamento com M segurado > sem M, mesmo tempo
sim.poke("_player_x", 20)
sim.poke("_player_y", 96)
sim.poke("_player_dir", 0)
sim.run(0.5)
slow = sim.var("_player_x") - 20
sim.poke("_player_x", 20)
sim.hold(5, 0x02, 0.5)                  # M acelera
fast = sim.var("_player_x") - 20
check("M acelera (deslocamento maior no mesmo tempo)",
      fast >= slow + 6, "normal=%d acelerado=%d" % (slow, fast))
sim.run(0.6)
check("boost_on volta a 0 sem o botao", sim.var("_boost_on") == 0)
# bater na moldura inverte
sim.poke("_player_x", 110)
sim.poke("_player_y", 96)
sim.poke("_player_dir", 0)
sim.run(0.4)
check("bater na moldura inverte o rumo (nao para)",
      sim.var("_player_dir") == 1 and sim.var("_player_x") < 111,
      "dir=%d x=%d" % (sim.var("_player_dir"), sim.var("_player_x")))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))

# ---------- cenario 2: coletar celula
sim2 = start_keyboard()
sim2.poke("_invuln", 9999)
target = None
for r in range(18):
    for c in range(14):
        if cell(sim2, c, r):
            target = (c, r)
            break
    if target:
        break
c, r = target
left0 = sim2.var("_cells_left")
score0 = sim2.varu("_score")
coll0 = sim2.var("_cells_collected")
# poe a nave a esquerda da celula, rumo a ela
sim2.poke("_player_x", 12 + c * 8 - 12)
sim2.poke("_player_y", 27 + r * 9 - 3)
sim2.poke("_player_dir", 0)
sim2.run(0.6)
check("passar sobre a celula coleta (+10, restante cai)",
      cell(sim2, c, r) == 0
      and sim2.var("_cells_left")
          == left0 - (sim2.var("_cells_collected") - coll0)
      and sim2.var("_cells_collected") > coll0
      and sim2.varu("_score")
          == score0 + 10 * (sim2.var("_cells_collected") - coll0),
      "celula=(%d,%d) restantes %d -> %d pontos=%d" % (
          c, r, left0, sim2.var("_cells_left"), sim2.varu("_score")))

# ---------- cenario 3: sentinelas patrulham, atiram e acertam
sim3 = start_keyboard()
sim3.poke("_invuln", 9999)
sx0 = sim3.var("_sent_x") if False else None
# sent_x e vetor de int: le pelo endereco do simbolo
def sent(sim, name, i):
    addr = symbols[name] + i * 2
    v = sim.m.memory[addr] | (sim.m.memory[addr + 1] << 8)
    return v - 0x10000 if v & 0x8000 else v

def poke_sent(sim, name, i, value):
    addr = symbols[name] + i * 2
    sim.m.memory[addr] = value & 0xFF
    sim.m.memory[addr + 1] = (value >> 8) & 0xFF

top0 = sent(sim3, "_sent_x", 0)
sim3.run(1.0)
check("sentinela do topo patrulha a borda",
      sent(sim3, "_sent_x", 0) != top0,
      "sent_x topo %d -> %d" % (top0, sent(sim3, "_sent_x", 0)))
for i in range(4):
    poke_sent(sim3, "_sent_timer", i, 1)
shots0 = sim3.var("_sentinel_shots")
sim3.run(0.4)
check("sentinelas atiram para dentro do campo",
      sim3.var("_sentinel_shots") >= shots0 + 4
      and sim3.var("_shot_count") >= 1,
      "tiros=%d em voo=%d" % (sim3.var("_sentinel_shots"),
                              sim3.var("_shot_count")))
# tiro na nave: perde vida e renasce, celulas restantes ficam
sim3.poke("_invuln", 0)
lives0 = sim3.var("_lives")
left0 = sim3.var("_cells_left")

def shot_on_player(s):
    s.poke_byte("_shot_on", 0, 1)
    poke_sent(s, "_shot_x", 0, s.var("_player_x") + 2)
    poke_sent(s, "_shot_y", 0, s.var("_player_y") + 2)
    s.poke_byte("_shot_vx", 0, 1)
    s.poke_byte("_shot_vy", 0, 0)

sim3.run(0.3, sample=shot_on_player)
sim3.run(2.0)                           # explosao + renasce
check("tiro de sentinela acerta: perde vida e renasce",
      sim3.var("_lives") == lives0 - 1
      and sim3.var("_game_state") == 1
      and sim3.var("_cells_left") == left0,
      "vidas %d -> %d celulas=%d" % (lives0, sim3.var("_lives"),
                                     sim3.var("_cells_left")))

# ---------- cenario 4: limpar a grade avanca o nivel
sim4 = start_keyboard()
sim4.poke("_invuln", 9999)
score0 = sim4.varu("_score")
sim4.poke("_cells_left", 0)
sim4.run(0.8)
check("grade limpa avanca p/ fase 2 com mais celulas (74) e bonus",
      sim4.var("_level") == 2 and sim4.var("_cells_left") == 74
      and sim4.varu("_score") >= score0 + 250,
      "fase=%d celulas=%d pontos=%d" % (
          sim4.var("_level"), sim4.var("_cells_left"),
          sim4.varu("_score")))

# ---------- cenario 5: fogo do joystick comeca
sim5 = Sim()
sim5.run(4)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_lives") == 3 and sim5.var("_game_state") == 1)
sim5.poke("_invuln", 9999)
sim5.hold(1, 0x08, 0.4)                 # joystick esquerda
check("joystick esquerda muda a direcao",
      sim5.var("_player_dir") == 1)
sim5.hold(1, 0x04, 0.4)                 # joystick baixo (bit Q)
check("joystick baixo (bit Q) desce no modo joystick",
      sim5.var("_player_dir") == 2)
sim5.hold(1, 0x02, 0.4)                 # joystick cima
check("joystick cima sobe", sim5.var("_player_dir") == 3)
sim5.hold(1, 0x10, 0.4)                 # joystick direita
check("joystick direita muda a direcao",
      sim5.var("_player_dir") == 0)
sim5.poke("_player_x", 20)
sim5.poke("_player_y", 96)
sim5.poke("_player_dir", 0)
sim5.hold(1, 0x20, 0.7)                 # fogo acelera
check("fogo do joystick acelera",
      sim5.var("_player_x") >= 20 + 20,
      "player_x=%d" % sim5.var("_player_x"))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: fim de jogo e volta ao titulo
sim6 = start_keyboard()
sim6.poke("_lives", 1)
sim6.poke("_invuln", 0)
sim6.run(0.3, sample=shot_on_player)
sim6.run(2.2)
check("perder a ultima vida mostra fim de jogo",
      sim6.var("_lives") == 0 and sim6.var("_game_state") == 2,
      "vidas=%d estado=%d" % (sim6.var("_lives"),
                              sim6.var("_game_state")))
sim6.press(5, 0x02)
sim6.run(0.5)
check("fogo volta ao titulo", sim6.var("_game_state") == 0,
      "estado=%d" % sim6.var("_game_state"))

# ---------- previa de jogo: grade, sentinelas e tiros em cena
simp = start_keyboard()
simp.poke("_invuln", 9999)
simp.run(0.8)
for i in range(4):
    poke_sent(simp, "_sent_timer", i, 1)
simp.run(0.5)
simp.poke("_player_x", 56)
simp.poke("_player_y", 92)
simp.poke("_player_dir", 0)
best = (0, None)
for _ in range(24):                     # melhor quadro da janela
    simp.run(0.02)
    nonblue = 128 * 192 - simp.colors()[2]
    if nonblue > best[0]:
        best = (nonblue, bytes(simp.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

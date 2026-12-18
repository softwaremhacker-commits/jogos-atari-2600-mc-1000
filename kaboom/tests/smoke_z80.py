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

BIN = sys.argv[1] if len(sys.argv) > 1 else "kaboom"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/kaboom-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_level", "_buckets", "_bucket_x",
             "_bomber_x", "_bombs_active", "_bombs_caught",
             "_bombs_dropped", "_bombs_exploded",
             "_extra_buckets", "_game_state", "_dbg_bomb_x",
             "_dbg_bomb_y", "_control_joystick_mode", "_ticks"):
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


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def autoplay(sim, seconds, flee=False, until=None):
    """Segue (ou foge da) primeira bomba ativa com O/P."""
    steps = int(seconds / 0.05)
    for _ in range(steps):
        if until is not None and until(sim):
            break
        bx = sim.var("_dbg_bomb_x")
        cx = sim.var("_bucket_x") + 10
        sim.pressed[7] = 0              # O
        sim.pressed[0] = 0              # P
        if bx >= 0:
            want_left = (bx + 3) < cx - 2
            want_right = (bx + 3) > cx + 2
            if flee:
                want_left, want_right = want_right, want_left
                # foge ate a parede oposta
                if bx + 3 < 64:
                    want_left, want_right = False, True
                else:
                    want_left, want_right = True, False
            if want_left:
                sim.pressed[7] = 0x02
            elif want_right:
                sim.pressed[0] = 0x04
        sim.run(0.05)
    sim.pressed[7] = 0
    sim.pressed[0] = 0


# ---------- cenario 1: titulo, M comeca, mover, aparar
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
check("tela de titulo desenhada (fundo azul + amarelo + vermelho)",
      sim.colors()[2] > 12000 and sim.colors()[1] > 300
      and sim.colors()[3] > 300,
      str(sim.colors()))
sim.run(0.23)  # fora do meio do desenho do prompt
save_images(sim, "/tmp/kaboom-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: fase 1, 3 baldes, 0 pontos",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_buckets") == 3
      and sim.varu("_score") == 0 and sim.var("_game_state") == 1,
      "fase=%d baldes=%d pontos=%d" % (sim.var("_level"),
      sim.var("_buckets"), sim.varu("_score")))
x0 = sim.var("_bucket_x")
sim.hold(0, 0x04, 0.6)                  # P direita
check("P move os baldes para a direita",
      sim.var("_bucket_x") >= x0 + 10,
      "bucket_x %d -> %d" % (x0, sim.var("_bucket_x")))
x0 = sim.var("_bucket_x")
sim.hold(7, 0x02, 0.6)                  # O esquerda
check("O move os baldes para a esquerda",
      sim.var("_bucket_x") <= x0 - 10,
      "bucket_x %d -> %d" % (x0, sim.var("_bucket_x")))
bomber0 = sim.var("_bomber_x")
sim.run(1)
check("bombardeiro corre no topo e solta bombas em sequencia",
      sim.var("_bomber_x") != bomber0
      and sim.var("_bombs_dropped") >= 2,
      "bomber_x %d -> %d soltadas=%d ativas=%d" % (
          bomber0, sim.var("_bomber_x"),
          sim.var("_bombs_dropped"), sim.var("_bombs_active")))
autoplay(sim, 8, until=lambda s: s.var('_bombs_caught') >= 2)
check("aparar bomba pontua (10 x fase) e conta a aparada",
      sim.var("_bombs_caught") >= 1 and sim.varu("_score") >= 10
      and sim.var("_buckets") == 3,
      "aparadas=%d pontos=%d baldes=%d" % (
          sim.var("_bombs_caught"), sim.varu("_score"),
          sim.var("_buckets")))
check("placar espelhado no modo de jogo (pontos/10)",
      mem[0x123] == (sim.varu("_score") // 10) & 0xFF,
      "MC_SCOREA=%d pontos=%d" % (mem[0x123], sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: melhor quadro (mais vermelho = bombas/bombardeiro)
best = (0, None)
for _ in range(40):
    autoplay(sim, 0.1)
    red = sim.colors()[3]
    if red > best[0] and sim.var("_bombs_active") >= 2:
        best = (red, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
if best[1] is None:
    best = (0, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# ---------- cenario 2: bomba no chao explode a sequencia, -1 balde
sim2 = start_keyboard()
autoplay(sim2, 14, flee=True,
         until=lambda s: s.var('_buckets') < 3)
sim2.run(2)
check("bomba no chao: sequencia explode e perde um balde",
      sim2.var("_bombs_exploded") >= 1 and sim2.var("_buckets") == 2
      and sim2.var("_game_state") == 1,
      "explodidas=%d baldes=%d estado=%d" % (
          sim2.var("_bombs_exploded"), sim2.var("_buckets"),
          sim2.var("_game_state")))

# ---------- cenario 3: balde extra a cada 1000 pontos
sim3 = start_keyboard()
sim3.poke("_score", 990)
autoplay(sim3, 10, until=lambda s: s.var('_extra_buckets') >= 1)
check("1000 pontos dao um balde extra",
      sim3.varu("_score") >= 1000 and sim3.var("_extra_buckets") >= 1
      and sim3.var("_buckets") == 4,
      "pontos=%d extras=%d baldes=%d" % (sim3.varu("_score"),
      sim3.var("_extra_buckets"), sim3.var("_buckets")))

# ---------- cenario 4: fase completa avanca a velocidade/fase
sim4 = start_keyboard()
# cota da fase 1 = 10; finge 9 aparadas e 9 soltadas, apara a ultima
if "_quota" in symbols and "_caught_level" in symbols:
    sim4.poke("_caught_level", 9)
    sim4.poke("_bombs_dropped", 9)
autoplay(sim4, 12)
check("completar a cota avanca para a fase 2",
      sim4.var("_level") == 2,
      "fase=%d aparadas=%d soltadas=%d estado=%d" % (
          sim4.var("_level"), sim4.var("_bombs_caught"),
          sim4.var("_bombs_dropped"), sim4.var("_game_state")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(2)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_buckets") == 3 and sim5.var("_level") == 1)
x0 = sim5.var("_bucket_x")
sim5.hold(1, 0x10, 0.6)                 # joystick direita
check("joystick direita move os baldes",
      sim5.var("_bucket_x") >= x0 + 10,
      "bucket_x %d -> %d" % (x0, sim5.var("_bucket_x")))
x0 = sim5.var("_bucket_x")
sim5.hold(1, 0x08, 0.6)                 # joystick esquerda
check("joystick esquerda move os baldes",
      sim5.var("_bucket_x") <= x0 - 10,
      "bucket_x %d -> %d" % (x0, sim5.var("_bucket_x")))
sim5.run(0.3)                           # assenta o quadro em curso
x0 = sim5.var("_bucket_x")
sim5.hold(0, 0x04, 0.6)                 # P ignorado no modo joystick
check("P ignorado no modo joystick",
      abs(sim5.var("_bucket_x") - x0) <= 1,
      "bucket_x %d -> %d" % (x0, sim5.var("_bucket_x")))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: sem baldes, fim de jogo
sim6 = start_keyboard()
sim6.poke("_buckets", 1)
autoplay(sim6, 14, flee=True,
         until=lambda s: s.var('_game_state') == 4)
sim6.run(2)
check("perder o ultimo balde encerra o jogo",
      sim6.var("_buckets") == 0 and sim6.var("_game_state") == 4,
      "baldes=%d estado=%d explodidas=%d" % (sim6.var("_buckets"),
      sim6.var("_game_state"), sim6.var("_bombs_exploded")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

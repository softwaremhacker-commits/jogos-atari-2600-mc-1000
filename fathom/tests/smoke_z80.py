#!/usr/bin/env python3
"""Smoke test do binario do FATHOM num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): nadar nas 4 direcoes e na
     diagonal, arrancada com M.
  2. coletar estrela-do-mar pontua e espelha o placar.
  3. cota do mar completa + superficie = vira gaivota (ceu).
  4. no ceu: coletar estrela, vulcao em erupcao cospe lava.
  5. cota do ceu completa + mergulho = peca do tridente.
  6. terceira peca liberta a sereia e avanca a fase.
  7. polvo mata; 8. algas matam; 9. vulcao mata (no ceu).
 10. fogo do joystick comeca (modo joystick): direita, baixo
     (bit Q), cima e arrancada.
 11. fim de jogo e volta ao titulo/reinicio.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "fathom"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/fathom-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_player_x", "_player_y", "_score", "_lives", "_level",
             "_mode", "_stars_got", "_pieces", "_mermaid_freed",
             "_transforms", "_dashes", "_deaths", "_octopus_x",
             "_octopus_y", "_star_x", "_star_y", "_lava_x",
             "_lava_y", "_invuln", "_control_joystick_mode",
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
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def to_sky(sim):
    """Cota do mar completa e sobe: vira gaivota."""
    def sample(s):
        if s.var("_mode") == 0:
            s.poke("_stars_got", 4)
            s.poke("_player_x", 54)
            s.poke("_player_y", 32)
            s.poke("_invuln", 999)
    sim.run(0.6, sample=sample)
    sim.run(2.2)                        # faixa GAIVOTA!


def to_sea(sim):
    """Cota do ceu completa e mergulha: volta golfinho + peca."""
    def sample(s):
        if s.var("_mode") == 1:
            s.poke("_stars_got", 4)
            s.poke("_player_x", 56)
            s.poke("_player_y", 140)
            s.poke("_invuln", 999)
    sim.run(0.6, sample=sample)
    sim.run(2.5)                        # faixa da peca/sereia


def touch_star(sim, sec=0.6):
    def sample(s):
        if s.var("_star_x", 0) >= 0:
            s.poke("_player_x", s.var("_star_x", 0))
            s.poke("_player_y", s.var("_star_y", 0))
            s.poke("_invuln", 999)
    sim.run(sec, sample=sample)


# ---------- cenario 1: titulo, M comeca, nadar e arrancada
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
check("tela de titulo desenhada (mar azul + ceu/areia amarelos)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 1500
      and sim.colors()[3] > 100,
      str(sim.colors()))
best = (0, None)
for _ in range(30):
    sim.run(0.02)
    score_img = sim.colors()[1] + sim.colors()[3]
    if score_img > best[0]:
        best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), "/tmp/fathom-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: golfinho, 3 vidas, fase 1",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_mode") == 0 and sim.var("_lives") == 3
      and sim.var("_level") == 1 and sim.var("_stars_got") == 0
      and sim.var("_pieces") == 0,
      "modo=%d vidas=%d fase=%d" % (sim.var("_mode"),
      sim.var("_lives"), sim.var("_level")))
check("mar CG6 desenhado (azul + amarelo + verde + vermelho)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 1500
      and sim.colors()[0] > 300 and sim.colors()[3] > 100,
      str(sim.colors()))

# previa de jogo: melhor quadro de uma janela curta (sem piscar)
sim.poke("_invuln", 0)
best = (0, None)
for _ in range(40):
    sim.run(0.02)
    score_img = sim.colors()[1] + sim.colors()[3]
    if score_img > best[0]:
        best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


save_images(Snap(), PPM)
print("preview.png atualizado")
sim.poke("_invuln", 9999)

x0, y0 = sim.var("_player_x"), sim.var("_player_y")
sim.hold(0, 0x04, 0.8)                  # P direita
check("P nada para a direita", sim.var("_player_x") >= x0 + 12,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))
sim.hold(1, 0x04, 0.6)                  # Q sobe (modo teclado)
check("Q sobe sem cancelar", sim.var("_player_y") <= y0 - 10,
      "player_y %d -> %d" % (y0, sim.var("_player_y")))
y1 = sim.var("_player_y")
sim.hold(1, 0x01, 0.6)                  # A desce
check("A desce", sim.var("_player_y") >= y1 + 10,
      "player_y %d -> %d" % (y1, sim.var("_player_y")))
x1, y2 = sim.var("_player_x"), sim.var("_player_y")
sim.pressed[7] = 0x02                   # O esquerda
sim.pressed[1] = 0x04                   # + Q sobe = diagonal
sim.run(0.5)
sim.pressed[7] = 0
sim.pressed[1] = 0
check("diagonal O+Q nada nos dois eixos",
      sim.var("_player_x") <= x1 - 8 and sim.var("_player_y") <= y2 - 8,
      "pos (%d,%d) -> (%d,%d)" % (x1, y2, sim.var("_player_x"),
      sim.var("_player_y")))
dashes0 = sim.var("_dashes")
sim.press(5, 0x02, 0.2)                 # M arrancada
check("M da arrancada", sim.var("_dashes") > dashes0,
      "arrancadas=%d" % sim.var("_dashes"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: coletar estrela-do-mar
sim2 = start_keyboard()
touch_star(sim2)
check("encostar coleta a estrela-do-mar e pontua 100",
      sim2.var("_stars_got") >= 1 and sim2.varu("_score") >= 100,
      "estrelas=%d pontos=%d" % (sim2.var("_stars_got"),
      sim2.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA=pontos/100)",
      sim2.m.memory[0x123] == sim2.varu("_score") // 100,
      "MC_SCOREA=%d pontos=%d" % (sim2.m.memory[0x123],
      sim2.varu("_score")))

# ---------- cenario 3: cota do mar + superficie = gaivota
sim3 = start_keyboard()
to_sky(sim3)
check("cota completa e subir vira gaivota (modo ceu)",
      sim3.var("_mode") == 1 and sim3.var("_transforms") == 1
      and sim3.var("_stars_got") == 0,
      "modo=%d transformacoes=%d" % (sim3.var("_mode"),
      sim3.var("_transforms")))
check("ceu CG6 desenhado (azul + nuvens amarelas + mar verde)",
      sim3.colors()[2] > 6000 and sim3.colors()[1] > 800
      and sim3.colors()[0] > 800 and sim3.colors()[3] > 300,
      str(sim3.colors()))
sim3.poke("_invuln", 0)
best = (0, None)
for _ in range(40):
    sim3.run(0.02)
    red = sim3.colors()[3]
    if red > best[0]:
        best = (red, bytes(sim3.m.memory[0x8000:0x8000 + 6144]))
save_images(Snap(), "/tmp/fathom-sky.ppm", "preview-sky.png")
print("preview-sky.png atualizado")

# ---------- cenario 4: estrela do ceu e erupcao de lava
sim4 = start_keyboard()
to_sky(sim4)
touch_star(sim4)
check("encostar coleta a estrela do ceu e pontua 200",
      sim4.var("_stars_got") >= 1 and sim4.varu("_score") >= 200,
      "estrelas=%d pontos=%d" % (sim4.var("_stars_got"),
      sim4.varu("_score")))
lava_seen = [False]
def watch_lava(s):
    s.poke("_invuln", 999)
    s.poke("_player_x", 56)
    s.poke("_player_y", 40)
    for i in range(6):
        if s.var("_lava_x", i) >= 0:
            lava_seen[0] = True
sim4.run(6, sample=watch_lava)
check("vulcao em erupcao cospe lava", lava_seen[0])

# ---------- cenario 5: cota do ceu + mergulho = peca
sim5 = start_keyboard()
to_sky(sim5)
to_sea(sim5)
check("mergulhar com a cota rende 1 peca do tridente",
      sim5.var("_mode") == 0 and sim5.var("_pieces") == 1
      and sim5.var("_transforms") == 2
      and sim5.varu("_score") >= 500,
      "modo=%d pecas=%d pontos=%d" % (sim5.var("_mode"),
      sim5.var("_pieces"), sim5.varu("_score")))

# ---------- cenario 6: terceira peca liberta a sereia
sim6 = start_keyboard()
to_sky(sim6)
sim6.poke("_pieces", 2)
to_sea(sim6)
sim6.run(2.0)                           # tela da sereia
check("terceira peca liberta a sereia e avanca a fase",
      sim6.var("_mermaid_freed") == 1 and sim6.var("_pieces") == 0
      and sim6.var("_level") == 2 and sim6.var("_mode") == 0,
      "sereias=%d pecas=%d fase=%d" % (sim6.var("_mermaid_freed"),
      sim6.var("_pieces"), sim6.var("_level")))

# ---------- cenario 7: polvo mata
sim7 = start_keyboard()
def touch_octopus(s):
    if s.var("_octopus_x", 0) >= 0:
        s.poke("_player_x", s.var("_octopus_x", 0))
        s.poke("_player_y", s.var("_octopus_y", 0))
    s.poke("_invuln", 0)
sim7.run(0.6, sample=touch_octopus)
sim7.run(2.5)
check("colisao com polvo perde 1 vida e renasce no mar",
      sim7.var("_lives") == 2 and sim7.var("_deaths") == 1
      and sim7.var("_mode") == 0,
      "vidas=%d mortes=%d" % (sim7.var("_lives"),
      sim7.var("_deaths")))

# ---------- cenario 8: algas matam
sim8 = start_keyboard()
poke_hold(sim8, {"_player_x": 15, "_player_y": 140, "_invuln": 0},
          0.4)
sim8.run(2.5)
check("encostar nas algas perde 1 vida",
      sim8.var("_lives") == 2 and sim8.var("_deaths") == 1,
      "vidas=%d mortes=%d" % (sim8.var("_lives"),
      sim8.var("_deaths")))

# ---------- cenario 9: vulcao mata (no ceu)
sim9 = start_keyboard()
to_sky(sim9)
poke_hold(sim9, {"_player_x": 16, "_player_y": 132, "_invuln": 0},
          0.4)
sim9.run(2.5)
check("encostar no vulcao perde 1 vida e renasce no ceu",
      sim9.var("_lives") == 2 and sim9.var("_deaths") == 1
      and sim9.var("_mode") == 1,
      "vidas=%d mortes=%d modo=%d" % (sim9.var("_lives"),
      sim9.var("_deaths"), sim9.var("_mode")))

# ---------- cenario 10: fogo do joystick comeca (modo joystick)
sim10 = Sim()
sim10.run(2)
sim10.press(1, 0x20)                    # fogo / tecla 9
sim10.run(0.5)
check("fogo comeca no modo joystick",
      sim10.var("_control_joystick_mode") == 1
      and sim10.var("_lives") == 3 and sim10.var("_mode") == 0)
sim10.poke("_invuln", 9999)
x0, y0 = sim10.var("_player_x"), sim10.var("_player_y")
sim10.hold(1, 0x10, 0.8)                # joystick direita
check("joystick direita nada", sim10.var("_player_x") >= x0 + 12,
      "player_x %d -> %d" % (x0, sim10.var("_player_x")))
sim10.hold(1, 0x04, 0.6)                # joystick baixo (bit Q)
check("joystick baixo desce no modo joystick",
      sim10.var("_player_y") >= y0 + 10,
      "player_y %d -> %d" % (y0, sim10.var("_player_y")))
y1 = sim10.var("_player_y")
sim10.hold(1, 0x02, 0.6)                # joystick cima
check("joystick cima sobe", sim10.var("_player_y") <= y1 - 10,
      "player_y %d -> %d" % (y1, sim10.var("_player_y")))
dashes0 = sim10.var("_dashes")
sim10.press(1, 0x20, 0.2)               # fogo arrancada
check("fogo do joystick da arrancada",
      sim10.var("_dashes") > dashes0,
      "arrancadas=%d" % sim10.var("_dashes"))
check("nao travou (halted=False)", not sim10.m.halted)

# ---------- cenario 11: fim de jogo e reinicio
sim11 = start_keyboard()
sim11.poke("_lives", 1)
poke_hold(sim11, {"_player_x": 15, "_player_y": 140, "_invuln": 0},
          0.4)
sim11.run(7)  # morte + faixa + tela de fim
check("ultima vida perdida: fim de jogo", sim11.var("_lives") == 0,
      "vidas=%d" % sim11.var("_lives"))
sim11.press(5, 0x02)               # M volta ao titulo
sim11.run(2.5)                      # desenho do titulo
sim11.press(5, 0x02)               # M comeca de novo
sim11.run(0.5)
check("reinicia apos o fim de jogo",
      sim11.var("_lives") == 3 and sim11.var("_level") == 1
      and sim11.var("_mode") == 0 and sim11.var("_pieces") == 0,
      "vidas=%d fase=%d modo=%d pecas=%d" % (sim11.var("_lives"),
      sim11.var("_level"), sim11.var("_mode"),
      sim11.var("_pieces")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

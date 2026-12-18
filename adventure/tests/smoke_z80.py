#!/usr/bin/env python3
"""Smoke test do binario do Adventure num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis sao lidas da memoria
pelos enderecos do .map do build (-m). Objetos: _objs, struct de
4 ints (room, x, y, lock); room -1 = com o heroi, -2 = morcego.
Dragoes: _dragons, struct de 7 ints (room, x, y, alive, timer,
home, color). _castle_open: 3 ints.

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF: se o jogo nao reescrever o reg7 a cada
varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): P/O/Q/A movem nos 4 sentidos,
     portao dourado fechado barra, desce ao campo sul, pega a
     chave amarela, solta com M, repega, volta, abre o portao
     e entra no castelo.
  2. espada plantada mata dragao plantado e pontua; um objeto
     por vez (com chave, nao pega a espada).
  3. dragao plantado sem espada engole: perde vida e renasce
     no exterior do castelo dourado.
  4. morcego plantado sobre a chave rouba a chave.
  5. ima plantado atrai objeto da sala.
  6. ponte: plantado na sala secreta com a ponte, solta junto
     a parede, atravessa e pega a chave vermelha.
  7. labirinto escuro navegando de verdade: tela quase toda
     azul com circulo de luz verde.
  8. calice plantado + portao aberto: entra no castelo, vence,
     fogo na tela de vitoria sobe o nivel.
  9. fogo do joystick comeca (modo joystick): 4 direcoes.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "adventure"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/adventure-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_room", "_carrying", "_lives",
             "_score", "_deaths", "_kills", "_unlocks", "_swaps",
             "_win_flag", "_level", "_bat_room", "_bat_carrying",
             "_castle_open", "_objs", "_dragons",
             "_control_joystick_mode", "_ticks", "_invuln_timer"):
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

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def poke_at(self, addr, value):
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def read_at(self, addr):
        v = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return v - 0x10000 if v & 0x8000 else v

    def obj(self, i):
        base = symbols["_objs"] + i * 8
        return [self.read_at(base + k * 2) for k in range(4)]

    def poke_obj(self, i, room, x, y):
        base = symbols["_objs"] + i * 8
        for k, v in enumerate((room, x, y, 0)):
            self.poke_at(base + k * 2, v)

    def dragon(self, i):
        base = symbols["_dragons"] + i * 14
        return [self.read_at(base + k * 2) for k in range(7)]

    def poke_dragon(self, i, room, x, y, alive=1):
        base = symbols["_dragons"] + i * 14
        for k, v in enumerate((room, x, y, alive)):
            self.poke_at(base + k * 2, v)

    def castle_open(self, i):
        return self.read_at(symbols["_castle_open"] + i * 2)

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


def invuln(sim):
    sim.poke("_invuln_timer", 90)


def start_keyboard(sim):
    sim.run(2)
    sim.press(5, 0x02)              # M comeca (teclado)
    sim.run(0.5)


# ---------- cenario 1: titulo, teclado, portao e chave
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
check("tela de titulo desenhada (fundo azul + castelo amarelo)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 1500,
      str(sim.colors()))
save_images(sim, "/tmp/adventure-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado, sala do castelo dourado",
      sim.var("_control_joystick_mode") == 0 and sim.var("_lives") == 3
      and sim.var("_room") == 1 and sim.var("_carrying") == -1,
      "vidas=%d sala=%d" % (sim.var("_lives"), sim.var("_room")))
check("sala CG6 desenhada (campo verde + castelo amarelo)",
      sim.colors()[0] > 8000 and sim.colors()[1] > 800,
      str(sim.colors()))
x0, y0 = sim.var("_hero_x"), sim.var("_hero_y")
sim.hold(0, 0x04, 0.4)              # P direita
check("P move para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
x1 = sim.var("_hero_x")
sim.hold(7, 0x02, 0.4)              # O esquerda
check("O move para a esquerda", sim.var("_hero_x") <= x1 - 8,
      "hero_x %d -> %d" % (x1, sim.var("_hero_x")))
sim.hold(1, 0x04, 0.4)              # Q sobe (teclado)
check("Q sobe no modo teclado", sim.var("_hero_y") <= y0 - 8,
      "hero_y %d -> %d" % (y0, sim.var("_hero_y")))
y1 = sim.var("_hero_y")
sim.hold(1, 0x01, 0.4)              # A desce
check("A desce", sim.var("_hero_y") >= y1 + 8,
      "hero_y %d -> %d" % (y1, sim.var("_hero_y")))
# portao fechado barra a entrada norte
sim.poke("_hero_x", 61)
sim.hold(1, 0x04, 3, sample=invuln)     # Q ate o portao
check("portao dourado fechado barra sem a chave",
      sim.var("_room") == 1 and sim.castle_open(0) == 0,
      "sala=%d hero_y=%d" % (sim.var("_room"), sim.var("_hero_y")))
# desce ao campo sul e pega a chave amarela
sim.hold(1, 0x01, 9, sample=invuln)     # A: sala 2, ate a chave
check("campo sul: pegou a chave amarela",
      sim.var("_room") == 2 and sim.var("_carrying") == 0,
      "sala=%d carregando=%d hero_y=%d" % (sim.var("_room"),
      sim.var("_carrying"), sim.var("_hero_y")))
sim.press(5, 0x02)                      # M solta
check("fogo (M) solta o objeto",
      sim.var("_carrying") == -1 and sim.obj(0)[0] == 2,
      "carregando=%d chave_sala=%d" % (sim.var("_carrying"),
                                       sim.obj(0)[0]))
sim.hold(1, 0x04, 0.5, sample=invuln)   # afasta
sim.hold(1, 0x01, 1.2, sample=invuln)   # volta sobre a chave
check("repegou a chave", sim.var("_carrying") == 0,
      "carregando=%d" % sim.var("_carrying"))
# volta ao castelo e abre o portao
sim.poke("_hero_x", 61)
sim.hold(1, 0x04, 10, sample=invuln)    # Q: sala 1, portao, sala 0
check("chave amarela abre o castelo dourado e entra",
      sim.castle_open(0) == 1 and sim.var("_unlocks") >= 1
      and sim.var("_room") == 0,
      "aberto=%d aberturas=%d sala=%d pontos=%d" %
      (sim.castle_open(0), sim.var("_unlocks"), sim.var("_room"),
       sim.var("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("nao travou (halted=False)", not sim.m.halted)

# previa do jogo: castelo com dragao e morcego plantados na sala
simp = Sim()
start_keyboard(simp)
simp.poke_dragon(0, 1, 36, 132)
simp.poke("_bat_room", 1)
simp.poke("_bat_x", 92)
simp.poke("_bat_y", 56)
simp.run(0.3, sample=invuln)
simp.poke("_invuln_timer", 0)
for _ in range(200):            # espera um quadro desenhado
    simp.run(0.01)
    if simp.pixel(64, 123) == 1 and simp.colors()[3] > 0:
        break
save_images(simp, PPM)
print("preview.png atualizado")
check("so o dragao da sala e desenhado (sem vazar de outra sala)",
      simp.colors()[3] <= 20, str(simp.colors()))

# ---------- cenario 2: espada mata; um objeto por vez
sim2 = Sim()
start_keyboard(sim2)
sim2.poke("_carrying", 3)
sim2.poke_obj(3, -1, 0, 0)
sim2.poke_dragon(0, 1, sim2.var("_hero_x") + 2, sim2.var("_hero_y"))
sim2.run(0.6)
check("espada mata o dragao e pontua",
      sim2.var("_kills") >= 1 and sim2.dragon(0)[3] == 0
      and sim2.var("_score") >= 100,
      "mortes_dragao=%d vivo=%d pontos=%d" % (sim2.var("_kills"),
      sim2.dragon(0)[3], sim2.var("_score")))
sim2.poke("_carrying", 0)
sim2.poke_obj(0, -1, 0, 0)
sim2.poke_obj(3, 1, sim2.var("_hero_x"), sim2.var("_hero_y"))
sim2.run(0.6, sample=invuln)
check("um objeto por vez: com a chave nao pega a espada",
      sim2.var("_carrying") == 0,
      "carregando=%d" % sim2.var("_carrying"))

# ---------- cenario 3: dragao engole, renasce
sim3 = Sim()
start_keyboard(sim3)
sim3.poke("_invuln_timer", 0)
sim3.poke_dragon(0, 1, sim3.var("_hero_x") + 2, sim3.var("_hero_y"))
sim3.run(0.6)
check("dragao engole: perde vida e renasce no castelo dourado",
      sim3.var("_deaths") >= 1 and sim3.var("_lives") == 2
      and sim3.var("_room") == 1,
      "mortes=%d vidas=%d sala=%d" % (sim3.var("_deaths"),
      sim3.var("_lives"), sim3.var("_room")))

# ---------- cenario 4: morcego rouba a chave
sim4 = Sim()
start_keyboard(sim4)
sim4.poke("_bat_room", 2)
sim4.poke("_bat_x", 54)
sim4.poke("_bat_y", 144)
sim4.run(0.8, sample=invuln)
check("morcego rouba a chave amarela",
      sim4.var("_bat_carrying") == 0 and sim4.var("_swaps") >= 1
      and sim4.obj(0)[0] == -2,
      "morcego_com=%d trocas=%d" % (sim4.var("_bat_carrying"),
                                    sim4.var("_swaps")))

# ---------- cenario 5: ima atrai
sim5 = Sim()
start_keyboard(sim5)
sim5.poke("_carrying", 4)
sim5.poke_obj(4, -1, 0, 0)
sim5.poke_obj(0, 1, 20, 120)
sim5.run(1.2, sample=invuln)
check("ima atrai a chave da sala",
      sim5.obj(0)[1] > 26,
      "chave_x 20 -> %d" % sim5.obj(0)[1])

# ---------- cenario 6: ponte atravessa a parede da sala secreta
sim6 = Sim()
start_keyboard(sim6)
sim6.poke("_room", 19)
sim6.poke("_hero_x", 61)
sim6.poke("_hero_y", 70)
sim6.poke("_carrying", 5)
sim6.poke_obj(5, -1, 0, 0)
sim6.hold(1, 0x01, 1.2, sample=invuln)  # A ate a parede
y_wall = sim6.var("_hero_y")
check("parede da sala secreta barra sem ponte",
      y_wall <= 98, "hero_y=%d" % y_wall)
sim6.press(5, 0x02)                      # solta a ponte na parede
check("soltou a ponte", sim6.var("_carrying") == -1
      and sim6.obj(5)[0] == 19)
sim6.hold(1, 0x01, 2.5, sample=invuln)  # atravessa ate a chave
check("ponte atravessa a parede e pega a chave vermelha",
      sim6.var("_hero_y") > 112 and sim6.var("_carrying") == 2,
      "hero_y=%d carregando=%d" % (sim6.var("_hero_y"),
                                   sim6.var("_carrying")))

# ---------- cenario 7: labirinto escuro navegando
sim7 = Sim()
start_keyboard(sim7)
sim7.hold(1, 0x04, 0.6, sample=invuln)  # Q: alinha com o vao oeste
sim7.hold(7, 0x02, 2.2, sample=invuln)  # O: campo oeste
sim7.poke("_hero_x", 64)
sim7.hold(1, 0x01, 7, sample=invuln)    # A: sudoeste, escuro
check("chegou ao labirinto escuro",
      sim7.var("_room") == 10, "sala=%d" % sim7.var("_room"))
sim7.run(0.5, sample=invuln)
cols = sim7.colors()
check("escuro: tela azul com circulo de luz verde",
      cols[2] > 14000 and 300 < cols[0] < 6000, str(cols))

# ---------- cenario 8: calice vence e sobe o nivel
sim8 = Sim()
start_keyboard(sim8)
sim8.poke_at(symbols["_castle_open"], 1)
sim8.poke("_carrying", 6)
sim8.poke_obj(6, -1, 0, 0)
sim8.poke("_hero_x", 61)
sim8.poke("_hero_y", 40)
sim8.hold(1, 0x04, 2, sample=invuln)    # Q: entra com o calice
check("calice no castelo dourado vence",
      sim8.var("_win_flag") == 1 and sim8.var("_room") == 0
      and sim8.var("_score") >= 500,
      "win=%d sala=%d pontos=%d" % (sim8.var("_win_flag"),
      sim8.var("_room"), sim8.var("_score")))
sim8.press(5, 0x02)                      # fogo na tela de vitoria
sim8.run(0.5)
check("vitoria sobe o nivel (dificuldade)",
      sim8.var("_level") == 2, "nivel=%d" % sim8.var("_level"))

# ---------- cenario 9: fogo comeca no modo joystick
sim9 = Sim()
sim9.run(2)
sim9.press(1, 0x20)                      # fogo / tecla 9
sim9.run(0.5)
check("fogo comeca no modo joystick",
      sim9.var("_control_joystick_mode") == 1
      and sim9.var("_lives") == 3 and sim9.var("_room") == 1)
x0, y0 = sim9.var("_hero_x"), sim9.var("_hero_y")
sim9.hold(1, 0x10, 0.4)                  # joystick direita
check("joystick direita move", sim9.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim9.var("_hero_x")))
x1 = sim9.var("_hero_x")
sim9.hold(1, 0x08, 0.4)                  # joystick esquerda
check("joystick esquerda move", sim9.var("_hero_x") <= x1 - 8,
      "hero_x %d -> %d" % (x1, sim9.var("_hero_x")))
sim9.hold(1, 0x02, 0.4)                  # joystick cima
check("joystick cima move", sim9.var("_hero_y") <= y0 - 8,
      "hero_y %d -> %d" % (y0, sim9.var("_hero_y")))
y1 = sim9.var("_hero_y")
sim9.hold(1, 0x04, 0.4)                  # joystick baixo (Q eletrico)
check("joystick baixo move no modo joystick",
      sim9.var("_hero_y") >= y1 + 8,
      "hero_y %d -> %d" % (y1, sim9.var("_hero_y")))
check("nao travou no joystick (halted=False)", not sim9.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

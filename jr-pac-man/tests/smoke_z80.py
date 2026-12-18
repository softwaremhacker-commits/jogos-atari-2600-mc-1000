#!/usr/bin/env python3
"""Smoke test do binario do JR. PAC-MAN num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): P/O movem com rolagem da
     camera seguindo o Jr., Q sobe, A desce, come pastilhas e
     pontua, fantasmas saem da casa em tempos diferentes,
     dispersao inicial.
  2. energizante: fantasmas azuis, come um (200) e outro em
     sequencia (400), olhos voltam para a casa.
  3. sem tunel: na borda esquerda o Jr. para na parede.
  4. brinquedo: aparece apos 40 pastilhas, passeia transformando
     pastilhas em maiores (50 pontos) e e comido.
  5. vida extra aos 10.000 e fase limpa -> fase 2, labirinto 2.
  6. morte: fantasma pega o Jr., perde vida e renasce.
  7. fogo do joystick comeca (modo joystick): direita move e
     rola a camera, baixo (bit Q) desce.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "jrpacman"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/jrpacman-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_level", "_maze_no", "_dots_left",
             "_dots_eaten", "_jr_x", "_jr_y", "_jr_dir",
             "_ghost_x", "_ghost_y", "_ghost_state", "_ghost_mode",
             "_wave_mode", "_fright_timer", "_chain_count",
             "_ghosts_eaten", "_toy_active", "_toy_x",
             "_toy_y", "_toy_eaten", "_deaths", "_cam_x",
             "_scroll_count", "_big_dots_made", "_big_dots_eaten",
             "_extra_lives", "_control_joystick_mode", "_ticks"):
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

    def varu(self, name, idx=0):
        addr = symbols[name] + idx * 2
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def poke(self, name, value, idx=0):
        addr = symbols[name] + idx * 2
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
            if isinstance(value, tuple):
                s.poke(name, value[0], value[1])
            else:
                s.poke(name, value)
    sim.run(sec, sample=sample)


def start_keyboard():
    sim = Sim()
    sim.run(4)                          # desenho do titulo (~3 s)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(4)                          # desenho + PRONTA! (~3 s)
    return sim


# ---------- cenario 1: titulo, M comeca, mover/rolar/comer/casa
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
check("tela de titulo desenhada (painel azul + fundo verde)",
      sim.colors()[2] > 3000 and sim.colors()[0] > 3000,
      str(sim.colors()))
save_images(sim, "/tmp/jrpacman-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(4)                              # desenho + PRONTO!
check("M comeca no modo teclado: fase 1, 3 vidas, 209 pastilhas",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_lives") == 3
      and sim.var("_maze_no") == 0
      and 200 <= sim.var("_dots_left") <= 209,
      "fase=%d vidas=%d pastilhas=%d" % (sim.var("_level"),
      sim.var("_lives"), sim.var("_dots_left")))
check("labirinto CG6 desenhado (verde + amarelo + vermelho)",
      sim.colors()[0] > 8000 and sim.colors()[1] > 300
      and sim.colors()[3] > 2000, str(sim.colors()))
check("camera centrada no Jr. no inicio",
      40 <= sim.var("_jr_x") - sim.var("_cam_x") <= 80,
      "jr_x=%d cam_x=%d" % (sim.var("_jr_x"), sim.var("_cam_x")))
check("dispersao no inicio da fase", sim.var("_wave_mode") == 0
      and sim.var("_ghost_mode") == 0)
check("perseguidor e emboscador fora da casa; outros esperando",
      sim.var("_ghost_state", 0) == 2
      and sim.var("_ghost_state", 1) in (1, 2)
      and sim.var("_ghost_state", 2) == 0
      and sim.var("_ghost_state", 3) == 0,
      "estados=%s" % [sim.var("_ghost_state", i) for i in range(4)])
x0 = sim.var("_jr_x")
cam0 = sim.var("_cam_x")
sim.hold(0, 0x04, 1.4)                  # P direita: Jr. anda e camera rola
check("P move para a direita comendo pastilhas",
      sim.var("_jr_x") >= x0 + 16 and sim.varu("_score") > 0
      and sim.var("_dots_eaten") > 0,
      "jr_x %d -> %d pontos=%d" % (x0, sim.var("_jr_x"),
      sim.varu("_score")))
check("camera rolou seguindo o Jr. (labirinto maior que a tela)",
      sim.var("_cam_x") > cam0 and sim.var("_scroll_count") > 0
      and 0 <= sim.var("_jr_x") - sim.var("_cam_x") <= 120,
      "cam_x %d -> %d rolados=%d" % (cam0, sim.var("_cam_x"),
      sim.var("_scroll_count")))
check("placar espelhado nas variaveis do modo de jogo",
      mem[0x123] == min(255, sim.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (mem[0x123], sim.varu("_score")))
cam1 = sim.var("_cam_x")
sim.hold(7, 0x02, 1.4)                  # O esquerda: camera volta
check("camera rola de volta para a esquerda",
      sim.var("_cam_x") < cam1,
      "cam_x %d -> %d" % (cam1, sim.var("_cam_x")))
# Q sobe a partir da casa de partida (13,18); A desce de volta
poke_hold(sim, {"_jr_x": 104, "_jr_y": 144, "_jr_dir": 3, "_jr_want": 3, "_cam_x": 44}, 0.15)
sim.hold(1, 0x04, 0.5)                  # Q sobe (modo teclado)
check("Q sobe no modo teclado", sim.var("_jr_y") <= 144 - 8,
      "jr_y=%d" % sim.var("_jr_y"))
sim.hold(1, 0x01, 0.5)                  # A desce
check("A desce", sim.var("_jr_y") >= 136,
      "jr_y=%d" % sim.var("_jr_y"))
sim.run(4)
check("flanqueador saiu da casa depois do emboscador",
      sim.var("_ghost_state", 2) in (1, 2, 3),
      "estado=%d" % sim.var("_ghost_state", 2))
sim.run(5)
check("timido saiu da casa por ultimo",
      sim.var("_ghost_state", 3) in (1, 2, 3),
      "estado=%d" % sim.var("_ghost_state", 3))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo (maquina fresca): Jr. no meio, brinquedo passeando
simp = start_keyboard()
simp.poke("_dots_eaten", 39)
simp.hold(0, 0x04, 0.6)                 # come a 40a: brinquedo sai
simp.run(1.2)
best = (0, None)
for _ in range(20):
    simp.run(0.02)
    red = simp.colors()[3]
    if red > best[0]:
        best = (red, bytes(simp.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# ---------- cenario 2: energizante, azuis, cadeia 200/400, olhos
sim2 = start_keyboard()
poke_hold(sim2, {"_jr_x": 8, "_jr_y": 24, "_cam_x": 0}, 0.3)   # energizante (1,3)
check("energizante deixa fantasmas azuis (modo 2, timer > 0)",
      sim2.var("_ghost_mode") == 2 and sim2.var("_fright_timer") > 60,
      "modo=%d timer=%d" % (sim2.var("_ghost_mode"),
      sim2.var("_fright_timer")))
score0 = sim2.varu("_score")
sim2.poke("_ghost_state", 2, 0)
poke_hold(sim2, {"_ghost_x": (sim2.var("_jr_x"), 0),
                 "_ghost_y": (sim2.var("_jr_y"), 0)}, 0.4)
sim2.run(0.8)
check("fantasma azul comido vale 200 e vira olhos",
      sim2.var("_ghosts_eaten") == 1
      and sim2.varu("_score") >= score0 + 200
      and sim2.var("_ghost_state", 0) in (3, 4, 1),
      "comidos=%d pontos=%d estado=%d" % (sim2.var("_ghosts_eaten"),
      sim2.varu("_score"), sim2.var("_ghost_state", 0)))
score1 = sim2.varu("_score")
sim2.poke("_ghost_state", 2, 1)
poke_hold(sim2, {"_ghost_x": (sim2.var("_jr_x"), 1),
                 "_ghost_y": (sim2.var("_jr_y"), 1)}, 0.4)
sim2.run(0.8)
check("segundo fantasma na sequencia vale 400",
      sim2.var("_ghosts_eaten") == 2
      and sim2.varu("_score") >= score1 + 400,
      "comidos=%d pontos=%d" % (sim2.var("_ghosts_eaten"),
      sim2.varu("_score")))
sim2.run(8)
check("olhos voltaram e fantasma saiu da casa de novo",
      sim2.var("_ghost_state", 0) in (1, 2),
      "estado=%d pos=(%d,%d)" % (sim2.var("_ghost_state", 0),
      sim2.var("_ghost_x", 0), sim2.var("_ghost_y", 0)))

# ---------- cenario 3: sem tunel (borda e parede)
sim3 = start_keyboard()
poke_hold(sim3, {"_jr_x": 8, "_jr_y": 72, "_jr_dir": 2, "_jr_want": 2}, 0.15)
sim3.hold(7, 0x02, 1.2)                 # O esquerda contra a borda
check("sem tunel: Jr. para na parede da borda esquerda",
      sim3.var("_jr_x") >= 8 and sim3.var("_jr_x") < 40
      and sim3.var("_cam_x") == 0,
      "jr_x=%d cam_x=%d" % (sim3.var("_jr_x"), sim3.var("_cam_x")))

# ---------- cenario 4: brinquedo transforma pastilhas e e comido
sim4 = start_keyboard()
poke_hold(sim4, {"_dots_eaten": 39, "_jr_x": 104, "_jr_y": 144, "_cam_x": 44}, 0.15)
sim4.hold(0, 0x04, 0.8)                 # 40a pastilha: brinquedo sai
check("brinquedo sai da casa apos 40 pastilhas",
      sim4.var("_toy_active") == 1,
      "ativo=%d pos=(%d,%d)" % (sim4.var("_toy_active"),
      sim4.var("_toy_x"), sim4.var("_toy_y")))
tx0, ty0 = sim4.var("_toy_x"), sim4.var("_toy_y")
sim4.run(3)
check("brinquedo passeia transformando pastilhas em maiores",
      sim4.var("_toy_active") == 1
      and (sim4.var("_toy_x") != tx0 or sim4.var("_toy_y") != ty0)
      and sim4.var("_big_dots_made") > 0,
      "pos=(%d,%d) maiores=%d" % (sim4.var("_toy_x"),
      sim4.var("_toy_y"), sim4.var("_big_dots_made")))
# pastilha maior vale 50: poe o brinquedo sobre uma pastilha e o Jr. nela
poke_hold(sim4, {"_toy_x": 40, "_toy_y": 8, "_jr_x": 104,
                 "_jr_y": 144, "_cam_x": 44}, 0.3)  # brinquedo na casa (5,1)
score0 = sim4.varu("_score")
big0 = sim4.var("_big_dots_eaten")
poke_hold(sim4, {"_jr_x": 40, "_jr_y": 8, "_cam_x": 0,
                 "_toy_x": 200, "_toy_y": 144}, 0.4)
check("pastilha maior comida vale 50",
      sim4.var("_big_dots_eaten") > big0
      and sim4.varu("_score") >= score0 + 50,
      "maiores comidas=%d pontos=%d" % (sim4.var("_big_dots_eaten"),
      sim4.varu("_score")))
score0 = sim4.varu("_score")
sim4.poke("_toy_active", 1)
poke_hold(sim4, {"_toy_x": sim4.var("_jr_x"),
                 "_toy_y": sim4.var("_jr_y")}, 0.4)
check("brinquedo comido pontua (balao = 100)",
      sim4.var("_toy_eaten") == 1
      and sim4.varu("_score") >= score0 + 100,
      "brinquedos=%d pontos=%d" % (sim4.var("_toy_eaten"),
      sim4.varu("_score")))

# ---------- cenario 5: vida extra e fase limpa -> labirinto 2
sim5 = start_keyboard()
sim5.poke("_score", 9990)
poke_hold(sim5, {"_jr_x": 104, "_jr_y": 144, "_cam_x": 44}, 0.15)
sim5.hold(0, 0x04, 0.8)
check("vida extra aos 10.000 pontos",
      sim5.var("_extra_lives") == 1 and sim5.var("_lives") == 4,
      "extras=%d vidas=%d pontos=%d" % (sim5.var("_extra_lives"),
      sim5.var("_lives"), sim5.varu("_score")))
sim5.poke("_dots_left", 1)
poke_hold(sim5, {"_jr_x": 104, "_jr_y": 144, "_cam_x": 44}, 0.15)
sim5.hold(0, 0x04, 0.8)                 # come a "ultima" pastilha
sim5.run(9)                             # FASE LIMPA + PRONTO!
check("fase limpa avanca para a fase 2 no labirinto 2",
      sim5.var("_level") == 2 and sim5.var("_maze_no") == 1
      and sim5.var("_dots_left") > 150,
      "fase=%d labirinto=%d pastilhas=%d" % (sim5.var("_level"),
      sim5.var("_maze_no"), sim5.var("_dots_left")))

# ---------- cenario 6: morte e renascimento
sim6 = start_keyboard()
sim6.poke("_ghost_state", 2, 0)
poke_hold(sim6, {"_ghost_x": (sim6.var("_jr_x"), 0),
                 "_ghost_y": (sim6.var("_jr_y"), 0)}, 0.3)
sim6.run(7)                             # animacao + PRONTO!
check("fantasma pega o Jr.: perde vida e renasce",
      sim6.var("_deaths") == 1 and sim6.var("_lives") == 2,
      "mortes=%d vidas=%d" % (sim6.var("_deaths"), sim6.var("_lives")))

# ---------- cenario 7: fogo do joystick comeca (modo joystick)
sim7 = Sim()
sim7.run(4)
sim7.press(1, 0x20)                     # fogo / tecla 9
sim7.run(4)
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var("_lives") == 3 and sim7.var("_level") == 1)
x0 = sim7.var("_jr_x")
cam0 = sim7.var("_cam_x")
sim7.hold(1, 0x10, 1.0)                 # joystick direita
check("joystick direita move e rola a camera",
      sim7.var("_jr_x") >= x0 + 8 and sim7.var("_cam_x") > cam0,
      "jr_x %d -> %d cam_x %d -> %d" % (x0, sim7.var("_jr_x"),
      cam0, sim7.var("_cam_x")))
poke_hold(sim7, {"_jr_x": 104, "_jr_y": 136, "_cam_x": 44}, 0.15)  # casa (13,17)
sim7.hold(1, 0x04, 0.5)                 # joystick baixo (bit Q)
check("joystick baixo desce no modo joystick",
      sim7.var("_jr_y") >= 136 + 8, "jr_y=%d" % sim7.var("_jr_y"))
check("nao travou (halted=False)", not sim7.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

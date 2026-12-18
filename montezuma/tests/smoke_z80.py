#!/usr/bin/env python3
"""Smoke test do binario do MONTEZUMA'S REVENGE num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): sala 1/nivel 1/3 vidas,
     P corre, Q pula, cruza p/ sala 2 e pega a chave amarela.
  2. porta amarela barra sem chave; com a chave abre e consome.
  3. escada do poco vertical sobe de sala; corda agarra e sobe.
  4. sala escura sem tocha x com tocha; queda alta mata.
  5. espada mata inimigo, amuleto protege, esteira empurra,
     espinhos matam.
  6. idolo sobe de nivel; nivel 2 escurece mais salas.
  7. fogo do joystick comeca: direita corre, cima pula,
     baixo desce a escada do poco.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "montezuma"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/montezuma-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_room_no", "_score", "_lives",
             "_level", "_keys_mask", "_has_torch", "_has_sword",
             "_has_amulet", "_doors_open", "_treasures_found",
             "_hero_state", "_jumps_count", "_deaths_count",
             "_dark_room", "_enemy0_x", "_enemy_alive", "_invuln",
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
    checks.append(bool(ok))
    print(("OK  " if ok else "FALHA"), name, detail)



def poke_hold(sim, values, sec=0.25):
    def raw(vals, secs):
        def sample(s):
            for name, value in vals.items():
                s.poke(name, value)
        sim.run(secs, sample=sample)
    if "_room_no" not in values:
        raw(values, sec)
        return
    # poke de sala pode cair entre setup_room e draw_scene do
    # quadro (drawn_room vira a sala alvo com a sala velha em
    # cache): confere o cache e repete com outra fase se preciso
    room = values["_room_no"]
    expected = bytes(sim.m.memory[symbols["_rooms"] + room * 15:
                                  symbols["_rooms"] + room * 15 + 15])
    for attempt in range(8):
        sim.run(0.008 * (attempt + 1))
        raw(values, sec)
        if bytes(sim.m.memory[symbols["_cur"]:
                              symbols["_cur"] + 15]) == expected:
            return
        other = dict(values)
        other["_room_no"] = room ^ 8
        other["_hero_x"] = 8
        other["_hero_y"] = 174
        other["_hero_state"] = 0
        other["_invuln"] = 999
        raw(other, 0.15)


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


# ---------- cenario 1: titulo, M comeca, correr/pular/sala vizinha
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
check("tela de titulo desenhada (piramide azul + amarelo)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 500,
      str(sim.colors()))
best = (0, None)
for _ in range(30):
    sim.run(0.02)
    yellow = sum(1 for y in range(182, 190) for x in range(116)
                 if sim.pixel(x, y) == 1)
    if yellow > best[0]:
        best = (yellow, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class SnapTitle:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(SnapTitle(), "/tmp/montezuma-title.ppm",
            "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: sala 1, nivel 1, 3 vidas, 0 pts",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_room_no") == 0 and sim.var("_level") == 1
      and sim.var("_lives") == 3 and sim.varu("_score") == 0,
      "sala=%d nivel=%d vidas=%d" % (sim.var("_room_no"),
      sim.var("_level"), sim.var("_lives")))
check("sala CG6 desenhada (azul + amarelo + vermelho + verde)",
      sim.colors()[2] > 5000 and sim.colors()[1] > 500
      and sim.colors()[3] > 200 and sim.colors()[0] > 50,
      str(sim.colors()))
x0, y0 = sim.var("_hero_x"), sim.var("_hero_y")
sim.hold(0, 0x04, 0.8)                  # P direita
check("P corre para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
sim.poke("_hero_x", 60)
sim.run(0.3)
y_ground = sim.var("_hero_y")
jumps0 = sim.var("_jumps_count")
min_y = [y_ground]
sim.pressed[1] = 0x04                   # Q pula (modo teclado)
sim.run(0.5, sample=lambda s: min_y.__setitem__(
    0, min(min_y[0], s.var("_hero_y"))))
sim.pressed[1] = 0
sim.run(0.8)
check("Q pula sem cancelar (sobe e volta ao chao)",
      sim.var("_jumps_count") > jumps0 and min_y[0] <= y_ground - 12
      and sim.var("_hero_y") == y_ground,
      "hero_y %d -> min %d -> %d" % (y_ground, min_y[0],
      sim.var("_hero_y")))
sim.poke("_hero_x", 104)
sim.hold(0, 0x04, 2.0)
check("cruza para a sala vizinha e pega a chave amarela",
      sim.var("_room_no") >= 1 and (sim.var("_keys_mask") & 1),
      "sala=%d chaves=%d pontos=%d" % (sim.var("_room_no"),
      sim.var("_keys_mask"), sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: sala 3 (porta amarela, aranha, gema) com heroi
poke_hold(sim, {"_room_no": 2, "_hero_x": 20, "_hero_y": 174,
                "_invuln": 999}, 0.2)
sim.run(0.6)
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

# ---------- cenario 2: porta amarela com e sem chave
sim2 = start_keyboard()
poke_hold(sim2, {"_room_no": 2, "_hero_x": 96, "_hero_y": 174,
                 "_keys_mask": 0, "_invuln": 999}, 0.2)
sim2.hold(0, 0x04, 1.5)                 # P contra a porta fechada
check("sem a chave, a porta amarela barra a saida",
      sim2.var("_room_no") == 2 and sim2.var("_hero_x") <= 108,
      "sala=%d hero_x=%d" % (sim2.var("_room_no"),
      sim2.var("_hero_x")))
sim2.poke("_keys_mask", 1)  # poke unico: a porta consome
sim2.hold(0, 0x04, 1.5)
check("chave amarela abre a porta amarela e e consumida",
      sim2.var("_room_no") == 3 and sim2.var("_keys_mask") == 0
      and (sim2.var("_doors_open") & (1 << 2)),
      "sala=%d chaves=%d portas=%d vidas=%d x=%d pts=%d" %
      (sim2.var("_room_no"), sim2.var("_keys_mask"),
       sim2.var("_doors_open"), sim2.var("_lives"),
       sim2.var("_hero_x"), sim2.varu("_score")))

# ---------- cenario 3: escada pelo poco vertical e corda
sim3 = start_keyboard()
poke_hold(sim3, {"_room_no": 4, "_hero_x": 24, "_hero_y": 174,
                 "_invuln": 999}, 0.2)
sim3.hold(1, 0x04, 3.0)                 # Q sobe a escada (teclado)
check("escada do poco sobe para a sala de cima",
      sim3.var("_room_no") == 0,
      "sala=%d hero_y=%d estado=%d" % (sim3.var("_room_no"),
      sim3.var("_hero_y"), sim3.var("_hero_state")))
poke_hold(sim3, {"_room_no": 9, "_hero_x": 24, "_hero_y": 174,
                 "_hero_state": 0, "_has_torch": 1,
                 "_invuln": 999}, 0.2)
sim3.hold(1, 0x04, 1.2)                 # Q agarra e sobe a corda
check("corda: agarra e sobe",
      sim3.var("_hero_state") == 2 and sim3.var("_hero_y") < 150,
      "estado=%d hero_y=%d" % (sim3.var("_hero_state"),
      sim3.var("_hero_y")))

# ---------- cenario 4: sala escura, tocha, queda alta
sim4 = start_keyboard()
poke_hold(sim4, {"_room_no": 9, "_hero_x": 60, "_hero_y": 174,
                 "_has_torch": 0, "_invuln": 999}, 0.3)
sim4.run(0.3)
check("sala escura sem tocha fica quase toda azul",
      sim4.var("_dark_room") == 1 and sim4.colors()[2] > 20000,
      "escuro=%d cores=%s" % (sim4.var("_dark_room"), sim4.colors()))
poke_hold(sim4, {"_has_torch": 1}, 0.3)
sim4.run(0.3)
check("com tocha a sala escura acende",
      sim4.var("_dark_room") == 0 and sim4.colors()[1] > 500,
      "escuro=%d cores=%s" % (sim4.var("_dark_room"), sim4.colors()))
poke_hold(sim4, {"_room_no": 0, "_hero_x": 60, "_hero_y": 174,
                 "_invuln": 0}, 0.2)
sim4.poke("_hero_y", 20)                # solta de bem alto
sim4.run(2.0)
check("queda alta mata e renasce na mesma sala",
      sim4.var("_lives") == 2 and sim4.var("_deaths_count") == 1
      and sim4.var("_room_no") == 0,
      "vidas=%d mortes=%d" % (sim4.var("_lives"),
      sim4.var("_deaths_count")))

# ---------- cenario 5: espada mata, amuleto protege, esteira/espinhos
sim5 = start_keyboard()
poke_hold(sim5, {"_room_no": 1, "_hero_x": 8, "_hero_y": 174,
                 "_has_sword": 1}, 0.3)
sim5.run(1.0, sample=lambda s: (s.poke("_hero_x", s.var("_enemy0_x")),
                                s.poke("_hero_y", 174)))
check("espada mata o inimigo e e consumida (+300)",
      sim5.var("_has_sword") == 0 and sim5.var("_enemy_alive") == 0
      and sim5.varu("_score") >= 300 and sim5.var("_lives") == 3,
      "espada=%d vivos=%d pontos=%d" % (sim5.var("_has_sword"),
      sim5.var("_enemy_alive"), sim5.varu("_score")))
poke_hold(sim5, {"_room_no": 7, "_hero_x": 8, "_hero_y": 174,
                 "_has_amulet": 1, "_invuln": 0}, 0.3)
sim5.run(1.0, sample=lambda s: (s.poke("_hero_x", s.var("_enemy0_x")),
                                s.poke("_hero_y", 174)))
check("amuleto protege do inimigo e e consumido",
      sim5.var("_has_amulet") == 0 and sim5.var("_lives") == 3,
      "amuleto=%d vidas=%d invuln=%d x=%d ex=%d estado=%d sala=%d" %
      (sim5.var("_has_amulet"), sim5.var("_lives"),
       sim5.var("_invuln"), sim5.var("_hero_x"),
       sim5.var("_enemy0_x"), sim5.var("_hero_state"),
       sim5.var("_room_no")))
poke_hold(sim5, {"_room_no": 5, "_hero_x": 44, "_hero_y": 174,
                 "_invuln": 999}, 0.2)
x0 = sim5.var("_hero_x")
sim5.run(1.0)
check("esteira empurra o explorador parado",
      sim5.var("_hero_x") < x0 - 4,
      "hero_x %d -> %d" % (x0, sim5.var("_hero_x")))
poke_hold(sim5, {"_room_no": 3, "_hero_x": 60, "_hero_y": 174,
                 "_invuln": 999}, 0.2)
sim5.run(1.0)
check("espinhos matam mesmo invulneravel",
      sim5.var("_lives") == 2,
      "vidas=%d mortes=%d" % (sim5.var("_lives"),
      sim5.var("_deaths_count")))

# ---------- cenario 6: idolo sobe de nivel (mais escuridao)
sim6 = start_keyboard()
poke_hold(sim6, {"_room_no": 15, "_hero_x": 20, "_hero_y": 174,
                 "_has_torch": 1, "_invuln": 999}, 0.2)
sim6.hold(0, 0x04, 4.0)                 # anda ate o idolo (x=40)
check("pegar o idolo sobe de nivel e volta a sala 1",
      sim6.var("_level") == 2 and sim6.var("_room_no") == 0
      and sim6.varu("_score") >= 2000,
      "nivel=%d sala=%d pontos=%d" % (sim6.var("_level"),
      sim6.var("_room_no"), sim6.varu("_score")))
poke_hold(sim6, {"_room_no": 8, "_hero_x": 60, "_hero_y": 174,
                 "_has_torch": 0, "_invuln": 999}, 0.3)
sim6.run(0.3)
check("nivel 2 tem mais salas escuras (sala 9 escurece)",
      sim6.var("_dark_room") == 1,
      "escuro=%d" % sim6.var("_dark_room"))

# ---------- cenario 7: fogo do joystick comeca (modo joystick)
sim7 = Sim()
sim7.run(2)
sim7.press(1, 0x20)                     # fogo / tecla 9
sim7.run(0.5)
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var("_lives") == 3 and sim7.var("_room_no") == 0)
x0 = sim7.var("_hero_x")
sim7.hold(1, 0x10, 0.8)                 # joystick direita
check("joystick direita corre", sim7.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim7.var("_hero_x")))
sim7.poke("_hero_x", 60)
sim7.run(0.3)
jumps0 = sim7.var("_jumps_count")
sim7.press(1, 0x02, 0.2)                # joystick cima pula
sim7.run(0.8)
check("joystick cima pula", sim7.var("_jumps_count") > jumps0,
      "pulos=%d" % sim7.var("_jumps_count"))
poke_hold(sim7, {"_hero_x": 24, "_hero_y": 174}, 0.2)
sim7.hold(1, 0x04, 2.0)                 # joystick baixo (bit Q)
check("joystick baixo desce a escada do poco p/ sala de baixo",
      sim7.var("_room_no") == 4,
      "sala=%d hero_y=%d estado=%d" % (sim7.var("_room_no"),
      sim7.var("_hero_y"), sim7.var("_hero_state")))
check("nao travou (halted=False)", not sim7.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

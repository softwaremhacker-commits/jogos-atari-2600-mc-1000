#!/usr/bin/env python3
"""Smoke test do binario do MOUNTAIN KING num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m).

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF (IOA entrada, IOB saida): o latch de
linha (reg 14) so e aceito com IOA saida e a leitura da matriz
(reg 15) so devolve dados com IOB entrada. Se o jogo nao
reescrever o reg7 a cada varredura, nenhuma tecla aparece. O
volume da musica-guia e conferido no registrador 9 do AY
(canal B): baixo longe da chama, alto perto dela.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): base da montanha, musica
     baixa longe da chama, P corre com rolagem da camera, Q
     pula, diamante pego, escada desce para a caverna.
  2. perto da chama a musica sobe (reg9 do AY); pegar a chama.
  3. coroa nao sai do templo sem a chama; com a chama, pega.
  4. morcego rouba a coroa, larga no ninho, heroi recupera.
  5. coroacao no pico sobe de nivel; bau, aranha mata, lava
     mata, tempo acabando perde vida.
  6. fogo do joystick comeca: direita corre, cima pula, baixo
     desce a escada para a caverna.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "mountain-king"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/mountain-king-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_cam_x", "_cam_y", "_score",
             "_lives", "_level", "_time_left", "_has_flame",
             "_has_crown", "_crown_state", "_crown_x", "_crown_y",
             "_flame_dist", "_music_vol", "_treasures_found",
             "_hero_state", "_jumps_count", "_deaths_count",
             "_crowned_count", "_invuln",
             "_control_joystick_mode", "_ticks",
             "_crown_cooldown", "_bat_x", "_bat_y", "_enemy_x"):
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


# ---------- cenario 1: titulo, M comeca, correr/rolar/pular/escada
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
check("tela de titulo desenhada (noite azul + amarelo)",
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


save_images(SnapTitle(), "/tmp/mountain-king-title.ppm",
            "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: base, nivel 1, 3 vidas, tempo",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_lives") == 3
      and sim.var("_hero_x") == 24 and sim.var("_time_left") > 230,
      "x=%d nivel=%d vidas=%d tempo=%d" % (sim.var("_hero_x"),
      sim.var("_level"), sim.var("_lives"), sim.var("_time_left")))
check("longe da chama, musica-guia baixa (volume e reg9 do AY)",
      sim.var("_music_vol") <= 3 and sim.ay_regs[9] <= 3
      and sim.var("_flame_dist") > 600,
      "vol=%d reg9=%d dist=%d" % (sim.var("_music_vol"),
      sim.ay_regs[9], sim.var("_flame_dist")))
check("encosta CG6 desenhada (azul + verde + amarelo + vermelho)",
      sim.colors()[2] > 5000 and sim.colors()[0] > 200
      and sim.colors()[1] > 200 and sim.colors()[3] > 50,
      str(sim.colors()))
x0, cam0 = sim.var("_hero_x"), sim.var("_cam_x")
sim.hold(0, 0x04, 2.5)                  # P direita, com rolagem
check("P corre e a camera rola junto",
      sim.var("_hero_x") >= x0 + 40 and sim.var("_cam_x") > cam0,
      "hero_x %d -> %d cam_x %d -> %d" % (x0, sim.var("_hero_x"),
      cam0, sim.var("_cam_x")))
check("diamante da encosta pego (+500)",
      sim.var("_treasures_found") >= 1 and sim.varu("_score") >= 500,
      "tesouros=%d pontos=%d" % (sim.var("_treasures_found"),
      sim.varu("_score")))
poke_hold(sim, {"_hero_x": 24, "_hero_y": 274, "_invuln": 999}, 0.2)
y_ground = sim.var("_hero_y")
jumps0 = sim.var("_jumps_count")
min_y = [y_ground]
sim.pressed[1] = 0x04                   # Q pula (modo teclado)
sim.run(0.8, sample=lambda s: min_y.__setitem__(
    0, min(min_y[0], s.var("_hero_y"))))
sim.pressed[1] = 0
sim.run(1.5)
check("Q pula sem cancelar (sobe e volta ao chao)",
      sim.var("_jumps_count") > jumps0 and min_y[0] <= y_ground - 12
      and sim.var("_hero_y") == y_ground,
      "hero_y %d -> min %d -> %d" % (y_ground, min_y[0],
      sim.var("_hero_y")))
poke_hold(sim, {"_hero_x": 64, "_hero_y": 274, "_invuln": 999,
                "_hero_state": 0}, 0.2)
sim.run(0.8)
sim.hold(1, 0x01, 2.0)                  # A desce a escada
check("escada desce da base para a caverna",
      sim.var("_hero_state") == 1 and sim.var("_hero_y") > 330,
      "estado=%d hero_y=%d" % (sim.var("_hero_state"),
      sim.var("_hero_y")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: templo/encosta leste com chama e coroa
poke_hold(sim, {"_hero_x": 520, "_hero_y": 114, "_has_flame": 1,
                "_has_crown": 1, "_crown_state": 1,
                "_crown_cooldown": 9999, "_invuln": 0,
                "_hero_state": 0}, 0.2)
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

# ---------- cenario 2: musica sobe perto da chama; pegar a chama
sim2 = start_keyboard()
poke_hold(sim2, {"_hero_x": 680, "_hero_y": 402, "_invuln": 999}, 0.3)
sim2.run(0.5)
check("perto da chama, musica-guia alta (volume e reg9 do AY)",
      sim2.var("_music_vol") >= 12 and sim2.ay_regs[9] >= 12,
      "vol=%d reg9=%d dist=%d" % (sim2.var("_music_vol"),
      sim2.ay_regs[9], sim2.var("_flame_dist")))
sim2.hold(0, 0x04, 1.5)                 # P ate a chama (x=700)
check("pegar a chama do espirito (+1000)",
      sim2.var("_has_flame") == 1 and sim2.varu("_score") >= 1000,
      "chama=%d pontos=%d x=%d" % (sim2.var("_has_flame"),
      sim2.varu("_score"), sim2.var("_hero_x")))

# ---------- cenario 3: coroa so com a chama
sim3 = start_keyboard()
poke_hold(sim3, {"_hero_x": 528, "_hero_y": 114, "_invuln": 999}, 0.4)
sim3.run(0.4)
check("sem a chama, a coroa nao sai do templo",
      sim3.var("_has_crown") == 0 and sim3.var("_crown_state") == 0,
      "coroa=%d estado=%d" % (sim3.var("_has_crown"),
      sim3.var("_crown_state")))
poke_hold(sim3, {"_has_flame": 1}, 0.4)
check("com a chama, pega a coroa no telhado do templo",
      sim3.var("_has_crown") == 1 and sim3.var("_crown_state") == 1,
      "coroa=%d estado=%d pontos=%d" % (sim3.var("_has_crown"),
      sim3.var("_crown_state"), sim3.varu("_score")))

# ---------- cenario 4: morcego rouba, larga no ninho, recupera
sim4 = start_keyboard()
poke_hold(sim4, {"_hero_x": 660, "_hero_y": 114, "_has_flame": 1,
                 "_invuln": 999}, 0.2)
sim4.poke("_has_crown", 1)
sim4.poke("_crown_state", 1)
sim4.poke("_crown_cooldown", 0)
# mantem o morcego do ceu sobre o heroi ate o mergulho roubar
sim4.run(4.0, sample=lambda s: (s.poke("_bat_x", s.var("_hero_x")),
                                s.poke("_bat_y", 114),
                                s.poke("_hero_x", 660),
                                s.poke("_hero_y", 114),
                                s.poke("_crown_cooldown", 0)))
check("morcego rouba a coroa do heroi",
      sim4.var("_has_crown") == 0 and sim4.var("_crown_state") == 2,
      "coroa=%d estado=%d" % (sim4.var("_has_crown"),
      sim4.var("_crown_state")))
sim4.run(5.0)
check("morcego larga a coroa no ninho da caverna",
      sim4.var("_crown_state") == 3 and sim4.var("_crown_x") == 512
      and sim4.var("_crown_y") == 384,
      "estado=%d coroa em %d,%d" % (sim4.var("_crown_state"),
      sim4.var("_crown_x"), sim4.var("_crown_y")))
poke_hold(sim4, {"_hero_x": 512, "_hero_y": 370, "_invuln": 999}, 0.4)
check("heroi recupera a coroa no ninho",
      sim4.var("_has_crown") == 1 and sim4.var("_crown_state") == 1,
      "coroa=%d estado=%d" % (sim4.var("_has_crown"),
      sim4.var("_crown_state")))

# ---------- cenario 5: coroacao, bau, aranha, lava, tempo
sim5 = start_keyboard()
poke_hold(sim5, {"_hero_x": 800, "_hero_y": 50, "_has_flame": 1,
                 "_has_crown": 1, "_crown_state": 1,
                 "_crown_cooldown": 9999, "_invuln": 999}, 0.2)
sim5.hold(0, 0x04, 3.5)                 # P ate o pico (x>=832)
sim5.run(0.5)
check("coroar-se no pico sobe de nivel com bonus",
      sim5.var("_level") == 2 and sim5.var("_crowned_count") == 1
      and sim5.varu("_score") >= 2000
      and sim5.var("_has_flame") == 0,
      "nivel=%d coroacoes=%d pontos=%d" % (sim5.var("_level"),
      sim5.var("_crowned_count"), sim5.varu("_score")))
poke_hold(sim5, {"_hero_x": 24, "_hero_y": 402, "_invuln": 999}, 1.0)
check("bau de tesouro da caverna (+1500)",
      sim5.var("_treasures_found") >= 1,
      "tesouros=%d pontos=%d" % (sim5.var("_treasures_found"),
      sim5.varu("_score")))
lives0 = sim5.var("_lives")
sim5.run(2.0, sample=lambda s: (s.poke("_hero_x", s.var("_enemy_x")),
                                s.poke("_hero_y", 402),
                                s.poke("_invuln", 0)))
check("aranha da caverna mata e renasce na base",
      sim5.var("_lives") < lives0
      and sim5.var("_deaths_count") >= 1,
      "vidas=%d mortes=%d" % (sim5.var("_lives"),
      sim5.var("_deaths_count")))
sim5.run(2.0)                           # espera o renascimento
lives0 = sim5.var("_lives")
poke_hold(sim5, {"_hero_x": 208, "_hero_y": 402, "_invuln": 999}, 0.3)
sim5.run(6.0)
check("poco de lava mata",
      sim5.var("_lives") == lives0 - 1,
      "vidas=%d mortes=%d" % (sim5.var("_lives"),
      sim5.var("_deaths_count")))
sim5.run(2.0)                           # espera o renascimento
sim5.poke("_lives", 3)
lives0 = 3
sim5.poke("_time_left", 1)
sim5.run(5.0)
check("tempo acabando perde vida e o relogio recomeca",
      sim5.var("_lives") == lives0 - 1
      and sim5.var("_time_left") > 100,
      "vidas=%d tempo=%d" % (sim5.var("_lives"),
      sim5.var("_time_left")))

# ---------- cenario 6: fogo do joystick comeca (modo joystick)
sim6 = Sim()
sim6.run(2)
sim6.press(1, 0x20)                     # fogo / tecla 9
sim6.run(0.5)
check("fogo comeca no modo joystick",
      sim6.var("_control_joystick_mode") == 1
      and sim6.var("_lives") == 3 and sim6.var("_hero_x") == 24)
x0 = sim6.var("_hero_x")
sim6.hold(1, 0x10, 0.8)                 # joystick direita
check("joystick direita corre", sim6.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim6.var("_hero_x")))
poke_hold(sim6, {"_hero_x": 24, "_hero_y": 274, "_invuln": 999}, 0.2)
jumps0 = sim6.var("_jumps_count")
sim6.press(1, 0x02, 0.2)                # joystick cima pula
sim6.run(0.8)
check("joystick cima pula", sim6.var("_jumps_count") > jumps0,
      "pulos=%d" % sim6.var("_jumps_count"))
poke_hold(sim6, {"_hero_x": 64, "_hero_y": 274, "_invuln": 999,
                 "_hero_state": 0}, 0.2)
sim6.run(0.8)
sim6.hold(1, 0x04, 2.0)                 # joystick baixo (bit Q)
check("joystick baixo desce a escada para a caverna",
      sim6.var("_hero_state") == 1 and sim6.var("_hero_y") > 330,
      "estado=%d hero_y=%d" % (sim6.var("_hero_state"),
      sim6.var("_hero_y")))
check("nao travou (halted=False)", not sim6.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Smoke test do binario do VENTURE num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m). Os monstros sao a
struct Monster (10 bytes: fx,fy int; x,y,state,kind,spd,dying).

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
  1. titulo -> M comeca (teclado) no salao; move nas 4 direcoes;
     fogo no salao nao atira; porta entra na camara 1.
  2. tiro so na horizontal (mesmo apontando p/ cima) e tiro
     matando monstro (+100, placar espelhado).
  3. pegar o tesouro e sair limpa a camara (porta verde nao
     reabre); sair sem tesouro nao limpa.
  4. monstro encosta e mata; renasce no salao com as camaras
     limpas preservadas.
  5. Hallmonster aparece quando o tempo do salao acaba, mata ao
     encostar e some ao entrar numa camara.
  6. limpar a ultima camara avanca de nivel (+1000) com mais
     monstros e mais rapidos.
  7. fogo do joystick comeca (modo joystick): direita, baixo
     (bit Q) e tiro horizontal.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "venture"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/venture-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_player_x", "_player_y", "_player_fx", "_player_fy",
             "_score", "_lives", "_level", "_game_state",
             "_in_chamber", "_current_chamber", "_chambers_mask",
             "_treasures", "_treasure_taken", "_treasure_x",
             "_treasure_y", "_monsters_alive", "_monsters_total",
             "_hallmonster_active", "_hallmonster_x",
             "_hallmonster_y", "_hallmonster_fx", "_hallmonster_fy",
             "_hall_timer", "_bullet_active", "_bullet_x",
             "_bullet_y", "_shots_fired", "_monsters_killed",
             "_death_cause", "_invuln", "_monsters",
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

    def poke_player(self, x, y):
        self.poke("_player_x", x)
        self.poke("_player_y", y)
        self.poke("_player_fx", x << 4)
        self.poke("_player_fy", y << 4)

    def poke_hallmonster(self, x, y):
        self.poke("_hallmonster_x", x)
        self.poke("_hallmonster_y", y)
        self.poke("_hallmonster_fx", x << 4)
        self.poke("_hallmonster_fy", y << 4)

    def monster_addr(self, i):
        return symbols["_monsters"] + i * 10

    def monster_state(self, i):
        return self.m.memory[self.monster_addr(i) + 6]

    def monster_spd(self, i):
        return self.m.memory[self.monster_addr(i) + 8]

    def poke_monster(self, i, x, y, state=1):
        addr = self.monster_addr(i)
        for off, val in ((0, x << 4), (2, y << 4)):
            self.m.memory[addr + off] = val & 0xFF
            self.m.memory[addr + off + 1] = (val >> 8) & 0xFF
        self.m.memory[addr + 4] = x
        self.m.memory[addr + 5] = y
        self.m.memory[addr + 6] = state
        self.m.memory[addr + 9] = 0

    def only_monsters(self, keep):
        for i in range(5):
            if i not in keep:
                self.m.memory[self.monster_addr(i) + 6] = 0
        self.poke("_monsters_alive", len(keep))

    def enter_chamber(self, idx):
        # transicao externa: o jogo monta a camara sozinho
        self.poke("_current_chamber", idx)
        self.poke("_in_chamber", 1)
        self.run(1.2)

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
    sim.run(2.5)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(1.0)
    return sim


def settle_player(sim, x, y):
    # poke repetido ate o quadro em andamento terminar
    def sample(s):
        s.poke_player(x, y)
        s.poke("_invuln", 60)
        s.poke("_hall_timer", 9999)
    sim.run(0.3, sample=sample)


def best_frame(sim, frames=30):
    best = (0, None)
    for _ in range(frames):
        sim.run(0.02)
        score_img = sim.colors()[0] * 3 + sim.colors()[1] + sim.colors()[3]
        if score_img > best[0]:
            best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))

    class Snap:
        def pixel(self, x, y):
            b = best[1][y * 32 + (x >> 2)]
            return (b >> (6 - (x & 3) * 2)) & 3
    return Snap()


# ---------- cenario 1: titulo, M comeca, salao, porta
sim = Sim()
sim.run(2.2)
snap = best_frame(sim, 20)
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
check("tela de titulo desenhada (fundo azul + amarelo)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 500,
      str(sim.colors()))
save_images(snap, "/tmp/venture-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(1.0)
check("M comeca no modo teclado: salao, nivel 1, 3 vidas",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_in_chamber") == 0 and sim.var("_level") == 1
      and sim.var("_lives") == 3 and sim.var("_chambers_mask") == 0
      and sim.var("_game_state") == 1,
      "nivel=%d vidas=%d" % (sim.var("_level"), sim.var("_lives")))
check("salao desenhado (azul + amarelo + vermelho + verde)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 500
      and sim.colors()[3] > 200 and sim.colors()[0] > 100,
      str(sim.colors()))

for name, line, mask, axis, delta in (
        ("P move para a direita", 0, 0x04, "_player_x", 1),
        ("O move para a esquerda", 7, 0x02, "_player_x", -1),
        ("Q move para cima (teclado)", 1, 0x04, "_player_y", -1),
        ("A move para baixo", 1, 0x01, "_player_y", 1)):
    settle_player(sim, 60, 100)
    before = sim.var(axis)
    sim.hold(line, mask, 0.4)
    moved = (sim.var(axis) - before) * delta
    check(name, moved >= 4, "%s %d -> %d" % (axis, before,
          sim.var(axis)))

settle_player(sim, 60, 100)
shots0 = sim.var("_shots_fired")
sim.pressed[5] = 0x02                   # M fogo
sim.pressed[0] = 0x04                   # P direita
sim.run(0.5)
sim.pressed[5] = sim.pressed[0] = 0
check("no salao nao ha tiro",
      sim.var("_shots_fired") == shots0
      and sim.var("_bullet_active") == 0,
      "tiros=%d" % sim.var("_shots_fired"))

settle_player(sim, 24, 32)
sim.hold(1, 0x04, 0.8)                  # Q: entra pela porta 1
sim.run(0.3)
check("porta do salao entra na camara 1 com monstros e tesouro",
      sim.var("_in_chamber") == 1 and sim.var("_current_chamber") == 0
      and sim.var("_monsters_alive") >= 3
      and sim.var("_treasure_taken") == 0,
      "camara=%d monstros=%d" % (sim.var("_current_chamber"),
      sim.var("_monsters_alive")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 50,
      str(sim.reg7_writes))

# previa de jogo: camara com monstros e tesouro
sim.enter_chamber(2)
sim.only_monsters([0, 1, 2])


def preview_hold(s):
    s.poke_player(56, 152)
    s.poke("_invuln", 60)
    s.poke_monster(0, 14, 28)
    s.poke_monster(1, 106, 84)
    s.poke_monster(2, 14, 150)
sim.run(0.6, sample=preview_hold)
snap = best_frame(sim)
save_images(snap, PPM)
print("preview.png atualizado")

# ---------- cenario 2: tiro horizontal mata monstro
sim2 = start_keyboard()
sim2.enter_chamber(0)
sim2.only_monsters([])
settle_player(sim2, 20, 120)
shots0 = sim2.var("_shots_fired")
seen = []

def sample_bullet(s):
    if s.var("_bullet_active"):
        seen.append((s.var("_bullet_x"), s.var("_bullet_y")))
sim2.pressed[5] = 0x02                  # M fogo
sim2.pressed[0] = 0x04                  # P direita
sim2.run(0.5, sample=sample_bullet)
sim2.pressed[5] = sim2.pressed[0] = 0
ys = {y for _, y in seen}
check("tiro sai na horizontal (y constante)",
      sim2.var("_shots_fired") > shots0 and len(seen) >= 2
      and len(ys) == 1,
      "tiros=%d amostras=%s" % (sim2.var("_shots_fired"), seen[:4]))
sim2.run(0.5)
settle_player(sim2, 60, 120)
seen.clear()
sim2.pressed[5] = 0x02                  # M fogo
sim2.pressed[1] = 0x04                  # Q cima: nao sobe o tiro
sim2.run(0.5, sample=sample_bullet)
sim2.pressed[5] = sim2.pressed[1] = 0
ys = {y for _, y in seen}
check("apontando p/ cima o tiro continua horizontal",
      len(seen) >= 2 and len(ys) == 1, "amostras=%s" % seen[:4])

sim2.only_monsters([0])
sim2.poke_player(20, 120)
sim2.poke_monster(0, 90, 120)
sim2.run(0.2)
sim2.pressed[5] = 0x02
sim2.pressed[0] = 0x04
sim2.run(1.5)
sim2.pressed[5] = sim2.pressed[0] = 0
check("tiro mata monstro e pontua 100",
      sim2.var("_monsters_killed") >= 1
      and sim2.varu("_score") >= 100
      and sim2.var("_monsters_alive") == 0,
      "mortos=%d pontos=%d vivos=%d" % (
          sim2.var("_monsters_killed"), sim2.varu("_score"),
          sim2.var("_monsters_alive")))
check("placar espelhado no modo de jogo (pontos/10)",
      sim2.m.memory[0x123] == min(sim2.varu("_score") // 10, 255),
      "MC_SCOREA=%d" % sim2.m.memory[0x123])

# ---------- cenario 3: tesouro limpa a camara
sim3 = start_keyboard()
sim3.enter_chamber(0)
sim3.only_monsters([])
sim3.poke_player(sim3.var("_treasure_x"), sim3.var("_treasure_y"))
sim3.run(0.4)
check("encostar pega o tesouro (+200)",
      sim3.var("_treasure_taken") == 1 and sim3.varu("_score") >= 200,
      "pontos=%d" % sim3.varu("_score"))
sim3.poke_player(60, 172)
sim3.run(0.2)
sim3.hold(1, 0x01, 0.8)                 # A: sai pela porta
sim3.run(0.3)
check("sair com o tesouro limpa a camara e volta ao salao",
      sim3.var("_in_chamber") == 0
      and sim3.var("_chambers_mask") == 1
      and sim3.var("_treasures") == 1
      and sim3.var("_player_y") < 60,
      "mascara=%d tesouros=%d y=%d" % (sim3.var("_chambers_mask"),
      sim3.var("_treasures"), sim3.var("_player_y")))
settle_player(sim3, 24, 32)
sim3.hold(1, 0x04, 0.8)                 # porta verde nao reabre
check("camara limpa nao reabre (porta verde barra)",
      sim3.var("_in_chamber") == 0, "y=%d" % sim3.var("_player_y"))

sim3b = start_keyboard()
sim3b.enter_chamber(1)
sim3b.only_monsters([])
sim3b.poke_player(60, 172)
sim3b.run(0.2)
sim3b.hold(1, 0x01, 0.8)
sim3b.run(0.3)
check("sair sem o tesouro nao limpa a camara",
      sim3b.var("_in_chamber") == 0
      and sim3b.var("_chambers_mask") == 0
      and sim3b.var("_treasures") == 0,
      "mascara=%d" % sim3b.var("_chambers_mask"))

# ---------- cenario 4: monstro mata, renasce no salao
sim4 = start_keyboard()
sim4.poke("_chambers_mask", 2)
sim4.poke("_treasures", 1)
sim4.enter_chamber(0)
sim4.only_monsters([0])
sim4.poke("_invuln", 0)
sim4.poke_monster(0, sim4.var("_player_x"), sim4.var("_player_y"))
sim4.run(3.0)
check("monstro encosta e mata; renasce no salao, limpas ficam",
      sim4.var("_lives") == 2 and sim4.var("_death_cause") == 2
      and sim4.var("_in_chamber") == 0
      and sim4.var("_chambers_mask") == 2,
      "vidas=%d causa=%d mascara=%d" % (sim4.var("_lives"),
      sim4.var("_death_cause"), sim4.var("_chambers_mask")))

# ---------- cenario 5: Hallmonster
sim5 = start_keyboard()
sim5.poke("_hall_timer", 10)
saw = [False]
sim5.run(1.0, sample=lambda s: saw.__setitem__(
    0, saw[0] or s.var("_hallmonster_active") == 1))
check("Hallmonster aparece quando demora no salao", saw[0],
      "ativo=%d" % sim5.var("_hallmonster_active"))
sim5.poke("_invuln", 0)
sim5.poke_hallmonster(sim5.var("_player_x"), sim5.var("_player_y"))
sim5.run(3.0)
check("Hallmonster encosta e mata",
      sim5.var("_lives") == 2 and sim5.var("_death_cause") == 3,
      "vidas=%d causa=%d" % (sim5.var("_lives"),
      sim5.var("_death_cause")))

sim5b = start_keyboard()
sim5b.poke("_hall_timer", 10)
sim5b.run(1.0)
settle_player(sim5b, 24, 32)
sim5b.hold(1, 0x04, 0.8)
sim5b.run(0.3)
check("entrar na camara faz o Hallmonster sumir",
      sim5b.var("_in_chamber") == 1
      and sim5b.var("_hallmonster_active") == 0)

# ---------- cenario 6: ultima camara avanca de nivel
sim6 = start_keyboard()
spd1 = None
sim6.enter_chamber(0)
spd1 = sim6.monster_spd(0)
total1 = sim6.var("_monsters_total")
sim6.poke("_chambers_mask", 0x1F)
sim6.poke("_treasures", 5)
sim6.enter_chamber(5)
sim6.only_monsters([])
sim6.poke_player(sim6.var("_treasure_x"), sim6.var("_treasure_y"))
sim6.run(0.4)
sim6.poke_player(60, 172)
sim6.run(0.2)
sim6.hold(1, 0x01, 0.8)
sim6.run(0.4)
check("limpar a ultima camara avanca de nivel (+1000)",
      sim6.var("_level") == 2 and sim6.var("_chambers_mask") == 0
      and sim6.var("_treasures") == 0
      and sim6.varu("_score") >= 1200
      and sim6.var("_in_chamber") == 0,
      "nivel=%d pontos=%d" % (sim6.var("_level"),
      sim6.varu("_score")))
sim6.enter_chamber(0)
check("nivel 2: mais monstros e mais rapidos",
      sim6.var("_monsters_total") > total1
      and sim6.monster_spd(0) > spd1,
      "monstros %d -> %d, spd %d -> %d" % (
          total1, sim6.var("_monsters_total"), spd1,
          sim6.monster_spd(0)))

# ---------- cenario 7: fogo do joystick comeca
sim7 = Sim()
sim7.run(2.5)
sim7.press(1, 0x20)                     # fogo / tecla 9
sim7.run(1.0)
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var("_lives") == 3 and sim7.var("_in_chamber") == 0)
settle_player(sim7, 60, 100)
x0 = sim7.var("_player_x")
sim7.hold(1, 0x10, 0.4)                 # joystick direita
check("joystick direita move", sim7.var("_player_x") >= x0 + 4,
      "player_x %d -> %d" % (x0, sim7.var("_player_x")))
settle_player(sim7, 60, 100)
y0 = sim7.var("_player_y")
sim7.hold(1, 0x04, 0.4)                 # joystick baixo (bit Q)
check("joystick baixo desce no modo joystick",
      sim7.var("_player_y") >= y0 + 4,
      "player_y %d -> %d" % (y0, sim7.var("_player_y")))
sim7.enter_chamber(0)
sim7.only_monsters([])
settle_player(sim7, 20, 120)
shots0 = sim7.var("_shots_fired")
seen.clear()
sim7.pressed[1] = 0x20 | 0x10           # fogo + direita
sim7.run(0.5, sample=sample_bullet)
sim7.pressed[1] = 0
ys = {y for _, y in seen}
check("joystick atira na horizontal",
      sim7.var("_shots_fired") > shots0 and len(seen) >= 2
      and len(ys) == 1,
      "tiros=%d amostras=%s" % (sim7.var("_shots_fired"), seen[:4]))
check("nao travou (halted=False)", not sim7.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

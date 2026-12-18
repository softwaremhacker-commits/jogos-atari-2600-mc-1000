#!/usr/bin/env python3
"""Smoke test do binario do Combat num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192, 2 bits/pixel, 32 bytes/linha).
Variaveis do jogo sao lidas da memoria pelos enderecos do .map.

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
  1. titulo (CG6 CSS=0), selecao de modo gira e volta, M comeca
     tanque no modo teclado: avanca com Q, gira com P, atira com
     M, tiro ricocheteia na parede central, IA se move perseguindo,
     tiro forcado sobre a IA pontua, tempo zerado com vitoria
     sobe a dificuldade e fogo volta ao titulo. Previews daqui.
  2. fogo do joystick comeca (modo joystick): gira, avanca,
     recua (bit Q) e atira.
  3. biplano (P x3 + M): CSS=1, aviao voa sozinho (inercia),
     gira e atira.
  4. jato (O + fogo) e labirinto 3 (P x2 + M) conferem selecao.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "combat"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/combat-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_sel_idx", "_game_kind", "_maze_idx", "_game_state",
             "_score_p", "_score_e", "_time_left_steps",
             "_player_x", "_player_y", "_player_angle",
             "_enemy_x", "_enemy_y", "_enemy_angle",
             "_shots_fired", "_hits_p", "_bounces",
             "_difficulty", "_wins", "_pb_active", "_eb_active",
             "_pb", "_control_joystick_mode", "_ticks"):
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

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def poke_at(self, addr, value):
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def pixel(self, x, y):
        b = self.m.memory[0x8000 + y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3

    def count_color(self, color, y0=0, y1=192):
        return sum(1 for y in range(y0, y1) for x in range(128)
                   if self.pixel(x, y) == color)


# paletas CG6: CSS=0 verde/amarelo/azul/vermelho;
# CSS=1 buff/ciano/magenta/laranja
PAL0 = [(0, 200, 0), (240, 220, 0), (0, 60, 220), (220, 30, 30)]
PAL1 = [(240, 230, 200), (0, 200, 220), (220, 0, 200), (240, 130, 0)]


def save_images(sim, ppm_path, png="preview.png", palette=PAL0):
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


# ---------- cenario 1: titulo, selecao, tanque no teclado
sim = Sim()
sim.run(2)
check("video CG6 CSS=0 no titulo (porta 0x80=0x98)",
      sim.video_mode == 0x98, hex(sim.video_mode or 0))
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
check("tela de titulo desenhada",
      sim.count_color(1) > 800 and sim.count_color(2) > 100,
      "amarelo=%d azul=%d" % (sim.count_color(1), sim.count_color(2)))
save_images(sim, "/tmp/combat-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(7, 0x02)                  # O: selecao gira p/ jato
check("O gira a selecao (tanque1 -> jato)",
      sim.var("_sel_idx") == 4, str(sim.var("_sel_idx")))
sim.press(0, 0x04)                  # P: volta p/ tanque 1
check("P gira a selecao de volta (jato -> tanque1)",
      sim.var("_sel_idx") == 0, str(sim.var("_sel_idx")))

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca tanque no modo teclado, relogio 2:16",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1 and sim.var("_game_kind") == 0
      and sim.var("_maze_idx") == 0
      and 4000 < sim.var("_time_left_steps") <= 4080
      and sim.var("_score_p") == 0 and sim.var("_score_e") == 0,
      "tempo=%d" % sim.var("_time_left_steps"))
for _ in range(200):                # espera um quadro completo
    if sim.count_color(2, 16) > 50:
        break
    sim.run(0.01)
check("labirinto desenhado (paredes amarelas, tanques azul/vermelho)",
      sim.count_color(1, 16) > 1500 and sim.count_color(2, 16) > 20
      and sim.count_color(3, 16) > 20,
      "amarelo=%d azul=%d vermelho=%d" % (
          sim.count_color(1, 16), sim.count_color(2, 16),
          sim.count_color(3, 16)))
x0, ex0, ey0 = sim.var("_player_x"), sim.var("_enemy_x"), \
    sim.var("_enemy_y")
t0 = sim.var("_time_left_steps")
sim.hold(1, 0x04, 0.6)              # Q avanca (modo teclado)
check("Q avanca o tanque p/ leste",
      sim.var("_player_x") >= x0 + 10,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))
check("relogio da partida anda", sim.var("_time_left_steps") < t0,
      "%d -> %d" % (t0, sim.var("_time_left_steps")))
check("IA se move perseguindo",
      (sim.var("_enemy_x"), sim.var("_enemy_y")) != (ex0, ey0),
      "IA (%d,%d) -> (%d,%d)" % (ex0, ey0, sim.var("_enemy_x"),
                                 sim.var("_enemy_y")))
sim.hold(0, 0x04, 0.4)              # P gira
check("P gira o tanque", sim.var("_player_angle") != 0,
      "angulo=%d" % sim.var("_player_angle"))
poke_hold(sim, {"_player_angle": 0}, 0.1)
# espera um quadro completo (os dois tanques desenhados) p/ a previa
for _ in range(200):
    sim.run(0.01)
    if sim.count_color(2, 16) > 50 and sim.count_color(3, 16) > 150:
        break
snapshot = bytes(sim.m.memory[0x8000:0x8000 + 6144])
sim.press(5, 0x02, 0.15)            # M atira p/ leste
sim.run(0.6)
check("M atira", sim.var("_shots_fired") >= 1,
      "tiros=%d" % sim.var("_shots_fired"))
# ricochete: tiro posicionado rumo a parede central (x=60)
sim.run(2)                          # deixa explosao/respawn passar
b0 = sim.var("_bounces")
base = symbols["_pb"]
sim.poke_at(base + 0, 1)
sim.poke_at(base + 2, 50 << 4)
sim.poke_at(base + 4, 80 << 4)
sim.poke_at(base + 6, 80)
sim.poke_at(base + 8, 0)
sim.poke_at(base + 10, 16)
sim.poke_at(base + 12, 0)
sim.run(0.5)
check("tiro ricocheteia na parede",
      sim.var("_bounces") > b0, "ricochetes=%d" % sim.var("_bounces"))


class Snap:
    def pixel(self, x, y):
        b = snapshot[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# tiro forcado sobre a IA pontua (struct pb: active,x,y,life,
# grace,sx,sy em ponto fixo 1/16)
sim.run(1.5)                        # deixa explosao/respawn passar


def poke_bullet(s):
    base = symbols["_pb"]
    s.poke_at(base + 0, 1)                      # active
    s.poke_at(base + 2, s.var("_enemy_x") << 4)  # x
    s.poke_at(base + 4, s.var("_enemy_y") << 4)  # y
    s.poke_at(base + 6, 80)                     # life
    s.poke_at(base + 8, 0)                      # grace
    s.poke_at(base + 10, 16)                    # sx
    s.poke_at(base + 12, 0)                     # sy


sim.run(0.6, sample=poke_bullet)
check("acerto na IA pontua p/ voce",
      sim.var("_score_p") >= 1 and sim.var("_hits_p") >= 1,
      "placar %d x %d" % (sim.var("_score_p"), sim.var("_score_e")))
check("placar espelhado no modo de jogo",
      sim.m.memory[0x123] == sim.var("_score_p") & 0xFF
      and sim.m.memory[0x124] == sim.var("_score_e") & 0xFF,
      "%d/%d" % (sim.m.memory[0x123], sim.m.memory[0x124]))

# fim da partida com vitoria: dificuldade sobe
sim.run(2)
sim.poke("_score_p", 3)
sim.poke("_score_e", 1)
poke_hold(sim, {"_time_left_steps": 5}, 0.3)
sim.run(1.5)
check("tempo zerado encerra e vitoria sobe a dificuldade",
      sim.var("_game_state") == 2 and sim.var("_wins") == 1
      and sim.var("_difficulty") == 1,
      "estado=%d vitorias=%d nivel=%d" % (
          sim.var("_game_state"), sim.var("_wins"),
          sim.var("_difficulty")))
sim.press(5, 0x02)                  # M volta ao titulo
sim.run(4)                          # titulo leva um tempo p/ desenhar
check("fogo volta ao titulo", sim.var("_game_state") == 0,
      "estado=%d" % sim.var("_game_state"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: fogo do joystick comeca (tanque)
sim2 = Sim()
sim2.run(2)
sim2.press(1, 0x20)                 # fogo / tecla 9
sim2.run(0.5)
check("fogo comeca no modo joystick",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_game_state") == 1)
sim2.hold(1, 0x10, 0.4)             # joystick direita: gira
check("joystick direita gira o tanque",
      sim2.var("_player_angle") != 0,
      "angulo=%d" % sim2.var("_player_angle"))
poke_hold(sim2, {"_player_angle": 0}, 0.1)
x0 = sim2.var("_player_x")
sim2.hold(1, 0x02, 0.6)             # joystick cima: avanca
check("joystick cima avanca", sim2.var("_player_x") >= x0 + 10,
      "player_x %d -> %d" % (x0, sim2.var("_player_x")))
x1 = sim2.var("_player_x")
sim2.hold(1, 0x04, 0.6)             # joystick baixo (Q): recua
check("joystick baixo (Q) recua no modo joystick",
      sim2.var("_player_x") <= x1 - 5,
      "player_x %d -> %d" % (x1, sim2.var("_player_x")))
sim2.press(1, 0x20, 0.15)           # fogo atira
check("fogo do joystick atira", sim2.var("_shots_fired") >= 1,
      "tiros=%d" % sim2.var("_shots_fired"))
check("nao travou (halted=False)", not sim2.m.halted)

# ---------- cenario 3: biplano no teclado
sim3 = Sim()
sim3.run(2)
for _ in range(3):
    sim3.press(0, 0x04)             # P x3: tanque1->2->3->biplano
check("selecao chega ao biplano", sim3.var("_sel_idx") == 3,
      str(sim3.var("_sel_idx")))
sim3.press(5, 0x02)                 # M comeca
sim3.run(0.3)
check("biplano com CSS=1 (porta 0x80=0x9A) e nuvens",
      sim3.var("_game_kind") == 1 and sim3.video_mode == 0x9A
      and sim3.count_color(0, 16) > 500,
      "video=%s buff=%d" % (hex(sim3.video_mode or 0),
                            sim3.count_color(0, 16)))
x0 = sim3.var("_player_x")
sim3.run(0.7)
check("biplano voa sozinho (inercia)",
      sim3.var("_player_x") != x0,
      "player_x %d -> %d" % (x0, sim3.var("_player_x")))
sim3.hold(0, 0x04, 0.4)             # P inclina
check("P inclina o biplano (looping pelas 16 direcoes)",
      sim3.var("_player_angle") != 0,
      "angulo=%d" % sim3.var("_player_angle"))
sim3.press(5, 0x02, 0.15)
check("M atira no biplano", sim3.var("_shots_fired") >= 1,
      "tiros=%d" % sim3.var("_shots_fired"))

# ---------- cenario 4: jato e labirinto 3
sim4 = Sim()
sim4.run(2)
sim4.press(7, 0x02)                 # O: jato
sim4.press(1, 0x20)                 # fogo comeca
sim4.run(0.5)
check("jato comeca pelo fogo (CSS=1)",
      sim4.var("_game_kind") == 2 and sim4.video_mode == 0x9A
      and sim4.var("_control_joystick_mode") == 1,
      "kind=%d" % sim4.var("_game_kind"))

sim5 = Sim()
sim5.run(2)
sim5.press(0, 0x04)
sim5.press(0, 0x04)                 # tanque 3 (fortaleza)
sim5.press(5, 0x02)
sim5.run(0.5)
check("labirinto 3 (fortaleza) comeca",
      sim5.var("_game_kind") == 0 and sim5.var("_maze_idx") == 2
      and sim5.count_color(1, 16) > 1500,
      "maze=%d amarelo=%d" % (sim5.var("_maze_idx"),
                              sim5.count_color(1, 16)))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Smoke test do binario do Q*BERT num emulador Z80 generico.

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

Diagonais no teclado: Q+O cima-esq, Q+P cima-dir, A+O baixo-esq,
A+P baixo-dir. No joystick: diagonal = duas direcoes juntas.

Entidades (struct Ent de 19 bytes, ents[5]: 0-2 bolas, 3 Coily,
4 verde): state+0 phase+1 r+2 c+3 t+4 dur+5 wait+6 px+7 py+9.

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado), 4 diagonais pintando cubos,
     bola vermelha nasce (previa).
  2. cair da piramide perde vida e renasce no topo.
  3. bola no mesmo cubo mata; verde apanhado congela (+300).
  4. ovo eclode na base e vira cobra.
  5. disco da fileira 5: voa ao topo e a Coily cai atras (+500).
  6. completar a piramide avanca para a fase 2 (duas pisadas).
  7. fase de reversao: pisar no amarelo despinta.
  8. fogo do joystick comeca; diagonais do joystick pulam.
  9. perder a ultima vida mostra fim de jogo e volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "qbert"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/qbert-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_level", "_player_r", "_player_c",
             "_player_state", "_game_state", "_cubes_done",
             "_freeze_timer", "_discs_left", "_jumps_count",
             "_deaths_count", "_falls_count", "_cube_state", "_ents",
             "_control_joystick_mode", "_ticks",
             "_ball_timer", "_coily_timer", "_green_timer"):
    if name not in symbols:
        print("SMOKE TEST: FALHOU (sem simbolo", name,
              "no .map; rode ./build.sh)")
        sys.exit(1)

CUBE_CX = [64, 56, 72, 48, 64, 80, 40, 56, 72, 88, 32, 48, 64, 80,
           96, 24, 40, 56, 72, 88, 104, 16, 32, 48, 64, 80, 96, 112]
CUBE_CY = [44, 59, 59, 74, 74, 74, 89, 89, 89, 89, 104, 104, 104,
           104, 104, 119, 119, 119, 119, 119, 119, 134, 134, 134,
           134, 134, 134, 134]


def cube_idx(r, c):
    return r * (r + 1) // 2 + c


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

    def combo(self, pairs):
        """Aperta uma diagonal (lista de (linha, mascara)) e solta."""
        for line, mask in pairs:
            self.pressed[line] |= mask
        self.run(0.15)
        for line, mask in pairs:
            self.pressed[line] = 0
        self.run(0.45)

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

    def ent(self, i, off):
        return self.m.memory[symbols["_ents"] + i * 19 + off]

    def ent_wait(self, i):
        v = self.ent(i, 6)
        return v - 256 if v & 0x80 else v

    def poke_ent(self, i, state, r, c, wait=50):
        base = symbols["_ents"] + i * 19
        idx = cube_idx(r, c)
        self.m.memory[base + 0] = state
        self.m.memory[base + 1] = 0        # phase: esperando
        self.m.memory[base + 2] = r
        self.m.memory[base + 3] = c
        self.m.memory[base + 6] = wait & 0xFF
        for off, v in ((7, CUBE_CX[idx]), (9, CUBE_CY[idx])):
            self.m.memory[base + off] = v & 0xFF
            self.m.memory[base + off + 1] = (v >> 8) & 0xFF

    def cube(self, r, c):
        return self.m.memory[symbols["_cube_state"] + cube_idx(r, c)]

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


# diagonais do teclado
KB_UL = [(1, 0x04), (7, 0x02)]          # Q+O
KB_UR = [(1, 0x04), (0, 0x04)]          # Q+P
KB_DL = [(1, 0x01), (7, 0x02)]          # A+O
KB_DR = [(1, 0x01), (0, 0x04)]          # A+P


def start_keyboard(isolate=True):
    sim = Sim()
    sim.run(2.5)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(1.0)
    if isolate:
        for t in ("_ball_timer", "_coily_timer", "_green_timer"):
            sim.poke(t, 10000)
    return sim


# ---------- cenario 1: titulo, M comeca, diagonais, bola nasce
sim = Sim()
sim.run(2.5)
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
check("titulo desenhado (piramide verde/amarela/vermelha + azul)",
      sim.colors()[0] > 1500 and sim.colors()[1] > 800
      and sim.colors()[3] > 800 and sim.colors()[2] > 6000,
      str(sim.colors()))
save_images(sim, "/tmp/qbert-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(1.0)
for t in ("_ball_timer", "_coily_timer", "_green_timer"):
    sim.poke(t, 10000)
check("M comeca no modo teclado: fase 1, 3 vidas, topo pintado",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_lives") == 3
      and sim.varu("_score") == 25 and sim.var("_cubes_done") == 1
      and sim.var("_player_r") == 0 and sim.var("_discs_left") == 2,
      "pontos=%d cubos=%d" % (sim.varu("_score"),
      sim.var("_cubes_done")))
check("piramide CG6 desenhada (verde + azul + amarelo + vermelho)",
      sim.colors()[0] > 2500 and sim.colors()[2] > 6000
      and sim.colors()[1] > 300 and sim.colors()[3] > 800,
      str(sim.colors()))
sim.combo(KB_DR)                        # A+P baixo-direita
check("A+P pula baixo-direita e pinta (+25)",
      sim.var("_player_r") == 1 and sim.var("_player_c") == 1
      and sim.varu("_score") == 50 and sim.var("_cubes_done") == 2,
      "pos=(%d,%d) pontos=%d" % (sim.var("_player_r"),
      sim.var("_player_c"), sim.varu("_score")))
sim.combo(KB_DL)                        # A+O baixo-esquerda
check("A+O pula baixo-esquerda e pinta",
      sim.var("_player_r") == 2 and sim.var("_player_c") == 1
      and sim.varu("_score") == 75)
sim.combo(KB_UL)                        # Q+O cima-esquerda
check("Q+O pula cima-esquerda e pinta",
      sim.var("_player_r") == 1 and sim.var("_player_c") == 0
      and sim.varu("_score") == 100 and sim.var("_cubes_done") == 4)
sim.combo(KB_UR)                        # Q+P cima-direita (topo)
check("Q+P pula cima-direita de volta ao topo",
      sim.var("_player_r") == 0 and sim.var("_player_c") == 0
      and sim.var("_jumps_count") == 4)
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x123] == sim.varu("_score") // 100)
# previa: desce pintando e espera a primeira bola vermelha
sim.poke("_ball_timer", 90)
sim.combo(KB_DR)
sim.combo(KB_DR)
sim.combo(KB_DL)
ball_seen = False
for _ in range(40):
    sim.run(0.1)
    if sim.ent(0, 0):
        ball_seen = True
        break
sim.run(0.3)
check("bola vermelha nasce e quica para baixo", ball_seen
      and sim.ent(0, 2) >= 1,
      "bola estado=%d fileira=%d" % (sim.ent(0, 0), sim.ent(0, 2)))
save_images(sim, PPM)
print("preview.png atualizado")
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: cair da piramide perde vida
sim2 = start_keyboard()
sim2.poke("_player_r", 2)
sim2.poke("_player_c", 0)
sim2.run(0.2)
sim2.combo(KB_UL)                       # fora da piramide
sim2.run(2.5)
check("cair da piramide perde vida e renasce no topo",
      sim2.var("_lives") == 2 and sim2.var("_deaths_count") == 1
      and sim2.var("_falls_count") == 1
      and sim2.var("_player_r") == 0 and sim2.var("_game_state") == 0,
      "vidas=%d mortes=%d" % (sim2.var("_lives"),
      sim2.var("_deaths_count")))

# ---------- cenario 3: bola mata; verde congela
sim3 = start_keyboard()
sim3.poke_ent(0, 1, 0, 0, wait=100)     # bola no cubo do jogador
sim3.run(2.5)
check("bola vermelha no mesmo cubo mata",
      sim3.var("_lives") == 2 and sim3.var("_player_r") == 0,
      "vidas=%d" % sim3.var("_lives"))
sim3.poke_ent(0, 1, 3, 1, wait=50)      # bola esperando longe
sim3.poke_ent(4, 1, 0, 0, wait=100)     # verde no cubo do jogador
sim3.run(0.5)
score3 = sim3.varu("_score")
wait3 = sim3.ent_wait(0)
check("verde apanhado: +300 e inimigos congelados",
      sim3.var("_freeze_timer") > 100 and sim3.ent(4, 0) == 0
      and score3 == 325,
      "pontos=%d congelado=%d" % (score3, sim3.var("_freeze_timer")))
sim3.run(0.5)
check("bola nao se mexe durante o congelamento",
      sim3.ent_wait(0) == wait3 and sim3.ent(0, 2) == 3,
      "espera %d -> %d" % (wait3, sim3.ent_wait(0)))

# ---------- cenario 4: ovo eclode na base
sim4 = start_keyboard()
sim4.poke_ent(3, 1, 6, 3, wait=2)       # ovo na fileira da base
sim4.run(0.8)
check("ovo da Coily eclode na base e vira cobra",
      sim4.ent(3, 0) == 2, "estado=%d" % sim4.ent(3, 0))

# ---------- cenario 5: disco foge da Coily
sim5 = start_keyboard()
sim5.poke("_player_r", 4)
sim5.poke("_player_c", 0)
sim5.poke_ent(3, 2, 4, 1, wait=2)       # cobra colada
sim5.run(0.2)
sim5.combo(KB_UL)                       # pula para o disco esquerdo
check("pulo da fileira 5 pega o disco",
      sim5.var("_discs_left") == 1,
      "discos=%d estado=%d" % (sim5.var("_discs_left"),
      sim5.var("_player_state")))
sim5.run(5)
check("disco leva ao topo e a Coily cai atras (+500)",
      sim5.var("_player_r") == 0 and sim5.var("_player_c") == 0
      and sim5.ent(3, 0) == 0 and sim5.var("_deaths_count") == 0
      and sim5.varu("_score") >= 625,
      "pontos=%d coily=%d" % (sim5.varu("_score"), sim5.ent(3, 0)))

# ---------- cenario 6: completar a fase, duas pisadas na fase 2
sim6 = start_keyboard()
for i in range(28):
    sim6.m.memory[symbols["_cube_state"] + i] = 1
sim6.m.memory[symbols["_cube_state"] + cube_idx(1, 1)] = 0
sim6.combo(KB_DR)                       # pinta o ultimo cubo
check("completar a piramide: bonus e fase completa",
      sim6.var("_game_state") == 2 and sim6.varu("_score") == 1250,
      "pontos=%d estado=%d" % (sim6.varu("_score"),
      sim6.var("_game_state")))
sim6.run(5)
check("fase 2 comeca: topo vermelho, nenhum cubo pronto",
      sim6.var("_level") == 2 and sim6.var("_game_state") == 0
      and sim6.cube(0, 0) == 1 and sim6.var("_cubes_done") == 0
      and sim6.var("_discs_left") == 2,
      "fase=%d cubos=%d" % (sim6.var("_level"),
      sim6.var("_cubes_done")))
for t in ("_ball_timer", "_coily_timer", "_green_timer"):
    sim6.poke(t, 10000)
sim6.combo(KB_DR)
check("fase 2: primeira pisada fica vermelha (nao conta)",
      sim6.cube(1, 1) == 1 and sim6.var("_cubes_done") == 0)
sim6.combo(KB_UL)                       # volta ao topo: 2a pisada
check("fase 2: segunda pisada amarela e conta",
      sim6.cube(0, 0) == 2 and sim6.var("_cubes_done") == 1)

# ---------- cenario 7: fase de reversao despinta
sim7 = start_keyboard()
sim7.poke("_level", 3)                  # regra: reverte
sim7.combo(KB_DR)
done7 = sim7.var("_cubes_done")
sim7.combo(KB_UL)                       # topo amarelo -> verde
check("fase de reversao: pisar no amarelo despinta",
      sim7.cube(0, 0) == 0 and sim7.var("_cubes_done") == done7 - 1,
      "topo=%d cubos %d->%d" % (sim7.cube(0, 0), done7,
      sim7.var("_cubes_done")))

# ---------- cenario 8: fogo do joystick, diagonais do joystick
sim8 = Sim()
sim8.run(2.5)
sim8.press(1, 0x20)                     # fogo / tecla 9
sim8.run(1.0)
for t in ("_ball_timer", "_coily_timer", "_green_timer"):
    sim8.poke(t, 10000)
check("fogo comeca no modo joystick",
      sim8.var("_control_joystick_mode") == 1
      and sim8.var("_lives") == 3 and sim8.varu("_score") == 25)
sim8.combo([(1, 0x04 | 0x10)])          # baixo+direita
check("joystick baixo+direita pula e pinta",
      sim8.var("_player_r") == 1 and sim8.var("_player_c") == 1
      and sim8.varu("_score") == 50)
sim8.combo([(1, 0x02 | 0x08)])          # cima+esquerda
check("joystick cima+esquerda volta ao topo",
      sim8.var("_player_r") == 0 and sim8.var("_player_c") == 0)
sim8.combo([(1, 0x04 | 0x08)])          # baixo+esquerda
check("joystick baixo+esquerda pula",
      sim8.var("_player_r") == 1 and sim8.var("_player_c") == 0)
sim8.combo([(1, 0x02 | 0x10)])          # cima+direita
check("joystick cima+direita volta ao topo",
      sim8.var("_player_r") == 0 and sim8.var("_player_c") == 0)

# ---------- cenario 9: fim de jogo e volta ao titulo
sim9 = start_keyboard()
sim9.poke("_lives", 1)
sim9.poke("_player_r", 2)
sim9.poke("_player_c", 0)
sim9.run(0.2)
sim9.combo(KB_UL)
sim9.run(3)
check("perder a ultima vida: fim de jogo",
      sim9.var("_lives") == 0, "vidas=%d" % sim9.var("_lives"))
sim9.press(5, 0x02)                     # M volta
sim9.run(2)
check("fogo/M volta para a tela de titulo",
      sim9.var("_level") == 2 and sim9.varu("_score") == 0)
check("nao travou (halted=False)", not sim9.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

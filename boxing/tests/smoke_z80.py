#!/usr/bin/env python3
"""Smoke test do binario do Boxing num emulador Z80 generico.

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

Estruturas (offsets em bytes):
  bx[i] 24 bytes: x,y,vx,vy,kbx,kby,face,punch_t,punch_arm,
                  stun,cool,flash (int cada)
  stats: punches_p,hits_p,power_p,punches_e,hits_e,power_e,
         rope_hits,counters_e (int cada)

Cenarios, cada um numa maquina fresca:
  1. titulo (CG6 CSS=1), M comeca no teclado: anuncio, ringue,
     andar nas direcoes, jab longo (1 ponto) com empurrao,
     soco de potencia de perto (2 pontos), soco no vento com
     contra-ataque da IA, combinacao segurando o fogo, IA
     presa nas cordas escapando de lado, IA avancando, IA
     socando e pontuando, previa, nocaute aos 100 com
     dificuldade subindo, decisao pelo placar, empate e
     volta ao titulo.
  2. fogo do joystick comeca (modo joystick): sobe, desce
     pelo bit Q, anda p/ o lado e soca com o fogo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "boxing-atari"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/boxing-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_phase", "_score_p", "_score_e",
             "_time_left_steps", "_player_x", "_player_y",
             "_ai_x", "_ai_y", "_ai_mode", "_ko_winner",
             "_last_pts", "_stats", "_difficulty", "_wins",
             "_bx", "_control_joystick_mode", "_ticks", "_frame_no"):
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
        self.poke_at(symbols[name], value)

    def poke_at(self, addr, value):
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def stat(self, idx):
        addr = symbols["_stats"] + idx * 2
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def boxer(self, i, x=None, y=None, cool=None, stun=None,
              flash=None):
        base = symbols["_bx"] + i * 24
        if x is not None:
            self.poke_at(base + 0, x << 4)
        if y is not None:
            self.poke_at(base + 2, y << 4)
        for off in (4, 6, 8, 10, 14):   # vx,vy,kbx,kby,punch_t
            self.poke_at(base + off, 0)
        if stun is not None:
            self.poke_at(base + 18, stun)
        if cool is not None:
            self.poke_at(base + 20, cool)
        if flash is not None:
            self.poke_at(base + 22, flash)

    def punch_t(self, i):
        addr = symbols["_bx"] + i * 24 + 14
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def pixel(self, x, y):
        b = self.m.memory[0x8000 + y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3

    def count_color(self, color, y0=0, y1=192):
        return sum(1 for y in range(y0, y1) for x in range(128)
                   if self.pixel(x, y) == color)


# paleta CG6 CSS=1: buff/ciano/magenta/laranja
PAL1 = [(240, 230, 200), (0, 200, 220), (220, 0, 200), (240, 130, 0)]


def save_images(sim, ppm_path, png="preview.png"):
    with open(ppm_path, "wb") as f:
        f.write(b"P6\n128 192\n255\n")
        for y in range(192):
            for x in range(128):
                f.write(bytes(PAL1[sim.pixel(x, y)]))
    try:
        from PIL import Image
    except ImportError:
        return False
    img = Image.new("RGB", (128, 192))
    img.putdata([PAL1[sim.pixel(x, y)]
                 for y in range(192) for x in range(128)])
    img = img.resize((512, 768), Image.NEAREST)
    img.save(png)
    return True


checks = []


def check(name, ok, detail=""):
    checks.append(ok)
    print(("OK  " if ok else "FALHA"), name, detail)


def stage(sim, ppos, apos, acool=200):
    """posiciona os lutadores parados, IA sem socar (cool alto).
    Teleporta na virada do quadro: no meio do quadro (entre
    apagar e redesenhar) o sprite antigo ficaria orfao na tela,
    artefato do teste que o jogo real nao tem."""
    prev = sim.var("_frame_no")
    for _ in range(736):
        sim.run(1 / 368)
        if sim.var("_frame_no") != prev:
            break
    sim.boxer(0, x=ppos[0], y=ppos[1], cool=0, stun=0, flash=0)
    sim.boxer(1, x=apos[0], y=apos[1], cool=acool, stun=0, flash=0)
    sim.poke("_phase", 1)


def poke_hold(sim, values, sec=0.3):
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
    sim.run(sec, sample=sample)


# ---------- cenario 1: titulo e luta no teclado
sim = Sim()
sim.run(2)
check("video CG6 CSS=1 no titulo (porta 0x80=0x9A)",
      sim.video_mode == 0x9A, hex(sim.video_mode or 0))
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
check("tela de titulo desenhada (ciano/magenta/laranja)",
      sim.count_color(1) > 150 and sim.count_color(2) > 200
      and sim.count_color(3) > 500,
      "ciano=%d magenta=%d laranja=%d" % (
          sim.count_color(1), sim.count_color(2), sim.count_color(3)))
save_images(sim, "/tmp/boxing-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado, round de 2 minutos",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1
      and 3500 < sim.var("_time_left_steps") <= 3600
      and sim.var("_score_p") == 0 and sim.var("_score_e") == 0,
      "tempo=%d fase=%d" % (sim.var("_time_left_steps"),
                            sim.var("_phase")))
sim.run(2)                          # anuncio termina, sino
check("anuncio termina e a luta comeca", sim.var("_phase") == 1,
      "fase=%d" % sim.var("_phase"))
for _ in range(200):
    if (sim.count_color(3, 16) > 1500
            and sim.count_color(1, 16) > 100
            and sim.count_color(2, 16) > 100):
        break
    sim.run(0.01)
check("ringue desenhado (cordas/apron laranja, lutadores)",
      sim.count_color(3, 16) > 1500 and sim.count_color(1, 16) > 100
      and sim.count_color(2, 16) > 100,
      "laranja=%d ciano=%d magenta=%d" % (
          sim.count_color(3, 16), sim.count_color(1, 16),
          sim.count_color(2, 16)))

# andar: Q sobe, O p/ a esquerda, A desce, P p/ a direita
stage(sim, (64, 140), (64, 50))
sim.run(0.2)
y0, t0 = sim.var("_player_y"), sim.var("_time_left_steps")
sim.hold(1, 0x04, 0.8)              # Q sobe (modo teclado)
check("Q anda p/ cima", sim.var("_player_y") <= y0 - 12,
      "player_y %d -> %d" % (y0, sim.var("_player_y")))
check("relogio do round anda", sim.var("_time_left_steps") < t0,
      "%d -> %d" % (t0, sim.var("_time_left_steps")))
stage(sim, (64, 120), (64, 50))
sim.run(0.2)
x0 = sim.var("_player_x")
sim.hold(7, 0x02, 0.7)              # O esquerda
check("O anda p/ a esquerda", sim.var("_player_x") <= x0 - 10,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))
y0 = sim.var("_player_y")
sim.hold(1, 0x01, 0.7)              # A desce
check("A anda p/ baixo", sim.var("_player_y") >= y0 + 10,
      "player_y %d -> %d" % (y0, sim.var("_player_y")))
x0 = sim.var("_player_x")
sim.hold(0, 0x04, 0.7)              # P direita
check("P anda p/ a direita", sim.var("_player_x") >= x0 + 10,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))

# jab longo: distancia 32 = 1 ponto e empurra a IA p/ tras
stage(sim, (64, 110), (64, 78))
s0, ay0 = sim.var("_score_p"), 78
ay_min = [78]
def track_min(s):
    if s.var("_ai_y") < ay_min[0]:
        ay_min[0] = s.var("_ai_y")
sim.pressed[5] = 0x02
sim.run(0.35, sample=track_min)
sim.pressed[5] = 0
sim.run(0.3, sample=track_min)
check("jab longo vale 1 ponto",
      sim.var("_score_p") == s0 + 1 and sim.var("_last_pts") == 1,
      "placar %d -> %d" % (s0, sim.var("_score_p")))
check("soco empurra o adversario p/ tras",
      ay_min[0] < ay0,
      "ai_y %d -> min %d" % (ay0, ay_min[0]))
check("placar espelhado no modo de jogo",
      sim.m.memory[0x123] == sim.var("_score_p") & 0xFF
      and sim.m.memory[0x124] == sim.var("_score_e") & 0xFF,
      "%d/%d" % (sim.m.memory[0x123], sim.m.memory[0x124]))

# soco de potencia de perto: distancia 22 = 2 pontos
stage(sim, (64, 100), (64, 78))
s0 = sim.var("_score_p")
sim.press(5, 0x02, 0.2)
sim.run(0.4)
check("soco de perto vale 2 pontos",
      sim.var("_score_p") == s0 + 2 and sim.var("_last_pts") == 2
      and sim.stat(2) >= 1,
      "placar %d -> %d potencia=%d" % (s0, sim.var("_score_p"),
                                       sim.stat(2)))

# soco no vento (distancia 50): nao pontua, IA contra-ataca
stage(sim, (64, 128), (64, 78), acool=0)
s0, c0, ay0 = sim.var("_score_p"), sim.stat(7), sim.var("_ai_y")
sim.press(5, 0x02, 0.35)
sim.run(0.1)
check("soco longe demais nao pontua",
      sim.var("_score_p") == s0,
      "placar=%d" % sim.var("_score_p"))
check("IA fareja o erro e contra-ataca",
      sim.stat(7) > c0
      and (sim.var("_ai_mode") == 3 or sim.var("_ai_y") > ay0 + 4),
      "contra=%d modo=%d ai_y %d->%d" % (sim.stat(7),
          sim.var("_ai_mode"), ay0, sim.var("_ai_y")))

# combinacao: segurar o fogo alterna socos
stage(sim, (64, 102), (64, 78))
p0, h0 = sim.stat(0), sim.stat(1)
sim.pressed[1] = 0x04               # Q: avanca junto
sim.pressed[5] = 0x02               # M segurado
sim.run(1.8)
sim.pressed[1] = 0
sim.pressed[5] = 0
sim.run(0.3)
check("segurar o fogo faz combinacao de socos",
      sim.stat(0) - p0 >= 3 and sim.stat(1) - h0 >= 2,
      "socos +%d acertos +%d" % (sim.stat(0) - p0,
                                 sim.stat(1) - h0))

# cordas: IA encurralada nao recua; na 3a seguida escapa de lado
r0 = sim.stat(6)
for _ in range(3):
    stage(sim, (64, 60), (64, 36))  # IA nas cordas de cima
    sim.press(5, 0x02, 0.2)
    sim.run(0.35)
check("soco com a IA nas cordas conta e ela nao atravessa",
      sim.stat(6) > r0 and 36 <= sim.var("_ai_y") <= 62,
      "cordas +%d ai_y=%d" % (sim.stat(6) - r0, sim.var("_ai_y")))
sim.run(0.2)
check("IA escapa de lado das cordas",
      sim.var("_ai_mode") == 4 or abs(sim.var("_ai_x") - 64) >= 4,
      "modo=%d ai_x=%d" % (sim.var("_ai_mode"), sim.var("_ai_x")))

# IA avanca quando esta longe (espera o recuo anterior passar)
stage(sim, (64, 150), (64, 50), acool=0)
ay_max = [50]
def track_max(s):
    if s.var("_ai_y") > ay_max[0]:
        ay_max[0] = s.var("_ai_y")
sim.run(3.5, sample=track_max)
check("IA avanca p/ fechar a distancia",
      ay_max[0] > 85,
      "ai_y max=%d modo=%d" % (ay_max[0], sim.var("_ai_mode")))

# IA soca e pontua de perto
stage(sim, (64, 104), (64, 78), acool=0)
se0 = sim.var("_score_e")
for _ in range(60):
    sim.run(0.1)
    if sim.var("_score_e") > se0:
        break
check("IA soca e pontua", sim.var("_score_e") > se0
      and sim.stat(4) >= 1,
      "placar IA %d -> %d" % (se0, sim.var("_score_e")))

# previa: cena montada no auge do soco
stage(sim, (64, 124), (64, 92))
sim.boxer(1, stun=25, flash=6)
sim.pressed[5] = 0x02
# foto na virada do quadro: frame_no acabou de mudar e a tela
# ainda mostra o quadro anterior completo (apagar/redesenhar
# nao e atomico; fotografar no meio mostra fantasmas)
prev_frame = sim.var("_frame_no")
prev_punch = 0
for _ in range(736):
    sim.run(1 / 368)
    if sim.var("_frame_no") != prev_frame:
        if 3 <= prev_punch <= 6:
            break
        prev_frame = sim.var("_frame_no")
    prev_punch = sim.punch_t(0)
sim.pressed[5] = 0
snapshot = bytes(sim.m.memory[0x8000:0x8000 + 6144])


class Snap:
    def pixel(self, x, y):
        b = snapshot[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
sim.run(0.5)

# nocaute: 99 + jab = 100, luta acaba e a revanche endurece
stage(sim, (64, 110), (64, 78))
sim.poke("_score_p", 99)
sim.press(5, 0x02, 0.35)
sim.run(0.6)
check("100 pontos e nocaute",
      sim.var("_score_p") >= 100 and sim.var("_phase") == 2
      and sim.var("_ko_winner") == 0,
      "placar=%d fase=%d" % (sim.var("_score_p"), sim.var("_phase")))
sim.run(4.5)
check("fim do nocaute sobe a dificuldade da revanche",
      sim.var("_game_state") == 2 and sim.var("_wins") == 1
      and sim.var("_difficulty") == 1,
      "estado=%d vitorias=%d nivel=%d" % (
          sim.var("_game_state"), sim.var("_wins"),
          sim.var("_difficulty")))
sim.press(5, 0x02)                  # M volta ao titulo
sim.run(3)
check("fogo volta ao titulo", sim.var("_game_state") == 0,
      "estado=%d" % sim.var("_game_state"))

# decisao: tempo acaba com voce na frente
sim.press(5, 0x02)
sim.run(2.5)
stage(sim, (30, 160), (98, 48))
sim.poke("_score_p", 40)
sim.poke("_score_e", 25)
poke_hold(sim, {"_time_left_steps": 5, "_phase": 1}, 0.3)
sim.run(2)
check("tempo zerado decide pelo placar",
      sim.var("_game_state") == 2 and sim.var("_ko_winner") == -1
      and sim.var("_wins") == 2 and sim.var("_difficulty") == 2,
      "estado=%d vitorias=%d nivel=%d" % (
          sim.var("_game_state"), sim.var("_wins"),
          sim.var("_difficulty")))
sim.press(5, 0x02)
sim.run(3)

# empate: placar igual no fim nao sobe a dificuldade
sim.press(5, 0x02)
sim.run(2.5)
stage(sim, (30, 160), (98, 48))
sim.poke("_score_p", 30)
sim.poke("_score_e", 30)
poke_hold(sim, {"_time_left_steps": 5, "_phase": 1}, 0.3)
sim.run(2)
check("empate nao sobe a dificuldade",
      sim.var("_game_state") == 2 and sim.var("_wins") == 2,
      "estado=%d vitorias=%d" % (sim.var("_game_state"),
                                 sim.var("_wins")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("nao travou (halted=False)", not sim.m.halted)

# ---------- cenario 2: fogo do joystick comeca
sim2 = Sim()
sim2.run(2)
sim2.press(1, 0x20)                 # fogo / tecla 9
sim2.run(2.5)                       # anuncio termina
check("fogo comeca no modo joystick",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_game_state") == 1 and sim2.var("_phase") == 1,
      "fase=%d" % sim2.var("_phase"))
stage(sim2, (64, 140), (64, 50))
sim2.run(0.2)
y0 = sim2.var("_player_y")
sim2.hold(1, 0x02, 0.7)             # joystick cima
y1 = sim2.var("_player_y")
check("joystick cima anda p/ cima", y1 <= y0 - 8,
      "player_y %d -> %d" % (y0, y1))
sim2.hold(1, 0x04, 0.9)             # joystick baixo (bit Q)
check("joystick baixo (Q) anda p/ baixo no modo joystick",
      sim2.var("_player_y") >= y1 + 10,
      "player_y %d -> %d" % (y1, sim2.var("_player_y")))
x0 = sim2.var("_player_x")
sim2.hold(1, 0x08, 0.7)             # joystick esquerda
check("joystick esquerda anda p/ o lado",
      sim2.var("_player_x") <= x0 - 8,
      "player_x %d -> %d" % (x0, sim2.var("_player_x")))
stage(sim2, (64, 100), (64, 78))
sim2.press(1, 0x20, 0.2)            # fogo soca
sim2.run(0.4)
check("fogo do joystick soca e pontua",
      sim2.var("_score_p") >= 1, "placar=%d" % sim2.var("_score_p"))
check("nao travou no joystick (halted=False)", not sim2.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

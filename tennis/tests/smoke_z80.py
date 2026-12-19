#!/usr/bin/env python3
"""Smoke test do binario do Tennis num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192, 2 bits/pixel, 32 bytes/linha).
Variaveis do jogo sao lidas da memoria pelos enderecos do .map
(game_state/phase/server/serve_no/difficulty/msg_kind sao
signed char; pontos/games/sets e espelhos sao int).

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
  pl[i] 10 bytes: x,y,vx,vy (int, 1/16 de unidade logica),
                  swing,racket (signed char)
  ball  20 bytes: x,y,z,vx,vy,vz,last_hitter,bounces,
                  is_serve,touched (int cada)
  stats: hits_p,hits_e,aces_p,aces_e,faults,outs,nets,
         points_won_p (int cada)

Cenarios, cada um numa maquina fresca:
  1. titulo (CG6 CSS=0), M comeca no teclado: saque seu com
     fogo, previa, rebatida automatica ao encostar (neutra e
     mirando com O), bola fora, rede, falta e falta dupla,
     saque da IA, vantagem/deuce, game+set com IA mais
     dificil e saque alternando, partida (melhor de 3) e
     volta ao titulo.
  2. fogo do joystick comeca (modo joystick): move na linha
     de fundo, saca com o fogo e move p/ cima/baixo (Q).
"""
import os
import re
import sys

sys.path.insert(0, os.path.expanduser(
    "~/.local/lib/python3.12/site-packages"))
import z80  # noqa: E402

BIN = sys.argv[1] if len(sys.argv) > 1 else "tennis"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/tennis-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_phase", "_points_p", "_points_e",
             "_games_p", "_games_e", "_sets_p", "_sets_e",
             "_server", "_serve_no", "_difficulty",
             "_base_difficulty", "_msg_kind", "_stats",
             "_player_x", "_player_y", "_ai_x", "_ai_y",
             "_ball_x", "_ball_y", "_ball_z", "_pl", "_ball",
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

    def wait_until(self, cond, max_sec=12.0):
        t = 0.0
        while t < max_sec:
            if cond(self):
                return True
            self.run(0.1)
            t += 0.1
        return cond(self)

    def var(self, name):            # int de 16 bits
        addr = symbols[name]
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def var8(self, name):           # signed char
        value = self.m.memory[symbols[name]]
        return value - 0x100 if value & 0x80 else value

    def poke(self, name, value):
        self.poke_at(symbols[name], value)

    def poke8(self, name, value):
        self.m.memory[symbols[name]] = value & 0xFF

    def poke_at(self, addr, value):
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def stat(self, idx):
        addr = symbols["_stats"] + idx * 2
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def actor(self, i, x, y):
        base = symbols["_pl"] + i * 10
        self.poke_at(base + 0, x << 4)
        self.poke_at(base + 2, y << 4)
        self.poke_at(base + 4, 0)
        self.poke_at(base + 6, 0)
        self.m.memory[base + 8] = 0

    def set_ball(self, x, y, z, vx, vy, vz, last, bounces=0,
                 is_serve=0):
        base = symbols["_ball"]
        self.poke_at(base + 0, x << 4)
        self.poke_at(base + 2, y << 4)
        self.poke_at(base + 4, z << 4)
        self.poke_at(base + 6, vx)
        self.poke_at(base + 8, vy)
        self.poke_at(base + 10, vz)
        self.poke_at(base + 12, last)
        self.poke_at(base + 14, bounces)
        self.poke_at(base + 16, is_serve)
        self.poke_at(base + 18, 0)

    def ball_vx(self):
        addr = symbols["_ball"] + 6
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def pixel(self, x, y):
        b = self.m.memory[0x8000 + y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3

    def count_color(self, color, y0=0, y1=192):
        return sum(1 for y in range(y0, y1) for x in range(128)
                   if self.pixel(x, y) == color)


# paleta CG6 CSS=0: verde/amarelo/azul/vermelho
PAL0 = [(32, 160, 64), (240, 216, 64), (32, 64, 200), (216, 48, 48)]


def save_images(sim, ppm_path, png="preview.png"):
    with open(ppm_path, "wb") as f:
        f.write(b"P6\n128 192\n255\n")
        for y in range(192):
            for x in range(128):
                f.write(bytes(PAL0[sim.pixel(x, y)]))
    try:
        from PIL import Image
    except ImportError:
        return False
    img = Image.new("RGB", (128, 192))
    img.putdata([PAL0[sim.pixel(x, y)]
                 for y in range(192) for x in range(128)])
    img = img.resize((512, 768), Image.NEAREST)
    img.save(png)
    return True


checks = []


def check(name, ok, detail=""):
    checks.append(ok)
    print(("OK  " if ok else "FALHA"), name, detail)


def stage_rally(sim, px, py, ax, ay, ball):
    """monta um rally: jogadores e bola, fase de jogo"""
    sim.actor(0, px, py)
    sim.actor(1, ax, ay)
    sim.set_ball(*ball)
    sim.poke8("_msg_kind", 0)
    sim.poke8("_phase", 1)


def win_point(sim, winner):
    """segundo quique decide o ponto p/ quem bateu por ultimo"""
    if winner == 0:
        stage_rally(sim, 0, 90, 55, -30,
                    (0, -92, 3, 0, -70, -50, 0, 1, 0))
    else:
        stage_rally(sim, 55, 30, 0, -90,
                    (0, 92, 3, 0, 70, -50, 1, 1, 0))
    return sim.wait_until(lambda s: s.var8("_phase") == 2, 6)


# ---------- cenario 1: titulo e partida no teclado
sim = Sim()
sim.run(3)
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
check("tela de titulo desenhada (quadra azul, linhas amarelas)",
      sim.count_color(2) > 3000 and sim.count_color(1) > 500
      and sim.count_color(3) > 200 and sim.count_color(0) > 1000,
      "verde=%d amarelo=%d azul=%d vermelho=%d" % (
          sim.count_color(0), sim.count_color(1),
          sim.count_color(2), sim.count_color(3)))
save_images(sim, "/tmp/tennis-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
ok = sim.wait_until(lambda s: s.var8("_game_state") == 1
                    and s.var8("_phase") == 0, 10)
check("M comeca no teclado, voce saca o 1o game",
      ok and sim.var("_control_joystick_mode") == 0
      and sim.var8("_server") == 0 and sim.var8("_serve_no") == 1
      and sim.var("_player_y") > 95,
      "fase=%d sacador=%d player_y=%d" % (
          sim.var8("_phase"), sim.var8("_server"),
          sim.var("_player_y")))
check("quadra em perspectiva desenhada",
      sim.count_color(2, 16) > 3000 and sim.count_color(1, 16) > 300,
      "azul=%d amarelo=%d" % (sim.count_color(2, 16),
                              sim.count_color(1, 16)))

# mover ao longo da linha de fundo antes de sacar
x0 = sim.var("_player_x")
sim.hold(7, 0x02, 0.6)              # O esquerda
check("O move p/ a esquerda na linha de fundo",
      sim.var("_player_x") <= x0 - 5,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))
sim.hold(0, 0x04, 0.6)              # P direita
check("P move p/ a direita", sim.var("_player_x") >= x0 - 2,
      "player_x=%d" % sim.var("_player_x"))

# saque com o fogo: bola cruza a rede p/ o campo da IA
sim.press(5, 0x02, 0.2)
saw_cross = sim.wait_until(
    lambda s: s.var("_ball_y") < -10 or s.var8("_phase") != 1, 8)
check("fogo saca e a bola cruza a rede",
      saw_cross and sim.var("_ball_y") < -10,
      "ball_y=%d fase=%d" % (sim.var("_ball_y"), sim.var8("_phase")))
# IA devolve ou o ponto acaba (ace/falta nao: saque neutro entra)
hits_e0 = sim.stat(1)
ok = sim.wait_until(
    lambda s: s.stat(1) > hits_e0 or s.var8("_phase") == 2, 10)
check("IA devolve o saque ou o ponto termina",
      ok, "rebatidas IA=%d fase=%d pontos %d-%d" % (
          sim.stat(1), sim.var8("_phase"),
          sim.var("_points_p"), sim.var("_points_e")))

# previa: placar montado, cena de rally sobre a rede
sim.wait_until(lambda s: s.var8("_phase") in (0, 1), 12)
sim.poke("_games_p", 3)
sim.poke("_games_e", 2)
sim.poke("_points_p", 2)
sim.poke("_points_e", 1)
sim.poke("_sets_p", 1)
win_point(sim, 0)                   # forca HUD/quadra novos
sim.wait_until(lambda s: s.var8("_phase") == 0, 12)
stage_rally(sim, -20, 82, 24, -78, (8, -14, 36, -20, 55, 10, 1, 0, 0))
for _ in range(240):
    sim.run(0.05)
    # quadro completo: HUD pronto e os dois jogadores na tela
    if (sim.count_color(1, 0, 15) > 40
            and sim.count_color(3, 120, 192) > 40
            and sim.count_color(1, 30, 90) > 40):
        break
stage_rally(sim, -20, 82, 24, -78, (8, -14, 36, -20, 55, 10, 1, 0, 0))
for _ in range(150):                # espera um quadro completo
    sim.run(0.02)
    if (sim.count_color(3, 120, 192) > 40
            and sim.count_color(1, 30, 90) > 40):
        break
snapshot = bytes(sim.m.memory[0x8000:0x8000 + 6144])


class Snap:
    def pixel(self, x, y):
        b = snapshot[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# rebatida automatica ao encostar (sem apertar fogo)
sim.wait_until(lambda s: s.var8("_phase") in (0, 1), 12)
hits_p0 = sim.stat(0)
stage_rally(sim, 0, 90, 0, -90, (0, 58, 26, 0, 95, 0, 1, 1, 0))
ok = sim.wait_until(lambda s: s.stat(0) > hits_p0, 8)
check("encostar na bola rebate automaticamente",
      ok and sim.ball_vx() is not None,
      "rebatidas=%d ball_y=%d" % (sim.stat(0), sim.var("_ball_y")))
ok = sim.wait_until(lambda s: s.var("_ball_y") < 40
                    or s.var8("_phase") == 2, 8)
check("rebatida manda a bola p/ o campo da IA",
      ok and sim.var("_ball_y") < 40,
      "ball_y=%d" % sim.var("_ball_y"))

# direcao conforme o movimento: segurar O mira no canto esquerdo
sim.wait_until(lambda s: s.var8("_phase") in (0, 1), 12)
hits_p0 = sim.stat(0)
stage_rally(sim, 10, 90, 0, -90, (10, 58, 26, 0, 95, 0, 1, 1, 0))
sim.pressed[7] = 0x02               # O segurado durante o contato
ok = sim.wait_until(lambda s: s.stat(0) > hits_p0, 8)
vx = sim.ball_vx()
sim.pressed[7] = 0
check("segurar O na rebatida mira p/ a esquerda",
      ok and vx < -25, "vx=%d" % vx)

# bola fora: primeiro quique alem da linha de fundo
sim.wait_until(lambda s: s.var8("_phase") in (0, 1), 12)
outs0, pe0 = sim.stat(5), sim.var("_points_e")
stage_rally(sim, 0, 90, 55, -30, (0, -88, 26, 0, -110, 30, 0, 0, 0))
ok = sim.wait_until(lambda s: s.var8("_phase") == 2, 8)
check("bola fora da ponto p/ a IA",
      ok and sim.stat(5) > outs0 and sim.var("_points_e") == pe0 + 1,
      "foras=%d pontos IA=%d msg=%d" % (
          sim.stat(5), sim.var("_points_e"), sim.var8("_msg_kind")))

# rede: cruza o plano da rede baixo demais
sim.wait_until(lambda s: s.var8("_phase") == 0, 12)
nets0, pe0 = sim.stat(6), sim.var("_points_e")
stage_rally(sim, 0, 90, 0, -90, (0, 22, 10, 0, -95, -25, 0, 0, 0))
ok = sim.wait_until(lambda s: s.var8("_phase") == 2, 8)
check("bola na rede da ponto p/ a IA",
      ok and sim.stat(6) > nets0 and sim.var("_points_e") == pe0 + 1,
      "redes=%d msg=%d" % (sim.stat(6), sim.var8("_msg_kind")))

# falta de saque (quadrado errado) e falta dupla
sim.wait_until(lambda s: s.var8("_phase") == 0, 12)
sim.poke8("_server", 0)
sim.poke8("_serve_no", 1)
sim.poke("_points_p", 0)
sim.poke("_points_e", 0)
faults0 = sim.stat(4)
stage_rally(sim, 10, 106, -18, -92,
            (20, -18, 8, 0, -60, -35, 0, 0, 1))
ok = sim.wait_until(lambda s: s.var8("_phase") == 3, 8)
check("saque no quadrado errado e falta",
      ok and sim.stat(4) > faults0 and sim.var8("_serve_no") == 2,
      "faltas=%d saque=%d" % (sim.stat(4), sim.var8("_serve_no")))
ok = sim.wait_until(lambda s: s.var8("_phase") == 0
                    and s.var8("_serve_no") == 2, 12)
check("segundo saque depois da falta", ok,
      "fase=%d saque=%d" % (sim.var8("_phase"),
                            sim.var8("_serve_no")))
pe0 = sim.var("_points_e")
stage_rally(sim, 10, 106, -18, -92,
            (20, -18, 8, 0, -60, -35, 0, 0, 1))
ok = sim.wait_until(lambda s: s.var8("_phase") == 2, 8)
check("falta dupla da o ponto p/ a IA",
      ok and sim.var("_points_e") == pe0 + 1,
      "pontos IA=%d" % sim.var("_points_e"))

# saque da IA: ela saca sozinha e a bola vem p/ o seu campo
sim.wait_until(lambda s: s.var8("_phase") == 0, 12)
sim.poke8("_server", 1)
sim.poke8("_serve_no", 1)
sim.actor(1, -10, -106)
sim.actor(0, 18, 92)
sim.set_ball(-10, -106, 30, 0, 0, 0, -1)
sim.poke8("_msg_kind", 0)
sim.poke8("_phase", 0)
faults0 = sim.stat(4)
seen = {"y": -999}


def watch(s):
    if s.var("_ball_y") > seen["y"]:
        seen["y"] = s.var("_ball_y")


sim.run(6, sample=watch)
check("IA saca sozinha p/ o seu campo",
      seen["y"] > 10 or sim.stat(4) > faults0,
      "ball_y max=%d faltas=%d" % (seen["y"], sim.stat(4)))

# vantagem e deuce
sim.wait_until(lambda s: s.var8("_phase") in (0, 1), 12)
sim.poke("_points_p", 3)
sim.poke("_points_e", 3)
sim.poke("_games_p", 2)
sim.poke("_games_e", 2)
win_point(sim, 0)
check("vantagem: 4-3 nao fecha o game",
      sim.var("_points_p") == 4 and sim.var("_games_p") == 2,
      "pontos %d-%d games %d-%d" % (
          sim.var("_points_p"), sim.var("_points_e"),
          sim.var("_games_p"), sim.var("_games_e")))
sim.wait_until(lambda s: s.var8("_phase") == 0, 12)
win_point(sim, 1)
check("deuce de volta: 4-4",
      sim.var("_points_p") == 4 and sim.var("_points_e") == 4,
      "pontos %d-%d" % (sim.var("_points_p"), sim.var("_points_e")))

# game + set: saque alterna, IA sobe de nivel
sim.wait_until(lambda s: s.var8("_phase") == 0, 12)
server0 = sim.var8("_server")
diff0 = sim.var8("_difficulty")
sim.poke("_points_p", 4)
sim.poke("_points_e", 3)
sim.poke("_games_p", 5)
sim.poke("_games_e", 4)
sim.poke("_sets_p", 0)
sim.poke("_sets_e", 0)
win_point(sim, 0)
check("game fecha o set 6-4 e zera os games",
      sim.var("_sets_p") == 1 and sim.var("_games_p") == 0
      and sim.var("_points_p") == 0,
      "sets %d-%d games %d-%d" % (
          sim.var("_sets_p"), sim.var("_sets_e"),
          sim.var("_games_p"), sim.var("_games_e")))
check("saque alterna no game seguinte",
      sim.var8("_server") != server0,
      "sacador %d -> %d" % (server0, sim.var8("_server")))
check("IA melhora a cada set",
      sim.var8("_difficulty") == diff0 + 1,
      "nivel %d -> %d" % (diff0, sim.var8("_difficulty")))
check("games espelhados no modo de jogo",
      mem[0x123] == sim.var("_games_p") & 0xFF
      and mem[0x124] == sim.var("_games_e") & 0xFF,
      "%d/%d" % (mem[0x123], mem[0x124]))

# segundo set fecha a partida (melhor de 3)
sim.wait_until(lambda s: s.var8("_phase") == 0, 14)
sim.poke("_sets_p", 1)
sim.poke("_games_p", 5)
sim.poke("_games_e", 0)
sim.poke("_points_p", 3)
sim.poke("_points_e", 0)
win_point(sim, 0)
ok = sim.wait_until(lambda s: s.var8("_game_state") == 2, 16)
check("vencer 2 sets encerra a partida e sobe a base",
      ok and sim.var("_sets_p") == 2
      and sim.var8("_base_difficulty") == 1,
      "estado=%d sets=%d base=%d" % (
          sim.var8("_game_state"), sim.var("_sets_p"),
          sim.var8("_base_difficulty")))
for _ in range(30):                 # M volta ao titulo
    sim.press(5, 0x02, 0.2)
    if sim.var8("_game_state") == 0:
        break
ok = sim.var8("_game_state") == 0
check("fogo volta ao titulo", ok,
      "estado=%d" % sim.var8("_game_state"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("nao travou (halted=False)", not sim.m.halted)

# ---------- cenario 2: fogo do joystick comeca
sim2 = Sim()
sim2.run(3)
sim2.press(1, 0x20)                 # fogo / tecla 9
ok = sim2.wait_until(lambda s: s.var8("_game_state") == 1
                     and s.var8("_phase") == 0, 12)
check("fogo comeca no modo joystick",
      ok and sim2.var("_control_joystick_mode") == 1,
      "fase=%d" % sim2.var8("_phase"))
x0 = sim2.var("_player_x")
sim2.hold(1, 0x08, 0.6)             # joystick esquerda
check("joystick esquerda move na linha de fundo",
      sim2.var("_player_x") <= x0 - 5,
      "player_x %d -> %d" % (x0, sim2.var("_player_x")))
sim2.press(1, 0x20, 0.2)            # fogo saca
ok = sim2.wait_until(lambda s: s.var8("_phase") == 1
                     and s.var("_ball_y") < 60, 10)
check("fogo do joystick saca", ok,
      "fase=%d ball_y=%d" % (sim2.var8("_phase"),
                             sim2.var("_ball_y")))
y0 = sim2.var("_player_y")
sim2.hold(1, 0x02, 0.7)             # joystick cima
y1 = sim2.var("_player_y")
check("joystick cima avanca p/ a rede", y1 <= y0 - 6,
      "player_y %d -> %d" % (y0, y1))
sim2.hold(1, 0x04, 0.9)             # joystick baixo (bit Q)
check("joystick baixo (Q) recua no modo joystick",
      sim2.var("_player_y") >= y1 + 8,
      "player_y %d -> %d" % (y1, sim2.var("_player_y")))
check("nao travou no joystick (halted=False)", not sim2.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

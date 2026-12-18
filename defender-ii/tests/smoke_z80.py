#!/usr/bin/env python3
"""Smoke test do binario do DEFENDER II num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m). alien_y/state,
hum_y/state e alien_hum sao bytes; alien_wx/hum_wx sao ints.

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF (IOA entrada, IOB saida): o latch de
linha (reg 14) so e aceito com IOA saida e a leitura da matriz
(reg 15) so devolve dados com IOB entrada. Se o jogo nao
reescrever o reg7 a cada varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): H=02 P=04   Y2 (0xFB): B=01   Y5 (0xDF): M=02
  Y7 (0x7F): O=02         Y4 (0xEF): espaco=08
  Y6 (0xBF): V=04 (inviso)
Estados do alienigena: 1 lander procurando, 2 subindo com
humanoide, 3 mutante, 4 bomber, 5 pod, 6 enxame (swarmer),
7 baiter.

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): voar, subir/descer, atirar e
     derrubar um mutante; previa da partida.
  2. rapto: raptor desce, agarra o humanoide, sobe e vira
     mutante no topo (humanoide perdido).
  3. resgate: apanhar humanoide em queda e devolver ao solo.
  4. bomba inteligente (B) e hiperespaco (H).
  5. inviso (V): gasta carga, mutante nao mata; portal teleporta.
  6. pod atirado abre em enxame e vale 1000; bomber solta bomba;
     baiter nasce quando o temporizador vence.
  7. fim de onda: bonus por humanoide e onda 2.
  8. planeta perdido: ultimo humanoide morre, landers viram
     mutantes.
  9. fogo do joystick comeca (modo joystick): voar, descer com o
     bit Q, atirar e bomba com baixo+fogo.
 10. morte com 1 vida: fim de jogo e volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "defender2"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/defender2-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_wave", "_bombs", "_ship_wx",
             "_ship_y", "_cam_x", "_humanoids_alive", "_landers_left",
             "_landers_to_spawn", "_kills", "_shots_fired",
             "_bombs_used", "_hyperspace_count", "_game_state",
             "_invuln", "_alien_wx", "_hum_wx", "_alien_y",
             "_alien_state", "_hum_y", "_hum_state", "_alien_hum",
             "_control_joystick_mode", "_ticks", "_inviso_charges",
             "_inviso_timer", "_portal_wx", "_portal_uses",
             "_extras_to_spawn", "_baiter_timer", "_eb_life"):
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

    def var_b(self, name, idx=0):
        return self.m.memory[symbols[name] + idx]

    def poke(self, name, value, idx=0):
        addr = symbols[name] + idx * 2
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def poke_b(self, name, value, idx=0):
        self.m.memory[symbols[name] + idx] = value & 0xFF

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
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    sim.poke("_invuln", 9999)
    return sim


# ---------- cenario 1: titulo, M comeca, voar/atirar
sim = Sim()
sim.run(2)
check("video CG6 (porta 0x80=0x98)", sim.video_mode == 0x98,
      hex(sim.video_mode or 0))
check("reg7 configurado no titulo (IOA saida, IOB entrada)",
      (sim.ay_regs[7] & 0xC0) == 0x40, hex(sim.ay_regs[7]))
check("sem violacao de direcao do AY", sim.direction_violations == 0,
      str(sim.direction_violations))
check("linhas varridas Y0/Y1/Y2/Y4/Y5/Y6/Y7 (inclui B, H e V)",
      {0xFE, 0xFD, 0xFB, 0xEF, 0xDF, 0xBF, 0x7F} <= sim.latches_seen,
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
check("titulo desenhado (ceu azul, solo verde, DEFENDER II amarelo)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 1500
      and sim.colors()[1] > 300 and sim.var("_game_state") == 0,
      str(sim.colors()))
save_images(sim, "/tmp/defender2-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: onda 1, 3 vidas, 3 bombas, "
      "3 cargas de inviso, 10 humanoides, 13 inimigos (10 landers "
      "+ 3 extras)",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1 and sim.var("_lives") == 3
      and sim.var("_bombs") == 3 and sim.var("_wave") == 1
      and sim.var("_inviso_charges") == 3
      and sim.var("_humanoids_alive") == 10
      and sim.var("_landers_left") == 13,
      "vidas=%d bombas=%d inviso=%d hum=%d inimigos=%d" % (
          sim.var("_lives"), sim.var("_bombs"),
          sim.var("_inviso_charges"), sim.var("_humanoids_alive"),
          sim.var("_landers_left")))
check("primeiro extra da onda e um bomber",
      any(sim.var_b("_alien_state", i) == 4 for i in range(6)),
      "estados=%s" % [sim.var_b("_alien_state", i) for i in range(6)])
sim.poke("_invuln", 9999)
wx0, cam0 = sim.var("_ship_wx"), sim.var("_cam_x")
sim.hold(0, 0x04, 1.2)                  # P voa p/ direita
check("P voa para a direita e o mundo rola (camera anda)",
      sim.var("_ship_wx") > wx0 + 20 and sim.var("_cam_x") != cam0,
      "ship_wx %d -> %d, cam %d -> %d" % (
          wx0, sim.var("_ship_wx"), cam0, sim.var("_cam_x")))
sim.run(0.8)                            # inercia desacelera
y0 = sim.var("_ship_y")
sim.hold(1, 0x04, 0.6)                  # Q sobe (modo teclado)
check("Q sobe no modo teclado", sim.var("_ship_y") < y0 - 8,
      "ship_y %d -> %d" % (y0, sim.var("_ship_y")))
y0 = sim.var("_ship_y")
sim.hold(1, 0x01, 0.6)                  # A desce
check("A desce", sim.var("_ship_y") > y0 + 8,
      "ship_y %d -> %d" % (y0, sim.var("_ship_y")))
# previa: portal, lander subindo com humanoide, bomber, pod,
# enxame, baiter, mutante e a nave atirando
cam = sim.var("_cam_x")
sim.poke("_invuln", 0)
sim.poke("_portal_wx", (cam + 104) & 1023)
sim.poke("_alien_wx", (cam + 64) & 1023, 0)
sim.poke_b("_alien_y", 62, 0)
sim.poke_b("_alien_state", 2, 0)        # subindo
sim.poke_b("_alien_hum", 0, 0)
sim.poke("_hum_wx", (cam + 68) & 1023, 0)
sim.poke_b("_hum_y", 69, 0)
sim.poke_b("_hum_state", 1, 0)          # raptado
for slot, sx, yy, st in ((1, 92, 44, 4), (2, 18, 104, 5),
                         (3, 112, 108, 6), (4, 24, 48, 7),
                         (5, 88, 128, 3)):
    sim.poke("_alien_wx", (cam + sx) & 1023, slot)
    sim.poke_b("_alien_y", yy, slot)
    sim.poke_b("_alien_state", st, slot)
    sim.poke_b("_alien_hum", 1, slot)
sim.poke("_hum_wx", (cam + 58) & 1023, 2)
sim.poke_b("_hum_state", 0, 2)
sim.pressed[0] = 0x04                   # P
sim.pressed[5] = 0x02                   # M atira
best = (0, None)
for _ in range(25):
    sim.run(0.02)
    score_px = 0
    for yy in range(34, 154):
        for xx in range(128):
            if sim.pixel(xx, yy) in (1, 3):
                score_px += 1
    for yy in range(15, 31):            # radar povoado conta muito
        for xx in range(128):
            if sim.pixel(xx, yy) != 2:
                score_px += 20
    if score_px > best[0]:
        best = (score_px, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        return (best[1][y * 32 + (x >> 2)] >>
                (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
sim.pressed[0] = 0
sim.pressed[5] = 0
sim.run(1.2)                            # cooldown do tiro da previa
sim.poke("_invuln", 9999)
check("M atira", sim.var("_shots_fired") >= 1,
      "tiros=%d" % sim.var("_shots_fired"))
# tiro derruba mutante a frente da nave (ate 3 tentativas: o
# edge do fogo pode cair no cooldown entre quadros)
kills0, score0 = sim.var("_kills"), sim.varu("_score")
for _ in range(3):
    if sim.var("_kills") > kills0:
        break
    sim.poke("_alien_wx", (sim.var("_ship_wx") + 50) & 1023, 1)
    sim.poke_b("_alien_y", sim.var("_ship_y"), 1)
    sim.poke_b("_alien_state", 3, 1)
    sim.press(5, 0x02, 0.15)
    sim.run(0.8)
check("tiro derruba o mutante e pontua 150",
      sim.var("_kills") > kills0 and sim.varu("_score") >= score0 + 150,
      "kills %d -> %d, pontos %d -> %d" % (
          kills0, sim.var("_kills"), score0, sim.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      mem[0x123] == min(255, sim.varu("_score") // 100),
      "MC_SCOREA=%d pontos=%d" % (mem[0x123], sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: rapto e mutante no topo
sim2 = start_keyboard()
sim2.poke("_alien_wx", sim2.var("_hum_wx", 0), 0)
sim2.poke_b("_alien_y", sim2.var_b("_hum_y", 0) - 6, 0)
sim2.poke_b("_alien_state", 1, 0)       # procurando
sim2.poke_b("_alien_hum", 0xFF, 0)
sim2.run(1.5)
check("raptor agarra o humanoide e sobe com ele",
      sim2.var_b("_hum_state", 0) == 1
      and sim2.var_b("_alien_state", 0) == 2,
      "hum_estado=%d alien_estado=%d alien_y=%d" % (
          sim2.var_b("_hum_state", 0), sim2.var_b("_alien_state", 0),
          sim2.var_b("_alien_y", 0)))
sim2.poke_b("_alien_y", 44, 0)          # perto do topo
sim2.run(1.5)
check("no topo o humanoide se perde e o raptor vira mutante",
      sim2.var_b("_alien_state", 0) == 3
      and sim2.var_b("_hum_state", 0) == 4
      and sim2.var("_humanoids_alive") == 9,
      "alien_estado=%d hum_estado=%d vivos=%d" % (
          sim2.var_b("_alien_state", 0), sim2.var_b("_hum_state", 0),
          sim2.var("_humanoids_alive")))

# ---------- cenario 3: apanhar em queda e devolver ao solo
sim3 = start_keyboard()
sim3.poke("_hum_wx", sim3.var("_ship_wx"), 1)
sim3.poke_b("_hum_y", sim3.var("_ship_y") + 6, 1)
sim3.poke_b("_hum_state", 2, 1)         # caindo
sim3.run(0.6)
check("apanhar humanoide em queda vale 500",
      sim3.var_b("_hum_state", 1) == 3 and sim3.varu("_score") >= 500,
      "hum_estado=%d pontos=%d" % (sim3.var_b("_hum_state", 1),
                                   sim3.varu("_score")))
sim3.poke("_ship_y", 160)               # desce ate o solo
sim3.run(1.0)
check("devolver ao solo vale mais 500",
      sim3.var_b("_hum_state", 1) == 0 and sim3.varu("_score") >= 1000,
      "hum_estado=%d pontos=%d" % (sim3.var_b("_hum_state", 1),
                                   sim3.varu("_score")))

# ---------- cenario 4: bomba inteligente e hiperespaco
sim4 = start_keyboard()
sim4.poke("_alien_wx", (sim4.var("_cam_x") + 100) & 1023, 0)
sim4.poke_b("_alien_y", 60, 0)
sim4.poke_b("_alien_state", 3, 0)       # mutante na tela
sim4.press(2, 0x01, 0.2)                # B bomba
sim4.run(0.8)
check("B bomba inteligente limpa a tela e gasta uma bomba",
      sim4.var("_bombs") == 2 and sim4.var("_bombs_used") == 1
      and sim4.var("_kills") >= 1
      and sim4.var_b("_alien_state", 0) == 0,
      "bombas=%d usadas=%d kills=%d" % (sim4.var("_bombs"),
                                        sim4.var("_bombs_used"),
                                        sim4.var("_kills")))
sim4.press(0, 0x02, 0.2)                # H hiperespaco
sim4.run(1.5)
check("H hiperespaco dispara (teleporte ou morte)",
      sim4.var("_hyperspace_count") == 1,
      "hiper=%d vidas=%d ship_wx=%d" % (sim4.var("_hyperspace_count"),
                                        sim4.var("_lives"),
                                        sim4.var("_ship_wx")))

# ---------- cenario 5: inviso e portal
sim4b = start_keyboard()
sim4b.press(6, 0x04, 0.2)               # V inviso
sim4b.run(0.5)
check("V ativa o inviso e gasta uma carga",
      sim4b.var("_inviso_charges") == 2
      and sim4b.var("_inviso_timer") > 0,
      "cargas=%d timer=%d" % (sim4b.var("_inviso_charges"),
                              sim4b.var("_inviso_timer")))
sim4b.poke("_invuln", 0)
sim4b.poke("_alien_wx", sim4b.var("_ship_wx"), 0)
sim4b.poke_b("_alien_y", sim4b.var("_ship_y"), 0)
sim4b.poke_b("_alien_state", 3, 0)      # mutante em cima da nave
sim4b.run(0.8)
check("invisivel, o mutante nao mata a nave",
      sim4b.var("_lives") == 3,
      "vidas=%d" % sim4b.var("_lives"))
sim4b.poke("_invuln", 9999)
sim4b.poke("_ship_wx", sim4b.var("_portal_wx"))
sim4b.poke("_ship_y", 78)
sim4b.poke("_cam_x", (sim4b.var("_portal_wx") - 64) & 1023)
sim4b.run(0.8)
check("entrar no portal teleporta a nave",
      sim4b.var("_portal_uses") >= 1,
      "usos=%d ship_wx=%d portal_wx=%d" % (
          sim4b.var("_portal_uses"), sim4b.var("_ship_wx"),
          sim4b.var("_portal_wx")))

# ---------- cenario 6: pod abre em enxame, bomber solta bomba,
# baiter nasce no temporizador
sim4c = start_keyboard()
sim4c.poke("_alien_wx", (sim4c.var("_ship_wx") + 50) & 1023, 0)
sim4c.poke_b("_alien_y", sim4c.var("_ship_y"), 0)
sim4c.poke_b("_alien_state", 5, 0)      # pod a frente da nave
for _ in range(3):
    if sim4c.varu("_score") >= 1000:
        break
    sim4c.poke("_alien_wx", (sim4c.var("_ship_wx") + 50) & 1023, 0)
    sim4c.poke_b("_alien_y", sim4c.var("_ship_y"), 0)
    sim4c.poke_b("_alien_state", 5, 0)
    sim4c.press(5, 0x02, 0.15)          # M atira
    sim4c.run(0.8)
swarm = sum(1 for i in range(6) if sim4c.var_b("_alien_state", i) == 6)
check("pod atirado vale 1000 e abre em enxame",
      sim4c.varu("_score") >= 1000 and swarm >= 1,
      "pontos=%d enxame=%d" % (sim4c.varu("_score"), swarm))
sim4c.poke("_alien_wx", (sim4c.var("_cam_x") + 90) & 1023, 1)
sim4c.poke_b("_alien_y", 56, 1)
sim4c.poke_b("_alien_state", 4, 1)      # bomber
sim4c.poke_b("_alien_hum", 1, 1)
seen_bomb = [False]
sim4c.run(9, sample=lambda s: seen_bomb.__setitem__(
    0, seen_bomb[0] or s.var("_eb_life") > 0))
check("bomber solta bomba que cai", seen_bomb[0])
sim4d = start_keyboard()
sim4d.poke("_baiter_timer", 1)
sim4d.run(1.0)
check("baiter nasce quando o temporizador vence",
      any(sim4d.var_b("_alien_state", i) == 7 for i in range(6)),
      "estados=%s" % [sim4d.var_b("_alien_state", i)
                      for i in range(6)])

# ---------- cenario 7: fim de onda
sim5 = start_keyboard()
for i in range(6):
    sim5.poke_b("_alien_state", 0, i)
sim5.poke("_landers_to_spawn", 0)
sim5.poke("_extras_to_spawn", 0)
sim5.run(4.5)
check("onda completa paga bonus e avanca para a onda 2",
      sim5.var("_wave") >= 2 and sim5.varu("_score") >= 1000,
      "onda=%d pontos=%d" % (sim5.var("_wave"), sim5.varu("_score")))

# ---------- cenario 8: planeta perdido
sim6 = start_keyboard()
for i in range(9):
    sim6.poke_b("_hum_state", 4, i)     # mortos
sim6.poke_b("_hum_y", 100, 9)
sim6.poke_b("_hum_state", 2, 9)         # ultimo caindo de alto
sim6.run(6)
states = [sim6.var_b("_alien_state", i) for i in range(6)]
check("planeta perdido: sem humanoides, landers viram mutantes",
      sim6.var("_humanoids_alive") == 0
      and all(st not in (1, 2) for st in states)
      and sim6.var("_game_state") == 1,
      "vivos=%d estados=%s" % (sim6.var("_humanoids_alive"), states))

# ---------- cenario 9: joystick comeca e joga
sim7 = Sim()
sim7.run(2)
sim7.press(1, 0x20)                     # fogo comeca
sim7.run(0.5)
sim7.poke("_invuln", 9999)
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var("_game_state") == 1 and sim7.var("_lives") == 3)
wx0 = sim7.var("_ship_wx")
sim7.hold(1, 0x10, 1.0)                 # joystick direita
check("joystick direita voa", sim7.var("_ship_wx") > wx0 + 15,
      "ship_wx %d -> %d" % (wx0, sim7.var("_ship_wx")))
sim7.run(0.8)
y0 = sim7.var("_ship_y")
sim7.hold(1, 0x04, 0.6)                 # joystick baixo (bit Q)
check("joystick baixo (bit Q) desce no modo joystick",
      sim7.var("_ship_y") > y0 + 8,
      "ship_y %d -> %d" % (y0, sim7.var("_ship_y")))
sim7.press(1, 0x20, 0.15)               # fogo atira
check("fogo do joystick atira", sim7.var("_shots_fired") >= 1,
      "tiros=%d" % sim7.var("_shots_fired"))
sim7.pressed[1] = 0x04                  # baixo segurado
sim7.run(0.3)
sim7.pressed[1] = 0x04 | 0x20           # baixo+fogo = bomba
sim7.run(0.5)
sim7.pressed[1] = 0
sim7.run(0.5)
check("baixo+fogo no joystick solta a bomba inteligente",
      sim7.var("_bombs_used") == 1 and sim7.var("_bombs") == 2,
      "usadas=%d bombas=%d" % (sim7.var("_bombs_used"),
                               sim7.var("_bombs")))
check("nao travou (halted=False)", not sim7.m.halted)

# ---------- cenario 10: morte, fim de jogo, volta ao titulo
sim8 = start_keyboard()
sim8.poke("_lives", 1)
sim8.poke("_invuln", 0)
sim8.poke("_alien_wx", sim8.var("_ship_wx"), 0)
sim8.poke_b("_alien_y", sim8.var("_ship_y"), 0)
sim8.poke_b("_alien_state", 3, 0)       # mutante em cima da nave
sim8.run(3.5)
check("colisao com 1 vida leva ao fim de jogo",
      sim8.var("_lives") == 0 and sim8.var("_game_state") == 2,
      "vidas=%d estado=%d" % (sim8.var("_lives"),
                              sim8.var("_game_state")))
sim8.press(5, 0x02)                     # M volta
sim8.run(0.8)
check("fogo no fim de jogo volta ao titulo",
      sim8.var("_game_state") == 0,
      "estado=%d" % sim8.var("_game_state"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

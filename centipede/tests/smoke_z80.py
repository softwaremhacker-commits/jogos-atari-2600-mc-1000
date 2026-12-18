#!/usr/bin/env python3
"""Smoke test do binario do CENTIPEDE num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): mover O/P/Q/A e atirar.
  2. cogumelo leva 4 tiros, some e pontua.
  3. tiro no corpo divide a centopeia (vira cogumelo, nova cabeca).
  4. bater em cogumelo desce e inverte; veneno faz mergulhar.
  5. escorpiao envenena, pulga deixa cogumelos, aranha mata e
     os cogumelos danificados/envenenados sao restaurados.
  6. limpar a centopeia avanca a fase.
  7. fogo do joystick comeca (modo joystick): mover e atirar.
  8. perder a ultima vida mostra fim de jogo e volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "centipede"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/centipede-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_player_x", "_player_y", "_score", "_lives", "_level",
             "_seg_count", "_mushrooms_count", "_poison_count",
             "_shots_fired", "_segs_killed", "_spider_on", "_flea_on",
             "_scorpion_on", "_game_state", "_last_restored",
             "_spider_timer", "_flea_timer", "_scorpion_timer",
             "_spider_x", "_spider_y", "_flea_x", "_flea_y",
             "_scorpion_x", "_scorpion_y", "_invuln", "_mush",
             "_seg_x", "_seg_y", "_seg_dir", "_seg_on", "_seg_head",
             "_seg_dive", "_control_joystick_mode", "_ticks"):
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

    def varu(self, name):
        addr = symbols[name]
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def byte(self, name, idx=0):
        return self.m.memory[symbols[name] + idx]

    def sbyte(self, name, idx=0):
        v = self.byte(name, idx)
        return v - 256 if v & 0x80 else v

    def poke_byte(self, name, idx, value):
        self.m.memory[symbols[name] + idx] = value & 0xFF

    def mush(self, cx, cy):
        return self.byte("_mush", cy * 32 + cx)

    def set_mush(self, cx, cy, value):
        self.poke_byte("_mush", cy * 32 + cx, value)

    def set_seg(self, i, x, y, direction, head, on=1, dive=0):
        self.poke_byte("_seg_x", i, x)
        self.poke_byte("_seg_y", i, y)
        self.poke_byte("_seg_dir", i, direction)
        self.poke_byte("_seg_head", i, head)
        self.poke_byte("_seg_on", i, on)
        self.poke_byte("_seg_dive", i, dive)

    def clear_segs(self):
        for i in range(16):
            self.poke_byte("_seg_on", i, 0)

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
    sim.run(4)                  # titulo leva ~2 s p/ desenhar
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


# ---------- cenario 1: titulo, M comeca, mover e atirar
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
check("tela de titulo desenhada (campo azul + cores)",
      sim.colors()[2] > 10000 and sim.colors()[0] > 500
      and sim.colors()[1] > 200 and sim.colors()[3] > 200,
      str(sim.colors()))
check("estado titulo", sim.var("_game_state") == 0)
save_images(sim, "/tmp/centipede-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: 3 vidas, fase 1, 12 segmentos",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_lives") == 3 and sim.var("_level") == 1
      and sim.var("_seg_count") == 12 and sim.var("_game_state") == 1
      and sim.var("_mushrooms_count") >= 30,
      "vidas=%d fase=%d seg=%d cogumelos=%d" % (
          sim.var("_lives"), sim.var("_level"), sim.var("_seg_count"),
          sim.var("_mushrooms_count")))
check("campo CG6 desenhado (4 cores)",
      all(c > 100 for c in sim.colors()), str(sim.colors()))
x0, y0 = sim.var("_player_x"), sim.var("_player_y")
sim.hold(0, 0x04, 0.5)                  # P direita
check("P move para a direita", sim.var("_player_x") >= x0 + 8,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))
x1 = sim.var("_player_x")
sim.hold(7, 0x02, 0.5)                  # O esquerda
check("O move para a esquerda", sim.var("_player_x") <= x1 - 8,
      "player_x %d -> %d" % (x1, sim.var("_player_x")))
sim.hold(1, 0x04, 0.4)                  # Q sobe (modo teclado)
check("Q sobe na area do jogador", sim.var("_player_y") <= y0 - 8,
      "player_y %d -> %d" % (y0, sim.var("_player_y")))
y1 = sim.var("_player_y")
sim.hold(1, 0x01, 0.4)                  # A desce
check("A desce na area do jogador", sim.var("_player_y") >= y1 + 8,
      "player_y %d -> %d" % (y1, sim.var("_player_y")))
shots0 = sim.var("_shots_fired")
sim.hold(5, 0x02, 0.4)                  # M atira
check("M atira", sim.var("_shots_fired") > shots0,
      "tiros=%d" % sim.var("_shots_fired"))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))

# ---------- cenario 2: cogumelo leva 4 tiros
sim2 = start_keyboard()
for cy in range(30):
    sim2.set_mush(16, cy, 0)
sim2.set_mush(16, 20, 4)
score0 = sim2.varu("_score")
min_hp = [4]

def hold_setup2(s):
    s.poke("_player_x", 62)
    s.poke("_player_y", 180)
    s.poke("_invuln", 999)
    s.clear_segs()
    s.set_seg(0, 0, 0, 1, 1)
    s.poke("_seg_count", 1)
    hp = s.mush(16, 20) & 7
    if hp:
        min_hp[0] = min(min_hp[0], hp)

sim2.hold(5, 0x02, 2.5, sample=hold_setup2)     # fogo continuo
check("cogumelo danifica a cada tiro (vida cai de 4)",
      min_hp[0] < 4, "menor vida vista=%d" % min_hp[0])
check("cogumelo some no 4o tiro e pontua",
      sim2.mush(16, 20) == 0 and sim2.varu("_score") > score0,
      "celula=%d pontos %d -> %d" % (sim2.mush(16, 20), score0,
                                     sim2.varu("_score")))

# ---------- cenario 3: tiro no corpo divide a centopeia
sim3 = start_keyboard()
for cy in range(30):
    sim3.set_mush(11, cy, 0)
score0 = sim3.varu("_score")

def hold_setup3(s):
    if s.var("_segs_killed") > 0:
        s.poke("_player_x", 0)      # refire nao acerta outro segmento
        return
    s.poke("_player_x", 42)
    s.poke("_player_y", 180)
    s.poke("_invuln", 999)
    s.clear_segs()
    s.set_seg(0, 10, 15, -1, 1)
    s.set_seg(1, 11, 15, -1, 0)
    s.set_seg(2, 12, 15, -1, 0)
    s.poke("_seg_count", 3)

sim3.hold(5, 0x02, 0.7, sample=hold_setup3)
sim3.run(0.2)
check("segmento do corpo atingido: +10 e vira cogumelo",
      sim3.var("_segs_killed") == 1
      and sim3.varu("_score") == score0 + 10
      and sim3.mush(11, 15) == 4,
      "mortos=%d pontos=%d cogumelo=%d" % (
          sim3.var("_segs_killed"), sim3.varu("_score"),
          sim3.mush(11, 15)))
check("centopeia dividida: segmento seguinte vira cabeca",
      sim3.var("_seg_count") == 2 and sim3.byte("_seg_on", 1) == 0
      and sim3.byte("_seg_head", 2) == 1,
      "seg=%d cabeca2=%d" % (sim3.var("_seg_count"),
                             sim3.byte("_seg_head", 2)))

# ---------- cenario 4: desce/inverte e mergulho no veneno
sim4 = start_keyboard()
sim4.clear_segs()
sim4.set_seg(0, 10, 10, 1, 1)
sim4.poke("_seg_count", 1)
sim4.poke("_invuln", 999)
sim4.set_mush(11, 10, 4)                # cogumelo comum a frente
for cx in range(5, 11):
    sim4.set_mush(cx, 11, 0)            # caminho livre na fileira 11
sim4.run(0.35)
check("bater em cogumelo desce uma fileira e inverte",
      sim4.sbyte("_seg_y", 0) == 11 and sim4.sbyte("_seg_dir", 0) == -1,
      "pos=(%d,%d) dir=%d" % (sim4.sbyte("_seg_x", 0),
                              sim4.sbyte("_seg_y", 0),
                              sim4.sbyte("_seg_dir", 0)))
ahead = sim4.sbyte("_seg_x", 0) - 1     # venenoso logo a frente
sim4.set_mush(ahead, 11, 4 | 0x10)
sim4.run(1.4)
check("cogumelo venenoso faz a centopeia mergulhar",
      sim4.sbyte("_seg_y", 0) >= 15,
      "pos=(%d,%d) mergulho=%d" % (sim4.sbyte("_seg_x", 0),
                                   sim4.sbyte("_seg_y", 0),
                                   sim4.byte("_seg_dive", 0)))

# ---------- cenario 5: escorpiao, pulga, aranha e restauracao
sim5 = start_keyboard()
sim5.poke("_invuln", 9999)
sim5.poke("_scorpion_timer", 1)
sim5.run(0.3)
check("escorpiao aparece", sim5.var("_scorpion_on") == 1)
for cx in range(32):
    sim5.set_mush(cx, 10, 4)
sim5.poke("_scorpion_x", 0)
sim5.poke("_scorpion_y", 12 + 10 * 6)
sim5.run(1.0)
check("escorpiao envenena cogumelos que atravessa",
      sim5.var("_poison_count") >= 1,
      "venenosos=%d" % sim5.var("_poison_count"))

for cy in range(24, 29):                # limpa area do jogador
    for cx in range(32):
        sim5.set_mush(cx, cy, 0)
sim5.poke("_flea_timer", 1)
sim5.run(0.3)
check("pulga aparece com poucos cogumelos na area",
      sim5.var("_flea_on") == 1)
for cy in range(6, 24):
    sim5.set_mush(10, cy, 0)
sim5.poke("_flea_x", 40)
sim5.poke("_flea_y", 12 + 5 * 6)
sim5.run(2.0)
left = sum(1 for cy in range(6, 24) if sim5.mush(10, cy) & 7)
check("pulga deixa cogumelos ao descer", left >= 1,
      "cogumelos deixados=%d" % left)

sim5.set_mush(5, 5, 2)                  # danificado
sim5.set_mush(6, 5, 4 | 0x10)           # envenenado
sim5.poke("_spider_timer", 1)
sim5.run(0.3)
check("aranha aparece", sim5.var("_spider_on") == 1)
sim5.poke("_invuln", 0)
lives0 = sim5.var("_lives")

def spider_on_player(s):
    s.poke("_spider_x", s.var("_player_x"))
    s.poke("_spider_y", s.var("_player_y"))

sim5.run(0.4, sample=spider_on_player)
sim5.run(2.0)                           # animacao da morte + renasce
check("aranha encostar perde vida e renasce",
      sim5.var("_lives") == lives0 - 1 and sim5.var("_game_state") == 1,
      "vidas %d -> %d" % (lives0, sim5.var("_lives")))
check("cogumelos restaurados entre vidas (dano e veneno)",
      sim5.mush(5, 5) == 4 and sim5.mush(6, 5) == 4
      and sim5.var("_last_restored") >= 2,
      "celulas=%d,%d restaurados=%d" % (
          sim5.mush(5, 5), sim5.mush(6, 5), sim5.var("_last_restored")))

# ---------- cenario 6: limpar a fase avanca
sim6 = start_keyboard()
sim6.clear_segs()
sim6.poke("_seg_count", 0)
sim6.run(0.6)
check("centopeia zerada avanca para a fase 2 com nova centopeia",
      sim6.var("_level") == 2 and sim6.var("_seg_count") >= 10,
      "fase=%d seg=%d" % (sim6.var("_level"), sim6.var("_seg_count")))

# ---------- cenario 7: fogo do joystick comeca
sim7 = Sim()
sim7.run(4)
sim7.press(1, 0x20)                     # fogo / tecla 9
sim7.run(0.5)
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var("_lives") == 3 and sim7.var("_game_state") == 1)
x0, y0 = sim7.var("_player_x"), sim7.var("_player_y")
sim7.hold(1, 0x10, 0.5)                 # joystick direita
check("joystick direita move", sim7.var("_player_x") >= x0 + 8,
      "player_x %d -> %d" % (x0, sim7.var("_player_x")))
sim7.hold(1, 0x04, 0.4)                 # joystick baixo (bit Q)
check("joystick baixo (bit Q) desce no modo joystick",
      sim7.var("_player_y") > y0,
      "player_y %d -> %d" % (y0, sim7.var("_player_y")))
y1 = sim7.var("_player_y")
sim7.hold(1, 0x02, 0.4)                 # joystick cima
check("joystick cima sobe", sim7.var("_player_y") < y1,
      "player_y %d -> %d" % (y1, sim7.var("_player_y")))
shots0 = sim7.var("_shots_fired")
sim7.hold(1, 0x20, 0.4)                 # fogo atira
check("fogo do joystick atira", sim7.var("_shots_fired") > shots0,
      "tiros=%d" % sim7.var("_shots_fired"))
check("nao travou (halted=False)", not sim7.m.halted)

# ---------- cenario 8: fim de jogo e volta ao titulo
sim8 = start_keyboard()
sim8.poke("_lives", 1)
sim8.poke("_invuln", 0)
sim8.poke("_spider_timer", 1)
sim8.run(0.3)
sim8.run(0.4, sample=spider_on_player)
sim8.run(2.2)
check("perder a ultima vida mostra fim de jogo",
      sim8.var("_lives") == 0 and sim8.var("_game_state") == 2,
      "vidas=%d estado=%d" % (sim8.var("_lives"),
                              sim8.var("_game_state")))
sim8.press(5, 0x02)
sim8.run(0.5)
check("fogo volta ao titulo", sim8.var("_game_state") == 0,
      "estado=%d" % sim8.var("_game_state"))

# ---------- previa de jogo: campo, centopeia e bichos em cena
simp = start_keyboard()
simp.run(1.2)
simp.poke("_spider_timer", 1)
simp.poke("_scorpion_timer", 1)
simp.poke("_flea_timer", 1)
for cy in range(24, 29):
    for cx in range(32):
        simp.set_mush(cx, cy, 0)
simp.run(0.3)
simp.poke("_invuln", 0)
simp.poke("_spider_x", 20)
simp.poke("_spider_y", 158)
simp.poke("_scorpion_x", 84)
simp.poke("_scorpion_y", 12 + 8 * 6)
simp.poke("_flea_x", 96)
simp.poke("_flea_y", 12 + 14 * 6)
simp.hold(5, 0x02, 0.12)
best = (0, None)
for _ in range(24):                     # melhor quadro da janela
    simp.run(0.02)
    nonblue = 128 * 192 - simp.colors()[2]
    if nonblue > best[0]:
        best = (nonblue, bytes(simp.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

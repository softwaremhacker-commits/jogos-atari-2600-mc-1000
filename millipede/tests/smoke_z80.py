#!/usr/bin/env python3
"""Smoke test do binario do MILLIPEDE num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m). O campo e
empacotado, 2 celulas por byte: 0 vazio, 1..4 cogumelo, 5 flor,
6 bomba de DDT.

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
  1. titulo -> M comeca (teclado): campo c/ flores/DDT, mover, atirar.
  2. cogumelo leva 4 tiros; flor e indestrutivel.
  3. tiro no corpo divide a milipede (vira cogumelo, nova cabeca).
  4. bater em cogumelo e em flor desce e inverte.
  5. abelha desce deixando cogumelos; libelula e mosquito voam;
     besouro faz flores nascerem; aranha mata e restaura cogumelos.
  6. DDT explode em area (cogumelos, flor, segmento) e pontua.
  7. milipede limpa abre o enxame; enxame vencido avanca a fase.
  8. fogo do joystick comeca (modo joystick): mover e atirar.
  9. perder a ultima vida mostra fim de jogo e volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "millipede"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/millipede-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_player_x", "_player_y", "_score", "_lives", "_level",
             "_seg_count", "_mushrooms_count", "_ddt_count",
             "_shots_fired", "_segs_killed", "_spider_on", "_beetle_on",
             "_game_state", "_spider_timer", "_beetle_timer",
             "_flyer_timer", "_spider_x", "_spider_y", "_beetle_x",
             "_beetle_y", "_flyer_type", "_flyer_x", "_flyer_y",
             "_swarm_on", "_swarm_left", "_explosion_on",
             "_ddt_exploded", "_invuln", "_mush",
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

    def var(self, name):            # int de 16 bits
        addr = symbols[name]
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def varu(self, name):
        addr = symbols[name]
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def poke(self, name, value):    # int de 16 bits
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

    def b(self, name):              # variavel de 8 bits
        return self.byte(name, 0)

    def setb(self, name, value):
        self.poke_byte(name, 0, value)

    def mush(self, cx, cy):         # celula empacotada (nibble)
        idx = cy * 32 + cx
        byte = self.byte("_mush", idx >> 1)
        return (byte >> 4) if (idx & 1) else (byte & 15)

    def set_mush(self, cx, cy, value):
        idx = cy * 32 + cx
        byte = self.byte("_mush", idx >> 1)
        if idx & 1:
            byte = (byte & 15) | (value << 4)
        else:
            byte = (byte & 0xF0) | value
        self.poke_byte("_mush", idx >> 1, byte)

    def count_cells(self, value):
        return sum(1 for cy in range(30) for cx in range(32)
                   if self.mush(cx, cy) == value)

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

    def flyers(self):
        return [(self.byte("_flyer_type", i), self.byte("_flyer_x", i),
                 self.byte("_flyer_y", i)) for i in range(6)]

    def clear_flyers(self):
        for i in range(6):
            self.poke_byte("_flyer_type", i, 0)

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
check("estado titulo", sim.b("_game_state") == 0)
save_images(sim, "/tmp/millipede-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(1.5)
check("M comeca no modo teclado: 3 vidas, fase 1, 12 segmentos",
      sim.var("_control_joystick_mode") == 0
      and sim.b("_lives") == 3 and sim.b("_level") == 1
      and sim.b("_seg_count") == 12 and sim.b("_game_state") == 1
      and sim.b("_mushrooms_count") >= 30,
      "vidas=%d fase=%d seg=%d cogumelos=%d" % (
          sim.b("_lives"), sim.b("_level"), sim.b("_seg_count"),
          sim.b("_mushrooms_count")))
check("campo com flores e 3 bombas de DDT",
      sim.count_cells(5) >= 3 and sim.count_cells(6) == 3
      and sim.b("_ddt_count") == 3,
      "flores=%d ddt=%d" % (sim.count_cells(5), sim.count_cells(6)))
check("campo CG6 desenhado (4 cores)",
      all(c > 100 for c in sim.colors()), str(sim.colors()))
x0, y0 = sim.b("_player_x"), sim.b("_player_y")
sim.hold(0, 0x04, 0.5)                  # P direita
check("P move para a direita", sim.b("_player_x") >= x0 + 8,
      "player_x %d -> %d" % (x0, sim.b("_player_x")))
x1 = sim.b("_player_x")
sim.hold(7, 0x02, 0.5)                  # O esquerda
check("O move para a esquerda", sim.b("_player_x") <= x1 - 8,
      "player_x %d -> %d" % (x1, sim.b("_player_x")))
sim.hold(1, 0x04, 0.4)                  # Q sobe (modo teclado)
check("Q sobe na area do jogador", sim.b("_player_y") <= y0 - 8,
      "player_y %d -> %d" % (y0, sim.b("_player_y")))
y1 = sim.b("_player_y")
sim.hold(1, 0x01, 0.4)                  # A desce
check("A desce na area do jogador", sim.b("_player_y") >= y1 + 8,
      "player_y %d -> %d" % (y1, sim.b("_player_y")))
shots0 = sim.b("_shots_fired")
sim.hold(5, 0x02, 0.4)                  # M atira
check("M atira", sim.b("_shots_fired") > shots0,
      "tiros=%d" % sim.b("_shots_fired"))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))

# ---------- cenario 2: cogumelo 4 tiros; flor indestrutivel
sim2 = start_keyboard()
for cy in range(30):
    sim2.set_mush(16, cy, 0)
sim2.set_mush(16, 20, 4)
score0 = sim2.varu("_score")
min_hp = [4]


def hold_setup2(s):
    s.setb("_player_x", 62)
    s.setb("_player_y", 180)
    s.setb("_invuln", 200)
    s.clear_segs()
    s.set_seg(0, 0, 0, 1, 1)
    s.setb("_seg_count", 1)
    hp = s.mush(16, 20)
    if hp:
        min_hp[0] = min(min_hp[0], hp)


sim2.hold(5, 0x02, 2.5, sample=hold_setup2)     # fogo continuo
check("cogumelo danifica a cada tiro (vida cai de 4)",
      min_hp[0] < 4, "menor vida vista=%d" % min_hp[0])
check("cogumelo some no 4o tiro e pontua",
      sim2.mush(16, 20) == 0 and sim2.varu("_score") > score0,
      "celula=%d pontos %d -> %d" % (sim2.mush(16, 20), score0,
                                     sim2.varu("_score")))
sim2.set_mush(16, 20, 5)                # flor no mesmo lugar
score1 = sim2.varu("_score")
sim2.hold(5, 0x02, 1.5, sample=hold_setup2)
check("flor e indestrutivel (tiros nao a removem nem pontuam)",
      sim2.mush(16, 20) == 5 and sim2.varu("_score") == score1,
      "celula=%d pontos=%d" % (sim2.mush(16, 20), sim2.varu("_score")))

# ---------- cenario 3: tiro no corpo divide a milipede
sim3 = start_keyboard()
for cy in range(30):
    sim3.set_mush(11, cy, 0)
score0 = sim3.varu("_score")


def hold_setup3(s):
    if s.b("_segs_killed") > 0:
        s.setb("_player_x", 0)      # refire nao acerta outro segmento
        return
    s.setb("_player_x", 42)
    s.setb("_player_y", 180)
    s.setb("_invuln", 200)
    s.clear_segs()
    s.set_seg(0, 10, 15, -1, 1)
    s.set_seg(1, 11, 15, -1, 0)
    s.set_seg(2, 12, 15, -1, 0)
    s.setb("_seg_count", 3)


sim3.hold(5, 0x02, 0.7, sample=hold_setup3)
sim3.run(0.2)
check("segmento do corpo atingido: +10 e vira cogumelo",
      sim3.b("_segs_killed") == 1
      and sim3.varu("_score") == score0 + 10
      and sim3.mush(11, 15) == 4,
      "mortos=%d pontos=%d cogumelo=%d" % (
          sim3.b("_segs_killed"), sim3.varu("_score"),
          sim3.mush(11, 15)))
check("milipede dividida: segmento seguinte vira cabeca",
      sim3.b("_seg_count") == 2 and sim3.byte("_seg_on", 1) == 0
      and sim3.byte("_seg_head", 2) == 1,
      "seg=%d cabeca2=%d" % (sim3.b("_seg_count"),
                             sim3.byte("_seg_head", 2)))

# ---------- cenario 4: bater em cogumelo e em flor desce/inverte
sim4 = start_keyboard()
sim4.clear_segs()
sim4.set_seg(0, 10, 10, 1, 1)
sim4.setb("_seg_count", 1)
sim4.setb("_invuln", 200)
sim4.set_mush(11, 10, 4)                # cogumelo comum a frente
for cx in range(5, 11):
    sim4.set_mush(cx, 11, 0)            # caminho livre na fileira 11
sim4.run(0.35)
check("bater em cogumelo desce uma fileira e inverte",
      sim4.sbyte("_seg_y", 0) == 11 and sim4.sbyte("_seg_dir", 0) == -1,
      "pos=(%d,%d) dir=%d" % (sim4.sbyte("_seg_x", 0),
                              sim4.sbyte("_seg_y", 0),
                              sim4.sbyte("_seg_dir", 0)))
ahead = sim4.sbyte("_seg_x", 0) - 1     # flor logo a frente
sim4.set_mush(ahead, 11, 5)
for cx in range(0, 16):
    if cx != ahead:
        sim4.set_mush(cx, 12, 0)
sim4.run(0.35)
check("bater em flor tambem desce e inverte",
      sim4.sbyte("_seg_y", 0) == 12 and sim4.sbyte("_seg_dir", 0) == 1,
      "pos=(%d,%d) dir=%d" % (sim4.sbyte("_seg_x", 0),
                              sim4.sbyte("_seg_y", 0),
                              sim4.sbyte("_seg_dir", 0)))

# ---------- cenario 5: abelha, libelula, mosquito, besouro, aranha
sim5 = start_keyboard()
sim5.setb("_invuln", 200)
sim5.poke("_flyer_timer", 1)
sim5.run(0.3)
bees = [f for f in sim5.flyers() if f[0] == 1]
check("abelha aparece", len(bees) >= 1, str(sim5.flyers()))
for cy in range(4, 24):                 # limpa a regiao da descida
    for cx in range(7, 14):
        sim5.set_mush(cx, cy, 0)
sim5.clear_flyers()
sim5.poke_byte("_flyer_type", 0, 1)     # abelha em (40, 36)
sim5.poke_byte("_flyer_x", 0, 40)
sim5.poke_byte("_flyer_y", 0, 36)
sim5.run(1.6)
left = sum(1 for cy in range(4, 24) for cx in range(7, 14)
           if 1 <= sim5.mush(cx, cy) <= 4)
check("abelha desce deixando cogumelos", left >= 1,
      "cogumelos deixados=%d" % left)

sim5.clear_flyers()
sim5.poke_byte("_flyer_type", 0, 2)     # libelula
sim5.poke_byte("_flyer_x", 0, 10)
sim5.poke_byte("_flyer_y", 0, 30)
sim5.poke_byte("_flyer_type", 1, 3)     # mosquito
sim5.poke_byte("_flyer_x", 1, 100)
sim5.poke_byte("_flyer_y", 1, 30)
# velocidades internas nao sao expostas: os slots reusam as do spawn
# anterior; confere que ambos se movem em voo
pos0 = sim5.flyers()
sim5.run(0.8)
pos1 = sim5.flyers()
check("libelula e mosquito voam (mudam de posicao)",
      pos1[0][0] == 2 and pos1[1][0] == 3
      and (pos1[0][1:] != pos0[0][1:] or pos1[1][1:] != pos0[1][1:]),
      "%s -> %s" % (pos0[:2], pos1[:2]))

sim5.poke("_beetle_timer", 1)
sim5.run(0.3)
check("besouro aparece", sim5.b("_beetle_on") == 1)
for cx in range(32):
    sim5.set_mush(cx, 10, 4)
flowers0 = sim5.count_cells(5)
sim5.poke_byte("_beetle_x", 0, 118 if sim5.sbyte("_beetle_x") > 60 else 0)
sim5.setb("_beetle_y", 12 + 10 * 6)
sim5.run(1.2)
row_flowers = sum(1 for cx in range(32) if sim5.mush(cx, 10) == 5)
check("besouro faz flores nascerem na fileira que atravessa",
      row_flowers >= 3 and sim5.count_cells(5) > flowers0,
      "flores na fileira=%d" % row_flowers)

sim5.set_mush(5, 5, 2)                  # cogumelo danificado
sim5.poke("_spider_timer", 1)
sim5.run(0.3)
check("aranha aparece", sim5.b("_spider_on") == 1)
sim5.setb("_invuln", 0)
lives0 = sim5.b("_lives")


def spider_on_player(s):
    s.setb("_spider_x", s.b("_player_x"))
    s.setb("_spider_y", s.b("_player_y"))


sim5.run(0.4, sample=spider_on_player)
sim5.run(2.0)                           # animacao da morte + renasce
check("aranha encostar perde vida e renasce",
      sim5.b("_lives") == lives0 - 1 and sim5.b("_game_state") == 1,
      "vidas %d -> %d" % (lives0, sim5.b("_lives")))
check("cogumelo danificado restaurado entre vidas",
      sim5.mush(5, 5) == 4, "celula=%d" % sim5.mush(5, 5))

# ---------- cenario 6: DDT explode em area
sim6 = start_keyboard()
for cy in range(30):
    for cx in range(13, 20):
        sim6.set_mush(cx, cy, 0)
sim6.set_mush(16, 15, 6)                # bomba de DDT
sim6.set_mush(15, 15, 4)                # cogumelo na area
sim6.set_mush(16, 13, 5)                # flor na area (raio 2)
sim6.set_mush(16, 10, 4)                # cogumelo fora da area
score0 = sim6.varu("_score")


def hold_setup6(s):
    s.setb("_player_x", 62)
    s.setb("_player_y", 180)
    s.setb("_invuln", 200)
    if s.b("_ddt_exploded") == 0:
        s.clear_segs()
        s.set_seg(0, 17, 15, 1, 1)      # segmento na area
        s.set_seg(1, 0, 0, 1, 1)
        s.setb("_seg_count", 2)
    else:
        s.setb("_player_x", 0)


sim6.hold(5, 0x02, 0.8, sample=hold_setup6)
sim6.run(0.2)
check("DDT atingida explode e pontua 800+",
      sim6.b("_ddt_exploded") >= 1
      and sim6.varu("_score") >= score0 + 800,
      "explosoes=%d pontos %d -> %d" % (
          sim6.b("_ddt_exploded"), score0, sim6.varu("_score")))
check("explosao limpa cogumelo e flor da area, poupa o de fora",
      sim6.mush(16, 15) == 0 and sim6.mush(15, 15) == 0
      and sim6.mush(16, 13) == 0 and sim6.mush(16, 10) == 4,
      "celulas=%d,%d,%d,%d" % (sim6.mush(16, 15), sim6.mush(15, 15),
                               sim6.mush(16, 13), sim6.mush(16, 10)))
check("explosao mata o segmento da area",
      sim6.byte("_seg_on", 0) == 0 and sim6.b("_seg_count") == 1,
      "seg=%d" % sim6.b("_seg_count"))

# ---------- cenario 7: enxame entre fases
sim7 = start_keyboard()
sim7.setb("_invuln", 200)
sim7.clear_segs()
sim7.setb("_seg_count", 0)
sim7.run(0.6)
check("milipede limpa abre o enxame",
      sim7.b("_swarm_on") == 1 and sim7.b("_swarm_left") > 0
      and sim7.b("_level") == 1,
      "enxame=%d restantes=%d fase=%d" % (
          sim7.b("_swarm_on"), sim7.b("_swarm_left"), sim7.b("_level")))
sim7.run(1.5)
check("enxame solta insetos em voo",
      any(f[0] for f in sim7.flyers()) or sim7.b("_swarm_left") < 8,
      "insetos=%s restantes=%d" % (sim7.flyers(), sim7.b("_swarm_left")))
sim7.setb("_swarm_left", 0)
sim7.clear_flyers()
sim7.run(2.0)
check("enxame vencido avanca para a fase 2 com nova milipede",
      sim7.b("_level") == 2 and sim7.b("_swarm_on") == 0
      and sim7.b("_seg_count") >= 10,
      "fase=%d seg=%d" % (sim7.b("_level"), sim7.b("_seg_count")))

# ---------- cenario 8: fogo do joystick comeca
sim8 = Sim()
sim8.run(4)
sim8.press(1, 0x20)                     # fogo / tecla 9
sim8.run(0.5)
check("fogo comeca no modo joystick",
      sim8.var("_control_joystick_mode") == 1
      and sim8.b("_lives") == 3 and sim8.b("_game_state") == 1)
x0, y0 = sim8.b("_player_x"), sim8.b("_player_y")
sim8.hold(1, 0x10, 0.5)                 # joystick direita
check("joystick direita move", sim8.b("_player_x") >= x0 + 8,
      "player_x %d -> %d" % (x0, sim8.b("_player_x")))
sim8.hold(1, 0x04, 0.4)                 # joystick baixo (bit Q)
check("joystick baixo (bit Q) desce no modo joystick",
      sim8.b("_player_y") > y0,
      "player_y %d -> %d" % (y0, sim8.b("_player_y")))
y1 = sim8.b("_player_y")
sim8.hold(1, 0x02, 0.4)                 # joystick cima
check("joystick cima sobe", sim8.b("_player_y") < y1,
      "player_y %d -> %d" % (y1, sim8.b("_player_y")))
shots0 = sim8.b("_shots_fired")
sim8.hold(1, 0x20, 0.4)                 # fogo atira
check("fogo do joystick atira", sim8.b("_shots_fired") > shots0,
      "tiros=%d" % sim8.b("_shots_fired"))
check("nao travou (halted=False)", not sim8.m.halted)

# ---------- cenario 9: fim de jogo e volta ao titulo
sim9 = start_keyboard()
sim9.setb("_lives", 1)
sim9.setb("_invuln", 0)
sim9.poke("_spider_timer", 1)
sim9.run(0.3)
sim9.run(0.4, sample=spider_on_player)
sim9.run(2.2)
check("perder a ultima vida mostra fim de jogo",
      sim9.b("_lives") == 0 and sim9.b("_game_state") == 2,
      "vidas=%d estado=%d" % (sim9.b("_lives"), sim9.b("_game_state")))
sim9.press(5, 0x02)
sim9.run(0.5)
check("fogo volta ao titulo", sim9.b("_game_state") == 0,
      "estado=%d" % sim9.b("_game_state"))

# ---------- previa de jogo: campo, milipede e insetos em cena
simp = start_keyboard()
simp.run(1.2)
simp.poke("_spider_timer", 1)
simp.poke("_beetle_timer", 1)
simp.poke("_flyer_timer", 1)
simp.run(0.3)
simp.setb("_invuln", 0)
simp.setb("_spider_x", 20)
simp.setb("_spider_y", 158)
simp.poke_byte("_beetle_x", 0, 84)
simp.setb("_beetle_y", 12 + 8 * 6)
simp.clear_flyers()
for i, (t, x, y) in enumerate([(1, 96, 12 + 14 * 6), (2, 24, 12 + 5 * 6),
                               (3, 104, 12 + 18 * 6)]):
    simp.poke_byte("_flyer_type", i, t)
    simp.poke_byte("_flyer_x", i, x)
    simp.poke_byte("_flyer_y", i, y)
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

#!/usr/bin/env python3
"""Smoke test do binario do RAIDERS OF THE LOST ARK num emulador
Z80 generico.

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
  Y4 (0xEF): espaco=08   Y2 (0xFB): B=01 (troca item)

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): entrada, mover nos 4 sentidos,
     saida norte p/ o mercado (previa de jogo), pegar o chicote,
     trocar item com B, chicotear ladrao, subornar com moedas,
     ampulheta adianta o relogio ate as 9, medalhao na mesa do
     mapa dispara o feixe, pa cava a entrada, pegar a arca e
     fugir ate a entrada: vitoria, nivel sobe, volta ao titulo.
  2. fogo do joystick comeca (modo joystick): mover nos 4
     sentidos, fogo+para-cima troca o item, fogo sozinho usa.
  3. perigos: cobra morde, ladrao rouba moeda, tse-tse da sono;
     tempo esgotado encerra a partida e fogo volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "raiders"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/raiders-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_room", "_score", "_energy",
             "_time_left", "_hour", "_hour_offset", "_sel", "_inv",
             "_has_ark", "_dig_revealed", "_dug", "_win_flag",
             "_game_over_flag", "_level", "_pickups", "_bribes",
             "_stuns", "_steals", "_bites", "_sleeps", "_beams",
             "_digs", "_cycles", "_uses", "_invuln_timer",
             "_sleep_timer", "_enemies", "_elapsed",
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

    def press(self, line, mask, sec=0.5):
        # pressao longa: o redesenho do HUD pode demorar entre
        # duas leituras da matriz; borda curta se perderia
        self.pressed[line] = mask
        self.run(sec)
        self.pressed[line] = 0
        self.run(0.9)

    def hold(self, line, mask, sec, sample=None):
        self.pressed[line] = mask
        self.run(sec, sample=sample)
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

    def read_at(self, addr):
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def inv(self, item):
        return self.read_at(symbols["_inv"] + item * 2)

    def poke_inv(self, item, qty):
        self.poke_at(symbols["_inv"] + item * 2, qty)

    def enemy(self, i):
        # struct enemy: room,x,y,type,stun,gone,acc,dir (ints)
        base = symbols["_enemies"] + i * 16
        return [self.read_at(base + k * 2) for k in range(8)]

    def poke_enemy(self, i, room, x, y, stun=0, gone=0):
        base = symbols["_enemies"] + i * 16
        for k, v in enumerate((room, x, y)):
            self.poke_at(base + k * 2, v)
        self.poke_at(base + 8, stun)
        self.poke_at(base + 10, gone)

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
    sim.run(4)                          # desenho do titulo e lento
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


# ---------- cenario 1: a expedicao completa no teclado
sim = Sim()
sim.run(4)
check("video CG6 (porta 0x80=0x98)", sim.video_mode == 0x98,
      hex(sim.video_mode or 0))
check("reg7 configurado no titulo (IOA saida, IOB entrada)",
      (sim.ay_regs[7] & 0xC0) == 0x40, hex(sim.ay_regs[7]))
check("sem violacao de direcao do AY", sim.direction_violations == 0,
      str(sim.direction_violations))
check("linhas varridas Y0/Y1/Y2/Y4/Y5/Y7",
      {0xFE, 0xFD, 0xFB, 0xEF, 0xDF, 0x7F} <= sim.latches_seen,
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
check("titulo desenhado (ceu azul, areia amarela, templo vermelho)",
      sim.colors()[2] > 9000 and sim.colors()[1] > 7000
      and sim.colors()[3] > 1500 and sim.colors()[0] > 200,
      str(sim.colors()))
check("arqueologo desenhado no titulo (camisa verde na areia)",
      sim.pixel(36, 138) == 0 and sim.pixel(63, 120) == 1,
      "camisa=%d arca=%d" % (sim.pixel(36, 138), sim.pixel(63, 120)))
save_images(sim, "/tmp/raiders-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: entrada, energia 100, hora 7",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_room") == 0 and sim.var("_energy") == 100
      and sim.var("_hour") == 7 and sim.var("_sel") == -1
      and sim.var("_time_left") > 3400 and sim.var("_score") == 0,
      "sala=%d energia=%d hora=%d tempo=%d" % (sim.var("_room"),
      sim.var("_energy"), sim.var("_hour"), sim.var("_time_left")))
x0 = sim.var("_hero_x")
sim.hold(0, 0x04, 0.6)                  # P direita
check("P move para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
x0 = sim.var("_hero_x")
sim.hold(7, 0x02, 0.6)                  # O esquerda
check("O move para a esquerda", sim.var("_hero_x") <= x0 - 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
y0 = sim.var("_hero_y")
sim.hold(1, 0x04, 0.6)                  # Q sobe (modo teclado)
check("Q sobe no modo teclado", sim.var("_hero_y") <= y0 - 8,
      "hero_y %d -> %d" % (y0, sim.var("_hero_y")))
y0 = sim.var("_hero_y")
sim.hold(1, 0x01, 0.6)                  # A desce
check("A desce", sim.var("_hero_y") >= y0 + 8,
      "hero_y %d -> %d" % (y0, sim.var("_hero_y")))

# saida norte da entrada leva ao mercado; previa da partida la
sim.poke("_hero_x", 60)
sim.poke("_hero_y", 36)
sim.hold(1, 0x04, 1.0)                  # Q pela saida norte
check("saida norte: entrada -> mercado",
      sim.var("_room") == 1, "sala=%d" % sim.var("_room"))
sim.run(1.5)                            # redesenho da sala termina
sim.poke("_hero_x", 60)
sim.poke("_hero_y", 104)
sim.poke_enemy(0, 1, 100, 96)           # ladrao do mercado
sim.poke_enemy(1, 1, 18, 52)            # tse-tse do mercado
sim.poke("_invuln_timer", 1)            # sem piscar na previa
sim.run(1.5)                            # HUD termina de redesenhar
check("mercado desenhado (areia amarela, paredes azuis)",
      sim.colors()[1] > 8000 and sim.colors()[2] > 1500,
      str(sim.colors()))
check("arqueologo desenhado na partida (camisa verde)",
      sim.pixel(sim.var("_hero_x") + 2, sim.var("_hero_y") + 6) == 0,
      "hero=%d,%d" % (sim.var("_hero_x"), sim.var("_hero_y")))
save_images(sim, PPM)
print("preview.png atualizado")

# pegar o chicote na entrada e trocar de item com B
sim.poke("_room", 0)
sim.poke("_hero_x", 59)
sim.poke("_hero_y", 116)
sim.run(0.5)
check("pegou o chicote (inventario, selecionado, pontos)",
      sim.inv(0) == 1 and sim.var("_sel") == 0
      and sim.var("_pickups") >= 1 and sim.var("_score") >= 30,
      "chicote=%d sel=%d pontos=%d" % (sim.inv(0), sim.var("_sel"),
      sim.var("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.var("_score") // 10),
      "MC_SCOREA=%d pontos=%d" % (sim.m.memory[0x0123],
      sim.var("_score")))
sim.poke_inv(4, 2)                      # moedas
sim.press(2, 0x01)                      # B troca item
check("B troca o item selecionado (chicote -> moedas)",
      sim.var("_sel") == 4 and sim.var("_cycles") >= 1,
      "sel=%d trocas=%d" % (sim.var("_sel"), sim.var("_cycles")))
sim.press(2, 0x01)
check("B de novo volta ao chicote", sim.var("_sel") == 0,
      "sel=%d" % sim.var("_sel"))

# chicote atordoa o ladrao; moedas subornam
sim.poke("_invuln_timer", 200)
sim.poke_enemy(0, 0, sim.var("_hero_x") + 16, sim.var("_hero_y"))
sim.press(5, 0x02)                      # M usa o chicote
check("chicote atordoa o ladrao perto",
      sim.var("_stuns") >= 1 and sim.enemy(0)[4] > 0,
      "atordoamentos=%d stun=%d" % (sim.var("_stuns"),
      sim.enemy(0)[4]))
sim.press(2, 0x01)                      # B -> moedas
sim.poke_enemy(0, 0, sim.var("_hero_x") + 14, sim.var("_hero_y"))
coins0 = sim.inv(4)
sim.press(5, 0x02)                      # M suborna
check("moedas subornam o ladrao (some, gasta 1 moeda)",
      sim.var("_bribes") == 1 and sim.enemy(0)[5] == 1
      and sim.inv(4) == coins0 - 1,
      "subornos=%d moedas %d->%d" % (sim.var("_bribes"), coins0,
      sim.inv(4)))

# ampulheta adianta o relogio de 7 para as 9 (hora do feixe);
# zera a base do relogio p/ o teste nao depender do tempo gasto
sim.poke("_elapsed", 10)
sim.poke("_hour_offset", 0)
sim.run(0.5)
sim.poke_inv(3, 1)
sim.poke("_sel", 3)
sim.press(5, 0x02)                      # M vira a ampulheta
check("ampulheta adianta 1 hora", sim.var("_hour") == 8
      and sim.var("_hour_offset") == 1,
      "hora=%d" % sim.var("_hour"))
sim.run(3.5)                            # espera a ampulheta virar
sim.press(5, 0x02)
check("ampulheta de novo: relogio nas 9", sim.var("_hour") == 9,
      "hora=%d" % sim.var("_hour"))

# medalhao na mesa do mapa as 9: o feixe marca onde cavar
sim.poke_inv(2, 1)
sim.poke("_sel", 2)
sim.poke("_room", 3)
sim.poke("_hero_x", 60)
sim.poke("_hero_y", 58)
sim.poke("_invuln_timer", 200)
sim.press(5, 0x02)                      # M usa o medalhao
check("medalhao as 9 na mesa: feixe revela o ponto de escavacao",
      sim.var("_dig_revealed") == 1 and sim.var("_beams") == 1
      and sim.colors()[3] > 300,
      "feixes=%d vermelho=%d" % (sim.var("_beams"),
      sim.colors()[3]))

# pa no ponto marcado abre a entrada da sala da arca
sim.run(5.0)                            # redesenho da sala do feixe
sim.poke_inv(1, 1)
sim.poke("_sel", 1)
sim.poke("_room", 5)
sim.poke("_hero_x", 56)
sim.poke("_hero_y", 66)
sim.poke("_invuln_timer", 200)
sim.press(5, 0x02, sec=1.0)             # M cava
sim.run(2.0)                            # redesenho com a entrada aberta
check("pa no ponto do feixe abre a entrada (dug)",
      sim.var("_dug") == 1 and sim.var("_digs") == 1,
      "escavacoes=%d sala=%d hero=%d,%d sel=%d pa=%d revelado=%d usos=%d"
      % (sim.var("_digs"), sim.var("_room"), sim.var("_hero_x"),
         sim.var("_hero_y"), sim.var("_sel"), sim.inv(1),
         sim.var("_dig_revealed"), sim.var("_uses")))

# pegar a arca e fugir: sala da arca -> escavacao -> templo ->
# entrada, pelas saidas de verdade
sim.poke("_room", 4)
sim.poke("_hero_x", 56)
sim.poke("_hero_y", 44)
sim.poke("_invuln_timer", 400)
sim.run(0.5)
check("pegou a arca no pedestal", sim.var("_has_ark") == 1,
      "pontos=%d" % sim.var("_score"))
sim.poke("_hero_x", 60)
sim.poke("_hero_y", 178)
sim.poke("_invuln_timer", 400)
sim.hold(1, 0x01, 1.2)                  # A pela saida sul
check("fuga com a arca: sala da arca -> escavacao",
      sim.var("_room") == 5, "sala=%d" % sim.var("_room"))
sim.poke("_hero_x", 12)
sim.poke("_hero_y", 104)
sim.poke("_invuln_timer", 400)
sim.hold(7, 0x02, 1.5)                  # O pela saida oeste
check("fuga com a arca: escavacao -> templo",
      sim.var("_room") == 2, "sala=%d" % sim.var("_room"))
sim.poke("_hero_x", 12)
sim.poke("_hero_y", 104)
sim.poke("_invuln_timer", 400)
score0 = sim.var("_score")
sim.hold(7, 0x02, 1.5)                  # O ate a entrada: vitoria
check("arca na entrada vence, com bonus de tempo e energia",
      sim.var("_room") == 0 and sim.var("_win_flag") == 1
      and sim.var("_score") > score0,
      "pontos %d -> %d" % (score0, sim.var("_score")))
sim.run(1.0)
check("tela de vitoria desenhada (caixa verde/azul)",
      sim.pixel(14, 56) == 0 and sim.pixel(64, 60) == 2,
      str(sim.colors()))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
sim.press(5, 0x02)                      # M volta ao titulo
sim.run(4)
check("fogo volta ao titulo e o nivel sobe",
      sim.var("_level") == 2 and sim.colors()[2] > 9000,
      "nivel=%d" % sim.var("_level"))

# ---------- cenario 2: fogo do joystick comeca (modo joystick)
sim2 = Sim()
sim2.run(4)
sim2.press(1, 0x20)                     # fogo / tecla 9
sim2.run(0.5)
check("fogo comeca no modo joystick",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_room") == 0 and sim2.var("_energy") == 100)
x0 = sim2.var("_hero_x")
sim2.hold(1, 0x10, 0.6)                 # joystick direita
check("joystick direita move", sim2.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim2.var("_hero_x")))
x0 = sim2.var("_hero_x")
sim2.hold(1, 0x08, 0.6)                 # joystick esquerda
check("joystick esquerda move", sim2.var("_hero_x") <= x0 - 8,
      "hero_x %d -> %d" % (x0, sim2.var("_hero_x")))
y0 = sim2.var("_hero_y")
sim2.hold(1, 0x02, 0.6)                 # joystick cima
check("joystick cima move", sim2.var("_hero_y") <= y0 - 8,
      "hero_y %d -> %d" % (y0, sim2.var("_hero_y")))
y0 = sim2.var("_hero_y")
sim2.hold(1, 0x04, 0.6)                 # joystick baixo (Q eletrico)
check("joystick baixo move no modo joystick",
      sim2.var("_hero_y") >= y0 + 8,
      "hero_y %d -> %d" % (y0, sim2.var("_hero_y")))
sim2.poke_inv(0, 1)
sim2.poke_inv(4, 2)
sim2.poke("_sel", 0)
uses0 = sim2.var("_uses")
sim2.press(1, 0x20 | 0x02)              # fogo+para-cima troca item
check("fogo+para-cima troca o item sem usar",
      sim2.var("_sel") == 4 and sim2.var("_uses") == uses0,
      "sel=%d usos=%d" % (sim2.var("_sel"), sim2.var("_uses")))
sim2.press(1, 0x20)                     # fogo sozinho usa
check("fogo sozinho usa o item selecionado",
      sim2.var("_uses") == uses0 + 1,
      "usos=%d" % sim2.var("_uses"))
check("nao travou no joystick (halted=False)", not sim2.m.halted)

# ---------- cenario 3: perigos e fim pelo tempo
sim3 = start_keyboard()
sim3.poke("_invuln_timer", 0)
sim3.poke("_sleep_timer", 0)
energy0 = sim3.var("_energy")
sim3.poke_enemy(3, 0, sim3.var("_hero_x") + 4, sim3.var("_hero_y"))
sim3.run(0.5)                           # cobra do templo, trazida
check("cobra morde e tira energia",
      sim3.var("_bites") >= 1 and sim3.var("_energy") < energy0,
      "mordidas=%d energia %d->%d" % (sim3.var("_bites"), energy0,
      sim3.var("_energy")))
sim3.poke_enemy(3, 2, 28, 80)           # cobra de volta ao templo
sim3.poke_inv(4, 2)
sim3.poke("_sel", 4)
sim3.poke("_invuln_timer", 0)
sim3.poke("_sleep_timer", 0)
sim3.poke_enemy(0, 0, sim3.var("_hero_x") + 4, sim3.var("_hero_y"))
sim3.run(0.5)
check("ladrao rouba 1 moeda no contato",
      sim3.var("_steals") >= 1 and sim3.inv(4) == 1,
      "roubos=%d moedas=%d" % (sim3.var("_steals"), sim3.inv(4)))
sim3.poke_enemy(0, 1, 92, 96)           # ladrao de volta ao mercado
sim3.poke("_invuln_timer", 0)
sim3.poke("_sleep_timer", 0)
sim3.poke_enemy(1, 0, sim3.var("_hero_x") + 4, sim3.var("_hero_y"))
sim3.run(0.5)                           # mosca tse-tse do mercado
check("tse-tse pica e da sono",
      sim3.var("_sleeps") >= 1 and sim3.var("_sleep_timer") > 0,
      "sonos=%d timer=%d" % (sim3.var("_sleeps"),
      sim3.var("_sleep_timer")))
sim3.poke("_sleep_timer", 0)
sim3.poke("_elapsed", 3595)             # relogio da expedicao no fim
sim3.run(1.0)
check("tempo esgotado encerra a partida",
      sim3.var("_game_over_flag") == 1 and sim3.var("_time_left") == 0,
      "tempo=%d" % sim3.var("_time_left"))
sim3.run(1.0)
check("tela de fim de jogo desenhada (caixa verde/azul)",
      sim3.pixel(14, 56) == 0 and sim3.pixel(64, 60) == 2,
      str(sim3.colors()))
sim3.press(5, 0x02)                     # M volta ao titulo
sim3.run(4)
check("fogo volta ao titulo apos o fim, nivel reinicia",
      sim3.var("_level") == 1 and sim3.colors()[2] > 9000,
      "nivel=%d" % sim3.var("_level"))
check("nao travou (halted=False)", not sim3.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

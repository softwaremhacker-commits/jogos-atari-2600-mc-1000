#!/usr/bin/env python3
"""Smoke test do binario do E.T. num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis sao lidas da memoria
pelos enderecos do .map do build (-m).

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF: se o jogo nao reescrever o reg7 a cada
varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): P/O/Q/A movem nos 4 sentidos,
     sai da casa para o leste (clareira LIGAR) e volta.
  2. poco justo: plantado na floresta sobre a boca, cai, pega a
     peca no fundo, segura o fogo levitando, sai ao lado da boca
     e NAO cai de volta parado nem andando para cima.
  3. farejo: fogo na floresta aponta o poco com peca da tela.
  4. agente plantado rouba a peca (volta para um poco).
  5. cientista plantado leva ao laboratorio; sai pela porta sul.
  6. menino devolve energia e aceita o doce.
  7. montado: fogo na clareira LIGAR telefona, nave pousa,
     feixe no POUSO vence e o nivel sobe.
  8. energia zerada encerra a partida.
  9. fogo do joystick comeca (modo joystick): 4 direcoes.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "et"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/et-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_scr", "_in_pit", "_pit_id",
             "_energy", "_pieces", "_assembled", "_called",
             "_ship_timer", "_ship_here", "_candy", "_score",
             "_win_flag", "_game_over", "_level", "_steals",
             "_captures", "_helps", "_calls", "_falls",
             "_piece_state", "_piece_pit", "_fbi_scr", "_fbi_x",
             "_fbi_y", "_sci_scr", "_sci_x", "_sci_y", "_ell_x",
             "_ell_y", "_hint_pit", "_hint_timer",
             "_control_joystick_mode", "_ticks", "_invuln_timer",
             "_grace_timer"):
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
        self.pressed[line] = mask
        self.run(sec)
        self.pressed[line] = 0
        self.run(0.4)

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

    def arr(self, name, i):
        addr = symbols[name] + i * 2
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def poke_arr(self, name, i, value):
        addr = symbols[name] + i * 2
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
    checks.append(ok)
    print(("OK  " if ok else "FALHA"), name, detail)


def calm(sim):
    """mantem agente/cientista longe e o visitante intocavel"""
    sim.poke("_invuln_timer", 90)
    sim.poke("_fbi_scr", -1)
    sim.poke("_sci_scr", -1)


def start_keyboard(sim):
    sim.run(2)
    sim.press(5, 0x02)              # M comeca (teclado)
    sim.run(0.5)


# ---------- cenario 1: titulo, teclado, casa -> LIGAR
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
check("tela de titulo desenhada (ceu azul + floresta verde)",
      sim.colors()[2] > 6000 and sim.colors()[0] > 5000,
      str(sim.colors()))
save_images(sim, "/tmp/et-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado, na casa, energia cheia",
      sim.var("_control_joystick_mode") == 0 and sim.var("_scr") == 5
      and sim.var("_pieces") == 0 and sim.var("_energy") > 1900,
      "tela=%d energia=%d" % (sim.var("_scr"), sim.var("_energy")))
check("casa desenhada (gramado verde + casa amarela)",
      sim.colors()[0] > 8000 and sim.colors()[1] > 800,
      str(sim.colors()))
x0, y0 = sim.var("_hero_x"), sim.var("_hero_y")
sim.hold(0, 0x04, 0.7)              # P direita
check("P move para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
x1 = sim.var("_hero_x")
sim.hold(7, 0x02, 0.7)              # O esquerda
check("O move para a esquerda", sim.var("_hero_x") <= x1 - 8,
      "hero_x %d -> %d" % (x1, sim.var("_hero_x")))
sim.hold(1, 0x04, 0.7)              # Q sobe (teclado)
check("Q sobe no modo teclado", sim.var("_hero_y") <= y0 - 8,
      "hero_y %d -> %d" % (y0, sim.var("_hero_y")))
y1 = sim.var("_hero_y")
sim.hold(1, 0x01, 0.7)              # A desce
check("A desce", sim.var("_hero_y") >= y1 + 8,
      "hero_y %d -> %d" % (y1, sim.var("_hero_y")))
# sai pelo leste ate a clareira LIGAR e volta
sim.poke("_hero_x", 59)
sim.poke("_hero_y", 102)
sim.hold(0, 0x04, 2.2, sample=calm)     # P: tela 6
check("leste chega a clareira LIGAR (tela 6)",
      sim.var("_scr") == 6, "tela=%d" % sim.var("_scr"))
sim.hold(7, 0x02, 2.2, sample=calm)     # O: volta a casa
check("oeste volta a casa (tela 5)",
      sim.var("_scr") == 5, "tela=%d" % sim.var("_scr"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("nao travou (halted=False)", not sim.m.halted)

# previa do jogo: floresta (tela 7) com agente e cientista
simp = Sim()
start_keyboard(simp)


def invuln_only(sim):
    sim.poke("_invuln_timer", 900)


simp.poke("_scr", 7)
simp.poke("_hero_x", 8)
simp.poke("_hero_y", 102)
simp.hold(7, 0x02, 0.8, sample=invuln_only)   # O: sai p/ LIGAR
simp.hold(0, 0x04, 3.5, sample=invuln_only)   # P: volta a floresta
simp.poke("_hero_x", 59)
simp.poke("_hero_y", 90)
simp.poke("_fbi_scr", 7)
simp.poke("_fbi_x", 24)
simp.poke("_fbi_y", 96)
simp.poke("_sci_scr", 7)
simp.poke("_sci_x", 96)
simp.poke("_sci_y", 96)
simp.run(0.2, sample=invuln_only)
simp.poke("_invuln_timer", 0)
for _ in range(100):            # espera o visitante desenhado
    simp.run(0.01)
    if simp.pixel(simp.var("_hero_x") + 3,
                  simp.var("_hero_y") + 8) == 1:
        break
save_images(simp, PPM)
print("preview.png atualizado")
check("floresta da previa com pocos azuis e agente vermelho",
      simp.var("_scr") == 7 and simp.colors()[2] > 500
      and simp.colors()[3] > 100,
      "tela=%d %s" % (simp.var("_scr"), simp.colors()))

# ---------- cenario 2: poco justo, peca e levitacao
sim2 = Sim()
start_keyboard(sim2)
# peca 0 esta no poco 0 (tela 0, boca em 18,52)
check("peca 0 comeca num poco da floresta",
      sim2.arr("_piece_state", 0) == 0
      and sim2.arr("_piece_pit", 0) == 0,
      "poco=%d" % sim2.arr("_piece_pit", 0))
sim2.poke("_scr", 0)
sim2.poke("_hero_x", 27)            # centro sobre a boca
sim2.poke("_hero_y", 48)
sim2.run(1.2, sample=calm)
check("caiu no poco", sim2.var("_in_pit") == 0
      and sim2.var("_falls") >= 1,
      "in_pit=%d quedas=%d" % (sim2.var("_in_pit"),
                               sim2.var("_falls")))
# anda ate a peca no fundo (x=32)
sim2.hold(7, 0x02, 1.2, sample=calm)    # O
check("pegou a peca no fundo do poco",
      sim2.var("_pieces") == 1 and sim2.arr("_piece_state", 0) == 1,
      "pecas=%d" % sim2.var("_pieces"))
e0 = sim2.var("_energy")
sim2.hold(5, 0x02, 3.5, sample=calm)    # M segurado: levita
check("levitar saiu do poco gastando energia",
      sim2.var("_in_pit") == -1 and sim2.var("_scr") == 0
      and sim2.var("_energy") < e0,
      "in_pit=%d energia %d -> %d" % (sim2.var("_in_pit"), e0,
                                      sim2.var("_energy")))
sim2.run(1.2, sample=calm)              # parado ao lado da boca
check("poco justo: parado ao lado, nao cai de volta",
      sim2.var("_in_pit") == -1 and sim2.var("_falls") == 1,
      "in_pit=%d quedas=%d hero=(%d,%d)" %
      (sim2.var("_in_pit"), sim2.var("_falls"),
       sim2.var("_hero_x"), sim2.var("_hero_y")))
sim2.hold(1, 0x04, 0.8, sample=calm)    # Q: afasta para cima
check("poco justo: andando para cima, nao cai de volta",
      sim2.var("_in_pit") == -1 and sim2.var("_falls") == 1,
      "in_pit=%d quedas=%d" % (sim2.var("_in_pit"),
                               sim2.var("_falls")))

# ---------- cenario 3: farejo aponta o poco com peca
sim3 = Sim()
start_keyboard(sim3)
sim3.poke("_scr", 3)                # peca 1 no poco 5 (tela 3)
sim3.poke("_hero_x", 59)
sim3.poke("_hero_y", 100)
sim3.run(0.3, sample=calm)
sim3.press(5, 0x02)                 # M: fareja
check("farejo aponta o poco com peca da tela",
      sim3.var("_hint_pit") == 5 and sim3.var("_hint_timer") > 0,
      "hint_pit=%d timer=%d" % (sim3.var("_hint_pit"),
                                sim3.var("_hint_timer")))

# ---------- cenario 4: agente rouba a peca
sim4 = Sim()
start_keyboard(sim4)
sim4.poke("_pieces", 1)
sim4.poke_arr("_piece_state", 0, 1)
sim4.poke("_invuln_timer", 0)
sim4.poke("_fbi_scr", 5)
sim4.poke("_fbi_x", sim4.var("_hero_x") + 2)
sim4.poke("_fbi_y", sim4.var("_hero_y"))
sim4.run(0.6)
check("agente rouba a peca e ela volta a um poco",
      sim4.var("_steals") >= 1 and sim4.var("_pieces") == 0
      and sim4.arr("_piece_state", 0) == 0,
      "roubos=%d pecas=%d estado=%d poco=%d" %
      (sim4.var("_steals"), sim4.var("_pieces"),
       sim4.arr("_piece_state", 0), sim4.arr("_piece_pit", 0)))

# ---------- cenario 5: cientista leva ao laboratorio
sim5 = Sim()
start_keyboard(sim5)
sim5.poke("_invuln_timer", 0)
sim5.poke("_sci_scr", 5)
sim5.poke("_sci_x", sim5.var("_hero_x") + 2)
sim5.poke("_sci_y", sim5.var("_hero_y"))
e0 = sim5.var("_energy")
sim5.run(0.6)
check("cientista leva ao laboratorio gastando energia",
      sim5.var("_captures") >= 1 and sim5.var("_scr") == 12
      and sim5.var("_energy") < e0 - 100,
      "capturas=%d tela=%d energia %d -> %d" %
      (sim5.var("_captures"), sim5.var("_scr"), e0,
       sim5.var("_energy")))
sim5.poke("_hero_x", 59)
sim5.hold(1, 0x01, 2.5, sample=calm)    # A: porta do sul
check("sai do laboratorio pela porta sul para a rua",
      sim5.var("_scr") == 9, "tela=%d" % sim5.var("_scr"))

# ---------- cenario 6: menino devolve energia e aceita doce
sim6 = Sim()
start_keyboard(sim6)
sim6.poke("_energy", 500)
sim6.poke("_candy", 1)
sim6.poke("_ell_x", sim6.var("_hero_x") + 2)
sim6.poke("_ell_y", sim6.var("_hero_y"))
sim6.run(0.6, sample=calm)
check("menino devolve energia e aceita o doce",
      sim6.var("_helps") >= 1 and sim6.var("_energy") > 900
      and sim6.var("_candy") == 0,
      "ajudas=%d energia=%d doces=%d" %
      (sim6.var("_helps"), sim6.var("_energy"), sim6.var("_candy")))

# ---------- cenario 7: ligar, nave pousa, feixe vence
sim7 = Sim()
start_keyboard(sim7)
sim7.poke("_pieces", 3)
sim7.poke("_assembled", 1)
for i in range(3):
    sim7.poke_arr("_piece_state", i, 1)
sim7.poke("_scr", 6)                # clareira LIGAR
sim7.poke("_hero_x", 59)
sim7.poke("_hero_y", 130)
sim7.run(0.3, sample=calm)
sim7.press(5, 0x02)                 # M: telefona
check("fogo na clareira LIGAR telefona com o aparelho montado",
      sim7.var("_called") == 1 and sim7.var("_calls") >= 1
      and sim7.var("_ship_timer") > 0,
      "called=%d timer=%d" % (sim7.var("_called"),
                              sim7.var("_ship_timer")))
sim7.poke("_ship_timer", 20)        # nave quase pousando
sim7.poke("_scr", 2)                # ponto de pouso
sim7.poke("_hero_x", 59)
sim7.poke("_hero_y", 100)           # dentro do feixe
sim7.run(4.5, sample=calm)
check("nave pousou e o feixe levou o visitante (vitoria)",
      sim7.var("_ship_here") == 1 and sim7.var("_win_flag") == 1
      and sim7.var("_score") >= 1000,
      "ship_here=%d win=%d pontos=%d" %
      (sim7.var("_ship_here"), sim7.var("_win_flag"),
       sim7.var("_score")))
sim7.run(2)                         # tela de vitoria assenta
sim7.press(5, 0x02, sec=1.2)        # fogo na tela de vitoria
sim7.run(1)
check("vitoria sobe o nivel (dificuldade)",
      sim7.var("_level") == 2, "nivel=%d" % sim7.var("_level"))

# ---------- cenario 8: energia zerada encerra
sim8 = Sim()
start_keyboard(sim8)
sim8.poke("_energy", 5)
sim8.hold(0, 0x04, 3, sample=calm)      # anda ate gastar tudo
check("energia zerada encerra a partida",
      sim8.var("_game_over") == 1 and sim8.var("_energy") == 0,
      "game_over=%d energia=%d" % (sim8.var("_game_over"),
                                   sim8.var("_energy")))

# ---------- cenario 9: fogo comeca no modo joystick
sim9 = Sim()
sim9.run(2)
sim9.press(1, 0x20)                      # fogo / tecla 9
sim9.run(0.5)
check("fogo comeca no modo joystick",
      sim9.var("_control_joystick_mode") == 1
      and sim9.var("_scr") == 5)
x0, y0 = sim9.var("_hero_x"), sim9.var("_hero_y")
sim9.hold(1, 0x10, 0.7)                  # joystick direita
check("joystick direita move", sim9.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim9.var("_hero_x")))
x1 = sim9.var("_hero_x")
sim9.hold(1, 0x08, 0.7)                  # joystick esquerda
check("joystick esquerda move", sim9.var("_hero_x") <= x1 - 8,
      "hero_x %d -> %d" % (x1, sim9.var("_hero_x")))
sim9.hold(1, 0x02, 0.7)                  # joystick cima
check("joystick cima move", sim9.var("_hero_y") <= y0 - 8,
      "hero_y %d -> %d" % (y0, sim9.var("_hero_y")))
y1 = sim9.var("_hero_y")
sim9.hold(1, 0x04, 0.7)                  # joystick baixo (Q eletrico)
check("joystick baixo move no modo joystick",
      sim9.var("_hero_y") >= y1 + 8,
      "hero_y %d -> %d" % (y1, sim9.var("_hero_y")))
check("nao travou no joystick (halted=False)", not sim9.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

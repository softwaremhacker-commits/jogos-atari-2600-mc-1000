#!/usr/bin/env python3
"""Smoke test do binario do Superman num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis sao lidas da memoria
pelos enderecos do .map do build (-m). Bandidos: _bandits,
struct de 6 ints (room, x, y, state, timer, dir), state 0 solto
1 carregado 2 na cadeia. Pecas: _pieces, 5 ints (room, x, y,
state, lock), state 0 chao 1 carregada 2 instalada.

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF: se o jogo nao reescrever o reg7 a cada
varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado, Clark no Planeta): P/O/Q/A
     movem, predio barra o Clark, cabine transforma, voa por
     cima do predio e atravessa para o Centro, relogio anda.
  2. captura bandido plantado, solta com fogo, recaptura e
     entrega na cadeia (pontua, preso na cela).
  3. pega peca plantada e instala na ponte.
  4. kriptonita plantada tira os poderes e derruba a peca;
     sem poderes nao captura; beijo da Lois restaura.
  5. metro: fogo na boca da estacao 1 -> 4 -> 9 (atalho).
  6. rio barra o Clark com a ponte quebrada; com 3 pecas ele
     atravessa pelo tabuleiro.
  7. missao completa plantada: Clark no Planeta vence, fogo
     na tela de fim sobe o nivel e zera a missao.
  8. fogo do joystick comeca (modo joystick): 4 direcoes.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "superman"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/superman-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_room", "_form", "_carrying",
             "_captured", "_bridge_done", "_elapsed_sec", "_score",
             "_win_flag", "_level", "_transforms", "_subway_trips",
             "_krypt_hits", "_kisses", "_lois_room", "_lois_x",
             "_lois_y", "_krypt_room", "_krypt_x", "_krypt_y",
             "_bandits", "_pieces", "_control_joystick_mode",
             "_ticks", "_immune_timer"):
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

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def poke_at(self, addr, value):
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def read_at(self, addr):
        v = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return v - 0x10000 if v & 0x8000 else v

    def bandit(self, i):
        base = symbols["_bandits"] + i * 12
        return [self.read_at(base + k * 2) for k in range(6)]

    def poke_bandit(self, i, room, x, y, state=0):
        base = symbols["_bandits"] + i * 12
        for k, v in enumerate((room, x, y, state, 900, 0)):
            self.poke_at(base + k * 2, v)

    def piece(self, i):
        base = symbols["_pieces"] + i * 10
        return [self.read_at(base + k * 2) for k in range(5)]

    def poke_piece(self, i, room, x, y, state=0):
        base = symbols["_pieces"] + i * 10
        for k, v in enumerate((room, x, y, state, 0)):
            self.poke_at(base + k * 2, v)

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


def start_keyboard(sim):
    sim.run(2)
    sim.press(5, 0x02)              # M comeca (teclado)
    sim.run(0.5)


def to_super(sim):
    sim.poke("_room", 0)
    sim.poke("_hero_x", 16)
    sim.poke("_hero_y", 96)
    sim.press(5, 0x02)              # fogo na cabine: transforma


# ---------- cenario 1: titulo, teclado, cabine, voo, relogio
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
check("tela de titulo desenhada (ceu azul + escudo amarelo)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 500,
      str(sim.colors()))
save_images(sim, "/tmp/superman-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado, Clark no Planeta Diario",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_form") == 0 and sim.var("_room") == 0
      and sim.var("_captured") == 0 and sim.var("_bridge_done") == 0,
      "forma=%d sala=%d" % (sim.var("_form"), sim.var("_room")))
check("cidade CG6 desenhada (chao verde + ruas amarelas)",
      sim.colors()[0] > 3000 and sim.colors()[1] > 3000,
      str(sim.colors()))
x0, y0 = sim.var("_hero_x"), sim.var("_hero_y")
sim.hold(0, 0x04, 0.4)              # P direita
check("P move para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
x1 = sim.var("_hero_x")
sim.hold(7, 0x02, 0.4)              # O esquerda
check("O move para a esquerda", sim.var("_hero_x") <= x1 - 8,
      "hero_x %d -> %d" % (x1, sim.var("_hero_x")))
sim.hold(1, 0x04, 0.4)              # Q sobe (teclado)
check("Q sobe no modo teclado", sim.var("_hero_y") <= y0 - 8,
      "hero_y %d -> %d" % (y0, sim.var("_hero_y")))
y1 = sim.var("_hero_y")
sim.hold(1, 0x01, 0.4)              # A desce
check("A desce", sim.var("_hero_y") >= y1 + 8,
      "hero_y %d -> %d" % (y1, sim.var("_hero_y")))
# predio do Planeta barra o Clark andando para o norte
sim.poke("_hero_x", 58)
sim.poke("_hero_y", 124)
sim.hold(1, 0x04, 2)                # Q ate o predio
check("predio barra o Clark (anda, nao voa)",
      sim.var("_room") == 0 and sim.var("_hero_y") >= 86,
      "sala=%d hero_y=%d" % (sim.var("_room"), sim.var("_hero_y")))
# cabine transforma; voando passa por cima e troca de tela
to_super(sim)
check("cabine telefonica transforma em Superman",
      sim.var("_form") == 1 and sim.var("_transforms") >= 1,
      "forma=%d transformacoes=%d" % (sim.var("_form"),
                                      sim.var("_transforms")))
sim.poke("_hero_x", 58)
sim.poke("_hero_y", 124)
sim.hold(1, 0x04, 1.2)              # Q voando sobre o predio
check("voando passa por cima do predio",
      sim.var("_hero_y") < 70, "hero_y=%d" % sim.var("_hero_y"))
sim.poke("_hero_y", 100)
sim.hold(0, 0x04, 2.5)              # P: Planeta -> Centro
check("voa para a tela vizinha (Centro)",
      sim.var("_room") == 1, "sala=%d" % sim.var("_room"))
t0 = sim.var("_elapsed_sec")
sim.run(2.2)
check("relogio da missao conta o tempo",
      sim.var("_elapsed_sec") >= t0 + 2,
      "tempo %d -> %d s" % (t0, sim.var("_elapsed_sec")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("nao travou (halted=False)", not sim.m.halted)

# previa do jogo: parque com heroi, bandido, Lois, peca e pedra
simp = Sim()
start_keyboard(simp)
simp.poke("_form", 1)
simp.poke("_hero_x", 110)
simp.poke("_hero_y", 100)
simp.hold(0, 0x04, 1.5)             # P: Planeta -> Centro
simp.poke("_hero_x", 58)
simp.hold(1, 0x01, 3)               # A: Centro -> Parque
simp.poke("_hero_x", 58)
simp.poke("_hero_y", 96)
simp.poke("_immune_timer", 900)
simp.poke_bandit(0, 5, 88, 100)
simp.poke_bandit(5, 5, 16, 60)
simp.poke_piece(0, 5, 56, 140)
simp.poke("_lois_room", 5)
simp.poke("_lois_x", 30)
simp.poke("_lois_y", 140)
simp.poke_at(symbols["_krypt_room"], 5)
simp.poke_at(symbols["_krypt_x"], 96)
simp.poke_at(symbols["_krypt_y"], 60)
simp.run(0.9)
save_images(simp, PPM)
print("preview.png atualizado")
check("previa do parque desenhada (verde/amarelo/azul/vermelho)",
      all(c > 200 for c in simp.colors()), str(simp.colors()))

# ---------- cenario 2: captura, solta, recaptura, cadeia
sim2 = Sim()
start_keyboard(sim2)
to_super(sim2)
sim2.poke_bandit(0, 0, sim2.var("_hero_x"), sim2.var("_hero_y"))
sim2.run(0.4)
check("encostar captura o bandido",
      sim2.var("_carrying") == 0 and sim2.bandit(0)[3] == 1,
      "carregando=%d estado=%d" % (sim2.var("_carrying"),
                                   sim2.bandit(0)[3]))
sim2.poke("_hero_x", 58)
sim2.poke("_hero_y", 100)
sim2.hold(5, 0x02, 0.8)             # fogo solta
sim2.run(0.4)
check("fogo solta o bandido",
      sim2.var("_carrying") == -1 and sim2.bandit(0)[3] == 0,
      "carregando=%d estado=%d" % (sim2.var("_carrying"),
                                   sim2.bandit(0)[3]))
sim2.hold(1, 0x01, 1.2)             # desce sobre ele de novo
check("recaptura o bandido", sim2.var("_carrying") == 0,
      "carregando=%d" % sim2.var("_carrying"))
sim2.poke("_room", 6)
sim2.poke("_hero_x", 58)
sim2.poke("_hero_y", 86)
sim2.run(0.5)
check("entrega na cadeia: preso, conta e pontua",
      sim2.var("_captured") == 1 and sim2.var("_carrying") == -1
      and sim2.bandit(0)[3] == 2 and sim2.var("_score") >= 100,
      "presos=%d estado=%d pontos=%d" % (sim2.var("_captured"),
      sim2.bandit(0)[3], sim2.var("_score")))

# ---------- cenario 3: peca da ponte
sim3 = Sim()
start_keyboard(sim3)
to_super(sim3)
sim3.poke_piece(0, 0, sim3.var("_hero_x"), sim3.var("_hero_y"))
sim3.run(0.4)
check("encostar pega a peca da ponte",
      sim3.var("_carrying") == 10 and sim3.piece(0)[3] == 1,
      "carregando=%d estado=%d" % (sim3.var("_carrying"),
                                   sim3.piece(0)[3]))
sim3.poke("_room", 2)
sim3.poke("_hero_x", 58)
sim3.poke("_hero_y", 100)
sim3.run(0.5)
check("instala a peca na ponte e pontua",
      sim3.var("_bridge_done") == 1 and sim3.var("_carrying") == -1
      and sim3.piece(0)[3] == 2 and sim3.var("_score") >= 150,
      "pecas=%d estado=%d pontos=%d" % (sim3.var("_bridge_done"),
      sim3.piece(0)[3], sim3.var("_score")))

# ---------- cenario 4: kriptonita e beijo da Lois
sim4 = Sim()
start_keyboard(sim4)
to_super(sim4)
sim4.poke("_carrying", 10)
sim4.poke_piece(0, -1, 0, 0, state=1)
sim4.poke_at(symbols["_krypt_room"], 0)
sim4.poke_at(symbols["_krypt_x"], sim4.var("_hero_x"))
sim4.poke_at(symbols["_krypt_y"], sim4.var("_hero_y"))
sim4.run(0.4)
check("kriptonita tira os poderes e derruba a peca",
      sim4.var("_form") == 2 and sim4.var("_krypt_hits") >= 1
      and sim4.var("_carrying") == -1,
      "forma=%d pedras=%d carregando=%d" % (sim4.var("_form"),
      sim4.var("_krypt_hits"), sim4.var("_carrying")))
sim4.poke_bandit(1, 0, sim4.var("_hero_x"), sim4.var("_hero_y"))
sim4.run(0.4)
check("sem poderes nao captura bandido",
      sim4.var("_carrying") == -1 and sim4.bandit(1)[3] == 0,
      "carregando=%d" % sim4.var("_carrying"))
sim4.poke("_lois_room", 0)
sim4.poke("_lois_x", sim4.var("_hero_x"))
sim4.poke("_lois_y", sim4.var("_hero_y"))
sim4.run(0.4)
check("beijo da Lois restaura os poderes",
      sim4.var("_form") == 1 and sim4.var("_kisses") >= 1,
      "forma=%d beijos=%d" % (sim4.var("_form"),
                              sim4.var("_kisses")))

# ---------- cenario 5: metro como atalho
sim5 = Sim()
start_keyboard(sim5)
sim5.poke("_room", 1)
sim5.poke("_hero_x", 100)
sim5.poke("_hero_y", 140)
sim5.press(5, 0x02)                 # fogo na boca do metro
check("metro leva da estacao Centro para o Oeste",
      sim5.var("_room") == 4 and sim5.var("_subway_trips") >= 1,
      "sala=%d viagens=%d" % (sim5.var("_room"),
                              sim5.var("_subway_trips")))
sim5.poke("_hero_x", 100)
sim5.poke("_hero_y", 140)
sim5.run(0.5)
sim5.hold(5, 0x02, 0.8)
sim5.run(0.4)
check("metro segue o ciclo para o Metro Sul",
      sim5.var("_room") == 9, "sala=%d" % sim5.var("_room"))

# ---------- cenario 6: rio e ponte reconstruida
sim6 = Sim()
start_keyboard(sim6)
sim6.poke("_room", 2)
sim6.poke("_hero_x", 40)
sim6.poke("_hero_y", 100)
sim6.hold(0, 0x04, 2)               # P contra o rio
check("rio barra o Clark com a ponte quebrada",
      sim6.var("_hero_x") <= 44 and sim6.var("_room") == 2,
      "hero_x=%d sala=%d" % (sim6.var("_hero_x"), sim6.var("_room")))
sim6.poke("_bridge_done", 3)
sim6.hold(0, 0x04, 3)               # P pelo tabuleiro
check("ponte reconstruida: Clark atravessa o rio",
      sim6.var("_room") == 3 or sim6.var("_hero_x") >= 80,
      "sala=%d hero_x=%d" % (sim6.var("_room"),
                             sim6.var("_hero_x")))

# ---------- cenario 7: missao cumprida e nivel
sim7 = Sim()
start_keyboard(sim7)
sim7.poke("_captured", 6)
sim7.poke("_bridge_done", 3)
sim7.poke("_form", 0)
sim7.poke("_room", 0)
sim7.run(0.6)
check("Clark no Planeta com tudo feito vence a missao",
      sim7.var("_win_flag") == 1 and sim7.var("_score") > 0,
      "win=%d pontos=%d" % (sim7.var("_win_flag"),
                            sim7.var("_score")))
sim7.hold(5, 0x02, 0.8)             # fogo na tela de fim
sim7.run(3)                         # titulo desenha
sim7.hold(5, 0x02, 0.8)             # fogo no titulo: nova missao
sim7.run(3)
sim7.hold(5, 0x02, 0.8)
sim7.run(1)
check("vitoria sobe o nivel e recomeca a missao",
      sim7.var("_level") == 2 and sim7.var("_captured") == 0
      and sim7.var("_bridge_done") == 0 and sim7.var("_form") == 0,
      "nivel=%d presos=%d" % (sim7.var("_level"),
                              sim7.var("_captured")))

# ---------- cenario 8: fogo comeca no modo joystick
sim8 = Sim()
sim8.run(2)
sim8.press(1, 0x20)                 # fogo / tecla 9
sim8.run(0.5)
check("fogo comeca no modo joystick",
      sim8.var("_control_joystick_mode") == 1
      and sim8.var("_form") == 0 and sim8.var("_room") == 0)
x0, y0 = sim8.var("_hero_x"), sim8.var("_hero_y")
sim8.hold(1, 0x10, 0.4)             # joystick direita
check("joystick direita move", sim8.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim8.var("_hero_x")))
x1 = sim8.var("_hero_x")
sim8.hold(1, 0x08, 0.4)             # joystick esquerda
check("joystick esquerda move", sim8.var("_hero_x") <= x1 - 8,
      "hero_x %d -> %d" % (x1, sim8.var("_hero_x")))
sim8.hold(1, 0x02, 0.4)             # joystick cima
check("joystick cima move", sim8.var("_hero_y") <= y0 - 8,
      "hero_y %d -> %d" % (y0, sim8.var("_hero_y")))
y1 = sim8.var("_hero_y")
sim8.hold(1, 0x04, 0.4)             # joystick baixo (Q eletrico)
check("joystick baixo move no modo joystick",
      sim8.var("_hero_y") >= y1 + 8,
      "hero_y %d -> %d" % (y1, sim8.var("_hero_y")))
check("nao travou no joystick (halted=False)", not sim8.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

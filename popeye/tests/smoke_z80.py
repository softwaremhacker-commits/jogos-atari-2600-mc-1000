#!/usr/bin/env python3
"""Smoke test do binario do POPEYE MC-1000 (conjunto MC 1000
Software) num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): correr, socar, subir escada,
     namorada joga coracoes, coletar coracao pontua.
  2. garrafa: rival joga garrafa no mesmo andar, soco rebate.
  3. espinafre: pegar a lata e derrubar o rival (KO).
  4. fases: ultimo coracao avanca para as notas; fase 3 (HELP)
     completa o ciclo -> fase 1, nivel 2.
  5. fogo do joystick comeca (modo joystick): direita, cima
     sobe escada, baixo desce, fogo soca.
  6. item na agua perde vida; rival encostando perde vida.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "popeye"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/popeye-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_hero_floor", "_hero_state",
             "_phase", "_level", "_lives", "_score",
             "_items_collected", "_items_needed", "_items_active",
             "_bottles_active", "_bottles_deflected",
             "_spinach_time", "_spinach_on", "_spinach_x",
             "_spinach_floor", "_rival_x", "_rival_y", "_rival_floor",
             "_rival_active", "_rival_kos", "_punches_count",
             "_phases_cleared", "_item0_x", "_item0_y",
             "_bottle0_x", "_item_y8",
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

    def poke_arr(self, name, idx, value):
        addr = symbols[name] + idx * 2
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


def poke_hold(sim, values, sec=0.25):
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
    sim.run(sec, sample=sample)


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def collect_item(sim, sec=6.0):
    """Mantem o marinheiro sob o item que cai (com espinafre de
    protecao contra o rival) ate coletar."""
    before = sim.var("_items_collected")
    cleared = sim.var("_phases_cleared")

    def sample(s):
        s.poke("_spinach_time", 200)
        if s.var("_item0_x") >= 0:
            s.poke("_hero_x", max(2, min(118, s.var("_item0_x"))))
            y = s.var("_item0_y")
            floor = 3 if y < 52 else 2 if y < 84 else 1 if y < 116 else 0
            s.poke("_hero_floor", floor)
            s.poke("_hero_state", 0)
    for _ in range(int(sec * 2)):
        sim.run(0.5, sample=sample)
        if sim.var("_items_collected") > before or \
                sim.var("_phases_cleared") > cleared:
            break


# ---------- cenario 1: titulo, M comeca, correr/socar/escada/item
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
check("tela de titulo desenhada (andares vermelhos + fundo azul)",
      sim.colors()[3] > 1000 and sim.colors()[2] > 8000,
      str(sim.colors()))
save_images(sim, "/tmp/popeye-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: fase 1, 3 vidas, 12 itens",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_phase") == 1 and sim.var("_lives") == 3
      and sim.var("_items_needed") == 12
      and sim.var("_items_collected") == 0,
      "fase=%d vidas=%d itens=%d/%d" % (sim.var("_phase"),
      sim.var("_lives"), sim.var("_items_collected"),
      sim.var("_items_needed")))
check("casa CG6 desenhada (azul + vermelho + amarelo + verde)",
      sim.colors()[2] > 8000 and sim.colors()[3] > 1000
      and sim.colors()[1] > 300 and sim.colors()[0] > 100,
      str(sim.colors()))
x0 = sim.var("_hero_x")
sim.hold(0, 0x04, 0.8)                  # P direita
check("P corre para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
punches0 = sim.var("_punches_count")
sim.press(5, 0x02, 0.2)                 # M soca
check("M soca", sim.var("_punches_count") > punches0,
      "socos=%d" % sim.var("_punches_count"))
sim.run(1.5)
check("namorada joga coracoes que flutuam descendo",
      sim.var("_items_active") >= 1,
      "itens=%d item0=(%d,%d)" % (sim.var("_items_active"),
      sim.var("_item0_x"), sim.var("_item0_y")))

best = (0, None)
for _ in range(40):                     # quadro mais completo
    sim.run(0.031)
    snap = bytes(sim.m.memory[0x8000:0x8000 + 6144])
    score_px = sum(1 for b in snap if b != 0xAA)
    if score_px > best[0]:
        best = (score_px, snap)


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

poke_hold(sim, {"_hero_x": 12, "_hero_floor": 0,
                "_hero_state": 0}, 0.2)
sim.hold(1, 0x04, 1.6)                  # Q sobe a escada
sim.run(0.3)
check("Q sobe a escada para o andar de cima",
      sim.var("_hero_floor") >= 1,
      "andar=%d hero_y=%d" % (sim.var("_hero_floor"),
      sim.var("_hero_y")))
collect_item(sim)
check("coletar coracao pontua 300",
      sim.var("_items_collected") >= 1
      and sim.varu("_score") >= 300,
      "coletados=%d pontos=%d" % (sim.var("_items_collected"),
      sim.varu("_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: garrafa do rival, soco rebate
sim2 = start_keyboard()
sim2.hold(0, 0x04, 0.3)                 # encara a direita


def bottle_sample(s):
    s.poke("_hero_x", 40)
    s.poke("_hero_floor", 0)
    s.poke("_hero_state", 0)
    if s.var("_bottles_active") == 0:
        s.poke("_rival_x", 84)
        s.poke("_rival_floor", 0)
    else:
        s.poke("_rival_x", 112)         # rival sai de perto
        bx = s.var("_bottle0_x")
        if 0 <= bx < 62:                # garrafa chegando: soca
            s.pressed[5] = 0x02
        else:
            s.pressed[5] = 0
for _ in range(24):
    sim2.run(0.5, sample=bottle_sample)
    if sim2.var("_bottles_deflected") >= 1:
        break
sim2.pressed[5] = 0
check("rival joga garrafa e o soco rebate (+100)",
      sim2.var("_bottles_deflected") >= 1
      and sim2.varu("_score") >= 100,
      "rebatidas=%d pontos=%d vidas=%d" %
      (sim2.var("_bottles_deflected"), sim2.varu("_score"),
      sim2.var("_lives")))

# ---------- cenario 3: espinafre e KO no rival
sim3 = start_keyboard()
for name, value in {"_spinach_on": 1, "_spinach_x": 16,
                    "_spinach_floor": 0, "_hero_x": 16,
                    "_hero_floor": 0, "_hero_state": 0}.items():
    sim3.poke(name, value)
sim3.run(0.5)
check("pegar a lata de espinafre da forca temporaria",
      sim3.var("_spinach_time") > 0,
      "espinafre=%d" % sim3.var("_spinach_time"))
poke_hold(sim3, {"_rival_x": 20, "_rival_y": 162, "_rival_floor": 0,
                 "_hero_x": 16, "_hero_floor": 0,
                 "_hero_state": 0}, 0.8)
check("com espinafre, encostar derruba o rival (+1000)",
      sim3.var("_rival_kos") >= 1
      and sim3.var("_rival_active") == 0,
      "KOs=%d pontos=%d" % (sim3.var("_rival_kos"),
      sim3.varu("_score")))

# ---------- cenario 4: fases 1->2 e ciclo 3->1 (nivel sobe)
sim4 = start_keyboard()
sim4.run(2.0)                           # primeiro coracao no ar
sim4.poke("_items_collected", 11)
collect_item(sim4)
sim4.run(4.5)                           # animacao da fase
check("ultimo coracao completa a fase 1 e vai para as notas",
      sim4.var("_phase") == 2
      and sim4.var("_phases_cleared") == 1
      and sim4.var("_items_collected") == 0,
      "fase=%d limpas=%d pontos=%d" % (sim4.var("_phase"),
      sim4.var("_phases_cleared"), sim4.varu("_score")))
poke_hold(sim4, {"_phase": 3}, 0.3)
sim4.run(3.5)                           # letra HELP no ar
check("fase 3 joga letras HELP",
      sim4.var("_phase") == 3 and sim4.var("_items_active") >= 1,
      "fase=%d itens=%d" % (sim4.var("_phase"),
      sim4.var("_items_active")))
sim4.poke("_items_collected", 11)
collect_item(sim4)
sim4.run(4.5)
check("completar o HELP fecha o ciclo: fase 1, nivel 2",
      sim4.var("_phase") == 1 and sim4.var("_level") == 2,
      "fase=%d nivel=%d" % (sim4.var("_phase"), sim4.var("_level")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(2)
sim5.press(1, 0x20)                     # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_lives") == 3 and sim5.var("_phase") == 1)
x0 = sim5.var("_hero_x")
sim5.hold(1, 0x10, 0.8)                 # joystick direita
check("joystick direita corre", sim5.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim5.var("_hero_x")))
poke_hold(sim5, {"_hero_x": 12, "_hero_floor": 0,
                 "_hero_state": 0}, 0.2)
sim5.hold(1, 0x02, 1.6)                 # joystick cima sobe escada
sim5.run(0.3)
check("joystick cima sobe a escada",
      sim5.var("_hero_floor") >= 1,
      "andar=%d" % sim5.var("_hero_floor"))
sim5.hold(1, 0x04, 1.6)                 # joystick baixo (bit Q)
sim5.run(0.3)
check("joystick baixo desce a escada no modo joystick",
      sim5.var("_hero_floor") == 0,
      "andar=%d hero_y=%d" % (sim5.var("_hero_floor"),
      sim5.var("_hero_y")))
punches0 = sim5.var("_punches_count")
sim5.press(1, 0x20, 0.2)                # fogo soca
check("fogo soca no modo joystick",
      sim5.var("_punches_count") > punches0,
      "socos=%d" % sim5.var("_punches_count"))
check("nao travou (halted=False)", not sim5.m.halted)

# ---------- cenario 6: item na agua e rival encostando matam
sim6 = start_keyboard()
sim6.run(2.0)                           # coracao no ar
poke_hold(sim6, {"_hero_x": 2, "_hero_floor": 0,
                 "_hero_state": 0, "_rival_x": 112,
                 "_rival_floor": 3}, 0.2)


def drown_sample(s):
    s.poke("_hero_x", 2)
    s.poke("_hero_floor", 0)
    s.poke("_hero_state", 0)
    s.poke_arr("_item_y8", 0, 170 << 3)  # coracao quase na agua
sim6.run(1.0, sample=drown_sample)
sim6.run(2.5)                           # animacao da morte
check("coracao caindo na agua perde vida e renasce",
      sim6.var("_lives") == 2,
      "vidas=%d" % sim6.var("_lives"))

sim7 = start_keyboard()
sim7.run(3.5)                           # invulnerabilidade passa
poke_hold(sim7, {"_rival_x": 20, "_rival_floor": 0,
                 "_hero_x": 16, "_hero_floor": 0,
                 "_hero_state": 0}, 0.8)
sim7.run(2.5)
check("rival encostando sem espinafre perde vida",
      sim7.var("_lives") < 3,
      "vidas=%d" % sim7.var("_lives"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

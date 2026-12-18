#!/usr/bin/env python3
"""Smoke test do binario do TAPPER num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): fase 1, 3 vidas, Q/A troca
     de balcao, encher+soltar serve o cliente, caneca vazia
     volta e e aparada.
  2. caneca vazia sem aparar (poke) -> perde vida.
  3. cliente chega a ponta (poke) -> perde vida.
  4. encher para balcao vazio -> caneca cai, perde vida.
  5. gorjeta (poke) apanhada com esquerda -> 1500 pontos.
  6. meta cumprida (poke) -> bonus e fase 2 (arena).
  7. ultima vida perdida -> fim de jogo.
  8. fogo do joystick comeca: baixo/cima troca de balcao e o
     fogo enche/solta servindo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "tapper"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/tapper-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_bartender_row", "_score", "_level", "_lives",
             "_game_state", "_served_total", "_served_level",
             "_quota", "_caught_count", "_tips_collected",
             "_losses", "_filling", "_tip_active", "_tip_row",
             "_tip_x", "_tip_timer", "_spawn_timer",
             "_cust_state", "_cust_x", "_cust_row",
             "_mug_state", "_mug_x", "_mug_row",
             "_control_joystick_mode", "_ticks", "_frame_no"):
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

    def poke(self, name, value, idx=0):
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


class SnapBytes:
    def __init__(self, data):
        self.data = data

    def pixel(self, x, y):
        b = self.data[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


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
    sim.run(3)   # titulo leva ~2,3 s para desenhar
    sim.press(5, 0x02, 0.6)             # M comeca (teclado)
    sim.run(0.5)
    return sim


def start_keyboard():
    sim = Sim()
    sim.run(3)   # titulo leva um tempo para desenhar
    sim.press(5, 0x02, 0.6)             # M comeca (teclado)
    sim.run(0.5)
    return sim


def calm(sim, keep_row=1, keep_x=50):
    """Clientes longe da ponta e sem novos durante o cenario.
    keep_x=None nao mexe no cliente do balcao mantido."""
    sim.poke("_spawn_timer", 10000)
    for i in range(12):
        if sim.var("_cust_state", i):
            if sim.var("_cust_row", i) == keep_row:
                if keep_x is not None:
                    sim.poke("_cust_x", keep_x, i)
            else:
                sim.poke("_cust_x", 10, i)


def fill_and_release(sim, line=5, mask=0x02):
    sim.pressed[line] = mask            # segura: enche
    sim.run(0.6)
    sim.pressed[line] = 0               # solta: desliza
    sim.run(0.2)


# ---------- cenario 1: titulo, M comeca, balcoes, servir/aparar
sim = Sim()
sim.run(3)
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
check("tela de titulo desenhada (parede azul + balcoes amarelos)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 1000,
      str(sim.colors()))
best = (-1, None)
for _ in range(40):     # melhor quadro (texto piscante inteiro)
    sim.run(0.03)
    snap = SnapBytes(bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    yellow = sum(1 for y in range(184, 192) for x in range(78, 104)
                 if snap.pixel(x, y) == 1)
    if yellow > best[0]:
        best = (yellow, snap)
save_images(best[1], "/tmp/tapper-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02, 0.6)                 # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: fase 1, 3 vidas, balcao 2",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_lives") == 3
      and sim.var("_bartender_row") == 1
      and sim.var("_game_state") == 1
      and sim.varu("_score") == 0,
      "fase=%d vidas=%d balcao=%d" % (sim.var("_level"),
      sim.var("_lives"), sim.var("_bartender_row")))
check("bar CG6 desenhado (azul + amarelo + verde + vermelho)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 1000
      and sim.colors()[0] > 500 and sim.colors()[3] > 200,
      str(sim.colors()))
calm(sim)
sim.press(1, 0x04, 0.6)                 # Q sobe de balcao
check("Q sobe para o balcao 1", sim.var("_bartender_row") == 0,
      "balcao=%d" % sim.var("_bartender_row"))
sim.press(1, 0x01, 0.6)                 # A desce de balcao
check("A desce para o balcao 2", sim.var("_bartender_row") == 1,
      "balcao=%d" % sim.var("_bartender_row"))
calm(sim, keep_row=1, keep_x=50)
fill_and_release(sim)                   # enche e solta (M)
sim.run(2.5)
check("caneca cheia desliza e serve o cliente (+50)",
      sim.var("_served_total") >= 1 and sim.varu("_score") >= 50,
      "servidos=%d pontos=%d" % (sim.var("_served_total"),
      sim.varu("_score")))
calm(sim, keep_row=1, keep_x=None)
for _ in range(14):                     # bebe e devolve a vazia
    sim.run(0.5)
    if sim.var("_caught_count") >= 1:
        break
check("caneca vazia volta e e aparada, sem perder vida",
      sim.var("_caught_count") >= 1 and sim.var("_lives") == 3,
      "aparadas=%d vidas=%d" % (sim.var("_caught_count"),
      sim.var("_lives")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: clientes nos 4 balcoes, caneca deslizando, gorjeta
simP = start_keyboard()
calm(simP)
for i, x in enumerate((52, 30, 66, 44)):
    simP.poke("_cust_x", x, i)
simP.poke("_mug_state", 1, 0)
simP.poke("_mug_row", 2, 0)
simP.poke("_mug_x", 84, 0)
simP.poke("_tip_active", 1)
simP.poke("_tip_row", 3)
simP.poke("_tip_x", 70)
simP.poke("_tip_timer", 300)
best = (0, None)
for _ in range(6):      # quadro completo: amostra na virada do
    f0 = simP.var("_frame_no")   # frame_no (antes de apagar)
    for _ in range(200):
        simP.run(0.01)
        if simP.var("_frame_no") != f0:
            break
    red = simP.colors()[3]
    if red > best[0]:
        best = (red, SnapBytes(bytes(simP.m.memory[0x8000:0x8000 + 6144])))
save_images(best[1], PPM)
print("preview.png atualizado")

# ---------- cenario 2: caneca vazia nao aparada perde vida
sim2 = start_keyboard()
calm(sim2)
sim2.poke("_mug_state", 2, 0)           # vazia voltando no balcao 4
sim2.poke("_mug_row", 3, 0)
sim2.poke("_mug_x", 90, 0)
sim2.run(6.0)                           # cai + banner + retoma
check("caneca vazia sem aparar perde uma vida e retoma",
      sim2.var("_lives") == 2 and sim2.var("_losses") == 1
      and sim2.var("_game_state") == 1,
      "vidas=%d perdas=%d estado=%d" % (sim2.var("_lives"),
      sim2.var("_losses"), sim2.var("_game_state")))

# ---------- cenario 3: cliente chega a ponta perde vida
sim3 = start_keyboard()
calm(sim3)
sim3.poke("_cust_x", 93, 0)             # cliente do balcao 1 na ponta
sim3.run(6.0)
check("cliente na ponta do balcao perde uma vida",
      sim3.var("_lives") == 2 and sim3.var("_losses") == 1,
      "vidas=%d perdas=%d" % (sim3.var("_lives"), sim3.var("_losses")))

# ---------- cenario 4: encher para balcao vazio perde vida
sim4 = start_keyboard()
calm(sim4)
for i in range(12):
    if sim4.var("_cust_state", i) and sim4.var("_cust_row", i) == 1:
        sim4.poke("_cust_state", 0, i)  # balcao do garcom vazio
fill_and_release(sim4)
sim4.run(7.0)                           # desliza, cai, banner, retoma
check("encher para balcao vazio: caneca cai e perde vida",
      sim4.var("_lives") == 2 and sim4.var("_losses") == 1
      and sim4.var("_served_total") == 0,
      "vidas=%d perdas=%d servidos=%d" % (sim4.var("_lives"),
      sim4.var("_losses"), sim4.var("_served_total")))

# ---------- cenario 5: gorjeta apanhada com esquerda
sim5 = start_keyboard()
calm(sim5)
sim5.poke("_tip_active", 1)
sim5.poke("_tip_row", 1)                # no balcao do garcom
sim5.poke("_tip_x", 70)
sim5.poke("_tip_timer", 300)
sim5.press(7, 0x02, 0.6)                # O (esquerda) apanha
check("esquerda apanha a gorjeta (+1500)",
      sim5.var("_tips_collected") == 1
      and sim5.varu("_score") >= 1500,
      "gorjetas=%d pontos=%d" % (sim5.var("_tips_collected"),
      sim5.varu("_score")))

# ---------- cenario 6: meta cumprida avanca de fase
sim6 = start_keyboard()
calm(sim6, keep_row=1, keep_x=50)
sim6.poke("_served_level", sim6.var("_quota") - 1)
fill_and_release(sim6)
sim6.run(3.0)                           # serve e entra no banner
calm(sim6, keep_row=1, keep_x=None)
sim6.press(5, 0x02, 0.6)                # M pula o banner
sim6.run(2.0)
check("meta cumprida: bonus e fase 2 (arena)",
      sim6.var("_level") == 2 and sim6.var("_game_state") == 1
      and sim6.varu("_score") >= 550,
      "fase=%d pontos=%d estado=%d" % (sim6.var("_level"),
      sim6.varu("_score"), sim6.var("_game_state")))

# ---------- cenario 7: ultima vida -> fim de jogo
sim7 = start_keyboard()
calm(sim7)
sim7.poke("_lives", 1)
sim7.poke("_cust_x", 93, 0)
sim7.run(6.0)
check("perder a ultima vida encerra a partida (fim de jogo)",
      sim7.var("_game_state") == 3 and sim7.var("_lives") == 0,
      "estado=%d vidas=%d" % (sim7.var("_game_state"),
      sim7.var("_lives")))

# ---------- cenario 8: fogo do joystick comeca (modo joystick)
sim8 = Sim()
sim8.run(3)
sim8.press(1, 0x20, 0.6)                # fogo / tecla 9
sim8.run(0.5)
check("fogo comeca no modo joystick",
      sim8.var("_control_joystick_mode") == 1
      and sim8.var("_level") == 1
      and sim8.var("_game_state") == 1
      and sim8.var("_bartender_row") == 1)
calm(sim8)
sim8.press(1, 0x04, 0.6)                # joystick baixo (bit Q)
check("joystick baixo desce de balcao no modo joystick",
      sim8.var("_bartender_row") == 2,
      "balcao=%d" % sim8.var("_bartender_row"))
sim8.press(1, 0x02, 0.6)                # joystick cima (bit I)
check("joystick cima sobe de balcao",
      sim8.var("_bartender_row") == 1,
      "balcao=%d" % sim8.var("_bartender_row"))
calm(sim8, keep_row=1, keep_x=50)
fill_and_release(sim8, line=1, mask=0x20)   # fogo enche/solta
sim8.run(2.5)
check("fogo do joystick enche, solta e serve o cliente",
      sim8.var("_served_total") >= 1,
      "servidos=%d pontos=%d" % (sim8.var("_served_total"),
      sim8.varu("_score")))
check("nao travou (halted=False)", not sim8.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

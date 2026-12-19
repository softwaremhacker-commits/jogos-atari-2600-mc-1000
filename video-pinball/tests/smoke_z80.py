#!/usr/bin/env python3
"""Smoke test do binario do VIDEO PINBALL num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m). Posicoes da bola
em ponto fixo 1/16 px (ball_x[0] no simbolo, ball_x[1] em +2;
ball_on e unsigned char[2]).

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
  1. titulo -> M comeca (teclado): bola no lancador, segurar M
     carrega, soltar lanca ao topo; flipper rebate; bumper
     pontua; spinner gira e pontua; alvo acende letra; quinta
     letra sobe multiplicador e acende o especial; canaleta de
     entrada encarece o spinner; dreno paga bonus x2 e serve a
     bola 2; drenar pela canaleta com especial da bola extra;
     3 empurroes (Q) = TILT; fim de jogo e volta ao titulo.
  2. fogo do joystick comeca (modo joystick): esquerda/direita
     acionam os flippers, fogo carrega e lanca, cima empurra.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "video"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/video-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_ball_x", "_ball_y", "_ball_vx", "_ball_vy", "_ball_on",
             "_score", "_ball_no", "_balls_left", "_phase",
             "_multiplier", "_bonus_pool", "_logo_mask",
             "_special_lit", "_spinner_value", "_spinner_spin",
             "_bumper_hits", "_logo_hits", "_launches", "_drains",
             "_spinner_hits", "_inlane_hits", "_specials",
             "_extra_balls", "_tilt", "_nudges", "_flipper_hits",
             "_flip_l", "_flip_r", "_launch_power",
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

    def hold(self, line, mask, sec, sample=None):
        self.pressed[line] = mask
        self.run(sec, sample=sample)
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

    def poke_ball(self, b, x, y, vx, vy):
        self.poke("_ball_x", x << 4, b)
        self.poke("_ball_y", y << 4, b)
        self.poke("_ball_vx", vx, b)
        self.poke("_ball_vy", vy, b)
        self.m.memory[symbols["_ball_on"] + b] = 1

    def ball_px(self, b=0):
        return self.var("_ball_x", b) >> 4, self.var("_ball_y", b) >> 4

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


# ---------- cenario 1: titulo, teclado, mesa completa
sim = Sim()
sim.run(5)  # desenho do titulo
check("video CG6 (porta 0x80=0x98)", sim.video_mode == 0x98,
      hex(sim.video_mode or 0))
check("reg7 configurado no titulo (IOA saida, IOB entrada)",
      (sim.ay_regs[7] & 0xC0) == 0x40, hex(sim.ay_regs[7]))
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
check("titulo desenhado (mesa azul, paredes amarelas, vermelho)",
      sim.colors()[2] > 12000 and sim.colors()[1] > 500
      and sim.colors()[3] > 300 and sim.colors()[0] > 100,
      str(sim.colors()))
save_images(sim, "/tmp/video-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(3.5)                            # desenho da mesa
check("M comeca no teclado: bola 1 no lancador",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_phase") == 0 and sim.var("_ball_no") == 1
      and sim.ball_px() == (110, 172),
      "fase=%d bola=%s" % (sim.var("_phase"), sim.ball_px()))
sim.pressed[5] = 0x02                   # segurar M carrega
for _ in range(30):
    if sim.var("_launch_power") >= 60:
        break
    sim.run(0.2)
power = sim.var("_launch_power")
check("segurar M carrega a forca do lancador", power >= 50,
      "forca=%d" % power)
sim.pressed[5] = 0                      # soltar lanca
min_y = [999]
sim.run(2.0, sample=lambda s: min_y.__setitem__(
    0, min(min_y[0], s.ball_px()[1])))
check("soltar lanca: bola sobe ao topo da mesa",
      sim.var("_launches") == 1 and sim.var("_phase") == 1
      and min_y[0] < 60,
      "lancamentos=%d y_min=%d bola=%s" % (sim.var("_launches"),
      min_y[0], sim.ball_px()))

# flipper esquerdo rebate
sim.poke("_phase", 1)
sim.poke_ball(0, 46, 154, 0, 34)
hits0 = sim.var("_flipper_hits")
min_vy = [0]
sim.hold(7, 0x02, 1.2, sample=lambda s: min_vy.__setitem__(
    0, min(min_vy[0], s.var("_ball_vy"))))
check("O aciona o flipper e rebate a bola para cima",
      sim.var("_flip_l") == 3 and sim.var("_flipper_hits") > hits0
      and min_vy[0] < -60,
      "flip_l=%d rebatidas=%d vy_min=%d" % (sim.var("_flip_l"),
      sim.var("_flipper_hits"), min_vy[0]))
sim.run(1.2)
check("soltar O baixa o flipper", sim.var("_flip_l") == 0,
      "flip_l=%d" % sim.var("_flip_l"))
sim.hold(0, 0x04, 1.2)                  # P flipper direito
check("P aciona o flipper direito", sim.var("_flip_r") == 3,
      "flip_r=%d" % sim.var("_flip_r"))
sim.run(0.4)

# bumper pontua e chuta
sim.poke("_phase", 1)
sim.poke("_special_lit", 0)
sim.poke_ball(0, 38, 64, 0, -44)
score0 = sim.varu("_score")
sim.run(0.8)
check("bumper chuta a bola e pontua 100",
      sim.var("_bumper_hits") >= 1 and sim.varu("_score") >= score0 + 100,
      "bumpers=%d pontos=%d" % (sim.var("_bumper_hits"),
      sim.varu("_score")))

# spinner gira e pontua aos poucos
sim.poke("_phase", 1)
sim.poke("_spinner_value", 100)
sim.poke("_spinner_spin", 0)
sim.poke_ball(0, 14, 42, 0, 52)
score0 = sim.varu("_score")
for _ in range(16):
    if sim.varu("_score") > score0:
        break
    sim.run(0.25)
check("spinner gira na orbita e pontua",
      sim.var("_spinner_hits") >= 1
      and sim.varu("_score") > score0,
      "spinners=%d giros=%d pontos %d->%d" % (
      sim.var("_spinner_hits"), sim.var("_spinner_spin"),
      score0, sim.varu("_score")))

# alvo acende a letra do meio (A de ATARI, bit 2)
sim.poke("_phase", 1)
sim.poke("_logo_mask", 0)
sim.poke_ball(0, 55, 114, 0, -52)
sim.run(0.8)
check("alvo acende a letra A central",
      sim.var("_logo_mask") & 4 and sim.var("_logo_hits") >= 1,
      "letras=%d acertos=%d" % (sim.var("_logo_mask"),
      sim.var("_logo_hits")))

# quinta letra: multiplicador sobe e especial acende
sim.poke("_phase", 1)
sim.poke("_logo_mask", 15)
sim.poke("_multiplier", 1)
sim.poke("_special_lit", 0)
sim.poke_ball(0, 83, 120, 0, -52)
sim.run(0.8)
check("completar A-T-A-R-I sobe multiplicador e acende especial",
      sim.var("_multiplier") == 2 and sim.var("_special_lit") == 1
      and sim.var("_logo_mask") == 0,
      "mult=%d especial=%d letras=%d" % (sim.var("_multiplier"),
      sim.var("_special_lit"), sim.var("_logo_mask")))

# canaleta de entrada encarece o spinner
sim.poke("_phase", 1)
sim.poke("_spinner_value", 100)
inlane0 = sim.var("_inlane_hits")
for _ in range(8):
    if sim.var("_inlane_hits") > inlane0:
        break
    sim.poke("_phase", 1)
    sim.poke_ball(0, 24, 140, 0, 34)
    sim.run(0.4)
check("canaleta de entrada pontua e encarece o spinner",
      sim.var("_inlane_hits") > inlane0 and sim.var("_spinner_value") == 200,
      "inlanes=%d valor=%d" % (sim.var("_inlane_hits"),
      sim.var("_spinner_value")))

# previa de jogo: letras acesas, especial e bola entre bumpers
sim.poke("_score", 12300)
sim.poke("_bonus_pool", 350)
sim.poke("_multiplier", 3)
sim.poke("_logo_mask", 21)
sim.poke("_special_lit", 1)
sim.poke("_spinner_spin", 8)
for _ in range(140):                    # banner sai, HUD e lampadas
    sim.poke_ball(0, 55, 120, 0, -10)   # redesenham com os valores
    sim.run(0.05)
sim.poke("_spinner_spin", 8)
for _ in range(40):                     # espera um quadro com a
    sim.poke_ball(0, 55, 118, 10, 6)    # bola desenhada (nao no
    sim.run(0.05)                       # meio do apagar/redesenhar)
    greens = sum(1 for yy in range(112, 130) for xx in range(48, 64)
                 if sim.pixel(xx, yy) == 0)
    hud = sum(1 for yy in range(0, 8) for xx in range(28, 54)
              if sim.pixel(xx, yy) == 1)
    if greens > 12 and hud > 30:
        break
save_images(sim, PPM)
print("preview.png atualizado")
sim.poke("_multiplier", 2)
sim.poke("_special_lit", 0)
sim.poke("_spinner_spin", 0)

# drenar paga bonus x multiplicador e serve a bola 2
sim.poke("_bonus_pool", 200)
drains0 = sim.var("_drains")
score0 = sim.varu("_score")
sim.poke_ball(0, 55, 186, 0, 40)
for _ in range(40):
    if sim.var("_phase") == 0 and sim.var("_ball_no") == 2:
        break
    sim.run(0.25)
check("dreno paga bonus x2 e serve a bola 2",
      sim.var("_drains") > drains0 and sim.var("_ball_no") == 2
      and sim.var("_phase") == 0
      and sim.varu("_score") >= score0 + 400,
      "drenos=%d bola=%d pontos %d->%d" % (sim.var("_drains"),
      sim.var("_ball_no"), score0, sim.varu("_score")))

sim.run(3.5)                            # desenho da mesa da bola 2
# especial: drenar pela canaleta de saida da bola extra
sim.poke("_phase", 1)
sim.poke("_special_lit", 1)
extra0 = sim.var("_extra_balls")
sim.poke_ball(0, 14, 186, 0, 40)
for _ in range(40):
    if sim.var("_phase") == 0 and sim.var("_ball_no") == 3:
        break
    sim.run(0.25)
check("especial na canaleta de saida da bola extra",
      sim.var("_specials") == 1
      and sim.var("_extra_balls") == extra0 + 1
      and sim.var("_ball_no") == 3,
      "especiais=%d extras=%d bola=%d restantes=%d" % (
      sim.var("_specials"), sim.var("_extra_balls"),
      sim.var("_ball_no"), sim.var("_balls_left")))

sim.run(3.5)                            # desenho da mesa da bola 3
# tres empurroes = tilt
sim.poke("_bonus_pool", 300)
for _ in range(3):
    n0 = sim.var("_nudges")
    for _try in range(6):
        if sim.var("_nudges") > n0:
            break
        sim.poke("_phase", 1)
        sim.poke_ball(0, 55, 120, 0, 0)
        sim.press(1, 0x04, 0.4)         # Q empurrao (teclado)
check("tres empurroes (Q) causam TILT e perdem o bonus",
      sim.var("_tilt") == 1 and sim.var("_nudges") >= 3
      and sim.var("_bonus_pool") == 0,
      "tilt=%d empurroes=%d bonus=%d" % (sim.var("_tilt"),
      sim.var("_nudges"), sim.var("_bonus_pool")))

# fim de jogo: drenar alem da ultima bola
sim.poke("_ball_no", 9)
sim.poke("_tilt", 0)
sim.poke("_phase", 1)
sim.poke_ball(0, 55, 186, 0, 40)
sim.run(4)
check("fim de jogo desenhado (caixa verde sobre a mesa)",
      sim.pixel(14, 56) == 0 and sim.pixel(64, 60) == 2,
      str(sim.colors()))
sim.press(5, 0x02)                      # M volta ao titulo
sim.run(5)
check("fogo volta ao titulo (bola 1 de apresentacao)",
      sim.var("_ball_no") == 1 and sim.colors()[2] > 12000,
      "bola=%d" % sim.var("_ball_no"))
check("sem violacao de direcao do AY", sim.direction_violations == 0,
      str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: fogo do joystick comeca (modo joystick)
sim2 = Sim()
sim2.run(5)
sim2.press(1, 0x20)                     # fogo / tecla 9
sim2.run(3.5)
check("fogo comeca no modo joystick, bola no lancador",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_phase") == 0 and sim2.ball_px() == (110, 172))
sim2.hold(1, 0x08, 1.6)                 # joystick esquerda
check("joystick esquerda aciona o flipper esquerdo",
      sim2.var("_flip_l") == 3, "flip_l=%d" % sim2.var("_flip_l"))
sim2.run(0.4)
sim2.hold(1, 0x10, 1.6)                 # joystick direita
check("joystick direita aciona o flipper direito",
      sim2.var("_flip_r") == 3, "flip_r=%d" % sim2.var("_flip_r"))
sim2.run(0.4)
sim2.pressed[1] = 0x20                  # segurar fogo carrega
for _ in range(30):
    if sim2.var("_launch_power") >= 60:
        break
    sim2.run(0.2)
sim2.pressed[1] = 0                     # soltar lanca
sim2.run(1.0)
check("fogo do joystick carrega e lanca a bola",
      sim2.var("_launches") == 1 and sim2.var("_phase") == 1
      and sim2.ball_px()[1] < 150,
      "lancamentos=%d bola=%s" % (sim2.var("_launches"),
      sim2.ball_px()))
for _ in range(8):
    if sim2.var("_nudges") >= 1:
        break
    sim2.poke("_phase", 1)
    sim2.poke_ball(0, 55, 120, 0, 0)
    sim2.press(1, 0x02, 0.2)            # joystick cima = empurrao
check("joystick cima empurra a mesa (nudge)",
      sim2.var("_nudges") == 1, "empurroes=%d" % sim2.var("_nudges"))
check("nao travou (halted=False)", not sim2.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

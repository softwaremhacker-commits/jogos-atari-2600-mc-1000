#!/usr/bin/env python3
"""Smoke test do binario do SPACE SHUTTLE num emulador Z80 generico.

Carrega o binario em 0x0100, entra em 0x0200 (modo gaming/TLOAD
do z88dk), simula AY-3-8910 (reg7 comecando errado de proposito:
latch de linha so com IOA saida, leitura so com IOB entrada),
porta 0x80 e IRQ de 368 Hz; confere a VRAM CG6 (0x8000, 128x192)
e variaveis pelos enderecos do .map.

Matriz simulada (bits ativos em 0), letra = 0x40+linha+8*coluna:
  Y1: A=01 I/joy-cima=02 Q/joy-baixo=04 Y/joy-esq=08
      1/joy-dir=10 9/fogo=20
  E=Y5/01 B=Y2/01 C=Y3/01 H=Y0/02 G=Y7/01 R=Y2/04 F=Y6/01
  D=Y4/01 O=Y7/02 P=Y0/04 M=Y5/02 espaco=Y4/08

Cenarios (maquina fresca cada um; pokes encurtam as etapas
longas - subida/orbita/reentrada - sem pular as mecanicas):
  1. missao completa no teclado: titulo, dificuldade, B sem
     principal recusado, E+B decolagem, trem, acelerador Y/1,
     inclinacao Q/A, separacao dos auxiliares, MECO, OMS ate
     orbita, portas, braco, captura, fechar portas, retro,
     reentrada no corredor, trem/freio, toque, paraquedas,
     parada, avaliacao e volta ao titulo. Previa da orbita.
  2. joystick: fogo comeca, combos cima+fogo (principal),
     baixo+fogo (auxiliares), direita/esquerda+fogo
     (acelerador), tecla G vale, combos de portas/braco na
     orbita e retro no retorno.
  3. falha: combustivel esgotado na subida.
  4. pouso sem trem: falha no toque.
  5. reentrada: angulo baixo esquenta, corredor esfria;
     colisao com o satelite danifica o casco.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "space-shuttle"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/space-shuttle-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_phase", "_difficulty", "_score", "_mission_result",
             "_lose_reason", "_altitude", "_velocity", "_pitch",
             "_roll", "_throttle", "_fuel", "_oms_fuel", "_energy",
             "_heat", "_hull", "_main_on", "_booster_on",
             "_booster_sep", "_meco_done", "_doors_open", "_arm_out",
             "_docked", "_gear_down", "_brake_on", "_chute_out",
             "_oms_on", "_sat_dist", "_sat_dy", "_closing",
             "_land_alt", "_runway_left", "_lateral",
             "_touchdown_done", "_stages_done",
             "_control_joystick_mode", "_ticks"):
    if name not in symbols:
        print("SMOKE TEST: FALHOU (sem simbolo", name,
              "no .map; rode ./build.sh)")
        sys.exit(1)


class Sim:
    def __init__(self):
        self.m = z80.Z80Machine()
        self.m.set_memory_block(0x0100, open(BIN, "rb").read())
        self.m.set_memory_block(0x0038,
                                bytes([0xC3, 0x3B, 0x00, 0xED, 0x4D]))
        self.m.pc = 0x0200
        self.m.sp = 0x3FFF
        self.ay_reg = 0
        self.ay_regs = [0] * 16
        self.ay_regs[7] = 0xFF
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

    def run(self, sec):
        steps = int(sec * 368)
        for _ in range(steps):
            self.m.ticks_to_stop = 3579545 // 368
            self.m.run()
            self.m.on_handle_active_int()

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

    def poke(self, name, value):
        addr = symbols[name]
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


# teclas: (linha, mascara)
KEY = {
    "E": (5, 0x01), "B": (2, 0x01), "C": (3, 0x01), "H": (0, 0x02),
    "G": (7, 0x01), "R": (2, 0x04), "F": (6, 0x01), "D": (4, 0x01),
    "O": (7, 0x02), "P": (0, 0x04), "M": (5, 0x02),
    "Q": (1, 0x04), "A": (1, 0x01), "Y": (1, 0x08), "1": (1, 0x10),
    "FIRE": (1, 0x20),
}


def press_key(sim, key, sec=0.5):
    line, mask = KEY[key]
    sim.press(line, mask, sec)


def press_until(sim, key, cond, tries=6):
    for _ in range(tries):
        if cond(sim):
            return True
        press_key(sim, key, 0.6)
        sim.run(0.6)
    return cond(sim)


def start_keyboard():
    sim = Sim()
    sim.run(4)
    press_key(sim, "M", 0.6)
    sim.run(1.0)
    return sim


def wait_until(sim, cond, tries=12):
    for _ in range(tries):
        if cond(sim):
            return True
        sim.run(0.5)
    return cond(sim)


def liftoff(sim):
    press_until(sim, "E", lambda s: s.var("_main_on") == 1)
    press_until(sim, "B", lambda s: s.var("_booster_on") == 1)
    wait_until(sim, lambda s: s.var("_phase") == 1)


def to_orbit(sim):
    """Da subida (ja decolou) ate a orbita, com pokes de etapa."""
    press_until(sim, "G", lambda s: s.var("_gear_down") == 0)
    sim.poke("_altitude", 120)
    sim.poke("_pitch", 54)
    press_until(sim, "B", lambda s: s.var("_booster_sep") == 1)
    sim.poke("_altitude", 280)
    sim.poke("_velocity", 7300)
    sim.poke("_pitch", 10)
    press_until(sim, "E", lambda s: s.var("_meco_done") == 1)
    press_until(sim, "R", lambda s: s.var("_oms_on") == 1
                or s.var("_phase") == 2)
    wait_until(sim, lambda s: s.var("_phase") == 2)


def to_reentry(sim):
    to_orbit(sim)
    press_until(sim, "C", lambda s: s.var("_doors_open") == 1)
    press_until(sim, "H", lambda s: s.var("_arm_out") == 1)
    sim.poke("_sat_dist", 24)
    sim.poke("_sat_dy", 0)
    sim.poke("_closing", 1)
    press_until(sim, "H", lambda s: s.var("_docked") == 1)
    press_until(sim, "C", lambda s: s.var("_phase") == 3)
    sim.poke("_velocity", 6450)
    sim.poke("_pitch", 40)
    press_until(sim, "R", lambda s: s.var("_oms_on") == 1
                or s.var("_phase") == 4)
    wait_until(sim, lambda s: s.var("_phase") == 4)


def to_landing(sim):
    to_reentry(sim)
    sim.poke("_pitch", 40)
    sim.poke("_altitude", 20)
    sim.poke("_velocity", 700)
    sim.run(2.5)


# ---------- cenario 1: missao completa no teclado
sim = Sim()
sim.run(4)
check("video CG6 (porta 0x80=0x98)", sim.video_mode == 0x98,
      hex(sim.video_mode or 0))
check("reg7 configurado no titulo (IOA saida, IOB entrada)",
      (sim.ay_regs[7] & 0xC0) == 0x40, hex(sim.ay_regs[7]))
check("sem violacao de direcao do AY", sim.direction_violations == 0,
      str(sim.direction_violations))
check("linhas varridas Y0..Y7",
      {0xFE, 0xFD, 0xFB, 0xF7, 0xEF, 0xDF, 0xBF, 0x7F}
      <= sim.latches_seen,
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
check("titulo desenhado (fundo azul, onibus amarelo, Terra verde)",
      sim.colors()[2] > 12000 and sim.colors()[1] > 200
      and sim.colors()[0] > 500 and sim.colors()[3] > 20,
      str(sim.colors()))
save_images(sim, "/tmp/space-shuttle-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

check("dificuldade inicial 1 (TREINO)", sim.var("_difficulty") == 1)
press_key(sim, "P")
check("P sobe a dificuldade para 2", sim.var("_difficulty") == 2,
      str(sim.var("_difficulty")))
press_key(sim, "O")
check("O volta a dificuldade para 1", sim.var("_difficulty") == 1)

press_key(sim, "M", 0.6)                # M comeca (teclado)
sim.run(1.0)
check("M comeca na plataforma: trem baixado, combustivel cheio",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_phase") == 0 and sim.var("_gear_down") == 1
      and sim.var("_fuel") >= 990 and sim.var("_pitch") == 90
      and sim.var("_difficulty") == 1,
      "fase=%d comb=%d" % (sim.var("_phase"), sim.var("_fuel")))
press_key(sim, "B", 0.4)                # auxiliar sem principal
sim.run(0.5)
check("B sem motor principal e recusado",
      sim.var("_booster_on") == 0 and sim.var("_phase") == 0)
liftoff(sim)
check("E+B: decolagem para a subida, pontos da etapa",
      sim.var("_phase") == 1 and sim.var("_booster_on") == 1
      and sim.var("_score") >= 500 and sim.var("_altitude") >= 0,
      "fase=%d alt=%d pts=%d" % (sim.var("_phase"),
      sim.var("_altitude"), sim.var("_score")))
press_until(sim, "G", lambda s: s.var("_gear_down") == 0)
check("G recolhe o trem na subida", sim.var("_gear_down") == 0)
press_until(sim, "1", lambda s: s.var("_throttle") == 8)
check("tecla 1 aumenta o acelerador", sim.var("_throttle") == 8)
press_until(sim, "Y", lambda s: s.var("_throttle") == 7)
check("tecla Y reduz o acelerador", sim.var("_throttle") == 7)
pitch0 = sim.var("_pitch")
sim.hold(1, 0x04, 1.2)                  # Q inclinacao sobe
check("Q aumenta a inclinacao", sim.var("_pitch") > pitch0,
      "inc %d -> %d" % (pitch0, sim.var("_pitch")))
pitch0 = sim.var("_pitch")
sim.hold(1, 0x01, 1.2)                  # A inclinacao desce
check("A reduz a inclinacao", sim.var("_pitch") < pitch0,
      "inc %d -> %d" % (pitch0, sim.var("_pitch")))

sim.poke("_altitude", 120)
sim.poke("_pitch", 54)
press_until(sim, "B", lambda s: s.var("_booster_sep") == 1)
check("B separa os auxiliares na janela e pontua",
      sim.var("_booster_sep") == 1 and sim.var("_booster_on") == 0
      and sim.var("_score") >= 1000,
      "pts=%d" % sim.var("_score"))
sim.poke("_altitude", 280)
sim.poke("_velocity", 7300)
sim.poke("_pitch", 10)
press_until(sim, "E", lambda s: s.var("_meco_done") == 1)
check("E faz o corte principal (MECO)",
      sim.var("_meco_done") == 1 and sim.var("_main_on") == 0)
press_until(sim, "R", lambda s: s.var("_oms_on") == 1
            or s.var("_phase") == 2)
wait_until(sim, lambda s: s.var("_phase") == 2)
check("R queima OMS e entra em orbita",
      sim.var("_phase") == 2 and sim.var("_velocity") == 7800
      and sim.var("_altitude") == 300,
      "fase=%d vel=%d" % (sim.var("_phase"), sim.var("_velocity")))
press_until(sim, "H", lambda s: s.var("_arm_out") == 1, tries=2)
check("H sem portas abertas e recusado", sim.var("_arm_out") == 0)
press_until(sim, "C", lambda s: s.var("_doors_open") == 1)
check("C abre as portas do porao", sim.var("_doors_open") == 1)
press_until(sim, "H", lambda s: s.var("_arm_out") == 1)
check("H desdobra o braco", sim.var("_arm_out") == 1)
sim.poke("_sat_dist", 320)
sim.poke("_sat_dy", 6)
sim.poke("_closing", 2)
for _ in range(30):                     # quadro completo do painel
    sim.run(0.1)
    prompt_px = sum(1 for yy in range(166, 190)
                    for xx in range(128) if sim.pixel(xx, yy) == 1)
    ship_px = sum(1 for yy in range(35, 95)
                  for xx in range(128) if sim.pixel(xx, yy) == 1)
    if prompt_px > 60 and ship_px > 200:
        break
save_images(sim, PPM)
print("preview.png atualizado")
check("satelite em cena na orbita (painel + Terra)",
      sim.colors()[0] > 500 and sim.colors()[1] > 200,
      str(sim.colors()))
press_until(sim, "P", lambda s: s.var("_closing") >= 3)
check("P aumenta a aproximacao (RCS)", sim.var("_closing") >= 3,
      str(sim.var("_closing")))
press_until(sim, "O", lambda s: s.var("_closing") <= 2)
check("O reduz a aproximacao (RCS)", sim.var("_closing") <= 2)
sim.poke("_sat_dist", 24)
sim.poke("_sat_dy", 0)
sim.poke("_closing", 1)
score0 = sim.var("_score")
press_until(sim, "H", lambda s: s.var("_docked") == 1)
check("H captura o satelite na janela e pontua",
      sim.var("_docked") == 1 and sim.var("_sat_dist") == 0
      and sim.var("_score") >= score0 + 2000,
      "pts %d -> %d" % (score0, sim.var("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.var("_score") >> 7),
      "MC_SCOREA=%d pts=%d" % (sim.m.memory[0x0123],
      sim.var("_score")))
press_until(sim, "C", lambda s: s.var("_phase") == 3)
check("C fecha as portas e inicia o retorno",
      sim.var("_phase") == 3 and sim.var("_doors_open") == 0,
      "fase=%d" % sim.var("_phase"))
sim.poke("_velocity", 6450)
sim.poke("_pitch", 40)
press_until(sim, "R", lambda s: s.var("_oms_on") == 1
            or s.var("_phase") == 4)
wait_until(sim, lambda s: s.var("_phase") == 4)
check("R queima retro e entra na reentrada",
      sim.var("_phase") == 4 and sim.var("_altitude") <= 160,
      "fase=%d alt=%d vel=%d" % (sim.var("_phase"),
      sim.var("_altitude"), sim.var("_velocity")))
sim.poke("_pitch", 40)
sim.poke("_altitude", 20)
sim.poke("_velocity", 700)
sim.run(2.5)
check("reentrada no corredor chega a aproximacao",
      sim.var("_phase") == 5 and sim.var("_land_alt") <= 900,
      "fase=%d alt_pouso=%d vel=%d" % (sim.var("_phase"),
      sim.var("_land_alt"), sim.var("_velocity")))
press_until(sim, "G", lambda s: s.var("_gear_down") == 1)
check("G baixa o trem para o pouso", sim.var("_gear_down") == 1)
press_until(sim, "F", lambda s: s.var("_brake_on") == 1)
check("F liga o freio aerodinamico", sim.var("_brake_on") == 1)
sim.poke("_land_alt", 6)
sim.poke("_velocity", 95)
sim.poke("_lateral", 0)
sim.poke("_pitch", 10)
sim.run(1.5)
check("toque suave na pista com trem baixado",
      sim.var("_touchdown_done") == 1
      and sim.var("_mission_result") == 0,
      "vel=%d pista=%d" % (sim.var("_velocity"),
      sim.var("_runway_left")))
press_until(sim, "D", lambda s: s.var("_chute_out") == 1)
check("D abre o paraquedas na rolagem", sim.var("_chute_out") == 1)
sim.run(4.0)
check("para na pista: missao cumprida com avaliacao",
      sim.var("_mission_result") == 1 and sim.var("_phase") == 6
      and sim.var("_score") > 6000 and sim.var("_stages_done") >= 10,
      "resultado=%d pts=%d etapas=%d" % (sim.var("_mission_result"),
      sim.var("_score"), sim.var("_stages_done")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
sim.run(2.0)
press_key(sim, "M", 0.4)
sim.run(2.0)
check("fogo volta ao titulo apos a avaliacao",
      sim.colors()[2] > 12000 and sim.var("_difficulty") == 1,
      str(sim.colors()))

# ---------- cenario 2: joystick e combos
sim2 = Sim()
sim2.run(4)
press_key(sim2, "FIRE", 0.6)
sim2.run(1.0)
check("fogo comeca no modo joystick, na plataforma",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var("_phase") == 0)


def joy_combo(sim, dir_mask, cond, tries=6):
    for _ in range(tries):
        if cond(sim):
            return True
        sim.pressed[1] = dir_mask
        sim.run(0.4)
        sim.pressed[1] = dir_mask | 0x20
        sim.run(0.6)
        sim.pressed[1] = 0
        sim.run(0.4)
    return cond(sim)


joy_combo(sim2, 0x02, lambda s: s.var("_main_on") == 1)
check("cima+fogo liga o motor principal (joystick)",
      sim2.var("_main_on") == 1)
joy_combo(sim2, 0x04, lambda s: s.var("_booster_on") == 1)
sim2.run(2.5)
check("baixo+fogo ignica auxiliares e decola (joystick)",
      sim2.var("_phase") == 1)
thr0 = sim2.var("_throttle")
joy_combo(sim2, 0x10, lambda s: s.var("_throttle") != thr0)
check("direita+fogo aumenta o acelerador (joystick)",
      sim2.var("_throttle") == thr0 + 1,
      "acel %d -> %d" % (thr0, sim2.var("_throttle")))
joy_combo(sim2, 0x08, lambda s: s.var("_throttle") == thr0)
check("esquerda+fogo reduz o acelerador (joystick)",
      sim2.var("_throttle") == thr0)
press_until(sim2, "G", lambda s: s.var("_gear_down") == 0)
check("tecla G tambem vale no modo joystick",
      sim2.var("_gear_down") == 0)
# sobe ate a orbita pelas teclas e testa combos de orbita/retorno
sim2.poke("_altitude", 120)
sim2.poke("_pitch", 54)
press_until(sim2, "B", lambda s: s.var("_booster_sep") == 1)
sim2.poke("_altitude", 280)
sim2.poke("_velocity", 7300)
sim2.poke("_pitch", 10)
press_until(sim2, "E", lambda s: s.var("_meco_done") == 1)
press_until(sim2, "R", lambda s: s.var("_oms_on") == 1
            or s.var("_phase") == 2)
wait_until(sim2, lambda s: s.var("_phase") == 2)
check("joystick chega a orbita", sim2.var("_phase") == 2)
joy_combo(sim2, 0x08, lambda s: s.var("_doors_open") == 1)
check("esquerda+fogo abre as portas (joystick)",
      sim2.var("_doors_open") == 1)
joy_combo(sim2, 0x10, lambda s: s.var("_arm_out") == 1)
check("direita+fogo desdobra o braco (joystick)",
      sim2.var("_arm_out") == 1)
sim2.poke("_sat_dist", 24)
sim2.poke("_sat_dy", 0)
sim2.poke("_closing", 1)
press_until(sim2, "H", lambda s: s.var("_docked") == 1)
press_until(sim2, "C", lambda s: s.var("_phase") == 3)
sim2.poke("_velocity", 6450)
sim2.poke("_pitch", 40)
joy_combo(sim2, 0x02, lambda s: s.var("_phase") == 4)
check("cima+fogo faz a queima retro (joystick)",
      sim2.var("_phase") == 4)
check("nao travou (halted=False)", not sim2.m.halted)

# ---------- cenario 3: sem combustivel na subida
sim3 = start_keyboard()
liftoff(sim3)
sim3.poke("_fuel", 0)
sim3.poke("_altitude", 10)
sim3.run(2.0)
check("combustivel esgotado na subida: falha",
      sim3.var("_mission_result") == 2
      and sim3.var("_lose_reason") == 1
      and sim3.var("_phase") == 6,
      "resultado=%d motivo=%d" % (sim3.var("_mission_result"),
      sim3.var("_lose_reason")))

# ---------- cenario 4: pouso sem trem
sim4 = start_keyboard()
liftoff(sim4)
to_landing(sim4)
check("cenario 4 chega a aproximacao", sim4.var("_phase") == 5)
sim4.poke("_gear_down", 0)
sim4.poke("_land_alt", 4)
sim4.poke("_velocity", 95)
sim4.poke("_lateral", 0)
sim4.poke("_pitch", 10)
sim4.run(2.0)
check("toque sem trem: falha",
      sim4.var("_mission_result") == 2
      and sim4.var("_lose_reason") == 5,
      "resultado=%d motivo=%d" % (sim4.var("_mission_result"),
      sim4.var("_lose_reason")))

# ---------- cenario 5: calor da reentrada e colisao
sim5 = start_keyboard()
liftoff(sim5)
to_orbit(sim5)
press_until(sim5, "C", lambda s: s.var("_doors_open") == 1)
press_until(sim5, "H", lambda s: s.var("_arm_out") == 1)
hull0 = sim5.var("_hull")
sim5.poke("_sat_dist", 5)
sim5.poke("_closing", 8)
sim5.poke("_sat_dy", 20)
sim5.run(2.0)
check("colisao com o satelite danifica o casco e afasta",
      sim5.var("_hull") < hull0 and sim5.var("_sat_dist") >= 40,
      "casco %d -> %d dist=%d" % (hull0, sim5.var("_hull"),
      sim5.var("_sat_dist")))

sim6 = start_keyboard()
liftoff(sim6)
to_reentry(sim6)
check("cenario 6 chega a reentrada", sim6.var("_phase") == 4)
sim6.poke("_pitch", 8)
sim6.poke("_heat", 30)
sim6.poke("_altitude", 150)
sim6.run(3.0)
check("angulo baixo na reentrada esquenta rapido",
      sim6.var("_heat") > 38, "calor=%d" % sim6.var("_heat"))
sim6.poke("_pitch", 40)
sim6.poke("_heat", 85)
sim6.poke("_altitude", 140)
sim6.run(3.0)
check("corredor de reentrada estabiliza o calor",
      sim6.var("_heat") <= 86, "calor=%d" % sim6.var("_heat"))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

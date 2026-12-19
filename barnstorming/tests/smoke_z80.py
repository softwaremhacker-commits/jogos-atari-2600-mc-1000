#!/usr/bin/env python3
"""Smoke test do binario do BARNSTORMING num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis do jogo sao lidas da
memoria pelos enderecos do .map do build (-m). obs_y/type/state e
barn_state sao bytes; barn_wx/obs_wx sao ints.

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF (IOA entrada, IOB saida): o latch de
linha (reg 14) so e aceito com IOA saida e a leitura da matriz
(reg 15) so devolve dados com IOB entrada. Se o jogo nao
reescrever o reg7 a cada varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02
  Y7 (0x7F): O=02    Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): acelerar/frear, subir/descer,
     esperar a porta abrir e atravessar o celeiro; previa.
  2. porta fechada: bate no celeiro, ricocheteia e nao conta.
  3. passar por cima do celeiro conta como perdido.
  4. moinho, passaros e balao derrubam a velocidade.
  5. fim do percurso: tempo, recorde e percurso 2 (15 celeiros).
  6. fogo do joystick comeca (modo joystick): acelerar e altitude.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "barnstorming"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/barnstorming-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_course_no", "_barns_total",
             "_barns_passed", "_barns_seen", "_barn_crashes",
             "_crashes", "_windmill_hits", "_bird_hits",
             "_balloon_hits", "_finished_courses", "_plane_wx",
             "_plane_y", "_speed16", "_cam_x", "_finish_wx",
             "_next_door_open", "_invuln", "_elapsed", "_last_time",
             "_best_time", "_barn_wx", "_obs_wx", "_barn_state",
             "_obs_y", "_obs_type", "_obs_state",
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

    def var(self, name, idx=0):
        addr = symbols[name] + idx * 2
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def varu(self, name, idx=0):
        addr = symbols[name] + idx * 2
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
    return sim


def wait_door(sim, want_open):
    """Freia (O) ate a porta do proximo celeiro abrir/fechar de
    novo (transicao), para ter a duracao inteira pela frente."""
    sim.pressed[7] = 0x02               # O freia/espera
    for _ in range(160):
        if sim.var("_next_door_open") == (0 if want_open else 1):
            break
        sim.run(0.1)
    for _ in range(160):
        if sim.var("_next_door_open") == (1 if want_open else 0):
            break
        sim.run(0.1)
    sim.pressed[7] = 0
    return sim.var("_next_door_open") == (1 if want_open else 0)


def find_obstacle(sim, otype):
    for i in range(48):
        if sim.var_b("_obs_state", i) == 1 and \
                sim.var_b("_obs_type", i) == otype:
            return i
    return -1


# ---------- cenario 1: titulo, M comeca, voar e atravessar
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
check("titulo desenhado (ceu azul, campo verde, celeiro vermelho)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 2500
      and sim.colors()[3] > 800 and sim.var("_game_state") == 0,
      str(sim.colors()))
save_images(sim, "/tmp/barnstorming-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: percurso 1, 10 celeiros",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1 and sim.var("_course_no") == 1
      and sim.var("_barns_total") == 10,
      "percurso=%d celeiros=%d" % (sim.var("_course_no"),
                                   sim.var("_barns_total")))
wx0, cam0 = sim.var("_plane_wx"), sim.var("_cam_x")
sim.hold(0, 0x04, 1.2)                  # P acelera
check("P acelera e o mundo rola (camera anda)",
      sim.var("_speed16") >= 48 and sim.var("_plane_wx") > wx0 + 30
      and sim.var("_cam_x") > cam0 + 30,
      "vel=%d wx %d -> %d cam %d -> %d" % (
          sim.var("_speed16"), wx0, sim.var("_plane_wx"),
          cam0, sim.var("_cam_x")))
sim.hold(7, 0x02, 1.5)                  # O freia
check("O freia ate quase parar", sim.var("_speed16") <= 4,
      "vel=%d" % sim.var("_speed16"))
y0 = sim.var("_plane_y")
sim.hold(1, 0x04, 0.6)                  # Q sobe (modo teclado)
check("Q sobe no modo teclado", sim.var("_plane_y") < y0 - 15,
      "y %d -> %d" % (y0, sim.var("_plane_y")))
y0 = sim.var("_plane_y")
sim.hold(1, 0x01, 0.9)                  # A desce
check("A desce", sim.var("_plane_y") > y0 + 15,
      "y %d -> %d" % (y0, sim.var("_plane_y")))
check("motor do biplano soando no canal B do AY",
      sim.ay_regs[9] == 4, "volB=%d" % sim.ay_regs[9])
# estaciona antes do primeiro celeiro, espera a porta abrir
barn0 = sim.var("_barn_wx", 0)
sim.poke("_plane_wx", barn0 - 50)
sim.poke("_plane_y", 130)
sim.poke("_invuln", 9999)
opened = wait_door(sim, True)
check("porta do celeiro abre no relogio do percurso", opened)
sim.poke("_plane_wx", barn0 - 50)
sim.poke("_plane_y", 130)
sim.poke("_invuln", 9999)
# previa: balao e passaros na cena, celeiro de porta aberta
sim.poke("_obs_wx", barn0 - 6, 0)
sim.poke_b("_obs_type", 2, 0)
sim.poke_b("_obs_y", 36, 0)
sim.poke_b("_obs_state", 1, 0)
sim.poke("_obs_wx", barn0 - 78, 1)
sim.poke_b("_obs_type", 1, 1)
sim.poke_b("_obs_y", 58, 1)
sim.poke_b("_obs_state", 1, 1)
sim.poke("_invuln", 10)                 # sem piscar na previa
# captura durante o frame_wait: quadro completo, nao o meio do
# apagar/desenhar. Amostra o PC dentro do slice (no fim do slice
# ele e sempre o vetor de interrupcao) e segura o freio.
fw = symbols.get("_frame_wait", 0)
sim.pressed[7] = 0x02                   # O freia/espera
acc = 0
for _ in range(40000):
    sim.m.ticks_to_stop = 1500
    sim.m.run()
    acc += 1500
    if acc >= 3579545 // 368:
        acc -= 3579545 // 368
        sim.m.on_handle_active_int()
        continue
    if fw and fw <= sim.m.pc < fw + 96:
        break
sim.pressed[7] = 0
save_images(sim, PPM)
sim.poke("_invuln", 9999)
sim.hold(0, 0x04, 2.5)                  # P atravessa a porta
check("atravessa o celeiro pela porta aberta e conta",
      sim.var("_barns_passed") >= 1 and sim.var("_barns_seen") >= 1
      and sim.var_b("_barn_state", 0) == 1,
      "atravessados=%d vistos=%d" % (sim.var("_barns_passed"),
                                     sim.var("_barns_seen")))
check("placar espelhado no modo de jogo (MC_SCOREA/B)",
      mem[0x123] == sim.var("_barns_passed")
      and mem[0x124] == sim.var("_course_no"),
      "MC_SCOREA=%d MC_SCOREB=%d" % (mem[0x123], mem[0x124]))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: porta fechada bate e ricocheteia
sim2 = start_keyboard()
barn0 = sim2.var("_barn_wx", 0)
sim2.poke("_plane_wx", barn0 - 45)
sim2.poke("_plane_y", 130)
sim2.poke("_invuln", 9999)
closed = wait_door(sim2, False)
sim2.poke("_plane_wx", barn0 - 45)
sim2.poke("_plane_y", 130)
sim2.hold(0, 0x04, 2.0)
check("porta fechada: bate, nao conta e perde velocidade",
      closed and sim2.var("_barn_crashes") >= 1
      and sim2.var("_barns_passed") == 0
      and sim2.var_b("_barn_state", 0) == 0,
      "batidas=%d atravessados=%d vel=%d" % (
          sim2.var("_barn_crashes"), sim2.var("_barns_passed"),
          sim2.var("_speed16")))

# ---------- cenario 3: por cima do celeiro = perdido
sim3 = start_keyboard()
barn0 = sim3.var("_barn_wx", 0)
sim3.poke("_plane_wx", barn0 - 60)
sim3.poke("_plane_y", 40)
sim3.poke("_invuln", 9999)
sim3.hold(0, 0x04, 2.0)
check("passar por cima conta como celeiro perdido",
      sim3.var("_barns_seen") >= 1 and sim3.var("_barns_passed") == 0
      and sim3.var_b("_barn_state", 0) == 2,
      "vistos=%d atravessados=%d" % (sim3.var("_barns_seen"),
                                     sim3.var("_barns_passed")))

# ---------- cenario 4: moinho, passaros e balao
for otype, name, counter in ((0, "moinho", "_windmill_hits"),
                             (1, "passaros", "_bird_hits"),
                             (2, "balao", "_balloon_hits")):
    s = start_keyboard()
    i = find_obstacle(s, otype)
    assert i >= 0, name
    s.poke("_plane_wx", s.var("_obs_wx", i) - 55)
    s.poke("_plane_y", 100 if otype == 0 else s.var_b("_obs_y", i) + 3)
    s.poke("_invuln", 0)
    s.poke("_speed16", 56)
    s.pressed[0] = 0x04                 # P mantem o rumo
    for _ in range(40):
        if s.var(counter) >= 1:
            break
        s.run(0.1)
    s.pressed[0] = 0
    check("batida em %s derruba a velocidade" % name,
          s.var(counter) >= 1 and s.var("_speed16") < 56,
          "batidas=%d vel=%d" % (s.var(counter), s.var("_speed16")))

# ---------- cenario 5: fim do percurso e percurso 2
sim5 = start_keyboard()
sim5.poke("_plane_wx", sim5.var("_finish_wx") - 80)
sim5.poke("_plane_y", 80)
sim5.poke("_invuln", 9999)
sim5.pressed[0] = 0x04
for _ in range(50):
    if sim5.var("_finished_courses") >= 1:
        break
    sim5.run(0.1)
sim5.pressed[0] = 0
check("cruza a chegada e completa o percurso",
      sim5.var("_finished_courses") >= 1
      and sim5.varu("_last_time") > 0,
      "completos=%d tempo=%d passos" % (
          sim5.var("_finished_courses"), sim5.varu("_last_time")))
for _ in range(12):                     # M continua (faixa)
    if sim5.var("_course_no") == 2:
        break
    sim5.press(5, 0x02, 0.2)
check("percurso 2 tem 15 celeiros e o recorde ficou guardado",
      sim5.var("_course_no") == 2 and sim5.var("_barns_total") == 15
      and sim5.var("_game_state") == 1
      and sim5.varu("_best_time", 0) == sim5.varu("_last_time"),
      "percurso=%d celeiros=%d recorde=%d" % (
          sim5.var("_course_no"), sim5.var("_barns_total"),
          sim5.varu("_best_time", 0)))

# ---------- cenario 6: joystick comeca e joga
sim6 = Sim()
sim6.run(2)
sim6.press(1, 0x20)                     # fogo comeca
sim6.run(0.5)
check("fogo comeca no modo joystick",
      sim6.var("_control_joystick_mode") == 1
      and sim6.var("_game_state") == 1 and sim6.var("_course_no") == 1)
wx0 = sim6.var("_plane_wx")
sim6.hold(1, 0x10, 1.0)                 # joystick direita acelera
check("joystick direita acelera",
      sim6.var("_speed16") >= 44 and sim6.var("_plane_wx") > wx0 + 20,
      "vel=%d wx %d -> %d" % (sim6.var("_speed16"), wx0,
                              sim6.var("_plane_wx")))
y0 = sim6.var("_plane_y")
sim6.hold(1, 0x04, 0.6)                 # joystick baixo (bit Q)
check("joystick baixo (bit Q) desce no modo joystick",
      sim6.var("_plane_y") > y0 + 15,
      "y %d -> %d" % (y0, sim6.var("_plane_y")))
y0 = sim6.var("_plane_y")
sim6.hold(1, 0x02, 0.9)                 # joystick cima
check("joystick cima sobe", sim6.var("_plane_y") < y0 - 15,
      "y %d -> %d" % (y0, sim6.var("_plane_y")))
sim6.hold(1, 0x08, 1.2)                 # joystick esquerda freia
check("joystick esquerda freia", sim6.var("_speed16") <= 6,
      "vel=%d" % sim6.var("_speed16"))
check("nao travou (halted=False)", not sim6.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

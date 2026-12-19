#!/usr/bin/env python3
"""Smoke test do binario do DRAGSTER num emulador Z80 generico.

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

Neste jogo: acelerador = Q (teclado) ou cima (joystick),
embreagem = A ou baixo, marcha = M/espaco ou fogo.

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado): segura embreagem (A) e gira
     o motor com Q na faixa, solta a embreagem no verde, acelera
     trocando as 4 marchas no giro certo ate cruzar os 402 m;
     tempo com centesimos, melhor da sessao, previa da corrida
     e revanche com a IA de nivel maior.
  2. queimar a largada (soltar a embreagem antes do verde)
     desclassifica e a IA vence.
  3. nao trocar a marcha: zona vermelha prolongada funde o motor.
  4. fogo do joystick comeca (modo joystick): baixo e a
     embreagem, cima acelera, fogo troca a marcha.

Uso: python3 tests/smoke_z80.py [binario] [preview.ppm]
(requer os modulos z80 e Pillow)
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "dragster"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/dragster-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_tree_state", "_gear", "_rpm",
             "_speed16", "_dist16", "_ai_gear", "_ai_speed16",
             "_ai_dist16", "_level", "_reaction_cs", "_et_cs",
             "_ai_reaction_cs", "_ai_et_cs", "_best_cs", "_heat",
             "_launched", "_foul", "_blown", "_result_kind",
             "_frames_rendered", "_control_joystick_mode", "_ticks"):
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

    def var(self, name, index=0):
        addr = symbols[name] + index * 2
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def poke(self, name, value, index=0):
        addr = symbols[name] + index * 2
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


# teclas da linha Y1
KEY_A = 0x01        # embreagem (teclado)
KEY_I = 0x02        # joystick cima / acelerador
KEY_Q = 0x04        # acelerador (teclado) / joystick baixo
KEY_FIRE = 0x20     # fogo do joystick


def stage_and_launch(sim, clutch_mask, throttle_mask):
    """Segura a embreagem, gira o motor na faixa de largada
    (pulsando o acelerador) e solta a embreagem no verde."""
    sim.pressed[1] = clutch_mask | throttle_mask
    for _ in range(200):
        sim.run(0.05)
        if sim.var("_tree_state") == 4:
            break
        # mantem o giro entre 5200 e 7000
        if sim.var("_rpm") > 6800:
            sim.pressed[1] = clutch_mask
        elif sim.var("_rpm") < 5400:
            sim.pressed[1] = clutch_mask | throttle_mask
    # verde: solta a embreagem, mantem o acelerador
    sim.pressed[1] = throttle_mask
    sim.run(0.2)


def drive_to_finish(sim, throttle_mask, shift_press, capture_at=None):
    """Acelera trocando as marchas perto de 7600 rpm ate o
    resultado; devolve (fps, capturou_previa)."""
    frames0 = sim.var("_frames_rendered")
    captured = False
    elapsed = 0.0
    while sim.var("_game_state") != 2 and elapsed < 16.0:
        sim.pressed[1] = throttle_mask
        sim.run(0.05)
        elapsed += 0.05
        if capture_at is not None and not captured:
            if sim.var("_dist16") > capture_at:
                save_images(sim, PPM)
                print("preview.png atualizado (dist=%d m, marcha=%d,"
                      " rpm=%d)" % (sim.var("_dist16") // 16,
                                    sim.var("_gear"), sim.var("_rpm")))
                captured = True
        if sim.var("_gear") < 4 and sim.var("_rpm") >= 7500:
            shift_press(sim)
    fps = (sim.var("_frames_rendered") - frames0) / max(elapsed, 0.01)
    sim.pressed[1] = 0
    return fps, captured


def shift_keyboard(sim):
    sim.pressed[1] = KEY_Q
    sim.pressed[5] = 0x02       # M troca a marcha
    sim.run(0.25)
    sim.pressed[5] = 0
    sim.run(0.1)


def shift_joystick(sim):
    sim.pressed[1] = KEY_I | KEY_FIRE
    sim.run(0.3)
    sim.pressed[1] = KEY_I
    sim.run(0.1)


# ---------- cenario 1: titulo, largada, marchas, chegada, revanche
sim = Sim()
sim.run(2)
check("video CG6 CSS=0 (porta 0x80=0x98)", sim.video_mode == 0x98,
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
check("tela de titulo desenhada", sim.colors()[2] > 5000,
      str(sim.colors()))
save_images(sim, "/tmp/dragster-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.3)
check("M comeca alinhado, marcha 1, nivel 1",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 0 and sim.var("_gear") == 1
      and sim.var("_level") == 1 and sim.var("_tree_state") <= 1,
      "estado=%d arvore=%d" % (sim.var("_game_state"),
                               sim.var("_tree_state")))
check("cenario desenhado (grama verde + asfalto azul)",
      sim.colors()[0] > 800 and sim.colors()[2] > 8000,
      str(sim.colors()))

stage_and_launch(sim, KEY_A, KEY_Q)
check("soltou a embreagem no verde e largou",
      sim.var("_launched") == 1 and sim.var("_foul") == 0
      and 0 <= sim.var("_reaction_cs") < 100,
      "reacao=%d cs" % sim.var("_reaction_cs"))
sim.pressed[1] = KEY_Q
sim.run(1.0)
check("Q acelera na marcha 1", sim.var("_speed16") > 12 * 16,
      "velocidade=%d m/s" % (sim.var("_speed16") // 16))
check("IA tambem largou", sim.var("_ai_dist16") > 0,
      "dist IA=%d m" % (sim.var("_ai_dist16") // 16))

fps, captured = drive_to_finish(sim, KEY_Q, shift_keyboard,
                                capture_at=180 * 16)
check("trocou ate a marcha 4", sim.var("_gear") == 4,
      "marcha=%d" % sim.var("_gear"))
check("ritmo de quadros na corrida (>=8 fps)", fps >= 8,
      "%.1f fps" % fps)
check("previa da corrida capturada", captured)
check("cruzou os 402 m com tempo em centesimos",
      sim.var("_game_state") == 2 and 500 < sim.var("_et_cs") < 900,
      "tempo=%d cs" % sim.var("_et_cs"))
check("IA cruzou com tempo registrado",
      500 < sim.var("_ai_et_cs") < 1000,
      "tempo IA=%d cs reacao IA=%d cs" % (sim.var("_ai_et_cs"),
                                          sim.var("_ai_reaction_cs")))
check("melhor tempo da sessao atualizado",
      sim.var("_best_cs") == sim.var("_et_cs"),
      "melhor=%d cs" % sim.var("_best_cs"))
check("resultado definido (venceu ou perdeu)",
      sim.var("_result_kind") in (0, 1),
      "resultado=%d" % sim.var("_result_kind"))
check("motor nao fundiu trocando no ponto",
      sim.var("_blown") == 0 and sim.var("_heat") < 1000,
      "calor=%d" % sim.var("_heat"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# revanche: M na tela de resultado sobe o nivel da IA
sim.run(0.5)
sim.press(5, 0x02)
sim.run(0.5)
check("revanche sobe o nivel da IA e realinha",
      sim.var("_level") == 2 and sim.var("_game_state") == 0
      and sim.var("_dist16") == 0 and sim.var("_gear") == 1,
      "nivel=%d estado=%d" % (sim.var("_level"),
                              sim.var("_game_state")))
check("melhor tempo mantido na revanche", sim.var("_best_cs") > 0,
      "melhor=%d cs" % sim.var("_best_cs"))

# ---------- cenario 2: queimar a largada desclassifica
sim2 = Sim()
sim2.run(1.5)
sim2.press(5, 0x02)
sim2.run(0.3)
sim2.pressed[1] = KEY_A | KEY_Q     # embreagem + giro
sim2.run(1.2)
check("girando o motor alinhado, sem andar",
      sim2.var("_rpm") > 3000 and sim2.var("_dist16") == 0
      and sim2.var("_tree_state") < 4,
      "rpm=%d arvore=%d" % (sim2.var("_rpm"), sim2.var("_tree_state")))
sim2.pressed[1] = KEY_Q             # solta a embreagem antes do verde
sim2.run(0.4)
check("queimou a largada: vermelho e desclassificado",
      sim2.var("_foul") == 1 and sim2.var("_tree_state") == 5,
      "foul=%d arvore=%d" % (sim2.var("_foul"), sim2.var("_tree_state")))
sim2.pressed[1] = 0
for _ in range(60):
    sim2.run(0.25)
    if sim2.var("_game_state") == 2:
        break
check("resultado de queimada apos a IA cruzar",
      sim2.var("_game_state") == 2 and sim2.var("_result_kind") == 2
      and sim2.var("_ai_et_cs") > 0,
      "resultado=%d tempo IA=%d" % (sim2.var("_result_kind"),
                                    sim2.var("_ai_et_cs")))

# ---------- cenario 3: zona vermelha prolongada funde o motor
sim3 = Sim()
sim3.run(1.5)
sim3.press(5, 0x02)
sim3.run(0.3)
stage_and_launch(sim3, KEY_A, KEY_Q)
sim3.pressed[1] = KEY_Q             # nunca troca a marcha
for _ in range(40):
    sim3.run(0.25)
    if sim3.var("_blown"):
        break
check("zona vermelha prolongada funde o motor",
      sim3.var("_blown") == 1 and sim3.var("_heat") >= 1000
      and sim3.var("_gear") == 1,
      "calor=%d rpm=%d" % (sim3.var("_heat"), sim3.var("_rpm")))
v0 = sim3.var("_speed16")
sim3.run(1.5)
check("carro perde velocidade com o motor fundido",
      sim3.var("_speed16") < v0,
      "velocidade %d -> %d m/s" % (v0 // 16,
                                   sim3.var("_speed16") // 16))

# ---------- cenario 4: fogo do joystick comeca (modo joystick)
sim4 = Sim()
sim4.run(1.5)
sim4.press(1, KEY_FIRE)             # fogo / tecla 9
sim4.run(0.3)
check("fogo comeca no modo joystick",
      sim4.var("_control_joystick_mode") == 1
      and sim4.var("_game_state") == 0)
stage_and_launch(sim4, KEY_Q, KEY_I)    # baixo=embreagem, cima=acelera
check("soltou a embreagem (baixo) no verde e largou",
      sim4.var("_launched") == 1 and sim4.var("_foul") == 0,
      "reacao=%d cs" % sim4.var("_reaction_cs"))
sim4.pressed[1] = KEY_I
for _ in range(40):
    sim4.run(0.1)
    if sim4.var("_rpm") >= 7500:
        break
shift_joystick(sim4)
check("fogo do joystick troca a marcha",
      sim4.var("_gear") == 2, "marcha=%d" % sim4.var("_gear"))
sim4.pressed[1] = KEY_I
sim4.run(1.0)
check("joystick cima acelera", sim4.var("_speed16") > 20 * 16,
      "velocidade=%d m/s" % (sim4.var("_speed16") // 16))
check("nao travou (halted=False)", not sim4.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

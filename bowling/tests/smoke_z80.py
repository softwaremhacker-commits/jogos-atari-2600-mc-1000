#!/usr/bin/env python3
"""Smoke test do binario do Bowling num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192, 2 bits/pixel, 32 bytes/linha).
Variaveis do jogo sao lidas da memoria pelos enderecos do .map.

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

Estruturas: pins[i] 10 bytes: fx,fy,vx,vy (int, 1/16 px),
state,t (char; state em +8). rolls_p/rolls_e/stats em bytes.

Cenarios, cada um numa maquina fresca:
  1. titulo (CG6 CSS=1), M comeca no teclado: posicionar com
     O/P, efeito com Q/A, lancamento no bolso derrubando
     pinos, frame termina e a IA joga o frame dela.
  2. previa encenada (sumula com strike/spare) capturada no
     meio do rolamento p/ preview.png.
  3. calha (0 pinos), spare forcando os pinos durante o
     rolamento, strike da IA forcado e contagem do spare
     (10 + bola seguinte = 17).
  4. 10o frame com 9 strikes previos: bolas extras apos
     strike, pinos repostos, jogo perfeito 300 x 300, empate
     sem subir dificuldade e fogo volta ao titulo.
  5. fogo do joystick comeca: posiciona, efeito e guia a bola
     p/ a direita durante o rolamento.
  6. partida completa: voce so joga na calha, a IA joga os 10
     frames dela e a partida termina com placar plausivel.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "bowling"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/bowling-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_phase", "_turn", "_frame_no",
             "_ball_no", "_aim_x", "_aim_fx", "_efeito", "_ball_x",
             "_ball_y", "_ball_vx", "_pins_standing",
             "_last_knocked", "_gutter_flag", "_rolls_p", "_rolls_e",
             "_nrolls_p", "_nrolls_e", "_score_p", "_score_e",
             "_stats", "_difficulty", "_wins", "_pins",
             "_score_dirty", "_control_joystick_mode", "_ticks"):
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

    def poke(self, name, value):
        self.poke_at(symbols[name], value)

    def poke_at(self, addr, value):
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def byte_at(self, name, idx):
        return self.m.memory[symbols[name] + idx]

    def poke_byte(self, name, idx, value):
        self.m.memory[symbols[name] + idx] = value & 0xFF

    def pin_state(self, i, state):
        self.m.memory[symbols["_pins"] + i * 10 + 8] = state

    def pixel(self, x, y):
        b = self.m.memory[0x8000 + y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3

    def count_color(self, color, y0=0, y1=192):
        return sum(1 for y in range(y0, y1) for x in range(128)
                   if self.pixel(x, y) == color)


# paleta CG6 CSS=1: buff/ciano/magenta/laranja
PAL1 = [(240, 230, 200), (0, 200, 220), (220, 0, 200), (240, 130, 0)]


def save_images(sim, ppm_path, png="preview.png"):
    with open(ppm_path, "wb") as f:
        f.write(b"P6\n128 192\n255\n")
        for y in range(192):
            for x in range(128):
                f.write(bytes(PAL1[sim.pixel(x, y)]))
    try:
        from PIL import Image
    except ImportError:
        return False
    img = Image.new("RGB", (128, 192))
    img.putdata([PAL1[sim.pixel(x, y)]
                 for y in range(192) for x in range(128)])
    img = img.resize((512, 768), Image.NEAREST)
    img.save(png)
    return True


checks = []


def check(name, ok, detail=""):
    checks.append(ok)
    print(("OK  " if ok else "FALHA"), name, detail)


def wait_until(sim, cond, timeout=15.0, force_keep=None):
    """Roda ate cond(sim) ou timeout. Com force_keep (conjunto de
    indices de pinos a poupar), durante o rolamento os demais
    pinos sao marcados como fora: forca o resultado da bola p/
    testar contagem/10o frame sem depender da fisica."""
    t = 0.0
    while t < timeout:
        if cond(sim):
            return True
        sim.run(0.05)
        t += 0.05
        if force_keep is not None and sim.var("_phase") == 2:
            for i in range(10):
                if i not in force_keep:
                    sim.pin_state(i, 0)
    return cond(sim)


def player_throw(sim, aim, efeito, force_keep=None):
    """Posiciona (poke na mira), lanca com M e espera o resultado."""
    wait_until(sim, lambda s: s.var("_phase") == 0
               and s.var("_turn") == 0, 10)
    sim.run(1.4)    # cena/sumula do setup terminam de desenhar
    sim.poke("_aim_fx", aim << 4)
    sim.poke("_efeito", efeito)
    sim.run(0.1)
    sim.press(5, 0x02, 0.25)            # M lanca
    return wait_until(sim, lambda s: s.var("_phase") == 3, 10,
                      force_keep=force_keep)


# ---------- cenario 1: titulo e partida no teclado
sim = Sim()
sim.run(2)
check("video CG6 CSS=1 no titulo (porta 0x80=0x9A)",
      sim.video_mode == 0x9A, hex(sim.video_mode or 0))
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
check("tela de titulo desenhada (pinos ciano, bola magenta, calhas)",
      sim.count_color(1) > 150 and sim.count_color(2) > 300
      and sim.count_color(3) > 800,
      "ciano=%d magenta=%d laranja=%d" % (
          sim.count_color(1), sim.count_color(2), sim.count_color(3)))
save_images(sim, "/tmp/bowling-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado, frame 1 bola 1 na mira",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1
      and sim.var("_turn") == 0 and sim.var("_frame_no") == 1
      and sim.var("_ball_no") == 1 and sim.var("_phase") == 0
      and sim.var("_pins_standing") == 10,
      "aim=%d" % sim.var("_aim_x"))
check("pista e sumula desenhadas (calhas laranja, pinos ciano)",
      sim.count_color(3, 26) > 800 and sim.count_color(1, 34, 84) > 80,
      "laranja=%d ciano=%d" % (sim.count_color(3, 26),
                               sim.count_color(1, 34, 84)))
x0 = sim.var("_aim_x")
sim.hold(0, 0x04, 0.4)              # P p/ a direita
x1 = sim.var("_aim_x")
check("P posiciona p/ a direita", x1 >= x0 + 8,
      "aim %d -> %d" % (x0, x1))
sim.hold(7, 0x02, 0.8)              # O p/ a esquerda
check("O posiciona p/ a esquerda", sim.var("_aim_x") <= x0 - 8,
      "aim %d -> %d" % (x1, sim.var("_aim_x")))
sim.press(1, 0x04, 0.3)             # Q = efeito +
check("Q aumenta o efeito", sim.var("_efeito") == 1,
      "efeito=%d" % sim.var("_efeito"))
sim.press(1, 0x01, 0.3)             # A = efeito -
check("A diminui o efeito", sim.var("_efeito") == 0,
      "efeito=%d" % sim.var("_efeito"))

ok = player_throw(sim, 60, 0)       # bolso esquerdo, sem efeito
check("lancamento no bolso derruba pinos (fisica em cadeia)",
      ok and sim.var("_gutter_flag") == 0
      and sim.var("_last_knocked") >= 6
      and sim.byte_at("_rolls_p", 0) == sim.var("_last_knocked")
      and sim.var("_nrolls_p") == 1,
      "derrubou=%d de pe=%d" % (sim.var("_last_knocked"),
                                sim.var("_pins_standing")))
# termina o frame 1 (2a bola se nao foi strike) e a IA joga
if sim.var("_last_knocked") < 10:
    ok = player_throw(sim, 64, 0)
    check("2a bola do frame lancada", ok and sim.var("_nrolls_p") == 2,
          "derrubou=%d" % sim.var("_last_knocked"))
ok = wait_until(sim, lambda s: s.var("_turn") == 0
                and s.var("_frame_no") == 2 and s.var("_phase") == 0,
                20)
check("IA joga o frame dela e volta p/ voce no frame 2",
      ok and sim.var("_nrolls_e") >= 1,
      "bolas IA=%d placar %d x %d" % (sim.var("_nrolls_e"),
                                      sim.var("_score_p"),
                                      sim.var("_score_e")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("nao travou (halted=False)", not sim.m.halted)

# ---------- cenario 2: previa encenada no meio do rolamento
sim = Sim()
sim.run(2)
sim.press(5, 0x02)
sim.run(0.5)
for i, v in enumerate((10, 9, 1)):
    sim.poke_byte("_rolls_p", i, v)
    sim.poke_byte("_rolls_e", i, (9, 1, 10)[i])
sim.poke("_nrolls_p", 3)
sim.poke("_nrolls_e", 3)
sim.poke("_frame_no", 3)
sim.poke("_score_dirty", 1)
sim.poke("_aim_fx", 56 << 4)
sim.poke("_efeito", 2)
sim.run(0.9)
sim.press(5, 0x02, 0.25)
ok = wait_until(sim, lambda s: s.var("_phase") == 2
                and s.var("_ball_y") <= 108
                and s.pixel(s.var("_ball_x"), s.var("_ball_y")) == 2, 6)
check("previa: bola rolando p/ os pinos com sumula preenchida",
      ok and sim.count_color(1, 0, 26) > 20
      and sim.count_color(2, 0, 26) > 20,
      "ball=(%d,%d)" % (sim.var("_ball_x"), sim.var("_ball_y")))
snapshot = bytes(sim.m.memory[0x8000:0x8000 + 6144])


class Snap:
    def pixel(self, x, y):
        b = snapshot[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# ---------- cenario 3: calha, spare e contagem
sim = Sim()
sim.run(2)
sim.press(5, 0x02)
sim.run(0.5)
ok = player_throw(sim, 24, 0)       # direto na calha
check("bola na calha nao derruba nada",
      ok and sim.var("_gutter_flag") == 1
      and sim.var("_last_knocked") == 0
      and sim.byte_at("_rolls_p", 0) == 0
      and sim.byte_at("_stats", 4) == 1,
      "derrubou=%d" % sim.var("_last_knocked"))
ok = player_throw(sim, 64, 0, force_keep=set())   # derruba os 10
check("2a bola derrubando os 10 apos calha e spare",
      ok and sim.var("_last_knocked") == 10
      and sim.byte_at("_stats", 1) == 1
      and sim.byte_at("_stats", 0) == 0,
      "derrubou=%d spares=%d" % (sim.var("_last_knocked"),
                                 sim.byte_at("_stats", 1)))
# IA: strike forcado; depois frame 2 seu, 1a bola de 7 pinos
ok = wait_until(sim, lambda s: s.var("_turn") == 0
                and s.var("_frame_no") == 2 and s.var("_phase") == 0,
                20, force_keep=set())
check("strike da IA registrado", ok and sim.var("_nrolls_e") == 1
      and sim.byte_at("_rolls_e", 0) == 10,
      "bolas IA=%d" % sim.var("_nrolls_e"))
ok = player_throw(sim, 34, 0, force_keep={7, 8, 9})
check("contagem do spare: 10 + 7 da bola seguinte = 17",
      ok and sim.var("_last_knocked") == 7
      and sim.var("_score_p") == 17,
      "derrubou=%d placar=%d" % (sim.var("_last_knocked"),
                                 sim.var("_score_p")))
check("placar espelhado no modo de jogo",
      sim.m.memory[0x123] == sim.var("_score_p") & 0xFF
      and sim.m.memory[0x124] == sim.var("_score_e") & 0xFF,
      "%d/%d" % (sim.m.memory[0x123], sim.m.memory[0x124]))

# ---------- cenario 4: 10o frame e jogo perfeito
sim = Sim()
sim.run(2)
sim.press(5, 0x02)
sim.run(0.5)
for i in range(9):
    sim.poke_byte("_rolls_p", i, 10)
    sim.poke_byte("_rolls_e", i, 10)
sim.poke("_nrolls_p", 9)
sim.poke("_nrolls_e", 9)
sim.poke("_frame_no", 10)
sim.poke("_score_dirty", 1)
ok = player_throw(sim, 60, 0, force_keep=set())
check("10o frame: strike da direito a bola extra",
      ok and sim.var("_last_knocked") == 10, "")
ok = wait_until(sim, lambda s: s.var("_phase") == 0
                and s.var("_ball_no") == 2, 8)
check("pinos repostos p/ a 2a bola do 10o frame",
      ok and sim.var("_pins_standing") == 10,
      "de pe=%d" % sim.var("_pins_standing"))
ok = player_throw(sim, 60, 0, force_keep=set())
ok = ok and wait_until(sim, lambda s: s.var("_phase") == 0
                       and s.var("_ball_no") == 3, 8)
check("3a bola do 10o frame com pinos repostos",
      ok and sim.var("_pins_standing") == 10, "")
ok = player_throw(sim, 60, 0, force_keep=set())
check("jogo perfeito seu: 300 pontos",
      ok and sim.var("_score_p") == 300
      and sim.var("_nrolls_p") == 12,
      "placar=%d bolas=%d" % (sim.var("_score_p"),
                              sim.var("_nrolls_p")))
ok = wait_until(sim, lambda s: s.var("_game_state") == 2, 30,
                force_keep=set())
check("IA fecha o 10o frame e a partida acaba 300 x 300",
      ok and sim.var("_score_e") == 300
      and sim.var("_nrolls_e") == 12,
      "placar IA=%d bolas=%d" % (sim.var("_score_e"),
                                 sim.var("_nrolls_e")))
check("empate nao sobe a dificuldade",
      sim.var("_wins") == 0 and sim.var("_difficulty") == 0,
      "vitorias=%d nivel=%d" % (sim.var("_wins"),
                                sim.var("_difficulty")))
sim.run(1.5)                        # tela de fim desenha
sim.press(5, 0x02)                  # M volta ao titulo
sim.run(3)
check("fogo volta ao titulo", sim.var("_game_state") == 0,
      "estado=%d" % sim.var("_game_state"))
check("nao travou no 10o frame (halted=False)", not sim.m.halted)

# ---------- cenario 5: fogo do joystick comeca
sim = Sim()
sim.run(2)
sim.press(1, 0x20)                  # fogo / tecla 9
sim.run(0.5)
check("fogo comeca no modo joystick",
      sim.var("_control_joystick_mode") == 1
      and sim.var("_game_state") == 1 and sim.var("_phase") == 0,
      "aim=%d" % sim.var("_aim_x"))
x0 = sim.var("_aim_x")
sim.hold(1, 0x10, 0.4)              # joystick direita
check("joystick direita posiciona", sim.var("_aim_x") >= x0 + 8,
      "aim %d -> %d" % (x0, sim.var("_aim_x")))
sim.hold(1, 0x08, 0.8)              # joystick esquerda
check("joystick esquerda posiciona", sim.var("_aim_x") <= x0 - 8,
      "aim=%d" % sim.var("_aim_x"))
sim.press(1, 0x02, 0.3)             # joystick cima = efeito +
check("joystick cima aumenta o efeito", sim.var("_efeito") == 1,
      "efeito=%d" % sim.var("_efeito"))
# lanca do centro sem efeito e guia p/ a direita no rolamento
sim.poke("_aim_fx", 64 << 4)
sim.poke("_efeito", 0)
sim.run(0.5)
sim.press(1, 0x20, 0.25)            # fogo lanca
max_x = 0
t = 0.0
while t < 8 and sim.var("_phase") != 3:
    sim.pressed[1] = 0x10           # segura direita: guia a bola
    sim.run(0.05)
    sim.pressed[1] = 0
    max_x = max(max_x, sim.var("_ball_x"))
    t += 0.05
check("guia a bola p/ a direita durante o rolamento",
      sim.var("_phase") == 3 and max_x >= 74
      and sim.var("_nrolls_p") == 1,
      "max ball_x=%d derrubou=%d" % (max_x,
                                     sim.var("_last_knocked")))
check("nao travou no joystick (halted=False)", not sim.m.halted)

# ---------- cenario 6: partida completa (voce so na calha)
sim = Sim()
sim.run(2)
sim.press(5, 0x02)
sim.run(0.5)
throws = 0
while sim.var("_game_state") != 2 and throws < 30:
    if not player_throw(sim, 24, 0):
        break
    throws += 1
    wait_until(sim, lambda s: s.var("_game_state") == 2 or
               (s.var("_phase") == 0 and s.var("_turn") == 0), 30)
check("partida completa termina, IA com placar plausivel",
      sim.var("_game_state") == 2 and sim.var("_score_p") == 0
      and sim.var("_nrolls_p") == 20
      and 40 < sim.var("_score_e") < 240,
      "placar %d x %d bolas %d/%d" % (sim.var("_score_p"),
                                      sim.var("_score_e"),
                                      sim.var("_nrolls_p"),
                                      sim.var("_nrolls_e")))
check("nao travou na partida completa (halted=False)",
      not sim.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

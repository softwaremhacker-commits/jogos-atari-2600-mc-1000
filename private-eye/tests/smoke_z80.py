#!/usr/bin/env python3
"""Smoke test do binario do PRIVATE EYE num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): caso 1, pista no N 24, P
     acelera e a cidade rola, A freia, entrar no predio-alvo,
     andar/pular dentro, pegar a pista, sair pela porta.
  2. prisao: passo final no predio do ladrao -> bonus + caso 2.
  3. batida no transito custa 3 s; guarda derruba e custa 3 s.
  4. relogio zerando -> tela de fim de jogo.
  5. fogo do joystick comeca: direita acelera, baixo freia,
     cima entra no predio.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "private-eye"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/private-eye-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_case_no", "_step_no", "_need_exit",
             "_has_clue", "_has_item", "_score", "_time_sec",
             "_car_x", "_car_v", "_cam_x", "_inside_addr",
             "_det_x", "_det_y", "_det_floor", "_susp_x",
             "_susp_floor", "_susp_present", "_item_x",
             "_item_floor", "_item_present", "_arrests",
             "_clues_found", "_items_found", "_crashes",
             "_jumps_count", "_target_building", "_target_addr",
             "_traf_x", "_guard_x", "_guard_floor",
             "_control_joystick_mode", "_ticks", "_invuln", "_stun"):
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
    sim.run(3)   # titulo leva um tempo para desenhar
    sim.press(5, 0x02, 0.6)             # M comeca (teclado)
    sim.run(0.5)
    return sim


# ---------- cenario 1: titulo, dirigir, entrar, pista, sair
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
check("tela de titulo desenhada (cidade azul + predios)",
      sim.colors()[2] > 6000 and sim.colors()[1] > 800
      and sim.colors()[3] > 300,
      str(sim.colors()))
best = (-1, None)
for _ in range(15):     # melhor quadro (texto piscante inteiro)
    sim.run(0.03)
    snap = SnapBytes(bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    yellow = sum(1 for y in range(184, 192) for x in range(112)
                 if snap.pixel(x, y) == 1)
    if yellow > best[0]:
        best = (yellow, snap)
save_images(best[1], "/tmp/private-eye-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02, 0.6)                 # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: caso 1, pista no N 24, relogio cheio",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_case_no") == 1 and sim.var("_step_no") == 0
      and sim.var("_target_addr") == 24
      and 140 <= sim.var("_time_sec") <= 150
      and sim.var("_game_state") == 1,
      "caso=%d passo=%d alvo=%d tempo=%d" % (sim.var("_case_no"),
      sim.var("_step_no"), sim.var("_target_addr"),
      sim.var("_time_sec")))
check("cidade CG6 desenhada (azul + amarelo + verde + vermelho)",
      sim.colors()[2] > 6000 and sim.colors()[1] > 800
      and sim.colors()[0] > 300 and sim.colors()[3] > 300,
      str(sim.colors()))
x0, cam0 = sim.var("_car_x"), sim.var("_cam_x")
sim.hold(0, 0x04, 1.2)                  # P acelera
check("P acelera e a cidade rola (camera acompanha)",
      sim.var("_car_x") >= x0 + 30 and sim.var("_cam_x") > cam0,
      "car_x %d -> %d cam %d -> %d" % (x0, sim.var("_car_x"),
      cam0, sim.var("_cam_x")))
sim.hold(1, 0x01, 0.8)                  # A freia
check("A freia ate parar", abs(sim.var("_car_v")) <= 8,
      "car_v=%d" % sim.var("_car_v"))
# previa de jogo: carro diante do predio-alvo, transito a vista
poke_hold(sim, {"_car_x": 150, "_car_v": 0, "_cam_x": 96}, 0.2)
sim.poke("_invuln", 0)
sim.poke("_traf_x", 196, 0)
sim.poke("_traf_x", 300, 1)
sim.poke("_traf_x", 420, 2)
sim.poke("_traf_x", 540, 3)
sim.run(0.3)
best = (0, None)
for _ in range(20):     # melhor quadro (seta do alvo visivel)
    sim.run(0.02)
    red = sim.colors()[3]
    if red > best[0]:
        best = (red, SnapBytes(bytes(sim.m.memory[0x8000:0x8000 + 6144])))
save_images(best[1], PPM)
print("preview.png atualizado")
# entra no predio-alvo (predio 1, porta em x=184..199)
for i in range(4):
    sim.poke("_traf_x", 600 + i * 60, i)
sim.poke("_invuln", 0)
poke_hold(sim, {"_car_x": 182, "_car_v": 0, "_cam_x": 128}, 0.2)
sim.press(1, 0x04, 0.3)                 # Q entra (modo teclado)
sim.run(0.5)
check("Q parado na porta entra no predio N 24 com a pista",
      sim.var("_game_state") == 2 and sim.var("_inside_addr") == 1
      and sim.var("_item_present") == 1
      and sim.var("_det_floor") == 0,
      "estado=%d predio=%d pista=%d" % (sim.var("_game_state"),
      sim.var("_inside_addr"), sim.var("_item_present")))
dx0 = sim.var("_det_x")
sim.hold(0, 0x04, 0.6)                  # P anda dentro
check("P anda dentro do predio", sim.var("_det_x") >= dx0 + 8,
      "det_x %d -> %d" % (dx0, sim.var("_det_x")))
jumps0 = sim.var("_jumps_count")
sim.press(5, 0x02, 0.2)                 # M pula
sim.run(0.8)
check("M pula dentro do predio", sim.var("_jumps_count") > jumps0,
      "pulos=%d" % sim.var("_jumps_count"))
# pega a pista
sim.poke("_invuln", 600)
poke_hold(sim, {"_det_x": sim.var("_item_x"),
                "_det_floor": sim.var("_item_floor")}, 0.3)
sim.run(0.5)
check("pega a pista: 200 pts, passo avanca para o objeto",
      sim.var("_has_clue") == 1 and sim.var("_clues_found") == 1
      and sim.var("_step_no") == 1 and sim.var("_need_exit") == 1
      and sim.varu("_score") >= 200
      and sim.var("_target_addr") == 60,
      "passo=%d alvo=%d pontos=%d" % (sim.var("_step_no"),
      sim.var("_target_addr"), sim.varu("_score")))
# sai pela porta do terreo com A (baixo)
poke_hold(sim, {"_det_x": 59, "_det_floor": 0}, 0.2)
sim.hold(1, 0x01, 0.5)                  # A sai
sim.run(0.5)
check("A na porta do terreo sai para a rua",
      sim.var("_game_state") == 1 and sim.var("_inside_addr") == -1,
      "estado=%d predio=%d" % (sim.var("_game_state"),
      sim.var("_inside_addr")))
check("relogio do caso contando para baixo",
      sim.var("_time_sec") < 148, "tempo=%d" % sim.var("_time_sec"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: prisao do ladrao (bonus + caso 2)
sim2 = start_keyboard()
sim2.poke("_step_no", 2)
sim2.poke("_has_clue", 1)
sim2.poke("_has_item", 1)
sim2.poke("_target_building", 6)
sim2.poke("_target_addr", 84)
poke_hold(sim2, {"_car_x": 822, "_car_v": 0, "_cam_x": 768}, 0.2)  # porta do predio 6
sim2.press(1, 0x04, 0.6)                # Q entra
sim2.run(0.5)
check("entra no predio do ladrao no passo final",
      sim2.var("_game_state") == 2 and sim2.var("_susp_present") == 1,
      "estado=%d ladrao=%d andar=%d" % (sim2.var("_game_state"),
      sim2.var("_susp_present"), sim2.var("_susp_floor")))
sim2.poke("_invuln", 600)
poke_hold(sim2, {"_det_x": sim2.var("_susp_x"),
                 "_det_floor": sim2.var("_susp_floor")}, 0.3)
sim2.run(0.5)
check("encostar prende o ladrao e pontua com bonus de tempo",
      sim2.var("_arrests") == 1 and sim2.varu("_score") > 1000,
      "prisoes=%d pontos=%d estado=%d" % (sim2.var("_arrests"),
      sim2.varu("_score"), sim2.var("_game_state")))
sim2.press(5, 0x02, 0.3)                # M pula o banner
sim2.press(5, 0x02, 0.3)
sim2.run(1.0)
check("avanca para o caso 2 com relogio novo",
      sim2.var("_case_no") == 2 and sim2.var("_game_state") == 1
      and sim2.var("_step_no") == 0
      and 140 <= sim2.var("_time_sec") <= 150,
      "caso=%d tempo=%d" % (sim2.var("_case_no"),
      sim2.var("_time_sec")))

# ---------- cenario 3: batida e guarda custam tempo
sim3 = start_keyboard()
t0 = sim3.var("_time_sec")
sim3.poke("_traf_x", sim3.var("_car_x"), 0)
sim3.run(0.8)
check("bater no transito custa 3 segundos",
      sim3.var("_crashes") >= 1 and sim3.var("_time_sec") <= t0 - 3,
      "batidas=%d tempo %d -> %d" % (sim3.var("_crashes"), t0,
      sim3.var("_time_sec")))
poke_hold(sim3, {"_car_x": 182, "_car_v": 0}, 0.2)
sim3.press(1, 0x04, 0.3)
sim3.run(0.5)
t1 = sim3.var("_time_sec")
c1 = sim3.var("_crashes")
sim3.poke("_invuln", 0)
poke_hold(sim3, {"_det_x": sim3.var("_guard_x", 0),
                 "_det_floor": sim3.var("_guard_floor", 0)}, 0.3)
sim3.run(0.5)
check("encostar no guarda derruba e custa 3 segundos",
      sim3.var("_crashes") > c1 and sim3.var("_time_sec") <= t1 - 3,
      "batidas %d -> %d tempo %d -> %d" % (c1, sim3.var("_crashes"),
      t1, sim3.var("_time_sec")))

# ---------- cenario 4: relogio zera -> fim de jogo
sim4 = start_keyboard()
sim4.poke("_time_sec", 1)
sim4.run(2.0)
check("relogio zerado encerra a partida (fim de jogo)",
      sim4.var("_game_state") == 4,
      "estado=%d tempo=%d" % (sim4.var("_game_state"),
      sim4.var("_time_sec")))

# ---------- cenario 5: fogo do joystick comeca (modo joystick)
sim5 = Sim()
sim5.run(3)
sim5.press(1, 0x20, 0.6)                # fogo / tecla 9
sim5.run(0.5)
check("fogo comeca no modo joystick",
      sim5.var("_control_joystick_mode") == 1
      and sim5.var("_case_no") == 1
      and sim5.var("_game_state") == 1)
x0 = sim5.var("_car_x")
sim5.hold(1, 0x10, 1.0)                 # joystick direita
check("joystick direita acelera", sim5.var("_car_x") >= x0 + 20,
      "car_x %d -> %d" % (x0, sim5.var("_car_x")))
sim5.hold(1, 0x04, 0.8)                 # joystick baixo (bit Q) freia
check("joystick baixo freia no modo joystick",
      abs(sim5.var("_car_v")) <= 8, "car_v=%d" % sim5.var("_car_v"))
poke_hold(sim5, {"_car_x": 182, "_car_v": 0, "_cam_x": 128}, 0.2)
sim5.press(1, 0x02, 0.6)                # joystick cima entra
sim5.run(0.5)
check("joystick cima entra no predio",
      sim5.var("_game_state") == 2 and sim5.var("_inside_addr") == 1,
      "estado=%d predio=%d" % (sim5.var("_game_state"),
      sim5.var("_inside_addr")))
check("nao travou (halted=False)", not sim5.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

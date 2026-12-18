#!/usr/bin/env python3
"""Smoke test do binario do KEYSTONE KAPERS num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): fase 1, 60 s, P corre, Q pula,
     escada rolante sobe um andar, relogio anda.
  2. elevador: entra pela porta, cima sobe a cabine, esquerda sai.
  3. captura: poke do ladrao junto ao policial -> bonus + fase 2.
  4. obstaculo: poke de carrinho sobre o policial -> tombo e -3 s.
  5. objeto valioso: poke do policial sobre o objeto -> pontua.
  6. relogio zerando -> tela de fim de jogo.
  7. fogo do joystick comeca (modo joystick): direita corre,
     cima pula, baixo (bit Q) agacha.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "keystone"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/keystone-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_cop_x", "_cop_y", "_cop_floor", "_thief_x",
             "_thief_floor", "_score", "_level", "_time_sec",
             "_captures", "_hits_count", "_items_found",
             "_jumps_count", "_elev_feet", "_elev_tfloor",
             "_in_elevator", "_ducking", "_game_state",
             "_obs_x", "_obs_floor", "_obs_type",
             "_item_x", "_item_floor",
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
    sim.run(3)   # titulo leva ~2,3 s para desenhar
    sim.press(5, 0x02, 0.6)             # M comeca (teclado)
    sim.run(0.5)
    return sim


# ---------- cenario 1: titulo, M comeca, correr/pular/escada
sim = Sim()
sim.run(3)   # titulo leva ~2,3 s para desenhar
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
check("tela de titulo desenhada (loja azul + pisos amarelos)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 1000,
      str(sim.colors()))
best = (-1, None)
for _ in range(15):     # melhor quadro (texto piscante inteiro)
    sim.run(0.03)
    snap = SnapBytes(bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    yellow = sum(1 for y in range(184, 192) for x in range(112)
                 if snap.pixel(x, y) == 1)
    if yellow > best[0]:
        best = (yellow, snap)
save_images(best[1], "/tmp/keystone-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02, 0.6)                 # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: fase 1, 0 pts, relogio ~60 s",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.varu("_score") == 0
      and 55 <= sim.var("_time_sec") <= 60
      and sim.var("_cop_floor") == 0
      and sim.var("_game_state") == 1,
      "fase=%d tempo=%d andar=%d" % (sim.var("_level"),
      sim.var("_time_sec"), sim.var("_cop_floor")))
check("loja CG6 desenhada (azul + amarelo + verde + vermelho)",
      sim.colors()[2] > 8000 and sim.colors()[1] > 1000
      and sim.colors()[0] > 500 and sim.colors()[3] > 200,
      str(sim.colors()))
x0 = sim.var("_cop_x")
sim.hold(0, 0x04, 0.8)                  # P direita
check("P corre para a direita", sim.var("_cop_x") >= x0 + 8,
      "cop_x %d -> %d" % (x0, sim.var("_cop_x")))
# pula longe da escada rolante (x=50, andar 0), sem obstaculo perto
for i in range(6):
    sim.poke("_obs_floor", 3, i)
    sim.poke("_obs_x", 90, i)
poke_hold(sim, {"_cop_x": 50, "_cop_floor": 0}, 0.2)
sim.poke("_stun", 0); sim.poke("_invuln", 600)
sim.run(0.3)
y_ground = sim.var("_cop_y")
jumps0 = sim.var("_jumps_count")
min_y = [y_ground]
sim.pressed[1] = 0x04                   # Q pula (modo teclado)
sim.run(0.5, sample=lambda s: min_y.__setitem__(
    0, min(min_y[0], s.var("_cop_y"))))
sim.pressed[1] = 0
sim.run(0.8)
check("Q pula sem cancelar (sobe e volta ao piso)",
      sim.var("_jumps_count") > jumps0 and min_y[0] <= y_ground - 12
      and sim.var("_cop_y") == y_ground,
      "cop_y %d -> min %d -> %d" % (y_ground, min_y[0],
      sim.var("_cop_y")))
# escada rolante do terreo (x=10..40) com Q sobe um andar
poke_hold(sim, {"_cop_x": 16, "_cop_floor": 0}, 0.2)
sim.hold(1, 0x04, 1.0)                  # Q sobre a escada
sim.run(0.6)
check("escada rolante sobe do terreo para o 1o andar",
      sim.var("_cop_floor") == 1,
      "andar=%d pos=(%d,%d)" % (sim.var("_cop_floor"),
      sim.var("_cop_x"), sim.var("_cop_y")))
check("relogio contando para baixo", sim.var("_time_sec") < 58,
      "tempo=%d" % sim.var("_time_sec"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: policial e ladrao no mesmo andar, obstaculos a vista
sim.poke("_invuln", 0)
poke_hold(sim, {"_cop_x": 24, "_cop_floor": 1,
                "_thief_x": 76, "_thief_floor": 1}, 0.15)
sim.poke("_obs_type", 0, 0); sim.poke("_obs_floor", 1, 0)
sim.poke("_obs_x", 52, 0)
sim.poke("_obs_type", 2, 1); sim.poke("_obs_floor", 2, 1)
sim.poke("_obs_x", 30, 1)
sim.poke("_obs_type", 1, 2); sim.poke("_obs_floor", 0, 2)
sim.poke("_obs_x", 60, 2)
best = (0, None)
for _ in range(20):     # melhor quadro (entidades desenhadas)
    sim.run(0.02)
    red = sim.colors()[3]
    if red > best[0]:
        best = (red, SnapBytes(bytes(sim.m.memory[0x8000:0x8000 + 6144])))
save_images(best[1], PPM)
print("preview.png atualizado")

# ---------- cenario 2: elevador (entra, sobe, sai)
sim2 = start_keyboard()
poke_hold(sim2, {"_cop_x": 100, "_cop_floor": 0}, 0.2)
sim2.hold(0, 0x04, 0.6)                 # P entra na cabine
check("entra no elevador pela porta do terreo",
      sim2.var("_in_elevator") == 1,
      "elev=%d cop_x=%d" % (sim2.var("_in_elevator"),
      sim2.var("_cop_x")))
sim2.hold(1, 0x04, 0.4)                 # Q pede andar de cima
sim2.run(2.2)                           # cabine sobe 42 px
check("elevador sobe um andar com o policial dentro",
      sim2.var("_elev_tfloor") == 1
      and sim2.var("_elev_feet") == 140
      and sim2.var("_cop_floor") == 1,
      "destino=%d cabine_y=%d andar=%d" % (sim2.var("_elev_tfloor"),
      sim2.var("_elev_feet"), sim2.var("_cop_floor")))
sim2.hold(7, 0x02, 0.5)                 # O sai para a esquerda
check("sai do elevador no 1o andar",
      sim2.var("_in_elevator") == 0 and sim2.var("_cop_floor") == 1,
      "elev=%d andar=%d cop_x=%d" % (sim2.var("_in_elevator"),
      sim2.var("_cop_floor"), sim2.var("_cop_x")))

# ---------- cenario 3: captura do ladrao (bonus + fase 2)
sim3 = start_keyboard()
poke_hold(sim3, {"_cop_x": 40, "_cop_floor": 2,
                 "_thief_x": 44, "_thief_floor": 2}, 0.3)
sim3.run(0.5)
check("captura o ladrao e pontua com bonus de tempo",
      sim3.var("_captures") == 1 and sim3.varu("_score") > 1000,
      "capturas=%d pontos=%d estado=%d" % (sim3.var("_captures"),
      sim3.varu("_score"), sim3.var("_game_state")))
sim3.press(5, 0x02, 0.3)                # M pula o banner
sim3.press(5, 0x02, 0.3)
sim3.run(1.0)
check("avanca para a fase 2 com relogio novo",
      sim3.var("_level") == 2 and sim3.var("_game_state") == 1
      and 50 <= sim3.var("_time_sec") <= 55,
      "fase=%d tempo=%d" % (sim3.var("_level"),
      sim3.var("_time_sec")))

# ---------- cenario 4: obstaculo derruba e custa tempo
sim4 = start_keyboard()
t0 = sim4.var("_time_sec")
sim4.poke("_obs_type", 0, 0)
sim4.poke("_obs_floor", sim4.var("_cop_floor"), 0)
sim4.poke("_obs_x", sim4.var("_cop_x"), 0)
sim4.run(0.8)
check("encostar no carrinho derruba e custa 3 segundos",
      sim4.var("_hits_count") >= 1
      and sim4.var("_time_sec") <= t0 - 3,
      "tombos=%d tempo %d -> %d" % (sim4.var("_hits_count"), t0,
      sim4.var("_time_sec")))

# ---------- cenario 5: objeto valioso pontua
sim5 = start_keyboard()
ix, ifloor = sim5.var("_item_x", 0), sim5.var("_item_floor", 0)
poke_hold(sim5, {"_cop_x": ix, "_cop_floor": ifloor}, 0.3)
sim5.run(0.5)
check("recolhe objeto valioso e pontua",
      sim5.var("_items_found") == 1 and sim5.varu("_score") >= 300,
      "objetos=%d pontos=%d" % (sim5.var("_items_found"),
      sim5.varu("_score")))

# ---------- cenario 6: relogio zera -> fim de jogo
sim6 = start_keyboard()
sim6.poke("_time_sec", 1)
sim6.run(2.0)
check("relogio zerado encerra a partida (fim de jogo)",
      sim6.var("_game_state") == 3,
      "estado=%d tempo=%d" % (sim6.var("_game_state"),
      sim6.var("_time_sec")))

# ---------- cenario 7: fogo do joystick comeca (modo joystick)
sim7 = Sim()
sim7.run(3)
sim7.press(1, 0x20, 0.6)                # fogo / tecla 9
sim7.run(0.5)
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var("_level") == 1
      and sim7.var("_game_state") == 1)
x0 = sim7.var("_cop_x")
sim7.hold(1, 0x10, 0.8)                 # joystick direita
check("joystick direita corre", sim7.var("_cop_x") >= x0 + 8,
      "cop_x %d -> %d" % (x0, sim7.var("_cop_x")))
poke_hold(sim7, {"_cop_x": 50, "_cop_floor": 0}, 0.2)
sim7.poke("_stun", 0); sim7.poke("_invuln", 600)
sim7.run(0.3)
jumps0 = sim7.var("_jumps_count")
sim7.press(1, 0x02, 0.2)                # joystick cima pula
sim7.run(0.8)
check("joystick cima pula", sim7.var("_jumps_count") > jumps0,
      "pulos=%d" % sim7.var("_jumps_count"))
sim7.pressed[1] = 0x04                  # joystick baixo (bit Q)
sim7.run(0.5)
duck = sim7.var("_ducking")
sim7.pressed[1] = 0
sim7.run(0.3)
check("joystick baixo agacha no modo joystick", duck == 1,
      "agachado=%d" % duck)
check("nao travou (halted=False)", not sim7.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

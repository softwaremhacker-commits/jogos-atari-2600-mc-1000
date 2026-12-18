#!/usr/bin/env python3
"""Smoke test do binario do Warlords num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): 4 castelos vivos, muralhas
     cheias, escudo desliza com P/O/Q/A, bola em movimento.
  2. captura: bola lancada no escudo com M segurado gruda,
     acompanha o escudo e e lancada ao soltar o fogo.
  3. bloco: bola quebra bloco da muralha rival e pontua.
  4. rei: bola atinge o rei rival, castelo cai e pontua 100.
  5. fim de rodada: so o jogador vivo -> vence a rodada e a
     rodada 2 comeca com os 4 castelos de volta.
  6. fogo do joystick comeca (modo joystick): direita/baixo/
     cima deslizam o escudo e o fogo captura/lanca.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "warlords"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/warlords-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_alive_mask", "_blocks_mask", "_shield_t", "_points",
             "_wins", "_round_no", "_score", "_ball_x", "_ball_y",
             "_ball_fx", "_ball_fy", "_ball_vx", "_ball_vy",
             "_ball_speed", "_ball_state", "_captured_by",
             "_last_touch", "_blocks_destroyed", "_kings_dead",
             "_captures_count", "_launches_count", "_game_state",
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

    def var(self, name, idx=0):
        addr = symbols[name] + idx * 2
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def poke(self, name, value, idx=0):
        addr = symbols[name] + idx * 2
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def poke_ball(self, x, y, vx, vy):
        self.poke("_ball_fx", x * 256)
        self.poke("_ball_fy", y * 256)
        self.poke("_ball_x", x)
        self.poke("_ball_y", y)
        self.poke("_ball_vx", vx)
        self.poke("_ball_vy", vy)
        self.poke("_ball_state", 0)
        self.poke("_captured_by", -1)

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
    sim.run(3)                          # desenho do titulo e lento
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(2.4)                        # banner da rodada + jogo
    return sim


# ---------- cenario 1: titulo, M comeca, escudo desliza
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
check("titulo com os 4 castelos (verde/amarelo/azul/vermelho)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 300
      and sim.colors()[1] > 300 and sim.colors()[3] > 300,
      str(sim.colors()))
save_images(sim, "/tmp/warlords-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(2.4)
check("M comeca no modo teclado: rodada 1, 4 reis vivos",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_round_no") == 1
      and sim.var("_alive_mask") == 0x0F
      and sim.var("_game_state") == 1,
      "rodada=%d vivos=%d" % (sim.var("_round_no"),
      sim.var("_alive_mask")))
check("muralhas cheias (10 blocos por castelo)",
      all(sim.var("_blocks_mask", c) == 0x3FF for c in range(4)),
      str([hex(sim.var("_blocks_mask", c)) for c in range(4)]))
bx0, by0 = sim.var("_ball_x"), sim.var("_ball_y")
sim.run(0.5)
check("bola de fogo em movimento",
      (sim.var("_ball_x"), sim.var("_ball_y")) != (bx0, by0),
      "bola (%d,%d) -> (%d,%d)" % (bx0, by0, sim.var("_ball_x"),
      sim.var("_ball_y")))
# previa de jogo: bola no centro, castelos inteiros
sim.poke_ball(52, 84, 300, 200)
sim.run(0.23)
save_images(sim, PPM)
print("preview.png atualizado")

t0 = sim.var("_shield_t", 2)
sim.hold(0, 0x04, 0.5)                  # P direita: avanca na trilha
check("P desliza o escudo p/ a parede vertical",
      sim.var("_shield_t", 2) >= t0 + 15,
      "t %d -> %d" % (t0, sim.var("_shield_t", 2)))
t1 = sim.var("_shield_t", 2)
sim.hold(7, 0x02, 0.5)                  # O esquerda: volta
check("O desliza o escudo de volta",
      sim.var("_shield_t", 2) <= t1 - 15,
      "t %d -> %d" % (t1, sim.var("_shield_t", 2)))
t2 = sim.var("_shield_t", 2)
sim.hold(1, 0x04, 0.4)                  # Q sobe (modo teclado)
check("Q sobe o escudo sem cancelar (modo teclado)",
      sim.var("_shield_t", 2) >= t2 + 10,
      "t %d -> %d" % (t2, sim.var("_shield_t", 2)))
t3 = sim.var("_shield_t", 2)
sim.hold(1, 0x01, 0.4)                  # A desce
check("A desce o escudo", sim.var("_shield_t", 2) <= t3 - 10,
      "t %d -> %d" % (t3, sim.var("_shield_t", 2)))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: captura segurando fogo e lancamento
sim2 = start_keyboard()
# escudo do jogador comeca em t=32 (diagonal do canto, centro
# ~(40,151)); bola vem de (54,137) na direcao dele
sim2.poke("_last_touch", -1)
sim2.poke_ball(54, 137, -400, 400)
sim2.pressed[5] = 0x02                  # segura M (fogo)
sim2.run(0.6)
check("segurar fogo captura a bola no escudo",
      sim2.var("_ball_state") == 1 and sim2.var("_captured_by") == 2
      and sim2.var("_captures_count") >= 1,
      "estado=%d dono=%d capturas=%d" % (sim2.var("_ball_state"),
      sim2.var("_captured_by"), sim2.var("_captures_count")))
bx1 = sim2.var("_ball_x")
sim2.pressed[0] = 0x04                  # P com M segurado: carrega
sim2.run(0.4)
check("bola capturada acompanha o escudo",
      sim2.var("_ball_state") == 1
      and sim2.var("_shield_t", 2) > 32
      and sim2.var("_ball_x") != bx1,
      "t=%d bola_x %d -> %d" % (sim2.var("_shield_t", 2), bx1,
      sim2.var("_ball_x")))
sim2.pressed[5] = 0                     # solta o fogo: lanca
sim2.pressed[0] = 0
sim2.run(0.4)
check("soltar o fogo lanca a bola p/ fora",
      sim2.var("_ball_state") == 0 and sim2.var("_launches_count") >= 1
      and sim2.var("_last_touch") == 2
      and (sim2.var("_ball_vx") > 0 or sim2.var("_ball_vy") < 0),
      "lancamentos=%d v=(%d,%d)" % (sim2.var("_launches_count"),
      sim2.var("_ball_vx"), sim2.var("_ball_vy")))

# ---------- cenario 3: quebra de bloco pontua e acelera
sim3 = start_keyboard()
sp0 = sim3.var("_ball_speed")
sim3.poke("_last_touch", 2)
sim3.poke_ball(20, 42, 110, 512)        # desce na muralha do verde
sim3.run(0.6)
check("bola quebra bloco da muralha rival (+10, acelera)",
      sim3.var("_blocks_destroyed") >= 1
      and sim3.var("_blocks_mask", 0) != 0x3FF
      and sim3.var("_score") >= 10
      and sim3.var("_ball_speed") > sp0,
      "blocos=%d mascara=%s pontos=%d vel %d->%d" % (
      sim3.var("_blocks_destroyed"), hex(sim3.var("_blocks_mask", 0)),
      sim3.var("_score"), sp0, sim3.var("_ball_speed")))

# ---------- cenario 4: rei atingido cai
sim4 = start_keyboard()
sim4.poke("_last_touch", 2)
sim4.poke_ball(13, 42, 110, -512)       # sobe no rei verde
sim4.run(1.6)
check("rei atingido: castelo eliminado (+100)",
      sim4.var("_kings_dead") >= 1
      and not (sim4.var("_alive_mask") & 1)
      and sim4.var("_score") >= 100,
      "mortos=%d vivos=%d pontos=%d" % (sim4.var("_kings_dead"),
      sim4.var("_alive_mask"), sim4.var("_score")))

# ---------- cenario 5: fim de rodada e rodada seguinte
sim5 = start_keyboard()
sim5.poke("_alive_mask", 0x04)          # so o jogador vivo
sim5.run(7)
check("sobrar sozinho vence a rodada e comeca a rodada 2",
      sim5.var("_wins", 2) == 1 and sim5.var("_round_no") == 2
      and sim5.var("_alive_mask") == 0x0F,
      "vitorias=%d rodada=%d vivos=%d" % (sim5.var("_wins", 2),
      sim5.var("_round_no"), sim5.var("_alive_mask")))

# ---------- cenario 6: fogo do joystick comeca (modo joystick)
sim6 = Sim()
sim6.run(3)
sim6.press(1, 0x20)                     # fogo / tecla 9
sim6.run(2.4)
check("fogo comeca no modo joystick",
      sim6.var("_control_joystick_mode") == 1
      and sim6.var("_alive_mask") == 0x0F)
t0 = sim6.var("_shield_t", 2)
sim6.hold(1, 0x10, 0.5)                 # joystick direita
check("joystick direita desliza o escudo",
      sim6.var("_shield_t", 2) >= t0 + 15,
      "t %d -> %d" % (t0, sim6.var("_shield_t", 2)))
t1 = sim6.var("_shield_t", 2)
sim6.hold(1, 0x04, 0.5)                 # joystick baixo (bit Q)
check("joystick baixo volta o escudo no modo joystick",
      sim6.var("_shield_t", 2) <= t1 - 15,
      "t %d -> %d" % (t1, sim6.var("_shield_t", 2)))
t2 = sim6.var("_shield_t", 2)
sim6.hold(1, 0x02, 0.4)                 # joystick cima
check("joystick cima avanca o escudo",
      sim6.var("_shield_t", 2) >= t2 + 10,
      "t %d -> %d" % (t2, sim6.var("_shield_t", 2)))
check("nao travou (halted=False)", not sim6.m.halted)

# captura com o fogo do joystick, maquina fresca (escudo em t=32)
sim7 = Sim()
sim7.run(3)
sim7.press(1, 0x20)
sim7.run(2.4)
sim7.poke_ball(54, 137, -400, 400)
sim7.pressed[1] = 0x20                  # segura o fogo
sim7.run(0.6)
check("fogo do joystick segurado captura a bola",
      sim7.var("_ball_state") == 1 and sim7.var("_captured_by") == 2,
      "estado=%d dono=%d" % (sim7.var("_ball_state"),
      sim7.var("_captured_by")))
sim7.pressed[1] = 0
sim7.run(0.4)
check("soltar o fogo do joystick lanca a bola",
      sim7.var("_ball_state") == 0 and sim7.var("_launches_count") >= 1)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

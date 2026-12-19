#!/usr/bin/env python3
"""Smoke test do binario do CRYSTAL CASTLES num emulador Z80.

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

Diagonais no teclado: Q+O cima-esq (gx-1), Q+P cima-dir (gy-1),
A+O baixo-esq (gy+1), A+P baixo-dir (gx+1). No joystick:
diagonal = duas direcoes juntas.

Entidades (struct Ent de 16 bytes, ents[5]: 0-1 comedores,
2 esfera, 3 abelhas, 4 bruxa): kind+0 state+1 gx+2 gy+3
ngx+4 ngy+5 t+6 dur+7 px+8 py+9 sx+10 sy+11 tx+12 ty+13
wait+14 (int).

Cenarios, cada um numa maquina fresca:
  1. titulo -> M comeca (teclado), 4 diagonais coletando gemas.
  2. comedor de gemas come uma gema.
  3. mel coletado (+500); abelhas comem o mel e param nele.
  4. chapeu magico: invencivel, derrota a bruxa (+2000).
  5. completar o castelo avanca; elevador e tunel teleportam.
  6. esfera no mesmo lugar mata e renasce no inicio.
  7. fogo do joystick comeca; diagonais do joystick andam.
  8. perder a ultima vida mostra fim de jogo e volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "crystal"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/crystal-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_score", "_lives", "_level", "_player_gx",
             "_player_gy", "_player_state", "_game_state",
             "_gems_left", "_gems_collected", "_gems_eaten",
             "_hat_timer", "_item_kind", "_item_gx", "_item_gy",
             "_deaths_count", "_kills_count", "_teleports_count",
             "_tile", "_ents", "_control_joystick_mode", "_ticks"):
    if name not in symbols:
        print("SMOKE TEST: FALHOU (sem simbolo", name,
              "no .map; rode ./build.sh)")
        sys.exit(1)

CASTLE1 = [".00000.", "0011100", "0122210",
           "0111110", "0000000", ".00S00."]


def tile_center(gx, gy, castle=CASTLE1):
    ch = castle[gy][gx]
    h = int(ch) if ch.isdigit() else 0
    return 64 + (gx - gy) * 8, 52 + (gx + gy) * 6 - h * 7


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

    def combo(self, pairs):
        """Aperta uma diagonal (lista de (linha, mascara)) e solta."""
        for line, mask in pairs:
            self.pressed[line] |= mask
        self.run(0.15)
        for line, mask in pairs:
            self.pressed[line] = 0
        self.run(0.45)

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

    def ent(self, i, off):
        return self.m.memory[symbols["_ents"] + i * 16 + off]

    def poke_ent(self, i, state, gx, gy, wait=30000, dur=50,
                 castle=CASTLE1):
        base = symbols["_ents"] + i * 16
        cx, cy = tile_center(gx, gy, castle)
        self.m.memory[base + 1] = state
        self.m.memory[base + 2] = gx
        self.m.memory[base + 3] = gy
        self.m.memory[base + 4] = gx
        self.m.memory[base + 5] = gy
        self.m.memory[base + 6] = 0
        self.m.memory[base + 7] = dur
        for off in (8, 10, 12):
            self.m.memory[base + off] = cx
        for off in (9, 11, 13):
            self.m.memory[base + off] = cy
        self.m.memory[base + 14] = wait & 0xFF
        self.m.memory[base + 15] = (wait >> 8) & 0xFF

    def isolate(self):
        for i in range(5):
            self.poke_ent(i, 0, 0, 1, wait=30000)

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


# diagonais do teclado
KB_UL = [(1, 0x04), (7, 0x02)]          # Q+O: gx-1
KB_UR = [(1, 0x04), (0, 0x04)]          # Q+P: gy-1
KB_DL = [(1, 0x01), (7, 0x02)]          # A+O: gy+1
KB_DR = [(1, 0x01), (0, 0x04)]          # A+P: gx+1


def start_keyboard(isolate=True):
    sim = Sim()
    sim.run(2.5)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(1.0)
    if isolate:
        sim.isolate()
    return sim


# ---------- cenario 1: titulo, M comeca, diagonais, gemas
sim = Sim()
sim.run(2.5)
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
check("titulo desenhado (castelo verde/amarelo/vermelho + azul)",
      sim.colors()[0] > 1500 and sim.colors()[1] > 500
      and sim.colors()[3] > 300 and sim.colors()[2] > 6000,
      str(sim.colors()))
save_images(sim, "/tmp/crystal-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(1.0)
sim.isolate()
gems0 = sim.var("_gems_left")
check("M comeca no modo teclado: castelo 1, 3 vidas, no inicio",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_lives") == 3
      and sim.var("_player_gx") == 3 and sim.var("_player_gy") == 5
      and gems0 > 20,
      "gemas=%d" % gems0)
check("castelo CG6 desenhado (verde + azul + amarelo + vermelho)",
      sim.colors()[0] > 2000 and sim.colors()[2] > 5000
      and sim.colors()[1] > 300 and sim.colors()[3] > 300,
      str(sim.colors()))
sim.combo(KB_UL)                        # Q+O: (2,5) gema
check("Q+O anda cima-esquerda e pega gema (+50)",
      sim.var("_player_gx") == 2 and sim.var("_player_gy") == 5
      and sim.varu("_score") == 50
      and sim.var("_gems_left") == gems0 - 1
      and sim.var("_gems_collected") == 1,
      "pos=(%d,%d) pontos=%d" % (sim.var("_player_gx"),
      sim.var("_player_gy"), sim.varu("_score")))
sim.combo(KB_UR)                        # Q+P: (2,4) gema
check("Q+P anda cima-direita e pega gema",
      sim.var("_player_gx") == 2 and sim.var("_player_gy") == 4
      and sim.varu("_score") == 100)
sim.combo(KB_DL)                        # A+O: volta (2,5)
check("A+O anda baixo-esquerda",
      sim.var("_player_gx") == 2 and sim.var("_player_gy") == 5)
sim.combo(KB_DR)                        # A+P: volta ao inicio (3,5)
check("A+P anda baixo-direita de volta ao inicio",
      sim.var("_player_gx") == 3 and sim.var("_player_gy") == 5)
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x123] == sim.varu("_score") // 100)
# previa: sobe coletando com comedor e esfera ativos
sim.combo(KB_UL)
sim.combo(KB_UR)
sim.combo(KB_UR)
sim.poke_ent(0, 1, 0, 1, dur=15)
sim.poke_ent(2, 1, 6, 1, dur=12)
sim.run(1.2)
check("comedor e esfera ativos na previa",
      sim.ent(0, 1) == 1 and sim.ent(2, 1) == 1)
save_images(sim, PPM)
print("preview.png atualizado")
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: comedor come gema
sim2 = start_keyboard()
gems2 = sim2.var("_gems_left")
sim2.poke_ent(0, 1, 1, 4, dur=1)        # comedor pousa na gema
sim2.run(0.5)
check("comedor de gemas come gemas (sem pontos)",
      sim2.var("_gems_eaten") >= 1
      and sim2.var("_gems_left") == gems2 - sim2.var("_gems_eaten")
      and sim2.varu("_score") == 0,
      "comidas=%d gemas=%d" % (sim2.var("_gems_eaten"),
      sim2.var("_gems_left")))

# ---------- cenario 3: mel +500; abelhas comem o mel
sim3 = start_keyboard()
sim3.poke("_item_kind", 1)              # mel em (2,5)
sim3.poke("_item_gx", 2)
sim3.poke("_item_gy", 5)
sim3.combo(KB_UL)
check("pegar o mel vale +500",
      sim3.varu("_score") == 550 and sim3.var("_item_kind") == 0,
      "pontos=%d" % sim3.varu("_score"))
sim3.poke("_item_kind", 1)              # mel em (5,4)
sim3.poke("_item_gx", 5)
sim3.poke("_item_gy", 4)
sim3.poke_ent(3, 1, 5, 3, dur=1)        # abelhas pousam no mel
# dur=1 pousa na casa atual; poe o destino no mel:
base3 = symbols["_ents"] + 3 * 16
cx, cy = tile_center(5, 4)
sim3.m.memory[base3 + 4] = 5            # ngx
sim3.m.memory[base3 + 5] = 4            # ngy
sim3.m.memory[base3 + 12] = cx          # tx
sim3.m.memory[base3 + 13] = cy          # ty
sim3.run(0.5)
check("abelhas comem o mel e param nele",
      sim3.var("_item_kind") == 0 and sim3.ent(3, 1) == 2,
      "item=%d abelhas estado=%d" % (sim3.var("_item_kind"),
      sim3.ent(3, 1)))

# ---------- cenario 4: chapeu magico derrota a bruxa
sim4 = start_keyboard()
sim4.poke("_item_kind", 2)              # chapeu em (2,5)
sim4.poke("_item_gx", 2)
sim4.poke("_item_gy", 5)
sim4.combo(KB_UL)
check("pegar o chapeu da invencibilidade",
      sim4.var("_hat_timer") > 100 and sim4.var("_item_kind") == 0,
      "chapeu=%d" % sim4.var("_hat_timer"))
score4 = sim4.varu("_score")
sim4.poke_ent(4, 1, 2, 5, dur=50)       # bruxa em cima do urso
sim4.run(0.5)
check("com chapeu, encostar derrota a bruxa (+2000)",
      sim4.var("_kills_count") == 1 and sim4.ent(4, 1) == 0
      and sim4.varu("_score") == score4 + 2000
      and sim4.var("_lives") == 3,
      "pontos=%d" % sim4.varu("_score"))

# ---------- cenario 5: completar castelo; elevador e tunel
sim5 = start_keyboard()
# deixa so a gema de (2,5): limpa o bit de gema das outras
for i in range(42):
    addr = symbols["_tile"] + i
    if i != 5 * 7 + 2:
        sim5.m.memory[addr] &= ~16
sim5.poke("_gems_left", 1)
sim5.combo(KB_UL)                       # pega a ultima gema
check("pegar a ultima gema completa o castelo (+1000)",
      sim5.var("_game_state") == 2 and sim5.varu("_score") == 1050,
      "pontos=%d estado=%d" % (sim5.varu("_score"),
      sim5.var("_game_state")))
sim5.run(4)
sim5.isolate()
check("castelo 2 comeca (inicio em 2,5, gemas novas)",
      sim5.var("_level") == 2 and sim5.var("_game_state") == 0
      and sim5.var("_player_gx") == 2 and sim5.var("_player_gy") == 5
      and sim5.var("_gems_left") > 20,
      "castelo=%d gemas=%d" % (sim5.var("_level"),
      sim5.var("_gems_left")))
sim5.combo(KB_UL)                       # (1,5)
sim5.combo(KB_UR)                       # (1,4) elevador -> (1,1)
check("elevador leva ao plato alto (1,1)",
      sim5.var("_player_gx") == 1 and sim5.var("_player_gy") == 1
      and sim5.var("_teleports_count") >= 1,
      "pos=(%d,%d) teleportes=%d" % (sim5.var("_player_gx"),
      sim5.var("_player_gy"), sim5.var("_teleports_count")))
sim5.combo(KB_UL)                       # (0,1) gema do plato
sim5.run(1.5)                           # espera o cooldown
sim5.combo(KB_DR)                       # (1,1) elevador -> (1,4)
check("elevador traz de volta para baixo (1,4)",
      sim5.var("_player_gx") == 1 and sim5.var("_player_gy") == 4,
      "pos=(%d,%d)" % (sim5.var("_player_gx"),
      sim5.var("_player_gy")))
sim5.run(1.5)
sim5.combo(KB_DR)                       # (2,4)
sim5.combo(KB_DR)                       # (3,4)
sim5.combo(KB_DR)                       # (4,4) tunel -> (5,5)
check("tunel leva para a outra ponta (5,5)",
      sim5.var("_player_gx") == 5 and sim5.var("_player_gy") == 5
      and sim5.var("_teleports_count") >= 3,
      "pos=(%d,%d) teleportes=%d" % (sim5.var("_player_gx"),
      sim5.var("_player_gy"), sim5.var("_teleports_count")))

# ---------- cenario 6: esfera mata e renasce
sim6 = start_keyboard()
sim6.poke_ent(2, 1, 3, 5, dur=50)       # esfera em cima do urso
sim6.run(2.5)
check("esfera de cristal encostando mata e renasce no inicio",
      sim6.var("_lives") == 2 and sim6.var("_deaths_count") == 1
      and sim6.var("_player_gx") == 3 and sim6.var("_player_gy") == 5
      and sim6.var("_game_state") == 0,
      "vidas=%d mortes=%d" % (sim6.var("_lives"),
      sim6.var("_deaths_count")))

# ---------- cenario 7: fogo do joystick, diagonais do joystick
sim7 = Sim()
sim7.run(2.5)
sim7.press(1, 0x20)                     # fogo / tecla 9
sim7.run(1.0)
sim7.isolate()
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var("_lives") == 3
      and sim7.var("_player_gx") == 3)
sim7.combo([(1, 0x02 | 0x08)])          # cima+esquerda: (2,5)
check("joystick cima+esquerda anda e pega gema",
      sim7.var("_player_gx") == 2 and sim7.var("_player_gy") == 5
      and sim7.varu("_score") == 50)
sim7.combo([(1, 0x02 | 0x10)])          # cima+direita: (2,4)
check("joystick cima+direita anda",
      sim7.var("_player_gx") == 2 and sim7.var("_player_gy") == 4)
sim7.combo([(1, 0x04 | 0x08)])          # baixo+esquerda: (2,5)
check("joystick baixo+esquerda anda",
      sim7.var("_player_gx") == 2 and sim7.var("_player_gy") == 5)
sim7.combo([(1, 0x04 | 0x10)])          # baixo+direita: (3,5)
check("joystick baixo+direita volta ao inicio",
      sim7.var("_player_gx") == 3 and sim7.var("_player_gy") == 5)

# ---------- cenario 8: fim de jogo e volta ao titulo
sim8 = start_keyboard()
sim8.poke("_lives", 1)
sim8.poke_ent(2, 1, 3, 5, dur=50)       # esfera mata a ultima vida
sim8.run(3)
check("perder a ultima vida: fim de jogo",
      sim8.var("_lives") == 0, "vidas=%d" % sim8.var("_lives"))
sim8.press(5, 0x02)                     # M volta
sim8.run(2)
check("fogo/M volta para a tela de titulo",
      sim8.var("_level") == 1 and sim8.varu("_score") == 0)
check("nao travou (halted=False)", not sim8.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

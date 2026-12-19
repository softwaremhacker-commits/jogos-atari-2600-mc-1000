#!/usr/bin/env python3
"""Smoke test do binario do TUNNEL RUNNER num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): avancar, virar, bater na
     parede, abrir/fechar o mapa; previa do corredor com Zot.
  2. saida trancada sem a chave; pegar a chave (+500); sair com
     a chave sobe de nivel (labirinto maior).
  3. Zot perto dispara aviso (distancia, nivel de aviso e apito
     no canal B do AY); Zot cacando aproxima; Zot encostando
     mata e renasce no inicio.
  4. fogo do joystick comeca: virar, avancar, recuar pelo bit Q
     (baixo do joystick) e abrir o mapa pelo fogo.
  5. ultima vida perdida: fim de jogo e volta ao titulo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "tunnel-runner"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/tunnel-runner-screen.ppm"
STRIDE = 16
DX = [0, 1, 0, -1]
DY = [-1, 0, 1, 0]
BIT = [1, 2, 4, 8]

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_px", "_py", "_pdir", "_score", "_lives", "_level",
             "_maze_w", "_has_key", "_map_open", "_key_x", "_key_y",
             "_exit_x", "_exit_y", "_zot_count", "_zot_dist",
             "_zot_interval", "_invuln", "_zot_x", "_zot_y",
             "_steps_count", "_bumps_count", "_deaths_count",
             "_levels_done", "_keys_taken", "_locked_count",
             "_warn_level", "_walls", "_control_joystick_mode",
             "_ticks"):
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
        self.max_vol_b = 0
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
            if reg == 9:
                self.max_vol_b = max(self.max_vol_b, value & 0x0F)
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

    def press(self, line, mask, sec=0.25):
        self.pressed[line] = mask
        self.run(sec)
        self.pressed[line] = 0
        self.run(0.4)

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

    def wall(self, x, y, d):
        return bool(self.m.memory[symbols["_walls"] + y * STRIDE + x]
                    & BIT[d])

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
    checks.append(bool(ok))
    print(("OK  " if ok else "FALHA"), name, detail)


def press_until(sim, line, mask, cond, timeout=3.0):
    """Segura a tecla ate o efeito aparecer (quadros de redesenho
    podem passar de 0,5 s; toque de tempo fixo seria perdido)."""
    sim.pressed[line] = mask
    waited = 0.0
    while waited < timeout and not cond(sim):
        sim.run(0.1)
        waited += 0.1
    sim.pressed[line] = 0
    sim.run(0.4)


def poke_hold(sim, values, sec=0.25):
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
    sim.run(sec, sample=sample)


def start_keyboard():
    sim = Sim()
    sim.run(4)                  # titulo leva ~2,5 s para desenhar
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def open_dir(sim, x, y):
    for d in range(4):
        if not sim.wall(x, y, d):
            return d
    return None


def wall_dir(sim, x, y):
    for d in range(4):
        if sim.wall(x, y, d):
            return d
    return None


def step_into(sim, tx, ty):
    """Posiciona o jogador vizinho de (tx,ty), virado para la, e
    avanca com Q (modo teclado) para entrar na celula."""
    for d in range(4):
        if not sim.wall(tx, ty, (d + 2) & 3):
            poke_hold(sim, {"_px": tx - DX[d], "_py": ty - DY[d],
                            "_pdir": d, "_invuln": 999}, 0.2)
            press_until(sim, 1, 0x04,
                        lambda s: (s.var("_px"), s.var("_py"))
                        == (tx, ty))    # Q avanca ate entrar
            sim.run(0.3)
            return True
    return False


# ---------- cenario 1: titulo, M comeca, andar/virar/bater/mapa
sim = Sim()
sim.run(4)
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
check("tela de titulo desenhada (corredor + paineis azuis/amarelos)",
      sim.colors()[2] > 4000 and sim.colors()[1] > 1000,
      str(sim.colors()))
best = (0, None)
for _ in range(30):
    sim.run(0.02)
    yellow = sum(1 for y in range(178, 190) for x in range(116)
                 if sim.pixel(x, y) == 1)
    if yellow > best[0]:
        best = (yellow, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class SnapTitle:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(SnapTitle(), "/tmp/tunnel-runner-title.ppm",
            "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: nivel 1, 8x8, 3 vidas, 2 Zots",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_maze_w") == 8
      and sim.var("_lives") == 3 and sim.var("_zot_count") == 2
      and sim.var("_px") == 0 and sim.var("_py") == 0,
      "nivel=%d maze=%d vidas=%d zots=%d" % (sim.var("_level"),
      sim.var("_maze_w"), sim.var("_lives"), sim.var("_zot_count")))
check("corredor CG6 desenhado (azul + amarelo + verde)",
      sim.colors()[2] > 3000 and sim.colors()[1] > 2000
      and sim.colors()[0] > 1000, str(sim.colors()))
check("chave e saida longe do inicio e distintas",
      (sim.var("_key_x"), sim.var("_key_y")) != (0, 0)
      and (sim.var("_exit_x"), sim.var("_exit_y")) != (0, 0)
      and (sim.var("_key_x"), sim.var("_key_y"))
      != (sim.var("_exit_x"), sim.var("_exit_y")),
      "chave=%d,%d saida=%d,%d" % (sim.var("_key_x"), sim.var("_key_y"),
      sim.var("_exit_x"), sim.var("_exit_y")))

# avancar por uma abertura, virar, bater na parede
d = open_dir(sim, 0, 0)
poke_hold(sim, {"_px": 0, "_py": 0, "_pdir": d, "_invuln": 999}, 0.2)
steps0 = sim.var("_steps_count")
press_until(sim, 1, 0x04,
            lambda s: s.var("_steps_count") > steps0)
check("Q avanca pelo corredor aberto",
      sim.var("_steps_count") > steps0
      and (sim.var("_px"), sim.var("_py")) == (DX[d], DY[d]),
      "pos=%d,%d passos=%d" % (sim.var("_px"), sim.var("_py"),
      sim.var("_steps_count")))
pdir0 = sim.var("_pdir")
press_until(sim, 0, 0x04,
            lambda s: s.var("_pdir") != pdir0)  # P vira a direita
check("P vira 90 graus a direita",
      sim.var("_pdir") == (pdir0 + 1) & 3,
      "rumo %d -> %d" % (pdir0, sim.var("_pdir")))
press_until(sim, 7, 0x02,
            lambda s: s.var("_pdir") == pdir0)  # O vira a esquerda
check("O vira 90 graus a esquerda (volta)",
      sim.var("_pdir") == pdir0,
      "rumo=%d" % sim.var("_pdir"))
wd = wall_dir(sim, sim.var("_px"), sim.var("_py"))
pos0 = (sim.var("_px"), sim.var("_py"))
poke_hold(sim, {"_pdir": wd, "_invuln": 999}, 0.2)
bumps0 = sim.var("_bumps_count")
steps0 = sim.var("_steps_count")
press_until(sim, 1, 0x04,
            lambda s: s.var("_bumps_count") > bumps0)
check("avancar contra a parede bate e nao anda",
      sim.var("_bumps_count") > bumps0
      and sim.var("_steps_count") == steps0
      and (sim.var("_px"), sim.var("_py")) == pos0,
      "batidas=%d pos=%d,%d" % (sim.var("_bumps_count"),
      sim.var("_px"), sim.var("_py")))

# mapa abre e fecha pelo fogo (M no modo teclado)
press_until(sim, 5, 0x02, lambda s: s.var("_map_open") == 1)
check("M (fogo) abre o mapa do labirinto",
      sim.var("_map_open") == 1 and sim.colors()[0] > 2000
      and sim.colors()[3] > 20,
      "mapa=%d cores=%s" % (sim.var("_map_open"), sim.colors()))
sim.run(1.0)                    # espera a camada do mapa desenhar
press_until(sim, 5, 0x02, lambda s: s.var("_map_open") == 0)
check("M fecha o mapa e volta ao corredor",
      sim.var("_map_open") == 0, "mapa=%d" % sim.var("_map_open"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa: corredor reto com Zot a frente e chave ao fundo
walls_addr = symbols["_walls"]
for x in range(4):
    mem[walls_addr + x] = 1 | 4         # N e S fechados na fileira 0
mem[walls_addr + 0] |= 8                # O fechado no inicio
mem[walls_addr + 3] |= 2                # L fechado no fundo


def preview_setup(s):
    s.poke("_px", 0); s.poke("_py", 0); s.poke("_pdir", 1)
    s.poke("_invuln", 999); s.poke("_map_open", 0)
    s.poke("_has_key", 0)
    s.poke("_key_x", 3); s.poke("_key_y", 0)
    s.poke("_exit_x", 7); s.poke("_exit_y", 7)
    s.poke("_zot_x", 2, 0); s.poke("_zot_y", 0, 0)
    s.poke("_zot_x", 7, 1); s.poke("_zot_y", 7, 1)
    s.poke("_score", 54321)             # placar de 6 digitos no HUD


sim.run(0.4, sample=preview_setup)
best = (0, None)
for _ in range(20):
    sim.run(0.02, sample=preview_setup)
    red = sim.colors()[3]
    if red > best[0]:
        best = (red, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
check("placar de 6 digitos desenhado sem estourar o buffer",
      sim.varu("_score") == 54321, str(sim.varu("_score")))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# ---------- cenario 2: saida trancada, chave, sair e subir nivel
sim2 = start_keyboard()
step_into(sim2, sim2.var("_exit_x"), sim2.var("_exit_y"))
check("saida sem a chave fica trancada (nivel nao sobe)",
      sim2.var("_locked_count") >= 1 and sim2.var("_level") == 1
      and sim2.var("_has_key") == 0,
      "trancadas=%d nivel=%d" % (sim2.var("_locked_count"),
      sim2.var("_level")))
score0 = sim2.varu("_score")
step_into(sim2, sim2.var("_key_x"), sim2.var("_key_y"))
check("pegar a chave (+500)",
      sim2.var("_has_key") == 1 and sim2.var("_keys_taken") == 1
      and sim2.varu("_score") >= score0 + 500,
      "chave=%d pontos=%d" % (sim2.var("_has_key"),
      sim2.varu("_score")))
step_into(sim2, sim2.var("_exit_x"), sim2.var("_exit_y"))
sim2.run(0.5)
check("sair com a chave sobe de nivel, labirinto maior (10x10)",
      sim2.var("_level") == 2 and sim2.var("_maze_w") == 10
      and sim2.var("_levels_done") == 1 and sim2.var("_has_key") == 0,
      "nivel=%d maze=%d feitos=%d" % (sim2.var("_level"),
      sim2.var("_maze_w"), sim2.var("_levels_done")))

# ---------- cenario 3: aviso de proximidade, cacada e morte
sim3 = start_keyboard()
# Zot na celula vizinha aberta: aviso maximo + apito no canal B
d = open_dir(sim3, 0, 0)
zx, zy = DX[d], DY[d]
sim3.max_vol_b = 0


def zot_near(s):
    s.poke("_px", 0); s.poke("_py", 0); s.poke("_invuln", 999)
    s.poke("_zot_x", zx, 0); s.poke("_zot_y", zy, 0)
    s.poke("_zot_x", 7, 1); s.poke("_zot_y", 7, 1)


sim3.run(1.0, sample=zot_near)
check("Zot a 1 celula: distancia e aviso maximo",
      sim3.var("_zot_dist") == 1 and sim3.var("_warn_level") == 2,
      "dist=%d aviso=%d" % (sim3.var("_zot_dist"),
      sim3.var("_warn_level")))
check("apito de aviso no canal B do AY (volume alto)",
      sim3.max_vol_b >= 8, "vol_b_max=%d" % sim3.max_vol_b)
# cacada: Zot longe aproxima sozinho pelos corredores
poke_hold(sim3, {"_px": 0, "_py": 0, "_invuln": 999,
                 "_zot_x": 7, "_zot_y": 7}, 0.2)
sim3.poke("_zot_x", 7, 1)
sim3.poke("_zot_y", 0, 1)
sim3.run(0.3, sample=lambda s: (s.poke("_px", 0), s.poke("_py", 0),
                                s.poke("_invuln", 999)))
dist0 = sim3.var("_zot_dist")
sim3.run(8.0, sample=lambda s: (s.poke("_px", 0), s.poke("_py", 0),
                                s.poke("_invuln", 999)))
check("Zot caca pelos corredores e aproxima",
      sim3.var("_zot_dist") < dist0,
      "dist %d -> %d" % (dist0, sim3.var("_zot_dist")))
# morte: Zot encosta sem invulnerabilidade
lives0 = sim3.var("_lives")


def zot_kills(s):
    if s.var("_lives") == lives0:
        s.poke("_invuln", 0)
        s.poke("_zot_x", s.var("_px"), 0)
        s.poke("_zot_y", s.var("_py"), 0)


sim3.run(2.0, sample=zot_kills)
check("Zot encostando mata (perde vida)",
      sim3.var("_lives") == lives0 - 1
      and sim3.var("_deaths_count") >= 1,
      "vidas=%d mortes=%d" % (sim3.var("_lives"),
      sim3.var("_deaths_count")))
sim3.run(2.5)
check("renasce no inicio com invulnerabilidade",
      sim3.var("_px") == 0 and sim3.var("_py") == 0
      and sim3.var("_invuln") > 0,
      "pos=%d,%d invuln=%d" % (sim3.var("_px"), sim3.var("_py"),
      sim3.var("_invuln")))

# ---------- cenario 4: fogo do joystick comeca (modo joystick)
sim4 = Sim()
sim4.run(4)
sim4.press(1, 0x20)                     # fogo / tecla 9
sim4.run(0.5)
check("fogo comeca no modo joystick",
      sim4.var("_control_joystick_mode") == 1
      and sim4.var("_lives") == 3 and sim4.var("_level") == 1)
pdir0 = sim4.var("_pdir")
press_until(sim4, 1, 0x10,
            lambda s: s.var("_pdir") != pdir0)  # joy direita vira
check("joystick direita vira 90 graus",
      sim4.var("_pdir") == (pdir0 + 1) & 3,
      "rumo %d -> %d" % (pdir0, sim4.var("_pdir")))
d = open_dir(sim4, 0, 0)
poke_hold(sim4, {"_px": 0, "_py": 0, "_pdir": d, "_invuln": 999}, 0.2)
steps0 = sim4.var("_steps_count")
press_until(sim4, 1, 0x02,
            lambda s: s.var("_steps_count") > steps0)
check("joystick cima avanca",
      sim4.var("_steps_count") > steps0
      and (sim4.var("_px"), sim4.var("_py")) == (DX[d], DY[d]),
      "pos=%d,%d" % (sim4.var("_px"), sim4.var("_py")))
steps0 = sim4.var("_steps_count")
press_until(sim4, 1, 0x04,
            lambda s: s.var("_steps_count") > steps0)
check("joystick baixo (bit Q) recua sem virar",
      sim4.var("_steps_count") > steps0
      and (sim4.var("_px"), sim4.var("_py")) == (0, 0)
      and sim4.var("_pdir") == d,
      "pos=%d,%d rumo=%d" % (sim4.var("_px"), sim4.var("_py"),
      sim4.var("_pdir")))
press_until(sim4, 1, 0x20,
            lambda s: s.var("_map_open") == 1)  # fogo abre o mapa
check("fogo do joystick abre o mapa",
      sim4.var("_map_open") == 1, "mapa=%d" % sim4.var("_map_open"))
check("nao travou (halted=False)", not sim4.m.halted)

# ---------- cenario 5: fim de jogo e volta ao titulo
sim5 = start_keyboard()
sim5.poke("_lives", 1)


def zot_kills5(s):
    if s.var("_lives") == 1:
        s.poke("_invuln", 0)
        s.poke("_zot_x", s.var("_px"), 0)
        s.poke("_zot_y", s.var("_py"), 0)


sim5.run(2.0, sample=zot_kills5)
sim5.run(3.0)
check("ultima vida perdida: fim de jogo",
      sim5.var("_lives") == 0 and sim5.var("_deaths_count") >= 1,
      "vidas=%d mortes=%d" % (sim5.var("_lives"),
      sim5.var("_deaths_count")))
sim5.press(5, 0x02)                     # M volta ao titulo
sim5.run(1.0)
sim5.press(5, 0x02)                     # M comeca de novo
sim5.run(0.5)
check("volta ao titulo e recomeca com 3 vidas",
      sim5.var("_lives") == 3 and sim5.var("_level") == 1
      and sim5.varu("_score") == 0,
      "vidas=%d nivel=%d pontos=%d" % (sim5.var("_lives"),
      sim5.var("_level"), sim5.varu("_score")))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

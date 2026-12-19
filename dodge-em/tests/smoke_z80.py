#!/usr/bin/env python3
"""Smoke test do binario do Dodge 'Em num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192, 2 bits/pixel, 32 bytes/linha).
Variaveis do jogo sao lidas da memoria pelos enderecos do .map.
O placar (_score10) e em unidades de 10 pontos.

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
  1. titulo (CG6), M comeca no modo teclado: carro anda
     sozinho e coleta ponto, A troca de pista na passagem,
     M acelera, parede segura fora da passagem, Q volta para
     a pista externa, inimigo persegue ate a pista do jogador,
     batida forcada tira vida e mantem os pontos comidos,
     arena limpa forcada com morte no nivel nao da bonus e
     sobe para o nivel 2 (2 inimigos), arena limpa sem morte
     da bonus de 500 e sobe para o nivel 3 (3 inimigos),
     batida com 1 vida acaba o jogo e M volta ao titulo.
     Previews daqui. (Limpar a arena e forcado via _dots_left;
     a coleta ponto a ponto e conferida no comeco.)
  2. fogo do joystick comeca (modo joystick): baixo (bit Q)
     troca de pista na passagem e fogo acelera.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "dodgeem"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/dodgeem-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_score10", "_hi_score10", "_lives",
             "_level", "_dots_left", "_dots_eaten", "_crashes",
             "_deaths_level", "_bonus_last", "_enemies_active",
             "_pause_kind", "_player_x", "_player_y", "_player_lane",
             "_player_speed", "_enemy_x", "_enemy_y", "_enemy_lane",
             "_car_x16", "_car_y16", "_car_lane", "_car_dir",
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

    def var(self, name):
        addr = symbols[name]
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def poke_car(self, array, i, value):
        addr = symbols[array] + i * 2
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def car_var(self, array, i):
        addr = symbols[array] + i * 2
        value = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return value - 0x10000 if value & 0x8000 else value

    def pixel(self, x, y):
        b = self.m.memory[0x8000 + y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3

    def count_color(self, color, y0=0, y1=192):
        return sum(1 for y in range(y0, y1) for x in range(128)
                   if self.pixel(x, y) == color)


# paleta CG6 CSS=0: verde/amarelo/azul/vermelho
PAL0 = [(0, 200, 0), (240, 220, 0), (0, 60, 220), (220, 30, 30)]


def save_images(sim, ppm_path, png="preview.png", palette=PAL0):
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


def wait_for(sim, cond, timeout=10.0):
    t = 0.0
    while t < timeout:
        if cond(sim):
            return True
        sim.run(0.1)
        t += 0.1
    return cond(sim)


def poke_hold(sim, values, sec=0.25):
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
    sim.run(sec, sample=sample)


def force_crash(sim):
    """Segura o inimigo 1 em cima do jogador ate bater."""
    def sample(s):
        s.poke_car("_car_x16", 1, s.car_var("_car_x16", 0))
        s.poke_car("_car_y16", 1, s.car_var("_car_y16", 0))
        s.poke_car("_car_lane", 1, s.car_var("_car_lane", 0))
    sim.run(0.4, sample=sample)


# ---------- cenario 1: titulo e jogo no teclado
sim = Sim()
sim.run(2.5)
check("video CG6 CSS=0 no titulo (porta 0x80=0x98)",
      sim.video_mode == 0x98, hex(sim.video_mode or 0))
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
check("titulo com arena desenhada (pistas amarelas, carros)",
      sim.count_color(1) > 3000 and sim.count_color(2) > 50
      and sim.count_color(3) > 100,
      "amarelo=%d azul=%d vermelho=%d" % (
          sim.count_color(1), sim.count_color(2), sim.count_color(3)))
save_images(sim, "/tmp/dodgeem-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
ok = wait_for(sim, lambda s: s.var("_game_state") == 1
              and s.var("_pause_kind") == 0)
check("M comeca no modo teclado, nivel 1, 3 vidas, 100 pontos",
      ok and sim.var("_control_joystick_mode") == 0
      and sim.var("_level") == 1 and sim.var("_lives") == 3
      and sim.var("_dots_left") == 100
      and sim.var("_enemies_active") == 1
      and sim.var("_player_lane") == 0,
      "nivel=%d vidas=%d pontos=%d" % (sim.var("_level"),
                                       sim.var("_lives"),
                                       sim.var("_dots_left")))
x0, ex0 = sim.var("_player_x"), sim.var("_enemy_x")
sim.run(0.2)
check("carro anda sozinho e coleta ponto (placar sobe)",
      sim.var("_player_x") > x0 and sim.var("_score10") >= 1
      and sim.var("_dots_left") < 100,
      "x %d->%d placar=%d0 restam=%d" % (
          x0, sim.var("_player_x"), sim.var("_score10"),
          sim.var("_dots_left")))
check("inimigo anda no sentido contrario (baixo, p/ leste)",
      sim.var("_enemy_x") > ex0 and sim.var("_enemy_lane") == 2,
      "inimigo x %d->%d pista=%d" % (ex0, sim.var("_enemy_x"),
                                     sim.var("_enemy_lane")))

sim.pressed[1] = 0x01               # A: para dentro na passagem
for _ in range(150):                # solta ao entrar na pista 1,
    if sim.var("_player_lane") >= 1:  # antes da proxima passagem
        break
    sim.run(0.02)
sim.pressed[1] = 0
sim.run(0.3)
check("A troca de pista na passagem (0 -> 1)",
      sim.var("_player_lane") == 1 and sim.var("_player_y") == 36,
      "pista=%d y=%d" % (sim.var("_player_lane"),
                         sim.var("_player_y")))
sim.hold(5, 0x02, 1.0)              # M acelera
check("botao (M) acelera acima da velocidade base",
      sim.var("_player_speed") > 45,
      "vel=%d" % sim.var("_player_speed"))

for _ in range(100):                # espera carros desenhados
    sim.run(0.01)
    if sim.count_color(2, 16) > 40 and sim.count_color(3, 16) > 30:
        break
snapshot = bytes(sim.m.memory[0x8000:0x8000 + 6144])


class Snap:
    def pixel(self, x, y):
        b = snapshot[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# parede segura: na pista 0 longe da passagem, A nao troca
def hold_player_top(s):
    s.poke_car("_car_lane", 0, 0)
    s.poke_car("_car_dir", 0, 0)
    s.poke_car("_car_x16", 0, 90 << 4)
    s.poke_car("_car_y16", 0, 24 << 4)
sim.pressed[1] = 0x01               # A segurado
sim.run(0.2, sample=hold_player_top)
sim.run(0.2)
sim.pressed[1] = 0
check("parede segura fora da passagem (continua na pista 0)",
      sim.var("_player_lane") == 0,
      "pista=%d pos=(%d,%d)" % (sim.var("_player_lane"),
                                sim.var("_player_x"),
                                sim.var("_player_y")))

# Q volta para fora: pista 1 antes da passagem do topo
def hold_player_lane1(s):
    s.poke_car("_car_lane", 0, 1)
    s.poke_car("_car_dir", 0, 0)
    s.poke_car("_car_x16", 0, 32 << 4)
    s.poke_car("_car_y16", 0, 36 << 4)
sim.pressed[1] = 0x04               # Q (sobe, modo teclado)
sim.run(0.2, sample=hold_player_lane1)
wait_for(sim, lambda s: s.var("_player_lane") == 0, 3.0)
sim.pressed[1] = 0
sim.run(0.3)
check("Q troca de pista para fora na passagem (1 -> 0)",
      sim.var("_player_lane") == 0 and sim.var("_player_y") == 24,
      "pista=%d y=%d" % (sim.var("_player_lane"),
                         sim.var("_player_y")))

# perseguicao: inimigo mira a pista do jogador
seen = {"min_diff": 9, "lanes": set()}
def track(s):
    seen["lanes"].add(s.var("_enemy_lane"))
    d = abs(s.var("_enemy_lane") - s.var("_player_lane"))
    if d < seen["min_diff"]:
        seen["min_diff"] = d
sim.run(8, sample=track)
check("inimigo troca de pista para interceptar (chega a sua)",
      seen["min_diff"] == 0 and len(seen["lanes"]) > 1,
      "pistas do inimigo=%s menor diferenca=%d" % (
          sorted(seen["lanes"]), seen["min_diff"]))

wait_for(sim, lambda s: s.var("_pause_kind") == 0)
dots_before = sim.var("_dots_left")
lives_before = sim.var("_lives")
force_crash(sim)
check("batida tira uma vida",
      sim.var("_lives") == lives_before - 1
      and sim.var("_crashes") >= 1
      and sim.var("_deaths_level") >= 1,
      "vidas %d->%d batidas=%d" % (lives_before, sim.var("_lives"),
                                   sim.var("_crashes")))
ok = wait_for(sim, lambda s: s.var("_pause_kind") == 0
              and s.var("_game_state") == 1)
check("renasce com os pontos comidos mantidos",
      ok and sim.var("_dots_left") <= dots_before,
      "restam=%d (antes %d)" % (sim.var("_dots_left"), dots_before))

# limpar com morte no nivel: sem bonus, nivel 2 com 2 inimigos
sim.poke("_dots_left", 0)
sim.run(0.5)
check("arena limpa com morte no nivel nao da bonus",
      sim.var("_pause_kind") == 3 and sim.var("_bonus_last") == 0,
      "pausa=%d bonus=%d" % (sim.var("_pause_kind"),
                             sim.var("_bonus_last")))
ok = wait_for(sim, lambda s: s.var("_level") == 2
              and s.var("_pause_kind") == 0, 20.0)
check("avanca ao nivel 2 com 2 inimigos e arena cheia",
      ok and sim.var("_enemies_active") == 2
      and sim.var("_dots_left") > 90,
      "nivel=%d inimigos=%d restam=%d" % (
          sim.var("_level"), sim.var("_enemies_active"),
          sim.var("_dots_left")))

# limpar sem morrer: bonus de 500, nivel 3 com 3 inimigos
score_before = sim.var("_score10")
sim.poke("_dots_left", 0)
sim.run(0.5)
check("arena limpa sem morrer da bonus de 500",
      sim.var("_pause_kind") == 3 and sim.var("_bonus_last") == 500
      and sim.var("_score10") >= score_before + 50,
      "bonus=%d placar %d0->%d0" % (sim.var("_bonus_last"),
                                    score_before,
                                    sim.var("_score10")))
check("placar espelhado no modo de jogo",
      sim.m.memory[0x123] == (sim.var("_score10") * 10) & 0xFF
      and sim.m.memory[0x124] == ((sim.var("_score10") * 10) >> 8) & 0xFF,
      "%d" % (sim.m.memory[0x123] | (sim.m.memory[0x124] << 8)))
ok = wait_for(sim, lambda s: s.var("_level") == 3
              and s.var("_pause_kind") == 0, 20.0)
check("avanca ao nivel 3 com 3 inimigos",
      ok and sim.var("_enemies_active") == 3,
      "nivel=%d inimigos=%d" % (sim.var("_level"),
                                sim.var("_enemies_active")))

# fim de jogo: 1 vida e batida forcada
sim.poke("_lives", 1)
force_crash(sim)
ok = wait_for(sim, lambda s: s.var("_game_state") == 2)
check("batida com a ultima vida acaba o jogo",
      ok and sim.var("_lives") == 0
      and sim.var("_hi_score10") >= sim.var("_score10"),
      "estado=%d recorde=%d0" % (sim.var("_game_state"),
                                 sim.var("_hi_score10")))
sim.run(1.5)                        # painel de fim desenhado
sim.press(5, 0x02)                  # M volta ao titulo
ok = wait_for(sim, lambda s: s.var("_game_state") == 0, 5.0)
check("fogo volta ao titulo", ok,
      "estado=%d" % sim.var("_game_state"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: fogo do joystick comeca
sim2 = Sim()
sim2.run(2.5)
sim2.press(1, 0x20)                 # fogo / tecla 9
ok = wait_for(sim2, lambda s: s.var("_game_state") == 1
              and s.var("_pause_kind") == 0)
check("fogo comeca no modo joystick",
      ok and sim2.var("_control_joystick_mode") == 1)
sim2.pressed[1] = 0x04              # joystick baixo (Q): p/ dentro
for _ in range(150):
    if sim2.var("_player_lane") >= 1:
        break
    sim2.run(0.02)
sim2.pressed[1] = 0
sim2.run(0.3)
check("joystick baixo troca de pista na passagem (0 -> 1)",
      sim2.var("_player_lane") == 1,
      "pista=%d" % sim2.var("_player_lane"))
sim2.hold(1, 0x20, 1.0)             # fogo acelera
check("fogo do joystick acelera",
      sim2.var("_player_speed") > 45,
      "vel=%d" % sim2.var("_player_speed"))
check("nao travou (halted=False)", not sim2.m.halted)
check("sem violacao de direcao do AY (joystick)",
      sim2.direction_violations == 0, str(sim2.direction_violations))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

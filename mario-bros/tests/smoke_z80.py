#!/usr/bin/env python3
"""Smoke test do binario do Mario Bros. num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): 3 vidas/fase 1/POW 3, bicho
     sai do cano, P corre, M pula.
  2. bater por baixo vira a tartaruga; encostar chuta (+800),
     placar espelhado.
  3. caranguejo: primeiro golpe so enfurece, segundo vira.
  4. mosca pousada vira com a batida.
  5. POW vira os pousados e gasta um uso; bola de fogo morre
     com batida na plataforma sob ela (+200).
  6. moeda sai do cano e e recolhida (+800); bicho que sai
     pelo cano de baixo volta para a fila; encostar num bicho
     andando custa uma vida.
  7. fogo do joystick comeca (modo joystick): direita corre,
     fogo pula.
  8. limpar a fase 2 entra na fase bonus de moedas; recolher
     moeda do bonus e o fim do tempo avancam para a fase 4.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "mariobros"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/mariobros-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_hero_fx", "_hero_fy", "_hero_vx",
             "_hero_vy", "_score", "_lives", "_phase", "_enemy_count",
             "_to_spawn", "_jumps_count", "_bumps_count",
             "_kicks_count", "_deaths", "_coins_collected",
             "_fireballs_down", "_pow_uses", "_bonus_mode",
             "_bonus_timer", "_bonus_coins_left", "_fireball_on",
             "_coin_on", "_coin_timer", "_fire_timer", "_en_state",
             "_en_type", "_en_dir", "_en_hits", "_en_ground",
             "_en_fx", "_en_fy", "_en_vx", "_en_vy", "_fire_state",
             "_fire_fx", "_fire_fy", "_fire_vx", "_fire_vy",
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

    def varu(self, name):
        addr = symbols[name]
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def poke(self, name, value):
        addr = symbols[name]
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def poke_arr(self, name, idx, value):
        addr = symbols[name] + idx * 2
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def var_b(self, name):
        v = self.m.memory[symbols[name]]
        return v - 256 if v & 0x80 else v

    def poke_b(self, name, idx, value):
        self.m.memory[symbols[name] + idx] = value & 0xFF

    def arr_b(self, name, idx):
        v = self.m.memory[symbols[name] + idx]
        return v - 256 if v & 0x80 else v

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


def poke_hold(sim, values, sec=0.25):
    def sample(s):
        for name, value in values.items():
            if isinstance(name, tuple) and name[0] == "b":
                s.poke_b(name[1], name[2], value)
            elif isinstance(name, tuple):
                s.poke_arr(name[0], name[1], value)
            else:
                s.poke(name, value)
    sim.run(sec, sample=sample)


def start_keyboard():
    sim = Sim()
    sim.run(2)
    sim.press(5, 0x02)                  # M comeca (teclado)
    sim.run(0.5)
    return sim


def force_enemy(sim, slot, typ, x, y, plat, direction=1):
    """Coloca um bicho andando numa plataforma (y = topo dela)."""
    sim.poke_b("_en_state", slot, 2)
    sim.poke_b("_en_type", slot, typ)
    sim.poke_b("_en_dir", slot, direction)
    sim.poke_b("_en_hits", slot, 0)
    sim.poke_b("_en_ground", slot, plat)
    sim.poke_arr("_en_fx", slot, x << 4)
    sim.poke_arr("_en_fy", slot, (y - 12) << 4)
    sim.poke_arr("_en_vx", slot, 0)
    sim.poke_arr("_en_vy", slot, 0)


def hold_enemy(slot, x, y):
    return {("_en_fx", slot): x << 4, ("_en_fy", slot): (y - 12) << 4,
            ("_en_vx", slot): 0, ("_en_vy", slot): 0}


def jump_bump(sim, hold):
    """Jogador no chao pula (M) segurando valores via sample."""
    def sample(s):
        for name, value in hold.items():
            s.poke_arr(name[0], name[1], value)
    sim.pressed[5] = 0x02               # M: pula
    sim.run(0.25, sample=sample)
    sim.pressed[5] = 0
    sim.run(0.75, sample=sample)


# ---------- cenario 1: titulo, M comeca, correr/pular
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
check("tela de titulo desenhada (esgoto azul + plataformas)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 500
      and sim.colors()[1] > 800,
      str(sim.colors()))
# melhor quadro do titulo (texto do convite inteiro desenhado)
best_t = (0, None)
for _ in range(40):
    sim.run(0.03)
    n = sum(1 for yy in range(177, 183) for xx in range(128)
            if sim.pixel(xx, yy) == 1)
    if n > best_t[0]:
        best_t = (n, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class SnapT:
    def pixel(self, x, y):
        b = best_t[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(SnapT(), "/tmp/mariobros-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: 3 vidas, fase 1, POW 3, 0 pontos",
      sim.var("_control_joystick_mode") == 0
      and sim.var_b("_lives") == 3 and sim.var_b("_phase") == 1
      and sim.var_b("_pow_uses") == 3 and sim.varu("_score") == 0,
      "vidas=%d fase=%d pow=%d" % (sim.var_b("_lives"),
      sim.var_b("_phase"), sim.var_b("_pow_uses")))
check("esgoto CG6 desenhado (azul + verde + amarelo + vermelho)",
      sim.colors()[2] > 8000 and sim.colors()[0] > 500
      and sim.colors()[1] > 800 and sim.colors()[3] > 200,
      str(sim.colors()))
sim.run(2)
check("bicho saiu do cano de cima",
      sim.var_b("_enemy_count") >= 1,
      "bichos=%d" % sim.var_b("_enemy_count"))
x0 = sim.var("_hero_x")
sim.hold(0, 0x04, 0.6)                  # P corre no chao
check("P corre para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
sim.run(0.5)
y0 = sim.var("_hero_y")
jumps0 = sim.var_b("_jumps_count")
min_y = [y0]
sim.pressed[5] = 0x02                   # M pula
sim.run(0.4, sample=lambda s: min_y.__setitem__(
    0, min(min_y[0], s.var("_hero_y"))))
sim.pressed[5] = 0
sim.run(1.2, sample=lambda s: min_y.__setitem__(
    0, min(min_y[0], s.var("_hero_y"))))
check("M pula (sobe e pousa de volta)",
      sim.var_b("_jumps_count") >= jumps0 + 1
      and min_y[0] <= y0 - 12
      and abs(sim.var("_hero_y") - y0) <= 2,
      "pulos=%d hero_y %d -> min %d -> %d" %
      (sim.var_b("_jumps_count"), y0, min_y[0], sim.var("_hero_y")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# previa de jogo: maquina fresca, jogador na plataforma do meio,
# com tartaruga, caranguejo, mosca, moeda e bola de fogo em cena
sim = start_keyboard()
force_enemy(sim, 0, 0, 16, 48, 0)
force_enemy(sim, 1, 1, 96, 112, 4, -1)
force_enemy(sim, 2, 2, 40, 144, 5)
force_enemy(sim, 3, 3, 84, 84, 2)
sim.poke_arr("_en_fy", 3, 72 << 4)
sim.poke_b("_fire_state", 0, 1)
sim.poke_arr("_fire_fx", 0, 18 << 4)
sim.poke_arr("_fire_fy", 0, 96 << 4)
sim.poke_arr("_fire_vx", 0, 16)
sim.poke_arr("_fire_vy", 0, 6)
poke_hold(sim, {"_hero_fx": 58 << 4, "_hero_fy": 68 << 4,
                "_hero_vx": 0, "_hero_vy": 0}, 0.3)
sim.run(1)
best = (-1, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
for _ in range(30):
    sim.run(0.03, sample=lambda s: (
        s.poke("_hero_fx", 58 << 4), s.poke("_hero_fy", 68 << 4),
        s.poke("_hero_vx", 0), s.poke("_hero_vy", 0)))
    hx, hy = sim.var("_hero_x"), sim.var("_hero_y")
    score_img = sum(1 for yy in range(hy, hy + 12)
                    for xx in range(hx, hx + 12)
                    if sim.pixel(xx, yy) in (1, 3))
    if score_img > best[0]:
        best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))


class Snap:
    def pixel(self, x, y):
        b = best[1][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")

# ---------- cenario 2: bater por baixo vira; encostar chuta
sim2 = start_keyboard()
sim2.run(1)
force_enemy(sim2, 0, 0, 40, 144, 5)     # tartaruga na plat. central
poke_hold(sim2, {"_hero_fx": 40 << 4, "_hero_fy": 164 << 4,
                 "_hero_vx": 0, "_hero_vy": 0}, 0.2)
jump_bump(sim2, hold_enemy(0, 40, 144))
check("bater por baixo vira a tartaruga",
      sim2.arr_b("_en_state", 0) == 3
      and sim2.var_b("_bumps_count") >= 1,
      "estado=%d batidas=%d" % (sim2.arr_b("_en_state", 0),
      sim2.var_b("_bumps_count")))
poke_hold(sim2, {"_hero_fx": 40 << 4, "_hero_fy": 132 << 4,
                 "_hero_vx": 0, "_hero_vy": 0}, 0.4)
sim2.run(0.3)
check("encostar no bicho virado chuta (+800)",
      sim2.var_b("_kicks_count") >= 1 and sim2.varu("_score") >= 800,
      "chutes=%d pontos=%d" % (sim2.var_b("_kicks_count"),
      sim2.varu("_score")))
check("placar espelhado no modo de jogo (MC_SCOREA)",
      sim2.m.memory[0x123] == sim2.varu("_score") // 100,
      "MC_SCOREA=%d" % sim2.m.memory[0x123])

# ---------- cenario 3: caranguejo precisa de dois golpes
sim3 = start_keyboard()
sim3.run(1)
force_enemy(sim3, 0, 1, 40, 144, 5)     # caranguejo
poke_hold(sim3, {"_hero_fx": 40 << 4, "_hero_fy": 164 << 4,
                 "_hero_vx": 0, "_hero_vy": 0}, 0.2)
jump_bump(sim3, hold_enemy(0, 40, 144))
sim3.run(0.8, sample=lambda s: [s.poke_arr(k[0], k[1], v)
          for k, v in hold_enemy(0, 40, 144).items()])
check("caranguejo: primeiro golpe so enfurece (nao vira)",
      sim3.arr_b("_en_hits", 0) == 1
      and sim3.arr_b("_en_state", 0) == 2,
      "golpes=%d estado=%d" % (sim3.arr_b("_en_hits", 0),
      sim3.arr_b("_en_state", 0)))
poke_hold(sim3, {"_hero_fx": 40 << 4, "_hero_fy": 164 << 4,
                 "_hero_vx": 0, "_hero_vy": 0}, 0.2)
jump_bump(sim3, hold_enemy(0, 40, 144))
check("caranguejo: segundo golpe vira",
      sim3.arr_b("_en_state", 0) == 3,
      "estado=%d" % sim3.arr_b("_en_state", 0))

# ---------- cenario 4: mosca pousada vira com a batida
sim4 = start_keyboard()
sim4.run(1)
force_enemy(sim4, 0, 2, 40, 144, 5)     # mosca pousada
poke_hold(sim4, {"_hero_fx": 40 << 4, "_hero_fy": 164 << 4,
                 "_hero_vx": 0, "_hero_vy": 0}, 0.2)
jump_bump(sim4, hold_enemy(0, 40, 144))
check("mosca pousada vira com a batida",
      sim4.arr_b("_en_state", 0) == 3,
      "estado=%d" % sim4.arr_b("_en_state", 0))

# ---------- cenario 5: POW e bola de fogo
sim5 = start_keyboard()
sim5.run(1)
force_enemy(sim5, 0, 0, 58, 80, 2)      # tartaruga pousada longe
poke_hold(sim5, {"_hero_fx": 58 << 4, "_hero_fy": 164 << 4,
                 "_hero_vx": 0, "_hero_vy": 0}, 0.2)
jump_bump(sim5, hold_enemy(0, 58, 80))  # cabeca no bloco POW
check("POW vira os pousados e gasta um uso",
      sim5.var_b("_pow_uses") == 2
      and sim5.arr_b("_en_state", 0) == 3,
      "pow=%d estado=%d" % (sim5.var_b("_pow_uses"),
      sim5.arr_b("_en_state", 0)))
sim5.poke_b("_fire_state", 0, 1)
poke_hold(sim5, {"_hero_fx": 40 << 4, "_hero_fy": 164 << 4,
                 "_hero_vx": 0, "_hero_vy": 0}, 0.2)
jump_bump(sim5, {("_fire_fx", 0): 40 << 4,
                 ("_fire_fy", 0): (144 - 8) << 4,
                 ("_fire_vx", 0): 0, ("_fire_vy", 0): 0})
check("bola de fogo morre na batida sob ela (+200)",
      sim5.var_b("_fireballs_down") >= 1
      and sim5.var_b("_fireball_on") == 0
      and sim5.varu("_score") >= 200,
      "bolas=%d pontos=%d" % (sim5.var_b("_fireballs_down"),
      sim5.varu("_score")))

# ---------- cenario 6: moeda, saida pelo cano, morte
sim6 = start_keyboard()
sim6.run(1)
sim6.poke("_coin_timer", 1)
sim6.run(2.5)
coin_slot = next((i for i in range(4)
                  if sim6.arr_b("_en_type", i) == 3
                  and sim6.arr_b("_en_state", i) == 2), -1)
check("moeda bonus saiu do cano", sim6.var_b("_coin_on") == 1
      and coin_slot >= 0, "moeda=%d slot=%d" %
      (sim6.var_b("_coin_on"), coin_slot))
if coin_slot >= 0:
    cx = sim6.var("_en_fx") if False else None
    addr = symbols["_en_fx"] + coin_slot * 2
    cx = (sim6.m.memory[addr] | (sim6.m.memory[addr + 1] << 8)) >> 4
    addr = symbols["_en_fy"] + coin_slot * 2
    cy = (sim6.m.memory[addr] | (sim6.m.memory[addr + 1] << 8)) >> 4
    poke_hold(sim6, {"_hero_fx": cx << 4, "_hero_fy": cy << 4,
                     "_hero_vx": 0, "_hero_vy": 0,
                     ("_en_fx", coin_slot): cx << 4,
                     ("_en_fy", coin_slot): cy << 4,
                     ("_en_vx", coin_slot): 0,
                     ("_en_vy", coin_slot): 0}, 0.4)
    sim6.run(0.3)
check("recolher a moeda pontua (+800)",
      sim6.var_b("_coins_collected") >= 1
      and sim6.varu("_score") >= 800,
      "moedas=%d pontos=%d" % (sim6.var_b("_coins_collected"),
      sim6.varu("_score")))
sim6.poke_b("_to_spawn", 0, 0)
force_enemy(sim6, 0, 0, 110, 176, 6)    # no chao, rumo ao cano
sim6.run(0.4)
check("bicho sai pelo cano de baixo e volta para a fila",
      sim6.var_b("_to_spawn") >= 1,
      "fila=%d" % sim6.var_b("_to_spawn"))
sim6.run(2)                             # invulnerabilidade passa
poke_hold(sim6, {"_hero_fx": 58 << 4, "_hero_fy": 164 << 4,
                 "_hero_vx": 0, "_hero_vy": 0}, 0.2)
force_enemy(sim6, 0, 0, 58, 176, 6)     # tartaruga sobre o jogador
sim6.run(0.5)
check("encostar num bicho andando custa uma vida",
      sim6.var_b("_deaths") >= 1 and sim6.var_b("_lives") == 2,
      "mortes=%d vidas=%d" % (sim6.var_b("_deaths"),
      sim6.var_b("_lives")))

# ---------- cenario 7: fogo do joystick comeca
sim7 = Sim()
sim7.run(2)
sim7.press(1, 0x20)                     # fogo / tecla 9
sim7.run(0.5)
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var_b("_lives") == 3 and sim7.var_b("_phase") == 1)
x0 = sim7.var("_hero_x")
sim7.hold(1, 0x10, 0.6)                 # joystick direita
check("joystick direita corre", sim7.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim7.var("_hero_x")))
sim7.run(0.5)
y0 = sim7.var("_hero_y")
min_y = [y0]
sim7.pressed[1] = 0x20                  # fogo pula
sim7.run(0.4, sample=lambda s: min_y.__setitem__(
    0, min(min_y[0], s.var("_hero_y"))))
sim7.pressed[1] = 0
sim7.run(1.2, sample=lambda s: min_y.__setitem__(
    0, min(min_y[0], s.var("_hero_y"))))
check("joystick: fogo pula", min_y[0] <= y0 - 12,
      "hero_y %d -> min %d" % (y0, min_y[0]))

# ---------- cenario 8: fase bonus de moedas
sim8 = start_keyboard()
sim8.run(1)
sim8.poke_b("_phase", 0, 2)
vals = {("b", "_to_spawn", 0): 0}
for i in range(4):
    vals[("b", "_en_state", i)] = 0
for _ in range(40):
    if sim8.var_b("_bonus_mode") == 1:
        break
    poke_hold(sim8, vals, 0.1)
check("limpar a fase 2 entra na fase bonus (10 moedas)",
      sim8.var_b("_phase") == 3 and sim8.var_b("_bonus_mode") == 1
      and sim8.var_b("_bonus_coins_left") == 10,
      "fase=%d bonus=%d moedas=%d" % (sim8.var_b("_phase"),
      sim8.var_b("_bonus_mode"), sim8.var_b("_bonus_coins_left")))
poke_hold(sim8, {"_hero_fx": 10 << 4, "_hero_fy": 38 << 4,
                 "_hero_vx": 0, "_hero_vy": 0}, 0.4)
sim8.run(0.3)
check("recolher moeda do bonus pontua",
      sim8.var_b("_bonus_coins_left") == 9
      and sim8.var_b("_coins_collected") >= 1
      and sim8.varu("_score") >= 500,
      "restam=%d pontos=%d" % (sim8.var_b("_bonus_coins_left"),
      sim8.varu("_score")))
sim8.poke("_bonus_timer", 1)
sim8.run(0.8)
check("fim do tempo do bonus avanca para a fase 4",
      sim8.var_b("_phase") == 4 and sim8.var_b("_bonus_mode") == 0,
      "fase=%d bonus=%d" % (sim8.var_b("_phase"),
      sim8.var_b("_bonus_mode")))
check("nao travou (halted=False)", not sim8.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

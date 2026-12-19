#!/usr/bin/env python3
"""Smoke test do binario do MAZE CRAZE num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000). Variaveis do jogo sao lidas da memoria pelos
enderecos do .map do build (-m). As entidades sao a struct Ent
em bytes (cx0 cy1 tx2 ty3 prog4 dir5 px6 py7 active8 stunned9
invuln10 speed11 kind12); ents[0]=jogador, ents[1]=rival,
ents[2..]=criminosos. vwall/hwall sao as paredes do labirinto
(vwall[c*MAXROWS+r], hwall[c*(MAXROWS-1)+r]).

Uso: smoke_z80.py <binario-sem-extensao> <preview.png> <preview-title.png>
O modo de video vem do nome do binario (cg6 = 128x192, 4 cores,
MAXROWS=12; rg6 = 256x192, 2 cores, MAXROWS=11).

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
  1. titulo -> M comeca (teclado): rodada 1, labirinto gerado
     com caminho da entrada a saida, criminosos ativos;
     o controlador segue o caminho mais curto (BFS sobre as
     paredes lidas da memoria) ate sair e vencer a rodada,
     com bonus, placar espelhado e rodada 2 maior.
  2. parede bloqueia: direcao com parede nao move o jogador.
  3. criminoso encostando captura: jogador volta ao inicio.
  4. fogo paralisa criminoso proximo e gasta uma carga.
  5. rival avanca sozinho rumo a saida (distancia cai) e, posto
     na celula da saida, vence a rodada.
  6. fogo do joystick comeca (modo joystick) e move.
"""
import re
import sys
from collections import deque

import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "maze-craze-cg6"
PREVIEW = sys.argv[2] if len(sys.argv) > 2 else "preview.png"
PREVIEW_TITLE = sys.argv[3] if len(sys.argv) > 3 else "preview-title.png"
RG6 = "rg6" in BIN
SW = 256 if RG6 else 128
MAXROWS = 11 if RG6 else 12
MAXENT = 10 if RG6 else 8
VIDEO_PORT = 0x9E if RG6 else 0x98

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_player_x", "_player_y", "_rival_x", "_rival_y",
             "_player_cx", "_player_cy", "_rival_cx", "_rival_cy",
             "_round_no", "_wins_player", "_wins_rival", "_score",
             "_charges", "_robbers_active", "_game_state",
             "_maze_cols", "_maze_rows", "_exit_row",
             "_captures_player", "_captures_rival", "_stuns_used",
             "_last_winner", "_last_bonus", "_robber_stride",
             "_ents", "_vwall", "_hwall",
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

    # struct Ent em bytes
    def ent_addr(self, i):
        return symbols["_ents"] + i * self.var("_robber_stride")

    def ent(self, i):
        a = self.ent_addr(i)
        m = self.m.memory
        return {"cx": m[a], "cy": m[a + 1], "tx": m[a + 2],
                "ty": m[a + 3], "prog": m[a + 4],
                "dir": m[a + 5] - 256 if m[a + 5] > 127 else m[a + 5],
                "px": m[a + 6], "py": m[a + 7], "active": m[a + 8],
                "stunned": m[a + 9], "invuln": m[a + 10]}

    def poke_ent(self, i, **kw):
        a = self.ent_addr(i)
        offs = {"cx": 0, "cy": 1, "tx": 2, "ty": 3, "prog": 4,
                "dir": 5, "px": 6, "py": 7, "active": 8,
                "stunned": 9, "invuln": 10}
        for k, v in kw.items():
            self.m.memory[a + offs[k]] = v & 0xFF

    def vwall(self, c, r):
        return self.m.memory[symbols["_vwall"] + c * MAXROWS + r]

    def hwall(self, c, r):
        return self.m.memory[symbols["_hwall"] + c * (MAXROWS - 1) + r]

    def can_move(self, c, r, d):
        cols, rows = self.var("_maze_cols"), self.var("_maze_rows")
        dc, dr = ((1, 0), (-1, 0), (0, 1), (0, -1))[d]
        nc, nr = c + dc, r + dr
        if not (0 <= nc < cols and 0 <= nr < rows):
            return False
        if d == 0:
            return not self.vwall(c, r)
        if d == 1:
            return not self.vwall(c - 1, r)
        if d == 2:
            return not self.hwall(c, r)
        return not self.hwall(c, r - 1)

    def dist_to_exit(self, c, r):
        """BFS da celula (c,r) ate a celula da saida."""
        cols = self.var("_maze_cols")
        goal = (cols - 1, self.var("_exit_row"))
        if (c, r) == goal:
            return 0
        seen = {(c, r): 0}
        queue = deque([(c, r)])
        while queue:
            cc, rr = queue.popleft()
            for d in range(4):
                if not self.can_move(cc, rr, d):
                    continue
                nc = cc + (1, -1, 0, 0)[d]
                nr = rr + (0, 0, 1, -1)[d]
                if (nc, nr) in seen:
                    continue
                seen[(nc, nr)] = seen[(cc, rr)] + 1
                if (nc, nr) == goal:
                    return seen[(nc, nr)]
                queue.append((nc, nr))
        return None

    def next_dir_to_exit(self, c, r):
        cols = self.var("_maze_cols")
        if (c, r) == (cols - 1, self.var("_exit_row")):
            return 0                    # sair pela direita
        best, bestd = None, 10 ** 9
        for d in range(4):
            if not self.can_move(c, r, d):
                continue
            nc = c + (1, -1, 0, 0)[d]
            nr = r + (0, 0, 1, -1)[d]
            dd = self.dist_to_exit(nc, nr)
            if dd is not None and dd < bestd:
                best, bestd = d, dd
        return best

    def pixel(self, x, y):
        if RG6:
            b = self.m.memory[0x8000 + y * 32 + (x >> 3)]
            return (b >> (7 - (x & 7))) & 1
        b = self.m.memory[0x8000 + y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3

    def colors(self):
        counts = [0, 0, 0, 0]
        for y in range(192):
            for x in range(SW):
                counts[self.pixel(x, y)] += 1
        return counts


def save_image(sim, png):
    if RG6:
        palette = [(0, 0, 0), (240, 240, 240)]
    else:
        palette = [(0, 200, 0), (240, 220, 0), (0, 60, 220),
                   (220, 30, 30)]
    try:
        from PIL import Image
    except ImportError:
        return False
    img = Image.new("RGB", (SW, 192))
    img.putdata([palette[sim.pixel(x, y)]
                 for y in range(192) for x in range(SW)])
    img = img.resize((SW * 4, 768), Image.NEAREST)
    img.save(png)
    return True


class Snap:
    def __init__(self, data):
        self.data = data

    def pixel(self, x, y):
        if RG6:
            b = self.data[y * 32 + (x >> 3)]
            return (b >> (7 - (x & 7))) & 1
        b = self.data[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


checks = []


def check(name, ok, detail=""):
    checks.append(ok)
    print(("OK  " if ok else "FALHA"), name, detail)


def wait_title(sim):
    for _ in range(48):                 # ate 12 s simulados
        if 0xDF in sim.latches_seen:    # titulo varrendo a matriz
            return True
        sim.run(0.25)
    return False


def wait_play(sim):
    base = sim.reg7_writes
    for _ in range(48):
        sim.run(0.25)
        if (sim.var("_game_state") == 1
                and sim.reg7_writes > base + 15):
            return True
    return False


def start_keyboard():
    sim = Sim()
    wait_title(sim)
    sim.press(5, 0x02)                  # M comeca (teclado)
    wait_play(sim)
    return sim


# teclas do modo teclado por direcao 0 dir, 1 esq, 2 baixo, 3 cima
KEYS = [(0, 0x04), (7, 0x02), (1, 0x01), (1, 0x04)]   # P O A Q
JOY = [(1, 0x10), (1, 0x08), (1, 0x04), (1, 0x02)]    # dir esq baixo cima


def set_keys(sim, dirs, table=KEYS, fire=False):
    sim.pressed = {line: 0 for line in range(8)}
    for d in dirs:
        line, mask = table[d]
        sim.pressed[line] |= mask
    if fire:
        sim.pressed[5] |= 0x02          # M


# ---------- cenario 1: titulo, M comeca, vence a rodada
sim = Sim()
wait_title(sim)
sim.run(0.5)
best = (0, None)
for _ in range(20):
    sim.run(0.02)
    c = sim.colors()
    score_img = c[1] if RG6 else c[0] * 3 + c[1] + c[3]
    if score_img > best[0]:
        best = (score_img, bytes(sim.m.memory[0x8000:0x8000 + 6144]))
check("video %s (porta 0x80=0x%02X)" % ("RG6" if RG6 else "CG6",
                                         VIDEO_PORT),
      sim.video_mode == VIDEO_PORT, hex(sim.video_mode or 0))
check("reg7 configurado no titulo (IOA saida, IOB entrada)",
      (sim.ay_regs[7] & 0xC0) == 0x40, hex(sim.ay_regs[7]))
check("sem violacao de direcao do AY",
      sim.direction_violations == 0, str(sim.direction_violations))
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
cols = sim.colors()
check("tela de titulo desenhada",
      (cols[1] > 3000 if RG6 else cols[2] > 8000 and cols[1] > 500),
      str(cols))
save_image(Snap(best[1]), PREVIEW_TITLE)
print(PREVIEW_TITLE, "atualizado")

sim.press(5, 0x02)                      # M comeca (teclado)
wait_play(sim)
check("M comeca no modo teclado: rodada 1, criminosos, cargas",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_round_no") == 1
      and sim.var("_game_state") == 1
      and sim.var("_robbers_active") >= 2
      and sim.var("_charges") == 3,
      "rodada=%d criminosos=%d cargas=%d labirinto=%dx%d" % (
          sim.var("_round_no"), sim.var("_robbers_active"),
          sim.var("_charges"), sim.var("_maze_cols"),
          sim.var("_maze_rows")))
p = sim.ent(0)
check("jogador e rival entram pela esquerda",
      p["cx"] == 0 and sim.ent(1)["cx"] <= 1
      and p["cy"] != sim.ent(1)["cy"],
      "jogador=(%d,%d) rival=(%d,%d)" % (
          p["cx"], p["cy"], sim.ent(1)["cx"], sim.ent(1)["cy"]))
d0 = sim.dist_to_exit(p["cx"], p["cy"])
check("labirinto gerado tem caminho da entrada a saida",
      d0 is not None and d0 >= sim.var("_maze_cols"),
      "distancia=%s" % d0)
walls = sum(sim.vwall(c, r) for c in range(sim.var("_maze_cols") - 1)
            for r in range(sim.var("_maze_rows")))
check("labirinto tem paredes internas", walls >= 10,
      "paredes verticais=%d" % walls)
cols = sim.colors()
check("labirinto desenhado na tela",
      (cols[1] > 3000 if RG6 else
       cols[2] > 8000 and cols[1] > 500 and cols[3] > 50
       and cols[0] > 50),
      str(cols))

# controlador: segue o caminho mais curto ate a saida
cols1 = sim.var("_maze_cols")
robs1 = sim.var("_robbers_active")
won = False
preview_done = False
for step in range(900):                 # ate ~45 s simulados
    if sim.var("_wins_player") >= 1:
        won = True
        break
    e = sim.ent(0)
    tc = min(e["tx"], sim.var("_maze_cols") - 1)
    d = sim.next_dir_to_exit(tc, e["ty"])
    # paralisa se houver criminoso a ate 2 celulas
    near = any(sim.ent(i)["active"] and not sim.ent(i)["stunned"]
               and abs(sim.ent(i)["cx"] - e["cx"]) +
               abs(sim.ent(i)["cy"] - e["cy"]) <= 2
               for i in range(2, MAXENT))
    set_keys(sim, [d] if d is not None else [], fire=near)
    sim.run(0.05)
    if step == 40 and not preview_done:
        best = (0, None)
        for _ in range(16):
            sim.run(0.02)
            c = sim.colors()
            score_img = c[1] if RG6 else c[0] * 3 + c[1] + c[3]
            if score_img > best[0]:
                best = (score_img,
                        bytes(sim.m.memory[0x8000:0x8000 + 6144]))
        save_image(Snap(best[1]), PREVIEW)
        print(PREVIEW, "atualizado")
        preview_done = True
set_keys(sim, [])
check("jogador atravessa e vence a rodada 1", won,
      "vitorias=%d capturas=%d paralizacoes=%d" % (
          sim.var("_wins_player"), sim.var("_captures_player"),
          sim.var("_stuns_used")))
check("bonus da rodada e placar espelhado (pontos/10)",
      sim.var("_last_bonus") >= 100 and sim.varu("_score") >= 100
      and sim.m.memory[0x123] == min(sim.varu("_score") // 10, 255),
      "bonus=%d pontos=%d MC_SCOREA=%d" % (
          sim.var("_last_bonus"), sim.varu("_score"),
          sim.m.memory[0x123]))
for _ in range(40):                     # banner + rodada 2
    if sim.var("_round_no") >= 2 and sim.var("_game_state") == 1:
        break
    sim.run(0.25)
wait_play(sim)
check("rodada 2: labirinto maior ou mais criminosos",
      sim.var("_round_no") >= 2
      and (sim.var("_maze_cols") > cols1
           or sim.var("_robbers_active") > robs1),
      "rodada=%d labirinto=%dx%d criminosos=%d" % (
          sim.var("_round_no"), sim.var("_maze_cols"),
          sim.var("_maze_rows"), sim.var("_robbers_active")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 50,
      str(sim.reg7_writes))

# ---------- cenario 2: parede bloqueia
sim2 = start_keyboard()
# desativa criminosos e rival para isolar
for i in range(1, MAXENT):
    sim2.poke_ent(i, active=0)
p = sim2.ent(0)
blocked = [d for d in range(4) if not sim2.can_move(p["cx"], p["cy"], d)]
check("ha direcao bloqueada na entrada", len(blocked) >= 1,
      "bloqueadas=%s" % blocked)
if blocked:
    before = (sim2.ent(0)["cx"], sim2.ent(0)["cy"])
    set_keys(sim2, [blocked[0]])
    sim2.run(1.0)
    set_keys(sim2, [])
    after = (sim2.ent(0)["cx"], sim2.ent(0)["cy"])
    check("parede bloqueia o movimento", before == after,
          "%s -> %s" % (before, after))
    open_dirs = [d for d in range(4)
                 if sim2.can_move(p["cx"], p["cy"], d)]
    if open_dirs:
        set_keys(sim2, [open_dirs[0]])
        sim2.run(1.0)
        set_keys(sim2, [])
        e = sim2.ent(0)
        check("corredor aberto move o jogador",
              (e["cx"], e["cy"]) != before or e["prog"] > 0,
              "celula=(%d,%d) prog=%d" % (e["cx"], e["cy"], e["prog"]))

# ---------- cenario 3: criminoso captura
sim3 = start_keyboard()
for i in range(3, MAXENT):
    sim3.poke_ent(i, active=0)
sim3.poke_ent(1, active=0)              # rival fora
p = sim3.ent(0)
# criminoso 0 na mesma celula do jogador, jogador longe do inicio
sim3.poke_ent(0, cx=3, cy=p["cy"], tx=3, ty=p["cy"], prog=0, dir=255,
              invuln=0)
sim3.poke_ent(2, cx=3, cy=p["cy"], tx=3, ty=p["cy"], prog=0, dir=255,
              active=1, stunned=0)
sim3.run(1.0)
e = sim3.ent(0)
check("criminoso encostando captura e volta ao inicio",
      sim3.var("_captures_player") >= 1 and e["cx"] == 0,
      "capturas=%d jogador=(%d,%d)" % (
          sim3.var("_captures_player"), e["cx"], e["cy"]))

# ---------- cenario 4: fogo paralisa
sim4 = start_keyboard()
for i in range(3, MAXENT):
    sim4.poke_ent(i, active=0)
sim4.poke_ent(1, active=0)
p = sim4.ent(0)
sim4.poke_ent(0, invuln=60)
sim4.poke_ent(2, cx=p["cx"] + 1, cy=p["cy"], tx=p["cx"] + 1,
              ty=p["cy"], prog=0, dir=255, active=1, stunned=0)
charges0 = sim4.var("_charges")
sim4.press(5, 0x02, sec=0.2)            # M = fogo/paralisia
check("fogo paralisa criminoso proximo e gasta carga",
      sim4.var("_stuns_used") >= 1
      and sim4.var("_charges") == charges0 - 1
      and sim4.ent(2)["stunned"] > 0,
      "cargas=%d paralisado=%d" % (sim4.var("_charges"),
                                   sim4.ent(2)["stunned"]))

# ---------- cenario 5: rival avanca e vence
sim5 = start_keyboard()
r = sim5.ent(1)
dist_start = sim5.dist_to_exit(r["cx"], r["cy"])
sim5.run(6)
r = sim5.ent(1)
dist_now = sim5.dist_to_exit(min(r["tx"], sim5.var("_maze_cols") - 1),
                             r["ty"])
check("rival avanca sozinho rumo a saida",
      dist_now is not None and dist_start is not None
      and dist_now < dist_start,
      "distancia %s -> %s" % (dist_start, dist_now))
cols5 = sim5.var("_maze_cols")
sim5.poke_ent(1, cx=cols5 - 1, cy=sim5.var("_exit_row"), tx=cols5,
              ty=sim5.var("_exit_row"), prog=200, dir=0, active=1,
              invuln=60)
sim5.run(1.0)
check("rival saindo vence a rodada",
      sim5.var("_wins_rival") >= 1 and sim5.var("_last_winner") == 2,
      "vitorias rival=%d" % sim5.var("_wins_rival"))

# ---------- cenario 6: joystick comeca e move
sim6 = Sim()
wait_title(sim6)
sim6.press(1, 0x20)                     # fogo do joystick
wait_play(sim6)
check("fogo comeca no modo joystick",
      sim6.var("_control_joystick_mode") == 1
      and sim6.var("_game_state") == 1,
      "modo=%d" % sim6.var("_control_joystick_mode"))
for i in range(1, MAXENT):
    sim6.poke_ent(i, active=0)
p = sim6.ent(0)
open_dirs = [d for d in range(4) if sim6.can_move(p["cx"], p["cy"], d)]
moved = False
if open_dirs:
    before = (p["cx"], p["cy"], p["px"], p["py"])
    set_keys(sim6, [open_dirs[0]], table=JOY)
    sim6.run(1.0)
    set_keys(sim6, [])
    e = sim6.ent(0)
    moved = (e["cx"], e["cy"], e["px"], e["py"]) != before
check("joystick move o jogador", moved,
      "direcao=%s" % (open_dirs[:1],))
check("sem violacao de direcao do AY (joystick)",
      sim6.direction_violations == 0, str(sim6.direction_violations))

print()
print("SMOKE TEST %s: %d/%d verificacoes" % (
    "RG6" if RG6 else "CG6", sum(checks), len(checks)))
sys.exit(0 if all(checks) else 1)

#!/usr/bin/env python3
"""Smoke test do binario do Tron: Deadly Discs num emulador Z80.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192, 2 bits/pixel, 32 bytes/linha).
Variaveis do jogo sao lidas da memoria pelos enderecos do .map
(globais unsigned char sao lidas com var8).

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF: o latch de linha (reg 14) so e aceito
com IOA saida e a leitura da matriz (reg 15) so devolve dados
com IOB entrada. Se o jogo nao reescrever o reg7 a cada
varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo (CG6 CSS=0), M comeca no teclado: arena/portas
     desenhadas, guerreiros entram pelas portas, mover nas 4
     direcoes (Q/O/P/A), toque no M lanca o disco que ricocheteia
     e volta a mao, segurar o M bloqueia disco inimigo forcado,
     disco forcado sobre guerreiro pontua, onda limpa (forcada)
     chama o reconhecedor que sela porta, sair pela porta aberta
     avanca a onda, morte perde vida, fim de jogo e volta ao
     titulo. Previews daqui.
  2. fogo do joystick comeca (modo joystick): mover (inclusive
     baixo pelo bit Q) e lancar o disco com toque no fogo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "tron-deadly-discs"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/tron-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_phase", "_wave", "_lives", "_score",
             "_player_x", "_player_y", "_player_face",
             "_enemies_alive", "_enemies_queue", "_doors_open",
             "_disc_state", "_disc_x", "_disc_y",
             "_enemy_discs_active", "_kills", "_blocks", "_exits",
             "_shots_thrown", "_bounces", "_recognizer_active",
             "_blocking", "_enemies", "_ediscs", "_px16", "_py16",
             "_control_joystick_mode", "_ticks", "_death_t",
             "_grace_t", "_fire_held_t", "_frame_no"):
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

    def poke_at(self, addr, value):
        self.m.memory[addr] = value & 0xFF
        self.m.memory[addr + 1] = (value >> 8) & 0xFF

    def var8(self, name):
        return self.m.memory[symbols[name]]

    def poke8(self, name, value):
        self.m.memory[symbols[name]] = value & 0xFF

    def pixel(self, x, y):
        b = self.m.memory[0x8000 + y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3

    def count_color(self, color, y0=0, y1=192):
        return sum(1 for y in range(y0, y1) for x in range(128)
                   if self.pixel(x, y) == color)


# paletas CG6: CSS=0 verde/amarelo/azul/vermelho;
# CSS=1 buff/ciano/magenta/laranja
PAL0 = [(0, 200, 0), (240, 220, 0), (0, 60, 220), (220, 30, 30)]
PAL1 = [(240, 230, 200), (0, 200, 220), (220, 0, 200), (240, 130, 0)]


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


def poke_hold(sim, values, sec=0.25):
    def sample(s):
        for name, value in values.items():
            s.poke(name, value)
    sim.run(sec, sample=sample)


# struct enemy {int x, y; uchar active, hp, kind, spawn_t, face,
#               anim; int cool} = 12 bytes
# struct edisc {int x, y, vx, vy; uchar active, state, bounces,
#               timer} = 12 bytes
def enemy_pos(sim, i):
    base = symbols["_enemies"] + i * 12
    mem = sim.m.memory
    x = mem[base] | (mem[base + 1] << 8)
    y = mem[base + 2] | (mem[base + 3] << 8)
    return (x >> 4, y >> 4, mem[base + 4])


def wait_ready(sim):
    """espera jogador vivo, sem carencia e com o disco na mao"""
    for _ in range(500):
        if (sim.var8("_death_t") == 0 and sim.var8("_grace_t") == 0
                and sim.var8("_disc_state") == 0
                and sim.var8("_phase") == 0):
            return True
        sim.run(0.02)
    return False


def first_enemy(sim):
    for i in range(4):
        x, y, active = enemy_pos(sim, i)
        if active:
            return i, x, y
    return None


# ---------- cenario 1: titulo e partida no teclado
sim = Sim()
sim.run(2)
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
check("tela de titulo desenhada",
      sim.count_color(1) > 300 and sim.count_color(3) > 100,
      "amarelo=%d vermelho=%d" % (sim.count_color(1),
                                  sim.count_color(3)))
save_images(sim, "/tmp/tron-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado, onda 1, 3 vidas, 8 portas",
      sim.var("_control_joystick_mode") == 0
      and sim.var8("_game_state") == 1 and sim.var8("_phase") == 0
      and sim.var8("_wave") == 1 and sim.var8("_lives") == 3
      and sim.var8("_doors_open") == 8
      and sim.var8("_disc_state") == 0,
      "onda=%d vidas=%d portas=%d" % (sim.var8("_wave"),
                                      sim.var8("_lives"),
                                      sim.var8("_doors_open")))
sim.run(2.5)                        # guerreiros entram pelas portas
check("guerreiros entraram pelas portas",
      sim.var8("_enemies_alive") >= 2,
      "vivos=%d fila=%d" % (sim.var8("_enemies_alive"),
                            sim.var8("_enemies_queue")))
check("arena desenhada (paredes verdes, fundo azul, jogador amarelo)",
      sim.count_color(0, 16) > 800 and sim.count_color(2, 16) > 8000
      and sim.count_color(1, 16) > 30,
      "verde=%d azul=%d amarelo=%d" % (sim.count_color(0, 16),
                                       sim.count_color(2, 16),
                                       sim.count_color(1, 16)))

x0, y0 = sim.var("_player_x"), sim.var("_player_y")
sim.hold(1, 0x04, 0.5)              # Q sobe (modo teclado)
check("Q move p/ cima", sim.var("_player_y") <= y0 - 6,
      "player_y %d -> %d" % (y0, sim.var("_player_y")))
y1 = sim.var("_player_y")
sim.hold(1, 0x01, 0.5)              # A desce
check("A move p/ baixo", sim.var("_player_y") >= y1 + 6,
      "player_y %d -> %d" % (y1, sim.var("_player_y")))
sim.hold(7, 0x02, 0.5)              # O esquerda
check("O move p/ esquerda", sim.var("_player_x") <= x0 - 6,
      "player_x %d -> %d" % (x0, sim.var("_player_x")))
x1 = sim.var("_player_x")
sim.hold(0, 0x04, 0.5)              # P direita
check("P move p/ direita e mira p/ leste",
      sim.var("_player_x") >= x1 + 6
      and sim.var8("_player_face") == 0,
      "player_x %d -> %d mira=%d" % (x1, sim.var("_player_x"),
                                     sim.var8("_player_face")))

# toque no M lanca o disco; ele ricocheteia e volta a mao
sim.press(5, 0x02, 0.12)            # toque curto = lancar
check("toque no M lanca o disco",
      sim.var("_shots_thrown") >= 1,
      "lancamentos=%d estado=%d" % (sim.var("_shots_thrown"),
                                    sim.var8("_disc_state")))
# previa da partida: jogador visivel, guerreiros e disco em voo
for _ in range(200):
    if (sim.count_color(3, 16) > 80
            and sim.count_color(1, 16) > 100
            and sim.var8("_disc_state") != 0):
        break
    sim.run(0.01)
snapshot = bytes(sim.m.memory[0x8000:0x8000 + 6144])


class Snap:
    def pixel(self, x, y):
        b = snapshot[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
sim.run(3)                          # disco volta a mao
# encosta na parede leste e lanca: ricochete garantido
sim.hold(0, 0x04, 1.2)              # P ate perto da parede
b0 = sim.var("_bounces")
sim.press(5, 0x02, 0.12)
sim.run(3)
check("disco ricocheteou e voltou a mao",
      sim.var("_bounces") > b0 and sim.var8("_disc_state") == 0,
      "ricochetes=%d estado=%d" % (sim.var("_bounces"),
                                   sim.var8("_disc_state")))

# segurar o M bloqueia: disco inimigo forcado sobre o jogador
sim.run(1)
ei = first_enemy(sim)
check("ha guerreiro p/ o teste de bloqueio", ei is not None)
blocks0, lives0 = sim.var("_blocks"), sim.var8("_lives")
if ei is not None:
    i = ei[0]
    # isola o dono: outros guerreiros fora, discos limpos e
    # cooldown alto p/ ninguem atirar durante o teste
    for j in range(4):
        if j != i:
            sim.m.memory[symbols["_enemies"] + j * 12 + 4] = 0
        sim.m.memory[symbols["_ediscs"] + j * 12 + 8] = 0
        sim.poke_at(symbols["_enemies"] + j * 12 + 10, 30000)
    sim.m.memory[symbols["_enemies"] + i * 12 + 7] = 0
    sim.poke8("_enemies_queue", 0)
    sim.poke8("_enemies_alive", 1)
    wait_ready(sim)
    for j in range(4):
        sim.m.memory[symbols["_ediscs"] + j * 12 + 8] = 0
        sim.poke_at(symbols["_enemies"] + j * 12 + 10, 30000)
    lives0 = sim.var8("_lives")
    blocks0 = sim.var("_blocks")


    def poke_edisc(s):
        base = symbols["_ediscs"] + i * 12
        s.poke_at(base + 0, s.var("_player_x") << 4)
        s.poke_at(base + 2, s.var("_player_y") << 4)
        s.poke_at(base + 4, 16)
        s.poke_at(base + 6, 0)
        s.m.memory[base + 8] = 1    # active
        s.m.memory[base + 9] = 1    # state=voo
        s.m.memory[base + 10] = 0
        s.m.memory[base + 11] = 70


    sim.pressed[5] = 0x02           # segura o M (bloqueio)
    sim.run(1.0)                    # entra em postura de bloqueio
    check("segurar o M entra em bloqueio",
          sim.var8("_blocking") == 1,
          "blocking=%d" % sim.var8("_blocking"))
    sim.run(0.6, sample=poke_edisc)
    sim.pressed[5] = 0
    for j in range(4):
        sim.m.memory[symbols["_ediscs"] + j * 12 + 8] = 0
    sim.run(0.3)
    check("bloqueio devolve o disco sem perder vida",
          sim.var("_blocks") > blocks0
          and sim.var8("_lives") == lives0,
          "bloqueios=%d vidas %d->%d" % (sim.var("_blocks"),
                                         lives0,
                                         sim.var8("_lives")))

# disco do jogador forcado sobre guerreiro pontua
sim.run(1)
ei = first_enemy(sim)
kills0, score0 = sim.var("_kills"), sim.var("_score")
if ei is not None:
    i, ex, ey = ei
    for j in range(4):
        if j != i:
            sim.m.memory[symbols["_enemies"] + j * 12 + 4] = 0
        sim.m.memory[symbols["_ediscs"] + j * 12 + 8] = 0
        sim.poke_at(symbols["_enemies"] + j * 12 + 10, 30000)
    sim.m.memory[symbols["_enemies"] + i * 12 + 7] = 0
    sim.m.memory[symbols["_enemies"] + i * 12 + 5] = 1   # hp=1
    sim.poke8("_enemies_queue", 0)
    sim.poke8("_enemies_alive", 1)
    sim.poke("_px16", 64 << 4)
    sim.poke("_py16", 104 << 4)
    wait_ready(sim)
    sim.poke("_px16", 64 << 4)
    sim.poke("_py16", 104 << 4)
    kills0, score0 = sim.var("_kills"), sim.var("_score")
    # mira p/ leste e lanca; depois teletransporta o disco p/ cima
    # do guerreiro a cada amostra ate acertar (pd_* sao static:
    # usa disc_x/disc_y nao; em vez disso move o guerreiro p/ a
    # frente do jogador e lanca de verdade)
    base = symbols["_enemies"] + i * 12
    sim.poke_at(base + 0, (sim.var("_player_x") + 24) << 4)
    sim.poke_at(base + 2, sim.var("_player_y") << 4)
    sim.poke8("_player_face", 0)
    sim.press(5, 0x02, 0.12)
    sim.run(2.0)
check("disco derruba guerreiro e pontua",
      sim.var("_kills") > kills0 and sim.var("_score") > score0,
      "abates %d->%d pontos %d->%d" % (kills0, sim.var("_kills"),
                                       score0, sim.var("_score")))
check("placar espelhado no modo de jogo",
      sim.m.memory[0x123] == sim.var("_score") & 0xFF
      and sim.m.memory[0x124] == (sim.var("_score") >> 8) & 0xFF,
      "%d" % sim.var("_score"))

# limpa a onda a forca: reconhecedor sela portas
sim.run(1)
for i in range(4):
    sim.m.memory[symbols["_enemies"] + i * 12 + 4] = 0
sim.poke8("_enemies_alive", 0)
sim.poke8("_enemies_queue", 0)
sim.run(1)
check("onda limpa chama o reconhecedor",
      sim.var8("_phase") == 1 and sim.var8("_recognizer_active") == 1,
      "fase=%d rec=%d" % (sim.var8("_phase"),
                          sim.var8("_recognizer_active")))
doors0 = sim.var8("_doors_open")
sim.run(14)                         # viaja e sela ao menos uma
check("reconhecedor selou uma porta",
      sim.var8("_doors_open") < doors0,
      "portas abertas %d -> %d" % (doors0, sim.var8("_doors_open")))

# sai pela porta aberta (cima-esquerda, entrada em 32,27) se aberta;
# senao tenta as entradas conhecidas ate avancar a onda
wave0 = sim.var8("_wave")
entries = [(32, 27), (96, 27), (32, 178), (96, 178),
           (12, 64), (12, 144), (115, 64), (115, 144)]
for ex, ey in entries:
    if sim.var8("_wave") != wave0:
        break
    poke_hold(sim, {"_player_x": ex, "_player_y": ey}, 0.4)
check("sair pela porta aberta avanca a onda",
      sim.var8("_wave") == wave0 + 1 and sim.var("_exits") >= 1
      and sim.var8("_phase") == 0 and sim.var8("_doors_open") == 8,
      "onda %d -> %d saidas=%d" % (wave0, sim.var8("_wave"),
                                   sim.var("_exits")))

# morte: disco inimigo forcado sem bloqueio perde vida
sim.run(2.5)
ei = first_enemy(sim)
lives0 = sim.var8("_lives")
if ei is not None:
    i = ei[0]
    sim.m.memory[symbols["_enemies"] + i * 12 + 7] = 0


    def poke_edisc2(s):
        base = symbols["_ediscs"] + i * 12
        s.poke_at(base + 0, s.var("_player_x") << 4)
        s.poke_at(base + 2, s.var("_player_y") << 4)
        s.poke_at(base + 4, 16)
        s.poke_at(base + 6, 0)
        s.m.memory[base + 8] = 1
        s.m.memory[base + 9] = 1
        s.m.memory[base + 10] = 0
        s.m.memory[base + 11] = 70


    # espera a carencia de renascimento/onda passar
    sim.run(2, sample=poke_edisc2)
check("disco inimigo sem bloqueio tira uma vida",
      sim.var8("_lives") == lives0 - 1,
      "vidas %d -> %d" % (lives0, sim.var8("_lives")))

# fim de jogo: 1 vida e outra morte
sim.run(3)
sim.poke8("_lives", 1)
ei = first_enemy(sim)
if ei is not None:
    i = ei[0]
    sim.m.memory[symbols["_enemies"] + i * 12 + 7] = 0
    sim.run(2.5, sample=poke_edisc2)
sim.run(2)
check("sem vidas, fim de jogo", sim.var8("_game_state") == 2,
      "estado=%d vidas=%d" % (sim.var8("_game_state"),
                              sim.var8("_lives")))
sim.press(5, 0x02)                  # M volta ao titulo
sim.press(5, 0x02)
sim.run(3)
check("fogo volta ao titulo", sim.var8("_game_state") == 0,
      "estado=%d" % sim.var8("_game_state"))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: fogo do joystick comeca
sim2 = Sim()
sim2.run(2)
sim2.press(1, 0x20)                 # fogo / tecla 9
sim2.run(0.5)
check("fogo comeca no modo joystick",
      sim2.var("_control_joystick_mode") == 1
      and sim2.var8("_game_state") == 1)
x0, y0 = sim2.var("_player_x"), sim2.var("_player_y")
sim2.hold(1, 0x10, 0.5)             # joystick direita
check("joystick direita move", sim2.var("_player_x") >= x0 + 6,
      "player_x %d -> %d" % (x0, sim2.var("_player_x")))
sim2.hold(1, 0x02, 0.5)             # joystick cima
check("joystick cima move", sim2.var("_player_y") <= y0 - 6,
      "player_y %d -> %d" % (y0, sim2.var("_player_y")))
y1 = sim2.var("_player_y")
sim2.hold(1, 0x04, 0.5)             # joystick baixo (bit Q)
check("joystick baixo (Q) move no modo joystick",
      sim2.var("_player_y") >= y1 + 6,
      "player_y %d -> %d" % (y1, sim2.var("_player_y")))
sim2.press(1, 0x20, 0.12)           # toque no fogo lanca
sim2.run(0.3)
check("toque no fogo lanca o disco",
      sim2.var("_shots_thrown") >= 1,
      "lancamentos=%d" % sim2.var("_shots_thrown"))
check("nao travou (halted=False)", not sim2.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

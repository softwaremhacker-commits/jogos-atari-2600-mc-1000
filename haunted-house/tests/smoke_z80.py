#!/usr/bin/env python3
"""Smoke test do binario do Haunted House num emulador Z80 generico.

Nao usa a BIOS do MC-1000: carrega o binario em 0x0100, entra em
0x0200 (modo gaming/TLOAD do z88dk), simula as portas do
AY-3-8910 e a porta 0x80, dispara o interrupt de 368 Hz e confere
a VRAM (0x8000, CG6 128x192). Variaveis sao lidas da memoria
pelos enderecos do .map do build (-m). Objetos: _objs, struct de
4 ints (room, x, y, lock); room -1 = com o heroi, -3 = peca da
urna depositada. Monstros: _monsters, struct de 5 ints (room, x,
y, acc, timer); 0 morcego, 1 aranha, 2 fantasma.

A simulacao do AY impoe a direcao do registrador 7, comecando de
proposito com reg7=0xFF: se o jogo nao reescrever o reg7 a cada
varredura, nenhuma tecla aparece.

Matriz simulada (bits ativos em 0):
  Y1 (0xFD): A=01 I/joy-sobe=02 Q/joy-desce=04 Y/joy-esq=08
             1/joy-dir=10 9/fogo=20
  Y0 (0xFE): P=04   Y5 (0xDF): M=02   Y7 (0x7F): O=02
  Y4 (0xEF): espaco=08

Cenarios, cada um numa maquina fresca:
  1. titulo, O/P muda o nivel, M comeca (teclado): escuro total
     (tela azul, so os olhos), P/O/Q/A movem, porta da frente
     barra sem a urna, fogo acende fosforo (disco de luz verde/
     vermelho) e o escuro volta quando ele apaga.
  2. peca da urna plantada e pega e depositada na entrada;
     encostar em outro objeto troca (um por vez).
  3. porta trancada barra sem chave, chave destranca e passa;
     escada norte sobe de andar e a sul desce.
  4. fantasma plantado assusta: perde 1 dos 9 sustos e renasce
     na entrada.
  5. cetro plantado repele o fantasma sem perder susto.
  6. urna completa plantada: sai pela porta da frente, vence,
     fogo na tela de vitoria sobe o nivel e recomeca.
  7. fogo do joystick comeca (modo joystick): 4 direcoes e
     fogo acende fosforo.
  8. nivel 1 tem luz fraca permanente sem fosforo.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "haunted-house"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/haunted-house-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_hero_x", "_hero_y", "_room", "_carrying", "_lives",
             "_score", "_deaths", "_scares", "_repels", "_unlocks",
             "_matches_lit", "_pieces_home", "_win_flag", "_level",
             "_match_timer", "_objs", "_monsters",
             "_control_joystick_mode", "_ticks", "_invuln_timer",
             "_frame_no"):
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

    def hold(self, line, mask, sec, sample=None):
        self.pressed[line] = mask
        self.run(sec, sample=sample)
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

    def read_at(self, addr):
        v = self.m.memory[addr] | (self.m.memory[addr + 1] << 8)
        return v - 0x10000 if v & 0x8000 else v

    def obj(self, i):
        base = symbols["_objs"] + i * 8
        return [self.read_at(base + k * 2) for k in range(4)]

    def poke_obj(self, i, room, x, y):
        base = symbols["_objs"] + i * 8
        for k, v in enumerate((room, x, y, 0)):
            self.poke_at(base + k * 2, v)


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


def invuln(sim):
    sim.poke("_invuln_timer", 90)


def wait_frame(sim):
    """espera o quadro terminar (frame_no virar): a tela esta
    completa, antes do proximo apagar/desenhar"""
    f = sim.var("_frame_no")
    for _ in range(200):
        sim.run(0.01, sample=invuln)
        if sim.var("_frame_no") != f:
            return


def start_keyboard(sim):
    sim.run(2)
    sim.press(5, 0x02)              # M comeca (teclado)
    sim.run(0.5)


def poke_monster(sim, i, room, x, y):
    base = symbols["_monsters"] + i * 10
    for k, v in enumerate((room, x, y, 0, 600)):
        sim.poke_at(base + k * 2, v)


def monster(sim, i):
    base = symbols["_monsters"] + i * 10
    return [sim.read_at(base + k * 2) for k in range(5)]


# ---------- cenario 1: titulo, nivel, escuro, fosforo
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
check("tela de titulo desenhada (noite azul + mansao vermelha)",
      sim.colors()[2] > 8000 and sim.colors()[3] > 1000
      and sim.colors()[1] > 500,
      str(sim.colors()))
save_images(sim, "/tmp/haunted-house-title.ppm", "preview-title.png")
print("preview-title.png atualizado")
sim.press(0, 0x04)                  # P sobe o nivel no titulo
check("P no titulo sobe o nivel", sim.var("_level") == 3,
      "nivel=%d" % sim.var("_level"))
sim.press(7, 0x02)                  # O desce o nivel
check("O no titulo desce o nivel", sim.var("_level") == 2,
      "nivel=%d" % sim.var("_level"))

sim.press(5, 0x02)                  # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado, entrada, 9 sustos",
      sim.var("_control_joystick_mode") == 0 and sim.var("_lives") == 9
      and sim.var("_room") == 0 and sim.var("_carrying") == -1
      and sim.var("_pieces_home") == 0,
      "vidas=%d sala=%d" % (sim.var("_lives"), sim.var("_room")))
wait_frame(sim)
cols = sim.colors()
check("escuro total: tela azul, so olhos/HUD (sem chao verde)",
      cols[2] > 20000 and cols[0] < 1000, str(cols))
x0, y0 = sim.var("_hero_x"), sim.var("_hero_y")
sim.hold(0, 0x04, 0.4)              # P direita
check("P move para a direita", sim.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim.var("_hero_x")))
x1 = sim.var("_hero_x")
sim.hold(7, 0x02, 0.4)              # O esquerda
check("O move para a esquerda", sim.var("_hero_x") <= x1 - 8,
      "hero_x %d -> %d" % (x1, sim.var("_hero_x")))
sim.hold(1, 0x04, 0.4)              # Q sobe (teclado)
check("Q sobe no modo teclado", sim.var("_hero_y") <= y0 - 8,
      "hero_y %d -> %d" % (y0, sim.var("_hero_y")))
y1 = sim.var("_hero_y")
sim.hold(1, 0x01, 0.4)              # A desce
check("A desce", sim.var("_hero_y") >= y1 + 8,
      "hero_y %d -> %d" % (y1, sim.var("_hero_y")))
# porta da frente barra sem a urna completa
sim.poke("_hero_x", 20)
sim.poke("_hero_y", 100)
sim.hold(7, 0x02, 1.5, sample=invuln)
check("porta da frente barra sem as 3 pecas",
      sim.var("_room") == 0 and sim.var("_win_flag") == 0
      and sim.var("_hero_x") >= 8,
      "sala=%d hero_x=%d" % (sim.var("_room"), sim.var("_hero_x")))
# fogo acende o fosforo e revela o entorno
sim.poke("_hero_x", 61)
sim.poke("_hero_y", 100)
sim.press(5, 0x02)                  # M = fogo: fosforo
wait_frame(sim)
cols = sim.colors()
check("fogo acende fosforo e revela a sala (verde/vermelho)",
      sim.var("_matches_lit") >= 1 and sim.var("_match_timer") > 0
      and cols[0] > 4000 and cols[2] < 21000,
      "fosforos=%d timer=%d cores=%s" % (sim.var("_matches_lit"),
      sim.var("_match_timer"), cols))
sim.poke("_match_timer", 1)
for _ in range(40):
    sim.run(0.05, sample=invuln)
    if sim.var("_match_timer") == 0:
        break
wait_frame(sim)
cols = sim.colors()
check("fosforo apaga e o escuro volta",
      sim.var("_match_timer") == 0 and cols[2] > 20000
      and cols[0] < 1000, str(cols))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))
check("nao travou (halted=False)", not sim.m.halted)

# previa do jogo: fosforo aceso com os 3 monstros plantados
simp = Sim()
start_keyboard(simp)
simp.poke("_hero_x", 44)
simp.poke("_hero_y", 76)
poke_monster(simp, 0, 0, 16, 56)    # morcego
poke_monster(simp, 1, 0, 68, 96)    # aranha
poke_monster(simp, 2, 0, 72, 52)    # fantasma
simp.poke_obj(0, 0, 60, 92)         # chave no chao, na luz
simp.press(5, 0x02)                 # acende o fosforo
for _ in range(30):             # quadro completo com heroi visivel
    wait_frame(simp)
    if simp.pixel(46, 80) == 3:
        break
print("previa: cores", simp.colors(),
      "timer", simp.var("_match_timer"))
save_images(simp, PPM)
print("preview.png atualizado")

# ---------- cenario 2: pega, deposita, troca (um por vez)
sim2 = Sim()
start_keyboard(sim2)
sim2.poke("_room", 3)
sim2.poke("_hero_x", 61)
sim2.poke("_hero_y", 64)
sim2.run(0.6, sample=invuln)
check("pegou a peca da urna",
      sim2.var("_carrying") == 3,
      "carregando=%d" % sim2.var("_carrying"))
sim2.poke("_room", 0)
sim2.poke("_hero_x", 61)
sim2.poke("_hero_y", 120)
sim2.run(0.6, sample=invuln)
check("depositou a peca na entrada e pontuou",
      sim2.var("_pieces_home") == 1 and sim2.var("_carrying") == -1
      and sim2.obj(3)[0] == -3 and sim2.var("_score") >= 100,
      "pecas=%d pontos=%d" % (sim2.var("_pieces_home"),
                              sim2.var("_score")))
sim2.poke_obj(0, 0, sim2.var("_hero_x"), sim2.var("_hero_y"))
sim2.run(0.6, sample=invuln)
check("pegou a chave", sim2.var("_carrying") == 0,
      "carregando=%d" % sim2.var("_carrying"))
sim2.poke_obj(2, 0, sim2.var("_hero_x"), sim2.var("_hero_y"))
sim2.run(0.6, sample=invuln)
check("um objeto por vez: encostar no cetro troca pela chave",
      sim2.var("_carrying") == 2 and sim2.obj(0)[0] == 0,
      "carregando=%d chave_sala=%d" % (sim2.var("_carrying"),
                                       sim2.obj(0)[0]))

# ---------- cenario 3: porta trancada e escadas
sim3 = Sim()
start_keyboard(sim3)
sim3.poke("_room", 5)
sim3.poke("_hero_x", 100)
sim3.poke("_hero_y", 100)
sim3.hold(0, 0x04, 1.5, sample=invuln)   # P contra a porta
check("porta trancada barra sem a chave",
      sim3.var("_room") == 5 and sim3.var("_unlocks") == 0
      and sim3.var("_hero_x") <= 114,
      "sala=%d hero_x=%d" % (sim3.var("_room"),
                             sim3.var("_hero_x")))
sim3.poke("_carrying", 0)
sim3.poke_obj(0, -1, 0, 0)
sim3.hold(0, 0x04, 2.0, sample=invuln)   # P com a chave
check("chave destranca a porta e passa",
      sim3.var("_unlocks") >= 1 and sim3.var("_room") == 6,
      "aberturas=%d sala=%d" % (sim3.var("_unlocks"),
                                sim3.var("_room")))
sim3.poke("_room", 1)
sim3.poke("_hero_x", 61)
sim3.poke("_hero_y", 40)
sim3.hold(1, 0x04, 2.0, sample=invuln)   # Q pela escada norte
check("escada norte sobe do terreo ao 2o andar",
      sim3.var("_room") == 5, "sala=%d" % sim3.var("_room"))
sim3.hold(1, 0x01, 3.0, sample=invuln)   # A pela escada sul
check("escada sul desce de volta ao terreo",
      sim3.var("_room") == 1, "sala=%d" % sim3.var("_room"))

# ---------- cenario 4: susto perde vida e renasce
sim4 = Sim()
start_keyboard(sim4)
sim4.poke("_room", 6)
sim4.poke("_invuln_timer", 0)
poke_monster(sim4, 2, 6, sim4.var("_hero_x") + 2,
             sim4.var("_hero_y"))
sim4.run(0.6)
check("fantasma assusta: perde 1 dos 9 e renasce na entrada",
      sim4.var("_scares") >= 1 and sim4.var("_lives") == 8
      and sim4.var("_room") == 0,
      "sustos=%d vidas=%d sala=%d" % (sim4.var("_scares"),
      sim4.var("_lives"), sim4.var("_room")))

# ---------- cenario 5: cetro repele
sim5 = Sim()
start_keyboard(sim5)
sim5.poke("_carrying", 2)
sim5.poke_obj(2, -1, 0, 0)
sim5.poke("_invuln_timer", 0)
poke_monster(sim5, 2, 0, sim5.var("_hero_x") + 2,
             sim5.var("_hero_y"))
sim5.run(1.0)
check("cetro repele o fantasma sem perder susto",
      sim5.var("_repels") >= 1 and sim5.var("_lives") == 9,
      "repelidos=%d vidas=%d fantasma=%s" % (sim5.var("_repels"),
      sim5.var("_lives"), monster(sim5, 2)))

# ---------- cenario 6: urna completa sai e vence
sim6 = Sim()
start_keyboard(sim6)
sim6.poke("_pieces_home", 3)
sim6.poke("_hero_x", 20)
sim6.poke("_hero_y", 100)
sim6.hold(7, 0x02, 1.5, sample=invuln)   # O pela porta da frente
check("urna completa: sai pela porta da frente e vence",
      sim6.var("_win_flag") == 1 and sim6.var("_score") >= 500,
      "win=%d pontos=%d" % (sim6.var("_win_flag"),
                            sim6.var("_score")))
sim6.press(5, 0x02)                      # fogo na tela de vitoria
sim6.run(0.5)
check("vitoria sobe o nivel", sim6.var("_level") == 3,
      "nivel=%d" % sim6.var("_level"))
sim6.run(1.5)                            # titulo termina de desenhar
sim6.hold(5, 0x02, 1.0)                  # comeca de novo
sim6.run(0.5)
check("nova partida: 9 sustos e urna zerada",
      sim6.var("_lives") == 9 and sim6.var("_pieces_home") == 0
      and sim6.var("_room") == 0,
      "vidas=%d pecas=%d" % (sim6.var("_lives"),
                             sim6.var("_pieces_home")))

# ---------- cenario 7: fogo comeca no modo joystick
sim7 = Sim()
sim7.run(2)
sim7.press(1, 0x20)                      # fogo / tecla 9
sim7.run(0.5)
check("fogo comeca no modo joystick",
      sim7.var("_control_joystick_mode") == 1
      and sim7.var("_lives") == 9 and sim7.var("_room") == 0)
x0, y0 = sim7.var("_hero_x"), sim7.var("_hero_y")
sim7.hold(1, 0x10, 0.4)                  # joystick direita
check("joystick direita move", sim7.var("_hero_x") >= x0 + 8,
      "hero_x %d -> %d" % (x0, sim7.var("_hero_x")))
x1 = sim7.var("_hero_x")
sim7.hold(1, 0x08, 0.4)                  # joystick esquerda
check("joystick esquerda move", sim7.var("_hero_x") <= x1 - 8,
      "hero_x %d -> %d" % (x1, sim7.var("_hero_x")))
sim7.hold(1, 0x02, 0.4)                  # joystick cima
check("joystick cima move", sim7.var("_hero_y") <= y0 - 8,
      "hero_y %d -> %d" % (y0, sim7.var("_hero_y")))
y1 = sim7.var("_hero_y")
sim7.hold(1, 0x04, 0.4)                  # joystick baixo (Q eletrico)
check("joystick baixo move no modo joystick",
      sim7.var("_hero_y") >= y1 + 8,
      "hero_y %d -> %d" % (y1, sim7.var("_hero_y")))
sim7.press(1, 0x20)                      # fogo acende fosforo
sim7.run(0.3, sample=invuln)
check("fogo do joystick acende fosforo",
      sim7.var("_matches_lit") >= 1
      and sim7.var("_match_timer") > 0,
      "fosforos=%d" % sim7.var("_matches_lit"))
check("nao travou no joystick (halted=False)", not sim7.m.halted)

# ---------- cenario 8: nivel 1 com luz fraca permanente
sim8 = Sim()
sim8.run(2)
sim8.press(7, 0x02)                      # O: nivel 1
sim8.press(5, 0x02)                      # M comeca
sim8.run(0.5, sample=invuln)
wait_frame(sim8)
cols = sim8.colors()
check("nivel 1: luz fraca permanente sem fosforo",
      sim8.var("_level") == 1 and sim8.var("_match_timer") == 0
      and cols[0] > 1000, str(cols))

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

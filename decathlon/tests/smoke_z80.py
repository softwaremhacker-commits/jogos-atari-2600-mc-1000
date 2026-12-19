#!/usr/bin/env python3
"""Smoke test do binario do DECATHLON num emulador Z80 generico.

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

Cenarios, cada um numa maquina fresca (teclado, salvo o ultimo):
  1. titulo -> M -> menu -> decatlo completo: 100 m balancando
     O/P, chegada com pontos e sequencia automatica para a
     prova 2, total espelhado em MC_SCOREA; previa do titulo.
  2. salto em distancia avulso: corrida, fogo segura o angulo,
     solta e voa para a areia com marca e pontos; previa.
  3. peso: balanco junta forca, angulo e arremesso com marca.
  4. altura: corrida e fogo perto do sarrafo, voo sobre ele.
  5. 400 m: balanco gasta folego; chegada pontua.
  6. barreiras: balanco, fogo salta, chegada pontua.
  7. disco: forca, angulo dentro do setor e lancamento.
  8. vara: fogo na caixa, fogo de novo no topo, voo ao sarrafo.
  9. dardo: corrida, angulo antes da linha e lancamento.
 10. 1500 m: balanco e chegada pontua.
 11. fogo do joystick comeca (modo joystick): navega no menu,
     entra no salto em distancia e corre balancando a alavanca.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "decathlon"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/decathlon-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_cur_event", "_menu_sel", "_ev_score", "_ev_done",
             "_total_score", "_ev_pts", "_time_left", "_player_x",
             "_player_y", "_speed_v", "_power_v", "_distance_v",
             "_dist16", "_phase_v", "_angle_v", "_mark_v",
             "_last_mark", "_attempts_v", "_bar_v", "_air_state",
             "_stamina_v", "_decathlon_mode", "_falls",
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

    def run(self, sec):
        steps = int(sec * 368)
        for i in range(steps):
            self.m.ticks_to_stop = 3579545 // 368
            self.m.run()
            self.m.on_handle_active_int()

    def press(self, line, mask, sec=0.35):
        self.pressed[line] = mask
        self.run(sec)
        self.pressed[line] = 0
        self.run(0.3)

    def hold(self, line, mask, sec):
        self.pressed[line] = mask
        self.run(sec)
        self.pressed[line] = 0

    def waggle(self, sec, joy=False):
        """balanco esquerda/direita alternando a cada 0,09 s"""
        left = (1, 0x08) if joy else (7, 0x02)    # Y ou O
        right = (1, 0x10) if joy else (0, 0x04)   # 1 ou P
        t = 0.0
        side = 0
        while t < sec:
            line, mask = left if side == 0 else right
            self.pressed[line] = mask
            self.run(0.09)
            self.pressed[line] = 0
            side ^= 1
            t += 0.09

    def waggle_until(self, cond, max_sec=14, joy=False):
        t = 0.0
        while t < max_sec and not cond(self):
            self.waggle(0.18, joy=joy)
            t += 0.18
        return cond(self)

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

    def ev_score(self, i):
        addr = symbols["_ev_score"] + 2 * i
        return self.m.memory[addr] | (self.m.memory[addr + 1] << 8)

    def ev_done(self, i):
        return self.m.memory[symbols["_ev_done"] + i]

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


def goto_menu(event):
    """titulo (M) -> menu -> navega ate a prova (0 = decatlo)."""
    sim = Sim()
    sim.run(3)                          # desenho do titulo
    sim.press(5, 0x02)                  # M: modo teclado
    sim.run(1.2)                        # desenho do menu
    if event == 0:
        pass
    elif event % 2 == 1:                # impar: so desce
        for _ in range(1 + (event - 1) // 2):
            sim.press(1, 0x01)          # A: desce
            sim.run(0.7)
    else:                               # par: desce, direita, desce
        sim.press(1, 0x01)
        sim.run(0.7)
        sim.press(0, 0x04)              # P: direita
        sim.run(0.7)
        for _ in range((event - 2) // 2):
            sim.press(1, 0x01)
            sim.run(0.7)
    return sim


def wait_until(sim, cond, max_sec=14):
    t = 0.0
    while t < max_sec and not cond(sim):
        sim.run(0.25)
        t += 0.25
    return cond(sim)


def start_event(event):
    sim = goto_menu(event)
    sim.press(5, 0x02)                  # M: comeca a prova
    wait_until(sim, lambda s: s.var("_cur_event") == event
               and s.var("_phase_v") == 1)
    return sim


def finish_attempt_event(sim, event):
    """forca o fim das tentativas e confere o registro no menu."""
    sim.poke("_attempts_v", 3)
    if "_fails_v" in symbols:
        sim.poke("_fails_v", 2)
    wait_until(sim, lambda s: s.var("_cur_event") == 0)
    return sim.var("_cur_event") == 0 and sim.ev_done(event - 1) == 1


# ---------- cenario 1: titulo, menu e decatlo (100 m)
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
check("titulo desenhado (ceu azul, pista vermelha, campo verde)",
      sim.colors()[2] > 9000 and sim.colors()[3] > 1500
      and sim.colors()[0] > 800 and sim.colors()[1] > 100,
      str(sim.colors()))
best_t = [None, -1]
for _ in range(40):                     # captura com o blink inteiro
    sim.run(0.1)
    yel = sum(1 for yy in range(96, 104) for xx in range(128)
              if sim.pixel(xx, yy) == 1)
    if yel > best_t[1]:
        best_t[1] = yel
        best_t[0] = bytes(sim.m.memory[0x8000:0x8000 + 6144])


class SnapT:
    def pixel(self, x, y):
        b = best_t[0][y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(SnapT(), "/tmp/decathlon-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02)                      # M: modo teclado -> menu
sim.run(1.2)
check("M comeca no modo teclado e abre o menu",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_cur_event") == 0 and sim.var("_menu_sel") == 0)
sim.press(1, 0x01)                      # A: desce p/ 100M
sim.run(0.7)
check("menu desce para a prova 1", sim.var("_menu_sel") == 1)
sim.press(0, 0x04)                      # P: direita p/ DISTANCIA
sim.run(0.7)
check("menu direita vai para a prova 2", sim.var("_menu_sel") == 2)
sim.press(7, 0x02)                      # O: esquerda volta
sim.run(0.7)
sim.press(1, 0x04)                      # Q: sobe p/ decatlo
sim.run(0.7)
check("menu esquerda/sobe volta ao decatlo completo",
      sim.var("_menu_sel") == 0, "sel=%d" % sim.var("_menu_sel"))
sim.press(5, 0x02)                      # M: decatlo completo
wait_until(sim, lambda s: s.var("_cur_event") == 1
           and s.var("_phase_v") == 1)
check("decatlo comeca nos 100 m",
      sim.var("_cur_event") == 1 and sim.var("_decathlon_mode") == 1)
sim.waggle(2.5)
check("balancar O/P acelera e a distancia anda",
      sim.var("_speed_v") > 55 and sim.var("_distance_v") > 8,
      "vel=%d dist=%d" % (sim.var("_speed_v"),
                          sim.var("_distance_v")))
sim.poke("_dist16", 98 << 4)            # perto da chegada
sim.waggle_until(lambda s: s.var("_phase_v") == 4, 6)
check("cruza os 100 m e pontua pelo tempo",
      sim.var("_phase_v") == 4 and sim.varu("_ev_pts") > 0,
      "pts=%d" % sim.varu("_ev_pts"))
wait_until(sim, lambda s: s.var("_cur_event") == 2)
check("decatlo registra os 100 m e segue para a prova 2",
      sim.ev_done(0) == 1 and sim.ev_score(0) > 0
      and sim.var("_cur_event") == 2
      and sim.varu("_total_score") == sim.ev_score(0),
      "prova1=%d total=%d atual=%d" % (sim.ev_score(0),
      sim.varu("_total_score"), sim.var("_cur_event")))
check("total espelhado no modo de jogo (MC_SCOREA)",
      sim.m.memory[0x0123] == min(255, sim.varu("_total_score") // 100),
      "MC_SCOREA=%d total=%d" % (sim.m.memory[0x0123],
                                 sim.varu("_total_score")))
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 2: salto em distancia
sim2 = start_event(2)
check("menu entra no salto em distancia",
      sim2.var("_cur_event") == 2 and sim2.var("_menu_sel") == 2)
ok = sim2.waggle_until(lambda s: s.var("_distance_v") >= 24, 14)
check("corrida de aproximacao chega perto da tabua", ok,
      "dist=%d vel=%d" % (sim2.var("_distance_v"),
                          sim2.var("_speed_v")))
sim2.hold(5, 0x02, 0.32)                # M segurado: angulo sobe
ang = sim2.var("_angle_v")
best = [None, -1]
for _ in range(24):                     # captura no voo, quadro inteiro
    sim2.run(0.06)
    score = sum(1 for yy in range(110, 175) for xx in range(128)
                if sim2.pixel(xx, yy) == 2)
    if score > best[1]:
        best[1] = score
        best[0] = bytes(sim2.m.memory[0x8000:0x8000 + 6144])
snap = best[0]


class Snap:
    def pixel(self, x, y):
        b = snap[y * 32 + (x >> 2)]
        return (b >> (6 - (x & 3) * 2)) & 3


save_images(Snap(), PPM)
print("preview.png atualizado")
sim2.run(2.2)
check("salto com angulo marca distancia e pontua",
      sim2.var("_mark_v") > 300 and sim2.varu("_ev_pts") > 0,
      "angulo=%d marca=%dcm pts=%d" % (ang, sim2.var("_mark_v"),
                                       sim2.varu("_ev_pts")))
check("fim das tentativas registra o salto e volta ao menu",
      finish_attempt_event(sim2, 2) and sim2.ev_score(1) > 0,
      "prova2=%d" % sim2.ev_score(1))

# ---------- cenario 3: arremesso de peso
sim3 = start_event(3)
check("menu entra no peso", sim3.var("_cur_event") == 3)
sim3.waggle(2.2)
check("balanco junta forca no circulo", sim3.var("_power_v") > 45,
      "forca=%d" % sim3.var("_power_v"))
sim3.hold(5, 0x02, 0.5)                 # angulo
sim3.run(2.6)                           # voo + resultado
check("arremesso de peso marca e pontua",
      sim3.var("_mark_v") > 800 and sim3.varu("_ev_pts") > 0,
      "marca=%dcm pts=%d" % (sim3.var("_mark_v"),
                             sim3.varu("_ev_pts")))
check("fim do peso registra e volta ao menu",
      finish_attempt_event(sim3, 3) and sim3.ev_score(2) > 0)

# ---------- cenario 4: salto em altura
sim4 = start_event(4)
check("menu entra na altura com sarrafo a 1,70 m",
      sim4.var("_cur_event") == 4 and sim4.var("_bar_v") == 170)
sim4.waggle_until(lambda s: s.var("_distance_v") >= 24, 14)
sim4.press(5, 0x02, 0.2)                # fogo: salta
sim4.run(2.4)
check("salto sobre o sarrafo resolve (passou ou derrubou)",
      sim4.var("_phase_v") == 4
      and (sim4.var("_last_mark") == 170 or sim4.var("_falls") >= 1),
      "marca=%d quedas=%d sarrafo=%d" % (sim4.var("_mark_v"),
      sim4.var("_falls"), sim4.var("_bar_v")))
sim4.poke("_bar_v", 230)
check("fim da altura registra e volta ao menu",
      finish_attempt_event(sim4, 4))

# ---------- cenario 5: 400 m
sim5 = start_event(5)
check("menu entra nos 400 m", sim5.var("_cur_event") == 5)
sim5.waggle(4)
check("correr forte gasta o folego nos 400 m",
      sim5.var("_speed_v") > 55 and sim5.var("_stamina_v") < 1000,
      "vel=%d folego=%d dist=%d" % (sim5.var("_speed_v"),
      sim5.var("_stamina_v"), sim5.var("_distance_v")))
sim5.poke("_dist16", 398 << 4)
sim5.waggle_until(lambda s: s.var("_phase_v") == 4, 6)
check("chegada dos 400 m pontua", sim5.varu("_ev_pts") > 0,
      "pts=%d" % sim5.varu("_ev_pts"))
wait_until(sim5, lambda s: s.var("_cur_event") == 0)
check("fim dos 400 m registra e volta ao menu",
      sim5.var("_cur_event") == 0 and sim5.ev_done(4) == 1
      and sim5.ev_score(4) > 0)

# ---------- cenario 6: 110 m com barreiras
sim6 = start_event(6)
check("menu entra nas barreiras", sim6.var("_cur_event") == 6)
sim6.waggle(2.2)
air_seen = False
sim6.pressed[5] = 0x02                  # M: salta a barreira
for _ in range(12):
    sim6.run(0.08)
    air_seen = air_seen or sim6.var("_air_state") == 1 \
        or sim6.var("_player_y") < 158
sim6.pressed[5] = 0
check("fogo salta a barreira", air_seen,
      "y=%d" % sim6.var("_player_y"))
sim6.poke("_dist16", 108 << 4)
sim6.waggle_until(lambda s: s.var("_phase_v") == 4, 6)
check("chegada das barreiras pontua", sim6.varu("_ev_pts") > 0,
      "pts=%d quedas=%d" % (sim6.varu("_ev_pts"),
                            sim6.var("_falls")))
wait_until(sim6, lambda s: s.var("_cur_event") == 0)
check("fim das barreiras registra e volta ao menu",
      sim6.var("_cur_event") == 0 and sim6.ev_done(5) == 1)

# ---------- cenario 7: lancamento de disco
sim7 = start_event(7)
check("menu entra no disco", sim7.var("_cur_event") == 7)
sim7.waggle(2.2)
sim7.hold(5, 0x02, 0.45)                # angulo dentro do setor
sim7.run(2.6)
check("disco lancado marca e pontua",
      sim7.var("_mark_v") > 2000 and sim7.varu("_ev_pts") > 0,
      "marca=%dcm pts=%d" % (sim7.var("_mark_v"),
                             sim7.varu("_ev_pts")))
check("fim do disco registra e volta ao menu",
      finish_attempt_event(sim7, 7) and sim7.ev_score(6) > 0)

# ---------- cenario 8: salto com vara
sim8 = start_event(8)
check("menu entra na vara com sarrafo a 4,00 m",
      sim8.var("_cur_event") == 8 and sim8.var("_bar_v") == 400)
sim8.waggle_until(lambda s: s.var("_distance_v") >= 24, 14)
sim8.press(5, 0x02, 0.15)               # fogo: planta a vara
sim8.run(0.45)
sim8.press(5, 0x02, 0.15)               # fogo no topo
sim8.run(2.2)
check("voo da vara resolve no sarrafo",
      sim8.var("_phase_v") == 4
      and (sim8.var("_last_mark") == 400 or sim8.var("_falls") >= 1),
      "marca=%d quedas=%d" % (sim8.var("_mark_v"),
                              sim8.var("_falls")))
sim8.poke("_bar_v", 560)
check("fim da vara registra e volta ao menu",
      finish_attempt_event(sim8, 8))

# ---------- cenario 9: lancamento de dardo
sim9 = start_event(9)
check("menu entra no dardo", sim9.var("_cur_event") == 9)
sim9.waggle_until(lambda s: s.var("_distance_v") >= 25, 14)
sim9.hold(5, 0x02, 0.3)                 # angulo antes da linha
sim9.run(2.8)
check("dardo lancado marca e pontua",
      sim9.var("_mark_v") > 2500 and sim9.varu("_ev_pts") > 0,
      "marca=%dcm pts=%d" % (sim9.var("_mark_v"),
                             sim9.varu("_ev_pts")))
check("fim do dardo registra e volta ao menu",
      finish_attempt_event(sim9, 9) and sim9.ev_score(8) > 0)

# ---------- cenario 10: 1500 m
sim10 = start_event(10)
check("menu entra nos 1500 m", sim10.var("_cur_event") == 10)
sim10.waggle(3)
check("balanco acelera nos 1500 m", sim10.var("_speed_v") > 55,
      "vel=%d dist=%d" % (sim10.var("_speed_v"),
                          sim10.var("_distance_v")))
sim10.poke("_dist16", 1497 << 4)
sim10.waggle_until(lambda s: s.var("_phase_v") == 4, 6)
check("chegada dos 1500 m pontua", sim10.varu("_ev_pts") > 0,
      "pts=%d" % sim10.varu("_ev_pts"))
wait_until(sim10, lambda s: s.var("_cur_event") == 0)
check("fim dos 1500 m registra e volta ao menu",
      sim10.var("_cur_event") == 0 and sim10.ev_done(9) == 1)

# ---------- cenario 11: joystick comeca, navega e corre
sim11 = Sim()
sim11.run(3)
sim11.press(1, 0x20)                    # fogo: modo joystick
sim11.run(1.2)
check("fogo comeca no modo joystick e abre o menu",
      sim11.var("_control_joystick_mode") == 1
      and sim11.var("_cur_event") == 0)
sim11.press(1, 0x04)                    # joystick baixo
sim11.run(0.7)
check("joystick baixo desce no menu", sim11.var("_menu_sel") == 1,
      "sel=%d" % sim11.var("_menu_sel"))
sim11.press(1, 0x10)                    # joystick direita
sim11.run(0.7)
check("joystick direita vai para a prova 2",
      sim11.var("_menu_sel") == 2, "sel=%d" % sim11.var("_menu_sel"))
sim11.press(1, 0x20)                    # fogo entra na prova
wait_until(sim11, lambda s: s.var("_cur_event") == 2
           and s.var("_phase_v") == 1)
check("fogo do joystick entra no salto em distancia",
      sim11.var("_cur_event") == 2)
sim11.waggle(2.5, joy=True)
check("balancar a alavanca acelera o atleta",
      sim11.var("_speed_v") > 45 and sim11.var("_distance_v") > 5,
      "vel=%d dist=%d" % (sim11.var("_speed_v"),
                          sim11.var("_distance_v")))
check("nao travou (halted=False)", not sim11.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

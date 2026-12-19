#!/usr/bin/env python3
"""Smoke test do binario do GHOSTBUSTERS num emulador Z80 generico.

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
  1. titulo -> M comeca (teclado): loja, sair sem equipamento e
     negado, compra mochila e armadilhas, sai para o mapa.
  2. mapa -> predio assombrado -> direcao: volante, aspirar
     fantasma (+100), batida no transito (-200), chegada.
  3. captura: baixo solta a armadilha, fogo mantem os feixes,
     fantasma preso, pagamento e volta ao mapa.
  4. tempo da captura zerando -> fantasma escapa, PK sobe.
  5. PK no limite -> fim de jogo.
  6. meta batida -> templo -> captura final -> vitoria.
  7. fogo do joystick comeca (modo joystick): navega e compra
     na loja com cima/baixo/fogo do joystick.
"""
import re
import sys
import z80

BIN = sys.argv[1] if len(sys.argv) > 1 else "ghostbusters"
PPM = sys.argv[2] if len(sys.argv) > 2 else "/tmp/ghostbusters-screen.ppm"

symbols = {}
try:
    for line in open(BIN + ".map"):
        mm = re.match(r"(_\w+)\s+=\s+\$([0-9A-Fa-f]+)", line)
        if mm:
            symbols[mm.group(1)] = int(mm.group(2), 16)
except OSError:
    pass
for name in ("_game_state", "_money", "_pk", "_pk_ticks",
             "_captures", "_escapes", "_vacuumed", "_hits_count",
             "_traps", "_has_pack", "_shop_sel", "_map_x", "_map_y",
             "_haunted_x", "_haunted_y", "_temple_unlocked",
             "_car_x", "_drive_dist", "_dest_final", "_hunter_x",
             "_ghost_x", "_ghost_y", "_capture_prog",
             "_capture_time", "_trap_dropped", "_beam_on",
             "_control_joystick_mode", "_ticks",
             "_traffic_x", "_traffic_y", "_traffic_on",
             "_dgh_x", "_dgh_y", "_dgh_on"):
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

    def poke_byte(self, name, idx, value):
        self.m.memory[symbols[name] + idx] = value & 0xFF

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
    sim.run(3)
    sim.press(5, 0x02, 0.6)             # M comeca (teclado)
    sim.run(0.5)
    return sim


def buy_and_exit(sim):
    """loja (teclado): compra mochila + armadilhas e sai p/ mapa"""
    sim.press(5, 0x02, 0.3)             # M compra mochila
    sim.press(1, 0x01, 0.3)             # A desce
    sim.press(5, 0x02, 0.3)             # M compra armadilhas
    sim.press(1, 0x01, 0.3)             # A desce p/ SAIR
    sim.press(5, 0x02, 0.3)             # M sai
    sim.run(0.5)


# ---------- cenario 1: titulo, loja, compras, mapa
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
check("tela de titulo desenhada (ceu azul + rua verde)",
      sim.colors()[2] > 6000 and sim.colors()[0] > 3000,
      str(sim.colors()))
best = (-1, None)
for _ in range(15):
    sim.run(0.03)
    snap = SnapBytes(bytes(sim.m.memory[0x8000:0x8000 + 6144]))
    yellow = sum(1 for y in range(180, 192) for x in range(128)
                 if snap.pixel(x, y) == 1)
    if yellow > best[0]:
        best = (yellow, snap)
save_images(best[1], "/tmp/ghostbusters-title.ppm", "preview-title.png")
print("preview-title.png atualizado")

sim.press(5, 0x02, 0.6)                 # M comeca (teclado)
sim.run(0.5)
check("M comeca no modo teclado: loja, emprestimo $10000, PK 20",
      sim.var("_control_joystick_mode") == 0
      and sim.var("_game_state") == 1
      and sim.varu("_money") == 10000 and sim.var("_pk") == 20,
      "estado=%d saldo=%d pk=%d" % (sim.var("_game_state"),
      sim.varu("_money"), sim.var("_pk")))
sim.press(1, 0x01, 0.3)                 # A desce
sim.press(1, 0x01, 0.3)                 # A desce p/ SAIR
sim.press(5, 0x02, 0.3)                 # M tenta sair sem nada
sim.run(0.3)
check("sair da loja sem equipamento e negado",
      sim.var("_game_state") == 1 and sim.var("_has_pack") == 0)
sim.press(1, 0x04, 0.3)                 # Q sobe
sim.press(1, 0x04, 0.3)                 # Q sobe p/ mochila
buy_and_exit(sim)
check("comprou mochila e 3 armadilhas por $2800 e foi ao mapa",
      sim.var("_game_state") == 2 and sim.var("_has_pack") == 1
      and sim.var("_traps") == 3 and sim.varu("_money") == 7200,
      "estado=%d saldo=%d arm=%d" % (sim.var("_game_state"),
      sim.varu("_money"), sim.var("_traps")))
check("mapa CG6 desenhado (predios verdes + janelas amarelas)",
      sim.colors()[0] > 3000 and sim.colors()[1] > 500,
      str(sim.colors()))

# ---------- cenario 2: mapa -> direcao -> captura (preview)
sim.poke("_map_x", 1); sim.poke("_map_y", 3)
sim.poke("_haunted_x", 2); sim.poke("_haunted_y", 3)
sim.press(0, 0x04, 0.3)                 # P entra no predio
sim.run(0.5)
check("entrar no predio assombrado comeca a direcao",
      sim.var("_game_state") == 3 and sim.var("_drive_dist") > 400,
      "estado=%d dist=%d" % (sim.var("_game_state"),
      sim.var("_drive_dist")))
x0 = sim.var("_car_x")
sim.hold(0, 0x04, 0.8)                  # P volante direita
check("P vira o carro para a direita", sim.var("_car_x") >= x0 + 6,
      "car_x %d -> %d" % (x0, sim.var("_car_x")))
# aspirar fantasma sobre o carro
sim.poke_byte("_dgh_on", 0, 1)
sim.poke_byte("_dgh_x", 0, sim.var("_car_x"))
sim.poke_byte("_dgh_y", 0, 150)
sim.run(0.4)
check("aspirar fantasma na rua paga +100",
      sim.var("_vacuumed") == 1 and sim.varu("_money") == 7300,
      "aspirados=%d saldo=%d" % (sim.var("_vacuumed"),
      sim.varu("_money")))
# batida no transito sobre o carro
sim.poke_byte("_traffic_on", 0, 1)
sim.poke_byte("_traffic_x", 0, sim.var("_car_x"))
sim.poke_byte("_traffic_y", 0, 150)
sim.run(0.4)
check("batida no transito custa $200",
      sim.var("_hits_count") == 1 and sim.varu("_money") == 7100,
      "batidas=%d saldo=%d" % (sim.var("_hits_count"),
      sim.varu("_money")))
sim.poke("_drive_dist", 5)
sim.run(2.0)
check("chegar ao predio comeca a captura",
      sim.var("_game_state") == 4,
      "estado=%d" % sim.var("_game_state"))
sim.press(1, 0x01, 0.3)                 # A solta a armadilha
sim.run(0.3)
check("baixo solta a armadilha (consome 1)",
      sim.var("_trap_dropped") == 1 and sim.var("_traps") == 2,
      "arm=%d" % sim.var("_traps"))
# feixes ligados: captura a previa no melhor quadro
sim.poke("_ghost_x", 58); sim.poke("_ghost_y", 56)
sim.poke("_hunter_x", 34)
sim.pressed[5] = 0x02                   # M mantem os feixes
best = (0, None)
for _ in range(40):
    sim.run(0.01)
    red = sim.colors()[3]
    if red > best[0]:
        best = (red, SnapBytes(bytes(sim.m.memory[0x8000:0x8000 + 6144])))
save_images(best[1], PPM)
print("preview.png atualizado")
sim.run(3.0)
sim.pressed[5] = 0
sim.run(0.5)
check("feixes sobre a armadilha capturam e pagam",
      sim.var("_captures") == 1 and sim.varu("_money") > 7100
      and sim.var("_game_state") == 8,
      "capturas=%d saldo=%d estado=%d" % (sim.var("_captures"),
      sim.varu("_money"), sim.var("_game_state")))
sim.press(5, 0x02, 0.3)                 # M continua
sim.run(0.5)
check("depois do pagamento volta ao mapa",
      sim.var("_game_state") == 2)
check("sem violacao de direcao do AY no jogo",
      sim.direction_violations == 0, str(sim.direction_violations))
check("reg7 reescrito nas varreduras", sim.reg7_writes > 100,
      str(sim.reg7_writes))

# ---------- cenario 3: fantasma escapa quando o tempo zera
sim3 = start_keyboard()
buy_and_exit(sim3)
sim3.poke("_map_x", 1); sim3.poke("_map_y", 3)
sim3.poke("_haunted_x", 2); sim3.poke("_haunted_y", 3)
sim3.press(0, 0x04, 0.3)
sim3.run(0.3)
sim3.poke("_drive_dist", 5)
sim3.run(2.0)
pk0 = sim3.var("_pk")
sim3.poke("_capture_time", 1)
sim3.run(3.0)
check("tempo zerado: fantasma escapa e PK sobe",
      sim3.var("_escapes") == 1 and sim3.var("_pk") >= pk0 + 8
      and sim3.var("_game_state") == 8,
      "fugas=%d pk %d->%d" % (sim3.var("_escapes"), pk0,
      sim3.var("_pk")))

# ---------- cenario 4: PK no limite encerra
sim4 = start_keyboard()
buy_and_exit(sim4)
sim4.poke("_pk", 99)
sim4.poke("_pk_ticks", 74)
sim4.run(1.0)
check("PK chegando a 100 encerra a partida",
      sim4.var("_pk") >= 100 and sim4.var("_game_state") == 6,
      "pk=%d estado=%d" % (sim4.var("_pk"), sim4.var("_game_state")))

# ---------- cenario 5: meta -> templo -> vitoria
sim5 = start_keyboard()
buy_and_exit(sim5)
sim5.poke("_money", 14500)
sim5.poke("_temple_unlocked", 1)
sim5.poke("_map_x", 4); sim5.poke("_map_y", 0)
sim5.press(0, 0x04, 0.3)                # P entra no templo
sim5.run(0.5)
check("com a meta batida o templo abre a direcao final",
      sim5.var("_game_state") == 3 and sim5.var("_dest_final") == 1,
      "estado=%d final=%d" % (sim5.var("_game_state"),
      sim5.var("_dest_final")))
sim5.poke("_drive_dist", 5)
sim5.run(0.8)
check("chegar ao templo comeca o confronto final",
      sim5.var("_game_state") == 5)
sim5.press(1, 0x01, 0.3)                # A armadilha
sim5.poke("_ghost_x", 58); sim5.poke("_ghost_y", 50)
sim5.poke("_hunter_x", 34)
sim5.hold(5, 0x02, 7.0)                # M feixes ate capturar
sim5.run(0.5)
check("captura final no templo paga bonus",
      sim5.var("_captures") == 1 and sim5.var("_game_state") == 8,
      "capturas=%d estado=%d saldo=%d prog=%d ghost=%d beam=%d" % (sim5.var("_captures"),
      sim5.var("_game_state"), sim5.varu("_money"),
      sim5.var("_capture_prog"), sim5.var("_ghost_x"),
      sim5.var("_beam_on")))
sim5.press(5, 0x02, 0.3)
sim5.run(0.5)
check("vitoria: cidade salva", sim5.var("_game_state") == 7,
      "estado=%d" % sim5.var("_game_state"))

# ---------- cenario 6: fogo do joystick comeca (modo joystick)
sim6 = Sim()
sim6.run(3)
sim6.press(1, 0x20, 0.6)                # fogo / tecla 9
sim6.run(0.5)
check("fogo comeca no modo joystick (loja)",
      sim6.var("_control_joystick_mode") == 1
      and sim6.var("_game_state") == 1)
sim6.press(1, 0x04, 0.3)                # joystick baixo
check("joystick baixo desce na loja", sim6.var("_shop_sel") == 1,
      "sel=%d" % sim6.var("_shop_sel"))
sim6.press(1, 0x02, 0.3)                # joystick cima
sim6.press(1, 0x20, 0.3)                # fogo compra mochila
sim6.run(0.3)
check("joystick cima volta e fogo compra a mochila",
      sim6.var("_shop_sel") == 0 and sim6.var("_has_pack") == 1
      and sim6.varu("_money") == 8000,
      "sel=%d saldo=%d" % (sim6.var("_shop_sel"),
      sim6.varu("_money")))
check("nao travou (halted=False)", not sim6.m.halted)

ok = all(checks)
print("SMOKE TEST:", "OK" if ok else "FALHOU",
      "(%d/%d verificacoes)" % (sum(checks), len(checks)))
sys.exit(0 if ok else 1)

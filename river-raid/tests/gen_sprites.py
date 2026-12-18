#!/usr/bin/env python3
"""Gera os sprites 2bpp (pares mascara,dados) do River Raid MC-1000
a partir de mapas de caracteres originais: . transparente,
G verde(0) Y amarelo(1) B azul(2) R vermelho(3)."""
COL = {'.': None, 'G': 0, 'Y': 1, 'B': 2, 'R': 3}
SPRITES = {
    'spr_plane': [
        ".....YY.....",
        "....YRRY....",
        "....YRRY....",
        "...YYYYYY...",
        "..YYYYYYYY..",
        ".YYRYYYYRYY.",
        "YYYYYYYYYYYY",
        "....YYYY....",
        "...YYYYYY...",
        "..YY.YY.YY..",
        "....Y..Y....",
    ],
    'spr_boat': [          # aponta p/ direita; espelha p/ esquerda
        ".....RR.........",
        "....RRRR..YY....",
        "...YYYYYYYYYY...",
        ".RRRRRRRRRRRRR..",
        "RRRRRRRRRRRRRRR.",
        ".RRRRRRRRRRRRR..",
        "..YYYYYYYYYYY...",
        "....GGGGGGG.....",
    ],
    'spr_heli': [          # aponta p/ direita; espelha p/ esquerda
        "YYYYYYYYYYYYYYYY",
        ".......YY.......",
        ".....RRRRR..Y...",
        "...RRRRRRRRRYY..",
        "..RRYRRRRRR.....",
        "..RRRRRRRR......",
        "...RRRRR........",
        "....Y..Y........",
        "...YYYYYY.......",
    ],
    'spr_jet': [           # aponta p/ direita; espelha p/ esquerda
        ".......RR.......",
        "......RRRR......",
        "RRRRRRRRRRRRRRY.",
        "RRRRRRRRRRRRRR..",
        "......RRRR......",
        ".......RR.......",
        "................",
        "................",
    ],
    'spr_tank': [          # cano p/ direita; espelha p/ esquerda
        "...GGGG.....",
        "..YYYYYY....",
        ".YRRRRRRY...",
        "YRRRRRRRRYYY",
        ".YRRRRRRRY..",
        "..YYYYYY....",
        "...R..R.....",
        "............",
    ],
    'spr_fuel': [
        "RRRRRRRRRRRR",
        "RYYYYYYYYYYR",
        "RYRRRRRYYYYR",
        "RYRYYYYYYYYR",
        "RYRRRRYYYYYR",
        "RYRYYYYYYYYR",
        "RYRYYYYYYYYR",
        "RYRYYYYYYYYR",
        "RYRYYYYYYYYR",
        "RYRYYYYYYYYR",
        "RYYYYYYYYYYR",
        "RYYYYYYYYYYR",
        "RYRRRRRRRRYR",
        "RYYYYYYYYYYR",
    ],
    'spr_expl1': [
        "..Y....YY....Y..",
        "...Y..RRRR..Y...",
        "....RRYYYYRR....",
        ".Y.RY YYY YR.Y..".replace(" ", "."),
        "..RYYYYYYYYR....".replace("....", "..Y."),
        "..RYYYYYYYYR....".replace("....", "..Y."),
        ".Y.RY YYY YR.Y..".replace(" ", "."),
        "....RRYYYYRR....",
        "...Y..RRRR..Y...",
        "..Y....YY....Y..",
    ],
}
print("/* sprites bitmap 2bpp com mascara (pares mascara,dados por")
print(" * byte), desenhos originais gerados dos mapas de caracteres")
print(" * em tests/gen_sprites.py. blit_sprite aceita espelhamento")
print(" * horizontal; origem x >= 0 e sprite inteiro na tela. */")
for name, rows in SPRITES.items():
    w = len(rows[0]); h = len(rows)
    assert all(len(r) == w for r in rows), (name, [len(r) for r in rows])
    wb = (w + 3) // 4
    out = []
    for r in rows:
        r = r + '.' * (wb * 4 - w)
        for b in range(wb):
            mask = data = 0
            for p in range(4):
                c = COL[r[b * 4 + p]]
                if c is not None:
                    mask |= 3 << (6 - p * 2)
                    data |= c << (6 - p * 2)
            out += [mask, data]
    print("static const unsigned char %s[] = { /* %dx%d wb=%d */"
          % (name, w, h, wb))
    for i in range(0, len(out), 12):
        print("    " + ",".join("0x%02X" % v for v in out[i:i + 12]) + ",")
    print("};")

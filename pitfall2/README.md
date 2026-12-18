# Pitfall II: Lost Caverns — MC-1000

Recriação homebrew inspirada no clássico de exploração da
caverna perdida (Pitfall II: Lost Caverns, Atari 2600),
reescrita do zero em C para o **CCE MC-1000** (z88dk, alvo
`+mc1000`). Código, desenhos, caverna e sons são originais —
nenhum código, gráfico, mapa ou som do cartucho original foi
copiado. Preparado para **Marcelo Coelho Silva**, sequência 01
do conjunto MC 1000 Software.

Reaproveita o motor provado dos portes anteriores do conjunto
(Freeway/H.E.R.O.): modo de jogo do MC-1000, desenho
incremental sem apagar a tela, leitura direta da matriz pelo
AY-3-8910, IRQ própria de 368 Hz só contando ticks e
temporização compensada por dt.

## Escopo reduzido (declarado)

O original usa um **chip extra no cartucho (DPC)**, tem
**música contínua** e uma caverna muito maior, com rolagem
vertical contínua. Esta recriação, honesta com o hardware do
MC-1000 base de 16 KB, reduz o escopo:

- **8 telas empilhadas** (superfície + 7 de caverna), com
  transição de tela ao descer/subir pelas aberturas, em vez
  da rolagem contínua e da caverna gigante do original;
- **8 tesouros** (barras de ouro, anéis e o diamante do
  fundo), um por tela;
- **sem música contínua no jogo**: há um jingle original
  curto na tela de título e efeitos sonoros no AY (pulo,
  tesouro, cruz, respingo, balão, acerto, vitória);
- perigos: morcego, condor, escorpião e rã (2 por tela).

O essencial jogável está inteiro: descer e subir a caverna
por escadas e plataformas, **nadar** nos trechos de rio
subterrâneo, **pegar balões de ar quente** para subir,
coletar tesouros, passar pelas **cruzes vermelhas** (pontos
de retorno) e fugir dos perigos enquanto o **placar desce
com o tempo**.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0.
- CG6 é o modo certo aqui porque a caverna pede **cor**: a
  água do rio, a cruz vermelha, o balão e o ouro precisam se
  distinguir da rocha. O RG6/HGR (256×192, 2 cores) daria
  mais resolução, mas perderia justamente essas cores.
- **CSS=0** (verde, amarelo, azul, vermelho) escolhido de
  propósito: azul é a água e o fundo escuro da caverna,
  verde com dithering vira a rocha, vermelho é a cruz do
  ponto de retorno, o balão e os perigos, amarelo é o ouro,
  o chapéu, a escada e o HUD. O CSS=1 (buff, ciano, magenta,
  laranja) foi descartado: não tem azul para a água nem
  vermelho para a cruz.
- Tiles 8×16 por padrão 2bpp com dithering: rocha com borda
  de luz e sombra, estalactites decorativas, escada de
  madeira amarela e **água animada** em 2 quadros. Sprites
  bitmap com máscara e espelhamento: Harry correndo/pulando/
  nadando, morcego e condor batendo as asas, escorpião, rã
  pulando na margem e balão listrado com cesto.
- Desenho **incremental** dentro da tela (só apaga a área de
  cada entidade, restaurando os tiles por baixo); a
  transição entre telas redesenha a cena uma vez.

## Regra do projeto: modo de jogo do MC-1000

- A fita principal é compilada com `zcc +mc1000
  -subtype=gaming`: carregamento por **TLOAD**, origem
  `0x0100`, entrada em `0x0200`, página de variáveis do modo
  de jogo em `0x0100`–`0x01FF`, **reinicializada na partida**
  (música/shape desligados com `0xFF`, ganchos
  `MC_JOB`/`MC_JOBM` como `RET`, placar espelhado em
  `MC_SCOREA`/`MC_SCOREB`).
- Os serviços da **IRQ da ROM não são encadeados**; a IRQ de
  368 Hz é própria e só conta ticks. Entrada, som e desenho
  são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código. As duas cabem na máquina base de **16 KB**.

## O jogo

- Harry começa na **superfície** com **5.000 pontos**. O
  placar **desce 2 pontos por segundo**; se zerar, fim de
  jogo. Recorde guardado enquanto o programa estiver ligado.
- **8 telas empilhadas**: desça pelas aberturas do chão e
  escadas, suba pelas escadas, plataformas e balões. O HUD
  mostra pontos, tesouros, tela atual e expedição.
- **Tesouros**: barra de ouro (500), anel (500/1.000) e o
  diamante do fundo (2.000) — 7.000 pontos no total, um por
  tela, alguns em plataformas altas, um no fundo do rio.
  Coletar os 8 dá **bônus de 1.000** e começa uma nova
  expedição (tesouros de volta, placar continua).
- **Cruz vermelha = ponto de retorno**: passar por ela marca
  o ponto (a cruz ativa pisca). Ao ser **atingido** por
  morcego, condor, escorpião ou rã, Harry **volta à última
  cruz e perde 500 pontos — sem perder vida**, como no
  original. Fica piscando invulnerável por alguns segundos.
- **Rio subterrâneo** (telas 4, 6 e 8): na água Harry nada
  para os lados, sobe e mergulha; fogo perto da superfície
  pula para fora. A rã pula na margem.
- **Balões de ar quente** (telas 5 e 8): o balão sobe
  sozinho pelo poço; encoste no cesto para pegar, direcione
  com esquerda/direita, solte com fogo. O balão da tela 5
  sobe pelo teto e entrega Harry no rio da tela 4 — é o
  caminho de volta para cima.
- **Escadas**: cima/baixo sobre a escada sobe/desce;
  esquerda/direita sai para a plataforma; fogo pula da
  escada.
- Som AY original: jingle curto do título, pulo, arpejo do
  tesouro, sino da cruz, respingo, balão, queda ao ser
  atingido e fanfarra da expedição completa.

Mapas das telas (`#` rocha, `H` escada, `~` água, `.` vazio),
de cima para baixo — no código vão comprimidos a 2 bits/tile:

```
tela 1 (superfície)  tela 2               tela 3
................     ########.H..####    ###H...#########
................     #........H.....#     #..H...........#
................     #...####.H.....#     #..H...#####...#
................     #........H.....#     #..H.......H...#
................     #........H.....#     #..H.......H...#
................     #..H########...#     #..########H...#
########....####     #..H...........#     #..........H...#
########.H..####     #..H...........#     #..........H...#
########.H..####     #..H...........#     #..####....H...#
########.H..####     #..H...........#     #..........H...#
########.H..####     ###H...#########     ##########H...##

tela 4 (rio)         tela 5 (balão)       tela 6 (rio)
##########H...##     ##########....##     ####.H..########
#..........H...#     #..............#     #...H..........#
#...######.H...#     #..####........#     #...H..#####...#
#..........H...#     #......####....#     #...H..........#
#..........H...#     #..####........#     #...H..........#
#..######..H...#     #.H............#     #...H..####....#
##.........H..##     #.H............#     ##..H..........#
##~~~~~~~~~~.###     #.H....####....#     ##~~~~~~~~~~.###
#~~~~~~~~~~~~.##     #.H............#     #~~~~~~~~~~~~.##
#~~~~~~~~~~~~.##     #.H............#     #~~~~~~~~~~~~.##
##########....##     ####.H..########     ####....########

tela 7               tela 8 (fundo)
####.H..########     #########H...###
#...H..........#     #........H.....#
#...H..####....#     #..####..H.....#
#...H..........#     #........H.....#
#...H..........#     #........H.....#
#...#####H.....#     #...####.H.....#
#........H.....#     #........H.....#
#..####..H.....#     #........H..##.#
#........H.....#     #.~~~~~~~~~~~..#
#........H.....#     #.~~~~~~~~~~~..#
#########H...###     ################
```

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha
Y1 da matriz: sobe=I, desce=Q, esquerda=Y, direita=1,
fogo=9). Não misture os modos no meio da partida.

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Esquerda / direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Subir escada / nadar p/ cima | `Q` (ou `I`) | cima |
| Descer escada / mergulhar | `A` | baixo |
| Pular / soltar balão / pular da escada | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da
máquina/DIP switches do MAME a opção **"JOYSTICK A (P1)
keyboard mapping" = On**: sem ela o joystick 1 não entra na
matriz e nenhum código do jogo consegue ligá-la de dentro. O
teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`pitfall2.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `pitfall2.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina
   rodando) → **File Manager → Cassette** → selecione
   `pitfall2.wav`. Só estar na pasta não monta a fita.
4. **Tape Control → Rewind** (rebobinar).
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada esperando a fita — é o esperado antes do Play.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `pitfall2-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/pitfall2.c` — código-fonte completo e original.
- `pitfall2.bin` / `.cas` / `.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 15.511 bytes; BSS termina em
  `0x3D97`, folga de pilha até `0x3FFF` nos 16 KB).
- `pitfall2-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.264 bytes; BSS até `0x3F75`).
- `pitfall2.map` / `pitfall2-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — tela do rio e título
  capturados nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o pitfall2 src/pitfall2.c
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o pitfall2-basic src/pitfall2.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e fim da BSS
  conferidos contra os 16 KB.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do
  AY simulada impondo a direção do reg7 (começando com a
  direção errada de propósito): **36/36 verificações** —
  vídeo CG6, reg7 no título e reescrito nas varreduras,
  linhas Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor
  IM1 próprio, título, `M` começando no modo teclado, placar
  descendo com o tempo, `P` correndo, `M` pulando e voltando
  ao chão, `O` voltando, `Q`/`A` subindo e descendo a
  escada, queda para a tela do rio nadando, `Q`/`A`/`O`
  nadando, pegar o balão e subir com ele, cruz virando ponto
  de retorno, acerto perdendo 500 e voltando à cruz, tesouro
  somando pontos, 8 tesouros avançando a expedição, prévia
  capturada e fogo começando no modo joystick com
  direita/pulo/esquerda/baixo funcionando.
  `preview.png` e `preview-title.png` saíram daí (a prévia do
  jogo só aceita quadros com o Harry desenhado, para não
  capturar o instante em que as entidades estão apagadas
  entre quadros).
- **Não provado pelo smoke test:** carregamento da fita,
  cores exatas, ritmo/velocidade e flicker no aparelho,
  joystick de tela e som no MAME4droid de verdade — é o
  teste do Marcelo. Se algo parecer errado, uma foto da tela
  ajuda a diagnosticar.

## Limitações e próximos passos

- Escopo reduzido declarado acima: 8 telas e 8 tesouros, sem
  rolagem contínua, sem música contínua (só jingle do título
  e efeitos) e sem o chip extra do cartucho original.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: mais telas/tesouros, um segundo
  rio com correnteza e ajuste fino de velocidade/placar
  depois do primeiro teste real.

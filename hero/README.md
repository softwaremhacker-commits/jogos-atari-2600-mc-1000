# HERO MC-1000

Porte homebrew inspirado no clássico resgate na mina (H.E.R.O.,
Atari 2600), recriado do zero em C para o **CCE MC-1000** (z88dk,
alvo `+mc1000`). Código, desenhos, mapas e sons são originais —
nenhum código ou gráfico do cartucho original foi copiado.

**Versão 2 (gráficos)** — imagem refeita explorando o modo de
vídeo **CG6** do MC6847, a pedido do Marcelo, sobre a v1
jogável. Reaproveita o motor do Freeway MC-1000 v2, que já
funcionou no aparelho: desenho incremental (sem piscada),
leitura direta da matriz pelo AY, IRQ própria e modo de jogo
inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU
  à VRAM, como no Freeway v2 testado no aparelho).
- **CSS=0** (verde, amarelo, azul, vermelho) escolhido para a
  caverna: azul é o fundo escuro da mina e a cor das sombras,
  verde com dithering azul/amarelo vira a rocha, vermelho é a
  lava e as criaturas, amarelo destaca capacete, laser e HUD.
  O CSS=1 (buff, ciano, magenta, laranja) foi descartado: o
  fundo magenta é claro demais para uma mina e não há
  vermelho para a lava.
- Tiles 8×16 por padrão 2bpp com **dithering de duas cores**:
  rocha com textura, borda de luz no topo exposto e sombra
  azul na base, fundo com textura sutil, **estalactites
  decorativas** (sem colisão), parede rachada amarelada com
  rachadura vermelha e **lava animada** em 2 quadros.
- Sprites bitmap maiores e animados (blitter em assembly com
  máscara e espelhamento): herói 10×14 com capacete, mochila,
  rotor em 2 quadros e pernas que correm/encolhem, morcego
  16×8 batendo as asas, aranha 12×8 mexendo as pernas e
  mineiro 10×16 acenando. Título com logo grande e cena de
  caverna animada; HUD em painel azul com ícones de vida e
  dinamite e barra de energia emoldurada.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do MC-1000
na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`.
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA` (pontos/10) e `MC_SCOREB` (recorde/10).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **7 telas de caverna** empilhadas: desça pelas aberturas do
  chão, voe de volta pelas do teto. No fundo (tela 7) está o
  **mineiro** acenando; encostar nele resgata.
- Herói com mochila-helicópio: anda no chão, **voa segurando
  cima**, cai com gravidade ao soltar, vira para o lado do
  movimento.
- **Laser** com fogo: alcance curto, na direção que encara, a
  rocha bloqueia o feixe. **Dinamite** com baixo+fogo: 6 por
  vida, pavio curto, destrói **parede rachada** (amarela, nas
  telas 2 e 5) e criaturas perto — e fere o herói se ele ficar
  perto demais. Afaste-se depois de soltar!
- Criaturas: **morcego** voando em patrulha (50 pontos) e
  **aranha** andando no chão/plataforma (75 pontos). Contato
  tira vida. Criatura morta não volta no mesmo nível.
- **Lava** (vermelha) mata ao encostar. **Energia** cai 1 por
  segundo; acabar também tira vida. 3 vidas; ao morrer, volta
  ao início da tela atual com energia e dinamites renovadas e
  alguns segundos de invulnerabilidade piscando.
- Resgate: **500 pontos + 10 por unidade de energia** restante,
  e avança de nível: energia inicial menor (100, 85, 70, 55…),
  uma terceira criatura por tela a partir do nível 2 e
  criaturas mais rápidas a partir do nível 3.
- Recorde guardado enquanto o programa estiver ligado; tela de
  fim de jogo e retorno ao título.
- Som AY original: rotor (ruído + zumbido) ao voar, laser,
  explosão, morte e fanfarra do resgate.
- HUD com pontos, nível, vidas, dinamites e barra de energia
  (detalhes do vídeo CG6 na seção acima).

Mapas das telas (`#` rocha, `X` rachada, `~` lava, `.` vazio),
de cima para baixo — no código vão comprimidos a 2 bits/tile:

```
tela 1 (entrada)     tela 2 (rachada)     tela 3 (lava)
################     ##########.....#     ##....##########
#..............#     #......#.......#     #..............#
#.##...........#     #......#.......#     #....####......#
#...####.......#     #..##..#.......#     #..............#
#..............#     #......X.......#     #..............#
#..............#     #......#....##.#     #......####....#
#....####......#     #......#.......#     #..............#
#..............#     #......#.......#     #..............#
#..............#     #......#.......#     #..............#
#..............#     #......#.......#     #....~~~~......#
##########.....#     ##....##########     ###########....#

tela 4 (rio de lava) tela 5 (rachada)     tela 6 (lava)
###########....#     ###....#########     #########....###
#..............#     #.......#......#     #..............#
#......####....#     #.......#......#     #...####.......#
#..............#     #..##...#......#     #..............#
#..............#     #.......X......#     #..............#
#..............#     #.......#......#     #....####......#
#..####....##..#     #.......#..##..#     #..............#
#..............#     #.......#......#     #..............#
#..............#     #.......#......#     #..............#
#..~~~~~~......#     #.......#......#     #~~~~....~~~~~~#
###....#########     #########....###     ####....########

tela 7 (mineiro)
####....########
#..............#
#....####......#
#..............#
#..............#
#..............#
#......####....#
#..............#
#..............#
#..............#
################
```

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Voar (segurar) | `Q` (ou `I`) | cima (ou `I`) |
| Descer / agachar p/ dinamite | `A` | baixo |
| Esquerda / direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Laser | `M` ou espaço | botão de fogo (ou `9`) |
| Dinamite | `A` + `M` | baixo + fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`hero-mc1000.wav`** (fita em áudio,
carregamento de cerca de **2 min 20 s** — o jogo é maior que o
Freeway).

1. Copie `hero-mc1000.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `hero-mc1000.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `hero-mc1000-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME, `.wav`.

## Arquivos

- `src/hero.c` — código-fonte completo e original.
- `hero.bin` / `hero.cas` / `hero.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 15.510 bytes; BSS termina em
  `0x3D96`, folga de pilha até `0x3FFF` nos 16 KB).
- `hero-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.263 bytes).
- `hero.map` / `hero-basic.map` — símbolos do build (o smoke
  test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o hero src/hero.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o hero-basic src/hero.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **26/26 verificações** — vídeo CG6, reg7
  no título e reescrito nas varreduras, linhas Y0/Y1/Y4/Y5/Y7,
  variáveis do modo de jogo, vetor IM1 próprio, título, `M`
  começando no modo teclado, `P` andando, `Q` voando sem
  cancelar, gravidade ao soltar, `M` atirando, `A+M` soltando
  dinamite e explodindo, energia caindo, queda pela abertura
  para a tela seguinte e voo de volta, resgate avançando para o
  nível 2 com bônus, fogo começando no modo joystick com
  direita/cima/baixo funcionando. `preview.png` e
  `preview-title.png` saíram daí (a prévia do jogo guarda o
  melhor quadro de uma janela, para não capturar o instante
  em que as entidades estão apagadas entre quadros).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade no aparelho, flicker e joystick de
  tela no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações e próximos passos

- Uma mina de 7 telas por nível (o original tem minas maiores e
  mais variadas); níveis seguintes reaproveitam a mina com mais
  criaturas, menos energia e mais velocidade.
- Sem lanternas/escuridão, sem os tipos extras de criatura do
  original (só morcego e aranha) e sem a música de fundo.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: mais telas/minas, criatura nova
  (cobra na parede), e ajuste fino de velocidade/energia depois
  do primeiro teste real.

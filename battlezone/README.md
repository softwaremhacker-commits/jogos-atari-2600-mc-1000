# Battlezone MC-1000

Porte homebrew inspirado no clássico Battlezone (Atari 2600, do
catálogo Top 100 do conjunto **MC 1000 Software**), recriado do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Crédito: **Marcelo Coelho Silva**.

Tanque em primeira pessoa sobre uma planície com pirâmides e
blocos, montanhas no horizonte, radar, mira central, tanques e
supertanques inimigos que se aproximam, orbitam e atiram,
míssil guiado, disco voador de bônus, vidas e dificuldade
crescente. Reaproveita o motor do Asteroids/Missile Command
MC-1000: leitura direta da matriz pelo AY-3-8910, IRQ própria de
368 Hz só contando ticks, temporização compensada por dt e modo
de jogo inicializado. O desenho é incremental: a cena vetorial é
uma lista de segmentos desenhada em XOR — a cada quadro a lista
anterior é redesenhada para apagar e a nova é desenhada, nunca a
tela toda; o HUD só é redesenhado quando muda e a moldura/radar
são estáticos. A projeção dos modelos 3D é afim por objeto
(coeficientes de perspectiva calculados uma vez por modelo, com
uma rotina própria `muldiv` em assembly, sem biblioteca `long`)
e as linhas são DDA em assembly com registradores sombra.

## Vídeo: modo RG6/HGR do MC6847

- **RG6: 256×192, 2 cores, 1 bit por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x9E`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`111` (RG6), bit1 CSS=1 (branco sobre preto;
  CSS=0 seria verde sobre verde-escuro), bit0=0 (acesso da CPU
  à VRAM, como no Freeway v2 testado no aparelho).
- **Por quê RG6 e não CG6:** o Battlezone é, na origem, um jogo
  de vetores em arame sobre fundo escuro. A resolução horizontal
  de 256 (contra 128 do CG6) dá perspectiva, mira e radar
  legíveis e linhas finas de tanque/pirâmide a distância. Não
  houve dúvida real entre os modos: a cena pede resolução, não
  cor. **Custo declarado: só 2 cores** (branco/preto), como no
  Asteroids e no Missile Command.
- Mundo toroidal de 4096×4096 unidades, posições em ponto fixo
  de 1/4 de unidade, 64 direções de giro — tudo dentro do `int`
  de 16 bits, sem overflow.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`. **Cabe na máquina base de 16 KB**
  (BSS termina em `0x3F48`, pilha até `0x3FFF`).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA` (pontos/10) e `MC_SCOREB` (recorde/10).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva e **passa dos
  16 KB** (BSS até `0x4126`): ela exige máquina com mais memória
  (expansão/32 KB) e não deve ser usada na máquina base. A fita
  principal (TLOAD) é a que cabe nos 16 KB.

## O jogo

- Você pilota o tanque em **primeira pessoa** sobre a planície:
  gira, avança e recua (as duas esteiras do original são
  simplificadas para direção + acelerador, com aceleração
  suave). A **mira central** é o rumo do tiro: um projétil por
  vez, com alcance limitado; segurar o fogo recarrega e atira
  de novo quando o projétil some.
- **Pirâmides e blocos** (12, espalhados em grade com jitter a
  cada partida) barram a passagem e servem de **cobertura**: os
  tiros, seus e do inimigo, explodem neles.
- **Radar** no topo, com o rumo para cima: ponto central é você,
  pontos fixos são obstáculos próximos, ponto grande piscando é
  o tanque inimigo (ou o míssil).
- **Tanque inimigo** (1.000 pontos): surge longe, aproxima-se,
  orbita na faixa de tiro e atira com erro que diminui conforme
  os abates aumentam; fica mais rápido a partir de 8 abates. A
  cada 5º tanque vem um **supertanque** (3.000 pontos), maior,
  mais rápido e com tiro mais frequente e preciso.
- **Míssil guiado** (2.000 pontos), a partir de 2 abates:
  persegue o seu tanque apitando cada vez mais rápido; pode ser
  abatido pelo tiro ou evitado com cobertura/manobra.
- **Disco voador** (5.000 pontos): cruza a planície de tempos
  em tempos, sem atirar; vale o bônus se acertado.
- **3 vidas**, **vida extra a cada 15.000 pontos** (teto de 9).
  Ao renascer, há ~4 s de invulnerabilidade e um inimigo novo
  surge longe. Recorde guardado enquanto o programa estiver
  ligado.
- Som AY original: tiro, tiro inimigo, explosões com ruído,
  motor das esteiras, apito do míssil, morte do tanque, bônus e
  fanfarra da vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: cima=I, baixo=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Girar o tanque | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Avançar | `Q` (ou `I`) | cima (ou `I`) |
| Recuar | `A` | baixo (ponto do `Q`) |
| Atirar | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
é avançar; no modo joystick, o mesmo ponto elétrico é o
"baixo" (recuar).

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`battlezone.wav`** (fita em áudio,
carregamento de cerca de **2 min 33 s**).

1. Copie `battlezone.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `battlezone.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — é o esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`.
- **Versão alternativa (BASIC):** `battlezone-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`** — **atenção: esta versão passa
  dos 16 KB** (BSS até `0x4126`) e só serve em máquina com mais
  memória; na base de 16 KB use a principal.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 2 cores** (branco/preto), custo do RG6 — ver seção de
  vídeo. Um jogador só, sem as opções de dificuldade do
  original e com **um tanque inimigo por vez**.
- **Ritmo de quadros do desenho vetorial:** medido no smoke
  entre ~2 e ~5 quadros/s conforme a cena (muitos obstáculos
  visíveis custam mais). A temporização compensada por dt (até
  10 passos de ~1/30 s por quadro) mantém a velocidade do jogo
  perto do tempo real, mas o movimento é mais saltado que o
  original e o giro anda em degraus de 5,6°.
- A cena tem teto de **64 segmentos** por quadro: numa vista
  muito cheia, os obstáculos mais ao fundo da lista podem ficar
  de fora daquele quadro (inimigo, míssil, disco e explosão têm
  prioridade). Segmentos que se cruzam em XOR podem deixar
  falhas de 1 pixel nos cruzamentos e vértices.
- A projeção dos modelos é **afim por objeto** (aproximação de
  perspectiva), não perspectiva exata ponto a ponto: objetos
  muito próximos ou nas bordas podem deformar um pouco.
- Sem remoção de linhas ocultas: o arame mostra todas as
  arestas, como no arcade vetorial.
- A reserva BASIC **não cabe nos 16 KB** (ver seção do modo de
  jogo); a principal (TLOAD) cabe.
- A tela de título leva ~2 s para desenhar (custo do desenho
  em C do sccz80, mesma faixa dos jogos anteriores).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **28/28 verificações OK**:
vídeo RG6 (`0x9E`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (girar, avançar, recuar e atirar no teclado e no
joystick, com o bit Q como recuar no modo joystick), tiro
destruindo o tanque com 1.000 pontos, supertanque no 5º spawn,
míssil guiado e disco voador aparecendo, vida extra aos 15.000
pontos, e fim de jogo com volta ao título. `preview.png` e
`preview-title.png` saem do framebuffer RG6 desse teste. A
rotina `muldiv` e a linha DDA também foram conferidas isoladas
no emulador (sinais, extremos e contagem de pontos).

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick no MAME4droid — e o RG6 segue
sem confirmação no aparelho do Marcelo (o Missile Command,
primeiro em RG6, também aguarda esse teste). Se a imagem sair
verde, deslocada ou em modo errado, uma foto da tela resolve o
diagnóstico.

## Arquivos

- `src/battlezone.c` — código-fonte completo e original
  (~1.700 linhas, incluindo modelos 3D, linha DDA e `muldiv`
  em assembly).
- `battlezone.bin` / `battlezone.cas` / `battlezone.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.944
  bytes; BSS termina em `0x3F48`, folga de pilha até `0x3FFF`
  nos 16 KB).
- `battlezone-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.697 bytes; BSS até `0x4126`, **passa dos
  16 KB** — só para máquina com mais memória).
- `battlezone.map` / `battlezone-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (RG6 branco/preto, ×3).

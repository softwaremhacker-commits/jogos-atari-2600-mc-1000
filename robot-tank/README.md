# Robot Tank MC-1000

Conversão homebrew inspirada no clássico Robot Tank (Atari 2600,
do conjunto **MC 1000 Software**), recriada do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original foi
copiado. Crédito: **Marcelo Coelho Silva**.

Tanque em primeira pessoa contra **esquadrões de 12 tanques
robôs**, com painel de instrumentos completo: **radar**, luzes de
**dano por sistema** (radar, canhão, esteiras e vídeo), pontos,
esquadrão, quantos restam, **relógio com dia e hora** e o clima
atual com a visibilidade. O **ciclo dia/noite** muda a cor do céu
e a visibilidade, e **neblina, chuva e neve** reduzem o alcance
visual — o robô some da janela, mas continua no radar (se ele
estiver funcionando). Cada impacto danifica um sistema; fechar o
esquadrão **repara tudo**. Reaproveita o motor do Battlezone/
Beamrider MC-1000: leitura direta da matriz pelo AY-3-8910, IRQ
própria de 368 Hz só contando ticks, temporização compensada por
dt e modo de jogo inicializado. O desenho é incremental: cada
entidade apaga só a sua caixa anterior repintando o fundo
procedural (céu, montanhas com paralaxe, horizonte, chão) nela; o
painel só redesenha quando muda (radar e relógio em cadência
própria) e a janela inteira só é repintada quando muda a fase do
dia ou o clima.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bits4–2 GM2/GM1/GM0=`110` (CG6), bit1
  CSS=0 — **verde, amarelo, azul e vermelho** (o CSS=1 daria
  buff/ciano/magenta/laranja e tiraria o verde do chão e o azul
  do céu).
- **Por quê CG6 e não RG6:** aqui a cor **é** a mecânica. O céu
  muda com o dia (amarelo no amanhecer, azul de dia, vermelho no
  entardecer, azul com estrelas à noite), a neve deixa o chão
  amarelo, a neblina amarela o céu e baixa sobre o horizonte, os
  robôs são silhuetas vermelhas sólidas sobre o chão verde e o
  dano se lê em luzes verdes/vermelhas no painel. O RG6 daria o
  dobro de resolução horizontal (256), mas tudo branco sobre
  preto: dia/noite, clima e dano perderiam a leitura imediata, e
  a silhueta sólida do robô não pede linha fina. Não houve dúvida
  real entre os modos. **Custo declarado:** 128 px de largura —
  robô distante é pequeno e o painel usa fonte 3×5.
- Janela da planície na metade superior (128×128, horizonte na
  linha 60) e painel de instrumentos embaixo (128×64), como a
  cabine do original. Mundo toroidal de 4096×4096 unidades,
  posições em ponto fixo de 1/4 de unidade, 64 direções de giro —
  tudo dentro do `int` de 16 bits, sem overflow.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`. **Cabe na máquina base de 16 KB**
  (BSS termina em `0x3F2B`, pilha até `0x3FFF`).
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
  16 KB** (BSS até `0x4109`): ela exige máquina com mais memória
  (expansão/32 KB) e não deve ser usada na máquina base. A fita
  principal (TLOAD) é a que cabe nos 16 KB.

## O jogo

- Você pilota o tanque em **primeira pessoa** sobre a planície:
  gira, avança e recua (direção + acelerador, com aceleração
  suave). A **mira central** é o rumo do tiro: um projétil por
  vez, com alcance limitado; segurar o fogo recarrega e atira de
  novo quando o projétil some.
- **Esquadrões de 12 robôs**: 2 ativos por vez no 1º esquadrão,
  3 do 2º em diante; os demais entram conforme os da frente
  caem. O robô aproxima-se, orbita na faixa de tiro e atira com
  erro que diminui a cada esquadrão; fica mais rápido nos
  esquadrões avançados. Cada robô vale **100 pontos + 50 por
  esquadrão** além do primeiro, e fechar o esquadrão dá **bônus
  de 500**.
- **Radar** no painel, com o seu rumo para cima: ponto amarelo é
  você, pontos vermelhos são os robôs — inclusive os que o clima
  ou a noite esconderam da janela.
- **Dia e noite**: o relógio do painel mostra dia e hora; um dia
  dura **~2 minutos** de jogo (começa às 8h do dia 1). Amanhecer
  (5h–7h) e entardecer (18h–20h) limitam a visibilidade a 820, a
  noite (20h–5h) a 550, contra 1.150 num dia limpo. O contador de
  dias é o seu recorde de sobrevivência, junto com os pontos.
- **Clima**: muda a cada ~25–42 s entre limpo, **neblina**
  (visibilidade 380, céu amarelo e faixa baixa sobre o
  horizonte), **chuva** (650, riscos azuis caindo) e **neve**
  (520, chão amarelo e flocos). O painel mostra o clima e o
  número da visibilidade (VIS). Robô além da visibilidade não
  aparece na janela — e também só atira de perto dela.
- **Dano progressivo**: cada impacto inimigo danifica um sistema
  ainda bom, sorteado, com luz vermelha no painel:
  - **RAD** (radar): o radar vira estática e para de mostrar os
    robôs — no clima fechado, você fica cego.
  - **CAN** (canhão): recarga bem mais lenta e tiro torto (a mira
    pisca vermelha).
  - **EST** (esteiras): velocidade máxima cai pela metade e o
    giro fica mais lento.
  - **VID** (vídeo): chuvisco e faixas de estática varrendo a
    janela.
  Com os quatro sistemas danificados, o próximo impacto
  **destrói o tanque** — é uma vida só, como no original.
- **Reparo ao fechar o esquadrão**: destruídos os 12, todos os
  sistemas voltam ao normal, entra o bônus e o próximo esquadrão
  (mais rápido e mais preciso) começa depois de uma pausa curta.
- Recorde de pontos guardado enquanto o programa estiver ligado.
  Som AY original: tiro, tiro inimigo, explosão com ruído, dano
  no sistema, fanfarra do reparo, alarme de clima/noite, motor
  das esteiras e destruição do tanque.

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

Arquivo principal: **`robot-tank.wav`** (fita em áudio,
carregamento de cerca de **2 min 33 s**).

1. Copie `robot-tank.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `robot-tank.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — é o esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`.
- **Versão alternativa (BASIC):** `robot-tank-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`** — **atenção: esta versão passa
  dos 16 KB** (BSS até `0x4109`) e só serve em máquina com mais
  memória; na base de 16 KB use a principal.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **128 px de largura** (custo do CG6 — ver seção de vídeo):
  robô distante é pequeno, o painel usa fonte 3×5 e a planície é
  lisa, sem obstáculos nem textura no chão (montanhas só no
  horizonte, com paralaxe).
- **2–3 robôs ativos por vez** (o esquadrão tem 12; o resto
  entra conforme os da frente caem) e **um jogador, uma vida**,
  sem as opções de dificuldade do original. A silhueta do robô é
  frontal e sólida, sem vista lateral/traseira conforme o rumo
  dele.
- **Ritmo de quadros:** medido no smoke entre ~9 e ~18 quadros/s
  conforme a cena (painel redesenhando e clima custam mais). A
  temporização compensada por dt (até 10 passos de ~1/30 s por
  quadro) mantém a velocidade do jogo perto do tempo real, mas o
  movimento é mais saltado que o original e o giro anda em
  degraus de 5,6°.
- O dia dura **~2 minutos** e o clima muda a cada ~25–42 s —
  mais rápido que o original, para o ciclo aparecer numa partida
  curta. A visibilidade é um corte seco por distância (o robô
  some de uma vez ao passar do limite), sem esmaecimento.
- O dano é **um sistema por impacto**, sorteado entre os bons;
  não há dano parcial dentro de um sistema nem reparo parcial —
  só o reparo completo ao fechar o esquadrão.
- A reserva BASIC **não cabe nos 16 KB** (ver seção do modo de
  jogo); a principal (TLOAD) cabe, com folga de pilha de ~210
  bytes.
- A tela de título leva ~2 s para desenhar (custo do desenho em
  C do sccz80, mesma faixa dos jogos anteriores).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **30/30 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de entrada
(girar, avançar, recuar e atirar no teclado e no joystick, com o
bit Q como recuar no modo joystick), esquadrão de 12 com radar e
painel desenhados, tiro destruindo o robô, impacto danificando
um sistema, reparo completo e próximo esquadrão ao fechar os 12,
clima mudando e reduzindo a visibilidade, noite reduzindo a
visibilidade, relógio virando o dia sobrevivido, e destruição
com tudo danificado levando ao fim de jogo e de volta ao título.
`preview.png` e `preview-title.png` saem do framebuffer CG6
desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick no MAME4droid. Se a imagem sair
com cores trocadas, deslocada ou em modo errado, uma foto da
tela resolve o diagnóstico.

## Arquivos

- `src/robot-tank.c` — código-fonte completo e original
  (~1.480 linhas, incluindo plot/rect CG6 em assembly
  reaproveitados do Beamrider).
- `robot-tank.bin` / `robot-tank.cas` / `robot-tank.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.915 bytes;
  BSS termina em `0x3F2B`, folga de pilha até `0x3FFF` nos
  16 KB).
- `robot-tank-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.668 bytes; BSS até `0x4109`, **passa dos
  16 KB** — só para máquina com mais memória).
- `robot-tank.map` / `robot-tank-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

# California Games MC-1000

Porte homebrew inspirado nas quatro provas clássicas dos jogos
californianos (California Games, Atari 2600), recriado do zero
em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Crédito: **Marcelo Coelho
Silva**.

Conjunto **MC 1000 Software** (conversões dos principais jogos
do Atari 2600). As **quatro provas** do original estão aqui,
completas e jogáveis na máquina base de **16 KB**: half-pipe de
skate, foot bag (embaixadinhas), surfe e BMX, com menu de
provas, placar por prova e total. Reaproveita o motor dos
portes anteriores (Freeway/H.E.R.O./Pitfall!/Beamrider
MC-1000): desenho incremental (sem piscada), leitura direta da
matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** as quatro provas se leem por cor — céu e mar
  azuis, areia e sol amarelos, grama, arquibancada e face da
  onda verdes, atleta, prancha e detalhes vermelhos. É a cor
  que distingue praia, rampa, onda e pista no menu e em jogo.
  O RG6/HGR (256×192, 2 cores, usado no Missile Command) daria
  contornos mais finos, mas tudo branco sobre preto: a onda
  viraria o mesmo desenho da rampa e a areia sumiria. **Custo
  declarado do CG6:** sprites mais grossos e curvas em
  escadinha (a parede do half-pipe e a crista da onda).
- **Desenho incremental:** o fundo de cada prova é desenhado
  uma vez; cada sprite apaga só a sua caixa anterior,
  repintando o fundo procedural daquela prova na caixa
  (segmentos por coluna no skate/surfe, faixas horizontais no
  foot bag/BMX). Nada de apagar a tela a cada quadro.
  `plot`/`rect_fast` em assembly no formato 2 bits/pixel,
  reaproveitados do Freeway v2.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`.
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o total** em
  `MC_SCOREA` (total/100) e os pontos da prova em `MC_SCOREB`.
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Título, menu de provas (cima/baixo escolhe, fogo começa) e
placar: o menu guarda o **melhor resultado de cada prova** e o
**total** é a soma dos quatro, enquanto o programa estiver
ligado. Dá para repetir qualquer prova para melhorar o placar.

### 1. Skate — half-pipe (45 s)

O skatista entra de drop-in e vai e volta no U. **Segurar o
fogo subindo a parede bombeia** (ganha altura); chegar à borda
com o fogo **segurado** faz **stall no coping** (150 pts);
**soltar** o fogo na borda lança o **aéreo**. No ar, cada
comando é uma manobra, uma vez por aéreo: esquerda/direita
150, cima 250, baixo 100, fogo (grab) 200 — e a manobra
precisa **terminar antes da aterrissagem**. Aéreo limpo ainda
paga bônus pela altura. Pousar no fundo plano vindo de alto, ou
com manobra em curso, é **queda** e custa tempo parado.
Esquerda/direita inclinam o vai-e-vem.

### 2. Foot bag — embaixadinhas (45 s)

Mover o jogador sob a bolinha e apertar o fogo para tocar:
bolinha alta é **cabeça** (100), média é **joelho** (150),
baixa é **pé** (200), vezes o multiplicador do **combo** (sobe
a cada 5 toques seguidos, até ×4). Esquerda/direita miram o
toque e cima levanta mais alto. Bolinha no chão zera o combo e
ela é relançada. A **gaivota** cruza de tempos em tempos: se a
bolinha bate nela, desvia e o combo zera — desvie dela.

### 3. Surfe (45 s)

A onda rola e o surfista fica no centro: cima/baixo sobem e
descem a face, esquerda/direita **inclinam para equilibrar**
(barra de equilíbrio no rodapé; se encher, caldo). Perto da
crista, fogo é **aéreo** (300); embaixo, fogo é **cutback**
(150). Ficar no **bolso da onda** (perto da faixa amarela onde
ela quebra) rende pontos de tubo, e o tempo de onda também
pontua. Passar da crista sem fogo ou ficar tempo demais na
espuma de baixo também é caldo; caldo custa tempo parado.

### 4. BMX (pista de 900 m contra o relógio, teto de 90 s)

Direita pedala, esquerda freia, cima salta (bunny hop) e baixo
abaixa. **Rampas** lançam no ar: manobras com
esquerda/direita (100), cima (200) e fogo (150), uma por
comando, precisam terminar antes do pouso. **Lama** na pista
freia quem passa por cima; **tronco** derruba quem bate no
chão (salte por cima). Placar: bônus pelo tempo de chegada
(até 3.000, menos 30 por segundo, mínimo 300) mais as
manobras; quedas custam o tempo parado. Barra de progresso no
rodapé e relógio no HUD.

Som AY original: blip de manobra/toque, ruído de queda, subida
de aéreo/lançamento, fanfarra de fim de prova e clique de
menu/pouso.

## Controles

Quem começa no título escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).
O modo vale para o menu e as quatro provas.

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Menu: escolher prova | `Q`/`A` (ou `I`) | cima/baixo |
| Menu/título: começar | `M` ou espaço | botão de fogo (ou `9`) |
| Esquerda/direita | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Cima/baixo | `Q`/`A` (ou `I`) | cima/baixo |
| Fogo (bombear, tocar, manobra) | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
é cima e `A` é baixo; no modo joystick, o mesmo ponto elétrico
do `Q` é o baixo do joystick. Para trocar de modo, reinicie o
programa e comece pelo outro no título.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`california.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `california.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `california.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick); no menu, escolha a prova e
   aperte o fogo.

### Se não carregar

- **Versão alternativa (BASIC):** `california-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Ela também cabe nos 16 KB
  (BSS até `0x3F7E`).
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Um jogador só**, sem rodízio de competidores, sem escolha
  de dificuldade e sem recorde salvo: o placar por prova e o
  total vivem enquanto o programa estiver ligado, e vale o
  melhor resultado de cada prova (repetir prova não soma, só
  melhora).
- **Só 4 cores** e curvas em escadinha, custo do CG6 — ver
  seção de vídeo. O atleta é o mesmo desenho nas quatro provas
  (poses por tabela), sem animação de pedalada/braçada quadro a
  quadro.
- No surfe o surfista fica no centro e a onda rola por ele
  (espuma e faixa do bolso se movem); não há deslocamento
  lateral ao longo da onda nem juízes/notas — o placar é por
  manobras, tubo e tempo de onda.
- No BMX os obstáculos seguem um ciclo fixo a cada 75 m
  (rampa, lama, tronco, rampa), sem adversários nem escolha de
  caminho; o teto de 90 s encerra a prova sem bônus se não
  cruzar a chegada.
- A tela de título/menu leva um instante para desenhar (custo
  do desenho em C do sccz80, mesma faixa dos outros portes);
  durante as provas o desenho é incremental e o dt compensa
  quadros lentos (até 3 passos por quadro), então em quadros
  muito pesados o relógio da prova anda um pouco mais devagar
  que o tempo real.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **34/34 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, os **dois inícios** (M no
teclado e fogo no joystick, com navegação do menu nos dois
modos) e as **quatro provas**: skate bombeando, subindo as
paredes, fazendo stall e aéreo ao soltar o fogo; foot bag
movendo com O/P e tocando sob a bolinha com combo; surfe
subindo a face, aéreo na crista e equilíbrio inclinando; BMX
pedalando, saltando e cruzando a chegada com bônus; fim de
cada prova registrando placar e total no menu, com o total
espelhado em `MC_SCOREA`. `preview.png` (skate na parede do
half-pipe) e `preview-title.png` saem do framebuffer CG6 desse
teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. A gaivota do
foot bag, a queda do skate, o caldo do surfe e os obstáculos
do BMX (rampa/lama/tronco) não são exercitados pelo smoke.

## Arquivos

- `src/california.c` — código-fonte completo e original
  (~1.730 linhas).
- `california.bin` / `california.cas` / `california.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.520 bytes;
  BSS termina em `0x3DA0`, folga de pilha até `0x3FFF` nos
  16 KB).
- `california-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.273 bytes; BSS até `0x3F7E`, também cabe
  nos 16 KB).
- `california.map` / `california-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia do skate e do
  título, do framebuffer do smoke (CG6, ×4).

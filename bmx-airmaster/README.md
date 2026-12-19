# BMX Airmaster MC-1000

Porte homebrew inspirado no clássico de bicicleta no half-pipe
(BMX Airmaster, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e
sons são originais — nenhum código ou gráfico do cartucho
original foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos principais jogos
do Atari 2600). Rodada de **60 segundos** no half-pipe, na
máquina base de **16 KB**: bombear nas paredes para ganhar
altura, manobras aéreas com giros e combinações de
direção/botão pontuando conforme a altura e a dificuldade,
aterrissagem limpa ou queda e recorde enquanto o programa
estiver ligado. Reaproveita o motor dos portes anteriores
(Freeway/H.E.R.O./California Games/Beamrider MC-1000): desenho
incremental (sem piscada), leitura direta da matriz pelo
AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** a cena se lê por cor — céu azul,
  arquibancada e chão verdes, parede do half-pipe amarela,
  coping, bicicleta e ciclista vermelhos. É a cor que marca a
  borda e dá a referência de altura do aéreo. O RG6/HGR
  (256×192, 2 cores) daria rodas e raios mais finos, mas
  parede, céu e bicicleta virariam tudo branco sobre preto.
  **Custo declarado do CG6:** bicicleta mais grossa e a curva
  da parede em escadinha.
- **Desenho incremental:** o fundo é desenhado uma vez; a
  bicicleta apaga só a sua caixa anterior, repintando o fundo
  procedural do half-pipe (segmentos por coluna) na caixa.
  Nada de apagar a tela a cada quadro. `plot`/`rect_fast` em
  assembly no formato 2 bits/pixel, reaproveitados do
  Freeway v2.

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
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA` (pontos/100) e o recorde em `MC_SCOREB`.
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

A bicicleta entra de drop-in e vai e volta no U por **60
segundos**. **Segurar o fogo subindo a parede bombeia** (ganha
velocidade e altura); chegar à borda com o fogo **segurado**
faz **stall no coping** (150 pts) e volta; **soltar** o fogo
antes da borda lança o **aéreo**. Esquerda/direita no U
inclinam o vai-e-vem. A altura acima da borda aparece no canto
do HUD durante o aéreo.

No ar, cada manobra vale **uma vez por aéreo** e precisa
**terminar antes da aterrissagem** — as combinações são mais
difíceis e demoram mais:

| Comando no ar | Manobra | Pontos base |
|---|---|---|
| esquerda ou direita | cruzado | 150 |
| cima | tabletop | 250 |
| baixo | levantado | 100 |
| fogo | pegada | 200 |
| esquerda/direita + fogo | cruzado+fogo | 400 |
| cima + fogo | sem mãos | 500 |
| baixo + fogo | deitado+fogo | 300 |
| segurar esquerda/direita | giro (360° completos) | 300 |

Os pontos da manobra são **multiplicados pela altura** acima
da borda no instante do comando: **×1** baixo, **×2** no meio,
**×3** no alto. Segurar esquerda/direita **gira a bicicleta**
em passos de 45°; cada 360° completos pagam 300 pts (também
multiplicados pela altura).

**Pouso limpo** — giro alinhado em múltiplo de 180°, sem
manobra em curso e na parede — paga bônus pela altura máxima
do aéreo e, com duas ou mais manobras no mesmo aéreo, bônus de
combo. **Queda** — giro torto, manobra em curso ou pouso no
fundo plano vindo de alto — custa tempo parado e a bicicleta
volta de drop-in. Ao fim dos 60 s, o placar e o recorde
aparecem e o jogo volta ao título para outra rodada.

Som AY original: blip de manobra, subida de aéreo/combinação,
ruído de queda, clique de pouso e fanfarra de fim de rodada.

## Controles

Quem começa no título escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Bombear / stall / pegada | `M` ou espaço (segurar) | botão de fogo (segurar) |
| Esquerda/direita (inclinar, manobra, girar) | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Cima/baixo (manobra) | `Q`/`A` (ou `I`) | cima/baixo |
| Combinação | direção + `M`/espaço juntos | direção + fogo juntos |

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

Arquivo principal: **`bmx.wav`** (fita em áudio, carregamento
de cerca de **1 min 40 s**).

1. Copie `bmx.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `bmx.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `bmx-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Ela também cabe nos 16 KB
  (BSS até `0x29C9`).
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Um jogador só**, sem rodízio de competidores, sem escolha
  de dificuldade e sem recorde salvo: o recorde vive enquanto o
  programa estiver ligado.
- **Rodada única de 60 s** no half-pipe; sem outras pistas ou
  provas, sem juízes/notas — o placar é por manobras, giros,
  altura e combo, como descrito acima.
- **Só 4 cores** e curva em escadinha, custo do CG6 — ver seção
  de vídeo. O ciclista usa poses por tabela e continua "em pé"
  sobre a bicicleta durante o giro (são as rodas que giram ao
  redor do centro), sem animação de pedalada quadro a quadro.
- O giro é em passos de 45° e o pouso limpo aceita múltiplos de
  180° (de frente ou de costas); não há manobras nomeadas além
  das sete da tabela nem sequências obrigatórias.
- A tela de título leva um instante para desenhar (custo do
  desenho em C do sccz80, mesma faixa dos outros portes);
  durante a rodada o desenho é incremental e o dt compensa
  quadros lentos (até 3 passos por quadro), então em quadros
  muito pesados o relógio da rodada anda um pouco mais devagar
  que o tempo real.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **20/20 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, os **dois inícios** (M no
teclado e fogo no joystick) e a rodada: segurar o fogo
bombeando, subindo as paredes e fazendo stall; soltar o fogo
lançando o aéreo com altura; cima+fogo no ar fazendo a
combinação sem mãos pontuando pela altura; segurar esquerda
girando a bicicleta; pouso resolvendo o aéreo; fim do tempo
registrando recorde, espelhando o placar em `MC_SCOREA` e
voltando ao título. `preview.png` (aéreo com a combinação sem
mãos) e `preview-title.png` saem do framebuffer CG6 desse
teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. A queda por
giro torto/manobra em curso e as demais manobras da tabela não
são exercitadas pelo smoke.

## Arquivos

- `src/bmx.c` — código-fonte completo e original (~1.200
  linhas).
- `bmx.bin` / `bmx.cas` / `bmx.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 9.963 bytes; BSS termina em
  `0x27EB`, folga de pilha até `0x3FFF` nos 16 KB).
- `bmx-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (9.716 bytes; BSS até `0x29C9`, também cabe nos 16 KB).
- `bmx.map` / `bmx-basic.map` — símbolos do build (o smoke test
  lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia do aéreo e do
  título, do framebuffer do smoke (CG6, ×4).

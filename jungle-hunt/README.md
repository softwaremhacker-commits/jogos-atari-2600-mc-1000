# Jungle Hunt MC-1000

Porte homebrew inspirado no clássico das quatro fases na selva
(Jungle Hunt, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva**.

Parte do conjunto **MC 1000 Software** (conversões dos principais
jogos do Atari 2600, pedido de 2026-12-18). Reaproveita o motor
do Freeway/H.E.R.O./Pitfall! MC-1000, que já funcionou no
aparelho: desenho incremental (sem piscada), leitura direta da
matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** a leitura das quatro fases é por cor — selva
  e crocodilos verdes, rio e céu azuis, herói e mocinha
  amarelos/vermelhos, panela, fogo e pedras vermelhos. O
  RG6/HGR (256×192, 2 cores, usado no Missile Command) daria
  contornos mais finos, mas tudo branco sobre preto: crocodilo
  verde sobre água azul, bolha de ar e pedra rolando se
  confundiriam justamente onde a decisão é rápida. Os sprites
  de 12–16 px cabem bem nos 128 px do CG6. **Custo declarado do
  CG6:** sprites mais grossos e cipós em escadinha.
- **Desenho incremental:** o cenário de cada fase é desenhado
  uma vez (tabela de retângulos); as entidades usam save-under
  (os bytes da VRAM sob o sprite são guardados antes de desenhar
  e restaurados ao apagar). Nada de apagar a tela a cada quadro.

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
  `MC_SCOREA` (pontos/100) e `MC_SCOREB` (recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

As **4 fases em ciclo**, com dificuldade crescente a cada
resgate (nível): mais cipós, crocodilos e pedras mais
frequentes/rápidos, mais canibais saltando mais alto e relógio
mais curto. **Relógio/bônus do ciclo:** 120 s no nível 1,
−10 s por nível (mín. 70 s); o tempo restante vira bônus no
resgate e, se zerar, custa uma vida. **3 vidas**, vida extra a
cada **10.000 pts** (máx. 5). Morrer reinicia a fase atual.
Recorde guardado enquanto o programa estiver ligado. A barra
verde no rodapé mostra o progresso da fase.

1. **Cipós:** o herói balança pendurado sobre a floresta.
   Pule no balanço para a frente para agarrar o próximo cipó
   (**100 pts** cada; 6 no nível 1, +1 por nível, máx. 9).
   Pular fora da janela é queda e morte. Esquerda/direita
   freia/acelera o balanço. Do nível 2, um **macaco** balança
   no cipó seguinte e derruba quem encostar nele no voo.
2. **Rio dos crocodilos:** nade em todas as direções
   atravessando o rio. Crocodilos vêm nadando (boca abrindo e
   fechando): encostar mata, mas a **faca** na frente mata o
   crocodilo (**100 pts**). O **ar** acaba debaixo d'água
   (barra no topo; afogar mata): renove na superfície ou pegue
   **bolhas de ar** que sobem (**50 pts** e +ar).
3. **Encosta:** suba a ladeira desviando das **pedras que
   rolam** encosta abaixo — pequenas quicando e grandes sem
   quicar. Pule por cima (**50 pts** por pedra que passa) ou
   abaixe sob o quique das pequenas.
4. **Canibais:** corra e salte sobre os canibais que patrulham
   e saltam diante da panela (**100 pts** por canibal saltado;
   2 no nível 1, até 4). Chegar à panela resgata a mocinha:
   **500 pts + 10 por segundo restante** e o ciclo recomeça no
   nível seguinte.

Som AY original: pulo, agarrar cipó/bolha, facada/respingo,
queda, morte e fanfarra de fase/resgate.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover / nadar / correr | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Pular do cipó / na encosta / sobre canibal | `Q` ou `M`/espaço | cima ou fogo |
| Faca no rio | `M` ou espaço | botão de fogo |
| Nadar para cima/baixo | `I`/`Q` ou `A` (baixo) | cima/baixo |
| Abaixar (encosta/canibais) | `A` | baixo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
pula/nada para cima; no modo joystick, o mesmo ponto elétrico
é o "baixo" (nadar para baixo/abaixar) e o pulo é o cima ou o
fogo do joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`jungle-hunt.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `jungle-hunt.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `jungle-hunt.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `jungle-hunt-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Fundo fixo por fase, sem rolagem:** o avanço é mostrado na
  barra de progresso do rodapé e no movimento relativo das
  entidades (crocodilos e pedras vêm contra o herói; nos cipós,
  o cipó seguinte entra no lugar do atual a cada agarrada).
- A janela do pulo entre cipós é simplificada (balanço à frente
  ainda subindo = agarra; fora disso, cai) e o macaco só
  derruba no voo — não empurra o herói pendurado como no
  original.
- A faca só ataca **para a frente** (direita); os canibais
  patrulham e saltam, mas **não arremessam lanças**, e a
  mocinha na panela é estática.
- Ritmo medido no emulador Z80: ~15 fps na fase dos cipós
  (linhas dos cipós) e ~22 fps no rio; o dt compensa até 3
  passos por quadro, então a velocidade do jogo se mantém. A
  tela de título leva ~2 s para desenhar (custo do desenho em C
  do sccz80, mesma faixa dos outros portes).
- Um jogador só, sem escolha de dificuldade (a dificuldade é o
  nível do ciclo).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **36/36 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (teclado e fogo do joystick), balanço e pulo entre
cipós com pontos e placar espelhado em `MC_SCOREA`, queda fora
da janela perdendo vida, rio com nado cima/baixo, ar acabando e
renovando, crocodilo morto na faca, travessia e subida
avançando de fase, pulo sobre pedra sem perder vida, clareira
com panela, resgate com bônus de tempo subindo ao nível 2 e
voltando aos cipós, relógio zerado tirando a última vida, fim
de jogo e volta ao título. `preview.png` e `preview-title.png`
saem do framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. Pegar bolha
de ar, o macaco do nível 2 e a vida extra não são exercitados
pelo smoke.

## Arquivos

- `src/jungle-hunt.c` — código-fonte completo e original
  (~1.760 linhas).
- `jungle-hunt.bin` / `jungle-hunt.cas` / `jungle-hunt.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.473 bytes;
  BSS termina em `0x3D71`, cabe na máquina base de 16 KB com
  folga de pilha até `0x3FFF`).
- `jungle-hunt-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.226 bytes; BSS até `0x3F4F`, também cabe
  nos 16 KB, com folga de pilha menor).
- `jungle-hunt.map` / `jungle-hunt-basic.map` — símbolos do
  build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da fase dos
  canibais e do título, do framebuffer do smoke (CG6, ×4).

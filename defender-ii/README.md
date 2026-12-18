# Defender II MC-1000

Porte homebrew inspirado no **Defender II** (o porte do
Stargate para o Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e
sons são originais — nenhum código ou gráfico do cartucho
original foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). É a evolução do Defender MC-1000 do
mesmo conjunto: reaproveita o motor dele (mundo circular,
scanner/radar, resgate, desenho incremental sem piscada,
leitura direta da matriz pelo AY-3-8910, IRQ própria de
368 Hz só contando ticks, temporização compensada por dt e
modo de jogo inicializado) e acrescenta as novidades do
Stargate: **portal, Inviso, tiro mais forte** e os inimigos
**bombers, pods/enxame e baiters**.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  gráfico, GM=`110` (CG6), CSS=0 — verde/amarelo/azul/vermelho.
- **Por quê CG6 e não RG6:** como no Defender, aqui a cor é
  informação de jogo. No scanner/radar, humanoide **verde**,
  inimigo **vermelho**, nave **amarela** e o **portal piscando
  verde/amarelo** se distinguem de relance — e é pelo radar
  que se decide voar até o rapto ou entrar no portal. Em RG6
  (256×192, 2 cores) os pontos do radar seriam todos iguais.
  Na tela vale o mesmo: portal amarelo de miolo verde
  piscante, pod amarelo/vermelho, baiter amarelo, terreno
  verde de borda amarela, céu azul. **Custo declarado:** 128
  de largura e céu azul em vez de preto.
- **Desenho incremental:** entidades apagadas no fundo com o
  terreno reconstruído sob elas (a ordem de desenho — portal,
  humanoides, alienígenas, nave, tiros — recompõe qualquer
  sobreposição), o **terreno rola por deslocamento de pixels**
  da faixa do solo em assembly (só a coluna nova é desenhada)
  e radar/HUD só redesenham o que mudou. Nada de apagar a
  tela a cada quadro.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`. **É esta versão que cabe na
  máquina base de 16 KB** (BSS termina em `0x3F49`).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA` (pontos/100) e `MC_SCOREB` (recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva e **não cabe nos
  16 KB** (BSS até `0x4127`): serve para máquina expandida
  (32/48 KB) ou emulador configurado com mais memória. Na
  máquina base, use a fita principal do `TLOAD`.

## O jogo

- Você voa sobre um **mundo circular de 1024 pixels (8 telas)**
  que envolve: voando sempre para um lado, volta ao ponto de
  partida. O terreno ondulado rola sob a nave, que tem
  **inércia** (acelera, vira e desacelera) e a câmera persegue
  a âncora conforme o rumo, para você enxergar à frente.
- No topo, o **scanner/radar mostra o mundo inteiro**:
  humanoides verdes, inimigos vermelhos, nave amarela e o
  **portal piscando verde/amarelo**. Humanoide sendo raptado
  **pisca amarelo** no radar.
- **10 humanoides** vivem no solo. Os **landers** descem atrás
  do humanoide mais próximo, **agarram e sobem com ele**; se
  chegarem ao topo, o humanoide se perde e o lander **vira
  mutante** — rápido e perseguidor. Atire no lander e
  **apanhe o humanoide em queda** (+500) devolvendo-o ao solo
  (+500); queda de muito alto mata o humanoide.
- **Bombers** cruzam o céu soltando **bombas que caem** (uma
  de cada vez no mundo). **Pods** derivam devagar atrás da
  nave e, atirados, **se abrem em enxame de 3 swarmers**
  velozes. Se a onda demorar (cerca de 45 s, menos nas ondas
  altas), nasce um **baiter**: o perseguidor mais rápido do
  jogo, para forçar você a terminar a onda.
- **O portal (stargate)** fica do outro lado do mundo a cada
  onda, como um anel amarelo de miolo verde piscante. **Voar
  por dentro dele teleporta**: se houver humanoide sendo
  raptado ou em queda, a nave sai **ao lado dele**, pronta
  para o resgate; se não houver, sai do **lado oposto** do
  mundo. Depois do salto o portal descansa alguns segundos
  antes de aceitar outro.
- **Inviso:** invisibilidade temporária (cerca de 5 s), com
  **cargas limitadas** — começa com 3, ganha 1 por onda
  completada (até 5) e o contador fica no HUD (`INV`). Com o
  Inviso ligado a nave quase some (só um ponto verde e um
  piscar ocasional), mutantes, enxame, baiter e pods **perdem
  o rastro** e ficam rondando, e nada colide com a nave — mas
  os landers **continuam raptando**, então é a hora de cruzar
  o enxame e resgatar.
- **Tiro mais forte:** o laser é mais rápido e mais longo que
  o do Defender e **perfura um inimigo** — continua voando e
  pode derrubar um segundo em linha antes de apagar.
- **Bomba inteligente:** 3 no início, limpa todos os
  alienígenas **na tela** (pod atingido pela bomba morre
  fechado, sem abrir o enxame). **Hiperespaço:** teleporte
  para um ponto qualquer do mundo, mas **1 em 4 vezes a nave
  não volta** e perde uma vida.
- **Pontos:** lander/mutante/enxame **150**, bomber/baiter
  **200**, pod **1000**, apanhar humanoide **500**, devolver
  ao solo **500**, bônus de fim de onda **100 por humanoide**
  vivo. **Vida e bomba extras a cada 10.000 pontos** (bombas
  até 5). Começa com 3 vidas, 3 bombas e 3 cargas de Inviso;
  placar trava em 60.000.
- Cada **onda** traz mais landers (10, 12, 14… até 20), mais
  extras bombers/pods alternados (3 até 8), mais simultâneos
  (até 6) e mais rápidos; o baiter passa a nascer mais cedo.
  Se **todos os humanoides morrerem**, o planeta se perde: o
  terreno achata e todos os landers — inclusive os que ainda
  vão nascer na onda — viram mutantes até a onda acabar
  (bombers, pods, enxame e baiter seguem como estão).
- Som AY original: tiro descendo, explosão com ruído, alarme
  do rapto, resgate, morte/bomba, hiperespaço, portal e
  Inviso.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Voar (acelera e vira) | `O` / `P` | esquerda / direita |
| Subir / descer | `Q` / `A` | cima / baixo |
| Atirar | `M` ou espaço | botão de fogo |
| Bomba inteligente | `B` | baixo + fogo |
| Hiperespaço | `H` | cima + fogo |
| Inviso | `V` | `V` (tecla, nos dois modos) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".
No joystick, atirar segurando cima ou baixo dispara o
hiperespaco ou a bomba em vez do tiro — solte a direção para
atirar reto. As teclas `B`, `H` e `V` vêm da aritmética da
matriz (linha = ASCII&7, bit = (ASCII>>3)&7, que confere com
todas as teclas já provadas no aparelho) e funcionam nos dois
modos, mas ainda não foram confirmadas no MAME4droid do
Marcelo.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`defender2.wav`** (fita em áudio,
carregamento de cerca de **2 min 40 s**).

1. Copie `defender2.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `defender2.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `defender2-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`** — lembrando que esta versão
  **passa dos 16 KB** (BSS até `0x4127`) e só roda em máquina
  expandida/emulador com mais memória.
- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Inimigos não atiram**, exceto o bomber, que solta **uma
  bomba cadente de cada vez** no mundo inteiro; o perigo
  principal é a colisão, sobretudo com mutantes, enxame e
  baiter. Sem os inimigos extras do arcade (dynamos,
  munchies/guppies, firebombers) — estão os do Defender II:
  landers, mutantes, bombers, pods, enxame e baiters. Um
  jogador só.
- O **baiter não segura a onda**: se só ele restar, a onda
  termina e ele some com a troca de onda.
- O **portal é fixo** durante a onda (do outro lado do mundo
  no início dela) e descansa alguns segundos entre saltos;
  com humanoide em perigo ele sempre leva ao **primeiro**
  humanoide raptado/em queda, não ao mais próximo.
- Com o **Inviso** ligado, landers continuam raptando e a
  bomba do bomber continua caindo — ela só não acerta a nave
  invisível.
- O tiro da nave **não mata humanoides** (sem fogo amigo) e a
  nave não bate no terreno (voa rente ao solo para resgatar).
- Os **humanoides são restaurados a cada onda** (10 sempre),
  inclusive depois de um planeta perdido; o terreno achatado
  também volta ao normal na onda seguinte.
- A bomba inteligente só atinge quem está **na tela**; o
  hiperespaço pode matar (1 em 4) mesmo sem inimigo por perto.
- **Céu azul e 128 de largura**, custo do CG6 — ver seção de
  vídeo. O desenho em C rende cerca de 12 quadros/s com a
  lógica compensada por dt (até 3 passos por quadro); o ritmo
  exato no aparelho ainda não foi confirmado.
- A **versão principal (gaming/TLOAD) cabe nos 16 KB**: BSS
  termina em `0x3F49`, com folga de pilha até `0x3FFF`. A
  **reserva BASIC passa dos 16 KB** (BSS até `0x4127`), como
  declarado acima — na máquina base ela não roda.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **39/39 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (voar, subir/descer com o bit Q nos dois sentidos,
atirar e derrubar mutante, bomba por `B` e por baixo+fogo),
onda 1 com 13 inimigos e bomber como primeiro extra, rapto
com subida e mutante no topo, apanhar em queda e devolver ao
solo, hiperespaço, **Inviso por `V` gastando carga e
impedindo a morte por colisão, portal teleportando a nave,
pod atirado valendo 1000 e abrindo em enxame, bomber soltando
bomba e baiter nascendo no temporizador**, bônus e avanço de
onda, planeta perdido com landers virando mutantes, placar
espelhado no modo de jogo, fim de jogo e volta ao título.
`preview.png` e `preview-title.png` saem do framebuffer CG6
desse teste (a prévia da partida encena portal, lander
subindo com humanoide, bomber, pod, enxame, baiter e mutante).

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick no MAME4droid — em especial
as teclas `B`/`H`/`V`, derivadas da aritmética da matriz mas
ainda não confirmadas no aparelho. Se algo sair errado (cor,
tecla morta, ritmo), uma foto da tela resolve o diagnóstico.

## Arquivos

- `src/defender2.c` — código-fonte completo e original
  (~1.810 linhas, com os trechos em assembly do motor).
- `defender2.bin` / `defender2.cas` / `defender2.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.945
  bytes; BSS termina em `0x3F49`, folga de pilha até `0x3FFF`
  nos 16 KB).
- `defender2-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.698 bytes; BSS até `0x4127`, **passa dos
  16 KB** — só máquina expandida).
- `defender2.map` / `defender2-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

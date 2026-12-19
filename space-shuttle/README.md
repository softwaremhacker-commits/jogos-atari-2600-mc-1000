# Space Shuttle MC-1000

Porte homebrew inspirado no clássico Space Shuttle: A Journey
into Space (Atari 2600, do catálogo Top 100 do conjunto
**MC 1000 Software**), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e
sons são originais — nenhum código ou gráfico do cartucho
original foi copiado. Crédito: **Marcelo Coelho Silva**
(também na tela de título).

A **missão completa do ônibus espacial**: sequência de
lançamento com **motor principal e auxiliares** na ordem
certa, subida seguindo o **perfil de inclinação** com
acelerador, **separação dos auxiliares**, **corte do motor
principal (MECO)** e **queima OMS** de inserção orbital,
**abertura das portas do porão**, **encontro com o satélite**
por RCS e **captura com o braço robótico**, fechamento das
portas, **queima de retorno**, **reentrada com ângulo e
calor** no corredor seguro e **pouso na pista** com trem,
freio aerodinâmico e paraquedas — com **painel de
instrumentos** (altitude, velocidade, inclinação/alvo,
combustível principal e OMS, energia, calor, casco, tempo e
indicadores dos interruptores), **pontos por cada etapa** e
**patente ao fim**. Reaproveita o motor dos portes publicados
(Star Raiders/Solaris): leitura direta da matriz pelo
AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.
O desenho é incremental: ônibus e satélite apagam só a caixa
anterior repintando o fundo da cena; o painel só redesenha
quando muda ou a cada 10 passos.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0 (verde/amarelo/azul/
  vermelho), bit0=0 (acesso da CPU à VRAM).
- **Por quê CG6 e não RG6:** a leitura da missão é por cor —
  céu/espaço azul, Terra e solo verdes, ônibus e avisos
  amarelos, tanque, calor, alarmes e limites vermelhos, e os
  indicadores dos interruptores acendem em verde ou vermelho
  no painel. O RG6 (256×192, 2 cores) daria instrumentos mais
  finos, mas calor, alarme e estado dos sistemas virariam o
  mesmo branco justamente onde a decisão acontece. Não houve
  dúvida real entre os modos. **Custo declarado:** instrumentos
  e ônibus em grade de 128 px, sem o detalhe horizontal do
  RG6.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`. **Cabe na máquina base de 16 KB**
  (binário de 15.939 bytes; BSS termina em `0x3F43`, pilha até
  `0x3FFF`, folga de ~188 bytes).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA` e `MC_SCOREB` (pontos>>7, aproximação do /100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva e **passa dos
  16 KB** (15.692 bytes; BSS até `0x4121`): ela exige máquina
  com mais memória (expansão/32 KB) e não deve ser usada na
  máquina base. A fita principal (TLOAD) é a que cabe nos 16 KB.

## O jogo

- **Título:** esquerda/direita escolhem o nível — **TREINO,
  NORMAL, REAL** — que muda combustível principal e OMS, a
  distância inicial do satélite, o desalinhamento, o vento na
  aproximação e a largura do corredor de reentrada
  (30–50°, 32–48°, 34–46°). Pontos são multiplicados pelo nível.
- **Plataforma:** o painel pede a sequência dos interruptores.
  **E** liga o motor principal; só então **B** ignica os
  auxiliares (B antes de E é recusado com alarme). Após a
  contagem, decolagem (+500).
- **Subida:** **G** recolhe o trem (+100). **Q/A** ajustam a
  inclinação — siga a **inclinação ALVO** do painel, que cai
  de 90° a 0° com a altitude; **O/P** corrigem a rolagem e
  **Y/1** o acelerador (0–9). Fora do perfil (desvio >22°,
  rolagem >32° ou trem baixado) a subida rende metade e o
  casco sofre. Perto de 110 km, **B** separa os auxiliares
  (+500 na janela de 95–150 km, +150 fora dela; enquanto
  presos depois dos 110 km, arrasto). A partir de ~260 km,
  **E** faz o MECO (+500) e o tanque se separa; depois **R**
  queima o OMS até a inserção orbital (+1000, 300 km,
  7800 m/s). Combustível principal esgotado antes dos 240 km
  encerra a missão.
- **Órbita e encontro:** **C** abre as portas do porão (+200)
  — com elas fechadas o calor sobe, abertas ele cai. **H**
  desdobra o braço (sem portas, é recusado). **O/P** ajustam a
  velocidade de aproximação (RCS, −2 a 8), **Q/A** o
  desalinhamento vertical e o **fogo** é um pulso de RCS que
  aproxima mais rápido gastando OMS. O satélite deriva; chegue
  a 25 m ou menos, aproximando a no máximo 2 e alinhado a
  ±4 m, e aperte **H** de novo para capturar (+2000). Chegar
  rápido ou desalinhado é colisão: casco −15 e o satélite
  afasta para 90 m. Afastar além de 900 m perde o satélite.
- **Retorno:** com o satélite a bordo, **C** fecha as portas
  (+300; com o braço fora, é recusado) e **R** faz a queima
  retro do OMS até 6400 m/s (+500), com **Q/A** deixando a
  inclinação perto de 40°. OMS esgotado acima de 7000 m/s
  deixa você preso em órbita.
- **Reentrada:** de 160 km a 18 km, segure a inclinação no
  **corredor** (alvo 40°): abaixo dele o calor sobe rápido e
  acima dele você quica — a velocidade quase não cai. **O/P**
  nivelam as asas contra a deriva de rolagem, **F** é o freio
  aerodinâmico e trem baixado esquenta e arrasta (recolha com
  **G**). Calor acima de 95 danifica o casco; chegar a 18 km
  acima de 1500 m/s é reentrada rápida demais. Sobreviver
  vale +1000.
- **Pouso:** aproximação de 900 m com pista de 7500 m. **G**
  baixa o trem (+200), **F** freia, **Q/A** fazem o flare
  (alvo ~10°) e **O/P** corrigem o desvio lateral. Toque
  válido: velocidade entre 55 e 155, inclinação entre −2° e
  26°, desvio até 26 m e trem baixado (+1200 suave e alinhado,
  +700 nos demais casos válidos; sem trem, estol, rápido ou
  fora da pista é falha). Na rolagem, **D** abre o paraquedas
  (+200) e **F** freia até parar (+800); passar do fim da
  pista acima de 30 é falha.
- **Energia e casco:** a energia elétrica drena o tempo todo
  (mais rápido em órbita/retorno) e o casco sofre com calor,
  colisão e voo fora do perfil; zerar qualquer um encerra a
  missão. A **avaliação final** mostra etapas cumpridas,
  tempo, casco, energia, combustível, pontos (com bônus de
  casco, energia e combustíveis restantes no sucesso) e a
  **patente**, de **ALUNO** a **COMANDANTE**.
- Som AY original: interruptores, motor, separação, etapa
  cumprida, alarme, toque no pouso, fanfarra de sucesso e
  tema de falha.

## Controles

Como os interruptores do original, cada função tem tecla
própria: **E** motor principal, **B** auxiliares/separar,
**C** portas do porão, **H** braço/capturar, **G** trem de
pouso, **R** motor OMS/retro, **F** freio aerodinâmico,
**D** paraquedas, **Y/1** acelerador −/+. As teclas foram
derivadas da decodificação aritmética da matriz conferida na
varredura da ROM (letra = `0x40` + linha + 8×coluna: E = Y5
col0, B = Y2 col0, C = Y3 col0, H = Y0 col1, G = Y7 col0,
R = Y2 col2, F = Y6 col0, D = Y4 col0).

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: cima=I, baixo=Q, esquerda=Y, direita=1, fogo=9). No
modo joystick os comandos são **combos contextuais com o
fogo**, e as teclas E/B/C/H/G/R/F/D também funcionam nesse modo.

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Título: nível | `O`/`P` | esquerda/direita (ou `O`/`P`) |
| Inclinação / alinhamento | `Q`/`A` | cima/baixo |
| Rolagem / RCS / lateral | `O`/`P` | esquerda/direita |
| Motor principal (E) | `E` | plataforma/subida: cima+fogo (ou `E`) |
| Auxiliares/separar (B) | `B` | plataforma/subida: baixo+fogo (ou `B`) |
| Acelerador −/+ | `Y`/`1` | plataforma/subida: esquerda/direita+fogo |
| Portas do porão (C) | `C` | órbita/retorno: esquerda+fogo (ou `C`) |
| Braço/capturar (H) | `H` | órbita/retorno: direita+fogo (ou `H`) |
| OMS/retro (R) | `R` | órbita/retorno: cima+fogo (ou `R`) |
| Trem de pouso (G) | `G` | órbita/retorno: baixo+fogo; reentrada/pouso: cima+fogo (ou `G`) |
| Freio aerodinâmico (F) | `F` | reentrada/pouso: baixo+fogo (ou `F`) |
| Paraquedas (D) | `D` | reentrada/pouso: esquerda+fogo (ou `D`) |
| Pulso de RCS (órbita) | `M` ou espaço | botão de fogo |
| Avaliação: continuar | `M` ou espaço | botão de fogo |

Não misture os modos no meio da partida: no modo teclado, `Q`
é inclinação para cima e `Y`/`1` são o acelerador; no modo
joystick, os mesmos pontos elétricos são as direções.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`space-shuttle.wav`** (fita em áudio,
carregamento de cerca de **2 min 33 s**).

1. Copie `space-shuttle.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `space-shuttle.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — é o esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, escolha o nível com `O`/`P` ou o
   joystick e comece com **`M`** (teclado) ou com o **fogo do
   joystick** (joystick). O painel pede cada interruptor na
   ordem — siga a linha de comando no rodapé do painel.

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`.
- **Versão alternativa (BASIC):** `space-shuttle-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e,
  no prompt `OK`, digite **`RUN`** — **atenção: esta versão
  passa dos 16 KB** (BSS até `0x4121`) e só serve em máquina com
  mais memória; na base de 16 KB use a principal.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Grade de 128 px** (custo do CG6): ônibus, satélite e
  instrumentos são blocos coloridos, sem o detalhe do RG6 nem
  os mostradores analógicos do original — o painel é numérico
  (altitude/velocidade/acelerador, contexto da etapa,
  combustível/OMS/energia, calor/casco/tempo, indicadores
  E B C H G R F D e a linha de comando da etapa).
- **Física simplificada e tempo comprimido:** subida de ~1 min,
  encontro, reentrada e aproximação em dezenas de segundos;
  altitude/velocidade em unidades de jogo, sem órbita
  kepleriana, sem abortos (RTLS/TAL/ATO), sem EVA e sem os
  dezenas de interruptores do original — ficaram os oito
  comandos que decidem a missão. Um jogador só.
- **Encontro simplificado:** distância, desalinhamento vertical
  e velocidade de aproximação em números, com deriva aleatória;
  sem os três eixos de translação/rotação separados — O/P e
  Q/A cobrem aproximação e alinhamento.
- **Pouso simplificado:** aproximação reta com desvio lateral,
  sem curva de alinhamento (HAC), sem vento variável durante a
  aproximação (só o desvio inicial por nível) e rolagem em
  linha reta.
- **Ritmo:** o laço mira ~30 quadros/s (`frame_wait` de 12
  ticks a 368 Hz) com temporização compensada por dt (até 10
  passos de ~1/30 s por quadro), de modo que a velocidade do
  jogo se mantém perto do tempo real mesmo se o desenho em C do
  sccz80 baixar a taxa de quadros; o desenho do título e das
  trocas de cena leva ~1 s. Ritmo exato no MAME4droid ainda não
  medido.
- A reserva BASIC **não cabe nos 16 KB** (ver seção do modo de
  jogo); a principal (TLOAD) cabe, com folga de pilha de
  ~188 bytes. Para caber, o jogo não guarda recorde entre
  partidas e o título usa texto simples, sem letras grandes.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **58/58 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, nível sobe/desce, missão
completa no teclado (B recusado sem principal, decolagem,
trem, acelerador Y/1, inclinação Q/A, separação, MECO, OMS,
portas, braço recusado sem portas, captura com pontos, fechar
portas, retro, reentrada, trem/freio, toque, paraquedas,
parada com avaliação e volta ao título), joystick com combos
contextuais (principal, auxiliares, acelerador, portas, braço,
retro) e tecla G valendo nesse modo, falha sem combustível,
pouso sem trem, colisão com o satélite e calor da reentrada
(ângulo baixo esquenta, corredor estabiliza). Pokes encurtam
as etapas longas sem pular as mecânicas. `preview.png` (órbita,
com satélite e painel) e `preview-title.png` saem do
framebuffer CG6 desse teste e foram conferidos visualmente.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick (inclusive as teclas
E/B/C/H/G/R/F/D e os combos) no MAME4droid. Se algo sair
deslocado ou sem resposta, uma foto da tela resolve o
diagnóstico.

## Arquivos

- `src/space-shuttle.c` — código-fonte completo e original
  (~1.800 linhas, incluindo plot/rect em assembly CG6).
- `space-shuttle.bin` / `space-shuttle.cas` / `space-shuttle.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.939
  bytes; BSS termina em `0x3F43`, folga de pilha até `0x3FFF`
  nos 16 KB).
- `space-shuttle-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.692 bytes; BSS até `0x4121`, **passa dos
  16 KB** — só para máquina com mais memória).
- `space-shuttle.map` / `space-shuttle-basic.map` — símbolos do
  build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), com
  `-pragma-define:CRT_ENABLE_STDIO=0` para caber nos 16 KB.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da órbita (com
  painel) e do título, do framebuffer do smoke (CG6, ×4).

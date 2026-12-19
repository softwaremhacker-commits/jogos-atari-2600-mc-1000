# Midnight Magic MC-1000

Porte homebrew inspirado no clássico pinball de mesa em dois
andares (Midnight Magic, Atari 2600), recriado do zero em C para
o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código, mesa, desenhos
e sons são originais — nenhum código ou gráfico do cartucho
original foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600, pedido de 2026-12-18). Reaproveita o motor
do Freeway/H.E.R.O./Beamrider MC-1000, que já funcionou no
aparelho: desenho incremental (sem apagar a tela a cada quadro),
leitura direta da matriz pelo AY-3-8910, IRQ própria de 368 Hz
só contando ticks, temporização compensada por dt e modo de jogo
inicializado. A física é própria: ponto fixo 1/16 px, 2
subpassos por quadro, gravidade, colisão círculo-segmento com
reflexão e restituição por tipo de parede, bumpers/alvos
circulares, flippers como segmentos móveis que impartem
velocidade conforme o ponto de contato e bola-bola elástico
simples no multiball.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** a mesa de pinball é vertical — a altura
  (192 px, igual nos dois modos) é a dimensão que manda, e a
  largura de 128 px comporta a mesa com canal do lançador. A
  leitura do jogo é por cor: fundo azul, paredes e guias
  amarelas, bumpers e flippers vermelhos, bola e lâmpadas
  acesas verdes. O RG6/HGR (256×192, 2 cores) daria paredes
  mais finas, mas tudo branco sobre preto: lâmpada
  acesa/apagada, alvo em pé/derrubado, cova e retorno abertos
  se leriam só pela forma, justamente o retorno central do
  pinball. **Custo declarado do CG6:** paredes e flippers em
  escadinha e bola de 7×7 px.
- **Desenho incremental:** a mesa é desenhada uma vez por bola;
  a bola usa save-under por bytes da VRAM, os flippers só são
  redesenhados no lado que mudou de estado, lâmpadas/alvos só
  quando mudam, o banner é desenhado uma vez e apagado só na
  sua caixa, e o HUD redesenha os valores a cada 8 quadros.
  `plot`/`rect_fast`/`draw_line` em assembly no formato
  2 bits/pixel.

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
  código e a mesma inicialização — **mas não cabe em 16 KB**
  (ver Limites declarados).

## O jogo

Mesa em **dois andares**, 3 bolas, bola extra a cada
**30.000 pontos**. Recorde guardado enquanto o programa estiver
ligado.

- **Lançador:** segure o fogo para carregar a força (barra
  vermelha no topo), solte para lançar. Lançamento fraco que
  volta ao canal é relançado de graça, sem perder a bola. A
  bola sobe pelo canal da direita, contorna o arco e entra no
  andar superior; um portão inclinado impede o retorno ao
  canal.
- **Andar superior:** três **pistas de passagem** no topo
  (250 pts e +25 de bônus cada) e três **bumpers** que chutam
  a bola (100 pts e +10 de bônus). Acender as três pistas sobe
  o **multiplicador de bônus** (×2 até ×5; no ×5, completar as
  pistas vale 5.000 pts) e apaga as pistas. O piso inclinado
  do andar tem abertura central guardada por **mini-flippers**
  (mesmo comando dos flippers de baixo): a bola cai pelo
  centro para o andar inferior — e um tiro forte pelo centro,
  de baixo, volta ao andar superior.
- **Andar inferior:** três **alvos** (500 pts e +50 de bônus
  cada) guardam a **cova** atrás deles. Derrubar os três vale
  1.000 pts, **abre a cova** (lâmpada verde) e acende o
  **retorno** na canaleta esquerda. Slingshots valem 50 pts
  (+5 de bônus) e chutam a bola; as canaletas laterais drenam.
- **Cova e multiball simplificado:** um tiro subindo que entra
  na cova acesa vale 2.000 pts e inicia o **multiball de
  2 bolas**: a bola capturada é relançada da cova e a segunda
  bola é ejetada automaticamente pelo lançador; o banco de
  alvos renova. Drenar uma bola continua o jogo com a outra.
  Com a cova apagada, ela é um kickout comum: 500 pts (+50 de
  bônus) e devolve a bola para cima.
- **Retorno (kickback):** com a lâmpada acesa, a bola que cai
  na canaleta esquerda é salva e devolvida ao andar superior
  (1.000 pts), consumindo a lâmpada.
- **Bônus:** bumpers, pistas, alvos, slingshots e cova
  acumulam bônus; ao drenar a última bola em jogo, o bônus é
  pago **× multiplicador** numa contagem na tela. Bônus,
  multiplicador, alvos e lâmpadas renovam a cada bola.
- **Empurrão (nudge) e TILT:** empurrar a mesa desloca a bola,
  mas o terceiro empurrão na mesma bola causa **TILT**:
  flippers mortos e bônus perdido.
- Som AY original: bumper/pista, slingshot, alvo/flipper,
  lançador, cova, multiball, multiplicador, bola extra, dreno
  e tilt.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Flipper esquerdo (2 andares) | `O` (ou `Y`) | esquerda (ou `Y`) |
| Flipper direito (2 andares) | `P` (ou `1`) | direita (ou `1`) |
| Lançador: segurar/soltar | `M` ou espaço | botão de fogo (ou `9`) |
| Empurrão (nudge) | `Q` | cima (ou `I`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
empurra a mesa; no modo joystick, o mesmo ponto elétrico é o
"baixo" (sem função) e o empurrão é o cima do joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`midnight.wav`** (fita em áudio,
carregamento de cerca de **2 min 35 s**).

1. Copie `midnight.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `midnight.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick). Segure o fogo para carregar
   o lançador e solte para lançar.

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`.
- **Versão alternativa (BASIC):** `midnight-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`** — **atenção: a reserva não cabe
  em 16 KB** (ver Limites); ela só roda em máquina com mais
  RAM (32/48 KB ou PL48). Na máquina de 16 KB, use a principal.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **A reserva BASIC não cabe em 16 KB:** o binário principal
  (modo de jogo/TLOAD) tem 15.976 bytes e a BSS termina em
  `0x3F68`, cabendo nos 16 KB com folga de pilha até `0x3FFF`;
  a reserva `LOAD`+`RUN` tem 15.729 bytes, mas a origem mais
  alta empurra a BSS até `0x4146`, acima dos 16 KB — ela é só
  reserva para máquina com mais RAM. Declarado aqui como
  combinado para o conjunto.
- **Ritmo:** no emulador genérico do smoke, ~20 quadros/s no
  lançamento e ~15 quadros/s em jogo (menos nos quadros em que
  um flipper muda de estado); o dt compensa até 4 passos por
  quadro, então a velocidade da bola se mantém, mas a bola
  pode cintilar um pouco por ficar apagada durante a física do
  quadro. A tela de título leva ~3 s para desenhar e a mesa
  ~1 s a cada bola (desenho em C do sccz80, mesma faixa dos
  outros portes).
- **Física aproximada, declarada:** ponto de contato
  quantizado em px, normal aproximada sem raiz quadrada,
  flipper que imparte velocidade por modelo (não simula o
  giro do flipper), gravidade alternada 1/2 por subpasso.
  Em velocidades máximas a bola pode atravessar um canto de
  parede de raspão; limites de segurança nas bordas impedem a
  bola de sair da mesa.
- **Multiball simplificado:** 2 bolas (não 3), segunda bola
  ejetada pelo lançador, sem trava de bola (lock) persistente.
  A cova só captura tiro **subindo** (bola caindo pelo centro
  passa por cima dela). Não há rampa de retorno ao andar
  superior além do tiro pelo centro e do retorno da canaleta.
- Um jogador só, sem escolha de dificuldade, sem partida
  simultânea nem placar de 2 jogadores. Bônus, multiplicador,
  alvos e lâmpadas não persistem entre bolas.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **30/30 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (flippers e lançador no teclado e no joystick),
carregar/soltar o lançador com a bola subindo ao andar
superior, flipper rebatendo a bola para cima, bumper pontuando,
terceira pista subindo o multiplicador, terceiro alvo abrindo a
cova e acendendo o retorno, cova iniciando multiball de 2 bolas,
drenar uma bola do multiball continuando o jogo, dreno pagando
bônus ×2 e servindo a bola 2, retorno salvando da canaleta,
três empurrões causando TILT sem bônus, fim de jogo e volta ao
título, empurrão no joystick. `preview.png` (multiball, com as
duas bolas e o banner) e `preview-title.png` saem do
framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. A bola extra
por pontos e o multiplicador ×5 não são exercitados pelo smoke.

## Arquivos

- `src/midnight.c` — código-fonte completo e original
  (~1.600 linhas).
- `midnight.bin` / `midnight.cas` / `midnight.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.976 bytes;
  BSS termina em `0x3F68`, folga de pilha até `0x3FFF` nos
  16 KB).
- `midnight-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.729 bytes; BSS até `0x4146`, **acima dos
  16 KB** — só para máquina com mais RAM).
- `midnight.map` / `midnight-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico
  (precisa do pacote Python `z80` e do Pillow p/ as prévias).
- `preview.png` / `preview-title.png` — prévia da partida
  (multiball) e do título, do framebuffer do smoke (CG6, ×4).

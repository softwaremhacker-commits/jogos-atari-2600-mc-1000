# Video Pinball MC-1000

Porte homebrew inspirado no clássico pinball de mesa única
(Video Pinball, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, mesa, desenhos
e sons são originais — nenhum código ou gráfico do cartucho
original foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600, pedido de 2026-12-18). Reaproveita o motor
do Freeway/H.E.R.O./Beamrider/Midnight Magic MC-1000, que já
funcionou no aparelho: desenho incremental (sem apagar a tela a
cada quadro), leitura direta da matriz pelo AY-3-8910, IRQ
própria de 368 Hz só contando ticks, temporização compensada
por dt e modo de jogo inicializado. A física é própria: ponto
fixo 1/16 px, 2 subpassos por quadro, gravidade, colisão
círculo-segmento com reflexão e restituição por tipo de parede,
bumpers/alvos circulares e flippers como segmentos móveis que
impartem velocidade conforme o ponto de contato.

**Diferença para o Midnight Magic do mesmo conjunto:** lá a
mesa tem dois andares, mini-flippers, cova e multiball; aqui a
mesa é única e aberta, com uma bola por vez, alvo giratório
(spinner) na órbita esquerda, banco de cinco alvos que acendem
as letras **A-T-A-R-I**, canaletas de entrada e saída e
especial que dá bola extra.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** a mesa de pinball é vertical — a altura
  (192 px, igual nos dois modos) é a dimensão que manda, e a
  largura de 128 px comporta a mesa com canal do lançador. A
  leitura do jogo é por cor: fundo azul, paredes e guias
  amarelas, bumpers e flippers vermelhos, bola, letras acesas,
  spinner girando e especial verdes. O RG6/HGR (256×192,
  2 cores) daria paredes mais finas, mas tudo branco sobre
  preto: letra acesa/apagada, especial e spinner se leriam só
  pela forma, justamente o retorno central do pinball. Não é
  dúvida real neste título, por isso só a versão CG6.
  **Custo declarado do CG6:** paredes e flippers em escadinha
  e bola de 7×7 px.
- **Desenho incremental:** a mesa é desenhada uma vez por bola;
  a bola usa save-under por bytes da VRAM, os flippers só são
  redesenhados no lado que mudou de estado, lâmpadas/alvos/
  spinner só quando mudam, o banner é desenhado uma vez e
  apagado só na sua caixa, e o HUD redesenha os valores a cada
  8 quadros. `plot`/`rect_fast`/`draw_line` em assembly no
  formato 2 bits/pixel.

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
  código e a mesma inicialização — e, neste título, **também
  cabe em 16 KB** (ver Limites declarados).

## O jogo

Mesa **única**, **5 bolas**, bola extra a cada **30.000
pontos** e pelo especial (abaixo). Recorde guardado enquanto o
programa estiver ligado.

- **Lançador:** segure o fogo para carregar a força (barra
  vermelha no topo), solte para lançar. Lançamento fraco que
  volta ao canal é relançado de graça, sem perder a bola. A
  bola sobe pelo canal da direita, contorna o arco e pode
  descer pela **órbita esquerda**, atravessando o spinner; um
  portão inclinado impede o retorno ao canal do lançador.
- **Bumpers:** três, no topo, que chutam a bola (**100 pts** e
  +10 de bônus; com o especial aceso valem **1.000 pts**).
- **Spinner (alvo giratório):** na órbita esquerda. A bola que
  atravessa a órbita gira o alvo proporcionalmente à
  velocidade, e cada giro pontua aos poucos o **valor do
  spinner**, que começa em **100 pts** por giro. Passar pela
  órbita também soma +10 de bônus.
- **Letras A-T-A-R-I:** cinco alvos em arco no meio da mesa
  (**500 pts** e +50 de bônus cada) acendem a letra
  correspondente. Completar as cinco sobe o **multiplicador de
  bônus** (×2 até ×5; no ×5, completar vale 5.000 pts),
  **acende o especial** nas duas canaletas de saída, apaga as
  letras e deixa os bumpers valendo 1.000 pts enquanto o
  especial estiver aceso.
- **Canaletas de entrada (inlanes):** a bola que desce pela
  canaleta interna, rumo ao flipper, vale **250 pts** (+25 de
  bônus) e **encarece o spinner** em +100 pts por giro, até
  500. As canaletas externas (outlanes) drenam — mas drenar
  por uma delas com o **especial aceso dá bola extra** e apaga
  o especial. Slingshots valem 50 pts (+5 de bônus) e chutam a
  bola.
- **Bônus:** bumpers, spinner, letras, canaletas de entrada e
  slingshots acumulam bônus; ao drenar, o bônus é pago
  **× multiplicador** numa contagem na tela. Bônus,
  multiplicador, letras, especial e valor do spinner renovam a
  cada bola.
- **Empurrão (nudge) e TILT:** empurrar a mesa desloca a bola,
  mas o terceiro empurrão na mesma bola causa **TILT**:
  flippers mortos e bônus perdido.
- Som AY original: bumper/spinner, slingshot, alvo/flipper,
  lançador, especial, multiplicador, bola extra, dreno e tilt.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Flipper esquerdo | `O` (ou `Y`) | esquerda (ou `Y`) |
| Flipper direito | `P` (ou `1`) | direita (ou `1`) |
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

Arquivo principal: **`video.wav`** (fita em áudio,
carregamento de cerca de **2 min 24 s**).

1. Copie `video.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `video.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick). Segure o fogo para carregar
   o lançador e solte para lançar.

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`.
- **Versão alternativa (BASIC):** `video-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Neste título a reserva também
  cabe em 16 KB.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Tamanhos:** o binário principal (modo de jogo/TLOAD) tem
  14.989 bytes e a BSS termina em `0x3B8D`, cabendo nos 16 KB
  com folga de pilha até `0x3FFF`; a reserva `LOAD`+`RUN` tem
  14.742 bytes e a BSS termina em `0x3D6B` — **a reserva também
  cabe em 16 KB** neste título.
- **Ritmo:** desenho em C do sccz80, mesma faixa dos outros
  portes do conjunto; o dt compensa até 4 passos por quadro,
  então a velocidade da bola se mantém, mas a bola pode
  cintilar um pouco por ficar apagada durante a física do
  quadro. Título e mesa levam alguns segundos para desenhar a
  cada bola no emulador do smoke.
- **Física aproximada, declarada:** ponto de contato
  quantizado em px, normal aproximada sem raiz quadrada,
  flipper que imparte velocidade por modelo (não simula o
  giro do flipper), gravidade alternada 1/2 por subpasso.
  Em velocidades máximas a bola pode atravessar um canto de
  parede de raspão; limites de segurança nas bordas impedem a
  bola de sair da mesa.
- **Spinner simplificado:** o número de giros vem da
  velocidade da bola ao atravessar a órbita e os pontos entram
  aos poucos; não há sensor de passagem nos dois sentidos com
  contagem exata de voltas do alvo físico.
- Um jogador só, sem variações de partida nem escolha de
  dificuldade (o original tinha variações), sem multiball.
  Bônus, multiplicador, letras, especial e valor do spinner
  não persistem entre bolas.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **30/30 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (flippers e lançador no teclado e no joystick),
carregar/soltar o lançador com a bola subindo ao topo, flipper
rebatendo a bola para cima, bumper pontuando, spinner girando
e pontuando, alvo acendendo a letra central, quinta letra
subindo o multiplicador e acendendo o especial, canaleta de
entrada encarecendo o spinner, dreno pagando bônus ×2 e
servindo a bola 2, especial na canaleta de saída dando bola
extra, três empurrões causando TILT sem bônus, fim de jogo e
volta ao título, empurrão no joystick. `preview.png` (mesa em
jogo, letras A/A/I acesas, especial aceso e bola entre os
slingshots) e `preview-title.png` saem do framebuffer CG6
desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. A bola extra
por 30.000 pontos e o multiplicador ×5 não são exercitados
pelo smoke.

## Arquivos

- `src/video.c` — código-fonte completo e original
  (~1.600 linhas).
- `video.bin` / `video.cas` / `video.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 14.989 bytes; BSS termina em
  `0x3B8D`, folga de pilha até `0x3FFF` nos 16 KB).
- `video-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (14.742 bytes; BSS até `0x3D6B`, **também cabe em 16 KB**).
- `video.map` / `video-basic.map` — símbolos do build (o smoke
  test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico
  (precisa do pacote Python `z80` e do Pillow p/ as prévias).
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

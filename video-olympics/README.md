# Video Olympics MC-1000

Porte homebrew inspirado na coletânea de Pong do lançamento do
Atari 2600 (Video Olympics), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva** (também na tela
de título).

Conjunto **MC 1000 Software** (conversões dos principais jogos
do Atari 2600). Reaproveita o motor dos portes anteriores
(Freeway/Ice Hockey MC-1000), que já funcionou no aparelho:
desenho incremental (sem piscada), leitura direta da matriz
pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x9A`:
  CSS=1, paleta **buff/ciano/magenta/laranja** — quadra buff,
  você ciano, IA magenta, linhas, rede, aros e bola laranja
  (bola com miolo magenta, para não sumir sobre as linhas).
- **Por quê CG6:** as formas deste jogo são simples (raquetes
  e bola) e não ganham nada com os 256 px do RG6/HGR; o que
  importa é distinguir num relance você, a IA, a bola e as
  marcações de cada modalidade, o que o RG6 (2 cores) não faz.
  Não houve dúvida real entre os modos, então não há versão
  RG6. **Custo declarado do CG6:** metade da resolução
  horizontal e raquetes mais grossas.
- **Desenho incremental:** a quadra é desenhada uma vez por
  modalidade/ponto; as raquetes e a bola têm save-under
  (captura/restauração do fundo em assembly), apagadas
  restaurando o fundo e redesenhadas na posição nova, com os
  passos de física antes de apagar (apagar e redesenhar ficam
  colados, sem a tela apagada durante o cálculo).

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
  `MC_SCOREA` (seus pontos) e `MC_SCOREB` (pontos da IA).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva — e, neste
  jogo, **também cabe nos 16 KB** (ver Arquivos).

## O jogo

Menu na tela de título com **cinco modalidades contra a IA**,
placar até **21 pontos** em todas (cesta de basquete vale 2,
então pode passar de 21 no ponto final). Em todas, a bola
**acelera a cada rebatida** e o **efeito depende do ponto de
contato na raquete** (centro = reto, ponta = ângulo forte),
somado ao movimento da raquete no contato. A **IA acelera**
com o placar da partida e com o nível: vencer uma partida
sobe o nível (IA mais rápida e com erro de mira menor), até o
nível 6. Quem sofre o ponto recebe o saque seguinte.

- **Tênis** — o Pong clássico: raquetes verticais, bola
  ricocheteia no teto/chao e ponto de quem fizer a bola passar
  da raquete adversária.
- **Hóquei** — paredes laterais com **boca de gol** no centro:
  fora da boca a bola ricocheteia na parede atrás da raquete;
  gol só pela boca, entre as traves coloridas.
- **Parede** (handebol/parede, adaptado) — sem IA em quadra:
  rebata contra a parede de tijolos à direita; cada acerto na
  parede vale **1 ponto** e acertar o **alvo laranja móvel**
  vale **2**; errar a bola dá ponto à parede. Corrida até 21
  contra a parede, com a bola acelerando a cada acerto.
- **Basquete** — bola com **gravidade** e raquetes que se
  movem **também para os lados** (cada um na sua metade):
  rebater por cima joga a bola para o alto, com o ângulo pelo
  ponto de contato; **cesta** é a bola caindo pela abertura do
  aro adversário (vale 2). Tabela e pontas do aro ricocheteiam;
  no chão a bola quica e o jogo segue.
- **Vôlei** — bola com **gravidade** por cima da **rede**
  central, raquetes 2D na sua metade; rebatida garante a
  travessia da rede e bola baixa ricocheteia nela. Ponto de
  quem fizer a bola cair no chão do lado adversário.

Som AY original: rebatida, parede/rede, aro, ponto, seleção no
menu, fanfarra de vitória e tema de derrota.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).
No menu, a navegação evita o Q justamente por essa ambiguidade:
**O/P ou os lados do joystick** escolhem a modalidade (A também
avança, I também volta) e **M/espaço ou fogo** começa — e é
quem começa que define teclado ou joystick.

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Menu: trocar modalidade | `O`/`P` (ou `A`/`I`) | esquerda/direita |
| Menu: começar | `M` ou espaço | botão de fogo (ou `9`) |
| Raquete sobe/desce | `Q` sobe, `A` desce | cima/baixo |
| Raquete para os lados (basquete/vôlei) | `O`/`P` | esquerda/direita |
| Fim de partida: voltar ao título | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
move para cima; no modo joystick, o mesmo ponto elétrico é o
"baixo" do joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`video-olympics.wav`** (fita em áudio,
carregamento de cerca de **2 min 15 s**).

1. Copie `video-olympics.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `video-olympics.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, escolha a modalidade com **`O`/`P`** (ou
   lados do joystick) e comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`.
- **Versão alternativa (BASIC):** `video-olympics-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e,
  no prompt `OK`, digite **`RUN`** — ela também cabe nos 16 KB.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Um jogador contra a IA** (o original é para 2–4 jogadores,
  com duplas e variantes de 4 raquetes): sem segundo jogador,
  sem duplas e sem as variantes de raquete grande/pequena nem
  os jogos de 4 jogadores da coletânea.
- **Cinco modalidades** (tênis, hóquei, parede, basquete e
  vôlei); a parede é adaptação declarada (corrida de pontos
  contra a parede com alvo móvel, sem o segundo jogador do
  handebol original) e o basquete/vôlei usam raquete 2D com
  gravidade em vez dos jogadores com salto do original.
- Placar fixo até **21** (sem escolha de duração/dificuldade
  inicial e sem vantagem de 2 no empate: 21 fecha, cesta pode
  fechar em 22). A dificuldade sobe vencendo partidas, em
  qualquer modalidade, e volta ao nível 1 ao religar.
- No basquete não há posse nem relógio: a bola quica no chão e
  o rally continua até alguém acertar a cesta; no vôlei não há
  limite de toques nem saque manual (o saque é automático).
- A IA decide a cada passo com velocidade limitada e erro de
  mira por ponto; o desenho é incremental e o dt compensa
  quadros lentos (até 3 passos por quadro), mas o ritmo final
  no aparelho só o teste confirma.
- A tela de título leva alguns segundos para desenhar (custo do
  desenho em C do sccz80, mesma faixa dos outros portes).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **49/49 verificações OK**:
vídeo CG6 CSS=1 (`0x9A`), página do modo de jogo inicializada,
vetor IM1 próprio, título/menu desenhados, menu ciclando por
O/P e pelos lados do joystick, partida nos dois modos de
entrada (raquete para cima/baixo no teclado e no joystick,
incluindo o baixo pelo bit Q) e as cinco modalidades —
tênis (rebatida, efeito pelo contato, IA rebatendo, ponto e
placar espelhado em `MC_SCOREA`), hóquei (parede lateral
ricocheteando sem gol, gol pela boca), parede (acerto
pontuando e ricocheteando, erro pontuando para a parede),
basquete (raquete 2D, rebatida para cima com gravidade, cesta
valendo 2) e vôlei (rebatida para a rede, rede ricocheteando,
ponto no chão) — cada uma encerrando aos 21, voltando ao
título e subindo a dificuldade até o máximo. `preview.png` e
`preview-title.png` saem do framebuffer CG6 desse teste e
foram conferidos visualmente (assim como as quadras das outras
modalidades, capturadas à parte).

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico.

## Arquivos

- `src/video-olympics.c` — código-fonte completo e original
  (~1.580 linhas).
- `video-olympics.bin` / `video-olympics.cas` /
  `video-olympics.wav` — principal (modo de jogo/TLOAD, origem
  `0x0100`, 13.902 bytes; BSS termina em `0x374E`, folga de
  pilha de ~2,2 KB até `0x3FFF` nos 16 KB — **cabe nos
  16 KB**).
- `video-olympics-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (13.655 bytes; BSS até `0x392C` — **também
  cabe nos 16 KB**).
- `video-olympics.map` / `video-olympics-basic.map` — símbolos
  do build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia do tênis e do
  título/menu, do framebuffer do smoke (CG6, ×4).

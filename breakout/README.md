# Breakout MC-1000

Porte homebrew do **Breakout clássico de 1978** (Atari 2600),
recriado do zero em C para o **CCE MC-1000** (z88dk, alvo
`+mc1000`). Código, desenhos e sons são originais — nenhum código
ou gráfico do cartucho original foi copiado.
Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor dos portes anteriores
(Freeway/Pitfall/Super Breakout MC-1000): desenho incremental
(sem piscada), leitura direta da matriz pelo AY-3-8910, IRQ
própria de 368 Hz só contando ticks, temporização compensada por
dt e modo de jogo inicializado.

**Diferença para o Super Breakout já no conjunto:** aqui não há
modos extras — nada de Progressivo, Duplo ou Cavidade. É o jogo
único de 1978: parede de 6 fileiras, **5 bolas**, **só duas
paredes por partida** e a pontuação original por cor. Os
arquivos chamam-se `breakout78.*` para não confundir com os
`breakout.*` do Super Breakout.

## Vídeo: modo CG6 do MC6847 (128×192, 4 cores)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6 e não RG6/HGR:** neste jogo a **cor da fileira
  é a regra** — os pontos são por cor e a bola acelera ao
  atingir as fileiras altas. O RG6 (256×192, 2 cores) apagaria a
  identidade das fileiras e o jogador não saberia quanto vale
  cada tijolo nem por que a bola acelerou. A resolução do CG6
  basta: tijolos de 5×6 em grade de 18 colunas, raquete de 20×4
  e bola de 3×3 leem bem em 128×192, e a física é em ponto fixo
  de 1/16 de pixel, então a trajetória não fica presa à grade.
  Não houve dúvida real entre os modos, por isso não há versão
  RG6 paralela.
- **Paleta:** fundo azul (a cor mais escura do conjunto CSS=0);
  fileiras em pares — **vermelho 7 pts, amarelo 4, verde 1**
  (o amarelo faz o papel do laranja do original, que a paleta
  CSS=0 não tem). Raquete amarela com filete vermelho, bola
  vermelha com miolo amarelo, paredes e teto verdes.
- **Desenho incremental:** a parede é desenhada uma vez; tijolo
  quebrado apaga só a sua célula; bola e raquete apagam só o
  retângulo anterior (a bola redesenha os tijolos que o seu
  retângulo tocava). Nada de apagar a tela a cada quadro.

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
  `MC_SCOREA` (pontos/10) e `MC_SCOREB` (recorde/10).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo — o clássico de 1978, sem modos extras

- **Parede de 6 fileiras × 18 tijolos (108)**, em pares de cor:
  vermelho **7 pts**, amarelo **4**, verde **1** — parede
  inteira vale 432 pontos.
- **Duas paredes por partida, e só.** Limpar a primeira traz a
  segunda (um degrau mais rápida, com as bolas que restarem);
  limpar a segunda **vence o jogo** — placar máximo **864**,
  como no original.
- **5 bolas por partida**, sem bola extra. Perder a bola
  restaura a raquete ao tamanho normal e zera as acelerações.
- **A bola acelera** em quatro gatilhos, um degrau cada, por
  bola: após **4 rebotes** na raquete, de novo após **12**, ao
  quebrar a primeira fileira **amarela** e ao quebrar a
  primeira **vermelha**.
- **Raquete encolhe:** quando a bola **toca o teto atrás da
  parede**, a raquete cai de 20 para 10 de largura até o saque
  seguinte.
- **Ângulo pelo contato:** o rebote na raquete sai em 9 zonas —
  no centro, quase reto; quanto mais perto da borda, mais
  aberto (até ~65°). É assim que se mira nos tijolos.
- Recorde guardado enquanto o programa estiver ligado.
- Som AY original: blip da raquete, tijolo com altura conforme
  a faixa (mais aguda nas fileiras de cima), parede/teto,
  lançamento subindo, encolhimento descendo, segunda parede/
  vitória e perda da bola com ruído.

## Controles

Quem começa o jogo escolhe o modo de entrada, porque a tecla
**Q é eletricamente o mesmo ponto do "baixo" do joystick 1**
(linha Y1 da matriz: sobe=I, desce=Q, esquerda=Y, direita=1,
fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Título: começar | `M` ou espaço | botão de fogo (ou `9`) |
| Mover a raquete | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Lançar a bola do saque | `M` ou espaço | botão de fogo (ou `9`) |
| Fim de jogo: voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida. Se o joystick de tela
do MAME4droid não responder mesmo começando pelo fogo, confira
nas configurações da máquina/DIP switches do MAME a opção
**"JOYSTICK A (P1) keyboard mapping" = On**: sem ela o joystick
1 não entra na matriz e nenhum código do jogo consegue ligá-la
de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`breakout78.wav`** (fita em áudio,
carregamento de cerca de **1 min 35 s**).

1. Copie `breakout78.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `breakout78.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. No título, comece com **`M`** (teclado) ou com o **fogo do
   joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `breakout78-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Um jogador só**; sem as variações de 2 jogadores, sem os
  jogos numerados do cartucho e sem as variantes de raquete
  larga/estreita e bola rápida/lenta das chaves de dificuldade
  — um único jogo, nos parâmetros acima.
- **Sem bola extra** e sem "catch" (segurar a bola na raquete):
  o saque é lançado com fogo/`M` e a bola não gruda depois.
- O amarelo substitui o laranja do original (a paleta CSS=0 do
  CG6 não tem laranja); a pontuação 7/4/1 e o teto de 864 são
  os do clássico.
- A segunda parede começa um degrau mais rápida que a primeira
  (escolha desta conversão); as acelerações por bola zeram a
  cada saque, como no original.
- Colisão bola×tijolo é por eixo (X depois Y): em quina exata,
  o rebote pode sair pelo eixo "errado" em vez do canto
  perfeito — comportamento de um passo, sem atravessar tijolo.
- A tela de título e a parede levam ~1 s para desenhar (custo do
  desenho em C do sdcc, mesma faixa dos outros portes); durante
  a partida o desenho é incremental.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **37/37 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida no teclado (5 bolas, 108
tijolos, saque, raquete nos dois sentidos, lançamento, rebote no
centro reto × borda aberto, velocidade subindo aos 4 rebotes,
teto encolhendo a raquete, tijolos vermelho/amarelo/verde
valendo 7/4/1 com aceleração nas fileiras altas, placar
espelhado, saque restaurando raquete e velocidade, perda das 5
bolas, fim de jogo e volta ao título), segunda parede ao limpar
a primeira (mais rápida) e vitória ao limpar a segunda, e
partida no joystick (lados e lançamento pelo fogo).
`preview.png` e `preview-title.png` saem do framebuffer CG6
desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho e leitura real do teclado/joystick no
**MAME4droid** — isso só o teste do Marcelo no celular confirma.
Se algo sair deslocado, com cor trocada ou sem responder ao
controle, uma foto da tela resolve o diagnóstico.

## Arquivos

- `src/breakout.c` — código-fonte completo e original
  (~1.250 linhas).
- `breakout78.bin` / `breakout78.cas` / `breakout78.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 9.666 bytes;
  BSS termina em `0x26C2`, folga de pilha até `0x3FFF` nos
  16 KB).
- `breakout78-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (9.419 bytes; BSS até `0x28A0`, **cabe nos 16 KB**).
- `breakout78.map` / `breakout78-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

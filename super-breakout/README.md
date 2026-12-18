# Super Breakout MC-1000

Porte homebrew inspirado no clássico de raquete, bola e parede
de tijolos (Super Breakout, Atari 2600, nº 19 do catálogo dos
100 principais), recriado do zero em C para o **CCE MC-1000**
(z88dk, alvo `+mc1000`). Código, desenhos e sons são originais —
nenhum código ou gráfico do cartucho original foi copiado.
Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor dos portes anteriores
(Freeway/Pitfall MC-1000, provados no aparelho): desenho
incremental (sem piscada), leitura direta da matriz pelo
AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (128×192, 4 cores)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6 e não RG6/HGR:** neste jogo a **cor da fileira
  é a regra** — os pontos são por cor. O RG6 (256×192, 2 cores)
  apagaria a identidade das fileiras e o jogador não saberia
  quanto vale cada tijolo. A resolução do CG6 basta: tijolos de
  7×6, raquete de 20×4 e bola de 3×3 leem bem em 128×192, e o
  ângulo de rebote é calculado em ponto fixo de 1/16 de pixel,
  então a trajetória não fica presa à grade de pixels.
- **Paleta:** fundo azul (a cor mais escura do conjunto CSS=0);
  fileiras em pares — **vermelho 7 pts, amarelo 5, verde 3** e
  a quarta faixa, de **1 pt, verde listrado de amarelo** (padrão
  de duas cores, para não gastar o azul do fundo nem repetir o
  verde sólido). Raquete amarela com filete vermelho, bola
  vermelha com miolo amarelo, paredes e teto verdes.
- **Desenho incremental:** a parede é desenhada uma vez; tijolo
  quebrado apaga só a sua célula; bola e raquete apagam só o
  retângulo anterior (a bola redesenha os tijolos que o seu
  retângulo tocava). Só a descida do modo Progressivo redesenha
  a área da parede, uma vez por descida. Nada de apagar a tela
  a cada quadro.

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

## O jogo — os quatro modos, selecionáveis no título

No título, **esquerda/direita escolhem o modo** (a lista mostra
os quatro, com a descrição do selecionado) e fogo/`M` começa.

- **Clássico:** parede de 8 fileiras × 14 tijolos (112) nas
  quatro faixas de cor. Quando a bola **atinge o teto, a
  raquete encolhe** de 20 para 10 de largura (volta ao tamanho
  no saque seguinte). Limpar a parede traz a próxima, um pouco
  mais rápida.
- **Progressivo:** a parede **desce uma fileira** a cada ~9 s
  (o intervalo encurta a cada descida, até ~4 s) e uma **fileira
  nova entra pelo topo**, com as cores em ciclo. Se a parede
  alcançar a linha da raquete, você perde a bola e a parede
  recomeça do alto. Não há "limpar a parede" neste modo.
- **Duplo:** **duas raquetes** empilhadas que se movem juntas e
  **duas bolas** em jogo ao mesmo tempo. Perder uma bola não
  perde vida — só quando as duas caem.
- **Cavidade:** a parede tem uma **cavidade no meio com duas
  bolas presas** quicando lá dentro. Ao **abrir caminho**
  (quebrar qualquer tijolo da borda da cavidade), as duas são
  liberadas e passam a valer como bolas em jogo (até 3 bolas
  simultâneas). A raquete também encolhe ao atingir o teto,
  como no clássico.
- **Ângulo pelo contato:** o rebote na raquete sai em 9 zonas —
  no centro, quase reto; quanto mais perto da borda, mais
  aberto (até ~65°). É assim que se mira nos tijolos.
- **Velocidade crescente:** a bola acelera após **4 rebotes** na
  raquete, de novo após **12**, e ao quebrar a primeira fileira
  **amarela ou vermelha**; cada parede nova também começa um
  pouco mais rápida. Os contadores zeram a cada saque.
- **Pontos por cor:** vermelho **7**, amarelo **5**, verde
  **3**, listrado **1** — parede inteira vale 448 pontos.
- **3 bolas por partida**, sem bola extra. Recorde guardado
  enquanto o programa estiver ligado.
- Som AY original: blip da raquete, tijolo com altura conforme
  a faixa (mais aguda nas fileiras de cima), parede/teto,
  lançamento subindo, encolhimento descendo, liberação da
  cavidade, nova parede e perda da bola com ruído.

## Controles

Quem começa o jogo escolhe o modo de entrada, porque a tecla
**Q é eletricamente o mesmo ponto do "baixo" do joystick 1**
(linha Y1 da matriz: sobe=I, desce=Q, esquerda=Y, direita=1,
fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Título: escolher o modo | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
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

Arquivo principal: **`breakout.wav`** (fita em áudio,
carregamento de cerca de **2 min 20 s**).

1. Copie `breakout.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `breakout.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. No título, escolha o modo com **`O`/`P`** e comece com **`M`**
   (teclado) ou com o **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `breakout-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Um jogador só**; sem as variações de 2 jogadores nem os
  jogos numerados do cartucho — os quatro modos são os do
  original, com os parâmetros acima.
- **Sem bola extra** e sem "catch" (segurar a bola na raquete):
  o saque é lançado com fogo/`M` e a bola não gruda depois.
- No **Progressivo**, a descida é por tempo (~9 s encurtando até
  ~4 s), não por rebotes; parede que alcança a raquete custa a
  bola e recomeça do alto.
- Na **Cavidade**, a primeira brecha na borda libera as **duas**
  bolas de uma vez; se a bola principal cair antes da brecha,
  as presas continuam lá para o saque seguinte. Depois de
  liberadas e perdidas, o restante da parede é jogado com uma
  bola só (a cavidade só se refaz na parede nova).
- No **Duplo**, as duas raquetes têm a mesma largura e não
  encolhem; a vida só cai quando as duas bolas caem.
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
368 Hz, e lê variáveis do `.map`. **36/36 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado com a lista de modos, partida
clássica no teclado (saque, raquete nos dois sentidos,
lançamento, rebote no centro reto × borda aberto, velocidade
subindo aos 4 rebotes, teto encolhendo a raquete, tijolo
vermelho valendo 7, placar espelhado, perda das 3 bolas, fim de
jogo e volta ao título), Progressivo descendo com fileira nova,
Duplo com 2 raquetes/2 bolas e perda de uma sem perder vida,
Cavidade liberando as bolas ao abrir caminho, e partida no
joystick (lados e lançamento pelo fogo). `preview.png` e
`preview-title.png` saem do framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho e leitura real do teclado/joystick no
**MAME4droid** — isso só o teste do Marcelo no celular confirma.
Se algo sair deslocado, com cor trocada ou sem responder ao
controle, uma foto da tela resolve o diagnóstico. Limpar a
parede inteira (nova parede) e a parede progressiva alcançando
a raquete não são exercitados pelo smoke.

## Arquivos

- `src/breakout.c` — código-fonte completo e original
  (~1.480 linhas).
- `breakout.bin` / `breakout.cas` / `breakout.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 13.828 bytes; BSS
  termina em `0x3704`, folga de pilha até `0x3FFF` nos 16 KB).
- `breakout-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (13.581 bytes; BSS até `0x38E2`).
- `breakout.map` / `breakout-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

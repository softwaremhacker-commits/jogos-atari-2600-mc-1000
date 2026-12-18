# JR. PAC-MAN MC-1000

Conversão homebrew inspirada no clássico labirinto com rolagem
(Jr. Pac-Man, Atari 2600, nº 33 do catálogo Top 100), recriada
do zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, labirintos, desenhos e sons são originais — nenhum
código ou gráfico do cartucho original foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva em
2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall, Ms. Pac-Man): modo de jogo do MC-1000, IRQ
própria de 368 Hz só contando ticks, leitura direta da matriz
pelo AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental sem apagar a tela, temporização compensada por dt
fracionário (passos proporcionais ao tempo real decorrido),
página de variáveis do modo de jogo reinicializada com placar
espelhado e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): neste jogo a cor é informação — o Jr. é amarelo, o
  energizante deixa os fantasmas **azuis** e comestíveis, o
  brinquedo é vermelho/azul e a pastilha maior tem miolo
  vermelho. Em 2 cores esse estado crítico se perderia. O RG6
  mostraria mais labirinto de uma vez, mas a **rolagem** já
  resolve a largura sem sacrificar a cor. **CSS=0** (verde,
  amarelo, azul, vermelho) foi escolhido deliberadamente: é o
  único conjunto com amarelo (Jr. e pastilhas) e azul
  (fantasmas assustados) ao mesmo tempo. O CSS=1 (buff, ciano,
  magenta, laranja) não tem nenhum dos dois.
- **Custos declarados do CG6:** só **16 das 28 casas** de
  largura do labirinto aparecem por vez, o fundo é verde (o
  CG6 não tem preto) e os 4 fantasmas são todos vermelhos,
  diferenciados pela forma — perseguidor liso, emboscador de
  lacinho, flanqueador de óculos, tímido de boquinha. As
  paredes são vermelhas no labirinto 1 e azuis no labirinto 2.
- **Rolagem horizontal:** a câmera segue o Jr. (centrado,
  presa às bordas do labirinto) em **passos de 4 pixels**: a
  faixa do labirinto rola 1 byte por linha em assembly
  (LDIR/LDDR) e só a casa que entra é redesenhada — desenho
  incremental, nada de apagar a tela a cada quadro. A casa é
  desenhada por rotina em assembly (`draw_tile`), a mais
  chamada do quadro.
- **Desenho incremental:** o labirinto visível é desenhado uma
  vez por fase/vida; durante o jogo só as entidades que se
  movem são apagadas (repintando as casas sob o sprite) e
  redesenhadas, mais a coluna que entra na rolagem.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100, pois o placar passa de
  255 dezenas).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Labirinto maior que a tela: 28×20 casas** (224×160 px,
  só 16 casas de largura visíveis), com **rolagem horizontal
  seguindo o Jr.** — a marca do jogo — e **sem túnel de fuga**:
  as bordas são parede. **2 labirintos originais** alternando
  por fase (fase ímpar = labirinto 1, paredes vermelhas, 205
  pastilhas + 4 energizantes; fase par = labirinto 2, paredes
  azuis, 213 pastilhas + 4 energizantes), casa dos fantasmas
  no centro com porta, sem becos sem saída. Pastilha vale 10
  pontos, energizante 50.
- **4 fantasmas com personalidades distintas**, saindo da casa
  em tempos diferentes (perseguidor já fora, emboscador sai
  já, flanqueador espera ~3 s, tímido ~7 s — menos a cada
  fase) e **alternando dispersão e perseguição** em ondas
  (7 s dispersão, 20 s perseguição, 7/20, 5/20, 5 e
  perseguição final), invertendo o sentido a cada troca:
  - **Perseguidor**: mira a casa do Jr.
  - **Emboscador**: mira 4 casas à frente do Jr.
  - **Flanqueador**: dobra o vetor do perseguidor até 2 casas
    à frente do Jr.
  - **Tímido**: persegue de longe, mas foge para o canto
    quando chega perto.
- **Energizante**: os fantasmas ficam **azuis** e comestíveis
  por tempo decrescente a cada fase (6 s, 5, 4, 3, 2, 1, 0,5
  e zero da fase 8 em diante), piscando em amarelo no fim, e
  valem **200/400/800/1600** em sequência no mesmo
  energizante. Comido, o fantasma vira **olhos** e volta para
  a casa, de onde sai de novo.
- **Brinquedo bônus** (balão na fase 1, bola da fase 2 em
  diante): sai pela porta da casa depois de 40 pastilhas
  comidas, **passeia pelo labirinto por ~20 s transformando
  as pastilhas por onde passa em pastilhas maiores** (amarelas
  de miolo vermelho, **50 pontos** cada) e some se não for
  comido; um novo brinquedo volta ~25 s depois de o anterior
  sumir ou ser comido, enquanto restarem pastilhas. Comer o
  brinquedo vale por fase: 100, 200, 300, 500, 700 e 1000 da
  fase 6 em diante.
- **3 vidas, vida extra aos 10.000 pontos**, velocidade dos
  fantasmas crescente a cada fase, recorde guardado enquanto o
  programa estiver ligado, telas de título (com a legenda dos
  fantasmas), "PRONTO!", morte, fase limpa e fim de jogo. A
  direção desejada fica guardada e é aplicada na próxima
  esquina, como no clássico; meia-volta é imediata.
- Som AY original: "waka" alternado ao comer pastilha, sirene
  de fundo no canal B (mais aguda com fantasmas azuis),
  energizante, fantasma comido, brinquedo, morte, vida extra
  e jingle do "PRONTO!"/fase limpa.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover o Jr. | `Q`/`A` cima/baixo, `O`/`P` lados (ou `I`/`Y`/`1`) | direções (ou `I`/`Y`/`1`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`jrpacman.wav`** (fita em áudio,
carregamento de cerca de **2 min 25 s**).

1. Copie `jrpacman.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione `jrpacman.wav`.
   (Só estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `jrpacman-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Arquivos

- `src/jrpacman.c` — código-fonte completo e original
  (~2.090 linhas, com o motor reaproveitado dos portes
  anteriores e a rolagem/desenho de casa em assembly).
- `jrpacman.bin` / `jrpacman.cas` / `jrpacman.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.193 bytes; BSS
  termina em `0x3C59`, folga de 935 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `jrpacman-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (14.946 bytes; BSS termina em `0x3E37`, também dentro
  dos 16 KB).
- `jrpacman.map` / `jrpacman-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH. Usa
  `-pragma-define:CRT_ENABLE_STDIO=0` (o jogo não usa stdio;
  economiza ~115 bytes e ajuda a caber nos 16 KB).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o jrpacman src/jrpacman.c
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o jrpacman-basic src/jrpacman.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e fim do BSS
  conferidos contra os 16 KB da máquina base (as duas cabem,
  com folga para a pilha).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **38/38 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (fase 1, 3 vidas, 209
  pastilhas), câmera centrada no Jr., dispersão inicial,
  perseguidor e emboscador fora da casa com flanqueador e
  tímido esperando e saindo depois em tempos diferentes, `P`
  movendo, comendo pastilhas e **rolando a câmera** para a
  direita com placar espelhado, `O` rolando a câmera de volta,
  `Q` subindo e `A` descendo, energizante deixando os
  fantasmas azuis, cadeia 200/400 com olhos voltando e saindo
  da casa de novo, **sem túnel** (Jr. para na parede da borda),
  brinquedo saindo da casa após 40 pastilhas, passeando e
  transformando pastilhas em maiores, pastilha maior valendo
  50, brinquedo comido por 100, vida extra aos 10.000, fase
  limpa avançando para a fase 2 no labirinto 2, morte com
  renascimento, e fogo começando no modo joystick com direita
  rolando a câmera e baixo (bit Q) funcionando.
  `preview.png` e `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de
  tela no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Labirinto de 28×20 casas** (o arcade é ainda maior) e só
  **2 labirintos** alternando; fundo verde e fantasmas todos
  vermelhos diferenciados pela forma — custos do CG6, ver
  seção de vídeo. A rolagem é em **passos de 4 pixels** (meia
  casa), não pixel a pixel: rolar a faixa inteira de 160
  linhas a cada pixel custava caro demais no quadro.
- Só **2 tipos de brinquedo** (balão e bola; o valor continua
  subindo por fase). O brinquedo **some no lugar** ao fim dos
  ~20 s de passeio, em vez de sair do labirinto, e nasce na
  porta da casa. Os tempos de saída da casa são por relógio
  (não por contador de pastilhas) e as ondas
  dispersão/perseguição recomeçam a cada vida.
- Sem a aceleração do perseguidor no fim da fase, sem
  intermissões, sem o desvio de mira do emboscador ao subir
  (o alvo é sempre 4 casas à frente) e sem o popup de pontos
  ao comer fantasma/brinquedo (o placar fica no HUD). A
  sirene não acelera com os olhos voltando. Um jogador só.
- A tela de título leva ~3 s para desenhar e cada "PRONTO!"
  redesenha o labirinto visível antes dos 2 s de espera —
  custo do desenho em C do sdcc, mesma faixa dos portes
  anteriores; durante a partida o desenho é incremental e o
  dt fracionário mantém a velocidade em tempo real.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: mais labirintos, mais tipos de
  brinquedo e ajuste fino de velocidade depois do primeiro
  teste real.

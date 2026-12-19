# CRYSTAL CASTLES MC-1000

Conversão homebrew inspirada no clássico dos castelos
isométricos (Crystal Castles, Atari 2600), recriada do zero em
C para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos e sons são originais — nenhum código ou gráfico do
original foi copiado. Conjunto **MC 1000 Software**, pedido de
Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!, Q*bert): modo de jogo do MC-1000, IRQ
própria de 368 Hz só contando ticks, leitura direta da matriz
pelo AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental sem apagar a tela, temporização compensada por dt
(com acumulador, para a velocidade não depender da taxa de
quadros), página de variáveis do modo de jogo reinicializada
com placar espelhado e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui, sem dúvida real** (e não o RG6/HGR
  de 256×192 em 2 cores): o jogo tem muitos elementos que só se
  distinguem de relance pela cor — gema amarela no piso verde,
  urso vermelho, comedor de gemas azul, esfera de cristal
  amarela/vermelha, abelhas amarelas, bruxa de vestido
  vermelho, pote de mel amarelo e chapéu mágico azul. Em 2
  cores gema, mel, abelhas e esfera virariam o mesmo padrão e o
  castelo perderia a leitura; a resolução maior não compensaria,
  porque a grade isométrica 7×6 cabe em CG6 com losangos de
  16 px. Por isso **não** há versão RG6 nem previews duplos
  neste título.
- **CSS=0** (verde, amarelo, azul, vermelho) foi escolhido
  deliberadamente: azul é o fundo, verde o piso dos castelos,
  amarelo as gemas e vermelho o urso e os perigos (faces
  esquerdas dos platôs também vermelhas, direitas azuis com
  listras verdes de sombra). O CSS=1 (buff, ciano, magenta,
  laranja) daria fundo magenta e tiraria o piso verde.
- O castelo é desenhado uma vez por fase, de trás para a
  frente. Dentro da fase, só as entidades são apagadas
  (save-under, na ordem inversa do desenho) e redesenhadas, e
  o topo de um losango só repinta quando a gema dele some —
  nada de apagar a tela toda a cada quadro.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo
  de jogo em `0x0100`–`0x01FF`.
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA`/`MC_SCOREB` (pontos/100 e recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não**
  são encadeados: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Castelos isométricos em grade 7×6**, com platôs de três
  alturas (borda azul, amarela e vermelha). O urso **Bentley**
  anda de casa em casa na diagonal da tela, subindo e descendo
  degraus de um nível por vez. **Pegue todas as gemas** (50
  pontos cada, uma em quase toda casa) para limpar o castelo:
  **bônus de 1000 pontos** e o próximo castelo começa.
- **Comedores de gemas** (azuis, de bocarra amarela) perseguem
  a gema mais perto e **comem as gemas** — gema comida some sem
  pontos, mas conta para esvaziar o castelo. Um no castelo 1,
  dois a partir do castelo 3.
- **Esfera de cristal** quica pelo castelo perseguindo o urso.
  Encostar em qualquer inimigo perde uma vida; renasce no
  início com os inimigos reposicionados e as gemas como
  estavam. Começa com **3 vidas**; **vida extra a cada 10000
  pontos** (até 5). Recorde guardado enquanto o programa
  estiver ligado; telas de título e fim de jogo.
- **Enxame de abelhas** (a partir do castelo 2) voa sobre o
  castelo atrás do urso. O **pote de mel** aparece de tempos em
  tempos: as abelhas largam o urso e vão para o mel — se
  chegarem, comem e ficam paradas nele por 5 segundos; se o
  urso pegar o mel antes, **+500 pontos**, mas as abelhas
  voltam a persegui-lo.
- **Chapéu mágico**: aparece alternando com o mel e dá
  **invencibilidade por 8 segundos** (barra amarela na faixa
  inferior, chapéu na cabeça do urso). Encostando nos inimigos
  nesse tempo, derrota: comedor e esfera **500**, abelhas
  **1000**, bruxa **2000** (renascem depois de um tempo).
- **Bruxa Berthilda** (a partir do castelo 3) chega voando
  depois de ~20 segundos de castelo e persegue o urso; com o
  chapéu é o alvo mais valioso.
- **Elevadores e túneis**: o losango amarelo com seta é o
  elevador, ligando o piso baixo a um platô alto sem escada; o
  losango azul com boca amarela é o túnel, ligando duas áreas
  separadas (inclusive através do rio de vazio dos castelos 3
  e 4). Pisar neles teleporta para a outra ponta, com uma
  pausa de segurança para não voltar na hora. Só o urso usa;
  abelhas e bruxa voam por cima do vazio.
- **Quatro castelos em ciclo** (o 1 é aberto, o 2 tem elevador
  e túnel, o 3 é cortado por um rio com túnel, o 4 junta tudo),
  com dificuldade crescente: mais inimigos entram nos castelos
  2 e 3, e a cada volta do ciclo todos ficam mais rápidos.
- Som AY original: gema, mel, chapéu, morte, inimigo
  derrotado, elevador/túnel, chegada da bruxa, castelo limpo e
  vida extra.

## Controles

Andar é **sempre na diagonal da tela** (grade isométrica),
então o comando é a **combinação de duas direções cardinais** —
é o mapeamento jogável escolhido e declarado na tela de título
e na faixa inferior do jogo. Segurar a diagonal continua
andando; trocar a diagonal muda o rumo ao pousar na casa.

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Andar | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Cima-esquerda | `Q`+`O` | cima+esquerda |
| Cima-direita | `Q`+`P` | cima+direita |
| Baixo-esquerda | `A`+`O` | baixo+esquerda |
| Baixo-direita | `A`+`P` | baixo+direita |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
é "cima"; no modo joystick, o mesmo ponto elétrico é o
"baixo". O fogo não tem função durante a partida.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`crystal.wav`** (fita em áudio; o jogo tem
~15,5 KB, então o carregamento leva alguns minutos).

1. Copie `crystal.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione `crystal.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `crystal-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para um MC-1000 real, recompilar sem esse flag.

## Arquivos

- `src/crystal.c` — código-fonte completo e original (~1930
  linhas, com o motor reaproveitado dos portes anteriores).
- `crystal.bin` / `crystal.cas` / `crystal.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, **15.506 bytes**; BSS
  termina em `0x3D92`, folga de 621 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `crystal-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.259 bytes; BSS até `0x3F70`, folga de 143 bytes —
  **a reserva também cabe nos 16 KB**).
- `crystal.map` / `crystal-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o crystal src/crystal.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o crystal-basic src/crystal.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e BSS
  conferidos contra os 16 KB da máquina base (principal e
  reserva cabem).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **36/36 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (castelo 1, 3 vidas,
  37 gemas), as quatro diagonais do teclado andando e pegando
  gemas (+50), placar espelhado em `MC_SCOREA`, comedor e
  esfera ativos, comedor comendo gemas sem pontos, mel
  coletado (+500), abelhas comendo o mel e parando nele,
  chapéu dando invencibilidade e derrotando a bruxa (+2000),
  última gema completando o castelo (+1000) e avançando ao
  castelo 2, elevador subindo ao platô e trazendo de volta,
  túnel levando à outra ponta, esfera encostando matando e
  renascendo no início, fogo começando no modo joystick com as
  quatro diagonais do joystick, fim de jogo e volta ao título.
  `preview.png` e `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de
  tela no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Andar de casa em casa** na grade 7×6, com passo suave
  entre casas — não é o movimento contínuo de trackball do
  original, e os castelos são quatro desenhos próprios em
  ciclo, não os nove do arcade.
- **Colisão por proximidade na tela** (encostar de verdade),
  não só na mesma casa: cruzar com um inimigo no meio do passo
  também conta, para os dois lados (morte e derrota com
  chapéu).
- A perseguição dos inimigos é **gulosa pelo eixo maior** (com
  um acaso ocasional para destravar), sem busca de caminho:
  atrás de um rio ou platô eles podem demorar a achar a volta.
  Abelhas e bruxa voam sobre o vazio; comedores e esfera só
  andam no piso e sobem degraus de um nível, como o urso.
- **Gema comida pelo comedor conta para esvaziar o castelo**
  (sem pontos): o castelo termina quando não sobra gema,
  tenha sido o urso ou os comedores a pegá-las.
- **Um item por vez** na tela (mel e chapéu alternam, cada um
  dura ~20 s se ninguém pegar); elevador e túnel são
  **teleporte instantâneo** só para o urso, sem animação de
  subida nem uso pelos inimigos de chão.
- A bruxa só entra a partir do castelo 3 (e ~20 s depois do
  início dele), as abelhas a partir do castelo 2 e o segundo
  comedor a partir do castelo 3; sem segundo jogador. O placar
  trava em 60.000 (limite de 16 bits com folga).
- Os sprites são simétricos e **não espelham** ao virar de
  lado (o motor de desenho foi enxugado para caber nos 16 KB
  junto com a reserva).
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade dos
  inimigos e do tempo do chapéu depois do primeiro teste real,
  e mais castelos se couberem nos 16 KB.

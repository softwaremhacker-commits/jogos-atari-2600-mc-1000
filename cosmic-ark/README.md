# COSMIC ARK MC-1000

Conversão homebrew inspirada no clássico das duas fases
alternadas (Cosmic Ark, Atari 2600, nº 36 do catálogo Top 100),
recriada do zero em C para o **CCE MC-1000** (z88dk, alvo
`+mc1000`). Código, desenhos e sons são originais — nenhum
código ou gráfico do cartucho original foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva em
2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo
AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental sem apagar a tela, temporização compensada por dt,
página de variáveis do modo de jogo reinicializada com placar
espelhado e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): as duas fases pedem cor para distinguir de relance
  a arca e o módulo (amarelo/verde), os meteoros e as torres
  (vermelhos), as criaturas (verde/amarelo), o feixe trator
  (amarelo/verde) e o espaço/céu (azul). **CSS=0** (verde,
  amarelo, azul, vermelho) foi escolhido deliberadamente: azul
  é o espaço e o céu do planeta, verde é o chão e o casco,
  amarelo são a cúpula, o feixe e os núcleos dos meteoros,
  vermelho são os perigos. O RG6 daria o dobro de resolução
  horizontal, mas só 2 cores: arca, meteoro, criatura e torre
  virariam silhuetas da mesma cor, e a resolução extra não é
  necessária — a arca é fixa no centro e os alvos são grandes.
  Não houve dúvida real entre os modos, portanto só a versão
  CG6 foi gerada.
- Desenho **incremental**: a cena (estrelas, chão, torres) é
  pintada uma vez por fase, na transição. Dentro da fase, só as
  caixas das entidades que se movem são apagadas com retângulos
  rápidos na cor do fundo e redesenhadas; no planeta, chão e
  torres são redesenhados a cada quadro para restaurar o que o
  apagar do feixe/módulo/criaturas cobriu. Nada de apagar a
  tela toda a cada quadro.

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

Duas fases alternadas, como no original. Completar o par
(espaço + planeta) avança o **sistema**, com meteoros e torres
mais rápidos e cota de meteoros maior. Começa com **3 vidas** e
**energia 100** (escudo da arca / casco do módulo, a mesma
barra nas duas fases); vida extra a cada 10.000 pontos
(máximo 5). Recorde guardado enquanto o programa estiver
ligado; telas de título e fim de jogo.

### Fase 1 — defesa da arca no espaço

- A **arca fica fixa no centro** da tela, cercada pelo anel do
  escudo (verde/amarelo/vermelho conforme a energia). As
  direções miram em **8 direções** (o ponto vermelho mostra a
  mira) e o fogo atira nessa direção (até 4 tiros em voo).
- **Meteoros vêm de todos os lados** (até 6 ao mesmo tempo),
  mirando a arca com desvio aleatório. Destruir um meteoro vale
  **100 pontos**; cumprir a cota do sistema (10 no sistema 1,
  +2 por sistema, teto 20) fecha a fase e leva ao planeta,
  com +30 de energia.
- Meteoro que bate no escudo drena **16 de energia** e some;
  a energia **regenera** sozinha (+1 a cada ~1/3 s) depois de
  ~3 s sem impacto. Energia zerada perde uma vida e repete a
  fase com energia cheia.

### Fase 2 — resgate no planeta

- O **módulo de resgate** voa nas 4 direções sobre a superfície
  e o fogo liga o **feixe trator**: segurar o fogo sobre uma
  criatura a iça até o módulo (**500 pontos** cada). São
  **duas criaturas por planeta**, correndo de um lado para o
  outro no chão; se o feixe desligar ou desalinhar no meio da
  subida, a criatura cai de volta e volta a correr.
- **Duas torres**, uma em cada ponta, atiram no módulo mirando
  a posição dele (tiro que acerta drena **20 de energia**, com
  regeneração mais lenta que no espaço). Defender-se é desviar
  — ou segurar o feixe sobre uma torre por ~1 s para
  **desativá-la por ~8 s** (**100 pontos**); ela volta sozinha.
- Resgatar as duas criaturas completa o sistema: **+250
  pontos**, +30 de energia e volta à fase do espaço, mais
  rápida. Perder uma vida no planeta repete a fase mantendo as
  criaturas já resgatadas.

Som AY original: tiro, explosão do meteoro, impacto no escudo,
resgate, tiro e desativação da torre, zumbido do feixe,
fanfarra de fase e morte.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Espaço: mirar (8 direções) | `O`/`P` lados, `Q` cima, `A` baixo (combine p/ diagonal) | direções do joystick |
| Espaço: atirar | `M` ou espaço | botão de fogo |
| Planeta: voar | `O`/`P`/`Q`/`A` | direções do joystick |
| Planeta: feixe trator (segurar) | `M` ou espaço | botão de fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
é cima; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`cosmic.wav`** (fita em áudio; o jogo tem
quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `cosmic.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `cosmic.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `cosmic-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/cosmic.c` — código-fonte completo e original (~1600
  linhas, com o motor reaproveitado dos portes anteriores).
- `cosmic.bin` / `cosmic.cas` / `cosmic.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.578 bytes; BSS
  termina em `0x3DDA`, folga de 550 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `cosmic-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.331 bytes; BSS termina em `0x3FB8`, folga de 72 bytes).
- `cosmic.map` / `cosmic-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo (fase do
  espaço) e do título capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o cosmic src/cosmic.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o cosmic-basic src/cosmic.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **29/29 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (espaço, 3 vidas,
  energia 100, cota 10), tiro para cima destruindo o primeiro
  meteoro e pontuando, placar espelhado em `MC_SCOREA`, mira
  diagonal `P+Q` e para baixo com `A`, meteoro drenando o
  escudo sem atirar, cota cumprida levando ao planeta, planeta
  desenhado (chão/torres), energia regenerando, módulo voando
  com `P`, feixe içando e resgatando a criatura (+500), torres
  atirando, feixe desativando a torre, segunda criatura
  avançando para o sistema 2 e voltando ao espaço, fogo
  começando no modo joystick com mira direita/baixo e tiro, e
  energia zerada com 1 vida encerrando o jogo.
  `preview.png` e `preview-title.png` saíram daí (a prévia do
  jogo guarda o melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- A fase do espaço fecha por **cota de meteoros destruídos**
  (10 + 2/sistema), não por tempo de chuva de meteoros como no
  original; deixar meteoros baterem no escudo não avança a fase.
- O feixe também desativa torres (no original ele só resgata);
  é a defesa ativa do módulo aqui, além de desviar dos tiros.
- As criaturas são duas por planeta, sempre as mesmas duas
  cores, e correm só entre as torres; não há espécies diferentes
  por sistema nem criatura que foge do feixe.
- A energia é uma barra só para escudo e módulo, com
  regeneração nas duas fases; no original o escudo e o módulo
  têm comportamentos próprios.
- Apagar entidades usa retângulos na cor do fundo: estrelas sob
  meteoros/tiros/feixe são comidas e só voltam na próxima cena
  (transição de fase).
- Sem a música de abertura e sem os sons do original; os
  efeitos são originais e simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: espécies de criatura por sistema,
  chuva de meteoros por tempo como alternativa à cota e ajuste
  fino de velocidades depois do primeiro teste real.

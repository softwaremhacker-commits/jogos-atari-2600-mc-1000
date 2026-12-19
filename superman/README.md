# Superman MC-1000

Porte homebrew inspirado no clássico de missão na cidade
(Superman, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, cidade,
desenhos e sons são originais — nenhum código, gráfico ou
arte do cartucho original nem da DC foi copiado.

**Versão 1** — reaproveita o motor do Adventure MC-1000
publicado (que veio do Freeway v2, do HERO e do River Raid,
que já funcionaram no aparelho): leitura direta da matriz
pelo AY, IRQ própria, modo de jogo inicializado e desenho
incremental (sem piscada).

Crédito: **Marcelo Coelho Silva**.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU
  à VRAM, como no Freeway v2 testado no aparelho).
- **CG6 sem dúvida real contra RG6/HGR** (256×192, 2 cores):
  aqui **a cor é a leitura do jogo** — uniforme **azul**, capa
  **vermelha**, cinto **amarelo**, kriptonita **verde**, rio
  **azul**, cabine telefônica **vermelha** e Lex de **verde**.
  Em 2 cores o herói, a kriptonita e o rio se confundiriam e
  a cidade viraria silhueta. O CSS=0 (verde, amarelo, azul,
  vermelho) é exatamente a paleta que a cena pede; o CSS=1
  (buff, ciano, magenta, laranja) não tem azul nem vermelho
  verdadeiros. A resolução menor não prejudica: as telas são
  quarteirões grandes e legíveis, com ruas em cruz.
- Tela: painel superior (relógio da missão, pontos, bandidos
  presos, peças da ponte, nome da tela e forma atual —
  CLARK, SUPERMAN ou SEM PODER) e a tela da cidade embaixo.
- **Desenho incremental**: apaga só a caixa das entidades
  restaurando o fundo (com poda pelo recorte, para o quadro
  não pesar) e redesenha herói, bandidos, Lois, kriptonita e
  peças; a troca de tela redesenha a cena. O relógio redesenha
  só a própria faixa a cada segundo — a tela inteira nunca é
  apagada por quadro.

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
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Lex Luthor explodiu a ponte e soltou a gangue pela cidade.
Você começa como **Clark Kent** no Planeta Diário. A missão,
com o **relógio contando** no painel:

1. **Troque de roupa na cabine telefônica** vermelha do
   Planeta Diário (fogo encostado nela) para virar Superman.
   Como Clark você anda pelas ruas e os prédios barram;
   como Superman você **voa por cima de tudo**, mais rápido.
2. **Capture Lex e os 5 bandidos** encostando neles voando
   (um por vez — eles fogem de você; Lex é mais rápido) e
   **leve cada um à cadeia**: entrar na frente da cadeia com
   o bandido entrega automaticamente, ele aparece na cela e
   vale 100 pontos. Fogo no meio do caminho solta o bandido,
   que volta a fugir.
3. **Reconstrua a ponte**: pegue as **3 peças** espalhadas
   pela cidade (uma por vez) e leve cada uma à tela da ponte;
   a peça se instala no vão do tabuleiro e vale 150 pontos.
   Com a ponte quebrada o rio barra quem anda; reconstruída,
   até o Clark atravessa pelo tabuleiro.
4. Cuidado com a **kriptonita**: duas pedras verdes flutuam
   pela cidade e encostar nelas como Superman **tira os
   poderes** — você anda devagar, não voa, não captura nem
   carrega nada (o que carregava cai) e nem a cabine resolve.
   A cura é o **beijo da Lois**, que passeia pela cidade:
   encostar nela sem poderes restaura tudo (50 pontos, com
   uma folga para fugir da pedra). Como Clark a kriptonita
   não faz nada.
5. Cumpridas as tarefas (6 presos e ponte pronta, o painel
   avisa **VOLTE AO PLANETA!**), volte à cabine, **vire Clark
   de novo** e a missão encerra, com bônus pelo tempo
   (600 menos os segundos gastos, no mínimo zero). A cada
   vitória o **nível sobe** e os bandidos ficam mais rápidos,
   com a cidade de volta ao estado inicial.

A cidade são **12 telas ligadas em grade 4×3**, sem volta
pelas bordas:

```
PLANETA   CENTRO*   PONTE     LESTE
OESTE*    PARQUE    CADEIA    PORTO
SUL       METRO SUL* PRAÇA    ESCONDERIJO
```

Quem anda troca de tela pelas ruas (cruz no meio de cada
tela); quem voa troca por qualquer borda. As telas com `*`
têm **boca de metrô**: fogo sobre a escadaria leva à próxima
estação do ciclo Centro → Oeste → Metrô Sul → Centro, como
atalho — funciona como Clark, como Superman (mesmo
carregando bandido ou peça) e até sem poderes.

Não há vidas nem fim de jogo por derrota: o desafio é o
**tempo da missão**, como no original. Som AY original:
transformação, captura, entrega na cadeia, peça instalada,
kriptonita, beijo, metrô e fanfarra da missão cumprida.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover/voar | `Q` sobe, `A` desce, `O`/`P` lados (ou `I`/`Y`/`1`) | direções (ou `I`/`Y`/`1`) |
| Ação (cabine, metrô, soltar) | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Diagonal funciona nos dois modos. Não misture os modos no meio
da partida: no modo teclado o "baixo" do joystick é o `Q`
(subir), e no modo joystick o `Q` desce.

A prioridade do fogo é pelo lugar: encostado na **cabine** ele
troca de roupa (de mãos vazias e com poderes); sobre a **boca
do metrô** ele viaja; em qualquer outro lugar ele **solta** o
que estiver carregando. Capturar, pegar peça, entregar na
cadeia, instalar peça, kriptonita e beijo são por encostar.

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`superman.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `superman.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `superman.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta — é esperado, não é falha.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `superman-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e,
  no prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME, `.wav`.

## Arquivos

- `src/superman.c` — código-fonte completo e original
  (1.550 linhas).
- `superman.bin` / `superman.cas` / `superman.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.499 bytes;
  BSS termina em `0x3D8B`, folga de pilha até `0x3FFF` nos
  16 KB).
- `superman-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.252 bytes; BSS termina em `0x3F69`,
  **cabe nos 16 KB** com folga de pilha curta, como a reserva
  do Adventure).
- `superman.map` / `superman-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`). Usa
  `-pragma-define:CRT_ENABLE_STDIO=0` (o jogo não usa stdio;
  sem isso o binário não cabe nos 16 KB).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste (na prévia do jogo, herói,
  bandidos, Lois, peça e kriptonita foram plantados no parque
  pelo teste para aparecerem na foto).

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o superman src/superman.c
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o superman-basic src/superman.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e fim do BSS
  conferidos contra os 16 KB nas duas.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **43/43 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado como Clark no Planeta,
  cidade desenhada, `P`/`O`/`Q`/`A` movendo nos 4 sentidos,
  prédio barrando o Clark, cabine transformando, voo por cima
  do prédio e troca de tela de verdade, relógio contando,
  captura de bandido plantado, fogo soltando e recapturando,
  entrega na cadeia pontuando, peça plantada pega e instalada
  na ponte, kriptonita plantada tirando os poderes e derrubando
  a peça, sem poderes não capturando, beijo da Lois restaurando,
  metrô Centro → Oeste → Metrô Sul, rio barrando o Clark com a
  ponte quebrada e travessia pelo tabuleiro reconstruído,
  missão cumprida como Clark no Planeta subindo o nível e
  recomeçando, fogo começando no modo joystick com as
  4 direções. `preview.png` e `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e flicker no aparelho, teclado e
  joystick de tela no MAME4droid de verdade, e a missão
  completa jogada do início ao fim sem plantar entidades
  (foi conferida por trechos) — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações e próximos passos

- **Cidade de 12 telas em grade**, sem a volta pelas bordas
  nem os interiores do original; Planeta, cadeia, ponte e
  estações são telas da grade, não salas separadas.
- Bandidos e Lois **trocam de tela por salto** de tempos em
  tempos (aparecem na rua da tela vizinha), sem atravessar a
  borda andando; eles evitam Planeta, cadeia e ponte para
  ninguém ficar preso onde o herói não alcança. A kriptonita
  flutua dentro da própria tela, sem trocar de tela.
- **Sem helicóptero, sem satélites e sem vidas**: a kriptonita
  são duas pedras flutuantes e o desafio é só o relógio, sem
  derrota — como a missão cronometrada do original, mas sem
  limite que encerre a partida.
- Entrega na cadeia e instalação da peça são **automáticas**
  ao chegar ao lugar (sem precisar apertar fogo), e o metrô é
  um ciclo fixo de 3 estações, sem escolha de destino.
- Quadro em torno de **10–12 fps** com compensação por `dt`
  (velocidade e relógio não dependem do quadro), menos suave
  que os 60 fps do original; o desenho incremental evita a
  piscada, mas entidades rápidas podem deixar rastro de um
  quadro em telas cheias.
- Placar limitado a 30000 pontos (int de 16 bits); o bônus de
  tempo zera depois de 10 minutos de missão.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade dos
  bandidos e do voo depois do primeiro teste real, e a
  kriptonita trocando de tela se sobrar espaço.

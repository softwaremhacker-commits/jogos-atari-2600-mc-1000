# Haunted House MC-1000

Porte homebrew inspirado no clássico da mansão escura (Haunted
House, Atari 2600), recriado do zero em C para o **CCE MC-1000**
(z88dk, alvo `+mc1000`). Código, mansão, desenhos e sons são
originais — nenhum código, gráfico ou mapa do cartucho original
foi copiado.

**Versão 1** — reaproveita o motor do Adventure MC-1000, do
Freeway MC-1000 v2, do HERO MC-1000 e do River Raid MC-1000, que
já funcionaram no aparelho: leitura direta da matriz pelo AY,
IRQ própria, modo de jogo inicializado e desenho incremental
(sem piscada).

Crédito: **Marcelo Coelho Silva**.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU
  à VRAM, como no Freeway v2 testado no aparelho).
- **CSS=0** (verde, amarelo, azul, vermelho) é deliberado,
  porque aqui **a cor é a mecânica do escuro**: **azul** é a
  escuridão da mansão, **verde** é o chão revelado pela luz do
  fósforo, **vermelho** são paredes, móveis e a aranha, e
  **amarelo** são os olhos do herói no escuro, a chama, as
  chaves, o cetro, as peças da urna e o fantasma (o morcego é
  azul, visível sobre o chão verde). O CSS=1 (buff, ciano,
  magenta, laranja) não tem um azul escuro para a noite nem
  vermelho verdadeiro para o perigo.
- **RG6/HGR (256×192, 2 cores) foi descartado sem gerar
  variante**: com duas cores não há como separar escuridão,
  luz do fósforo, monstros e objetos — que é o coração do
  jogo. A resolução maior não compensaria perder a cor.
- Tela: painel superior (vidas/sustos, peças da urna, andar,
  nível, objeto carregado e estado da luz) e a sala embaixo.
- **Desenho incremental**: apaga só a caixa das entidades com a
  escuridão e repinta o **disco de luz** do fósforo (em faixas
  de 3 linhas, por uma rotina em assembly, `disc_fill`); a
  troca de sala redesenha a cena. A tela inteira nunca é
  apagada por quadro. Ritmo medido no emulador Z80 do smoke
  test: ~21 fps no escuro e ~10 fps com o fósforo aceso, com
  compensação por `dt` (a velocidade do herói e dos monstros
  não depende do ritmo).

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

Você explora uma mansão de **4 andares × 4 salas** (16 salas),
ligadas por portas leste/oeste e por **escadas** em colunas
alternadas (do térreo sobe-se na 2ª sala, do 2º andar na 4ª e
do 3º na 1ª). No escuro, **só os olhos do herói aparecem** — e
os monstros, que brilham. Objetivo: encontrar as **3 peças da
urna**, depositá-las na sala da **porta da frente** (térreo,
1ª sala) e **sair pela porta da frente**.

- **Fósforo**: o **fogo acende um fósforo** que revela um disco
  ao redor do herói por instantes (paredes, portas, móveis e
  objetos só aparecem na luz). Fósforos são ilimitados, mas
  cada um dura pouco — e nos níveis altos uma rajada de vento
  pode apagá-lo.
- **Um objeto por vez.** Encostar num objeto pega; encostar em
  outro **troca** (o carregado fica no chão). São 6 objetos:
  **2 chaves**, o **cetro** e as **3 peças da urna**, em
  lugares fixos.
- **Chaves destrancam portas trancadas**: encoste na porta
  carregando uma chave e ela abre (e fica aberta; a chave não
  é consumida). Quais portas estão trancadas depende do nível.
- **Cetro**: carregando-o, morcego, aranha e fantasma **fogem**
  de você e são repelidos ao encostar — sem susto.
- **Monstros**: o **morcego** (errático), a **aranha** (lenta)
  e o **fantasma** (rápido) perseguem você na mesma sala e
  vagam pela mansão entre salas, em geral rumo ao seu andar e
  coluna. Encostar num deles sem o cetro é um **susto**: perde
  1 das **9 vidas**, solta o objeto onde estava, o fósforo
  apaga e você renasce na entrada, piscando invulnerável por
  instantes. Eles atravessam móveis e portas trancadas, mas
  **não entram na sala da entrada**.
- **Depósito automático**: entrar na sala da entrada carregando
  uma peça da urna deposita a peça (100 pontos). Com as 3, a
  porta da frente se abre; sair por ela vence (500 pontos +
  20 por vida restante). Destrancar porta vale 25.
- **Níveis de dificuldade 1 a 5**, escolhidos na tela de título
  com `O`/`P` (começa no 2; vencer sobe o nível):
  - **1**: luz fraca permanente ao redor do herói, nenhuma
    porta trancada, monstros mais lentos.
  - **2**: escuro total, fósforo de ~6 s, 2 portas trancadas.
  - **3**: mais uma porta trancada, fósforo mais curto e
    rajadas de vento que podem apagá-lo.
  - **4**: mais uma porta trancada (4 no total), fósforo ainda
    mais curto.
  - **5**: fósforo bem curto e monstros mais rápidos.
- Som AY original: fósforo chiando, pegar/trocar objeto,
  destrancar, sininho do depósito, cetro repelindo, grito do
  susto com ruído e fanfarra da vitória.

Roteiro de uma vitória possível no nível 2: chave na 2ª sala do
térreo → escada ao 2º andar → destranca a porta da 2ª sala →
cetro na 3ª sala e escada na 4ª → peça da urna no 3º andar,
4ª sala → volta depositando na entrada → 2ª chave no 3º andar,
1ª sala → escada ao 4º andar → peça na 4ª sala → peça do
térreo, 4ª sala → porta da frente. (Os monstros podem obrigar
a desvios e trocas pelo caminho.)

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover | `Q` sobe, `A` desce, `O`/`P` lados (ou `I`/`Y`/`1`) | direções (ou `I`/`Y`/`1`) |
| Acender fósforo | `M` ou espaço | botão de fogo (ou `9`) |
| Título: nível | `O` desce, `P` sobe | esquerda/direita |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Diagonal funciona nos dois modos. Não misture os modos no meio
da partida: no modo teclado o "baixo" do joystick é o `Q`
(subir), e no modo joystick o `Q` desce.

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`haunted-house.wav`** (fita em áudio,
carregamento de cerca de **2 min 26 s**).

1. Copie `haunted-house.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `haunted-house.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta — é esperado, não é falha.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, ajuste o nível com **`O`/`P`** se quiser e
   comece com **`M`** (teclado) ou com o **fogo do joystick**
   (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `haunted-house-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e,
  no prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME, `.wav`.

## Arquivos

- `src/haunted-house.c` — código-fonte completo e original
  (1.736 linhas).
- `haunted-house.bin` / `haunted-house.cas` /
  `haunted-house.wav` — principal (modo de jogo/TLOAD, origem
  `0x0100`, 15.131 bytes; BSS termina em `0x3C1B`, folga de
  pilha até `0x3FFF` nos 16 KB).
- `haunted-house-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (14.884 bytes; BSS termina em `0x3DF9`,
  também cabe nos 16 KB).
- `haunted-house.map` / `haunted-house-basic.map` — símbolos do
  build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`). Usa
  `-pragma-define:CRT_ENABLE_STDIO=0` (o jogo não usa stdio;
  sem isso o binário não cabe nos 16 KB).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste (na prévia do jogo, os três
  monstros e uma chave foram plantados na sala da entrada pelo
  teste para aparecerem na foto, com o fósforo aceso).

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o haunted-house src/haunted-house.c
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o haunted-house-basic src/haunted-house.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e fim do BSS
  conferidos contra os 16 KB nas duas (as duas cabem, inclusive
  a reserva BASIC).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **42/42 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `O`/`P` mudando o nível no título, `M` começando no
  modo teclado com 9 sustos, escuro total (tela azul, só
  olhos/HUD), `P`/`O`/`Q`/`A` movendo nos 4 sentidos, porta da
  frente barrando sem as 3 peças, fogo acendendo o fósforo e
  revelando a sala, escuro voltando quando ele apaga, peça da
  urna plantada sendo pega e depositada na entrada, troca de
  objeto (um por vez), porta trancada barrando sem chave e
  chave destrancando e passando, escada norte subindo e sul
  descendo de andar, fantasma plantado assustando (perde 1 dos
  9 e renasce na entrada), cetro plantado repelindo o fantasma
  sem perder susto, urna completa saindo pela porta da frente e
  vencendo com o nível subindo e a nova partida zerada, fogo
  começando no modo joystick com as 4 direções e acendendo
  fósforo, e nível 1 com luz fraca permanente sem fósforo.
  `preview.png` e `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e flicker no aparelho, teclado e
  joystick de tela no MAME4droid de verdade, e a partida
  completa de vitória jogada do início ao fim sem plantar
  objetos (o roteiro foi conferido por trechos) — é o teste do
  Marcelo. Se algo parecer errado, uma foto da tela ajuda a
  diagnosticar.

## Limitações e próximos passos

- **Mansão de 16 salas retangulares** (4×4) com móveis em bloco,
  no lugar do desenho de salas do original; objetos em lugares
  fixos em todos os níveis (o que muda é escuro, fósforo, portas
  trancadas e velocidade dos monstros).
- **5 níveis** no lugar das 9 variações do original; no nível 1
  há luz fraca permanente em vez de salas claras separadas.
- Monstros **brilham no escuro** (sempre visíveis, para o jogo
  ser justo sem fósforo), atravessam móveis e portas trancadas
  e não entram na sala da entrada.
- Portas destrancadas **ficam abertas**, a chave **não é
  consumida** (há 2 chaves, qualquer uma abre qualquer porta),
  o depósito das peças é **automático** ao entrar na sala da
  entrada e a troca de objeto é **automática** ao encostar em
  outro (o fogo é só o fósforo).
- Ritmo de ~21 fps no escuro e ~10 fps com o fósforo aceso
  (medido no emulador Z80), com compensação por `dt`; o disco
  de luz é pintado em faixas de 3 linhas. Menos suave que os
  60 fps do original.
- Placar limitado a 30000 pontos (int de 16 bits).
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade dos
  monstros e da duração do fósforo depois do primeiro teste
  real, e lugares sorteados dos objetos nos níveis altos se
  sobrar espaço.

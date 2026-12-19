# FAST FOOD MC-1000

Conversão homebrew inspirada no clássico da boca gigante
(Fast Food, Atari 2600, Telesys), recriada do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Conjunto **MC 1000 Software**, pedido de Marcelo
Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Kaboom!): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo
AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental sem apagar a tela, temporização compensada por dt,
página de variáveis do modo de jogo reinicializada com placar
espelhado e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x9A`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=1, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): o jogo se lê pela cor — o picles venenoso tem de se
  distinguir da comida boa de relance, e em 2 cores ele seria só
  mais um vulto. Não há mira nem trajetória fina que peça os 256
  pixels horizontais; a boca grande (32×28) com comidas de
  15 pixels cabe folgada nas 128 colunas. **CSS=1** (buff,
  ciano, magenta, laranja) foi escolhido deliberadamente:
  magenta é o roxo do picles (e o interior da boca), laranja
  são os lábios e as comidas quentes, ciano é o fundo da
  lanchonete e buff são os dentes, o queijo e os textos. O
  CSS=0 (verde, amarelo, azul, vermelho) foi descartado: não
  tem roxo para o picles.
- O cenário (linha do HUD e chão) é desenhado uma vez; a cada
  quadro só os retângulos das comidas que mudaram são apagados
  com a cor do fundo e redesenhados, e a boca só é
  apagada/redesenhada quando muda de lugar ou de abertura (ou
  quando o apagamento de uma comida a sobrepõe) — nada de
  apagar a tela toda a cada quadro.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/10 e recorde/10, pois aqui o
  placar passa de 255).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- A **boca gigante à esquerda abre e fecha sozinha** (cinco
  graus de abertura, do fechado ao bem aberto); as **comidas
  voam da direita em várias alturas**, com leve deriva vertical,
  e o jogador move a boca para alinhar com elas.
- **Boca aberta (grau 2 ou mais) engole** a comida e pontua;
  **boca fechada (grau 0 ou 1) faz a comida rebater** nos
  lábios e sair pela direita, sem pontuar. Comida que passa
  por cima ou por baixo da boca sai pela esquerda, também sem
  punição — só não conta para a cota da fase.
- Seis comidas originais, com pontos próprios: **hambúrguer
  10, pizza 20, cachorro-quente 30, queijo 20, milkshake 40 e
  fritas 30**.
- Os **picles roxos são venenosos**: um a cada seis comidas.
  Engolir um enche um segmento do **medidor de indigestão
  (BURP)** no HUD; **o sexto picles encerra o jogo** (com o
  arroto final). O medidor não esvazia entre fases. De boca
  fechada, o picles também rebate — é a defesa.
- Cada fase tem uma **cota de comidas para engolir** (10 +
  2×fase, no máximo 30; o HUD mostra quantas faltam). Completar
  a cota dá **bônus de 50×fase** e avança: a cada fase as
  comidas voam mais rápido, aparecem mais densas e a boca abre
  e fecha mais depressa.
- Recorde guardado enquanto o programa estiver ligado; telas de
  título, fase completa e fim de jogo. Som AY original: gulp ao
  engolir (tom por comida), boing ao rebater, arroto curto no
  picles, fanfarra da fase completa e o arroto final.

## Controles

Quem começa o jogo escolhe o modo, porque o joystick 1 é
eletricamente o mesmo ponto de teclas da linha Y1 da matriz
(sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Subir/descer a boca | `Q` / `A` | cima/baixo |
| Mover para os lados | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo joystick,
`O`/`P`/`M`/espaço são ignorados durante o jogo (e a tecla `Q`,
que no teclado sobe a boca, no joystick é o bit de descer).

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping" =
On**: sem ela o joystick 1 não entra na matriz e nenhum código
do jogo consegue ligá-la de dentro. O teclado virtual funciona
independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`fast-food.wav`** (fita em áudio).

1. Copie `fast-food.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `fast-food.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar. A
   tela de título leva uns 2–3 segundos para desenhar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `fast-food-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/fast-food.c` — código-fonte completo e original (~1336
  linhas, com o motor reaproveitado dos portes anteriores).
- `fast-food.bin` / `fast-food.cas` / `fast-food.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, **12.777
  bytes**; BSS termina em `0x32E9`, folga de 3.350 bytes até
  `0x3FFF` nos 16 KB da máquina base).
- `fast-food-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (**12.530 bytes**; BSS termina em `0x34C7`, também
  **cabe nos 16 KB** da máquina base).
- `fast-food.map` / `fast-food-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o fast-food src/fast-food.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o fast-food-basic src/fast-food.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base (as duas cabem).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **29/29 verificações** — vídeo CG6
  CSS=1, reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (fase 1, 0 picles, cota
  12), `Q`/`A`/`O`/`P` movendo a boca, comidas voando da
  direita, boca aberta engolindo e pontuando com placar
  espelhado, boca fechada rebatendo a comida, sexto picles roxo
  encerrando o jogo com o medidor BURP cheio, cota completa
  dando bônus e avançando para a fase 2, fogo começando no modo
  joystick com as quatro direções funcionando e `P` ignorado, e
  a boca abrindo e fechando sozinha. `preview.png` e
  `preview-title.png` saíram daí (a prévia do jogo guarda o
  melhor quadro de uma janela) e foram conferidas visualmente.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de
  tela no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **A boca se move também para os lados** (faixa curta à
  esquerda), além de subir/descer; no cartucho o movimento é
  mais livre. Aqui a faixa lateral é curta para a boca não
  invadir a pista das comidas.
- **Um picles roxo a cada seis comidas**, em ritmo regular e
  previsível (não sorteado), para o jogador poder se preparar
  para fechar a boca ou desviar.
- Comida que **passa da boca não pune** (só não conta para a
  cota) e comida rebatida **sai pela direita** em vez de voltar
  para uma segunda chance.
- As velocidades (voo, densidade e abre/fecha da boca) param de
  crescer na fase 12; a fase continua contando até 99, a cota
  trava em 30 e o bônus segue 50×fase.
- O medidor BURP **não esvazia entre fases**: seis picles no
  total encerram a partida.
- A tela de título leva **2–3 segundos** para desenhar (texto
  pixel a pixel, como nos outros portes do conjunto).
- Um jogador só, sem as variações de dificuldade do cartucho.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidades depois do
  primeiro teste real e, se ele pedir, um modo de 2 jogadores
  alternando.

# DIG DUG MC-1000

Conversão homebrew inspirada no clássico do escavador
(Dig Dug, Atari 2600), recriada do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Nº 25 do catálogo Top 100 do conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva.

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
  2 cores): as **camadas de terra coloridas** são a identidade
  do jogo e a pontuação por profundidade precisa ser lida de
  relance — em 2 cores as camadas virariam listras
  indistinguíveis e Pooka/Fygar/escavador se confundiriam com
  a terra. **CSS=0** (verde, amarelo, azul, vermelho) foi
  escolhido deliberadamente: azul é o céu e o interior dos
  túneis, verde é a grama e a 2ª camada, amarelo é a 1ª camada
  e o capacete, vermelho é a 3ª camada, o Pooka e a roupa do
  escavador; a 4ª camada (fundo) é vermelha com listras
  amarelas, um 5º tom por padrão de duas cores. O CSS=1
  (buff, ciano, magenta, laranja) foi descartado: o céu e os
  túneis ficariam magenta e não haveria verde nem azul.
- Grade de **15 colunas × 12 linhas** de terra (célula 8×12),
  mais a superfície. A cena é desenhada uma vez por fase;
  escavar redesenha só a célula cavada e as entidades usam
  **save-under** (os bytes da VRAM sob cada sprite são
  guardados antes de desenhar e restaurados ao apagar) —
  nada de apagar a tela toda a cada quadro. Pedras paradas e
  o legume são desenhados uma vez, como fundo.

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
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio
  do quadro. A IRQ de 368 Hz é própria (só conta ticks) e
  entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Escave túneis** nas 4 camadas de terra a partir da cruz
  central inicial. Cavar terra nova é mais lento que andar em
  túnel já aberto; dá para subir até a superfície e andar por
  cima da grama.
- **Monstros**: **Pooka** (vermelho, de óculos) e **Fygar**
  (dragão verde) perseguem pelos túneis cavados e, sem caminho
  ou com o relógio vencido, viram **fantasma** (só os olhos) e
  atravessam a terra até um túnel, onde se materializam. O
  **Fygar cospe fogo na horizontal** quando está alinhado com
  você no mesmo túnel — saia da linha!
- **Bomba de ar**: aperte e **segure** o fogo para lançar o
  arpão na direção em que está virado (só vai pelo túnel).
  Grudando num monstro, cada bombeada infla um estágio (ele
  cresce na tela); **4 bombeadas estouram** o monstro.
  **Soltar o fogo desgruda e o monstro desinfla** aos poucos,
  voltando a perseguir — infle até o fim ou fuja.
- **Pedras**: 3 por fase, enterradas. Cavar embaixo faz a pedra
  tremer e **cair**, esmagando quem estiver sob ela — monstro
  esmagado vale **1000 pontos**, e você também morre se ficar
  embaixo. Depois que **2 pedras** caem, surge um **legume
  bônus no centro** por alguns segundos.
- **Pontos por profundidade**: Pooka vale 200/300/400/500 e
  Fygar 400/600/800/1000, da camada mais rasa à mais funda.
  Legume vale 400 na fase 1, +200 por fase (teto 2000).
- **Último monstro foge**: quando só resta um, ele sobe como
  fantasma até a superfície e corre para a borda — mate-o
  antes ou a fase termina com a fuga dele. **3 vidas**; morrer
  mantém os túneis cavados e reposiciona todo mundo.
- **Fases crescentes**: fase 1 com 4 monstros, 5 da fase 2 em
  diante, cada vez mais rápidos, virando fantasma mais cedo e
  com o Fygar soltando fogo com mais frequência. Recorde
  guardado enquanto o programa estiver ligado; telas de título
  e fim de jogo.
- Som AY original: escavar, arpão, bombeada, estouro, pedra,
  fogo do Fygar, legume, morte e fanfarra de fase.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha
Y1 da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Escavar/andar esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Escavar/andar para cima | `Q` (ou `I`) | cima (ou `I`) |
| Escavar/andar para baixo | `A` | baixo |
| Bomba de ar (segurar) | `M` ou espaço | botão de fogo |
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

Arquivo principal: **`dig-dug.wav`** (fita em áudio; o jogo
tem quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `dig-dug.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione `dig-dug.wav`.
   (Só estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `dig-dug-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/dig-dug.c` — código-fonte completo e original (~1980
  linhas, com o motor reaproveitado dos portes anteriores).
- `dig-dug.bin` / `dig-dug.cas` / `dig-dug.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.992 bytes; BSS
  termina em `0x3F78`, folga de 136 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `dig-dug-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.745 bytes).
- `dig-dug.map` / `dig-dug-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o dig-dug src/dig-dug.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o dig-dug-basic src/dig-dug.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **27/27 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título sobre as camadas, `M` começando no modo teclado com
  fase 1/3 vidas/4 monstros, camadas coloridas desenhadas,
  escavar para baixo e para a direita abrindo túneis, arpão
  grudando e inflando, soltar desinflando, segurar até
  estourar pontuando por profundidade, pedra caindo ao cavar
  embaixo, legume surgindo após a 2ª pedra e pontuando ao
  coletar, fantasma atravessando a terra, Fygar soltando fogo
  na horizontal e matando, último monstro fugindo pela
  superfície e avançando a fase, fogo começando no modo
  joystick com direita/baixo escavando.
  `preview.png` e `preview-title.png` saíram daí (a prévia do
  jogo guarda o melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de
  tela no MAME4droid de verdade — é o teste do Marcelo. Se
  algo parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **5 monstros no máximo** (4 na fase 1, 5 da fase 2 em
  diante); as fases seguintes crescem em velocidade, fantasma
  e fogo, não em quantidade. Os bolsos iniciais e os padrões
  de pedras se repetem (2 padrões alternados).
- A perseguição nos túneis é **gulosa** (o vizinho cavado que
  mais aproxima do escavador, evitando voltar), não busca de
  caminho completa: monstro encurralado ou sem rota vira
  fantasma, como no clássico, mas pode demorar a achar um
  túnel longo e tortuoso.
- Inflar tem 2 tamanhos visíveis (normal e grande) para 4
  bombeadas; sem vida extra por pontos e sem a música de
  fundo do original — os efeitos são originais e simples.
- O fogo do Fygar sai sem o aviso prévio longo do clássico
  (só o tempo de alinhar); a pedra que cai quebra no chão e
  some, mesmo caindo de pouca altura.
- Sprites são desenhados alinhados em x par (passos visuais de
  2 pixels) para caber no ritmo do quadro; o jogo roda a
  cerca de 16 quadros/s no emulador genérico, com o movimento
  compensado por dt.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: mais padrões de fase, aviso do
  fogo do Fygar e ajuste fino de velocidade depois do
  primeiro teste real.

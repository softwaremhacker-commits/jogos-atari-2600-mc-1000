# Freeway MC-1000

Porte homebrew do clássico jogo da galinha atravessando a pista,
recriado do zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais, inspirados na mecânica do
Freeway (Atari 2600, 1981) — nenhum código ou gráfico do cartucho
original foi copiado.

**Versão 2** — corrige os problemas do primeiro teste real no
MAME4droid Current: tela piscando constantemente e galinha sem
responder a joystick/Q/A (M, O e Y funcionavam). Ver "O que mudou
na v2" abaixo.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do MC-1000
na implementação de jogos**. Vale para este e para os próximos:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`, entrada
  em `0x0200`, com a página de variáveis de sistema do modo de jogo
  em `0x0100`–`0x01FF` (`MC_PGM`/`MC_MUSIC`/`MC_PLAY`/`MC_HEAD`/
  `MC_KEY0`/`MC_JOB`/`MC_SCOREA`/`MC_SCOREB`/`MC_SHAPE0`/`MC_JOBM`
  etc., conforme o `mc1000_crt0.asm` do z88dk).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: serviços não usados desligados com
  `0xFF` (música, shape), ganchos `MC_JOB`/`MC_JOBM` como `RET`,
  `MC_KEY0` sem tecla pendente, placares zerados — e **espelha o
  placar** em `MC_SCOREA`/`MC_SCOREB` durante o jogo.
- Os serviços da **IRQ da ROM** (música, shape/sprite, varredura de
  teclado) **não são encadeados**: eles mexem no AY-3-8910 e na
  tela no meio do quadro e foram contribuintes da piscada e da
  entrada morta da v1. A IRQ de 368 Hz do NE555 é própria (só conta
  ticks para ritmo e cronômetro) e entrada, som e desenho são
  diretos no hardware. É assim que o modo de jogo convive com o
  `di`/IRQ própria: o modo de jogo é usado no carregamento/TLOAD
  e nas variáveis de sistema; a IRQ da ROM fica desligada de
  propósito, com as variáveis dela inicializadas e inertes.
- A versão BASIC (`LOAD` + `RUN`) é só reserva para se o TLOAD
  falhar; ela roda o mesmo código e a mesma inicialização.

## O jogo

- 10 pistas de tráfego, 5 em cada sentido; carros mais lentos perto
  das calçadas e mais rápidos no centro.
- A galinha só sobe e desce, a **2 px/quadro**. Chegar à calçada de
  cima vale **1 ponto** e ela volta para baixo.
- Cronômetro de **2:16**; nos últimos 8 segundos o placar pisca, e
  ao fim do tempo o tráfego para e o placar final é mostrado.
- Batida: piado e a galinha recua. Na **dificuldade B** (padrão)
  recua uma pista; na **dificuldade A** volta à calçada de baixo.
- Som pelo AY-3-8910: ronco do tráfego, piado na batida, apito no
  ponto.
- Vídeo: MC6847 em modo CG6, 128×192, 4 cores (verde, amarelo,
  azul, vermelho), VRAM direta em `0x8000`.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1 da
matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9). Na v1,
`joystick(1) | joystick(3)` fazia Q gerar "sobe" (QAOP) e "desce"
(bit do joystick) no mesmo quadro: cancelava.

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Galinha sobe | `Q` (ou `I`) | cima (ou `I`) |
| Galinha desce | `A` | baixo |
| Título: trocar dificuldade A/B | `O` / `P` / `Y` / `1` | esquerda/direita |
| Título: começar / fim de jogo: voltar | `M` ou espaço | botão de fogo (ou `9`) |

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: no driver
do MC-1000 o joystick 1 só entra na matriz do teclado com essa
opção ligada, e nenhum código do jogo consegue ligá-la de dentro.
O teclado virtual (`Q`/`A`/`O`/`P`/`M`) funciona independentemente
dela.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`freeway-mc1000.wav`** (fita cassete em áudio,
~80 s de carregamento).

1. Copie o novo `freeway-mc1000.wav` para a pasta
   **`MAME4droid/roms`** do celular, substituindo o da v1 (confira
   se o nome ficou exatamente `freeway-mc1000.wav`, sem sufixo
   `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio** (`[Inicia vazio]`),
   até aparecer a tela verde do BASIC com o prompt `OK`.
3. Abra o menu do MAME (**START+COIN** juntos) e vá em
   **File Manager → Cassette**. Selecione `freeway-mc1000.wav`.
4. **Tape Control → Rewind** para rebobinar a fita.
5. De volta ao BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play**. Aguarde o carregamento
   (cerca de 80 segundos).
7. O jogo inicia sozinho na tela de título. Troque a dificuldade
   com `O`/`P`/`Y`/`1` ou esquerda/direita; comece com **`M`**
   (teclado: `Q` sobe, `A` desce) ou com o **fogo do joystick**
   (joystick cima/baixo).

### Se não carregar

- **Versão alternativa (BASIC):** use `freeway-mc1000-basic.wav`,
  monte a fita do mesmo jeito, rebobine, digite **`LOAD`**, dê Play
  e, quando voltar o prompt `OK`, digite **`RUN`**.
- Confira se a fita foi rebobinada antes de tentar de novo, e se o
  Play foi acionado depois do `TLOAD`/`LOAD`.

Os arquivos `.cas` são o mesmo programa no formato de fita usado
por outros emuladores do MC-1000; no MAME, use o `.wav`.

## O que mudou na v2

- **Flicker:** desenho incremental. Carro só é redesenhado quando
  muda de pixel, desenhado na posição nova antes de apagar só a
  faixa exposta atrás dele; galinha só é apagada/redesenhada quando
  muda de lugar, pisca ou um carro passa pela área dela. Na v1 os
  24 carros eram apagados para azul e redesenhados todo quadro,
  direto na VRAM, sem vsync. `plot`/`rect`/carro/galinha viraram
  rotinas rápidas (assembly/bytes precomputados) e o passo do jogo
  compensa quadros lentos (`dt` pelos ticks), para a velocidade
  não depender da taxa de quadros.
- **Entrada:** leitura direta da matriz pelo AY-3-8910, sem
  `joystick()`/`getk()` da biblioteca e sem a IRQ da ROM. O
  registrador 7 é reescrito a cada varredura (IOA saída = seletor
  de linha no reg 14, IOB entrada = dados no reg 15, tons A/B
  preservados). Conflito Q resolvido pelo modo escolhido ao
  começar (ver Controles). Galinha a 2 px/quadro.
- **IRQ:** rotina própria de 368 Hz que só conta ticks, sem
  encadear a varredura de teclado/música/shape da ROM.
- **Modo de jogo:** página de variáveis `0x0100` inicializada na
  partida e placar espelhado em `MC_SCOREA`/`MC_SCOREB` (ver regra
  acima).

## Arquivos

- `src/freeway.c` — código-fonte completo e original.
- `freeway.bin` / `freeway.cas` / `freeway.wav` — versão principal
  (modo de jogo/TLOAD, origem `0x0100`, ~8,7 KB, cabe nos 16 KB).
- `freeway-basic.bin` / `.cas` / `.wav` — versão alternativa para
  `LOAD` + `RUN` (origem `0x03D5`).
- `freeway.map` / `freeway-basic.map` — mapas de símbolos do build
  (o smoke test lê `chick_y`/`difficulty_a` por eles).
- `build.sh` — recompila as duas versões com o z88dk.
- `tests/smoke_z80.py` — teste de fumaça em emulador Z80 genérico.
- `preview.png` — tela do jogo capturada nesse teste.
- `tools/z88dk/` — toolchain z88dk local (só para recompilar).

## Como recompilar

```sh
./build.sh
```

Requer o z88dk com o alvo `+mc1000` (o script usa `tools/z88dk` se
existir, senão o `zcc` do PATH). Comandos equivalentes:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -Cz--audio -Cz--fast -o freeway src/freeway.c
zcc +mc1000 -create-app -m -Cz--audio -Cz--fast -o freeway-basic src/freeway.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos (cabem
  nos 16 KB de RAM).
- Smoke test em emulador Z80 genérico (sem BIOS), com a matriz do
  AY simulada impondo a direção do registrador 7 (começando de
  propósito com a direção errada): 26 verificações — vídeo CG6,
  reg7 correto já no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7 varridas, variáveis do modo de jogo inicializadas,
  vetor IM1 na IRQ própria, `O`/`P`/`Y`/`1` trocando a dificuldade,
  `M` começando no modo teclado com **Q subindo sem cancelar** e
  **A descendo fora da calçada**, espaço começando, fogo começando
  no modo joystick com cima subindo e baixo descendo. A imagem em
  `preview.png` saiu desse teste.
- **Não provado pelo smoke test:** carregamento da fita, flicker e
  joystick de tela no MAME4droid de verdade — é o reteste do
  Marcelo. O emulador genérico também não prova cores exatas nem
  se a opção "JOYSTICK A (P1) keyboard mapping" está ligada no
  aparelho dele.

## Limitações e próximos passos

- 1 jogador por enquanto (o original tem 2 simultâneos; é o próximo
  passo natural, com a segunda galinha no joystick 2).
- Só o padrão de tráfego tipo "jogo 1" (carros); sem os modos com
  caminhões/velocidades dos jogos seguintes do original.
- Sem buzinas; o som é ronco + efeitos simples.
- O WAV usa a opção `--fast` do z88dk (pensada para emulador); para
  um MC-1000 real, gerar sem `--fast`.

# PAC-MAN MC-1000

Conversão homebrew inspirada no clássico labirinto (Pac-Man,
Atari 2600, nº 34 do catálogo Top 100), recriada do zero em C
para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
labirinto, desenhos e sons são originais — nenhum código ou
gráfico do cartucho original foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva em
2026-12-18.

**Crédito: Marcelo Coelho Silva.**

É a versão bem-feita que o 2600 não teve: labirinto de verdade
com paredes azuis, os 4 fantasmas na tela ao mesmo tempo sem
piscar, túnel lateral, fruta aparecendo paradinha sob a casa
dos fantasmas e cadeia de fantasmas azuis valendo até 1600 —
sem precisar fingir que aqueles retângulos tremulantes eram um
labirinto.

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall e a irmã Ms. Pac-Man da sequência 02): modo
de jogo do MC-1000, IRQ própria de 368 Hz só contando ticks,
leitura direta da matriz pelo AY-3-8910 (reescrevendo o
registrador de direção a cada varredura), modo de entrada
escolhido por quem começa, desenho incremental sem apagar a
tela, temporização compensada por dt fracionário (passos
proporcionais ao tempo real decorrido), página de variáveis do
modo de jogo reinicializada com placar espelhado e serviços de
IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): neste jogo a cor é informação — o herói é amarelo,
  as paredes são **azuis** como no clássico, o energizante
  deixa os fantasmas **azuis** e comestíveis, a fruta é
  vermelha. Em 2 cores esse estado crítico se perderia ou
  viraria só um piscar. **CSS=0** (verde, amarelo, azul,
  vermelho) foi escolhido deliberadamente: é o único conjunto
  com amarelo (herói e pastilhas) e azul (paredes e fantasmas
  assustados) ao mesmo tempo. O CSS=1 (buff, ciano, magenta,
  laranja) não tem nenhum dos dois. Sem dúvida real entre os
  modos, portanto uma versão só.
- **Custos declarados do CG6:** o labirinto tem **16×20 casas
  de 8 px** (o arcade tem 28×31), o fundo é verde (o CG6 não
  tem preto) e os 4 fantasmas são todos vermelhos,
  diferenciados pela posição das pupilas e pelo desenho da
  saia.
- **Desenho incremental:** o labirinto é desenhado uma vez por
  fase/vida; durante o jogo só as entidades que se movem são
  apagadas (repintando as casas sob o sprite, com escrita
  direta de bytes na VRAM) e redesenhadas. Nada de apagar a
  tela a cada quadro.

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

- **Um labirinto clássico fixo de 16×20 casas**, o mesmo em
  todas as fases (como no original — quem muda é a velocidade),
  com **142 pastilhas** (10 pontos), **4 energizantes** nos
  cantos (50 pontos), casa dos fantasmas no centro com porta e
  **túnel lateral** com wrap (sai de um lado, entra pelo outro;
  fantasmas andam devagar no túnel).
- **4 fantasmas com personalidades distintas**, saindo da casa
  em tempos diferentes (perseguidor já fora, emboscador sai já,
  flanqueador espera ~3 s, tímido ~7 s — menos a cada fase) e
  **alternando dispersão e perseguição** em ondas (7 s
  dispersão, 20 s perseguição, 7/20, 5/20, 5 e perseguição
  final), invertendo o sentido a cada troca:
  - **Perseguidor**: mira a casa do herói.
  - **Emboscador**: mira 4 casas à frente do herói.
  - **Flanqueador**: dobra o vetor do perseguidor até 2 casas
    à frente do herói.
  - **Tímido**: persegue de longe, mas foge para o canto
    quando chega perto.
- **Energizante**: os fantasmas ficam **azuis** e comestíveis
  por tempo decrescente a cada fase (6 s, 5, 4, 3, 2, 1, 0,5
  e zero da fase 8 em diante), piscando em amarelo no fim, e
  valem **200/400/800/1600** em sequência no mesmo
  energizante. Comido, o fantasma vira **olhos** e volta para
  a casa pelo caminho mais curto (tabela de distâncias BFS
  empacotada de 100 bytes — sem ela os olhos prendiam em loop
  no corredor sob a casa), de onde sai de novo.
- **Fruta bônus parada sob a casa dos fantasmas**, como no
  clássico: aparece depois de 45 e de 100 pastilhas comidas,
  fica ~9,5 s e some se não for comida. Tipo e valor por fase:
  cereja 100, morango 300, laranja 500, maçã 700, melão 1000,
  nave 2000, sino 3000 e chave 5000 da fase 8 em diante.
- **3 vidas, vida extra aos 10.000 pontos**, velocidade dos
  fantasmas crescente a cada fase, recorde guardado enquanto o
  programa estiver ligado, telas de título (com a legenda dos
  fantasmas), "PRONTO!", morte, fase limpa (paredes piscando)
  e fim de jogo. A direção desejada fica guardada e é aplicada
  na próxima esquina, como no clássico; meia-volta é imediata.
- Som AY original: "waka" alternado ao comer pastilha, sirene
  de fundo no canal B (mais aguda com fantasmas azuis,
  frenética com olhos voltando), energizante, fantasma comido,
  fruta, morte, vida extra, jingle do "PRONTO!" e da fase
  limpa.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover o herói | `Q`/`A` cima/baixo, `O`/`P` lados (ou `I`/`Y`/`1`) | direções (ou `I`/`Y`/`1`) |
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

Arquivo principal: **`pacman.wav`** (fita em áudio,
carregamento de cerca de **2 min 32 s**).

1. Copie `pacman.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione `pacman.wav`.
   (Só estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `pacman-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Arquivos

- `src/pacman.c` — código-fonte completo e original (~1.970
  linhas, com o motor reaproveitado dos portes anteriores).
- `pacman.bin` / `pacman.cas` / `pacman.wav` — principal (modo
  de jogo/TLOAD, origem `0x0100`, 15.956 bytes; BSS termina em
  `0x3F54`, folga de 171 bytes até `0x3FFF` nos 16 KB da
  máquina base).
- `pacman-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.709 bytes).
- `pacman.map` / `pacman-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o pacman src/pacman.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o pacman-basic src/pacman.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanho conferido
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **37/37 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (fase 1, 3 vidas, 146
  pastilhas), dispersão inicial virando perseguição,
  perseguidor e emboscador fora da casa com flanqueador e
  tímido esperando e saindo depois em tempos diferentes, `P`
  movendo e comendo pastilhas com placar espelhado, `Q` subindo
  e `A` descendo, energizante deixando os fantasmas azuis,
  cadeia completa 200/400/800/1600 com olhos voltando e saindo
  da casa de novo, túnel com wrap, fruta aparecendo sob a casa
  após 45 pastilhas, ficando parada e sendo comida por 100,
  vida extra aos 10.000, fase limpa avançando para a fase 2 no
  mesmo labirinto, morte com renascimento, e fogo começando no
  modo joystick com direita e baixo (bit Q) funcionando.
  `preview.png` e `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de
  tela no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Labirinto de 16×20 casas** (o arcade tem 28×31) com 142
  pastilhas + 4 energizantes (o arcade tem 240 + 4); fundo
  verde e fantasmas todos vermelhos diferenciados pelas
  pupilas e pela saia — custos do CG6, ver seção de vídeo.
- Os tempos de saída da casa são por relógio (não por contador
  de pastilhas), as ondas dispersão/perseguição recomeçam a
  cada vida e os marcos da fruta (45/100 pastilhas) são a
  escala proporcional dos 70/170 do arcade para este
  labirinto menor.
- Sem a aceleração do perseguidor no fim da fase, sem
  intermissões e sem o desvio de mira do emboscador ao subir
  (o alvo é sempre 4 casas à frente). Um jogador só.
- A tela de título leva ~3 s para desenhar e cada "PRONTO!"
  redesenha o labirinto (~1 s) antes dos 2 s de espera —
  custo do desenho em C do sdcc, mesma faixa dos portes
  anteriores; durante a partida o desenho é incremental e o
  dt fracionário mantém a velocidade em tempo real.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade depois
  do primeiro teste real e, se sobrar folga, intermissão
  simples entre fases.

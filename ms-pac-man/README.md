# MS. PAC-MAN MC-1000

Conversão homebrew inspirada no clássico labirinto (Ms. Pac-Man,
Atari 2600, nº 10 do catálogo Top 100), recriada do zero em C para
o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código, labirintos,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Sequência 02 do conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva em
2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo
AY-3-8910 (reescrevendo o registrador de direção a cada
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
  2 cores): neste jogo a cor é informação — a Ms. é amarela, o
  energizante deixa os fantasmas **azuis** e comestíveis, a
  fruta é vermelha. Em 2 cores esse estado crítico se perderia
  ou viraria só um piscar. **CSS=0** (verde, amarelo, azul,
  vermelho) foi escolhido deliberadamente: é o único conjunto
  com amarelo (Ms. e pastilhas) e azul (fantasmas assustados)
  ao mesmo tempo. O CSS=1 (buff, ciano, magenta, laranja) não
  tem nenhum dos dois.
- **Custos declarados do CG6:** o labirinto tem **16×20 casas
  de 8 px** (o arcade tem 28×31), o fundo é verde (o CG6 não
  tem preto) e os 4 fantasmas são todos vermelhos,
  diferenciados pela forma — perseguidor liso, emboscador de
  lacinho, flanqueador de óculos, tímido de boquinha. As
  paredes são vermelhas no labirinto 1 e azuis no labirinto 2.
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

- **2 labirintos originais de 16×20 casas** alternando por fase
  (fase ímpar = labirinto 1, paredes vermelhas; fase par =
  labirinto 2, paredes azuis), cada um com **140 pastilhas**
  (10 pontos) e **4 energizantes** nos cantos (50 pontos),
  casa dos fantasmas no centro com porta, e **túnel lateral**
  com wrap (sai de um lado, entra pelo outro; fantasmas andam
  devagar no túnel). Sem becos sem saída.
- **4 fantasmas com personalidades distintas**, saindo da casa
  em tempos diferentes (perseguidor já fora, emboscador sai
  já, flanqueador espera ~3 s, tímido ~7 s — menos a cada
  fase) e **alternando dispersão e perseguição** em ondas
  (7 s dispersão, 20 s perseguição, 7/20, 5/20, 5 e
  perseguição final), invertendo o sentido a cada troca:
  - **Perseguidor**: mira a casa da Ms.
  - **Emboscador**: mira 4 casas à frente da Ms.
  - **Flanqueador**: dobra o vetor do perseguidor até 2 casas
    à frente da Ms.
  - **Tímido**: persegue de longe, mas foge para o canto
    quando chega perto.
- **Energizante**: os fantasmas ficam **azuis** e comestíveis
  por tempo decrescente a cada fase (6 s, 5, 4, 3, 2, 1, 0,5
  e zero da fase 8 em diante), piscando em amarelo no fim, e
  valem **200/400/800/1600** em sequência no mesmo
  energizante. Comido, o fantasma vira **olhos** e volta para
  a casa, de onde sai de novo.
- **Fruta bônus** entra pelo túnel (alternando o lado) depois
  de 35 e de 90 pastilhas comidas, **passeia pelo labirinto**
  por ~12 s e some se não for comida. Tipo e valor por fase:
  cereja 100, morango 200, laranja 300, maçã 500, melão 700 e
  1000 da fase 6 em diante.
- **3 vidas, vida extra aos 10.000 pontos**, velocidade dos
  fantasmas crescente a cada fase, recorde guardado enquanto o
  programa estiver ligado, telas de título (com a legenda dos
  fantasmas), "PRONTA!", morte, fase limpa (paredes piscando)
  e fim de jogo. A direção desejada fica guardada e é aplicada
  na próxima esquina, como no clássico; meia-volta é imediata.
- Som AY original: "waka" alternado ao comer pastilha, sirene
  de fundo no canal B (mais aguda com fantasmas azuis,
  frenética com olhos voltando), energizante, fantasma comido,
  fruta, morte, vida extra, jingle do "PRONTA!" e da fase
  limpa.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover a Ms. | `Q`/`A` cima/baixo, `O`/`P` lados (ou `I`/`Y`/`1`) | direções (ou `I`/`Y`/`1`) |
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

Arquivo principal: **`mspacman.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `mspacman.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione `mspacman.wav`.
   (Só estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `mspacman-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Arquivos

- `src/mspacman.c` — código-fonte completo e original
  (~1.930 linhas, com o motor reaproveitado dos portes
  anteriores).
- `mspacman.bin` / `mspacman.cas` / `mspacman.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.960 bytes; BSS
  termina em `0x3F58`, folga de 168 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `mspacman-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.713 bytes).
- `mspacman.map` / `mspacman-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o mspacman src/mspacman.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o mspacman-basic src/mspacman.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **34/34 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (fase 1, 3 vidas, 144
  pastilhas), dispersão inicial, perseguidor e emboscador fora
  da casa com flanqueador e tímido esperando e saindo depois
  em tempos diferentes, `P` movendo e comendo pastilhas com
  placar espelhado, `Q` subindo e `A` descendo, energizante
  deixando os fantasmas azuis, cadeia 200/400 com olhos
  voltando e saindo da casa de novo, túnel com wrap, fruta
  entrando pelo túnel, passeando e sendo comida por 100, vida
  extra aos 10.000, fase limpa avançando para a fase 2 no
  labirinto 2, morte com renascimento, e fogo começando no
  modo joystick com direita e baixo (bit Q) funcionando.
  `preview.png` e `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de
  tela no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Labirinto de 16×20 casas** (o arcade tem 28×31) e só **2
  labirintos** alternando (o original tem 4); fundo verde e
  fantasmas todos vermelhos diferenciados pela forma — custos
  do CG6, ver seção de vídeo.
- A fruta **some no lugar** ao fim dos ~12 s de passeio, em
  vez de sair pelo túnel; a 6ª fruta (1000 pontos) reusa o
  desenho do melão. Os tempos de saída da casa são por relógio
  (não por contador de pastilhas) e as ondas
  dispersão/perseguição recomeçam a cada vida.
- Sem a aceleração do perseguidor no fim da fase, sem
  intermissões e sem o desvio de mira do emboscador ao subir
  (o alvo é sempre 4 casas à frente). Um jogador só.
- A tela de título leva ~3 s para desenhar e cada "PRONTA!"
  redesenha o labirinto (~1 s) antes dos 2 s de espera —
  custo do desenho em C do sdcc, mesma faixa dos portes
  anteriores; durante a partida o desenho é incremental e o
  dt fracionário mantém a velocidade em tempo real.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: mais 2 labirintos, fruta saindo
  pelo túnel e ajuste fino de velocidade depois do primeiro
  teste real.

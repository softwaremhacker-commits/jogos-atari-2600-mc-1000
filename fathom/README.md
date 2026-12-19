# Fathom MC-1000

Conversão homebrew inspirada no clássico do golfinho que vira
gaivota (Fathom, Atari 2600, Imagic), recriada do zero em C para
o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e
sons são originais — nenhum código ou gráfico do cartucho
original foi copiado. Conjunto **MC 1000 Software**, pedido de
Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores do conjunto
(Freeway, H.E.R.O., Seaquest): modo de jogo do MC-1000, IRQ
própria de 368 Hz só contando ticks, leitura direta da matriz
pelo AY-3-8910 (reescrevendo o registrador de direção a cada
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
- **CG6 é o modo certo aqui, sem dúvida real contra o RG6/HGR**
  (256×192, 2 cores): os dois mundos são cor pura — **CSS=0**
  (verde, amarelo, azul, vermelho) dá água e céu azuis, golfinho
  e gaivota amarelos, polvos, lava e cones dos vulcões
  vermelhos, algas e o mar do mundo do céu verdes, nuvens,
  céu da superfície e areia amarelos. Estrela, perigo e cenário
  se distinguem de relance pela cor. O RG6 daria resolução
  horizontal que este jogo não pede (sprites grandes, sem linhas
  finas nem mira) e tiraria justamente a cor que separa os
  papéis. Por isso só existe a versão CG6.
- **Desenho incremental:** o fundo de cada mundo é desenhado uma
  vez; a cada quadro só os retângulos das entidades são
  apagados, repondo a faixa de fundo correspondente, os
  estáticos (algas, nuvens, vulcões) são repostos e as
  entidades redesenhadas na posição nova. Nada de apagar a tela
  toda a cada quadro.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do MC-1000
na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`.
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA`/`MC_SCOREB` (pontos/100 e recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

O ciclo é mar → céu → mar, juntando as peças do tridente:

- **No mar (golfinho):** nade em 8 direções e colete as **4
  estrelas-do-mar** (amarelas, piscando), **100 pontos** cada,
  desviando dos **polvos** vermelhos (nadam de um lado para o
  outro ondulando) e das **colunas de algas** verdes que sobem
  da areia. Encostar em polvo ou alga custa uma vida.
- **Transformação:** com as 4 estrelas, o aviso pede para subir;
  ao tocar a **superfície**, o golfinho **vira gaivota** (faixa
  "GAIVOTA!") e o mundo troca para o céu. Antes de completar a
  cota, a superfície é só o teto do mar — não dá para sair.
- **No céu (gaivota):** voe em 8 direções entre as **nuvens** e
  colete as **4 estrelas do céu** (vermelhas e amarelas),
  **200 pontos** cada, desviando dos **dois vulcões** nas ilhas:
  eles entram em **erupção** de tempos em tempos e cospem
  **lava** que sobe e cai com gravidade. Encostar na lava ou no
  cone do vulcão custa uma vida.
- **Peça do tridente:** com as 4 estrelas do céu, mergulhe de
  volta ao mar (descer até a água): vira golfinho de novo e
  ganha **1 peça do tridente, +500 pontos**. Os ícones "TRI" no
  HUD mostram as peças; os ícones de estrela mostram a cota do
  mundo atual, e o HUD indica MAR/CEU.
- **Libertar a sereia:** com **3 peças**, a sereia é libertada
  (tela própria, **+1.000 pontos**), as peças zeram, a **fase
  avança** e o ciclo recomeça mais difícil: mais polvos (2 na
  fase 1, até 4) e mais rápidos, erupções mais frequentes e lava
  mais veloz — a dificuldade também sobe um pouco a cada peça
  dentro da mesma fase.
- **Arrancada:** o fogo dá um impulso curto de velocidade (o
  dobro por ~0,4 s, com ~1,5 s de recarga) para escapar de um
  polvo ou de uma pedra de lava.
- Começa com **3 vidas**; **vida extra a cada 10.000 pontos**.
  Ao morrer, renasce no centro do mundo atual, piscando com
  alguns segundos de invulnerabilidade, **mantendo as estrelas
  da cota e as peças já juntadas**. Recorde guardado enquanto o
  programa estiver ligado; telas de título e fim de jogo.
- Som AY original: arrancada, estrela, cota completa,
  transformação, peça, sereia/vida extra, explosão e fim de
  jogo.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Nadar/voar (8 direções) | `Q`/`A` cima/baixo, `O`/`P` lados (ou `I`/`Y`/`1`) | direções (ou `I`/`Y`/`1`) |
| Arrancada | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Diagonais funcionam (duas direções juntas). Não misture os
modos no meio da partida: no modo teclado, `Q` sobe; no modo
joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`fathom.wav`** (fita em áudio; o jogo tem
quase 15 KB, então o carregamento leva alguns minutos).

1. Copie `fathom.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `fathom.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `fathom-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Arquivos

- `src/fathom.c` — código-fonte completo e original
  (~1.800 linhas, com o motor reaproveitado dos portes
  anteriores).
- `fathom.bin` / `fathom.cas` / `fathom.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, **15.166 bytes**; BSS
  termina em `0x3C3E`, folga de 962 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `fathom-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (**14.919 bytes**; BSS até `0x3E1C`, folga de 484 bytes —
  **também cabe nos 16 KB**).
- `fathom.map` / `fathom-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` (mar), `preview-sky.png` (céu) e
  `preview-title.png` — telas capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o fathom src/fathom.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o fathom-basic src/fathom.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base (as duas cabem, ver acima).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **35/35 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado, nado nas 4 direções e
  na diagonal, arrancada, coleta de estrela-do-mar pontuando com
  placar espelhado, transformação em gaivota ao subir com a
  cota, céu desenhado, coleta de estrela do céu, vulcão em
  erupção cuspindo lava, mergulho rendendo a peça do tridente,
  terceira peça libertando a sereia e avançando a fase, mortes
  por polvo, algas e vulcão com renascimento no mundo certo,
  fogo começando no modo joystick com direita/baixo/cima e
  arrancada funcionando, fim de jogo e reinício. `preview.png`,
  `preview-sky.png` e `preview-title.png` saíram daí e foram
  conferidos visualmente.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Uma tela por mundo, sem rolagem:** o mar e o céu são telas
  únicas que se alternam na transformação; o original tem um
  mundo contínuo com rolagem vertical entre fundo do mar e
  nuvens. Aqui o ciclo mar → céu → mar é o mesmo, sem a viagem
  contínua.
- **Cota fixa de 4 estrelas por mundo** e 3 peças por sereia,
  sem as variações de dificuldade por chave do original; a
  dificuldade sobe só pelas fases e peças (mais polvos, mais
  rápidos; erupções mais frequentes).
- **Algas matam ao encostar** (colunas fixas, sempre nos mesmos
  lugares, com vãos largos entre elas) e **polvos só nadam em
  linha reta ondulando**, sem perseguir o golfinho.
- **Arrancada no fogo** é adaptação desta conversão: um impulso
  de velocidade para desviar, em vez de qualquer ação do
  cartucho.
- Sem medidor de ar/energia: o golfinho pode ficar no mar e a
  gaivota no céu pelo tempo que quiser; a pressão vem só dos
  perigos.
- Ao morrer, estrelas da cota e peças são mantidas (perde-se só
  a vida).
- Um jogador só. Sem os sons de ambiente do original; os efeitos
  são originais e simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade dos
  polvos e frequência das erupções depois do primeiro teste
  real.

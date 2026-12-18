# Missile Command MC-1000

Porte homebrew inspirado no clássico de defesa antimíssil
(Missile Command, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva**.

Sequência 01 do conjunto **MC 1000 Software** (conversões dos
100 principais jogos do Atari 2600, pedido de 2026-12-18).
Reaproveita o motor do Freeway/HERO/River Raid MC-1000, que já
funcionou no aparelho: desenho incremental (sem piscada),
leitura direta da matriz pelo AY-3-8910, IRQ própria de 368 Hz
só contando ticks, temporização compensada por dt e modo de
jogo inicializado.

## Vídeo: modo RG6/HGR do MC6847 (o título RG6 da sequência)

- **RG6: 256×192, 2 cores, 1 bit por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x9E`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`111` (RG6), bit1 CSS=1 (branco sobre preto;
  CSS=0 seria verde sobre verde-escuro), bit0=0 (acesso da CPU
  à VRAM, como no Freeway v2 testado no aparelho). Conferido
  contra o EMU1000 local (`src/machine.c`, tabela de modos:
  GM=7 → {256, 192, 1, 32} "RG6 = HGR/HGR2", CSS=1 →
  branco/preto) — sem divergência com a referência local.
- **Por quê RG6 e não CG6:** as trajetórias diagonais finas, o
  rastro permanente dos mísseis e a precisão da mira pedem
  resolução horizontal (256 contra 128 do CG6), e a cena é
  essencialmente linhas sobre fundo escuro — exatamente o que
  o modo de 2 cores faz bem. **Custo declarado: só 2 cores**
  (branco/preto), sem as 4 cores do CG6 dos quatro jogos
  anteriores; cidades, bases, rastros e explosões se distinguem
  pela forma, não pela cor.
- **Desenho incremental:** o rastro de cada míssil inimigo é
  permanente até o fim da onda; as nuvens de explosão crescem e
  encolhem por anel (disco redesenhado só quando o raio muda);
  a mira usa **save-under** (guarda os pixels sob os braços da
  cruz e restaura ao mover, sem danificar rastros). Nada de
  apagar a tela a cada quadro. `plot`, `hline` e `rect_fill`
  em assembly no formato 1 bit/pixel.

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

- Defenda **6 cidades** e **3 bases de mísseis** na base da
  tela. Mísseis inimigos descem em trajetórias diagonais
  deixando rastro permanente; a partir da **onda 3**, alguns se
  dividem no meio do caminho (**MIRV**, em mais dois mísseis).
- Você move uma **mira** e dispara **contramísseis**: o fogo
  lança da **base viva com munição mais próxima da mira**. O
  contramíssil explode no ponto da mira numa **nuvem que cresce
  (raio até 14), segura e encolhe**, destruindo todo míssil que
  tocar — inclusive em **cadeia** (míssil destruído também
  explode). O rastro do contramíssil some quando a nuvem acaba.
- **Munição limitada: 10 por base** por onda (os pontinhos sob
  cada base mostram o restante). Base atingida é destruída e
  perde a munição, mas é **reconstruída na onda seguinte**.
  Cidade atingida vira escombro.
- **Pontos:** míssil destruído **25**, avião bônus **100**,
  tudo vezes o **multiplicador da onda** (×1 nas ondas 1–2,
  ×2 nas 3–4, ×3 nas 5–6, ×4 nas 7–8, ×5 nas 9–10, ×6 da 11
  em diante). Um **avião** cruza o céu uma vez por onda como
  alvo bônus.
- **Bônus de fim de onda:** **100 por cidade** sobrevivente e
  **5 por míssil** não usado, vezes o multiplicador, contados
  na tela (fogo pula a contagem). **Cidade extra a cada
  10.000 pontos**: restaura a primeira cidade destruída (se
  nenhuma estiver destruída naquele momento, o crédito não
  fica guardado).
- Cada onda traz mais mísseis, mais rápidos e em maior número
  simultâneo. **Fim de jogo quando todas as cidades caem.**
  Recorde guardado enquanto o programa estiver ligado.
- Som AY original: lançamento subindo, ruído das nuvens de
  explosão, perda de cidade/base, bônus, clique de base vazia
  e fanfarra da cidade extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover a mira | `Q`/`A` cima/baixo, `O`/`P` lados (ou `I`/`Y`/`1`) | direções (ou `I`/`Y`/`1`) |
| Disparar contramíssil | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Diagonais funcionam (duas direções juntas). Não misture os
modos no meio da partida: no modo teclado, `Q` sobe; no modo
joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`missile.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `missile.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `missile.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `missile-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 2 cores** (branco/preto), custo do RG6 — ver seção de
  vídeo.
- Sem **bomba inteligente** (smart bomb) nem satélite; o alvo
  bônus é só o avião. Sem escolha manual de base: o disparo sai
  sempre da base viva com munição mais próxima da mira. Um
  jogador só.
- A nuvem de explosão é um disco branco cheio: ao encolher, ela
  apaga os trechos de rastro que estavam sob ela (o restante do
  rastro permanece até o fim da onda).
- Cidade extra só restaura se houver cidade destruída no
  momento dos 10.000; não há crédito guardado.
- A tela de título leva ~1,3 s para desenhar (custo do desenho
  em C do sdcc, mesma faixa do HERO); durante a partida o
  desenho é incremental.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **27/27 verificações OK**:
vídeo RG6 (`0x9E`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (mira nos 4 sentidos no teclado e no joystick, com o
bit Q como baixo no modo joystick), disparo gastando munição,
interceptação com explosão pontuando, bônus de fim de onda
avançando para a onda 2 com munição cheia, fim de jogo e volta
ao título. `preview.png` e `preview-title.png` saem do
framebuffer RG6 desse teste.

**O que ele não prova:** carga da fita, leitura real do
teclado/joystick, ritmo e som no aparelho — e, em especial,
**o RG6 ainda não foi confirmado no MAME4droid do Marcelo**
(os quatro jogos anteriores eram CG6; este é o primeiro em
RG6/HGR). Se a imagem sair verde, deslocada ou em modo errado,
uma foto da tela resolve o diagnóstico. MIRV (onda 3+) e o
avião bônus não são exercitados pelo smoke.

## Arquivos

- `src/missile.c` — código-fonte completo e original
  (~1.700 linhas).
- `missile.bin` / `missile.cas` / `missile.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.503 bytes; BSS
  termina em `0x3D8F`, folga de pilha até `0x3FFF` nos 16 KB).
- `missile-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.256 bytes; BSS até `0x3F6D`).
- `missile.map` / `missile-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (RG6 branco/preto, ×3).

# Turmoil MC-1000

Porte homebrew inspirado no clássico da nave no corredor central
(Turmoil, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva**.

Parte do conjunto **MC 1000 Software** (conversões dos principais
jogos do Atari 2600, pedido de 2026-12-18). Reaproveita o motor
do Freeway/H.E.R.O./Galaxian/Beamrider MC-1000, que já funcionou
no aparelho: desenho incremental (sem piscada), leitura direta
da matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando
ticks, temporização compensada por dt e modo de jogo
inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** a leitura deste jogo é por cor — fundo azul,
  pistas e corredor verdes com tracejado amarelo, setas
  vermelhas, tanque e nave verdes, trocador e prêmio amarelos.
  As 7 pistas com campo de 52 px de cada lado do corredor cabem
  nos 128 px. O RG6/HGR (256×192, 2 cores) daria travessia mais
  longa e desenhos mais finos, mas tudo numa cor só: o prêmio
  (encostar para pegar) ficaria indistinguível do inimigo
  (atirar/evitar) a não ser pela forma, justamente a decisão
  central do jogo. **Custo declarado do CG6:** travessia mais
  curta que a do original e sprites mais grossos.
- **Desenho incremental:** pistas, corredor e tracejado são
  desenhados uma vez por onda; cada entidade apaga só a sua
  caixa anterior, repintando o fundo procedural (azul,
  separadores, paredes do corredor, tracejado) naquela caixa, e
  redesenha na posição nova. Nada de apagar a tela a cada quadro.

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
  `MC_SCOREA` (pontos/100) e `MC_SCOREB` (recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- Sua nave fica no **corredor central vertical** e sobe/desce
  livremente. O fogo atira **para a esquerda e para a direita ao
  mesmo tempo** (segurar repete); só acerta quem estiver na
  pista alinhada com a nave, então posicionar é metade do jogo.
- Inimigos avançam pelas **7 pistas horizontais, dos dois
  lados**, atravessando o corredor — encostar num deles custa
  uma vida. Quem chega ao outro lado **vira e volta**, então a
  pressão só cresce até você limpar a cota. Quatro tipos:
  **seta** vermelha rápida (40 pts), **tanque** verde blindado
  que aguenta 2 tiros (90 pts), **trocador** amarelo que **muda
  de pista** no meio da travessia (80 pts) e **fantasma** que
  pisca e some por instantes (120 pts, da onda 3).
- De tempos em tempos um **prêmio** amarelo aparece no corredor
  e desliza para cima/baixo: **encoste nele** para coletar
  150 + 50 por onda (máx. 500). Ele some se você demorar — e ir
  buscá-lo pode deixar uma pista descoberta.
- **Cota da onda:** destruir **14 inimigos na onda 1, +4 por
  onda** (máx. 38), mostrada no rodapé ("FALTAM nn"). Cumprida a
  cota, a onda seguinte começa com nascimentos mais frequentes,
  mais inimigos simultâneos e travessia mais rápida.
- **3 vidas**, vida extra a cada **5.000 pts**. Recorde guardado
  enquanto o programa estiver ligado.
- Som AY original: tiro, acerto com ruído, clang da blindagem,
  prêmio, morte, fanfarra de onda e vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Subir/descer no corredor | `Q`/`A` (ou `I`/`A`) | cima/baixo do manche |
| Atirar dos dois lados | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo" do
manche e desce.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`turmoil.wav`** (fita em áudio,
carregamento de cerca de **2 min 15 s**).

1. Copie `turmoil.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `turmoil.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `turmoil-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 4 cores** e travessia mais curta, custo do CG6 — ver
  seção de vídeo. Os tipos de inimigo são 4 desenhos originais
  simplificados, sem os efeitos de cor do original.
- Inimigo que chega ao outro lado **vira e volta** em vez de
  sair de cena: a cota só fecha destruindo, então deixar muitos
  vivos entope as pistas (máx. 9 simultâneos).
- O trocador só muda de pista **fora do corredor** (para não
  cair em cima da nave sem aviso) e o fantasma, quando invisível,
  continua colidindo — atire pela pista onde ele sumiu.
- O prêmio desliza sozinho pelo corredor e expira; tiro não o
  coleta, só encostar. Inimigos não atiram: o perigo é a
  colisão na travessia do corredor.
- Um jogador só, sem escolha de dificuldade. A tela de título
  leva ~2 s para desenhar (custo do desenho em C do sccz80,
  mesma faixa dos outros portes); durante a partida o desenho é
  incremental e o dt compensa quadros lentos (até 3 passos por
  quadro).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **30/30 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (subir/descer e atirar dos dois lados no teclado e no
joystick), inimigos nascendo nas pistas, seta abatida com cota
e pontos, placar espelhado em `MC_SCOREA`, tanque aguentando o
primeiro tiro, trocador mudando de pista, prêmio coletado no
corredor, cota cumprida avançando à onda 2, morte por colisão,
fim de jogo e volta ao título. `preview.png` e
`preview-title.png` saem do framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. O fantasma
(onda 3+) e a vida extra não são exercitados pelo smoke.

## Arquivos

- `src/turmoil.c` — código-fonte completo e original
  (~1.390 linhas).
- `turmoil.bin` / `turmoil.cas` / `turmoil.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 13.746 bytes; BSS
  termina em `0x36B2`, folga de pilha até `0x3FFF` nos 16 KB).
- `turmoil-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (13.499 bytes; BSS até `0x3890`, também cabe
  nos 16 KB).
- `turmoil.map` / `turmoil-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

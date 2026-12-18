# Atlantis MC-1000

Porte homebrew inspirado no clássico de defesa da cidade
submersa (Atlantis, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600, pedido de 2026-12-18). Reaproveita o motor
do Freeway/H.E.R.O./Beamrider MC-1000, que já funcionou no
aparelho: desenho incremental (sem piscada), leitura direta da
matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** a cena se lê por cor — céu e mar azuis,
  cúpulas e leito verdes, canhões e janelas amarelos, naves
  gorgonianas e o raio da morte vermelhos/amarelos piscando.
  Os alvos são largos (naves de 13–15 px, instalações de 15 px)
  e as trajetórias dos tiros são diagonais curtas, o que cabe
  nos 128 px do CG6. O RG6/HGR (256×192, 2 cores, usado no
  Missile Command) daria diagonais mais finas, mas tudo branco
  sobre preto: o raio da morte se confundiria com os tiros e a
  cidade perderia a leitura de cidade submersa. **Custo
  declarado do CG6:** diagonais em escadinha e só 4 cores.
- **Desenho incremental:** a cena (céu, superfície, mar, leito e
  as 7 instalações) é desenhada uma vez por dia; cada entidade
  apaga só a sua caixa anterior, repintando o fundo procedural
  (azul + estrelas/bolhas + superfície + leito + instalações)
  naquela caixa, e redesenha na posição nova. Nada de apagar a
  tela a cada quadro. `plot`/`rect_fast` em assembly no formato
  2 bits/pixel, reaproveitados do Freeway v2.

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

- Defenda **Atlantis**: **7 instalações** no leito do mar —
  **3 canhões** (esquerdo e direito atirando em diagonal para o
  centro, o **posto de comando central** atirando na vertical)
  e 4 cúpulas da cidade entre eles. A direção **escolhe o
  canhão** (o marcador amarelo piscando mostra o escolhido) e o
  fogo atira com ele; **um tiro por canhão** de cada vez.
- **Esquadrilhas gorgonianas** cruzam a tela em grupos de 3 a 5
  naves, na mesma altura e sentido, em **7 alturas** (3 no céu,
  4 no mar) e nos dois sentidos. Três tipos: **batedor**
  vermelho (100 pts), **cruzador** amarelo (150) e
  **bombardeiro** verde (200). Nave que atravessa escapa sem
  custo, mas conta como resolvida no dia.
- O **raio da morte** desce em diagonal, piscando
  vermelho/amarelo, rumo a uma instalação: **acerte o raio a
  tiro para interrompê-lo** (250 pts). Se a ponta chegar, a
  instalação é destruída e vira escombro — canhão perdido não
  atira mais. Se o **posto de comando** cair, **a cidade cai e
  o jogo acaba**.
- **Fim do dia:** resolvidas todas as naves do dia (22 no dia 1,
  +4 por dia, máx. 44), cada **instalação sobrevivente vale
  500 pts de bônus**, contados uma a uma na tela. Instalações
  destruídas **não são reconstruídas**: a defesa só enfraquece.
- **Dias crescentes:** mais naves, esquadrilhas mais rápidas e
  raios mais frequentes e mais rápidos, até a cidade cair.
  Recorde guardado enquanto o programa estiver ligado.
- Som AY original: tiro descendo, explosão com ruído, aviso do
  raio subindo, perda de instalação, queda do comando, fanfarra
  do fim do dia e clique do bônus.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Canhão esquerdo | `O` (ou `Y`) | esquerda (ou `Y`) |
| Canhão central (comando) | `Q` (ou `I`) | cima (ou `I`) |
| Canhão direito | `P` (ou `1`) | direita (ou `1`) |
| Atirar | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Segurar a direção mantém o canhão escolhido; segurar o fogo
repete o tiro assim que o anterior sai de tela. Não misture os
modos no meio da partida: no modo teclado, `Q` escolhe o canhão
central; no modo joystick, o mesmo ponto elétrico é o "baixo"
(sem função) e o central é o cima do joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`atlantis.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `atlantis.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `atlantis.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `atlantis-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 4 cores** e diagonais em escadinha, custo do CG6 — ver
  seção de vídeo. Um jogador só, sem escolha de dificuldade.
- O raio da morte **não sai de uma nave específica**: ele surge
  de um ponto do céu/mar em diagonal rumo à instalação alvo
  (no original ele é disparado por uma nave gorgoniana).
  Derrubar naves não cancela o raio; só acertar o próprio raio.
- Sem **instalação extra** por pontuação e sem reconstrução
  entre dias; o bônus é só o de fim de dia. A pontuação por
  tipo de nave é simplificada (não varia com a altura nem com
  o dia).
- Canhão lateral destruído: a seleção cai automaticamente para
  um canhão vivo (o central, se estiver de pé).
- A tela de título leva ~2–3 s para desenhar (custo do desenho
  em C, mesma faixa dos outros portes); durante a partida o
  desenho é incremental e o dt compensa quadros lentos (até 3
  passos por quadro).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **29/29 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (O/P/Q e esquerda/direita/cima escolhendo o canhão,
fogo atirando com cada um), esquadrilha cruzando e nave abatida
mirando pela trajetória do tiro, placar espelhado em
`MC_SCOREA`, raio da morte surgindo e interrompido a tiro,
raio não interrompido destruindo uma instalação, bônus de fim
de dia (7 × 500) avançando ao dia 2, posto de comando destruído
derrubando a cidade, fim de jogo e volta ao título.
`preview.png` e `preview-title.png` saem do framebuffer CG6
desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. Dias altos
(velocidade máxima das esquadrilhas e do raio) não são
exercitados pelo smoke.

## Arquivos

- `src/atlantis.c` — código-fonte completo e original
  (~1.420 linhas).
- `atlantis.bin` / `atlantis.cas` / `atlantis.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 14.394 bytes; BSS
  termina em `0x393A`, folga de pilha até `0x3FFF` nos 16 KB).
- `atlantis-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (14.147 bytes; BSS até `0x3B18`, também cabe nos
  16 KB da máquina base).
- `atlantis.map` / `atlantis-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

# StarMaster MC-1000

Porte homebrew inspirado no clássico StarMaster (Atari 2600, do
catálogo Top 100 do conjunto **MC 1000 Software**), recriado do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Crédito: **Marcelo Coelho Silva**.

Patrulha espacial estratégica: **mapa galáctico** de 24 setores
(6×4) com **3 bases estelares** e **esquadras inimigas avançando**
sobre elas, **warp** entre setores consumindo energia, **combate
em primeira pessoa** com mira, **escudos e energia**, **acoplagem
na base** para reabastecer e reparar, e **missão por nível de
dificuldade com avaliação final** (abates, precisão, bases
salvas, tempo, energia e patente). Reaproveita o motor dos portes
publicados (Beamrider/Battlezone): leitura direta da matriz pelo
AY-3-8910, IRQ própria de 368 Hz só contando ticks, temporização
compensada por dt e modo de jogo inicializado. O desenho é
incremental: cada nave/tiro/mira apaga só a sua caixa anterior
repintando o fundo (azul + estrelas); o HUD só redesenha valores
quando mudam; no mapa, só as células alteradas e o painel de
informações ao soltar a direção.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0 (verde/amarelo/azul/
  vermelho), bit0=0 (acesso da CPU à VRAM).
- **Por quê CG6 e não RG6:** a leitura do jogo é por cor — fundo
  azul do espaço, inimigos e ameaça vermelhos, bases e escudos
  verdes, mira/cursor/energia amarelos, no mapa e no combate. O
  RG6 (256×192, 2 cores) daria mira e estrelas mais finas, mas
  base, inimigo e jogador virariam o mesmo branco no mapa,
  justamente onde acontece a decisão estratégica. Não houve
  dúvida real entre os modos. **Custo declarado:** mira e naves
  na grade de 128 px, sem o detalhe horizontal do RG6.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`. **Cabe na máquina base de 16 KB**
  (binário de 15.913 bytes; BSS termina em `0x3F29`, pilha até
  `0x3FFF`).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA` (pontos/100) e `MC_SCOREB` (recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva e **passa dos
  16 KB** (15.666 bytes; BSS até `0x4107`): ela exige máquina
  com mais memória (expansão/32 KB) e não deve ser usada na
  máquina base. A fita principal (TLOAD) é a que cabe nos 16 KB.

## O jogo

- **Título:** esquerda/direita escolhem a dificuldade —
  **CADETE, PILOTO, CAPITAO, ALMIRANTE** — que muda o número de
  esquadras (5/7/9/12), as naves por esquadra (2–3 até 4–5), o
  ritmo de avanço sobre as bases (50 s até 25 s por setor), a
  cadência do tiro inimigo e a energia inicial (900 até 750).
- **Mapa galáctico:** você começa numa base. Verde é base,
  vermelho é esquadra (com o número de naves), a moldura amarela
  é o cursor e o traço amarelo marca o seu setor. O painel
  mostra o setor do cursor, o **custo do warp** (30 + 25 por
  setor de distância), energia, escudos, bases e inimigos
  restantes. Fogo faz warp; sem energia suficiente, o warp é
  recusado com aviso.
- **Avanço inimigo:** a cada período, cada esquadra anda um
  setor rumo à base mais próxima (a do seu setor fica e luta).
  Se uma esquadra chega a uma base **sem você presente, a base
  é destruída**. Perder as 3 bases encerra a missão em derrota.
- **Combate em primeira pessoa:** até 3 naves da esquadra em
  cena por vez (as demais entram conforme as primeiras caem),
  derivando e crescendo/encolhendo com a aproximação; as
  estrelas derivam contra a mira. **Fogo atira pela mira**
  (custa 4 de energia por tiro; 100×dificuldade pontos por
  abate; nos níveis altos algumas naves aguentam 2 tiros). As
  naves atiram de volta: o tiro inimigo é um X vermelho que
  cresce sobre o ponto onde a sua mira estava — **saia do ponto
  antes de ele fechar** ou você é atingido.
- **Escudos:** ligados, drenam 1 de energia a cada ~0,5 s e
  absorvem o impacto (escudo −14, energia −8); desligados, o
  impacto custa 30 de energia e 5 de escudo. Escudo a zero
  desliga sozinho. A mira fica verde com os escudos ligados.
- **Acoplar na base:** warp para um setor de base **sem
  inimigos** acopla e restaura energia e escudos ao máximo;
  limpar o setor de uma base também acopla. Setor limpo sem
  base volta ao mapa sozinho após ~2 s — ou abra o mapa a
  qualquer momento e fuja do combate (a esquadra fica no setor
  e volta a avançar).
- **Fim da missão:** destruir todas as naves inimigas vence;
  ficar sem energia ou perder as 3 bases derrota. A **avaliação
  final** mostra abates, tiros, precisão, bases salvas, tempo,
  energia restante, pontos (com bônus de bases, energia,
  precisão, tempo e dificuldade na vitória) e a **patente**
  alcançada, de CADETE a STARMASTER. Recorde guardado enquanto
  o programa estiver ligado.
- Som AY original: tiro, explosão, dano, warp, acoplagem,
  alerta de avanço/tiro inimigo, escudos, fanfarra de vitória
  e tema de derrota.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: cima=I, baixo=Q, esquerda=Y, direita=1, fogo=9).
As teclas extras **H** (mapa) e **B** (escudos) valem nos dois
modos; no joystick, os equivalentes são **baixo+fogo** (mapa) e
**cima+fogo** (escudos).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Título: dificuldade | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Mapa: mover cursor | `O`/`P`/`Q`/`A` | direções |
| Mapa: warp ao cursor | `M` ou espaço | botão de fogo (ou `9`) |
| Mapa: voltar sem warp | `H` | `H` (tecla) |
| Combate: mover a mira | `O`/`P`/`Q`/`A` | direções |
| Combate: atirar | `M` ou espaço | botão de fogo (ou `9`) |
| Combate: escudos on/off | `B` (ou `Q`+`M`) | cima+fogo (ou `B`) |
| Combate: abrir o mapa | `H` (ou `A`+`M`) | baixo+fogo (ou `H`) |
| Acoplado/fim: continuar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
é cima; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`starmaster.wav`** (fita em áudio,
carregamento de cerca de **2 min 33 s**).

1. Copie `starmaster.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `starmaster.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — é o esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, escolha a dificuldade com `O`/`P` ou o
   joystick e comece com **`M`** (teclado) ou com o **fogo do
   joystick** (joystick).

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`.
- **Versão alternativa (BASIC):** `starmaster-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`** — **atenção: esta versão passa
  dos 16 KB** (BSS até `0x4107`) e só serve em máquina com mais
  memória; na base de 16 KB use a principal.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Grade de 128 px** (custo do CG6): mira e naves são blocos
  coloridos, sem o detalhe do RG6 nem os instrumentos do
  original — o painel é reduzido a energia/escudos/setor/
  inimigos/bases/pontos. Um jogador só.
- **Mapa simplificado:** 24 setores, 3 bases em posições fixas
  e esquadras que avançam **por setor** (esquadras que se
  encontram somam as naves); sem os setores de meteoros, sem
  dano a sistemas individuais (computador, lasers etc.) e sem
  a sequência de acoplagem pilotada — acoplar é automático ao
  chegar à base livre, e o reparo é total e imediato.
- **Combate simplificado:** até 3 naves em cena, tiro do jogador
  instantâneo pela mira (sem projétil viajando) e um tiro
  inimigo por vez, telegrafado no ponto da mira. Não há
  velocidade de cruzeiro dentro do setor: a nave só se move
  entre setores, por warp.
- **Ritmo:** medido no smoke em ~19 quadros/s no combate; a
  temporização compensada por dt (até 10 passos de ~1/30 s por
  quadro) mantém a velocidade perto do tempo real. O desenho do
  mapa inicial e do título leva ~1–2 s (texto em C do sccz80).
- A reserva BASIC **não cabe nos 16 KB** (ver seção do modo de
  jogo); a principal (TLOAD) cabe, com folga de pilha de
  ~215 bytes.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **35/35 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, dificuldade sobe/desce, partida
nos dois modos de entrada (cursor, warp com custo de energia,
mira, tiro com abate e pontos, escudos com `B` drenando
energia, mapa com `H` e com baixo+fogo no joystick, acoplagem
restaurando energia/escudos), vitória com avaliação e volta ao
título, e derrota sem energia. `preview.png` e
`preview-title.png` saem do framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick (inclusive as teclas `H`/`B`)
no MAME4droid. Se algo sair deslocado ou sem resposta, uma foto
da tela resolve o diagnóstico.

## Arquivos

- `src/starmaster.c` — código-fonte completo e original
  (~1.600 linhas, incluindo plot/rect em assembly CG6).
- `starmaster.bin` / `starmaster.cas` / `starmaster.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.913
  bytes; BSS termina em `0x3F29`, folga de pilha até `0x3FFF`
  nos 16 KB).
- `starmaster-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.666 bytes; BSS até `0x4107`, **passa dos
  16 KB** — só para máquina com mais memória).
- `starmaster.map` / `starmaster-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), com
  `-pragma-define:CRT_ENABLE_STDIO=0` para caber nos 16 KB.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia do combate e do
  título, do framebuffer do smoke (CG6, ×4).

# Ice Hockey MC-1000

Porte homebrew inspirado no clássico do hóquei 2 contra 2
(Ice Hockey, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos principais jogos
do Atari 2600). Reaproveita o motor dos portes anteriores
(Freeway/Combat/Beamrider MC-1000), que já funcionou no
aparelho: desenho incremental (sem piscada), leitura direta da
matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x9A`:
  CSS=1, paleta **buff/ciano/magenta/laranja** — gelo buff,
  você ciano, IA magenta, tabelas, linhas, traves e disco
  laranja (com miolo magenta, para o disco não sumir sobre as
  linhas laranja).
- **Por quê CG6:** a leitura deste jogo é por cor — os dois
  times precisam ser distinguíveis num relance, sobre um gelo
  claro, com o disco visível. O RG6/HGR (256×192, 2 cores)
  daria patinadores mais finos, mas os quatro seriam todos
  brancos sobre preto: atacante, goleiro, seu time e o da IA
  só se distinguiriam pela posição. **Custo declarado do CG6:**
  metade da resolução horizontal e patinadores mais grossos.
- **Quadra vertical** (seu gol embaixo, gol da IA em cima),
  adaptação declarada: aproveita os 192 px de altura do CG6 e
  dá uma quadra mais longa para patinar do que a horizontal
  caberia nos 128 px de largura.
- **Desenho incremental:** a quadra é desenhada uma vez por
  saída; os quatro patinadores e o disco têm save-under
  (captura/restauração do fundo em assembly, caixa de 5 bytes
  de largura), apagados restaurando o fundo e redesenhados na
  posição nova. Nada de apagar a tela a cada quadro.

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
  `MC_SCOREA` (seus gols) e `MC_SCOREB` (gols da IA).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva — e, declarado,
  **não cabe nos 16 KB** (ver Arquivos): serve para máquina
  expandida/PL48. A principal (gaming/TLOAD) cabe.

## O jogo

- **Hóquei 2 contra 2 contra a IA**: cada time tem um
  **atacante** e um **goleiro**. Você controla um dos ciano
  (anel laranja nos pés) e o outro age sozinho — o goleiro
  guarda a área acompanhando o disco e sai para pegar disco
  solto e lento na frente dele; o atacante, quando você está
  no goleiro, apoia para receber o passe ou volta marcando.
- **O controle alterna**: quem pega o disco passa a ser o
  controlado (inclusive o goleiro, ao receber o passe ou pegar
  o disco na área), e o fogo sem disco, longe do portador,
  alterna manualmente entre atacante e goleiro.
- **Patinar com inércia no gelo**: as direções aceleram, soltar
  desliza longe e parar leva tempo; virar exige frear com a
  direção contrária. O disco solto também desliza, ricocheteia
  nas tabelas e nas traves (com ping) e perde velocidade
  devagar.
- **Pegar, passar, chutar**: patinar sobre o disco solto pega
  (disco rápido demais bate no corpo e desvia — no goleiro,
  vira defesa). Com o disco, **toque no fogo passa** ao
  companheiro (que pode ser interceptado no caminho) e
  **segurar e soltar o fogo chuta**, com força pelo tempo
  segurado (barra laranja nos pés) e mira no gol; segurar
  esquerda/direita mira nos cantos e segurar baixo chuta para
  trás, para aliviar a pressão.
- **Roubar com body-check**: sem o disco, fogo perto do
  portador adversário avança para a batida — acertando, o
  disco escapa solto e o atingido fica atordoado por um tempo.
  Errar deixa você deslizando para longe, com tempo de
  recuperação antes da próxima batida. A IA faz o mesmo com
  você.
- **Partida de 3 minutos**, relógio e placar no topo, saída no
  centro no começo e depois de cada gol (relógio parado na
  saída e na comemoração). Gol é o disco cruzando a linha
  entre as traves; atrás da linha, fora da boca do gol, a
  quadra é fechada e o disco ricocheteia.
- **IA**: o atacante magenta busca o disco solto, desce pelo
  corredor, recua o passe para o goleiro sob pressão, chuta na
  zona de ataque e persegue o seu portador para a batida; o
  goleiro dela acompanha o disco e repassa ao atacante.
  Vencer uma partida sobe o nível: IA mais rápida, chute mais
  forte e batida mais seguida. Empate não sobe o nível.
- Som AY original: passe, chute, batida com ruído, trave,
  defesa, apito de saída/fim, buzina do gol, fanfarra de
  vitória e tema de derrota.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Patinar | `O`/`P` lados, `Q` sobe, `A` desce | direções (ou `Y`/`1`/`I`) |
| Com disco: toque = passe | `M` ou espaço (toque) | botão de fogo (toque) |
| Com disco: segurar+soltar = chute | `M` ou espaço (segurar) | botão de fogo (segurar) |
| Sem disco, perto do portador: body-check | `M` ou espaço | botão de fogo |
| Sem disco, longe: alterna atacante/goleiro | `M` ou espaço | botão de fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
patina para cima; no modo joystick, o mesmo ponto elétrico é o
"baixo" do joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`ice-hockey.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `ice-hockey.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `ice-hockey.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`.
- **Versão alternativa (BASIC):** `ice-hockey-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`** — mas ela **passa dos 16 KB**
  (BSS até `0x40C9`): só em máquina expandida/PL48. Nos 16 KB,
  a versão que vale é a principal, por `TLOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Um jogador contra a IA** (o original é para 2 jogadores),
  sem escolha de duração (partida fixa de 3 minutos) nem de
  dificuldade inicial — a dificuldade sobe vencendo.
- **Sem regras finas do hóquei**: nada de impedimento, icing,
  faltas, penalidades, períodos ou prorrogação; empate termina
  empatado. Atrás da linha do gol, fora da boca, a quadra é
  fechada (o disco ricocheteia em vez de circular atrás do gol).
- O goleiro automático acompanha o disco lateralmente e sai
  para pegar disco solto lento, mas **não sai jogando com o
  disco**: ao pegá-lo, o controle alterna para ele e quem
  decide o passe/chute é você (se você alternar de volta para o
  atacante, ele repassa sozinho depois de um tempo).
- O passe é sempre para o companheiro (sem mirar em espaço
  vazio) e o chute mira o gol/cantos ou para trás; não há
  chute mirado em qualquer direção.
- As decisões automáticas (IA e companheiro) são tomadas em
  passos alternados para manter o ritmo do quadro; o desenho é
  incremental e o dt compensa quadros lentos (até 3 passos por
  quadro), mas o ritmo final no aparelho só o teste confirma.
- A tela de título leva alguns segundos para desenhar (custo do
  desenho em C do sccz80, mesma faixa dos outros portes).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **34/34 verificações OK**:
vídeo CG6 CSS=1 (`0x9A`), página do modo de jogo inicializada,
vetor IM1 próprio, título e quadra desenhados, partida nos
dois modos de entrada (patinar para cima/baixo/lado no teclado
e no joystick, com inércia ao soltar), relógio de 3 minutos
andando, pegar o disco solto, passe com toque e controle
alternando para o goleiro que recebeu, chute segurando o fogo
com gol e placar espelhado em `MC_SCOREA`, volta para a saída
depois do gol, body-check roubando o disco da IA, defesa do
goleiro automático, fogo longe alternando o controle, IA
chutando no seu gol, fim de partida com vitória subindo a
dificuldade e volta ao título. `preview.png` e
`preview-title.png` saem do framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico.

## Arquivos

- `src/ice-hockey.c` — código-fonte completo e original
  (~1.700 linhas).
- `ice-hockey.bin` / `ice-hockey.cas` / `ice-hockey.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.851 bytes;
  BSS termina em `0x3EEB`, folga de pilha de ~276 bytes até
  `0x3FFF` nos 16 KB — **cabe nos 16 KB**).
- `ice-hockey-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.604 bytes; BSS até `0x40C9`, **passa dos
  16 KB**, só para máquina expandida/PL48).
- `ice-hockey.map` / `ice-hockey-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

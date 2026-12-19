# Subterranea MC-1000

Porte homebrew inspirado no clássico do submarino nas cavernas
subterrâneas (Subterranea, Atari 2600), recriado do zero em C
para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos
e sons são originais — nenhum código ou gráfico do cartucho
original foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos jogos do Atari
2600). Reaproveita o motor dos portes anteriores do conjunto
(Freeway/H.E.R.O./Beamrider MC-1000): desenho incremental (sem
piscada), leitura direta da matriz pelo AY-3-8910, IRQ própria de
368 Hz só contando ticks, temporização compensada por dt e modo
de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** a leitura deste jogo é por cor — água azul,
  rocha verde, submarino, tesouro e chave amarelos, criaturas e
  portão vermelhos, cristal verde sobre a água. A caverna é um
  corredor de cerca de 50 px que cabe nos 128 px do CG6. O
  RG6/HGR (256×192, 2 cores) daria paredes mais finas, mas
  tesouro (pegar), criatura (atirar/evitar), barreira (destruir)
  e portão (abrir com a chave) ficariam todos brancos sobre
  preto, justamente as decisões do mergulho. **Custo declarado
  do CG6:** sprites mais grossos e paredes em degraus de 16 px.
- **Rolagem vertical incremental:** quando a câmera anda, a VRAM
  da área de jogo é deslocada com `memmove` (linhas inteiras) e
  só a faixa exposta é repintada; cada entidade móvel apaga só a
  sua caixa anterior, repintando o fundo procedural (água,
  paredes, superfície, portão) naquela caixa. Nada de apagar a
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
  `MC_SCOREA` (pontos/100) e `MC_SCOREB` (recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização. **Ela passa dos 16 KB** (ver
  Arquivos): numa máquina de 16 KB, use a principal (TLOAD).

## O jogo

- Você pilota um **submarino** que mergulha de uma superfície
  com céu e água para uma **caverna sinuosa com rolagem
  vertical** (768 px de profundidade por nível, gerada por
  nível). As paredes bloqueiam a passagem; bater nelas só
  encosta, não tira vida.
- **Torpedos** horizontais na direção para a qual o submarino
  aponta (último lado usado), até 3 em voo. **Peixes** patrulham
  a caverna (100 pts, 1 torpedo) e **águas-vivas** sobem e
  descem soltando **bolhas** contra você (200 pts, 2 torpedos).
  Encostar em criatura ou bolha custa uma vida.
- **Barreiras de rocha** bloqueiam trechos do corredor: 3
  torpedos as destroem (50 pts) — ou contorne pelo vão que
  sobrar ao lado delas.
- **Tesouros** (250 pts) e **cristais** (150 pts) estão
  espalhados pela caverna. A **chave** (100 pts) fica em
  profundidade intermediária e **abre o portão** vermelho do
  fundo ao encostar nele com ela (200 pts). Atrás do portão fica
  a **câmara do tesouro**: chegar lá fecha o nível com bônus de
  500 pts + oxigênio restante/10 e desce para o nível seguinte.
- **Oxigênio limitado:** a barra O2 do topo gasta durante todo
  o mergulho e **só recarrega na superfície** (volte ao ar antes
  de zerar; abaixo de ~20% soa um alarme). Sem oxigênio, perde
  uma vida e renasce na superfície — chave, portão e coletas do
  nível ficam como estavam.
- **3 vidas**, vida extra a cada **10.000 pts** (máx. 5).
  Níveis mais fundos: caverna mais estreita, mais criaturas
  (8 no nível 1, até 13), peixes mais rápidos do nível 3 e
  oxigênio gastando mais rápido do nível 4, com tanque um pouco
  menor. Recorde guardado enquanto o programa estiver ligado.
- Som AY original: torpedo, explosão com ruído, coleta subindo,
  morte, fanfarra de portão/nível, vida extra e clique de
  impacto/alarme de oxigênio.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Navegar | `O`/`P` lados, `Q` sobe, `A` desce | quatro direções |
| Torpedo | `M` ou espaço | botão de fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo" do
joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`subterranea.wav`** (fita em áudio,
carregamento de cerca de **2 min 35 s**).

1. Copie `subterranea.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `subterranea.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `subterranea-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Atenção: esta reserva passa dos
  16 KB (BSS até `0x412A`) e pode não caber na máquina de
  16 KB — a principal (TLOAD) é a que cabe.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 4 cores**, sprites grossos e paredes em degraus de
  16 px, custo do CG6 — ver seção de vídeo. Sem o efeito de
  escuridão/profundidade do original: a caverna inteira é
  visível na faixa da tela.
- Um nível é um mergulho de 768 px com **um portão e uma
  chave**; não há câmaras laterais nem mapa — a caverna é um
  corredor único gerado por nível, e a chave fica no caminho,
  não numa câmara separada.
- O torpedo só vai **na horizontal** (direção do submarino);
  criatura acima ou abaixo exige alinhar a profundidade.
  Barreira não fecha o corredor inteiro: sempre sobra um vão
  para contornar sem gastar torpedo.
- A água-viva atira bolha só na horizontal, na altura dela;
  peixe não atira. Um jogador só, sem escolha de dificuldade.
- O ritmo fica **abaixo dos 30 passos/s** ideais no desenho em
  C do sccz80 (a rolagem e os sprites custam); o dt compensa
  quadros lentos (até 3 passos por quadro), então a velocidade
  do jogo se mantém, com movimento menos suave. A tela de título
  e as trocas de nível levam ~1–3 s para desenhar.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **33/33 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (navegar nas quatro direções e atirar no teclado e no
joystick), mergulho com rolagem da câmera, oxigênio gastando no
fundo e recarregando na superfície, tesouro coletado com placar
espelhado em `MC_SCOREA`, barreira destruída a torpedos,
criatura abatida, chave coletada abrindo o portão, câmara do
tesouro avançando ao nível 2 com ar renovado, morte sem
oxigênio, fim de jogo e volta ao título. `preview.png` e
`preview-title.png` saem do framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. A vida extra
e os níveis 3+ (peixe rápido, oxigênio acelerado) não são
exercitados pelo smoke.

## Arquivos

- `src/subterranea.c` — código-fonte completo e original
  (~1.460 linhas).
- `subterranea.bin` / `subterranea.cas` / `subterranea.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.948 bytes;
  BSS termina em `0x3F4C`, folga de pilha até `0x3FFF` nos
  16 KB — **cabe**).
- `subterranea-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.701 bytes; BSS até `0x412A` — **passa dos
  16 KB**, declarada acima).
- `subterranea.map` / `subterranea-basic.map` — símbolos do
  build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

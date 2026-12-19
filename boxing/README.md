# Boxing MC-1000

Porte homebrew inspirado no clássico do boxe visto de cima
(Boxing, Atari 2600/Activision, 1980), recriado do zero em C
para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Crédito: **Marcelo Coelho
Silva**.

Conjunto **MC 1000 Software** (conversões dos principais
jogos do Atari 2600). Reaproveita o motor dos portes
anteriores (Freeway/Combat/Ice Hockey MC-1000), que já
funcionou no aparelho: desenho incremental (sem piscada),
leitura direta da matriz pelo AY-3-8910, IRQ própria de
368 Hz só contando ticks, temporização compensada por dt e
modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta
  em `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 =
  0x9A`: CSS=1, paleta **buff/ciano/magenta/laranja** — lona
  buff, você ciano, IA magenta, cordas, avental, cabeça e
  braços laranja, luvas e tronco da cor de cada lutador.
- **Por quê CG6:** a leitura deste jogo é por cor — os dois
  lutadores precisam ser distinguíveis num relance sobre a
  lona, com as luvas visíveis no meio da troca de socos. O
  RG6/HGR (256×192, 2 cores) daria lutadores mais finos,
  mas os dois seriam brancos sobre preto e só a posição
  diria quem é quem. **Custo declarado do CG6:** metade da
  resolução horizontal e lutadores mais grossos. Não houve
  dúvida real entre os modos, então não há versão RG6.
- **Ringue mais alto que largo** (você embaixo, IA em cima),
  adaptação declarada: aproveita os 192 px de altura do CG6
  e dá espaço de recuo e de encurralar nas cordas que um
  ringue quadrado nos 128 px de largura não daria.
- **Desenho incremental:** o ringue é desenhado uma vez por
  luta; os dois lutadores têm save-under (captura/restauração
  do fundo em assembly, caixa de 40×37 px deslocada para o
  rumo do soco, para cobrir o braço estendido), apagados
  restaurando o fundo e redesenhados só quando algo muda na
  tela. Nada de apagar a tela a cada quadro.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000
  -subtype=gaming` (startup=2): carregamento por **TLOAD**,
  origem `0x0100`, entrada em `0x0200`, página de variáveis
  de sistema do modo de jogo em `0x0100`–`0x01FF`.
- Na partida, o jogo **reinicializa essa página** nos
  valores seguros do cabeçalho do crt0: música/shape
  desligados com `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como
  `RET`, `MC_KEY0` sem tecla pendente, placares zerados — e
  **espelha o placar** em `MC_SCOREA` (seus pontos) e
  `MC_SCOREB` (pontos da IA).
- Os serviços da **IRQ da ROM** (música, shape, teclado)
  **não são encadeados**: eles mexem no AY-3-8910 e na tela
  no meio do quadro e foram contribuintes da piscada/entrada
  morta da v1 do Freeway. A IRQ de 368 Hz é própria (só
  conta ticks) e entrada, som e desenho são diretos no
  hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva — e,
  declarado, **não cabe nos 16 KB** (ver Arquivos): serve
  para máquina expandida/PL48. A principal (gaming/TLOAD)
  cabe.

## O jogo

- **Boxe visto de cima contra a IA**: os dois lutadores se
  encaram sempre, andam livremente pelo ringue e socam com
  o braço mais próximo do adversário, alternando os braços.
  **Segurar o fogo faz combinação** de socos, como no
  original; socando, anda-se mais devagar.
- **Pontuação pela distância**, como no original: **jab
  longo vale 1 ponto, soco de potência de perto vale 2**.
  Aqui a distância é a efetiva no auge do soco, e o
  **movimento conta**: avançar sobre o adversário encurta a
  distância (alcança mais longe e facilita o soco de 2),
  recuar alonga. Longe demais, o soco é no vento.
- **Round único de 2 minutos**, relógio e placar no topo.
  **100 pontos é nocaute** e a luta acaba na hora, com o
  perdedor caído no ringue; senão, ao fim do tempo, vence
  quem tiver mais pontos (**decisão**), e empate é empate.
  Sem quedas contadas, sem bloqueio e sem rounds seguintes,
  como no original.
- **Cada soco que acerta empurra o adversário** para longe
  do soco e o deixa atordoado por um instante (estrelas na
  cabeça). **Encurralado nas cordas**, ele não tem para
  onde recuar, fica atordoado por mais tempo e vira alvo de
  sequência — a estratégia clássica de jabear até as cordas
  e descarregar de perto funciona. Para a sequência não ser
  infinita, a IA escapa de lado depois de dois socos
  seguidos presa nas cordas (adaptação declarada).
- **IA**: avança fechando o ângulo, circula na distância de
  jab, cola para o soco de potência nos níveis mais altos,
  recua depois de bater ou apanhar, **contra-ataca** quando
  você soca no vento perto dela, aperta o ritmo quando está
  atrás no placar, fica cautelosa quando está na frente e
  **cansa no segundo minuto** (nos níveis baixos), como o
  manual do original descrevia o adversário do computador.
- **Revanche mais difícil**: vencer uma luta sobe o nível
  (até 6) — IA mais rápida, socando mais seguido e colando
  para o soco de 2 pontos. Empate e derrota não sobem o
  nível.
- Som AY original: jab, soco de potência mais grave, vento
  do soco errado, sino de início/nocaute/fim, fanfarra de
  vitória e tema de derrota.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1**
(linha Y1 da matriz: sobe=I, desce=Q, esquerda=Y, direita=1,
fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Andar pelo ringue | `O`/`P` lados, `Q` sobe, `A` desce | direções (ou `Y`/`1`/`I`) |
| Socar (segurar = combinação) | `M` ou espaço | botão de fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da luta: no modo teclado, `Q`
anda para cima; no modo joystick, o mesmo ponto elétrico é
o "baixo" do joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da
máquina/DIP switches do MAME a opção **"JOYSTICK A (P1)
keyboard mapping" = On**: sem ela o joystick 1 não entra na
matriz e nenhum código do jogo consegue ligá-la de dentro. O
teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`boxing-atari.wav`** (fita em áudio,
carregamento de cerca de **2 min 34 s**).

1. Copie `boxing-atari.wav` para a pasta
   **`MAME4droid/roms`** do celular (nome exato, sem sufixo
   `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `boxing-atari.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde
   carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play
  depois do `TLOAD`.
- **Versão alternativa (BASIC):** `boxing-atari-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê
  Play e, no prompt `OK`, digite **`RUN`** — mas ela
  **passa dos 16 KB** (BSS até `0x408F`): só em máquina
  expandida/PL48. Nos 16 KB, a versão que vale é a
  principal, por `TLOAD`.

O `.cas` é o mesmo programa para outros emuladores; no
MAME, `.wav`. As fitas foram geradas com `-Cz--fast`
(timing rápido, para emulador); para hardware real,
recompilar sem esse flag.

## Limites declarados

- **Um jogador contra a IA** (o original também tinha modo
  de 2 jogadores), sem as chaves de dificuldade/handicap do
  console — a dificuldade sobe vencendo, até o nível 6.
- **Ringue retangular** (mais alto que largo) e lutadores
  sempre se encarando, com o soco resolvido pela distância
  efetiva entre os centros: não há mira manual do soco nem
  desvio por abaixar — desviar é sair do alcance ou fazer o
  adversário socar no vento.
- A IA escapa de lado das cordas depois de dois socos
  seguidos encurralada, para a sequência nas cordas não ser
  infinita; você, encurralado, escapa andando de lado por
  conta própria.
- As decisões da IA são tomadas em passos alternados para
  manter o ritmo do quadro; o desenho é incremental e o dt
  compensa quadros lentos (até 3 passos por quadro). No
  emulador Z80 do smoke o jogo roda a cerca de 20 passos/s
  em vez dos 30 de projeto, então o round pode durar mais
  que 2 minutos de relógio — o ritmo final no aparelho só o
  teste confirma.
- A tela de título leva alguns segundos para desenhar
  (custo do desenho em C do sccz80, mesma faixa dos outros
  portes).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do
reg7 imposta (começando errada de propósito), porta `0x80`
e IRQ de 368 Hz, e lê variáveis do `.map`. **40/40
verificações OK**: vídeo CG6 CSS=1 (`0x9A`), página do modo
de jogo inicializada, vetor IM1 próprio, título e ringue
desenhados, luta nos dois modos de entrada (andar nas
quatro direções no teclado e no joystick, socar com o
fogo), relógio de 2 minutos andando, jab longo de 1 ponto
com empurrão e placar espelhado em `MC_SCOREA`, soco de
perto de 2 pontos, soco no vento sem pontuar e com
contra-ataque da IA, combinação segurando o fogo, IA presa
nas cordas sem atravessá-las e escapando de lado, IA
avançando, socando e pontuando, nocaute aos 100 subindo a
dificuldade da revanche, decisão pelo placar, empate sem
subir o nível e volta ao título. `preview.png` e
`preview-title.png` saem do framebuffer CG6 desse teste,
capturados na virada do quadro e conferidos visualmente.

**O que ele não prova:** carga da fita, cores exatas, ritmo
e som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular
confirma. Se a imagem sair deslocada, em modo errado ou o
controle não responder, uma foto da tela resolve o
diagnóstico.

## Arquivos

- `src/boxing-atari.c` — código-fonte completo e original
  (~1.600 linhas).
- `boxing-atari.bin` / `boxing-atari.cas` /
  `boxing-atari.wav` — principal (modo de jogo/TLOAD,
  origem `0x0100`, 15.793 bytes; BSS termina em `0x3EB1`,
  folga de pilha de ~335 bytes até `0x3FFF` nos 16 KB —
  **cabe nos 16 KB**).
- `boxing-atari-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.546 bytes; BSS até `0x408F`, **passa
  dos 16 KB**, só para máquina expandida/PL48).
- `boxing-atari.map` / `boxing-atari-basic.map` — símbolos
  do build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local
  do projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80
  genérico.
- `preview.png` / `preview-title.png` — prévia da luta e do
  título, do framebuffer do smoke (CG6, ×4).

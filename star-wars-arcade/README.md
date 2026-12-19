# Star Wars: The Arcade Game MC-1000

Porte homebrew inspirado no clássico Star Wars: The Arcade Game
(Atari 2600, Parker Bros., do catálogo Top 100 do conjunto
**MC 1000 Software**), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
nem arte do filme foi copiado. Crédito: **Marcelo Coelho Silva**
(também na tela de título).

O ataque em três fases, em primeira pessoa e arame (wireframe):
caças TIE no espaço, torres e passagens na superfície e a
trincheira com barreiras e o orifício de exaustão para o tiro
final. A **mira se move pela tela** e o tiro sai onde ela está.
Reaproveita o motor do Battlezone MC-1000: leitura direta da
matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado. O
desenho é incremental: a cena é uma lista de segmentos desenhada
em XOR — a cada quadro a lista anterior é redesenhada para
apagar e a nova é desenhada, nunca a tela toda; moldura, fundo
de cada fase e HUD são estáticos/só quando mudam.

## Vídeo: modo RG6/HGR do MC6847

- **RG6: 256×192, 2 cores, 1 bit por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x9E`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`111` (RG6), bit1 CSS=1 (branco sobre preto;
  CSS=0 seria verde sobre verde-escuro), bit0=0 (acesso da CPU
  à VRAM, como no Freeway v2 testado no aparelho).
- **Por quê RG6 e não CG6:** o jogo é, na origem, vetorial em
  primeira pessoa sobre fundo escuro. A resolução horizontal de
  256 (contra 128 do CG6) dá mira, caças, torres e trincheira
  legíveis a distância e linhas finas de perspectiva. Não houve
  dúvida real entre os modos: a cena pede resolução, não cor.
  **Custo declarado: só 2 cores** (branco/preto), como no
  Battlezone e no Missile Command.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`. **Cabe na máquina base de 16 KB**
  (BSS termina em `0x3EBC`, pilha até `0x3FFF`).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA` (pontos/10) e `MC_SCOREB` (recorde/10).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva e **passa dos
  16 KB** (BSS até `0x409A`): ela exige máquina com mais memória
  (expansão/32 KB) e não deve ser usada na máquina base. A fita
  principal (TLOAD) é a que cabe nos 16 KB.

## O jogo

Você pilota em **primeira pessoa**; as direções movem a **mira**
pela tela e o fogo atira onde ela está (segurar o fogo repete,
~2 tiros/s). **Escudos são as vidas: 6 no início**, escudo extra
a cada **10.000 pontos** e ao fechar cada volta (teto de 9).
Recorde guardado enquanto o programa estiver ligado.

- **Fase 1 — caças no espaço:** caças em arame (bola central e
  dois painéis) surgem longe, tecem de um lado para o outro,
  aproximam-se crescendo e atiram. Cota da volta 1: **8 caças**
  (200 pontos cada). Caça que passa colado no centro bate nos
  escudos; os demais escapam e outro surge no lugar.
- **Fase 2 — superfície:** voo sobre a grade da superfície, com
  **torres** (300 pontos, cota de **6** na volta 1) que atiram e
  **passagens** — paredes com abertura que é preciso atravessar
  com a mira dentro da abertura (100 pontos; fora dela, um
  escudo). Raspar numa torre ao passar também custa escudo.
- **Fase 3 — a trincheira:** paredes em perspectiva com torres
  que atiram, **barreiras** (4 na volta 1) com abertura à
  esquerda, à direita, em cima ou embaixo — atravessar pela
  abertura vale 100 pontos, bater custa um escudo. Depois da
  última barreira surge o **orifício de exaustão** no fundo:
  acertar o tiro final vale **5.000 pontos**, devolve um escudo
  e fecha a volta. Se o orifício passar sem o tiro, custa um
  escudo e ele volta para nova tentativa.
- **Tiros inimigos** são losangos que crescem vindo na sua
  direção, mirados na posição da sua mira no instante do
  disparo: **mover a mira para fora do ponto** desvia, e atirar
  neles os abate (50 pontos). Acerto custa um escudo, com ~3 s
  de invulnerabilidade em seguida (a mira pisca).
- **Dificuldade por volta completa:** cotas maiores (fase 1:
  6+2×volta; fase 2: 5+volta; barreiras: 3+volta, máx. 9), mais
  inimigos simultâneos (2, depois 3 e 4), tiros inimigos mais
  frequentes e rápidos.
- Som AY original: tiro, tiro inimigo, explosões com ruído,
  impacto nos escudos, fanfarras de fase/volta e o tiro final.
  Sem tema musical nem vozes do original.

### Simplificações declaradas

Um jogador só, sem as opções de dificuldade do cartucho; a
evasão é só pela mira (o tiro inimigo trava no ponto onde a mira
estava, e as passagens/barreiras conferem a posição da mira ao
atravessar); valores de pontos e cotas são próprios, na mesma
estrutura de três fases e voltas crescentes; errar o orifício
repete a tentativa na mesma trincheira em vez de encerrar o
ataque.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: cima=I, baixo=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover a mira | `O`/`P` esquerda/direita, `Q` cima, `A` baixo | direções |
| Atirar | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
é mira para cima; no modo joystick, o mesmo ponto elétrico é o
"baixo" (mira para baixo).

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`starwars.wav`** (fita em áudio,
carregamento de cerca de **2 min 31 s**).

1. Copie `starwars.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `starwars.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — é o esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`.
- **Versão alternativa (BASIC):** `starwars-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`** — **atenção: esta versão passa
  dos 16 KB** (BSS até `0x409A`) e só serve em máquina com mais
  memória; na base de 16 KB use a principal.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 2 cores** (branco/preto), custo do RG6 — ver seção de
  vídeo. Um jogador só, sem opções de dificuldade.
- **Ritmo de quadros do desenho vetorial:** medido no smoke em
  **~5 quadros/s** na fase 1 (cenas mais cheias custam mais). A
  temporização compensada por dt (até 10 passos de ~1/30 s por
  quadro) mantém a velocidade do jogo perto do tempo real, mas o
  movimento é mais saltado que o original. A entrada é lida uma
  vez por quadro: **segure** o fogo/direção em vez de só tocar.
- A cena tem teto de **72 segmentos** por quadro: numa vista
  muito cheia (3–4 caças e tiros ao mesmo tempo), os últimos
  itens da lista (explosão/traçantes) podem ficar de fora
  daquele quadro; a mira é desenhada primeiro e nunca some.
  Segmentos que se cruzam em XOR podem deixar falhas de 1 pixel
  nos cruzamentos, e o fundo estático pode piscar onde a cena
  passa por cima.
- A perspectiva é por escala tabelada por profundidade (não
  projeção 3D exata): objetos muito próximos ou nas bordas
  podem deformar um pouco. Sem remoção de linhas ocultas: o
  arame mostra todas as arestas, como no arcade vetorial.
- A reserva BASIC **não cabe nos 16 KB** (ver seção do modo de
  jogo); a principal (TLOAD) cabe, com folga de pilha de ~320
  bytes.
- A tela de título leva ~2 s para desenhar (custo do desenho
  em C do sccz80, mesma faixa dos jogos anteriores).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **31/31 verificações OK**:
vídeo RG6 (`0x9E`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (mira nos quatro sentidos e tiro no teclado e no
joystick, com o bit Q como baixo no modo joystick), caça
derrubado na fase 1, torre e passagem na fase 2, barreira
atravessada e outra batida custando escudo na fase 3, orifício
aparecendo e tiro final fechando a volta (5.000 pontos, volta
2), e fim de jogo com volta ao título. `preview.png` e
`preview-title.png` saem do framebuffer RG6 desse teste e foram
conferidos visualmente.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick no MAME4droid — e o RG6 segue
sem confirmação no aparelho do Marcelo (o Missile Command,
primeiro em RG6, também aguarda esse teste). Se a imagem sair
verde, deslocada ou em modo errado, uma foto da tela resolve o
diagnóstico.

## Arquivos

- `src/starwars.c` — código-fonte completo e original
  (~1.550 linhas, incluindo modelos em arame e linha DDA em
  assembly do motor do conjunto).
- `starwars.bin` / `starwars.cas` / `starwars.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.804
  bytes; BSS termina em `0x3EBC`, folga de pilha até `0x3FFF`
  nos 16 KB).
- `starwars-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.557 bytes; BSS até `0x409A`, **passa dos
  16 KB** — só para máquina com mais memória).
- `starwars.map` / `starwars-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (RG6 branco/preto, ×3).

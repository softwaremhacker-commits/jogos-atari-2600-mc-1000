# Star Wars: The Empire Strikes Back MC-1000

Porte homebrew inspirado no clássico da defesa da base gelada
(Star Wars: The Empire Strikes Back, Atari 2600), recriado do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais — nenhum código ou
gráfico do cartucho original, nem arte do filme, foi copiado.
Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos principais jogos
do Atari 2600). Reaproveita o motor do Freeway/H.E.R.O./
Pitfall!/Beamrider MC-1000, que já funcionou no aparelho:
desenho incremental (sem piscada), leitura direta da matriz
pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x9A`:
  gráfico, GM=`110` (CG6), CSS=1 — paleta **buff / ciano /
  magenta / laranja**, escolhida deliberadamente: é a única
  das duas paletas do CG6 com um tom claro para a neve e a
  blindagem (buff) e um azul para o céu (ciano).
- **Por quê CG6:** aqui a cor é a cena e a informação — neve e
  blindagem buff, céu ciano, montanhas, contornos e tiros
  inimigos magenta, speeder, tiros do jogador e o **ponto
  fraco laranja piscante**. O RG6/HGR (256×192, 2 cores) daria
  um caminhante mais detalhado, mas tudo buff sobre preto:
  neve, blindagem, speeder e ponto fraco seriam o mesmo tom,
  e o ponto fraco só se distinguiria piscando. Sem dúvida
  real de modo: CG6/CSS=1 é o certo para esta cena.
  **Custo declarado do CG6:** campo de 128 px, caminhante de
  48 px de largura e pernas grossas.
- **Desenho incremental:** o cenário (céu, flocos, montanhas,
  neve, gerador) é desenhado uma vez; cada entidade apaga só
  a sua caixa anterior, repintando o fundo procedural naquela
  caixa (o topo das montanhas vem de uma tabela pré-calculada
  por coluna, para o apagamento caber no quadro). Nada de
  apagar a tela a cada quadro. `plot`/`rect_fast` em assembly
  no formato 2 bits/pixel, reaproveitados do Freeway v2.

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

- Você pilota o **snowspeeder** sobre a neve, à frente do
  **gerador de escudo** (cúpula à direita). **Caminhantes
  gigantes** surgem à esquerda e **marcham para o gerador**,
  atirando no speeder pelo caminho. Se um caminhante chega ao
  gerador, ele para e **atira no escudo**: cada tiro tira 1
  dos **3 pontos de escudo**; escudo zerado é **base perdida**
  e fim de jogo, tenha vidas ou não.
- **Atirar:** o speeder vira para o lado do último movimento
  horizontal e atira nesse rumo (segurar o fogo repete).
  Tiro no **corpo** = 1 de dano e 10 pts; tiro na **cabeça**
  = 2 de dano e 25 pts; pernas são blindadas (o tiro para
  nelas). Derrubar um caminhante vale **300 pts**. A
  integridade dele aparece nos pontinhos sobre o corpo.
- **Ponto fraco piscante:** o quadrado laranja/magenta na
  lateral do corpo (posição varia a cada caminhante).
  **Um tiro nele derruba o caminhante na hora: 500 pts.**
  O tiro precisa ir exatamente na altura dele — nessa faixa
  de altura ele atravessa a silhueta até o ponto fraco.
- **Dano ao speeder:** tiro inimigo ou colisão com o
  caminhante sobe o dano (barras DANO no HUD). Dano 1: tiro
  mais lento; dano 2: voo vertical lento e fumaça; dano 3:
  voo lento e tiro bem lento; **dano 4 derruba** e custa uma
  vida. **Pousar na neve** (descer até o chão) **repara 1
  nível a cada ~1,5 s**; subir decola. Pousado você não atira
  e **um tiro inimigo destrói o speeder** — repare longe dos
  caminhantes.
- **Relógio dos transportes:** cada onda tem **75 s** de
  relógio (TEMPO no HUD). Se ele zerar com o gerador de pé,
  os transportes escaparam: **+1.000 pts** e próxima onda.
  Derrubar todos os caminhantes antes vale **10 pts por
  segundo restante**. Entre ondas o speeder e o escudo são
  reparados por completo.
- **Ondas crescentes:** onda 1 tem 3 caminhantes (+1 por
  onda), no máximo 2 na tela; nas ondas seguintes eles têm
  mais blindagem, marcham e atiram mais rápido e surgem mais
  perto um do outro. **3 vidas**, vida extra a cada
  **10.000 pts** (máx. 5). Recorde guardado enquanto o
  programa estiver ligado.
- Som AY original: tiro, impacto na blindagem, explosão,
  ponto fraco, dano/morte, pouso/reparo, alarme do gerador,
  onda limpa e vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Voar | `O`/`P` lados, `Q` sobe, `A` desce | direções |
| Atirar | `M` ou espaço | botão de fogo |
| Pousar / decolar | descer até a neve / `Q` | baixo até a neve / cima |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`empire.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `empire.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `empire.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `empire-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Campo fixo de uma tela** (128 px): sem rolagem do campo de
  batalha nem radar; o gerador fica sempre à direita e os
  caminhantes sempre marcham da esquerda para ele. No máximo
  **2 caminhantes na tela** ao mesmo tempo.
- O tiro é **só horizontal**, no rumo para o qual o speeder
  está virado; não há tiro diagonal nem cabo de reboque para
  derrubar caminhante enrolando as pernas.
- O dano é em **4 níveis com efeitos fixos** (tiro/voo mais
  lentos), sem os subsistemas separados do original
  (direção, canhões, radar). Pousado, um tiro destrói.
- O caminhante derrubado **afunda e explode**; não há animação
  de queda de lado. As pernas marcham em fases simples, sem
  articulação completa de joelho.
- O relógio conta **passos de jogo** (75 s nominais a 30
  passos/s); com dois caminhantes na tela o desenho em C roda
  abaixo do ritmo nominal e o dt compensa até 3 passos por
  quadro, então a onda pode durar mais que 75 s de relógio.
  A tela de título também leva alguns segundos para desenhar
  (custo do desenho em C do sccz80, mesma faixa dos outros
  portes). Um jogador só, sem escolha de dificuldade.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **34/34 verificações OK**:
vídeo CG6/CSS=1 (`0x9A`), página do modo de jogo inicializada,
vetor IM1 próprio, título desenhado, partida nos dois modos de
entrada (voar nas 4 direções e atirar no teclado e no
joystick), caminhante marchando para o gerador, tiros no corpo
tirando HP e pontuando, ponto fraco derrubando com um tiro
(+500), pouso na neve reparando o dano nível a nível e
decolagem, tiro do caminhante danificando o speeder, relógio
zerado avançando a onda com bônus, escudo zerado perdendo a
base, dano 4 derrubando e fim de jogo com volta ao título.
`preview.png` e `preview-title.png` saem do framebuffer CG6
desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. O
caminhante atirando no gerador já encostado nele e a vida
extra não são exercitados pelo smoke (o escudo é zerado por
poke).

## Arquivos

- `src/empire.c` — código-fonte completo e original
  (~1.600 linhas).
- `empire.bin` / `empire.cas` / `empire.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.468 bytes; BSS
  termina em `0x3D6C`, folga de pilha até `0x3FFF` nos
  16 KB).
- `empire-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.221 bytes; BSS até `0x3F4A` — também
  cabe nos 16 KB, com folga menor).
- `empire.map` / `empire-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

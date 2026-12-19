# Tennis MC-1000

Porte homebrew inspirado no clássico do tênis em perspectiva
(Tennis, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva** (também na tela
de título).

Conjunto **MC 1000 Software** (conversões dos principais jogos
do Atari 2600). Reaproveita o motor dos portes anteriores
(Freeway/Ice Hockey MC-1000), que já funcionou no aparelho:
desenho incremental (sem piscada), leitura direta da matriz
pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho** — entorno
  verde, quadra azul em perspectiva, linhas amarelas, você
  vermelho, IA amarela e bola vermelha com sombra verde no
  chão (é pela sombra que se lê onde a bola vai cair).
- **Por quê CG6:** a quadra em perspectiva cabe nos 128 px de
  largura (o fundo estreita, os jogadores e a bola encolhem
  com a distância), e a leitura deste jogo é por cor — você, a
  IA e a bola precisam se distinguir num relance sobre a
  quadra. O RG6/HGR (256×192, 2 cores) daria linhas de quadra
  mais finas, mas os dois jogadores, a rede e a bola seriam
  todos brancos sobre preto: quem é quem só pela posição, e a
  bola sumiria sobre as linhas. **Custo declarado do CG6:**
  metade da resolução horizontal e linhas mais grossas.
- **Desenho incremental:** a quadra é desenhada uma vez por
  ponto; os dois jogadores e a bola (com a sombra) têm
  save-under (captura/restauração do fundo em assembly, caixa
  de 5 bytes de largura), apagados restaurando o fundo e
  redesenhados na posição nova. Nada de apagar a tela a cada
  quadro.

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
  tecla pendente, placares zerados — e **espelha os games** em
  `MC_SCOREA` (seus games) e `MC_SCOREB` (games da IA).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva — e, declarado,
  **não cabe nos 16 KB** (ver Arquivos): serve para máquina
  expandida/PL48. A principal (gaming/TLOAD) cabe.

## O jogo

- **Tênis em perspectiva contra a IA**: você embaixo
  (vermelho), a IA no fundo (amarela), quadra de simples com
  linhas de duplas desenhadas, rede com postes, quadrados de
  saque e marca central. O placar no topo mostra games e
  pontos dos dois, os sets no centro e um ponto amarelo ao
  lado de quem saca.
- **Saque alternado a cada game**, do lado certo conforme o
  ponto (deuce/ad), para o quadrado diagonal. No seu saque,
  você se posiciona junto à linha de fundo e aperta o fogo:
  esquerda/direita mira nos cantos do quadrado, cima é saque
  forte (mais rápido e arriscado), baixo é saque seguro.
  Falta (rede ou fora do quadrado) dá **segundo saque** mais
  seguro; falta dupla perde o ponto. A IA saca sozinha depois
  de uma pausa, mirando nos cantos. Quem recebe **não pode
  volear o saque** — tem de esperar o quique, como na regra.
- **Rebatida automática ao encostar na bola** (voleio vale no
  rally): a direção sai do seu movimento no contato —
  esquerda/direita mira no canto daquele lado, sem direção a
  bola vai longe da IA, **cima é lob** fundo e alto, **baixo é
  curta** flutuando junto à rede e **fogo no contato é força**
  (mais rápida e com mais risco de sair); perto da rede com a
  bola alta, fogo vira **smash**. Chegar esticado, correndo ou
  com a bola baixa aumenta o erro: a bola pode sair ou pegar
  na rede.
- **Bola fora/rede**: primeiro quique fora das linhas de
  simples (ou no próprio campo) e cruzamento da rede baixo
  demais perdem o ponto; segundo quique no campo adversário
  ganha o ponto — saque sem toque do recebedor é **ace**.
  Volear uma bola que sairia mantém o ponto vivo.
- **Contagem oficial**: 15/30/40, vantagem e deuce sem limite,
  game com 4 pontos e diferença de 2, **set de 6 games com
  diferença de 2** e partida em **melhor de 3 sets**. O saque
  alterna a cada game, inclusive atravessando os sets.
- **IA que melhora a cada set**: a cada set jogado (ganho ou
  perdido) ela reage mais rápido, corre mais, lê melhor onde a
  bola vai cair, rebate mais rápido e erra menos; ela busca a
  bola, volta para a base, lobba por cima de quem sobe à rede
  e às vezes bate atrás de você. Vencer a partida sobe o nível
  base da próxima.
- Som AY original: saque, rebatida, quique, rede, falta, ponto,
  game/set, ace, fanfarra de vitória e tema de derrota.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Correr | `O`/`P` lados, `Q` sobe (p/ a rede), `A` desce | direções (ou `Y`/`1`/`I`) |
| Sacar (no seu saque) | `M` ou espaço | botão de fogo |
| Mira do saque | `O`/`P` cantos, `Q` forte, `A` seguro | esquerda/direita, cima forte, baixo seguro |
| Rebater | automático ao encostar | automático ao encostar |
| Direção da rebatida | `O`/`P` cantos, `Q` lob, `A` curta | esquerda/direita, cima lob, baixo curta |
| Força/smash no contato | segurar `M` ou espaço | segurar o fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
corre para a rede; no modo joystick, o mesmo ponto elétrico é o
"baixo" do joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`tennis.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `tennis.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `tennis.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick). Você saca o primeiro game:
   posicione-se e aperte o fogo para sacar.

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`.
- **Versão alternativa (BASIC):** `tennis-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`** — mas ela **passa dos 16 KB**
  (BSS até `0x40E8`): só em máquina expandida/PL48. Nos 16 KB,
  a versão que vale é a principal, por `TLOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Um jogador contra a IA** (o original é para 2 jogadores),
  sem escolha de duração nem de dificuldade inicial — a
  dificuldade sobe a cada set e vencendo partidas.
- **Sem tiebreak**: em 6-6 o set continua até a diferença de 2
  games. Também **sem let** (saque que toca na rede e entra no
  quadrado conta como falta, não repete), sem juízes, sem
  troca de lado da quadra e sem duplas (as linhas de duplas são
  só desenho; vale a de simples).
- A rebatida é sempre automática ao encostar — não há botão de
  golpe nem escolha de efeito (topspin/slice); a variedade vem
  da direção, do lob, da curta, da força e do smash.
- A altura visual da bola é limitada no desenho (a sombra no
  chão é a referência de onde ela cai); jogadores são desenhos
  originais simples, menores no fundo da quadra pela
  perspectiva.
- A quadra é redesenhada a cada ponto (custo do desenho em C do
  sccz80, mesma faixa dos outros portes): entre um ponto e o
  saque seguinte há uma pausa curta de redesenho.
- O ritmo final no aparelho só o teste confirma: o desenho é
  incremental e o dt compensa quadros lentos (até 3 passos por
  quadro).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **39/39 verificações OK**:
vídeo CG6 CSS=0 (`0x98`), página do modo de jogo inicializada,
vetor IM1 próprio, título e quadra em perspectiva desenhados,
partida nos dois modos de entrada (mover na linha de fundo,
sacar com o fogo no teclado e no joystick, avançar/recuar),
saque cruzando a rede e devolução da IA, rebatida automática
ao encostar (neutra e mirando com `O`), bola fora e rede dando
ponto, falta e falta dupla com segundo saque, saque da IA,
vantagem/deuce, game fechando set 6-4 com saque alternando e
IA subindo de nível, games espelhados em `MC_SCOREA`, partida
em melhor de 3 encerrando com base de dificuldade maior e
volta ao título. `preview.png` e `preview-title.png` saem do
framebuffer CG6 desse teste. Um piloto automático jogou ainda
4 minutos simulados (games 2–1, 30×33 rebatidas, 1 ace) sem
travar.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico.

## Arquivos

- `src/tennis.c` — código-fonte completo e original
  (~1.700 linhas).
- `tennis.bin` / `tennis.cas` / `tennis.wav` — principal (modo
  de jogo/TLOAD, origem `0x0100`, 15.882 bytes; BSS termina em
  `0x3F0A`, folga de pilha de ~245 bytes até `0x3FFF` nos
  16 KB — **cabe nos 16 KB**).
- `tennis-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.635 bytes; BSS até `0x40E8`, **passa dos
  16 KB**, só para máquina expandida/PL48).
- `tennis.map` / `tennis-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

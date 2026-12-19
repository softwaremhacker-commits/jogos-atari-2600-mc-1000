# Bowling MC-1000

Porte homebrew inspirado no clássico do boliche de 10 pinos
(Bowling, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva** (também na tela
de título).

Conjunto **MC 1000 Software** (conversões dos principais jogos
do Atari 2600). Reaproveita o motor dos portes anteriores
(Freeway/Combat/Ice Hockey MC-1000), que já funcionou no
aparelho: desenho incremental com save-under (sem piscada),
leitura direta da matriz pelo AY-3-8910, IRQ própria de 368 Hz
só contando ticks, temporização compensada por dt e modo de
jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x9A`:
  CSS=1, paleta **buff/ciano/magenta/laranja** — pista buff
  (madeira), pinos e você ciano, bola e IA magenta, calhas,
  linhas e acumulados da súmula laranja.
- **Por quê CG6:** o jogo vive de distinguir pista, calha,
  pinos, bola e os dois jogadores na súmula num relance. O
  RG6/HGR (256×192, 2 cores) daria pinos mais finos, mas pinos,
  bola e jogadores seriam todos brancos sobre preto e a súmula
  perderia a cor de cada um. **Custo declarado do CG6:** metade
  da resolução horizontal e pinos mais grossos.
- **Pista vertical** (pinos em cima, jogador embaixo),
  adaptação declarada: aproveita os 192 px de altura do CG6 e
  deixa a súmula dos 10 frames no topo da tela.
- **Desenho incremental:** a cena é desenhada uma vez por bola;
  jogador e bola têm save-under (captura/restauração do fundo
  em assembly), e na mira parada o quadro é saltado — a leitura
  de entrada fica a ~30 quadros/s. Nada de apagar a tela a
  cada quadro.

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
  `MC_SCOREA` (seu total) e `MC_SCOREB` (total da IA), no byte
  baixo (o total pode passar de 255).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva — e, declarado,
  **não cabe nos 16 KB** (ver Arquivos): serve para máquina
  expandida/PL48. A principal (gaming/TLOAD) cabe.

## O jogo

- **Boliche de 10 pinos contra a IA**, alternando frame a
  frame: você joga o seu frame, a IA joga o dela, até o 10º.
  A súmula dos dois fica no topo da tela o tempo todo, com as
  marcas de cada bola (`X`, `/`, `-`, dígitos) e o acumulado
  de cada frame fechado.
- **Posicionar e lançar**: na mira, esquerda/direita move o
  jogador pela área de corrida e cima/baixo ajusta o **efeito**
  (-3 a +3, mostrado no HUD como `EF`). O fogo lança: corrida
  curta, braço gira e a bola sai com uma leve variação da mão.
- **Guiar a bola**: como no original, durante o rolamento
  esquerda/direita **guia a bola** para os lados; o efeito
  escolhido morde no trecho final da pista e curva a bola —
  sair de um lado e curvar para o bolso (entre o pino 1 e o
  2/3) é o caminho do strike. Se a bola cair na **calha**,
  não volta: vai até o fundo sem derrubar nada.
- **Pinos em cadeia**: a bola desvia e perde força a cada pino;
  pino atingido voa, ricocheteia nas laterais/fundo e derruba
  os vizinhos. Os pinos caídos (madeira morta) são retirados
  antes da bola seguinte; os que ficaram de pé continuam.
- **Contagem oficial**: strike vale 10 + as duas bolas
  seguintes, spare vale 10 + a bola seguinte, frame aberto
  soma os pinos. No **10º frame**, strike dá duas bolas extras
  e spare dá uma, com os pinos repostos pelas regras oficiais
  (strike repõe; depois de strike + bola sem strike, a última
  bola vai nos pinos restantes; spare repõe para a extra).
- **IA**: sai de um lado com efeito para o bolso, corrige a
  bola durante o rolamento com ruído e erra a mira conforme o
  nível. No nível inicial ela fecha na casa dos 100 pontos;
  **vencer uma partida sobe o nível** (mira mais precisa).
  Empate não sobe.
- Som AY original: lançamento, rolamento com ruído, estrondo
  dos pinos, fanfarra de strike, spare, calha, apito final,
  vitória e derrota.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Posicionar o jogador | `O`/`P` | esquerda/direita |
| Efeito -3..+3 | `Q` aumenta, `A` diminui | cima aumenta, baixo diminui |
| Lançar a bola | `M` ou espaço | botão de fogo |
| Guiar a bola no rolamento | `O`/`P` | esquerda/direita |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
aumenta o efeito; no modo joystick, o mesmo ponto elétrico é o
"baixo" do joystick (diminui o efeito).

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`bowling.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `bowling.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `bowling.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`.
- **Versão alternativa (BASIC):** `bowling-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`** — mas ela **passa dos 16 KB**
  (BSS até `0x40D8`): só em máquina expandida/PL48. Nos 16 KB,
  a versão que vale é a principal, por `TLOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Um jogador contra a IA** (o original é para 2 jogadores),
  sem escolha de dificuldade inicial — ela sobe vencendo.
- **Sem força/ângulo separados**: o lançamento é posição +
  efeito + guia durante o rolamento, como no original, com uma
  leve variação aleatória da mão a cada bola. Não há bola com
  peso, pista com óleo variável nem falta de linha (pisar na
  linha de falta não é punido).
- **Pino atingido sempre cai** (nada de pino que balança e
  fica), e pino caído não rola pelo deck derrubando outros
  depois de parar — a cadeia acontece durante a queda.
- A cena e a súmula são redesenhadas entre uma bola e outra
  (cerca de um segundo); um toque muito curto de fogo bem nesse
  instante pode não ser lido — segurar o fogo resolve.
- O placar espelhado nas variáveis do modo de jogo é o byte
  baixo do total (acima de 255 ele dá a volta); na tela o total
  é sempre o oficial, até 300.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **40/40 verificações OK**:
vídeo CG6 CSS=1 (`0x9A`), página do modo de jogo inicializada,
vetor IM1 próprio, título, pista e súmula desenhados, partida
nos dois modos de entrada (posicionar e efeito no teclado e no
joystick, guiar a bola no rolamento), lançamento no bolso
derrubando pinos em cadeia, IA jogando o frame dela, calha sem
derrubar nada, spare após calha, contagem do spare
(10 + bola seguinte = 17) com placar espelhado, 10º frame com
bolas extras e pinos repostos, jogo perfeito 300 × 300 com
empate sem subir a dificuldade, volta ao título e uma partida
completa de 10 frames terminando com placar plausível da IA.
`preview.png` e `preview-title.png` saem do framebuffer CG6
desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico.

## Arquivos

- `src/bowling.c` — código-fonte completo e original
  (~1.800 linhas).
- `bowling.bin` / `bowling.cas` / `bowling.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.866 bytes; BSS
  termina em `0x3EFA`, folga de pilha de ~262 bytes até
  `0x3FFF` nos 16 KB — **cabe nos 16 KB**).
- `bowling-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.619 bytes; BSS até `0x40D8`, **passa dos
  16 KB**, só para máquina expandida/PL48).
- `bowling.map` / `bowling-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

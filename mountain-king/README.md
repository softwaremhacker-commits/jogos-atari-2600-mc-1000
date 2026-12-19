# MOUNTAIN KING MC-1000

Conversão homebrew inspirada no clássico rei da montanha
(Mountain King, Atari 2600), recriada do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos,
montanha e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Conjunto **MC 1000 Software**,
pedido de Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!, Montezuma's Revenge): modo de jogo do
MC-1000, IRQ própria de 368 Hz só contando ticks, leitura
direta da matriz pelo AY-3-8910 (reescrevendo o registrador de
direção a cada varredura), modo de entrada escolhido por quem
começa, desenho incremental com save-under, temporização
compensada por dt, página de variáveis do modo de jogo
reinicializada com placar espelhado e serviços de IRQ da ROM
**não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui, sem dúvida real** (e não o RG6/HGR
  de 256×192 em 2 cores): a leitura do mundo é por cor — verde
  é a encosta e o pico, amarelo é a coroa, o templo e os
  tesouros, vermelho são os perigos (morcego, escorpião, lava)
  e a chama, azul é a noite e a caverna. Em 2 cores, coroa,
  chama e perigos se confundiriam com a rocha justamente no
  jogo em que achar a chama e levar a coroa são o objetivo; a
  resolução maior do RG6 não compensaria. **CSS=0** (verde,
  amarelo, azul, vermelho) foi escolhido deliberadamente: é o
  conjunto com verde e vermelho verdadeiros. O CSS=1 (buff,
  ciano, magenta, laranja) foi descartado: não tem o verde da
  encosta nem o vermelho do perigo.
- O mundo tem **896×448 px** (encostas, templo, pico e
  cavernas) e a câmera **rola nos dois eixos** seguindo o
  herói, em passos de 8 px na horizontal e 16 px na vertical
  (passo de rolagem, para manter o ritmo do quadro). O fundo
  só é redesenhado quando a câmera anda ou algo muda de
  estado (tesouro pego, coroa roubada etc.); nos demais
  quadros, só as entidades são apagadas e redesenhadas com
  **save-under** — nada de apagar a tela toda a cada quadro.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Explorar a montanha com rolagem**: encosta oeste subindo
  para o **templo**, encosta leste subindo para o **pico** com
  bandeira, e as **cavernas** embaixo, ligadas por escadas e
  cipós, com prateleiras, poços de lava e pinheiros. Plataformas
  de um sentido (pula por baixo, pousa por cima); **queda alta
  (mais de 80 px) e lava matam**.
- **A chama do espírito, achada pela música**: uma melodia
  original toca no canal B do AY-3-8910 e o **volume é a
  bússola** — baixo (2) longe da chama, subindo conforme a
  distância diminui, até o máximo (15) encostando nela. O HUD
  mostra o mesmo volume em barras ao lado de `CHAMA`, para quem
  jogar sem som. Pegar a chama vale **1000** e a melodia passa
  a tocar cheia e mais aguda, com a chama acompanhando o herói.
- **A coroa no topo do templo**: sem a chama, a coroa não sai
  do telhado do templo; com a chama, pegar a coroa vale
  **1000** e ela vai na cabeça do herói (HUD mostra `F` da
  chama e `C` da coroa).
- **Coroar-se no pico antes de o tempo acabar**: levar a coroa
  até a bandeira do pico coroa o herói — bônus de **2000 + 10
  por segundo restante**, uma vida extra (máx. 5) e o próximo
  nível começa com **menos tempo** (240 s no nível 1, −20 s por
  nível, mínimo 150 s), inimigos mais rápidos e morcegos mais
  velozes a partir do nível 3. O relógio fica no HUD e fica
  vermelho abaixo de 30 s; **o tempo acabando perde uma vida**.
- **Morcegos roubam a coroa**: dois morcegos patrulham
  mergulhando — um no céu do templo ao pico, outro na caverna.
  Se um encostar no herói coroado (depois de uma folga de ~5 s
  após pegar a coroa), ele **rouba a coroa**, voa até o **ninho**
  numa prateleira da caverna e larga a coroa lá (HUD mostra
  `R` de roubada); é preciso descer e recuperá-la. Sem coroa, o
  morcego é inofensivo.
- **Aranhas e escorpiões perigosos**: seis patrulheiros (três
  aranhas, três escorpiões) nas cavernas e nas encostas;
  encostar perde uma vida. Ao morrer, o herói renasce na base
  da montanha com invulnerabilidade breve piscando, **mantém a
  chama**, a coroa volta ao templo (se um morcego estiver com
  ela, ele continua levando-a ao ninho) e o relógio recomeça.
- **Diamantes e baús de tesouro**: 14 diamantes (**500**) e 5
  baús (**1500**) espalhados pelas encostas e cavernas,
  restaurados a cada nível. **3 vidas**, recorde guardado
  enquanto o programa estiver ligado, telas de título e fim de
  jogo.
- Som AY original: melodia-guia da chama (canal B, volume pela
  distância), pulo, tesouro, queda, morte/roubo, coroa/baú e
  fanfarra da chama e da coroação (canal A).

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Correr esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Pular | `Q` (ou `I`), `M` ou espaço | cima (ou `I`) ou botão de fogo |
| Subir escada/cipó | `Q` (ou `I`) sobre ela | cima sobre ela |
| Descer escada/cipó | `A` sobre ela | baixo sobre ela |
| Sair da escada/cipó | `O`/`P` para a plataforma, ou fogo + direção para pular | esquerda/direita, ou fogo + direção |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Perto da escada ou do cipó, cima/baixo **agarra e sobe/desce**
em vez de pular — para pular ali, use fogo (`M`/espaço ou
botão). Não misture os modos no meio da partida: no modo
teclado, `Q` pula/sobe; no modo joystick, o mesmo ponto
elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`mountain-king.wav`** (fita em áudio; o
jogo tem quase 16 KB, então o carregamento leva alguns
minutos).

1. Copie `mountain-king.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione
   `mountain-king.wav`. (Só estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `mountain-king-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e,
  no prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/mountain-king.c` — código-fonte completo e original
  (~1600 linhas, com o motor reaproveitado dos portes
  anteriores).
- `mountain-king.bin` / `mountain-king.cas` /
  `mountain-king.wav` — principal (modo de jogo/TLOAD, origem
  `0x0100`, 15.963 bytes; BSS termina em `0x3F5B`, folga de
  165 bytes até `0x3FFF` nos 16 KB da máquina base).
- `mountain-king-basic.bin` / `.cas` / `.wav` — reserva `LOAD`
  + `RUN` (15.716 bytes; como nos moldes, a reserva BASIC
  carrega mais alto e a BSS passa 313 bytes de `0x3FFF` — a
  versão de 16 KB é a principal, de TLOAD; a reserva pede
  máquina com mais memória).
- `mountain-king.map` / `mountain-king-basic.map` — símbolos do
  build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo (templo,
  herói coroado) e do título (herói coroado no pico)
  capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o mountain-king src/mountain-king.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o mountain-king-basic src/mountain-king.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base (principal com folga de
  165 bytes; reserva BASIC passando, como declarado acima).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **33/33 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado na base/nivel 1/3
  vidas/tempo, música-guia baixa longe da chama (volume e
  registrador 9 do AY conferidos), `P` correndo com a câmera
  rolando, diamante pego, `Q` pulando sem cancelar e voltando
  ao chão, escada descendo para a caverna, música alta perto
  da chama, pegar a chama, coroa barrada sem a chama e pega
  com a chama no telhado do templo, morcego roubando a coroa,
  largando no ninho e herói recuperando, coroação no pico
  subindo de nível com bônus, baú pego, aranha matando e
  renascendo na base, poço de lava matando, tempo acabando
  perdendo vida e relógio recomeçando, fogo começando no modo
  joystick com direita/cima/baixo funcionando (baixo desce a
  escada para a caverna). `preview.png` e `preview-title.png`
  saíram daí (as prévias guardam o melhor quadro de uma
  janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade, volume percebido da música-guia e
  leitura de teclado/joystick de tela no MAME4droid de verdade
  — é o teste do Marcelo. Se algo parecer errado, uma foto da
  tela ajuda a diagnosticar.

## Limitações declaradas

- **Uma montanha só**, de 896×448 px com encostas, templo, pico
  e cavernas (o original tem uma montanha bem maior e mais
  labiríntica); a chama fica sempre no mesmo lugar da caverna
  leste e o ninho do morcego é fixo, então a música-guia ajuda
  mais nas primeiras partidas.
- **Rolagem em passos** de 8 px (horizontal) e 16 px
  (vertical), com o fundo redesenhado a cada passo — não é a
  rolagem suave pixel a pixel do original; foi o compromisso
  para manter o ritmo do quadro nos 16 KB.
- Plataformas de um sentido e sem paredes: dá para pular por
  baixo de qualquer prateleira e atravessar as colunas do
  templo; escadas e cipós são verticais fixos, sem balanço.
- O morcego só rouba a coroa (sem coroa é inofensivo) e sempre
  larga a coroa no mesmo ninho; aranhas e escorpiões patrulham
  trechos fixos e não perseguem o herói.
- Ao morrer, a chama é mantida e o relógio recomeça (no
  original a punição é mais dura); o tempo só aperta de nível
  para nível.
- Sem a dança da chama nem os sons de passos/ambiente do
  original; a melodia-guia e os efeitos são originais e
  simples, e o herói e o morcego têm um quadro só, animados
  por espelho e balanço.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: chama e ninho em lugares sorteados
  por nível, montanha maior com mais cavernas, rolagem mais
  fina e ajuste fino de velocidade/tempo depois do primeiro
  teste real.

# Dragster MC-1000

Conversão homebrew inspirada na clássica arrancada de quarto de
milha contra o computador (Dragster, Atari 2600), recriada do
zero em C e assembly para o **CCE MC-1000** (z88dk, alvo
`+mc1000`), no conjunto **MC 1000 Software** de **Marcelo Coelho
Silva**. Código, desenhos e sons são originais — nenhum código
ou gráfico do cartucho original foi copiado. Reaproveita a
infraestrutura do conjunto (motor do Pole Position MC-1000):
desenho incremental, leitura direta da matriz pelo AY-3-8910,
IRQ própria e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000`, paleta CSS=0 pela porta `0x80` (`0x98`): verde,
  amarelo, azul e vermelho.
- A cor é a informação central deste jogo: os **âmbares, o verde
  e o vermelho da árvore de largada**, a **zona amarela e a
  vermelha do tacômetro** e os dois carros de cores distintas
  (jogador vermelho, IA amarela). Em RG6/HGR (256×192, 2 cores)
  o tacômetro ganharia resolução, mas a árvore perderia
  justamente as cores que o jogador lê para largar — por isso o
  CG6 foi o modo escolhido, sem dúvida de modo.
- A câmera segue o carro do jogador; o carro da IA aparece na
  posição relativa, as faixas da pista rolam com a distância, a
  linha de chegada surge perto dos 402 m e uma barra de
  progresso mostra os dois carros na pista inteira. O ritmo
  medido no smoke test é de cerca de **11 quadros por segundo**,
  com o passo do jogo compensado pelo tempo real (`dt` pelos
  ticks), então a física não depende da taxa de quadros.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do MC-1000
na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`.
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha** o melhor
  tempo (segundos) em `MC_SCOREA` e o nível da IA em
  `MC_SCOREB`.
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Regras reproduzidas, adaptadas aos limites do MC-1000:

- **Árvore de largada**: luz de alinhamento, três âmbares a
  intervalos de 0,5 s e o verde a 2,5 s, com bips do AY a cada
  luz. **Queimar a largada** (soltar a embreagem com o motor
  girando, ou acelerar sem embreagem, antes do verde) acende o
  vermelho e **desclassifica**: o motor corta, a IA faz a
  passagem sozinha e o resultado é derrota por queimada.
- **Embreagem na largada**: segure a embreagem e gire o motor
  com o acelerador. Soltar no verde larga o carro; o giro na
  saída importa — abaixo de ~3.800 rpm o carro **sai morto**,
  entre 5.200 e 7.200 é **largada perfeita** (com um impulso
  extra), acima de 7.200 ele **patina** com fumaça. O tempo de
  **reação** (verde até a saída) é medido em centésimos.
- **Tacômetro e 4 marchas**: a barra de RPM muda de cor
  (verde → amarelo a partir de 7.000 → vermelho acima de
  8.200). Trocar na faixa amarela é **troca perfeita** (impulso
  extra); trocar cedo demais (abaixo de 6.000) deixa o carro
  morto por um instante; trocar tarde esquenta o motor. Cada
  marcha tem limitador de giro/velocidade.
- **Zona vermelha funde o motor**: ficar acima de 8.200 rpm
  enche a barra **MOTOR** (cerca de 1,4 s de zona vermelha
  contínua); ela esfria ao voltar para a faixa segura. Cheia, o
  motor funde com ruído, o carro perde velocidade e a corrida
  está perdida.
- **Tempo final com centésimos**: vence quem cruzar os **402 m**
  primeiro (reação + tempo de pista). A tela de resultado mostra
  reação, seu tempo, tempo da IA, o **melhor tempo da sessão** e
  o nível. Um bom tempo fica em torno de **7,1 s**.
- **Revanche com IA mais rápida**: cada revanche sobe o nível
  (até 12) — a IA reage mais rápido, troca as marchas mais perto
  do ponto ideal e ganha um pouco de potência. Voltar ao título
  zera o nível (o melhor tempo da sessão é mantido).
- Painel com tacômetro, marcha atual em destaque, velocímetro
  (km/h), temperatura do motor, distância para a IA em metros
  (+ = IA na frente) e mensagens ("TROCA PERFEITA!", "PATINOU!",
  "MOTOR ESQUENTANDO!"...). Som AY original: motor cuja altura
  segue o giro, bips da árvore, buzina na queimada, blip e
  acorde nas trocas, ruído ao fundir e fanfarra/derrota no fim.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9). O
controle original (acelerador, embreagem e câmbio num joystick
de um botão) foi adaptado assim:

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Acelerar (segurar) | `Q` (ou `I`) | cima |
| Embreagem (segurar p/ girar, soltar p/ largar) | `A` | baixo |
| Trocar a marcha para cima | `M` ou espaço | botão de fogo |
| Resultado: revanche | `M` ou espaço | botão de fogo (ou `9`) |
| Resultado: voltar ao título | `O` (ou `Y`) | esquerda |

Não há redução de marcha: a arrancada é só para cima, como no
original. Apertar a embreagem na pista corta a tração (só serve
para a largada). Se o joystick de tela do MAME4droid não
responder mesmo começando pelo fogo, confira nas configurações
da máquina/DIP switches do MAME a opção **"JOYSTICK A (P1)
keyboard mapping" = On**: no driver do MC-1000 o joystick 1 só
entra na matriz do teclado com essa opção ligada, e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente dela. Não misture os modos no meio da
corrida.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`dragster.wav`** (fita cassete em áudio).

1. Copie `dragster.wav` para a pasta **`MAME4droid/roms`** do
   celular, ao lado do `mc1000.zip` (confira se o nome ficou
   exatamente `dragster.wav`, sem sufixo `(1)`). O arquivo na
   pasta não monta a fita sozinho.
2. Abra o MAME4droid e inicie o **MC-1000 vazio** (`[Inicia vazio]`),
   até aparecer a tela verde do BASIC com o prompt `OK`.
3. Abra o menu do MAME a partir da máquina rodando (**START+COIN**
   juntos) e vá em **File Manager → Cassette** (Gerenciador de
   Arquivos). Selecione `dragster.wav`.
4. **Tape Control → Rewind** para rebobinar a fita.
5. De volta ao BASIC, digite **`TLOAD`** e aperte Enter. A tela
   fica parada enquanto a máquina escuta a fita — é esperado.
6. Menu do MAME → **Tape Control → Play**. Aguarde o carregamento.
7. O jogo inicia sozinho na tela de título. Comece com **`M`**
   (teclado: `A` embreagem, `Q` acelera, `M` troca a marcha) ou
   com o **fogo do joystick** (baixo embreagem, cima acelera,
   fogo troca a marcha).

### Se não carregar

- **Versão alternativa (BASIC):** use `dragster-basic.wav`,
  monte a fita do mesmo jeito, rebobine, digite **`LOAD`**, dê
  Play e, quando voltar o prompt `OK`, digite **`RUN`**.
- Confira se a fita foi rebobinada antes de tentar de novo, e se o
  Play foi acionado depois do `TLOAD`/`LOAD`.

Os arquivos `.cas` são o mesmo programa no formato de fita usado
por outros emuladores do MC-1000; no MAME, use o `.wav`.

## Arquivos

- `src/dragster.c` — código-fonte completo e original (C +
  assembly de plot/retângulo/glifo reaproveitado do conjunto).
- `dragster.bin` / `dragster.cas` / `dragster.wav` — versão
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.432 bytes;
  BSS termina em `0x3D48`, cabe nos 16 KB da máquina base com
  cerca de 700 bytes de pilha).
- `dragster-basic.bin` / `.cas` / `.wav` — versão alternativa
  para `LOAD` + `RUN` (15.185 bytes; BSS termina em `0x3F26`,
  também cabe nos 16 KB, mas com margem de pilha menor, cerca de
  220 bytes — é só reserva; a principal é a do TLOAD).
- `dragster.map` / `dragster-basic.map` — mapas de símbolos do
  build (o smoke test lê as variáveis do jogo por eles).
- `build.sh` — recompila as duas versões com o z88dk.
- `tests/smoke_z80.py` — teste de fumaça em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas capturadas nesse
  teste.

## Como recompilar

```sh
./build.sh
```

Requer o z88dk com o alvo `+mc1000` (o script usa o z88dk local do
projeto do Freeway, `../freeway-mc1000/tools/z88dk`, se existir,
senão o `zcc` do PATH). Comandos equivalentes:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o dragster src/dragster.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o dragster-basic src/dragster.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e fim da BSS
  conferidos contra os 16 KB de RAM (as duas cabem; a reserva
  com margem de pilha menor, declarada acima).
- Smoke test em emulador Z80 genérico (sem BIOS), com a matriz do
  AY simulada impondo a direção do registrador 7 (começando de
  propósito com a direção errada): **34 verificações** — vídeo CG6
  CSS=0, reg7 correto já no título e reescrito nas varreduras,
  linhas Y0/Y1/Y4/Y5/Y7 varridas, variáveis do modo de jogo
  inicializadas, vetor IM1 na IRQ própria, título desenhado, `M`
  começando no modo teclado alinhado, embreagem segurada girando
  o motor sem andar, largada no verde com reação em centésimos,
  aceleração e trocas até a 4ª marcha, ritmo de quadros (~11 fps),
  chegada aos 402 m com tempo do jogador e da IA, melhor tempo da
  sessão atualizado, revanche subindo o nível da IA, queimada de
  largada desclassificando com a IA cruzando sozinha, zona
  vermelha prolongada fundindo o motor e o carro perdendo
  velocidade, e fogo começando no modo joystick com baixo de
  embreagem, cima acelerando e fogo trocando a marcha. As imagens
  em `preview.png` e `preview-title.png` saíram desse teste.
- **Não provado pelo smoke test:** carregamento da fita (TLOAD e
  LOAD/RUN), cores exatas da paleta, ritmo e sensação da largada
  e das trocas, e leitura de teclado/joystick no MAME4droid do
  Marcelo (incluindo se a opção "JOYSTICK A (P1) keyboard
  mapping" está ligada). Se algo parecer errado na tela, uma foto
  ajuda a diagnosticar.

## Limitações declaradas

- 1 jogador contra a IA (sem modo de 2 jogadores) e uma única
  distância: o quarto de milha de 402 m.
- Controles adaptados ao teclado/joystick de um botão:
  acelerador e embreagem são digitais (segurar/soltar), sem o
  curso analógico do original; girar o motor na faixa de largada
  pede pulsar o acelerador. Não há redução de marcha.
- Cerca de 11 quadros por segundo: a reação e as trocas são
  lidas nessa cadência (a física é compensada pelo tempo real,
  mas a janela de troca perfeita é generosa por isso).
- A IA não queima a largada nem funde o motor; a dificuldade
  sobe só na reação, no ponto de troca e na potência.
- Sem explosão/animação de acidente: queimada e motor fundido
  cortam o motor e o carro rola até parar.
- O WAV usa a opção `--fast` do z88dk (pensada para emulador);
  para um MC-1000 real, gerar sem `--fast`.

---

Preparado por Marcelo Coelho Silva, para o conjunto MC 1000
Software.

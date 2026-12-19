# Night Driver MC-1000

Porte homebrew inspirado no clássico Night Driver (Atari 2600,
do catálogo Top 100 do conjunto **MC 1000 Software**), recriado
do zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais — nenhum código, gráfico
ou som do cartucho original foi copiado. Crédito: **Marcelo
Coelho Silva** (também na tela de título).

Dirigir à noite em primeira pessoa, guiado só pelos **postes
refletores** das bordas de uma estrada sinuosa: acelerar,
frear e trocar as **4 marchas** contra o relógio, completando
a distância de cada pista para avançar a pistas cada vez mais
sinuosas. Reaproveita o motor do Battlezone/Pole Position
MC-1000 do mesmo conjunto: leitura direta da matriz pelo
AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt (passos de ~1/30 s, até 10 por
quadro) e modo de jogo inicializado. O desenho é incremental:
a cena (postes, morros, capô e volante) é uma lista de
segmentos desenhada em XOR — a cada quadro a lista anterior é
redesenhada para apagar e a nova é desenhada, nunca a tela
toda; o painel só redesenha os campos que mudaram e o céu
(estrelas e lua) é estático. As hastes e topos dos postes e
as diagonais dos morros/capô/volante usam rotinas próprias em
assembly (vertical/horizontal e degraus), e o centro da pista
é tabelado a cada 8 m para o quadro não gastar tempo com seno
nem multiplicação.

## Vídeo: modo RG6/HGR do MC6847

- **RG6: 256×192, 2 cores, 1 bit por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x9E`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`111` (RG6), bit1 CSS=1 (branco sobre preto;
  CSS=0 seria verde sobre verde-escuro), bit0=0 (acesso da
  CPU à VRAM, como no Freeway v2 testado no aparelho).
- **Por quê RG6 e não CG6:** a cena é noite fechada com postes
  refletores finos em perspectiva. O fundo preto e os 256
  pixels de largura dão a leitura da curva a distância; as 4
  cores do CG6 (128 de largura, paleta clara) não trariam
  nada que a cena peça — só postes mais grossos e um fundo que
  não é noite. Não houve dúvida real entre os modos, por isso
  não há versão CG6. **Custo declarado: só 2 cores**
  (branco/preto), como no Battlezone.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000
  -subtype=gaming` (startup=2): carregamento por **TLOAD**,
  origem `0x0100`, entrada em `0x0200`, página de variáveis de
  sistema do modo de jogo em `0x0100`–`0x01FF`. **Cabe na
  máquina base de 16 KB** (BSS termina em `0x3880`, pilha até
  `0x3FFF`).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA` (pontos, byte baixo) e `MC_SCOREB` (pista
  atual).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio
  do quadro. A IRQ de 368 Hz é própria (só conta ticks) e
  entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva, roda o mesmo
  código e **também cabe nos 16 KB** (BSS até `0x3A5E`).

## O jogo

Regras reproduzidas, adaptadas aos limites do MC-1000:

- **Primeira pessoa no escuro:** não há asfalto desenhado — só
  os **postes refletores** em pares a cada 25 m, projetados
  em perspectiva até ~290 m, morros no horizonte com paralaxe,
  estrelas, lua, capô e volante que vira com a direção. A
  curva se lê pelo deslocamento dos pares de postes.
- **Contra o relógio:** a pista 1 pede **1.800 m em 62 s**.
  Completar a meta rende **bônus de 20 pontos por segundo
  restante** e avança para a pista seguinte (meta +400 m por
  pista, até 4.200 m; tempo novo de ~60–75 s conforme a
  pista), com a estrada **mais sinuosa** a cada pista (a
  amplitude das curvas cresce devagar, sem salto da pista).
  O relógio zerar é fim de jogo, com painel de pista, batidas,
  pontos e recorde.
- **Câmbio manual de 4 marchas:** tetos de cerca de **52, 96,
  146 e 205 km/h**. Engatar cedo demais acelera fraco, perto
  do teto o limitador de giro segura, e reduzir em velocidade
  alta segura o carro pelo freio motor. O painel mostra a
  marcha destacada entre as quatro, a velocidade em km/h com
  barra, pista, tempo, distância/meta e pontos. A altura do
  som do motor segue a rotação dentro da marcha — dá para
  trocar de marcha pelo ouvido.
- **Sair da pista** (passar da linha dos postes) segura o
  carro em ~62 km/h, com trepidação na imagem, ruído de
  acostamento e aviso "FORA DA PISTA!".
- **Bater num poste** derruba a velocidade a um terço, volta
  para a 1ª marcha, treme a tela e **custa 2 segundos** do
  relógio (aviso "BATEU NO POSTE! -2S").
- **Pontos:** 1 ponto a cada 10 m percorridos, mais o bônus
  de tempo ao completar cada pista. Recorde guardado enquanto
  o programa estiver ligado.
- Som AY original: motor pela rotação, blips de subida/descida
  de marcha, ruído de batida e de acostamento, fanfarra ao
  completar a pista e notas descendo no fim.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha
Y1 da matriz: cima=I, baixo=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Direção | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Acelerar | `Q` (ou `I`) | cima (ou `I`) |
| Frear | `A` | baixo (ponto do `Q`) |
| Subir a marcha | `M` ou espaço | botão de fogo (ou `9`) |
| Descer a marcha | `A`+`M` (freio + subir) | baixo+fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
é acelerar; no modo joystick, o mesmo ponto elétrico é o
"baixo" (frear).

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`nightdriver.wav`** (fita em áudio,
carregamento de cerca de **2 min 18 s**).

1. Copie `nightdriver.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`). O arquivo na
   pasta não monta a fita sozinho.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** (Gerenciador de Arquivos) → selecione
   `nightdriver.wav`.
4. **Tape Control → Rewind** para rebobinar a fita.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — é o esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`.
- **Versão alternativa (BASIC):** `nightdriver-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play
  e, no prompt `OK`, digite **`RUN`**. Esta versão também cabe
  nos 16 KB da máquina base.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 2 cores** (branco/preto), custo do RG6 — ver seção de
  vídeo. Um jogador só, sem as variações de jogo/dificuldade
  do original: a progressão é a sequência de pistas mais
  sinuosas, sem escolha de pista inicial.
- **Ritmo de quadros baixo:** medido no smoke em **cerca de 2
  quadros/s** dirigindo (o desenho em C do sccz80 é o
  gargalo, mesmo com postes e diagonais em assembly). A
  temporização compensada por dt (até 10 passos de ~1/30 s por
  quadro) mantém a velocidade do carro e do relógio perto do
  tempo real, mas o movimento dos postes é saltado e a direção
  responde na cadência do quadro — é o limite mais visível
  desta conversão, na mesma faixa do Battlezone MC-1000.
- A estrada é uma soma de dois senos tabelada a cada 8 m: as
  curvas são suaves e contínuas entre pistas, sem trechos
  retos longos nem curvas fechadas de 90°; os postes são
  desenhados até ~290 m e somem ao passar de ~3 m do carro.
- Sem outros carros, sem farol desenhado e sem animação de
  acidente: a batida derruba a velocidade, treme a tela e o
  carro segue.
- A tela de título leva ~2 s para desenhar (custo do desenho
  em C, mesma faixa dos jogos anteriores).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **31/31 verificações OK**:
vídeo RG6 (`0x9E`), reg7 correto já no título e reescrito nas
varreduras, linhas Y0/Y1/Y4/Y5/Y7 varridas, página do modo de
jogo inicializada, vetor IM1 próprio, título desenhado, `M`
começando no modo teclado (pista 1, 1ª marcha, 62 s), `Q`
acelerando até o teto da 1ª marcha, `M` subindo para a 2ª e
passando do teto da 1ª, distância e pontos avançando, `P`/`O`
dirigindo para os dois lados, ritmo de quadros medido, `A`
freando, `A`+`M` descendo a marcha, fora da pista detectado,
batida no poste contando, voltando à 1ª marcha e custando
tempo além do relógio, meta completada avançando à pista 2
com bônus, fogo começando no modo joystick com cima
acelerando, fogo subindo a marcha, direita dirigindo e baixo
(bit Q) freando, e tempo esgotado levando ao painel de fim
com volta ao título. `preview.png` e `preview-title.png` saem
do framebuffer RG6 desse teste e foram conferidos
visualmente.

**O que ele não prova:** carga da fita (TLOAD e LOAD/RUN),
cores exatas, ritmo e sensação de direção/câmbio e leitura
real do teclado/joystick no MAME4droid do Marcelo (incluindo
se a opção "JOYSTICK A (P1) keyboard mapping" está ligada). Se
a imagem sair verde, deslocada ou em modo errado, uma foto da
tela resolve o diagnóstico.

## Arquivos

- `src/nightdriver.c` — código-fonte completo e original
  (~1.580 linhas, incluindo hastes/topos/degraus em assembly e
  a tabela do centro da pista).
- `nightdriver.bin` / `nightdriver.cas` / `nightdriver.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 14.208
  bytes; BSS termina em `0x3880`, folga de pilha até `0x3FFF`
  nos 16 KB).
- `nightdriver-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (13.961 bytes; BSS até `0x3A5E`, também cabe
  nos 16 KB).
- `nightdriver.map` / `nightdriver-basic.map` — símbolos do
  build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir, senão o `zcc` do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico
  (requer os módulos `z80` e Pillow).
- `preview.png` / `preview-title.png` — prévia da corrida e do
  título, do framebuffer do smoke (RG6 branco/preto, ×3).

## Como recompilar

```sh
./build.sh
```

Comandos equivalentes:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o nightdriver src/nightdriver.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o nightdriver-basic src/nightdriver.c
```

---

Preparado por Marcelo Coelho Silva, para o conjunto MC 1000
Software.

# Laser Gates MC-1000

Porte homebrew inspirado no clássico da nave que voa por um
túnel de rolagem atravessando portas de laser que abrem e
fecham em ritmo (Laser Gates, Atari 2600, Imagic), recriado do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais — nenhum código ou
gráfico do cartucho original foi copiado. Crédito:
**Marcelo Coelho Silva** (também na tela de título).

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor dos portes anteriores
(Freeway/H.E.R.O./Vanguard MC-1000, que já funcionaram no
aparelho): desenho incremental (sem piscada), leitura direta da
matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** aqui a cor é informação de jogo — feixe da
  porta e inimigos **vermelhos** (perigo), estação de
  reabastecimento **verde** (pousar), parede **amarela** com
  borda vermelha (evitar), nave verde/amarela sobre o interior
  **azul** e os três medidores coloridos no HUD. O RG6/HGR
  (256×192, 2 cores) daria um túnel mais fino, mas porta,
  estação e parede virariam o mesmo branco sobre preto,
  justamente as três decisões do jogo. Não houve dúvida real
  entre os modos, então só a versão CG6 foi gerada. **Custo
  declarado do CG6:** túnel em escadinha e sprites mais grossos
  que os do RG6.
- **Rolagem incremental acumulada:** a geometria anda 0, 1 ou
  2 px por passo de jogo (freio/aceleração, abaixo), mas a VRAM
  da área de jogo desloca **4 px a cada 4 px rolados** em
  assembly (1 byte para a esquerda) e só a faixa nova de 4 px
  que entra é desenhada. Cada entidade apaga só a sua caixa
  anterior, repintando o fundo procedural do túnel
  (parede/borda/interior) nela.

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

- Sua nave voa por um **túnel horizontal de rolagem** cujo
  centro oscila. **O freia até parar** (para esperar a porta
  abrir — mas o tempo de missão continua drenando) e **P
  acelera** ao dobro; sem tecla, a rolagem é normal. A nave
  também se desloca um pouco na horizontal dentro da faixa
  esquerda da tela.
- **Portas de laser:** de tempos em tempos um feixe vermelho
  atravessa o túnel entre dois emissores nas paredes, com uma
  **abertura que abre e fecha em ritmo** (ciclo de cerca de
  5 s: abre, fica aberta, fecha, fica fechada). Atravessar
  vale **250 pts**; encostar no feixe **drena os escudos** e
  empurra a nave para trás, e o feixe também bloqueia os tiros.
  A abertura fica **mais estreita a cada nível**.
- **Detritos e criaturas:** rocha (50 pts, só vem com a
  rolagem), criatura voadora que ondula (100 pts) e droide
  (150 pts, 2 acertos, persegue a nave na vertical e atira
  mirado). Bater num deles custa **20 de escudo** (tiro de
  droide, 12) e raspar na parede drena escudo aos poucos.
- **Três medidores drenando** (HUD: `ENE`, `ESC`, `TEM`, com
  barra e número, vermelhos quando baixos):
  - **Energia** — cada tiro gasta 2; regenera devagar sozinha.
    Sem energia, não atira.
  - **Escudos** — pagam todo o dano (feixe, parede, contato,
    tiros). **Zerou, a nave é destruída.**
  - **Tempo de missão** — drena sem parar (1 a cada ~1,2 s).
    **Zerou, perde uma vida.**
- **Estações de reabastecimento:** plataforma **verde** na
  parede de baixo, de tempos em tempos. **Pouse nela**
  (desça sobre a plataforma): a rolagem para e os três
  medidores **reabastecem** aos poucos (+2 pts por ciclo).
  **Q (subir) decola.** Perder a estação é possível — ela
  passa e a próxima demora, então o tempo aperta.
- **Missão:** atravessar **6 portas** (`PORTAS n/6` no HUD)
  antes que o tempo acabe. Completar vale **10 pts por unidade
  de tempo restante**, repõe tempo e energia e sobe o nível:
  túnel mais estreito, abertura da porta menor, inimigos mais
  frequentes e, do nível 3 em diante, rolagem de cruzeiro mais
  rápida. **3 vidas**, sem vida extra; ao morrer, volta com
  escudos em 70, energia cheia e tempo mínimo de 50, mantendo
  nível e portas já atravessadas.
- Som AY original: tiro, explosão com ruído, porta atravessada,
  morte, nível/pouso, reabastecimento e impacto.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Subir / descer | `Q` / `A` | cima / baixo |
| Frear (esperar a porta) | `O` | esquerda |
| Acelerar | `P` | direita |
| Atirar para a frente | `M` ou espaço | botão de fogo |
| Decolar da estação | `Q` | cima |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado,
`Q` sobe a nave; no modo joystick, o mesmo ponto elétrico
é o "baixo" do joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`laser-gates.wav`** (fita em áudio,
carregamento de cerca de **2 min**).

1. Copie `laser-gates.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `laser-gates.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `laser-gates-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Uma porta por vez** e uma estação por vez na tela; a
  estação não surge enquanto uma porta está na metade direita
  da tela, para não empilhar as duas decisões.
- Dá para **forçar a passagem pelo feixe** pagando escudos
  (dreno de 2 por passo encostado, com empurrão para trás) —
  é uma saída de emergência, não um atalho grátis. O mesmo vale
  para raspar na parede: não mata na hora, drena escudo.
- Pousado, a nave fica **imune e sem atirar**, e os inimigos
  param de surgir; o tempo de missão continua drenando, mas o
  reabastecimento repõe mais rápido do que ele cai.
- A parede anda em **saltos de 4 px** (rolagem acumulada, ver
  seção de vídeo): entre saltos, a imagem da parede fica até
  3 px atrasada em relação à geometria de colisão. A colisão
  com a parede usa margem de 4 px, então encostar de leve na
  borda nem sempre drena escudo.
- Tiro **só para a frente** (como no original) e a nave fica na
  faixa esquerda da tela (`x` entre 16 e 64): `O`/`P` são
  freio e acelerador, não voo livre pela tela toda.
- Sem vida extra, sem escolha de dificuldade, um jogador só.
  O placar é de 16 bits e volta a zero depois de 65.535 pts.
  O ritmo medido no smoke é de cerca de 25 passos de jogo por
  segundo (dt compensa quadros lentos, até 3 passos por quadro).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **37/37 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (QAOP move/freia/acelera, `M` atira gastando energia,
joystick move e atira), túnel rolando e parando no freio,
inimigo abatido com pontos e placar espelhado em `MC_SCOREA`,
porta surgindo, abrindo e fechando no ritmo, feixe fechado
drenando escudos, travessia pontuando, estação surgindo, pouso
reabastecendo os três medidores e decolagem, 6ª porta subindo
ao nível 2 com tempo reposto, parede drenando escudos até
destruir, fim de jogo por tempo de missão zerado e volta ao
título. `preview.png` e `preview-title.png` saem do
framebuffer CG6 desse teste e foram conferidos visualmente
(nave, droide e feixe com abertura na prévia de jogo; título,
instruções e crédito na de título).

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. Algumas
mecânicas são encurtadas por poke no smoke (surgimento de
porta/estação, fase da porta, contagem de portas) para não
jogar a partida inteira em tempo simulado.

## Arquivos

- `src/laser_gates.c` — código-fonte completo e original
  (~1.580 linhas).
- `laser-gates.bin` / `laser-gates.cas` / `laser-gates.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 13.948
  bytes; BSS termina em `0x377C`, folga de pilha de 2.180
  bytes até `0x4000` nos 16 KB).
- `laser-gates-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (13.701 bytes; BSS até `0x395A`, folga de
  pilha de 1.702 bytes — **cabe nos 16 KB**).
- `laser-gates.map` / `laser-gates-basic.map` — símbolos do
  build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

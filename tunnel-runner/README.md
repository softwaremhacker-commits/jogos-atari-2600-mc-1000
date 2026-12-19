# TUNNEL RUNNER MC-1000

Conversão homebrew inspirada no clássico Tunnel Runner
(Atari 2600, CBS, do catálogo Top 100 do conjunto
**MC 1000 Software**), recriada do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, labirinto,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Pedido de Marcelo Coelho Silva
em 2026-12-18.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores do conjunto
(Freeway, Mountain King, Battlezone): modo de jogo do MC-1000,
IRQ própria de 368 Hz só contando ticks, leitura direta da
matriz pelo AY-3-8910 (reescrevendo o registrador de direção a
cada varredura), modo de entrada escolhido por quem começa,
temporização compensada por dt, página de variáveis do modo de
jogo reinicializada com placar espelhado e serviços de IRQ da
ROM **não** encadeados. O desenho é incremental: a vista do
corredor só é redesenhada quando a assinatura da cena muda
(posição, rumo, Zots, chave), o mapa tem camada estática
cacheada (só os marcadores são repintados), o HUD só quando um
valor muda e o aviso de proximidade pisca só a moldura/linha
dele — nunca a tela toda a cada quadro.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui, sem dúvida real** contra o
  RG6/HGR (256×192, 2 cores): a vista do corredor é feita de
  retângulos grandes aninhados (paredes, teto, piso, parede do
  fundo), geometria que não ganha nada com o dobro de
  resolução horizontal, e a leitura do jogo é por cor —
  **amarelo** é parede e chave, **azul** é teto e passagem,
  **verde** é piso e saída, **vermelho** é Zot e perigo. Em
  2 cores, chave, saída e Zot se confundiriam com a parede
  justamente no jogo de achar a chave e fugir. **CSS=0**
  (verde/amarelo/azul/vermelho) foi escolhido deliberadamente:
  é o conjunto com verde e vermelho verdadeiros; o CSS=1
  (buff/ciano/magenta/laranja) não tem o vermelho do Zot.
- A vista é pseudo-3D por **fatias de profundidade** (até 7
  células à frente): cada fatia pinta só a moldura dela (teto
  azul com luminária, piso verde com linha central, paredes
  laterais amarelas com painel azul ou abertura de passagem),
  e chave, saída e Zots são sprites de retângulos com tamanho
  pela profundidade, desenhados do fundo para a frente.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo
  de jogo em `0x0100`–`0x01FF`. **Cabe na máquina base de
  16 KB** (BSS termina em `0x3E32`, pilha até `0x3FFF`).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA`/`MC_SCOREB` (pontos/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio
  do quadro. A IRQ de 368 Hz é própria (só conta ticks) e
  entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva e **passa dos
  16 KB** (BSS até `0x4010`): ela exige máquina com mais
  memória (expansão/32 KB) e não deve ser usada na máquina
  base. A fita principal (TLOAD) é a que cabe nos 16 KB.

## O jogo

- **Labirinto de corredores em primeira pessoa**: você anda de
  célula em célula, virando 90° por vez, com vista pseudo-3D
  do corredor à frente (aberturas laterais mostram as
  passagens; parede à frente fecha a vista). O labirinto é
  **gerado a cada nível** (busca em profundidade com alguns
  laços abertos para dar rota de fuga) e o HUD mostra pontos,
  nível, vidas, se já tem a chave e o rumo (N/L/S/O).
- **Ache a chave, depois a saída**: a chave (500 pontos) e a
  porta de saída ficam longe do início e uma da outra. Entrar
  na saída **sem a chave** só mostra "SAIDA TRANCADA"; com a
  chave, sair vale **1000 + 100×nível** e sobe de nível.
- **Zots perseguem pelos corredores**: eles caçam pelo caminho
  mais curto (busca em largura no labirinto), com um passo
  aleatório de vez em quando para a caçada não ser perfeita.
  Encostar num Zot perde uma vida e você renasce no início do
  nível (mantém a chave se já a tinha), com invulnerabilidade
  breve. **3 vidas**, vida extra a cada 10.000 pontos (teto 9),
  recorde guardado enquanto o programa estiver ligado.
- **Aviso de proximidade sonoro e visual**: com Zot a até
  4 células, o HUD mostra "ZOT!" piscando e um apito no canal
  B do AY-3-8910 soa cada vez mais rápido e agudo conforme ele
  aproxima; a até 2 células, a moldura da vista pisca em
  vermelho e a mensagem vira "ZOT PERTO - FUJA!".
- **Mapa consultável**: o fogo abre/fecha o mapa do labirinto
  (paredes amarelas, piso verde, chave amarela, saída verde
  com moldura, Zots vermelhos e você em amarelo com risco do
  rumo). **O tempo não para no mapa**: os Zots continuam
  andando, e dá para andar/virar com o mapa aberto.
- **Níveis maiores e Zots mais rápidos/numerosos**: labirinto
  8×8 no nível 1, 10×10 no 2, 12×12 do 3 em diante; Zots de
  2 até 5 (um a mais a cada dois níveis) e passo do Zot cada
  vez mais curto (de ~1,2 s por célula no nível 1 até ~0,5 s
  nos níveis altos).
- Som AY original: passos, batida na parede, virada, chave,
  saída de nível, morte com ruído, mapa, saída trancada, vida
  extra e o apito de aviso de proximidade.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha
Y1 da matriz: cima=I, baixo=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Virar 90° | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Avançar | `Q` (ou `I`) | cima (ou `I`) |
| Recuar (sem virar) | `A` | baixo (ponto do `Q`) |
| Abrir/fechar o mapa | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Segurar a direção repete o passo/virada a cada ~0,3 s. Não
misture os modos no meio da partida: no modo teclado, `Q` é
avançar; no modo joystick, o mesmo ponto elétrico é o "baixo"
(recuar).

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`tunnel-runner.wav`** (fita em áudio,
carregamento de cerca de **2 min 31 s**).

1. Copie `tunnel-runner.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `tunnel-runner.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — é o esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`.
- **Versão alternativa (BASIC):** `tunnel-runner-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play
  e, no prompt `OK`, digite **`RUN`** — **atenção: esta versão
  passa dos 16 KB** (BSS até `0x4010`) e só serve em máquina
  com mais memória; na base de 16 KB use a principal.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Movimento por células, sem deslize suave**: andar/virar é
  discreto (90° por virada), como no espírito do original, e a
  vista é de **bandas retas** (sem diagonais), com
  profundidade de até 7 células. Objetos só aparecem no
  corredor à frente — chave/saída/Zot numa abertura lateral
  não são desenhados de relance (o mapa e o aviso cobrem isso).
- **Ritmo**: medido no smoke, o laço parado roda a ~20
  quadros/s; o quadro que redesenha a vista (andar, virar,
  Zot se mexendo, abrir o mapa) pode levar ~0,2–0,5 s, então
  um toque muito curto pode ser perdido se cair no meio do
  redesenho — segurar a tecla até ver o efeito resolve. A
  temporização compensada por dt mantém Zots e avisos perto
  do tempo real. A tela de título leva ~2,5 s para desenhar.
- **Labirinto limitado a 12×12** (8×8 → 10×10 → 12×12) para
  caber nos 16 KB com pilha; depois disso a dificuldade sobe
  só por Zots mais numerosos e rápidos (teto de 5). Um jogador
  só, sem as opções de dificuldade do original e sem o
  relógio/limite de tempo de algumas versões — a pressão aqui
  é só dos Zots.
- A reserva BASIC **não cabe nos 16 KB** (ver seção do modo de
  jogo); a principal (TLOAD) cabe.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **35/35 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (avançar, virar, recuar e mapa no teclado e no
joystick, com o bit Q como recuar no modo joystick), batida
na parede, mapa abrindo/fechando, saída trancada sem a chave,
chave (+500), saída com a chave subindo de nível com
labirinto maior, aviso de proximidade (distância, nível de
aviso e apito no canal B do AY), Zot caçando e aproximando,
morte e renascimento, placar de 6 dígitos no HUD e fim de
jogo com volta ao título. `preview.png` e `preview-title.png`
saem do framebuffer CG6 desse teste e foram conferidos
visualmente.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick no MAME4droid. Se a imagem
sair deslocada ou em modo errado, uma foto da tela resolve o
diagnóstico.

## Arquivos

- `src/tunnel-runner.c` — código-fonte completo e original
  (~1.600 linhas, incluindo plot/retângulo e fonte em
  assembly, gerador de labirinto e busca em largura).
- `tunnel-runner.bin` / `tunnel-runner.cas` /
  `tunnel-runner.wav` — principal (modo de jogo/TLOAD, origem
  `0x0100`, 15.666 bytes; BSS termina em `0x3E32`, folga de
  pilha até `0x3FFF` nos 16 KB).
- `tunnel-runner-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.419 bytes; BSS até `0x4010`, **passa dos
  16 KB** — só para máquina com mais memória).
- `tunnel-runner.map` / `tunnel-runner-basic.map` — símbolos
  do build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

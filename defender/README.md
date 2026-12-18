# Defender MC-1000

Porte homebrew inspirado no clássico de defesa planetária
(Defender, Atari 2600, nº 28 do catálogo Top 100), recriado do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais — nenhum código ou
gráfico do cartucho original foi copiado. Crédito:
**Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor do
Freeway/H.E.R.O./Pitfall! MC-1000, que já funcionou no
aparelho: desenho incremental (sem piscada), leitura direta da
matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  gráfico, GM=`110` (CG6), CSS=0 — verde/amarelo/azul/vermelho.
- **Por quê CG6 e não RG6:** aqui a cor é informação de jogo.
  No scanner/radar, humanoide **verde**, raptor/mutante
  **vermelho** e nave **amarela** se distinguem de relance, e o
  rapto fora da tela — o coração do Defender — só é legível
  com essa codificação. Em RG6 (256×192, 2 cores) os pontos do
  radar seriam todos iguais. Na tela vale o mesmo: terreno
  verde de borda amarela, céu azul, alienígenas vermelhos.
  **Custo declarado:** 128 de largura (nave e alienígenas mais
  largos em proporção que no original) e céu azul em vez de
  preto.
- **Desenho incremental:** nave e alienígenas com **save-under**
  (bytes da VRAM sob o sprite guardados e restaurados ao
  apagar; recorte nas bordas em assembly), humanoides apagados
  repintando o fundo, e o **terreno rola por deslocamento de
  pixels** da faixa do solo em assembly — só a coluna nova que
  entra na tela é desenhada. Radar e HUD só redesenham o que
  mudou. Nada de apagar a tela a cada quadro.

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
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- Você voa sobre um **mundo circular de 1024 pixels (8 telas)**
  que envolve: voando sempre para um lado, volta ao ponto de
  partida. O terreno ondulado rola sob a nave, que tem
  **inércia** (acelera, vira e desacelera) e a câmera persegue
  a âncora conforme o rumo, para você enxergar à frente.
- No topo, o **scanner/radar mostra o mundo inteiro**:
  humanoides verdes, raptores/mutantes vermelhos, nave amarela
  e dois traços amarelos marcando a janela visível. Humanoide
  sendo raptado **pisca amarelo** no radar.
- **10 humanoides** vivem no solo. Os alienígenas descem atrás
  do humanoide mais próximo, **agarram e sobem com ele**; se
  chegarem ao topo, o humanoide se perde e o raptor **vira
  mutante** — rápido e perseguidor. Atire no raptor e
  **apanhe o humanoide em queda** (+500) devolvendo-o ao solo
  (+500); queda de muito alto mata o humanoide.
- **Bomba inteligente:** 3 no início, limpa todos os
  alienígenas **na tela** (com clarão), sem gastar tiro.
  **Hiperespaço:** teleporte para um ponto qualquer do mundo,
  mas **1 em 4 vezes a nave não volta** e perde uma vida.
- **Pontos:** alienígena derrubado **150**, apanhar humanoide
  **500**, devolver ao solo **500**, bônus de fim de onda
  **100 por humanoide** vivo. **Vida e bomba extras a cada
  10.000 pontos** (bombas até 5). Começa com 3 vidas e 3
  bombas; placar trava em 60.000.
- Cada **onda** traz mais raptores (10, 12, 14… até 20), mais
  simultâneos (até 6) e mais rápidos. Se **todos os humanoides
  morrerem**, o planeta se perde: o terreno achata e todos os
  raptores — inclusive os que ainda vão nascer na onda — viram
  mutantes até a onda acabar.
- Som AY original: tiro descendo, explosão com ruído, alarme
  do rapto, resgate, morte/bomba e hiperespaço.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Voar (acelera e vira) | `O` / `P` | esquerda / direita |
| Subir / descer | `Q` / `A` | cima / baixo |
| Atirar | `M` ou espaço | botão de fogo |
| Bomba inteligente | `B` | baixo + fogo |
| Hiperespaço | `H` | cima + fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".
No joystick, atirar segurando cima ou baixo dispara o
hiperespaco ou a bomba em vez do tiro — solte a direção para
atirar reto. As teclas `B` e `H` vêm da aritmética da matriz
(linha = ASCII&7, bit = (ASCII>>3)&7, que confere com todas
as teclas já provadas no aparelho) e funcionam nos dois modos,
mas ainda não foram confirmadas no MAME4droid do Marcelo.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`defender.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `defender.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `defender.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `defender-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Alienígenas não atiram**: o perigo é a colisão, sobretudo
  com os mutantes perseguidores. Sem baiter, bomber ou pod —
  só raptores e mutantes. Um jogador só.
- O tiro da nave **não mata humanoides** (sem fogo amigo) e a
  nave não bate no terreno (voa rente ao solo para resgatar).
- Os **humanoides são restaurados a cada onda** (10 sempre),
  inclusive depois de um planeta perdido; o terreno achatado
  também volta ao normal na onda seguinte.
- A bomba inteligente só atinge quem está **na tela**; o
  hiperespaço pode matar (1 em 4) mesmo sem inimigo por perto.
- **Céu azul e 128 de largura**, custo do CG6 — ver seção de
  vídeo. O desenho em C rende cerca de 12 quadros/s com a
  lógica compensada por dt (até 3 passos por quadro); o ritmo
  exato no aparelho ainda não foi confirmado.
- A versão BASIC de reserva termina o BSS em `0x3FAD`, com
  folga de pilha curta nos 16 KB; a principal (gaming) termina
  em `0x3DCF`, com folga confortável.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **32/32 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (voar, subir/descer com o bit Q nos dois sentidos,
atirar e derrubar mutante, bomba por `B` e por baixo+fogo),
rapto com subida e mutante no topo, apanhar em queda e
devolver ao solo, hiperespaço, bônus e avanço de onda, planeta
perdido com raptores virando mutantes, placar espelhado no
modo de jogo, fim de jogo e volta ao título. `preview.png` e
`preview-title.png` saem do framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick no MAME4droid — em especial
as teclas `B`/`H`, derivadas da aritmética da matriz mas ainda
não confirmadas no aparelho. Se algo sair errado (cor, tecla
morta, ritmo), uma foto da tela resolve o diagnóstico.

## Arquivos

- `src/defender.c` — código-fonte completo e original
  (~1.760 linhas, com os trechos em assembly do motor).
- `defender.bin` / `defender.cas` / `defender.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.567 bytes; BSS
  termina em `0x3DCF`, folga de pilha até `0x3FFF` nos 16 KB).
- `defender-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.320 bytes; BSS até `0x3FAD`).
- `defender.map` / `defender-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

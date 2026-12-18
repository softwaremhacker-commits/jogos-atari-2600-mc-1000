# Asteroids MC-1000

Porte homebrew inspirado no clássico Asteroids (Atari 2600,
nº 9 do catálogo Top 100), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva**.

Sequência 02 do conjunto **MC 1000 Software** (conversões dos
100 principais jogos do Atari 2600, pedido de 2026-12-18).
Reaproveita o motor do Freeway/HERO/River Raid/Missile Command
MC-1000: leitura direta da matriz pelo AY-3-8910, IRQ própria
de 368 Hz só contando ticks, temporização compensada por dt e
modo de jogo inicializado. O desenho é incremental: só o objeto
que mudou de pixel é apagado/redesenhado (contornos em bitmaps
originais com blit em assembly; os asteroides são redesenhados
em quadros alternados), nunca a tela toda.

## Vídeo: modo RG6/HGR do MC6847

- **RG6: 256×192, 2 cores, 1 bit por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x9E`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`111` (RG6), bit1 CSS=1 (branco sobre preto;
  CSS=0 seria verde sobre verde-escuro), bit0=0 (acesso da CPU
  à VRAM, como no Freeway v2 testado no aparelho).
- **Por quê RG6 e não CG6:** o jogo é feito de contornos finos
  sobre fundo escuro — nave que gira em 32 direções, asteroides
  derivando, tiros e disco — e a resolução horizontal de 256
  (contra 128 do CG6) dá ângulos de giro e trajetórias legíveis
  e espaço para muitos objetos pequenos ao mesmo tempo. Não
  houve dúvida real entre os modos: a cena não pede as 4 cores
  do CG6, pede resolução. **Custo declarado: só 2 cores**
  (branco/preto), como no Missile Command da sequência 01.
- Posições e velocidades em ponto fixo de 4 bits (1/16 de
  pixel por passo de ~1/30 s), tudo bem dentro do `int` de
  16 bits; as colisões testam |dx|/|dy| antes de elevar ao
  quadrado, para não estourar o `int`.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`. Cabe na máquina base de 16 KB
  (BSS termina em `0x3DA2`).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA` (pontos/10) e `MC_SCOREB` (recorde/10).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização (BSS até `0x3F80`).

## O jogo

- A **nave gira** (32 direções), **acelera com inércia** (com um
  arrasto mínimo) e **atravessa as bordas** da tela
  (wrap-around, com a cópia do outro lado desenhada enquanto
  cruza). O mesmo vale para asteroides e tiros.
- **Asteroides grandes** derivam e, atingidos, **se dividem em
  dois médios**, que se dividem em **dois pequenos**, cada vez
  mais rápidos. **Pontos: grande 20, médio 50, pequeno 100.**
- **Tiros com alcance limitado** (até 4 da nave por vez, vida
  de ~1,4 s). Tiro do disco também quebra asteroide, sem pontos.
- **Disco voador** de tempos em tempos, cruzando a tela com
  zigue-zague: o **grande** atira sem mira (**200 pontos**) e o
  **pequeno** atira mirado na nave, com erro que diminui nas
  ondas avançadas (**1.000 pontos**). O pequeno só aparece da
  onda 3 ou dos 8.000 pontos em diante, cada vez mais provável.
- **Hiperespaço** (baixo): teleporte para um ponto aleatório,
  velocidade zerada — com **risco de 1 em 8 de explodir** na
  volta, além de poder cair em cima de um asteroide.
- **3 vidas**, **vida extra a cada 10.000 pontos** (teto de 9).
  Ao renascer, a nave espera o centro livre e pisca invulnerável
  por ~2 s. **Ondas** com mais asteroides grandes (4 na onda 1,
  +1 por onda até 8) e mais rápidos. Recorde guardado enquanto
  o programa estiver ligado.
- Som AY original: tiro, explosões com ruído, propulsão (ruído
  fraco), sirene do disco, hiperespaço, morte da nave e fanfarra
  da vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: cima=I, baixo=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Girar a nave | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Propulsão | `Q` (ou `I`) | cima (ou `I`) |
| Hiperespaço | `A` | baixo (ponto do `Q`) |
| Atirar | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
é propulsão; no modo joystick, o mesmo ponto elétrico é o
"baixo" (hiperespaço).

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`asteroids.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `asteroids.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `asteroids.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — é o esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `asteroids-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 2 cores** (branco/preto), custo do RG6 — ver seção de
  vídeo. Um jogador só, sem o modo de 2 jogadores nem opções
  de dificuldade do original.
- A nave gira em 32 direções na física, mas o desenho tem 16
  ângulos (bitmap a cada 22,5°). Os asteroides têm 2 formas.
- Teto de **20 asteroides simultâneos** (pool fixo): se o pool
  encher numa divisão, o filho excedente se perde. Ondas com
  no máximo 8 asteroides grandes iniciais.
- A taxa de quadros medida no smoke é de ~7 quadros/s com
  muitos objetos (o blit dos contornos é o custo); a
  temporização compensada por dt (até 6 passos por quadro)
  mantém a velocidade do jogo em tempo real, com movimento
  mais saltado que o original. Os asteroides são redesenhados
  em quadros alternados pelo mesmo motivo.
- Ao apagar um objeto que se sobrepõe a outro, o contorno do
  outro pode ficar com uma falha até ele mudar de pixel. O HUD
  fica atrás dos objetos que cruzam o topo e é redesenhado
  quando eles saem.
- A tela de título leva ~2 s para desenhar (custo do desenho
  em C do sdcc, mesma faixa dos jogos anteriores).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **28/28 verificações OK**:
vídeo RG6 (`0x9E`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (girar, acelerar, atirar e hiperespaço no teclado e no
joystick, com o bit Q como baixo no modo joystick), tiro
quebrando asteroide grande com divisão e pontos, wrap-around
da nave, disco voador aparecendo, vida extra aos 10.000
pontos, fim de jogo e volta ao título, e onda limpa avançando
para a onda 2 com 5 asteroides. `preview.png` e
`preview-title.png` saem do framebuffer RG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick no MAME4droid — e o RG6
segue sem confirmação no aparelho do Marcelo (o Missile
Command, primeiro em RG6, também aguarda esse teste). Se a
imagem sair verde, deslocada ou em modo errado, uma foto da
tela resolve o diagnóstico. O tiro mirado do disco pequeno e
ondas avançadas não são exercitados pelo smoke.

## Arquivos

- `src/asteroids.c` — código-fonte completo e original
  (~1.970 linhas, incluindo bitmaps e blit/linha em assembly).
- `asteroids.bin` / `asteroids.cas` / `asteroids.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.522
  bytes; BSS termina em `0x3DA2`, folga de pilha até `0x3FFF`
  nos 16 KB).
- `asteroids-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.275 bytes; BSS até `0x3F80`).
- `asteroids.map` / `asteroids-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (RG6 branco/preto, ×3).

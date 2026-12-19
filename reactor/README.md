# Reactor MC-1000

Conversão homebrew inspirada no clássico Reactor (Atari 2600,
Parker Bros.), recriada do zero em C para o **CCE MC-1000**
(z88dk, alvo `+mc1000`), no conjunto **MC 1000 Software**
(pedido de 2026-12-18). Código, desenhos e sons são originais —
nenhum código ou gráfico do cartucho original foi copiado.
Crédito: **Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor dos portes anteriores do conjunto
(Freeway/H.E.R.O./Solar Fox/Asteroids MC-1000): leitura direta
da matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando
ticks, temporização compensada por dt e modo de jogo
inicializado. O desenho é incremental: só nave, partículas e
isca que mudaram de pixel são apagados/redesenhados; parede,
núcleo e hastes só são redesenhados quando o raio muda (ou
reparados periodicamente se um objeto os riscou ao passar).
O anel da parede é desenhado em assembly (128 pontos), porque
a versão em C custava ~0,4 s por redesenho.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta verde/amarelo/azul/vermelho.
- **Por quê CG6 e não RG6/HGR:** a cena pede leitura por cor —
  fundo azul, parede e nave verdes, núcleo e isca vermelhos,
  partículas e hastes amarelas. Ameaça (núcleo/parede), alvo
  (partículas) e ferramenta (hastes/isca) se distinguem de
  relance. A arena cabe nos 128 px de largura; em RG6
  (256×192, 2 cores) o anel seria mais fino, mas núcleo,
  partículas, hastes e isca virariam o mesmo branco. Não houve
  dúvida real entre os modos.
- A física é circular (unidades do reator, ponto fixo de
  4 bits); na tela a câmara é uma **elipse larga** de
  ~112×148 px, como a câmara oval da versão do Atari 2600,
  com o anel segmentado (blocos 3×2).

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo
  de jogo em `0x0100`–`0x01FF`. **Cabe na máquina base de
  16 KB** (binário de 14.077 bytes; BSS termina em `0x37FD`).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros: música/shape desligados com `0xFF`, ganchos
  `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem tecla pendente,
  placares zerados — e **espelha o placar** em `MC_SCOREA`
  (pontos/100) e `MC_SCOREB` (recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**. A IRQ de 368 Hz é própria (só conta ticks)
  e entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização (13.830 bytes; BSS até
  `0x39DB`) e **também cabe nos 16 KB**.

## O jogo

- A **nave tem inércia** (acelera nas direções, sem giro, com
  arrasto leve) dentro da câmara do reator. **Não há tiro:**
  a nave **empurra as partículas** inimigas. Só o **impacto
  rápido** contra a parede destrói a partícula (**100
  pontos**); contato lento apenas rebate — senão a partícula
  se destruiria sozinha derivando.
- A **câmara encolhe** com o tempo e o **núcleo central
  cresce** (a cada dois encolhimentos). Tocar na **parede** ou
  no **núcleo** mata a nave; a fase recomeça com a câmara
  reaberta. Partícula que bate no núcleo rebate, não morre.
- **Isca (decoy):** o botão solta uma isca na posição da nave
  (estoque de **3 por fase**, dura ~6 s, uma ativa por vez).
  As partículas são atraídas para ela e ganham velocidade —
  dá para arrastá-las contra a parede ou para uma haste sem
  chegar perto.
- **Hastes de controle:** quatro hastes amarelas junto à
  parede (cima/baixo/esquerda/direita). Partícula rápida que
  atinge uma haste é destruída (**250 pontos**), o **núcleo
  encolhe** e a **câmara volta a abrir** — é o respiro que
  ganha tempo. Para a nave as hastes são seguras: empurram
  de volta, sem matar.
- **Fases:** limpar todas as partículas avança a fase, com
  bônus de 250×fase, **núcleo inicial maior** (10 na fase 1,
  +1 por fase até 18), **mais partículas** (4 na fase 1, +1
  por fase até 10) e encolhimento mais rápido.
- **3 vidas**, **vida extra a cada 10.000 pontos** (teto de
  6). Recorde guardado enquanto o programa estiver ligado.
- Som AY original: empurrão, destruição na parede (com ruído),
  haste resfriando, isca, morte da nave e fanfarra de
  fase/vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha
Y1 da matriz: cima=I, baixo=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Acelerar | `O`/`P` lados, `Q` cima, `A` baixo (ou `Y`/`1`/`I`) | direções (ou `Y`/`1`/`I`) |
| Soltar isca | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
é cima; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`reactor.wav`** (fita em áudio,
carregamento de cerca de **2 min 15 s**).

1. Copie `reactor.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `reactor.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — é o esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `reactor-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Um jogador só**, sem opções de dificuldade nem câmara de
  bônus separada do original. Placar com teto de 60.000.
- **Partículas não colidem entre si** e o rebote no núcleo e
  na parede é aproximado pelo eixo dominante, não pela normal
  exata do círculo. O empurrão é por proximidade (raio de
  7 unidades), não por contato de sprite.
- A câmara é uma **elipse segmentada** na tela (física
  circular), não o círculo liso do fliperama. Ao apagar um
  objeto que se sobrepõe à parede/núcleo, o anel pode ficar
  com uma falha até o reparo periódico (~1 s) ou a próxima
  mudança de raio.
- A taxa de quadros medida no smoke é de **~14 quadros/s**;
  a temporização compensada por dt (até 6 passos por quadro)
  mantém a velocidade do jogo próxima do tempo real, com
  movimento mais saltado que o original. O quadro em que a
  câmara muda de raio é mais pesado que os demais.
- Isca: 3 por fase, uma ativa por vez, ~6 s de duração —
  sem o estoque maior das fases avançadas do original.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **27/27 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado nas 4 cores, partida nos dois
modos de entrada (acelerar e soltar isca no teclado e no
joystick), contato lento rebatendo na parede, impacto rápido
destruindo a partícula (+100), haste resfriando o núcleo
(+250), empurrão da nave acelerando a partícula, câmara
encolhendo com o tempo, vida extra aos 10.000 pontos, núcleo
matando a nave com recomeço da fase, fase limpa avançando
para a fase 2 (5 partículas, núcleo maior), fim de jogo e
volta ao título. `preview.png` e `preview-title.png` saem do
framebuffer CG6 desse teste e foram conferidos visualmente.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick no MAME4droid. Se a imagem
sair deslocada ou em modo errado, uma foto da tela resolve o
diagnóstico. Fases avançadas (muitas partículas com a câmara
bem encolhida) não são exercitadas pelo smoke.

## Arquivos

- `src/reactor.c` — código-fonte completo e original
  (~1.650 linhas, incluindo o anel em assembly).
- `reactor.bin` / `reactor.cas` / `reactor.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 14.077 bytes; BSS
  termina em `0x37FD`, folga de pilha até `0x3FFF` nos 16 KB).
- `reactor-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (13.830 bytes; BSS até `0x39DB`, também cabe
  nos 16 KB).
- `reactor.map` / `reactor-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

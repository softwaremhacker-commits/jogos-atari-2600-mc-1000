# Combat MC-1000

Porte homebrew inspirado no clássico duelo de veículos
(Combat, Atari 2600, nº 29 do catálogo Top 100), recriado do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos, labirintos e sons são originais — nenhum
código ou gráfico do cartucho original foi copiado.
Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor do Freeway/HERO/
Pitfall/Missile Command MC-1000: desenho incremental (sem
piscada), leitura direta da matriz pelo AY-3-8910, IRQ própria
de 368 Hz só contando ticks, temporização compensada por dt
(acumulador de ticks, 30 passos/s em média) e modo de jogo
inicializado.

**O original é para 2 jogadores; aqui é 1 jogador contra a
IA**, que persegue e atira. A cada partida que você vence, a
IA fica mais difícil (gira e avança mais rápido, atira mais
seguido; nível mostrado no título e no fim da partida).

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores**, VRAM direta em `0x8000`. Porta
  `0x80 = 0x98` nos tanques (CSS=0: verde/amarelo/azul/
  vermelho — campo verde, paredes amarelas, você azul, IA
  vermelha) e `0x80 = 0x9A` nos aviões (CSS=1: buff/ciano/
  magenta/laranja — céu ciano, nuvens buff, você magenta, IA
  laranja). A troca de paleta entre os modos é só o bit CSS.
- **Por quê CG6 e não RG6:** o duelo vive de distinguir os
  dois lados por cor; em RG6/HGR (256×192, 2 cores) os dois
  veículos, as paredes e as nuvens seriam todos brancos sobre
  preto, e a leitura de quem é quem se perderia. **Custo
  declarado: metade da resolução horizontal** (128 contra
  256) — os veículos são silhuetas de blocos em 16 direções,
  não sprites finos.
- **Desenho incremental:** cenário desenhado uma vez por
  partida; veículos com **save-under** (bytes da VRAM sob o
  veículo guardados e restaurados ao apagar) e balas apagadas
  pixel a pixel com os pixels guardados. Nada de apagar a
  tela a cada quadro.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo
  de jogo em `0x0100`–`0x01FF`.
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar**
  em `MC_SCOREA` (seus pontos) e `MC_SCOREB` (pontos da IA).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio
  do quadro. A IRQ de 368 Hz é própria (só conta ticks) e
  entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

No título, esquerda/direita escolhem o modo entre cinco:
**TANQUE 1, TANQUE 2, TANQUE 3, BIPLANO e JATO**. Partidas
por tempo de **2:16** (como o original; o relógio pausa
durante a explosão/renascimento), placar dos dois lados no
topo, quem acertar mais vence. Acerto explode o veículo,
pontua e os dois renascem nas posições iniciais com breve
invulnerabilidade piscando.

- **Tanques:** três labirintos de paredes originais (cruz
  central, corredores e fortaleza). O tanque **gira** com
  esquerda/direita (16 direções) e **avança/recua** com
  cima/baixo; parede barra. O tiro **ricocheteia nas
  paredes** (reflete o eixo que bateu, vida renovada a cada
  ricochete) — inclusive pode acertar quem atirou, depois de
  uma carência inicial. Um tiro por vez por veículo.
- **Aviões:** biplano (lento e ágil) e jato (rápido, gira
  mais devagar), voo com **inércia, gravidade leve e
  arrasto**: esquerda/direita inclinam o avião pelas 16
  direções (dá para fazer **looping** girando sem parar),
  cima acelera, baixo freia. Atravessa as laterais da tela e
  quica no teto/solo. **Nuvens** são obstáculo visual: o
  avião some ao passar atrás delas. Tiro de avião não
  ricocheteia (some nas bordas).
- **IA:** persegue o jogador (direção mais alinhada das 16,
  com desvio simples de parede no tanque e travessia de
  laterais no avião), mantém distância de tiro no tanque e
  atira quando alinhada. **Dificuldade crescente:** cada
  partida vencida por você sobe o nível (até o nível 6); a
  IA gira/avança mais rápido e atira mais seguido.
- Som AY original: tiro, ping do ricochete, explosão com
  ruído, ronco baixo do motor, seleção e fanfarra/derrota.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha
Y1 da matriz: sobe=I, desce=Q, esquerda=Y, direita=1,
fogo=9). No título, os lados escolhem o modo de jogo nos
dois casos.

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Título: escolher modo | `O`/`P` | esquerda/direita |
| Girar o veículo | `O`/`P` | esquerda/direita |
| Avançar/acelerar | `Q` | cima |
| Recuar/frear | `A` | baixo |
| Atirar / começar / voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado,
`Q` avança; no modo joystick, o mesmo ponto elétrico é o
"baixo" (recuar/frear).

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da
máquina/DIP switches do MAME a opção **"JOYSTICK A (P1)
keyboard mapping" = On**: sem ela o joystick 1 não entra na
matriz e nenhum código do jogo consegue ligá-la de dentro. O
teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`combat.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `combat.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `combat.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, escolha o modo com os lados e comece
   com **`M`** (teclado) ou com o **fogo do joystick**
   (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `combat-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play
  depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing
rápido, para emulador); para hardware real, recompilar sem
esse flag.

## Limites declarados

- **1 jogador contra a IA** (o original é 2 jogadores); sem
  modo para dois humanos no mesmo teclado/joystick.
- Sem as variações do cartucho (tiro guiado, tanque
  invisível, avião com bomba etc.): são os cinco modos
  acima, com um tiro por vez.
- A IA não planeja caminho no labirinto: persegue em linha
  reta com desvio simples e pode encostar numa parede por um
  tempo antes de contornar.
- Looping do avião é simplificado (girar pelas 16 direções
  com inércia/gravidade), sem o modelo de voo do original;
  nuvens são fixas e só escondem o avião.
- Veículos são silhuetas de blocos (custo do CG6 e dos
  16 KB); a tela de título leva ~1–2 s para desenhar.
- Cabe nos **16 KB**: binário gaming de 15.515 bytes, BSS
  termina em `0x3D9B` (folga de pilha até `0x3FFF`); a
  reserva BASIC tem 15.268 bytes, BSS até `0x3F4F`.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ
de 368 Hz, e lê variáveis do `.map`. **36/36 verificações
OK**: vídeo CG6 CSS=0 no título e CSS=1 nos aviões, página
do modo de jogo inicializada, vetor IM1 próprio, título
desenhado, seleção de modo girando nos dois sentidos,
partida de tanque nos dois modos de entrada (avançar, girar,
recuar com o bit Q no joystick, atirar), ricochete na
parede, IA se movendo, acerto pontuando com placar espelhado
no modo de jogo, fim por tempo com vitória subindo a
dificuldade, volta ao título, biplano voando com inércia/
inclinando/atirando, jato e labirinto 3 começando.
`preview.png` e `preview-title.png` saem do framebuffer CG6
desse teste.

**O que ele não prova:** carga da fita, cores exatas no
aparelho, ritmo e som reais e leitura do teclado/joystick
no MAME4droid — isso só o teste no aparelho confirma. Se
algo sair deslocado, com cor trocada ou sem responder, uma
foto da tela resolve o diagnóstico.

## Arquivos

- `src/combat.c` — código-fonte completo e original.
- `combat.bin` / `combat.cas` / `combat.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.515 bytes).
- `combat-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.268 bytes).
- `combat.map` / `combat-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local
  do projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida
  (tanques, labirinto cruz) e do título, do framebuffer do
  smoke (CG6 CSS=0, ×4).

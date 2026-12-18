# Stampede MC-1000

Porte homebrew inspirado no clássico do vaqueiro a cavalo
(Stampede, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos principais jogos
do Atari 2600). Reaproveita o motor do Freeway/H.E.R.O./
Pitfall!/Beamrider MC-1000, que já funcionou no aparelho:
desenho incremental (sem piscada), leitura direta da matriz
pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** a leitura deste jogo é por cor — pasto verde
  com céu azul e montanhas, bois vermelhos (o rápido é azul),
  cavalo e caveiras amarelos, vaqueiro de camisa vermelha e
  calça azul. As 4 pistas são faixas horizontais largas
  (centros em y=60/92/124/156) e os sprites têm 20–26 px de
  largura, o que cabe nos 128 px do CG6. O RG6/HGR (256×192,
  2 cores, usado no Missile Command) daria contorno mais fino
  do cavalo e dos bois, mas tudo branco sobre preto: a caveira
  (evitar) ficaria da mesma cor do boi (laçar) e o pasto
  perderia o verde, justamente a decisão central do jogo.
  **Custo declarado do CG6:** sprites mais grossos e só 4 cores
  (o boi é vermelho, não marrom — a paleta não tem marrom).
- **Desenho incremental:** o pasto (céu, sol, montanhas, faixas
  das pistas, tufos, cerca) é desenhado uma vez; cada entidade
  apaga só a sua caixa anterior, repintando o fundo procedural
  naquela caixa, e redesenha na posição nova. Nada de apagar a
  tela a cada quadro. `plot`/`rect_fast` em assembly no formato
  2 bits/pixel, reaproveitados do Freeway v2.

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
  código e a mesma inicialização. **As duas cabem na máquina
  base de 16 KB**: a principal tem 14.118 bytes (BSS até
  `0x3826`) e a reserva 13.871 bytes (BSS até `0x3A04`), com
  folga de pilha até `0x3FFF` nas duas.

## O jogo

- Você é o vaqueiro a cavalo em **4 pistas** horizontais. O
  rebanho entra pela direita e **foge para a esquerda**; você
  persegue **atrás** dele (à direita do boi), trocando de pista
  e acelerando/freando o cavalo.
- **Laço de alcance limitado** (38 px à frente do cavalo): só
  pega o boi **alinhado na mesma pista**, à frente e dentro do
  alcance, enquanto a argola se estende. Errar custa o tempo de
  recolher a corda antes do próximo laço.
- **Pontos por fileira:** pista de cima **100**, depois **75**,
  **50** e a de baixo **25**. Do nível 2 surge o boi **azul**,
  mais rápido e valendo o **dobro** da fileira.
- Boi que **escapa pela esquerda conta como perdido** (cabeças
  vermelhas no topo); **3 perdidos encerram** a partida, com o
  aviso "O REBANHO ESCAPOU!". A cada **1.500 pontos**, um
  perdido é recuperado.
- **Caveiras** no chão vêm pela direita numa pista: passar por
  cima **derruba o cavalo** — caído por ~2,5 s, sem controle, e
  nesse tempo o rebanho **foge em dobro**, então a queda costuma
  custar um boi escapado. Ao levantar, há uma breve
  invulnerabilidade (cavalo piscando).
- A cada **8 bois laçados**, sobe o **nível**: rebanho mais
  rápido e numeroso (até 8 bois simultâneos), surgimento mais
  frequente e caveiras mais seguidas. Recorde guardado enquanto
  o programa estiver ligado.
- Som AY original: laço assobiando, boi laçado, alarme de boi
  escapado, queda com ruído, fanfarra de nível, perdido
  recuperado e o clique dos cascos no galope.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Trocar de pista | `Q` sobe / `A` desce (ou `I`/`A`) | cima/baixo |
| Acelerar/frear | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Jogar o laço | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe de pista; no modo joystick, o mesmo ponto elétrico é o
"baixo" do joystick e desce de pista.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`stampede.wav`** (fita em áudio,
carregamento de cerca de **2 min 17 s**).

1. Copie `stampede.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `stampede.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `stampede-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 4 cores** e sprites grossos, custo do CG6 — ver seção de
  vídeo. Sem marrom na paleta, o boi comum é vermelho e o
  rápido é azul.
- Os bois **entram pela direita e passam pelo cavalo** antes de
  ficar à frente dele para o laço; boi e cavalo na mesma pista
  **não colidem** (o cavalo é desenhado por cima na passagem).
  Só a caveira derruba.
- O alcance do laço é **fixo** (38 px); não varia com a
  velocidade do cavalo. Um jogador só, sem escolha de
  dificuldade nem variações de jogo.
- A recuperação de um perdido a cada 1.500 pontos e o boi azul
  valendo o dobro são **simplificações/acréscimos declarados**
  desta conversão, no lugar das variações do original.
- A tela de título leva ~2 s para desenhar (custo do desenho em
  C do sccz80, mesma faixa dos outros portes); durante a
  partida o desenho é incremental e o dt compensa quadros
  lentos (até 3 passos por quadro).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **28/28 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (trocar de pista, mover o cavalo e jogar o laço no
teclado e no joystick), boi fugindo para a esquerda e laçado
alinhado atrás dele com pontos da fileira, placar espelhado em
`MC_SCOREA`, boi escapado contando como o 3º perdido com fim de
jogo e volta ao título, e caveira surgindo e derrubando o
cavalo. `preview.png` e `preview-title.png` saem do
framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. O nível 2+
(boi azul) e a recuperação de perdido não são exercitados pelo
smoke.

## Arquivos

- `src/stampede.c` — código-fonte completo e original
  (~1.430 linhas).
- `stampede.bin` / `stampede.cas` / `stampede.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 14.118 bytes; BSS
  termina em `0x3826`, folga de pilha até `0x3FFF` nos 16 KB).
- `stampede-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (13.871 bytes; BSS até `0x3A04`, também cabe
  nos 16 KB).
- `stampede.map` / `stampede-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

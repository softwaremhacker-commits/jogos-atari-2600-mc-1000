# Moon Patrol MC-1000

Porte homebrew inspirado no clássico do buggy lunar (Moon
Patrol, Atari 2600), recriado do zero em C para o **CCE
MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons são
originais — nenhum código ou gráfico do cartucho original foi
copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos principais jogos
do Atari 2600). Reaproveita o motor do Freeway/H.E.R.O./
Pitfall!/Beamrider MC-1000, que já funcionou no aparelho:
leitura direta da matriz pelo AY-3-8910, IRQ própria de 368 Hz
só contando ticks, temporização compensada por dt, desenho
incremental e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** a leitura deste jogo é por camadas de cor —
  céu azul com estrelas, montanhas distantes vermelhas,
  colinas próximas verdes, solo lunar amarelo, buggy
  amarelo/vermelho, OVNI e pedras vermelhos, cratera azul. É o
  parallax em três camadas que dá a sensação de velocidade. O
  RG6/HGR (256×192, 2 cores, usado no Missile Command) daria
  rolagem mais fina, mas tudo branco sobre preto: as três
  camadas se confundiriam numa silhueta só e a cratera (pular)
  ficaria parecida com a pedra (atirar), justamente a decisão
  central do jogo. **Custo declarado do CG6:** rolagem em
  passos de 4 px por camada e sprites mais grossos.
- **Rolagem por faixas da VRAM:** cada camada é uma faixa de
  linhas deslocada 1 byte (4 px) para a esquerda em assembly
  quando acumula o passo — montanhas a 1/4 da velocidade,
  colinas a 1/2, solo na velocidade cheia — desenhando só a
  coluna nova da direita. As entidades são apagadas repintando
  o fundo procedural da sua caixa (os perfis das camadas são
  funções determinísticas do deslocamento de cada faixa).
  Nada de apagar a tela inteira a cada quadro.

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

- O **buggy lunar rola para a direita** sobre a superfície da
  Lua, com parallax em três camadas. **Esquerda/direita regulam
  a velocidade** em 5 níveis (o buggy avança e recua na tela
  conforme o nível, como no clássico): rápido rende mais bônus
  de tempo, mas deixa menos tempo de reação.
- **Salto** sobre **crateras** e **minas** (a mina pisca e é
  indestrutível: só pulando). Cair numa cratera ou bater em
  pedra, tanque ou mina custa uma vida.
- **Um botão de fogo, dois tiros ao mesmo tempo**, como no
  clássico: para a **frente** (destrói **pedras**, 50 pts, e
  **tanques**, 200 pts) e para **cima** (derruba **OVNIs**,
  100 pts).
- **OVNIs** atravessam o céu **bombardeando**: a bomba que cai
  no solo **abre uma cratera nova** no caminho — derrubar o
  OVNI antes evita o buraco. **Tanques** atiram contra o buggy;
  pular evita o tiro.
- **Percurso em trechos com pontos de controle:** 10 trechos
  por percurso, letras **A a J** no HUD com barra de progresso.
  Chegar ao próximo ponto de controle rende **bônus por tempo**
  (até 500 pts, conforme a velocidade média no trecho).
  Completar o percurso vale **+1.000 pts** e recomeça no
  trecho A, mais difícil: obstáculos mais frequentes, OVNIs
  mais rápidos e em maior número, bônus de tempo mais apertado.
- **3 vidas**, vida extra a cada **10.000 pts** (máx. 5).
  Recorde guardado enquanto o programa estiver ligado.
- Som AY original: tiro, explosão com ruído, salto, bomba,
  ponto de controle, fim de percurso, vida extra, morte e o
  **ronco do motor** seguindo a velocidade.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Regular a velocidade | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Saltar | `Q` (ou `I`) | cima (ou `I`) |
| Atirar (frente + cima) | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
salta; no modo joystick, o mesmo ponto elétrico é o "baixo"
(que também freia, como o `A` no teclado) e o salto é o cima
do joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`moonpatrol.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `moonpatrol.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `moonpatrol.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `moonpatrol-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 4 cores** e rolagem em passos de 4 px por camada, custo
  do CG6 — ver seção de vídeo. O desenho roda a cerca de
  **14 quadros/s** no emulador (a lógica compensa por dt e
  mantém a velocidade do jogo); o título e o início do percurso
  levam ~1–2 s para desenhar, custo do desenho em C do sccz80,
  mesma faixa dos outros portes.
- **Percurso simplificado:** 10 trechos (A–J) por percurso, em
  vez das 26 letras do arcade; os obstáculos são gerados por
  sorteio com espaçamento mínimo, não um traçado fixo decorável
  por trecho. Sem os trechos especiais (campo de minas denso,
  etc.) nem a tela de mapa do original.
- **Um tiro de cada vez em cada sentido** (frente e cima),
  como no clássico; segurar o fogo repete quando o tiro sai.
  Mina e cratera são indestrutíveis: só pulando.
- O OVNI atravessa em linha reta (sem o balanço vertical do
  original) e o tanque é estacionário, mas atira. Um jogador
  só, sem escolha de dificuldade — a dificuldade sobe a cada
  percurso completado.
- Estrelas e salpicos do solo apagados pela passagem das
  entidades não são repintados na hora; entram de novo pela
  direita com a rolagem.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **30/30 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (acelerar/frear, saltar e pousar, atirar nos dois
sentidos no teclado e no joystick), obstáculo se aproximando e
pedra destruída a tiro com pontos, placar espelhado em
`MC_SCOREA`, OVNI atravessando, bombardeando e abrindo cratera,
ponto de controle com bônus, fim de percurso avançando ao
percurso 2, morte ao bater sem pular, fim de jogo e volta ao
título. `preview.png` e `preview-title.png` saem do
framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico.

## Arquivos

- `src/moonpatrol.c` — código-fonte completo e original
  (~1.810 linhas).
- `moonpatrol.bin` / `moonpatrol.cas` / `moonpatrol.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.392 bytes;
  BSS termina em `0x3D20`, folga de pilha até `0x3FFF` nos
  16 KB).
- `moonpatrol-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.145 bytes; BSS até `0x3EFE`, também cabe
  nos 16 KB).
- `moonpatrol.map` / `moonpatrol-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

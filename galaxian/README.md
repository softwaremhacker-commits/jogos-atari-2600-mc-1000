# Galaxian MC-1000

Porte homebrew inspirado no clássico da formação de
alienígenas que mergulha em ataques (Galaxian, Atari 2600,
nº 27 do catálogo Top 100), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e
sons são originais — nenhum código ou gráfico do cartucho
original foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600, pedido de 2026-12-18). Reaproveita o
motor dos portes anteriores (Freeway/H.E.R.O./Pitfall
MC-1000): desenho incremental (sem piscada), leitura direta
da matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando
ticks, temporização compensada por dt e modo de jogo
inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta
  em `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 =
  0x98`: bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0,
  bits4–2 GM2/GM1/GM0=`110` (CG6), bit1 CSS=0 (verde,
  amarelo, azul, vermelho), bit0=0 (acesso da CPU à VRAM,
  como nos portes testados no aparelho).
- **Por quê CG6 e não RG6/HGR (256×192, 2 cores):** a
  leitura do jogo é por cor — as fileiras de azuis, roxos e
  vermelhos e a nave capitânia valem pontos diferentes e
  precisam se distinguir num relance, e os tiros são
  verticais. As 10 colunas da formação cabem nos 128 px do
  CG6 com sprites de 8 px; a resolução extra do RG6 não
  compraria nada e custaria as cores que identificam cada
  fileira. Não houve dúvida real entre os modos.
- **Limite de paleta declarado:** o fundo é azul, a cor
  mais escura do conjunto CSS=0 (o "espaço"), então os
  alienígenas **azuis são desenhados em verde** e os
  **roxos em amarelo com detalhes vermelhos** — o MC6847
  não tem roxo nem um azul claro que se destaque do fundo
  azul. Vermelhos são vermelhos e a capitânia é amarela
  com núcleo vermelho, maior que os demais. Cada fileira
  também tem desenho próprio, então a identificação não
  depende só da cor.
- **Desenho incremental:** a formação só é redesenhada
  quando o balanço muda de pixel (a faixa da formação é
  apagada de uma vez e os 46 são redesenhados com um blit
  em assembly especializado e sprites pré-deslocados nas 4
  fases de x — o blit genérico dos moldes custava dezenas
  de milhares de ciclos por sprite e inviabilizava 46
  alienígenas); mergulhadores, tiros, explosões e nave são
  apagados pela caixa antiga (com as estrelas repostas) e
  redesenhados só quando se movem. Nada de apagar a tela a
  cada quadro.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000
  -subtype=gaming` (startup=2): carregamento por **TLOAD**,
  origem `0x0100`, entrada em `0x0200`, página de variáveis
  de sistema do modo de jogo em `0x0100`–`0x01FF`.
- Na partida, o jogo **reinicializa essa página** nos
  valores seguros do cabeçalho do crt0: música/shape
  desligados com `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como
  `RET`, `MC_KEY0` sem tecla pendente, placares zerados — e
  **espelha o placar** em `MC_SCOREA` (pontos/100) e
  `MC_SCOREB` (recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado)
  **não são encadeados**: eles mexem no AY-3-8910 e na tela
  no meio do quadro e foram contribuintes da piscada/
  entrada morta da v1 do Freeway. A IRQ de 368 Hz é própria
  (só conta ticks) e entrada, som e desenho são diretos no
  hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o
  mesmo código e a mesma inicialização.

## O jogo

- **Formação de 46 alienígenas** balançando no topo: 2
  naves capitânias, 6 vermelhos, 8 roxos e 30 azuis (3
  fileiras), com batida de asas junto do balanço.
- **Mergulhos individuais:** alienígenas saem da formação
  em curva, **atiram durante o mergulho** (tiros mirados
  de leve na sua nave) e, se passarem por você, **voltam à
  formação pelo topo** da tela.
- **Esquadrilha da capitânia:** a cada cinco mergulhos, uma
  capitânia mergulha **escoltada por até dois vermelhos**.
  Derrubá-la com as duas escoltas vivas no mergulho paga
  **300 pontos**; com uma, **200**; sozinha (ou na
  formação), **60**.
- Sua nave fica na base e tem **um tiro por vez** — só dá
  para atirar de novo quando o tiro acerta ou sai da tela.
- **Pontos:** azul **30**, roxo **40**, vermelho **50**,
  capitânia **60** — **o dobro mergulhando** (60/80/100),
  fora o bônus de esquadrilha acima.
- **3 vidas**, vida extra a cada **7.000 pontos**. Morrer
  por tiro ou colisão com mergulhador; renasce no centro
  com breve invulnerabilidade piscante.
- **Ondas crescentes:** limpar a formação traz outra, com
  mergulhos mais frequentes, mais mergulhadores simultâneos
  (até 6), tiros inimigos mais rápidos e, da onda 3,
  mergulhos mais velozes. Com 6 ou menos alienígenas
  restantes, o ritmo de mergulho dobra (frenesi de fim de
  onda). Recorde guardado enquanto o programa estiver
  ligado.
- Som AY original: tiro subindo, acerto, explosão com
  ruído, **assobio contínuo dos mergulhadores** no canal B,
  fanfarra do bônus da capitânia e da vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1**
(linha Y1 da matriz: sobe=I, desce=Q, esquerda=Y,
direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover a nave | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Atirar | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da
máquina/DIP switches do MAME a opção **"JOYSTICK A (P1)
keyboard mapping" = On**: sem ela o joystick 1 não entra
na matriz e nenhum código do jogo consegue ligá-la de
dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`galaxian.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `galaxian.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `galaxian.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde
   carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `galaxian-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê
  Play e, no prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play
  depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no
MAME, `.wav`. As fitas foram geradas com `-Cz--fast`
(timing rápido, para emulador); para hardware real,
recompilar sem esse flag.

## Limites declarados

- **Cores das fileiras adaptadas à paleta** (azuis em
  verde, roxos em amarelo/vermelho) — ver seção de vídeo.
- As **estrelas são fixas** (não rolam como no original) e
  ficam abaixo da faixa da formação, para o redesenho da
  formação não precisar repô-las.
- A curva do mergulho é um balanço lateral amortecido em
  direção ao lado da sua nave, não a trajetória exata do
  original; o tiro inimigo mira de leve, sem a precisão do
  arcade. A capitânia mergulha em ritmo fixo (a cada cinco
  mergulhos), não pela lógica de escolta do original.
- Um jogador só; sem escolha de dificuldade/variações.
- O balanço da formação avança 1 px a cada 9 passos de
  lógica (custo de redesenhar 46 sprites); o ritmo geral
  medido no emulador genérico ficou em ~24 passos/s contra
  a meta de 30, com compensação por dt — **ritmo no
  aparelho ainda não confirmado**.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador
Z80 genérico (sem BIOS): simula AY-3-8910 com a direção do
reg7 imposta (começando errada de propósito), porta `0x80`
e IRQ de 368 Hz, e lê variáveis do `.map`. **31/31
verificações OK**: vídeo CG6 (`0x98`), página do modo de
jogo inicializada, vetor IM1 próprio, título desenhado com
tabela de pontos, partida nos dois modos de entrada (nave
nos dois sentidos e tiro no teclado e no joystick),
formação de 46 balançando, tiro derrubando alienígena da
formação e pontuando, placar espelhado no modo de jogo,
mergulho individual com tiro durante o mergulho e volta à
formação pelo topo, capitânia mergulhando escoltada por
dois vermelhos e bônus de 300 ao derrubá-la com a escolta
viva, onda limpa avançando para a onda 2, morte por
colisão, fim de jogo e volta ao título. `preview.png` e
`preview-title.png` saem do framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas no
aparelho, ritmo e som no MAME4droid e leitura real do
teclado/joystick — isso só o teste do Marcelo no
MAME4droid confirma. Se algo sair deslocado, com cor
trocada ou ritmo errado, uma foto da tela resolve o
diagnóstico.

## Arquivos

- `src/galaxian.c` — código-fonte completo e original
  (~1.540 linhas).
- `galaxian.bin` / `galaxian.cas` / `galaxian.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.247
  bytes; BSS termina em `0x3C8F`, folga de pilha até
  `0x3FFF` nos 16 KB).
- `galaxian-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.000 bytes; BSS até `0x3E6D`).
- `galaxian.map` / `galaxian-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local
  do projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80
  genérico.
- `preview.png` / `preview-title.png` — prévia da partida
  (formação, mergulhadores e tiro inimigo) e do título, do
  framebuffer do smoke (CG6, ×4).

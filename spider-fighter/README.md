# Spider Fighter MC-1000

Porte homebrew inspirado no clássico de proteger as frutas do
pomar das aranhas que descem em zigue-zague para roubá-las
(Spider Fighter, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e
sons são originais — nenhum código ou gráfico do cartucho
original foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600, pedido de 2026-12-18). Reaproveita o
motor dos portes anteriores (Freeway/H.E.R.O./Galaxian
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
  leitura do jogo é por cor — o pomar verde, as frutas
  vermelhas, amarelas e verdes, as aranhas vermelhas de
  pernas amarelas e o céu azul se distinguem num relance, e
  os tiros são verticais. Os 128 px comportam as 6 frutas e
  o zigue-zague das aranhas com sprites de 12 px; a
  resolução extra do RG6 não compraria nada e custaria as
  cores que identificam fruta, aranha e cenário. Não houve
  dúvida real entre os modos.
- **Limite de paleta declarado:** não há preto nem marrom
  no conjunto CSS=0, então as aranhas são **vermelhas de
  pernas amarelas** (não pretas) e os troncos são
  vermelhos. O céu é azul, a cor mais escura da paleta.
- **Desenho incremental:** aranhas (com o fio de teia
  curto), tiros, fruta bônus, frutas caindo, explosões e
  nave são apagados pela caixa antiga — com o cenário e as
  frutas do pomar repostos — e redesenhados só quando se
  movem. Nada de apagar a tela a cada quadro.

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

- **O pomar tem 6 frutas** (maçãs, laranjas e peras)
  penduradas nas árvores. As aranhas descem do topo em
  **zigue-zague**, miram numa fruta, pegam-na e **sobem de
  volta com ela**; se escaparem pelo topo, a fruta é
  roubada. **Perder as 6 frutas encerra o jogo.**
- **Atirar na aranha que carrega** uma fruta vale **200
  pontos** e a fruta **cai de volta ao seu lugar** no
  pomar; aranha sem fruta vale **100**. Até 3 tiros por
  vez.
- **Fruta bônus:** de tempos em tempos uma banana cai
  balançando do céu; **apanhá-la com a nave** vale **300,
  500 ou 700 pontos** (ciclo).
- **Ondas crescentes:** cumprir a cota de aranhas da onda
  (12 na onda 1, +2 por onda) avança para a próxima, com
  as frutas restauradas e **bônus de 100 pontos por fruta
  não roubada**. A cada onda as aranhas descem e sobem
  mais rápido, nascem mais seguidas e em maior número
  (até 6 ao mesmo tempo) e, **da onda 2 em diante,
  atiram** na sua nave (tiros mais rápidos da onda 4).
- **3 vidas**, vida extra a cada **10.000 pontos**. Morrer
  por tiro ou colisão com aranha; renasce no centro com
  breve invulnerabilidade piscante. Recorde guardado
  enquanto o programa estiver ligado.
- Som AY original: tiro, acerto, explosão com ruído,
  **patinhas das aranhas** no canal B, alarme de fruta
  pega/roubada e fanfarra do bônus e da vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1**
(linha Y1 da matriz: sobe=I, desce=Q, esquerda=Y,
direita=1, fogo=9). A nave se move nos dois eixos na faixa
abaixo do pomar.

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover a nave | `O`/`P` lados, `Q` sobe, `A` desce | direções (ou `Y`/`1`/`I`/`Q`) |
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

Arquivo principal: **`spider-fighter.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `spider-fighter.wav` para a pasta
   **`MAME4droid/roms`** do celular (nome exato, sem sufixo
   `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `spider-fighter.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde
   carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `spider-fighter-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê
  Play e, no prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play
  depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no
MAME, `.wav`. As fitas foram geradas com `-Cz--fast`
(timing rápido, para emulador); para hardware real,
recompilar sem esse flag.

## Limites declarados

- **Cores adaptadas à paleta** (aranhas vermelhas de
  pernas amarelas, troncos vermelhos) — ver seção de
  vídeo.
- A onda avança por **cota de aranhas derrubadas**, com
  bônus pelas frutas salvas — uma estrutura de ondas
  própria desta recriação, não a progressão exata do
  original. As frutas são sempre as mesmas 6, nos mesmos
  lugares, restauradas a cada onda.
- A **fruta bônus é apanhada com a nave**, não atingida
  pelo tiro; o fio de teia é um trecho curto acima da
  aranha, não um fio até o topo da tela.
- A aranha mira na fruta mais próxima e corrige a rota na
  descida; se errar a fruta, sobe vazia e sai de cena. Sem
  fruta no pomar, as aranhas descem e saem por baixo.
- Um jogador só; sem escolha de dificuldade/variações.
- O ritmo geral medido no emulador genérico segue a meta
  de ~30 passos/s com compensação por dt — **ritmo no
  aparelho ainda não confirmado**.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador
Z80 genérico (sem BIOS): simula AY-3-8910 com a direção do
reg7 imposta (começando errada de propósito), porta `0x80`
e IRQ de 368 Hz, e lê variáveis do `.map`. **36/36
verificações OK**: vídeo CG6 (`0x98`), página do modo de
jogo inicializada, vetor IM1 próprio, título desenhado,
partida nos dois modos de entrada (nave nos dois eixos e
tiro no teclado e no joystick), aranha descendo em
zigue-zague, pegando a fruta e subindo com ela, tiro
derrubando quem carrega (+200) com a fruta caindo de volta
ao pomar, roubo de fruta por quem escapa, placar espelhado
no modo de jogo, fruta bônus apanhada, cota da onda
avançando para a onda 2 com as aranhas atirando, morte,
fim de jogo (por vidas e por perder todas as frutas) e
volta ao título. `preview.png` e `preview-title.png` saem
do framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas no
aparelho, ritmo e som no MAME4droid e leitura real do
teclado/joystick — isso só o teste do Marcelo no
MAME4droid confirma. Se algo sair deslocado, com cor
trocada ou ritmo errado, uma foto da tela resolve o
diagnóstico.

## Arquivos

- `src/spider-fighter.c` — código-fonte completo e
  original (~1.560 linhas, incluindo o motor reaproveitado
  dos portes anteriores).
- `spider-fighter.bin` / `spider-fighter.cas` /
  `spider-fighter.wav` — principal (modo de jogo/TLOAD,
  origem `0x0100`, 15.543 bytes; BSS termina em `0x3DB7`,
  folga de pilha de ~580 bytes até `0x3FFF` nos 16 KB).
- `spider-fighter-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.296 bytes; BSS até `0x3F95`, folga de
  pilha de só ~100 bytes nos 16 KB — cabe, mas apertada;
  a principal é a recomendada).
- `spider-fighter.map` / `spider-fighter-basic.map` —
  símbolos do build (o smoke test lê as variáveis por
  eles).
- `build.sh` — recompila as duas versões com o z88dk local
  do projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80
  genérico.
- `preview.png` / `preview-title.png` — prévia da partida
  (aranhas descendo sobre o pomar) e do título, do
  framebuffer do smoke (CG6, ×4).

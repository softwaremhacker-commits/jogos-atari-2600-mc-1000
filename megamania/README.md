# Megamania MC-1000

Porte homebrew inspirado no clássico dos objetos absurdos
(Megamania, Atari 2600, nº 23 do catálogo Top 100), recriado do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor dos portes anteriores
(Freeway/H.E.R.O./Pitfall/Phoenix MC-1000): desenho incremental
(sem piscada), leitura direta da matriz pelo AY-3-8910, IRQ
própria de 368 Hz só contando ticks, temporização compensada por
dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores**, VRAM direta em `0x8000` (32 bytes
  por linha, 6 KB). Porta `0x80 = 0x98`: CSS=0, paleta
  verde/amarelo/azul/vermelho. O azul é o espaço, o amarelo é a
  nave e o míssil, o verde e o vermelho são os objetos e a barra
  de energia.
- **Por quê CG6 e não RG6/HGR (256×192, 2 cores):** a graça do
  Megamania é reconhecer o objeto absurdo num relance —
  hambúrguer, biscoito, ferro de passar, diamante — e isso pede
  **cor**, não resolução. Os 128 px de largura bastam para as
  5 colunas de objetos de 14 px, a nave e o míssil guiável; em
  RG6 os objetos virariam silhuetas brancas indistinguíveis.
  Sem dúvida real entre os modos: CG6 é a escolha.
- **Desenho incremental:** fundo (espaço, estrelas, linha do
  chão, barra de energia) desenhado uma vez por onda; a cada
  quadro só as caixas das entidades são apagadas e redesenhadas.
  Nada de apagar a tela toda.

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
  `MC_SCOREA` (pontos/10) e `MC_SCOREB` (recorde/10).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- Você pilota a nave na base da tela e atira para cima — **um
  míssil por vez, e o tiro é guiável**: depois de disparar,
  esquerda/direita desvia o míssil no ar (até 3 px/passo, com
  inércia de leme), enquanto a nave anda devagar. É a mecânica
  assinatura do original.
- Cada **onda** traz **15 objetos absurdos em formação 3×5**
  descendo, cada tipo com **padrão de movimento próprio**:
  1. **Hambúrgueres** — zigue-zague lateral em formação;
  2. **Biscoitos** — onda senoidal, fileiras fora de fase;
  3. **Insetos** — espiral em volta da vaga de cada um;
  4. **Dados** — cascata em escada, colunas alternadas;
  5. **Ferros de passar** — varredura lateral com colunas
     balançando em oposição;
  6. **Diamantes** — formação que expande e contrai;
  7. **Pneus** — órbita por coluna;
  8. **Gravatas-borboleta** — figura em oito.
  Depois da onda 8 o ciclo recomeça mais rápido (padrão e
  descida aceleram a cada ciclo).
- **Barra de energia** no rodapé, sempre caindo: 30 s na onda 1,
  caindo até 18 s da onda 9 em diante (verde → amarela →
  vermelha, com apito de alerta nos últimos 20%). **Destrua a
  onda inteira antes de a energia acabar**: o bônus é a energia
  restante vezes (2 + tipo da onda), mostrado na faixa da onda
  seguinte. Se a energia zerar, você perde a nave e a onda
  recomeça com energia cheia.
- **Colisão com objeto mata** — inclusive se a formação descer
  até a nave ou passar dela. Os objetos não atiram: o perigo é
  o relógio da energia e o contato, como no original.
- **Pontos por objeto crescem com a onda**: 10 na onda 1, +5 por
  onda, teto de 90. **Vida extra a cada 10.000 pontos** (máximo
  de 6). Começa com 3 vidas; recorde guardado enquanto o
  programa estiver ligado.
- Som AY original: tiro subindo, objeto destruído, explosão da
  nave com ruído, bônus de onda, alerta de energia e vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover a nave / guiar o tiro | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Disparar o míssil | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida. Se o joystick de tela
do MAME4droid não responder mesmo começando pelo fogo, confira
nas configurações da máquina/DIP switches do MAME a opção
**"JOYSTICK A (P1) keyboard mapping" = On**: sem ela o joystick 1
não entra na matriz e nenhum código do jogo consegue ligá-la de
dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`megamania.wav`** (fita em áudio).

1. Copie `megamania.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `megamania.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `megamania-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- Um jogador só, sem variações de dificuldade/chaves do
  cartucho: uma única regra, com velocidade e energia apertando
  a cada onda/ciclo.
- A formação é sempre 3×5 = 15 objetos; os padrões são
  aproximações originais dos movimentos clássicos, não cópias
  quadro a quadro, e a contagem de pontos/bônus segue a tabela
  declarada acima (não a do cartucho).
- Com o míssil no ar a nave anda à metade da velocidade (o
  comando é do leme do tiro); não há como cancelar o tiro.
- Apagar as caixas das entidades pode comer uma estrela do fundo
  de vez em quando; as estrelas são redesenhadas
  periodicamente.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **27/27 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (nave nos dois sentidos no teclado e no joystick),
energia caindo, tiro disparado e **guiado** para os dois lados
(`missile_vx` ±3), objeto derrubado pontuando, fechar a onda
rendendo bônus pela energia (50 × 2 = 100) e abrindo a onda 2
de biscoitos, energia zerada perdendo a nave e reiniciando a
onda, colisão com a formação descida matando, fim de jogo e
volta ao título. `preview.png` e `preview-title.png` saem do
framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita (WAV/CAS), cores exatas,
ritmo/velocidade real, som e leitura real do
teclado/joystick no MAME4droid do Marcelo — isso só o teste no
aparelho confirma. Se algo sair errado, uma foto da tela resolve
o diagnóstico. Os padrões das ondas 3–8 não são exercitados
individualmente pelo smoke (só a transição para a onda 2).

## Arquivos

- `src/megamania.c` — código-fonte completo e original
  (~1.390 linhas).
- `megamania.bin` / `megamania.cas` / `megamania.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, **13.649 bytes**; BSS
  termina em `0x3651`, folga de pilha até `0x3FFF` nos 16 KB).
- `megamania-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (13.402 bytes; BSS até `0x382F`).
- `megamania.map` / `megamania-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida (onda
  dos hambúrgueres, tiro guiado no ar, barra de energia) e do
  título (os oito objetos), do framebuffer do smoke (CG6, ×4).

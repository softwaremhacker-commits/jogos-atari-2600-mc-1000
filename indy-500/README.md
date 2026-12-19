# Indy 500 MC-1000

Porte homebrew inspirado no clássico de corrida vista de
cima (Indy 500, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, pistas,
carros e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado.
Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor do Freeway/HERO/
Combat MC-1000: desenho incremental (sem piscada), leitura
direta da matriz pelo AY-3-8910, IRQ própria de 368 Hz só
contando ticks, temporização compensada por dt (acumulador
de ticks, 30 passos/s em média) e modo de jogo inicializado.

**O original é para 2 jogadores com controles giratórios;
aqui é 1 jogador contra a IA**, que segue a linha central da
pista, acelera nas retas e freia nas curvas. A cada corrida
que você vence, a IA fica mais rápida (nível mostrado no
título e no fim da corrida). **Não há modo para dois humanos**
nesta versão.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores**, VRAM direta em `0x8000`. Porta
  `0x80 = 0x98` nas pistas normais (CSS=0: verde/amarelo/
  azul/vermelho — grama verde, pista amarela de borda
  vermelha, você azul, IA vermelha) e `0x80 = 0x9A` no gelo
  (CSS=1: buff/ciano/magenta/laranja — neve buff, gelo
  ciano, você magenta, IA laranja). A troca de paleta entre
  asfalto e gelo é só o bit CSS.
- **Por quê CG6 e não RG6:** a corrida vive de distinguir os
  dois carros e a pista da grama/neve por cor; em RG6/HGR
  (256×192, 2 cores) carros, pista e entorno seriam todos
  brancos sobre preto, e a leitura de quem é quem e de onde
  a pista está se perderia. **Custo declarado: metade da
  resolução horizontal** (128 contra 256) — os carros são
  silhuetas de blocos em 16 direções, não sprites finos.
- **Desenho incremental:** pista desenhada uma vez por
  corrida (carimbos ao longo da linha central); carros com
  **save-under** (bytes da VRAM sob o carro guardados e
  restaurados ao apagar). Nada de apagar a tela a cada quadro.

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
  tecla pendente, placares zerados — e **espelha as voltas**
  em `MC_SCOREA` (suas voltas) e `MC_SCOREB` (voltas da IA).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio
  do quadro. A IRQ de 368 Hz é própria (só conta ticks) e
  entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

No título, esquerda/direita escolhem entre cinco pistas:
**OVAL, OITO, CIRCUITO, GELO OVAL e GELO OITO** (tracados
originais; o oito cruza no meio, o circuito tem uma
reentrância no topo). Corrida de **5 voltas** com contagem
3-2-1 no HUD, **relógio** contando no topo e voltas dos dois
lados (`V1/5`); quem fechar a 5ª volta primeiro vence. Teto
de **2:30**: se ninguém fechar, vence quem estiver mais
adiantado (voltas + checkpoints).

- **Direção rotativa e aceleração:** esquerda/direita giram
  o volante pelas 16 direções (dá para girar parado), cima
  acelera, baixo freia e, parado, engata a **ré**. A
  velocidade é um vetor próprio: no asfalto a componente
  lateral morre rápido (aderência); **no gelo ela persiste
  e o carro derrapa**, patina ao acelerar e freia mal —
  antecipe as curvas.
- **Voltas contadas por checkpoints** nos quartos do
  tracado, em ordem: cortar caminho pela grama não conta
  volta. **Fora da pista** (grama/neve) o carro arrasta e o
  teto de velocidade cai — não há parede ricocheteando.
- **Batida entre os carros** empurra os dois, iguala as
  velocidades e faz barulho; o fogo é a **buzina**.
- **IA:** mira o próximo ponto da linha central, gira para
  ele, acelera alinhada e freia nas curvas fechadas, com a
  mesma física e o mesmo gelo que você. **Dificuldade
  crescente:** cada corrida vencida por você sobe o nível
  (até o nível 6) e o teto de velocidade da IA aumenta.
- Som AY original: ronco do motor conforme a velocidade,
  ruído de derrapagem, bipes de contagem/largada, checkpoint,
  volta, batida, buzina e fanfarra/derrota.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha
Y1 da matriz: sobe=I, desce=Q, esquerda=Y, direita=1,
fogo=9). No título, os lados escolhem a pista nos dois casos.

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Título: escolher pista | `O`/`P` | esquerda/direita |
| Girar o volante | `O`/`P` | esquerda/direita |
| Acelerar | `Q` | cima |
| Frear / ré | `A` | baixo |
| Buzina / começar / voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da corrida: no modo teclado,
`Q` acelera; no modo joystick, o mesmo ponto elétrico é o
"baixo" (frear/ré).

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da
máquina/DIP switches do MAME a opção **"JOYSTICK A (P1)
keyboard mapping" = On**: sem ela o joystick 1 não entra na
matriz e nenhum código do jogo consegue ligá-la de dentro. O
teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`indy500.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `indy500.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `indy500.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, escolha a pista com os lados e comece
   com **`M`** (teclado) ou com o **fogo do joystick**
   (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `indy500-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play
  depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing
rápido, para emulador); para hardware real, recompilar sem
esse flag.

## Limites declarados

- **1 jogador contra a IA** (o original é 2 jogadores com
  controles giratórios); sem modo para dois humanos e sem
  suporte ao controle giratório — o volante gira por
  esquerda/direita nas 16 direções.
- Cinco pistas (oval, oito, circuito e gelo oval/oito); sem
  as demais variações do cartucho (ex.: Crash 'n Score).
- Fora da pista é grama/neve que arrasta, **sem parede**
  ricocheteando como no original; checkpoints têm raio
  generoso e não há aviso de contramão.
- A IA segue a linha central sem estratégia de ultrapassagem
  e pode encostar em você nas curvas; a batida só empurra e
  iguala velocidades, sem dano.
- Carros são silhuetas de blocos (custo do CG6 e dos 16 KB);
  título e pista levam ~1–2 s para desenhar.
- Cabe nos **16 KB**: binário gaming de 15.333 bytes, BSS
  termina em `0x3CE5` (folga de pilha até `0x3FFF`); a
  reserva BASIC tem 15.086 bytes, BSS até `0x3EC3` — **a
  reserva também cabe nos 16 KB**.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ
de 368 Hz, e lê variáveis do `.map`. **31/31 verificações
OK**: vídeo CG6 CSS=0 no título e CSS=1 no gelo, página do
modo de jogo inicializada, vetor IM1 próprio, título com a
oval desenhada, seleção de pista girando nos dois sentidos,
corrida oval nos dois modos de entrada (acelerar, girar o
volante, frear/ré com o bit Q no joystick), relógio andando,
IA seguindo a pista, derrapagem no gelo (velocidade lateral
persistindo), fechar a 5ª volta vencendo com voltas
espelhadas no modo de jogo e dificuldade subindo, volta ao
título, circuito e gelo oval começando. `preview.png` e
`preview-title.png` saem do framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas no
aparelho, ritmo e som reais e leitura do teclado/joystick
no MAME4droid — isso só o teste no aparelho confirma. Se
algo sair deslocado, com cor trocada ou sem responder, uma
foto da tela resolve o diagnóstico.

## Arquivos

- `src/indy500.c` — código-fonte completo e original.
- `indy500.bin` / `indy500.cas` / `indy500.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.333 bytes).
- `indy500-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.086 bytes).
- `indy500.map` / `indy500-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local
  do projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da corrida
  (oval, você azul e IA vermelha) e do título, do
  framebuffer do smoke (CG6 CSS=0, ×4).

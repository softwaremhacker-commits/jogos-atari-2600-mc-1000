# Barnstorming MC-1000

Porte homebrew inspirado no clássico do biplano de exibição
(Barnstorming, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor do
Freeway/H.E.R.O./Chopper Command MC-1000, que já funcionou no
aparelho: desenho incremental (sem piscada), leitura direta da
matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  gráfico, GM=`110` (CG6), CSS=0 — verde/amarelo/azul/vermelho.
- **Por quê CG6 e não RG6:** céu **azul**, campo **verde**,
  celeiro **vermelho** com porta amarela e biplano **amarelo**
  são a leitura da cena — e a lâmpada sobre a porta (**verde**
  aberta, **vermelha** fechada) é o que o jogador lê à distância
  para decidir acelerar, frear ou subir. Em RG6 (256×192,
  2 cores) celeiro, campo e céu virariam o mesmo tom e a porta
  aberta não se distinguiria da fechada. **Custo declarado:**
  128 de largura (celeiro e biplano mais largos em proporção que
  no original) e nuvens amarelas, por não haver branco no CG6.
- **Desenho incremental:** cada entidade é apagada repintando o
  fundo (céu/campo) do retângulo anterior e redesenhada na nova
  posição; cerca e talhões do campo são redesenhados por faixas
  só quando a câmera anda; HUD só redesenha o que mudou (o
  dígito dos décimos do relógio, a barra de velocidade). Nada de
  apagar a tela a cada quadro.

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
  `MC_SCOREA` (celeiros atravessados) e `MC_SCOREB` (percurso).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização — mas **não cabe nos 16 KB**
  (ver Limites).

## O jogo

- Você pilota um **biplano** da esquerda para a direita, com
  rolagem contínua sobre a fazenda (cerca, talhões, montes de
  feno, nuvens). **Direita acelera, esquerda freia** (dá para
  parar e esperar), sem comando a velocidade volta ao cruzeiro;
  **cima/baixo** mudam a altitude com leve inércia. A barra
  **VEL** no topo mostra a velocidade e o motor soa no AY com o
  tom conforme a velocidade.
- O objetivo é **atravessar os celeiros pela porta**. Cada porta
  **abre e fecha no seu ritmo** (a lâmpada sobre o telhado avisa:
  verde aberta, vermelha fechada). Atravessar pela porta aberta
  conta o celeiro; **bater na porta fechada, no telhado ou no
  corpo** faz o biplano **ricochetear para trás e perder
  velocidade e tempo** — dá para tentar o mesmo celeiro de novo.
  **Passar por cima** do telhado conta o celeiro como perdido.
- Entre os celeiros há **moinhos** (torre e pás girando),
  **bandos de pássaros** voando contra o biplano e **balões**
  derivando: bater em qualquer um **derruba a velocidade** quase
  a zero (o bando se dispersa, o balão some) e custa tempo, sem
  perder vidas — o relógio é o adversário.
- **Percursos contra o relógio:** o percurso 1 tem **10
  celeiros**; os seguintes têm 15, 20, 25 e 25… cada vez com
  celeiros mais próximos, portas abertas por menos tempo e
  fechadas por mais, e mais obstáculos entre eles. Ao cruzar a
  bandeira de chegada, a faixa mostra celeiros atravessados,
  tempo, **melhor tempo daquele percurso** (guardado na sessão,
  para os percursos 1–4; do 5 em diante vale o recorde do 4) e
  número de batidas, e o próximo percurso começa.
- Som AY original: motor do biplano contínuo, sino ao
  atravessar o celeiro, batida no celeiro, batida em obstáculo
  e fanfarra de percurso completo.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Acelerar / frear | `P` / `O` | direita / esquerda |
| Subir / descer | `Q` / `A` | cima / baixo |
| Título: começar; faixa: continuar | `M` ou espaço | botão de fogo |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo". O
fogo não tem ação durante o voo (não há tiro, como no original).

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`barnstorming.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `barnstorming.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `barnstorming.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `barnstorming-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e,
  no prompt `OK`, digite **`RUN`** — **atenção:** essa versão
  passa dos 16 KB (ver Limites); só roda com expansão de
  memória (48 KB) ou emulador configurado com mais RAM. Na
  máquina de 16 KB, use a principal (`TLOAD`).
- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **A reserva BASIC não cabe nos 16 KB:** o BSS dela termina em
  `0x40AC`, acima do fim da RAM de 16 KB (`0x3FFF`). Ela só
  roda com expansão de 48 KB ou emulador com mais RAM. A
  **principal (gaming/TLOAD) cabe**: BSS até `0x3ECE`, com
  305 bytes de folga de pilha nos 16 KB.
- **Sem vidas nem fim de jogo:** batidas só custam velocidade e
  tempo, e os percursos seguem em sequência cada vez mais
  difíceis (do percurso 4 em diante são sempre 25 celeiros, com
  portas e obstáculos no nível mais duro). Não há volta ao
  título depois de começar, nem seleção de percurso/dificuldade
  como nos interruptores do original.
- O julgamento do celeiro é feito **no plano da porta**: entrar
  na altura certa com a porta aberta conta, mesmo que ela feche
  logo depois; raspar no campo só freia um pouco, sem queda.
  Frear até parar no ar é permitido (para esperar a porta), o
  que o original não deixava fazer tão livremente.
- **Melhor tempo só na sessão** (some ao desligar) e só para os
  percursos 1–4. Um jogador só.
- **Céu azul, nuvens amarelas e 128 de largura**, custo do CG6
  — ver seção de vídeo. O desenho em C rende cerca de 30
  quadros/s com a lógica compensada por dt (até 3 passos por
  quadro); o ritmo exato no aparelho ainda não foi confirmado.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **31/31 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (acelerar/frear, subir/descer com o bit Q nos dois
sentidos), motor soando no canal B, porta abrindo no relógio,
atravessar o celeiro pela porta aberta contando, porta fechada
batendo e ricocheteando sem contar, passar por cima contando
como perdido, batidas em moinho, pássaros e balão derrubando a
velocidade, chegada completando o percurso com recorde guardado
e percurso 2 com 15 celeiros, placar espelhado no modo de jogo.
`preview.png` (capturada durante o `frame_wait`, quadro
completo) e `preview-title.png` saem do framebuffer CG6 desse
teste e foram conferidas visualmente.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick no MAME4droid. Se algo sair
errado (cor, tecla morta, ritmo), uma foto da tela resolve o
diagnóstico.

## Arquivos

- `src/barnstorming.c` — código-fonte completo e original
  (~1.700 linhas, com os trechos em assembly do motor).
- `barnstorming.bin` / `.cas` / `.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 15.822 bytes; BSS termina em
  `0x3ECE`, folga de pilha até `0x3FFF` nos 16 KB).
- `barnstorming-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.575 bytes; BSS até `0x40AC` — **passa dos
  16 KB**, ver Limites).
- `barnstorming.map` / `barnstorming-basic.map` — símbolos do
  build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

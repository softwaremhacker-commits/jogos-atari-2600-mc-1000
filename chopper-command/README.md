# Chopper Command MC-1000

Porte homebrew inspirado no clássico de defesa de comboio
(Chopper Command, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor do
Freeway/H.E.R.O./Defender MC-1000, que já funcionou no
aparelho: desenho incremental (sem piscada), leitura direta da
matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  gráfico, GM=`110` (CG6), CSS=0 — verde/amarelo/azul/vermelho.
- **Por quê CG6 e não RG6:** o deserto **amarelo** contra o céu
  **azul** é a identidade da cena, e no radar caminhão **verde**,
  inimigo **vermelho** e helicóptero **amarelo** se distinguem
  de relance — saber onde o comboio está sendo atacado fora da
  tela é o coração do jogo. Em RG6 (256×192, 2 cores) deserto e
  céu virariam o mesmo tom e os pontos do radar seriam todos
  iguais. **Custo declarado:** 128 de largura (helicóptero,
  jatos e tanques mais largos em proporção que no original) e
  céu azul em vez de preto.
- **Desenho incremental:** helicóptero, inimigos, caminhões e
  tiros com **save-under** (bytes da VRAM sob o sprite guardados
  e restaurados ao apagar; recorte nas bordas em assembly), e o
  **deserto rola por deslocamento de pixels** da faixa do solo
  em assembly — só a coluna nova que entra na tela é desenhada.
  Radar e HUD só redesenham o que mudou. Nada de apagar a tela
  a cada quadro.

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
  código e a mesma inicialização — mas **não cabe nos 16 KB**
  (ver Limites).

## O jogo

- Você pilota um **helicóptero** sobre um **mundo circular de
  1024 pixels (8 telas)** que envolve: voando sempre para um
  lado, volta ao ponto de partida. As dunas do deserto e a
  estrada rolam sob o helicóptero, que tem leve **inércia**
  (acelera, vira e desacelera) e a câmera persegue a âncora
  conforme o rumo, para você enxergar à frente. O rotor gira
  animado.
- No topo, o **radar mostra o mundo inteiro**: caminhões
  verdes, jatos/tanques vermelhos, helicóptero amarelo e dois
  traços amarelos marcando a janela visível.
- **12 caminhões** formam o comboio e avançam devagar pela
  estrada. **Jatos** cruzam o céu mudando de altitude e atiram
  no helicóptero quando ele está à frente; **tanques** avançam
  pelo deserto até o caminhão mais próximo, param a distância
  de tiro e **atiram no comboio** (e no helicóptero, se ele
  estiver perto e acima). Tiro inimigo derruba helicóptero e
  destrói caminhão com um acerto.
- **Tiro para a frente**, no rumo do helicóptero: voe baixo
  para acertar os tanques. Colisão com jato, ou com tanque
  voando rente ao solo, derruba o helicóptero.
- **Pontos:** jato derrubado **100**, tanque **200**, bônus de
  fim de onda **100 por caminhão sobrevivente**. **Vida extra a
  cada 10.000 pontos.** Começa com 3 vidas; placar trava em
  60.000.
- Cada **onda** traz mais inimigos (10, 12, 14… até 20, com
  mais tanques nas ondas seguintes), mais simultâneos (até 6),
  mais rápidos e atirando com mais frequência. Os **caminhões
  sobreviventes seguem para a onda seguinte** — não são
  repostos. Se **todos os caminhões forem destruídos**, o
  comboio se perde e o jogo acaba, mesmo com vidas sobrando.
- Som AY original: tiro, explosão, alarme de caminhão perdido,
  vida extra, morte e onda completa.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Voar (acelera e vira) | `O` / `P` | esquerda / direita |
| Subir / descer | `Q` / `A` | cima / baixo |
| Atirar para a frente | `M` ou espaço | botão de fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`chopper-command.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `chopper-command.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `chopper-command.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `chopper-command-basic.wav`,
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
  `0x40CA`, acima do fim da RAM de 16 KB (`0x3FFF`). Ela só
  roda com expansão de 48 KB ou emulador com mais RAM. A
  **principal (gaming/TLOAD) cabe**: BSS até `0x3EEC`, com
  276 bytes de folga de pilha nos 16 KB.
- **Sem bomba nem míssil**: só o tiro para a frente, como no
  original. O tiro do helicóptero **não acerta os caminhões**
  (sem fogo amigo); já o tiro inimigo destrói caminhão mesmo
  quando mirou no helicóptero e errou.
- O helicóptero **não bate no solo nem nos caminhões**: desce
  até voar rente ao comboio (é assim que acerta os tanques),
  mas colidir com um tanque nessa altura derruba o
  helicóptero. Um jogador só.
- Os **caminhões não são repostos entre ondas** e não atiram;
  o comboio só anda para a direita, devagar, e envolve o
  mundo. Caminhão destruído não volta.
- **Céu azul e 128 de largura**, custo do CG6 — ver seção de
  vídeo. O desenho em C rende cerca de 30 quadros/s com a
  lógica compensada por dt (até 3 passos por quadro); o ritmo
  exato no aparelho ainda não foi confirmado.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **28/28 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (voar, subir/descer com o bit Q nos dois sentidos,
atirar e derrubar jato por 100 e tanque por 200), tanque
atirando e destruindo caminhão, jato atirando e derrubando o
helicóptero, bônus de onda e avanço para a onda 2, comboio
perdido encerrando o jogo com vidas sobrando, placar espelhado
no modo de jogo, fim de jogo e volta ao título. `preview.png` e
`preview-title.png` saem do framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick no MAME4droid. Se algo sair
errado (cor, tecla morta, ritmo), uma foto da tela resolve o
diagnóstico.

## Arquivos

- `src/chopper-command.c` — código-fonte completo e original
  (~1.700 linhas, com os trechos em assembly do motor).
- `chopper-command.bin` / `.cas` / `.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 15.852 bytes; BSS termina em
  `0x3EEC`, folga de pilha até `0x3FFF` nos 16 KB).
- `chopper-command-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.605 bytes; BSS até `0x40CA` — **passa dos
  16 KB**, ver Limites).
- `chopper-command.map` / `chopper-command-basic.map` —
  símbolos do build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

# Gravitar MC-1000

Porte homebrew inspirado no clássico Gravitar (Atari 2600, do
catálogo Top 100 do conjunto **MC 1000 Software**, pedido de
2026-12-18), recriado do zero em C para o **CCE MC-1000**
(z88dk, alvo `+mc1000`). Código, desenhos e sons são originais —
nenhum código ou gráfico do cartucho original foi copiado.
Crédito: **Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor do Asteroids MC-1000: leitura direta da
matriz pelo AY-3-8910, IRQ própria de 368 Hz só contando ticks,
temporização compensada por dt e modo de jogo inicializado. O
desenho é incremental: nave, tiros, partículas e feixe trator
são vetores desenhados em XOR (apagar restaura o terreno ou o
planeta por baixo), só o objeto que mudou de pixel é
apagado/redesenhado, nunca a tela toda por quadro. A cena
estática (mapa ou superfície) só é desenhada na troca de cena,
e o alvo destruído apaga só a sua caixa, com o trecho de
terreno reposto.

## Vídeo: modo RG6/HGR do MC6847

- **RG6: 256×192, 2 cores, 1 bit por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x9E`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`111` (RG6), bit1 CSS=1 (branco sobre preto;
  CSS=0 seria verde sobre verde-escuro), bit0=0 (acesso da CPU
  à VRAM, como no Freeway v2 testado no aparelho).
- **Por quê RG6 e não CG6:** o Gravitar é um jogo de vetores —
  contorno do terreno, círculos dos planetas e do sol, nave que
  gira em 32 direções — como o Asteroids do mesmo conjunto. A
  resolução horizontal de 256 (contra 128 do CG6) dá relevo e
  ângulos de giro legíveis e espaço para o mapa do sistema
  inteiro numa tela só. Não houve dúvida real entre os modos: a
  cena pede resolução, não as 4 cores do CG6. **Custo
  declarado: só 2 cores** (branco/preto).
- Posições e velocidades em ponto fixo de 4 bits (1/16 de pixel
  por passo de ~1/30 s), tudo bem dentro do `int` de 16 bits;
  as colisões testam |dx|/|dy| antes de elevar ao quadrado,
  para não estourar o `int`.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`. **Cabe na máquina base de 16 KB**
  (BSS termina em `0x3F65`).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA` (pontos/10) e `MC_SCOREB` (recorde/10).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva e roda o mesmo
  código, mas **não cabe nos 16 KB**: a BSS dela termina em
  `0x4143`, acima do topo da RAM da máquina base. Ela só serve
  em máquina expandida (32/48 KB ou PL48). Na máquina base de
  16 KB, use a principal (TLOAD).

## O jogo

- **Mapa do sistema solar:** 4 planetas em volta do sol, que
  **puxa a nave para o centro** — mais forte perto dele e nos
  sistemas avançados. Cair no sol mata. Encostar num planeta
  ainda não limpo **entra na superfície** dele; planeta limpo
  ganha um X e não se entra mais nele. A nave gira (32
  direções), acelera com inércia pura (sem arrasto) e atravessa
  as bordas da tela.
- **Superfície do planeta:** terreno recortado numa tela só
  (atravessa as bordas laterais), com **gravidade puxando a
  nave para baixo**. **Bunkers** atiram na nave com mira
  imperfeita; **reatores** e bunkers são os alvos a destruir
  (o HUD mostra quantos faltam); **tanques** repõem
  combustível. Encostar no terreno ou num alvo mata — não há
  pouso suave. **Fugir pelo topo** volta ao mapa, e o estado do
  planeta fica guardado: sair, morrer e voltar não ressuscita
  bunker nem reator destruído, e o combustível restante nos
  tanques é preservado.
- **Combustível:** começa com 8.000 de 10.000 (barra COMB no
  HUD). A **propulsão gasta**; atirar, não. Sem combustível o
  motor não liga (girar e atirar continuam funcionando) e a
  gravidade faz o resto. Com o **feixe trator** (baixo) sobre
  um tanque, o combustível sobe do tanque para a nave; cada
  planeta tem 2 tanques de 3.000. Ao renascer, o tanque da nave
  volta a pelo menos 3.000.
- **Pontos: bunker 100, reator 500, planeta limpo 1.000.**
  Tanque destruído não dá pontos e perde a fonte de
  combustível. **3 vidas, vida extra a cada 10.000 pontos**
  (teto de 9). Ao renascer a nave pisca invulnerável por
  ~1,5 s. Recorde guardado enquanto o programa estiver ligado.
- **Limpar os 4 planetas avança de sistema:** gravidade do sol
  mais forte, mais bunkers e reatores por planeta, bunkers
  atirando com intervalos menores e gravidade de superfície
  maior a partir dos sistemas 3 e 5.
- Som AY original: tiro, explosões com ruído, propulsão (ruído
  fraco), zumbido do feixe trator, entrada no planeta, reator
  destruído, morte da nave e vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: cima=I, baixo=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Girar a nave | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Propulsão | `Q` (ou `I`) | cima (ou `I`) |
| Feixe trator | `A` | baixo (ponto do `Q`) |
| Atirar | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
é propulsão; no modo joystick, o mesmo ponto elétrico é o
"baixo" (feixe trator).

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`gravitar.wav`** (fita em áudio,
carregamento de cerca de **2 min 33 s**).

1. Copie `gravitar.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `gravitar.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — é o esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC, só em máquina expandida):**
  `gravitar-basic.wav`, monte do mesmo jeito, rebobine, digite
  **`LOAD`**, dê Play e, no prompt `OK`, digite **`RUN`**. Na
  máquina base de 16 KB ela não cabe (ver seção do modo de
  jogo); a principal (TLOAD) é a versão dos 16 KB.
- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 2 cores** (branco/preto), custo do RG6 — ver seção de
  vídeo. Um jogador só, sem opções de dificuldade do original.
- **A reserva BASIC não cabe nos 16 KB** (BSS até `0x4143`);
  só a principal (TLOAD, BSS até `0x3F65`) é da máquina base.
- O mapa tem **4 planetas em posições fixas** e a superfície é
  **uma tela só, sem rolagem** (o terreno se repete ao
  atravessar as bordas laterais). Terreno e posições dos alvos
  são determinísticos por planeta e sistema.
- O **reator é destruído na hora** do tiro: não há a contagem
  regressiva com fuga do planeta do original. Planeta limpo
  não pode ser revisitado.
- **Sem pouso suave:** encostar no terreno ou num alvo mata,
  em qualquer velocidade.
- Teto de **8 tiros simultâneos** (até 4 da nave; o resto é
  dos bunkers) e **6 partículas** de explosão (pool fixo).
  Placar em 16 bits sem sinal: **trava no teto de 65.535**
  pontos na prática de uma partida longa.
- A taxa de quadros medida no smoke é de **~23–25 quadros/s**
  (mapa e superfície); a temporização compensada por dt (até 6
  passos por quadro) mantém a velocidade do jogo em tempo
  real. A tela de título leva ~1,3 s para desenhar e a troca
  de cena (entrar/sair do planeta) redesenha a cena estática,
  com uma pausa breve — custo do desenho em C do sccz80, mesma
  faixa dos jogos anteriores do conjunto.
- Ao apagar um objeto que se sobrepõe a outro, o contorno do
  outro pode ficar com uma falha até ele mudar de pixel (o XOR
  restaura o fundo estático, não o outro objeto móvel).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **40/40 verificações OK**:
vídeo RG6 (`0x9E`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (girar, propulsão gastando combustível e tiro no
teclado e no joystick), gravidade do sol puxando a nave,
entrada no planeta, gravidade da superfície e propulsão contra
ela, feixe trator repondo combustível nos dois modos (com o
bit Q como baixo no modo joystick), tiro destruindo bunker e
reator com pontos, vida extra aos 10.000, bunkers atirando de
volta, fuga pelo topo com alvos destruídos preservados ao
reentrar, planeta limpo voltando ao mapa, avanço para o
sistema 2, morte no sol com fim de jogo e volta ao título, e
morte no terreno com renascimento na superfície. Alguns
cenários usam poke em variáveis (`targets_left`,
`planets_cleared`, placar) para encurtar o caminho até a
mecânica testada, como comentado no próprio teste.
`preview.png` (superfície, com o feixe trator sobre o tanque) e
`preview-title.png` saem do framebuffer RG6 desse teste e foram
conferidos visualmente.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick no MAME4droid — e o RG6 segue
sem confirmação no aparelho do Marcelo (o Missile Command e o
Asteroids, também em RG6, aguardam esse teste). Se a imagem
sair verde, deslocada ou em modo errado, uma foto da tela
resolve o diagnóstico. Sistemas avançados (3 em diante) e
partida longa até o teto do placar não são exercitados pelo
smoke.

## Arquivos

- `src/gravitar.c` — código-fonte completo e original
  (~1.980 linhas, incluindo plot/linha em assembly).
- `gravitar.bin` / `gravitar.cas` / `gravitar.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.973
  bytes; BSS termina em `0x3F65`, cabe nos 16 KB).
- `gravitar-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.726 bytes; BSS até `0x4143`, **não cabe
  nos 16 KB** — máquina expandida).
- `gravitar.map` / `gravitar-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da superfície e
  do título, do framebuffer do smoke (RG6 branco/preto, ×3).

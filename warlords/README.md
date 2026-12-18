# WARLORDS MC-1000

Conversão homebrew inspirada no clássico dos quatro castelos
(Warlords, Atari 2600, nº 13 do catálogo Top 100), recriada do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais — nenhum código ou
gráfico do cartucho original foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva.

**Crédito: Marcelo Coelho Silva.**

**1 jogador contra 3 castelos controlados por IA.** Você é o
castelo **vermelho**, no canto inferior esquerdo. Os rivais são
o verde (superior esquerdo), o amarelo (superior direito) e o
listrado verde/amarelo (inferior direito).

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!, Missile Command): modo de jogo do MC-1000,
IRQ própria de 368 Hz só contando ticks, leitura direta da
matriz pelo AY-3-8910 (reescrevendo o registrador de direção a
cada varredura), modo de entrada escolhido por quem começa,
desenho incremental sem apagar a tela, temporização compensada
por dt, página de variáveis do modo de jogo reinicializada com
placar espelhado e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): Warlords é um jogo de **identidade por cor** —
  quatro castelos, quatro reis, quatro escudos e um placar de
  quatro cores precisam se distinguir de relance. Em
  branco/preto os castelos virariam quatro desenhos iguais e o
  jogador perderia quem é quem no meio da bola. A arena é quase
  quadrada e os blocos são grandes, então os 128 pixels de
  largura do CG6 bastam; a resolução extra do RG6 não compraria
  nada que compensasse perder as cores.
- **CSS=0** (verde, amarelo, azul, vermelho) com fundo **azul**
  (campo noturno): castelos verde, amarelo, vermelho (você) e
  **listrado verde/amarelo** — a quarta identidade sai do
  padrão, já que o fundo ocupa uma cor. Reis e faixas dos
  escudos usam a cor de contraste de cada castelo; a bola de
  fogo é amarela com núcleo vermelho.
- A arena é desenhada uma vez por rodada. Bola e escudos usam
  **save-under** (os bytes da VRAM sob o sprite são guardados
  antes de desenhar e restaurados ao apagar, em assembly), e
  escudo parado não é redesenhado — nada de apagar a tela toda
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
  `MC_SCOREA`/`MC_SCOREB` (pontos do jogador/10 e recorde/10).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Quatro castelos nos cantos**, cada um com o **rei protegido
  por uma muralha de 10 blocos** em L (5 na parede horizontal,
  5 na vertical). O **escudo/pá** de cada castelo desliza ao
  longo das **duas paredes**, fazendo a diagonal do canto.
- A **bola de fogo** ricocheteia nas bordas, nos escudos e nos
  blocos. **Bloco atingido quebra** (vale **10 pontos** para o
  último escudo que tocou a bola) e abre caminho para o rei.
  **Rei atingido = castelo eliminado** da rodada (vale **100
  pontos** para quem lançou/tocou por último; a muralha vira
  ruína sem solidez e o escudo some). Se você cair, a bola
  acelera e você assiste aos rivais se enfrentarem.
- **Captura e lançamento:** segure o fogo quando a bola encostar
  no seu escudo para **capturar**; ela gruda na frente do escudo
  e acompanha o movimento. **Solte para lançar com efeito** — o
  movimento do escudo ao soltar vira curva na trajetória. Sem
  capturar, o rebote ganha efeito do ponto de contato e do
  movimento do escudo. Segurar por mais de 3 segundos lança
  sozinho.
- **Os outros 3 castelos são IA**: perseguem a bola com
  velocidade e erro próprios de cada um (o listrado é o mais
  rápido), capturam de tempos em tempos e lançam mirando num
  rei rival. Eles erram — principalmente quando a bola acelera.
- **A bola acelera com o tempo** (a cada 8 segundos) e a cada
  bloco quebrado, até o teto da rodada.
- **Rodadas e placar:** vence a rodada quem sobrar sozinho
  (**+50 pontos**). A rodada tem **90 segundos** (relógio no
  topo); se o tempo acabar com mais de um rei vivo, vence quem
  tiver mais blocos de pé (empate: mais pontos). A **partida
  vai até 5 rodadas** e encerra antes se alguém **vencer 3
  rodadas**; o campeão é quem tiver mais rodadas (empate: mais
  pontos). O HUD mostra os quatro placares coloridos e risquinhos
  das rodadas vencidas; o recorde fica guardado enquanto o
  programa estiver ligado.
- Som AY original: ricochete, bloco quebrando (ruído), escudo,
  captura, lançamento, rei caindo (ruído), saque e fanfarra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Escudo p/ parede vertical | `P` ou `Q` (ou `1`/`I`) | direita ou cima (ou `1`/`I`) |
| Escudo p/ parede horizontal | `O` ou `A` (ou `Y`) | esquerda ou baixo (ou `Y`) |
| Capturar (segurar) / lançar (soltar) | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe o escudo; no modo joystick, o mesmo ponto elétrico é o
"baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`warlords.wav`** (fita em áudio; o jogo tem
quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `warlords.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `warlords.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `warlords-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/warlords.c` — código-fonte completo e original (~1790
  linhas, com o motor reaproveitado dos portes anteriores).
- `warlords.bin` / `warlords.cas` / `warlords.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.928 bytes; BSS
  termina em `0x3F38`, folga de 200 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `warlords-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.681 bytes).
- `warlords.map` / `warlords-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o warlords src/warlords.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o warlords-basic src/warlords.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **29/29 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título com os 4 castelos, `M` começando no modo teclado com
  rodada 1/4 reis vivos/muralhas cheias, bola em movimento,
  escudo deslizando com `P`/`O`/`Q`/`A`, captura segurando o
  fogo com a bola acompanhando o escudo e lançamento ao soltar,
  quebra de bloco pontuando e acelerando a bola, rei atingido
  eliminando o castelo (+100), fim de rodada com vitória do
  jogador e início da rodada 2, fogo começando no modo joystick
  com direita/baixo/cima deslizando o escudo e captura/
  lançamento pelo fogo do joystick. `preview.png` e
  `preview-title.png` saíram daí. Rodada simulada com o jogador
  parado também foi observada: a IA captura, lança, quebra
  blocos e derruba reis sem travar.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **1 jogador contra IA** — sem os modos de 2 a 4 jogadores do
  original (o MC-1000 só tem um joystick nesta leitura de
  matriz). Os três rivais são sempre controlados pelo programa.
- A muralha tem **10 blocos por castelo** em L reto; não há o
  formato diagonal/irregular de algumas variações do original
  nem blocos que renascem.
- A partida é **até 5 rodadas, 3 vitórias encerram**, com
  **90 segundos por rodada**; não há as variações de pontuação
  nem o modo de bola rápida do cartucho.
- Depois que um rei cai, a **bola segue em jogo** a partir de
  onde estava (com a arena redesenhada) e a ruína não é sólida.
- O saque é do **centro da arena** em diagonal sorteada, não da
  mão de um castelo.
- A IA mira num rival vivo ao lançar, mas não prevê ricochetes
  nem protege o rei de propósito além de perseguir a bola.
- Sem a música/efeitos do original; os sons são originais e
  simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade da bola e
  da IA depois do primeiro teste real, e um modo de 2 jogadores
  no mesmo teclado se o Marcelo quiser.

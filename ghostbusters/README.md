# GHOSTBUSTERS MC-1000

Conversão homebrew inspirada no clássico jogo de caça-fantasmas
da era 8 bits (Ghostbusters, Atari 2600), recriada do zero em C
para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos
e sons são originais — nenhum código ou gráfico do cartucho
original, nem arte do filme, foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva em
2026-12-18.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores do conjunto
(Freeway, H.E.R.O., Keystone Kapers): modo de jogo do MC-1000,
IRQ própria de 368 Hz só contando ticks, leitura direta da
matriz pelo AY-3-8910 (reescrevendo o registrador de direção a
cada varredura), modo de entrada escolhido por quem começa,
desenho incremental sem apagar a tela e temporização compensada
por dt (até 3 passos de lógica por quadro).

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): o jogo alterna loja, mapa, rua e captura, e é a cor
  que separa de relance o prédio assombrado piscando em
  vermelho, o templo, a sede (HQ), o carro do jogador, o
  trânsito, os fantasmas, os feixes e a barra de PK. No RG6
  tudo viraria branco sobre preto e o mapa perderia justamente
  o sinal principal (o prédio que pisca). Os 128 de largura
  bastam: mapa em grade 6×4, rua vertical com 3 faixas e os
  dois caçadores lado a lado. Não ficou dúvida entre os modos.
- **CSS=0** (verde, amarelo, azul, vermelho) foi escolhido
  deliberadamente: azul é a noite/fachada, verde são prédios e
  rua, amarelo são janelas, fantasmas e o carro, vermelho são
  o perigo (prédio assombrado, templo, barra de PK alta). O
  CSS=1 (buff, ciano, magenta, laranja) foi descartado: não
  haveria azul para a noite nem verde para a cidade.
- Cada fase desenha a cena estática uma vez. Dentro da fase, só
  as entidades que se movem são apagadas e redesenhadas, com
  **save-under** (os bytes da VRAM sob cada forma são guardados
  antes de desenhar e restaurados ao apagar); os feixes são
  apagados replotando a linha com a cor do fundo. Formas e
  cenas são tabelas de retângulos interpretadas em tempo de
  execução — foi o que fez o ciclo completo (loja + mapa +
  direção + captura + templo) caber nos 16 KB.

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
  tecla pendente, placares zerados — e **espelha o saldo** em
  `MC_SCOREA` (saldo/100; `MC_SCOREB` fica zerado, sem recorde
  nesta conversão).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio
  do quadro. A IRQ de 368 Hz é própria (só conta ticks) e
  entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo (ciclo completo, simplificado)

1. **Loja de equipamentos.** Você começa com o **empréstimo de
   $10000** e precisa juntar **$14000** para o confronto final.
   Compre a **mochila de feixes ($2000)** e **armadilhas
   ($800 por 3)** — sem os dois, a loja não deixa sair. O saldo
   e o PK aparecem no HUD em todas as fases.
2. **Mapa da cidade** (grade 6×4). Um **prédio assombrado
   pisca** em vermelho/amarelo com o fantasma na janela; a
   **HQ** (canto inferior esquerdo) é a loja, para comprar mais
   armadilhas; o **templo** fica no canto superior direito.
   Mova o carrinho com as direções e entre no prédio piscando.
   Sem armadilha, não entra — volte à HQ.
3. **Direção até o local.** Rua vertical com prédios dos lados:
   desvie do **trânsito** (batida custa **$200** e para o carro
   por um instante), **aspire os fantasmas** que cruzam a rua
   (**+$100** cada) e chegue antes que o PK suba demais.
   Cima acelera, baixo freia, esquerda/direita viram.
4. **Captura.** Dois caçadores lado a lado se movem juntos.
   **Baixo solta e abre a armadilha** (consome 1). Segure o
   **fogo para manter os feixes**: com o fantasma entre os
   caçadores, os feixes seguram e puxam o fantasma para o
   centro e para baixo, e a barra **CAPTURA** enche. Barra
   cheia = fantasma preso, **pagamento de $1000 a $1500** e
   **PK −5**. Se o **tempo (45 s)** zerar, o fantasma escapa e
   o **PK sobe +8**.
5. **PK e meta.** O nível de PK começa em **20**, sobe com o
   tempo no mapa, na direção e na captura (cerca de 1 ponto a
   cada 5 segundos) e, se chegar a **100**, a cidade é tomada
   — fim de jogo. Ao bater **$14000**, o templo abre: dirija
   até lá e enfrente o fantasma final (mais rápido, de coroa
   vermelha, barra de captura enchendo mais devagar, 60 s).
   Capturar no templo paga **+$2000** e salva a cidade; se ele
   escapar, volta-se ao mapa (PK +8) e dá para tentar de novo.
6. Depois de cada captura, um novo prédio assombrado aparece
   no mapa. Armadilhas acabam: reponha na HQ.

Som AY original: compra, prêmio/aspiração, batida com ruído,
fanfarra da captura, fuga/fim e bips de navegação. Sem música.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Loja: escolher / comprar-sair | `Q`/`A` e `M` ou espaço | cima/baixo e fogo |
| Mapa: mover o carrinho | `Q`/`A`/`O`/`P` | direções |
| Direção: virar / acelerar / frear | `O`/`P`, `Q`, `A` | esquerda/direita, cima, baixo |
| Captura: mover os caçadores | `O`/`P` | esquerda/direita |
| Captura: soltar a armadilha | `A` | baixo |
| Captura: manter os feixes | segurar `M` ou espaço | segurar o fogo |
| Título/avisos/fim: começar/continuar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`ghostbusters.wav`** (fita em áudio; o
jogo tem cerca de 15,5 KB, então o carregamento leva alguns
minutos).

1. Copie `ghostbusters.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione
   `ghostbusters.wav`. (Só estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick), segurando um instante.

### Se não carregar

- **Versão alternativa (BASIC):** `ghostbusters-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play
  e, no prompt `OK`, digite **`RUN`**. Rebobine antes de
  qualquer nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para um MC-1000 real, recompilar sem esse flag.

## Arquivos

- `src/ghostbusters.c` — código-fonte completo e original
  (~1.665 linhas, com o motor reaproveitado dos portes
  anteriores).
- `ghostbusters.bin` / `ghostbusters.cas` /
  `ghostbusters.wav` — principal (modo de jogo/TLOAD, origem
  `0x0100`, 15.543 bytes; BSS termina em `0x3DB7`, folga de
  585 bytes até `0x3FFF` nos 16 KB da máquina base).
- `ghostbusters-basic.bin` / `.cas` / `.wav` — reserva `LOAD`
  + `RUN` (15.296 bytes; BSS até `0x3F95`, folga de 106 bytes —
  **também cabe nos 16 KB**, mas a principal é a recomendada).
- `ghostbusters.map` / `ghostbusters-basic.map` — símbolos do
  build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico
  (precisa do pacote Python `z80` e do Pillow para as prévias).
- `preview.png` / `preview-title.png` — captura com feixes e
  tela de título capturadas nesse teste e conferidas
  visualmente.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o ghostbusters src/ghostbusters.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o ghostbusters-basic src/ghostbusters.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e BSS
  conferidos contra os 16 KB da máquina base (as duas cabem).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **31/31 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1
  próprio, título desenhado, `M` começando no modo teclado
  (loja, $10000, PK 20), sair sem equipamento negado, compra
  de mochila + 3 armadilhas por $2800, mapa desenhado, entrar
  no prédio assombrado, volante, aspirar fantasma (+$100),
  batida (−$200), chegada à captura, soltar armadilha, feixes
  capturando e pagando, volta ao mapa, fuga por tempo com
  PK +8, PK 100 encerrando, templo abrindo com a meta, captura
  final com bônus, vitória, e fogo começando no modo joystick
  com navegação e compra na loja. `preview.png` e
  `preview-title.png` saíram daí (melhor quadro de uma janela
  curta) e foram conferidas visualmente.
- **Não provado pelo smoke test:** carregamento da fita,
  cores exatas, ritmo/velocidade e leitura de teclado/joystick
  de tela no MAME4droid de verdade — é o teste do Marcelo. Se
  algo parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Loja enxuta:** só mochila de feixes e armadilhas (sem
  detector de PK, blindagem, isca nem os demais equipamentos
  do original) — foi o preço de caber o ciclo completo nos
  16 KB. A meta ($14000) e os pagamentos foram ajustados para
  essa loja: cerca de 5–6 capturas, ajudadas pela aspiração
  de fantasmas na rua.
- **Captura simplificada:** os dois caçadores se movem juntos,
  com espaçamento fixo; baixo solta **e** abre a armadilha num
  toque só; os feixes puxam o fantasma para o centro dos
  caçadores (não é preciso posicionar a armadilha sob ele com
  precisão de pixel); sem cruzamento de feixes nem raios do
  fantasma final — o templo é a mesma captura, mais rápida e
  com a barra enchendo mais devagar.
- **Mapa simplificado:** um prédio assombrado por vez, sem
  fantasmas viajando pelo mapa nem chaves/portões; o templo
  abre só pela meta de dinheiro. Sem armadilha e sem $800 para
  comprar outra, não há como prosseguir (reinicie a partida).
- **Ritmo:** o desenho em C rende cerca de 5–8 quadros por
  segundo nas fases de ação, com a lógica compensada por dt
  (até 3 passos por quadro, ~15–20 passos/s); pode haver
  cintilação nas entidades e os feixes deixam marcas pontilhadas
  nas janelas que cruzam. Velocidades e tempos foram ajustados
  para esse ritmo.
- Sem a música/efeitos do original; os sons são originais e
  simples. Um jogador só, sem recorde guardado.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: mais equipamentos na loja se
  sobrar espaço, ajuste fino de velocidades/PK depois do
  primeiro teste real e raios no confronto do templo.

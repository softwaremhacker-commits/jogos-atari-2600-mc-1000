# Q*BERT MC-1000

Conversão homebrew inspirada no clássico da pirâmide de cubos
(Q*bert, Atari 2600), recriada do zero em C para o **CCE MC-1000**
(z88dk, alvo `+mc1000`). Código, desenhos e sons são originais —
nenhum código ou gráfico do cartucho original foi copiado.
Nº 31 do catálogo Top 100 do conjunto **MC 1000 Software**,
pedido de Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo
AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental sem apagar a tela, temporização compensada por dt
(com acumulador, para a velocidade não depender da taxa de
quadros), página de variáveis do modo de jogo reinicializada
com placar espelhado e serviços de IRQ da ROM **não** encadeados.
O desenho da pirâmide e do texto em escala 1 é em assembly,
reusando o `span_small`/`plot_core` do motor — em C a cena
levava segundos a mais para desenhar.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui, sem dúvida real** (e não o RG6/HGR
  de 256×192 em 2 cores): pintar cubos **é** a mecânica — o topo
  precisa de três cores só para os estados (verde inicial,
  vermelho intermediário, amarelo alvo), fora fundo, faces e
  personagens. Em 2 cores os estados teriam de virar padrões e
  o jogo perderia a leitura de relance. A resolução menor não
  custa nada: a pirâmide de 7 cubos de lado cabe com cubos de
  16 px de largura. Por isso **não** há versão RG6 nem previews
  duplos neste título.
- **CSS=0** (verde, amarelo, azul, vermelho) foi escolhido
  deliberadamente: azul é o fundo, verde o topo inicial,
  vermelho o intermediário e amarelo o alvo (a amostra "ALVO"
  no HUD). As faces laterais são listradas com azul (verde/azul
  à esquerda, vermelho/azul à direita) para o topo sólido se
  destacar. O CSS=1 (buff, ciano, magenta, laranja) daria fundo
  magenta e tiraria o verde inicial.
- A pirâmide é desenhada uma vez por fase. Dentro da fase, só
  as entidades são apagadas (save-under, na ordem inversa do
  desenho) e redesenhadas, e o topo de um cubo só repinta
  quando a cor muda — nada de apagar a tela toda a cada quadro.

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
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA`/`MC_SCOREB` (pontos/100 e recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não**
  são encadeados: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Pirâmide isométrica de 7 cubos de lado (28 cubos).** Você
  pula de cubo em cubo na diagonal, mudando a cor do topo:
  **verde → amarelo** na fase 1. Quando **todos os 28** estão
  na cor alvo, a fase completa: **1000 pontos + 100 por disco
  restante** e a próxima fase começa. Cada passo de cor para a
  frente vale **25 pontos**; o cubo do topo já nasce pintado.
- **Ciclo de regras de 4 fases** (a mensagem na faixa inferior
  diz a regra da fase): fase 1, uma pisada; fase 2, **duas
  pisadas** (verde → vermelho → amarelo); fase 3, **reverte**
  (pisar no amarelo volta para verde); fase 4, duas pisadas e
  reverte um passo (amarelo → vermelho). Da fase 5 o ciclo
  repete, com inimigos cada vez mais rápidos e frequentes.
- **Bolas vermelhas** caem no topo da pirâmide e quicam
  diagonal para baixo, saindo pela base. Começa 1 por vez;
  da fase 3 são até 2 simultâneas e da fase 6 até 3. Encostar
  numa bola (pousar no mesmo cubo que ela, ou ela no seu)
  perde uma vida.
- **Coily, a cobra:** entra como um **ovo xadrez** vermelho/
  amarelo que quica até a fileira da base, **eclode** e passa a
  **perseguir** você pela pirâmide, escolhendo a diagonal que
  mais aproxima. Uma por vez; o primeiro ovo aparece com
  ~18 s de fase (antes nas fases seguintes).
- **Bicho verde:** quica para baixo despintando um passo de
  cada cubo onde pousa. **Apanhá-lo vale 300 pontos e congela
  todos os inimigos por 5 segundos** (barra na faixa inferior;
  os nascimentos também pausam). Um por vez.
- **Discos voadores laterais:** um de cada lado, ao lado da
  **fileira 5**. Estando no cubo da ponta dessa fileira, pular
  para fora, em direção ao disco, pousa nele: **+100 pontos**
  e o disco voa com você de volta ao cubo do topo (que é
  pintado ao pousar; bolas e bicho verde recomeçam). Se a
  Coily já for cobra, ela vem atrás, pula da borda atrás de
  você e cai: **+500 pontos**. Se ainda for ovo, some sem
  pontos. Cada disco serve uma vez por fase.
- **Cair da pirâmide perde vida**, assim como encostar em bola
  ou na Coily. Começa com **3 vidas**; **vida extra a cada
  8000 pontos** (até 5). Ao perder vida, renasce no topo com
  os inimigos limpos — os cubos pintados ficam como estavam e
  o topo **não** é repintado no renascimento (para não reverter
  a cor nas fases de reversão). Recorde guardado enquanto o
  programa estiver ligado; telas de título e fim de jogo.
- Som AY original: pulo, pintura, cubo alvo, morte/queda,
  verde apanhado, eclosão da Coily, voo do disco, fase
  completa e vida extra.

## Controles

O pulo é **sempre diagonal**, então o comando é a **combinação
de duas direções cardinais** — é o mapeamento jogável escolhido
e declarado na tela de título e na faixa inferior do jogo.
Solte a diagonal (ou troque para outra) para pular de novo; a
diagonal apertada durante um pulo fica guardada e executa ao
pousar, para emendar pulos rápido.

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Pulo | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Cima-esquerda | `Q`+`O` | cima+esquerda |
| Cima-direita | `Q`+`P` | cima+direita |
| Baixo-esquerda | `A`+`O` | baixo+esquerda |
| Baixo-direita | `A`+`P` | baixo+direita |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
é "cima"; no modo joystick, o mesmo ponto elétrico é o
"baixo". O fogo não tem função durante a partida.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`qbert.wav`** (fita em áudio; o jogo tem
~15,6 KB, então o carregamento leva alguns minutos).

1. Copie `qbert.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione `qbert.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `qbert-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para um MC-1000 real, recompilar sem esse flag.

## Arquivos

- `src/qbert.c` — código-fonte completo e original (~2070
  linhas, com o motor reaproveitado dos portes anteriores e o
  desenho da pirâmide/texto em assembly).
- `qbert.bin` / `qbert.cas` / `qbert.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, **15.561 bytes**; BSS termina em
  `0x3DC9`, folga de 567 bytes até `0x3FFF` nos 16 KB da
  máquina base).
- `qbert-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.314 bytes; BSS até `0x3FA7`).
- `qbert.map` / `qbert-basic.map` — símbolos do build (o smoke
  test lê as variáveis por eles).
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o qbert src/qbert.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o qbert-basic src/qbert.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e BSS
  conferidos contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **37/37 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (fase 1, 3 vidas, topo
  pintado), as quatro diagonais do teclado pintando cubos,
  placar espelhado em `MC_SCOREA`, bola vermelha nascendo,
  cair da piramide perdendo vida e renascendo no topo, bola no
  mesmo cubo matando, verde apanhado congelando (+300, bola
  parada durante o congelamento), ovo eclodindo na base, disco
  da fileira 5 levando ao topo com a Coily caindo atrás (+500),
  completar a pirâmide avançando para a fase 2 de duas pisadas
  (vermelho não conta, amarelo conta), fase de reversão
  despintando, fogo começando no modo joystick com as quatro
  diagonais do joystick, fim de jogo e volta ao título.
  `preview.png` e `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de
  tela no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Colisão só ao pousar no mesmo cubo**: cruzar com um inimigo
  no ar, durante os pulos, não mata nem apanha o verde. É mais
  justo que o original e evita morte sem leitura visual.
- **Discos só na fileira 5**, dois por fase, sem regenerar na
  mesma fase; pular para fora de qualquer outra ponta é queda.
- O ovo da Coily é **xadrez vermelho/amarelo** (não há roxo no
  CSS=0) e há **uma Coily e um bicho verde por vez**; sem os
  inimigos laterais do original (Ugg/Wrongway) nem segundo
  jogador. A perseguição da cobra é gulosa (diagonal que mais
  aproxima, em zigue-zague), sem o ritmo exato do arcade.
- O verde despinta um passo de **todo** cubo onde pousa,
  inclusive o da entrada; durante o congelamento os nascimentos
  pausam, mas uma Coily já atraída pelo disco continua caindo.
- Ciclo de regras de 4 fases repetindo com velocidade crescente;
  o placar trava em 60.000 (limite de 16 bits com folga).
- A tela de título leva ~2 s para desenhar e a cena de cada
  fase ~1,5 s (custo do desenho em C do sccz80, mesma faixa dos
  outros portes); durante a partida o desenho é incremental e
  o dt compensado mantém a velocidade.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade dos
  inimigos e do tempo de congelamento depois do primeiro teste
  real, e inimigos laterais se couberem nos 16 KB.

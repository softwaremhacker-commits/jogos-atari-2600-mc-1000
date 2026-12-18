# FROSTBITE MC-1000

Conversão homebrew inspirada no clássico do esquimó no gelo
(Frostbite, Atari 2600, nº 21 do catálogo Top 100), recriada do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais — nenhum código ou
gráfico do cartucho original foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo
AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental sem apagar a tela, temporização compensada por dt,
página de variáveis do modo de jogo reinicializada com placar
espelhado e serviços de IRQ da ROM **não** encadeados. As
faixas dos blocos, o blitter de sprites e o save-under têm
rotinas em assembly próprias deste porte, e urso/caranguejo/
esquimó parado só redesenham quando se movem ou são tocados —
sem isso o ritmo caía para ~7 quadros/s; com isso fica em
~14/s em ação e ~24/s parado, com dt compensando a velocidade
do jogo.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x9A`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=1, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): a cena pede cor para distinguir de relance água,
  gelo pisado e não pisado, iglu em construção e perigos, e
  não tem linhas finas nem mira que pedissem resolução
  horizontal. **CSS=1** (buff, ciano, magenta, laranja) foi
  escolhido deliberadamente: buff é o gelo, a neve e o iglu;
  ciano é a água; magenta é o céu de crepúsculo ártico;
  laranja são o esquimó, os peixes, o topo do bloco já pisado
  e os perigos. O CSS=0 (verde, amarelo, azul, vermelho) foi
  descartado: não tem cor clara para o gelo/iglu e o céu azul
  se confundiria com a água.
- Desenho incremental: cena estática desenhada uma vez por
  fase; cada faixa de blocos só repinta quando o deslocamento
  em pixels muda ou uma entidade passou por cima; entidades
  usam **save-under** (bytes da VRAM sob o sprite guardados
  antes de desenhar e restaurados ao apagar). Nada de apagar
  a tela toda a cada quadro.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/10 e recorde/10).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **4 fileiras de blocos de gelo** flutuantes (3 blocos por
  fileira) derivando em **sentidos alternados**, cada fileira
  um pouco mais rápida que a de cima. O bloco **carrega** o
  esquimó junto; nas bordas, esquimó e blocos dão a volta.
  Andar sobre o bloco e pular para cima/baixo troca de
  fileira; cair na água gelada perde vida.
- **Cada bloco novo pisado muda de cor** (topo laranja), vale
  **20 pontos** e soma **um tijolo ao iglu** em construção na
  margem (contorno ciano vira tijolo buff). São **12 blocos**
  (4 fileiras × 3); pisar de novo no mesmo bloco não soma.
  Com o iglu completo, a porta pisca laranja: **volte à margem
  e entre no iglu** para avançar de fase, com bônus de
  **500 + 5 × termômetro restante**.
- **Peixes** pulam em arco entre as fileiras: recolher vale
  **100 pontos** e **+6 no termômetro**.
- **Perigos:** a **ave** cruza a tela ondulando e **empurra** o
  esquimó (pode jogá-lo na água); o **caranguejo** patrulha a
  3ª fileira e **mata** ao encostar; o **urso polar** guarda a
  margem perto do iglu e também **mata** — pule por cima dele.
- **Termômetro** na parte de baixo caindo sem parar (começa em
  90 na fase 1, cerca de 42 segundos; peixe esquenta). Zerar
  é **congelar**: perde vida. Ao renascer na margem, o iglu e
  os blocos pisados ficam; o termômetro reinicia se congelou
  ou se estava abaixo de 30.
- **3 vidas**, vida extra a cada **5.000 pontos** (máximo 5).
  Fases seguintes: gelo deriva mais rápido, termômetro começa
  menor (−5 por fase, mínimo 50), ave mais rápida da fase 4 e
  caranguejo mais rápido da fase 5. Recorde guardado enquanto
  o programa estiver ligado; telas de título e fim de jogo.
- Som AY original: pulo, bloco novo, peixe, empurrão, respingo
  na água, morte e fanfarra da fase completa.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Andar no bloco/margem | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Pular p/ fileira de cima/margem | `Q` (ou `I`), `M` ou espaço | cima (ou `I`) ou botão de fogo |
| Saltar p/ fileira de baixo | `A` | baixo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
pula para cima; no modo joystick, o mesmo ponto elétrico é o
"baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`frostbite.wav`** (fita em áudio; o jogo
tem quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `frostbite.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `frostbite.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `frostbite-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/frostbite.c` — código-fonte completo e original
  (~2.190 linhas, com o motor reaproveitado dos portes
  anteriores e rotinas assembly próprias de faixa/blitter/
  save-under).
- `frostbite.bin` / `frostbite.cas` / `frostbite.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.884
  bytes; BSS termina em `0x3F0C`, folga de 243 bytes até
  `0x3FFF` nos 16 KB da máquina base).
- `frostbite-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.637 bytes).
- `frostbite.map` / `frostbite-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o frostbite src/frostbite.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o frostbite-basic src/frostbite.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **29/29 verificações** — vídeo CG6
  CSS=1, reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado com 3 vidas/fase 1/
  termômetro 90, `A` saltando para a 1ª fileira com bloco
  pisado somando ao iglu e pontuando, bloco derivando e
  carregando o esquimó, `Q` pulando de volta à margem, `O`/`P`
  andando, termômetro caindo, recolher peixe pontuando,
  ave empurrando, caranguejo tirando vida com renascimento na
  margem, congelar tirando vida com termômetro reiniciado,
  iglu completo + porta avançando para a fase 2 com bônus,
  fogo começando no modo joystick com baixo/direita/cima
  funcionando, cair na água com 1 vida encerrando o jogo e
  volta ao título. `preview.png` e `preview-title.png` saíram
  daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de
  tela no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- O iglu tem **12 tijolos** (um por bloco, 4 fileiras × 3) e
  cada bloco só conta uma vez por fase; ao morrer, iglu e
  blocos pisados são mantidos (mais fácil que recomeçar a
  construção).
- O caranguejo patrulha a 3ª fileira por conta própria,
  atravessando os vãos entre blocos; o urso guarda só um trecho
  da margem, sem perseguir o esquimó. Um peixe por vez.
- Ave e peixe só são desenhados já dentro da tela (entram de
  uma vez na borda, sem deslizar pixel a pixel para dentro).
- Um jogador só, sem chaves de dificuldade e sem música de
  fundo; os efeitos sonoros são originais e simples.
- A tela de título leva ~1,5 s para desenhar (custo do desenho
  em C do sdcc, mesma faixa dos outros portes); durante a
  partida o desenho é incremental.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade do gelo,
  do termômetro e do pulo depois do primeiro teste real.

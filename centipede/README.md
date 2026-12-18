# CENTIPEDE MC-1000

Conversão homebrew inspirada no clássico do campo de cogumelos
(Centipede, Atari 2600, nº 24 do catálogo Top 100), recriada do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Conjunto **MC 1000 Software**,
pedido de Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo AY-3-8910
(reescrevendo o registrador de direção a cada varredura), modo de
entrada escolhido por quem começa, desenho incremental sem apagar
a tela, temporização compensada por dt, página de variáveis do
modo de jogo reinicializada com placar espelhado e serviços de IRQ
da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): neste jogo **a cor é informação** — cogumelo
  envenenado vermelho contra cogumelo comum verde, cabeça amarela
  contra corpo vermelho, e aranha, pulga e escorpião precisam se
  distinguir do campo de relance. Em RG6 o veneno viraria um
  padrão gráfico e os bichos se confundiriam com os cogumelos.
  O preço do CG6 (128 px de largura) é pago com **células de
  4×6 px**: a grade fica **32×30**, a mesma largura de campo do
  original, com sprites pequenos mas coloridos. **CSS=0** (verde,
  amarelo, azul, vermelho) foi escolhido deliberadamente: verde é
  o cogumelo comum, vermelho é o veneno, o corpo da centopeia e
  o perigo, amarelo são cabeça, caule e jogador, azul é o fundo.
  O CSS=1 (buff, ciano, magenta, laranja) não tem verde nem
  vermelho, as duas cores do campo.
- O campo é desenhado uma vez por fase/vida. Dentro do jogo, só
  as entidades que mudam são apagadas (repintando fundo,
  cogumelos e segmentos sob elas) e redesenhadas — nada de
  apagar a tela toda a cada quadro.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do MC-1000
na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`.
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA`/`MC_SCOREB` (pontos/100, pois aqui o placar passa
  de 255 dezenas).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Campo de cogumelos** numa grade de 32×30 células. A
  **centopeia segmentada** (12 segmentos na fase 1) serpenteia
  fileira a fileira: bater em cogumelo ou na borda faz descer uma
  fileira e inverter o sentido. **Atingir um segmento o
  transforma em cogumelo e divide a centopeia** — o segmento
  seguinte vira uma cabeça nova. Ao chegar ao fundo, ela volta a
  subir pela área do jogador.
- **Aranha** saltando em diagonal na área do jogador (come
  cogumelos que pisa), **pulga** que desce deixando cogumelos
  quando a área do jogador está vazia (aguenta 2 tiros; ferida,
  desce mais rápido) e **escorpião** que atravessa uma fileira
  **envenenando os cogumelos** — a centopeia que toca um cogumelo
  venenoso **mergulha direto até o fundo**.
- O **jogador move-se na área inferior** (6 fileiras) atirando
  para cima, um tiro por vez. **Cogumelos levam 4 tiros** para
  sumir (vão murchando a cada tiro) e **restauram parcialmente
  entre vidas e fases**: os danificados voltam inteiros (+5
  pontos cada) e o veneno é limpo.
- **Pontos:** cabeça **100**, corpo **10**, aranha **300/600/900**
  (quanto mais perto do jogador, mais vale), pulga **200**,
  escorpião **1000**, cogumelo destruído **1**. **3 vidas**, vida
  extra a cada **12.000** pontos, recorde enquanto o programa
  estiver ligado.
- **Fases com velocidade crescente:** a cada fase a centopeia
  anda mais rápido, fica mais curta e ganha **cabeças soltas
  extras** entrando pelo topo; aranha e escorpião voltam mais
  depressa.
- Som AY original: tiro, segmento atingido, cogumelo, bicho
  atingido, pulga ferida, morte e fanfarra de fase/vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover | `O`/`P` lados, `Q` sobe, `A` desce | direções |
| Atirar | `M` ou espaço (segurar repete) | botão de fogo (segurar repete) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`centipede.wav`** (fita em áudio; o jogo tem
mais de 15 KB, então o carregamento leva alguns minutos).

1. Copie `centipede.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `centipede.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `centipede-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/centipede.c` — código-fonte completo e original (~1.520
  linhas, com o motor reaproveitado dos portes anteriores).
- `centipede.bin` / `centipede.cas` / `centipede.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.351 bytes; BSS termina
  em `0x3CF7`, folga de 777 bytes até `0x3FFF` nos 16 KB da
  máquina base).
- `centipede-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.104 bytes; BSS até `0x3ED5`).
- `centipede.map` / `centipede-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo e do título
  capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o centipede src/centipede.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o centipede-basic src/centipede.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos contra
  os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **39/39 verificações** — vídeo CG6, reg7
  no título e reescrito nas varreduras, linhas Y0/Y1/Y4/Y5/Y7,
  variáveis do modo de jogo, vetor IM1 próprio, título, `M`
  começando no modo teclado com 3 vidas/fase 1/12 segmentos,
  mover nos 4 sentidos e atirar, cogumelo danificando a cada tiro
  e sumindo no 4º com ponto, tiro no corpo dividindo a centopeia
  (vira cogumelo, +10, segmento seguinte vira cabeça), bater em
  cogumelo descendo e invertendo, cogumelo venenoso fazendo
  mergulhar, escorpião envenenando, pulga deixando cogumelos,
  aranha matando com restauração dos cogumelos danificados e
  envenenados entre vidas, fase limpa avançando para a fase 2,
  fogo começando no modo joystick com mover nos sentidos e
  atirar, fim de jogo e volta ao título. `preview.png` e
  `preview-title.png` saíram daí (a prévia do jogo guarda o
  melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Sprites pequenos** (células de 4×6 px): é o preço de manter a
  grade 32×30 com as 4 cores do CG6 em 128 px de largura. A
  centopeia anda **célula a célula** (passos de 4 px), sem
  interpolação suave entre células.
- A centopeia que mergulha no veneno atravessa os cogumelos do
  caminho sem destruí-los; no fundo, volta a subir pela área do
  jogador (fileiras 24–29).
- Ao perder vida, a centopeia **renasce inteira pelo topo** na
  mesma fase (não continua de onde estava), e os bichos somem da
  tela.
- Um jogador só, sem as opções de dificuldade do original; a
  pulga aparece também nas fases 3+ mesmo com cogumelos na área.
- A tela de título leva ~2 s para desenhar (custo do desenho em C
  do sdcc, mesma faixa dos outros portes); durante a partida o
  desenho é incremental a ~30 fps.
- Sem a trilha/efeitos do original; os sons são originais e
  simples. O WAV usa `--fast` (pensado para emulador); para um
  MC-1000 real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade e dos
  tempos dos bichos depois do primeiro teste real.

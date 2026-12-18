# CIRCUS ATARI MC-1000

Conversão homebrew inspirada no clássico do circo (Circus Atari,
Atari 2600, nº 26 do catálogo Top 100), recriada do zero em C
para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos,
física e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Conjunto **MC 1000 Software**,
pedido de Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo
AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental sem apagar a tela, temporização compensada por dt,
página de variáveis do modo de jogo reinicializada com placar
espelhado e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui, sem dúvida** (e não o RG6/HGR de
  256×192 em 2 cores): neste jogo a cor é mecânica, não enfeite
  — os balões valem pontos **pela cor**, e em 2 cores as
  fileiras ficariam indistinguíveis e a regra sumiria. **CSS=0**
  (verde, amarelo, azul, vermelho) foi escolhido
  deliberadamente: azul é o fundo do picadeiro, e os balões são
  **vermelho (30 pontos), amarelo (20) e verde (10)**. O CSS=1
  (buff, ciano, magenta, laranja) não tem azul nem verde e o
  fundo ficaria claro.
- A cena é desenhada uma vez (título/partida). Por quadro, só o
  que mudou é apagado e redesenhado: o palhaço que voa, a
  gangorra quando move ou inclina, a fileira de balões que
  derivou um passo e os estouros — nada de apagar a tela toda a
  cada quadro. As fileiras derivam em passos de 2 pixels para
  redesenhar metade das vezes.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/10, atualizado a cada ponto).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Dois palhaços numa gangorra no picadeiro, quatro fileiras de
oito balões coloridos no topo:

- **A gangorra se move para os lados** com esquerda/direita. Um
  palhaço espera numa ponta (a abaixada); o outro voa, estoura
  balões e tem de cair na **ponta livre** (a erguida). Ao cair
  nela, ele **lança o que esperava** para o alto, a tábua
  inclina para o lado dele e os papéis trocam.
- **Física em ponto fixo** (1/16 de pixel, passos de 1/30 s,
  gravidade constante) — é o coração do jogo: o **impulso e o
  ângulo do lançamento dependem do ponto de queda na gangorra**.
  Cair perto da ponta lança alto e quase vertical (alcança a
  fileira do topo); cair perto do eixo lança mais baixo e na
  diagonal para fora. Um pouco da velocidade horizontal de quem
  caiu também se transfere.
- **No ar, esquerda/direita guiam o palhaço levemente** — ao
  mesmo tempo em que movem a gangorra, então posicionar a tábua
  e corrigir a trajetória são a mesma decisão. Nas cortinas
  laterais ele rebate; no teto, perde metade do impulso.
- Cair no lado ocupado ou bem no eixo **não lança**: o palhaço
  quica na tábua e o jogador tenta de novo. **Errar a gangorra
  e cair no chão perde um palhaço** (3 vidas; vida extra a cada
  2000 pontos). Depois da queda, novo saque: um palhaço espera
  na ponta abaixada e o outro é lançado da ponta erguida.
- **Pontos por cor de balão**: vermelho 30, amarelo 20, verde
  10, mais **+5 por estouro seguido no mesmo voo** (o segundo
  estouro do voo vale +5, o terceiro +10, e assim por diante).
  **Fileira limpa: bônus de 100 pontos**, as fileiras de cima
  descem um degrau e uma fileira nova entra no topo. As
  fileiras também **derivam para os lados** (sentidos
  alternados, com volta pelas bordas) e **descem devagar**; ao
  fim da descida, voltam ao topo numa nova onda.
- **Velocidade crescente**: cada fileira limpa sobe o nível
  (até 9), e com ele a deriva lateral e a descida das fileiras
  aceleram. Recorde guardado enquanto o programa estiver
  ligado; telas de título e de fim de jogo.
- Som AY original: lançamento, estouro (ruído), quique na
  tábua, tombo no chão, fanfarra da fileira limpa, vida extra,
  batida na cortina e fim de jogo.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover a gangorra / guiar no ar | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida.

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`circus.wav`** (fita em áudio; o jogo tem
quase 15 KB, então o carregamento leva alguns minutos).

1. Copie `circus.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `circus.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `circus-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/circus.c` — código-fonte completo e original (~1580
  linhas, com o motor reaproveitado dos portes anteriores).
- `circus.bin` / `circus.cas` / `circus.wav` — principal (modo
  de jogo/TLOAD, origem `0x0100`, 14.818 bytes; BSS termina em
  `0x3AE2`, folga de 1.310 bytes até `0x3FFF` nos 16 KB da
  máquina base).
- `circus-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (14.571 bytes; BSS termina em `0x3CC0`).
- `circus.map` / `circus-basic.map` — símbolos do build (o smoke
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o circus src/circus.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o circus-basic src/circus.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **32/32 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado com 3 vidas/32
  balões/nível 1, `O`/`P` movendo a gangorra, saque lançando o
  palhaço e ele estourando balões e pontuando no voo natural
  (8 estouros, 285 pontos), placar espelhado, guia leve no ar,
  cair na ponta lançando o outro com a tábua inclinando para o
  lado de quem caiu, ponta lançando mais alto e mais vertical
  que perto do eixo (vy −145 contra −115; vx 8 contra 17, em
  1/16 px por passo), cair no lado ocupado quicando sem lançar,
  cair no chão perdendo um palhaço, fileira limpa dando bônus,
  subindo o nível e repondo os balões, fogo começando no modo
  joystick com a gangorra movendo nos dois sentidos, e fim de
  jogo ao perder o último palhaço com volta ao título.
  `preview.png` (palhaço entre os balões, no voo natural) e
  `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de
  tela no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Um jogador só**; não há o modo de dois jogadores alternando
  nem as variações de dificuldade do cartucho original.
- Cair no lado ocupado ou no eixo **quica** na tábua em vez de
  encerrar o voo — adaptação deliberada para dar chance de
  recuperação; o lançamento só acontece caindo na ponta livre.
- O saque depois de uma queda é automático (lançamento da ponta
  erguida após o "PREPARE"), sem o jogador escolher o momento.
- Os balões são desenhados com retângulos (forma blocada do
  CG6) e derivam em passos de 2 pixels; nas bordas, passam por
  cima das cortinas laterais.
- A descida das fileiras recomeça do topo ao fim do curso (nova
  onda), sem penalidade por deixar os balões descerem demais.
- Sem a música de abertura do original; os efeitos são
  originais e simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de impulso/guia depois
  do primeiro teste real e, se ele pedir, modo de dois
  jogadores.

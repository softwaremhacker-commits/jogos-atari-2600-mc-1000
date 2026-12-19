# SOLAR FOX MC-1000

Conversão homebrew inspirada no clássico da nave raposa
(Solar Fox, Atari 2600), recriada do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original foi
copiado. Conjunto **MC 1000 Software**, pedido de Marcelo Coelho
Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Centipede): modo de jogo do MC-1000, IRQ própria de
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
  2 cores): a cor separa de relance **célula solar amarela**,
  **nave vermelha**, **sentinela verde** e **tiro vermelho**
  sobre o fundo azul — distinção essencial num jogo em que a nave
  nunca para e os tiros cruzam a grade. A grade de **14×18
  células** cabe folgada nos 128 px, então o RG6 só traria uma
  grade mais fina ao preço de virar células, nave e tiros em
  padrões monocromáticos confundíveis em movimento. **CSS=0**
  (verde, amarelo, azul, vermelho) foi escolhido deliberadamente:
  é o conjunto que tem o amarelo das células e o vermelho do
  perigo ao mesmo tempo.
- O campo é desenhado uma vez por nível/vida. Dentro do jogo, só
  nave, sentinelas e tiros são apagados (repintando fundo,
  moldura e células sob eles) e redesenhados — nada de apagar a
  tela toda a cada quadro.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- A **nave raposa nunca para**: anda continuamente pelo campo e
  o jogador **só muda a direção** (inclusive inverter o rumo).
  Bater na moldura **inverte a direção** em vez de parar. O
  **botão segurado acelera** (o dobro da velocidade); soltar
  volta ao ritmo normal — parar, nunca.
- Objetivo: **coletar todas as células solares** da grade de
  14×18 casas passando por cima delas (**10 pontos** cada; o
  HUD mostra quantas restam em `CEL`). Limpar a grade avança o
  nível com **bônus de 200 + 50×nível**.
- **Quatro sentinelas**, uma em cada borda (topo, baixo,
  esquerda e direita), **patrulham a borda** de um lado a outro
  (com inversões surpresa raras) e **atiram para dentro** do
  campo em linha reta. Um tiro que acerta a nave custa uma vida;
  ao renascer, as células restantes **ficam** e há ~3 s de
  invulnerabilidade piscando.
- **Níveis crescentes:** nível 1 com **64 células**, **+10 por
  nível** até o teto de 150; os tiros das sentinelas ficam
  **mais frequentes** a cada nível e **mais rápidos** nos
  níveis 4 e 8; do nível 5 as sentinelas patrulham mais depressa.
  Os padrões da grade mudam a cada nível.
- **3 vidas**, vida extra a cada **5.000 pontos**, recorde
  enquanto o programa estiver ligado.
- Som AY original: blip de célula (sobe com a sequência), zap do
  tiro da sentinela, batida na moldura, morte e fanfarra de
  nível/vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mudar a direção | `O`/`P` lados, `Q` sobe, `A` desce | direções |
| Acelerar (segurar) | `M` ou espaço | botão de fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`solar-fox.wav`** (fita em áudio; o jogo tem
mais de 13 KB, então o carregamento leva alguns minutos).

1. Copie `solar-fox.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `solar-fox.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `solar-fox-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/solar-fox.c` — código-fonte completo e original (~1.330
  linhas, com o motor reaproveitado dos portes anteriores).
- `solar-fox.bin` / `solar-fox.cas` / `solar-fox.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 13.395 bytes; BSS termina
  em `0x3553`, folga de 2.733 bytes até `0x4000` nos 16 KB da
  máquina base).
- `solar-fox-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (13.148 bytes; BSS até `0x3731`, folga de 2.255 bytes — **a
  reserva também cabe nos 16 KB**).
- `solar-fox.map` / `solar-fox-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o solar-fox src/solar-fox.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o solar-fox-basic src/solar-fox.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos contra
  os 16 KB da máquina base (principal e reserva cabem, com folga).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **34/34 verificações** — vídeo CG6, reg7
  no título e reescrito nas varreduras, linhas Y0/Y1/Y4/Y5/Y7,
  variáveis do modo de jogo, vetor IM1 próprio, título, `M`
  começando no modo teclado com 3 vidas/fase 1/64 células, nave
  andando sozinha sem tecla (nunca para), `O`/`Q`/`A`/`P` mudando
  a direção, `M` acelerando e soltando, bater na moldura
  invertendo o rumo, coletar célula pontuando e reduzindo o
  restante, sentinela patrulhando, as quatro atirando, tiro
  acertando e perdendo vida com as células restantes mantidas,
  grade limpa avançando para a fase 2 com 74 células e bônus,
  fogo começando no modo joystick com as quatro direções e
  acelerar, fim de jogo e volta ao título. `preview.png` e
  `preview-title.png` saíram daí (a prévia do jogo guarda o
  melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Grade menor que a do original** (14×18 casas, células de
  5×5 px): é o preço das 4 cores do CG6 em 128 px de largura com
  pistas para as sentinelas nas quatro bordas.
- Os tiros das sentinelas **atravessam as células** sem
  destruí-las, e as sentinelas atiram só em linha reta
  perpendicular à borda (sem mirar na nave) — a dificuldade vem
  da frequência e da velocidade crescentes.
- A nave aceita **inverter o rumo** a qualquer momento (sem a
  restrição de curva do original) e a coleta é por proximidade
  do centro da célula, o que torna a varredura da grade mais
  generosa.
- Um jogador só, sem as opções de dificuldade do original; sem
  bônus de tempo — o bônus de nível é fixo.
- A tela de título leva ~2 s para desenhar (custo do desenho em C
  do sdcc, mesma faixa dos outros portes); durante a partida o
  desenho é incremental, perto de 30 fps.
- Sem a trilha/efeitos do original; os sons são originais e
  simples. O WAV usa `--fast` (pensado para emulador); para um
  MC-1000 real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade da nave e
  da cadência das sentinelas depois do primeiro teste real.

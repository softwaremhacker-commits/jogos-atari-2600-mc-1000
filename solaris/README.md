# SOLARIS MC-1000

Conversão homebrew inspirada no clássico caça espacial pseudo-3D
(Solaris, Atari 2600, nº 20 do catálogo Top 100), recriada do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos, quadrantes e sons são originais — nenhum
código ou gráfico do cartucho original foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva.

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
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): num voo pseudo-3D sobre a superfície, céu, solo,
  nave e inimigos precisam se distinguir de relance — o RG6
  daria resolução horizontal, mas solo, nave e inimigos
  virariam a mesma massa de uma cor só. **CSS=0** (verde,
  amarelo, azul, vermelho) foi escolhido deliberadamente: azul
  é o céu, verde/amarelo são as faixas do solo rolando,
  vermelho são montanhas, inimigos e tiros inimigos, amarelo
  são a nave, os tiros e a cápsula do piloto. O CSS=1 (buff,
  ciano, magenta, laranja) foi descartado: o céu ficaria
  magenta e não haveria verde para o solo.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Mapa galáctico entre setores**: grade de 12 quadrantes
  (4×3) com **planetas a defender**, **bases inimigas**,
  **pilotos à deriva** e espaço vazio. As direções movem o
  cursor, o fogo viaja; a viagem custa **3 de combustível por
  quadrante de distância** (com o tanque em 25 ou menos, a
  reserva de emergência viaja de graça para não travar a
  partida). Quadrante limpo ganha o selo **OK** e pode ser
  revisitado.
- **Voo pseudo-3D sobre a superfície**: horizonte com montanhas,
  céu com estrelas e planeta, solo em faixas verde/amarelo
  rolando para o observador e pedras que crescem ao se
  aproximar. A nave se move nas quatro direções na metade
  inferior da tela e atira para a frente (tiro que encolhe ao
  longe).
- **Inimigos que se aproximam crescendo** (três tamanhos de
  desenho: longe, médio e perto), derivando em direção à nave:
  discos, dardos e naves pesadas (2 tiros para derrubar, valem
  mais). **Eles atiram de volta**, com projéteis que crescem ao
  chegar — desvie. Encostar num inimigo próximo ou levar um
  tiro custa uma nave; renasce piscando, invulnerável por
  alguns segundos.
- **Cota por setor**: derrube a cota de inimigos indicada no
  HUD (**FALTAM**) para limpar o setor — planeta 6, base 8,
  piloto/vazio 5, mais 1 a cada dois setores limpos (teto 9).
  Bônus de limpeza: base **1000**, planeta **500**, piloto
  **300**, vazio **200**; limpar planeta devolve **30** de
  combustível, base devolve **15**.
- **Resgate de pilotos à deriva**: a cápsula amarela de
  paraquedas vermelho desce pelo solo crescendo; **voe baixo
  sobre ela** (nave na parte de baixo da tela, alinhada) para
  resgatar: **500 pontos e +10 de combustível**. Se ela passar
  pela nave, o piloto se perde. No quadrante do piloto eles
  aparecem com frequência; nos outros, de vez em quando.
- **Combustível limita a missão**: tanque de 100, drenando 1 a
  cada 1,5 s de voo, mais o custo das viagens no mapa. Sem
  combustível, perde uma nave e volta ao mapa com o tanque
  reserva de 40. A barra do HUD fica amarela e depois vermelha
  conforme o tanque esvazia.
- **Pontos, vidas e dificuldade crescente**: inimigo vale
  **100** (150 se derrubado longe, +100 se for nave pesada),
  resgate 500, bônus por setor; 3 vidas, vida extra a cada
  10000 pontos (máximo 5). Cada setor limpo aumenta a
  dificuldade: inimigos mais rápidos, mais deles ao mesmo tempo
  e atirando com mais frequência; bases já começam um nível
  acima. Recorde guardado enquanto o programa estiver ligado.
- Som AY original: tiro, explosão, tiro inimigo, resgate,
  morte, fanfarra de setor limpo e clique do cursor do mapa.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover a nave / cursor do mapa | `O`/`P` lados, `Q` sobe, `A` desce | direções do joystick |
| Atirar / viajar ao quadrante | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`solaris.wav`** (fita em áudio; o jogo tem
quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `solaris.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `solaris.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `solaris-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/solaris.c` — código-fonte completo e original (~1640
  linhas, com o motor reaproveitado dos portes anteriores).
- `solaris.bin` / `solaris.cas` / `solaris.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.972 bytes; BSS
  termina em `0x3F64`, folga de 155 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `solaris-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.725 bytes; a origem mais alta dessa variante empurra o BSS
  até `0x4142`, acima dos 16 KB — a fita principal é a que cabe
  na máquina base).
- `solaris.map` / `solaris-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do voo e do título
  capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o solaris src/solaris.c
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o solaris-basic src/solaris.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanho e BSS da versão
  principal conferidos contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **34/34 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado e abrindo o mapa,
  cursor andando com `P`/`A`/`Q`, viagem ao planeta com cota 6,
  voo desenhado, `P`/`Q` movendo a nave, `M` atirando, inimigo
  se aproximando (z crescendo) e atirando de volta, alinhar e
  atirar derrubando inimigo e pontuando com placar espelhado,
  cota cumprida limpando o setor com bônus e voltando ao mapa,
  dificuldade subindo no setor seguinte, combustível zerado
  custando uma nave e voltando ao mapa com a reserva de 40,
  quadrante do piloto com piloto à deriva aparecendo e resgate
  em voo baixo pontuando, e fogo do joystick começando no modo
  joystick com cursor, viagem, movimento e tiro pelo joystick.
  `preview.png` e `preview-title.png` saíram daí (a prévia do
  voo guarda o melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas (o recorte frente ao original)

- **Mapa de 12 quadrantes fixos** (o original tem uma galáxia
  maior e setores que mudam de estado com o tempo): aqui o
  desenho dos quadrantes é fixo, quadrante limpo fica limpo e
  pode ser revisitado; não há planetas sendo destruídos
  enquanto você está em outro setor, nem contagem regressiva
  para defendê-los.
- **Voo em um plano só**: não há o voo espacial entre setores
  nem a transição planeta/espaço do original — a viagem é a
  escolha no mapa, e todo combate é sobre a superfície.
- **Inimigos em três tamanhos de desenho** (longe/médio/perto),
  sem escala suave pixel a pixel; três tipos (disco, dardo,
  pesada) com comportamento parecido, sem as formações e tipos
  variados do original. No máximo 4 inimigos e 4 tiros de cada
  lado ao mesmo tempo.
- **Resgate simplificado**: voar baixo sobre a cápsula resgata;
  não há pouso, nem o piloto atirando/sinalizando, e perder um
  piloto não custa pontos — só o bônus e o combustível que ele
  daria.
- **Combustível é o relógio da missão**, sem estações de
  reabastecimento dedicadas: reabastece limpando planeta/base,
  resgatando piloto e com o tanque reserva ao ficar sem
  combustível (custando uma nave).
- O solo rola em faixas e pedras, sem os objetos de superfície
  do original (bases terrestres, torres) para bombardear; a
  base inimiga é um quadrante mais duro, não uma estrutura na
  superfície.
- Sem música de fundo nem os sons do original; os efeitos são
  originais e simples. O desenho do mapa leva um instante
  (menos de um segundo) ao entrar nele.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: escala mais suave dos inimigos,
  objetos de superfície, planetas sob ataque com prazo no mapa
  e ajuste fino de velocidade/dificuldade depois do primeiro
  teste real.

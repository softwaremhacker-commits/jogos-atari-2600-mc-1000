# Enduro MC-1000

Porte homebrew inspirado na clássica corrida de resistência em
primeira pessoa (Enduro, Atari 2600), recriado do zero em C e
assembly para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Reaproveita o motor dos portes
Freeway e H.E.R.O. MC-1000: leitura direta da matriz pelo AY,
IRQ própria, modo de jogo inicializado e desenho sem apagar a
tela (a faixa da pista é reescrita no lugar, já com as cores
finais, por rotina assembly; céu, montanhas e painel só são
redesenhados quando mudam).

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). A paleta troca com a fase
  do dia pela porta `0x80`: `0x98` = CSS=0 (verde, amarelo, azul,
  vermelho) no dia e na noite; `0x9A` = CSS=1 (buff, ciano,
  magenta, laranja) no entardecer, na neve e na neblina.
- Dia: céu e asfalto azuis, montanhas e acostamento verdes,
  faixa central amarela, bordas vermelho/amarelo alternando com
  o movimento. Entardecer: céu laranja, montanhas e asfalto
  magenta, faixa buff. Noite: tudo azul escuro, lua e estrelas,
  e a pista longe some além do alcance do farol (só as lanternas
  dos adversários aparecem). Neve: céu e acostamento buff, pista
  de gelo ciano/buff em xadrez. Neblina: a pista longe some no
  branco. Tons intermediários vêm de padrão xadrez de duas cores.
- A pista é desenhada em meia resolução vertical (45 linhas
  lógicas duplicadas) e os carros são escalados pela distância,
  do mais longe para o mais perto, com o carro do jogador por
  último. O ritmo medido no smoke test é de cerca de **9 quadros
  por segundo**, com o passo do jogo compensado pelo tempo real
  (`dt` pelos ticks), então a velocidade da corrida não depende
  da taxa de quadros.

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
  `MC_SCOREA` (carros restantes para a cota) e `MC_SCOREB`
  (dia atual).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Regras reproduzidas, adaptadas aos limites do MC-1000:

- Corrida atrás do carro, pista com curvas em perspectiva e
  montanhas deslocando com a curva. A curva empurra o carro
  para fora (força centrífuga): é preciso contra-virar.
- **Cota de ultrapassagens por dia**: dia 1 pede 25 carros,
  +10 por dia até 65. (No original a cota é 200/300 e o dia é
  bem mais longo; aqui o ciclo inteiro dura cerca de 2 minutos,
  com ~26 segundos por fase.) Cumprida a cota, o aviso
  "COTA CUMPRIDA!" aparece e é só sobreviver até amanhecer para
  virar o dia seguinte com cota maior. **Sem cumprir a cota ao
  amanhecer, fim de jogo**, com dia alcançado, total de carros
  ultrapassados e quilômetros rodados.
- **Ciclo do dia**: dia → tarde (entardecer) → noite → neve →
  neblina → amanhecer. Noite e neblina encurtam a visibilidade
  (na noite só farol e lanternas; na neblina os carros aparecem
  tarde); neve reduz a aderência da direção, da aceleração e do
  freio. O nome da fase aparece no topo e em aviso central.
- **Batida** em adversário derruba a velocidade para ~35 km/h,
  balança o carro e não conta a ultrapassagem. Sair da pista
  segura o carro em ~85 km/h com trepidação no som.
- Painel inferior com **velocímetro** (km/h, máxima ~210),
  **odômetro** em km com uma casa decimal e **carros restantes**
  para a cota; faixa superior com dia, fase e cota.
- Som AY original: motor cuja altura sobe com a velocidade,
  sopro na ultrapassagem, ruído na batida e no acostamento,
  fanfarra curta na cota/dia novo e notas descendo no fim.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Direção | `O`/`P` (ou `Y`/`1`) | esquerda/direita |
| Acelerar | `Q` (ou `I`) | cima ou fogo |
| Frear | `A` | baixo |
| Título: começar / fim de jogo: voltar | `M` ou espaço | botão de fogo (ou `9`) |

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: no driver
do MC-1000 o joystick 1 só entra na matriz do teclado com essa
opção ligada, e nenhum código do jogo consegue ligá-la de dentro.
O teclado virtual funciona independentemente dela. Não misture os
modos no meio da corrida.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`enduro-mc1000.wav`** (fita cassete em áudio,
cerca de 2 minutos de carregamento).

1. Copie `enduro-mc1000.wav` para a pasta **`MAME4droid/roms`** do
   celular, ao lado do `mc1000.zip` (confira se o nome ficou
   exatamente `enduro-mc1000.wav`, sem sufixo `(1)`). O arquivo na
   pasta não monta a fita sozinho.
2. Abra o MAME4droid e inicie o **MC-1000 vazio** (`[Inicia vazio]`),
   até aparecer a tela verde do BASIC com o prompt `OK`.
3. Abra o menu do MAME a partir da máquina rodando (**START+COIN**
   juntos) e vá em **File Manager → Cassette** (Gerenciador de
   Arquivos). Selecione `enduro-mc1000.wav`.
4. **Tape Control → Rewind** para rebobinar a fita.
5. De volta ao BASIC, digite **`TLOAD`** e aperte Enter. A tela
   fica parada enquanto a máquina escuta a fita — é esperado.
6. Menu do MAME → **Tape Control → Play**. Aguarde o carregamento.
7. O jogo inicia sozinho na tela de título. Comece com **`M`**
   (teclado: `O`/`P` direção, `Q` acelera, `A` freia) ou com o
   **fogo do joystick** (direção nas setas, cima/fogo acelera,
   baixo freia).

### Se não carregar

- **Versão alternativa (BASIC):** use `enduro-mc1000-basic.wav`,
  monte a fita do mesmo jeito, rebobine, digite **`LOAD`**, dê
  Play e, quando voltar o prompt `OK`, digite **`RUN`**.
- Confira se a fita foi rebobinada antes de tentar de novo, e se o
  Play foi acionado depois do `TLOAD`/`LOAD`.

Os arquivos `.cas` são o mesmo programa no formato de fita usado
por outros emuladores do MC-1000; no MAME, use o `.wav`.

## Arquivos

- `src/enduro.c` — código-fonte completo e original (C + assembly
  da pista, dos carros e dos preenchimentos).
- `enduro.bin` / `enduro.cas` / `enduro.wav` — versão principal
  (modo de jogo/TLOAD, origem `0x0100`, 14.678 bytes; BSS termina
  em `0x3A56`, cabe nos 16 KB com folga de pilha).
- `enduro-basic.bin` / `.cas` / `.wav` — versão alternativa para
  `LOAD` + `RUN` (14.431 bytes; BSS termina em `0x3C34`).
- `enduro.map` / `enduro-basic.map` — mapas de símbolos do build
  (o smoke test lê as variáveis do jogo por eles).
- `build.sh` — recompila as duas versões com o z88dk.
- `tests/smoke_z80.py` — teste de fumaça em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Requer o z88dk com o alvo `+mc1000` (o script usa o z88dk local do
projeto do Freeway, `../freeway-mc1000/tools/z88dk`, se existir,
senão o `zcc` do PATH). Comandos equivalentes:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o enduro src/enduro.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o enduro-basic src/enduro.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e fim da BSS
  conferidos contra os 16 KB de RAM.
- Smoke test em emulador Z80 genérico (sem BIOS), com a matriz do
  AY simulada impondo a direção do registrador 7 (começando de
  propósito com a direção errada): **31 verificações** — vídeo CG6
  CSS=0, reg7 correto já no título e reescrito nas varreduras,
  linhas Y0/Y1/Y4/Y5/Y7 varridas, variáveis do modo de jogo
  inicializadas, vetor IM1 na IRQ própria, título desenhado, `M`
  começando no modo teclado (dia 1, cota 25), `Q` acelerando sem
  cancelar, ritmo de quadros dirigindo (~9 fps), `P`/`O` dirigindo
  para os dois lados, `A` freando, ultrapassagem contando na cota,
  odômetro andando, fases avançando dia→tarde→noite→neve→neblina
  com a troca de CSS certa em cada uma, cota cumprida virando dia 2
  com cota 35, sem cota ao amanhecer dando fim de jogo e retorno ao
  título, batida derrubando a velocidade, e fogo começando no modo
  joystick com cima acelerando, direita dirigindo e baixo (bit Q)
  freando. As imagens em `preview.png` e `preview-title.png`
  saíram desse teste.
- **Não provado pelo smoke test:** carregamento da fita (TLOAD e
  LOAD/RUN), cores exatas das duas paletas, ritmo e sensação de
  direção, e leitura de teclado/joystick no MAME4droid do Marcelo
  (incluindo se a opção "JOYSTICK A (P1) keyboard mapping" está
  ligada). Se algo parecer errado na tela, uma foto ajuda a
  diagnosticar.

## Limitações declaradas

- 1 jogador (o original também é para 1 jogador).
- Cota e duração do dia reduzidas (25 carros e ~2 minutos por
  ciclo, contra 200/300 e dia bem mais longo no original), para a
  corrida caber no ritmo do MC-1000.
- Cerca de 9 quadros por segundo, com a pista em meia resolução
  vertical e bordas em granularidade de byte (4 px) perto do
  horizonte; o passo do jogo é compensado pelo tempo real.
- Adversários não mudam de faixa nem desviam; carro que foge na
  frente é substituído por outro longe, sem contar na cota.
- O WAV usa a opção `--fast` do z88dk (pensada para emulador);
  para um MC-1000 real, gerar sem `--fast`.

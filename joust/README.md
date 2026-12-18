# JOUST MC-1000

Conversão homebrew inspirada no clássico da justa em avestruz
voador (Joust, Atari 2600, nº 32 do catálogo Top 100), recriada
do zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais — nenhum código ou gráfico
do cartucho original foi copiado. Conjunto **MC 1000 Software**,
pedido de Marcelo Coelho Silva.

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
  2 cores): a arena é de tela única e o que decide a leitura do
  jogo é a cor — jogador, as três classes de inimigos,
  plataformas, ovos e lava precisam se distinguir de relance
  para o jogador julgar altura e perigo numa fração de segundo.
  O RG6 daria o dobro de resolução horizontal que a cena não
  pede e tiraria justamente essa leitura por cor (todas as
  classes ficariam iguais). **CSS=0** (verde, amarelo, azul,
  vermelho) foi escolhido deliberadamente: azul é o céu,
  vermelho é a lava, verde/amarelo são as plataformas e os
  cavaleiros se separam pelas combinações amarelo/verde
  (jogador), verde/amarelo, vermelho/amarelo e
  vermelho/verde (classes 1–3). O CSS=1 (buff, ciano, magenta,
  laranja) foi descartado: o céu ficaria ciano e a lava
  laranja, sem o contraste azul/vermelho que separa céu e
  perigo.
- A arena é desenhada uma vez por onda; dentro dela, só as
  entidades que mudam de posição/quadro são apagadas e
  redesenhadas, com **save-under** (os bytes da VRAM sob cada
  sprite são guardados antes de desenhar e restaurados ao
  apagar) — nada de apagar a tela toda a cada quadro.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100, pois aqui o placar passa
  de 255 dezenas).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- Você é o cavaleiro de **amarelo/verde** montado no avestruz
  voador. **Bater as asas é apertar o fogo repetidamente**:
  cada batida dá impulso para cima; sem bater, a gravidade
  puxa para baixo. Esquerda/direita acelera no ar e corre nas
  plataformas; pousar nas plataformas é seguro.
- **A justa**: na colisão com um inimigo, **quem estiver mais
  alto vence** (a lança mais alta). Empate de altura ricocheteia
  os dois. Perder a justa custa uma vida; renasce na plataforma
  do meio, piscando invulnerável por alguns segundos.
- Quem perde a justa **vira ovo**: o ovo cai, **quica nas
  plataformas** e para. **Recolha o ovo** (250 pontos, em cadeia
  até 1000) antes que ele choque — em cerca de 10 segundos ele
  **choca num cavaleiro de classe mais forte** e volta à luta.
  Ovo que cai na lava se perde.
- **Três classes de inimigos**, cada vez mais rápidas e
  agressivas na busca da sua altura: verde/amarelo (**500**),
  vermelho/amarelo (**750**) e vermelho/verde (**1500**).
  Eles nascem materializando nas plataformas (piscando, sem
  justa nesse instante) e perseguem você pelo caminho mais
  curto, inclusive atravessando as bordas.
- **Plataformas sobre a lava**: seis plataformas, com a ilha
  central embaixo. Cair na lava perde vida — e voar baixo sobre
  a lava, dos lados da ilha, faz a **mão da lava** subir e
  agarrar você; suba rápido para ela recuar.
- **Wrap lateral**: sair por um lado da tela entra pelo outro,
  para você, inimigos e ovos.
- **Ondas crescentes**: a onda 1 tem 4 inimigos da classe 1;
  cada onda soma um (até 9) e mistura classes mais fortes.
  Limpar a onda (sem inimigos nem ovos) dá **1000 pontos** e
  avança. No máximo 4 inimigos e 4 ovos em cena por vez.
- **Pterodátilo ocasional**: cruza a tela perseguindo a sua
  altura, gritando. Vencê-lo estando mais alto vale **1000**;
  estar mais baixo que ele custa uma vida.
- **3 vidas**, vida extra a cada **20000 pontos**, recorde
  guardado enquanto o programa estiver ligado; telas de título
  e fim de jogo. Som AY original: batida de asa, justa, ovo,
  eclosão, morte, onda, grito do pterodátilo e mão/lava.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Bater as asas | `M` ou espaço, **repetidamente** (ou `Q`/`I`) | botão de fogo, **repetidamente** (ou cima/`I`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
bate as asas; no modo joystick, o mesmo ponto elétrico é o
"baixo" (sem função neste jogo).

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`joust.wav`** (fita em áudio; o jogo tem
quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `joust.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `joust.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `joust-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/joust.c` — código-fonte completo e original (~1625
  linhas, com o motor reaproveitado dos portes anteriores).
- `joust.bin` / `joust.cas` / `joust.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 15.983 bytes; BSS termina em
  `0x3F6F`, folga de 145 bytes até `0x3FFF` nos 16 KB da
  máquina base).
- `joust-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.736 bytes).
- `joust.map` / `joust-basic.map` — símbolos do build (o smoke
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o joust src/joust.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o joust-basic src/joust.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **28/28 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado com 3 vidas/onda 1,
  arena desenhada, inimigos da classe 1 nascendo, `P` correndo,
  `M` repetido batendo as asas e subindo, wrap lateral, justa
  vencida mais alto virando ovo, placar espelhado em
  `MC_SCOREA`, recolher o ovo pontuando, ovo chocando em classe
  mais forte, justa perdida mais baixo custando vida, mão da
  lava agarrando quem voa baixo, fogo começando no modo
  joystick com direita e asas funcionando, pterodátilo
  aparecendo e onda limpa avançando com classe mais forte.
  `preview.png` e `preview-title.png` saíram daí (a prévia do
  jogo guarda o melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Um jogador**; sem o modo cooperativo/competitivo de dois
  jogadores do original e sem as ondas especiais (sobrevivência,
  ovos em massa, duelo) — as ondas são sempre de justa, com
  composição crescente por regra.
- No máximo **4 inimigos e 4 ovos em cena** ao mesmo tempo
  (a onda pode ter até 9 no total, entrando aos poucos).
- O pterodátilo é vencido pela **altura** (mais alto vence),
  sem a exigência de acertar a boca aberta com a lança.
- A mão da lava só ameaça dos **lados da ilha central**, onde a
  lava está exposta; sobre a ilha ela não sobe.
- Inimigos não colidem entre si (atravessam um ao outro); a
  justa é só contra o jogador.
- Quando dois sprites se sobrepõem, o save-under pode deixar
  fragmentos por um quadro até o próximo redesenho — efeito
  visual passageiro, sem impacto na mecânica.
- Sem a música/ambiente do original; os efeitos são originais
  e simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: segundo jogador, ondas especiais e
  ajuste fino de velocidade/impulso das asas depois do primeiro
  teste real.

# KABOOM! MC-1000

Conversão homebrew inspirada no clássico do bombardeiro maluco
(Kaboom!, Atari 2600), recriada do zero em C para o **CCE MC-1000**
(z88dk, alvo `+mc1000`). Código, desenhos e sons são originais —
nenhum código ou gráfico do cartucho original foi copiado.
Nº 11 do catálogo Top 100 do conjunto **MC 1000 Software**, pedido
de Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!, Missile Command): modo de jogo do MC-1000,
IRQ própria de 368 Hz só contando ticks, leitura direta da matriz
pelo AY-3-8910 (reescrevendo o registrador de direção a cada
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
  2 cores): a cena é de objetos grandes e precisa de cor para se
  ler de relance — bombardeiro, bombas e baldes têm de se
  distinguir na hora. Não há trajetórias finas nem mira que peçam
  os 256 pixels horizontais; com balde de 20 pixels e movimento
  em ponto fixo compensado por dt, 128 colunas bastam para o
  vai-e-vem. **CSS=0** (verde, amarelo, azul, vermelho) foi
  escolhido deliberadamente: azul é o fundo/céu, vermelho são o
  casaco do bombardeiro e as bombas, amarelo são o rosto, os
  baldes e o placar, verde é a água, a plataforma e o chão. O
  CSS=1 (buff, ciano, magenta, laranja) foi descartado: não há
  vermelho para as bombas nem azul de fundo.
- O cenário (plataforma, paredes laterais e chão) é desenhado uma
  vez; a cada quadro só os retângulos das entidades que mudaram
  (bombardeiro, bombas, pilha de baldes e respingo) são apagados
  com a cor do fundo e redesenhados — nada de apagar a tela toda
  a cada quadro.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/10 e recorde/10, pois aqui o
  placar passa de 255).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- O **bombardeiro corre de um lado a outro** na plataforma do
  topo (alvos aleatórios, virando no caminho) soltando bombas
  **em sequência cada vez mais rápida**: a cada fase a queda
  acelera, o intervalo entre bombas diminui e o bombardeiro
  corre mais depressa.
- O jogador move a **pilha de baldes de água** (começa com **3**)
  para aparar as bombas na borda do balde do topo. Cada fase tem
  uma cota de bombas (8 + 2×fase, no máximo 40); o HUD mostra
  pontos, recorde, fase, baldes e quantas bombas restam na fase.
- **Pontos por bomba aparada crescem com a velocidade**: 10×fase
  (10 na fase 1, 20 na fase 2, e assim por diante). **Balde
  extra a cada 1000 pontos** (pilha de no máximo 6).
- **Bomba que explode no chão faz a sequência inteira explodir**
  (uma bomba por vez, da mais baixa para a mais alta) e **custa
  um balde**; a fase recomeça com a cota cheia. **Fim de jogo**
  quando acabam os baldes. Recorde guardado enquanto o programa
  estiver ligado; telas de título, fase completa e fim de jogo.
- Som AY original: respingo ao aparar (o tom sobe conforme a
  sequência da fase), clique ao soltar a bomba, explosões em
  cadeia, fanfarra do balde extra, fase completa e fim de jogo.

## Controles

Quem começa o jogo escolhe o modo, porque o joystick 1 é
eletricamente o mesmo ponto de teclas da linha Y1 da matriz
(sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover os baldes | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo joystick,
`O`/`P`/`M`/espaço são ignorados durante o jogo.

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`kaboom.wav`** (fita em áudio).

1. Copie `kaboom.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `kaboom.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `kaboom-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/kaboom.c` — código-fonte completo e original (~1280
  linhas, com o motor reaproveitado dos portes anteriores).
- `kaboom.bin` / `kaboom.cas` / `kaboom.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 10.812 bytes; BSS termina em
  `0x2B3C`, folga de 5.315 bytes até `0x3FFF` nos 16 KB da
  máquina base).
- `kaboom-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (10.565 bytes).
- `kaboom.map` / `kaboom-basic.map` — símbolos do build (o smoke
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o kaboom src/kaboom.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o kaboom-basic src/kaboom.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **24/24 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (fase 1, 3 baldes),
  `P`/`O` movendo os baldes, bombardeiro correndo e soltando
  bombas em sequência, aparar pontuando 10×fase com placar
  espelhado, bomba no chão explodindo a sequência e custando um
  balde, balde extra aos 1000 pontos, cota completa avançando
  para a fase 2, fogo começando no modo joystick com
  esquerda/direita funcionando e `P` ignorado, e fim de jogo ao
  perder o último balde. `preview.png` e `preview-title.png`
  saíram daí (a prévia do jogo guarda o melhor quadro de uma
  janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Sem paddle analógico**: no original os baldes seguem o
  paddle; aqui o movimento é digital (teclado/joystick) com
  velocidade fixa por fase, então o ajuste fino é diferente.
- Ao perder um balde, a **fase recomeça com a cota cheia**
  (pontos mantidos); a velocidade não volta à da fase anterior.
- A pilha tem **no máximo 6 baldes**; balde extra além disso é
  perdido (o próximo marco de 1000 pontos continua valendo).
- As velocidades (queda, intervalo, bombardeiro) param de
  crescer na fase 12; a fase continua contando até 99 e os
  pontos por bomba seguem 10×fase.
- As bombas são **vermelhas com faixa amarela**: no CG6/CSS=0
  não há preto para a bomba clássica.
- A aparada é generosa: vale encostar no balde do topo, não só
  cruzar a borda exatamente por cima.
- Um jogador só, sem as variações de dificuldade do cartucho.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidades depois do
  primeiro teste real e, se ele pedir, um modo de 2 jogadores
  alternando.

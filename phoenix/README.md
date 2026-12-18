# PHOENIX MC-1000

Conversão homebrew inspirada no clássico de tiros contra
pássaros e a nave-mãe alienígena (Phoenix, Atari 2600, nº 18 do
catálogo Top 100), recriada do zero em C para o **CCE MC-1000**
(z88dk, alvo `+mc1000`). Código, desenhos e sons são originais —
nenhum código ou gráfico do cartucho original foi copiado.
Conjunto **MC 1000 Software**, pedido de Marcelo Coelho Silva em
2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall): modo de jogo do MC-1000, IRQ própria de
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
  2 cores): nave, pássaros, asas, blocos do escudo rotativo e
  nave-mãe precisam se distinguir pela cor num relance, e os
  tiros são verticais — 128 px de largura bastam para sprites
  de 12–24 px. **CSS=0** (verde, amarelo, azul, vermelho) foi
  escolhido deliberadamente: azul é o espaço, amarelo é a nave,
  os blocos e o alien, vermelho e verde são os pássaros e a
  nave-mãe. O CSS=1 (buff, ciano, magenta, laranja) foi
  descartado: o espaço ficaria magenta e não haveria azul.
- **Desenho incremental:** o fundo (espaço, estrelas, chão) é
  desenhado uma vez por fase; a cada quadro só as caixas das
  entidades são apagadas e redesenhadas. A nave-mãe, que é
  grande, só é apagada/redesenhada quando se move, quando o
  anel gira ou quando um bloco quebra. Nada de apagar a tela
  toda a cada quadro.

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
  `MC_SCOREA` (pontos/10) e `MC_SCOREB` (recorde/10).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- A **nave** fica na base da tela, move-se para os lados, atira
  para cima (até 3 tiros na tela, segurar o fogo atira em
  sequência) e tem um **escudo temporário**: imune por
  **~2,5 s**, com **~5 s de recarga** entre usos (a barra
  ESCUDO do HUD mostra pronto/ativo/recarregando). Com o escudo
  levantado a nave **não atira**, mas pode se mover.
- As fases vêm em **ciclo de 3**, e cada ciclo novo é mais
  difícil (bombas mais frequentes, mergulhos mais seguidos,
  anel da nave-mãe girando mais rápido, alien com mais vida):
  1. **Pássaros pequenos:** 8 em formação balançante, soltando
     ovos/bombas; de tempos em tempos um **mergulha** na direção
     da nave e depois volta para a formação. Derrubar os 8
     fecha a fase.
  2. **Pássaros grandes:** 4 em campo, voando com balanço
     lateral e sobe-e-desce. Tiro na **asa arranca a asa**
     (ela **renasce em ~5 s**); sem as duas asas o pássaro
     **cai**; tiro no corpo derruba na hora. Os derrubados são
     repostos até cumprir a cota de **6** da fase.
  3. **Nave-mãe:** desliza no topo com o **alien no centro** de
     um **escudo rotativo de 16 blocos**. É preciso abrir
     caminho quebrando blocos e acertar o alien várias vezes
     (a vida dele cresce a cada ciclo); o casco só bloqueia o
     tiro. Destruir a nave-mãe fecha o ciclo e recomeça na
     fase 1, mais difícil.
- **Pontos:** pássaro pequeno **20** (mergulhando, **40**),
  asa **50**, pássaro grande **100** (corpo ou queda sem asas),
  bloco do escudo **10**, cada acerto no alien **100** e
  **500** ao destruir a nave-mãe.
- **3 vidas**, renascimento com alguns segundos de
  invulnerabilidade piscando e **vida extra a cada 5.000
  pontos**. Recorde guardado enquanto o programa estiver
  ligado; telas de título e fim de jogo.
- Som AY original: tiro, pássaro derrubado, asa arrancada,
  explosão, escudo, morte, bloco quebrado, acerto no alien e
  fanfarra de fase/vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover a nave | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Atirar | `M` ou espaço | botão de fogo (ou `9`) |
| Levantar o escudo | `A` | baixo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, o
escudo é o `A`; no modo joystick, o mesmo ponto elétrico do
"baixo" é a tecla `Q`.

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`phoenix.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `phoenix.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `phoenix.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `phoenix-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/phoenix.c` — código-fonte completo e original (~1.560
  linhas, com o motor reaproveitado dos portes anteriores).
- `phoenix.bin` / `phoenix.cas` / `phoenix.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.485 bytes; BSS
  termina em `0x3D7D`, folga de 643 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `phoenix-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.238 bytes; BSS até `0x3F5B`, folga de 164 bytes).
- `phoenix.map` / `phoenix-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o phoenix src/phoenix.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o phoenix-basic src/phoenix.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **33/33 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado na fase 1-1 com 3 vidas
  e 8 pássaros, `O`/`P` movendo a nave, `M` atirando, `A`
  levantando o escudo com bomba na nave sem matar, escudo
  expirando e a recarga impedindo reativar, tiro derrubando
  pássaro pequeno e pontuando, fase 2 com tiro arrancando a asa
  (+50) e a asa renascendo, fase 3 com 16 blocos e alien no
  centro, tiro quebrando bloco do escudo rotativo, sem blocos o
  tiro no alien fechando o ciclo para a fase 2-1, fogo
  começando no modo joystick com esquerda/direita, tiro e
  baixo levantando o escudo, morte sem escudo, fim de jogo na
  última vida e volta ao título. `preview.png` e
  `preview-title.png` saíram daí (a prévia do jogo guarda o
  melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- O ciclo tem **3 fases** (pequenos → grandes → nave-mãe); o
  original alterna pequenos/grandes duas vezes antes da
  nave-mãe. A cota da fase dos grandes é fixa em 6 e o alien
  aguenta 3 + ciclo acertos, sem os valores exatos do original.
- Os desenhos são simples, feitos de retângulos (asas como
  barras); não há os sprites detalhados nem as animações do
  original, e os sons são efeitos originais simples, sem a
  música de abertura.
- Um jogador só, sem chaves de dificuldade; a nave atira até 3
  tiros simultâneos e o escudo impede atirar enquanto ativo.
- As estrelas apagadas pela passagem das entidades só voltam no
  redesenho periódico do fundo (a cada ~8 s); um tiro cruzando
  a nave-mãe pode deixar um buraco breve num bloco até o
  próximo redesenho dela (quando ela se move ou o anel gira).
- O número do ciclo no HUD tem um dígito só (a partir do ciclo
  10 ele mostra só a unidade).
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ciclo de 5 fases como o original e
  ajuste fino de velocidade/dificuldade depois do primeiro
  teste real.

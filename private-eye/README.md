# PRIVATE EYE MC-1000

Conversão homebrew inspirada no clássico do detetive de carro
(Private Eye, Atari 2600), recriada do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e
sons são originais — nenhum código ou gráfico do cartucho
original foi copiado. Conjunto **MC 1000 Software**, pedido de
Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Keystone Kapers): modo de jogo do MC-1000, IRQ
própria de 368 Hz só contando ticks, leitura direta da matriz
pelo AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental sem apagar a tela, temporização compensada por dt
(com o resto acumulado, para a velocidade não depender do
quadro), página de variáveis do modo de jogo reinicializada com
placar espelhado e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): a cidade pede cor para distinguir de relance os
  prédios e suas placas de número, o carro do detetive
  (amarelo), o trânsito (vermelho), o detetive a pé (casaco
  verde, chapéu amarelo), o ladrão (vermelho), os guardas
  (casaco amarelo) e a pista/objeto. A rolagem horizontal usa
  os 128 de largura com deslocamento da VRAM de 4 em 4 pixels.
  No RG6 a rua, os carros e os personagens se confundiriam
  pela forma. Não ficou dúvida entre os modos.
- **CSS=0** (verde, amarelo, azul, vermelho) foi escolhido
  deliberadamente: azul é o céu, o asfalto e a parede dos
  interiores; vermelho e verde são as fachadas; amarelo são
  placas, calçadas, lajes e o carro do detetive. O CSS=1
  (buff, ciano, magenta, laranja) foi descartado: não haveria
  azul para céu/asfalto nem verde para o casaco do detetive.
- A cidade rola deslocando os bytes da VRAM da área da rua
  (abaixo do HUD) e desenhando só a faixa nova de 4 pixels que
  entra na tela; o interior é desenhado uma vez ao entrar.
  Dentro da partida, só as entidades que mudam são apagadas e
  redesenhadas, com **save-under** (os bytes da VRAM sob cada
  sprite são guardados antes de desenhar e restaurados ao
  apagar, na ordem inversa do desenho) — nada de apagar a
  tela toda a cada quadro.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100 e recorde/100, pois o
  placar passa de 255 dezenas).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio
  do quadro. A IRQ de 368 Hz é própria (só conta ticks) e
  entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Cidade com rolagem horizontal**: uma avenida de 8 prédios
  numerados (N 12, 24, 36, 48, 60, 72, 84 e 96, com placa do
  número sobre cada porta), trânsito na mesma faixa e o carro
  do detetive acelerando, freando e parando diante das portas.
  O HUD mostra pontos, caso, tempo e o objetivo do momento
  (ex.: `VA AO N 24 PISTA`); uma **seta amarela piscante**
  marca a porta-alvo quando ela está na tela.
- **6 casos em sequência**, cada um em 3 passos: **pegar a
  pista** num endereço, **recuperar o objeto roubado** em
  outro e **prender o ladrão** num terceiro:
  1. COLAR — pista N 24, objeto N 60, ladrão N 84 (2:30)
  2. QUADRO — pista N 36, objeto N 72, ladrão N 12 (2:30)
  3. JOIA — pista N 48, objeto N 84, ladrão N 24 (2:20)
  4. MAPA — pista N 72, objeto N 12, ladrão N 48 (2:20)
  5. CHAVE — pista N 84, objeto N 36, ladrão N 96 (2:10)
  6. DISCO — pista N 96, objeto N 48, ladrão N 72 (2:10)

  Depois do caso 6, os casos **repetem mais difíceis**: 10 s a
  menos por volta (mínimo de 1:30), ladrão mais rápido e 2
  guardas por prédio. O placar acumula entre os casos; recorde
  guardado enquanto o programa estiver ligado.
- **Dentro dos prédios**: 4 andares ligados por escadas
  (alternando o lado a cada andar). A pista e o objeto ficam
  num andar que muda conforme o caso e o prédio; **guardas**
  patrulham os andares e encostar num deles derruba o
  detetive por cerca de 1 s e **custa 3 segundos**. No passo
  final, o **ladrão foge do detetive pelo andar** e encostar
  nele **prende**: 1000 pontos mais **bônus de 10 pontos por
  segundo restante**. Pista vale **200** e objeto **500**
  pontos. Dá para entrar em prédio errado (o HUD avisa), mas
  lá não há pista, objeto nem ladrão — é só sair.
- **Relógio do caso** correndo na rua e dentro dos prédios
  (vermelho e com bip nos últimos 15 s). Bater no trânsito
  para o carro e **custa 3 segundos**. Se o relógio zerar, fim
  de jogo.
- Som AY original: pulo, pista/objeto recolhido, batida e
  tombo com ruído, buzina/aviso, fanfarra da prisão e fim de
  jogo.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Dirigir esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Frear | `A` | baixo |
| Entrar no prédio (parado na porta) | `Q` ou `M`/espaço | cima ou botão de fogo |
| Andar dentro do prédio | `O` / `P` | esquerda/direita |
| Escada subir/descer | `Q` / `A` sobre a escada | cima/baixo sobre a escada |
| Pular dentro do prédio | `M`/espaço (ou `Q` fora da escada) | botão de fogo (ou cima fora da escada) |
| Sair do prédio (porta do térreo) | `A` | baixo |
| Título/banner/fim: começar/avançar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe/entrar; no modo joystick, o mesmo ponto elétrico é o
"baixo" (freio/sair).

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`private-eye.wav`** (fita em áudio; o jogo
tem cerca de 15,5 KB, então o carregamento leva alguns minutos).

1. Copie `private-eye.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione `private-eye.wav`.
   (Só estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick), segurando um instante.

### Se não carregar

- **Versão alternativa (BASIC):** `private-eye-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play
  e, no prompt `OK`, digite **`RUN`**. Rebobine antes de
  qualquer nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para um MC-1000 real, recompilar sem esse flag.

## Arquivos

- `src/private-eye.c` — código-fonte completo e original
  (~1.760 linhas, com o motor reaproveitado dos portes
  anteriores).
- `private-eye.bin` / `private-eye.cas` / `private-eye.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.552
  bytes; BSS termina em `0x3DC0`, folga de 575 bytes até
  `0x3FFF` nos 16 KB da máquina base).
- `private-eye-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.305 bytes; BSS até `0x3F9E`, folga de 97 bytes —
  **também cabe nos 16 KB**, mas apertada).
- `private-eye.map` / `private-eye-basic.map` — símbolos do
  build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico
  (precisa do pacote Python `z80` e do Pillow para as prévias).
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o private-eye src/private-eye.c
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o private-eye-basic src/private-eye.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e BSS
  conferidos contra os 16 KB da máquina base (as duas cabem).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **30/30 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1
  próprio, título desenhado, `M` começando no modo teclado
  (caso 1, pista no N 24, relógio de 2:30), `P` acelerando com
  a cidade rolando (câmera acompanha), `A` freando até parar,
  `Q` parado na porta entrando no prédio-alvo, andar e pular
  dentro, pegar a pista (200 pts, objetivo avança para o
  objeto no N 60), sair pela porta do térreo, relógio contando
  para baixo, prisão do ladrão com bônus avançando para o
  caso 2, batida no trânsito custando 3 s, guarda derrubando e
  custando 3 s, relógio zerado encerrando a partida, fogo
  começando no modo joystick com direita acelerando, baixo
  (bit Q) freando e cima entrando no prédio.
  `preview.png` e `preview-title.png` saíram daí (melhor
  quadro de uma janela curta) e foram conferidos visualmente;
  o interior também foi capturado e conferido à parte.
- **Não provado pelo smoke test:** carregamento da fita,
  cores exatas, ritmo/velocidade e leitura de teclado/joystick
  de tela no MAME4droid de verdade — é o teste do Marcelo. Se
  algo parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- São **6 casos** (depois repetem mais difíceis), todos no
  mesmo molde pista → objeto → prisão; não há entrega do
  objeto ao cliente, depoimentos nem casos com regras
  diferentes entre si — mudam endereços, objeto, tempo e a
  posição da pista/objeto/ladrão/guardas dentro dos prédios.
- A avenida é de **mão única** e o trânsito anda na mesma
  faixa do detetive; não há faixa contrária, pedestres,
  cruzamentos nem perseguição de carro ao ladrão — a
  perseguição final é a pé, dentro do prédio.
- O ladrão foge **no andar em que está** e não usa as escadas;
  encurralado na parede, ele vira e o detetive (um pouco mais
  rápido) encosta e prende. Os guardas patrulham um andar
  fixo cada um (1 por prédio nos casos 1–2, 2 do caso 3 em
  diante e nas voltas seguintes).
- O interior de todos os prédios tem a mesma estrutura de
  4 andares e escadas; o que muda é o andar/posição da pista,
  do objeto, do ladrão e dos guardas.
- A seta do objetivo só aparece quando a porta-alvo está na
  tela; fora dela, o rumo é pelo HUD (endereço) e pelas placas
  dos prédios.
- Sem a música/efeitos do original; os sons são originais e
  simples. Um jogador só.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: casos com regras variadas
  (entrega ao cliente, perseguição de carro) e ajuste fino de
  velocidades/tempos depois do primeiro teste real.

# KEYSTONE KAPERS MC-1000

Conversão homebrew inspirada no clássico da perseguição na loja
de departamentos (Keystone Kapers, Atari 2600, nº 16 do catálogo
Top 100), recriada do zero em C para o **CCE MC-1000** (z88dk,
alvo `+mc1000`). Código, desenhos e sons são originais — nenhum
código ou gráfico do cartucho original foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva em
2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo
AY-3-8910 (reescrevendo o registrador de direção a cada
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
  2 cores): a loja pede cor para distinguir de relance o
  policial (farda verde, quepe azul), o ladrão (vermelho, com o
  saco verde), os carrinhos, bolas e aviões (amarelo/vermelho)
  e os pisos dos andares. Os 4 andares empilhados usam a altura
  toda dos dois modos, e os 128 de largura bastam para a
  corrida de cada andar. No RG6 a cena viraria branco sobre
  preto e policial, ladrão e obstáculos se confundiriam pela
  forma. Não ficou dúvida entre os modos.
- **CSS=0** (verde, amarelo, azul, vermelho) foi escolhido
  deliberadamente: azul é a parede da loja, amarelo são os
  pisos e o elevador, verde são prateleiras, escadas rolantes e
  a farda, vermelho são o ladrão e os perigos. O CSS=1 (buff,
  ciano, magenta, laranja) foi descartado: não haveria azul
  para a parede nem verde para a farda.
- A loja é desenhada uma vez por fase. Dentro da fase, só as
  entidades que mudam são apagadas e redesenhadas, com
  **save-under** (os bytes da VRAM sob cada sprite são
  guardados antes de desenhar e restaurados ao apagar, na
  ordem inversa do desenho) — nada de apagar a tela toda a
  cada quadro. A cabine do elevador parada nem é apagada nem
  redesenhada.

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

- **Loja de departamentos com 4 andares** (CASA, ROUPAS,
  ELETRO e BRINQUEDOS), ligados por **3 escadas rolantes**
  (alternando o lado a cada andar) e pelo **elevador** no poço
  da direita. O policial começa no térreo, o ladrão no último
  andar.
- **Perseguição com relógio**: o relógio conta para baixo
  (60 s na fase 1, 5 s a menos por fase, mínimo de 35 s). O
  ladrão corre pelo andar, **foge do policial quando estão no
  mesmo andar** e **some na borda**, reaparecendo em outro
  andar, do outro lado. Encostar nele **captura**: 1000 pontos
  mais **bônus de 10 pontos por segundo restante**, e a fase
  seguinte começa com relógio novo. Se o relógio zerar, fim de
  jogo. Recorde guardado enquanto o programa estiver ligado.
- **Obstáculos** atravessam os andares: **carrinhos de
  compras** rolando pelo piso, **bolas quicantes** e **aviões
  de brinquedo** voando na altura da cabeça. Encostar derruba
  o policial por cerca de 1 s e **custa 3 segundos** do
  relógio. Pule os carrinhos e as bolas; para o avião,
  **agache** (baixo) e deixe ele passar por cima — pular na
  frente dele também bate.
- **Objetos valiosos** pelo caminho: 3 por fase (gema **300**,
  relógio **500** pontos), em andares e posições que mudam a
  cada fase. O HUD mostra pontos, tempo (vermelho nos últimos
  10 s, com bip a cada segundo), fase e objetos recolhidos.
- **Fases mais difíceis**: ladrão e obstáculos mais rápidos,
  mais obstáculos simultâneos (3 na fase 1, até 6) e menos
  tempo no relógio.
- **Escada rolante**: sobre ela, cima sobe um andar e baixo
  desce, andando na diagonal da rampa. **Elevador**: corra
  até a porta da direita para entrar quando a cabine estiver
  no andar; dentro, cima/baixo (um toque por andar) move a
  cabine e esquerda sai quando ela alinhar num andar. Se a
  cabine estiver em outro andar, cima/baixo na porta **chama**
  o elevador para o seu andar.
- Som AY original: pulo, objeto recolhido, tombo com ruído,
  fanfarra da captura, aviso dos últimos segundos e fim de
  jogo.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Correr esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Pular | `Q` (ou `I`), `M` ou espaço | cima (ou `I`) ou botão de fogo |
| Escada rolante subir/descer | `Q` / `A` sobre a escada | cima/baixo sobre a escada |
| Agachar (avião passar) | `A` | baixo |
| Elevador: mover/chamar | `Q` / `A` na porta ou dentro | cima/baixo na porta ou dentro |
| Elevador: sair | `O` com a cabine alinhada | esquerda com a cabine alinhada |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Sobre a escada rolante e na porta do elevador, cima/baixo
mandam na escada/cabine em vez de pular/agachar; o fogo pula
em qualquer lugar. Não misture os modos no meio da partida: no
modo teclado, `Q` sobe; no modo joystick, o mesmo ponto
elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`keystone.wav`** (fita em áudio; o jogo
tem cerca de 15 KB, então o carregamento leva alguns minutos).

1. Copie `keystone.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione `keystone.wav`.
   (Só estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título (ela leva ~2,3 s para desenhar), comece
   com **`M`** (teclado) ou com o **fogo do joystick**
   (joystick), segurando um instante.

### Se não carregar

- **Versão alternativa (BASIC):** `keystone-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para um MC-1000 real, recompilar sem esse flag.

## Arquivos

- `src/keystone.c` — código-fonte completo e original
  (~1.650 linhas, com o motor reaproveitado dos portes
  anteriores).
- `keystone.bin` / `keystone.cas` / `keystone.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.481 bytes; BSS
  termina em `0x3D79`, folga de 646 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `keystone-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.234 bytes; BSS até `0x3F57`, folga de 168 bytes).
- `keystone.map` / `keystone-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o keystone src/keystone.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o keystone-basic src/keystone.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e BSS
  conferidos contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **28/28 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1
  próprio, título desenhado, `M` começando no modo teclado
  (fase 1, relógio de 60 s), `P` correndo, `Q` pulando sem
  cancelar e voltando ao piso, escada rolante subindo um
  andar, relógio contando para baixo, entrar no elevador,
  subir um andar na cabine e sair, captura do ladrão com
  bônus avançando para a fase 2, carrinho derrubando e
  custando 3 s, objeto valioso pontuando, relógio zerado
  encerrando a partida, fogo começando no modo joystick com
  direita correndo, cima pulando e baixo (bit Q) agachando.
  `preview.png` e `preview-title.png` saíram daí (melhor
  quadro de uma janela curta).
- **Não provado pelo smoke test:** carregamento da fita,
  cores exatas, ritmo/velocidade e leitura de teclado/joystick
  de tela no MAME4droid de verdade — é o teste do Marcelo. Se
  algo parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- O ladrão só muda de andar sumindo na borda e reaparecendo
  em outro andar; ele não usa escadas rolantes nem elevador
  como no original, e a fuga é uma regra simples (corre para
  longe do policial quando estão no mesmo andar).
- A escada rolante leva o policial na diagonal sem ele poder
  correr contra ela nem descer no meio; no elevador, cada
  toque em cima/baixo pede um andar (segurar não sobe tudo).
- Sem vidas nem tela de "preso" prolongada: o relógio é a
  única forma de perder, e a captura mostra um banner curto
  (fogo pula) antes da fase seguinte.
- A tela de título leva ~2,3 s para desenhar e a troca de
  fase redesenha a loja inteira (custo do desenho em C do
  sdcc); durante a partida o desenho é incremental, a cerca
  de 18 quadros por segundo com a lógica compensada por dt
  para 30 passos por segundo.
- Sem a música/efeitos do original; os sons são originais e
  simples. Um jogador só.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ladrão usando escadas/elevador e
  ajuste fino de velocidades e do tombo depois do primeiro
  teste real.

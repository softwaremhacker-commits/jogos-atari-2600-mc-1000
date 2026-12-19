# WIZARD OF WOR MC-1000

Conversão homebrew inspirada no clássico do labirinto do mago
(Wizard of Wor, Atari 2600, CBS), recriada do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos,
labirintos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Conjunto **MC 1000 Software**,
pedido de Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores do conjunto
(Dark Cavern, Berzerk e anteriores): modo de jogo do MC-1000,
IRQ própria de 368 Hz só contando ticks, leitura direta da
matriz pelo AY-3-8910 (reescrevendo o registrador de direção a
cada varredura), modo de entrada escolhido por quem começa,
desenho incremental sem apagar a tela, temporização compensada
por dt, página de variáveis do modo de jogo reinicializada com
placar espelhado e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): a cor é a leitura do jogo — fundo azul, paredes
  verdes, guerreiro amarelo/verde, burwor vermelho e, no radar,
  cada tipo tem sua cor de ponto (burwor vermelho, garwor
  verde, thorwor vermelho/amarelo piscante, guerreiro amarelo
  maior, Worluk/mago piscando). Em 2 cores os pontos do radar
  e os monstros virariam a mesma tinta e o radar perderia a
  função de distinguir quem é quem; os corredores são largos,
  então a resolução menor não atrapalha. **CSS=0** (verde,
  amarelo, azul, vermelho) foi escolhido deliberadamente por
  dar o fundo mais escuro (azul) e as cores de perigo
  (vermelho/amarelo); o CSS=1 (buff, ciano, magenta, laranja)
  daria fundo magenta ou claro.
- A caverna é desenhada uma vez, na entrada. Dentro dela, só as
  entidades são apagadas e redesenhadas, com **save-under** (os
  bytes da VRAM sob cada sprite são guardados antes de desenhar
  e restaurados ao apagar), e a caixa do radar é limpa e os
  pontos redesenhados — nada de apagar a tela toda a cada
  quadro.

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
  `MC_SCOREA` (pontos/10, saturado em 255).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Labirinto simétrico visto de cima, com radar na parte inferior.
O guerreiro atira nos monstros — o burwor visível e o garwor e
o thorwor invisíveis, que só aparecem no radar — e, limpa a
cota da caverna, enfrenta o Worluk fugindo pelas portas e
depois o mago, que atira e se teleporta.

- **Cavernas simétricas** numa grade 6×4: 4 labirintos
  pré-gerados (espelho no eixo vertical, toda célula
  alcançável, corredor das portas sempre aberto) que giram por
  caverna e espelham na vertical a cada volta — 8 variantes.
  Morrer repete a mesma caverna; as **paredes bloqueiam** (o
  guerreiro e os monstros deslizam nelas), não matam.
- **Portas laterais de teleporte** no meio das bordas esquerda
  e direita (batentes amarelos): sair por uma reaparece na
  porta oposta da mesma caverna — vale para o guerreiro, para
  os monstros e para os tiros dos dois lados. Não há saída
  para a próxima caverna pelas portas: ela vem ao resolver o
  Worluk/mago.
- **Os três monstros**, todos perseguindo o guerreiro e
  atirando quando alinhados (linha, coluna ou diagonal), com
  precisão, cadência, velocidade do tiro e tiros simultâneos
  (1 a 3) crescendo por caverna. Tiro de monstro mata o
  guerreiro, morre na parede e não atinge outros monstros; o
  tiro de um invisível revela de onde ele atirou.
  - **Burwor** (100 pontos, visível, desde a caverna 1):
    velocidade base.
  - **Garwor** (200 pontos, **invisível**, desde a caverna 2):
    120% da base. Só aparece no radar (ponto verde) — e na
    explosão, quando morre.
  - **Thorwor** (500 pontos, **invisível**, desde a caverna 3):
    145% da base, o mais rápido. No radar, ponto
    vermelho/amarelo piscante.
  - Composição por caverna: caverna 1 só burwor; caverna 2
    alterna burwor/garwor; da caverna 3 em diante gira
    burwor/garwor/thorwor, inclusive nas reposições.
- **Cota e reposição**: cada caverna tem uma cota total de
  monstros (6 na caverna 1, +2 por caverna até 22 da 9 em
  diante), com 4 simultâneos nas cavernas 1–2 e 5 da 3 em
  diante; quando um morre e ainda falta cota, um substituto
  nasce longe do guerreiro depois de ~2 s. O HUD mostra
  `RESTAM` (cota que falta), `VIDAS`, `CAV` (caverna), `PTS`
  (placar de 6 dígitos) e `X2` quando a caverna vale dobrado.
- **Radar** na parte inferior mostrando todos: guerreiro
  (ponto amarelo maior), burwor (vermelho), garwor (verde),
  thorwor (vermelho/amarelo piscante) e Worluk/mago (piscando
  amarelo/vermelho). É a única forma de saber onde estão o
  garwor e o thorwor.
- **Worluk**: limpa a cota, ele surge do lado oposto ao
  guerreiro e foge voando sobre as paredes para a porta lateral
  mais perto (alarme sonoro e `WORLUK!` no HUD). Se escapar
  pela porta, a próxima caverna vale pontos normais. Se o
  guerreiro matá-lo (**1000 pontos**), a **próxima caverna vale
  pontos dobrados** — e o mago aparece na hora.
- **O mago (Wizard)**: surge longe do guerreiro, fica parado
  atirando na direção dele e se teleporta para outra célula
  longe a cada ~2,5 s (`WIZARD!` no HUD). Matá-lo vale
  **2500 pontos**, mantém os pontos dobrados da próxima
  caverna e avança. Morrer para o mago perde a vida, repete a
  caverna desde os monstros e perde o bônus dobrado armado.
- **Pontos dobrados** valem para tudo que se mata naquela
  caverna (monstros, Worluk e mago), com `X2` no HUD.
- **Guerreiro move e atira em 4 direções** (como no original;
  sem diagonais): a direção apontada mira e ele pode andar e
  atirar; parado, atira na última direção encarada. Um tiro
  por vez; segurar o fogo atira de novo assim que o tiro
  anterior acaba. Munição infinita.
- **3 vidas**: encostar em monstro/Worluk/mago ou levar tiro
  mata. Renasce na mesma caverna, com a cota de volta e ~1 s de
  invulnerabilidade piscando. Telas de título (com os três
  monstros, o Worluk e o mago em vitrine) e de fim de jogo.
- **Dificuldade crescente** por caverna (fórmulas com teto na
  caverna 9): cota maior, velocidade base de 16 a 40 px/s,
  monstros atirando mais e melhor.
- Som AY original: tiro, explosão, morte, bônus, alarme do
  Worluk e teleporte do mago.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover (4 direções) | `Q` cima, `A` baixo, `O` esquerda, `P` direita | direções do joystick |
| Atirar (andando ou parado) | segurar `M` ou espaço (+ direção p/ mirar) | segurar o botão de fogo (+ direção p/ mirar) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`wizardofwor.wav`** (fita em áudio; o jogo
tem quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `wizardofwor.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `wizardofwor.wav`.
   (Só estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `wizardofwor-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/wizardofwor.c` — código-fonte completo e original
  (~1790 linhas, com o motor reaproveitado dos portes
  anteriores).
- `wizardofwor.bin` / `wizardofwor.cas` / `wizardofwor.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.476 bytes;
  BSS termina em `0x3D74`, folga de 652 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `wizardofwor-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.229 bytes; BSS até `0x3F52`, folga de 174
  bytes — **a reserva também cabe nos 16 KB**).
- `wizardofwor.map` / `wizardofwor-basic.map` — símbolos do
  build (o smoke test lê as variáveis por eles).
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o wizardofwor src/wizardofwor.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o wizardofwor-basic src/wizardofwor.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base (as duas cabem).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **44/44 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (caverna 1, 3 vidas, 4
  monstros vivos de cota 6), labirinto simétrico e conectado
  (conferido por busca no smoke), radar mostrando guerreiro +
  monstros, movimento nas 4 direções, parede bloqueando sem
  matar, tiro, portas laterais teleportando nos dois sentidos,
  tiro matando burwor (+100, placar espelhado) com reposição da
  cota nascendo, caverna 3 com garwor/thorwor invisíveis vivos,
  garwor invisível no labirinto e verde no radar (pixel
  conferido), tiros matando garwor (+200) e thorwor (+500),
  burwor perseguindo e matando ao encostar com renascimento na
  mesma caverna, Worluk surgindo ao limpar a cota e escapando
  para a caverna 2 sem pontos dobrados, matar o Worluk (+1000)
  armando o x2 e chamando o mago, mago se teleportando e
  atirando, matar o mago (+2500) avançando para a caverna
  dobrada com burwor valendo 200, fogo começando no modo
  joystick com direita/baixo/tiro e fim de jogo ao perder a
  última vida. `preview.png` e `preview-title.png` saíram daí
  e foram conferidos visualmente (guerreiro, burwor visível,
  invisíveis só como pontos do radar, vitrine do título).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Um jogador só** (sem o segundo guerreiro simultâneo do
  original), sem chaves de dificuldade/variações, sem vida
  extra e sem recorde exibido — não couberam nos 16 KB junto
  com o resto.
- **No máximo 5 monstros simultâneos** e 3 tiros inimigos por
  vez; os labirintos são 8 variantes pré-geradas numa grade
  6×4 de corredores largos, não os desenhos do cartucho.
- O **Worluk voa sobre as paredes** em linha para a porta mais
  perto (não navega pelos corredores), e o **mago fica parado**
  entre teleportes (não anda pelo labirinto).
- A perseguição é simples (direção ao guerreiro com deslize nas
  paredes): monstros podem se sobrepor e, vez ou outra, ficar
  presos num canto de parede até o guerreiro se mover. Monstro
  atira quando alinhado mesmo com parede no meio (o tiro morre
  na parede) — dá para provocá-lo de trás da parede, e o tiro
  denuncia a posição do invisível.
- Garwor/thorwor são **totalmente invisíveis** no labirinto
  (sem aparições breves): só o radar e a explosão ao morrer os
  mostram.
- Sprites de um quadro só, sem ciclo de pernas/asas desenhado
  (a animação é o piscar do radar, da invulnerabilidade e das
  explosões).
- O placar **satura em 65535** (limite de 16 bits), exibido
  como `065535`.
- O quadro é pesado (muitas entidades + radar): a velocidade é
  mantida por compensação de dt, mas a taxa de quadros fica bem
  abaixo dos 30 fps nominais, e desenhar o título/caverna leva
  um instante. Ajuste fino de ritmo depois do primeiro teste
  real.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: segundo jogador, aparições breves
  dos invisíveis ao atirar e ajuste de velocidade dos monstros
  depois do teste no aparelho.

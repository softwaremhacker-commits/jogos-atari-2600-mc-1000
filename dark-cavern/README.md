# DARK CAVERN MC-1000

Conversão homebrew inspirada no clássico da caverna escura
(Dark Cavern, Atari 2600, M Network), recriada do zero em C
para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos, labirintos e sons são originais — nenhum código ou
gráfico do cartucho original foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva em
2026-12-18.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores do conjunto
(Berzerk e anteriores): modo de jogo do MC-1000, IRQ própria de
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
  2 cores): na caverna escura a cor é a leitura do jogo — fundo
  azul escuro com cascalho, paredes de pedra verdes, caçador
  amarelo/verde, aranha vermelha, morcego verde, bolha amarela,
  robô vermelho/amarelo e a caixa de recarga verde/amarela
  piscando. Em 2 cores paredes, monstros, caçador e recarga
  virariam a mesma tinta e o labirinto perderia a leitura. A
  resolução menor não atrapalha: os corredores são largos.
  **CSS=0** (verde, amarelo, azul, vermelho) foi escolhido
  deliberadamente por dar o fundo mais escuro (azul) e as cores
  de perigo (vermelho/amarelo); o CSS=1 (buff, ciano, magenta,
  laranja) daria fundo magenta ou claro.
- A caverna é desenhada uma vez, na entrada. Dentro dela, só as
  entidades são apagadas e redesenhadas, com **save-under** (os
  bytes da VRAM sob cada sprite são guardados antes de desenhar
  e restaurados ao apagar) — nada de apagar a tela toda a cada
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

Labirinto de caverna visto de cima. O caçador atravessa
cavernas geradas, atira nos monstros que o perseguem e sai
pelas portas das bordas para cavernas novas e mais difíceis —
mas a munição é limitada e precisa ser reposta no caminho.

- **Cavernas geradas** numa grade 6×5 por divisão recursiva
  (cada parede nova nasce com uma passagem, então toda célula
  é alcançável) e depois parte das paredes é removida: 45% na
  caverna 1, caindo até 25% da caverna 9 em diante (caverna
  mais fechada). A semente depende do nível: morrer repete a
  mesma caverna, sair gera outra. As **paredes bloqueiam** (o
  caçador e os monstros deslizam nelas), não matam.
- **Portas** no meio das 4 bordas: sair por uma entra na
  caverna seguinte pela porta oposta. Pode sair a qualquer
  hora; **limpar a cota** de monstros da caverna antes de sair
  paga bônus de 100 + 50 por nível (teto no nível 9).
- **Cota e reposição**: cada caverna tem uma cota total de
  monstros (6 na caverna 1 até 18 da 9 em diante), com 3 a 7
  simultâneos; quando um morre e ainda falta cota, um substituto
  nasce longe do caçador depois de ~2 s. O HUD mostra
  `RESTAM` (cota que falta), `MUN` (munição), `VIDAS`, `CAV`
  (caverna) e `PTS` (placar de 6 dígitos).
- **Os quatro monstros**, todos perseguindo o caçador:
  - **Aranha** (100 pontos, desde a caverna 1): velocidade
    base, avança em arrancadas com pausas curtas.
  - **Morcego** (150 pontos, desde a caverna 1): o mais rápido
    (135% da base), voo errático com balanço lateral.
  - **Bolha** (200 pontos, desde a caverna 2): lenta (65% da
    base), mas aguenta **2 tiros** — o primeiro só fere (som
    de acerto).
  - **Robô** (300 pontos, desde a caverna 3): 90% da base,
    persegue pelo eixo maior primeiro e, **da caverna 4 em
    diante, atira** quando alinhado com o caçador (linha,
    coluna ou diagonal), com precisão, cadência, velocidade do
    tiro e tiros simultâneos (1 a 4) crescendo por nível. Tiro
    de robô mata o caçador, morre na parede e não atinge outros
    monstros.
- **Munição limitada**: começa com 6, cada tiro gasta 1 e o
  máximo é 12. Uma **caixa de recarga** piscante aparece no
  labirinto (longe do caçador); pegar repõe **+6**. Depois de
  pegá-la, a próxima aparece em ~8 s — mas se a munição zerar
  sem recarga na tela, ela vem em ~2 s. Sem munição, o fogo só
  faz o clique seco e o HUD mostra `SEM MUN`. Ao entrar numa
  caverna (ou renascer), a munição é completada até pelo menos
  6. Um tiro por vez; segurar o fogo atira de novo assim que o
  tiro anterior acaba.
- **Caçador atira em 8 direções andando** (não precisa parar):
  a direção apontada mira; parado, atira na última direção
  encarada.
- **3 vidas**: encostar em monstro ou levar tiro de robô mata.
  Renasce na mesma caverna, com a cota de volta e ~1 s de
  invulnerabilidade piscando. Telas de título (com os quatro
  monstros e a recarga em vitrine) e de fim de jogo.
- **Dificuldade crescente** por caverna (tabela até a 9, depois
  repete o nível máximo): mais monstros simultâneos e de cota,
  velocidade base de 17 a 42 px/s, labirinto mais fechado e
  robôs atirando mais e melhor.
- Som AY original: tiro, acerto na bolha, explosão, morte,
  bônus, recarga e clique sem munição.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover (8 direções) | `Q` cima, `A` baixo, `O` esquerda, `P` direita (combinações = diagonais) | direções do joystick (combinações = diagonais) |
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

Arquivo principal: **`darkcavern.wav`** (fita em áudio; o jogo
tem quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `darkcavern.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `darkcavern.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `darkcavern-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/darkcavern.c` — código-fonte completo e original (~1710
  linhas, com o motor reaproveitado dos portes anteriores).
- `darkcavern.bin` / `darkcavern.cas` / `darkcavern.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.515 bytes;
  BSS termina em `0x3D9B`, folga de 613 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `darkcavern-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.268 bytes; BSS até `0x3F79`, folga de 135
  bytes — **a reserva também cabe nos 16 KB**).
- `darkcavern.map` / `darkcavern-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o darkcavern src/darkcavern.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o darkcavern-basic src/darkcavern.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base (as duas cabem).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **40/40 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (caverna 1, 3 vidas,
  munição 6, 3 monstros vivos de cota 6, recarga na tela),
  labirinto gerado com paredes, movimento nas 4 direções e
  diagonal, parede bloqueando sem matar, tiro andando gastando
  munição, sem munição não atira, recarga repondo +6, tiro
  matando aranha (+100, placar espelhado) com reposição da cota
  nascendo, bolha aguentando o 1º tiro e morrendo no 2º (+200),
  aranha perseguindo e matando ao encostar com renascimento na
  mesma caverna, saída pela porta sem limpar (sem bônus) e com
  cota limpa (bônus e avanço), robô sem atirar na caverna 1 e
  atirando na 4, dificuldade maior na caverna 6, fogo começando
  no modo joystick com direita/baixo/tiro gastando munição e
  fim de jogo ao perder a última vida. `preview.png` e
  `preview-title.png` saíram daí e foram conferidos
  visualmente (caçador, os quatro monstros, recarga e HUD).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **No máximo 7 monstros simultâneos** e a grade 6×5 deixa as
  cavernas de corredores mais largos que o labirinto do
  original; o desenho das cavernas é gerado, não o do cartucho.
- Um jogador só, sem chaves de dificuldade/variações, sem vida
  extra e sem recorde exibido — não couberam nos 16 KB junto
  com o resto.
- A perseguição é simples (direção ao caçador com deslize nas
  paredes): monstros podem se sobrepor e, vez ou outra, ficar
  presos num canto de parede até o caçador se mover. O robô
  atira quando alinhado mesmo com parede no meio (o tiro morre
  na parede) — dá para provocá-lo de trás da parede.
- A bolha ferida não muda de desenho; o acerto se percebe pelo
  som e por ela não morrer no primeiro tiro.
- Sprites de um quadro só, com balanço de 1 px para animar
  (sem ciclo de pernas/asas desenhado).
- O quadro é pesado (muitas entidades): a velocidade é mantida
  por compensação de dt, mas a taxa de quadros fica bem abaixo
  dos 30 fps nominais (cerca de 8–9 fps na simulação do smoke
  test), e desenhar o título/caverna leva um instante. Ajuste
  fino de ritmo depois do primeiro teste real.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: bolha ferida com desenho menor,
  vida extra/recorde se sobrar espaço e ajuste de velocidade
  dos monstros depois do teste no aparelho.

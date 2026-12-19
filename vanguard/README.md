# Vanguard MC-1000

Porte homebrew inspirado no clássico da nave que atravessa
túneis de rolagem atirando nas quatro direções (Vanguard,
Atari 2600), recriado do zero em C para o **CCE MC-1000**
(z88dk, alvo `+mc1000`). Código, desenhos e sons são
originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor dos portes
anteriores (Freeway/H.E.R.O./Beamrider MC-1000, que já
funcionaram no aparelho): desenho incremental (sem
piscada), leitura direta da matriz pelo AY-3-8910, IRQ
própria de 368 Hz só contando ticks, temporização
compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** aqui a cor é informação de jogo — parede
  do túnel **amarela** com borda **vermelha** (evitar), zona
  de energia **verde** (entrar), inimigos e Gond
  **vermelhos** (atirar), nave verde/amarela sobre o
  interior **azul**. O RG6/HGR (256×192, 2 cores) daria um
  túnel mais fino, mas zona de energia, inimigo e parede
  virariam o mesmo branco sobre preto, justamente as três
  decisões do jogo. **Custo declarado do CG6:** túnel em
  escadinha e sprites mais grossos que os do RG6.
- **Rolagem incremental acumulada:** a geometria do túnel
  anda 1 px por passo de jogo, mas a VRAM da área de jogo
  desloca **4 px a cada 4 passos** em assembly (1 byte para
  a esquerda nos trechos horizontais/diagonais, 4 linhas
  nos verticais, 2 linhas na diagonal, que tem inclinação
  1/2) e só a faixa nova de 4 px que entra é desenhada.
  Deslocar 1 px por passo em 172 linhas custaria mais que
  o quadro inteiro. Cada entidade apaga só a sua caixa
  anterior, repintando o fundo procedural por segmentos
  (parede/borda/interior/zona) nela — com caminho rápido de
  um retângulo só quando a caixa está toda no interior.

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
  `MC_SCOREA` (pontos/100) e `MC_SCOREB` (recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- Sua nave atravessa **6 trechos de túnel** com rolagem em
  sentidos diferentes, nesta ordem: **horizontal**,
  **vertical para cima**, **diagonal NE**, **horizontal
  estreito**, **vertical para baixo** e **diagonal SE**.
  Cada trecho tem 480 px de percurso (cerca de 18 s); o
  centro do túnel oscila e a parede **mata** — é preciso
  acompanhar a curva. O HUD mostra o tipo do trecho
  (`HORIZ`/`VERT`/`DIAG`).
- **Tiro nas 4 direções:** segurar o fogo e apertar uma
  direção atira naquela direção (a nave para de se mover
  enquanto mira e gira para o lado do tiro); fogo sozinho
  atira para onde a nave aponta, que é a última direção de
  movimento ou de mira. Tiros param na parede.
- **Inimigos** surgem pela borda de entrada do trecho e
  atiram mirado na nave: **drone** (100 pts, segue o eixo
  do túnel), **caçador** (200 pts, 2 acertos, persegue a
  nave) e **mina** (50 pts, só vem com a rolagem).
- **Zonas de energia** verdes atravessam o túnel de tempos
  em tempos: entrar numa delas dá **escudo por cerca de
  9 s** (HUD mostra `ESCUDO`, anel verde ao redor da nave)
  e **+12 de combustível**, uma vez por zona. Com escudo,
  encostar num inimigo o destrói valendo os pontos e tiro
  inimigo não machuca — mas o escudo **não atravessa a
  parede** do túnel.
- **Combustível** drena sem parar (1 a cada ~1,7 s, tanque
  de 99): é o relógio do percurso. Sem combustível, perde
  uma vida e reabastece para 45. **3 vidas**, sem vida
  extra; ao morrer, volta ao mesmo trecho com o progresso
  mantido e invulnerabilidade breve.
- No fim do percurso, a arena do **chefão Gond**: fortaleza
  que oscila na vertical, atira mirado na nave e solta
  drones. Só o **núcleo verde** voltado para a nave recebe
  dano (tiro no casco só faz faísca); são 20 acertos no
  nível 1, com barra de vida sob o HUD. Derrubar vale
  **2.000 pts + 10 por unidade de combustível restante**,
  reabastece +40 e começa o nível seguinte: túnel mais
  estreito, inimigos mais frequentes e Gond mais duro.
- Som AY original: tiro, explosão com ruído, escudo, morte,
  troca de trecho, explosão do Gond e impacto sem dano.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover a nave | `Q`/`A`/`O`/`P` | direções do joystick |
| Atirar p/ onde aponta | `M` ou espaço | botão de fogo |
| Mirar numa direção | segurar `M` + `Q`/`A`/`O`/`P` | segurar fogo + direção |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado,
`Q` sobe a nave; no modo joystick, o mesmo ponto elétrico
é o "baixo" do joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`vanguard.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `vanguard.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `vanguard.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `vanguard-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- Os trechos são **separados**, não uma curva contínua como
  no original: ao trocar de trecho a tela redesenha o fundo
  (pausa de cerca de 0,5 s) e a nave é recentrada no eixo
  do novo túnel. O progresso e o combustível são mantidos.
- A parede anda em **saltos de 4 px** (rolagem acumulada,
  ver seção de vídeo): entre saltos, a imagem da parede
  fica até 3 px atrasada em relação à geometria de colisão,
  e a faixa da zona de energia pode desalinhar alguns
  pixels onde uma entidade apaga por cima dela. A colisão
  com a parede usa pontos a 5 px do centro da nave, então
  encostar de leve na borda nem sempre mata.
- Mirar exige **parar a nave** (fogo segurado + direção):
  não dá para voar numa direção atirando em outra ao mesmo
  tempo, como no fliperama de dois comandos. Fogo sozinho
  atira para onde a nave aponta.
- O Gond atira **um tiro mirado por vez** (sem leque) e
  solta drones devagar; ao morrer na arena, o HP dele é
  mantido. Sem vida extra, sem escolha de dificuldade, um
  jogador só. O placar é de 16 bits e volta a zero depois
  de 65.535 pts.
- Inimigos seguem o eixo do túnel de forma aproximada e
  podem raspar a borda da parede; o caçador persegue em
  velocidade metade da da nave. O ritmo medido no smoke é
  de cerca de 27 passos de jogo por segundo (dt compensa
  quadros lentos, até 3 passos por quadro).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **38/38 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (QAOP e joystick movem; `M` sozinho e `M`+direção
miram nas 4 direções; fogo+baixo do joystick mira), túnel
horizontal rolando, inimigo abatido com pontos e placar
espelhado em `MC_SCOREA`, zona de energia dando escudo e
combustível, transições horizontal→vertical→diagonal→Gond
(com `progress` forçado por poke para encurtar o percurso),
tiro no núcleo derrubando o Gond e avançando ao nível 2,
morte na parede, fim de jogo por falta de combustível e
volta ao título. `preview.png` e `preview-title.png` saem do
framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. Os
trechos vertical/diagonal são exercitados só na transição
(não jogados por inteiro) e o escudo destruindo inimigo por
contato não é exercitado pelo smoke.

## Arquivos

- `src/vanguard.c` — código-fonte completo e original
  (~1.690 linhas).
- `vanguard.bin` / `vanguard.cas` / `vanguard.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.606
  bytes; BSS termina em `0x3DF6`, folga de pilha de 522
  bytes até `0x4000` nos 16 KB).
- `vanguard-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.359 bytes; BSS até `0x3FD4` — **cabe
  nos 16 KB, mas com folga de pilha de só 44 bytes**; a
  principal por TLOAD é a recomendada).
- `vanguard.map` / `vanguard-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

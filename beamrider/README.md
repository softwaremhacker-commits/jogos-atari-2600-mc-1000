# Beamrider MC-1000

Porte homebrew inspirado no clássico do piloto sobre a grade de
feixes (Beamrider, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva**.

Nº 35 do catálogo Top 100 do conjunto **MC 1000 Software**
(conversões dos 100 principais jogos do Atari 2600, pedido de
2026-12-18). Reaproveita o motor do Freeway/H.E.R.O./Pitfall!
MC-1000, que já funcionou no aparelho: desenho incremental (sem
piscada), leitura direta da matriz pelo AY-3-8910, IRQ própria de
368 Hz só contando ticks, temporização compensada por dt e modo
de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** a leitura deste jogo é por cor — fundo azul
  do espaço, feixes e detritos amarelos, inimigos e nave
  capitânia vermelhos, nave do jogador e tiros verdes. Os 5
  feixes são posições discretas (espaçamento de 10 px no
  horizonte a 26 px na base) e os sprites crescem de 4 a 16 px
  de largura ao descer, o que cabe nos 128 px do CG6. O RG6/HGR
  (256×192, 2 cores, usado no Missile Command) daria linhas de
  feixe mais finas, mas tudo branco sobre preto: o detrito
  (evitar, indestrutível) ficaria indistinguível do inimigo
  (atirar) a não ser pela forma, justamente a decisão central
  do jogo. **Custo declarado do CG6:** feixes em escadinha e
  sprites mais grossos que os do RG6.
- **Desenho incremental:** a grade (feixes, transversais,
  horizonte, estrelas) é desenhada uma vez por setor; cada
  entidade apaga só a sua caixa anterior, repintando o fundo
  procedural (azul + feixes + transversais + estrelas) naquela
  caixa, e redesenha na posição nova. Nada de apagar a tela a
  cada quadro. `plot`/`rect_fast` em assembly no formato
  2 bits/pixel, reaproveitados do Freeway v2.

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

- Sua nave **desliza na base de uma grade de 5 feixes** que
  convergem para o horizonte. Inimigos surgem no horizonte num
  feixe e **descem por ele crescendo de tamanho** (perspectiva
  quadrática: devagar longe, rápido perto), **atirando** pelo
  feixe contra você. Três tipos: **disco** (50 pts), **dardo**
  rápido e menor (80 pts, do setor 2) e **tecelão** (120 pts,
  do setor 3), que troca de feixe uma vez no meio da descida.
- **Tiro normal ilimitado** (segurar o fogo repete): sobe
  convergindo na inclinação dos feixes, então atirar alinhado
  à base de um feixe acompanha o inimigo que desce por ele.
- **Detritos** amarelos com X vermelho descem pelos feixes:
  são **indestrutíveis** (o tiro para neles) e precisam ser
  evitados — colidir com detrito, inimigo ou tiro inimigo na
  base custa uma vida. Inimigo que passa ao lado escapa e a
  cota continua valendo (outro surge no lugar).
- **Cota do setor:** destruir **12 inimigos no setor 1, +2 por
  setor** (máx. 30). Cumprida a cota, os inimigos somem e a
  **nave capitânia cruza o horizonte** de um lado para o outro:
  o tiro normal **não a derruba** (só faz faísca) — só o
  **torpedo**, do qual você tem **3 por setor**. Acertar vale
  **1.000 pts + 250 por torpedo restante**. Se os torpedos
  acabarem e ela sair da tela, o setor avança sem o bônus.
  Torpedo lançado fora de hora é desperdiçado.
- **3 vidas**, vida extra a cada **10.000 pts** (máx. 5).
  Setores crescentes: mais inimigos simultâneos, descida e
  tiros mais rápidos, cota maior. Recorde guardado enquanto o
  programa estiver ligado.
- Som AY original: tiro descendo, explosão com ruído, torpedo
  subindo, morte, fanfarra de setor, explosão da capitânia,
  vida extra e clique de impacto sem dano (detrito/capitânia).

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Deslizar a nave | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Tiro normal | `M` ou espaço | botão de fogo (ou `9`) |
| Torpedo (3/setor) | `Q` (ou `I`) | cima (ou `I`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
lança o torpedo; no modo joystick, o mesmo ponto elétrico é o
"baixo" (sem função) e o torpedo é o cima do joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`beamrider.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `beamrider.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `beamrider.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `beamrider-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 4 cores** e feixes em escadinha, custo do CG6 — ver
  seção de vídeo. Sem o efeito de "túnel" luminoso do original:
  a grade é estática, o movimento vem das entidades.
- A nave desliza **continuamente** na base (não salta de feixe
  em feixe); o tiro converge na inclinação média dos feixes,
  não exatamente sobre um feixe quando a nave está entre dois.
- Inimigo que escapa **não** conta para a cota nem tira vida:
  a cota só fecha destruindo, então um setor pode durar mais
  que o original se muitos escaparem.
- A capitânia **volta pelo outro lado** enquanto houver
  torpedo; sem torpedo, ela escapa e o setor avança sem bônus
  (não repete o setor). Um jogador só, sem escolha de
  dificuldade.
- A tela de título leva ~2,5 s para desenhar (custo do desenho
  em C do sccz80, mesma faixa dos outros portes); durante a
  partida o desenho é incremental e o dt compensa quadros
  lentos (até 3 passos por quadro).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **30/30 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (deslizar, atirar e lançar torpedo no teclado e no
joystick), inimigo descendo pelo feixe e abatido com cota e
pontos, placar espelhado em `MC_SCOREA`, detrito surgindo,
cota cumprida chamando a capitânia, tiro normal sem derrubá-la,
torpedo derrubando com bônus e avanço ao setor 2 com cota e
torpedos renovados, morte na base, fim de jogo e volta ao
título. `preview.png` e `preview-title.png` saem do
framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. O tecelão
(setor 3+) e a vida extra não são exercitados pelo smoke.

## Arquivos

- `src/beamrider.c` — código-fonte completo e original
  (~1.560 linhas).
- `beamrider.bin` / `beamrider.cas` / `beamrider.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.437 bytes;
  BSS termina em `0x3D4D`, folga de pilha até `0x3FFF` nos
  16 KB).
- `beamrider-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.190 bytes; BSS até `0x3F2B`).
- `beamrider.map` / `beamrider-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

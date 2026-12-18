# Raiders of the Lost Ark MC-1000

Porte homebrew inspirado no clássico de aventura do arqueólogo
em busca da arca (Raiders of the Lost Ark, Atari 2600), recriado
do zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, telas, desenhos e sons são originais — nenhum código,
gráfico, mapa ou som do cartucho original foi copiado.
Crédito: **Marcelo Coelho Silva**.

Nº 38 do catálogo Top 100 do conjunto **MC 1000 Software**
(conversões dos 100 principais jogos do Atari 2600, pedido de
2026-12-18). Reaproveita o motor do Adventure MC-1000 / Freeway
v2, que já funcionou no aparelho: desenho incremental (sem
piscada), leitura direta da matriz pelo AY-3-8910, IRQ própria
de 368 Hz só contando ticks, temporização compensada por dt e
modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** aqui a cor codifica a mecânica — areia e arca
  amarelas, feixe do sol, escorpiões e o X da escavação
  vermelhos, ladrões, templo e sala da arca azuis, cobras,
  palmeiras e a mesa do mapa verdes. Os sprites são grandes
  (arqueólogo de ~12×14 px) e leem bem nos 128 px. O RG6/HGR
  (256×192, 2 cores, usado no Missile Command) daria texto e
  contornos mais finos, mas tudo branco sobre preto: o feixe, o
  X onde cavar e cada perigo perderiam a cor que os identifica
  de relance, justamente numa aventura de exploração. **Custo
  declarado do CG6:** sprites mais grossos e texto 3×5 simples.
- **Desenho incremental:** a sala é desenhada uma vez ao entrar;
  a cada quadro só as caixas do arqueólogo e dos perigos são
  apagadas (repintando o fundo procedural da sala naquela caixa)
  e redesenhadas na posição nova. Nada de apagar a tela a cada
  quadro. `plot`/`rect_fast` em assembly no formato 2 bits/pixel,
  reaproveitados do Freeway v2.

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
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Você é o arqueólogo. Explore **6 telas ligadas** — **entrada**
(palmeiras), **mercado** (barracas), **templo** (colunas),
**mesa do mapa**, **escavação** e **sala da arca** — pegando
itens encostando neles, e complete a expedição antes que o
**tempo (180 s)** ou a **energia (100, que cai com o cansaço e
com os perigos)** acabem:

```
                 [mercado] -- [mesa do mapa]
                     |              |
[entrada] ------- [templo]     (sala da arca)
                     |              |
                 [escavacao] -------+
```

- **Inventário selecionável** (o item em uso aparece no painel):
  - **Chicote** (entrada): atordoa os perigos perto por ~5 s
    (20 pts cada).
  - **Moedas** (2 na entrada, 2 no mercado, 2 no templo):
    subornam um ladrão perto — ele some e gasta 1 moeda
    (50 pts). Sem suborno, o ladrão que encosta **rouba 1
    moeda**; sem moeda, bate e tira 10 de energia.
  - **Ampulheta** (mercado): adianta o relógio em 1 hora (com
    ~3 s de espera entre viradas). O relógio começa às **7** e
    avança 1 hora a cada ~8 s.
  - **Medalhão** (templo): usado **perto da mesa do mapa às 9**,
    o **feixe do sol** marca na escavação o ponto onde cavar
    (100 pts). Na hora errada, nada acontece.
  - **Pá** (mercado): cavando **no X marcado pelo feixe**, abre
    a entrada tapada de areia da sala da arca (150 pts). Sem
    ver o feixe antes, a pá não acha nada.
- **A arca** está no pedestal da sala da arca (200 pts). Com ela
  nas costas você anda **na metade da velocidade**; volte até a
  **entrada** para vencer, com bônus de **500 + segundos
  restantes + energia restante**. Pegar item vale 30 pts.
- **Perigos** (só se movem na sua tela e perseguem você):
  **ladrões** no mercado e no templo, **cobras** no templo e na
  sala da arca (mordida: −16 de energia), **escorpiões** na
  escavação e na sala da arca (picada: −14) e **moscas tse-tse**
  no mercado e na mesa do mapa (picada: −6 e ~2,5 s de sono, sem
  conseguir andar). Depois de um dano há ~3 s de invulnerabilidade
  piscando.
- Vencer sobe o **nível**: na expedição seguinte os perigos (menos
  a mosca) andam mais rápido. Perder volta ao nível 1. Recorde
  guardado enquanto o programa estiver ligado.
- Som AY original: pegar item, feixe/entrada aberta, chicote e
  pá, suborno, dano, morte pelo tempo e fanfarra da vitória.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).
O original usava um segundo controle para o inventário; aqui
trocar e usar o item cabem num controle só:

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Andar | `Q`/`A`/`O`/`P` | direções (ou `I`/`Q`/`Y`/`1`) |
| Usar o item selecionado | `M` ou espaço | botão de fogo (ou `9`) |
| Trocar o item selecionado | `B` | fogo + para cima |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo" do
joystick.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`raiders.wav`** (fita em áudio,
carregamento de cerca de **2 min 21 s**).

1. Copie `raiders.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `raiders.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `raiders-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Expedição enxuta:** 6 telas e um único ponto de escavação
  fixo, sem as telas extras, quedas e armadilhas do original;
  a mecânica central (inventário, feixe das 9, cavar, pegar a
  arca e fugir) está inteira. Sem escolha de dificuldade e um
  jogador só.
- O **relógio é simplificado**: hora cheia no painel, feixe só
  às 9, e a ampulheta sempre adianta (não atrasa). Dá para
  esperar o relógio chegar às 9 sem a ampulheta.
- Os perigos **perseguem o arqueólogo** em linha reta dentro da
  tela (cobra e escorpião serpenteando) e não atravessam para
  outra tela; não há tiro nem combate além do chicote.
- A tela de título, a troca de sala e o redesenho do painel
  levam um tempo perceptível (custo do desenho em C do sccz80,
  mesma faixa dos outros portes); durante a partida o desenho é
  incremental e o dt compensa quadros lentos (até 3 passos por
  quadro). Um toque muito curto em usar/trocar item bem na troca
  de sala pode se perder — segure um instante.
- **Só 4 cores** e sprites grossos, custo do CG6 — ver seção de
  vídeo. Sem música contínua, só efeitos.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **49/49 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título com arqueólogo e arca desenhados, partida
no teclado (andar nos 4 sentidos, saída norte para o mercado,
pegar o chicote, trocar item com `B`, chicotear e subornar o
ladrão, ampulheta levando o relógio às 9, medalhão disparando
o feixe na mesa do mapa, pá abrindo a entrada, pegar a arca e
fugir pelas saídas de verdade até a entrada, vitória com bônus,
nível subindo e volta ao título), partida no joystick (andar
nos 4 sentidos, fogo+para-cima trocando o item sem usar, fogo
sozinho usando) e perigos (cobra mordendo, ladrão roubando
moeda, tse-tse dando sono, tempo esgotado encerrando e volta
ao título com nível reiniciado). `preview.png` (mercado, com
arqueólogo, ladrão, tse-tse, pá, ampulheta e moedas) e
`preview-title.png` saem do framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. A derrota
por energia zerada não é exercitada pelo smoke (só a pelo
tempo).

## Arquivos

- `src/raiders.c` — código-fonte completo e original
  (~1.480 linhas).
- `raiders.bin` / `raiders.cas` / `raiders.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 14.526 bytes;
  BSS termina em `0x39BE`, folga de pilha até `0x3FFF` nos
  16 KB).
- `raiders-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (14.279 bytes; BSS até `0x3B9C`, **cabe nos
  16 KB**).
- `raiders.map` / `raiders-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

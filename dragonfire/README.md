# Dragonfire MC-1000

Porte homebrew inspirado no clássico do príncipe que atravessa a
ponte do fosso sob o fogo do dragão e saqueia o castelo
(Dragonfire, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos principais jogos do
Atari 2600). Reaproveita o motor do Freeway/H.E.R.O./Pitfall!/
Beamrider MC-1000, que já funcionou no aparelho: desenho
incremental (sem piscada), leitura direta da matriz pelo
AY-3-8910, IRQ própria de 368 Hz só contando ticks, temporização
compensada por dt e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** a leitura deste jogo é por cor — dragão e
  telhados vermelhos, fogo e tesouros amarelos, príncipe e
  margens verdes, céu e fosso azuis. A decisão central é
  distinguir de relance a bola de fogo (desviar), o tesouro
  (pegar) e o dragão (evitar); no RG6/HGR (256×192, 2 cores,
  usado no Missile Command) os três seriam brancos sobre preto,
  distinguíveis só pela forma. A ponte e a sala são cenas largas
  de posições discretas, que cabem nos 128 px do CG6.
  **Custo declarado do CG6:** sprites mais grossos e castelo
  menos detalhado que os do RG6.
- **Desenho incremental:** o cenário (ponte/castelo/fosso ou
  sala/plataformas/escadas/tesouros) é desenhado uma vez por
  fase; cada entidade apaga só a sua caixa anterior, repintando
  o cenário procedural recortado naquela caixa, e redesenha na
  posição nova. Nada de apagar a tela a cada quadro.
  `plot`/`rect_fast` em assembly no formato 2 bits/pixel,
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
  `MC_SCOREA` (pontos/100) e `MC_SCOREB` (recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Duas fases por nível:

- **A ponte:** o príncipe atravessa a ponte sobre o fosso, da
  margem esquerda até a porta do castelo, enquanto o dragão voa
  sobre a ponte **cuspindo bolas de fogo** que descem até uma de
  duas faixas: a **alta**, que passa sobre quem **abaixa**, e a
  **baixa**, que só se evita **pulando**. Chegar à porta vale
  **200 pts** e entra no castelo.
- **A sala do tesouro:** **8 tesouros** (sacos de ouro e gemas,
  **100 pts** cada) espalhados por duas plataformas e pelo piso,
  com escadas entre os andares. O **dragão guardião** patrulha o
  piso cuspindo chamas para cima, miradas de leve no príncipe;
  encostar nele também mata. Pegos os 8, a **porta de saída** no
  alto à direita se abre (as grades vermelhas somem); sair por
  ela vale **500 pts** e avança o nível, de volta à ponte.
- **Níveis crescentes:** a cada nível o dragão patrulha mais
  rápido, cospe com intervalos menores, há **mais bolas em voo
  ao mesmo tempo** (máx. 6) e, a partir dos níveis 3 e 5, as
  bolas da ponte ficam mais rápidas (as da sala, a partir do 3).
- **3 vidas**, vida extra a cada **5.000 pts** (máx. 5). Ao
  morrer, renasce na mesma fase (na sala, os tesouros já pegos
  ficam pegos), com invulnerabilidade breve piscando. Recorde
  guardado enquanto o programa estiver ligado.
- Som AY original: pulo, cuspe de fogo com ruído, tesouro,
  morte, porta/castelo, fanfarra de nível e vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Andar | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Pular (ponte) / subir (sala) | `Q` ou `M`/espaço | cima ou fogo |
| Abaixar (ponte) / descer (sala) | `A` | baixo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
pula e `A` abaixa; no modo joystick, o mesmo ponto elétrico de
`Q` é o "baixo" (abaixar) e o pulo é o cima ou o fogo.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`dragonfire.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `dragonfire.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `dragonfire.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `dragonfire-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Só 4 cores** e sprites grossos, custo do CG6 — ver seção de
  vídeo. O dragão da ponte voa sobre a ponte e as bolas descem
  em diagonal até a faixa alta ou baixa antes de seguir retas;
  perto do castelo, uma bola ainda descendo pode acertar quem
  só abaixou ou só pulou no instante errado — o desvio continua
  sendo pular a baixa e abaixar sob a alta.
- Na sala, o príncipe **sobe e desce livremente** entre os
  andares (as escadas são o desenho dessa subida), sem física
  de plataforma nem queda; e não há como lutar com o dragão —
  como no original, só desviar e saquear.
- A troca de fase (entrar no castelo, sair pela porta) leva
  **~0,5 s desenhando** a cena nova em C do sccz80, e a tela de
  título alguns segundos; durante a partida o desenho é
  incremental e o dt compensa quadros lentos (até 3 passos por
  quadro).
- Um jogador só, sem escolha de dificuldade e sem limite de
  tempo por nível.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **29/29 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (andar, pular e abaixar no teclado e no joystick),
dragão cuspindo bolas na ponte, entrada no castelo com placar
espelhado em `MC_SCOREA`, subida e andar na sala, os 8
tesouros abrindo a porta, saída avançando ao nível 2 de volta
à ponte, morte por bola de fogo, fim de jogo e volta ao
título. `preview.png` e `preview-title.png` saem do
framebuffer CG6 desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. Os níveis
altos (bolas mais rápidas) e a vida extra não são exercitados
pelo smoke.

## Arquivos

- `src/dragonfire.c` — código-fonte completo e original
  (~1.540 linhas).
- `dragonfire.bin` / `dragonfire.cas` / `dragonfire.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.168 bytes;
  BSS termina em `0x3C40`, folga de pilha até `0x3FFF` nos
  16 KB).
- `dragonfire-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (14.921 bytes; BSS até `0x3E1E`, também cabe
  nos 16 KB).
- `dragonfire.map` / `dragonfire-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da ponte e do
  título, do framebuffer do smoke (CG6, ×4).

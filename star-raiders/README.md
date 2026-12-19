# Star Raiders MC-1000

Porte homebrew inspirado no clássico Star Raiders (Atari 2600, do
catálogo Top 100 do conjunto **MC 1000 Software**), recriado do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Crédito: **Marcelo Coelho Silva**
(também na tela de título).

Defesa estratégica das **bases estelares** contra os **Zylon**:
**mapa galáctico** de 32 setores (8×4) com **4 bases** e
**frotas Zylon avançando** sobre elas, **hiperespaço** entre
setores consumindo energia e tempo, **combate em primeira
pessoa** com mira e **fótons que viajam até o alvo**,
**velocidade de cruzeiro** que muda a aproximação inimiga,
**escudos que consomem energia**, **computador de mira** com
marcador na nave mais próxima, **danos aos sistemas** (motores,
escudos, computador e fótons), **atracagem na base** para
reabastecer e reparar — com o tempo passando e os Zylon
avançando — e **patente ao fim** conforme abates, precisão,
bases salvas, tempo e energia restante. Reaproveita o motor dos
portes publicados (Beamrider/Battlezone/StarMaster): leitura
direta da matriz pelo AY-3-8910, IRQ própria de 368 Hz só
contando ticks, temporização compensada por dt e modo de jogo
inicializado. O desenho é incremental: cada nave/tiro/mira
apaga só a sua caixa anterior repintando o fundo (azul +
estrelas); o HUD só redesenha quando muda; no mapa, só as
células alteradas. As funções usam `__z88dk_callee` (quem limpa
a pilha é a função chamada, inclusive `plot`/`rect_fast` em
assembly) para o jogo caber nos 16 KB.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0 (verde/amarelo/azul/
  vermelho), bit0=0 (acesso da CPU à VRAM).
- **Por quê CG6 e não RG6:** a leitura do jogo é por cor — fundo
  azul do espaço, Zylon e ameaça vermelhos, bases e escudos
  verdes, mira/marcador do computador/cursor/energia amarelos,
  no mapa e no combate, e o painel de sistemas usa verde/
  amarelo/vermelho para dano leve/grave/destruído. O RG6
  (256×192, 2 cores) daria mira e estrelas mais finas, mas
  base, frota Zylon e jogador virariam o mesmo branco no mapa,
  justamente onde acontece a decisão estratégica. Não houve
  dúvida real entre os modos. **Custo declarado:** mira e naves
  na grade de 128 px, sem o detalhe horizontal do RG6.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`. **Cabe na máquina base de 16 KB**
  (binário de 15.958 bytes; BSS termina em `0x3F56`, pilha até
  `0x3FFF`, folga de ~169 bytes).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA` e `MC_SCOREB` (pontos/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva e **passa dos
  16 KB** (15.711 bytes; BSS até `0x4134`): ela exige máquina
  com mais memória (expansão/32 KB) e não deve ser usada na
  máquina base. A fita principal (TLOAD) é a que cabe nos 16 KB.

## O jogo

- **Título:** esquerda/direita escolhem a dificuldade —
  **NOVATO, PILOTO, GUERREIRO, COMANDANTE** — que muda o número
  de frotas Zylon (6/8/10/12), as naves por frota (3–6 até
  5–8), o ritmo de avanço sobre as bases (60 s até ~32 s por
  setor), a cadência do tiro inimigo e a energia inicial
  (3000 até 2400).
- **Mapa galáctico:** você começa numa base. Verde é base,
  vermelho é frota Zylon (com o número de naves), a moldura
  amarela é o cursor e o traço amarelo marca o seu setor. O
  painel mostra o setor do cursor, o **custo do hiperespaço**
  (40 + 30 por setor de distância; o dobro com os motores
  destruídos), energia, escudos, velocidade, bases, Zylon
  restantes e a **data estelar**. Fogo faz o hiperespaço; sem
  energia suficiente, o salto é recusado com aviso. O salto é
  imediato na tela, mas **o tempo passa**: a data estelar avança
  conforme a distância e as frotas podem dar um passo durante o
  trânsito.
- **Avanço Zylon:** a cada período, cada frota anda um setor
  rumo à base mais próxima (a do seu setor fica e luta; frotas
  que se encontram somam as naves). Se uma frota chega a uma
  base **sem você presente, a base é destruída**. Perder as 4
  bases encerra a missão em derrota.
- **Combate em primeira pessoa:** até 3 naves da frota em cena
  por vez (as demais entram conforme as primeiras caem), de 3
  tipos — **caça** (1 tiro, 100 pontos), **cruzador** (2 tiros,
  250) e **nave-mãe** (4 tiros, 500), pontos × dificuldade.
  As naves derivam e crescem/encolhem com a aproximação, que
  depende da sua **velocidade de cruzeiro (0–9)**: devagar, elas
  fecham rápido; rápido demais, ficam para trás e outra entra
  em cena. Velocidade 6 ou mais consome energia. **Fogo dispara
  um fóton** que viaja da base da tela até o ponto da mira
  (custa 12 de energia): acerta a nave mais próxima daquele
  ponto quando chega — antecipe o movimento dela. As naves
  atiram de volta: o tiro Zylon é um X vermelho que cresce
  sobre o ponto onde a sua mira estava — **saia do ponto antes
  de ele fechar** ou você é atingido.
- **Escudos:** ligados, drenam 2 de energia a cada ~0,5 s (o
  dobro se estiverem danificados) e absorvem o impacto
  (escudo −18, energia −20, chance pequena de dano a um
  sistema); desligados, o impacto custa 150 de energia e
  **danifica seriamente um sistema sorteado**. Escudo a zero
  desliga sozinho. A mira fica verde com os escudos ligados.
- **Computador de mira:** ligado, marca com um ponto amarelo a
  nave Zylon mais próxima e aumenta a tolerância do fóton.
  Desligado ou destruído, você mira só pela mira.
- **Danos aos sistemas** (0–100%, no painel como MOT/ESC/COM/
  FOT, verde/amarelo/vermelho): a partir de 50% o sistema
  degrada e a 100% para de funcionar — **motores** limitam a
  velocidade (6, depois 3) e dobram o custo do hiperespaço;
  **escudos** drenam o dobro e depois não ligam; **computador**
  perde a tolerância extra e depois o marcador; **fótons**
  atiram mais devagar e depois não atiram.
- **Atracar na base:** chegar a um setor de base **sem Zylon**
  com **velocidade 2 ou menos** atraca e restaura energia,
  escudos e todos os sistemas. Rápido demais, você passa direto
  (o painel avisa para reduzir) — reduza e atrace. Limpar o
  setor de uma base também permite atracar. **Atracar leva
  tempo**: a data estelar avança e as frotas Zylon dão um passo
  — uma base indefesa pode cair enquanto você repara. Setor
  limpo sem base: abra o mapa e siga a patrulha, ou fuja de um
  combate abrindo o mapa (a frota fica no setor e volta a
  avançar).
- **Fim da missão:** destruir todas as naves Zylon vence;
  ficar sem energia ou perder as 4 bases derrota. A **avaliação
  final** mostra abates, precisão, bases salvas, tempo, energia
  restante, pontos (com bônus de bases, energia, precisão,
  tempo e dificuldade na vitória) e a **patente** alcançada, de
  **COZINHEIRO** a **COMANDANTE**.
- Som AY original: fóton, explosão, dano, hiperespaço,
  atracagem, alerta, escudos/computador/velocidade, fanfarra de
  vitória e tema de derrota.

## Controles

Como no teclado de comandos do original, as funções têm teclas
próprias: **G** mapa galáctico, **E** escudos, **C** computador
de mira, **Y/1** velocidade −/+, e o **hiperespaço** é o fogo
no mapa, sobre o setor do cursor. (`H` e `B` também valem como
mapa e escudos, no padrão do conjunto.) As teclas G/E/C foram
derivadas da decodificação aritmética da matriz conferida na
varredura da ROM (letra = `0x40` + linha + 8×coluna: G = Y7
col0, E = Y5 col0, C = Y3 col0).

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: cima=I, baixo=Q, esquerda=Y, direita=1, fogo=9). No
modo joystick os comandos são **combos com o fogo**, e as teclas
G/E/C também funcionam.

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Título: dificuldade | `O`/`P` | esquerda/direita (ou `O`/`P`) |
| Mapa: mover cursor | `O`/`P`/`Q`/`A` (toque por setor) | direções (toque por setor) |
| Mapa: hiperespaço ao cursor | `M` ou espaço | botão de fogo |
| Mapa: voltar sem saltar | `G` (ou `H`) | `G`/`H` (tecla) |
| Combate: mover a mira | `O`/`P`/`Q`/`A` | direções |
| Combate: disparar fóton | `M` ou espaço | botão de fogo |
| Escudos on/off | `E` (ou `B`) | cima+fogo (ou `E`/`B`) |
| Computador de mira on/off | `C` | esquerda+fogo (ou `C`) |
| Velocidade − / + | `Y` / `1` | direita+fogo sobe (de 9 volta a 0) |
| Abrir o mapa | `G` (ou `H`) | baixo+fogo (ou `G`/`H`) |
| Avaliação: continuar | `M` ou espaço | botão de fogo |

Não misture os modos no meio da partida: no modo teclado, `Q`
é cima e `Y`/`1` são velocidade; no modo joystick, os mesmos
pontos elétricos são as direções.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`star-raiders.wav`** (fita em áudio,
carregamento de cerca de **2 min 32 s**).

1. Copie `star-raiders.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `star-raiders.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — é o esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, escolha a dificuldade com `O`/`P` ou o
   joystick e comece com **`M`** (teclado) ou com o **fogo do
   joystick** (joystick).

### Se não carregar

- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`.
- **Versão alternativa (BASIC):** `star-raiders-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e,
  no prompt `OK`, digite **`RUN`** — **atenção: esta versão
  passa dos 16 KB** (BSS até `0x4134`) e só serve em máquina com
  mais memória; na base de 16 KB use a principal.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Grade de 128 px** (custo do CG6): mira e naves são blocos
  coloridos, sem o detalhe do RG6 nem os instrumentos do
  original — o painel é reduzido a energia/escudos/velocidade/
  computador/setor/Zylon/sistemas/status, e a data estelar só
  aparece no mapa. Um jogador só, sem vista traseira.
- **Mapa simplificado:** 32 setores, 4 bases em posições fixas
  e frotas que avançam **por setor** rumo à base mais próxima;
  sem cercos por ocupação dos setores vizinhos, sem setores de
  asteroides e sem varredura de longo alcance separada — o mapa
  sempre mostra todas as frotas.
- **Hiperespaço e atracagem sem sequência pilotada:** o salto é
  imediato na tela (sem a animação de estrelas riscando) e
  atracar é automático ao chegar devagar à base livre; o que se
  mantém é o custo: energia, tempo decorrido e avanço Zylon
  durante o trânsito e o reparo. O reparo é total de uma vez.
- **Combate simplificado:** até 3 naves em cena, um fóton por
  vez viajando até o ponto da mira e um tiro Zylon por vez,
  telegrafado no ponto da mira. O computador de mira é um
  marcador na nave mais próxima mais tolerância do fóton, sem
  caixa de acompanhamento nem mira de antecipação desenhada.
- **Ritmo:** o laço mira ~30 quadros/s (`frame_wait` de 12
  ticks a 368 Hz) com temporização compensada por dt (até 10
  passos de ~1/30 s por quadro), de modo que a velocidade do
  jogo se mantém perto do tempo real mesmo se o desenho em C do
  sccz80 baixar a taxa de quadros no combate cheio; o desenho
  do mapa inicial e do título leva ~1–2 s. Ritmo exato no
  MAME4droid ainda não medido.
- A reserva BASIC **não cabe nos 16 KB** (ver seção do modo de
  jogo); a principal (TLOAD) cabe, com folga de pilha de
  ~169 bytes. Para caber, o jogo não guarda recorde entre
  partidas nem mostra a classe da missão na avaliação.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **46/46 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, dificuldade sobe/desce, partida
nos dois modos de entrada (cursor, velocidade com `1`/`Y`,
computador com `C`, escudos com `E`, hiperespaço recusado sem
energia e com custo de energia, mira, fóton com abate e pontos,
escudo drenando energia, fótons destruídos sem atirar, motores
destruídos limitando a velocidade, mapa com `G` e com
baixo+fogo no joystick, combos de escudos/computador/
velocidade no joystick, atracagem restaurando energia/escudos
e reparando sistemas), vitória com avaliação e volta ao título,
derrota sem energia e base destruída pelo avanço Zylon durante
a atracagem. `preview.png` e `preview-title.png` saem do
framebuffer CG6 desse teste e foram conferidos visualmente.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick (inclusive as teclas novas
`G`/`E`/`C`) no MAME4droid. Se algo sair deslocado ou sem
resposta, uma foto da tela resolve o diagnóstico.

## Arquivos

- `src/star-raiders.c` — código-fonte completo e original
  (~1.700 linhas, incluindo plot/rect em assembly CG6).
- `star-raiders.bin` / `star-raiders.cas` / `star-raiders.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.958
  bytes; BSS termina em `0x3F56`, folga de pilha até `0x3FFF`
  nos 16 KB).
- `star-raiders-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.711 bytes; BSS até `0x4134`, **passa dos
  16 KB** — só para máquina com mais memória).
- `star-raiders.map` / `star-raiders-basic.map` — símbolos do
  build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), com
  `-pragma-define:CRT_ENABLE_STDIO=0` para caber nos 16 KB.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia do combate e do
  título, do framebuffer do smoke (CG6, ×4).

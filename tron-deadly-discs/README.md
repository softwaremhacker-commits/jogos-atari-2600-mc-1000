# Tron: Deadly Discs MC-1000

Porte homebrew inspirado no clássico duelo de discos
(Tron: Deadly Discs, Atari 2600 / M Network), recriado do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais — nenhum código,
gráfico ou som do cartucho original nem arte do filme foi
copiado. Crédito: **Marcelo Coelho Silva** (também na tela
de título).

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor do Combat/Freeway
MC-1000: desenho incremental com save-under (sem piscada),
leitura direta da matriz pelo AY-3-8910, IRQ própria de
368 Hz só contando ticks, temporização compensada por dt
(acumulador de ticks, ~30 passos/s) e modo de jogo
inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores**, VRAM direta em `0x8000`, porta
  `0x80 = 0x98` (CSS=0: verde/amarelo/azul/vermelho). Fundo
  azul com grade verde, paredes verdes com filete amarelo,
  você amarelo, guerreiros inimigos vermelhos, seu disco
  amarelo, discos inimigos vermelhos, portas abertas com
  batentes amarelos e portas seladas vermelhas com X verde,
  reconhecedor amarelo/vermelho.
- **Por quê CG6 e não RG6:** o jogo vive de distinguir os
  lados, os discos e o estado das portas por cor; em
  RG6/HGR (256×192, 2 cores) jogador, inimigos, discos e
  portas seriam todos brancos sobre preto e a leitura se
  perderia. **Custo declarado: metade da resolução
  horizontal** (128 contra 256) — os guerreiros são figuras
  de blocos, não sprites finos.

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
  tecla pendente, placares zerados — e **espelha o placar**
  em `MC_SCOREA`/`MC_SCOREB` (byte baixo/alto dos pontos).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio
  do quadro. A IRQ de 368 Hz é própria (só conta ticks) e
  entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Arena fechada com **8 portas** nas paredes (2 em cima, 2
embaixo, 2 de cada lado). Guerreiros inimigos **entram
pelas portas**, aproximam-se até o alcance e lançam
**discos mortais que ricocheteiam nas paredes** (até 3
ricochetes) antes de voltar à mão do dono. Você tem 3
vidas e um disco próprio:

- **Toque no fogo lança** o disco na direção encarada; ele
  ricocheteia nas paredes e **volta guiado à sua mão**.
  Em voo, ele também **intercepta discos inimigos**,
  devolvendo-os ao dono (+25 pontos).
- **Segurar o fogo com o disco na mão bloqueia**: você fica
  parado com o disco à frente e discos inimigos que o
  atingem são devolvidos sem tirar vida (+25 pontos).
- Disco inimigo sem bloqueio tira uma vida (desintegração e
  renascimento no centro com breve invulnerabilidade).
  Disco inimigo também derruba outro guerreiro (fogo amigo,
  +50 pontos).
- **Ondas cada vez maiores e rápidas:** a onda N traz
  `3 + 2N` guerreiros (máx. 16), até 3 simultâneos na onda 1
  e 4 da onda 2 em diante; eles andam e atiram mais rápido
  a cada onda. Da onda 3, cada terceiro guerreiro é
  reforçado (miolo verde, 2 acertos, mais rápido, 200
  pontos; os comuns valem 100).
- Limpar a onda rende 250 pontos e chama o **reconhecedor**:
  ele viaja de porta em porta **selando** uma de cada vez
  (cada vez mais rápido nas ondas seguintes). Você precisa
  **sair por uma porta ainda aberta** (encostar nela) para
  ir à próxima arena: bônus de 100 + 50 por porta ainda
  aberta. Se todas selarem com você dentro, perde uma vida
  e a próxima arena começa (se restar vida).
- Placar de 6 dígitos no topo, com onda, vidas e quantos
  inimigos restam na onda.
- Som AY original: lançamento, ping do ricochete/bloqueio,
  desintegração com ruído, selo de porta, saída e fim.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1**
(linha Y1 da matriz: sobe=I, desce=Q, esquerda=Y, direita=1,
fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover (8 direções) | `O`/`P` lados, `Q` cima, `A` baixo | direções |
| Lançar o disco | toque em `M` ou espaço | toque no fogo |
| Bloquear | segurar `M`/espaço | segurar o fogo |
| Começar / voltar | `M` ou espaço | botão de fogo (ou `9`) |

A **mira é a direção do último movimento** (8 direções,
ponto de mira ao lado do guerreiro). Não misture os modos
no meio da partida: no modo teclado, `Q` sobe; no modo
joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da
máquina/DIP switches do MAME a opção **"JOYSTICK A (P1)
keyboard mapping" = On**: sem ela o joystick 1 não entra na
matriz e nenhum código do jogo consegue ligá-la de dentro.
O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`tron-deadly-discs.wav`** (fita em
áudio, carregamento de cerca de **2 min 30 s**).

1. Copie `tron-deadly-discs.wav` para a pasta
   **`MAME4droid/roms`** do celular (nome exato, sem sufixo
   `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `tron-deadly-discs.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):**
  `tron-deadly-discs-basic.wav`, monte do mesmo jeito,
  rebobine, digite **`LOAD`**, dê Play e, no prompt `OK`,
  digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play
  depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no
MAME, `.wav`. As fitas foram geradas com `-Cz--fast`
(timing rápido, para emulador); para hardware real,
recompilar sem esse flag.

## Limites declarados

- **Mira com um botão/teclado:** não há mira independente do
  movimento (no original de Intellivision o disco voava na
  direção do controle de disco). Aqui o disco sai na
  direção encarada (8 direções) e o lançamento é no
  **soltar** do toque; segurar é o bloqueio. Toque longo
  demais vira bloqueio e não lança.
- O bloqueio protege em qualquer direção, mas você fica
  parado enquanto segura — e sem disco na mão não há
  bloqueio.
- Durante o combate as portas são só entrada dos inimigos:
  você não sai da arena até limpar a onda e o reconhecedor
  aparecer. Um reconhecedor por vez, selando uma porta de
  cada vez.
- Guerreiros não desviam dos seus discos nem bloqueiam; a
  IA aproxima, para no alcance e atira mirando na sua
  posição atual (discos inimigos voam em 16 direções).
- Sem variações do cartucho (dificuldades, 2 jogadores
  etc.): é 1 jogador, ondas progressivas, 3 vidas.
- Guerreiros são figuras de blocos (custo do CG6 e dos
  16 KB); a tela de título leva ~1–2 s para desenhar.
- Cabe nos **16 KB nas duas variantes**: binário gaming de
  15.395 bytes, BSS termina em `0x3D23` (folga de pilha até
  `0x3FFF`); a reserva BASIC tem 15.148 bytes, BSS até
  `0x3F01` — também cabe na máquina base de 16 KB.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ
de 368 Hz, e lê variáveis do `.map`. **35/35 verificações
OK**: vídeo CG6 CSS=0 no título, página do modo de jogo
inicializada, vetor IM1 próprio, título desenhado, partida
no teclado (guerreiros entrando pelas portas, mover nas 4
direções, toque lançando o disco, ricochete e volta à mão,
segurar bloqueando disco inimigo forçado sem perder vida,
disco derrubando guerreiro e pontuando com placar
espelhado, onda limpa chamando o reconhecedor que sela
portas, saída pela porta aberta avançando a onda, morte
perdendo vida, fim de jogo e volta ao título) e partida no
joystick (mover inclusive baixo pelo bit Q e lançar com
toque no fogo). `preview.png` e `preview-title.png` saem
do framebuffer CG6 desse teste e foram conferidos
visualmente.

**O que ele não prova:** carga da fita, cores exatas no
aparelho, ritmo e som reais e leitura do teclado/joystick
no MAME4droid — isso só o teste no aparelho confirma. Se
algo sair deslocado, com cor trocada ou sem responder, uma
foto da tela resolve o diagnóstico.

## Arquivos

- `src/tron-deadly-discs.c` — código-fonte completo e
  original.
- `tron-deadly-discs.bin` / `.cas` / `.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.395 bytes).
- `tron-deadly-discs-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.148 bytes, também cabe nos 16 KB).
- `tron-deadly-discs.map` / `tron-deadly-discs-basic.map` —
  símbolos do build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local
  do projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida
  (arena, portas, guerreiros e discos) e do título, do
  framebuffer do smoke (CG6 CSS=0, ×4).

# FRANKENSTEIN'S MONSTER MC-1000

Conversão homebrew inspirada no clássico do castelo
(Frankenstein's Monster, Atari 2600, Data Age), recriada do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais — nenhum código ou
gráfico do cartucho original foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva em
2026-12-18.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores do conjunto
(Donkey Kong, Mario Bros. etc.): modo de jogo do MC-1000, IRQ
própria de 368 Hz só contando ticks, leitura direta da matriz
pelo AY-3-8910 (reescrevendo o registrador de direção a cada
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
  2 cores): o monstro e o ácido são verdes, a parede e as
  escadas amarelas, as plataformas vermelhas e o fundo o azul
  da noite do castelo; em 2 cores monstro, ácido, parede e
  plataforma virariam a mesma mancha e o perigo não se leria
  de relance. A largura de 128 já comporta os 5 andares, as
  escadas alternadas e a câmara do monstro. **CSS=0** (verde,
  amarelo, azul, vermelho). Sem dúvida real de modo, portanto
  uma versão só.
- A cena é desenhada uma vez por rodada. Dentro da rodada, só
  as entidades que mudam são apagadas e redesenhadas, com
  **save-under** (os bytes da VRAM sob cada sprite são
  guardados antes de desenhar e restaurados ao apagar);
  parede, monstro e barra de libertação só redesenham quando
  mudam.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **O castelo tem 5 andares** ligados por escadas que alternam
  de lado. No **nível inferior, à esquerda, fica a pilha de
  pedras**; no **topo, à direita, o monstro acorrentado** na
  câmara dele. Diante do monstro há o contorno da **parede de
  pedra: 6 pedras, 3 colunas × 2 fileiras**.
- **Pegue uma pedra de cada vez** na pilha (50 pontos; ela vai
  sobre a cabeça), suba pelas escadas desviando dos perigos e
  **deposite na parede** (200 pontos). Completar as 6 pedras
  **sela o monstro e vence a rodada**, com bônus de 500 mais
  10 por segundo restante do relógio dele.
- **O monstro se liberta aos poucos conforme o tempo passa:**
  a barra "MONSTRO" no alto enche, as correntes arrebentam em
  estágios (com aviso sonoro) e ele avança para a parede. O
  relógio é de **90 segundos na rodada 1, 10 segundos a menos
  por rodada** (mínimo de 50). Se o tempo esgotar antes de a
  parede fechar, ele se solta e você **perde uma vida** — o
  relógio zera, mas as pedras já assentadas ficam.
- **Perigos:** um **morcego** voa pelo castelo mudando de
  altura a cada travessia; uma **aranha** desce e sobe pelo
  fio sobre o andar do meio; um **fantasma** patrulha o andar
  abaixo do topo de ponta a ponta; e há um **poço de ácido**
  borbulhante no meio do segundo andar — pule por cima dele,
  inclusive carregando pedra. Encostar em qualquer perigo ou
  cair no ácido perde uma vida; a pedra carregada se perde,
  mas a parede e o relógio do monstro continuam.
- **Rodadas mais rápidas:** a cada rodada vencida o relógio do
  monstro encurta, morcego e fantasma aceleram e, da rodada 2
  em diante, entra um **segundo morcego**. **3 vidas**, vida
  extra aos 10000 pontos, recorde guardado enquanto o programa
  estiver ligado, telas de título e fim de jogo.
- Som AY original: pulo, pegar pedra, pedra na parede, morte,
  corrente arrebentando/vida extra, rodada vencida e
  passinhos.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Correr esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Pular | `M` ou espaço (ou `Q` longe de escada) | botão de fogo (ou cima longe de escada) |
| Subir escada | `Q` (ou `I`) sobre a escada | cima sobre a escada |
| Descer escada | `A` sobre a escada | baixo sobre a escada |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe/pula; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`frankensteins-monster.wav`** (fita em
áudio; o carregamento leva alguns minutos).

1. Copie `frankensteins-monster.wav` para a pasta
   **`MAME4droid/roms`** do celular (nome exato, sem sufixo
   `(1)`), ao lado do `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione
   `frankensteins-monster.wav`. (Só estar na pasta não monta a
   fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):**
  `frankensteins-monster-basic.wav`, monte do mesmo jeito,
  rebobine, digite **`LOAD`**, dê Play e, no prompt `OK`,
  digite **`RUN`**. Rebobine antes de qualquer nova tentativa e
  dê Play depois do `TLOAD`/`LOAD`. A reserva BASIC também cabe
  nos 16 KB da máquina base (BSS termina em `0x3608`).

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/frankensteins-monster.c` — código-fonte completo e
  original (~1570 linhas, com o motor reaproveitado dos portes
  anteriores).
- `frankensteins-monster.bin` / `.cas` / `.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 13.098 bytes; BSS
  termina em `0x342A`, folga de 3.030 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `frankensteins-monster-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (12.851 bytes; BSS em `0x3608`, **também cabe
  nos 16 KB** da máquina base).
- `frankensteins-monster.map` / `frankensteins-monster-basic.map`
  — símbolos do build (o smoke test lê as variáveis por eles).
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o frankensteins-monster src/frankensteins-monster.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o frankensteins-monster-basic src/frankensteins-monster.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base (**as duas cabem**).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **28/28 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (rodada 1, 3 vidas,
  relógio de 90 s, 3 inimigos), pegar pedra na pilha, correr
  carregando, morcego voando, `Q` pulando sem cancelar e
  voltando ao chão, `Q` subindo escada carregando a pedra,
  depositar pedra na parede (+200), sexta pedra completando a
  parede com bônus e avançando para a rodada 2 (relógio menor,
  segundo morcego), poço de ácido matando, fantasma matando,
  metade do relógio marcando 50% de libertação, tempo esgotado
  soltando o monstro (perde vida, relógio zera, parede fica) e
  fogo começando no modo joystick com
  direita/cima-pula/baixo-desce-escada funcionando.
  `preview.png` e `preview-title.png` saíram daí e foram
  conferidos visualmente.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Um castelo só, de 5 andares**, com a parede de 6 pedras;
  sem variações de cenário entre rodadas — a dificuldade sobe
  pelo relógio mais curto, inimigos mais rápidos e o segundo
  morcego a partir da rodada 2.
- Os inimigos têm patrulhas simples e próprias (morcego muda
  de altura ao reentrar, aranha só sobe e desce pelo fio,
  fantasma só patrulha o andar dele), sem perseguição ao herói
  nem a IA do cartucho.
- Um único poço de ácido, no segundo andar; dá para pular por
  cima dele carregando pedra, como nas escadas.
- Morte por inimigo ou ácido mantém parede e relógio do
  monstro; morte pelo monstro solto zera o relógio e mantém a
  parede — regra própria, mais generosa que a do cartucho.
- Pontuação e tempos são próprios (pedra 50 + 200, bônus de
  500 + 10/s restante, relógio de 90 s caindo 10 s por rodada,
  vida extra aos 10000), não os números exatos do original.
- Sem a música nem os sons exatos do original; os efeitos são
  originais e simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino do relógio do monstro
  e da velocidade dos inimigos depois do primeiro teste real.

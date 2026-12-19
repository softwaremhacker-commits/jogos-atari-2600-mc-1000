# POPEYE MC-1000

Conversão homebrew inspirada no clássico do marinheiro que
coleta corações (Popeye, Atari 2600), recriada do zero em C para
o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e
sons são originais — nenhum código ou gráfico do cartucho
original (nem arte dos desenhos animados) foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva em
2026-12-18.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores do conjunto
(Donkey Kong, Pitfall! etc.): modo de jogo do MC-1000, IRQ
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
  2 cores): coração vermelho, lata de espinafre verde, notas e
  escadas amarelas e céu/água azuis precisam se distinguir de
  relance; em 2 cores item, garrafa e lata virariam a mesma
  mancha e o jogador não saberia o que pegar e do que fugir. A
  largura de 128 já comporta os 4 andares com vãos e as 6
  escadas. **CSS=0** (verde, amarelo, azul, vermelho): azul é
  céu e água, vermelho são andares, corações e vestido da
  namorada, amarelo são escadas, notas e letras, verde são
  espinafre, garrafas e a barba do rival. Sem dúvida real de
  modo, portanto uma versão só.
- A cena é desenhada uma vez por fase. Dentro da fase, só as
  entidades que mudam são apagadas e redesenhadas, com
  **save-under** (os bytes da VRAM sob cada sprite são guardados
  antes de desenhar e restaurados ao apagar); andares e escadas
  são redesenhados de tempos em tempos para curar artefato de
  save-under quando entidades se sobrepõem.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do MC-1000
na implementação de jogos**. Como ficou usado aqui:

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

## O jogo (3 fases em ciclo)

- **A casa:** 4 andares com vãos (dá para cair ao andar de
  baixo pelo vão), 6 escadas, o balcão da namorada no topo e a
  **água** embaixo. Como no original, **não há pulo**: corre,
  sobe/desce escada, cai pelos vãos e soca.
- **Fase 1 — corações:** a namorada joga **corações** que
  flutuam descendo e balançando pela casa (até 2 ao mesmo
  tempo). Colete **12** antes que algum caia na água: item na
  água **perde uma vida** (os já coletados ficam). Cada item
  vale **300 pontos**.
- **Fase 2 — notas musicais:** o mesmo, com **notas** (até 3 ao
  mesmo tempo) descendo mais rápido.
- **Fase 3 — letras HELP:** ela joga as letras **H-E-L-P** em
  ordem de aparição, três vezes (12 letras); qualquer letra no
  ar pode ser coletada. Completar fecha o ciclo, soma o bônus
  de **1000 pontos** da fase e volta aos corações com
  **dificuldade maior** (itens descem mais rápido, rival mais
  rápido, garrafas mais frequentes, com tetos).
- **O rival** persegue o marinheiro pelos andares e escadas
  (inclusive caindo pelos vãos atrás dele). Encostar nele sem
  espinafre perde vida. No mesmo andar, ele **joga garrafas**
  em arco baixo: o **soco rebate a garrafa por 100 pontos**;
  garrafa no corpo perde vida. O soco **não machuca o rival**,
  como no original.
- **Lata de espinafre:** aparece de tempos em tempos num dos
  andares. Pegar dá **força por cerca de 9 segundos** (200
  pontos, barra verde no topo, marinheiro com moldura verde
  piscando): encostar no rival **derruba ele por 1000 pontos**
  (ele foge enquanto dura o efeito e volta pelo andar de cima
  depois de alguns segundos) e garrafa é esmagada no contato.
- **3 vidas**, vida extra aos 20000 pontos, recorde guardado
  enquanto o programa estiver ligado, telas de título e fim de
  jogo. Som AY original: soco, coleta, rebate/KO, morte,
  espinafre, fase completa, garrafa e passinhos.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Correr esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Subir escada | `Q` (ou `I`) sobre a escada | cima sobre a escada |
| Descer escada | `A` sobre a escada | baixo sobre a escada |
| Socar (rebate garrafa) | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`popeye.wav`** (fita em áudio; o jogo tem
quase 15 KB, então o carregamento leva alguns minutos).

1. Copie `popeye.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `popeye.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `popeye-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`. A reserva BASIC
  **também cabe nos 16 KB** da máquina base (BSS termina em
  `0x3E9B`, folga de 356 bytes até `0x3FFF`).

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/popeye.c` — código-fonte completo e original (~1730
  linhas, com o motor reaproveitado dos portes anteriores).
- `popeye.bin` / `.cas` / `.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 15.293 bytes; BSS termina em
  `0x3CBD`, folga de 834 bytes até `0x3FFF` nos 16 KB da máquina
  base).
- `popeye-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.046 bytes; BSS em `0x3E9B`, folga de 356 bytes — **cabe
  nos 16 KB**).
- `popeye.map` / `popeye-basic.map` — símbolos do build (o smoke
  test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste e conferidas visualmente.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o popeye src/popeye.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o popeye-basic src/popeye.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base (**as duas cabem**).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **30/30 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (fase 1, 3 vidas, 12
  itens), `P` correndo, `M` socando, namorada jogando corações,
  `Q` subindo escada, coletar coração pontuando 300, rival
  jogando garrafa e o soco rebatendo (+100), pegar a lata de
  espinafre e derrubar o rival (+1000), último coração
  avançando para as notas, fase 3 jogando letras HELP e o ciclo
  fechando (fase 1, nível 2), fogo começando no modo joystick
  com direita/cima-sobe/baixo-desce escada/fogo-soca
  funcionando, coração na água perdendo vida e rival
  encostando sem espinafre perdendo vida. `preview.png` e
  `preview-title.png` saíram daí e foram conferidos
  visualmente.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Um único layout de casa** para as 3 fases (o original muda o
  cenário entre fases); muda o item jogado, a quantidade no ar e
  as velocidades. Sem trampolim, sem balde e sem escadas móveis
  do fliperama.
- A namorada fica no balcão e só mostra o item na mão antes de
  jogar; sem a animação de beijo/abraço ao completar a fase
  (há faixa "FASE COMPLETA +1000").
- As letras HELP aparecem em ordem, mas qualquer letra no ar
  pode ser coletada fora de ordem; o contador é de 12 itens por
  fase nas três fases (ritmo próprio, não o do cartucho).
- O rival persegue de forma simples (mesmo andar e escada mais
  próxima em direção ao marinheiro; foge em linha reta com
  espinafre), sem a IA completa do original; garrafa só é
  jogada no mesmo andar e em arco baixo.
- A lata de espinafre aparece em pontos fixos dos andares, em
  intervalos próprios; com espinafre, encostar já derruba o
  rival (não precisa socar).
- Sem a música de abertura nem os sons exatos do original; os
  efeitos são originais e simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade do rival,
  das garrafas e da descida dos itens depois do primeiro teste
  real.

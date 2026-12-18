# Adventure MC-1000

Porte homebrew inspirado no clássico de exploração (Adventure,
Atari 2600), recriado do zero em C para o **CCE MC-1000**
(z88dk, alvo `+mc1000`). Código, reino, desenhos e sons são
originais — nenhum código, gráfico ou mapa do cartucho original
foi copiado.

**Versão 1** — reaproveita o motor do Freeway MC-1000 v2, do
HERO MC-1000 e do River Raid MC-1000, que já funcionaram no
aparelho: leitura direta da matriz pelo AY, IRQ própria, modo
de jogo inicializado e desenho incremental (sem piscada).

Crédito: **Marcelo Coelho Silva**.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU
  à VRAM, como no Freeway v2 testado no aparelho).
- **CSS=0** (verde, amarelo, azul, vermelho) é deliberado,
  porque aqui **a cor é a mecânica**: chave e castelo
  **dourados** são amarelos, os **azuis** são azuis, os
  **vermelhos** são vermelhos, os dragões são verde, vermelho
  e amarelo e o cálice é amarelo, tudo sobre campos verdes.
  O CSS=1 (buff, ciano, magenta, laranja) não tem verde para
  o campo nem azul e vermelho verdadeiros para chaves e
  castelos, e a leitura "chave da cor do portão" se perderia.
  O herói é o quadradinho amarelo de contorno azul; os
  dragões têm sombra azul para o verde não sumir no campo.
- Tela: painel superior (pontos, vidas, nível, objeto
  carregado e nome da sala) e a sala embaixo.
- **Desenho incremental** dentro da sala: apaga só a caixa das
  entidades restaurando o fundo e redesenha herói, dragões,
  morcego e objetos; a troca de sala redesenha a cena. No
  labirinto escuro, só o **círculo de luz** ao redor do herói
  é redesenhado (apaga o disco anterior em azul e pinta o
  novo) — a tela inteira nunca é apagada por quadro.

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

Você é o quadradinho explorando um reino de **20 salas**
interligadas: 3 castelos (dourado, azul e vermelho, cada um
com exterior, portão de grades e interior), campos, um rio e
um **labirinto de 6 salas escuras** mais a sala secreta.
Objetivo: encontrar o **cálice encantado** e trazê-lo de volta
ao **castelo dourado**.

- **Um objeto por vez.** Encostar num objeto pega; o **fogo
  solta** o objeto carregado. Para trocar, solte o atual antes.
- **Chaves coloridas abrem o castelo da mesma cor**: encoste no
  portão carregando a chave e ele abre (e fica aberto). A chave
  amarela está no campo sul, a azul no campo nordeste e a
  vermelha na sala secreta, atrás de uma parede.
- **Espada** (no rio): encostar num dragão com ela mata o
  dragão (100 pontos). Os dragões fogem da espada — encurrale.
- **Ímã** (dentro do castelo azul): atrai os objetos da sala
  em direção a você, inclusive através de paredes internas.
- **Ponte** (no labirinto escuro): solte-a encostada numa
  parede interna e atravesse sobre ela; pegue do outro lado.
  É o caminho para a chave vermelha.
- **Cálice** (dentro do castelo vermelho): pegar vale 100
  pontos; entrar com ele no castelo dourado vence (500).
- **3 dragões** (verde no leste, vermelho no oeste, amarelo
  guardando o castelo vermelho) perseguem você na mesma sala e
  vagam pelo reino entre salas. Sem espada, encostar num
  dragão **engole** você: perde uma vida, solta o objeto onde
  morreu e renasce no exterior do castelo dourado, piscando
  invulnerável por instantes. Dragão morto renasce em casa
  depois de ~90 s. **3 vidas**; acabando, fim de jogo.
- **Morcego**: voa pelo reino, **rouba** o objeto que tocar e
  **troca** pelo que estiver carregando — inclusive o seu, se
  encostar em você. Ele não entra nos interiores dos castelos
  nem na sala secreta, para nenhum objeto essencial ficar
  preso onde você não alcança.
- **Labirinto escuro**: só um círculo de luz ao redor do herói;
  algumas saídas não são recíprocas (entrar por um lado e sair
  pelo outro não devolve ao mesmo lugar), como no original.
- **Pontos**: abrir castelo 50, matar dragão 100, pegar o
  cálice 100, vencer 500. Recorde guardado enquanto o programa
  estiver ligado.
- **Dificuldade**: um reino só (no lugar dos 3 níveis do
  original); a cada vitória o **nível sobe** e dragões e
  morcego ficam mais rápidos, com o reino e os objetos de
  volta aos lugares iniciais.
- Som AY original: pegar/soltar objeto, arpejo do portão,
  guincho do morcego, dragão morto, morte e fanfarra da
  vitória.

Roteiro de uma vitória possível (sem contar o morcego
bagunçando): chave amarela no campo sul → espada no rio →
chave azul no nordeste → ímã no castelo azul (opcional) →
ponte no labirinto escuro → chave vermelha na sala secreta →
cálice no castelo vermelho → castelo dourado.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover | `Q` sobe, `A` desce, `O`/`P` lados (ou `I`/`Y`/`1`) | direções (ou `I`/`Y`/`1`) |
| Soltar o objeto | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Diagonal funciona nos dois modos. Não misture os modos no meio
da partida: no modo teclado o "baixo" do joystick é o `Q`
(subir), e no modo joystick o `Q` desce.

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`adventure.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `adventure.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `adventure.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta — é esperado, não é falha.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `adventure-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e,
  no prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME, `.wav`.

## Arquivos

- `src/adventure.c` — código-fonte completo e original
  (1.630 linhas).
- `adventure.bin` / `adventure.cas` / `adventure.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.497 bytes;
  BSS termina em `0x3D89`, folga de pilha até `0x3FFF` nos
  16 KB).
- `adventure-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.250 bytes; BSS termina em `0x3F67`).
- `adventure.map` / `adventure-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`). Usa
  `-pragma-define:CRT_ENABLE_STDIO=0` (o jogo não usa stdio;
  sem isso o binário não cabe nos 16 KB).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste (na prévia do jogo, dragão e
  morcego foram plantados na sala do castelo dourado pelo
  teste para aparecerem na foto).

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o adventure src/adventure.c
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o adventure-basic src/adventure.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e fim do BSS
  conferidos contra os 16 KB nas duas.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **40/40 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado, sala desenhada,
  `P`/`O`/`Q`/`A` movendo nos 4 sentidos, portão dourado
  fechado barrando sem a chave, navegação de verdade até o
  campo sul pegando a chave amarela, fogo soltando e repegando,
  chave abrindo o castelo e entrando, dragão de outra sala não
  vazando no desenho, espada plantada matando dragão plantado
  e pontuando, um objeto por vez, dragão engolindo e
  renascendo com uma vida a menos, morcego plantado roubando
  a chave, ímã atraindo objeto da sala, parede da sala secreta
  barrando sem ponte e ponte soltada junto à parede
  atravessando até a chave vermelha, navegação de verdade até
  o labirinto escuro com tela azul e círculo de luz, cálice
  vencendo no castelo dourado e nível subindo, fogo começando
  no modo joystick com as 4 direções.
  `preview.png` e `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e flicker no aparelho, teclado e
  joystick de tela no MAME4droid de verdade, e a partida
  completa de vitória jogada do início ao fim sem plantar
  objetos (o roteiro foi conferido por trechos) — é o teste do
  Marcelo. Se algo parecer errado, uma foto da tela ajuda a
  diagnosticar.

## Limitações e próximos passos

- **Um reino de 20 salas** no lugar dos 3 níveis/variações do
  original; a variação é o nível de dificuldade que sobe a
  cada vitória (dragões/morcego mais rápidos), com o mesmo
  reino e os objetos nos mesmos lugares iniciais.
- Portões **ficam abertos** depois de destrancados (não fecham
  atrás de você) e o herói tem **3 vidas** com renascimento no
  castelo dourado, em vez do ressuscitar manual do original.
- Dragões atravessam obstáculos internos das salas (não entram
  nos interiores nem na sala secreta) e o morcego também não
  entra nesses lugares — cortes para não prender objeto
  essencial onde o herói não alcança.
- O ímã atrai só objetos **da mesma sala**; a ponte só
  atravessa **paredes internas** (não bordas nem portões).
- Salas são retangulares com obstáculos em bloco, sem os
  formatos variados de parede do original; quadro em torno de
  20 fps com compensação por `dt`, menos suave que os 60 fps
  do original.
- Placar limitado a 30000 pontos (int de 16 bits).
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade dos
  dragões/morcego e do círculo de luz depois do primeiro teste
  real, e variações do reino (objetos em lugares sorteados)
  nos níveis seguintes se sobrar espaço.

# Seaquest MC-1000

Conversão homebrew inspirada no clássico submarino de resgate
(Seaquest, Atari 2600, nº 22 do catálogo Top 100), recriada do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Conjunto **MC 1000 Software**,
pedido de Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!): modo de jogo do MC-1000, IRQ própria de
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
  2 cores): a cena é cor pura — **CSS=0** (verde, amarelo, azul,
  vermelho) dá água azul, submarino amarelo, tubarões verdes,
  submarinos inimigos e mergulhadores vermelhos, céu e areia
  amarelos. Amigo, inimigo e resgatado se distinguem de relance
  pela cor. O RG6 daria resolução horizontal que este jogo não
  pede (sprites grandes de 20 px, sem linhas finas nem mira) e
  tiraria justamente a cor que separa os papéis. Não houve
  dúvida real entre os modos, então só existe a versão CG6.
- **Desenho incremental:** o fundo (céu, ondas, água, algas,
  areia) é desenhado uma vez; a cada quadro só os retângulos das
  entidades são apagados, repondo a faixa de fundo correspondente
  (céu/água/areia), e redesenhados na posição nova. Nada de
  apagar a tela toda a cada quadro.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100 e recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Navegue em 8 direções** sob o mar e dispare **torpedos** na
  direção para a qual o submarino está virado (até 2 torpedos
  seus por vez). **Tubarões** (verdes, ondulando) valem **25**
  pontos; **submarinos inimigos** (vermelhos, que também atiram
  torpedos em você) valem **50**.
- **Resgate mergulhadores encostando neles**, até **6 a bordo**
  (os ícones no canto do HUD mostram quantos). Com 6 a bordo,
  encostar não resgata mais — é hora de subir.
- **Oxigênio** (barra "AR" no HUD) cai o tempo todo sob o mar:
  cerca de **43 segundos** na fase 1, menos nas fases seguintes,
  com aviso sonoro quando está acabando. Zerou, perde uma vida.
- **Suba à superfície para entregar e respirar:** com pelo menos
  1 mergulhador a bordo, a entrega é automática ao emergir e
  vale **50 pontos por mergulhador na fase 1, +50 por fase**
  (100 na fase 2, 150 na fase 3, …, teto de 500), **mais um
  bônus igual ao oxigênio restante** no momento da entrega. O
  oxigênio reabastece enquanto você estiver na superfície; pode
  mergulhar de volta quando quiser, mesmo com o tanque parcial.
- **Regra declarada da subida vazia: subir à superfície sem
  nenhum mergulhador a bordo custa uma vida** (aviso "SEM
  MERGULHADOR!"). Para não punir um toque acidental na linha da
  água, há uma carência de meio segundo emergindo: mergulhar de
  volta nesse intervalo cancela a entrega/penalidade.
- **Fases:** a cada **6 mergulhadores entregues** avança uma
  fase — inimigos mais rápidos, em maior número simultâneo
  (2 + fase, até 6), nascendo com mais frequência, atirando mais
  e oxigênio caindo mais rápido. **Vida extra a cada 10.000
  pontos.** Começa com 3 vidas; ao morrer (colisão, torpedo
  inimigo, sem oxigênio ou subida vazia) renasce no centro com
  tanque cheio, alguns segundos de invulnerabilidade piscando e
  **mantendo os mergulhadores que estavam a bordo**. Recorde
  guardado enquanto o programa estiver ligado; telas de título
  e fim de jogo.
- Som AY original: torpedo, resgate, entrega, explosão, aviso de
  oxigênio, respingo, vida extra/fase e fim de jogo.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Navegar (8 direções) | `Q`/`A` cima/baixo, `O`/`P` lados (ou `I`/`Y`/`1`) | direções (ou `I`/`Y`/`1`) |
| Disparar torpedo | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Diagonais funcionam (duas direções juntas). Não misture os
modos no meio da partida: no modo teclado, `Q` sobe; no modo
joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`seaquest.wav`** (fita em áudio; o jogo tem
quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `seaquest.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `seaquest.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `seaquest-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Arquivos

- `src/seaquest.c` — código-fonte completo e original
  (~1.700 linhas, com o motor reaproveitado dos portes
  anteriores).
- `seaquest.bin` / `seaquest.cas` / `seaquest.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.506 bytes; BSS
  termina em `0x3D92`, folga de 622 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `seaquest-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.259 bytes; BSS até `0x3F70`).
- `seaquest.map` / `seaquest-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o seaquest src/seaquest.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o seaquest-basic src/seaquest.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **35/35 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado, navegação nas 4
  direções e na diagonal, tiro, oxigênio caindo, resgate
  encostando, teto de 6 a bordo, entrega de 3 pontuando com
  placar espelhado, reabastecimento na superfície, penalidade
  da subida vazia, morte por oxigênio zerado, torpedo acertando
  o tubarão, colisão fatal, avanço para a fase 2 ao entregar o
  6º, fogo começando no modo joystick com direita/baixo/cima e
  tiro funcionando, fim de jogo e reinício. `preview.png` e
  `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Subida vazia custa uma vida** (regra declarada acima), com
  carência de meio segundo para mergulhar de volta e cancelar;
  no original a penalidade é sobre mergulhadores, aqui ela é
  direta na vida para a regra ficar inequívoca no HUD.
- Sem o submarino de patrulha da superfície do original: a
  superfície é sempre segura para entregar e respirar (o risco
  é só subir vazio ou ficar sem ar no caminho).
- Mergulhadores não são capturados nem atingidos por inimigos;
  eles só nadam até sair da tela se não forem resgatados.
- Ao morrer, os mergulhadores a bordo são mantidos (não se
  perde o resgate em andamento, só a vida).
- Um jogador só, sem variações de dificuldade por chave; a
  dificuldade sobe só pelas fases.
- Sem os sons de ambiente do original; os efeitos são originais
  e simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: patrulha na superfície e ajuste
  fino de velocidade/oxigênio depois do primeiro teste real.

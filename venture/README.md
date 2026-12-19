# VENTURE MC-1000

Conversão homebrew inspirada no clássico do salão das câmaras
(Venture, Atari 2600, Coleco), recriada do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos,
câmaras e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Conjunto **MC 1000 Software**,
pedido de Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Berzerk): modo de jogo do MC-1000, IRQ própria de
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
  2 cores): neste jogo a cor identifica tudo de relance — salão
  e câmaras azuis com paredes amarelas, portas vermelhas
  (verdes quando a câmara já foi limpa), tesouro
  amarelo/vermelho, monstros de três cores, aventureiro de
  chapéu verde e o Hallmonster amarelo de olhos vermelhos. Em
  2 cores porta, tesouro, monstros e Hallmonster virariam a
  mesma tinta e o mapa perderia a leitura. A resolução menor
  não atrapalha: as câmaras são de corredores largos. **CSS=0**
  (verde, amarelo, azul, vermelho) foi escolhido
  deliberadamente por dar o fundo mais escuro (azul) e as cores
  de perigo (vermelho/amarelo); o CSS=1 (buff, ciano, magenta,
  laranja) daria fundo magenta ou claro.
- A cena é desenhada uma vez, na entrada do salão/câmara.
  Dentro dela, só as entidades são apagadas e redesenhadas, com
  **save-under** (os bytes da VRAM sob cada sprite são guardados
  antes de desenhar e restaurados ao apagar) — nada de apagar a
  tela toda a cada quadro.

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
  `MC_SCOREA` (pontos/10, saturado em 255).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **O salão** tem **6 portas numeradas** (1–3 em cima, 4–6
  embaixo), cada uma para uma câmara. Porta **vermelha** é
  câmara por limpar; porta **verde** já foi limpa e não reabre.
  O HUD mostra pontos, nível, vidas, salas limpas (`SALAS n/6`)
  e monstros vivos na câmara (`MON`); carregando o tesouro, o
  baú aparece no canto do HUD.
- **Dentro da câmara**, pegue o **tesouro** e saia pela porta
  verde de baixo com ele para limpar a câmara. Sair sem o
  tesouro não limpa nada (e os monstros voltam na próxima
  entrada); morrer carregando o tesouro também o perde. Cada
  câmara tem obstáculos próprios (prateleiras, cruz, zigue-zague
  etc.), todos com passagem.
- **Monstros perseguem** o aventureiro contornando os
  obstáculos deslizando pelas paredes; encostar mata. São de
  três cores, de 3 a 5 por câmara (mais nas câmaras 5–6 e do
  nível 2 em diante).
- **Tiro só na horizontal**, como no original de 2600: o fogo
  atira para a esquerda ou para a direita, conforme o lado
  apontado — apontar para cima/baixo não muda a direção do
  tiro. Um tiro por vez, e **no salão não há tiro**.
- **Hallmonster**: quem demora no salão (cerca de 21 s no
  nível 1, caindo até 12 s) é perseguido pelo Hallmonster,
  invencível, que atravessa os pilares e acelera com o tempo.
  Entrar numa câmara o faz sumir e zera o relógio do salão.
- **Limpar as 6 câmaras avança de nível**, com monstros mais
  rápidos (e mais deles), Hallmonster chegando mais cedo e
  tesouro valendo mais. **3 vidas**; ao morrer, renasce no
  salão com as câmaras limpas preservadas e breve
  invulnerabilidade piscando.
- **Pontos**: 100 por monstro, tesouro 200 (+50 por nível) e
  1000 de bônus ao limpar o nível.
- Som AY original: tiro, explosão do monstro, tesouro/porta,
  morte e alarme de entrada do Hallmonster.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover (8 direções) | `Q` cima, `A` baixo, `O` esquerda, `P` direita (combinações = diagonais) | direções do joystick (combinações = diagonais) |
| Atirar (só horizontal, nas câmaras) | `M` ou espaço (+ `O`/`P` p/ o lado) | botão de fogo (+ esquerda/direita p/ o lado) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`venture.wav`** (fita em áudio; o jogo tem
quase 14 KB, então o carregamento leva alguns minutos).

1. Copie `venture.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `venture.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `venture-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/venture.c` — código-fonte completo e original (~1695
  linhas, com o motor reaproveitado dos portes anteriores).
- `venture.bin` / `venture.cas` / `venture.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 13.817 bytes; BSS
  termina em `0x36F9`, folga de 2.310 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `venture-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (13.570 bytes; BSS até `0x38D7`, folga de 1.833 bytes — **a
  reserva também cabe nos 16 KB**).
- `venture.map` / `venture-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o venture src/venture.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o venture-basic src/venture.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **36/36 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (salão, nível 1,
  3 vidas), salão desenhado, movimento nas 4 direções, fogo sem
  tiro no salão, porta entrando na câmara 1 com monstros e
  tesouro, tiro só na horizontal (inclusive apontando para
  cima), tiro matando monstro (+100, placar espelhado), pegar o
  tesouro (+200), sair com ele limpando a câmara e a porta
  verde não reabrindo, sair sem tesouro não limpando, monstro
  matando e renascimento no salão com as limpas preservadas,
  Hallmonster aparecendo pelo temporizador, matando ao
  encostar e sumindo ao entrar na câmara, última câmara
  avançando de nível (+1000) com mais monstros e mais rápidos,
  e fogo começando no modo joystick com direita/baixo/tiro
  horizontal. `preview.png` e `preview-title.png` saíram daí
  (a prévia guarda o melhor quadro de uma janela) e foram
  conferidos visualmente.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **6 câmaras por nível**, com obstáculos fixos por câmara (os
  mesmos a cada nível; o que muda é quantidade/velocidade dos
  monstros, o relógio do Hallmonster e o valor do tesouro). O
  original tem outro arranjo de salão/câmaras.
- Os monstros perseguem deslizando pelos obstáculos, sem
  pathfinding de verdade: podem ficar presos num canto por um
  tempo (tentam o lado alternando) e podem se sobrepor uns aos
  outros.
- O Hallmonster atravessa os pilares do salão e o relógio dele
  zera a cada volta ao salão — demorar dentro da câmara não o
  atrai.
- Câmara limpa não reabre, não há vida extra nem recorde
  exibido, e os valores de pontos são próprios desta conversão.
- Sprites de um quadro só, com balanço de 1 px para animar
  (sem ciclo de pernas).
- O quadro é pesado (várias entidades): a velocidade é mantida
  por compensação de dt, mas a taxa de quadros fica abaixo dos
  30 fps nominais. Ajuste fino de ritmo depois do primeiro
  teste real.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: variar os obstáculos por nível,
  vida extra/recorde se sobrar espaço e ajuste de velocidade
  dos monstros/Hallmonster depois do teste no aparelho.

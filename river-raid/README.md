# River Raid MC-1000

Porte homebrew inspirado no clássico voo sobre o rio (River
Raid, Atari 2600), recriado do zero em C para o **CCE MC-1000**
(z88dk, alvo `+mc1000`). Código, desenhos, rio e sons são
originais — nenhum código ou gráfico do cartucho original foi
copiado.

**Versão 1** — reaproveita o motor do Freeway MC-1000 v2 e do
HERO MC-1000, que já funcionaram no aparelho: leitura direta da
matriz pelo AY, IRQ própria, modo de jogo inicializado e desenho
incremental (sem piscada).

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU
  à VRAM, como no Freeway v2 testado no aparelho).
- **CSS=0** (verde, amarelo, azul, vermelho) escolhido para o
  rio: verde é a margem e a ilha, azul é a água, amarelo é o
  avião, o posto e o HUD, vermelho são os inimigos, a ponte e
  as explosões. O CSS=1 (buff, ciano, magenta, laranja) não tem
  verde nem azul de verdade para margem e água.
- Tela: painel superior (pontos, fase, vidas), faixa do rio
  de 152 linhas e painel de combustível embaixo, com o medidor
  amarelo que fica vermelho abaixo de 25.
- **Desenho incremental**: o rio rola deslocando a VRAM da
  faixa de jogo com `LDDR` em passos acumulados de 4 px e
  desenhando só as linhas novas do topo (renderizador de spans
  em assembly: margem/água/ilha/água/margem por linha). As
  entidades apagam restaurando o fundo salvo sob elas
  (save-under) antes do deslocamento. A ponte é parte do
  fundo: entra pelas linhas do topo e, ao ser destruída, só as
  linhas do tabuleiro são refeitas. Redesenhar a faixa inteira
  a cada quadro custava ~600 mil ciclos e derrubava o jogo a
  ~3 fps no emulador; com o desenho incremental o quadro fica
  em torno de 15–20 fps, com compensação por `dt`.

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

- Avião sobre um **rio que rola**, com margens irregulares e
  **ilhas** ocasionais. A geometria é gerada por trechos com
  interpolação (centro e largura variam suavemente); perto da
  saída e da ponte o rio é reto.
- **Velocidade controlada pelo jogador**: cima acelera (rola
  até 5 px/quadro e o avião sobe na tela), baixo freia
  (1 px/quadro, avião desce), neutro 2 px/quadro. Acelerar
  encurta o tempo até a ponte, mas as curvas chegam mais
  rápido; frear dá tempo de mirar e de reabastecer.
- Inimigos: **barcos** (30 pontos) patrulhando o canal,
  **helicópteros** (60) mais rápidos, **aviões** (100)
  cruzando o rio em alta velocidade e **tanques** (250) parados
  nas margens. Tiro com fogo, até 2 mísseis na tela.
- **Combustível** drena com o tempo (medidor embaixo, aviso
  sonoro abaixo de 25). Passar sobre o **posto** (amarelo, com
  `F`) reabastece enquanto sobrevoa — quanto mais devagar,
  mais enche. Atirar no posto o destrói: 80 pontos, mas fica
  sem reabastecer. Combustível zerado perde uma vida.
- A **ponte** fecha cada fase: só passa destruindo-a
  (500 pontos). Bater na ponte intacta perde uma vida.
- Colisão com margem, ilha ou inimigo perde uma vida e volta
  ao **início da fase** (logo depois da ponte anterior), com
  combustível cheio e alguns segundos de invulnerabilidade
  piscando. 3 vidas iniciais; **vida extra a cada 10000
  pontos**. Recorde guardado enquanto o programa estiver
  ligado.
- Fases seguintes: inimigos mais densos, aviões mais
  frequentes e rápidos, helicópteros mais rápidos a partir da
  fase 5 e drenagem de combustível um pouco maior a partir da
  fase 4.
- Som AY original: zumbido do motor que sobe com a velocidade,
  tiro, explosão, morte, fanfarra da ponte/vida extra e bip de
  combustível baixo/reabastecimento.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Acelerar (segurar) | `Q` (ou `I`) | cima (ou `I`) |
| Frear (segurar) | `A` | baixo |
| Esquerda / direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Tiro | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`river-raid-mc1000.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `river-raid-mc1000.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `river-raid-mc1000.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta — é esperado, não é falha.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `river-raid-mc1000-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e,
  no prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME, `.wav`.

## Arquivos

- `src/river.c` — código-fonte completo e original.
- `river.bin` / `river.cas` / `river.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 15.481 bytes; BSS termina em
  `0x3D79`, folga de pilha até `0x3FFF` nos 16 KB).
- `river-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.234 bytes; BSS termina em `0x3F57`).
- `river.map` / `river-basic.map` — símbolos do build (o smoke
  test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`). Usa
  `-pragma-define:CRT_ENABLE_STDIO=0` (o jogo não usa stdio;
  sem isso o binário não cabe nos 16 KB).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `tests/gen_sprites.py` — gera os sprites 2bpp a partir dos
  mapas de caracteres originais.
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o river src/river.c
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o river-basic src/river.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e fim do BSS
  conferidos contra os 16 KB nas duas.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **31/31 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado, geometria do rio sana
  (margens/ilhas), `P`/`O` movendo, `Q` acelerando sem cancelar,
  `A` freando, `M` atirando, combustível drenando, rio rolando,
  barco plantado destruído e pontuando, posto plantado
  reabastecendo ao sobrevoar, ponte destruída (500 pontos) e
  travessia avançando para a fase 2, colisão com a margem e
  combustível zerado tirando vida, fogo começando no modo
  joystick com direita/cima/baixo funcionando.
  `preview.png` e `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e flicker no aparelho, teclado e
  joystick de tela no MAME4droid de verdade — é o teste do
  Marcelo. Se algo parecer errado, uma foto da tela ajuda a
  diagnosticar.

## Limitações e próximos passos

- Um jogador só (o original também é de um jogador por vez).
- Tanques nas margens **não atiram** nesta versão (no original
  eles atiram nas fases avançadas); valem 250 pontos e são
  obstáculo de margem. Foi o corte que fez o jogo caber nos
  16 KB junto com o desenho incremental.
- Sem árvores/arbustos decorativos nas margens nem marolas na
  água (cortados pelo mesmo orçamento); o rio é margem verde,
  ilha verde e água azul.
- Quadro em torno de 15–20 fps no emulador genérico (a rolagem
  da VRAM em passos de 4 px é o custo dominante); a velocidade
  do jogo é compensada por `dt`, mas o movimento é menos suave
  que os 60 fps do original.
- Placar limitado a 30000 pontos (int de 16 bits); vida extra
  aos 10000, 20000 e 30000.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: tanques atirando nas fases
  avançadas se sobrar espaço, decoração das margens, e ajuste
  fino de velocidade/densidade/combustível depois do primeiro
  teste real.

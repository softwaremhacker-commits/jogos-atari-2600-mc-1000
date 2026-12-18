# Yars' Revenge MC-1000

Conversão homebrew inspirada no clássico da mosca Yar contra o
Qotile (Yars' Revenge, Atari 2600), recriada do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Sequência 02 do conjunto **MC 1000 Software**
(nº 6 do catálogo dos 100 principais do Atari 2600), pedido de
Marcelo Coelho Silva em 2026-12-18.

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
  2 cores): a cena é de objetos grandes numa tela só, sem
  linhas finas que pedissem resolução horizontal, e a leitura
  do jogo é por cor — **CSS=0** (verde, amarelo, azul,
  vermelho) dá o fundo azul do espaço, a zona neutra verde
  cintilante, o Yar amarelo, o Qotile e o tiro guiado
  vermelhos e o escudo mudando de cor a cada fase. Em RG6 tudo
  viraria branco sobre preto e o escudo não mudaria de cor
  entre fases. Não houve dúvida real entre os modos.
- **Desenho incremental:** a cena (estrelas, zona neutra,
  escudo, HUD) é desenhada uma vez por fase; as entidades
  (Yar, Qotile/redemoinho, tiro guiado, tiro normal, Zorlon)
  usam **save-under** (os bytes da VRAM sob cada sprite são
  guardados antes de desenhar e restaurados ao apagar), as
  células do escudo são redesenhadas só quando somem ou quando
  o escudo oscila, e a zona neutra só cintila a cada 4 quadros.
  Nada de apagar a tela toda a cada quadro.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo
  de jogo em `0x0100`–`0x01FF`. Cabe na máquina base de 16 KB
  (binário de 14.283 bytes, BSS até `0x38CB`).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA`/`MC_SCOREB` (pontos/100 e recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio
  do quadro. A IRQ de 368 Hz é própria (só conta ticks) e
  entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- A **mosca Yar** voa à esquerda; no meio fica a **zona neutra**
  verde cintilante: dentro dela o tiro guiado e o redemoinho
  **não matam**, mas também **não dá para atirar** (nem o tiro
  normal, nem o Zorlon).
- À direita, um **escudo de 6×14 células** protege o **Qotile**.
  O **tiro normal** (um por vez) corrói o escudo **célula a
  célula** (70 pontos por célula) e pode derrubar o tiro
  guiado (200 pontos), mas **não mata o Qotile**.
- **Encostar no escudo come células** (100 pontos cada, uma a
  cada 5 passos) e **carrega o canhão Zorlon** — o HUD mostra
  "ZORLON!". Apertar o fogo dispara o Zorlon da borda esquerda,
  na altura do Yar: é um **tiro único que atravessa tudo**,
  destruindo as células no caminho, e mata o Qotile (1.000
  pontos) ou o redemoinho (2.000). **Mas ele também mata o
  Yar**: depois de disparar, saia da linha do canhão (há um
  tempo de graça curto) ou refugie-se na zona neutra.
- O Qotile dispara o **tiro guiado**, que persegue o Yar com
  curva limitada e sobrevoa o escudo; de tempos em tempos ele
  pisca em aviso e vira **redemoinho (Swirl)**, voando em
  direção ao Yar com leve correção de rota. Se o redemoinho
  errar e sair pela esquerda, o Qotile volta. Encostar no
  Qotile também mata.
- **3 vidas**, renascimento à esquerda com invulnerabilidade
  piscando (o Zorlon próprio ignora essa invulnerabilidade) e
  **vida extra a cada 10.000 pontos**. Recorde guardado
  enquanto o programa estiver ligado.
- **Fases:** a cada Qotile destruído, o escudo volta com outra
  **cor e forma** (bloco cheio vermelho → furos verdes →
  cunha amarela → colunas vermelhas, repetindo), o tiro guiado
  fica mais rápido, o redemoinho vem mais cedo e mais rápido
  e, da **fase 3** em diante, o escudo **oscila na vertical**.
- Som AY original: tiro, comer célula, Zorlon, célula
  destruída, aviso do redemoinho, explosões, morte, vida extra
  e fanfarra de fase.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Voar | `Q`/`A` cima/baixo, `O`/`P` lados (ou `I`/`Y`/`1`) | direções (ou `I`/`Y`/`1`) |
| Atirar / disparar o Zorlon | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Diagonais funcionam (duas direções juntas). Não misture os
modos no meio da partida: no modo teclado, `Q` sobe; no modo
joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`yars.wav`** (fita em áudio, carregamento
de cerca de **2 min 30 s**).

1. Copie `yars.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione `yars.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `yars-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para um MC-1000 real, recompilar sem esse flag.

## Arquivos

- `src/yars.c` — código-fonte completo e original (~1.700
  linhas, com o motor reaproveitado dos portes anteriores).
- `yars.bin` / `yars.cas` / `yars.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 14.283 bytes; BSS termina em
  `0x38CB`, folga de 1.844 bytes até `0x3FFF` nos 16 KB da
  máquina base).
- `yars-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (14.036 bytes; BSS até `0x3AA9`).
- `yars.map` / `yars-basic.map` — símbolos do build (o smoke
  test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste (CG6, ×4).

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o yars src/yars.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o yars-basic src/yars.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **35/35 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título desenhado, `M` começando no modo teclado com 3 vidas/
  fase 1/escudo cheio (84 células), voo nos 4 sentidos no
  teclado, tiro normal corroendo célula e pontuando, zona
  neutra impedindo atirar e protegendo do tiro guiado, comer
  célula carregando o Zorlon, Zorlon atravessando o escudo e
  matando o Qotile com avanço de fase, Zorlon matando o
  próprio Yar que ficou na linha, redemoinho em aviso/voo/
  choque, fogo começando no modo joystick com as 4 direções
  (bit Q como baixo) e tiro, tiro guiado matando fora da zona
  neutra, vida extra aos 10.000, placar espelhado em
  `MC_SCOREA`, fim de jogo e nova partida.
  `preview.png` e `preview-title.png` saíram daí (guardando o
  melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de
  tela no MAME4droid de verdade — é o teste do Marcelo. Se
  algo parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Um jogador só**; sem as variações de dificuldade do
  cartucho (escudo girando/regenerando, redemoinho guiado
  atrás do Yar o tempo todo). Aqui o escudo oscila na vertical
  da fase 3 em diante e o redemoinho corrige a rota só um
  pouco.
- O Qotile fica fixo na vertical, atrás do escudo; o tiro
  guiado sobrevoa o escudo e o redemoinho também é barrado
  pela zona neutra (no original a proteção é contra o tiro
  guiado).
- Comer é limitado a **1 célula a cada 5 passos** e o Yar pode
  atravessar o escudo comendo um túnel — encostar no Qotile do
  outro lado mata.
- O Zorlon viaja a 2 px/passo (~60 px/s) com 9 passos de graça
  antes de poder acertar o Yar; os valores de pontos são
  próprios (célula atirada 70, comida 100, tiro guiado 200,
  Qotile 1.000, redemoinho 2.000, vida extra a cada 10.000).
- Sem a trilha/efeitos do original; os sons são originais e
  simples. O fundo é azul (o CG6/CSS=0 não tem preto).
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidades depois
  do primeiro teste real e, se o Marcelo quiser, escudo
  regenerando nas fases altas.

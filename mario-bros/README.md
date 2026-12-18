# Mario Bros. MC-1000

Conversão homebrew inspirada no clássico do esgoto de
plataformas (Mario Bros., Atari 2600), recriada do zero em C
para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original (nem arte da Nintendo) foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Joust,
Beamrider): modo de jogo do MC-1000, IRQ própria de 368 Hz só
contando ticks, leitura direta da matriz pelo AY-3-8910
(reescrevendo o registrador de direção a cada varredura), modo
de entrada escolhido por quem começa, desenho incremental sem
apagar a tela, temporização compensada por dt, página de
variáveis do modo de jogo reinicializada com placar espelhado
e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): a cena é de tela única e o que decide a leitura do
  jogo é a cor — tartaruga (verde), caranguejo (vermelho),
  mosca (amarelo/verde), bola de fogo (vermelho/amarelo),
  moeda (amarela), canos (verdes), bloco POW (amarelo/vermelho)
  e o jogador (vermelho/amarelo/verde) precisam se distinguir
  de relance sobre o fundo azul do esgoto. O RG6 daria o dobro
  de resolução horizontal que a cena não pede e tiraria
  justamente essa leitura por cor (todos os bichos ficariam
  iguais). **CSS=0** (verde, amarelo, azul, vermelho) foi
  escolhido deliberadamente por esse conjunto; o CSS=1 (buff,
  ciano, magenta, laranja) foi descartado: o esgoto ficaria
  ciano e os canos perderiam o verde.
- O esgoto é desenhado uma vez por fase; dentro dele, só as
  entidades que mudam de posição/quadro são apagadas e
  redesenhadas, com **save-under** (os bytes da VRAM sob cada
  sprite são guardados antes de desenhar e restaurados ao
  apagar) — nada de apagar a tela toda a cada quadro. Os
  sprites são guardados sem máscara (o azul do fundo é a cor
  transparente e a máscara é derivada no blit), o que ajudou o
  jogo a caber nos 16 KB.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100, pois aqui o placar passa
  de 255 dezenas).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- Você é o encanador de boné vermelho no esgoto de plataformas
  e canos laterais. Corre com aceleração e derrapagem, pula um
  andar de altura (controle no ar é fraco, como no clássico) e
  **não pode encostar nos bichos andando** — encostar custa uma
  vida.
- **Os bichos saem dos canos de cima**, andam pelas plataformas,
  caem de andar em andar e, se chegarem ao chão, **saem pelos
  canos de baixo e voltam pelos de cima mais rápidos** (a
  velocidade geral sobe a cada saída, até um teto, e zera a cada
  fase).
- **Bater por baixo da plataforma** onde o bicho está em pé
  **vira o bicho de cabeça para baixo**; aí é só **encostar
  para chutar** para fora da tela: **800 pontos**, em cadeia até
  3200 por chutes seguidos. Se demorar cerca de 7 segundos, o
  bicho se desvira sozinho, mais rápido e vindo na sua direção.
  Bater de novo por baixo num bicho já virado também o desvira
  — cuidado.
- **Tartarugas** viram com um golpe. **Caranguejos** precisam de
  **dois golpes**: o primeiro só o enfurece (fica mais rápido),
  o segundo vira. **Moscas** andam pulando de pouso em pouso e
  **só viram quando estão pousadas** — batida com ela no ar não
  faz nada.
- **Bolas de fogo** saem dos canos de cima quicando na diagonal
  pela tela; encostar mata. Dá para destruí-las (**200 pontos**)
  batendo por baixo da plataforma quando elas passam logo acima
  dela, ou com o POW. A primeira aparece uns 25 segundos depois
  do início da fase e outra volta a cada ~20 segundos; a
  velocidade sobe com a fase.
- **Moeda bônus**: de tempos em tempos uma moeda sai do cano,
  anda pelas plataformas como um bicho e sai pelo cano de baixo
  se ninguém pegar. Recolher vale **800 pontos**.
- **Bloco POW** pendurado sob a plataforma central, com **3
  usos** (o número aparece no bloco e no HUD): bater nele por
  baixo **vira todos os bichos pousados** de uma vez (inclusive
  caranguejo, direto) e destrói a bola de fogo; mosca no ar não
  é atingida. Esgotados os usos, o bloco some; ele se renova a
  cada 5 fases.
- **Fases crescentes**: a fase 1 tem 4 tartarugas; cada fase
  soma um bicho na fila (até 9), os caranguejos entram na fase
  2, as moscas na fase 4 e todos andam mais rápido conforme a
  fase sobe. No máximo **4 bichos em cena** por vez (a moeda
  ocupa uma vaga).
- **Fase bônus de moedas** a cada 3 fases (3, 6, 9…): 10 moedas
  espalhadas pelas plataformas e **20 segundos** para recolher
  (o contador aparece no lugar do POW no HUD), **500 pontos**
  por moeda e **2000** de bônus se pegar todas. Sem bichos e
  sem morrer nessa fase.
- **3 vidas**, vida extra a cada **20000 pontos**, recorde
  guardado enquanto o programa estiver ligado; telas de título
  e fim de jogo. Som AY original: pulo, batida, virar, chute,
  moeda, POW, bola de fogo, morte e fase.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Pular | `M` ou espaço (ou `Q`/`I`) | botão de fogo (ou cima/`I`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
pula; no modo joystick, o mesmo ponto elétrico é o "baixo"
(sem função neste jogo).

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`mariobros.wav`** (fita em áudio; o jogo tem
quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `mariobros.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `mariobros.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `mariobros-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/mariobros.c` — código-fonte completo e original (~1600
  linhas, com o motor reaproveitado dos portes anteriores).
- `mariobros.bin` / `mariobros.cas` / `mariobros.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.553 bytes; BSS termina
  em `0x3DC1`, folga de 575 bytes até `0x3FFF` nos 16 KB da
  máquina base).
- `mariobros-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.306 bytes; BSS termina em `0x3F9F`, folga de 97 bytes — a
  reserva **também cabe nos 16 KB** da máquina base).
- `mariobros.map` / `mariobros-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o mariobros src/mariobros.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o mariobros-basic src/mariobros.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base (as duas cabem, ver folgas
  acima).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **33/33 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado com 3 vidas/fase 1/POW 3,
  esgoto desenhado, bicho saindo do cano, `P` correndo, `M`
  pulando e pousando, bater por baixo virando a tartaruga,
  chute pontuando com placar espelhado em `MC_SCOREA`,
  caranguejo precisando de dois golpes, mosca pousada virando,
  POW virando os pousados e gastando um uso, bola de fogo
  destruída na batida, moeda saindo do cano e sendo recolhida,
  bicho saindo pelo cano de baixo e voltando para a fila,
  encostar num bicho custando uma vida, fogo começando no modo
  joystick com direita e pulo funcionando, e a fase bônus de
  moedas (entrar ao limpar a fase 2, recolher moeda e avançar
  para a fase 4 no fim do tempo). `preview.png` e
  `preview-title.png` saíram daí (a prévia do jogo guarda o
  melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Um jogador**; sem o segundo jogador (Luigi) cooperativo/
  competitivo do original.
- No máximo **4 bichos em cena** ao mesmo tempo (a fase pode ter
  até 9 no total, entrando aos poucos; a moeda ocupa uma vaga) e
  **uma bola de fogo** por vez, sempre quicando na diagonal (sem
  a variante horizontal lenta do original).
- Sem os **gelos escorregadios** (Slipice) das fases avançadas e
  sem fases especiais além da fase bônus de moedas; a composição
  das fases é por regra crescente.
- O bloco POW fica **pendurado sob a plataforma central** (não
  entre plataformas como no original) e o contador da fase bônus
  aparece no lugar do POW no HUD.
- Bichos não colidem entre si (atravessam um ao outro); a
  interação é só com o jogador e com as plataformas.
- Quando dois sprites se sobrepõem, o save-under pode deixar
  fragmentos por um quadro até o próximo redesenho — efeito
  visual passageiro, sem impacto na mecânica.
- Sem a música/ambiente do original; os efeitos são originais
  e simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: segundo jogador, gelos escorregadios
  e ajuste fino de velocidade/pulo depois do primeiro teste real.

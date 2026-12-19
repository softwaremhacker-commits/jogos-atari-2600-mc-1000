# Fantastic Voyage MC-1000

Conversão homebrew inspirada no clássico do submarino
miniaturizado na corrente sanguínea (Fantastic Voyage, Atari
2600), recriada do zero em C para o **CCE MC-1000** (z88dk, alvo
`+mc1000`). Código, desenhos e sons são originais — nenhum
código, gráfico ou som do cartucho original nem arte do filme
foi copiado. Conjunto **MC 1000 Software**, pedido de Marcelo
Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores do conjunto
(Freeway, Seaquest, Defender): modo de jogo do MC-1000, IRQ
própria de 368 Hz só contando ticks, leitura direta da matriz
pelo AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental sem apagar a tela e temporização compensada por dt,
página de variáveis do modo de jogo reinicializada com placar
espelhado e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): a cor é a informação do jogo — **CSS=0** (verde,
  amarelo, azul, vermelho) dá plasma amarelo, paredes do vaso
  e glóbulos/coágulos vermelhos, bactérias verdes, vírus e
  submarino azuis. Amigo, inimigo e o que não se deve atingir
  se distinguem de relance pela cor, que é o coração da regra
  da penalidade. O RG6 daria resolução horizontal que os
  sprites grandes não pedem e tiraria justamente essa
  distinção. Não houve dúvida real entre os modos, então só
  existe a versão CG6.
- **Desenho incremental:** as paredes do vaso são redesenhadas
  só nas colunas que mudam com a rolagem; as entidades são
  apagadas repondo o plasma (invalidando a coluna de parede
  quando encostam nela) e redesenhadas na posição nova. Nada
  de apagar a tela toda a cada quadro.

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
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA`/`MC_SCOREB` (pontos/100 e recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio
  do quadro. A IRQ de 368 Hz é própria (só conta ticks) e
  entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Navegue em 8 direções** dentro do vaso sanguíneo, que
  **rola sem parar** empurrando bactérias, vírus, coágulos,
  glóbulos e bolhas na sua direção. Segurar para a **direita
  acelera** a correnteza (e o progresso); para a **esquerda,
  freia**. A barra fina vermelha sob o HUD mostra o progresso
  da missão.
- **Laser** (até 3 feixes por vez, sempre para a direita):
  **bactéria** verde vale **100** pontos, **vírus** azul
  espinhoso (ondula) vale **150** e **coágulo** vermelho
  irregular vale **300**, mas aguenta **2 tiros**. Cada tiro
  custa **3 de energia**; a energia recarrega devagar sozinha.
- **Não atire nos glóbulos vermelhos bons** (disco vermelho de
  centro claro): cada um atingido custa **200 pontos e 10 de
  energia**. Encostar num glóbulo também gasta um pouco de
  energia; encostar em bactéria/vírus/coágulo custa **25 de
  energia** e destrói o invasor, com invulnerabilidade breve.
- **Oxigênio é o relógio da missão:** cai o tempo todo, com
  aviso sonoro quando está acabando. **Bolhas de O2** (quadrado
  verde) devolvem **25 de oxigênio e 30 de energia** e valem
  50 pontos — o laser atravessa a bolha sem destruí-la.
- **4 trechos** de vaso, cada um **mais estreito e mais
  rápido** que o anterior, com **estreitamentos periódicos**
  (estenoses) e o centro do canal ondulando. Raspar na parede
  empurra o submarino de volta e gasta energia.
- **O coração:** completado o trecho 4, a rolagem para numa
  câmara com o **grande coágulo** pulsante à direita (22
  pontos de vida no nível 1, +4 por nível; a barra do HUD
  vira a vida dele). Destrua-o com o laser antes que o
  oxigênio acabe, desviando das bactérias e vírus que ele
  solta. Vencer vale **1.000 pontos + bônus de oxigênio e
  energia** e começa a próxima missão, mais estreita, rápida
  e com o oxigênio caindo mais depressa.
- Começa com **3 vidas**; perde uma se o oxigênio ou a energia
  zerar, renascendo com os dois cheios um pouco atrás no
  trecho (no coração, renasce na câmara). **Vida extra a cada
  10.000 pontos.** Recorde guardado enquanto o programa
  estiver ligado; telas de título e fim de jogo.
- Som AY original: laser, bolha de O2, impacto/explosão,
  aviso, trecho/missão cumprida, vida extra e fim de jogo.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha
Y1 da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Navegar (8 direções) | `Q`/`A` cima/baixo, `O`/`P` lados (ou `I`/`Y`/`1`) | direções (ou `I`/`Y`/`1`) |
| Disparar o laser | `M` ou espaço | botão de fogo (ou `9`) |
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

Arquivo principal: **`fantastic-voyage.wav`** (fita em áudio;
o jogo tem cerca de 15 KB, então o carregamento leva alguns
minutos).

1. Copie `fantastic-voyage.wav` para a pasta
   **`MAME4droid/roms`** do celular (nome exato, sem sufixo
   `(1)`), ao lado do `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione
   `fantastic-voyage.wav`. (Só estar na pasta não monta a
   fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `fantastic-voyage-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play
  e, no prompt `OK`, digite **`RUN`**. Rebobine antes de
  qualquer nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Arquivos

- `src/fantastic-voyage.c` — código-fonte completo e original
  (~1.800 linhas, com o motor reaproveitado dos portes
  anteriores).
- `fantastic-voyage.bin` / `.cas` / `.wav` — principal (modo
  de jogo/TLOAD, origem `0x0100`, 15.000 bytes; BSS termina em
  `0x3B98`, folga de 1.128 bytes até `0x3FFF` nos 16 KB da
  máquina base).
- `fantastic-voyage-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (14.753 bytes; BSS até `0x3D76`, folga de
  650 bytes: **a reserva também cabe nos 16 KB**).
- `fantastic-voyage.map` / `fantastic-voyage-basic.map` —
  símbolos do build (o smoke test lê as variáveis por eles).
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o fantastic-voyage src/fantastic-voyage.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o fantastic-voyage-basic src/fantastic-voyage.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base (as duas cabem).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **34/34 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado, rolagem/progresso
  avançando sozinho, navegação nas 4 direções e na diagonal,
  laser gastando energia, laser destruindo a bactéria e
  pontuando com placar espelhado, penalidade por atirar no
  glóbulo bom, bolha de O2 reabastecendo, raspão na parede
  gastando energia, morte por oxigênio zerado, avanço de
  trecho, entrada no coração com o grande coágulo, destruição
  do coágulo cumprindo a missão e subindo o nível, fogo
  começando no modo joystick com direita/baixo/cima e tiro
  funcionando, fim de jogo e reinício. `preview.png` e
  `preview-title.png` saíram daí e foram conferidas
  visualmente.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de
  tela no MAME4droid de verdade — é o teste do Marcelo. Se
  algo parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Ritmo:** o desenho (paredes em rolagem + sprites) é pesado
  para o Z80 a 3,58 MHz; no emulador genérico o jogo roda a
  cerca de **6–7 quadros por segundo** (o Seaquest do conjunto
  roda a ~8). A compensação por dt (até 3 passos por quadro)
  mantém as velocidades proporcionais, mas tudo anda mais
  devagar que o relógio de parede: uma missão completa leva
  alguns minutos. Ajuste fino de velocidade depois do primeiro
  teste real.
- O laser só atira para a direita (o submarino não vira), e
  não há tiro inimigo: o perigo é contato, parede, oxigênio e
  energia.
- Glóbulos brancos não aparecem; os "bons" são só os vermelhos.
  Entidades somem ao sair pela esquerda sem recorte parcial
  do sprite na borda.
- A câmara do coração é fixa (sem rolagem) e o grande coágulo
  não se move, só pulsa e solta bactérias/vírus.
- Um jogador só, sem variações de dificuldade por chave; a
  dificuldade sobe só pelos trechos e níveis.
- Sem os sons de ambiente do original; os efeitos são
  originais e simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de ritmo/oxigênio e
  talvez glóbulos brancos depois do primeiro teste real.

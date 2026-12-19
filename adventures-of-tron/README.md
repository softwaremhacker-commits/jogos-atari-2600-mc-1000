# ADVENTURES OF TRON MC-1000

Conversão homebrew inspirada no clássico dos quatro andares da
grade (Adventures of Tron, Atari 2600, M Network), recriada do
zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais — nenhum código, gráfico
ou som do cartucho original (nem arte do filme) foi copiado.
Conjunto **MC 1000 Software**, pedido de Marcelo Coelho Silva
em 2026-12-18.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores (Mario Bros.,
Keystone Kapers): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo
AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental com save-under, temporização compensada por dt,
página de variáveis do modo de jogo reinicializada com placar
espelhado e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): a leitura do jogo é distinguir de relance o herói
  (verde/amarelo, com o disco vermelho), os reconhecedores
  (vermelhos, em arco), os Grid Bugs (tanques amarelos), o bit
  de E/S piscando e os elevadores verdes sobre o azul da
  grade. Os 4 andares empilhados usam a altura toda dos dois
  modos, e os 128 de largura bastam para a corrida de cada
  andar. No RG6 a cena viraria branco sobre preto e herói,
  reconhecedor e tanque se confundiriam pela forma. Não ficou
  dúvida entre os modos.
- **CSS=0** (verde, amarelo, azul, vermelho) foi escolhido
  deliberadamente: azul é a grade, amarelo são os pisos e os
  tanques, verde são os poços/elevadores e o herói, vermelho
  são os reconhecedores e os perigos. O CSS=1 (buff, ciano,
  magenta, laranja) foi descartado: não haveria azul para a
  grade nem verde para os elevadores.
- A grade é desenhada uma vez por nível. Dentro do nível, só as
  entidades que mudam são apagadas e redesenhadas, com
  **save-under** (os bytes da VRAM sob cada sprite são
  guardados antes de desenhar e restaurados ao apagar, na
  ordem inversa do desenho) — nada de apagar a tela toda a
  cada quadro. As cabines dos elevadores são apagadas e
  redesenhadas só quando mudam de linha.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100 e recorde/100, pois o
  placar passa de 255 dezenas).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio
  do quadro. A IRQ de 368 Hz é própria (só conta ticks) e
  entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Quatro andares** da grade, ligados pelos **elevadores** dos
  poços laterais (cabines sobem e descem sem parar, em fases
  opostas) e pelo **pulo**, que alcança o andar de cima; com
  **baixo** o herói desce pelo piso para o andar de baixo. Os
  pisos são de mão única: atravessa-se por baixo e pousa-se
  por cima.
- **Bits de E/S**: um de cada vez, em andar e posição sorteados
  (longe dos inimigos daquele andar), piscando para chamar a
  atenção. Coletar vale **100 × a ordem no conjunto**
  (100, 200, …, 600) e o próximo bit aparece depois de uma
  pausa curta. A faixa inferior mostra os ícones já coletados
  (joystick, disco e chip, desenhos originais). Completar o
  **conjunto de 6 bits** vale **+1000** e avança de nível, com
  reconhecedores, tanques, tiros e elevadores mais rápidos.
- **Reconhecedores** (2, em arco vermelho) patrulham os
  andares de um lado ao outro; ao bater na ponta, às vezes
  trocam de andar (resumo do uso do elevador). **Grid Bugs**
  (2 tanques amarelos) patrulham mais devagar, mas **atiram**
  quando estão no mesmo andar do herói — pule o tiro ou mude
  de andar.
- **Saltar por cima** de um inimigo vale **+50** (uma vez por
  inimigo em cada pulo). Encostar num reconhecedor, num
  tanque ou num tiro custa **uma das 3 vidas**; o herói
  renasce no andar de baixo com invulnerabilidade curta. Vida
  extra a cada 10.000 pontos. Recorde guardado enquanto o
  programa estiver ligado.
- Som AY original: pulo/descida, bit coletado, morte com
  ruído, fanfarra de nível, tiro do tanque, sino do elevador
  e vida extra.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Correr esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Pular (sobe um andar / salta o inimigo) | `Q` (ou `I`), `M` ou espaço | cima (ou `I`) ou botão de fogo |
| Descer pelo piso | `A` | baixo |
| Entrar no elevador | correr até o poço com a cabine alinhada ao andar | idem |
| Sair do elevador | `O`/`P` com a cabine alinhada a um andar | esquerda/direita com a cabine alinhada |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".
Dentro da cabine, esquerda/direita só saem quando ela alinha
com um andar; entre andares, o toque é ignorado.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`tron.wav`** (fita em áudio; o jogo tem
cerca de 13 KB, então o carregamento leva alguns minutos).

1. Copie `tron.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione `tron.wav`.
   (Só estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título (ela leva ~2–3 s para desenhar), comece
   com **`M`** (teclado) ou com o **fogo do joystick**
   (joystick), segurando um instante.

### Se não carregar

- **Versão alternativa (BASIC):** `tron-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para um MC-1000 real, recompilar sem esse flag.

## Arquivos

- `src/tron.c` — código-fonte completo e original (~1.450
  linhas, com o motor reaproveitado dos portes anteriores).
- `tron.bin` / `tron.cas` / `tron.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 13.098 bytes; BSS termina em
  `0x342A`, folga de 3.030 bytes até `0x3FFF` nos 16 KB da
  máquina base).
- `tron-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (12.851 bytes; BSS até `0x3608`, folga de 2.552 bytes).
  **A reserva também cabe nos 16 KB** da máquina base.
- `tron.map` / `tron-basic.map` — símbolos do build (o smoke
  test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`), se
  existir; senão, o do PATH.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico
  (precisa do pacote Python `z80` e do Pillow para as prévias).
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste.

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o tron src/tron.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o tron-basic src/tron.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e BSS
  conferidos contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **32/32 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1
  próprio, título desenhado, `M` começando no modo teclado
  (3 vidas, nível 1, bit em cena), reconhecedor patrulhando,
  `P` correndo, `Q` pulando e pousando no andar de cima, `A`
  descendo pelo piso, entrar na cabine alinhada, subir com
  ela e sair no andar seguinte, coletar bit pontuando com
  placar espelhado, próximo bit aparecendo um de cada vez,
  completar o conjunto avançando para o nível 2, saltar por
  cima do reconhecedor pontuando, encostar nele custando uma
  vida e renascendo, grid bug atirando no mesmo andar e o
  tiro custando uma vida, fogo começando no modo joystick
  com direita correndo e cima pulando para o andar de cima.
  `preview.png` e `preview-title.png` saíram daí (melhor
  quadro de uma janela curta) e foram conferidos visualmente.
- **Não provado pelo smoke test:** carregamento da fita,
  cores exatas, ritmo/velocidade e leitura de teclado/joystick
  de tela no MAME4droid de verdade — é o teste do Marcelo. Se
  algo parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- O conjunto é de **6 bits por nível**, com ícones originais
  (joystick/disco/chip); não reproduz a sequência nem os
  desenhos de itens do cartucho.
- O pulo alcança o andar de cima em qualquer ponto (pisos de
  mão única) e `baixo` desce pelo piso; os elevadores são o
  caminho seguro/lento, não o único. Entrar na cabine é
  automático ao correr até o poço com ela alinhada.
- Os reconhecedores trocam de andar por sorteio ao bater na
  ponta (não viajam na cabine desenhada) e os Grid Bugs ficam
  no seu andar; o tiro do tanque é um por vez, horizontal.
- Sem a música/efeitos do original; os sons são originais e
  simples. Um jogador só, sem variações de dificuldade do
  cartucho.
- A tela de título leva ~2–3 s para desenhar e a troca de
  nível redesenha a grade inteira (custo do desenho em C do
  sdcc/sccz80); durante a partida o desenho é incremental, a
  cerca de 30 quadros por segundo com a lógica compensada por
  dt.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidades,
  cadência de tiro e da troca de andar dos reconhecedores
  depois do primeiro teste real.

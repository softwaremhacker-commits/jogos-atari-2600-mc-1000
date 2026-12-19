# Dodge 'Em MC-1000

Porte homebrew inspirado no clássico de arena de pistas
concêntricas (Dodge 'Em, Atari 2600), recriado do zero em C
para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
arena, carros e sons são originais — nenhum código ou
gráfico do cartucho original foi copiado.
Crédito: **Marcelo Coelho Silva** (também na tela de título).

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor do Freeway/HERO/
Combat/Indy 500 MC-1000: desenho incremental (sem piscada),
leitura direta da matriz pelo AY-3-8910, IRQ própria de
368 Hz só contando ticks, temporização compensada por dt
(acumulador de ticks, 30 passos/s em média) e modo de jogo
inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores**, VRAM direta em `0x8000`, porta
  `0x80 = 0x98` (CSS=0: verde/amarelo/azul/vermelho).
  Verde = paredes, pontos e fundo; amarelo = superfície das
  pistas; **azul = você**; **vermelho = inimigos**.
- **Por quê CG6 e não RG6:** o jogo vive de distinguir você,
  os inimigos, os pontos e as paredes por cor no meio da
  perseguição; em RG6/HGR (256×192, 2 cores) carros e pontos
  seriam todos brancos sobre preto e a leitura se perderia.
  **Custo declarado: metade da resolução horizontal** (128
  contra 256) — os carros são silhuetas de blocos de 11×7.
- **Desenho incremental:** arena e pontos desenhados uma vez
  por nível; carros com **save-under** (bytes da VRAM sob o
  carro guardados e restaurados ao apagar); ponto comido
  apagado na hora; HUD atualizado só nos números que mudam.
  Nada de apagar a tela a cada quadro.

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
  tecla pendente, placares zerados — e **espelha o placar**
  (em pontos) em `MC_SCOREA`/`MC_SCOREB` (byte baixo/alto).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio
  do quadro. A IRQ de 368 Hz é própria (só conta ticks) e
  entrada, som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Arena de **quatro pistas retangulares concêntricas** ligadas
por **passagens** nas paredes divisoras (uma no meio de cada
lado, desencontradas de parede para parede). Você anda no
**sentido horário** e os inimigos no **anti-horário**, sem
parar e sem ré: as esquinas viram sozinhas.

- **Objetivo:** coletar os **100 pontos** das pistas (10
  pontos cada) desviando dos carros inimigos. Limpar a arena
  avança de nível: os inimigos ficam **mais rápidos** a cada
  nível e **mais numerosos** nos níveis 2 (dois inimigos) e
  3 em diante (três inimigos).
- **Troca de pista:** aperte a **direção da pista vizinha**
  que você quer (para dentro ou para fora); a troca só
  acontece **na passagem** da parede — fora dela, a parede
  segura o carro na pista, sem batida. Segurar a direção faz
  o carro trocar assim que a passagem chega.
- **Botão acelera:** segurado, sua velocidade sobe bem acima
  da base (e o ronco do motor acompanha); soltando, volta à
  velocidade de cruzeiro. Não há freio nem ré.
- **Inimigos que interceptam:** cada inimigo mira a sua pista
  (os inimigos 2 e 3 miram uma pista ao lado, para cercar) e
  troca de pista nas passagens com probabilidade que sobe
  com o nível. Na mesma pista que você, ele fica: o encontro
  de frente é garantido se você não trocar de pista.
- **Batida** com um inimigo custa **uma das 3 vidas**; os
  pontos já comidos **ficam comidos** e os carros renascem
  nas posições iniciais, com uma pausa de "PRONTO".
- **Bônus:** limpar a arena **sem morrer naquele nível** dá
  **500 pontos** de bônus; se morreu, limpar não dá bônus.
- HUD com placar de 6 dígitos, nível, pontos restantes e
  vidas; o miolo da arena mostra o nível. Recorde da sessão
  na tela de título e no fim de jogo.
- Som AY original: ronco do motor conforme a velocidade,
  blip do ponto, troca de pista, batida com ruído, fanfarra
  da arena limpa e tema de fim de jogo.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha
Y1 da matriz: sobe=I, desce=Q, esquerda=Y, direita=1,
fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Trocar de pista | `Q`/`A`/`O`/`P` na direção da pista vizinha | direções na direção da pista vizinha |
| Acelerar | `M` ou espaço, segurado | botão de fogo, segurado |
| Começar / voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio do jogo: no modo teclado, `Q`
aponta para cima; no modo joystick, o mesmo ponto elétrico
é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da
máquina/DIP switches do MAME a opção **"JOYSTICK A (P1)
keyboard mapping" = On**: sem ela o joystick 1 não entra na
matriz e nenhum código do jogo consegue ligá-la de dentro. O
teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`dodgeem.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `dodgeem.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `dodgeem.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `dodgeem-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play
  depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing
rápido, para emulador); para hardware real, recompilar sem
esse flag.

## Limites declarados

- **1 jogador** contra os carros inimigos; sem as variações
  para dois jogadores do cartucho.
- Sem freio e sem ré: só velocidade de cruzeiro e o botão
  que acelera, como no original.
- A IA mira a sua pista (ou a vizinha) e decide na passagem
  com probabilidade crescente; ela não planeja rota nem
  desvia de você — na mesma pista, o encontro é de frente.
  Inimigos param de ficar mais numerosos no nível 3 (três
  carros) e a velocidade deles tem teto a partir do nível 7.
- Segurar a direção atravessa duas passagens seguidas se
  elas estiverem alinhadas no caminho — solte ao entrar na
  pista desejada.
- Carros são silhuetas de blocos (custo do CG6 e dos 16 KB);
  título e arena levam ~1 s para desenhar. O placar interno
  é em unidades de 10 pontos, com teto de exibição de
  327.670 pontos.
- Cabe nos **16 KB**: binário gaming de 15.220 bytes, BSS
  termina em `0x3C74` (folga de pilha até `0x3FFF`); a
  reserva BASIC tem 14.973 bytes, BSS até `0x3E52` — **a
  reserva também cabe nos 16 KB**.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ
de 368 Hz, e lê variáveis do `.map`. **31/31 verificações
OK**: vídeo CG6 no título, página do modo de jogo
inicializada, vetor IM1 próprio, título com a arena
desenhada, começo nos dois modos de entrada (teclado e
joystick), carro andando sozinho e coletando ponto, inimigo
no sentido contrário, troca de pista para dentro e para fora
na passagem (nos dois modos), parede segurando fora da
passagem, botão acelerando (nos dois modos), inimigo
trocando de pista até chegar à do jogador, batida tirando
vida e mantendo os pontos comidos, arena limpa com morte sem
bônus e avanço ao nível 2 com 2 inimigos, arena limpa sem
morrer com bônus de 500 e avanço ao nível 3 com 3 inimigos,
placar espelhado no modo de jogo, fim de jogo na última vida
e volta ao título. Limpar a arena é forçado via variável no
teste; a coleta ponto a ponto é conferida no começo da
partida. `preview.png` e `preview-title.png` saem do
framebuffer CG6 desse teste e foram conferidos visualmente.

**O que ele não prova:** carga da fita, cores exatas no
aparelho, ritmo e som reais e leitura do teclado/joystick
no MAME4droid — isso só o teste no aparelho confirma. Se
algo sair deslocado, com cor trocada ou sem responder, uma
foto da tela resolve o diagnóstico.

## Arquivos

- `src/dodgeem.c` — código-fonte completo e original.
- `dodgeem.bin` / `dodgeem.cas` / `dodgeem.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.220 bytes).
- `dodgeem-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (14.973 bytes).
- `dodgeem.map` / `dodgeem-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local
  do projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia do jogo (você
  azul, inimigo vermelho, pontos verdes nas pistas amarelas)
  e do título, do framebuffer do smoke (CG6 CSS=0, ×4).

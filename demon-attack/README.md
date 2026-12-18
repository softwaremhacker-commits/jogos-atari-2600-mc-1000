# Demon Attack MC-1000

Porte homebrew inspirado no clássico do canhão laser na lua
(Demon Attack, Atari 2600, nº 14 do catálogo Top 100), recriado
do zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais — nenhum código, gráfico
ou som do cartucho original foi copiado. Crédito:
**Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor dos portes anteriores
(Freeway/H.E.R.O./Pitfall! MC-1000): desenho incremental (sem
piscada), leitura direta da matriz pelo AY-3-8910, IRQ própria
de 368 Hz só contando ticks, temporização compensada por dt e
modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0 (verde, amarelo, azul,
  vermelho), bit0=0 (acesso da CPU à VRAM, como nos portes
  testados no aparelho).
- **Por quê CG6 e não RG6/HGR:** a leitura do jogo é por cor —
  os demônios mudam de cor do corpo a cada fase (vermelho,
  verde, amarelo), a superfície da lua é amarela com crateras
  e crista vermelhas, o canhão é verde e a nave-mãe é verde
  com detalhes vermelhos/amarelos. Não há linhas finas nem
  trajetórias que pedissem os 256 px do RG6, e o RG6 custaria
  todas as cores (só branco/preto), apagando justamente a
  identidade visual do jogo. **Custo declarado:** o CG6 não
  tem preto, então o céu espacial é **azul**, com estrelas
  amarelas, em vez do fundo preto do original.
- **Desenho incremental:** o cenário (céu, estrelas, lua
  recortada) é desenhado uma vez por fase; a cada quadro só as
  caixas das entidades são apagadas (retângulo da cor do céu;
  o canhão, sobre a lua, usa save-under) e redesenhadas. Os
  sprites são simétricos e desenhados com um blit próprio para
  x par (shift de 0 ou 4 bits via `rrca`/`rlca`): o blit
  genérico dos portes anteriores deslocava bit a bit e, com
  três demônios desalinhados, custava ~90 ms por quadro. Mesmo
  assim o quadro fica em **~18 fps** no emulador Z80 do smoke,
  com a velocidade do jogo compensada por dt (2 passos de
  lógica por quadro), ou seja, o ritmo de jogo é o projetado,
  só a taxa de desenho é menor que os 30 fps dos portes
  anteriores.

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
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- Você comanda um **canhão laser sobre a superfície recortada
  da lua** (o canhão acompanha a altura do relevo ao andar) e
  enfrenta **demônios voadores em ondas de 3**: eles entram
  pelo alto, tecem batendo as asas em altitudes variadas,
  **mergulham** em direção ao canhão e **atiram raios** para
  baixo (da fase 3 em diante, com mira leve no canhão).
  Demônio abatido é reposto até cumprir a cota da fase
  (9 na fase 1, crescendo até 24).
- **Fases alternadas:** nas **fases pares** aparece a
  **nave-mãe** (demônio maior) cruzando o topo e **soltando
  demônios** de 3 em 3 até a cota da fase; ela pode ser
  atingida (HP cresce com a fase) e, destruída, vale
  **200 × fase** de bônus e encerra a fase na hora. Se a cota
  de demônios acabar antes, ela vai embora e a fase termina.
- **Divisão:** da **fase 5** em diante, o demônio grande
  atingido **se divide em dois demônios menores**, mais
  rápidos, que não se dividem de novo e valem o dobro.
- **Pontos por demônio crescem com a fase:** 10 na fase 1,
  +10 por fase, até o teto de 100 (menores valem o dobro).
- **Vidas:** 3 no início, **vida extra a cada 10.000 pontos**
  (máximo de 6 acumuladas). Raio ou mergulho no canhão custa
  uma vida; ao renascer, os raios somem, os demônios voltam ao
  alto e há ~3 s de invencibilidade piscante. Recorde guardado
  enquanto o programa estiver ligado.
- **Velocidade crescente:** demônios, mergulhos, raios e a
  nave-mãe aceleram a cada fase (com tetos para continuar
  jogável). Até **2 tiros** do canhão em voo ao mesmo tempo.
- Som AY original: tiro subindo, explosão com ruído, morte do
  canhão, vida extra, troca de fase e impacto na nave-mãe.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover o canhão | `O`/`P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Atirar | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Segurar o fogo atira em sequência (com cadência). Não misture
os modos no meio da partida.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`demon.wav`** (fita em áudio).

1. Copie `demon.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `demon.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `demon-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Céu azul** em vez de preto (custo do CG6, ver seção de
  vídeo) e demônios em 12×10 px, menores e menos detalhados
  que os do original; a nave-mãe é um demônio maior desenhado
  para esta tela, não o desenho do cartucho.
- **~18 fps** de desenho (medido no emulador Z80 do smoke),
  com dt compensado: a velocidade de jogo é a projetada, mas a
  animação é menos suave que a dos portes a 30 fps. Apagar
  entidades com retângulo do céu pode apagar uma estrela que
  estivesse atrás; as estrelas voltam na troca de fase.
- A nave-mãe **pode ser destruída** por tiros (bônus e fim da
  fase); é uma liberdade desta recriação, declarada aqui.
- Um jogador só; sem variações de dificuldade por chave, sem
  modo de dois jogadores e sem os padrões de voo exatos do
  original — mergulho, tecelagem e tiro são regras próprias
  inspiradas na mecânica clássica.
- A tela de título leva ~2 s para aparecer após a carga
  (atraso do crt0 + desenho em C, mesma faixa dos outros
  portes).

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **27/27 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (canhão nos dois sentidos e tiro no teclado e no
joystick), abate pontuando e reposição da onda de 3, vida
extra aos 10.000, nave-mãe da fase 2 soltando demônio e
levando tiro, divisão em dois menores na fase 5 com pontos
crescentes, morte por raio, fim de jogo e volta ao título.
`preview.png` e `preview-title.png` saem do framebuffer CG6
desse teste.

**O que ele não prova:** a carga da fita, as cores exatas, o
ritmo e o som no aparelho e a leitura real do
teclado/joystick **não estão provados até rodar no MAME4droid
do Marcelo**. Se algo sair deslocado, com cor errada ou sem
responder ao controle, uma foto da tela resolve o diagnóstico.

## Arquivos

- `src/demon.c` — código-fonte completo e original
  (~1.720 linhas).
- `demon.bin` / `demon.cas` / `demon.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.058 bytes; BSS
  termina em `0x3BD2`, folga de pilha até `0x3FFF` nos 16 KB).
- `demon-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (14.811 bytes; BSS até `0x3DB0`, também dentro dos 16 KB).
- `demon.map` / `demon-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida e do
  título, do framebuffer do smoke (CG6, ×4).

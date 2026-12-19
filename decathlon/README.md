# Decathlon MC-1000

Porte homebrew inspirado no decatlo clássico (Decathlon, Atari
2600), recriado do zero em C para o **CCE MC-1000** (z88dk, alvo
`+mc1000`). Código, desenhos e sons são originais — nenhum código
ou gráfico do cartucho original foi copiado. Crédito: **Marcelo
Coelho Silva** (também na tela de título).

Conjunto **MC 1000 Software** (conversões dos principais jogos do
Atari 2600). As **dez provas** do decatlo estão aqui, completas e
jogáveis na máquina base de **16 KB**, com o esforço de correr
**balançando esquerda/direita** e o botão para saltar/lançar com
**ângulo**: 100 m, salto em distância, arremesso de peso, salto
em altura, 400 m, 110 m com barreiras, lançamento de disco,
salto com vara, lançamento de dardo e 1500 m. Dá para jogar o
**decatlo completo** (as dez em sequência, placar zerado no
começo) ou cada **prova avulsa** pelo menu; o placar guarda o
melhor resultado de cada prova e o **total** é a soma dos dez,
enquanto o programa estiver ligado. Reaproveita o motor dos
portes anteriores (Freeway/H.E.R.O./California Games MC-1000):
desenho incremental (sem piscada), leitura direta da matriz pelo
AY-3-8910, IRQ própria de 368 Hz só contando ticks, temporização
compensada por dt e modo de jogo inicializado. As dez provas
dividem um motor só (corrida com balanço, aproximação + ângulo,
lançamento com força + ângulo, salto sobre sarrafo), que é o que
faz tudo caber nos 16 KB.

## Vídeo: modo CG6 do MC6847 (e por que não RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  CSS=0, paleta **verde/amarelo/azul/vermelho**.
- **Por quê CG6:** o estádio se lê por cor — céu azul,
  arquibancada e campo verdes, pista vermelha, areia do salto,
  tábua, linhas e sarrafo amarelos, atleta de camisa azul. É a
  cor que diz de imediato onde o atleta está em cada prova. O
  RG6/HGR (256×192, 2 cores) daria contornos mais finos, mas
  pista, campo, areia e arquibancada virariam o mesmo branco
  sobre preto. **Custo declarado do CG6:** atleta mais grosso e
  curvas em escadinha (o voo dos lançamentos e dos saltos).
- **Desenho incremental:** céu e arquibancada são desenhados uma
  vez; a cada quadro só a faixa do campo/pista é repintada (com
  as marcas rolando com a distância) e a caixa anterior do
  atleta é apagada repintando o fundo procedural. No menu, só o
  item que muda de seleção é redesenhado. `plot`/`rect_fast` em
  assembly no formato 2 bits/pixel, reaproveitados do Freeway v2.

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
  tecla pendente, placares zerados — e **espelha o total** em
  `MC_SCOREA` (total/100) e os pontos da prova em `MC_SCOREB`.
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Título e menu: **DECATLO COMPLETO** no topo e as dez provas em
duas colunas (setas escolhem, fogo começa). O menu mostra o
melhor placar da prova selecionada e o **total**. No decatlo
completo o placar zera e as provas vêm uma atrás da outra, na
ordem oficial; na prova avulsa vale o melhor resultado guardado
(repetir não soma, só melhora).

O esforço é o mesmo em todas: **alternar esquerda/direita**
acelera o atleta ou junta força no círculo (repetir o mesmo lado
quase não adianta), e a velocidade/força cai sozinha se parar de
balançar. A barra no rodapé mostra velocidade ou força — e o
fôlego nos 400 m e nos 1500 m. Cada prova vale até cerca de
**1.100 pontos** por uma tabela simplificada própria (não é a
tabela oficial do decatlo): corrida pontua pelo tempo, prova de
campo pela melhor marca.

### Corridas: 100 m, 400 m, 110 m com barreiras, 1500 m

Balançar para correr até a chegada; o relógio do HUD conta o
tempo e os pontos saem dele. Nos **400 m e nos 1500 m** correr
no máximo gasta o **fôlego** (barra no rodapé): sem fôlego a
velocidade fica limitada, então vale dosar o ritmo e apertar no
fim. Nas **barreiras**, fogo salta cada uma das dez; bater numa
derruba o ritmo (a velocidade cai quase pela metade). Para a
partida não durar minutos, a distância dos 400 m anda **2×** e a
dos 1500 m **6×** mais rápido que a dos 100 m — declarado aqui,
o tempo e os pontos já levam isso em conta.

### Distância e dardo: aproximação + ângulo

Correr balançando e **segurar o fogo antes da tábua/linha**: o
ângulo sobe enquanto o fogo estiver segurado (barra "ANG" no
rodapé e mira sobre o atleta) e **soltar lança** o salto ou o
dardo. O atleta continua avançando enquanto o ângulo sobe, então
é preciso antecipar: soltar depois da tábua/linha é **falta**.
São **3 tentativas** e vale a melhor marca; a marca do salto
desconta o que faltou para a tábua, como no estádio.

### Peso e disco: força + ângulo

No círculo, balançar junta **força** (a força também vaza se
demorar) e segurar o fogo faz o ângulo subir; soltar arremessa.
No **disco**, soltar com ângulo acima de 55° joga fora do setor:
**falta**. **3 tentativas**, vale a melhor marca.

### Altura e vara: sarrafo que sobe

Correr balançando e apertar o fogo **perto do sarrafo** (o ponto
ideal é cerca de 1,5 m antes dele; longe disso a altura
alcançada cai). A altura que o atleta alcança depende da
velocidade e do ponto do salto. Na **vara**, apertar o fogo de
novo **no topo do voo** empurra o atleta mais alto. Passou, o
sarrafo sobe (altura: começa em 1,70 m, +5 cm; vara: começa em
4,00 m, +20 cm) e os erros zeram; **três derrubadas seguidas**
encerram a prova, e os pontos são pela maior altura passada.

Som AY original: apito de largada/clique de menu, subida de
salto/lançamento, ruído de falta/barreira e fanfarra de fim de
prova.

## Controles

Quem começa no título escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).
O modo vale para o menu e as dez provas.

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Menu: escolher prova | `Q`/`A` cima/baixo, `O`/`P` lados | alavanca |
| Menu/título: começar | `M` ou espaço | botão de fogo (ou `9`) |
| Balançar (correr/força) | alternar `O`/`P` (ou `Y`/`1`) | balançar esquerda/direita |
| Fogo (saltar/lançar/ângulo) | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
é cima e `A` é baixo; no modo joystick, o mesmo ponto elétrico
do `Q` é o baixo do joystick. Para trocar de modo, reinicie o
programa e comece pelo outro no título.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`decathlon.wav`** (fita em áudio,
carregamento de cerca de **2 min 30 s**).

1. Copie `decathlon.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `decathlon.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick); no menu, escolha o decatlo
   completo ou uma prova e aperte o fogo.

### Se não carregar

- **Versão alternativa (BASIC):** `decathlon-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Ela também cabe nos 16 KB
  (BSS até `0x3F11`).
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **Um jogador só**, sem adversários na pista, sem queima de
  largada e sem recorde salvo: o placar por prova e o total
  vivem enquanto o programa estiver ligado.
- **Pontos por tabela simplificada própria** (até ~1.100 por
  prova), não a tabela oficial do decatlo; as marcas são
  plausíveis (salto de ~7 m, peso de ~19 m, disco de ~60 m,
  dardo de ~70 m com execução perfeita), mas a física é a do
  jogo: ângulo ideal perto de 45° em tudo.
- **400 m e 1500 m comprimidos** (distância 2× e 6× mais
  rápida) para a prova caber numa partida; o fôlego é a
  simplificação do ritmo dessas provas.
- **Só 4 cores** e atleta no mesmo desenho nas dez provas
  (poses por tabela), sem animação de braçada quadro a quadro;
  no peso/disco não há giro completo do corpo, só o balanço de
  força, e na altura/vara a técnica do salto é o ponto do fogo
  (e o segundo fogo no topo, na vara).
- A tela de título/menu leva um instante para desenhar (custo
  do desenho em C do sccz80, mesma faixa dos outros portes);
  durante as provas o desenho é incremental e o dt compensa
  quadros lentos (até 3 passos por quadro), então em quadros
  muito pesados o relógio da prova anda um pouco mais devagar
  que o tempo real.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **56/56 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, navegação do menu nos dois modos
e os **dois inícios** (M no teclado e fogo no joystick, com
balanço da alavanca acelerando) e as **dez provas**: decatlo
completo começando nos 100 m balançando O/P, cruzando a chegada
com pontos, registrando o placar e seguindo sozinho para a
prova 2, com o total espelhado em `MC_SCOREA`; salto em
distância com ângulo marcando e pontuando; peso e disco com
força + ângulo marcando; altura e vara resolvendo no sarrafo
(4,00 m na vara, com o segundo fogo no topo); 400 m gastando
fôlego; barreiras com salto no fogo; dardo antes da linha
marcando; 1500 m chegando e pontuando; fim de cada prova
registrando placar e voltando ao menu. Para o teste não durar
minutos, ele usa pokes para encurtar chegadas e tentativas
(perto da linha de chegada, última tentativa), mas o balanço, o
ângulo, os voos e os registros são os do jogo mesmo.
`preview.png` (salto em distância na tábua, com a areia e o
ângulo no HUD) e `preview-title.png` saem do framebuffer CG6
desse teste.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
som no aparelho, nem leitura real do teclado/joystick no
MAME4droid — isso só o teste do Marcelo no celular confirma.
Se a imagem sair deslocada, em modo errado ou o controle não
responder, uma foto da tela resolve o diagnóstico. As faltas
(passou da tábua/linha, disco fora do setor) e o sarrafo subindo
após passar não são exercitados pelo smoke.

## Arquivos

- `src/decathlon.c` — código-fonte completo e original
  (~1.710 linhas).
- `decathlon.bin` / `decathlon.cas` / `decathlon.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.411 bytes;
  BSS termina em `0x3D33`, folga de pilha até `0x3FFF` nos
  16 KB).
- `decathlon-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.164 bytes; BSS até `0x3F11`, também cabe
  nos 16 KB).
- `decathlon.map` / `decathlon-basic.map` — símbolos do build
  (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia do salto em
  distância e do título, do framebuffer do smoke (CG6, ×4).

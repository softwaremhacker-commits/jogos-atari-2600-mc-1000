# PRESSURE COOKER MC-1000

Conversão homebrew inspirada no clássico da lanchonete sob pressão
(Pressure Cooker, Atari 2600, nº 39 do catálogo Top 100), recriada
do zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`).
Código, desenhos e sons são originais — nenhum código ou gráfico
do cartucho original foi copiado. Conjunto **MC 1000 Software**,
pedido de Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo AY-3-8910
(reescrevendo o registrador de direção a cada varredura), modo de
entrada escolhido por quem começa, desenho incremental sem apagar
a tela, temporização compensada por dt, página de variáveis do
modo de jogo reinicializada com placar espelhado e serviços de IRQ
da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): ingrediente se reconhece **pela cor** — alface verde,
  tomate e carne vermelhos, pão e queijo amarelos, cebola em
  anéis amarelos. Em 2 cores os sete ingredientes virariam
  silhuetas parecidas e montar o pedido na ordem seria
  adivinhação; a resolução extra do RG6 não compensa perder a
  informação que o jogo pede o tempo todo. **CSS=0** (verde,
  amarelo, azul, vermelho) foi escolhido deliberadamente: é o
  único conjunto com verde **e** vermelho ao mesmo tempo (alface
  e tomate). O CSS=1 (buff, ciano, magenta, laranja) foi
  descartado: sem verde nem vermelho, alface e tomate somem.
  Parede azul, esteiras verdes com roletes, balcões vermelhos,
  lixeira verde com X vermelho.
- Desenho **incremental**: a cozinha é desenhada uma vez por
  partida; ingrediente só é apagado e redesenhado quando muda de
  pixel, o cozinheiro usa **save-under** (os bytes da VRAM sob
  ele são guardados antes de desenhar e restaurados ao apagar) e
  HUD, pedidos e barras só redesenham quando mudam — nada de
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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100, pois aqui o placar passa
  de 255 dezenas).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva e **passa dos
  16 KB** (BSS até `0x402B`, 44 bytes além de `0x3FFF`): na
  máquina base de 16 KB vale a principal (TLOAD), que cabe com
  folga; a reserva pede RAM expandida (ex.: PL48). Roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Quatro esteiras** trazem ingredientes sem parar, sentidos
  alternados (seta verde indica o sentido de cada uma): pão de
  baixo, carne, queijo, alface, tomate, cebola e pão de cima.
  De vez em quando vem um **estragado** (X azul e manchas verdes
  sobre o ingrediente).
- **Três balcões** com pedidos simultâneos. Cada pedido é a
  sequência de mini-ícones sobre o balcão (pão embaixo, recheios,
  pão em cima — todo lanche tem carne); o próximo ingrediente da
  ordem pisca com moldura amarela, os já colocados apagam, e a
  pilha montada cresce sobre o prato. A **barra amarela** é o
  prazo e a gorjeta: ela encolhe com o tempo e fica vermelha no
  fim.
- O cozinheiro anda para os lados e troca de fileira (as 4
  esteiras e, embaixo, a fileira dos balcões). **Fogo pega** o
  ingrediente da esteira em que ele está (ele carrega sobre a
  cabeça), **fogo no balcão coloca** — mas só se for o próximo da
  ordem daquele balcão; a setinha amarela piscando sobre um
  balcão indica que ele pede justamente o que você carrega.
  Ingrediente errado é recusado (tente outro balcão) e
  **estragado só sai na lixeira** (canto direito): jogar o
  estragado fora vale **+5**; deixar um estragado cair da ponta
  da esteira tira **25 pontos**.
- **Pontos**: cada ingrediente colocado vale **10**; entregar o
  lanche completo vale **100 + 20 por ingrediente + gorjeta**
  (a gorjeta cai conforme o prazo passa). **Prazo vencido é
  falta** — são 3 faltas e o jogo acaba; a cada 4000 pontos uma
  falta é devolvida (até 3).
- **Fases**: a cada 4 lanches entregues a fase sobe — as
  esteiras aceleram e nascem ingredientes mais depressa, os
  pedidos ganham mais recheio, o prazo encurta e aparece mais
  ingrediente estragado. Recorde guardado enquanto o programa
  estiver ligado; telas de título e fim de jogo.
- Som AY original: pegar, colocar, entrega, erro, lixeira,
  prazo vencido, fase nova e fim de jogo.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Andar esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Subir de fileira | `Q` (ou `I`) | cima (ou `I`) |
| Descer de fileira | `A` | baixo |
| Pegar/colocar/lixeira | `M` ou espaço | botão de fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`pressure.wav`** (fita em áudio; o jogo tem
quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `pressure.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `pressure.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `pressure-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`** (esta reserva passa dos 16 KB — BSS até
  `0x402B` —, então pede RAM expandida; na máquina base de
  16 KB use a principal por `TLOAD`). Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/pressure.c` — código-fonte completo e original (~1450
  linhas, com o motor reaproveitado dos portes anteriores).
- `pressure.bin` / `pressure.cas` / `pressure.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.693 bytes; BSS
  termina em `0x3E4D`, folga de 435 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `pressure-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.446 bytes; BSS até `0x402B`, **passa dos 16 KB** da máquina
  base — pede RAM expandida, ex.: PL48).
- `pressure.map` / `pressure-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o pressure src/pressure.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o pressure-basic src/pressure.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **29/29 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado com 3 faltas/fase 1,
  3 pedidos bem formados (pão embaixo e em cima), esteiras com
  ingredientes, `P` andando, `Q` subindo de fileira sem cancelar,
  `A` descendo aos balcões, fogo pegando ingrediente da esteira,
  colocar o certo pontuando e montando a pilha, o errado sendo
  recusado, estragado na lixeira valendo +5, completar o pedido
  entregando com gorjeta e subindo de fase, prazo vencido virando
  falta com pedido novo, estragado caindo da esteira tirando 25
  pontos e fogo começando no modo joystick com direita/cima/
  baixo funcionando. `preview.png` e `preview-title.png` saíram
  daí (a prévia do jogo guarda o melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **Três balcões com pedidos simultâneos** e ordem estrita de
  montagem; no original a disposição dos balcões e o ritmo dos
  pedidos são um pouco diferentes, e aqui o ingrediente errado é
  simplesmente recusado no balcão (não estraga o lanche) — a
  punição é o tempo perdido e a ida à lixeira.
- Os mini-ícones do pedido têm 3 pixels de largura: pão e queijo
  são ambos amarelos (o queijo tem ponto vermelho e pingos, o
  pão de cima é a cúpula) e carne e tomate são ambos vermelhos
  (o tomate tem o cabinho verde). A setinha sobre o balcão que
  pede o ingrediente carregado ajuda a não errar o destino.
- As esteiras têm sentidos alternados e velocidade única por
  fase; não há a aceleração temporária nem os clientes animados
  do original, e os sons são efeitos originais simples, sem a
  música de abertura.
- A versão BASIC de reserva passa de `0x3FFF` no BSS (até
  `0x402B`); a principal (TLOAD) cabe nos 16 KB da máquina base
  com 435 bytes de folga (BSS até `0x3E4D`).
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade das
  esteiras, prazos e gorjeta depois do primeiro teste real.

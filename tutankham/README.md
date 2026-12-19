# TUTANKHAM MC-1000

Conversão homebrew inspirada no clássico explorador da tumba
(Tutankham, versão Atari 2600, Parker Bros.), recriada do zero
em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
câmaras, desenhos e sons são originais — nenhum código, gráfico
ou som do cartucho original foi copiado. Conjunto
**MC 1000 Software**, pedido de Marcelo Coelho Silva.

**Crédito: Marcelo Coelho Silva** (também na tela de título).

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Montezuma): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo
AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental com save-under, temporização compensada por dt,
página de variáveis do modo de jogo reinicializada com placar
espelhado e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`,
  CSS=0: verde, amarelo, azul e vermelho.
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): chave, porta trancada, tesouro, bomba-relâmpago,
  buracos e os quatro monstros se distinguem por cor sobre o
  chão azul da tumba, e a parede de pedra amarela com
  argamassa vermelha pede as 4 cores. Em 2 cores esses
  elementos se confundiriam e a leitura da câmara — que é a
  mecânica central — se perderia; a resolução maior do RG6 não
  compensaria.
- A câmara é desenhada na transição e na rolagem: a rolagem
  horizontal anda em passos de 8 px deslocando a VRAM em
  assembly e desenhando só a coluna que entrou. Dentro da
  câmara, só as entidades que mudam são apagadas e
  redesenhadas, com **save-under** (os bytes da VRAM sob cada
  sprite são guardados antes de desenhar e restaurados ao
  apagar) — nada de apagar a tela toda a cada quadro.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`:
  carregamento por **TLOAD**, origem `0x0100`, entrada em
  `0x0200`, página de variáveis de sistema do modo de jogo em
  `0x0100`–`0x01FF`.
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros (música/shape desligados, ganchos `MC_JOB`/`MC_JOBM`
  como `RET`, placares zerados) e **espelha o placar** nas
  variáveis do modo de jogo (pontos/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **4 câmaras originais** de 20×10 células (320×160 px), com
  **rolagem horizontal** acompanhando o explorador. Em cada
  câmara, a **chave** fica antes da **porta trancada**, e a
  porta é a única passagem para a **saída**: sem a chave ela
  barra; encostar com a chave abre, consome a chave e vale
  **200** pontos. Sair da câmara vale **500** e leva à seguinte;
  depois da quarta, o **nível** sobe e as câmaras recomeçam com
  monstros mais numerosos, mais rápidos e nascendo em intervalos
  menores.
- **Tiro só na horizontal**, na direção que o explorador encara
  (a regra assinatura do original): um tiro por vez, alcance de
  ~110 px, para na parede e na porta trancada. Matar monstro a
  tiro vale **100**.
- **Bomba-relâmpago (flash)**: **baixo + fogo** dispara um clarão
  que limpa todos os monstros da tela, valendo **50** por
  monstro. Começa com 2 cargas, guarda até 5, pega mais nos
  itens de relâmpago espalhados pelas câmaras e entra em cada
  câmara com pelo menos 1.
- **Monstros saem dos buracos** (longe do explorador) e
  **perseguem pelos corredores**, desviando das paredes:
  escaravelho, morcego, cobra e múmia, até 4 ao mesmo tempo
  conforme a câmara e o nível. Encostar em monstro perde uma
  vida e renasce no início da câmara, piscando invulnerável por
  instantes (a câmara é restaurada: chave, tesouros e porta
  voltam; a chave já carregada e as cargas de flash são
  mantidas).
- **Tesouros** valem 100/200/300/500 em rodízio; chave e item de
  flash valem **100**. **3 vidas**, vida extra a cada 10.000
  pontos (máx. 5). HUD com pontos (6 dígitos), vidas,
  câmara–nível, cargas de flash e a chave carregada. Recorde
  guardado enquanto o programa estiver ligado; telas de título
  e de fim de jogo com estatísticas.
- Som AY original: tiro, item, chave/porta, morte de monstro,
  morte do explorador, clarão do flash (ruído) e fanfarra de
  câmara/nível.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Andar esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita |
| Andar cima/baixo | `Q` (ou `I`) / `A` | cima / baixo |
| Atirar (horizontal) | `M` ou espaço | botão de fogo |
| Bomba-relâmpago | `A` + `M`/espaço | baixo + fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`tutankham.wav`** (fita em áudio; o jogo tem
quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `tutankham.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `tutankham.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `tutankham-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`. Atenção: a
  reserva carrega mais alto e **passa dos 16 KB** (ver
  "Arquivos") — ela pede máquina com mais memória; a versão de
  16 KB é a principal, de TLOAD.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/tutankham.c` — código-fonte completo e original
  (~1.760 linhas, com o motor reaproveitado dos portes
  anteriores).
- `tutankham.bin` / `tutankham.cas` / `tutankham.wav` —
  principal (modo de jogo/TLOAD, origem `0x0100`, **16.112
  bytes**; pelo `.map`, `__tail = 0x3FF0`, folga de 16 bytes até
  o fim dos 16 KB da máquina base — cabe, apertado).
- `tutankham-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (**15.865 bytes**; origem `0x03D5` e `__tail = 0x41CE`,
  ou seja, a BSS passa 462 bytes além de `0x3FFF` — a reserva
  **não cabe nos 16 KB** e exige máquina com mais RAM; a versão
  de 16 KB é a principal).
- `tutankham.map` / `tutankham-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o tutankham src/tutankham.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o tutankham-basic src/tutankham.c
```

## O que foi testado

- Compilação das duas variantes; tamanhos conferidos contra os
  16 KB da máquina base pelo `.map` (principal com folga de
  16 bytes; reserva passando, declarado acima).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **27/27 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado na câmara 1/nível 1/
  3 vidas/2 flash, `P` andando, `Q` subindo sem cancelar,
  rolagem horizontal acompanhando o explorador, chave pega,
  porta trancada barrando sem a chave e abrindo/consumindo com
  ela até a saída para a câmara 2, tesouro pontuando, monstro
  saindo do buraco, tiro horizontal matando (+100),
  bomba-relâmpago (baixo+fogo) limpando a tela e consumindo uma
  carga, contato com monstro perdendo vida e renascendo, e o
  fogo começando no modo joystick com direita/cima andando e
  baixo+fogo disparando o flash. `preview.png` e
  `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **4 câmaras** originais em sequência (o original tem mais e
  maiores), com rolagem só horizontal e em passos de 8 px — sem
  rolagem vertical nem suave pixel a pixel.
- Um jogador só; sem mapa da tumba, sem relógio/contagem e sem
  as variações de dificuldade do cartucho.
- A perseguição dos monstros é simples (segue o explorador
  desviando da parede, sem busca de caminho): um monstro pode
  ficar rondando atrás de uma parede em vez de achar a volta.
- Um tiro por vez e alcance limitado; a bomba-relâmpago é
  garantida em pelo menos 1 carga por câmara, o que facilita em
  relação ao original.
- Morrer restaura a câmara inteira (chave, tesouros e porta
  voltam), embora a chave carregada e o flash sejam mantidos.
- Placar com teto de 60.000 pontos (16 bits) e recorde só
  enquanto o programa estiver ligado.
- Sem música de abertura nem sons de ambiente; os efeitos são
  originais e simples, e o explorador tem dois quadros de
  corrida.

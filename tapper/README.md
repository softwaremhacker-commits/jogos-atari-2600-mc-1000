# TAPPER MC-1000

Conversão homebrew inspirada no clássico do garçom que serve
cerveja em 4 balcões (Tapper, Atari 2600), recriada do zero em
C para o **CCE MC-1000** (z88dk, alvo `+mc1000`). Código,
desenhos e sons são originais — nenhum código ou gráfico do
cartucho original foi copiado. Conjunto **MC 1000 Software**,
pedido de Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!, Keystone Kapers): modo de jogo do MC-1000,
IRQ própria de 368 Hz só contando ticks, leitura direta da
matriz pelo AY-3-8910 (reescrevendo o registrador de direção a
cada varredura), modo de entrada escolhido por quem começa,
desenho incremental sem apagar a tela, temporização
compensada por dt (com o resto acumulado, para a velocidade
não depender do quadro), página de variáveis do modo de jogo
reinicializada com placar espelhado e serviços de IRQ da ROM
**não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): a cena pede cor para distinguir de relance a
  cerveja e o tampo do balcão (amarelo), o garçom (avental
  amarelo, camisa verde, chapéu vermelho), os clientes
  (camisas verde/vermelha, chapéus de cores distintas), a
  caneca cheia da vazia e a gorjeta dourada. Os 4 balcões
  empilhados usam a altura toda dos dois modos, e os 128 de
  largura bastam para o deslize da caneca de ponta a ponta.
  No RG6 a cena viraria branco sobre preto e caneca cheia,
  vazia, garçom e cliente se confundiriam pela forma. Não
  ficou dúvida entre os modos.
- **CSS=0** (verde, amarelo, azul, vermelho) foi escolhido
  deliberadamente: azul é a parede, amarelo são tampo,
  cerveja e avental, verde são frente do balcão, portas e
  camisas, vermelho são barris, chapéus e perigos. O CSS=1
  (buff, ciano, magenta, laranja) foi descartado: não haveria
  azul para a parede nem verde para o balcão.
- A cena é desenhada uma vez por fase. Dentro da fase, só as
  entidades que mudam são apagadas e redesenhadas, com
  **save-under** (os bytes da VRAM sob cada sprite são
  guardados antes de desenhar e restaurados ao apagar, na
  ordem inversa do desenho) — nada de apagar a tela toda a
  cada quadro. O garçom parado nem é apagado nem redesenhado.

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

- **4 balcões** empilhados, com porta dos clientes à esquerda
  e barril com torneira à direita, onde fica o garçom. Os
  clientes entram pela porta e **avançam pelo balcão pedindo
  cerveja**, em fila (quem está atrás espera quem está na
  frente), até 3 por balcão.
- **Servir**: fique no balcão, **segure o fogo para encher a
  caneca** sob a torneira (o nível sobe na tela; encher até o
  fim faz a caneca sair sozinha) e **solte para ela deslizar**
  até o cliente mais próximo da ponta. Ele bebe, é
  **empurrado de volta para a porta** e **devolve a caneca
  vazia deslizando** — o garçom precisa estar naquele balcão
  para **aparar**. Cliente empurrado até a porta vai embora
  satisfeito.
- **Perde uma vida** (3 no começo, vida extra a cada 10000
  pontos) se: um **cliente chegar à ponta** do balcão; uma
  **caneca cheia cair no chão** (encher para balcão vazio, ou
  o cliente sair antes de ela chegar); ou uma **caneca vazia
  não for aparada**. Depois da perda, os balcões recomeçam na
  mesma fase, com pontos e meta mantidos.
- **Pontos**: servir **50**, cliente que sai satisfeito
  **100**, **gorjeta 1500** (aparece de vez em quando no
  balcão depois de servir; apanhe com **esquerda** estando
  naquele balcão, antes de ela sumir) e **bônus de 500** ao
  cumprir a meta da fase. Recorde guardado enquanto o
  programa estiver ligado.
- **Fases com meta de servidos** (10 na fase 1, +2 por fase,
  até 30) e **velocidade crescente**: clientes mais rápidos e
  entrando com mais frequência a cada fase. Os cenários
  alternam a cada fase, simplificados: **bar** (prateleira de
  garrafas), **arena esportiva** (bandeirinhas), **punk**
  (cartazes) e **espaço** (estrelas e planeta), com parede e
  frente do balcão mudando de cor.
- Som AY original: deslize da caneca, cliente servido,
  caneca quebrando com ruído, moeda da gorjeta, aparada,
  fanfarra da meta e fim de jogo.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Trocar de balcão | `Q` sobe / `A` desce | cima / baixo |
| Encher a caneca | segurar `M` ou espaço | segurar o fogo |
| Soltar (deslizar) | soltar `M`/espaço | soltar o fogo |
| Apanhar gorjeta | `O` (esquerda) no balcão dela | esquerda no balcão dela |
| Título/banner/fim: começar/pular | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe de balcão; no modo joystick, o mesmo ponto elétrico é o
"baixo". Trocar de balcão no meio do enchimento cancela a
caneca que estava enchendo.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`tapper.wav`** (fita em áudio; o jogo
tem cerca de 15 KB, então o carregamento leva alguns minutos).

1. Copie `tapper.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando)
   → **File Manager → Cassette** → selecione `tapper.wav`.
   (Só estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick), segurando um instante.

### Se não carregar

- **Versão alternativa (BASIC):** `tapper-basic.wav`, monte
  do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no
  prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para um MC-1000 real, recompilar sem esse flag.

## Arquivos

- `src/tapper.c` — código-fonte completo e original
  (~1.570 linhas, com o motor reaproveitado dos portes
  anteriores).
- `tapper.bin` / `tapper.cas` / `tapper.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.601 bytes; BSS
  termina em `0x3DF1`, folga de 527 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `tapper-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.354 bytes; BSS até `0x3FCF`, folga de 48 bytes —
  **cabe nos 16 KB**, mas justo).
- `tapper.map` / `tapper-basic.map` — símbolos do build (o
  smoke test lê as variáveis por eles).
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o tapper src/tapper.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o tapper-basic src/tapper.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e BSS
  conferidos contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **26/26 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1
  próprio, título desenhado, `M` começando no modo teclado
  (fase 1, 3 vidas), `Q`/`A` trocando de balcão, segurar e
  soltar o fogo servindo o cliente (+50), caneca vazia
  voltando e sendo aparada sem perder vida, caneca vazia sem
  aparar perdendo vida e retomando, cliente na ponta perdendo
  vida, encher para balcão vazio derrubando a caneca e
  perdendo vida, gorjeta apanhada com esquerda (+1500), meta
  cumprida com bônus avançando para a fase 2, última vida
  encerrando a partida, fogo começando no modo joystick com
  baixo/cima trocando de balcão e o fogo enchendo/soltando e
  servindo. `preview.png` e `preview-title.png` saíram daí
  (melhor quadro de uma janela curta).
- **Não provado pelo smoke test:** carregamento da fita,
  cores exatas, ritmo/velocidade e leitura de teclado/joystick
  de tela no MAME4droid de verdade — é o teste do Marcelo. Se
  algo parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- As fases são simplificadas: os 4 cenários (bar, arena,
  punk, espaço) mudam decoração e cores, mas a mecânica é a
  mesma, com meta de servidos e velocidade crescente; não há
  a rodada bônus de sacudir as latinhas nem as dançarinas do
  original, e a gorjeta é apanhada com esquerda no balcão
  dela (o garçom não anda ao longo do balcão).
- O cliente empurrado até a porta sai depois de beber e
  devolver a caneca; não há animação de saída nem clientes
  com sede diferente por tipo (só velocidade varia um pouco).
- Soltar o fogo com a caneca quase vazia (enchimento muito
  curto) cancela o envio em vez de deslizar uma caneca pela
  metade; segurar até encher de tudo faz ela sair sozinha.
- A troca de fase e a retomada após perda redesenham a cena
  inteira (custo do desenho em C do sdcc); durante a partida
  o desenho é incremental, com a lógica compensada por dt
  para 30 passos por segundo.
- Sem a música/efeitos do original; os sons são originais e
  simples. Um jogador só.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidades,
  frequência de entrada dos clientes e do tempo de
  enchimento depois do primeiro teste real.

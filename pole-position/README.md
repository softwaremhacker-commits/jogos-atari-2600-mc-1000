# Pole Position MC-1000

Conversão homebrew inspirada na clássica corrida de Fórmula 1
atrás do carro (Pole Position, Atari 2600), recriada do zero em
C e assembly para o **CCE MC-1000** (z88dk, alvo `+mc1000`), no
conjunto **MC 1000 Software** de **Marcelo Coelho Silva**.
Código, desenhos e sons são originais — nenhum código ou gráfico
do cartucho original foi copiado. Reaproveita o motor pseudo-3D
do porte Enduro MC-1000 do mesmo conjunto: pista em perspectiva
desenhada por rotina assembly sem apagar a tela, leitura direta
da matriz pelo AY-3-8910, IRQ própria e modo de jogo
inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000`, paleta CSS=0 pela porta `0x80` (`0x98`): verde,
  amarelo, azul e vermelho.
- A cor é essencial neste jogo: céu e asfalto azuis, grama e
  montanhas verdes, bordas vermelho/amarelo alternando com o
  movimento, placas vermelhas com miolo amarelo, poças de óleo
  amarelas nas bordas da pista e carros de cores distintas. Em
  RG6/HGR (256×192, 2 cores) a pista ganharia resolução, mas
  perderia todas essas referências de leitura — por isso o CG6
  foi o modo escolhido, sem dúvida de modo.
- A pista é desenhada em meia resolução vertical (45 linhas
  lógicas duplicadas) e os carros, placas e poças são escalados
  pela distância. O ritmo medido no smoke test é de cerca de
  **8 quadros por segundo**, com o passo do jogo compensado pelo
  tempo real (`dt` pelos ticks), então a velocidade da corrida
  não depende da taxa de quadros.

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
  `MC_SCOREA` (pontos, byte baixo) e `MC_SCOREB` (volta atual).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Regras reproduzidas, adaptadas aos limites do MC-1000:

- **Volta de classificação** contra o relógio, sem rivais:
  1 volta em **60 segundos**, com contagem de largada 3-2-1.
  Não completar a tempo é fim de jogo ("NAO CLASSIFICOU"). O
  tempo da volta define a **posição de largada** (até 36 s =
  pole position; até 41 s = 2ª; até 47 s = 3ª; acima = 4ª) e um
  bônus de pontos (800/600/400/200).
- **Corrida de 4 voltas com rivais**, largando da posição
  conquistada, com **60 segundos** iniciais e **+34 segundos de
  tempo extra a cada volta completada** (aviso "TEMPO EXTRA!").
  Completar as 4 voltas rende bônus pelo tempo restante
  (20 pontos por segundo); o relógio zerar é fim de jogo.
- **Circuito fixo** com retas e curvas para os dois lados: a
  curva **empurra o carro para fora** (força centrífuga) e nas
  curvas fortes é preciso contra-virar e/ou reduzir.
- **Câmbio baixo/alto**: a marcha baixa acelera forte até cerca
  de **155 km/h**; a alta chega a cerca de **285 km/h**, mas
  pede embalo (engatar cedo demais acelera devagar) e reduzir
  em velocidade alta segura o carro pelo freio motor. O painel
  mostra a marcha atual (BAIXA/ALTA) e o som do motor cai ao
  engatar a alta e volta a subir com a rotação.
- **Placas** fora da pista e **poças de óleo** nas bordas:
  bater numa placa derruba a velocidade para ~45 km/h; passar
  pelo óleo faz o carro **derrapar** para o lado da poça, com
  a direção respondendo menos por um instante.
- **Batida em rival** derruba a velocidade para ~60 km/h e
  balança o carro, sem contar a ultrapassagem. **Ultrapassar
  vale 50 pontos** de bônus. Sair da pista segura o carro em
  ~95 km/h com trepidação no som.
- Painel superior com fase (CLASSIF ou VOLTA x/4), **tempo**
  restante (vermelho nos últimos 10 s) e posição de largada;
  painel inferior com **velocímetro** (km/h), **marcha** e
  **pontos**. Tela final com posição, tempo de classificação,
  carros ultrapassados e pontos.
- Som AY original: motor cuja altura segue a rotação da marcha,
  blip na troca de marcha, sopro na ultrapassagem, ruído na
  batida/derrapagem/acostamento, fanfarra na largada e no tempo
  extra e notas descendo no fim.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Direção | `O`/`P` (ou `Y`/`1`) | esquerda/direita |
| Acelerar | `Q` (ou `I`) | cima |
| Frear | `A` | baixo |
| Trocar a marcha (baixa/alta) | `M` ou espaço | botão de fogo |
| Título: começar / fim: voltar | `M` ou espaço | botão de fogo (ou `9`) |

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: no driver
do MC-1000 o joystick 1 só entra na matriz do teclado com essa
opção ligada, e nenhum código do jogo consegue ligá-la de dentro.
O teclado virtual funciona independentemente dela. Não misture os
modos no meio da corrida.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`poleposition.wav`** (fita cassete em áudio).

1. Copie `poleposition.wav` para a pasta **`MAME4droid/roms`** do
   celular, ao lado do `mc1000.zip` (confira se o nome ficou
   exatamente `poleposition.wav`, sem sufixo `(1)`). O arquivo na
   pasta não monta a fita sozinho.
2. Abra o MAME4droid e inicie o **MC-1000 vazio** (`[Inicia vazio]`),
   até aparecer a tela verde do BASIC com o prompt `OK`.
3. Abra o menu do MAME a partir da máquina rodando (**START+COIN**
   juntos) e vá em **File Manager → Cassette** (Gerenciador de
   Arquivos). Selecione `poleposition.wav`.
4. **Tape Control → Rewind** para rebobinar a fita.
5. De volta ao BASIC, digite **`TLOAD`** e aperte Enter. A tela
   fica parada enquanto a máquina escuta a fita — é esperado.
6. Menu do MAME → **Tape Control → Play**. Aguarde o carregamento.
7. O jogo inicia sozinho na tela de título. Comece com **`M`**
   (teclado: `O`/`P` direção, `Q` acelera, `A` freia, `M` troca a
   marcha) ou com o **fogo do joystick** (direção nas setas, cima
   acelera, baixo freia, fogo troca a marcha).

### Se não carregar

- **Versão alternativa (BASIC):** use `poleposition-basic.wav`,
  monte a fita do mesmo jeito, rebobine, digite **`LOAD`**, dê
  Play e, quando voltar o prompt `OK`, digite **`RUN`**.
- Confira se a fita foi rebobinada antes de tentar de novo, e se o
  Play foi acionado depois do `TLOAD`/`LOAD`.

Os arquivos `.cas` são o mesmo programa no formato de fita usado
por outros emuladores do MC-1000; no MAME, use o `.wav`.

## Arquivos

- `src/poleposition.c` — código-fonte completo e original (C +
  assembly da pista, dos carros e dos preenchimentos).
- `poleposition.bin` / `poleposition.cas` / `poleposition.wav` —
  versão principal (modo de jogo/TLOAD, origem `0x0100`,
  14.797 bytes; BSS termina em `0x3ACD`, cabe nos 16 KB da
  máquina base com folga de pilha).
- `poleposition-basic.bin` / `.cas` / `.wav` — versão alternativa
  para `LOAD` + `RUN` (14.550 bytes; BSS termina em `0x3CAB`,
  também cabe nos 16 KB).
- `poleposition.map` / `poleposition-basic.map` — mapas de
  símbolos do build (o smoke test lê as variáveis do jogo por
  eles).
- `build.sh` — recompila as duas versões com o z88dk.
- `tests/smoke_z80.py` — teste de fumaça em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas capturadas nesse
  teste.

## Como recompilar

```sh
./build.sh
```

Requer o z88dk com o alvo `+mc1000` (o script usa o z88dk local do
projeto do Freeway, `../freeway-mc1000/tools/z88dk`, se existir,
senão o `zcc` do PATH). Comandos equivalentes:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o poleposition src/poleposition.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o poleposition-basic src/poleposition.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e fim da BSS
  conferidos contra os 16 KB de RAM (as duas cabem).
- Smoke test em emulador Z80 genérico (sem BIOS), com a matriz do
  AY simulada impondo a direção do registrador 7 (começando de
  propósito com a direção errada): **36 verificações** — vídeo CG6
  CSS=0, reg7 correto já no título e reescrito nas varreduras,
  linhas Y0/Y1/Y4/Y5/Y7 varridas, variáveis do modo de jogo
  inicializadas, vetor IM1 na IRQ própria, título desenhado, `M`
  começando no modo teclado na classificação (marcha baixa, 60 s,
  contagem de largada segurando o carro), `Q` acelerando sem
  cancelar, ritmo de quadros dirigindo (~8 fps), teto da marcha
  baixa, `M` engatando a alta e passando do teto da baixa,
  `P`/`O` dirigindo para os dois lados, `A` freando,
  classificação em 35 s virando corrida na pole com bônus,
  ultrapassagem contando e dando 50 pontos, classificação lenta
  largando em 3º, volta completada dando tempo extra e avançando
  a volta, fim das 4 voltas voltando ao título, tempo esgotado
  na classificação não classificando, batida em rival e em placa
  derrubando a velocidade, poça de óleo fazendo derrapar, e fogo
  começando no modo joystick com cima acelerando, fogo trocando
  a marcha, direita dirigindo e baixo (bit Q) freando. As imagens
  em `preview.png` e `preview-title.png` saíram desse teste.
- **Não provado pelo smoke test:** carregamento da fita (TLOAD e
  LOAD/RUN), cores exatas da paleta, ritmo e sensação de direção
  e de câmbio, e leitura de teclado/joystick no MAME4droid do
  Marcelo (incluindo se a opção "JOYSTICK A (P1) keyboard
  mapping" está ligada). Se algo parecer errado na tela, uma foto
  ajuda a diagnosticar.

## Limitações declaradas

- 1 jogador (o original também é para 1 jogador) e uma única
  pista/circuito fixo, sem escolha de pista nem de número de
  voltas: são sempre 4 voltas de corrida após a classificação.
- A posição de largada influencia o bônus de pontos e é mostrada
  no painel, mas os rivais largam sempre à frente em fila; não há
  grade de largada desenhada carro a carro nem posição corrente
  durante a corrida (o painel mostra a posição de largada).
- Rivais não mudam de faixa nem desviam; carro que foge na frente
  é substituído por outro longe, sem contar como ultrapassagem.
- Cerca de 8 quadros por segundo, com a pista em meia resolução
  vertical e bordas em granularidade de byte (4 px) perto do
  horizonte; o passo do jogo é compensado pelo tempo real.
- Sem explosão/animação de acidente: a batida derruba a
  velocidade, balança o carro e ele segue na corrida.
- O WAV usa a opção `--fast` do z88dk (pensada para emulador);
  para um MC-1000 real, gerar sem `--fast`.

---

Preparado por Marcelo Coelho Silva, para o conjunto MC 1000
Software.

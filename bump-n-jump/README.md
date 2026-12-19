# Bump 'n' Jump MC-1000

Conversão homebrew inspirada no clássico do carro que sobe a
pista empurrando os rivais e pulando a água (Bump 'n' Jump,
Atari 2600), recriada do zero em C e assembly para o **CCE
MC-1000** (z88dk, alvo `+mc1000`), no conjunto **MC 1000
Software** de **Marcelo Coelho Silva**. Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
foi copiado. Motor no padrão dos portes Pole Position e Moon
Patrol do mesmo conjunto: leitura direta da matriz pelo
AY-3-8910, IRQ própria e modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000`, paleta CSS=0 pela porta `0x80` (`0x98`): verde,
  amarelo, azul e vermelho.
- A cor é a leitura do jogo: **grama verde, pista de terra
  amarela, água azul, bordas vermelhas**, carro do jogador
  vermelho e rivais azuis/verdes. Em RG6/HGR (256×192, 2 cores)
  a pista ganharia resolução, mas água, grama e pista virariam
  o mesmo branco sobre preto — e é justamente saber onde pode
  cair sem morrer que define o jogo. Por isso o CG6 foi o modo
  escolhido, sem dúvida de modo.
- A rolagem é **incremental**: a faixa da pista na VRAM é
  deslocada para baixo em assembly (LDDR) conforme a distância
  anda, e só as faixas novas do topo são desenhadas (a pista é
  função determinística da distância, em degraus de 6 px).
  Entidades são apagadas repintando o fundo procedural da
  caixa. O ritmo medido no smoke test é de cerca de **9 quadros
  por segundo** dirigindo, com o passo do jogo compensado pelo
  tempo real (`dt` pelos ticks), então a velocidade do carro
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
  `MC_SCOREA` (pontos/128) e `MC_SCOREB` (fase atual).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

Regras reproduzidas, adaptadas aos limites do MC-1000:

- **Carro subindo a pista com rolagem vertical**: acelerar e
  frear de verdade (velocidade de 0 a **180 km/h** no painel),
  direção com inércia e pista que **faz curvas** — o centro e a
  largura interpolam entre trechos de 256 px em ciclo de dez
  tipos (reta, curva, estreita, água dos lados, vão de água,
  ilha), girado a cada fase.
- **Empurrar os rivais** é o coração do jogo: encostar de lado
  joga o rival para fora com impulso; rival que cai **na água
  vale 200 pontos**, que sai longe **na grama vale 150** e que
  bate **numa pedra vale 200**. Batida atrás embala o rival e
  segura o jogador. Ultrapassar limpo vale 10 pontos, e a
  distância rende 10 pontos a cada 80 px. Até 4 rivais por vez
  (mais e mais rápidos a cada fase), que tentam voltar para a
  faixa deles depois do empurrão.
- **Pular com o botão, só acima de 120 km/h**: abaixo disso o
  salto é negado (som de recusa). O salto atravessa os **vãos
  de água** que cortam a pista (faixas amarelas marcam as
  bordas do vão) e também passa por cima de rivais e pedras.
  Cair no vão ou sair da pista para a água **perde o carro**;
  na grama o carro só é segurado (teto de ~100 km/h). Bater
  numa **pedra** na pista também perde o carro.
- **Fases com distância e combustível**, como no original: cada
  fase tem **3.200 px** de pista; o tanque (barra COMB) drena
  com o carro andando e um pouco mais acelerando — zerar perde
  o carro. Completar a fase **reabastece**, dá bônus pelo
  combustível restante e a pista **estreita** na fase seguinte.
- **3 vidas**, vida extra a cada 5.000 pontos (máximo de 5),
  renascimento um pouco atrás com invulnerabilidade breve e
  tela final com pontos, fase e recorde da sessão. Painel
  superior com pontos, fase, vidas, combustível e velocímetro.
- Som AY original: motor cuja altura segue a velocidade,
  batida do empurrão, subida do salto, pouso, explosão do
  rival destruído, morte, fanfarra de fase e de vida extra e
  recusa do salto devagar.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Direção | `O`/`P` (ou `Y`/`1`) | esquerda/direita |
| Acelerar | `Q` (ou `I`) | cima |
| Frear | `A` | baixo |
| Pular (acima de 120 km/h) | `M` ou espaço | botão de fogo |
| Título: começar / fim: voltar | `M` ou espaço | botão de fogo (ou `9`) |

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: no driver
do MC-1000 o joystick 1 só entra na matriz do teclado com essa
opção ligada, e nenhum código do jogo consegue ligá-la de dentro.
O teclado virtual funciona independentemente dela. Não misture os
modos no meio da corrida.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`bumpnjump.wav`** (fita cassete em áudio).

1. Copie `bumpnjump.wav` para a pasta **`MAME4droid/roms`** do
   celular, ao lado do `mc1000.zip` (confira se o nome ficou
   exatamente `bumpnjump.wav`, sem sufixo `(1)`). O arquivo na
   pasta não monta a fita sozinho.
2. Abra o MAME4droid e inicie o **MC-1000 vazio** (`[Inicia vazio]`),
   até aparecer a tela verde do BASIC com o prompt `OK`.
3. Abra o menu do MAME a partir da máquina rodando (**START+COIN**
   juntos) e vá em **File Manager → Cassette** (Gerenciador de
   Arquivos). Selecione `bumpnjump.wav`.
4. **Tape Control → Rewind** para rebobinar a fita.
5. De volta ao BASIC, digite **`TLOAD`** e aperte Enter. A tela
   fica parada enquanto a máquina escuta a fita — é esperado.
6. Menu do MAME → **Tape Control → Play**. Aguarde o carregamento.
7. O jogo inicia sozinho na tela de título. Comece com **`M`**
   (teclado: `O`/`P` direção, `Q` acelera, `A` freia, `M` pula)
   ou com o **fogo do joystick** (direção nas setas, cima
   acelera, baixo freia, fogo pula).

### Se não carregar

- **Versão alternativa (BASIC):** use `bumpnjump-basic.wav`,
  monte a fita do mesmo jeito, rebobine, digite **`LOAD`**, dê
  Play e, quando voltar o prompt `OK`, digite **`RUN`**.
- Confira se a fita foi rebobinada antes de tentar de novo, e se o
  Play foi acionado depois do `TLOAD`/`LOAD`.

Os arquivos `.cas` são o mesmo programa no formato de fita usado
por outros emuladores do MC-1000; no MAME, use o `.wav`.

## Arquivos

- `src/bumpnjump.c` — código-fonte completo e original (C +
  assembly da rolagem, dos preenchimentos e da varredura).
- `bumpnjump.bin` / `bumpnjump.cas` / `bumpnjump.wav` — versão
  principal (modo de jogo/TLOAD, origem `0x0100`, 15.519 bytes;
  BSS termina em `0x3D9F`, **cabe nos 16 KB** da máquina base
  com ~600 bytes de folga de pilha).
- `bumpnjump-basic.bin` / `.cas` / `.wav` — versão alternativa
  para `LOAD` + `RUN` (15.272 bytes; BSS termina em `0x3F7D`,
  também cabe nos 16 KB, mas com folga de pilha bem menor, de
  ~130 bytes — a principal é a recomendada).
- `bumpnjump.map` / `bumpnjump-basic.map` — mapas de símbolos do
  build (o smoke test lê as variáveis do jogo por eles).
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o bumpnjump src/bumpnjump.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o bumpnjump-basic src/bumpnjump.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e fim da BSS
  conferidos contra os 16 KB de RAM (as duas cabem, a reserva
  com folga pequena).
- Smoke test em emulador Z80 genérico (sem BIOS), com a matriz do
  AY simulada impondo a direção do registrador 7 (começando de
  propósito com a direção errada): **34 verificações** — vídeo CG6
  CSS=0, reg7 correto já no título e reescrito nas varreduras,
  linhas Y0/Y1/Y4/Y5/Y7 varridas, variáveis do modo de jogo
  inicializadas, vetor IM1 na IRQ própria, título desenhado, `M`
  começando no modo teclado (fase 1, 3 vidas, tanque cheio),
  salto negado em baixa velocidade, `Q` acelerando com a pista
  rolando, `P`/`O` dirigindo para os dois lados, `M` pulando em
  velocidade e pousando, `A` freando, placar espelhado no modo
  de jogo, prévia com água/pista/carros capturada, empurrão
  encostando no rival, rival fora da pista na água destruído e
  pontuando, pular o vão de água atravessando sem morrer e sem
  pular caindo na água e perdendo a vida, completar a distância
  avançando a fase com bônus e tanque cheio, combustível zerado
  perdendo o carro, fogo começando no modo joystick com cima
  acelerando, direita/esquerda dirigindo, baixo (bit Q) freando
  e fogo pulando, e morte com 1 vida encerrando o jogo com volta
  ao título. As imagens em `preview.png` e `preview-title.png`
  saíram desse teste e foram conferidas visualmente.
- **Não provado pelo smoke test:** carregamento da fita (TLOAD e
  LOAD/RUN), cores exatas da paleta, ritmo e sensação de direção
  e do salto, e leitura de teclado/joystick no MAME4droid do
  Marcelo (incluindo se a opção "JOYSTICK A (P1) keyboard
  mapping" está ligada). Se algo parecer errado na tela, uma foto
  ajuda a diagnosticar.

## Limitações declaradas

- 1 jogador (o original também é para 1 jogador) e fases
  geradas pelo mesmo ciclo de trechos girado a cada fase, sem
  pista desenhada à mão nem escolha de dificuldade.
- Cerca de 9 quadros por segundo, com a geometria da pista em
  degraus de 6 px (as bordas andam em escadinha nas curvas); o
  passo do jogo é compensado pelo tempo real.
- A "ilha" é uma faixa de grama ao lado da pista no meio da
  água, não uma pista dividida: não dá para pousar nela nem
  escolher caminho — o vão de água se atravessa pulando inteiro.
- Rivais têm direção simples (voltam para a faixa deles, sem
  desviar de pedras nem do jogador) e não pulam; rival que foge
  na frente some sem pontuar.
- Pedra na pista mata o jogador (não só segura), e o
  combustível substitui qualquer relógio: não há tempo limite
  além do tanque. Placar limitado a 60.000 pontos.
- Sem animação de capotagem: a morte é uma explosão simples e o
  carro renasce um pouco atrás.
- O WAV usa a opção `--fast` do z88dk (pensada para emulador);
  para um MC-1000 real, gerar sem `--fast`.

---

Preparado por Marcelo Coelho Silva, para o conjunto MC 1000
Software.

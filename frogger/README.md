# FROGGER MC-1000

Conversão homebrew inspirada no clássico sapo que atravessa a
rua e o rio (Frogger, da Konami para o NEC PC-6001), recriada
do zero em C para o **CCE MC-1000** (z88dk, alvo `+mc1000`), a
partir de descrições públicas das regras. Código, desenhos e
sons são originais — nenhuma ROM, código ou arte do original
foi copiado. Sequência 02 do conjunto **Jogos PC 6001 -
MC 1000**, pedido de Marcelo Coelho Silva.

**Preparado pelo Dr. Marcelo Coelho Silva, advogado OAB-ES 28266.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo
AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental sem apagar a tela, temporização compensada por dt,
página de variáveis do modo de jogo reinicializada com placar
espelhado e serviços de IRQ da ROM **não** encadeados. Como o
pulo é por borda de tecla e o desenho de 10 faixas é longo, a
matriz também é amostrada entre as faixas do redesenho e
durante a espera do quadro, guardando bordas pendentes para o
próximo loop — um toque curto não se perde entre dois quadros.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): o jogo vive de distinguir de relance rio, margens,
  pista e veículos. Em 2 cores, rio e pista virariam a mesma
  mancha e o sapo se perderia sobre troncos e tartarugas.
  **CSS=0** (verde, amarelo, azul, vermelho) foi escolhido
  deliberadamente: azul é o rio, verde são as margens, a faixa
  central, as tartarugas e o sapo, vermelho é a pista (zona de
  perigo) e amarelo são troncos, baús e detalhes. O CSS=1
  (buff, ciano, magenta, laranja) tiraria justamente o verde
  do sapo e o azul do rio.
- A cena é desenhada uma vez por partida/fase. Depois, só a
  faixa que mudou é repintada: as entidades são desenhadas na
  posição nova e só a faixa exposta atrás de cada uma é apagada
  (como no Freeway); redesenho completo da faixa só quando o
  sapo é apagado por cima dela ou uma tartaruga mergulha. HUD e
  barra de tempo só quando mudam — nada de apagar a tela toda a
  cada quadro.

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
  `MC_SCOREA`/`MC_SCOREB` (16 bits: A = byte baixo, B = alto).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Tabuleiro de 13 faixas**: 5 casas no topo, 5 faixas de rio,
  faixa central segura, 5 faixas de trânsito e a margem de
  partida embaixo. O sapo pula uma faixa/casa por toque nas
  quatro direções (segurar repete após uma pausa).
- **Trânsito**: carros e caminhões em velocidades e sentidos
  alternados por faixa. Encostar num veículo mata.
- **Rio**: troncos (longos, médios e curtos) e grupos de três
  tartarugas carregam o sapo na velocidade da faixa. Um grupo
  de tartarugas **mergulha** em ciclo desencontrado (superfície,
  afundando, submerso, emergindo): ficar sobre o grupo submerso
  afoga. Cair na água sem apoio ou ser levado para fora da tela
  também mata.
- **Casas**: preencher as **5 casas** do topo completa a fase.
  Entrar numa casa já ocupada ou bater na margem entre casas
  mata. De vez em quando aparece uma **mosca bônus** numa casa
  vazia (vale **200** pontos) e, ocasionalmente, um **jacaré**
  numa casa — entrar na casa do jacaré mata.
- **Tempo e pontos**: **45 segundos por sapo** (barra embaixo,
  verde → amarela → vermelha). Avançar para uma faixa nova vale
  **10**; cada casa vale **50 + bônus de tempo** (2 por segundo
  restante); completar a fase vale **1000**. Começa com **3
  vidas**, vida extra a cada **5000** pontos (máximo 5) e cada
  fase seguinte deixa todas as faixas mais rápidas (e o jacaré
  mais frequente). Recorde guardado enquanto o programa estiver
  ligado; telas de título e fim de jogo.
- Som AY original: pulo, casa, mosca, atropelo, respingo,
  jacaré, vida extra e fanfarra da fase.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Pular para cima | `Q` (ou `I`) | cima (ou `I`) |
| Pular para baixo | `A` | baixo (bit do `Q`) |
| Pular esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`frogger.wav`** (fita em áudio; o jogo tem
quase 15 KB, então o carregamento leva alguns minutos).

1. Copie `frogger.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `frogger.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `frogger-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/frogger.c` — código-fonte completo e original (~1650
  linhas, com o motor reaproveitado dos portes anteriores).
- `frogger.bin` / `frogger.cas` / `frogger.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 14.868 bytes; BSS
  termina em `0x3B14`, folga de 1.260 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `frogger-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (14.621 bytes).
- `frogger.map` / `frogger-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o frogger src/frogger.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o frogger-basic src/frogger.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **31/31 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado com 0 pontos/3 vidas/
  fase 1, pulos `P`/`O`/`Q`/`A` com ponto de avanço e placar
  espelhado, atropelo na pista perdendo vida, tronco carregando
  o sapo, queda na água afogando, tartarugas carregando e grupo
  mergulhando até submergir, casa com mosca pontuando bônus,
  jacaré na casa matando, completar as 5 casas subindo de fase,
  tempo esgotado matando e fogo começando no modo joystick com
  as quatro direções pulando. `preview.png` e
  `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- O desenho de 10 faixas móveis é longo para o Z80: no
  simulador o loop roda a poucos quadros por segundo (como o
  Freeway, já provado no aparelho). O dt compensado mantém
  velocidades, tempo e mergulhos em tempo real e a amostragem
  entre faixas guarda os toques, mas o movimento é menos suave
  que o do original — ajuste fino depois do primeiro teste real.
- Sem a cobra da faixa central, a lontra do rio nem o sapo
  fêmea para carregar, do original; o jacaré aparece só na casa
  (não como tronco-jacaré no rio) e entrar na casa dele sempre
  mata, sem a distinção de boca aberta/fechada.
- Pontuação e tempo são próprios (45 s por sapo; casa = 50 +
  bônus de tempo; fase = 1000; vida extra a cada 5000), não os
  valores exatos do cartucho.
- As tartarugas são desenhadas como um grupo único de três
  cascos; o mergulho é por grupo inteiro, em ciclo fixo de 9 s.
- Sem a música de abertura do original; os efeitos são
  originais e simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: cobra na faixa central, ritmo do
  mergulho por fase e ajuste fino de velocidade depois do
  primeiro teste real.

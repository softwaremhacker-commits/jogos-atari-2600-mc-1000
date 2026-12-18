# Space Invaders (CG6) — MC-1000

Conversão homebrew inspirada no clássico do canhão contra a
formação de invasores (Space Invaders, Atari 2600, nº 7 do
catálogo dos 100 principais), recriada do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original foi
copiado. Sequência 02 do conjunto **MC 1000 Software**, pedido de
Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Este título tinha dúvida real de modo de vídeo, então as duas
versões foram geradas da mesma fonte (`-DVIDEO_RG6=0/1`) e, por
decisão de Marcelo em 2026-12-18, **ficam as duas, como dois
jogos distintos** do conjunto: esta é a versão **CG6**
(CG6 128×192, 4 cores); a outra é **Space Invaders (RG6)**, na pasta
`space-invaders-rg6/`. A mecânica é
idêntica; mudam geometria, sprites e cores. Nesta versão:
fileiras coloridas como no 2600 — vermelho, amarelo e verde se repetindo —, escudos amarelos, canhão verde e nave-mãe vermelha; o CG6 não tem preto, então o fundo é azul e a formação de 107 px marcha ~15 px por travessia.

## O jogo

- **Formação de 6 colunas × 6 fileiras** (como no 2600), três
  tipos de invasor em pares de fileiras, animação de pernas a
  cada passo. A formação marcha de lado a lado, **desce** a cada
  travessia e **acelera conforme é destruída**; marcha com o som
  grave de 4 notas em ciclo.
- **Canhão com um tiro por vez** (segurar o fogo refaz o tiro);
  tiro contra tiro se anulam.
- **4 escudos/bunkers** de células que se desgastam com tiros
  dos dois lados; invasores que descem até eles comem as células
  sob eles.
- **Invasores atiram de volta**: tiros retos, em zigue-zague e
  um mirado da coluna sobre o canhão, em ciclo; até 2 simultâneos
  nas ondas 1–2 e 3 da onda 3 em diante.
- **Nave-mãe bônus** cruza o topo a cada ~20–30 s e vale 50,
  100, 150, 200 ou 300 pontos sorteados.
- **Pontos por fileira:** 30 (cima), 20 (meio), 10 (baixo).
  **3 vidas**, vida extra aos 1500 pontos, renascimento no centro
  com invulnerabilidade breve. Onda seguinte começa mais baixa
  (7 px por onda, até +35), escudos restaurados. **Derrota
  imediata se os invasores chegarem ao nível do canhão.**
- Som AY original: marcha, tiro, explosões, escudo, nave-mãe,
  vida extra e onda limpa.

## Controles

Quem começa escolhe o modo (o joystick 1 divide linhas da matriz
com o teclado).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover o canhão | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Atirar | `M` ou espaço | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Se o joystick de tela do MAME4droid não responder, confira a
opção "JOYSTICK A (P1) keyboard mapping" = On nas configurações
da máquina. O teclado virtual funciona independentemente.

## Como carregar

Fita principal: **`invaders-cg6.wav`** (modo de jogo, cerca de 2 a 3
minutos). Copie o WAV para a pasta `roms` do MAME4droid, ao lado
do `mc1000.zip`, inicie o MC-1000 vazio até o prompt `OK`, monte
a fita em File Manager → Cassette, rebobine (Tape Control →
Rewind), digite **`TLOAD`**, aperte Enter e dê Play em Tape
Control. A tela fica parada enquanto a máquina escuta a fita —
é o esperado. Na tela de título, comece com `M` (teclado) ou com
o fogo do joystick.

Reserva BASIC: **`invaders-cg6-basic.wav`**, monte e rebobine do mesmo
jeito, digite **`LOAD`**, dê Play e, no prompt `OK`, **`RUN`**.
O `.cas` é o mesmo programa para outros emuladores. As fitas
usam timing rápido (`-Cz--fast`, para emulador); para hardware
real, recompilar sem esse flag.

## Arquivos e recompilação

- `src/invaders.c` — fonte completa e original (~2.050 linhas;
  o modo de vídeo entra por `-DVIDEO_RG6=0`).
- `build.sh` — recompila a fita principal e a reserva BASIC
  desta versão.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico,
  parametrizado por modo.

```sh
./build.sh
python3 tests/smoke_z80.py cg6
```

Tamanhos: principal 14.890 bytes; BSS até 0x3B2A, folga de 1.238 bytes nos 16 KB; reserva BASIC 14.643 bytes; BSS até 0x3D08.

## O que foi testado

Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
simulada: **29/29 verificações** nesta versão (porta `0x80` =
`0x98`) — título, início nos dois modos de entrada,
movimento do canhão, marcha e aceleração da formação, tiros
invasores retos e em zigue-zague, tiro do jogador pontuando com
vida extra, escudo desgastando, nave-mãe derrubada, morte e
renascimento, onda limpa avançando mais baixa, invasão
encerrando a partida. **Não provado:** carregamento da fita,
cores exatas, ritmo e teclado/joystick no MAME4droid de verdade
— é o teste do Marcelo.

## Limitações declaradas

- Um jogador só; sem as variações e chaves de dificuldade do
  cartucho do 2600.
- Pontos da nave-mãe sorteados da tabela 50–300, sem a contagem
  de tiros do original.
- Tiros invasores em ciclo fixo reto → zigue-zague → mirado.
- Onda seguinte mais baixa até o teto de +35 px; vida extra uma
  única vez; placar trava em 65.530.
- Tela de título leva ~1,6 s para desenhar; WAV com `--fast`
  (emulador).

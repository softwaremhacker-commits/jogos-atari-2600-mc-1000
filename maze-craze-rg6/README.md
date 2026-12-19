# Maze Craze (RG6) — MC-1000

Conversão homebrew inspirada no clássico da corrida no labirinto
(Maze Craze, Atari 2600, nº 73 do catálogo dos 100 principais),
recriada do zero em C para o **CCE MC-1000** (z88dk, alvo
`+mc1000`). Código, desenhos, labirintos e sons são originais —
nenhum código ou gráfico do cartucho original foi copiado.
Sequência 18 do conjunto **MC 1000 Software**, pedido de Marcelo
Coelho Silva em 2026-12-18.

Preparado por Marcelo Coelho Silva.

Este título tinha dúvida real de modo de vídeo, então as duas
versões foram geradas da mesma fonte e, por decisão de Marcelo em
2026-12-19, **ficam as duas, como dois jogos distintos** do
conjunto: esta é a versão **RG6/HGR 256×192, 2 cores**; a outra é **Maze Craze (CG6)**, na
pasta `maze-craze-cg6/`. A mecânica é idêntica; mudam geometria,
sprites e cores. Nesta versão: branco sobre preto, labirinto bem maior e mais fino, de 15×9 até 18×11 células, 2 a 8 criminosos; jogador, rival e criminosos se distinguem só pelo desenho (chapéu de aba, boné e camisa listrada, máscara).

## O jogo

- **Corrida no labirinto**: você entra pelo lado esquerdo (seta
  de cima) e o rival controlado pela IA entra também pela
  esquerda (seta de baixo). Quem sair primeiro pela **saída do
  lado direito** vence a rodada; vence a partida quem ganhar
  **5 rodadas**.
- **Labirintos gerados por procedimento** a cada rodada, por
  divisão recursiva com atalhos abertos depois; a geração confere
  a distância de cada largada até a saída e refaz o labirinto se
  a corrida ficar injusta demais.
- **Criminosos** vagam pelos corredores: metade anda ao acaso,
  metade persegue você. Se um encostar em você — ou no rival —,
  o capturado **volta ao ponto de partida**, com invulnerabilidade
  breve piscando.
- **Botão de defesa**: o fogo **paralisa por ~3 s os criminosos
  a até 2 células** de você. São **3 cargas por rodada**; a carga
  só é gasta se houver criminoso no alcance.
- **O rival** segue o caminho mais curto até a saída, mas erra de
  propósito: começa a 85% da sua velocidade errando 23% das
  esquinas e fica mais rápido e preciso a cada rodada (até 97% e
  6% de erro).
- **Pontos**: vencer a rodada paga 100 + 15 por carga que sobrou
  + bônus de tempo (até 90). HUD com vitórias, rodada, pontos e
  cargas. Som AY original: largada, paralisia, captura, vitória
  e derrota.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1**.

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover (4 direções) | `Q` cima, `A` baixo, `O` esquerda, `P` direita | direções do joystick |
| Paralisar criminosos | `M` ou espaço | botão de fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

A direção pedida fica guardada e vale na próxima esquina;
inverter o sentido vale na hora. Não misture os modos no meio da
partida. Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira a opção "JOYSTICK A (P1) keyboard
mapping" = On nas configurações da máquina.

## Como carregar

Fita principal: **`maze-craze-rg6.wav`** (modo de jogo). Copie o WAV para
a pasta `roms` do MAME4droid, ao lado do `mc1000.zip`, inicie o
MC-1000 vazio até o prompt `OK`, monte a fita em File Manager →
Cassette, rebobine (Tape Control → Rewind), digite **`TLOAD`**,
aperte Enter e dê Play em Tape Control. A tela fica parada
enquanto a máquina escuta a fita — é o esperado; depois da carga,
o título leva alguns segundos gerando o labirinto de fundo. Na
tela de título, comece com `M` (teclado) ou com o fogo do
joystick.

Reserva BASIC: **`maze-craze-rg6-basic.wav`**, monte e rebobine do mesmo
jeito, digite **`LOAD`**, dê Play e, no prompt `OK`, **`RUN`**.
O `.cas` é o mesmo programa para outros emuladores. As fitas usam
timing rápido (`-Cz--fast`, para emulador); para hardware real,
recompilar sem esse flag.

## Arquivos e recompilação

- `src/maze-craze.c` — fonte completa e original, única para os
  dois modos de vídeo (`-DVIDEO_RG6` liga o RG6).
- `build.sh` — recompila a fita principal e a reserva BASIC
  desta versão.
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico,
  parametrizado pelo nome do binário.

```sh
./build.sh
python3 tests/smoke_z80.py maze-craze-rg6 preview.png preview-title.png
```

Tamanhos: principal 15.736 bytes, BSS até 0x3E78 (folga de 391 bytes nos 16 KB); reserva BASIC 15.489 bytes, BSS até 0x4056 — a reserva passa dos 16 KB e só roda em máquina expandida, declarado aqui; na máquina base use a principal por TLOAD.

## O que foi testado

Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
simulada impondo a direção do reg7: **27/27 verificações** nesta
versão (porta `0x80` = `0x9E`) — título, início nos dois modos
de entrada, labirinto gerado com caminho até a saída, controlador
vencendo a rodada com bônus e placar espelhado, rodada seguinte
maior, parede bloqueando, criminoso capturando e devolvendo ao
início, fogo paralisando e gastando carga, rival avançando sozinho
e vencendo ao sair. **Não provado:** carregamento da fita, cores
exatas, ritmo e teclado/joystick no MAME4droid de verdade — é o
teste do Marcelo (o RG6 ainda não foi confirmado no aparelho dele).

## Limitações declaradas

- Um jogador só, contra o rival da IA; sem as variações do
  original que não couberam (labirinto invisível, ferimentos,
  criminosos que atiram); a variação de defesa é a de paralisar.
- Movimento por corredores (célula a célula, com interpolação e
  direção guardada para a esquina), não livre pixel a pixel.
- Quadro pesado: ~8 quadros/s no CG6 e ~6 no RG6 no emulador do
  smoke test; a velocidade é mantida por compensação de dt, mas o
  movimento é menos suave que os 30 fps nominais.
- Gerar e desenhar cada labirinto leva alguns segundos (título e
  entre rodadas) — é a pausa de "montando o labirinto".
- Criminosos perseguidores usam distância de Manhattan e podem
  ficar presos atrás de uma parede por um tempo; podem se
  sobrepor. Sprites de um quadro só, sem ciclo de pernas.
- WAV com `--fast` (emulador).

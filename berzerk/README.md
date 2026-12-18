# BERZERK MC-1000

Conversão homebrew inspirada no clássico do labirinto
eletrificado (Berzerk, Atari 2600, nº 12 do catálogo Top 100),
recriada do zero em C para o **CCE MC-1000** (z88dk, alvo
`+mc1000`). Código, desenhos, labirintos e sons são originais —
nenhum código ou gráfico do cartucho original foi copiado.
Conjunto **MC 1000 Software**, pedido de Marcelo Coelho Silva em
2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O., Pitfall!): modo de jogo do MC-1000, IRQ própria de
368 Hz só contando ticks, leitura direta da matriz pelo
AY-3-8910 (reescrevendo o registrador de direção a cada
varredura), modo de entrada escolhido por quem começa, desenho
incremental sem apagar a tela, temporização compensada por dt,
página de variáveis do modo de jogo reinicializada com placar
espelhado e serviços de IRQ da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): neste jogo a cor identifica tudo de relance — fundo
  azul escuro, paredes eletrificadas amarelas com fio vermelho,
  robôs vermelhos, jogador verde, tiros amarelos/vermelhos e o
  Evil Otto amarelo de sorriso vermelho. Em 2 cores paredes,
  robôs, jogador e Otto virariam a mesma tinta e o labirinto
  perderia a leitura. A resolução menor não atrapalha: as salas
  são de corredores largos. **CSS=0** (verde, amarelo, azul,
  vermelho) foi escolhido deliberadamente por dar o fundo mais
  escuro (azul) e as cores de perigo (vermelho/amarelo); o CSS=1
  (buff, ciano, magenta, laranja) daria fundo magenta ou claro.
- A sala é desenhada uma vez, na entrada. Dentro dela, só as
  entidades são apagadas e redesenhadas, com **save-under** (os
  bytes da VRAM sob cada sprite são guardados antes de desenhar
  e restaurados ao apagar) — nada de apagar a tela toda a cada
  quadro.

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
  `MC_SCOREA` (pontos/10, saturado em 255).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Salas-labirinto geradas** numa grade 6×5 por divisão
  recursiva (cada parede nova nasce com uma passagem, então toda
  célula é alcançável) e depois ~55% das paredes são removidas,
  abrindo a sala. A semente depende da sala: morrer repete a
  mesma sala, sair gera outra.
- **Paredes eletrificadas**: encostar mata — o jogador e os
  robôs. As **portas** ficam no meio das 4 bordas; sair por uma
  entra na sala seguinte pela porta oposta. Voltar pela porta de
  entrada também gera sala nova.
- **Robôs perseguem e atiram**: andam em direção ao jogador
  (inclusive na diagonal). Os "burros" vão reto e morrem nas
  paredes; os "espertos" tentam contornar. A proporção de
  espertos sobe de 20% na sala 1 a 75% da sala 9 em diante. Na
  sala 1 eles ainda não atiram; da sala 2 em diante atiram
  quando alinhados com o jogador (linha, coluna ou diagonal),
  com precisão, cadência, velocidade do tiro e tiros simultâneos
  crescendo por sala. **Tiro de robô também mata robô** (fogo
  amigo), e tiro que bate na parede morre nela.
- **Jogador atira em 8 direções, parado ao atirar** (como no
  original): segurar o fogo trava o movimento e a direção
  apontada mira; um tiro por vez.
- **Pontos**: 50 por robô destruído — pelo seu tiro, pelo tiro
  de outro robô ou pela parede. **Bônus por limpar a sala**:
  sair com todos os robôs destruídos paga 10 pontos por robô da
  sala, somados na saída.
- **Evil Otto**: se demorar na sala (21 s na sala 1, caindo até
  12 s), o rosto sorridente invencível entra pela porta por onde
  você entrou, atravessa paredes, destrói robôs que encostar
  (sem pontos) e mata o jogador ao encostar. Ele acelera com o
  tempo dentro da sala. Tiro nele só ricocheteia (o tiro morre).
- **3 vidas**; ao morrer, renasce na mesma sala com os robôs de
  volta e ~1 s de invulnerabilidade piscando. HUD com pontos,
  sala, vidas e robôs restantes. Telas de título e fim de jogo.
- **Dificuldade crescente** por sala (tabela até a sala 9, depois
  repete o nível máximo): robôs de 4 a 8, velocidade de 18 a
  38 px/s, mais espertos, atirando mais rápido e com mais
  precisão, e Otto chegando mais cedo.
- Som AY original: tiro, explosão/choque na parede, morte,
  bônus e alarme de entrada do Otto.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover (8 direções) | `Q` cima, `A` baixo, `O` esquerda, `P` direita (combinações = diagonais) | direções do joystick (combinações = diagonais) |
| Atirar (parado, mirando) | segurar `M` ou espaço + direção | segurar o botão de fogo + direção |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`berzerk.wav`** (fita em áudio; o jogo tem
quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `berzerk.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `berzerk.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `berzerk-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/berzerk.c` — código-fonte completo e original (~1720
  linhas, com o motor reaproveitado dos portes anteriores).
- `berzerk.bin` / `berzerk.cas` / `berzerk.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.635 bytes; BSS
  termina em `0x3E13`, folga de 493 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `berzerk-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.388 bytes; BSS até `0x3FF1`).
- `berzerk.map` / `berzerk-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o berzerk src/berzerk.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o berzerk-basic src/berzerk.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **35/35 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (sala 1, 3 vidas,
  robôs), labirinto gerado com paredes, movimento nas 4
  direções e diagonal, tiro parado sem mover, tiro matando robô
  (+50, placar espelhado), robô burro morrendo na parede,
  jogador morrendo na parede e renascendo na mesma sala, saída
  pela porta com sala limpa pagando bônus e avançando de sala,
  Otto entrando pelo temporizador e matando ao encostar, fogo
  começando no modo joystick com direita/baixo/tiro parado,
  fogo amigo (tiro de robô matando outro robô) e dificuldade
  maior na sala 6. `preview.png` e `preview-title.png` saíram
  daí (a prévia guarda o melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **No máximo 8 robôs** por sala (o original chega a mais) e a
  grade 6×5 deixa as salas mais abertas e com paredes mais
  longas que as do original.
- Sem a voz sintetizada ("Intruder alert!") nem vida extra nem
  recorde exibido — não couberam nos 16 KB junto com o resto.
- Robôs podem se sobrepor uns aos outros ao perseguir; o tiro
  dos robôs usa o mesmo som do tiro do jogador.
- Os robôs atiram quando alinhados mesmo com parede no meio (o
  tiro morre na parede) — dá para provocá-los de trás da parede.
- Sprites de um quadro só, com balanço de 1 px para animar
  (sem ciclo de pernas).
- O quadro é pesado (muitas entidades): a velocidade é mantida
  por compensação de dt, mas a taxa de quadros fica abaixo dos
  30 fps nominais, principalmente nas salas cheias. Ajuste fino
  de ritmo depois do primeiro teste real.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: aviso visual antes do Otto, vida
  extra/recorde se sobrar espaço e ajuste de velocidade dos
  robôs depois do teste no aparelho.

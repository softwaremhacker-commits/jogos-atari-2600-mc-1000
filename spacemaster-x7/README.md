# Spacemaster X-7 MC-1000

Porte homebrew inspirado no clássico de ataque à estação
(Spacemaster X-7, Atari 2600, último título do catálogo dos
100 principais), recriado do zero em C para o **CCE MC-1000**
(z88dk, alvo `+mc1000`). Código, desenhos e sons são
originais — nenhum código ou gráfico do cartucho original foi
copiado. Crédito: **Marcelo Coelho Silva**.

Conjunto **MC 1000 Software** (conversões dos 100 principais
jogos do Atari 2600). Reaproveita o motor do
Freeway/H.E.R.O./Defender/Chopper Command MC-1000, que já
funcionou no aparelho: desenho incremental (sem piscada),
leitura direta da matriz pelo AY-3-8910, IRQ própria de
368 Hz só contando ticks, temporização compensada por dt e
modo de jogo inicializado.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  gráfico, GM=`110` (CG6), CSS=0 — verde/amarelo/azul/vermelho.
- **Por quê CG6 e não RG6:** aqui a cor é informação de jogo.
  No radar, base de míssil **vermelha**, gerador de escudo
  **amarelo**, núcleo **amarelo piscando vermelho** quando o
  escudo cai, caça **vermelho**, míssil teleguiado **verde** e
  nave **amarela** se distinguem de relance — e é pelo radar
  que você acha os geradores e o núcleo fora da tela. Na tela
  vale o mesmo: a **cúpula amarela piscante** sobre o núcleo
  diz se ele já pode ser atingido. Em RG6 (256×192, 2 cores)
  tudo isso viraria ponto igual. **Custo declarado:** 128 de
  largura (nave e estruturas mais largas em proporção que no
  original) e espaço azul em vez de preto.
- **Desenho incremental:** nave, caças e mísseis com
  **save-under** (bytes da VRAM sob o sprite guardados e
  restaurados ao apagar); estruturas e projéteis apagados
  repintando o fundo determinístico (céu e convés); o
  **convés rola por deslocamento de pixels** da faixa do
  convés em assembly — só a coluna nova que entra na tela é
  desenhada. A atualização da lógica vem antes de
  apagar/rolar/desenhar, para o quadro desenhado ficar na
  tela durante a espera. Radar e HUD só redesenham o que
  mudou (a barra de energia, sozinha, a cada dreno). Nada de
  apagar a tela a cada quadro.

## Regra do projeto: modo de jogo do MC-1000

Pedido do Marcelo: **usar o modo de jogo (gaming mode) do
MC-1000 na implementação de jogos**. Como ficou usado aqui:

- A fita principal é compilada com `zcc +mc1000 -subtype=gaming`
  (startup=2): carregamento por **TLOAD**, origem `0x0100`,
  entrada em `0x0200`, página de variáveis de sistema do modo de
  jogo em `0x0100`–`0x01FF`. **É a versão que cabe na máquina
  base de 16 KB** (BSS termina em `0x3EBF`, com folga de pilha
  até `0x3FFF`).
- Na partida, o jogo **reinicializa essa página** nos valores
  seguros do cabeçalho do crt0: música/shape desligados com
  `0xFF`, ganchos `MC_JOB`/`MC_JOBM` como `RET`, `MC_KEY0` sem
  tecla pendente, placares zerados — e **espelha o placar** em
  `MC_SCOREA` (pontos/100) e `MC_SCOREB` (recorde/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização — **mas não cabe nos 16 KB**
  (ver Limites).

## O jogo

- Você voa sobre a **superfície da estação inimiga, um mundo
  circular de 1024 pixels (8 telas)** que envolve: voando
  sempre para um lado, volta ao ponto de partida. O convés
  rola sob a nave, que tem **inércia** (acelera, vira e
  desacelera) e a câmera persegue a âncora conforme o rumo,
  para você enxergar à frente.
- A missão: **bombardear os 4 geradores de escudo** (amarelos,
  2 bombas cada) para derrubar a cúpula que protege o
  **núcleo** da estação (vermelho, no centro do mundo), e
  então **bombardear o núcleo** até destruí-lo (4 bombas na
  fase 1, mais nas seguintes). Com gerador vivo, bomba no
  núcleo **não fere** — só faz barulho no escudo.
- As **6 bases de mísseis** (vermelhas, 1 bomba cada) lançam
  **mísseis teleguiados** quando você passa perto: eles sobem
  e corrigem o rumo atrás da nave, e podem ser derrubados a
  laser. **Caças** nascem longe e perseguem com voo ondulado.
- **Laser** (fogo) só fere caças e mísseis teleguiados —
  estrutura só cai na **bomba**, que cai com a velocidade da
  nave e explode com raio que também pega caça/míssil perto.
  Bombardear exige passar por cima do alvo, na altura certa,
  sem bater na estrutura nem no convés.
- No topo, o **radar mostra a estação inteira**: bases
  vermelhas, geradores amarelos, núcleo amarelo (piscando
  vermelho sem escudo), caças vermelhos, mísseis verdes e a
  nave amarela.
- **Energia limitada:** a barra drena o tempo todo; zerou,
  perde uma vida. Ao renascer ou virar a fase, a energia
  volta cheia — e a energia que sobra ao destruir o núcleo
  vira **bônus** (2 pontos por unidade). Colisão com caça,
  míssil, estrutura ou convés também custa uma vida; ao
  renascer, o dano já feito às estruturas **fica**.
- **Pontos:** base 200, gerador 300, golpe em gerador/núcleo
  50, núcleo destruído 1000 + bônus de energia, caça 150,
  míssil teleguiado 100. **Vida extra a cada 10.000 pontos.**
  Começa com 3 vidas; placar trava em 60.000.
- **Fases em ciclo com dificuldade crescente:** estruturas
  restauradas a cada fase, núcleo mais resistente (até 6
  bombas), mais caças simultâneos (até 4) e mais rápidos,
  mísseis teleguiados mais rápidos e lançados com mais
  frequência.
- Som AY original: laser/bomba, explosão com ruído, alarme de
  lançamento e do escudo, escudo caindo, morte e bônus/fase.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Voar (acelera e vira) | `O` / `P` | esquerda / direita |
| Subir / descer | `Q` / `A` | cima / baixo |
| Laser | `M` ou espaço | botão de fogo |
| Bomba | `B` | baixo + fogo |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".
No joystick, segurar baixo e apertar fogo solta a bomba em
vez do laser — solte o baixo para atirar reto. A tecla `B`
vem da aritmética da matriz (linha = ASCII&7, bit =
(ASCII>>3)&7, que confere com todas as teclas já provadas no
aparelho) e funciona nos dois modos, mas ainda não foi
confirmada no MAME4droid do Marcelo.

Se o joystick de tela do MAME4droid não responder mesmo
começando pelo fogo, confira nas configurações da máquina/DIP
switches do MAME a opção **"JOYSTICK A (P1) keyboard mapping"
= On**: sem ela o joystick 1 não entra na matriz e nenhum
código do jogo consegue ligá-la de dentro. O teclado virtual
funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`spacemaster-x7.wav`** (fita em áudio,
carregamento de cerca de **2 min 32 s**). É a versão do modo
de jogo e **cabe na máquina base de 16 KB**.

1. Copie `spacemaster-x7.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `spacemaster-x7.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `spacemaster-x7-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play
  e, no prompt `OK`, digite **`RUN`**. **Atenção:** a reserva
  passa dos 16 KB (BSS até `0x409D`) — ela só roda em máquina
  com expansão de memória acima de 16 KB. Na máquina base,
  use a principal (`TLOAD`).
- Confira rebobinar antes de tentar de novo e dar Play depois
  do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`. As fitas foram geradas com `-Cz--fast` (timing rápido,
para emulador); para hardware real, recompilar sem esse flag.

## Limites declarados

- **A reserva BASIC não cabe nos 16 KB:** termina o BSS em
  `0x409D`, 157 bytes além do fim da máquina base, sem contar
  a pilha. Ela é reserva só para máquina com expansão. A
  principal (gaming/TLOAD) termina em `0x3EBF` e cabe com
  folga de pilha de 320 bytes.
- **Caças não atiram**: o perigo é a colisão, os mísseis
  teleguiados e o relógio da energia. Um jogador só.
- O **laser não fere estruturas** (só a bomba) e a bomba não
  tem mira: cai com a velocidade da nave, como no clássico.
- O **traçado da estação é o mesmo em toda fase** (6 bases, 4
  geradores flanqueando o núcleo); a dificuldade cresce nos
  caças, nos mísseis e na resistência do núcleo, não no mapa.
- Não há reabastecimento no meio da fase: energia só volta ao
  renascer ou virar a fase.
- **Espaço azul e 128 de largura**, custo do CG6 — ver seção
  de vídeo. O desenho em C com a rolagem do convés rende um
  ritmo modesto, com a lógica compensada por dt (até 3 passos
  por quadro); o ritmo exato no aparelho ainda não foi
  confirmado.

## Testes — o que o smoke prova e o que não prova

`tests/smoke_z80.py` roda o binário gaming num emulador Z80
genérico (sem BIOS): simula AY-3-8910 com a direção do reg7
imposta (começando errada de propósito), porta `0x80` e IRQ de
368 Hz, e lê variáveis do `.map`. **32/32 verificações OK**:
vídeo CG6 (`0x98`), página do modo de jogo inicializada, vetor
IM1 próprio, título desenhado, partida nos dois modos de
entrada (voar e rolar a superfície, subir/descer com o bit Q
nos dois sentidos, laser derrubando caça, bomba por `B` e por
baixo+fogo destruindo base de mísseis), escudo protegendo o
núcleo com geradores vivos e núcleo destruído com bônus e
avanço para a fase 2 com estruturas restauradas, caça
nascendo e perseguindo, base lançando míssil teleguiado que
corrige o rumo para a nave, energia zerada custando vida e
renascimento com energia cheia, placar espelhado no modo de
jogo, fim de jogo e volta ao título. `preview.png` e
`preview-title.png` saem do framebuffer CG6 desse teste e
foram conferidos visualmente.

**O que ele não prova:** carga da fita, cores exatas, ritmo e
leitura real do teclado/joystick no MAME4droid — em especial
a tecla `B`, derivada da aritmética da matriz mas ainda não
confirmada no aparelho. Se algo sair errado (cor, tecla
morta, ritmo), uma foto da tela resolve o diagnóstico.

## Arquivos

- `src/spacemaster-x7.c` — código-fonte completo e original
  (~1.885 linhas, com os trechos em assembly do motor).
- `spacemaster-x7.bin` / `.cas` / `.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 15.807 bytes; BSS termina em
  `0x3EBF`, folga de pilha até `0x3FFF` nos 16 KB).
- `spacemaster-x7-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.560 bytes; BSS até `0x409D`, **não cabe
  nos 16 KB** — só com expansão de memória).
- `spacemaster-x7.map` / `spacemaster-x7-basic.map` — símbolos
  do build (o smoke test lê as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — prévia da partida
  (nave atirando diante do núcleo com a cúpula do escudo,
  caça e míssil teleguiado) e do título, do framebuffer do
  smoke (CG6, ×4).

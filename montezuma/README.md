# MONTEZUMA'S REVENGE MC-1000

Conversão homebrew inspirada no clássico explorador da pirâmide
(Montezuma's Revenge, Atari 2600, nº 36 do catálogo Top 100),
recriada do zero em C para o **CCE MC-1000** (z88dk, alvo
`+mc1000`). Código, desenhos, pirâmide e sons são originais —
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
- **CG6 é o modo certo aqui, sem dúvida real** (e não o RG6/HGR
  de 256×192 em 2 cores): a mecânica central é codificada por
  cor — chave amarela abre porta amarela, azul a azul, vermelha
  a vermelha — e a tocha contra a escuridão pede contraste de
  cor. Em 2 cores, chave e porta ficariam indistinguíveis e o
  jogo perderia a regra principal; a resolução maior do RG6 não
  compensaria. **CSS=0** (verde, amarelo, azul, vermelho) foi
  escolhido deliberadamente: azul é a pedra escura da pirâmide,
  amarelo são plataformas, escadas, tesouros e a chave amarela,
  vermelho são tijolos, perigos e a chave vermelha, verde são
  cordas, esteiras, gemas e a roupa do explorador. A chave azul
  se lê sobre o fundo azul pelo contorno da forma e pelo
  contraste com as plataformas amarelas onde costuma estar. O
  CSS=1 (buff, ciano, magenta, laranja) foi descartado: não tem
  azul nem vermelho verdadeiros para as chaves.
- A sala é desenhada uma vez, na transição. Dentro dela, só as
  entidades que mudam são apagadas e redesenhadas, com
  **save-under** (os bytes da VRAM sob cada sprite são guardados
  antes de desenhar e restaurados ao apagar) — nada de apagar a
  tela toda a cada quadro. Fogo, plataforma que some e olhos no
  escuro são redesenhos pequenos e localizados.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100, pois aqui o placar passa
  de 255 dezenas).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Pirâmide de 16 salas interligadas em grade 4×4**, cada uma
  com plataformas de um sentido (pula por baixo, pousa por cima)
  em três alturas e chão. Saídas **laterais** para a sala
  vizinha e **poços verticais com escada** ligando salas de cima
  e de baixo (subir pelo teto / descer pelo chão, sempre pela
  escada — o chão é sólido, dá para correr por cima do poço).
- **Correr, pular, subir escadas e cordas** (corda desce mais
  rápido e dá para pular para fora com fogo + direção).
  **Queda alta mata**: cair mais de ~54 px (dois andares, ou do
  alto até o chão) perde uma vida; descer um andar é seguro.
- **Chaves coloridas abrem portas da mesma cor** na saída
  direita de três salas: amarela (sala 3), azul (sala 11) e
  vermelha (sala 15, guardando o ídolo). A chave é consumida ao
  abrir; a porta fica aberta no nível. O HUD mostra as chaves
  carregadas como quadrados da cor.
- **Tocha para as salas escuras**: sem ela, a sala fica quase
  toda azul — só o brilho do item e os olhos vermelhos dos
  inimigos aparecem (as plataformas continuam lá). Com a tocha,
  a sala acende. No nível 1 são 5 salas escuras; nos níveis
  seguintes, mais fileiras escurecem.
- **Tesouros e itens**: gemas **500**, ouro **1000**, ídolo
  **2000**; chave/tocha/espada/amuleto **100**, abrir porta
  **200**, matar inimigo **300**. A **espada** mata o primeiro
  inimigo encostado (e é consumida); o **amuleto** protege de
  um contato com inimigo (e é consumido, com invulnerabilidade
  breve). Dá para carregar chaves, tocha, espada e amuleto ao
  mesmo tempo — o HUD mostra `T`/`E`/`A`.
- **Inimigos patrulhando** o segmento da plataforma ou o chão:
  **caveiras** (lentas), **cobras** (médias) e **aranhas**
  (rápidas). Da segunda metade da pirâmide em diante, um segundo
  patrulheiro entra na sala. Encostar sem espada/amuleto perde
  vida; inimigo morto volta ao reentrar na sala.
- **Armadilhas**: **poço de fogo** no chão (cair dentro mata),
  **espinhos** (pisar mata, pule por cima), **esteiras** que
  empurram quem está parado sobre elas e **plataformas que
  somem** (2 s visíveis, 1 s sumidas — quem estiver em cima cai).
  Fogo e espinhos ignoram a invulnerabilidade pós-dano.
- **Pontos, 3 vidas e níveis**: pegar o **ídolo** na sala mais
  funda (sala 16, atrás da porta vermelha e no escuro) sobe de
  nível com bônus e uma vida extra (máx. 5); a pirâmide recomeça
  com itens e portas restaurados, **mais escuridão e inimigos
  mais rápidos**. Ao perder vida, renasce na mesma sala, com
  invulnerabilidade breve piscando; chaves e itens carregados
  são mantidos. Recorde guardado enquanto o programa estiver
  ligado; telas de título e fim de jogo.
- Som AY original: pulo, item, chave/porta/amuleto, queda,
  morte, golpe de espada, fogo (ruído) e fanfarra do nível.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Correr esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Pular | `Q` (ou `I`), `M` ou espaço | cima (ou `I`) ou botão de fogo |
| Subir escada/corda | `Q` (ou `I`) sobre ela | cima sobre ela |
| Descer escada/corda | `A` sobre ela | baixo sobre ela |
| Sair da escada/corda | `O`/`P` para a plataforma, ou fogo + direção para pular | esquerda/direita, ou fogo + direção |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Perto da escada ou da corda, cima/baixo **agarra e sobe/desce**
em vez de pular — para pular ali, use fogo (`M`/espaço ou botão).
Não misture os modos no meio da partida: no modo teclado, `Q`
pula/sobe; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`montezuma.wav`** (fita em áudio; o jogo tem
quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `montezuma.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `montezuma.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `montezuma-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/montezuma.c` — código-fonte completo e original (~1800
  linhas, com o motor reaproveitado dos portes anteriores).
- `montezuma.bin` / `montezuma.cas` / `montezuma.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.878 bytes; BSS
  termina em `0x3F06`, folga de 250 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `montezuma-basic.bin` / `.cas` / `.wav` — reserva `LOAD` +
  `RUN` (15.631 bytes; como nos moldes, a reserva BASIC carrega
  mais alto e a BSS passa um pouco de `0x3FFF` — a versão de
  16 KB é a principal, de TLOAD).
- `montezuma.map` / `montezuma-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o montezuma src/montezuma.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o montezuma-basic src/montezuma.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base (principal com folga de
  250 bytes).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **32/32 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado na sala 1/nivel 1/3
  vidas, `P` correndo, `Q` pulando sem cancelar e voltando ao
  chão, cruzar para a sala vizinha pegando a chave amarela,
  porta amarela barrando sem chave e abrindo/consumindo com a
  chave, escada do poço subindo para a sala de cima, corda
  agarrando e subindo, sala escura sem tocha quase toda azul e
  acendendo com a tocha, queda alta matando e renascendo,
  espada matando inimigo e sendo consumida, amuleto protegendo
  e sendo consumido, esteira empurrando, espinhos matando mesmo
  invulnerável, ídolo subindo de nível e nível 2 escurecendo
  mais salas, fogo começando no modo joystick com
  direita/cima/baixo funcionando (baixo desce a escada do poço).
  `preview.png` e `preview-title.png` saíram daí (as prévias
  guardam o melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **16 salas** em grade 4×4 (o original tem cerca de 100), com
  plataformas de um sentido e patrulha dos inimigos limitada ao
  segmento da plataforma (no chão, à sala, sem entrar no fogo
  nem atravessar porta fechada).
- Portas só na saída direita de três salas e sempre da altura
  da sala (não dá para pular por cima); chaves, tocha, espada e
  amuleto podem ser carregados ao mesmo tempo (no original o
  inventário é mais restritivo), e espada/amuleto são de um uso.
- Poço vertical só pela escada: não dá para cair de uma sala
  para a de baixo pelo buraco, e a corda é vertical fixa (sem
  balanço), em duas salas.
- Sala escura sem tocha mostra só brilho do item e olhos dos
  inimigos; não há o círculo de luz parcial ao redor do
  explorador.
- Sem os sons de passos/ambiente do original e sem música de
  abertura; os efeitos são originais e simples. O herói tem dois
  quadros de corrida reusados no pulo e na escalada.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: mais salas/andares, portas também à
  esquerda, círculo de luz da tocha e ajuste fino de
  velocidade/pulo depois do primeiro teste real.

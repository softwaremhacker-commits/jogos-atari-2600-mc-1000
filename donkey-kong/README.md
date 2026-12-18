# DONKEY KONG MC-1000

Conversão homebrew inspirada no clássico do gorila nas vigas
(Donkey Kong, Atari 2600), recriada do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, desenhos e sons
são originais — nenhum código ou gráfico do cartucho original
(nem arte da Nintendo) foi copiado. Conjunto **MC 1000 Software**,
pedido de Marcelo Coelho Silva em 2026-12-18. Projeto separado do
`donkey-kong-mc1000` de outro conjunto, que não foi tocado.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores do conjunto
(Pitfall!, Beamrider etc.): modo de jogo do MC-1000, IRQ própria
de 368 Hz só contando ticks, leitura direta da matriz pelo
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
  2 cores): vigas vermelhas, escadas e barris amarelos, gorila,
  herói e dama precisam se distinguir de relance sobre o fundo
  azul; em 2 cores barril, escada e viga virariam a mesma
  mancha. A largura de 128 já comporta as 6 vigas inclinadas e
  as escadas das duas telas. **CSS=0** (verde, amarelo, azul,
  vermelho): azul é o fundo, vermelho são vigas, gorila e
  perigos, amarelo são escadas, barris e rebites, verde são
  esteiras, tambor e cabeça do martelo. Sem dúvida real de
  modo, portanto uma versão só.
- A cena de cada tela é desenhada uma vez, na transição. Dentro
  da tela, só as entidades que mudam são apagadas e redesenhadas,
  com **save-under** (os bytes da VRAM sob cada sprite são
  guardados antes de desenhar e restaurados ao apagar).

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo (as duas telas do 2600)

- **Tela 1 — vigas inclinadas:** 6 vigas com inclinação
  alternada e escadas entre elas (uma quebrada, decorativa). O
  gorila joga **barris** que rolam ladeira abaixo, **descem
  escadas** de vez em quando, caem na ponta para a viga de baixo
  e somem no tambor de óleo. Suba até a plataforma da dama
  ("SOCORRO") para limpar a tela. A partir do nível 2, um
  **foguinho** sai do tambor e persegue o herói pelas escadas.
- **Martelo temporário:** dois martelos por tentativa (vigas 3 e
  5). Ao pegar, por cerca de 8 segundos o martelo alterna sobre
  a cabeça e à frente, **esmagando barris e foguinhos por 300
  pontos** — mas com o martelo não dá para subir escada nem
  pular, como no original.
- **Pulo sobre barris, foguinhos e tortas vale 100 pontos.**
  Queda de mais de uma viga mata. Encostar em perigo mata.
- **Bônus por tempo:** começa em 3000 (mais 500 por nível, teto
  5000), cai 100 a cada 3 segundos e é somado ao limpar a tela;
  se zerar, perde vida.
- **Tela 2 — rebites e esteiras:** 4 vigas, as duas do meio são
  **esteiras** de sentidos opostos (empurram o herói e carregam
  **tortas** que caem na ponta), **foguinhos** patrulham e sobem
  escadas atrás do herói, e há **8 rebites** (2 por viga).
  Passar sobre um rebite o retira (**100 pontos**) e abre um
  buraco na viga; tirar os 8 **derruba o gorila**, soma o bônus
  e avança o nível.
- **Ciclo com dificuldade crescente:** vigas → rebites → vigas…,
  com barris mais rápidos e frequentes, mais foguinhos e tortas
  mais frequentes a cada nível. **3 vidas**, vida extra aos
  10000 pontos, recorde guardado enquanto o programa estiver
  ligado, telas de título e fim de jogo.
- Som AY original: pulo, pontos, esmagar, morte, martelo, tela
  limpa, rebite e passinhos.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Correr esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Pular | `M` ou espaço (ou `Q` longe de escada) | botão de fogo (ou cima longe de escada) |
| Subir escada | `Q` (ou `I`) sobre a escada | cima sobre a escada |
| Descer escada | `A` sobre a escada | baixo sobre a escada |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
sobe/pula; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`donkey-kong-atari.wav`** (fita em áudio; o
jogo tem quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `donkey-kong-atari.wav` para a pasta **`MAME4droid/roms`**
   do celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione
   `donkey-kong-atari.wav`. (Só estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `donkey-kong-atari-basic.wav`,
  monte do mesmo jeito, rebobine, digite **`LOAD`**, dê Play e,
  no prompt `OK`, digite **`RUN`**. Rebobine antes de qualquer
  nova tentativa e dê Play depois do `TLOAD`/`LOAD`.
  **Atenção:** a reserva BASIC passa dos 16 KB da máquina base
  (BSS termina em `0x4163`); ela só roda numa máquina expandida
  (48 KB/PL48). Na máquina base de 16 KB, use a fita principal
  `TLOAD`, que cabe (BSS termina em `0x3F85`, folga de 123 bytes
  até `0x3FFF`).

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/donkey-kong-atari.c` — código-fonte completo e original
  (~1730 linhas, com o motor reaproveitado dos portes
  anteriores).
- `donkey-kong-atari.bin` / `.cas` / `.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, 16.005 bytes; BSS termina em
  `0x3F85`, folga de 123 bytes até `0x3FFF` nos 16 KB da máquina
  base).
- `donkey-kong-atari-basic.bin` / `.cas` / `.wav` — reserva
  `LOAD` + `RUN` (15.758 bytes; BSS em `0x4163`, **passa dos
  16 KB** — só em máquina expandida).
- `donkey-kong-atari.map` / `donkey-kong-atari-basic.map` —
  símbolos do build (o smoke test lê as variáveis por eles).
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o donkey-kong-atari src/donkey-kong-atari.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o donkey-kong-atari-basic src/donkey-kong-atari.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base (principal cabe, reserva
  BASIC não — declarado acima).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **26/26 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado (nível 1, 3 vidas, bônus
  3000), `P` correndo, `Q` pulando sem cancelar e voltando ao
  chão, gorila jogando barris, `Q` subindo escada, pegar o
  martelo, chegar à dama limpando a tela das vigas e somando o
  bônus, tela dos rebites com 8 rebites, tirar rebite pontuando
  100, último rebite derrubando o gorila (nível 2, volta às
  vigas), fogo começando no modo joystick com
  direita/cima-pula/baixo-desce-escada funcionando e bônus
  zerado perdendo vida. `preview.png` e `preview-title.png`
  saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- Só as **2 telas do 2600** (vigas e rebites/esteiras); sem as
  telas de elevadores e de molas do fliperama, como no cartucho.
- A **reserva BASIC passa dos 16 KB** (BSS em `0x4163`): na
  máquina base vale a fita principal `TLOAD`; a reserva é para
  máquina expandida.
- As esteiras são só as duas vigas do meio da tela 2 e as tortas
  caem e se espatifam na viga de baixo (não circulam); os
  foguinhos perseguem de forma simples (mesma viga e escadas em
  direção ao herói), sem a IA completa do original.
- Uma escada quebrada decorativa na tela das vigas; as demais
  são todas funcionais. O gorila só mexe o braço ao jogar o
  barril e cai na tela dos rebites; sem a animação de subir com
  a dama entre telas.
- Bônus cai 100 a cada 3 segundos (ritmo próprio, não o do
  cartucho) e a vida extra é aos 10000 pontos.
- Sem a música de abertura nem os sons exatos do original; os
  efeitos são originais e simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade dos barris
  e do pulo depois do primeiro teste real.

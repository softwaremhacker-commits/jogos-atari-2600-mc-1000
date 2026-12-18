# PITFALL! MC-1000

Conversão homebrew inspirada no clássico explorador da selva
(Pitfall!, Atari 2600), recriada do zero em C para o **CCE MC-1000**
(z88dk, alvo `+mc1000`). Código, desenhos, mundo e sons são
originais — nenhum código ou gráfico do cartucho original foi
copiado. Sequência 01 do conjunto **MC 1000 Software**, pedido de
Marcelo Coelho Silva em 2026-12-18.

**Crédito: Marcelo Coelho Silva.**

Reaproveita o motor provado dos portes anteriores (Freeway,
H.E.R.O.): modo de jogo do MC-1000, IRQ própria de 368 Hz só
contando ticks, leitura direta da matriz pelo AY-3-8910
(reescrevendo o registrador de direção a cada varredura), modo de
entrada escolhido por quem começa, desenho incremental sem apagar
a tela, temporização compensada por dt, página de variáveis do
modo de jogo reinicializada com placar espelhado e serviços de IRQ
da ROM **não** encadeados.

## Vídeo: modo CG6 do MC6847

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU à
  VRAM, como nos portes testados no aparelho).
- **CG6 é o modo certo aqui** (e não o RG6/HGR de 256×192 em
  2 cores): a selva pede cor — mata, céu, terra, poços e perigos
  precisam se distinguir de relance. **CSS=0** (verde, amarelo,
  azul, vermelho) foi escolhido deliberadamente: verde é a mata
  (copas e arbustos), azul é o céu, a água dos crocodilos e o
  túnel, amarelo é a terra, a escada e os tesouros, vermelho são
  troncos, piche, parede e perigos. O CSS=1 (buff, ciano,
  magenta, laranja) foi descartado: o céu ficaria magenta e não
  haveria verde, a cor principal da cena.
- A cena (superfície + túnel subterrâneo visíveis ao mesmo tempo,
  como no original) é desenhada uma vez por tela, na transição.
  Dentro da tela, só as entidades que mudam são apagadas e
  redesenhadas, com **save-under** (os bytes da VRAM sob cada
  sprite são guardados antes de desenhar e restaurados ao
  apagar) — nada de apagar a tela toda a cada quadro.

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
  `MC_SCOREA`/`MC_SCOREB` (pontos/100, pois aqui o placar passa
  de 255 dezenas).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização.

## O jogo

- **Mundo de 64 telas interligadas em anel**, geradas por regra
  determinística (padrão de 16 tipos de tela repetido com
  variações de escada, tesouro e escorpião por tela): correr para
  a direita ou para a esquerda troca de tela na superfície.
- **Começa com 2000 pontos, 3 vidas e relógio de 20:00 em tempo
  real** (contado pelos ticks de 368 Hz, sem aceleração). A
  partida termina ao acabar o tempo, as vidas ou os pontos.
- **16 tesouros** escondidos (um a cada 4 telas): saco de
  dinheiro **2000**, barra de prata **3000**, barra de ouro
  **4000** e anel de diamante **5000** pontos. Coletar os 16 é
  vitória. O HUD mostra pontos, tempo, vidas, tesouros coletados
  e número da tela.
- **Perigos da superfície**: poço de **piche** e **areia
  movediça** (cair perde vida), poço largo com **cipó** para
  balançar por cima (pule para agarrar, solte com fogo/cima ou
  com a direção para voar para a outra margem), **troncos
  rolantes** (bater tira **100 pontos** e derruba o explorador,
  sem perder vida), **cobra** e **fogueira** (encostar perde
  vida; pule por cima) e poço com **crocodilos**: atravesse
  pisando nas cabeças enquanto a boca está fechada (2 s fechada,
  1 s aberta — se abrir sob os pés, perde vida).
- **Buraco e túnel subterrâneo**: cair pelo buraco tira **100
  pontos** e joga o explorador no túnel, onde patrulham
  **escorpiões** (encostar perde vida). Cada tela tem uma
  **escada** ligando superfície e túnel (baixo desce, cima sobe)
  e algumas têm uma **parede** bloqueando a passagem subterrânea.
  **Sair do túnel por uma das bordas avança 3 telas** — o atalho
  clássico para alcançar tesouros distantes.
- Ao perder vida, renasce na superfície da mesma tela, com
  alguns segundos de invulnerabilidade piscando. Recorde guardado
  enquanto o programa estiver ligado; telas de título, fim de
  jogo e vitória.
- Som AY original: pulo, tesouro, tombo, tronco, respingo no
  poço, morte e fanfarra da vitória.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Correr esquerda/direita | `O` / `P` (ou `Y`/`1`) | esquerda/direita (ou `Y`/`1`) |
| Pular | `Q` (ou `I`), `M` ou espaço | cima (ou `I`) ou botão de fogo |
| Subir escada | `Q` (ou `I`) sobre a escada | cima sobre a escada |
| Descer escada | `A` sobre a escada | baixo sobre a escada |
| Soltar o cipó | `Q`/`M`/espaço ou `O`/`P` | cima/fogo ou esquerda/direita |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Não misture os modos no meio da partida: no modo teclado, `Q`
pula; no modo joystick, o mesmo ponto elétrico é o "baixo".

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`pitfall.wav`** (fita em áudio; o jogo tem
quase 16 KB, então o carregamento leva alguns minutos).

1. Copie `pitfall.wav` para a pasta **`MAME4droid/roms`** do
   celular (nome exato, sem sufixo `(1)`), ao lado do
   `mc1000.zip`.
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos, com a máquina rodando) →
   **File Manager → Cassette** → selecione `pitfall.wav`. (Só
   estar na pasta não monta a fita.)
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta a fita — isso é esperado.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `pitfall-basic.wav`, monte do
  mesmo jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt
  `OK`, digite **`RUN`**. Rebobine antes de qualquer nova
  tentativa e dê Play depois do `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME,
`.wav`.

## Arquivos

- `src/pitfall.c` — código-fonte completo e original (~1750
  linhas, com o motor reaproveitado dos portes anteriores).
- `pitfall.bin` / `pitfall.cas` / `pitfall.wav` — principal
  (modo de jogo/TLOAD, origem `0x0100`, 15.890 bytes; BSS
  termina em `0x3F12`, folga de 237 bytes até `0x3FFF` nos
  16 KB da máquina base).
- `pitfall-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.643 bytes).
- `pitfall.map` / `pitfall-basic.map` — símbolos do build (o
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o pitfall src/pitfall.c
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o pitfall-basic src/pitfall.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos conferidos
  contra os 16 KB da máquina base.
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **30/30 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado com 2000 pontos/3
  vidas/20:00, `P` correndo, `Q` pulando sem cancelar e voltando
  ao chão, troca de tela na superfície, relógio andando, coleta
  de tesouro pontuando, agarrar/balançar/soltar o cipó, descer a
  escada com `A`, sair pelo túnel avançando 3 telas, cair pelo
  buraco perdendo 100 pontos, fogo começando no modo joystick
  com direita/cima/baixo funcionando, tronco tirando 100 pontos,
  morte no piche com renascimento e tela dos crocodilos.
  `preview.png` e `preview-title.png` saíram daí (a prévia do
  jogo guarda o melhor quadro de uma janela).
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e leitura de teclado/joystick de tela
  no MAME4droid de verdade — é o teste do Marcelo. Se algo
  parecer errado, uma foto da tela ajuda a diagnosticar.

## Limitações declaradas

- **64 telas** geradas por regra (o original tem 255), com um
  padrão de 16 tipos que se repete; tesouros são 16 (um a cada
  4 telas), não 32.
- A escada existe em toda tela e a parede do túnel só em algumas;
  no original a combinação escada/parede é mais restritiva.
- Os crocodilos abrem e fecham a boca juntos, em ciclo fixo de
  2 s fechada / 1 s aberta, e dá para ficar parado sobre a
  cabeça fechada; não há o ritmo alternado do original.
- Troncos rolam sempre para a esquerda e renascem pela direita;
  não há troncos parados nem rolando em pares sincronizados.
- Sem os sons de passos/ambiente do original e sem a música de
  abertura; os efeitos são originais e simples.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: mais variedade de telas, ritmo
  alternado dos crocodilos e ajuste fino de velocidade/pulo
  depois do primeiro teste real.

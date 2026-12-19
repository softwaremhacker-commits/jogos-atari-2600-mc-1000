# E.T. MC-1000

Porte homebrew inspirado no clássico de 1982 (E.T. the
Extra-Terrestrial, Atari 2600), recriado do zero em C para o
**CCE MC-1000** (z88dk, alvo `+mc1000`). Código, mundo,
desenhos e sons são originais — nenhum código, gráfico, mapa
ou som do cartucho original, nem arte do filme, foi copiado.

**Versão 1** — reaproveita o motor do Adventure MC-1000 e do
Freeway MC-1000 v2, que já funcionaram no aparelho: leitura
direta da matriz pelo AY, IRQ própria, modo de jogo
inicializado e desenho incremental (sem piscada).

Crédito: **Marcelo Coelho Silva**.

## Vídeo: modo CG6 do MC6847 (sem versão RG6)

- **CG6: 128×192, 4 cores, 2 bits por pixel**, VRAM direta em
  `0x8000` (32 bytes por linha, 6 KB). Porta `0x80 = 0x98`:
  bit7 A/G=1 (gráfico), bit6 A/S=0, bit5 INT/EXT=0, bits4–2
  GM2/GM1/GM0=`110` (CG6), bit1 CSS=0, bit0=0 (acesso da CPU
  à VRAM, como no Freeway v2 testado no aparelho).
- **CSS=0** (verde, amarelo, azul, vermelho) é deliberado,
  porque aqui **a cor identifica a mecânica**: o visitante é
  verde de corpo amarelo e contorno azul, as **peças do
  telefone e os doces são amarelos**, o **agente federal é
  vermelho**, o **cientista é de jaleco amarelo**, o menino
  amigo tem camisa vermelha, os **poços são azuis** sobre a
  floresta verde e cada zona tem sua cor (cabine vermelha na
  clareira de ligar, plataforma azul/amarela/vermelha no
  pouso). Em **RG6/HGR (256×192, 2 cores)** agente, cientista,
  peças e zonas ficariam indistinguíveis — por isso **não há
  versão RG6**: não é dúvida, o CG6 é o modo certo para este
  jogo.
- Tela: painel superior (pontos, peças do telefone, zona da
  tela, barra e número da energia, doces e avisos da nave) e
  a tela do mundo embaixo.
- **Desenho incremental**: apaga só a caixa das entidades
  restaurando o fundo e redesenha visitante, agente,
  cientista e menino; a troca de tela redesenha a cena. A
  tela inteira nunca é apagada por quadro. As elipses dos
  poços, da clareira e da plataforma usam tabelas de larguras
  pré-calculadas (divisão por linha custava o quadro).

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
  `MC_SCOREA` (pontos/10) e `MC_SCOREB` (recorde/10).
- Os serviços da **IRQ da ROM** (música, shape, teclado) **não
  são encadeados**: eles mexem no AY-3-8910 e na tela no meio do
  quadro e foram contribuintes da piscada/entrada morta da v1 do
  Freeway. A IRQ de 368 Hz é própria (só conta ticks) e entrada,
  som e desenho são diretos no hardware.
- A versão BASIC (`LOAD` + `RUN`) é só reserva; roda o mesmo
  código e a mesma inicialização — mas veja o tamanho dela em
  "Arquivos": **a reserva passa dos 16 KB**.

## O jogo

Você é o visitante perdido numa floresta de **poços**. Ache as
**3 peças do telefone** escondidas nos poços, monte o aparelho,
**ligue para a nave** e chegue ao **ponto de pouso** antes de a
**energia** acabar. O mundo é uma grade de **12 telas** (4×3),
mais o interior do laboratório e o interior dos poços:

```
floresta   floresta   POUSO      floresta
floresta   CASA       LIGAR      floresta
floresta   RUA        floresta   floresta
```

Você começa na **casa do menino amigo**. Cada tela tem uma
**zona de ação**, mostrada no painel (canto superior direito);
o **fogo faz o que a zona manda**:

- **MATA** (floresta): fogo **fareja** — se houver uma peça
  num poço desta tela, uma seta amarela aponta o poço por
  alguns instantes (custa 3 de energia). Sem peça na tela, só
  o bip grave.
- **CASA**: encostar no menino **devolve 350 de energia** (a
  cada ~20 s). Se você tiver um **doce**, ele aceita um:
  +150 de energia e 50 pontos.
- **LIGAR** (clareira da cabine): com o telefone montado, o
  fogo **telefona para a nave** (200 pontos). A nave pousa em
  ~60 s — o painel conta os segundos.
- **POUSO** (plataforma): espere a nave e entre no **feixe**
  para vencer (1000 pontos + bônus da energia restante). A
  nave espera ~25 s; se partir sem você, ligue de novo.
- **RUA**: a rua em frente ao laboratório.
- **POÇO** (dentro de um poço): **segurar o fogo levita**,
  gastando energia; soltar cai de volta ao fundo, sem dano.
- **LAB**: o laboratório; escapa-se pela porta do sul, para a
  rua.

Regras e perseguidores:

- **Peças**: uma em cada um de três poços de telas diferentes
  (a cada nível os poços giram, para não decorar um roteiro
  só). Cair no poço certo, encostar na peça no fundo e
  levitar para sair. Com as 3, o telefone **monta sozinho**
  (painel: `TEL PRONTO`).
- **Poços justos** (diferente do original): ao levitar até o
  topo, você sai **ao lado da boca, fora dela**, com instantes
  de graça — **não cai de volta por acidente**. Só cai de novo
  se andar para dentro da boca outra vez. Agente e cientista
  não acampam na boca do poço nem entram na casa, no
  laboratório ou no poço.
- **Doces**: alguns poços têm um doce no fundo (25 pontos ao
  pegar); leve ao menino para trocar por energia e pontos.
- **Energia**: começa em 2000 (máximo 2400). Andar, levitar,
  cair num poço e o tempo gastam; o menino devolve. **Zero =
  fim de jogo** — uma vida só, como no original.
- **Agente federal** (vermelho): persegue você de tela em
  tela. Encostando, **rouba uma peça** (o telefone desmonta, a
  ligação cancela e a peça volta para um poço qualquer); sem
  peça, confisca um doce. Custa 100 de energia e ele some por
  ~8 s.
- **Cientista** (jaleco amarelo): encostando, **leva você ao
  laboratório**, custando 200 de energia. Saia pela porta do
  sul e volte à busca.
- **Pontos**: peça 100, doce 25, doce para o menino 50, ligar
  200, vencer 1000 + energia/10. Recorde guardado enquanto o
  programa estiver ligado.
- **Nível**: a cada vitória o nível sobe — agente e cientista
  ficam mais rápidos e as peças mudam de poço.
- Som AY original: pegar peça/doce, arpejo de montar/ligar,
  queda no poço, alarme de roubo/captura, sino do menino, bip
  do farejo, zumbido da nave, fim e fanfarra da vitória.

Roteiro de uma vitória possível: fareje nas telas de floresta
até achar os três poços com peça, desça e levite com cada uma
(passando na casa para recarregar e entregar doces), vá à
clareira **LIGAR**, telefone, e corra à plataforma do
**POUSO** para esperar o feixe — desviando do agente, que pode
desmontar tudo na última hora.

## Controles

Quem começa o jogo escolhe o modo, porque a tecla **Q é
eletricamente o mesmo ponto do "baixo" do joystick 1** (linha Y1
da matriz: sobe=I, desce=Q, esquerda=Y, direita=1, fogo=9).

| Ação | Teclado (começar por `M`/espaço) | Joystick 1 (começar pelo fogo) |
|---|---|---|
| Mover | `Q` sobe, `A` desce, `O`/`P` lados (ou `I`/`Y`/`1`) | direções (ou `I`/`Y`/`1`) |
| Fogo da zona / levitar | `M` ou espaço (segurar no poço) | botão de fogo (ou `9`) |
| Título/fim: começar/voltar | `M` ou espaço | botão de fogo (ou `9`) |

Diagonal funciona nos dois modos. Não misture os modos no meio
da partida: no modo teclado o "baixo" do joystick é o `Q`
(subir), e no modo joystick o `Q` desce.

Se o joystick de tela do MAME4droid não responder mesmo começando
pelo fogo, confira nas configurações da máquina/DIP switches do
MAME a opção **"JOYSTICK A (P1) keyboard mapping" = On**: sem ela
o joystick 1 não entra na matriz e nenhum código do jogo consegue
ligá-la de dentro. O teclado virtual funciona independentemente.

## Como carregar no MAME4droid Current (Android)

Arquivo principal: **`et.wav`** (fita em áudio, carregamento
de cerca de **2 min 34 s**).

1. Copie `et.wav` para a pasta **`MAME4droid/roms`** do celular
   (nome exato, sem sufixo `(1)`).
2. Abra o MAME4droid e inicie o **MC-1000 vazio**
   (`[Inicia vazio]`), até o prompt `OK` do BASIC.
3. Menu do MAME (**START+COIN** juntos) → **File Manager →
   Cassette** → selecione `et.wav`.
4. **Tape Control → Rewind**.
5. No BASIC, digite **`TLOAD`** e aperte Enter. A tela fica
   parada enquanto a máquina escuta — é esperado, não é falha.
6. Menu do MAME → **Tape Control → Play** e aguarde carregar.
7. Na tela de título, comece com **`M`** (teclado) ou com o
   **fogo do joystick** (joystick).

### Se não carregar

- **Versão alternativa (BASIC):** `et-basic.wav`, monte do mesmo
  jeito, rebobine, digite **`LOAD`**, dê Play e, no prompt `OK`,
  digite **`RUN`**. **Atenção: a reserva passa dos 16 KB**
  (BSS termina em `0x4169`) — numa máquina de 16 KB ela pode
  não caber; a fita principal (`et.wav`, TLOAD) é a que cabe
  nos 16 KB. A reserva serve para máquinas/emuladores com mais
  RAM.
- Confira rebobinar antes de tentar de novo e dar Play depois do
  `TLOAD`/`LOAD`.

O `.cas` é o mesmo programa para outros emuladores; no MAME, `.wav`.

## Arquivos

- `src/et.c` — código-fonte completo e original (1.636 linhas).
- `et.bin` / `et.cas` / `et.wav` — principal (modo de
  jogo/TLOAD, origem `0x0100`, **16.011 bytes; BSS termina em
  `0x3F8B`, folga de pilha de 117 bytes até `0x3FFF` — cabe
  nos 16 KB**).
- `et-basic.bin` / `.cas` / `.wav` — reserva `LOAD` + `RUN`
  (15.764 bytes; **BSS termina em `0x4169`, ou seja, a reserva
  passa dos 16 KB** e não é garantida numa máquina de 16 KB;
  a principal é a versão de 16 KB).
- `et.map` / `et-basic.map` — símbolos do build (o smoke test lê
  as variáveis por eles).
- `build.sh` — recompila as duas versões com o z88dk local do
  projeto do Freeway (`../freeway-mc1000/tools/z88dk`). Usa
  `-pragma-define:CRT_ENABLE_STDIO=0` (o jogo não usa stdio;
  sem isso o binário não cabe nos 16 KB).
- `tests/smoke_z80.py` — smoke test em emulador Z80 genérico.
- `preview.png` / `preview-title.png` — telas do jogo e do
  título capturadas nesse teste (na prévia do jogo, agente e
  cientista foram plantados na floresta pelo teste para
  aparecerem na foto).

## Como recompilar

```sh
./build.sh
```

Equivalente:

```sh
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o et src/et.c
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o et-basic src/et.c
```

## O que foi testado

- Compilação limpa das duas variantes; tamanhos e fim do BSS
  conferidos contra os 16 KB nas duas (principal cabe, reserva
  passa — declarado acima).
- Smoke test em emulador Z80 genérico (sem BIOS), matriz do AY
  simulada impondo a direção do reg7 (começando com a direção
  errada de propósito): **40/40 verificações** — vídeo CG6,
  reg7 no título e reescrito nas varreduras, linhas
  Y0/Y1/Y4/Y5/Y7, variáveis do modo de jogo, vetor IM1 próprio,
  título, `M` começando no modo teclado na casa, `P`/`O`/`Q`/`A`
  movendo nos 4 sentidos, navegação de verdade casa → clareira
  LIGAR → casa, floresta da prévia com poços e agente, queda no
  poço da peça, coleta no fundo, levitação saindo ao lado da
  boca gastando energia, **poço justo** (parado ao lado e
  andando para cima, não cai de volta), farejo apontando o poço
  com peça, agente plantado roubando a peça (volta a um poço),
  cientista plantado levando ao laboratório e saída pela porta
  sul para a rua, menino devolvendo energia e aceitando o doce,
  fogo na clareira LIGAR telefonando com o aparelho montado,
  nave pousando e feixe vencendo com nível subindo, energia
  zerada encerrando a partida, fogo começando no modo joystick
  com as 4 direções.
  `preview.png` e `preview-title.png` saíram daí.
- **Não provado pelo smoke test:** carregamento da fita, cores
  exatas, ritmo/velocidade e flicker no aparelho, teclado e
  joystick de tela no MAME4droid de verdade, o equilíbrio de
  energia/perseguição numa partida completa jogada do início ao
  fim sem plantar objetos, e a reserva BASIC numa máquina de
  16 KB (ela passa do limite, como declarado) — é o teste do
  Marcelo. Se algo parecer errado, uma foto da tela ajuda a
  diagnosticar.

## Limitações e próximos passos

- **Mundo de 12 telas + laboratório** no lugar das variações
  de dificuldade do original; a variação é o nível que sobe a
  cada vitória (perseguidores mais rápidos, peças em outros
  poços), com o mesmo mapa.
- O telefone **monta sozinho** ao pegar a terceira peça (sem
  etapa separada de montagem) e a nave **espera ~25 s** no
  pouso, podendo ser chamada de novo se partir — mais justo que
  o original, junto dos poços que não derrubam de volta.
- Agente e cientista **atravessam árvores e obstáculos** ao
  perseguir (não entram na casa, no laboratório nem nos poços)
  e andam de tela em tela em direção ao visitante; o menino só
  aparece na casa.
- Zonas simplificadas: o fogo fareja/telefona/levita conforme
  a tela, sem as zonas de "voltar para casa" e de teleporte do
  original; doce é troca de energia/pontos com o menino, sem
  coleção completa.
- Quadro em torno de 12–17 fps conforme a tela (clareira e
  plataforma, com elipses, são as mais lentas), com compensação
  por `dt` — menos suave que os 60 fps do original.
- Placar limitado a 30000 pontos (int de 16 bits).
- **A reserva BASIC passa dos 16 KB** (BSS até `0x4169`); só a
  principal TLOAD cabe na máquina de 16 KB.
- O WAV usa `--fast` (pensado para emulador); para um MC-1000
  real, gerar sem `--fast`.
- Próximos passos naturais: ajuste fino de velocidade dos
  perseguidores, do custo de energia e do tempo da nave depois
  do primeiro teste real, e encolher o código para a reserva
  BASIC também caber nos 16 KB se sobrar espaço.

# Kung-Fu Master — MC-1000

Conversão do **Kung-Fu Master** (Atari 2600, Activision) para o
**CCE MC-1000**, recriada do zero — código, desenhos e sons
originais, sem copiar código nem gráficos do cartucho — para o
conjunto **MC 1000 Software**.

**Preparado por Marcelo Coelho Silva** (o crédito também aparece
na tela de título).

![Tela de título](preview-title.png)
![Jogo](preview.png)

## O jogo

Um lutador avança pelos andares de um templo com rolagem lateral
para a direita, derrubando inimigos no soco e no chute até
enfrentar o chefe no fim de cada andar. São **5 andares em
ciclo**: ao limpar o quinto, volta-se ao primeiro com dificuldade
maior (inimigos e chefes mais resistentes, menos tempo).

Regras reproduzidas:

- **Golpes**: soco, chute, soco agachado, rasteira (chute
  agachado) e chute voador. Um golpe acerta um alvo; a altura
  importa — golpe em pé passa por cima do anão e golpe agachado
  não pega a mariposa.
- **Agarradores** aproximam-se e agarram o herói, drenando a
  energia enquanto ele estiver preso. Para se soltar, sacuda
  esquerda/direita alternando.
- **Arremessadores** param a distância e jogam facas; agachar
  (ou saltar) desvia.
- **Anões** são rápidos e agarram a perna; só caem com golpe
  agachado ou voador.
- **Mariposas** voam na direção do herói e causam dano no
  contato.
- **Chefe no fim de cada andar**, sozinho, com barra de energia
  própria no HUD: bastão de longo alcance (andar 1), bumerangue
  (2), gigante forte que também agarra (3), mago que joga bola
  de fogo (4) e o chefe final, mais rápido (5).
- **Energia e relógio** por andar: se qualquer um zerar, perde-se
  uma vida e o andar recomeça. São 3 vidas.
- **Pontos**: agarrador 100, arremessador 200, anão 300,
  mariposa 200, chefe 1500 + 500 por andar; ao limpar o andar,
  bônus de tempo restante × 10 + energia restante × 5. O recorde
  fica guardado enquanto a máquina estiver ligada e aparece na
  tela de fim de jogo.
- A câmera só avança; o herói pode recuar na tela, mas a câmera
  não volta. Inimigos também podem surgir por trás.

No HUD (sem rótulos, por falta de espaço): placar de 6 dígitos no
canto superior esquerdo, barra de energia ciano no centro, tempo
restante no canto superior direito, vidas abaixo do placar e
barra do chefe na parte inferior da faixa. O andar e a volta
aparecem no aviso ao começar cada andar (ex.: `VOLTA1 ANDAR1`).

## Vídeo: CG6 (128×192, 4 cores)

Modo **CG6 com CSS=1** (porta `0x80 = 0x9A`): buff, ciano,
magenta e laranja. A cor é o que distingue num relance o herói
(ciano) dos inimigos (magenta), do piso, pilares e pele
(laranja), da parede (buff) e das facas (ciano). O RG6/HGR
(256×192, 2 cores) daria rolagem mais fina, mas monocromático
confundiria agarrador, arremessador, anão, mariposa, chefe e
facas. O custo do CG6, declarado: a rolagem anda em passos de
4 px e os sprites são mais grossos.

## Controles

Um botão de fogo só, adaptação declarada:

- esquerda/direita: anda;
- cima: salta;
- baixo: agacha;
- fogo: soco;
- direção para onde o herói olha + fogo: chute;
- baixo + fogo: soco agachado;
- baixo + direção + fogo: rasteira;
- fogo no ar: chute voador;
- agarrado: sacudir esquerda/direita alternando para se soltar.

O modo de entrada é escolhido por quem começa a partida, na tela
de título — **não misture os dois no meio do jogo**:

- **M ou espaço = teclado**: `O`/`P` anda (também `Y`/`1`), `Q`
  salta (também `I`), `A` agacha, `M`/espaço golpeia.
- **Fogo = joystick 1**: esquerda/direita anda, cima salta, baixo
  agacha, fogo golpeia. No MAME4droid, se o joystick de tela não
  responder, ative a opção **"JOYSTICK A (P1) keyboard mapping"
  = On**.

Teclado e joystick são lidos direto da matriz pelo AY-3-8910,
reescrevendo o registrador 7 a cada varredura.

## Como carregar

### Principal (modo de jogo, TLOAD) — `kung-fu-master.wav`

1. Copie `kung-fu-master.wav` para a pasta `MAME4droid/roms` do
   aparelho.
2. Inicie o MC-1000 vazio e espere o prompt `OK`.
3. Abra o menu (START+COIN), **File Manager → Cassette** e escolha
   o arquivo; use **Rewind** para rebobinar.
4. Digite `TLOAD` e confirme.
5. Abra **Tape Control** e aperte **Play**; espere a carga
   terminar e o jogo começar.

### Reserva (BASIC, LOAD/RUN) — `kung-fu-master-basic.wav`

Mesmo caminho, mas com `kung-fu-master-basic.wav`: no prompt
`OK`, digite `LOAD`, aperte **Play** no Tape Control e, ao fim da
carga, digite `RUN`. Se a carga falhar, rebobine (Rewind) e tente
de novo.

As duas variantes cabem na máquina base de 16 KB: a principal
(TLOAD) tem 15.513 bytes (BSS até `0x3D99`) e a reserva (BASIC)
15.266 bytes (BSS até `0x3F77`, margem de 137 bytes até
`0x4000`).

As fitas foram geradas com `-Cz--fast`, para emulador. Para
hardware real, recompile sem esse flag (edite o `build.sh`).

## Arquivos

- `src/kung-fu-master.c` — código-fonte (C, z88dk `+mc1000`).
- `build.sh` — recompila as duas variantes e gera
  `.bin`/`.cas`/`.wav` de cada uma.
- `kung-fu-master.bin/.cas/.wav` — principal, modo de jogo
  (`-subtype=gaming`), carga por `TLOAD`.
- `kung-fu-master-basic.bin/.cas/.wav` — reserva BASIC, carga por
  `LOAD` + `RUN`.
- `tests/smoke_z80.py` — smoke test em emulador Z80 (35
  verificações: título, vídeo CG6, matriz AY, os dois inícios —
  teclado e joystick —, golpes, rolagem, combate, agarrado/dreno/
  escape, faca, anão, mariposa, chefe, andar 2, morte pelo
  relógio e volta ao título). Também captura `preview.png` e
  `preview-title.png`.
- `preview.png`, `preview-title.png` — capturas do smoke test,
  conferidas visualmente.

Para rodar o smoke test:

```sh
PYTHONPATH=$HOME/.local/lib/python3.12/site-packages \
  python3 tests/smoke_z80.py kung-fu-master /tmp/kungfu-screen.ppm
```

## Limites declarados

Para caber nos 16 KB e manter o ritmo, esta conversão simplifica
em relação ao original:

- Sem vida extra por pontos.
- O bumerangue do chefe do andar 2 voa reto e **não volta**.
- O mago do andar 4 **não teleporta**; só joga bola de fogo.
- O arremessador não recua quando o herói aproxima.
- A mariposa voa em altura fixa, sem movimento senoidal.
- Sem pose de andar nem de salto: andando e no ar o herói usa a
  pose em pé (pode parecer deslizar); o chute voador tem pose
  própria.
- Agarrador e anão agarrando usam a pose em pé, sem braços
  estendidos específicos; atingido e preparando golpe também usam
  a pose em pé.
- Morte e andar limpo transitam direto para o próximo andar ou
  para o fim de jogo, sem pausa de contemplação.
- HUD sem rótulos e sem número do andar (o aviso de início de
  andar mostra volta e andar); sem recorde na tela de título.
- Título sem anão/mariposa decorativos.
- Um botão de fogo só: o chute exige direção + fogo, como descrito
  nos controles.
- Ritmo medido no simulador: cerca de 11–13 quadros por segundo
  desenhados, com a lógica compensando pelo tempo decorrido
  (dt), então o jogo anda na velocidade certa mesmo desenhando
  menos quadros.

O smoke test prova lógica, vídeo, matriz de entrada e os dois
inícios no simulador; ele **não** prova a carga de fita no
MAME4droid, as cores exatas no aparelho, o ritmo e o som no
hardware, nem a leitura real de teclado/joystick — isso só o
teste no aparelho confirma.

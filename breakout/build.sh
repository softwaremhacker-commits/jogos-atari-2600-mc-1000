#!/bin/sh
# Recompila o BREAKOUT MC-1000 (o classico de 1978; versao TLOAD
# e versao BASIC LOAD+RUN). Usa o z88dk local do projeto do
# Freeway se existir, senao o do PATH. Os arquivos chamam-se
# breakout78 para nao confundir com os breakout.* do Super
# Breakout, ja publicado no mesmo conjunto.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o breakout78 src/breakout.c
cp breakout78 breakout78.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o breakout78-basic src/breakout.c
cp breakout78-basic breakout78-basic.bin
ls -lh breakout78.bin breakout78.cas breakout78.wav \
       breakout78-basic.bin breakout78-basic.cas breakout78-basic.wav

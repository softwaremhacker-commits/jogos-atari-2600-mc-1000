#!/bin/sh
# Recompila o Maze Craze (RG6) MC-1000 (fita principal TLOAD e
# reserva BASIC LOAD+RUN). Usa o z88dk local do projeto do
# Freeway se existir, senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -DVIDEO_RG6 \
    -Cz--audio -Cz--fast -o maze-craze-rg6 src/maze-craze.c
cp maze-craze-rg6 maze-craze-rg6.bin
zcc +mc1000 -create-app -m -O3 -DVIDEO_RG6 \
    -Cz--audio -Cz--fast -o maze-craze-rg6-basic src/maze-craze.c
cp maze-craze-rg6-basic maze-craze-rg6-basic.bin
ls -lh maze-craze-rg6.bin maze-craze-rg6.cas maze-craze-rg6.wav \
       maze-craze-rg6-basic.bin maze-craze-rg6-basic.cas \
       maze-craze-rg6-basic.wav

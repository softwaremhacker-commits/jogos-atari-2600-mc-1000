#!/bin/sh
# Recompila o Space Invaders (RG6) MC-1000 (fita principal TLOAD e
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -DVIDEO_RG6=1 \
    -Cz--audio -Cz--fast -o invaders-rg6 src/invaders.c
cp invaders-rg6 invaders-rg6.bin
zcc +mc1000 -create-app -m -O3 -DVIDEO_RG6=1 \
    -Cz--audio -Cz--fast -o invaders-rg6-basic src/invaders.c
cp invaders-rg6-basic invaders-rg6-basic.bin
ls -lh invaders-rg6.bin invaders-rg6.cas invaders-rg6.wav \
       invaders-rg6-basic.bin invaders-rg6-basic.cas \
       invaders-rg6-basic.wav

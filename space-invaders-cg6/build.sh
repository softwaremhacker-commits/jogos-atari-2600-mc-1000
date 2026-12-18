#!/bin/sh
# Recompila o Space Invaders (CG6) MC-1000 (fita principal TLOAD e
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -DVIDEO_RG6=0 \
    -Cz--audio -Cz--fast -o invaders-cg6 src/invaders.c
cp invaders-cg6 invaders-cg6.bin
zcc +mc1000 -create-app -m -O3 -DVIDEO_RG6=0 \
    -Cz--audio -Cz--fast -o invaders-cg6-basic src/invaders.c
cp invaders-cg6-basic invaders-cg6-basic.bin
ls -lh invaders-cg6.bin invaders-cg6.cas invaders-cg6.wav \
       invaders-cg6-basic.bin invaders-cg6-basic.cas \
       invaders-cg6-basic.wav

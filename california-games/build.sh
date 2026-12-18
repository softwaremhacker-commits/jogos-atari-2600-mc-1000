#!/bin/sh
# Recompila o California Games MC-1000 (versao TLOAD e versao
# BASIC LOAD+RUN). Usa o z88dk local do projeto do Freeway se
# existir, senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o california src/california.c
cp california california.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o california-basic src/california.c
cp california-basic california-basic.bin
ls -lh california.bin california.cas california.wav \
       california-basic.bin california-basic.cas california-basic.wav

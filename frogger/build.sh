#!/bin/sh
# Recompila o FROGGER MC-1000 (versao TLOAD e versao BASIC LOAD+RUN).
# Usa o z88dk local do projeto do Freeway se existir, senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o frogger src/frogger.c
cp frogger frogger.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o frogger-basic src/frogger.c
cp frogger-basic frogger-basic.bin
ls -lh frogger.bin frogger.cas frogger.wav \
       frogger-basic.bin frogger-basic.cas frogger-basic.wav

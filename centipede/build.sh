#!/bin/sh
# Recompila o CENTIPEDE MC-1000 (versao TLOAD e versao BASIC LOAD+RUN).
# Usa o z88dk local do projeto do Freeway se existir, senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o centipede src/centipede.c
cp centipede centipede.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o centipede-basic src/centipede.c
cp centipede-basic centipede-basic.bin
ls -lh centipede.bin centipede.cas centipede.wav \
       centipede-basic.bin centipede-basic.cas centipede-basic.wav

#!/bin/sh
# Recompila o DEFENDER MC-1000 (versao TLOAD e versao BASIC LOAD+RUN).
# Usa o z88dk local do projeto do Freeway se existir, senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o defender src/defender.c
cp defender defender.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o defender-basic src/defender.c
cp defender-basic defender-basic.bin
ls -lh defender.bin defender.cas defender.wav \
       defender-basic.bin defender-basic.cas defender-basic.wav

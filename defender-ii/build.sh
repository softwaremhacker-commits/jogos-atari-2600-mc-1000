#!/bin/sh
# Recompila o DEFENDER II MC-1000 (versao TLOAD e versao BASIC LOAD+RUN).
# Usa o z88dk local do projeto do Freeway se existir, senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o defender2 src/defender2.c
cp defender2 defender2.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o defender2-basic src/defender2.c
cp defender2-basic defender2-basic.bin
ls -lh defender2.bin defender2.cas defender2.wav \
       defender2-basic.bin defender2-basic.cas defender2-basic.wav

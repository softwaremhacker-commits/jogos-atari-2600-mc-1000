#!/bin/sh
# Recompila o Battlezone MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o battlezone src/battlezone.c
cp battlezone battlezone.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o battlezone-basic src/battlezone.c
cp battlezone-basic battlezone-basic.bin
ls -lh battlezone.bin battlezone.cas battlezone.wav \
       battlezone-basic.bin battlezone-basic.cas battlezone-basic.wav

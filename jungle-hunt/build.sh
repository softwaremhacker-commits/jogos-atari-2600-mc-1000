#!/bin/sh
# Recompila o Jungle Hunt MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o jungle-hunt src/jungle-hunt.c
cp jungle-hunt jungle-hunt.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o jungle-hunt-basic src/jungle-hunt.c
cp jungle-hunt-basic jungle-hunt-basic.bin
ls -lh jungle-hunt.bin jungle-hunt.cas jungle-hunt.wav \
       jungle-hunt-basic.bin jungle-hunt-basic.cas jungle-hunt-basic.wav

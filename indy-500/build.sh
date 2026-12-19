#!/bin/sh
# Recompila o INDY 500 MC-1000 (versao TLOAD e versao BASIC LOAD+RUN).
# Usa o z88dk local do projeto do Freeway se existir, senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o indy500 src/indy500.c
cp indy500 indy500.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o indy500-basic src/indy500.c
cp indy500-basic indy500-basic.bin
ls -lh indy500.bin indy500.cas indy500.wav \
       indy500-basic.bin indy500-basic.cas indy500-basic.wav

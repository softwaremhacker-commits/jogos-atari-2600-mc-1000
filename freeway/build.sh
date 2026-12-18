#!/bin/sh
# Recompila o Freeway MC-1000 (versao TLOAD e versao BASIC LOAD+RUN).
# Usa o z88dk local em tools/z88dk se existir, senao o zcc do PATH.
set -e
cd "$(dirname "$0")"
if [ -x tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -Cz--audio -Cz--fast -o freeway src/freeway.c
cp freeway freeway.bin
zcc +mc1000 -create-app -m -Cz--audio -Cz--fast -o freeway-basic src/freeway.c
cp freeway-basic freeway-basic.bin
ls -lh freeway.bin freeway.cas freeway.wav \
       freeway-basic.bin freeway-basic.cas freeway-basic.wav

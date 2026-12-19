#!/bin/sh
# Recompila o MOUNTAIN KING MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o mountain-king src/mountain-king.c
cp mountain-king mountain-king.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o mountain-king-basic src/mountain-king.c
cp mountain-king-basic mountain-king-basic.bin
ls -lh mountain-king.bin mountain-king.cas mountain-king.wav \
       mountain-king-basic.bin mountain-king-basic.cas mountain-king-basic.wav

#!/bin/sh
# Recompila o Turmoil MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o turmoil src/turmoil.c
cp turmoil turmoil.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o turmoil-basic src/turmoil.c
cp turmoil-basic turmoil-basic.bin
ls -lh turmoil.bin turmoil.cas turmoil.wav \
       turmoil-basic.bin turmoil-basic.cas turmoil-basic.wav

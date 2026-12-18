#!/bin/sh
# Recompila o SUPER BREAKOUT MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o breakout src/breakout.c
cp breakout breakout.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o breakout-basic src/breakout.c
cp breakout-basic breakout-basic.bin
ls -lh breakout.bin breakout.cas breakout.wav \
       breakout-basic.bin breakout-basic.cas breakout-basic.wav

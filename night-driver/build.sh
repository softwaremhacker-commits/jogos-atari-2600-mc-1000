#!/bin/sh
# Recompila o Night Driver MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o nightdriver src/nightdriver.c
cp nightdriver nightdriver.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o nightdriver-basic src/nightdriver.c
cp nightdriver-basic nightdriver-basic.bin
ls -lh nightdriver.bin nightdriver.cas nightdriver.wav \
       nightdriver-basic.bin nightdriver-basic.cas nightdriver-basic.wav

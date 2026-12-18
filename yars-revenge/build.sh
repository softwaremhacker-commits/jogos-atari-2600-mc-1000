#!/bin/sh
# Recompila o YARS' REVENGE MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o yars src/yars.c
cp yars yars.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o yars-basic src/yars.c
cp yars-basic yars-basic.bin
ls -lh yars.bin yars.cas yars.wav \
       yars-basic.bin yars-basic.cas yars-basic.wav

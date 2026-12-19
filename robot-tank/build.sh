#!/bin/sh
# Recompila o Robot Tank MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o robot-tank src/robot-tank.c
cp robot-tank robot-tank.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o robot-tank-basic src/robot-tank.c
cp robot-tank-basic robot-tank-basic.bin
ls -lh robot-tank.bin robot-tank.cas robot-tank.wav \
       robot-tank-basic.bin robot-tank-basic.cas robot-tank-basic.wav

#!/bin/sh
# Recompila o TUNNEL RUNNER MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o tunnel-runner src/tunnel-runner.c
cp tunnel-runner tunnel-runner.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o tunnel-runner-basic src/tunnel-runner.c
cp tunnel-runner-basic tunnel-runner-basic.bin
ls -lh tunnel-runner.bin tunnel-runner.cas tunnel-runner.wav \
       tunnel-runner-basic.bin tunnel-runner-basic.cas tunnel-runner-basic.wav

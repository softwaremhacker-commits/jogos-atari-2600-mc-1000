#!/bin/sh
# Recompila o DRAGSTER MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o dragster src/dragster.c
cp dragster dragster.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o dragster-basic src/dragster.c
cp dragster-basic dragster-basic.bin
ls -lh dragster.bin dragster.cas dragster.wav \
       dragster-basic.bin dragster-basic.cas dragster-basic.wav

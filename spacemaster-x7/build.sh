#!/bin/sh
# Recompila o SPACEMASTER X-7 MC-1000 (versao TLOAD e versao BASIC LOAD+RUN).
# Usa o z88dk local do projeto do Freeway se existir, senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o spacemaster-x7 src/spacemaster-x7.c
cp spacemaster-x7 spacemaster-x7.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o spacemaster-x7-basic src/spacemaster-x7.c
cp spacemaster-x7-basic spacemaster-x7-basic.bin
ls -lh spacemaster-x7.bin spacemaster-x7.cas spacemaster-x7.wav \
       spacemaster-x7-basic.bin spacemaster-x7-basic.cas spacemaster-x7-basic.wav

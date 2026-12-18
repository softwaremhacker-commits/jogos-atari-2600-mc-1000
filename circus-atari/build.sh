#!/bin/sh
# Recompila o CIRCUS ATARI MC-1000 (versao TLOAD e versao BASIC
# LOAD+RUN). Usa o z88dk local do projeto do Freeway se existir,
# senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o circus src/circus.c
cp circus circus.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o circus-basic src/circus.c
cp circus-basic circus-basic.bin
ls -lh circus.bin circus.cas circus.wav \
       circus-basic.bin circus-basic.cas circus-basic.wav

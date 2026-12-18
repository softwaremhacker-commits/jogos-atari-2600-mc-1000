#!/bin/sh
# Recompila o DONKEY KONG MC-1000 (versao TLOAD e versao BASIC LOAD+RUN).
# Usa o z88dk local do projeto do Freeway se existir, senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o donkey-kong-atari src/donkey-kong-atari.c
cp donkey-kong-atari donkey-kong-atari.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o donkey-kong-atari-basic src/donkey-kong-atari.c
cp donkey-kong-atari-basic donkey-kong-atari-basic.bin
ls -lh donkey-kong-atari.bin donkey-kong-atari.cas donkey-kong-atari.wav \
       donkey-kong-atari-basic.bin donkey-kong-atari-basic.cas donkey-kong-atari-basic.wav

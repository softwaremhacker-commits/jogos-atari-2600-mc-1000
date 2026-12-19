#!/bin/sh
# Recompila o Boxing MC-1000 (versao TLOAD e versao BASIC
# LOAD+RUN). Usa o z88dk local do projeto do Freeway se
# existir, senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o boxing-atari src/boxing-atari.c
cp boxing-atari boxing-atari.bin
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o boxing-atari-basic src/boxing-atari.c
cp boxing-atari-basic boxing-atari-basic.bin
ls -lh boxing-atari.bin boxing-atari.cas boxing-atari.wav \
       boxing-atari-basic.bin boxing-atari-basic.cas boxing-atari-basic.wav

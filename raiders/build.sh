#!/bin/sh
# Recompila o Raiders of the Lost Ark MC-1000 (TLOAD e BASIC).
# Usa o z88dk local do projeto do Freeway se existir, senao o PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o raiders src/raiders.c
cp raiders raiders.bin
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o raiders-basic src/raiders.c
cp raiders-basic raiders-basic.bin
ls -lh raiders.bin raiders.cas raiders.wav \
       raiders-basic.bin raiders-basic.cas raiders-basic.wav

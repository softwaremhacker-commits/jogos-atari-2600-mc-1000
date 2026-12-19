#!/bin/sh
# Recompila o Star Wars: The Arcade Game MC-1000 (versao TLOAD
# e versao BASIC LOAD+RUN). Usa o z88dk local do projeto do
# Freeway se existir, senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o starwars src/starwars.c
cp starwars starwars.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o starwars-basic src/starwars.c
cp starwars-basic starwars-basic.bin
ls -lh starwars.bin starwars.cas starwars.wav \
       starwars-basic.bin starwars-basic.cas starwars-basic.wav

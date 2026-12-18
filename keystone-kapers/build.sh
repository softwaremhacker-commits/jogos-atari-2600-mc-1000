#!/bin/sh
# Recompila o KEYSTONE KAPERS MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o keystone src/keystone.c
cp keystone keystone.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o keystone-basic src/keystone.c
cp keystone-basic keystone-basic.bin
ls -lh keystone.bin keystone.cas keystone.wav \
       keystone-basic.bin keystone-basic.cas keystone-basic.wav

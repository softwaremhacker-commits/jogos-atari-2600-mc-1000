#!/bin/sh
# Recompila o TRON: DEADLY DISCS MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o tron-deadly-discs src/tron-deadly-discs.c
cp tron-deadly-discs tron-deadly-discs.bin
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o tron-deadly-discs-basic src/tron-deadly-discs.c
cp tron-deadly-discs-basic tron-deadly-discs-basic.bin
ls -lh tron-deadly-discs.bin tron-deadly-discs.cas tron-deadly-discs.wav \
       tron-deadly-discs-basic.bin tron-deadly-discs-basic.cas tron-deadly-discs-basic.wav

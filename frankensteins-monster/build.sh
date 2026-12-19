#!/bin/sh
# Recompila o FRANKENSTEIN'S MONSTER MC-1000 (versao TLOAD e
# versao BASIC LOAD+RUN). Usa o z88dk local do projeto do
# Freeway se existir, senao o do PATH.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o frankensteins-monster src/frankensteins-monster.c
cp frankensteins-monster frankensteins-monster.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o frankensteins-monster-basic src/frankensteins-monster.c
cp frankensteins-monster-basic frankensteins-monster-basic.bin
ls -lh frankensteins-monster.bin frankensteins-monster.cas frankensteins-monster.wav \
       frankensteins-monster-basic.bin frankensteins-monster-basic.cas frankensteins-monster-basic.wav

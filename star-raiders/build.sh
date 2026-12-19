#!/bin/sh
# Recompila o Star Raiders MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o star-raiders src/star-raiders.c
cp star-raiders star-raiders.bin
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o star-raiders-basic src/star-raiders.c
cp star-raiders-basic star-raiders-basic.bin
ls -lh star-raiders.bin star-raiders.cas star-raiders.wav \
       star-raiders-basic.bin star-raiders-basic.cas star-raiders-basic.wav

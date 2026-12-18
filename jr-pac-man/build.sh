#!/bin/sh
# Recompila o JR. PAC-MAN MC-1000 (versao TLOAD e versao BASIC
# LOAD+RUN). Usa o z88dk local do projeto do Freeway se existir,
# senao o do PATH. CRT_ENABLE_STDIO=0 economiza ~115 bytes (o jogo
# nao usa stdio) e ajuda a caber nos 16 KB com o labirinto largo.
set -e
cd "$(dirname "$0")"
if [ -x ../freeway-mc1000/tools/z88dk/bin/zcc ]; then
    Z88DK_HOME="$PWD/../freeway-mc1000/tools/z88dk"
    PATH="$Z88DK_HOME/bin:$PATH"
    ZCCCFG="$Z88DK_HOME/lib/config"
    export Z88DK_HOME PATH ZCCCFG
fi
zcc +mc1000 -subtype=gaming -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o jrpacman src/jrpacman.c
cp jrpacman jrpacman.bin
zcc +mc1000 -create-app -m -O3 -pragma-define:CRT_ENABLE_STDIO=0 -Cz--audio -Cz--fast -o jrpacman-basic src/jrpacman.c
cp jrpacman-basic jrpacman-basic.bin
ls -lh jrpacman.bin jrpacman.cas jrpacman.wav \
       jrpacman-basic.bin jrpacman-basic.cas jrpacman-basic.wav

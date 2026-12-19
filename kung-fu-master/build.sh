#!/bin/sh
# Recompila o Kung-Fu Master MC-1000 (versao TLOAD e versao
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
zcc +mc1000 -subtype=gaming -create-app -m -O3 -Cz--audio -Cz--fast -o kung-fu-master src/kung-fu-master.c
cp kung-fu-master kung-fu-master.bin
zcc +mc1000 -create-app -m -O3 -Cz--audio -Cz--fast -o kung-fu-master-basic src/kung-fu-master.c
cp kung-fu-master-basic kung-fu-master-basic.bin
ls -lh kung-fu-master.bin kung-fu-master.cas kung-fu-master.wav \
       kung-fu-master-basic.bin kung-fu-master-basic.cas kung-fu-master-basic.wav

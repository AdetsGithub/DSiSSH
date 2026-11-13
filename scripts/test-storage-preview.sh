#!/bin/bash
# Build a native-only control and a simulated, incompatible legacy DLDI driver.
# DeSmuME has no console SD here: the fixed build should report no SD access,
# while the injected legacy driver freezes. No physical card is used.
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/container.sh scripts/preview.sh dldi
cp .cache/ui-preview/DSiSSH.nds .cache/dldi-fixed.nds
mkdir -p .cache/dldi-control/source .cache/dldi-control/build local
cp source/*.c .cache/dldi-control/source/
cp tests/dldi_stall.c .cache/dldi-control/source/sd_backend.c
ln -sfn ../../include .cache/dldi-control/include
ln -sfn ../../../build/deps .cache/dldi-control/build/deps
scripts/container.sh -c 'cd .cache/dldi-control; CFLAGS=-DDSISSH_DLDI_PREVIEW make -B -f ../../Makefile -j4'
docker image inspect dsissh-emulator >/dev/null 2>&1 || docker build -t dsissh-emulator -f scripts/Emulator.Dockerfile .
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" --entrypoint bash dsissh-emulator -lc '
 Xvfb :99 -screen 0 640x600x24 -ac > /work/local/dldi-xvfb.log 2>&1 & display_pid=$!
 export DISPLAY=:99 SDL_AUDIODRIVER=dummy
 trap '\''kill "$display_pid" 2>/dev/null || true'\'' EXIT
 sleep 1
 for variant in control fixed; do
   if [ "$variant" = control ]; then rom=/work/.cache/dldi-control/DSiSSH.nds; else rom=/work/.cache/dldi-fixed.nds; fi
   /usr/games/desmume-cli --disable-sound --num-cores=1 "$rom" > "/work/local/dldi-$variant-emulator.log" 2>&1 & emulator_pid=$!
   sleep 6
   scrot "/work/local/dldi-$variant.png"
   kill "$emulator_pid"
   wait "$emulator_pid" || true
 done
'
printf '%s\n' 'Inspect local/dldi-control.png (frozen probe) and local/dldi-fixed.png (returned error, no emulated SD).'

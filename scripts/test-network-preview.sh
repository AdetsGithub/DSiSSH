#!/bin/bash
# Compare SDK priority-32 starvation against the application priority policy.
# Uses no physical SD card or wireless device.
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/container.sh scripts/preview.sh net
cp .cache/ui-preview/DSiSSH.nds .cache/net-fixed.nds
mkdir -p .cache/net-control/source .cache/net-control/build local
cp source/*.c .cache/net-control/source/
cp tests/net_priority_passthrough.c .cache/net-control/source/net_scheduler.c
ln -sfn ../../include .cache/net-control/include
ln -sfn ../../../build/deps .cache/net-control/build/deps
scripts/container.sh -c 'cd .cache/net-control; CFLAGS=-DDSISSH_NET_PREVIEW make -B -f ../../Makefile -j4'
docker image inspect dsissh-emulator >/dev/null 2>&1 || docker build -t dsissh-emulator -f scripts/Emulator.Dockerfile .
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" --entrypoint bash dsissh-emulator -lc '
 Xvfb :99 -screen 0 640x600x24 -ac > /work/local/net-xvfb.log 2>&1 & display_pid=$!
 export DISPLAY=:99 SDL_AUDIODRIVER=dummy
 trap '\''kill "$display_pid" 2>/dev/null || true'\'' EXIT
 sleep 1
 for variant in control fixed; do
   if [ "$variant" = control ]; then rom=/work/.cache/net-control/DSiSSH.nds; else rom=/work/.cache/net-fixed.nds; fi
   /usr/games/desmume-cli --disable-sound --num-cores=1 "$rom" > "/work/local/net-$variant-emulator.log" 2>&1 & emulator_pid=$!
   sleep 5
   xdotool mousemove 240 452 mousedown 1; sleep 0.15; xdotool mouseup 1; sleep 1
   scrot "/work/local/net-$variant.png"
   if [ "$variant" = fixed ]; then sleep 6; scrot /work/local/net-deadline.png; fi
   kill "$emulator_pid"; wait "$emulator_pid" || true
 done
'
printf '%s\n' 'Inspect local/net-control.png (0s, no echo), local/net-fixed.png (5s and echo), local/net-deadline.png.'

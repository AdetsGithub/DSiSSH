#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/container.sh scripts/preview.sh auth
mkdir -p local
docker image inspect dsissh-emulator >/dev/null 2>&1 || docker build -t dsissh-emulator -f scripts/Emulator.Dockerfile .
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" --entrypoint bash dsissh-emulator -lc '
 Xvfb :99 -screen 0 640x600x24 -ac > /work/local/auth-xvfb.log 2>&1 & display_pid=$!
 export DISPLAY=:99 SDL_AUDIODRIVER=dummy
 trap '\''kill "$display_pid" 2>/dev/null || true'\'' EXIT
 sleep 1
 /usr/games/desmume-cli --disable-sound --num-cores=1 /work/.cache/ui-preview/DSiSSH.nds > /work/local/auth-emulator.log 2>&1 & emulator_pid=$!
 sleep 3
 xdotool mousemove 204 392 mousedown 1; sleep .3; xdotool mouseup 1
 sleep 1; scrot -o /work/local/auth-gateway-masked.png
 xdotool mousemove 416 472 mousedown 1; sleep .3; xdotool mouseup 1
 sleep 1; scrot -o /work/local/auth-destination-empty.png
 xdotool mousemove 204 392 mousedown 1; sleep .3; xdotool mouseup 1
 sleep 1; scrot -o /work/local/auth-destination-masked.png
 xdotool mousemove 416 472 mousedown 1; sleep .3; xdotool mouseup 1
 sleep 1; scrot -o /work/local/auth-complete.png
 kill "$emulator_pid" 2>/dev/null || true; wait "$emulator_pid" || true
'
printf '%s\n' 'Inspect local/auth-{gateway-masked,destination-empty,destination-masked,complete}.png.'

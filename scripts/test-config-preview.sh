#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/container.sh scripts/preview.sh config
mkdir -p local
docker image inspect dsissh-emulator >/dev/null 2>&1 || docker build -t dsissh-emulator -f scripts/Emulator.Dockerfile .
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" --entrypoint bash dsissh-emulator -lc '
 Xvfb :99 -screen 0 640x600x24 -ac > /work/local/config-xvfb.log 2>&1 & display_pid=$!
 export DISPLAY=:99 SDL_AUDIODRIVER=dummy
 trap '\''kill "$display_pid" 2>/dev/null || true'\'' EXIT
 sleep 1
 /usr/games/desmume-cli --disable-sound --num-cores=1 /work/.cache/ui-preview/DSiSSH.nds > /work/local/config-emulator.log 2>&1 & emulator_pid=$!
 sleep 3; scrot -o /work/local/config-host-menu.png
 xdotool mousemove 425 452 mousedown 1; sleep .3; xdotool mouseup 1
 sleep 1; scrot -o /work/local/config-key-menu.png
 xdotool mousemove 422 484 mousedown 1; sleep .3; xdotool mouseup 1
 sleep .3
 xdotool mousemove 425 452 mousedown 1; sleep .3; xdotool mouseup 1
 sleep 1; scrot -o /work/local/config-key-selected.png
 kill "$emulator_pid" 2>/dev/null || true; wait "$emulator_pid" || true
'
printf '%s\n' 'Inspect local/config-{host-menu,key-menu,key-selected}.png.'

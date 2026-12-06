#!/bin/bash
# Exercise the production host chooser and text field without SD or Wi-Fi.
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/container.sh scripts/preview.sh form
mkdir -p local
docker image inspect dsissh-emulator >/dev/null 2>&1 || docker build -t dsissh-emulator -f scripts/Emulator.Dockerfile .
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" --entrypoint bash dsissh-emulator -lc '
 Xvfb :99 -screen 0 640x600x24 -ac > /work/local/form-xvfb.log 2>&1 & display_pid=$!
 export DISPLAY=:99 SDL_AUDIODRIVER=dummy
 trap '\''kill "$display_pid" 2>/dev/null || true'\'' EXIT
 sleep 1
 /usr/games/desmume-cli --disable-sound --num-cores=1 /work/.cache/ui-preview/DSiSSH.nds > /work/local/form-emulator.log 2>&1 & emulator_pid=$!
 sleep 3; scrot /work/local/form-host-empty.png
 xdotool mousemove 204 392 mousedown 1; sleep .3; xdotool mouseup 1
 sleep 1; scrot /work/local/form-host-typed.png
 xdotool mousemove 416 472 mousedown 1; sleep .3; xdotool mouseup 1
 sleep 1; scrot /work/local/form-host-accepted.png
 xdotool keydown x; sleep 1; xdotool keyup x
 sleep 1; scrot /work/local/form-menu.png
 xdotool mousemove 416 472 mousedown 1; sleep .3; xdotool mouseup 1
 sleep 1; scrot /work/local/form-menu-enter.png
 kill "$emulator_pid" 2>/dev/null || true; wait "$emulator_pid" || true
'
printf '%s\n' 'Inspect local/form-{host-empty,host-typed,host-accepted,menu,menu-enter}.png.'

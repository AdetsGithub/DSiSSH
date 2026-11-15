#!/bin/bash
# Exercise the real search/timeout/retry/cancel UI with a simulated radio.
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/container.sh scripts/preview.sh connect
mkdir -p local
docker image inspect dsissh-emulator >/dev/null 2>&1 || docker build -t dsissh-emulator -f scripts/Emulator.Dockerfile .
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" --entrypoint bash dsissh-emulator -lc '
 Xvfb :99 -screen 0 640x600x24 -ac > /work/local/connect-xvfb.log 2>&1 & display_pid=$!
 export DISPLAY=:99 SDL_AUDIODRIVER=dummy
 trap '\''kill "$display_pid" 2>/dev/null || true'\'' EXIT
 sleep 1
 /usr/games/desmume-cli --disable-sound --num-cores=1 /work/.cache/ui-preview/DSiSSH.nds > /work/local/connect-emulator.log 2>&1 & emulator_pid=$!
 sleep 2
 xdotool keydown x; sleep .4; scrot /work/local/connect-button.png; xdotool keyup x
 xdotool mousemove 240 452 mousedown 1; sleep .15; xdotool mouseup 1
 sleep 1; scrot /work/local/connect-touch.png
 sleep 8; scrot /work/local/connect-timeout.png
 xdotool keydown x; sleep 1; xdotool keyup x
 sleep 1; scrot /work/local/connect-retry.png
 xdotool keydown Return; sleep 1; xdotool keyup Return
 sleep 1; scrot /work/local/connect-cancel.png
 kill "$emulator_pid" 2>/dev/null || true; wait "$emulator_pid" || true
'
printf '%s\n' 'Inspect local/connect-{button,touch,timeout,retry,cancel}.png. No real Wi-Fi is emulated.'

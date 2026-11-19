#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/container.sh scripts/preview.sh restore
mkdir -p local
docker image inspect dsissh-emulator >/dev/null 2>&1 || docker build -t dsissh-emulator -f scripts/Emulator.Dockerfile .
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" --entrypoint bash dsissh-emulator -lc '
 Xvfb :99 -screen 0 640x600x24 -ac > /work/local/restore-xvfb.log 2>&1 & display_pid=$!
 export DISPLAY=:99 SDL_AUDIODRIVER=dummy
 trap '\''kill "$display_pid" 2>/dev/null || true'\'' EXIT
 sleep 1
 /usr/games/desmume-cli --disable-sound --num-cores=1 /work/.cache/ui-preview/DSiSSH.nds > /work/local/restore-emulator.log 2>&1 & emulator_pid=$!
 sleep 2; scrot -o /work/local/restore-app.png
 sleep 4; scrot -o /work/local/restore-shell.png
 kill "$emulator_pid" 2>/dev/null || true; wait "$emulator_pid" || true
'
printf '%s\n' 'Inspect local/restore-app.png and local/restore-shell.png.'

#!/bin/bash
# Real button/touch routing, including chords pressed during slow UI frames.
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/container.sh scripts/preview.sh scroll
mkdir -p local
docker image inspect dsissh-emulator >/dev/null 2>&1 || docker build -t dsissh-emulator -f scripts/Emulator.Dockerfile .
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" --entrypoint bash dsissh-emulator -lc '
 Xvfb :99 -screen 0 640x600x24 -ac > /work/local/scroll-xvfb.log 2>&1 & display_pid=$!
 export DISPLAY=:99 SDL_AUDIODRIVER=dummy
 trap '\''kill "$display_pid" 2>/dev/null || true'\'' EXIT
 sleep 1
 /usr/games/desmume-cli --disable-sound --num-cores=1 --opengl-2d /work/.cache/ui-preview/DSiSSH.nds > /work/local/scroll-emulator.log 2>&1 & emulator_pid=$!
 sleep 4
 # SDL can be halfway through presenting when Xvfb is captured. Keep the
 # most complete of several frames instead of accepting a black capture.
 capture() {
   sleep 2
   destination="/work/local/scroll-$1.png"
   best=0
   for attempt in {1..8}; do
     candidate="/work/local/scroll-candidate.png"
     scrot -o "$candidate"
     bytes=$(stat -c %s "$candidate")
     if [ "$bytes" -gt "$best" ]; then cp "$candidate" "$destination"; best=$bytes; fi
     sleep .05
   done
 }
 chord() { xdotool keydown q; sleep .05; xdotool keydown "$1"; sleep .12; xdotool keyup "$1"; xdotool keyup q; }
 capture shell-live
 chord Up; capture shell-up
 chord Down; capture shell-down
 xdotool keydown x; sleep .12; xdotool keyup x
 capture app-live
 chord Up; capture app-up
 chord Down; capture app-down
 # Keep the stylus down across a slow UI tick. L is the shoulder button.
 xdotool keydown q; sleep 1
 xdotool mousemove 423 468 mousedown 1; sleep .7; xdotool mouseup 1
 xdotool keyup q
 capture app-touch-up
 xdotool keydown z; sleep .12; xdotool keyup z
 capture shell-restored
 chord Up; capture shell-restored-up
 kill "$emulator_pid" 2>/dev/null || true; wait "$emulator_pid" || true
'
printf '%s\n' 'Inspect local/scroll-*.png: shell history, remote transcript movement, touch arrows and app cleanup.'

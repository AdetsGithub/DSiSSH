#!/bin/bash
# Exercise session button bytes and local-history chords without networking.
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/container.sh scripts/preview.sh input
mkdir -p local
docker image inspect dsissh-emulator >/dev/null 2>&1 || docker build -t dsissh-emulator -f scripts/Emulator.Dockerfile .
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" --entrypoint bash dsissh-emulator -lc '
 Xvfb :99 -screen 0 640x600x24 -ac > /work/local/input-xvfb.log 2>&1 & display_pid=$!
 export DISPLAY=:99 SDL_AUDIODRIVER=dummy
 trap '\''kill "$display_pid" 2>/dev/null || true'\'' EXIT
 sleep 1
 /usr/games/desmume-cli --disable-sound --num-cores=1 /work/.cache/ui-preview/DSiSSH.nds > /work/local/input-emulator.log 2>&1 & emulator_pid=$!
 sleep 3
 # DeSmuME defaults: A=x, B=z, X=s, Y=a, L=q, R=w, SELECT=Right Shift.
 press() { xdotool keydown "$1"; sleep .15; xdotool keyup "$1"; sleep .15; }
 press x; press z; press w
 sleep .4; scrot -o /work/local/input-bytes.png
 xdotool keydown q; press Up; xdotool keyup q
 sleep .4; scrot -o /work/local/input-history.png
 xdotool keydown q; press Down; xdotool keyup q
 sleep .4; scrot -o /work/local/input-live.png
 # Arrow first, then modifier: one remote arrow precedes local scrolling.
 xdotool keydown Up; sleep .1; xdotool keydown q; sleep .15; xdotool keyup Up; xdotool keyup q
 sleep .4; scrot -o /work/local/input-reverse-chord.png
 press x
 sleep .4; scrot -o /work/local/input-return.png
 # A held chord must repeat from hardware, and stop when released.
 xdotool keydown q; xdotool keydown Up; sleep 1.2; xdotool keyup Up; xdotool keyup q
 sleep .4; scrot -o /work/local/input-repeat.png
 sleep .6; scrot -o /work/local/input-released.png
 xdotool keydown q; xdotool keydown Down; sleep 1.2; xdotool keyup Down; xdotool keyup q
 sleep .4; scrot -o /work/local/input-repeat-live.png
 press a
 sleep .4; scrot -o /work/local/input-tab.png
 # Holding X must toggle once, without repeated flips or remote bytes.
 xdotool keydown s; sleep 1.2; xdotool keyup s
 sleep .4; scrot -o /work/local/input-x-on.png
 press Up
 sleep .4; scrot -o /work/local/input-x-history.png
 press Down; press s; press Up
 sleep .4; scrot -o /work/local/input-x-off-arrow.png
 # Large touch keys: q, Shift+q, Ctrl+c, 123 then 1, Space, Enter.
 touch() { xdotool mousemove "$1" "$2" mousedown 1; sleep .15; xdotool mouseup 1; sleep .15; }
 touch 204 352; touch 204 432; touch 204 352
 touch 208 472; touch 281 432
 touch 272 472; touch 204 352
 sleep .4; scrot -o /work/local/input-touch-symbols.png
 touch 352 472; touch 416 472
 sleep .4; scrot -o /work/local/input-touch-bytes.png
 kill "$emulator_pid" 2>/dev/null || true; wait "$emulator_pid" || true
'
printf '%s\n' 'Inspect local/input-*.png: bytes 0D 1B 1B, Y sends 09, X toggles once per press, history movement, repeat/release, return to ordinary arrows.'

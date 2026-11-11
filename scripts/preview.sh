#!/bin/bash
# Compile the real display/input code without Wi-Fi for a DS-mode emulator.
set -euo pipefail
cd /work
mkdir -p .cache/ui-preview/build
ln -sfn ../../source .cache/ui-preview/source
ln -sfn ../../include .cache/ui-preview/include
ln -sfn ../../../build/deps .cache/ui-preview/build/deps
cd .cache/ui-preview
CFLAGS=-DDSISSH_PREVIEW make -f ../../Makefile -j4

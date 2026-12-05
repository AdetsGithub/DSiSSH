#!/bin/bash
# Compile the real display/input code without Wi-Fi for a DS-mode emulator.
set -euo pipefail
cd /work
mkdir -p .cache/ui-preview/build
ln -sfn ../../source .cache/ui-preview/source
ln -sfn ../../include .cache/ui-preview/include
ln -sfn ../../../build/deps .cache/ui-preview/build/deps
cd .cache/ui-preview
case "${1:-terminal}" in
    restore) preview_define=-DDSISSH_RESTORE_PREVIEW ;;
    auth) preview_define=-DDSISSH_AUTH_PREVIEW ;;
    config) preview_define=-DDSISSH_CONFIG_PREVIEW ;;
    input) preview_define=-DDSISSH_INPUT_PREVIEW ;;
    scroll) preview_define=-DDSISSH_SCROLL_PREVIEW ;;
    form) preview_define=-DDSISSH_FORM_PREVIEW ;;
    terminal) preview_define=-DDSISSH_PREVIEW ;;
    wifi) preview_define=-DDSISSH_WIFI_PREVIEW ;;
    sd) preview_define=-DDSISSH_SD_PREVIEW ;;
    dldi) preview_define=-DDSISSH_DLDI_PREVIEW ;;
    connect) preview_define=-DDSISSH_CONNECT_PREVIEW ;;
    net) preview_define=-DDSISSH_NET_PREVIEW ;;
    *) echo "Usage: scripts/preview.sh [terminal|wifi|sd|dldi|net|connect|form|input|scroll|config|auth|restore]" >&2; exit 1 ;;
esac
CFLAGS="$preview_define" make -B -f ../../Makefile -j4

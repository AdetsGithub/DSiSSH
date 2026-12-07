#!/bin/sh
# SPDX-License-Identifier: MIT
set -eu
root=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
out=${1:?usage: build-loader.sh OUTPUT_DIRECTORY}
mkdir -p "$out"
out=$(CDPATH='' cd -- "$out" && pwd)
# Isolate generated loader files from vendored source and all normal ROM builds.
cp -R "$root/third_party/loader" "$out/loader"
make -C "$out/loader" -j1 NO_SDMMC=1 NO_DLDI= LOADBIN="$out/load.bin"
python3 - "$out" <<'PY'
from pathlib import Path
import sys
out=Path(sys.argv[1]);data=(out/'load.bin').read_bytes()
(out/'load_bin.h').write_text('#pragma once\n#include <stddef.h>\nextern const unsigned char load_bin[];\nextern const unsigned int load_bin_size;\n')
(out/'load_bin.c').write_text('const unsigned char load_bin[] __attribute__((aligned(4))) = {'+
    ','.join(str(v) for v in data)+'};\nconst unsigned int load_bin_size = '+str(len(data))+';\n')
PY

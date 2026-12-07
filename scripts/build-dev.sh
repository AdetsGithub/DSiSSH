#!/bin/bash
set -euo pipefail
cd /work
# Reuse pinned production dependencies; these remain in the normal ignored build tree.
if [ ! -f build/deps/lib/libssh2.a ]; then scripts/build.sh; fi
third_party/dsidev/build-loader.sh build/dev-loader
mkdir -p build/dev-loader-assets dist/development/licenses
cp build/dev-loader/load_bin.c build/dev-loader-assets/
revision=$(git rev-parse HEAD)
printf '#define DSISSH_DEV_REVISION "%s"\n' "$revision" > build/dev-loader/dev_revision.h
make -j4 DSISSH_DEV=1
cp DSiSSH-dev.nds dist/development/
(cd dist/development && sha256sum DSiSSH-dev.nds > SHA256SUMS)
printf '%s\n' "$revision" > dist/development/source-commit.txt
git diff --binary HEAD > dist/development/source-changes.patch
cp third_party/dsidev/third_party/GPL-2.0.txt dist/development/licenses/
cp third_party/dsidev/third_party/README.txt dist/development/licenses/loader-notices.txt
# Source for the GPL combined development edition, with all local secrets excluded.
tar --exclude=.git --exclude=.cache --exclude=build --exclude=dist --exclude=local \
    -czf dist/development/source.tar.gz .

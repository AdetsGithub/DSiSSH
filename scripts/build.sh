#!/bin/bash
set -euo pipefail
cd /work
cmake -S third_party/libssh2 -B build/libssh2 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/ports/arm9.cmake" \
  -DCMAKE_BUILD_TYPE=MinSizeRel -DCRYPTO_BACKEND=mbedTLS \
  -DMBEDTLS_INCLUDE_DIR="$BLOCKSDSEXT/mbedtls/include" \
  -DMBEDCRYPTO_LIBRARY="$BLOCKSDSEXT/mbedtls/lib/libmbedcrypto.a" \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF \
  -DENABLE_ZLIB_COMPRESSION=OFF -DCMAKE_INSTALL_PREFIX="$PWD/build/deps"
cmake --build build/libssh2 -j 4
cmake --install build/libssh2
make -j4
mkdir -p dist
cp DSiSSH.nds dist/
sha256sum dist/DSiSSH.nds > dist/SHA256SUMS
wf-pacman -Q > dist/toolchain-packages.txt

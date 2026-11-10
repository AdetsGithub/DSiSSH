#!/bin/bash
# Test the same Mbed TLS release/configuration as the ARM build, using Linux entropy.
set -euo pipefail
cd /work
crypto=.cache/mbedtls
revision=c765c831e5c2a0971410692f92f7a81d6ec65ec2
if [ ! -d "$crypto/.git" ]; then
    git clone --depth 1 --branch mbedtls-3.6.4 --recurse-submodules --shallow-submodules https://github.com/Mbed-TLS/mbedtls.git "$crypto"
fi
[ "$(git -c safe.directory="/work/$crypto" -C "$crypto" rev-parse HEAD)" = "$revision" ]
sed '/^#define MBEDTLS_ENTROPY_HARDWARE_ALT/d; /^#define MBEDTLS_NO_PLATFORM_ENTROPY/d' \
 "$BLOCKSDSEXT/mbedtls/include/mbedtls/mbedtls_config.h" > "$crypto/include/mbedtls/mbedtls_config.h"
cmake -S "$crypto" -B build/native/mbedtls -G Ninja \
 -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF \
 -DCMAKE_C_FLAGS=
cmake --build build/native/mbedtls -j4

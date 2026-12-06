#!/bin/bash
set -euo pipefail
cd /work
cmake -S third_party/libssh2 -B build/libssh2 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/ports/arm9.cmake" \
  -DCMAKE_BUILD_TYPE=MinSizeRel \
  -DCMAKE_PROJECT_libssh2_INCLUDE="$PWD/ports/libssh2-patches.cmake" -DCRYPTO_BACKEND=mbedTLS \
  -DMBEDTLS_INCLUDE_DIR="$BLOCKSDSEXT/mbedtls/include" \
  -DMBEDCRYPTO_LIBRARY="$BLOCKSDSEXT/mbedtls/lib/libmbedcrypto.a" \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF \
  -DENABLE_ZLIB_COMPRESSION=OFF -DCMAKE_INSTALL_PREFIX="$PWD/build/deps"
cmake --build build/libssh2 -j 4
cmake --install build/libssh2 > build/libssh2-install.log
make -j4
mkdir -p dist
cp DSiSSH.nds dist/
sha256sum dist/DSiSSH.nds > dist/SHA256SUMS
wf-pacman -Q > dist/toolchain-packages.txt

mkdir -p dist/licenses
cp LICENSE dist/licenses/DSiSSH-MIT.txt
cp third_party/Monocypher-LICENSE.md dist/licenses/Monocypher-LICENSE.md
cp third_party/libssh2/COPYING dist/licenses/libssh2-BSD-3-Clause.txt
# The application includes the pinned OpenBSD Blowfish code for OpenSSH bcrypt.
sed -n '1,33p' third_party/libssh2/src/blowfish.c > dist/licenses/OpenBSD-Blowfish.txt
sed -n '1,18p' source/openssh_bcrypt.c > dist/licenses/OpenBSD-bcrypt-pbkdf.txt
cp "$BLOCKSDSEXT/mbedtls/LICENSE" dist/licenses/MbedTLS-LICENSE.txt
while IFS= read -r -d '' notice; do
    relative=${notice#"$BLOCKSDS/"}
    mkdir -p "dist/licenses/blocksds/$(dirname "$relative")"
    cp "$notice" "dist/licenses/blocksds/$relative"
done < <(find "$BLOCKSDS" -type f \( -iname 'COPYING*' -o -iname 'LICENSE*' -o -path '*/licenses/*' \) -print0)

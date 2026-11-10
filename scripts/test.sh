#!/bin/bash
set -euo pipefail
cd /work
mkdir -p build/native local /run/sshd
cmake -S third_party/libssh2 -B build/native/libssh2 -G Ninja \
 -DCRYPTO_BACKEND=mbedTLS -DBUILD_SHARED_LIBS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF -DENABLE_ZLIB_COMPRESSION=OFF
cmake --build build/native/libssh2 -j4
cc -g -std=gnu11 -Wall -Wextra -Wno-misleading-indentation -fsanitize=address,undefined -Iinclude source/terminal.c tests/terminal_test.c -o build/native/terminal-test
build/native/terminal-test
cc -g -std=gnu11 -Wall -Wextra -Wno-misleading-indentation -fsanitize=address,undefined -Iinclude source/profiles.c tests/profiles_test.c -o build/native/profiles-test
build/native/profiles-test
id dsisshtest >/dev/null 2>&1 || useradd -m -s /bin/sh dsisshtest
printf 'dsisshtest:dsissh-test-only\n' | chpasswd
for name in test-server-key test-bad-server test-client-key; do
 [ -f "local/$name" ] || ssh-keygen -q -t ecdsa -b 256 -m PEM -N '' -f "local/$name"
done
mkdir -p /home/dsisshtest/.ssh
cp local/test-client-key.pub /home/dsisshtest/.ssh/authorized_keys
chown -R dsisshtest:dsisshtest /home/dsisshtest/.ssh
chmod 700 /home/dsisshtest/.ssh; chmod 600 /home/dsisshtest/.ssh/authorized_keys
cat > local/sshd-test.conf <<'CONFIG'
Port 2222
ListenAddress 127.0.0.1
HostKey /work/local/test-server-key
PidFile /work/local/sshd.pid
PasswordAuthentication yes
KbdInteractiveAuthentication no
PermitRootLogin no
UsePAM no
AllowUsers dsisshtest
LogLevel DEBUG3
CONFIG
/usr/sbin/sshd -f /work/local/sshd-test.conf -E /work/local/sshd-test.log
trap 'kill "$(cat local/sshd.pid)" 2>/dev/null || true' EXIT
cc -g -std=gnu11 -Wall -Wextra -Wno-misleading-indentation -fsanitize=address,undefined -Iinclude -Ithird_party/libssh2/include source/ssh_client.c source/profiles.c tests/integration.c build/native/libssh2/src/libssh2.a -lmbedcrypto -o build/native/integration-test
build/native/integration-test

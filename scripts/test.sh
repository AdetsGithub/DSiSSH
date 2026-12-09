#!/bin/bash
set -euo pipefail
cd /work
mkdir -p build/native local /run/sshd
scripts/native-crypto.sh
cmake -S third_party/libssh2 -B build/native/libssh2 -G Ninja \
 -DCMAKE_PROJECT_libssh2_INCLUDE="$PWD/ports/libssh2-patches.cmake" -DCRYPTO_BACKEND=mbedTLS -DMBEDTLS_INCLUDE_DIR=/work/.cache/mbedtls/include -DMBEDCRYPTO_LIBRARY=/work/build/native/mbedtls/library/libmbedcrypto.a -DBUILD_SHARED_LIBS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF -DENABLE_ZLIB_COMPRESSION=OFF
cmake --build build/native/libssh2 -j4
cc -g -std=gnu11 -Wall -Wextra -Wno-misleading-indentation -fsanitize=address,undefined -Iinclude source/terminal.c tests/terminal_test.c -o build/native/terminal-test
build/native/terminal-test
cc -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -Iinclude source/terminal.c tests/terminal_scroll_test.c -o build/native/terminal-scroll-test
build/native/terminal-scroll-test
cc -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -Iinclude source/button_input.c tests/button_input_test.c -o build/native/button-input-test
cc -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -Iinclude source/touch_keyboard.c tests/touch_keyboard_test.c -o build/native/touch-keyboard-test
build/native/touch-keyboard-test
build/native/button-input-test
cc -g -std=gnu11 -Wall -Wextra -Wno-misleading-indentation -fsanitize=address,undefined -Iinclude source/profiles.c source/storage.c tests/fat_rename.c -Wl,--wrap=rename tests/profiles_test.c -o build/native/profiles-test
build/native/profiles-test
cc -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -Iinclude source/startup_log.c tests/startup_log_test.c -o build/native/startup-log-test
build/native/startup-log-test
cc -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -Iinclude source/ssh_config.c source/profiles.c source/storage.c tests/ssh_config_test.c -o build/native/config-test
build/native/config-test
cc -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -Iinclude -I.cache/mbedtls/include source/ssh_config.c source/profiles.c source/storage.c source/ed25519_key.c source/openssh_bcrypt.c source/monocypher.c source/monocypher-ed25519.c tests/ssh_import_audit.c build/native/mbedtls/library/libmbedcrypto.a -o build/native/ssh-import-audit
python3 tests/import_ssh_test.py
id dsisshtest >/dev/null 2>&1 || useradd -m -s /bin/sh dsisshtest
printf 'dsisshtest:dsissh-test-only\n' | chpasswd
id dsisshdest >/dev/null 2>&1 || useradd -m -s /bin/sh dsisshdest
printf 'dsisshdest:destination-test-only\n' | chpasswd
for name in test-server-key test-bad-server test-client-key; do
 [ -f "local/$name" ] || ssh-keygen -q -t ecdsa -b 256 -m PEM -N '' -f "local/$name"
done
[ -f local/test-client-rsa ] || ssh-keygen -q -t rsa -b 2048 -m PEM -N 'test-passphrase' -f local/test-client-rsa
[ -f local/test-client-ed25519-zero-pad ] || ssh-keygen -q -t ed25519 -C '123456789012345678901' -N '' -f local/test-client-ed25519-zero-pad
[ -f local/test-client-ed25519 ] || ssh-keygen -q -t ed25519 -N '' -f local/test-client-ed25519
for cipher in ctr cbc; do
 [ -f local/test-client-ed25519-$cipher ] || ssh-keygen -q -t ed25519 -Z aes256-$cipher -a 4 -N 'test-passphrase' -f local/test-client-ed25519-$cipher
done
cc -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -Iinclude -I.cache/mbedtls/include source/ed25519_key.c source/openssh_bcrypt.c source/monocypher.c source/monocypher-ed25519.c tests/ed25519_key_test.c build/native/mbedtls/library/libmbedcrypto.a -o build/native/ed25519-test
build/native/ed25519-test
ssh-keygen -lf local/test-server-key.pub -E sha256 | awk '{print $2}' > local/expected-fingerprint
mkdir -p /home/dsisshtest/.ssh
cat local/test-client-key.pub local/test-client-rsa.pub local/test-client-ed25519.pub local/test-client-ed25519-ctr.pub local/test-client-ed25519-cbc.pub > /home/dsisshtest/.ssh/authorized_keys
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
AllowUsers dsisshtest dsisshdest
LogLevel DEBUG3
CONFIG
/usr/sbin/sshd -f /work/local/sshd-test.conf -E /work/local/sshd-test.log
# Isolated keyboard-interactive-only server. PAM files exist only in this
# disposable container; the host laptop's sshd/PAM configuration is untouched.
printf 'auth required pam_unix.so\naccount required pam_unix.so\nsession required pam_permit.so\n' > /etc/pam.d/sshd
sed -e 's/Port 2222/Port 2225/' -e 's@sshd.pid@sshd-kbd.pid@' \
    -e 's/PasswordAuthentication yes/PasswordAuthentication no/' \
    -e 's/KbdInteractiveAuthentication no/KbdInteractiveAuthentication yes/' \
    -e 's/UsePAM no/UsePAM yes/' local/sshd-test.conf > local/sshd-kbd.conf
/usr/sbin/sshd -f /work/local/sshd-kbd.conf -E /work/local/sshd-kbd.log
# Advertise both password methods to verify keyboard-interactive is preferred.
sed -e 's/Port 2225/Port 2226/' -e 's@sshd-kbd.pid@sshd-both.pid@' \
    -e 's/PasswordAuthentication no/PasswordAuthentication yes/' \
    local/sshd-kbd.conf > local/sshd-both.conf
/usr/sbin/sshd -f /work/local/sshd-both.conf -E /work/local/sshd-both.log
# A gateway that needs a valid key AND a PAM password, as opposed to either.
sed -e 's/Port 2225/Port 2227/' -e 's@sshd-kbd.pid@sshd-multifactor.pid@' \
    local/sshd-kbd.conf > local/sshd-multifactor.conf
printf '\nAuthenticationMethods publickey,keyboard-interactive:pam\n' >> local/sshd-multifactor.conf
/usr/sbin/sshd -f /work/local/sshd-multifactor.conf -E /work/local/sshd-multifactor.log
sed -e 's/Port 2222/Port 2228/' -e 's@sshd.pid@sshd-limited.pid@' \
    local/sshd-test.conf > local/sshd-limited.conf
printf '\nMaxAuthTries 1\n' >> local/sshd-limited.conf
/usr/sbin/sshd -f /work/local/sshd-limited.conf -E /work/local/sshd-limited.log
sed -e 's/Port 2222/Port 2229/' -e 's@sshd.pid@sshd-password.pid@' \
    local/sshd-test.conf > local/sshd-password.conf
printf '\nPubkeyAuthentication no\n' >> local/sshd-password.conf
/usr/sbin/sshd -f /work/local/sshd-password.conf -E /work/local/sshd-password.log
sed -e 's/Port 2226/Port 2230/' -e 's@sshd-both.pid@sshd-grace.pid@' \
    local/sshd-both.conf > local/sshd-grace.conf
cat >> local/sshd-grace.conf <<'CONFIG'
Port 2231
Port 2232
LoginGraceTime 2
Match LocalPort 2231
    PasswordAuthentication no
    KbdInteractiveAuthentication no
Match LocalPort 2232
    KbdInteractiveAuthentication no
    AuthenticationMethods publickey,password
CONFIG
/usr/sbin/sshd -f /work/local/sshd-grace.conf -E /work/local/sshd-grace.log
rm -f local/idle-ready local/ssh-reconnect-ready
python3 tests/idle_server.py &
idle_pid=$!
python3 tests/ssh_reconnect_server.py &
reconnect_pid=$!
trap 'kill "$idle_pid" "$reconnect_pid" "$(cat local/sshd.pid)" "$(cat local/sshd-kbd.pid)" "$(cat local/sshd-both.pid)" "$(cat local/sshd-multifactor.pid)" "$(cat local/sshd-limited.pid)" "$(cat local/sshd-password.pid)" "$(cat local/sshd-grace.pid)" 2>/dev/null || true' EXIT
for attempt in $(seq 1 100); do
    [ ! -f local/idle-ready ] || [ ! -f local/ssh-reconnect-ready ] || break
    sleep 0.01
done
[ -f local/idle-ready ] && [ -f local/ssh-reconnect-ready ]
cc -g -std=gnu11 -Wall -Wextra -Wno-misleading-indentation -fsanitize=address,undefined -Iinclude -Ithird_party/libssh2/include -I.cache/mbedtls/include source/ssh_client.c source/ssh_config.c source/ed25519_key.c source/openssh_bcrypt.c source/monocypher.c source/monocypher-ed25519.c source/profiles.c source/storage.c tests/fat_rename.c -Wl,--wrap=rename tests/integration.c build/native/libssh2/src/libssh2.a build/native/mbedtls/library/libmbedcrypto.a -o build/native/integration-test
build/native/integration-test

#!/bin/bash
# Never run this account-creating fixture on the laptop itself.
set -euo pipefail
[ -f /.dockerenv ] || { echo 'This fixture must run in Docker.' >&2; exit 1; }
mkdir -p /run/sshd /fixture
id dsidev >/dev/null 2>&1 || useradd -m -s /bin/sh dsidev
printf 'dsidev:dsidev-fixture-only\n' | chpasswd
[ -f /fixture/host-key ] || ssh-keygen -q -t ecdsa -b 256 -m PEM -N '' -f /fixture/host-key
ssh-keygen -lf /fixture/host-key.pub -E sha256 | awk '{print $2}' > /fixture/fingerprint.txt
cat > /usr/local/bin/dsidev-fixture <<'FIXTURE'
#!/bin/sh
printf '\033[2J\033[HDSiDev SSH fixture OK\r\n'
exit 0
FIXTURE
chmod 755 /usr/local/bin/dsidev-fixture
cat > /tmp/dsidev-sshd.conf <<'CONFIG'
Port 2224
ListenAddress 0.0.0.0
HostKey /fixture/host-key
PasswordAuthentication yes
KbdInteractiveAuthentication no
UsePAM no
PermitRootLogin no
AllowUsers dsidev
AllowTcpForwarding no
X11Forwarding no
PermitTunnel no
ForceCommand /usr/local/bin/dsidev-fixture
LogLevel QUIET
CONFIG
chown -R "$DEV_UID:$DEV_GID" /fixture
chmod 600 /fixture/host-key
exec /usr/sbin/sshd -D -f /tmp/dsidev-sshd.conf

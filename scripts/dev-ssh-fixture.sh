#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/container.sh -c true
mkdir -p local/dsidev-fixture
chmod 700 local/dsidev-fixture
if docker inspect --format '{{.State.Running}}' dsissh-dev-fixture 2>/dev/null | rg -q '^true$'; then
    echo 'Disposable SSH fixture is already running.'
    exit 0
fi
docker run -d --rm --name dsissh-dev-fixture \
    -p 10.42.0.1:2224:2224 \
    -e DEV_UID="$(id -u)" -e DEV_GID="$(id -g)" \
    -v "$PWD/local/dsidev-fixture:/fixture" \
    -v "$PWD/scripts/ssh-fixture-container.sh:/fixture-start.sh:ro" \
    --entrypoint bash dsissh-build /fixture-start.sh > /dev/null
for attempt in $(seq 1 50); do
    if [ -s local/dsidev-fixture/fingerprint.txt ] && \
       docker exec dsissh-dev-fixture pgrep -x sshd >/dev/null; then
        echo 'Disposable SSH fixture listening on 10.42.0.1:2224.'
        exit 0
    fi
    sleep 0.1
done
echo 'SSH fixture did not become ready.' >&2
exit 1

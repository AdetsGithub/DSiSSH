#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
# Ensure the build image matches the current Dockerfile.
scripts/container.sh -c true
exec docker run --rm -v "$PWD:/work" --entrypoint bash dsissh-build -c 'scripts/test.sh; result=$?; chown -R '"$(id -u):$(id -g)"' build/native local .cache; exit "$result"'

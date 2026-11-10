#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
expected=$(sha256sum Dockerfile | cut -d' ' -f1)
actual=$(docker image inspect --format '{{index .Config.Labels "dsissh.dockerfile"}}' dsissh-build 2>/dev/null || true)
if [ "$actual" != "$expected" ]; then
    docker build --label "dsissh.dockerfile=$expected" -t dsissh-build .
fi
exec docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" --entrypoint bash dsissh-build "$@"

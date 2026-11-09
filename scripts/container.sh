#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
docker image inspect dsissh-build >/dev/null 2>&1 || docker build -t dsissh-build .
exec docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" --entrypoint bash dsissh-build "$@"

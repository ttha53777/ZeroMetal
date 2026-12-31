#!/usr/bin/env bash
# Runs a command in the development container, e.g. scripts/dev.sh cmake --workflow --preset debug
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."

export ZEROMETAL_UID=${ZEROMETAL_UID:-$(id -u)}
export ZEROMETAL_GID=${ZEROMETAL_GID:-$(id -g)}

if [[ $# -eq 0 ]]; then
  set -- bash
fi

docker compose -f docker/compose.yaml run --rm --build dev "$@"

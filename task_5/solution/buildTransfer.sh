#!/usr/bin/env bash
set -euo pipefail

if [[ $# -gt 1 || ${1-signal} != signal && ${1-signal} != SIGNAL ]]; then
    echo "Usage: $0 [signal]" >&2
    exit 1
fi

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"

cmake -S . -B build
cmake --build build --target ipcTransfer

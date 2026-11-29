#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 2 || $# -gt 3 || $1 != signal && $1 != SIGNAL ]]; then
    echo "Usage: $0 signal <--send|--read> [size in bytes or K/M/G]" >&2
    exit 1
fi

case "$2" in
    --send|-s|send) ;;
    --read|-r|read)
        if [[ $# -eq 2 ]]; then exit 0; fi
        echo "File size applies only to the sender." >&2
        exit 1
        ;;
    *)
        echo "Unknown mode: $2. Expected --send or --read." >&2
        exit 1
        ;;
esac

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
exec bash ./genTestFile.sh testFile "${3-1048576}"

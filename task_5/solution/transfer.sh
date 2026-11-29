#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 2 || $1 != signal && $1 != SIGNAL ]]; then
    echo "Usage: $0 signal <--send|--read> [size in bytes or K/M/G] [--no-prepare] [--no-check]" >&2
    exit 1
fi

case "$2" in
    --send|-s|send) mode=--send ;;
    --read|-r|read) mode=--read ;;
    *)
        echo "Unknown mode: $2. Expected --send or --read." >&2
        exit 1
        ;;
esac
shift 2

prepare=1
check=1
file_size=
for argument in "$@"; do
    case "$argument" in
        --no-prepare) prepare=0 ;;
        --no-check) check=0 ;;
        *)
            if [[ $mode != --send || -n $file_size || ! $argument =~ ^[0-9] ]]; then
                echo "Invalid size or option: $argument" >&2
                exit 1
            fi
            file_size=$argument
            ;;
    esac
done

if [[ -n $file_size && $prepare == 0 ]]; then
    echo "File size requires preparation." >&2
    exit 1
fi

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"

if [[ ! -x ./build/ipcTransfer ]]; then
    echo "Build first: bash ./buildTransfer.sh signal" >&2
    exit 1
fi

if [[ $mode == --send ]]; then
    if [[ $prepare == 1 ]]; then
        bash ./prepareTransfer.sh signal --send "${file_size:-1048576}"
    elif [[ ! -f testFile ]]; then
        echo "No testFile found for --no-prepare." >&2
        exit 1
    fi
    exec ./build/ipcTransfer --send --file testFile
fi

if [[ $check == 0 ]]; then
    exec ./build/ipcTransfer --read --file testFileOut
fi

./build/ipcTransfer --read --file testFileOut
cmp -- testFile testFileOut
echo "Files match."

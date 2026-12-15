#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
gcc -std=c11 -O2 -Wall -Wextra -Wpedantic benchmark.c -o "$tmp/benchmark"
"$tmp/benchmark"

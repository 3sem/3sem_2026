#!/usr/bin/env bash
set -euo pipefail

if [[ $# -gt 2 ]]; then
    echo "Usage: $0 [file_name] [size in bytes or K/M/G]" >&2
    exit 1
fi

test_file=${1:-testFile}
file_size=${2-1048576}

if [[ ! $file_size =~ ^[0-9]+[KMG]?$ ]]; then
    echo "Use a non-negative integer in bytes or with K, M or G (for example, 64K)." >&2
    exit 1
fi

if [[ $file_size =~ [KMG]$ ]]; then
    file_size=$(numfmt --from=iec -- "$file_size")
fi

dd if=/dev/urandom of="$test_file" bs=1048576 count="$file_size" iflag=count_bytes,fullblock

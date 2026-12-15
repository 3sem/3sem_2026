#!/usr/bin/env bash
# Передаёт файлы разного размера и сверяет md5sum исходника и копии.
set -euo pipefail
cd "$(dirname "$0")"

SIZES=${SIZES:-"0 1 1023 4096 1048576 16777216"}
mkdir -p testdata
fail=0

for size in $SIZES; do
    in=testdata/in_$size.bin
    out=testdata/out_$size.bin
    head -c "$size" /dev/urandom > "$in"
    rm -f "$out" testdata/receiver.log

    ./bin/receiver "$out" > testdata/receiver.log &
    rpid=$!
    # ждём, пока получатель заблокирует сигналы и напечатает pid
    for _ in $(seq 100); do
        grep -q "жду" testdata/receiver.log 2>/dev/null && break
        sleep 0.02
    done

    ./bin/sender "$rpid" "$in"
    wait "$rpid"

    a=$(md5sum < "$in" | cut -d' ' -f1)
    b=$(md5sum < "$out" | cut -d' ' -f1)
    if [ "$a" = "$b" ]; then
        echo "  $size байт: OK ($a)"
    else
        echo "  $size байт: FAIL ($a != $b)"
        fail=1
    fi
done

exit $fail

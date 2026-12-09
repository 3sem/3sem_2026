#!/bin/bash
# Эхо-тест: файл больше 4 ГиБ проходит parent -> child -> parent.
set -u
cd "$(dirname "$0")/.." || exit 1

SIZE_MB=${SIZE_MB:-4096}
EXTRA=${EXTRA:-12345}
REPS=${REPS:-2}
CHUNKS=${CHUNKS:-"65536 262144 1048576"}

mkdir -p data results
INPUT=data/input.bin
WANT=$((SIZE_MB * 1048576 + EXTRA))

if [ ! -f "$INPUT" ] || [ "$(stat -c%s "$INPUT")" -ne "$WANT" ]; then
    echo "creating $INPUT ..."
    dd if=/dev/urandom of="$INPUT" bs=1M count="$SIZE_MB" status=none || exit 1
    head -c "$EXTRA" /dev/urandom >> "$INPUT" || exit 1
fi
cat "$INPUT" > /dev/null

MD5=$(md5sum "$INPUT" | cut -d' ' -f1)
SIZE=$(stat -c%s "$INPUT")
echo "input size=$SIZE md5=$MD5"

CSV=results/measurements.csv
echo "chunk,run,seconds,throughput,ok" > "$CSV"

for chunk in $CHUNKS; do
    echo "chunk=$chunk"
    for ((run = -1; run < REPS; ++run)); do
        OUT=data/out_${chunk}.bin
        LINE=$(./echo_test "$INPUT" "$OUT" "$chunk") || exit 1
        SEC=$(sed -n 's/^seconds=//p' <<<"$LINE")
        SPEED=$(sed -n 's/^throughput=//p' <<<"$LINE" | cut -d' ' -f1)
        OK=0
        if [ "$(stat -c%s "$OUT")" -eq "$SIZE" ] &&
           [ "$(md5sum "$OUT" | cut -d' ' -f1)" = "$MD5" ]; then
            OK=1
        fi
        if [ "$run" -ge 0 ]; then
            echo "$chunk,$run,$SEC,$SPEED,$OK" >> "$CSV"
        fi
        echo "  run $run: $SEC s, $SPEED MiB/s, ok=$OK"
        [ "$OK" -eq 1 ] || { echo "md5 mismatch"; exit 1; }
        rm -f "$OUT"
    done
done

awk -F, '
NR == 1 { next }
{ value[$1, count[$1]++] = $3 }
END {
    print "chunk,median_seconds,median_mib_s"
    for (key in count) {
        n = count[key]
        for (i = 1; i < n; ++i) {
            v = value[key, i]
            for (j = i - 1; j >= 0 && value[key, j] > v; --j)
                value[key, j + 1] = value[key, j]
            value[key, j + 1] = v
        }
        median = (n % 2) ? value[key, int(n / 2)] : (value[key, n / 2 - 1] + value[key, n / 2]) / 2.0
        printf "%s,%.6f,%.2f\n", key, median, '"$SIZE"' / median / 1048576
    }
}' "$CSV" | sort -t, -k1,1n > results/summary.csv

cat results/summary.csv

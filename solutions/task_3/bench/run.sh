#!/bin/bash
# Замеры задания 3: три механизма IPC и три размера буфера.
set -u
cd "$(dirname "$0")/.." || exit 1

SIZE_MB=${SIZE_MB:-512}
REPS=${REPS:-5}
BUFFERS=${BUFFERS:-"8192 65536 1048576"}

mkdir -p data results
INPUT=data/input.bin
WANT=$((SIZE_MB * 1048576))

if [ ! -f "$INPUT" ] || [ "$(stat -c%s "$INPUT")" -ne "$WANT" ]; then
    echo "creating $INPUT ..."
    dd if=/dev/urandom of="$INPUT" bs=1M count="$SIZE_MB" status=none || exit 1
fi
cat "$INPUT" > /dev/null

MD5=$(md5sum "$INPUT" | cut -d' ' -f1)
SIZE=$(stat -c%s "$INPUT")
echo "input size=$SIZE md5=$MD5"

CSV=results/measurements.csv
echo "mechanism,buffer,run,seconds,ok" > "$CSV"

for mechanism in shm mq fifo; do
    for buffer in $BUFFERS; do
        echo "$mechanism buffer=$buffer"
        for ((run = -1; run < REPS; ++run)); do
            OUT=data/out.bin
            LINE=$(./"$mechanism" "$INPUT" "$OUT" "$buffer") || exit 1
            SEC=$(sed -n 's/^seconds=//p' <<<"$LINE")
            OK=0
            if [ "$(stat -c%s "$OUT")" -eq "$SIZE" ] &&
               [ "$(md5sum "$OUT" | cut -d' ' -f1)" = "$MD5" ]; then
                OK=1
            fi
            if [ "$run" -ge 0 ]; then
                echo "$mechanism,$buffer,$run,$SEC,$OK" >> "$CSV"
            fi
            echo "  run $run: $SEC s, ok=$OK"
            [ "$OK" -eq 1 ] || { echo "md5 mismatch"; exit 1; }
            rm -f "$OUT"
        done
    done
done

awk -F, '
NR == 1 { next }
{ value[$1, $2, count[$1, $2]++] = $4 }
END {
    print "mechanism,buffer,seconds"
    for (key in count) {
        split(key, part, SUBSEP)
        n = count[key]
        for (i = 1; i < n; ++i) {
            v = value[part[1], part[2], i]
            for (j = i - 1; j >= 0 && value[part[1], part[2], j] > v; --j)
                value[part[1], part[2], j + 1] = value[part[1], part[2], j]
            value[part[1], part[2], j + 1] = v
        }
        median = (n % 2) ? value[part[1], part[2], int(n / 2)] : (value[part[1], part[2], n / 2 - 1] + value[part[1], part[2], n / 2]) / 2.0
        printf "%s,%s,%.6f\n", part[1], part[2], median
    }
}' "$CSV" | sort -t, -k2,2n -k1,1 > results/summary.csv

for buffer in $BUFFERS; do
    {
        echo "mechanism,seconds"
        for mechanism in shm mq fifo; do
            value=$(awk -F, -v m="$mechanism" -v b="$buffer" \
                    '$1 == m && $2 == b { print $3 }' results/summary.csv)
            echo "${mechanism^^},$value"
        done
    } > "results/hist_${buffer}.csv"

    awk -v kind=bars -v out="results/hist_${buffer}.svg" \
        -v title="Передача файла, буфер ${buffer} байт" \
        -v xlabel="механизм" -v ylabel="время, с" \
        -f ../tools/plot.awk "results/hist_${buffer}.csv"
done

echo "done"

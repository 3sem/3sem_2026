#!/bin/bash
# Замеры задания 4: время и ускорение при разном числе потоков.
set -u
cd "$(dirname "$0")/.." || exit 1

THREADS=${THREADS:-"1 2 4 6 8 12 16 24 32 48 64 96"}
REPS=${REPS:-3}
WARMUPS=${WARMUPS:-1}
POINTS=${POINTS:-200000000}

mkdir -p results
CSV=results/measurements.csv
echo "points,threads,run,seconds,integral" > "$CSV"

echo "points=$POINTS"
for threads in $THREADS; do
    for ((run = 0; run <= WARMUPS + REPS - 1; ++run)); do
        name="/mc_${POINTS}_${threads}_$$_${run}"
        rm -f "/dev/shm/${name#/}" 2>/dev/null
        ./a "$name" "$threads" "$POINTS" > /dev/null || exit 1
        OUT=$(./b "$name") || exit 1
        SEC=$(sed -n 's/^seconds=//p' <<<"$OUT")
        INT=$(sed -n 's/^integral=//p' <<<"$OUT")
        if [ "$run" -ge "$WARMUPS" ]; then
            echo "$POINTS,$threads,$((run - WARMUPS)),$SEC,$INT" >> "$CSV"
        fi
    done
    echo "  threads=$threads: $SEC s, pi=$INT"
done

awk -F, '
NR == 1 { next }
{ value[$1, $2, count[$1, $2]++] = $4 }
END {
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
}' "$CSV" | sort -t, -k1,1 -k2,2n > results/summary.raw
{
    echo "points,threads,seconds"
    cat results/summary.raw
} > results/summary.csv
rm -f results/summary.raw

# Ускорение относительно одного потока.
awk -F, '
NR == 1 { next }
{ if ($2 == 1) base[$1] = $3; rows[$1, ++n[$1]] = $2 " " $3 }
END {
    print "points,threads,seconds,speedup"
    for (series in n) {
        split(series, part, SUBSEP)
        for (i = 1; i <= n[series]; ++i) {
            split(rows[series, i], item, " ")
            printf "%s,%s,%s,%.4f\n", part[1], item[1], item[2], base[part[1]] / item[2]
        }
    }
}' results/summary.csv | sort -t, -k1,1 -k2,2n > results/speedup.csv

{
    echo "threads,time"
    for threads in $THREADS; do
        value=$(awk -F, -v t="$threads" '$2 == t { print $3 }' results/summary.csv)
        echo "$threads,${value:-0}"
    done
} > results/time.csv

{
    echo "threads,speedup"
    for threads in $THREADS; do
        value=$(awk -F, -v t="$threads" '$2 == t { print $4 }' results/speedup.csv)
        echo "$threads,${value:-0}"
    done
} > results/speedup_plot.csv

awk -v kind=lines -v out=results/time.svg \
    -v title="Время расчёта от числа потоков" -v xlabel="число потоков" \
    -v ylabel="время, с" -f ../tools/plot.awk results/time.csv

awk -v kind=lines -v out=results/speedup.svg \
    -v title="Ускорение относительно одного потока" -v xlabel="число потоков" \
    -v ylabel="T(1)/T(n)" -f ../tools/plot.awk results/speedup_plot.csv

echo "done"

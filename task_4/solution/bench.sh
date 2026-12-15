#!/usr/bin/env bash
# Серия замеров: время расчёта при разном числе потоков.
# Для каждой пары (N, n) делаем RUNS прогонов, графики строит plot.py.
set -euo pipefail
cd "$(dirname "$0")"

RUNS=${RUNS:-3}
POINTS_LIST=${POINTS_LIST:-"200000000 20000000"}
THREADS_LIST=${THREADS_LIST:-"1 2 4 8 12 16 20 24 32 48 64 128 256 512 1024 2048 4096 8192 16384 32768"}

mkdir -p results
out=results/runs.csv
echo "points,threads,run,seconds,integral,error" > "$out"

{
    echo "cpu: $(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2 | sed 's/^ //')"
    echo "физических ядер: $(grep -m1 'cpu cores' /proc/cpuinfo | cut -d: -f2 | tr -d ' ')"
    echo "логических процессоров: $(nproc)"
    echo "kernel: $(uname -r)"
} > results/system.txt
cat results/system.txt

for points in $POINTS_LIST; do
    for n in $THREADS_LIST; do
        # для большого N огромное число потоков ничего нового не покажет
        if [ "$points" -ge 200000000 ] && [ "$n" -gt 16384 ]; then
            continue
        fi
        for run in $(seq 1 "$RUNS"); do
            ./bin/calc "$n" "$points" > /dev/null
            line=$(./bin/collect)
            t=$(sed -E 's/.*time=([^ ]+).*/\1/' <<< "$line")
            integ=$(sed -E 's/.*integral=([^ ]+).*/\1/' <<< "$line")
            err=$(sed -E 's/.*error=([^ ]+).*/\1/' <<< "$line")
            echo "$points,$n,$run,$t,$integ,$err" >> "$out"
            echo "N=$points n=$n run=$run: $t s"
        done
    done
done

python3 plot.py results/runs.csv results

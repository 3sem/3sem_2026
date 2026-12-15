#!/usr/bin/env bash
# Масштабирование на одной машине: K серверов по одному потоку изображают K вычислителей.
# Broadcast идёт на 127.255.255.255, чтобы не трогать реальную сеть.
set -euo pipefail
cd "$(dirname "$0")"

POINTS=${POINTS:-400000000}
RUNS=${RUNS:-3}
KS=${KS:-"1 2 4 8 12 16"}
BCAST=${BCAST:-127.255.255.255}

mkdir -p results
out=results/scaling.csv
echo "servers,run,seconds,integral,error" > "$out"

pids=()
cleanup() { [ ${#pids[@]} -gt 0 ] && kill "${pids[@]}" 2>/dev/null || true; }
trap cleanup EXIT

for k in $KS; do
    pids=()
    for _ in $(seq 1 "$k"); do
        ./bin/server -t 1 > /dev/null &
        pids+=($!)
    done
    sleep 0.3
    for run in $(seq 1 "$RUNS"); do
        line=$(./bin/client -b "$BCAST" "$POINTS" | tail -1)
        found=$(sed -E 's/servers=([0-9]+).*/\1/' <<< "$line")
        [ "$found" -eq "$k" ] || { echo "нашлось $found серверов вместо $k"; exit 1; }
        t=$(sed -E 's/.*time=([^ ]+).*/\1/' <<< "$line")
        integ=$(sed -E 's/.*integral=([^ ]+).*/\1/' <<< "$line")
        err=$(sed -E 's/.*error=([^ ]+).*/\1/' <<< "$line")
        echo "$k,$run,$t,$integ,$err" >> "$out"
        echo "K=$k run=$run: $t s, integral=$integ"
    done
    kill "${pids[@]}"
    wait "${pids[@]}" 2>/dev/null || true
    pids=()
done

# медиана по прогонам и ускорение относительно одного сервера
python3 - "$out" <<'EOF'
import csv, sys
from collections import defaultdict
runs = defaultdict(list)
for r in csv.DictReader(open(sys.argv[1])):
    runs[int(r["servers"])].append(float(r["seconds"]))
med = {k: sorted(v)[len(v) // 2] for k, v in runs.items()}
with open("results/summary.csv", "w") as fh:
    fh.write("servers,median_seconds,speedup,efficiency\n")
    print("| серверов | время, с | ускорение | эффективность |")
    print("|---:|---:|---:|---:|")
    for k in sorted(med):
        s = med[1] / med[k]
        fh.write(f"{k},{med[k]:.4f},{s:.2f},{s / k:.2f}\n")
        print(f"| {k} | {med[k]:.3f} | {s:.2f} | {s / k:.2f} |")
EOF

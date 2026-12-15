#!/bin/bash
set -eu
cd -- "$(dirname -- "$0")"
make
ulimit -n 32768

printf 'mode,count,iterations,total_ns,ns_per_iteration\n' > results.csv
for count in 10 100 1000 5000 10000; do
    for repeat in 1 2 3 4 5; do
        modes='poll epoll'
        if ((repeat % 2 == 0)); then modes='epoll poll'; fi
        for mode in $modes; do
            printf '%s: N=%s, repeat=%s\n' "$mode" "$count" "$repeat"
            taskset -c 0 ./bench "$mode" "$count" 20000 >> results.csv
        done
    done
done

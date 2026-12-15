#!/bin/bash
set -eu
cd -- "$(dirname -- "$0")"
make
ulimit -n 32768
taskset -c 0 ./bench > results.csv

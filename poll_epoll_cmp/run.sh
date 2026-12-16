#!/bin/bash
set -eu
cd -- "$(dirname -- "$0")"
make
ulimit -n 131072
taskset -c 0 ./bench > results.csv

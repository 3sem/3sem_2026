#!/usr/bin/env bash
set -euo pipefail

BIN="./shm_pipe"
IN_FILE="input.txt"
OUT_FILE="output.txt"

if [[ ! -x "$BIN" ]]; then
    echo "Binary $BIN not found. Run 'make' first."
    exit 1
fi

run_case() {
    local label="$1"
    local bs="$2"
    local count="$3"

    dd if=/dev/urandom of="$IN_FILE" bs="$bs" count="$count" status=none
    rm -f "$OUT_FILE"

    local output
    output=$("$BIN" "$IN_FILE" "$OUT_FILE")
    local elapsed
    elapsed=$(echo "$output" | awk '{print $4}')

    local hash_in hash_out
    hash_in=$(md5sum "$IN_FILE" | awk '{print $1}')
    hash_out=$(md5sum "$OUT_FILE" | awk '{print $1}')

    if [[ "$hash_in" == "$hash_out" ]]; then
        printf "%-12s | %-14s sec | OK (MD5: %s)\n" "$label" "$elapsed" "$hash_in"
    else
        printf "%-12s | %-14s sec | FAIL (MD5 mismatch)\n" "$label" "$elapsed"
        exit 1
    fi
}

echo "Размер данных | Время выполнения   | Результат"
echo "---------------------------------------------------------------"
run_case "8 КБ"   "1K" "8"
run_case "4 МБ"   "1M" "4"
run_case "2 ГБ"   "1M" "2048"

rm -f "$IN_FILE" "$OUT_FILE"
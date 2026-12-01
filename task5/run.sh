#!/bin/bash
set -e

make clean && make

echo "Размер данных | Время выполнения | Результат"
echo "--------------|------------------|----------"

run_test() {
    local label=$1
    local count=$2
    local bs=$3

    dd if=/dev/urandom of=input.txt bs=$bs count=$count status=none
    
    OUTPUT=$(./ipc_transfer)
    TIME=$(echo "$OUTPUT" | awk '{print $3}')

    HASH_IN=$(md5sum input.txt | awk '{print $1}')
    HASH_OUT=$(md5sum output.txt | awk '{print $1}')

    if [ "$HASH_IN" == "$HASH_OUT" ]; then
        RES="OK"
    else
        RES="FAIL"
    fi

    printf "%-13s | %-16s | %s\n" "$label" "${TIME} сек" "$RES"
}

run_test "8 КБ" 8 1K
run_test "4 МБ" 4 1M
run_test "2 ГБ" 2048 1M

rm -f input.txt output.txt


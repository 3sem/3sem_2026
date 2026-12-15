#!/bin/bash
# bash check_task7.sh (рядом с fifo_files.c).
set -euo pipefail

src=$(cd -- "$(dirname -- "$0")" && pwd)
tmp=$(mktemp -d)
server=
cleanup() {
    if [[ -n "$server" ]]; then
        kill "$server" 2>/dev/null || true
        wait "$server" 2>/dev/null || true
    fi
    rm -rf -- "$tmp"
}
trap cleanup EXIT
cd "$tmp"
gcc -std=c11 -Wall -Wextra -Werror -pthread "$src/fifo_files.c" -o fifo_files
mkdir shared
printf 'Проверка задания 7\n' > shared/demo.txt
dd if=/dev/urandom of=shared/big.bin bs=64K count=64 status=none

./fifo_files server control.fifo shared > server.log &
server=$!
for ((i=0; i<100; i++)); do
    if grep -qx 'Server ready' server.log; then
        break
    fi
    sleep 0.05
done
grep -qx 'Server ready' server.log
timeout 15 ./fifo_files client control.fifo demo.txt demo-copy.txt
cmp shared/demo.txt demo-copy.txt

# Сервер читает команды блоками по 256 байт. dd отправляет блок одной записью.
send_command() {
    local msg=$1 i
    {
        printf '%s' "$msg"
        for ((i=${#msg}; i<256; i++)); do
            printf '\0'
        done
    } | dd bs=256 count=1 iflag=fullblock status=none
}

connect() {
    mkfifo tx rx
    exec 3<>tx 4<>rx
    send_command "REGISTER $tmp/tx $tmp/rx" > control.fifo
    timeout 5 dd bs=4 count=1 iflag=fullblock status=none <&4 > ack
    printf 'ACK\0' | cmp - ack
}

disconnect() {
    exec 3>&- 4>&-
    rm tx rx
}

for ((client=1; client<=75; client++)); do
    connect
    disconnect
done
timeout 15 ./fifo_files client control.fifo demo.txt after-disconnect.txt
cmp shared/demo.txt after-disconnect.txt
echo 'OK: после 75 отключений без QUIT новый клиент скачал файл.'

connect
send_command 'GET big.bin' >&3
# Получили размер файла, значит рабочий процесс уже начал передачу.
timeout 5 dd bs=8 count=1 iflag=fullblock status=none <&4 > header
test "$(wc -c < header)" -eq 8
kill -KILL "$server"
wait "$server" 2>/dev/null || true
server=

timeout 15 dd bs=64K count=64 iflag=fullblock status=none <&4 > big-copy.bin
cmp shared/big.bin big-copy.bin
disconnect
echo 'OK: файл на 4 МиБ совпал после SIGKILL основного сервера.'

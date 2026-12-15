#!/usr/bin/env bash
# Сервер + много клиентов одновременно, каждый качает все файлы; сверяем md5.
set -euo pipefail
cd "$(dirname "$0")"

CLIENTS=${CLIENTS:-32}

mkdir -p files
[ -f files/small.txt ] || seq 1 1000 > files/small.txt
[ -f files/medium.bin ] || head -c $((1024 * 1024)) /dev/urandom > files/medium.bin
[ -f files/big.bin ] || head -c $((64 * 1024 * 1024)) /dev/urandom > files/big.bin

rm -rf downloads
mkdir -p downloads
./bin/server files 2> server.log &
SPID=$!
trap 'kill $SPID 2>/dev/null || true' EXIT
sleep 0.2
fd_before=$(ls /proc/$SPID/fd | wc -l)

echo "=== неизвестный файл"
./bin/client -o downloads/err nope.txt || true

echo "=== $CLIENTS клиентов одновременно"
pids=()
for i in $(seq 1 "$CLIENTS"); do
    ./bin/client -o "downloads/c$i" big.bin small.txt medium.bin > "downloads/c$i.log" &
    pids+=($!)
done
fail=0
for p in "${pids[@]}"; do wait "$p" || fail=1; done

for f in small.txt medium.bin big.bin; do
    ref=$(md5sum < "files/$f" | cut -d' ' -f1)
    bad=0
    for i in $(seq 1 "$CLIENTS"); do
        got=$(md5sum < "downloads/c$i/$f" | cut -d' ' -f1)
        [ "$got" = "$ref" ] || bad=$((bad + 1))
    done
    echo "$f: совпало у $((CLIENTS - bad)) из $CLIENTS ($ref)"
    [ $bad -eq 0 ] || fail=1
done

sleep 0.2
fd_after=$(ls /proc/$SPID/fd | wc -l)
echo "дескрипторов у сервера до: $fd_before, после всех клиентов: $fd_after"
[ "$fd_before" -eq "$fd_after" ] || fail=1

kill -INT $SPID
wait $SPID
[ -e /tmp/fsrv_register ] && { echo "FIFO регистрации не удалён"; fail=1; }
echo "=== лог сервера (начало)"
head -8 server.log
rm -f server.log
exit $fail

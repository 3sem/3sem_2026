#!/usr/bin/env bash
# Проверка демона: меняем файлы в каталоге наблюдаемого процесса,
# смотрим диффы и сверяем restore k с тем, что реально было в каталоге после семпла k.
set -euo pipefail
cd "$(dirname "$0")"

W=$(mktemp -d /tmp/backupd_work.XXXX)   # рабочий каталог наблюдаемого процесса
B=$W.backup                             # каталог бэкапов демона
EXP=$W.expected                         # ожидаемые состояния по номеру семпла
PERIOD=200
mkdir -p "$EXP"

ctl() { ./bin/backupctl -o "$B" "$@"; }
samples() { ctl status | awk '/семплов/ {print $2}'; }
snapshot() {
    # ждём, пока демон сделает семпл и всё затихнет, и запоминаем состояние
    sleep $(echo "$PERIOD * 3 / 1000" | bc -l)
    local k; k=$(samples)
    rm -rf "${EXP:?}/$k"; mkdir -p "$EXP/$k"
    find "$W" -maxdepth 1 -name '*.txt' -exec cp {} "$EXP/$k/" \;
    echo "--- семпл $k сохранён"
}

printf 'one\ntwo\nthree\n' > "$W/a.txt"
printf 'hello\n' > "$W/b.txt"
head -c 4096 /dev/urandom > "$W/data.bin"   # бинарный, бэкапиться не должен

(cd "$W" && exec sleep 1000) &
TARGET=$!

echo "=== запуск демона"
./bin/backupd -d -t $PERIOD -o "$B" "$TARGET"
sleep 0.3
DPID=$(cat "$B/backupd.pid")
ps -o pid,ppid,sid,tty,cmd -p "$DPID"
ctl status
mkdir -p "$EXP/0"; cp "$W"/*.txt "$EXP/0/"

echo "=== правим a.txt"
printf 'one\nTWO\nthree\nfour\n' > "$W/a.txt"
snapshot

echo "=== создаём c.txt, удаляем b.txt, создаём бинарный new.bin"
printf 'new file\n' > "$W/c.txt"
rm "$W/b.txt"
head -c 1000 /dev/urandom > "$W/new.bin"
snapshot

echo "=== дописываем c.txt"
echo 'second line' >> "$W/c.txt"
snapshot

echo "=== команда diff"
ctl diff
echo "=== команда history 2"
ctl history 2

echo "=== восстановление каждого семпла и сверка"
fail=0
for dir in "$EXP"/*; do
    k=$(basename "$dir")
    ctl restore "$k" "$W.r$k"
    if diff -r "$dir" "$W.r$k" > /dev/null; then
        echo "семпл $k: OK"
    else
        echo "семпл $k: FAIL"; diff -r "$dir" "$W.r$k" || true; fail=1
    fi
done

echo "=== смена периода и pid"
ctl period 500
mkdir -p "$W/other"; echo 'x' > "$W/other/x.txt"
(cd "$W/other" && exec sleep 1000) &
TARGET2=$!
ctl pid "$TARGET2"
ctl status

echo "=== наблюдаемый процесс завершается"
kill "$TARGET2"; wait "$TARGET2" 2>/dev/null || true
sleep 0.7
ctl status

echo "=== лишние сигналы демону не страшны"
kill -HUP "$DPID"; kill -INT "$DPID"; kill -USR1 "$DPID"
sleep 0.2
ps -p "$DPID" > /dev/null && echo "демон жив"

echo "=== остановка"
ctl quit
sleep 0.3
if ps -p "$DPID" > /dev/null; then echo "демон не остановился"; fail=1; else echo "демон остановлен"; fi
ls "$B"

kill "$TARGET"; wait "$TARGET" 2>/dev/null || true
rm -rf "$W" "$W".*
exit $fail

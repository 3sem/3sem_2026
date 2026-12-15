#!/usr/bin/env bash
set -euo pipefail

src=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
clients=10
work=$(mktemp -d /tmp/task7.XXXXXXXX)
app="$work/build/task_7"
socket="$work/server.sock"
server=
pids=()

fail() {
    echo "[FAIL] $*" >&2
    exit 1
}

cleanup() {
    trap - EXIT INT TERM
    for pid in "${pids[@]}"; do
        kill "$pid" 2>/dev/null || true
    done
    if [[ -n $server ]]; then
        kill -KILL "$server" 2>/dev/null || true
    fi
    wait 2>/dev/null || true
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

echo "Сборка task_7"
cmake -S "$src" -B "$work/build" -DCMAKE_BUILD_TYPE=Debug \
    -DSOCKET_CONNECTION_PATH="$socket" >/dev/null
cmake --build "$work/build" --parallel >/dev/null

cd "$work"
echo "Hello, task_7!" > test.txt
touch empty
dd if=/dev/urandom of=big.bin bs=1M count=8 status=none
"$app" --mode server &
server=$!

workers=$(awk '$2 == "WORKER_COUNT" {print $3}' "$src/settings.h")
for ((i=0; i<100; ++i)); do
    kill -0 "$server" 2>/dev/null || fail "Сервер завершился при запуске"
    threads=(/proc/"$server"/task/*)
    if [[ -S $socket && ${#threads[@]} -eq $((workers + 1)) ]]; then
        break
    fi
    sleep 0.05
done
(( i < 100 )) || fail "Сервер или пул потоков не готов"
echo "[OK] Сервер PID $server, потоков ${#threads[@]} (1 + $workers)"
before=(/proc/"$server"/fd/*)

status=0
timeout 15s "$app" --mode client 2>client.err <<'COMMANDS' || status=$?
GET test.txt
GET missing.txt
GET empty
COMMANDS
[[ $status == 1 ]] && grep -Fxq 'ERR FILE_NOT_FOUND' client.err || {
    cat client.err >&2
    fail "Ожидалась ошибка FILE_NOT_FOUND"
}
cmp test.txt downloads/test.txt
cmp empty downloads/empty
echo "[OK] Текстовый файл, FILE_NOT_FOUND и пустой файл в одном соединении"

echo "Запуск $clients клиентов, каждый скачивает 8 МиБ"
for ((i=1; i<=clients; ++i)); do
    mkdir "client$i"
    (cd "client$i" && exec timeout 30s "$app" --mode client <<< 'GET big.bin') >/dev/null &
    pids+=("$!")
done
for i in "${!pids[@]}"; do
    wait "${pids[i]}" || fail "Клиент $((i+1)) завершился с ошибкой"
    unset 'pids[i]'
    cmp big.bin "client$((i+1))/downloads/big.bin"
done
echo "[OK] Все $clients копий побайтно совпадают с оригиналом"

for ((i=0; i<100; ++i)); do
    after=(/proc/"$server"/fd/*)
    [[ ${#after[@]} == ${#before[@]} ]] && break
    sleep 0.05
done
(( i < 100 )) || fail "Число дескрипторов изменилось с ${#before[@]} до ${#after[@]}"
echo "[OK] Дескрипторы сервера до и после теста — ${#before[@]} и ${#after[@]}"

kill -TERM "$server"
for ((i=0; i<100; ++i)); do
    kill -0 "$server" 2>/dev/null || break
    sleep 0.05
done
(( i < 100 )) || fail "Сервер не остановился за 5 секунд"
wait "$server" || fail "Сервер завершился с ошибкой"
server=
[[ ! -e $socket ]] || fail "Сервер не удалил сокет"
echo "[OK] Сервер остановлен, сокет удалён. Все проверки пройдены."

#!/bin/sh
# Linux: sh test.sh
set -eu

if [ "$(uname -s)" != Linux ]; then
    echo 'Для теста нужен Linux с /proc.' >&2
    exit 1
fi

source_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
tmp=$(mktemp -d)
helper=
monitor=
cleanup() {
    for pid in "$monitor" "$helper"; do
        if [ -n "$pid" ]; then
            kill "$pid" 2>/dev/null || :
            wait "$pid" 2>/dev/null || :
        fi
    done
    rm -rf -- "$tmp"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
cd "$tmp"

# Процесс держит отображение файла и выполняет один шаг на каждую строку.
cat > helper.c <<'C'
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

static int ready(const char *state)
{
    puts(state);
    fflush(stdout);
    return getchar() == EOF;
}

int main(void)
{
    const char *path = "tracked.bin";
    size_t size = (size_t)sysconf(_SC_PAGESIZE);
    if (ready("start"))
        return 1;

    int fd = open(path, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd < 0 || ftruncate(fd, (off_t)size) < 0)
        return 1;
    char *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED || ready("added"))
        return 1;

    data[0] = 'X';
    if (mprotect(data, size, PROT_READ) < 0 || ready("changed"))
        return 1;

    if (unlink(path) < 0 || munmap(data, size) < 0 || close(fd) < 0)
        return 1;
    return ready("deleted");
}
C

cc -std=c11 -O2 -Wall -Wextra "$source_dir/monitor.c" -o monitor
cc -std=c11 -O2 -Wall -Wextra helper.c -o helper

wait_for() {
    attempts=0
    until "$@"; do
        attempts=$((attempts + 1))
        if [ "$attempts" -ge 100 ]; then
            echo "Тайм-аут: $*" >&2
            exit 1
        fi
        sleep 0.05
    done
}

mkfifo steps
exec 3<>steps
./helper < steps > helper.log &
helper=$!
wait_for grep -qx start helper.log
./monitor -i "$helper" samples 60000 < /dev/null > monitor.log &
monitor=$!
wait_for grep -q '^Ready' monitor.log
wait_for test -f samples/000000000.diff

step() {
    printf '\n' >&3
    wait_for grep -qx "$1" helper.log
    # Команда pid сразу снимает семпл, поэтому тест не зависит от периода.
    printf 'pid %s\n' "$helper" > samples/control
    wait_for test -f "samples/$2.diff"
}
step added 000000001
step changed 000000002
step deleted 000000003
test ! -e tracked.bin

printf 'quit\n' > samples/control
wait "$monitor"
monitor=
printf '\n' >&3
wait "$helper"
helper=
exec 3>&-

for sample in 0 1 2 3; do
    ./monitor replay samples "$sample" > "restored.$sample"
done

# Восстановили оба состояния, в которых файл присутствовал в карте.
grep -Eq ' rw-s .* /.*tracked\.bin$' restored.1
grep -Eq ' r--s .* /.*tracked\.bin$' restored.2
if grep -q 'tracked\.bin' restored.0 restored.3; then
    echo 'Файл найден в карте до добавления или после удаления.' >&2
    exit 1
fi
echo 'Тест пройден: появление, изменение, удаление и восстановление карты.'

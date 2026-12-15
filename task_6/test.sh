#!/bin/sh
set -eu

src=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
tmp=$(mktemp -d)
archive="$tmp/archive"
mapped="$tmp/mapped.txt"
restored="$tmp/restored.maps"
target_pid=
monitor_pid=
reader_pid=

cleanup() {
    for pid in "$monitor_pid" "$target_pid" "$reader_pid"; do
        if [ -n "$pid" ]; then
            kill "$pid" 2>/dev/null || true
            wait "$pid" 2>/dev/null || true
        fi
    done
    rm -rf "$tmp"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

wait_for() {
    attempts=0
    until "$@"; do
        attempts=$((attempts + 1))
        [ "$attempts" -lt 200 ] || { echo "Timeout: $*" >&2; exit 1; }
        sleep 0.05
    done
}

gcc -std=c11 -Wall -Wextra -Werror "$src/monitor.c" "$src/commands.c" \
    "$src/samples.c" -o "$tmp/monitor"

cat > "$tmp/target.c" <<'C'
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc != 2) return 1;
    size_t n = (size_t)sysconf(_SC_PAGESIZE);
    char *mem = MAP_FAILED;
    int fd = -1;
    int cmd;

    puts("ready");
    fflush(stdout);
    while ((cmd = getchar()) != EOF) {
        if (cmd == 'c') {
            fd = open(argv[1], O_CREAT | O_EXCL | O_RDWR, 0600);
            if (fd < 0 || ftruncate(fd, (off_t)n) < 0) return 1;
            mem = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            if (mem == MAP_FAILED) return 1;
        } else if (cmd == 'm') {
            mem[0] = 'A';
            if (msync(mem, n, MS_SYNC) < 0 ||
                mprotect(mem, n, PROT_READ) < 0) return 1;
        } else if (cmd == 'd') {
            if (unlink(argv[1]) < 0) return 1;
        } else if (cmd == 'u') {
            if (munmap(mem, n) < 0 || close(fd) < 0) return 1;
        } else if (cmd == 'q') {
            return 0;
        }
    }
    return 1;
}
C
gcc -std=c11 -Wall -Wextra -Werror "$tmp/target.c" -o "$tmp/target"

mkfifo "$tmp/target.fifo" "$tmp/error.fifo"
exec 3<>"$tmp/target.fifo"
"$tmp/target" "$mapped" <"$tmp/target.fifo" >"$tmp/target.log" &
target_pid=$!
wait_for grep -q ready "$tmp/target.log"

cat "$tmp/error.fifo" >/dev/null &
reader_pid=$!
"$tmp/monitor" -i "$target_pid" "$archive" 0>"$tmp/error.fifo" >"$tmp/monitor.log" 2>&1 &
monitor_pid=$!
wait_for grep -q 'Monitor PID' "$tmp/monitor.log"
kill "$reader_pid"
wait "$reader_pid" 2>/dev/null || true
reader_pid=
wait_for grep -q 'stdin: POLLERR' "$tmp/monitor.log"
printf 'OK: POLLERR handled\n'

printf 'period 100\n' >"$archive/control.fifo"
cp "$archive/initial" "$restored"
if grep -Fq "$mapped" "$restored"; then exit 1; fi
number=0

apply_diff() {
    diff="$archive/$(printf '%06d' "$1").diff"
    if [ -s "$diff" ]; then
        patch --batch --silent --fuzz=0 "$2" "$restored" "$diff"
    fi
}

has_mapping() {
    grep -F "$mapped" "$restored" | grep -q " $1 "
}

no_mapping() {
    ! grep -Fq "$mapped" "$restored"
}

wait_version() {
    attempts=0
    while :; do
        next=$((number + 1))
        stamp="$archive/$(printf '%06d' "$next").time"
        if [ -s "$stamp" ]; then
            apply_diff "$next" --forward
            number=$next
            if "$@"; then return; fi
        else
            attempts=$((attempts + 1))
            [ "$attempts" -lt 200 ] || { echo "Timeout waiting for snapshot" >&2; exit 1; }
            sleep 0.05
        fi
    done
}

printf 'c\n' >&3
wait_version has_mapping rw-s
created=$number
cp "$restored" "$tmp/created.maps"
printf 'OK: file created and mapped\n'

printf 'm\n' >&3
wait_version has_mapping r--s
printf 'OK: file and mapping modified\n'

printf 'd\n' >&3
wait_version grep -Fq "$mapped (deleted)" "$restored"
printf 'OK: file deleted\n'

printf 'u\n' >&3
wait_version no_mapping
printf 'OK: mapping removed\n'

while [ "$number" -gt "$created" ]; do
    apply_diff "$number" --reverse
    number=$((number - 1))
done
cmp "$restored" "$tmp/created.maps"
printf 'OK: rollback to created version\n'

while [ "$number" -gt 0 ]; do
    apply_diff "$number" --reverse
    number=$((number - 1))
done
cmp "$restored" "$archive/initial"
printf 'OK: rollback to initial state\n'

printf 'history 1\n' >"$archive/control.fifo"
wait_for grep -q 'Sample ' "$tmp/monitor.log"
printf 'stop\n' >"$archive/control.fifo"
wait "$monitor_pid"
monitor_pid=
[ ! -e "$archive/control.fifo" ]
printf 'q\n' >&3
wait "$target_pid"
target_pid=
printf 'All tests passed\n'

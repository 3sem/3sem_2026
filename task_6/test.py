#!/usr/bin/env python3
# Run: python3 test.py (Linux, gcc and patch are required).
import ctypes
import mmap
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

SOURCE = Path(__file__).resolve().parent


def wait_for(check):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        if check():
            return
        time.sleep(0.02)
    raise RuntimeError("Timeout waiting for monitor")


def apply_diff(version, diff, reverse=False):
    if diff.stat().st_size:
        command = ["patch", "--batch", "--silent", "--fuzz=0"]
        command += ["--reverse" if reverse else "--forward"]
        subprocess.run(command + [str(version), str(diff)], check=True)


def main():
    with tempfile.TemporaryDirectory() as name:
        root = Path(name)
        monitor = root / "monitor"
        archive = root / "archive"
        source = root / "mapped.txt"
        version = root / "restored.maps"
        subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        *(str(SOURCE / f) for f in
                          ("monitor.c", "commands.c", "samples.c")),
                        "-o", str(monitor)], check=True)

        # A pipe with no readers produces POLLERR on its write end.
        # Give it to the monitor as stdin to test error handling.
        reader, writer = os.pipe()
        os.close(reader)
        log = root / "monitor.log"
        with log.open("w") as out:
            try:
                proc = subprocess.Popen([str(monitor), "-i", str(os.getpid()),
                                         str(archive)], stdin=writer,
                                        stdout=out, stderr=out)
            finally:
                os.close(writer)

        def send(command):
            fd = os.open(archive / "control.fifo", os.O_WRONLY | os.O_NONBLOCK)
            try:
                os.write(fd, (command + "\n").encode())
            finally:
                os.close(fd)

        try:
            wait_for(lambda: "stdin: POLLERR" in log.read_text())
            print("OK: POLLERR on stdin; control FIFO still works")
            send("period 100")
            shutil.copyfile(archive / "initial", version)
            initial = version.read_bytes()
            number = 0

            def mapping_lines():
                return [line for line in version.read_text().splitlines()
                        if str(source) in line]

            def wait_version(expected):
                nonlocal number

                def next_sample():
                    nonlocal number
                    stamp = archive / f"{number+1:06d}.time"
                    diff = archive / f"{number+1:06d}.diff"
                    if not stamp.exists() or not stamp.stat().st_size:
                        return False
                    apply_diff(version, diff)
                    number += 1
                    return expected(mapping_lines())

                wait_for(next_sample)
                return number, version.read_bytes()

            assert not mapping_lines()
            with source.open("w+b") as file:
                file.truncate(mmap.PAGESIZE)
                with mmap.mmap(file.fileno(), mmap.PAGESIZE,
                               flags=mmap.MAP_SHARED,
                               prot=mmap.PROT_READ | mmap.PROT_WRITE) as mem:
                    created, created_version = wait_version(
                        lambda lines: any(line.split()[1] == "rw-s" for line in lines))
                    print("OK: file created and mapped")

                    mem[:5] = b"hello"
                    mem.flush()
                    address = ctypes.addressof(ctypes.c_char.from_buffer(mem))
                    libc = ctypes.CDLL(None, use_errno=True)
                    libc.mprotect.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int]
                    if libc.mprotect(address, mmap.PAGESIZE, mmap.PROT_READ):
                        raise OSError(ctypes.get_errno(), "mprotect")
                    wait_version(lambda lines: any(line.split()[1] == "r--s"
                                                   for line in lines))
                    print("OK: file and mapping modified")

                    source.unlink()
                    wait_version(lambda lines: any(line.endswith(" (deleted)")
                                                   for line in lines))
                    print("OK: mapped file deleted")
                removed, _ = wait_version(lambda lines: not lines)
                print("OK: mapping removed")

            # Undo each diff after creation, then check every byte of that version.
            for n in range(removed, created, -1):
                apply_diff(version, archive / f"{n:06d}.diff", reverse=True)
            assert version.read_bytes() == created_version
            print("OK: exact rollback to the version with the file mapped")

            for n in range(created, 0, -1):
                apply_diff(version, archive / f"{n:06d}.diff", reverse=True)
            assert version.read_bytes() == initial
            print("OK: exact rollback to initial state")
            send("history 1")
            wait_for(lambda: "Sample " in log.read_text())
            send("stop")
            assert proc.wait(timeout=5) == 0
            assert not (archive / "control.fifo").exists()
            print("All tests passed")
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=5)


if __name__ == "__main__":
    main()

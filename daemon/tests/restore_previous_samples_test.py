import subprocess
import sys
import tempfile
import time
from pathlib import Path


def run_command(daemon, *arguments):
    result = subprocess.run(
        [str(daemon), *map(str, arguments)], capture_output=True, text=True, timeout=5
    )
    if result.returncode != 0:
        raise AssertionError(f"{arguments!r} exited with {result.returncode}: {result.stderr}")


def wait_until(monitor, predicate, description):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        if monitor.poll() is not None:
            raise AssertionError(f"Monitor exited with {monitor.returncode} while waiting for {description}")
        if predicate():
            return
        time.sleep(0.02)
    raise AssertionError(f"Timed out waiting for {description}")


def read_index(index):
    if not index.exists():
        return {}
    return dict(line.split(" ", 1) for line in index.read_text().splitlines())


def capture_next_sample(daemon, monitor, history, expected_number):
    run_command(daemon, "--control", history, "period", 750)
    index = history / "index"
    wait_until(
        monitor,
        lambda: int(read_index(index).get("last_sample", 0)) >= expected_number,
        f"sample {expected_number}",
    )
    run_command(daemon, "--control", history, "period", 60000)

    last_number = int(read_index(index)["last_sample"])
    if last_number != expected_number:
        raise AssertionError(f"Expected sample {expected_number}, got {last_number}")


def stop_process(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=5)
    return process.returncode


def restore_state(daemon, history, index, number, output):
    samples = [
        history / f"sample-{sample_number}"
        for sample_number in range(int(index["first_sample"]), number + 1)
    ]
    run_command(daemon, "--restore", history / index["base"], output, *samples)


def test_restore_previous_samples(daemon, working_directory):
    watched = working_directory / "watched"
    watched.mkdir()
    history = working_directory / "history"
    monitor_log = working_directory / "monitor.log"
    name = "notes.txt"
    source = watched / name
    original = b"first version\n"
    edited = b"first version\nwith a second line\n"

    target = subprocess.Popen(
        [sys.executable, "-c", "import sys; sys.stdin.buffer.read()"],
        cwd=watched,
        stdin=subprocess.PIPE,
    )
    monitor = None
    try:
        with monitor_log.open("wb") as error_log:
            monitor = subprocess.Popen(
                [str(daemon), "-i", str(target.pid), str(history), "60000"],
                stdout=subprocess.DEVNULL,
                stderr=error_log,
            )
        wait_until(monitor, lambda: (history / "control.fifo").is_fifo(), "the control FIFO")

        source.write_bytes(original)
        capture_next_sample(daemon, monitor, history, 1)
        source.write_bytes(edited)
        capture_next_sample(daemon, monitor, history, 2)
        source.unlink()
        capture_next_sample(daemon, monitor, history, 3)

        if stop_process(monitor) != 0:
            raise AssertionError(f"Monitor exited with {monitor.returncode}")

        index = read_index(history / "index")
        last_number = int(index["last_sample"])
        newest = working_directory / "restore-after-delete"
        restore_state(daemon, history, index, last_number, newest)
        if (newest / name).exists():
            raise AssertionError("The newest sample still contains the deleted file")

        for samples_back, expected in ((1, edited), (2, original)):
            output = working_directory / f"restore-{samples_back}-back"
            restore_state(daemon, history, index, last_number - samples_back, output)
            restored = output / name
            if not restored.is_file() or restored.read_bytes() != expected:
                raise AssertionError(f"Restoring {samples_back} samples back did not recover the expected bytes")
    except Exception:
        if monitor_log.exists():
            log = monitor_log.read_text(errors="replace").strip()
            if log:
                print(log, file=sys.stderr)
        raise
    finally:
        if monitor is not None:
            stop_process(monitor)
        stop_process(target)
        target.stdin.close()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="daemon-restore-test-") as directory:
        test_restore_previous_samples(Path(sys.argv[1]).resolve(), Path(directory))

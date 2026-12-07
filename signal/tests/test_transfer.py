import select
import subprocess
import sys
import tempfile
from pathlib import Path


def check_transfer(sender, receiver, directory, name, data):
    input_path = directory / f"{name}.in"
    output_path = directory / f"{name}.out"
    input_path.write_bytes(data)

    with subprocess.Popen(
        [receiver, output_path],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    ) as process:
        try:
            if not select.select([process.stdout], [], [], 5)[0]:
                raise RuntimeError(f"{name}: receiver did not publish its PID")
            if process.stdout.readline().strip() != f"Receiver PID: {process.pid}":
                _, error = process.communicate(timeout=5)
                raise RuntimeError(f"{name}: receiver startup failed: {error.strip()}")

            result = subprocess.run(
                [sender, str(process.pid), input_path],
                capture_output=True,
                text=True,
                timeout=10,
            )
            if result.returncode != 0:
                raise RuntimeError(f"{name}: sender failed: {result.stderr.strip()}")

            _, error = process.communicate(timeout=5)
            if process.returncode != 0:
                raise RuntimeError(f"{name}: receiver failed: {error.strip()}")
        finally:
            if process.poll() is None:
                process.kill()

    actual = output_path.read_bytes()
    if actual != data:
        raise AssertionError(
            f"{name}: file contents differ "
            f"(expected {len(data)} bytes, received {len(actual)})"
        )


def main():
    sender, receiver = sys.argv[1:]
    cases = {
        "empty": b"",
        "binary": bytes(range(256)),
        "partial-last-block": b"\x01\x02\x03\x04\x00",
    }

    with tempfile.TemporaryDirectory(prefix="signal-transfer-") as directory:
        for name, data in cases.items():
            check_transfer(sender, receiver, Path(directory), name, data)


if __name__ == "__main__":
    main()

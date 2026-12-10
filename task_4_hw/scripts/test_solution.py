"""Integration checks using real processes, pthreads and POSIX shared memory."""

import argparse
import concurrent.futures
import math
import shutil
import subprocess
import tempfile
from pathlib import Path

from support import DEFAULT_SEED, ROOT, runCalculation, writeJson


def referenceHits(points, seed):
    # Independent scalar implementation, including explicit 64-bit wraparound.
    mask = (1 << 64) - 1
    state = seed
    hits = 0
    for _ in range(points):
        coordinates = []
        for _ in range(2):
            state = (state + 0x9E3779B97F4A7C15) & mask
            value = ((state ^ (state >> 30)) * 0xBF58476D1CE4E5B9) & mask
            value = ((value ^ (value >> 27)) * 0x94D049BB133111EB) & mask
            coordinates.append(((value ^ (value >> 31)) >> 11) / 2**53)
        x, y = coordinates
        hits += y < x * x
    return hits


def expectFailure(arguments):
    completed = subprocess.run(arguments, capture_output=True, text=True, timeout=20)
    assert completed.returncode != 0, arguments
    assert completed.stderr, arguments
    assert not completed.stdout, arguments


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    checks = []
    for seed in (0, 1, DEFAULT_SEED, 2**64 - 1):
        for points, thread_counts in ((1, (1,)), (17, (1, 3, 17)), (1003, (1, 7, 64))):
            expected = referenceHits(points, seed)
            for threads in thread_counts:
                result = runCalculation(points, threads, seed)
                assert result["hits"] == expected, result
                assert result["estimate"] == expected / points, result
                checks.append(f"reference: N={points}, n={threads}, seed={seed}")

    baseline = runCalculation(1_000_003, 1)
    for threads in (3, 10, 64, 256):
        result = runCalculation(1_000_003, threads)
        assert result["hits"] == baseline["hits"], result
        checks.append(f"identical points across partitions: n={threads}")
    sigma = math.sqrt((1 / 3) * (2 / 3) / baseline["points"])
    assert baseline["absolute_error"] < 6 * sigma, baseline
    checks.append("analytic integral: error < 6 sigma for fixed seed")

    for points, threads in ((17, 15), (16384, 1), (16385, 19), (1_000_003, 15)):
        result = runCalculation(points, threads, seed=17, dynamic=True)
        assert result["hits"] == referenceHits(points, 17), result
        checks.append(f"dynamic blocks match reference: N={points}, n={threads}")

    invalid_cases = [[], ["0", "1"], ["10", "0"], ["10", "11"], ["9000", "8193"],
                     ["-1", "1"], ["1x", "1"], ["1", "+1"], [" 1", "1"],
                     [str(2**64), "1"], [str(2**63), "1"], ["1", "1", "-1"],
                     ["1", "1", str(2**64)], ["1", "1", "0", "extra"]]
    for arguments in invalid_cases:
        expectFailure([str(ROOT / "program_b"), *arguments])
        checks.append(f"invalid arguments rejected: {arguments}")
    for arguments in ([], ["-1"], ["2147483648"], ["9999"]):
        expectFailure([str(ROOT / "program_a"), *arguments])
        checks.append(f"invalid producer descriptor rejected: {arguments}")

    with tempfile.TemporaryDirectory(prefix="mc4 missing producer ") as directory:
        copy_path = Path(directory) / "program_b"
        shutil.copy2(ROOT / "program_b", copy_path)
        expectFailure([str(copy_path), "100", "2"])
        checks.append("failed exec: no partial result accepted")

    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as executor:
        futures = [executor.submit(runCalculation, 100_003, 7, seed) for seed in range(4)]
        for seed, future in enumerate(futures):
            result = future.result()
            assert result["hits"] == referenceHits(100_003, seed), result
    checks.append("four simultaneous independent IPC sessions")
    report = {"status": "passed", "count": len(checks), "checks": checks}
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        writeJson(args.report, report)
    print(f"PASS: {len(checks)} checks")


if __name__ == "__main__":
    main()

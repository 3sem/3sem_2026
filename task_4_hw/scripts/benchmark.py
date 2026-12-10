"""Measure thread scaling; retain raw observations, metadata and plots."""

import argparse
import csv
import datetime
import math
import os
import platform
import random
import statistics
import subprocess
import tempfile
from pathlib import Path

from support import DEFAULT_SEED, ROOT, runCalculation, writeJson


def commandOutput(arguments):
    return subprocess.check_output(arguments, text=True).strip()


def machineInfo(physical_override):
    info = {"platform": platform.platform(), "machine": platform.machine(),
            "logical_cpus": os.cpu_count(), "python": platform.python_version()}
    if platform.system() == "Darwin":
        keys = ("hw.physicalcpu", "hw.logicalcpu", "machdep.cpu.brand_string",
                "hw.perflevel0.physicalcpu", "hw.perflevel1.physicalcpu", "hw.memsize")
        values = {}
        for key in keys:
            try:
                values[key] = commandOutput(["sysctl", "-n", key])
            except subprocess.CalledProcessError:
                values[key] = None
        info["sysctl"] = values
        info["physical_cores"] = int(values["hw.physicalcpu"]) if values["hw.physicalcpu"] else None
    elif platform.system() == "Linux":
        allowed = os.sched_getaffinity(0)
        cores = set()
        for block in Path("/proc/cpuinfo").read_text().split("\n\n"):
            fields = dict(line.split(":", 1) for line in block.splitlines() if ":" in line)
            fields = {key.strip(): value.strip() for key, value in fields.items()}
            if int(fields.get("processor", -1)) in allowed:
                if "physical id" in fields and "core id" in fields:
                    cores.add((fields["physical id"], fields["core id"]))
        info["allowed_logical_cpus"] = sorted(allowed)
        info["physical_cores"] = len(cores) or None
    if physical_override is not None:
        info["physical_cores"] = physical_override
        info["physical_cores_source"] = "command-line override"
    if not info.get("physical_cores"):
        raise RuntimeError("Cannot determine physical cores; supply --physical-cores")
    return info


def medianInterval(values):
    """Two-sided 95% sign-test interval for the median of independent timings."""
    ordered = sorted(values)
    count = len(ordered)
    # Each tail may contain at most 1/40 of the Binomial(count, 1/2) outcomes.
    tail_limit = (2**count) // 40
    tail = 0
    for rank in range(count):
        tail += math.comb(count, rank)
        if tail > tail_limit:
            break
    if rank == 0:
        return None
    return [ordered[rank - 1], ordered[-rank]]


def summarizeRows(rows, thread_counts):
    summary = []
    baseline = {metric: statistics.median(row[metric] for row in rows if row["threads"] == 1)
                for metric in ("worker_seconds", "total_seconds")}
    for threads in thread_counts:
        samples = [row for row in rows if row["threads"] == threads]
        entry = {"threads": threads, "repeats": len(samples)}
        for metric in baseline:
            values = [row[metric] for row in samples]
            median = statistics.median(values)
            entry[metric] = {"median": median, "min": min(values), "max": max(values),
                             "median_ci95": medianInterval(values),
                             "speedup": baseline[metric] / median,
                             "efficiency": baseline[metric] / median / threads}
        summary.append(entry)
    return summary


def drawPlots(summary, physical_cores, output_dir):
    with tempfile.TemporaryDirectory(prefix="mc4-matplotlib-") as cache_dir:
        os.environ.setdefault("MPLCONFIGDIR", cache_dir)
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt

        threads = [row["threads"] for row in summary]
        detail_rows = [row for row in summary if 2 <= row["threads"] <= 32]
        show_detail = len(detail_rows) > 1 and max(threads) > 32
        columns = 3 if show_detail else 2
        figure, axes = plt.subplots(1, columns, figsize=(5 * columns, 4.6), layout="constrained")
        time_panels = [(axes[0], summary)]
        if show_detail:
            time_panels.append((axes[1], detail_rows))
            axes[1].set_title("Elapsed time at 2–32 threads")
        for metric, label in (("worker_seconds", "Threads: creation + work + join"),
                              ("total_seconds", "A + B: launch + work + collection")):
            for axis, samples in time_panels:
                times = [row[metric] for row in samples]
                medians = [sample["median"] * 1000 for sample in times]
                intervals = [sample["median_ci95"] or (math.nan, math.nan) for sample in times]
                errors = [[median - low * 1000 for median, (low, _) in zip(medians, intervals)],
                          [high * 1000 - median for median, (_, high) in zip(medians, intervals)]]
                axis.errorbar([row["threads"] for row in samples], medians, yerr=errors,
                              marker=".", capsize=2, label=label)
            axes[-1].plot(threads, [row[metric]["speedup"] for row in summary],
                          marker=".", label=label)
        axes[-1].axhline(1, color="gray", linestyle="--", label="One-thread baseline")
        for axis in axes:
            if axis in (axes[0], axes[-1]):
                axis.set_xscale("log", base=2)
            axis.set_xlabel("Number of worker threads")
            axis.set_ylim(bottom=0)
            if axis in (axes[0], axes[-1]) or 2 <= physical_cores <= 32:
                axis.axvline(physical_cores, color="gray", linestyle=":", label="Physical cores")
            axis.grid(alpha=0.25)
            axis.legend(fontsize=7)
        for axis, _ in time_panels:
            axis.set_ylabel("Elapsed time, ms (median and 95% CI)")
        axes[-1].set_ylabel("Speedup T(1) / T(n)")
        for suffix in ("png", "pdf"):
            figure.savefig(output_dir / f"scaling.{suffix}", dpi=170)
        plt.close(figure)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--points", type=int, default=20_000_000)
    parser.add_argument("--threads", type=int, nargs="+")
    parser.add_argument("--physical-cores", type=int)
    parser.add_argument("--repeats", type=int, default=51)
    parser.add_argument("--warmups", type=int, default=1)
    parser.add_argument("--seed", type=int, default=DEFAULT_SEED)
    parser.add_argument("--order-seed", type=int, default=DEFAULT_SEED)
    parser.add_argument("--dynamic", action="store_true", help="assign work in blocks")
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    if not 1 <= args.points <= (2**64 - 1) // 2 or args.repeats < 1 or args.warmups < 0:
        parser.error("points/repeats must be positive; warmups must be nonnegative")
    if not 0 <= args.seed < 2**64 or (args.physical_cores is not None and args.physical_cores < 1):
        parser.error("invalid seed or physical core count")
    info = machineInfo(args.physical_cores)
    physical_cores = info["physical_cores"]
    default_threads = [*range(1, 33), 64, 128, 256, 512,
                       1024, 2048, 3072, 4096, 6144, 8192]
    thread_counts = sorted(set(args.threads or default_threads) | {1, physical_cores})
    if any(not 1 <= threads <= min(args.points, 8192) for threads in thread_counts):
        parser.error("thread counts must lie in 1..min(N, 8192)")
    default_dir = ROOT / "results"
    if args.dynamic:
        default_dir /= "dynamic"
    output_dir = (args.output_dir or default_dir).resolve()
    output_dir.mkdir(parents=True, exist_ok=True)
    info.update({"date": datetime.datetime.now().astimezone().isoformat(),
                 "points": args.points, "threads": thread_counts, "seed": args.seed,
                 "order_seed": args.order_seed, "repeats": args.repeats,
                 "warmups": args.warmups, "scheduling": "dynamic" if args.dynamic else "static",
                 "compiler": commandOutput([os.environ.get("CC", "cc"), "--version"]),
                 "build_recipe": commandOutput(["make", "-n", "-B", "-C", str(ROOT)]),
                 "timing": "CLOCK_MONOTONIC; worker=create through joins; total=fork through collection",
                 "storage": "independent per-thread slots; local counters; no per-point locks"})
    writeJson(output_dir / "metadata.json", info)
    reference_hits = None
    warmup_rows = []
    rows = []
    order = random.Random(args.order_seed)
    with (output_dir / "measurements.csv").open("w", newline="", encoding="utf-8") as file:
        writer = None
        for round_index in range(-args.warmups, args.repeats):
            round_threads = thread_counts.copy()
            order.shuffle(round_threads)
            for threads in round_threads:
                result = runCalculation(args.points, threads, args.seed, dynamic=args.dynamic)
                if reference_hits is None:
                    reference_hits = result["hits"]
                if result["hits"] != reference_hits:
                    raise RuntimeError(f"Thread-dependent result: {result}")
                result = {"round": round_index + 1, **result}
                if round_index < 0:
                    warmup_rows.append(result)
                else:
                    if writer is None:
                        writer = csv.DictWriter(file, fieldnames=list(result))
                        writer.writeheader()
                    writer.writerow(result)
                    file.flush()
                    rows.append(result)
            print(f"{'Warmup' if round_index < 0 else 'Round'} {round_index + 1}: done", flush=True)
    writeJson(output_dir / "warmups.json", warmup_rows)
    summary = summarizeRows(rows, thread_counts)
    writeJson(output_dir / "summary.json", summary)
    drawPlots(summary, physical_cores, output_dir)
    for row in summary:
        timing = row["worker_seconds"]
        print(f"n={row['threads']:4}: {timing['median']:.6f} s, speedup={timing['speedup']:.3f}")
    print(f"Saved to {output_dir}")


if __name__ == "__main__":
    main()

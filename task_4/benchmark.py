import argparse
import csv
import math
import random
import subprocess
from collections import defaultdict
from decimal import Decimal, InvalidOperation
from pathlib import Path
from statistics import median, quantiles

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt


def pointCount(value):
    try:
        count = Decimal(value)
        if count.is_finite() and 1 <= count <= 2**63 - 1 and count == int(count):
            return int(count)
    except InvalidOperation:
        pass
    raise argparse.ArgumentTypeError("ожидается положительное целое число точек")


def threadCounts(limit):
    counts = set(range(1, min(limit, 20) + 1))
    counts.update(n for n in (24, 32, 64, 128, 256, 400, 512) if n < limit)
    return sorted(counts | {limit})


def measure(args, csv_path):
    counts = threadCounts(args.max_threads)
    rng = random.Random(42)
    program = str(Path(args.bin).resolve())

    with csv_path.open("w", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["dots", "threads"] + [f"t{i + 1}_s" for i in range(args.repeats)])

        for dots in args.dots:
            runs = {n: [] for n in counts}
            for repeat in range(1, args.repeats + 1):
                for n in rng.sample(counts, len(counts)):
                    result = subprocess.run(
                        [program, str(n), str(dots)],
                        capture_output=True,
                        text=True,
                        check=True,
                    )
                    seconds = float(result.stdout.strip())
                    if not math.isfinite(seconds) or seconds <= 0:
                        raise ValueError(f"Некорректное время: {seconds}")
                    runs[n].append(seconds)

                print(f"{dots} точек: серия {repeat}/{args.repeats}", flush=True)

            for n in counts:
                writer.writerow([dots, n, *runs[n]])


def drawPlot(csv_path, out):
    series = defaultdict(dict)
    with csv_path.open(newline="") as stream:
        reader = csv.reader(stream)
        next(reader)
        for dots, n, *times in reader:
            series[int(dots)][int(n)] = list(map(float, times))

    fig, (zoom, full) = plt.subplots(1, 2, figsize=(11, 4.7), layout="constrained")

    for dots, runs in series.items():
        counts = sorted(runs)
        baseline = median(runs[1])
        near = [n for n in counts if n <= 20]
        label = f"{dots:,} точек".replace(",", " ")

        for ax, ns, speedup in ((zoom, near, True), (full, counts, False)):
            samples = [[baseline / t if speedup else t for t in runs[n]] for n in ns]
            centers = [
                baseline / median(runs[n]) if speedup else median(runs[n])
                for n in ns
            ]
            bounds = [
                quantiles(s, method="inclusive")[::2] if len(s) > 1 else (s[0], s[0])
                for s in samples
            ]
            low, high = zip(*bounds)
            ax.fill_between(ns, low, high, alpha=0.2)
            ax.plot(ns, centers, "o-", ms=4, label=label)

    zoom.set(title="Ускорение при малом числе потоков", ylabel="Ускорение T₁ / Tₙ, раз")
    limit = min(20, max(max(runs) for runs in series.values()))
    zoom.set_xticks([1] + list(range(2, limit + 1, 2)))

    full.set(title="Время во всём диапазоне", ylabel="Время расчёта, с", xscale="log")
    ticks = sorted({
        n for runs in series.values() for n in runs
        if n & (n - 1) == 0 or n == max(runs)
    })
    full.set_xticks(ticks, labels=[str(n) for n in ticks])

    for ax in (zoom, full):
        ax.set(xlabel="Число потоков", ylim=(0, None))
        ax.grid(alpha=0.25)

    full.legend()
    fig.suptitle("Монте-Карло · линия — медиана, полоса — средние 50 % замеров")
    fig.savefig(out, dpi=150)
    plt.close(fig)


def main():
    parser = argparse.ArgumentParser(description="Масштабирование расчёта Монте-Карло")
    parser.add_argument("--bin", default="./threads")
    parser.add_argument("--dots", type=pointCount, nargs="+", default=[100_000_000])
    parser.add_argument("--repeats", type=int, default=7)
    parser.add_argument("--max-threads", type=int, default=400)
    parser.add_argument("--out", type=Path, default=Path("threads_plot.png"))
    parser.add_argument("--from-csv", type=Path, help="построить график по готовым замерам")
    args = parser.parse_args()

    args.out.parent.mkdir(parents=True, exist_ok=True)
    csv_path = args.from_csv
    if csv_path is None:
        if not 1 <= args.max_threads <= min(1024, min(args.dots)) or args.repeats < 1:
            parser.error("проверьте число потоков, точек и повторов")
        csv_path = args.out.with_suffix(".csv")
        measure(args, csv_path)

    drawPlot(csv_path, args.out)


if __name__ == "__main__":
    main()
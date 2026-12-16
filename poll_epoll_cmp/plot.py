import csv
import statistics
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

root = Path(__file__).resolve().parent
groups = {}
with (root / "results.csv").open() as source:
    for row in csv.DictReader(source):
        key = row["mode"], int(row["count"]), int(row["ready_count"])
        groups.setdefault(key, []).append(float(row["ns_per_iteration"]) / 1000)

stats = {}
with (root / "summary.csv").open("w") as output:
    writer = csv.writer(output)
    writer.writerow(["mode", "count", "ready_count", "median_us", "min_us", "max_us"])
    for key, values in groups.items():
        median = statistics.median(values)
        low, high = min(values), max(values)
        stats[key] = median, median - low, high - median
        writer.writerow([*key, f"{median:.6f}", f"{low:.6f}", f"{high:.6f}"])


def plot(points, xlabel, title, filename):
    fig, ax = plt.subplots(figsize=(8, 5), layout="constrained")
    for mode in ("poll", "epoll"):
        counts = sorted(count for name, count in points if name == mode)
        medians, lower, upper = zip(*(points[mode, count] for count in counts))
        ax.errorbar(counts, medians, yerr=[lower, upper], marker="o", capsize=3, label=mode)

    ax.set(xlabel=xlabel, ylabel="Время итерации, мкс", title=title,
           xscale="log", yscale="log")
    ax.grid(alpha=0.25)
    ax.legend()
    fig.savefig(root / filename, dpi=180)
    plt.close(fig)


plot({(mode, count): value for (mode, count, ready), value in stats.items() if ready == 1},
     "Число наблюдаемых дескрипторов", "Один готовый дескриптор", "comparison.png")
plot({(mode, ready): value for (mode, count, ready), value in stats.items() if count == 10000},
     "Число готовых дескрипторов", "10 000 наблюдаемых дескрипторов", "ready_comparison.png")

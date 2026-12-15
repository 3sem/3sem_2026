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
        key = row["mode"], int(row["count"])
        groups.setdefault(key, []).append(float(row["ns_per_iteration"]) / 1000)

fig, ax = plt.subplots(figsize=(8, 5), layout="constrained")
with (root / "summary.csv").open("w") as output:
    writer = csv.writer(output)
    writer.writerow(["mode", "count", "median_us", "min_us", "max_us"])
    for mode in ("poll", "epoll"):
        counts = sorted(count for name, count in groups if name == mode)
        medians, lower, upper = [], [], []
        for count in counts:
            values = groups[mode, count]
            median = statistics.median(values)
            medians.append(median)
            lower.append(median - min(values))
            upper.append(max(values) - median)
            writer.writerow([mode, count, f"{median:.6f}",
                             f"{min(values):.6f}", f"{max(values):.6f}"])
        ax.errorbar(counts, medians, yerr=[lower, upper], marker="o", capsize=3, label=mode)

ax.set(xlabel="Число наблюдаемых дескрипторов", ylabel="Время итерации, мкс",
       title="poll и epoll: один готовый дескриптор")
ax.set_xscale("log")
ax.set_yscale("log")
ax.grid(alpha=0.25)
ax.legend()
fig.savefig(root / "comparison.png", dpi=180)
fig.savefig(root / "comparison.svg")

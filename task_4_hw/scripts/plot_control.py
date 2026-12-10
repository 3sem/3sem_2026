"""Compare the two scheduling modes in the interleaved control experiment."""

import json
import os
import statistics
import tempfile
from collections import defaultdict

from benchmark import medianInterval
from support import ROOT


def main():
    results_dir = ROOT / "results"
    timings = defaultdict(list)
    with (results_dir / "control.jsonl").open(encoding="utf-8") as file:
        for line in file:
            row = json.loads(line)
            timings[row["mode"], row["n"]].append(row["t"])

    with tempfile.TemporaryDirectory(prefix="mc4-plot-") as cache_dir:
        os.environ.setdefault("MPLCONFIGDIR", cache_dir)
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt

        figure, axis = plt.subplots(figsize=(8, 3.8), layout="constrained")
        for mode, label, color, marker in (
            ("original", "Один участок на поток", "#28599a", "o"),
            ("dynamic", "Порции по 16 384 точки", "#b2521d", "s"),
        ):
            for group in ((14, 15, 16), (18, 19, 20)):
                samples = [timings[mode, n] for n in group]
                medians = [statistics.median(values) for values in samples]
                bounds = [medianInterval(values) for values in samples]
                errors = [[value - low for value, (low, _) in zip(medians, bounds)],
                          [high - value for value, (_, high) in zip(medians, bounds)]]
                axis.errorbar(group, medians, yerr=errors, marker=marker, capsize=4,
                              color=color, label=label if group[0] == 14 else None)
        axis.set(xlabel="Число потоков", ylabel="Время работы потоков, мс",
                 xticks=[14, 15, 16, 18, 19, 20])
        axis.grid(axis="y", alpha=0.25)
        axis.legend()
        figure.savefig(results_dir / "control.png", dpi=170)
        plt.close(figure)


if __name__ == "__main__":
    main()

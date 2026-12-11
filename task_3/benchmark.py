import ctypes
import hashlib
import os
import random
import subprocess
import tempfile
from collections import defaultdict
from pathlib import Path
from statistics import median

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt


SIZES = {8192: "8 КиБ", 65536: "64 КиБ", 1048576: "1 МиБ"}
MODES = {"fifo": "FIFO", "mq": "SysV MQ", "shm": "SysV SHM"}


def fileDigest(path):
    digest = hashlib.md5()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.digest()


def drawPlot(samples, out):
    fig, axes = plt.subplots(
        1, 3, sharey=True, figsize=(9.4, 4.2), layout="constrained"
    )
    colors = ["#256486", "#b46525", "#32765c"]

    for ax, (size, label) in zip(axes, SIZES.items()):
        values = [1000 * median(samples[size, mode]) for mode in MODES]
        bars = ax.bar(MODES.values(), values, color=colors, width=0.65)
        labels = [f"{value:.1f}".replace(".", ",") for value in values]
        ax.bar_label(bars, labels=labels, padding=4)
        ax.set_title(label)
        ax.set_axisbelow(True)
        ax.grid(axis="y", alpha=0.22)
        ax.spines[["top", "right"]].set_visible(False)

    axes[0].set_ylabel("Время передачи, мс")
    axes[0].set_ylim(0, axes[0].get_ylim()[1] * 1.12)
    fig.suptitle("Передача файла 100 МиБ · медиана пяти запусков")
    fig.savefig(out, dpi=160)
    plt.close(fig)


def main():
    directory = Path(__file__).resolve().parent
    binary = Path("ipc_bench").resolve()
    if not binary.is_file():
        binary = directory / "build" / "ipc_bench"

    required = max(SIZES) + ctypes.sizeof(ctypes.c_size_t)
    for name in ("msgmax", "msgmnb"):
        limit = int(Path("/proc/sys/kernel", name).read_text())
        if limit < required:
            raise SystemExit(f"Для SysV MQ требуется kernel.{name} >= {required} байт")

    samples = defaultdict(list)
    configs = [(size, mode) for size in SIZES for mode in MODES]
    rng = random.Random(44)

    with tempfile.TemporaryDirectory() as work_dir:
        source = Path(work_dir) / "input"
        target = Path(work_dir) / "output"
        with source.open("wb") as stream:
            for _ in range(100):
                stream.write(os.urandom(1024 * 1024))
        expected = fileDigest(source)

        for _ in range(5):
            for size, mode in rng.sample(configs, len(configs)):
                target.unlink(missing_ok=True)
                result = subprocess.run(
                    [binary, mode, source, target, str(size)],
                    capture_output=True,
                    text=True,
                    check=True,
                )
                if fileDigest(target) != expected:
                    raise RuntimeError(f"Ошибка MD5: {mode}, блок {size} байт")
                samples[size, mode].append(float(result.stdout))

    drawPlot(samples, directory / "ipc_benchmark.png")


if __name__ == "__main__":
    main()
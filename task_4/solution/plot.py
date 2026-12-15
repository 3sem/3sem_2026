#!/usr/bin/env python3
"""Сводка по runs.csv и два графика: время и ускорение от числа потоков."""

import csv
import math
import sys
from collections import defaultdict
from pathlib import Path

COLORS = ("#d1495b", "#00798c", "#edae49")
PHYS_CORES = 16


def median(xs):
    xs = sorted(xs)
    n = len(xs)
    return xs[n // 2] if n % 2 else 0.5 * (xs[n // 2 - 1] + xs[n // 2])


def load(path):
    runs = defaultdict(list)
    with open(path, newline="") as fh:
        for row in csv.DictReader(fh):
            runs[(int(row["points"]), int(row["threads"]))].append(float(row["seconds"]))
    series = defaultdict(dict)
    for (points, threads), xs in runs.items():
        series[points][threads] = median(xs)
    return series


def write_summary(series, path):
    with open(path, "w", newline="") as fh:
        w = csv.writer(fh)
        w.writerow(("points", "threads", "median_seconds", "speedup"))
        for points in sorted(series, reverse=True):
            s = series[points]
            for n in sorted(s):
                w.writerow((points, n, f"{s[n]:.6f}", f"{s[1] / s[n]:.3f}"))


def svg_chart(path, title, ylabel, lines, log_y):
    """lines: [(подпись, [(x, y), ...]), ...]; ось X всегда логарифмическая (log2)."""
    width, height = 820, 500
    left, right, top, bottom = 80, 30, 60, 70
    pw, ph = width - left - right, height - top - bottom

    xs = [x for _, pts in lines for x, _ in pts]
    ys = [y for _, pts in lines for _, y in pts]
    x0, x1 = math.log2(min(xs)), math.log2(max(xs))
    if log_y:
        y0, y1 = math.floor(math.log10(min(ys))), math.ceil(math.log10(max(ys)))
    else:
        y0, y1 = 0.0, max(ys) * 1.15

    def px(x):
        return left + (math.log2(x) - x0) / (x1 - x0) * pw

    def py(y):
        v = math.log10(y) if log_y else y
        return top + ph - (v - y0) / (y1 - y0) * ph

    out = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
        f'viewBox="0 0 {width} {height}" font-family="sans-serif">',
        '<rect width="100%" height="100%" fill="#fff"/>',
        f'<text x="{width / 2}" y="30" text-anchor="middle" font-size="18">{title}</text>',
    ]

    # сетка по Y
    if log_y:
        yticks = [10 ** p for p in range(y0, y1 + 1)]
    else:
        step = max(1, round((y1 - y0) / 8))
        yticks = list(range(0, int(y1) + 1, step))
    for t in yticks:
        y = py(t)
        out.append(f'<line x1="{left}" y1="{y:.1f}" x2="{left + pw}" y2="{y:.1f}" stroke="#e5e5e5"/>')
        out.append(f'<text x="{left - 8}" y="{y + 4:.1f}" text-anchor="end" font-size="12">{t:g}</text>')

    # сетка по X: степени двойки
    for p in range(int(x0), int(x1) + 1):
        x = px(2 ** p)
        out.append(f'<line x1="{x:.1f}" y1="{top}" x2="{x:.1f}" y2="{top + ph}" stroke="#f0f0f0"/>')
        out.append(f'<text x="{x:.1f}" y="{top + ph + 18}" text-anchor="middle" font-size="11">{2 ** p}</text>')

    # число физических ядер
    xc = px(PHYS_CORES)
    out.append(f'<line x1="{xc:.1f}" y1="{top}" x2="{xc:.1f}" y2="{top + ph}" '
               'stroke="#888" stroke-dasharray="5,4"/>')
    out.append(f'<text x="{xc + 4:.1f}" y="{top + 14}" font-size="11" fill="#555">'
               f'{PHYS_CORES} физ. ядер</text>')

    out.append(f'<rect x="{left}" y="{top}" width="{pw}" height="{ph}" fill="none" stroke="#333"/>')
    out.append(f'<text x="{left + pw / 2}" y="{height - 20}" text-anchor="middle" font-size="13">'
               'число потоков n</text>')
    out.append(f'<text transform="translate(22,{top + ph / 2}) rotate(-90)" text-anchor="middle" '
               f'font-size="13">{ylabel}</text>')

    for i, (label, pts) in enumerate(lines):
        color = COLORS[i % len(COLORS)]
        coords = " ".join(f"{px(x):.1f},{py(y):.1f}" for x, y in pts)
        out.append(f'<polyline points="{coords}" fill="none" stroke="{color}" stroke-width="2"/>')
        for x, y in pts:
            out.append(f'<circle cx="{px(x):.1f}" cy="{py(y):.1f}" r="3" fill="{color}"/>')
        ly = top + 20 + 20 * i
        out.append(f'<line x1="{left + pw - 190}" y1="{ly}" x2="{left + pw - 165}" y2="{ly}" '
                   f'stroke="{color}" stroke-width="2"/>')
        out.append(f'<text x="{left + pw - 158}" y="{ly + 4}" font-size="12">{label}</text>')

    out.append("</svg>")
    Path(path).write_text("\n".join(out) + "\n")


def main():
    if len(sys.argv) != 3:
        sys.exit("использование: plot.py runs.csv каталог_для_результатов")
    series = load(sys.argv[1])
    outdir = Path(sys.argv[2])

    write_summary(series, outdir / "summary.csv")

    time_lines, speed_lines = [], []
    for points in sorted(series, reverse=True):
        s = series[points]
        ns = sorted(s)
        label = f"N = {points:.0e}".replace("e+0", "e")
        time_lines.append((label, [(n, s[n]) for n in ns]))
        speed_lines.append((label, [(n, s[1] / s[n]) for n in ns]))

    svg_chart(outdir / "time.svg", "Время расчёта от числа потоков", "время, с",
              time_lines, log_y=True)
    svg_chart(outdir / "speedup.svg", "Ускорение T(1) / T(n)", "ускорение",
              speed_lines, log_y=False)

    for points in sorted(series, reverse=True):
        s = series[points]
        best = min(s, key=s.get)
        print(f"N={points}: T(1)={s[1]:.3f} с, лучшее T({best})={s[best]:.3f} с, "
              f"ускорение {s[1] / s[best]:.1f}x")


if __name__ == "__main__":
    main()

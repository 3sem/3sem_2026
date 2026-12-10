import json
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_SEED = 20261021


def runCalculation(points, threads, seed=DEFAULT_SEED, dynamic=False):
    arguments = [str(ROOT / "program_b"), str(points), str(threads), str(seed)]
    if dynamic:
        arguments.append("--dynamic")
    completed = subprocess.run(
        arguments,
        text=True, capture_output=True, timeout=180, check=True,
    )
    result = json.loads(completed.stdout)
    if (result["points"], result["threads"], result["seed"]) != (points, threads, seed):
        raise RuntimeError(f"Unexpected parameters: {result}")
    if not 0 <= result["hits"] <= points:
        raise RuntimeError(f"Invalid hit count: {result}")
    if not 0 < result["worker_seconds"] <= result["total_seconds"]:
        raise RuntimeError(f"Invalid timing: {result}")
    return result


def writeJson(path, value):
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

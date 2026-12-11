import os
import re
import subprocess
import sys
import time

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

BUILD = sys.argv[1] if len(sys.argv) > 1 else "build"
MODES = [("thread per request", 0), ("pool, 1 thread", 1), ("pool, 4 threads", 4), ("pool, 16 threads", 16)]
CLIENTS = [1, 2, 4, 8, 16, 32, 64]
REQUESTS = 20
FILE = "test_256k.bin"

os.makedirs("files", exist_ok=True)
with open(os.path.join("files", FILE), "wb") as f:
    f.write(os.urandom(256 * 1024))


def run_client(clients):
    out = subprocess.run([f"{BUILD}/client", str(clients), str(REQUESTS), FILE],
                         capture_output=True, text=True, timeout=300).stdout
    return float(re.search(r"([\d.]+) requests/s", out).group(1))


results = {}
for name, threads in MODES:
    server = subprocess.Popen([f"{BUILD}/server", str(threads)], stdout=subprocess.DEVNULL)
    time.sleep(0.5)
    results[name] = []
    for clients in CLIENTS:
        best = max(run_client(clients) for _ in range(3))
        results[name].append(best)
        print(f"{name:20} clients {clients:3}  {best:8.0f} requests/s")
    server.terminate()
    server.wait()

plt.figure(figsize=(8, 5))
for name, _ in MODES:
    plt.plot(CLIENTS, results[name], marker="o", label=name)
plt.xscale("log", base=2)
plt.xticks(CLIENTS, [str(c) for c in CLIENTS])
plt.xlabel("number of clients")
plt.ylabel("requests per second")
plt.title(f"Server throughput, file {FILE}")
plt.grid(alpha=0.3)
plt.legend()
plt.tight_layout()
plt.savefig("throughput.png", dpi=120)
print("saved throughput.png")

import os
import subprocess
import hashlib
import matplotlib.pyplot as plt
import numpy as np

def md5(fname):
    hash_md5 = hashlib.md5()
    with open(fname, "rb") as f:
        for chunk in iter(lambda: f.read(4096), b""):
            hash_md5.update(chunk)
    return hash_md5.hexdigest()

FILE_IN = "test_in.dat"
FILE_OUT = "test_out.dat"
FILE_SIZE_MB = 100

print(f"Generating {FILE_SIZE_MB}MB test file...")
with open(FILE_IN, "wb") as f:
    f.write(os.urandom(FILE_SIZE_MB * 1024 * 1024))

original_md5 = md5(FILE_IN)

# Буферы: a) 8 KB (max MQ size by default), б) 64 KB (FIFO buffer), в) 1 MB (Large)
buffer_sizes = {
    "Small (8 KB)": 8192,
    "Medium (64 KB)": 65536,
    "Large (1 MB)": 1048576
}
modes = ["fifo", "mq", "shm"]
results = {mode: [] for mode in modes}

print("Setting kernel msgmax for SysV MQ...")
os.system("sudo sysctl -w kernel.msgmax=2097152")
os.system("sudo sysctl -w kernel.msgmnb=2097152")

for size_name, size_val in buffer_sizes.items():
    print(f"\nTesting Buffer: {size_name}")
    for mode in modes:
        if os.path.exists(FILE_OUT):
            os.remove(FILE_OUT)
            
        res = subprocess.run(['build/ipc_bench', mode, FILE_IN, FILE_OUT, str(size_val)], capture_output=True, text=True)
        
        if res.returncode == 0:
            time_elapsed = float(res.stdout.strip())
            new_md5 = md5(FILE_OUT)
            integrity = "OK" if original_md5 == new_md5 else "FAIL"
            print(f"  {mode.upper():4} -> {time_elapsed:.4f} sec [{integrity}]")
            results[mode].append(time_elapsed)
        else:
            print(f"  {mode.upper():4} -> FAILED")
            results[mode].append(0)

# Построение гистограмм
x = np.arange(len(buffer_sizes))
width = 0.25

fig, ax = plt.subplots(figsize=(10, 6))
rects1 = ax.bar(x - width, results["fifo"], width, label='FIFO')
rects2 = ax.bar(x, results["mq"], width, label='SysV MQ')
rects3 = ax.bar(x + width, results["shm"], width, label='SysV SHM')

ax.set_ylabel('Время передачи (секунды)')
ax.set_title('Сравнение скорости IPC при различных размерах буфера')
ax.set_xticks(x)
ax.set_xticklabels(buffer_sizes.keys())
ax.legend()
ax.grid(axis='y', linestyle='--', alpha=0.7)

plt.tight_layout()
plt.savefig('ipc_benchmark.png')
print("\nPlot saved to ipc_benchmark.png")
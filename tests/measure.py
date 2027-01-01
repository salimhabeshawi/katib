"""Measure binary size and time to first paint. Usage: measure.py BINARY [RUNS [FILE]]

The time covers the whole process: from launch until the first editor paint has
been reported. It opens a real window briefly on each run.
"""
import os, statistics, subprocess, sys, time

binary, runs = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 15
print(f"size: {os.path.getsize(binary) / 1e6:.1f} MB")
libs = subprocess.run(["ldd", binary], capture_output=True, text=True).stdout.splitlines()
print(f"shared libraries: {len(libs)}")
for platform in ("wayland", "xcb"):
    if not os.environ.get("WAYLAND_DISPLAY" if platform == "wayland" else "DISPLAY"):
        print(f"{platform}: no display, skipped"); continue
    times = []
    for _ in range(runs):
        t = time.perf_counter()
        p = subprocess.Popen([binary, "--startup-time", *sys.argv[3:]], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                             env={**os.environ, "QT_QPA_PLATFORM": platform})
        line = p.stdout.readline()
        times.append((time.perf_counter() - t) * 1000)
        _, err = p.communicate(timeout=20)
        if not line.startswith("first paint"):
            print(f"{platform}: failed: {err.strip()[:300]}"); break
    else:
        print(f"{platform}: median {statistics.median(times):.0f} ms, min {min(times):.0f}, max {max(times):.0f} ({runs} runs)")

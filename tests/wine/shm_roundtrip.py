import mmap, os, struct, subprocess, time, sys
path = "/dev/shm/pocketdaw-winetest"
with open(path, "wb") as f: f.write(b"\0" * 8192)
fd = os.open(path, os.O_RDWR); m = mmap.mmap(fd, 8192)
m[0:4] = struct.pack("<I", 0x50444252)
env = dict(os.environ, WINEDEBUG="-all")
p = subprocess.Popen(["wine", "os.path.join(os.path.dirname(os.path.abspath(__file__)), "shmtest.exe")", "Z:" + path.replace("/", "\\")], stdout=subprocess.PIPE, env=env, text=True)
print("host:", p.stdout.readline().strip())
lat = []; ok = True
for seq in range(1, 2001):
    vals = [float(i % 97) for i in range(512)]
    m[256:256 + 2048] = struct.pack("<512f", *vals)
    t = time.perf_counter()
    m[64:68] = struct.pack("<I", seq)
    while struct.unpack("<I", m[128:132])[0] != seq:
        if time.perf_counter() - t > 2: print("timeout at", seq); ok = False; break
    lat.append(time.perf_counter() - t)
    if not ok: break
    out = struct.unpack("<512f", m[256:256 + 2048])
    if any(abs(out[i] - 2 * vals[i]) > 1e-6 for i in range(512)): print("data mismatch at", seq); ok = False; break
m[64:68] = struct.pack("<I", 0xffffffff)
print("host:", p.stdout.readline().strip(), "exit", p.wait(10))
lat.sort()
print("blocks ok:", ok, len(lat), "median us %.1f  p99 us %.1f  max us %.1f" % (lat[len(lat)//2]*1e6, lat[int(len(lat)*0.99)]*1e6, lat[-1]*1e6))
os.unlink(path)

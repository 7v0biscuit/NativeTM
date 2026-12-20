"""--own-view shows one player's half of a split view, at full size.

own_view.py LAUNCHER_DUEL_VIEW LAUNCHER_DUEL DUEL_EXE
The duel program sets 0x801F0000 to 1 at frame 300; LAUNCHER_DUEL_VIEW was
recompiled with that as its [online] split_when (top-bottom).
"""
import os
import struct
import subprocess
import sys
import tempfile

view, plain, exe = sys.argv[1:4]
failures = 0


def expect(name, ok, out):
    global failures
    print(("ok   " if ok else "FAIL ") + name + ("" if ok else "\n" + out))
    failures += 0 if ok else 1


def bmp(path):
    data = open(path, "rb").read()
    off, = struct.unpack_from("<I", data, 10)
    w, h = struct.unpack_from("<ii", data, 18)
    stride = (w * 3 + 3) & ~3
    rows = [data[off + y * stride: off + y * stride + w * 3] for y in range(abs(h))]
    return w, abs(h), rows


with tempfile.TemporaryDirectory() as d:
    dump = os.path.join(d, "f")
    p = subprocess.run([view, "--headless", "--frames", "400", "--own-view", "2", "--dump", dump,
                        "--dump-every", "100", exe], capture_output=True, text=True, timeout=120)
    out = p.stdout + p.stderr
    expect("turns on once", p.returncode == 0 and out.count("[nativetm] own view: controller 2") == 1, out)
    ok = os.path.exists(os.path.join(dump, "frame_0400.bmp")) and os.path.exists(os.path.join(dump, "frame_0100.bmp"))
    if ok:
        w0, h0, _ = bmp(os.path.join(dump, "frame_0100.bmp"))
        w1, h1, rows = bmp(os.path.join(dump, "frame_0400.bmp"))
        ok = (w0, h0) == (w1, h1) and all(rows[2 * i] == rows[2 * i + 1] for i in range(h1 // 2))
    expect("the half is saved at full size", ok, out)

    p = subprocess.run([plain, "--headless", "--frames", "50", "--own-view", "1", exe],
                       capture_output=True, text=True, timeout=120)
    out = p.stdout + p.stderr
    expect("a game without a split view says so", p.returncode == 0 and
           "[nativetm] own view: this game has no split view" in out and "own view: controller" not in out, out)
    p = subprocess.run([plain, "--headless", "--frames", "5", "--own-view", "3", exe],
                       capture_output=True, text=True, timeout=120)
    expect("only 1 or 2", p.returncode != 0, p.stdout + p.stderr)
sys.exit(1 if failures else 0)

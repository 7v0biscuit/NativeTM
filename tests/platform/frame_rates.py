"""The same program in a window at several picture rates: its own state must be
the same frame for frame, and it must take the time the console would.
Arguments: launcher, program."""
import concurrent.futures
import os
import re
import subprocess
import sys

launcher, exe = sys.argv[1:3]
FRAMES = 150  # 2.5 seconds
env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_AUDIODRIVER="dummy")


def play(rate):
    extra = ["--refresh-rate", rate] if rate != "off" else ["--smoothing", "off"]
    r = subprocess.run([launcher, "--renderer", "software", "--memcard1", "none", "--memcard2", "none", "--late-input", "off",
                        "--frames", str(FRAMES), "--hash-every", "10", *extra, exe], capture_output=True, text=True, env=env, timeout=120)
    out = r.stdout + r.stderr
    if "cannot open a window" in out:
        print(out)
        sys.exit(0)
    assert r.returncode == 0, out
    return re.findall(r"\[hash\] (\d+ \w+)", out), float(re.search(r"frames in ([\d.]+) s", out).group(1))


rates = ["off", "30", "60", "120", "144", "165", "240"]
with concurrent.futures.ThreadPoolExecutor(2) as pool:
    runs = dict(zip(rates, pool.map(play, rates)))
want = runs["off"][0]
assert len(want) == FRAMES // 10, want
for rate, (hashes, seconds) in runs.items():
    print(f"{rate:>4}: {seconds:.3f} s")
    assert hashes == want, f"at {rate} the program did something else"
    # Never faster; slower only as far as a busy test machine explains.
    assert 0.96 * FRAMES / 60 < seconds < 1.4 * FRAMES / 60, f"at {rate} it took {seconds} s"
print("same at every rate")

"""The same program in a window with each timing setting: its own state must be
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


SETTINGS = {
    "plain": ["--late-input", "off", "--vsync", "off"],
    "late input": ["--late-input", "on", "--vsync", "off"],
    "vsync": ["--late-input", "off", "--vsync", "on"],
    "both": ["--late-input", "on", "--vsync", "on"],
    # Blended pictures are drawing only: the game must not notice them.
    "blend 144": ["--late-input", "off", "--vsync", "off", "--smoothing", "blend", "--refresh-rate", "144"],
    "blend 240": ["--late-input", "on", "--vsync", "off", "--smoothing", "blend", "--refresh-rate", "240"],
}


def play(name):
    r = subprocess.run([launcher, "--renderer", "software", "--memcard1", "none", "--memcard2", "none",
                        "--frames", str(FRAMES), "--hash-every", "10", *SETTINGS[name], exe], capture_output=True, text=True, env=env, timeout=120)
    out = r.stdout + r.stderr
    if "cannot open a window" in out:
        print(out)
        sys.exit(0)
    assert r.returncode == 0, out
    return re.findall(r"\[hash\] (\d+ \w+)", out), float(re.search(r"frames in ([\d.]+) s", out).group(1))


with concurrent.futures.ThreadPoolExecutor(2) as pool:
    runs = dict(zip(SETTINGS, pool.map(play, SETTINGS)))
want = runs["plain"][0]
assert len(want) == FRAMES // 10, want
for rate, (hashes, seconds) in runs.items():
    print(f"{rate:>10}: {seconds:.3f} s")
    assert hashes == want, f"at {rate} the program did something else"
    # Never faster; slower only as far as a busy test machine explains.
    assert 0.96 * FRAMES / 60 < seconds < 1.4 * FRAMES / 60, f"at {rate} it took {seconds} s"
print("same with every timing setting")

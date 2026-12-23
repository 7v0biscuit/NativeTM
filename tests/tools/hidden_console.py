"""Windows: opened by a double click, NativeTM starts again without a console
window and writes what it would have printed to nativetm.log.
Arguments: NativeTM.exe, a folder for its data."""
import os
import pathlib
import shutil
import subprocess
import sys
import time

player, data = sys.argv[1], pathlib.Path(sys.argv[2])
shutil.rmtree(data, ignore_errors=True)
data.mkdir(parents=True)
env = dict(os.environ, NATIVETM_DATA_DIR=str(data), NATIVETM_MENU_FRAMES="30", SDL_VIDEODRIVER="offscreen", NATIVETM_TEST_DOUBLE_CLICK="1")
r = subprocess.run([player], env=env, capture_output=True, text=True, timeout=60)
assert r.returncode == 0 and "the menu drew" not in r.stdout, r
log = data / "nativetm.log"
for _ in range(300):
    if log.exists() and "the menu drew 30 frames" in log.read_text(errors="replace"):
        break
    time.sleep(0.2)
else:
    raise SystemExit("no menu in the log: " + (log.read_text(errors="replace") if log.exists() else "no log"))
print("ran without a console window")

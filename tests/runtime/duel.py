"""The launcher reports a match's result through the game's [result] reader.

duel.py LAUNCHER_DUEL DUEL_EXE LAUNCHER_SPIN SPIN_EXE
"""
import os
import subprocess
import sys
import tempfile

duel, duel_exe, spin, spin_exe = sys.argv[1:5]


def run(launcher, exe, script):
    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "input.txt")
        with open(path, "w") as f:
            f.write(script)
        p = subprocess.run([launcher, "--headless", "--frames", "400", "--input", path, exe],
                           capture_output=True, text=True, timeout=120)
        return p.returncode, p.stdout + p.stderr


def presses(port, frames):
    return "".join(f"{f} {port} cross\n{f + 4} {port} none\n" for f in frames)


def script(p1, p2):
    lines = (presses("p1", p1) + presses("p2", p2)).splitlines()
    lines.sort(key=lambda l: int(l.split()[0]))
    return "\n".join(lines) + "\n"


failures = 0


def expect(name, ok, out):
    global failures
    if not ok:
        failures += 1
        print(f"FAIL {name}\n{out}")
    else:
        print(f"ok   {name}")


rc, out = run(duel, duel_exe, script([20, 40, 60, 80, 100], [30, 50, 70]))
expect("controller 1 wins", rc == 0 and "[nativetm] result: controller 1 won" in out
       and out.count("[nativetm] result:") == 1, out)
rc, out = run(duel, duel_exe, script([25], [30, 50, 70, 90]))
expect("controller 2 wins", rc == 0 and "[nativetm] result: controller 2 won" in out, out)
# Presses after the match ended don't change it.
rc, out = run(duel, duel_exe, script([20, 40], [30] + list(range(310, 390, 10))))
expect("late presses don't count", rc == 0 and "[nativetm] result: controller 1 won" in out, out)
# A program without a reader never reports one.
rc, out = run(spin, spin_exe, script([20], [30]))
expect("no reader, no result", rc == 0 and "[nativetm] result:" not in out, out)
sys.exit(1 if failures else 0)

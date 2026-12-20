"""Runs a program twice through the launcher and checks the state hashes match.

    same_twice.py LAUNCHER PROGRAM.exe
"""
import subprocess
import sys


def hashes(launcher, program):
    out = subprocess.run([launcher, "--headless", "--frames", "600", "--hash-every", "60", program],
                         capture_output=True, text=True, timeout=120)
    lines = [l for l in out.stdout.splitlines() if l.startswith("[hash] ")]
    return out.returncode, lines, out.stdout + out.stderr


def main():
    launcher, program = sys.argv[1], sys.argv[2]
    code1, first, log1 = hashes(launcher, program)
    code2, second, log2 = hashes(launcher, program)
    if code1 != 0 or code2 != 0:
        print(f"launcher exited {code1} and {code2}\n{log1}\n{log2}")
        return 1
    if len(first) != 10:
        print(f"expected 10 [hash] lines, got {len(first)}\n{log1}")
        return 1
    if first != second:
        print("the two runs differ:\n" + "\n".join(f"{a}  |  {b}" for a, b in zip(first, second)))
        return 1
    if len(set(l.split()[2] for l in first)) < 2:
        print("the hash never changed, so RAM never changed:\n" + "\n".join(first))
        return 1
    print("\n".join(first))
    return 0


if __name__ == "__main__":
    sys.exit(main())

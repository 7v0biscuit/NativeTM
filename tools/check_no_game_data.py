#!/usr/bin/env python3
"""Fail if any git-tracked file looks like PlayStation game data.

NativeTM must never contain copyrighted game content. This check looks for disc
image and game executable file names, and for the byte signatures of PS-X EXE
files, ISO 9660 images and raw CD sectors.

Usage: check_no_game_data.py [repo-root]
"""
import fnmatch
import os
import subprocess
import sys

BLOCKED_NAMES = [
    "*.iso", "*.bin", "*.cue", "*.img", "*.chd", "*.pbp", "*.ecm", "*.mdf",
    "*.mds", "*.ccd", "*.sub", "*.str", "*.xa",
    "slus_*", "scus_*", "sces_*", "sles_*", "slps_*", "scps_*",
]
CD_SYNC = b"\x00" + b"\xff" * 10 + b"\x00"


def problems_for(path):
    found = []
    name = os.path.basename(path).lower()
    for pattern in BLOCKED_NAMES:
        if fnmatch.fnmatch(name, pattern):
            found.append(f"blocked file name ({pattern})")
            break
    try:
        with open(path, "rb") as f:
            head = f.read(0x8006)
    except OSError:
        return found
    if head.startswith(b"PS-X EXE"):
        found.append("PS-X EXE executable")
    if head.startswith(CD_SYNC):
        found.append("raw CD sector data")
    if head[0x8001:0x8006] == b"CD001":
        found.append("ISO 9660 image")
    return found


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else "."
    files = subprocess.run(
        ["git", "-C", root, "ls-files", "-z"], check=True, capture_output=True
    ).stdout.decode("utf-8").split("\0")
    bad = 0
    for rel in filter(None, files):
        for problem in problems_for(os.path.join(root, rel)):
            print(f"{rel}: {problem}")
            bad += 1
    if bad:
        print(f"\n{bad} problem(s): game data must not be committed to NativeTM.")
        return 1
    print("No game data found in tracked files.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

"""Tests for tools/check_no_game_data.py, run against throwaway git repos."""
import os
import subprocess
import sys
import tempfile
import unittest

SCRIPT = os.path.join(os.path.dirname(__file__), "..", "..", "tools", "check_no_game_data.py")


def make_repo(files):
    root = tempfile.mkdtemp()
    subprocess.run(["git", "init", "-q", root], check=True)
    for name, data in files.items():
        path = os.path.join(root, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        subprocess.run(["git", "-C", root, "add", "-f", name], check=True)
    return root


def run_check(root):
    return subprocess.run([sys.executable, SCRIPT, root], capture_output=True, text=True)


class CheckNoGameData(unittest.TestCase):
    def test_clean_repo_passes(self):
        root = make_repo({"README.md": b"hello", "src/a.c": b"int x;"})
        self.assertEqual(run_check(root).returncode, 0)

    def test_disc_extension_fails(self):
        res = run_check(make_repo({"game/disc.BIN": b"\x00" * 16}))
        self.assertEqual(res.returncode, 1)
        self.assertIn("disc.BIN", res.stdout)

    def test_psx_exe_magic_fails(self):
        res = run_check(make_repo({"data/main.dat": b"PS-X EXE" + b"\x00" * 64}))
        self.assertEqual(res.returncode, 1)

    def test_iso9660_signature_fails(self):
        data = bytearray(0x8010)
        data[0x8001:0x8006] = b"CD001"
        res = run_check(make_repo({"image.dat": bytes(data)}))
        self.assertEqual(res.returncode, 1)

    def test_raw_cd_sync_fails(self):
        sync = b"\x00" + b"\xff" * 10 + b"\x00"
        res = run_check(make_repo({"image.raw": sync + b"\x00" * 100}))
        self.assertEqual(res.returncode, 1)

    def test_source_mentioning_magic_passes(self):
        root = make_repo({"src/exe.cpp": b'const char* m = "PS-X EXE";'})
        self.assertEqual(run_check(root).returncode, 0)


if __name__ == "__main__":
    unittest.main()

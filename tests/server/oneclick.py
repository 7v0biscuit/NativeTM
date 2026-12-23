"""Starting the server with nothing set up, the way a double-click does.

    oneclick.py SERVER LAUNCHER
"""
import os
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(__file__))
from hello import free_udp_port  # noqa: E402


class Running:
    def __init__(self, server, folder, *args):
        self.log = os.path.join(folder, "..", os.path.basename(folder) + ".log")
        self.proc = subprocess.Popen([server, *args], cwd=folder, stdin=subprocess.DEVNULL,
                                     stdout=open(self.log, "w"), stderr=subprocess.STDOUT)

    def text(self):
        return open(self.log).read()

    def wait_for(self, words, seconds=20):
        until = time.time() + seconds
        while time.time() < until:
            if words in self.text():
                return self.text()
            if self.proc.poll() is not None:
                break
            time.sleep(0.05)
        self.stop()
        sys.exit(f"the server never said {words!r}:\n{self.text()}")

    def stop(self):
        self.proc.terminate()
        self.proc.wait(20)

    def key(self):
        return next(l.split()[-1] for l in self.text().splitlines() if l.startswith("[server] public key "))


def main():
    server, launcher = sys.argv[1], sys.argv[2]
    port = str(free_udp_port())
    with tempfile.TemporaryDirectory() as top:
        # A first start in an empty folder is all it takes for people to sign up.
        old = os.path.join(top, "NativeTM-server")
        os.mkdir(old)
        s = Running(server, old, "--port", port)
        text = s.wait_for("ready on UDP port " + port)
        key = s.key()
        pc = os.path.join(top, "pc")
        os.mkdir(pc)
        out = subprocess.run([launcher, "--server", f"127.0.0.1:{port}", "--server-key", key, "--online-data", pc,
                              "--sign-up", "--name", "Rivet"], input="a good password\na good password\n",
                             capture_output=True, text=True, timeout=60)
        s.stop()
        if out.returncode != 0 or "nobody can sign in" in text or not os.path.exists(os.path.join(old, "server.conf")):
            print(f"the first start:\n{text}\n{out.stdout}{out.stderr}")
            return 1

        # A new download started somewhere else finds the folder with the key
        # its players' copies expect, and carries on there.
        new = os.path.join(top, "Downloads", "NativeTM-new", "server")
        os.makedirs(new)
        shutil.copytree(old, os.path.join(top, "Downloads", "other", "server"))
        os.remove(os.path.join(top, "Downloads", "other", "server", "nativetm-server.key"))
        s = Running(server, new, "--port", port, "--expect-key", key)
        text = s.wait_for("ready on UDP port")
        s.stop()
        if s.key() != key or "NativeTM-server" not in text or os.path.exists(os.path.join(new, "nativetm-server.key")):
            print(f"the old folder wasn't found:\n{text}")
            return 1

        # With no such folder it still runs, and says that downloads won't connect.
        alone = os.path.join(top, "alone")
        os.mkdir(alone)
        s = Running(server, alone, "--port", port, "--expect-key", "ab" * 32)
        s.wait_for("ready on UDP port")
        text = s.wait_for("NativeTM downloads look for a server with another key")
        # A second one says why it stops.
        again = subprocess.run([server, "--port", port], cwd=alone, stdin=subprocess.DEVNULL, capture_output=True,
                               text=True, timeout=20)
        s.stop()
        if again.returncode == 0 or "already running" not in again.stderr:
            print(f"a second server:\n{again.stdout}{again.stderr}")
            return 1

        # It checks that players can reach it, the way they do.
        s = Running(server, old, "--port", port, "--outside", f"no-such-host.invalid:1,127.0.0.1:{port}")
        s.wait_for("players can connect")
        s.stop()
        closed = free_udp_port()
        s = Running(server, old, "--port", port, "--outside", f"127.0.0.1:{closed}")
        text = s.wait_for("players can't connect yet")
        s.stop()
        if str(closed) in text:
            print(f"the address was printed:\n{text}")
            return 1
    print("the server starts with nothing set up")
    return 0


if __name__ == "__main__":
    sys.exit(main())

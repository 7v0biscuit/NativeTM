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


# Stands in for playit.gg: carries one player's packets to the server.
PLAYIT = """
import os, select, socket, time
open({note!r}, "w").write(str(os.getpid()))
time.sleep(4)
front = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
front.bind(("127.0.0.1", {way_in}))
backs = {{}}
while True:
    for s in select.select([front, *backs.values()], [], [])[0]:
        data, sender = s.recvfrom(65536)
        if s is front:
            if sender not in backs:
                backs[sender] = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                backs[sender].connect(("127.0.0.1", {port}))
            backs[sender].send(data)
        else:
            front.sendto(data, next(a for a, b in backs.items() if b is s))
"""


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

        # A folder on the Desktop is found from a download anywhere else.
        me = os.path.join(top, "me")
        kept = os.path.join(me, "Desktop", "NativeTM-old", "server")
        shutil.copytree(old, kept)
        fresh = os.path.join(me, "games", "NativeTM-new", "server")
        os.makedirs(fresh)
        shutil.move(old, old + "-away")
        shutil.rmtree(os.path.join(top, "Downloads"))
        s = Running(server, fresh, "--port", port, "--expect-key", key)
        s.wait_for("ready on UDP port")
        s.stop()
        shutil.move(old + "-away", old)
        if s.key() != key:
            print(f"the folder on the Desktop wasn't found:\n{s.text()}")
            return 1

        # It starts playit.gg by itself, from beside the server. The stand-in
        # opens the way in after a moment, as the real one does.
        if os.name != "nt":
            way_in = free_udp_port()
            playit = os.path.join(old, "playit-linux-amd64")
            with open(playit, "w") as f:
                f.write(f"#!{sys.executable}\n" + PLAYIT.format(way_in=way_in, port=port, note=os.path.join(top, "playit.pid")))
            os.chmod(playit, 0o755)
            s = Running(server, old, "--port", port, "--outside", f"127.0.0.1:{way_in}")
            text = s.wait_for("ONLINE: players can connect", 40)
            s.stop()
            os.kill(int(open(os.path.join(top, "playit.pid")).read()), 9)
            os.remove(playit)
            if "started playit.gg" not in text or "NOT ONLINE" in text:
                print(f"playit.gg wasn't started, or not waited for:\n{text}")
                return 1
        closed = free_udp_port()
        s = Running(server, old, "--port", port, "--outside", f"127.0.0.1:{closed}")
        text = s.wait_for("says ONLINE when it works")
        s.stop()
        if "playit.gg isn't on this machine" not in s.text():
            print(f"it didn't say what is missing:\n{s.text()}")
            return 1
        if str(closed) in text:
            print(f"the address was printed:\n{text}")
            return 1
    print("the server starts with nothing set up")
    return 0


if __name__ == "__main__":
    sys.exit(main())

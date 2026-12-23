"""Getting to the server without anyone setting anything up.

    connect.py SERVER LAUNCHER
- A build can hold several addresses: the first that answers is used, and no
  address is ever shown.
- Started with no settings file, the server writes one and opens every game.
"""
import os
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(__file__))
from hello import free_udp_port, start_server  # noqa: E402


def main():
    server, launcher = sys.argv[1:3]
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        proc, port, key = start_server(server, folder)
        try:
            dead = free_udp_port()
            good = f"127.0.0.1:{port}"
            for name, servers, works in (
                    ("one address", good, True),
                    ("a name that doesn't exist first", f"no-such-host.invalid:5,{good}", True),
                    ("a silent address first", f"127.0.0.1:{dead}, {good}", True),
                    ("only bad addresses", f"no-such-host.invalid:5,127.0.0.1:{dead}", False)):
                p = subprocess.run([launcher, "--server", servers, "--server-key", key, "--leaderboard", "level"],
                                   capture_output=True, text=True, timeout=60)
                out = p.stdout + p.stderr
                if (p.returncode == 0) != works:
                    print(f"{name}: exit {p.returncode}\n{out}")
                    return 1
                if "127.0.0.1" in out or "no-such-host" in out:
                    print(f"{name}: an address was shown\n{out}")
                    return 1
        finally:
            proc.kill()
            proc.wait()
        fresh = os.path.join(folder, "fresh")
        os.mkdir(fresh)
        log = os.path.join(fresh, "log")
        for text in (None, f"port = {free_udp_port()}\n"):  # writes a file, then uses the one there
            if text:
                with open(os.path.join(fresh, "server.conf"), "w") as f:
                    f.write(text)
            with open(log, "w") as f:
                p = subprocess.Popen([server], cwd=fresh, stdout=f, stderr=subprocess.STDOUT)
            for _ in range(200):
                if "ready on UDP port" in open(log).read() or p.poll() is not None:
                    break
                time.sleep(0.05)
            p.kill()
            p.wait()
            want = "ready on UDP port " + (text.split()[-1] if text else "47631")
            if want not in open(log).read():
                print(f"expected '{want}':\n{open(log).read()}")
                return 1
            conf = open(os.path.join(fresh, "server.conf")).read()
            if not text and "ranked_games = tm1, tm2, tm3, tm4, smallbrawl" not in conf:
                print(f"the settings file written:\n{conf}")
                return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

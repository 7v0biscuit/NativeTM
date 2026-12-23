"""Starts nativetm-server and says hello through the online probe.

    hello.py SERVER PROBE
"""
import os
import socket
import subprocess
import sys
import tempfile
import time


def free_udp_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def start_server(server, folder, extra=""):
    port = free_udp_port()
    conf = os.path.join(folder, "server.conf")
    with open(conf, "w") as f:
        f.write(f"port = {port}\ndata = {folder}/server.dat\nkey = {folder}/server.key\n"
                f"ranked_games = duel, duel2, test\n{extra}")
    log = open(os.path.join(folder, "server.log"), "w")
    proc = subprocess.Popen([server, "--config", conf, "--now", "1798761600"], stdout=log, stderr=subprocess.STDOUT)
    key = None
    for _ in range(200):
        text = open(os.path.join(folder, "server.log")).read()
        for line in text.splitlines():
            if line.startswith("[server] public key "):
                key = line.split()[-1]
        if key and "ready on UDP port" in text:
            return proc, port, key
        if proc.poll() is not None:
            break
        time.sleep(0.05)
    proc.kill()
    raise SystemExit("the server didn't start:\n" + open(os.path.join(folder, "server.log")).read())


def main():
    server, probe = sys.argv[1], sys.argv[2]
    with tempfile.TemporaryDirectory() as folder:
        proc, port, key = start_server(server, folder)
        try:
            out = subprocess.run([probe, f"127.0.0.1:{port}", key, "hello"], capture_output=True, text=True, timeout=20)
            if out.returncode != 0 or "season 1" not in out.stdout or "ranked duel" not in out.stdout:
                print(f"probe exit {out.returncode}\n{out.stdout}{out.stderr}")
                return 1
            bad = subprocess.run([probe, f"127.0.0.1:{port}", "00" * 32, "hello"], capture_output=True, text=True,
                                 timeout=20)
            if bad.returncode == 0:
                print("a client with the wrong server key got an answer")
                return 1
            print(out.stdout)
        finally:
            proc.kill()
            proc.wait()
        if not os.path.exists(os.path.join(folder, "server.key")):
            print("the server didn't save its key")
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

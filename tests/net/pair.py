"""Runs two copies of a program through the launcher, connected online.

    pair.py MODE LAUNCHER PROGRAM.exe

MODE is in_sync, desync, peer_lost, nobody_hosting, mods_off or other_game.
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


def script(folder, name, button):
    path = os.path.join(folder, name)
    with open(path, "w") as f:
        f.write(f"0 none\n10 {button}\n300 none\n")
    return path


def env(**extra):
    e = dict(os.environ)
    e["NATIVETM_NET_TRACE"] = "1"
    e.update(extra)
    return e


class Copy:
    """One running copy. Its output goes to a file, never a pipe: a pipe
    nobody reads fills up (about 4 KB on Windows) and blocks the copy, which
    the other copy would see as a player who stopped responding."""

    def __init__(self, launcher, program, args, folder, name, extra_env=None):
        self.path = os.path.join(folder, name + ".log")
        self.out = open(self.path, "w")
        self.proc = subprocess.Popen([launcher, "--headless", "--frames", "600"] + args + [program],
                                     stdout=self.out, stderr=subprocess.STDOUT, text=True,
                                     env=env(**(extra_env or {})))

    def text(self):
        if not self.out.closed:
            self.out.flush()
        with open(self.path) as f:
            return f.read()

    def wait(self, timeout):
        code = self.proc.wait(timeout=timeout)
        self.out.close()
        return code, self.text()

    def kill(self):
        self.proc.kill()
        self.proc.wait()
        self.out.close()


def net_lines(text):
    return [l for l in text.splitlines() if l.startswith("[net] ")]


def in_sync(launcher, program, folder):
    port = free_udp_port()
    host = Copy(launcher, program, ["--net-host", str(port), "--input", script(folder, "h.txt", "cross")], folder, "host")
    join = Copy(launcher, program, ["--net-join", f"127.0.0.1:{port}", "--input", script(folder, "j.txt", "square")],
                folder, "join")
    code_j, out_j = join.wait(120)
    code_h, out_h = host.wait(120)
    if code_h != 0 or code_j != 0:
        print(f"exit codes {code_h} and {code_j}\n--- host\n{out_h}\n--- join\n{out_j}")
        return 1
    a, b = net_lines(out_h), net_lines(out_j)
    if len(a) != 600 or a != b:
        print(f"traces differ ({len(a)} and {len(b)} lines)")
        for x, y in zip(a, b):
            if x != y:
                print(f"  {x}  |  {y}")
                break
        return 1
    early, held = a[0].split(), a[99].split()  # frames 1 and 100
    if early[2:] != ["0000", "0000"]:
        print("buttons pressed before the scripts press any: " + a[0])
        return 1
    if held[2] == "0000" or held[3] == "0000" or held[2] == held[3]:
        print("each side's own buttons should be on its own port: " + a[99])
        return 1
    print(a[99])
    return 0


def desync(launcher, program, folder):
    port = free_udp_port()
    host = Copy(launcher, program, ["--net-host", str(port)], folder, "host")
    join = Copy(launcher, program, ["--net-join", f"127.0.0.1:{port}"], folder, "join", {"NATIVETM_NET_TEST_POKE": "100"})
    code_j, out_j = join.wait(120)
    code_h, out_h = host.wait(120)
    want = "out of sync at frame 120"
    if code_h != 76 or code_j != 76 or want not in out_h or want not in out_j:
        print(f"expected both to exit 76 naming frame 120; got {code_h} and {code_j}\n"
              f"--- host\n{out_h[-2000:]}\n--- join\n{out_j[-2000:]}")
        return 1
    return 0


def peer_lost(launcher, program, folder):
    port = free_udp_port()
    host = Copy(launcher, program, ["--net-host", str(port), "--frames", "100000"], folder, "host")
    join = Copy(launcher, program, ["--net-join", f"127.0.0.1:{port}", "--frames", "100000"], folder, "join")
    deadline = time.time() + 60
    while "[net] 200 " not in join.text():
        if time.time() > deadline or join.proc.poll() is not None:
            join.kill()
            host.kill()
            print("the joiner never reached frame 200\n" + join.text()[-2000:])
            return 1
        time.sleep(0.05)
    join.kill()
    t0 = time.time()
    try:
        code_h, out_h = host.wait(7)
    except subprocess.TimeoutExpired:
        host.kill()
        print("the host was still running 7 seconds after the other player left")
        return 1
    if code_h != 77 or "stopped responding" not in out_h:
        print(f"expected exit 77, got {code_h} after {time.time() - t0:.1f}s\n{out_h[-2000:]}")
        return 1
    return 0


def nobody_hosting(launcher, program, folder):
    port = free_udp_port()
    t0 = time.time()
    join = Copy(launcher, program, ["--net-join", f"127.0.0.1:{port}"], folder, "join")
    try:
        code, out = join.wait(15)  # gives up after 5; the rest is for a busy machine
    except subprocess.TimeoutExpired:
        join.kill()
        print("still waiting 15 seconds after joining nobody")
        return 1
    if code != 77:
        print(f"expected exit 77, got {code} after {time.time() - t0:.1f}s\n{out[-2000:]}")
        return 1
    return 0


def mods(folder, name, text):
    path = os.path.join(folder, name)
    os.makedirs(path)
    with open(os.path.join(path, "SYSTEM.CNF"), "w", newline="") as f:
        f.write("BOOT = cdrom:\\BIN\\TEST.EXE;1\r\n" + text)
    return path


def mods_off(launcher, disc, folder):
    """One player has a mod: it is ignored, so the match runs in step."""
    port = free_udp_port()
    host = Copy(launcher, disc, ["--net-host", str(port)], folder, "host")
    join = Copy(launcher, disc, ["--net-join", f"127.0.0.1:{port}", "--file-mods", mods(folder, "b", "VMODE = NTSC\r\n")],
                folder, "join")
    code_j, out_j = join.wait(120)
    code_h, out_h = host.wait(120)
    if (code_h != 0 or code_j != 0 or "file mods are off" not in out_j or "replaced" in out_j
            or len(net_lines(out_h)) != 600 or net_lines(out_h) != net_lines(out_j)):
        print(f"exit codes {code_h} and {code_j}\n--- host\n{out_h[-2000:]}\n--- join\n{out_j[-2000:]}")
        return 1
    return 0


def other_game(launcher, program, folder):
    """One player's program was changed: both are told, and nothing starts."""
    changed = os.path.join(folder, "CHANGED.EXE")
    with open(program, "rb") as f:
        data = bytearray(f.read())
    data[-1] ^= 1
    with open(changed, "wb") as f:
        f.write(data)
    port = free_udp_port()
    host = Copy(launcher, program, ["--net-host", str(port)], folder, "host")
    join = Copy(launcher, changed, ["--net-join", f"127.0.0.1:{port}"], folder, "join")
    code_j, out_j = join.wait(30)
    code_h, out_h = host.wait(30)
    want = "different games"
    if code_h == 0 or code_j == 0 or want not in out_h or want not in out_j or net_lines(out_h) or net_lines(out_j):
        print(f"exit codes {code_h} and {code_j}\n--- host\n{out_h[-2000:]}\n--- join\n{out_j[-2000:]}")
        return 1
    return 0


def main():
    mode, launcher, program = sys.argv[1:4]
    with tempfile.TemporaryDirectory() as folder:
        return {"in_sync": in_sync, "desync": desync, "peer_lost": peer_lost,
                "nobody_hosting": nobody_hosting, "mods_off": mods_off,
                "other_game": other_game}[mode](launcher, program, folder)


if __name__ == "__main__":
    sys.exit(main())

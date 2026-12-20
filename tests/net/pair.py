"""Runs two copies of a program through the launcher, connected online.

    pair.py MODE LAUNCHER PROGRAM.exe

MODE is in_sync, desync, peer_lost or nobody_hosting.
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


def start(launcher, program, args, extra_env=None):
    return subprocess.Popen([launcher, "--headless", "--frames", "600"] + args + [program],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                            env=env(**(extra_env or {})))


def net_lines(text):
    return [l for l in text.splitlines() if l.startswith("[net] ")]


def in_sync(launcher, program, folder):
    port = free_udp_port()
    host = start(launcher, program, ["--net-host", str(port), "--input", script(folder, "h.txt", "cross")])
    join = start(launcher, program, ["--net-join", f"127.0.0.1:{port}", "--input", script(folder, "j.txt", "square")])
    out_j, _ = join.communicate(timeout=120)
    out_h, _ = host.communicate(timeout=120)
    if host.returncode != 0 or join.returncode != 0:
        print(f"exit codes {host.returncode} and {join.returncode}\n--- host\n{out_h}\n--- join\n{out_j}")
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
    host = start(launcher, program, ["--net-host", str(port)])
    join = start(launcher, program, ["--net-join", f"127.0.0.1:{port}"], {"NATIVETM_NET_TEST_POKE": "100"})
    out_j, _ = join.communicate(timeout=120)
    out_h, _ = host.communicate(timeout=120)
    want = "out of sync at frame 120"
    if host.returncode != 76 or join.returncode != 76 or want not in out_h or want not in out_j:
        print(f"expected both to exit 76 naming frame 120; got {host.returncode} and {join.returncode}\n"
              f"--- host\n{out_h[-2000:]}\n--- join\n{out_j[-2000:]}")
        return 1
    return 0


def peer_lost(launcher, program, folder):
    port = free_udp_port()
    host = start(launcher, program, ["--net-host", str(port), "--frames", "100000"])
    join = start(launcher, program, ["--net-join", f"127.0.0.1:{port}", "--frames", "100000"])
    for line in join.stdout:
        if line.startswith("[net] 200 "):
            break
    join.kill()
    join.wait()
    t0 = time.time()
    try:
        out_h, _ = host.communicate(timeout=7)
    except subprocess.TimeoutExpired:
        host.kill()
        print("the host was still running 7 seconds after the other player left")
        return 1
    if host.returncode != 77 or "stopped responding" not in out_h:
        print(f"expected exit 77, got {host.returncode} after {time.time() - t0:.1f}s\n{out_h[-2000:]}")
        return 1
    return 0


def nobody_hosting(launcher, program, folder):
    port = free_udp_port()
    t0 = time.time()
    join = start(launcher, program, ["--net-join", f"127.0.0.1:{port}"])
    try:
        out, _ = join.communicate(timeout=7)
    except subprocess.TimeoutExpired:
        join.kill()
        print("still waiting 7 seconds after joining nobody")
        return 1
    if join.returncode != 77:
        print(f"expected exit 77, got {join.returncode} after {time.time() - t0:.1f}s\n{out[-2000:]}")
        return 1
    return 0


def main():
    mode, launcher, program = sys.argv[1:4]
    with tempfile.TemporaryDirectory() as folder:
        return {"in_sync": in_sync, "desync": desync, "peer_lost": peer_lost,
                "nobody_hosting": nobody_hosting}[mode](launcher, program, folder)


if __name__ == "__main__":
    sys.exit(main())

"""Sign-in through a fake Discord, then profiles.

    signin.py SERVER LAUNCHER
"""
import os
import subprocess
import sys
import tempfile
import time
import urllib.request

sys.path.insert(0, os.path.dirname(__file__))
import fake_oauth  # noqa: E402
from hello import start_server  # noqa: E402


def run(launcher, args, folder, name, timeout=60, follow_url=True, names=()):
    """Runs one launcher command; signs in through the fake when it prints a URL,
    and answers with the next of names each time it asks for one."""
    asked = 0
    log = os.path.join(folder, name + ".log")
    env = dict(os.environ, NATIVETM_SIGNIN_URL_ONLY="1")
    with open(log, "w") as out:
        proc = subprocess.Popen([launcher] + args, stdin=subprocess.PIPE, stdout=out, stderr=subprocess.STDOUT, env=env)
        deadline = time.time() + timeout
        followed = False
        while proc.poll() is None and time.time() < deadline:
            text = open(log).read()
            if follow_url and not followed and "[nativetm] sign in at: " in text:
                url = text.split("[nativetm] sign in at: ")[1].split()[0]
                urllib.request.urlopen(url, timeout=10).read()  # follows the redirect to the callback
                followed = True
            if text.count("[nativetm] choose a name") > asked and asked < len(names):
                proc.stdin.write((names[asked] + "\n").encode())
                proc.stdin.flush()
                asked += 1
            time.sleep(0.05)
        if proc.poll() is None:
            proc.kill()
    return proc.wait(), open(log).read()


def main():
    server, launcher = sys.argv[1], sys.argv[2]
    fake, fake_port = fake_oauth.start()
    with tempfile.TemporaryDirectory() as folder:
        proc, port, key = start_server(server, folder,
                                       f"discord_client_id = test-id\ndiscord_client_secret = test-secret\n"
                                       f"auth_url_base = http://127.0.0.1:{fake_port}\n")
        common = ["--server", f"127.0.0.1:{port}", "--server-key", key]
        try:
            pc1, pc2, pc3 = (os.path.join(folder, n) for n in ("pc1", "pc2", "pc3"))
            for d in (pc1, pc2, pc3):
                os.mkdir(d)
            code, out = run(launcher, common + ["--online-data", pc1, "--sign-in", "discord", "--name", "Rivet"],
                            folder, "first")
            if code != 0 or "signed in as Rivet" not in out:
                print(f"first sign-in failed ({code}):\n{out}")
                return 1
            if not os.path.exists(os.path.join(pc1, "online.dat")):
                print("no online.dat saved")
                return 1
            code, out = run(launcher, common + ["--online-data", pc1, "--profile"], folder, "profile", follow_url=False)
            if code != 0 or "Rivet" not in out or "level 1" not in out:
                print(f"profile failed ({code}):\n{out}")
                return 1
            # The same Discord user on another PC gets the same account, with no name asked.
            code, out = run(launcher, common + ["--online-data", pc2, "--sign-in", "discord"], folder, "again")
            if code != 0 or "signed in as Rivet" not in out:
                print(f"second sign-in failed ({code}):\n{out}")
                return 1
            # Someone else can't take the name, whatever its case.
            urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{fake_port}/next_user?u=bob", method="POST"))
            code, out = run(launcher, common + ["--online-data", pc3, "--sign-in", "discord", "--name", "RIVET"],
                            folder, "taken")
            if code == 0 or "taken" not in out:
                print(f"a taken name was accepted ({code}):\n{out}")
                return 1
            # Without --name it asks, and asks again when the name can't be had.
            code, out = run(launcher, common + ["--online-data", pc3, "--sign-in", "discord"], folder, "asked",
                            names=("rivet", "Moth"))
            if code != 0 or "signed in as Moth" not in out or out.count("choose a name") != 2 or "taken" not in out:
                print(f"choosing a name failed ({code}):\n{out}")
                return 1
            # A locked icon is refused.
            code, out = run(launcher, common + ["--online-data", pc1, "--profile-set", "icon=1"], folder, "locked",
                            follow_url=False)
            if code == 0 or "level" not in out:
                print(f"a locked icon was accepted ({code}):\n{out}")
                return 1
            code, out = run(launcher, common + ["--online-data", pc1, "--sign-out"], folder, "out", follow_url=False)
            if code != 0 or os.path.exists(os.path.join(pc1, "online.dat")):
                print(f"sign-out failed ({code}):\n{out}")
                return 1
            print("sign-in, profiles and sign-out work")
        finally:
            proc.kill()
            proc.wait()
            fake.shutdown()
    return 0


if __name__ == "__main__":
    sys.exit(main())

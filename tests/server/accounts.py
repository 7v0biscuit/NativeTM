"""NativeTM's own accounts: a name and a password, with no Discord or GitHub app.

    accounts.py SERVER LAUNCHER
"""
import os
import re
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(__file__))
from hello import start_server  # noqa: E402

PROMPTS = ("choose a name", "choose a password", "type the password again", "enter your name", "enter your password",
           "enter your recovery code")


def run(launcher, args, folder, name, answers=(), timeout=60):
    """Runs one launcher command and types the answers, one for each prompt."""
    log = os.path.join(folder, name + ".log")
    with open(log, "w") as out:
        proc = subprocess.Popen([launcher] + args, stdin=subprocess.PIPE, stdout=out, stderr=subprocess.STDOUT)
        deadline = time.time() + timeout
        asked = 0
        while proc.poll() is None and time.time() < deadline:
            text = open(log).read()
            prompts = sum(text.count("[nativetm] " + p) for p in PROMPTS)
            if prompts > asked:
                if asked < len(answers):
                    proc.stdin.write((answers[asked] + "\n").encode())
                    proc.stdin.flush()
                else:
                    proc.stdin.close()
                asked += 1
            time.sleep(0.02)
        if proc.poll() is None:
            proc.kill()
    return proc.wait(), open(log).read()


def code_in(text):
    found = re.search(r"recovery code: ([0-9A-Z]{4}(?:-[0-9A-Z]{4}){3})\b", text)
    return found.group(1) if found else ""


def main():
    server, launcher = sys.argv[1], sys.argv[2]
    with tempfile.TemporaryDirectory() as folder:
        proc, port, key = start_server(server, folder)
        common = ["--server", f"127.0.0.1:{port}", "--server-key", key]
        pcs = [os.path.join(folder, f"pc{n}") for n in range(5)]
        for d in pcs:
            os.mkdir(d)

        def on(pc, *args, answers=(), label="run"):
            return run(launcher, common + ["--online-data", pcs[pc], *args], folder, label, answers)

        def check(what, ok, out):
            if not ok:
                print(f"{what}:\n{out}")
                sys.exit(1)

        try:
            code, out = on(0, "--sign-in-ways")
            check("the ways to sign in", code == 0 and "name yes, discord no, github no" in out, out)

            # A short password and one typed differently the second time are asked for again.
            code, out = on(0, "--sign-up", answers=("Rivet", "short", "first password", "other password",
                                                    "a good password", "a good password"))
            check("making an account", code == 0 and "signed in as Rivet" in out, out)
            check("the password was printed", "good password" not in out, out)
            first = code_in(out)
            check("no recovery code", first != "", out)
            code, out = on(0, "--profile")
            check("the new account's profile", code == 0 and "Rivet" in out, out)

            # A name that is taken is said before a password is asked for.
            code, out = on(1, "--sign-up", answers=("RIVET", "Moth", "moth password", "moth password"))
            check("a taken name", code == 0 and "taken" in out and "signed in as Moth" in out
                  and out.count("choose a password") == 1, out)

            # Another PC: a wrong password and an unknown name are answered alike.
            code, out = on(2, "--sign-in", "name", answers=("rivet", "wrong password", "Nobody", "a good password",
                                                            "rivet", "a good password"))
            check("signing in elsewhere", code == 0 and "signed in as Rivet" in out
                  and out.count("that name and password don't go together") == 2, out)

            # A new password from the recovery code, however it is typed. PCs signed in before are signed out.
            typed = first.lower().replace("-", " ")
            code, out = on(3, "--recover", answers=("rivet", "AAAA-AAAA-AAAA-AAAA", "x" * 9, "x" * 9,
                                                    "rivet", typed, "the new password", "the new password"))
            second = code_in(out)
            check("recovering", code == 0 and "signed in as Rivet" in out and second not in ("", first), out)
            code, out = on(0, "--profile")
            check("the old sign-in still works", code != 0, out)
            code, out = on(4, "--sign-in", "name", answers=("rivet", "a good password"))
            check("the old password still works", code != 0, out)
            code, out = on(4, "--recover", answers=("rivet", first, "another password", "another password"))
            check("the old recovery code still works", code != 0, out)
            code, out = on(4, "--sign-in", "name", answers=("Rivet", "the new password"))
            check("the new password", code == 0 and "signed in as Rivet" in out, out)

            # Nothing the server keeps gives a password or a code away.
            kept = open(os.path.join(folder, "server.dat")).read()
            for secret in ("a good password", "the new password", first, second, second.replace("-", "")):
                check("the server's file holds a secret", secret not in kept, kept)

            # Guessing has to stop after a while, even with the right one.
            code, out = on(1, "--sign-in", "name", answers=("Moth", "wrong password") * 11 + ("Moth", "moth password"))
            check("guessing went on", code != 0 and "too many tries" in out, out)
            print("accounts with a name and a password work")
        finally:
            proc.kill()
            proc.wait()
    return 0


if __name__ == "__main__":
    sys.exit(main())

"""Friends, messages, pictures and friendly matches, through nativetm-server on
localhost and the line the menu keeps open to it.

    people.py MODE SERVER LAUNCHER AGENT [DUEL_EXE]
    MODE: people | pictures | lossy_pictures | friendly
"""
import os
import queue
import random
import select
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request

sys.path.insert(0, os.path.dirname(__file__))
import fake_oauth  # noqa: E402
from hello import start_server  # noqa: E402
from signin import run as run_cmd  # noqa: E402


class Failed(Exception):
    pass


def check(ok, what):
    if not ok:
        raise Failed(what)


class Agent:
    """One player's menu: what it asks and what it hears."""

    def __init__(self, exe, common, folder, who):
        self.who = who
        self.proc = subprocess.Popen([exe] + common + ["--online-data", folder], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.heard = queue.Queue()
        self.events = []
        self.ready = None
        threading.Thread(target=self.read, daemon=True).start()
        self.wait_ready()

    def read(self):
        for raw in self.proc.stdout:
            self.heard.put(raw.decode().rstrip("\r\n").split("\t"))
        self.heard.put(None)

    def next(self, timeout):
        try:
            line = self.heard.get(timeout=timeout)
        except queue.Empty:
            return []
        check(line is not None, f"{self.who}'s menu line ended")
        if line[0] == "event":
            self.events.append(line[1:])
        elif line[0] == "ready":
            self.ready = line[1]
        elif line[0] == "offline":
            self.ready = None
        return line

    def wait_ready(self, timeout=20):
        end = time.time() + timeout
        while self.ready is None and time.time() < end:
            self.next(0.2)
        check(self.ready is not None, f"{self.who} never got through")

    def ask(self, *words, timeout=40, ok=True):
        """Returns the lines that came before "done"; the reason when ok is False."""
        self.proc.stdin.write(("\t".join(words) + "\n").encode())
        self.proc.stdin.flush()
        out, end = [], time.time() + timeout
        while time.time() < end:
            line = self.next(0.5)
            if not line or line[0] in ("event", "ready", "offline"):
                continue
            if line[0] == "done":
                check(ok, f"{self.who}: {words} should have been refused")
                return out
            if line[0] == "failed":
                check(not ok, f"{self.who}: {words} failed: {line}")
                return line[2]
            out.append(line)
        raise Failed(f"{self.who}: no answer to {words}")

    def wait_event(self, *want, timeout=15):
        end = time.time() + timeout
        while time.time() < end:
            for e in self.events:
                if e[:len(want)] == list(want):
                    self.events.remove(e)
                    return e
            self.next(0.2)
        raise Failed(f"{self.who} never heard {want}; heard {self.events}")

    def person(self, name):
        found = [p[1:] for p in self.ask("people") if p[0] == "person" and p[1] == name]
        return found[0] if found else None

    def close(self):
        if self.proc.poll() is None:
            self.proc.stdin.close()
            try:
                self.proc.wait(5)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                raise Failed(f"{self.who}'s line stayed open after the menu closed")


NAME, TIE, PRESENCE, MINUTES, UNREAD, LEVEL, TIER, RATING, TITLE, COLOUR, HASH = range(11)


def people(world):
    rivet, kestrel, gravel = (world.agent(n) for n in ("Rivet", "Kestrel", "Gravel"))
    found = rivet.ask("find", "KES")
    check(found[0][:3] == ["found", "Kestrel", "none"], f"finding a player: {found}")
    check(found[0][1 + PRESENCE] == "hidden", "strangers don't see who is about")
    check("two letters" in rivet.ask("find", "k", ok=False), "one letter is too little")
    check("nobody is called" in rivet.ask("tie", "add", "Nobody", ok=False), "a name that isn't there")

    # A message from a stranger, three at most without an answer.
    for i in range(3):
        rivet.ask("say", "Kestrel", f"hello {i}")
    check("wait for an answer" in rivet.ask("say", "Kestrel", "hello?", ok=False), "a stranger can't go on")
    check(kestrel.wait_event("message", "Rivet")[2] == "hello 0", "the message arrives with its text")
    check(kestrel.person("Rivet")[UNREAD] == "3", "three unread")
    talk = kestrel.ask("talk", "Rivet")
    check([t[4] for t in talk[:-1]] == ["hello 0", "hello 1", "hello 2"] and talk[0][3] == "them", f"talk: {talk}")
    check(kestrel.person("Rivet")[UNREAD] == "0", "reading them")
    long = "na\u00efve \u2013 " + "x" * 380
    kestrel.ask("say", "Rivet", long)
    check(rivet.ask("talk", "Kestrel")[-2][4] == long, "a long message comes through whole")
    for i in range(12):
        time.sleep(0.15)
        rivet.ask("say", "Kestrel", f"{i} " + "y" * 300) if i % 2 else kestrel.ask("say", "Rivet", f"{i} " + "z" * 300)
    talk = rivet.ask("talk", "Kestrel")
    check([t[4].split()[0] for t in talk[-13:-1]] == [str(i) for i in range(12)], f"a long talk stays in order: {talk}")

    # Friends.
    rivet.ask("tie", "add", "Kestrel")
    kestrel.wait_event("asked", "Rivet")
    check(kestrel.person("Rivet")[TIE] == "asked" and rivet.person("Kestrel")[TIE] == "sent", "asking")
    kestrel.ask("tie", "accept", "Rivet")
    rivet.wait_event("friend", "Kestrel")
    p = rivet.person("Kestrel")
    check(p[TIE] == "friends" and p[PRESENCE] == "online", f"friends see each other: {p}")
    kestrel.close()
    rivet.events.clear()
    end = time.time() + 20
    while rivet.person("Kestrel")[PRESENCE] != "away" and time.time() < end:
        time.sleep(1)
    p = rivet.person("Kestrel")
    check(p[PRESENCE] == "away" and p[MINUTES] == "0", f"closing the menu shows: {p}")
    rivet.wait_event("changed", "Kestrel")
    kestrel = world.agent("Kestrel")
    rivet.wait_event("changed", "Kestrel")

    # Anyone can look at a profile, signed in or not.
    seen = gravel.ask("see", "Rivet")
    check(seen[0][0] == "seen" and seen[0][1 + TIE] == "none" and any(s[0] == "row" and "level 1" in s[1] for s in seen), f"{seen}")
    guest = world.agent(None)
    check(guest.ready == "" and guest.ask("see", "Rivet")[0][1] == "Rivet", "a guest can look")
    check("sign in" in guest.ask("say", "Rivet", "psst", ok=False), "but not write")

    # Blocking.
    kestrel.ask("tie", "block", "Rivet")
    rivet.wait_event("changed", "Kestrel")
    check("aren't taking" in rivet.ask("say", "Kestrel", "hey", ok=False), "blocked")
    check(rivet.ask("find", "Kestrel")[0][1 + TIE] == "none", "the block isn't shown")
    rivet.ask("tie", "report", "Kestrel", "rude\tpicture")
    check("Rivet reported Kestrel: rude" in open(os.path.join(world.folder, "server.dat.reports.txt")).read(), "a report is kept")

    # Everything is there after a restart, and the menus come back by themselves.
    time.sleep(1.3)
    world.restart_server()
    for a in (rivet, kestrel, gravel):
        end = time.time() + 45
        while time.time() < end and not (a.ready is None):
            a.next(0.2)
        a.wait_ready(60)
    check(kestrel.person("Rivet")[TIE] == "blocked", "a block outlives a restart")
    check(len(rivet.ask("talk", "Kestrel")) > 10, "so do messages")

    # A deleted account is gone from everyone's list.
    gravel.ask("tie", "add", "Rivet")
    rivet.wait_event("asked", "Gravel")
    code, out = run_cmd(world.launcher, world.common + ["--online-data", world.pc("Gravel"), "--delete-account"], world.folder, "delete")
    check(code == 0, out)
    rivet.wait_event("changed", "Gravel")
    check(rivet.person("Gravel") is None, "a deleted account is gone")


def gif(frames, side, dice):
    """An animated GIF of noise, so it is as large as its pixels: stored codes, no compression."""
    out = b"GIF89a" + struct.pack("<HHBBB", side, side, 0xF6, 0, 0)
    out += b"".join(bytes(((i * 5) % 256, (i * 11) % 256, (i * 3) % 256)) for i in range(128))
    for _ in range(frames):
        out += b"\x21\xf9\x04\x04" + struct.pack("<H", 6) + b"\0\0" + b"\x2c" + struct.pack("<HHHHB", 0, 0, side, side, 0) + b"\x07"
        bits, count, data = 0, 0, bytearray()
        for n in range(side * side):
            if n % 100 == 0:  # a clear code often enough that codes stay 8 bits wide
                bits |= 128 << count
                count += 8
            bits |= dice.randrange(128) << count
            count += 8
            while count >= 8:
                data.append(bits & 255)
                bits >>= 8
                count -= 8
        data += bytes((129,))
        for i in range(0, len(data), 255):
            out += bytes((len(data[i:i + 255]),)) + bytes(data[i:i + 255])
        out += b"\0"
    return out + b"\x3b"


def pictures(world, megabytes=1.6):
    rivet, kestrel = world.agent("Rivet"), world.agent("Kestrel")
    data = gif(int(megabytes * 1e6 / (200 * 200 * 1.02)), 200, random.Random(5))
    path = os.path.join(world.folder, "sp\u00e4\u00df.gif")
    with open(path, "wb") as f:
        f.write(data)
    tried = rivet.ask("picture-try", path)
    check(os.path.getsize(tried[0][1]) > 100000, "it can be looked at before it is sent")
    start = time.time()
    lines = rivet.ask("picture-set", path)
    took = time.time() - start
    check(lines[-1][0] == "mine" and len(lines[-1][1 + HASH]) == 32, f"sending: {lines[-3:]}")
    picture_hash = lines[-1][1 + HASH]
    kept = [f for f in os.listdir(os.path.join(world.folder, "server.dat.pictures"))]
    check(len(kept) == 1 and kept[0].endswith(".gif"), f"kept: {kept}")
    check(open(os.path.join(world.folder, "server.dat.pictures", kept[0]), "rb").read() == data, "the server keeps the very same file")
    check(kestrel.ask("see", "Rivet")[0][1 + HASH] == picture_hash, "others are told of it")
    start = time.time()
    got = kestrel.ask("picture", "Rivet", picture_hash)
    print(f"{len(data) / 1e6:.1f} MB: sent in {took:.2f} s, fetched in {time.time() - start:.2f} s")
    check(got[0][2] == picture_hash and open(got[0][3], "rb").read(8) == b"NTMPIC01", f"fetching: {got}")
    check(open(got[0][3], "rb").read() == open(tried[0][1], "rb").read(), "both see the same frames")
    start = time.time()
    kestrel.ask("picture", "Rivet", picture_hash)
    check(time.time() - start < 1, "the second time it is on this PC already")
    if world.lossy:
        return

    # What isn't a picture, or is too big, is refused before anything is sent.
    bad = os.path.join(world.folder, "bad.png")
    with open(bad, "wb") as f:
        f.write(b"MZ this is a program" * 50)
    check("PNG, JPG or GIF" in rivet.ask("picture-set", bad, ok=False), "a file that isn't a picture")
    with open(bad, "wb") as f:
        f.write(data[:13] + b"\0" * (3 << 20))
    check("takes up to 2 MB" in rivet.ask("picture-set", bad, ok=False), "a file that is too big")
    check("can't be read" in rivet.ask("picture-set", bad + ".none", ok=False), "a file that isn't there")
    check(kestrel.ask("picture", "Kestrel", "-")[0][2] == "-", "someone without a picture")

    # The owner of the server can take a picture away by deleting the file.
    os.remove(os.path.join(world.folder, "server.dat.pictures", kept[0]))
    check(kestrel.ask("see", "Rivet")[0][1 + HASH] == "-", "a deleted picture is gone")
    rivet.ask("picture-set", path)
    rivet.ask("picture-clear")
    check(os.listdir(os.path.join(world.folder, "server.dat.pictures")) == [], "and so is one its player took down")


def friendly(world):
    from ranked import kill, script
    names = ("Rivet", "Kestrel")
    pools = {}
    for i, n in enumerate(names):
        with open(os.path.join(world.pc(n), "input.txt"), "w") as f:
            f.write(script(2 + 2 * i))  # Kestrel presses more, and wins
        pools[n] = os.path.join(world.pc(n), "pool.txt")
        with open(pools[n], "w") as f:
            f.write("game duel\ntitle Test duel\ndisc d1\nlevels Dockyard, Quarry\nmenu wait 5\n")
            f.writelines(f"arg {a}\n" for a in [world.launcher, "--headless", "--input", os.path.join(world.pc(n), "input.txt"), world.duel])

    def match(name, *how):
        log = open(os.path.join(world.folder, f"match-{name}-{time.time()}.log"), "w+")
        p = subprocess.Popen([world.launcher] + world.common + ["--online-data", world.pc(name), "--ranked-pool", pools[name]] + list(how),
                             stdout=log, stderr=subprocess.STDOUT, start_new_session=(os.name == "posix"))
        world.matches.append((p, log))
        return p, lambda: open(log.name).read()

    def ends(p, text, seconds=60):
        end = time.time() + seconds
        while p.poll() is None and time.time() < end:
            time.sleep(0.05)
        if p.poll() is None:
            kill(p)
            raise Failed("a match client never ended:\n" + text())
        return p.returncode

    p, text = match("Rivet", "--invite", "Kestrel")
    check(ends(p, text) == 1 and "Kestrel isn't online" in text(), text())
    rivet, kestrel = world.agent("Rivet"), world.agent("Kestrel")
    p, text = match("Rivet", "--invite", "Kestrel")
    kestrel.wait_event("invite", "Rivet")
    kestrel.ask("no", "Rivet")
    check(ends(p, text) == 1 and "Kestrel can't play now" in text(), text())
    p, text = match("Rivet", "--invite", "Kestrel")
    kestrel.wait_event("invite", "Rivet")
    kill(p)  # Rivet changes their mind
    kestrel.events.clear()
    kestrel.wait_event("invite-over", "Rivet")
    q, qt = match("Kestrel", "--join", "Rivet")
    check(ends(q, qt) == 1 and "isn't waiting any more" in qt(), qt())

    p, text = match("Rivet", "--invite", "Kestrel")
    kestrel.wait_event("invite", "Rivet")
    q, qt = match("Kestrel", "--join", "Rivet")
    check(ends(p, text) == 0 and ends(q, qt) == 0, text() + "\n---\n" + qt())
    check("lobby of 2 players: friendly" in text() and "Kestrel beat Rivet (friendly)" in text(), text())
    check("you: friendly; level 1 to 1, 40 XP; +40 XP: match 40" in text(), text())
    check("you: friendly; level 1 to 1, 50 XP; +50 XP: match 40 + win 10" in qt(), qt())
    rows = rivet.ask("see", "Kestrel")
    check(not any("rating" in r[1] for r in rows if r[0] == "row"), f"a friendly match moves no rating: {rows}")


class Lossy:
    """Passes packets on between players and the server, and loses some."""

    def __init__(self, port, lose):
        self.server = ("127.0.0.1", port)
        self.front = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.front.bind(("127.0.0.1", 0))
        self.port = self.front.getsockname()[1]
        self.lose, self.dice, self.backs = lose, random.Random(3), {}
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            ready, _, _ = select.select([self.front] + list(self.backs.values()), [], [], 1)
            for s in ready:
                try:
                    data, who = s.recvfrom(2048)
                except OSError:
                    continue
                if self.dice.random() < self.lose:
                    continue
                if s is self.front:
                    if who not in self.backs:
                        back = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                        back.bind(("127.0.0.1", 0))
                        self.backs[who] = back
                    self.backs[who].sendto(data, self.server)
                else:
                    self.front.sendto(data, next(k for k, v in self.backs.items() if v is s))


class World:
    def __init__(self, folder, server, launcher, agent, duel, mode):
        self.folder, self.server, self.launcher, self.agent_exe, self.duel = folder, server, launcher, agent, duel
        self.agents, self.matches = [], []
        self.fake, fake_port = fake_oauth.start()
        self.proc, port, key = start_server(server, folder, "discord_client_id = test-id\ndiscord_client_secret = test-secret\n"
                                            f"auth_url_base = http://127.0.0.1:{fake_port}\npicture_limit_mb = 2\n")
        self.common = ["--server", f"127.0.0.1:{port}", "--server-key", key]
        for n in ("Rivet", "Kestrel", "Gravel"):
            os.mkdir(self.pc(n))
            urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{fake_port}/next_user?u={n}", method="POST"))
            code, out = run_cmd(launcher, self.common + ["--online-data", self.pc(n), "--sign-in", "discord", "--name", n], folder, "in-" + n)
            check(code == 0, out)
        self.lossy = mode == "lossy_pictures"
        if self.lossy:
            self.common[1] = f"127.0.0.1:{Lossy(port, 0.05).port}"

    def pc(self, name):
        return os.path.join(self.folder, f"pc-{name}")

    def agent(self, name):
        if name is None:
            os.makedirs(self.pc("guest"), exist_ok=True)
        a = Agent(self.agent_exe, self.common, self.pc(name or "guest"), name or "a guest")
        check(a.ready == (name or ""), f"signed in as {a.ready}, not {name}")
        self.agents.append(a)
        return a

    def restart_server(self):
        self.proc.kill()
        self.proc.wait()
        time.sleep(0.5)
        self.proc = subprocess.Popen([self.server, "--config", os.path.join(self.folder, "server.conf"), "--now", "1798761600"],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def close(self):
        for p, log in self.matches:
            if p.poll() is None:
                p.kill()
            p.wait()
            log.close()
        for a in self.agents:
            if a.proc.poll() is None:
                a.proc.kill()
            a.proc.wait()
        self.proc.kill()
        self.proc.wait()
        self.fake.shutdown()


def main():
    mode, server, launcher, agent = sys.argv[1:5]
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        world = None
        try:
            world = World(folder, server, launcher, agent, sys.argv[5] if len(sys.argv) > 5 else "", mode)
            {"people": people, "pictures": pictures, "lossy_pictures": pictures, "friendly": friendly}[mode](world)
        except Failed as e:
            print(f"FAILED: {e}")
            print(open(os.path.join(folder, "server.log")).read()[-3000:])
            return 1
        finally:
            if world:
                world.close()
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())

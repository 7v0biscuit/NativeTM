"""Leaderboards and seasons: the ranked board lists placed players (10+
ranked matches this season) by rating, the level board everyone by XP, in
pages of 20; a new season gives badges, resets ratings and keeps the old
season's board readable.

    boards.py SERVER LAUNCHER
"""
import os
import re
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(__file__))
from hello import free_udp_port  # noqa: E402

SEASON1 = 1798761600  # 2027-01-01
SEASON2 = 1806537600  # 2027-04-01

# name, xp, (rating, matches, wins, losses, best tier) for duel or None
PLAYERS = [
    ("Road Warden", 5000, (1200, 12, 8, 4, 3)),
    ("Kestrel", 900, (1350, 15, 11, 4, 4)),
    ("Rivet", 20000, (1500, 9, 9, 0, 0)),  # not placed: 9 matches
    ("Mr_Blaze-2", 0, (950, 10, 4, 6, 2)),
    ("Gravel", 100, None),
] + [(f"Filler {i:02d}", i, None) for i in range(1, 23)]


def write_store(path):
    with open(path, "w") as f:
        f.write("NTMSTORE 1\nseason\t1\n")
        for i, (name, xp, duel) in enumerate(PLAYERS, start=1):
            f.write(f"account\t{i}\tdiscord\tuser{i}\t{name}\t0\t0\t0\t{xp}\t-1\n")
            if duel:
                f.write(f"game\t{i}\tduel\t" + "\t".join(str(v) for v in duel) + "\n")


def start(folder, now):
    port = free_udp_port()
    conf = os.path.join(folder, "server.conf")
    with open(conf, "w") as f:
        f.write(f"port = {port}\ndata = {folder}/server.dat\nkey = {folder}/server.key\nranked_games = duel\n")
    log = open(os.path.join(folder, "server.log"), "a")
    proc = subprocess.Popen([SERVER, "--config", conf, "--now", str(now)], stdout=log, stderr=subprocess.STDOUT)
    key = None
    for _ in range(200):
        text = open(os.path.join(folder, "server.log")).read()
        keys = [l.split()[-1] for l in text.splitlines() if l.startswith("[server] public key ")]
        if keys and text.count("ready on UDP port") > STARTS[0]:
            STARTS[0] += 1
            return proc, ["--server", f"127.0.0.1:{port}", "--server-key", keys[-1]]
        time.sleep(0.05)
    proc.kill()
    raise SystemExit("the server didn't start:\n" + open(os.path.join(folder, "server.log")).read())


def cmd(common, args):
    p = subprocess.run([LAUNCHER] + common + args, capture_output=True, text=True, timeout=60)
    return p.returncode, p.stdout + p.stderr


def names(out):
    return [m.group(1) for m in re.finditer(r"^\s*\d+\. (.+?)\s{2,}", out, re.M)]


def check(what, ok, out):
    if not ok:
        print(f"FAIL {what}\n{out}")
        sys.exit(1)
    print(f"ok   {what}")


SERVER, LAUNCHER = sys.argv[1], sys.argv[2]
STARTS = [0]
with tempfile.TemporaryDirectory() as folder:
    write_store(os.path.join(folder, "server.dat"))
    proc, common = start(folder, SEASON1 + 86400)
    try:
        code, out = cmd(common, ["--leaderboard", "ranked:duel"])
        check("ranked board: placed players by rating", code == 0 and names(out) == ["Kestrel", "Road Warden",
                                                                                    "Mr_Blaze-2"], out)
        check("ranked board shows ratings and tiers", "rating 1350" in out and "Platinum" in out, out)
        code, out = cmd(common, ["--leaderboard", "level"])
        want = ["Rivet", "Road Warden", "Kestrel", "Gravel"] + [f"Filler {i:02d}" for i in range(22, 6, -1)]
        check("level board: everyone by XP, 20 a page", code == 0 and names(out) == want, out)
        code, out = cmd(common, ["--leaderboard", "level", "--page", "2"])
        check("level board page 2", code == 0 and names(out) == [f"Filler {i:02d}" for i in range(6, 0, -1)] +
              ["Mr_Blaze-2"], out)
        code, out = cmd(common, ["--leaderboard", "ranked:nothing"])
        check("an unknown game's board is refused", code != 0, out)
    finally:
        proc.kill()
        proc.wait()
    # A new season: badges for the placed, ratings halfway back to 1000.
    proc, common = start(folder, SEASON2 + 60)
    try:
        code, out = cmd(common, ["--leaderboard", "ranked:duel"])
        check("the new season's board starts empty", code == 0 and names(out) == [], out)
        code, out = cmd(common, ["--leaderboard", "ranked:duel", "--season", "1"])
        check("last season's board stays readable", code == 0 and names(out) == ["Kestrel", "Road Warden",
                                                                                 "Mr_Blaze-2"]
              and "rating 1350" in out, out)
        code, out = cmd(common, ["--profile", "Kestrel"])
        check("ratings reset halfway to 1000", code == 0 and "duel: rating 1175," in out, out)
        check("a badge for the best tier reached", "badge: season 1, duel, Platinum" in out, out)
        code, out = cmd(common, ["--profile", "Mr_Blaze-2"])
        check("ratings below 1000 come back up", "duel: rating 975," in out and "badge: season 1, duel, Silver" in out,
              out)
        code, out = cmd(common, ["--profile", "Rivet"])
        check("no badge without a placement", "duel: rating 1250," in out and "badge:" not in out, out)
    finally:
        proc.kill()
        proc.wait()
    # Starting again in the same season changes nothing.
    proc, common = start(folder, SEASON2 + 120)
    try:
        code, out = cmd(common, ["--profile", "Kestrel"])
        check("a season ends only once", "duel: rating 1175," in out and out.count("badge:") == 1, out)
    finally:
        proc.kill()
        proc.wait()
print("leaderboards and seasons work")

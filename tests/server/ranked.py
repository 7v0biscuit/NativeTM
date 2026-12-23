"""Ranked play: lobbies, brackets and relayed matches with the duel test
program, through nativetm-server on localhost.

    ranked.py MODE SERVER LAUNCHER DUEL_EXE
    MODE: eight | four_after_wait | forfeit | disagree | long_wait | restart
    long_wait: the lobby takes 25 s to form, longer than a silent server would be allowed
    restart: the server restarts while everyone waits; they join the queue again

Each player presses Cross a different number of times in every match, so the
winner of each match is known: the one who presses more.
"""
import math
import os
import re
import signal
import subprocess
import sys
import tempfile
import time
import urllib.request

sys.path.insert(0, os.path.dirname(__file__))
import fake_oauth  # noqa: E402
from hello import start_server  # noqa: E402
from signin import run as run_cmd  # noqa: E402

LEVELS = ["Dockyard", "-", "Old Town", "Quarry"]  # the second is locked
NAMES = ["Road Warden", "Kestrel", "Rivet", "Mr_Blaze-2", "Gravel", "Sparkplug", "Tin Lizzie", "Nightjar"]


def script(presses):
    lines = []
    for j in range(presses):
        f = 30 + 20 * j
        lines += [f"{f} p1 cross", f"{f + 4} p1 none"]
    return "\n".join(lines) + "\n"


def elo(w, l, w_played, l_played):
    """Each side moves by their own K: 48 while being placed, then 32."""
    upset = 1.0 - 1.0 / (1.0 + 10 ** ((l - w) / 400.0))
    def move(played):
        return max(1, int(math.floor((48.0 if played < 10 else 32.0) * upset + 0.5)))
    return w + move(w_played), l - move(l_played)


def level(xp):
    lv, need = 1, 600
    while xp >= need:
        xp -= need
        lv += 1
        need = 500 + 100 * lv
    return lv


def ranked_command(launcher, common, pc, duel_exe):
    """The ranked queue: through the player with the disc, or straight with a
    list of two games (both the test program), so the draw has a choice."""
    options = ["--headless", "--input", os.path.join(pc, "input.txt")]
    if duel_exe.endswith(".cue"):
        return [launcher] + common + ["--online-data", pc, "--ranked"] + options + [duel_exe]
    pool = os.path.join(pc, "pool.txt")
    with open(pool, "w") as f:
        for game in ("duel", "duel2"):
            f.write(f"game {game}\ntitle Test {game}\ndisc d1\nlevels {', '.join(LEVELS)}\nmenu wait 5\n")
            f.writelines(f"arg {a}\n" for a in [launcher] + options + [duel_exe])
    return [launcher] + common + ["--online-data", pc, "--ranked-pool", pool]


def kill(proc):
    if proc.poll() is not None:
        return
    if os.name == "posix":
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
    else:
        proc.kill()


def main():
    mode, server, launcher, duel_exe = sys.argv[1:5]
    count = 8 if mode == "eight" else 4
    wait = {"eight": 60, "long_wait": 25, "restart": 12}.get(mode, 2)
    fake, fake_port = fake_oauth.start()
    # Windows can't delete a file another process still has open, and a killed
    # player's game copy may hold its log for a moment: cleanup is best effort.
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        proc, port, key = start_server(server, folder,
                                       f"discord_client_id = test-id\ndiscord_client_secret = test-secret\n"
                                       f"auth_url_base = http://127.0.0.1:{fake_port}\nqueue_wait = {wait}\n")
        common = ["--server", f"127.0.0.1:{port}", "--server-key", key]
        players = []
        handles = []  # log files the processes write to, closed at the end
        try:
            for i in range(count):
                pc = os.path.join(folder, f"pc{i}")
                os.mkdir(pc)
                urllib.request.urlopen(urllib.request.Request(
                    f"http://127.0.0.1:{fake_port}/next_user?u=user{i}", method="POST"))
                code, out = run_cmd(launcher, common + ["--online-data", pc, "--sign-in", "discord", "--name",
                                                        NAMES[i]], folder, f"signin{i}")
                if code != 0:
                    print(f"sign-in {i} failed:\n{out}")
                    return 1
                with open(os.path.join(pc, "input.txt"), "w") as f:
                    f.write(script(i + 1))  # player i presses i + 1 times
            for i in range(count):
                pc = os.path.join(folder, f"pc{i}")
                log = open(os.path.join(folder, f"ranked{i}.log"), "w")
                handles.append(log)
                env = dict(os.environ)
                if mode == "disagree" and i == 0:
                    env["NATIVETM_TEST_FLIP_RESULT"] = "1"
                p = subprocess.Popen(ranked_command(launcher, common, pc, duel_exe),
                                     stdout=log, stderr=subprocess.STDOUT, env=env,
                                     start_new_session=(os.name == "posix"))
                players.append(p)
                time.sleep(0.3)  # join in order, so seeding (all ratings equal) follows it
            victim = count - 1  # presses most: would win every match
            killed = False
            restarted = False
            deadline = time.time() + 240
            while time.time() < deadline:
                if all(p.poll() is not None for i, p in enumerate(players) if not (killed and i == victim)):
                    break
                if mode == "restart" and not restarted:
                    logs_now = [open(os.path.join(folder, f"ranked{i}.log")).read() for i in range(count)]
                    if all("waiting for players" in t for t in logs_now):
                        proc.kill()
                        proc.wait()
                        time.sleep(1.0)
                        slog_file = open(os.path.join(folder, "server.log"), "a")
                        handles.append(slog_file)
                        proc = subprocess.Popen([server, "--config", os.path.join(folder, "server.conf"), "--now",
                                                 "1798761600"], stdout=slog_file, stderr=subprocess.STDOUT)
                        restarted = True
                if mode == "forfeit" and not killed:
                    text = open(os.path.join(folder, f"ranked{victim}.log")).read()
                    if "[nativetm] ranked: match " in text and " against " in text:
                        kill(players[victim])  # its first match has just started
                        killed = True
                time.sleep(0.2)
            for p in players:
                kill(p)
            logs = [open(os.path.join(folder, f"ranked{i}.log")).read() for i in range(count)]
            slog = open(os.path.join(folder, "server.log")).read()
            for i, p in enumerate(players):
                if killed and i == victim:
                    continue
                if p.returncode != 0:
                    print(f"player {NAMES[i]} exited {p.returncode}:\n{logs[i]}\n--- server:\n{slog}")
                    return 1
            # Every counted result: "[server] ranked: match N: A beat B" (with " (forfeit)" maybe).
            results = re.findall(r"\[server\] ranked: match (\d+): (.+?) beat (.+?)( \(forfeit\))?\n", slog)
            voids = re.findall(r"\[server\] ranked: match (\d+) void", slog)
            replays = re.findall(r"\[server\] ranked: match (\d+) replayed", slog)
            presses = {NAMES[i]: i + 1 for i in range(count)}
            expected_matches = count - 1
            if len(results) + len(voids) != expected_matches:
                print(f"expected {expected_matches} matches, got {len(results)} results, {len(voids)} voids\n{slog}")
                return 1
            for m, w, l, forfeit in results:
                if forfeit:
                    if mode != "forfeit" or l != NAMES[victim]:
                        print(f"unexpected forfeit in match {m}: {w} beat {l}\n{slog}")
                        return 1
                elif presses[w] < presses[l]:
                    print(f"match {m}: {w} beat {l} but pressed less\n{slog}")
                    return 1
            if mode == "restart":
                rejoined = [i for i in range(count) if "joining the queue again" in logs[i]]
                if not restarted or len(rejoined) != count:
                    print(f"every player should have rejoined after the restart (did: {rejoined})\n{slog}")
                    return 1
            if mode == "forfeit" and not any(f and l == NAMES[victim] for m, w, l, f in results):
                print(f"the player who left didn't lose by forfeit\n{slog}")
                return 1
            if mode == "disagree":
                if not voids or not replays or voids[0] != replays[0]:
                    print(f"expected the disagreeing match to be replayed once, then voided\n{slog}")
                    return 1
                if any(NAMES[0] in (w, l) for m, w, l, f in results):
                    print(f"a match whose results disagreed was counted\n{slog}")
                    return 1
            else:
                if voids:
                    print(f"unexpected void\n{slog}")
                    return 1
            # Both players of a match got the same draw, from the games and levels there are.
            draws = {}
            for i, text in enumerate(logs):
                for m, draw in re.findall(r"ranked: match (\d+) against .*\n\[nativetm\] ranked: the draw: (.+)", text):
                    draws.setdefault(m, set()).add(draw.strip())
            for m, seen in draws.items():
                if len(seen) != 1 or not re.search(r", (%s)$" % "|".join(n for n in LEVELS if n != "-"), list(seen)[0]):
                    print(f"match {m}: the players' draws were {seen}\n{slog}")
                    return 1
            if len(draws) != expected_matches:
                print(f"expected a draw for each of {expected_matches} matches, saw {draws}")
                return 1
            # The copies' progress reaches the player as it happens.
            if not duel_exe.endswith(".cue") and not any("menus: in the match" in t for t in logs):
                print(f"no copy said it got to the match:\n{logs[0]}")
                return 1
            # Ratings, XP, levels and match counts follow the rules, replayed in order.
            rating = {n: 1000 for n in NAMES[:count]}
            xp = {n: 0 for n in NAMES[:count]}
            played = {n: 0 for n in NAMES[:count]}
            streak = {n: 0 for n in NAMES[:count]}
            winners = set()
            final_id = max(int(m) for m in [r[0] for r in results] + voids)
            for m, w, l, f in results:
                final = int(m) == final_id
                streak[w] += 1
                streak[l] = 0
                xp[w] += 150 + (200 if final else 0) + (150 if streak[w] == 1 and w not in winners else 0)
                xp[w] += 25 * (min(streak[w], 5) - 1)
                xp[w] += 50 if rating[l] - rating[w] >= 100 and not f else 0
                xp[l] += 0 if f else 100 + (100 if final else 0)
                winners.add(w)
                rating[w], rating[l] = elo(rating[w], rating[l], played[w], played[l])
                played[w] += 1
                played[l] += 1
                xp[w] += 100 if played[w] == 3 else 0  # the day's third match
                xp[l] += 100 if played[l] == 3 and not f else 0
            for i in range(count):
                n = NAMES[i]
                if killed and i == victim:
                    continue
                code, out = run_cmd(launcher, common + ["--online-data", os.path.join(folder, f"pc{i}"), "--profile"],
                                    folder, f"profile{i}", follow_url=False)
                want_row = f"ranked: rating {rating[n]},"
                want_level = f"level {level(xp[n])}  ({xp[n]} XP)"
                if played[n] and (want_row not in out or f"{played[n]} ranked matches" not in out):
                    print(f"{n}: expected '{want_row}' and {played[n]} matches:\n{out}\n{slog}")
                    return 1
                if want_level not in out:
                    print(f"{n}: expected '{want_level}':\n{out}")
                    return 1
                today = f"today: {played[n]} ranked matches, first win {'done' if n in winners else 'open'}"
                if today not in out:
                    print(f"{n}: expected '{today}':\n{out}")
                    return 1
            # Standings: the server names the champion, and every player who stayed sees it.
            won_by = re.findall(r"\[server\] ranked: lobby \d+ finished, won by (.+)\n", slog)
            champion = won_by[0] if won_by else None
            if champion is None:
                print(f"the lobby never finished\n{slog}")
                return 1
            if champion in NAMES[:count]:
                code, out = run_cmd(launcher, common + ["--online-data", os.path.join(folder, f"pc{NAMES.index(champion)}"), "--profile"],
                                    folder, "champion", follow_url=False)
                if "honours: 1 lobbies won" not in out:
                    print(f"{champion} won the lobby, but their profile doesn't say so:\n{out}")
                    return 1
            # A void lets the higher seed through: with the disagreeing player seeded first, they win every void.
            if mode == "disagree" and champion != NAMES[0]:
                print(f"after voids the top seed should go through, but {champion} won\n{slog}")
                return 1
            for i in range(count):
                if killed and i == victim:
                    continue
                if f"[nativetm] ranked: 1. {champion}" not in logs[i]:
                    print(f"{NAMES[i]} didn't see {champion} win the lobby:\n{logs[i]}")
                    return 1
            if mode in ("eight", "four_after_wait") and champion != NAMES[count - 1]:
                print(f"{NAMES[count - 1]} pressed most but {champion} won\n{slog}")
                return 1
            print(f"{mode}: {len(results)} results, {len(voids)} voids, champion {champion}")
        finally:
            for p in players:
                kill(p)
                p.wait()
            proc.kill()
            proc.wait()
            for h in handles:
                h.close()
            fake.shutdown()
    return 0


if __name__ == "__main__":
    sys.exit(main())

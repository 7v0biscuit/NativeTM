"""tools/server/setup-linux.sh, with a folder instead of / and stand-ins for
GitHub and systemctl: set up, bring over a server, update, go back, back up.

    setup_linux.py SCRIPT
"""
import hashlib
import http.server
import io
import json
import os
import subprocess
import sys
import tempfile
import threading
import zipfile

release = {"tag": "v1", "body": "#!/bin/sh\necho one\n", "digest": None}


def package():
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as z:
        for name, body in (("server/nativetm-server", release["body"]), ("NativeTM", "the player")):
            z.writestr(zipfile.ZipInfo(f"NativeTM-{release['tag']}-linux-x64/{name}"), body)  # always the same bytes
    return out.getvalue()


class GitHub(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        data = package()
        if self.path == "/releases":
            digest = release["digest"] or "sha256:" + hashlib.sha256(data).hexdigest()
            url = f"http://127.0.0.1:{self.server.server_address[1]}/zip"
            data = json.dumps([{"tag_name": release["tag"], "assets": [
                {"name": "x-windows-x64.zip", "browser_download_url": "http://127.0.0.1:1/", "digest": digest},
                {"name": f"NativeTM-{release['tag']}-linux-x64.zip", "browser_download_url": url, "digest": digest}]}]).encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


def main():
    script = sys.argv[1]
    github = http.server.ThreadingHTTPServer(("127.0.0.1", 0), GitHub)
    threading.Thread(target=github.serve_forever, daemon=True).start()
    with tempfile.TemporaryDirectory() as root:
        bin_dir = os.path.join(root, "bin")
        os.mkdir(bin_dir)
        with open(os.path.join(bin_dir, "systemctl"), "w") as f:
            f.write(f"#!/bin/sh\necho \"$*\" >> {root}/calls\n"
                    f"case \"$1\" in is-active) ! grep -q BROKEN {root}/opt/nativetm-server/nativetm-server;; esac\n")
        os.chmod(os.path.join(bin_dir, "systemctl"), 0o755)
        env = dict(os.environ, NATIVETM_ROOT=root, NATIVETM_WAIT="0", NATIVETM_API=f"http://127.0.0.1:{github.server_address[1]}/releases",
                   PATH=bin_dir + ":" + os.environ["PATH"], no_proxy="127.0.0.1")
        app, data = os.path.join(root, "opt/nativetm-server"), os.path.join(root, "var/lib/nativetm-server")

        def setup(*args, ok=True):
            p = subprocess.run(["bash", script, *args], env=env, capture_output=True, text=True, timeout=60)
            out = p.stdout + p.stderr
            assert (p.returncode == 0) == ok, f"{args}: exit {p.returncode}\n{out}"
            return out

        def installed():
            return open(os.path.join(app, "nativetm-server")).read()

        old = os.path.join(root, "old")
        os.mkdir(old)
        assert "no .key file" in setup("--from", old, ok=False)
        for name, text in {"server.conf": "port = 47631\r\ndiscord_client_id = 12\r\n", "nativetm-server.key": "ab" * 32 + "\r\n",
                           "nativetm-server.dat": "NTMSTORE 1\n", "nativetm-server.dat.social": "NTMSOCIAL 1\n",
                           "nativetm-server.exe": "a program"}.items():
            with open(os.path.join(old, name), "w", newline="") as f:
                f.write(text)
        os.mkdir(os.path.join(old, "nativetm-server.dat.pictures"))
        open(os.path.join(old, "nativetm-server.dat.pictures", "1.gif"), "w").close()
        out = setup("--from", old)
        assert "nobody can sign in" not in out, out
        assert installed() == release["body"] and open(os.path.join(app, "version")).read().strip() == "v1"
        assert open(os.path.join(data, "nativetm-server.key"), newline="").read() == "ab" * 32 + "\n"
        assert os.path.exists(os.path.join(data, "nativetm-server.dat.pictures", "1.gif"))
        assert not os.path.exists(os.path.join(data, "nativetm-server.exe"))
        units = os.path.join(root, "etc/systemd/system")
        assert "Restart=always" in open(os.path.join(units, "nativetm-server.service")).read()
        assert "enable nativetm-server nativetm-server-update.timer" in open(os.path.join(root, "calls")).read()
        assert "already" in setup("--from", old, ok=False), "a second server never replaces the first"

        assert "up to date" in setup("--update")
        assert len(os.listdir(os.path.join(data, "backups"))) == 1
        release.update(tag="v2", body="#!/bin/sh\necho two\n")
        assert "updated to v2" in setup("--update") and installed() == release["body"]
        good = release["body"]
        release.update(tag="v3", body="BROKEN")
        out = setup("--update", ok=False)
        assert "went back" in out and installed() == good, out + installed()
        assert "up to date" in setup("--update"), "a release that didn't run isn't tried every day"
        release.update(tag="v4", body="#!/bin/sh\necho four\n", digest="sha256:" + "0" * 64)
        assert "damaged" in setup("--update", ok=False) and installed() == good
        release.update(digest=None)
        assert "updated to v4" in setup("--update")
        for day in range(10, 20):
            open(os.path.join(data, "backups", f"2020-01-{day}.tar.gz"), "w").close()
        setup("--update")
        assert len(os.listdir(os.path.join(data, "backups"))) == 7, "a week of backups"

        setup("--remove")
        assert not os.path.exists(app) and os.path.exists(os.path.join(data, "nativetm-server.key")), "removing keeps the data"
    print("ok")


if __name__ == "__main__":
    main()

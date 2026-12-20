"""A stand-in for Discord's and GitHub's sign-in, for the server tests.

GET  /<provider>/authorize?redirect_uri=..&state=..  -> redirects back with a code
POST /<provider>/token   (code=..)                   -> {"access_token": ...}
GET  /<provider>/user    (Authorization: Bearer ..)  -> {"id": ...}
POST /next_user?u=NAME   sets who the next sign-in is.
"""
import json
import threading
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


class State:
    next_user = "alice"
    codes = {}    # code -> user
    tokens = {}   # token -> user
    counter = 0
    lock = threading.Lock()


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, code, body, headers=None):
        data = body.encode() if isinstance(body, str) else body
        self.send_response(code)
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        url = urllib.parse.urlparse(self.path)
        q = dict(urllib.parse.parse_qsl(url.query))
        parts = url.path.strip("/").split("/")
        if len(parts) == 2 and parts[1] == "authorize":
            with State.lock:
                State.counter += 1
                code = f"code{State.counter}"
                State.codes[code] = State.next_user
            target = q["redirect_uri"] + "?" + urllib.parse.urlencode({"code": code, "state": q.get("state", "")})
            self.reply(302, "", {"Location": target})
        elif len(parts) == 2 and parts[1] == "user":
            token = self.headers.get("Authorization", "").replace("Bearer ", "").replace("token ", "")
            user = State.tokens.get(token)
            if not user:
                self.reply(401, "{}")
                return
            ident = ("d-" if parts[0] == "discord" else "") + user
            body = {"id": ident} if parts[0] == "discord" else {"id": abs(hash(user)) % 100000}
            self.reply(200, json.dumps(body), {"Content-Type": "application/json"})
        else:
            self.reply(404, "{}")

    def do_POST(self):
        url = urllib.parse.urlparse(self.path)
        length = int(self.headers.get("Content-Length", "0"))
        form = dict(urllib.parse.parse_qsl(self.rfile.read(length).decode()))
        parts = url.path.strip("/").split("/")
        if url.path == "/next_user":
            State.next_user = dict(urllib.parse.parse_qsl(url.query))["u"]
            self.reply(200, "ok")
        elif len(parts) == 2 and parts[1] == "token":
            user = State.codes.pop(form.get("code", ""), None)
            if not user or form.get("client_secret") != "test-secret":
                self.reply(400, json.dumps({"error": "invalid_grant"}))
                return
            token = "tok-" + form["code"]
            State.tokens[token] = user
            self.reply(200, json.dumps({"access_token": token, "token_type": "Bearer"}),
                       {"Content-Type": "application/json"})
        else:
            self.reply(404, "{}")


def start():
    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server, server.server_address[1]

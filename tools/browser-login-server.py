#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A pretend web site with logins for tools/browser-host-test.sh (docs/d82-browser.md section 17): the ways real sites
log a user in with JavaScript, made generic (no site's code; fake users only). It serves PAGES (the test pages) over
plain HTTP on a free port of 127.0.0.1, writes the port into DIR/port, logs every request into DIR/http.log and ends
when its parent's test closes its standard input.

  browser-login-server.py DIR PAGES

One line a request in http.log: METHOD PATH STATUS ct=N (how many Content-Type headers) cookie=SENT; for POSTs also
type=THE CONTENT TYPE and body=THE BODY. The fake user: name "testare", password "hemligt1", shown as "Testa Testsson".

  POST /api/login        JSON {"user", "password"} (one Content-Type, application/json): 200 {"ok", "name"} and a
                         session cookie sid (Path=/, HttpOnly, SameSite=Lax); a wrong password 401 {"error"}
  GET  /api/me           with the cookie: 200 {"name"}; without: 401
  POST /form/login       a form's fields urlencoded (fetch with FormData), X-Requested-With: XMLHttpRequest and an
                         Accept with application/json wanted (else 400): 200 {"ok", "next": "welcome.html"} and the cookie
  GET  /form/welcome.html  a page that greets the cookie's user, or says "Not logged in"
  POST /app/api/login    as /api/login but the header X-App: 1 wanted (else 403) and the cookie app (Path=/app/,
                         SameSite=Strict)
  GET  /app/api/me       with the app cookie: 200 {"name"}; without: 401
  GET  /app/...          a file of PAGES (the app's page)
  GET  /packed/gzip.html  the page gzip.html, gzip-coded
  POST /native/login     (D110) a plain form's fields, any user: 200 a page "Logged in"
Every other GET is a file of PAGES; a POST elsewhere is logged and answered 404 (a form sent natively by mistake)."""
import gzip
import http.server
import json
import os
import secrets
import socketserver
import sys
import threading
import urllib.parse

D = os.path.abspath(sys.argv[1])
PAGES = os.path.abspath(sys.argv[2])
USER, PASSWORD, NAME = "testare", "hemligt1", "Testa Testsson"
sessions = {}
log = open(os.path.join(D, "http.log"), "a", buffering=1)


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def cookies(self):
        out = {}
        for h in self.headers.get_all("Cookie") or []:
            for part in h.split(";"):
                if "=" in part:
                    k, v = part.strip().split("=", 1)
                    out[k] = v
        return out

    def answer(self, code, body, ctype="application/json", extra=()):
        if isinstance(body, (dict, list)):
            body = json.dumps(body)
        data = body.encode() if isinstance(body, str) else body
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        for k, v in extra:
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)
        self.code = code

    def line(self, extra=""):
        ct = len(self.headers.get_all("Content-Type") or [])
        log.write("%s %s %d ct=%d cookie=%s%s\n" % (self.command, self.path, self.code, ct,
                                                    self.headers.get("Cookie", "-"), extra))

    def do_GET(self):
        path = urllib.parse.urlsplit(self.path).path
        c = self.cookies()
        if path == "/api/me":
            user = sessions.get(("sid", c.get("sid")))
            self.answer(200, {"name": user}) if user else self.answer(401, {"error": "Not logged in"})
        elif path == "/app/api/me":
            user = sessions.get(("app", c.get("app")))
            self.answer(200, {"name": user}) if user else self.answer(401, {"error": "Not logged in"})
        elif path == "/form/welcome.html":
            user = sessions.get(("sid", c.get("sid")))
            self.answer(200, "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Welcome</title></head><body>"
                        "<h1>%s</h1></body></html>" % ("V&auml;lkommen " + user if user else "Not logged in"),
                        "text/html; charset=utf-8")
        elif path == "/packed/gzip.html":       # (a gzip-coded answer)
            self.answer(200, gzip.compress(open(os.path.join(PAGES, "gzip.html"), "rb").read()),
                        "text/html; charset=utf-8", [("Content-Encoding", "gzip")])
        else:
            f = os.path.normpath(os.path.join(PAGES, path.split("/")[-1] or "index.html"))
            if f.startswith(PAGES + os.sep) and os.path.isfile(f):
                self.answer(200, open(f, "rb").read(),
                            "text/html; charset=utf-8" if f.endswith(".html") else "text/plain")
            else:
                self.answer(404, "not here", "text/plain")
        self.line()

    def do_POST(self):
        path = urllib.parse.urlsplit(self.path).path
        n = int(self.headers.get("Content-Length", "0"))
        raw = self.rfile.read(n).decode("utf-8", "replace")
        types = self.headers.get_all("Content-Type") or []
        ctype = types[0] if types else ""
        one = len(types) == 1
        if path in ("/api/login", "/app/api/login"):
            app = path.startswith("/app/")
            try:
                j = json.loads(raw) if one and ctype.split(";")[0].strip() == "application/json" else None
            except ValueError:
                j = None
            if app and self.headers.get("X-App") != "1":
                self.answer(403, {"error": "Wrong sender"})
            elif not isinstance(j, dict):
                self.answer(400, {"error": "Not JSON"})
            elif j.get("user") == USER and j.get("password") == PASSWORD:
                sid = secrets.token_hex(16)
                kind = "app" if app else "sid"
                sessions[(kind, sid)] = NAME
                cookie = ("app=%s; Path=/app/; HttpOnly; SameSite=Strict" if app else
                          "sid=%s; Path=/; HttpOnly; SameSite=Lax") % sid
                self.answer(200, {"ok": True, "name": NAME}, extra=[("Set-Cookie", cookie)])
            else:
                self.answer(401, {"error": "Wrong name or password"})
        elif path == "/form/login":
            f = urllib.parse.parse_qs(raw)
            if not one or not ctype.startswith("application/x-www-form-urlencoded") or \
                    self.headers.get("X-Requested-With") != "XMLHttpRequest" or \
                    "application/json" not in ",".join(self.headers.get_all("Accept") or []):
                self.answer(400, {"ok": False, "error": "Not the script's request"})
            elif f.get("email", [""])[0] == USER and f.get("password", [""])[0] == PASSWORD and \
                    f.get("token", [""])[0] == "t0k3n":
                sid = secrets.token_hex(16)
                sessions[("sid", sid)] = NAME
                self.answer(200, {"ok": True, "next": "welcome.html"},
                            extra=[("Set-Cookie", "sid=%s; Path=/; HttpOnly; SameSite=Lax" % sid)])
            else:
                self.answer(200, {"ok": False, "error": "Wrong e-mail or password"})
        elif path == "/native/login":     # (D110: a plain form's login, sent natively; any user)
            self.answer(200, "<html><head><title>Logged in</title></head><body>Logged in</body></html>", "text/html")
        else:
            self.answer(404, "a form sent here natively", "text/plain")
        self.line(" type=%s body=%s" % (ctype or "-", raw.replace("\n", " ")))

    def do_PUT(self):
        self.do_POST()

    def do_DELETE(self):
        self.do_POST()


class S(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True


srv = S(("127.0.0.1", 0), H)
open(os.path.join(D, "port"), "w").write("%d\n" % srv.server_address[1])
threading.Thread(target=srv.serve_forever, daemon=True).start()
sys.stdin.read()                        # (until the test closes it)
srv.shutdown()

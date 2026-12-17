#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The PC's side of tools/browser-test.sh (DESIGN D82, docs/d82-browser.md section 9): the test pages of PAGES served
over HTTP and over HTTPS (rsa.test's certificate from a test CA made at this run by tools/host/tls-test.py's make_pki:
its keys only in DIR, never in git) on two free ports of 127.0.0.1 (FS-UAE's slirp reaches them as 10.0.2.2); every
request logged. The ports go into DIR/ports ("HTTP HTTPS"), then COMMAND runs; the servers end with it.

  browser-servers.py DIR PAGES -- COMMAND...

DIR gets tls/ (test.anchors) and http.log (one line a request: scheme, method, path, status; then what step 2's checks
read: cookie=THE COOKIE HEADER, auth=none|ok|bad, enc=gzip, post=THE BODY).

Step 2 (docs/d82-browser.md section 12): /cookie.html sets a lasting cookie (zweb=keks42); /secret.html wants HTTP
Basic auth (webuser, web-pass-1; realm "Zenix test") and answers 401 without it; /gzip.html is sent gzip-coded to a
client that accepts it; POST /post answers a page with the body (urlencoded) shown and logged; every other path is a
file of PAGES as before."""
import base64
import functools
import gzip
import html
import http.server
import importlib.util
import os
import socket
import ssl
import subprocess
import sys
import threading

D = os.path.abspath(sys.argv[1])
PAGES = os.path.abspath(sys.argv[2])
cmd = sys.argv[sys.argv.index("--") + 1:]
here = os.path.dirname(os.path.abspath(__file__))


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    saved = sys.argv
    sys.argv = [saved[0]]
    spec.loader.exec_module(m)
    sys.argv = saved
    return m


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


tt = load("tlstest", os.path.join(here, "host", "tls-test.py"))
tls = os.path.join(D, "tls")
os.makedirs(tls, exist_ok=True)
sites, anchors, now = tt.make_pki(tls)
if tt.fails:
    sys.exit("browser-servers: the test CA could not be made")
log = open(os.path.join(D, "http.log"), "a", buffering=1)
lock = threading.Lock()


AUTH = "Basic " + base64.b64encode(b"webuser:web-pass-1").decode()


class Handler(http.server.SimpleHTTPRequestHandler):
    protocol_version = "HTTP/1.1"       # (keep-alive: the browser keeps its connections, TLS ones above all)
    extra = ""

    def log_request(self, code="-", size="-"):
        cookie = self.headers.get("Cookie")
        with lock:
            log.write("%s %s %s %s%s%s\n" % (self.server.scheme, self.command, self.path, code,
                                              " cookie=" + cookie if cookie else "", self.extra))

    def page(self, code, body, ctype="text/html; charset=utf-8", headers=()):
        self.send_response(code)
        for k, v in headers:
            self.send_header(k, v)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        self.extra = ""
        path = self.path.split("?")[0]
        if path == "/secret.html":
            got = self.headers.get("Authorization")
            self.extra = " auth=" + ("none" if not got else "ok" if got == AUTH else "bad")
            if got != AUTH:
                self.page(401, b"<html><body>Log in</body></html>",
                          headers=[("WWW-Authenticate", 'Basic realm="Zenix test"')])
                return
        if path in ("/cookie.html", "/gzip.html"):
            body = open(os.path.join(PAGES, path[1:]), "rb").read()
            hdrs = []
            if path == "/cookie.html":
                hdrs.append(("Set-Cookie", "zweb=keks42; Max-Age=86400; Path=/"))
            if path == "/gzip.html" and "gzip" in (self.headers.get("Accept-Encoding") or ""):
                body = gzip.compress(body)
                hdrs.append(("Content-Encoding", "gzip"))
                self.extra = " enc=gzip"
            self.page(200, body, headers=hdrs)
            return
        super().do_GET()

    def do_POST(self):
        n = int(self.headers.get("Content-Length") or 0)
        data = self.rfile.read(n).decode("latin-1") if n else ""
        self.extra = " post=" + data
        body = ("<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Posted</title>"
                "<style>body { background: #c0e0c0; font-family: sans-serif; }</style></head>"
                "<body><h1>Mottaget</h1><p>%s</p></body></html>" % html.escape(data)).encode()
        self.page(200, body)

    def log_message(self, fmt, *args):
        pass


def serve(port, scheme, ctx=None):
    h = functools.partial(Handler, directory=PAGES)
    s = http.server.ThreadingHTTPServer(("127.0.0.1", port), h)
    s.scheme = scheme
    if ctx:
        s.socket = ctx.wrap_socket(s.socket, server_side=True)
    threading.Thread(target=s.serve_forever, daemon=True).start()


ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.minimum_version = ssl.TLSVersion.TLSv1_2
ctx.maximum_version = ssl.TLSVersion.TLSv1_2
ctx.load_cert_chain(*sites["rsa.test"][0])
hp, sp = free_port(), free_port()
serve(hp, "http")
serve(sp, "https", ctx)
open(os.path.join(D, "ports"), "w").write("%d %d\n" % (hp, sp))
sys.exit(subprocess.call(cmd))

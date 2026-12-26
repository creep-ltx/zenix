#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Two pretend sites on this PC for browser-host-test.sh's same-origin checks (NetSurf patch 0046).

  browser-sop-server.py DIR PAGES     DIR/sop-ports gets "A B"; DIR/sop.log a line a request; ends when stdin closes

A serves PAGES (the page under test, with a cookie). B is another site: /secret says nothing about who may read it,
/open lets everyone, /mine only A, /api answers the browser's question first (OPTIONS), /noapi refuses it, /pages/storage.html is A's page. Both:
/bigpage, /bigfile and /bigtext are 8 MB (?g gzip, ?d deflate), /setfor?NAME+NAME sets a cookie
for each, /nest is a page of three frames of the same kind, /drip a letter every 100 ms, /to?URL sends the browser on to URL. (The same host with two ports: cookies do not know ports, so a cookie that goes
to B shows in the log.)"""
import gzip
import os
import sys
import threading
import time
import urllib.parse
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

DIR, PAGES = sys.argv[1], os.path.realpath(sys.argv[2])
lock = threading.Lock()


class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def answer(self, code, body=b"", head=(), size=None):
        with lock, open(DIR + "/sop.log", "a") as f:
            f.write("%s %s %s cookie=%s origin=%s login=%s secret=%s\n" % (
                self.server.name, self.command, self.path.split("?")[0], self.headers.get("Cookie", "-"),
                self.headers.get("Origin", "-"), self.headers.get("Authorization", "-"), self.headers.get("X-Zenix-Cross", "-")))
        self.send_response(code)
        for k, v in head:
            self.send_header(k, v)
        self.send_header("Content-Length", str(len(body) if size is None else size))
        self.end_headers()
        try:
            self.wfile.write(body)
        except OSError:                         # (the browser had enough: page-max)
            self.close_connection = True

    def go(self):
        n = int(self.headers.get("Content-Length") or 0)
        self.rfile.read(n)
        u = urllib.parse.urlsplit(self.path)
        a = "http://127.0.0.1:%d" % ports[0]
        text = [("Content-Type", "text/plain")]
        if u.path == "/to":
            return self.answer(302, b"", [("Location", urllib.parse.unquote(u.query))])
        if u.path in ("/bigpage", "/bigfile", "/bigtext"):           # (8 MB of text, gzip or deflate or plain: page-max)
            text = b"<!DOCTYPE html><title>BIGPAGE</title><p>words of a page</p>\n" + b"more words, the same again\n" * 310000
            kind = "text/html" if "page" in u.path else "application/x-zenix-test" if "file" in u.path else "text/plain"
            how = {"g": "gzip", "d": "deflate"}.get(u.query, "")
            pack = {"gzip": gzip.compress, "deflate": zlib.compress}.get(how, bytes)
            return self.answer(200, pack(text), [("Content-Type", kind)] + ([("Content-Encoding", how)] if how else []))
        if u.path == "/setfor":                 # (a cookie for each name in the query, named by it)
            return self.answer(200, b"set", text + [("Set-Cookie", "for-%s=1; Path=/; Domain=.%s" % (n.replace(".", "-"), n))
                                                    for n in u.query.split("+")])
        if u.path == "/nest":                   # (a page of three frames, each the same: frames without an end)
            n = int(u.query or 0)
            return self.answer(200, b"<title>n</title>" + b"".join(b'<iframe src="/nest?%d"></iframe>' % (n * 3 + k)
                                                                  for k in (1, 2, 3)), [("Content-Type", "text/html")])
        if u.path == "/drip":                   # (a letter every 100 ms, 10 s long)
            self.answer(200, b"", [("Content-Type", "text/plain")], 100)
            try:
                for k in range(100):
                    self.wfile.write(b"x")
                    time.sleep(0.1)
            except OSError:
                self.close_connection = True
            return
        if self.server.name == "A":
            f = os.path.realpath(os.path.join(PAGES, u.path.lstrip("/")))
            if u.path == "/own":
                return self.answer(200, b"own-body", text + [("Set-Cookie", "http-only=1; HttpOnly"), ("X-Own", "seen")])
            if f.startswith(PAGES + os.sep) and os.path.isfile(f):
                kind = {".html": "text/html; charset=utf-8", ".js": "text/javascript", ".mjs": "text/javascript",
                        ".css": "text/css", ".json": "application/json", ".png": "image/png", ".jpg": "image/jpeg",
                        ".gif": "image/gif", ".svg": "image/svg+xml"}.get(os.path.splitext(f)[1], "text/plain")
                return self.answer(200, open(f, "rb").read(), [("Content-Type", kind), ("Set-Cookie", "asession=1; Path=/")])
            return self.answer(404, b"not here", text)
        if u.path == "/pages/storage.html":
            return self.answer(200, open(PAGES + "/storage.html", "rb").read(), [("Content-Type", "text/html; charset=utf-8")])
        if u.path == "/secret":
            return self.answer(200, b"SECRET-B", text)
        if u.path == "/open":
            return self.answer(200, b"open-body", text + [("Access-Control-Allow-Origin", "*"), ("X-Hidden", "no"),
                                                          ("X-Shown", "yes"), ("Access-Control-Expose-Headers", "X-Shown"),
                                                          ("Set-Cookie", "bcookie=1; Path=/")])
        if u.path == "/mine":
            return self.answer(200, b"mine-body", text + [("Access-Control-Allow-Origin", a)])
        if u.path == "/api":
            h = [("Access-Control-Allow-Origin", a)]
            if self.command == "OPTIONS":
                return self.answer(204, b"", h + [("Access-Control-Allow-Headers", "content-type, x-app")])
            return self.answer(200, b"api-body", text + h)
        if u.path == "/noapi":
            return self.answer(404 if self.command == "OPTIONS" else 200, b"noapi-body", text)
        self.answer(404, b"not here", text)

    do_GET = do_POST = do_OPTIONS = go


ports, servers = [], []
for name in "AB":
    s = ThreadingHTTPServer(("127.0.0.1", 0), H)
    s.name, s.daemon_threads = name, True
    ports.append(s.server_address[1])
    servers.append(s)
for s in servers:
    threading.Thread(target=s.serve_forever, daemon=True).start()
with open(DIR + "/sop-ports.new", "w") as f:
    f.write("%d %d\n" % tuple(ports))
os.rename(DIR + "/sop-ports.new", DIR + "/sop-ports")
sys.stdin.read()

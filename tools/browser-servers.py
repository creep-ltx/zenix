#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The PC's side of tools/browser-test.sh (DESIGN D82, docs/d82-browser.md section 9): the test pages of PAGES served
over HTTP and over HTTPS (rsa.test's certificate from a test CA made at this run by tools/host/tls-test.py's make_pki:
its keys only in DIR, never in git) on two free ports of 127.0.0.1 (FS-UAE's slirp reaches them as 10.0.2.2); every
request logged. The ports go into DIR/ports ("HTTP HTTPS"), then COMMAND runs; the servers end with it.

  browser-servers.py DIR PAGES -- COMMAND...

DIR gets tls/ (test.anchors) and http.log (one line a request: scheme, method, path, status)."""
import functools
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


class Handler(http.server.SimpleHTTPRequestHandler):
    protocol_version = "HTTP/1.1"       # (keep-alive: the browser keeps its connections, TLS ones above all)

    def log_request(self, code="-", size="-"):
        with lock:
            log.write("%s %s %s %s\n" % (self.server.scheme, self.command, self.path, code))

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

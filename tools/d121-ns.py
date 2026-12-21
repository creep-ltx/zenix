#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The PC's side of tools/d121-test.sh (DESIGN D121, docs/d121-time.md 8): in a user and network namespace (run under
unshare --map-root-user --map-auto -nm, as tools/wget-ns.py: no root, nothing leaves the PC) an SNTP server on :123
(tools/host/tls-test.py's) whose answers a control page switches (http://127.0.0.1:8080/mode/KIND: good, silent,
liar-near (an hour ahead), ...), starting as KIND0, then COMMAND (the FS-UAE run, which reaches them as 10.0.2.2).

  d121-ns.py DIR KIND0 -- COMMAND...

DIR gets sntp.log: one line "KIND UNIXTIME" per request answered or not. Exits with the command's status."""
import http.server
import importlib.util
import os
import subprocess
import sys
import threading
import time

D = os.path.abspath(sys.argv[1])
kind0 = sys.argv[2]
cmd = sys.argv[sys.argv.index("--") + 1:]
here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("tlstest", os.path.join(here, "host", "tls-test.py"))
tt = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tt)
subprocess.run(["ip", "link", "set", "lo", "up"], check=True)
log = open(os.path.join(D, "sntp.log"), "a", buffering=1)
MODE = {"kind": kind0}


def now_fn():
    t = time.time()
    log.write("%s %d\n" % (MODE["kind"], int(t)))
    return t


tt.BEHAVIOUR["127.0.0.1"] = kind0
tt.sntp_server("127.0.0.1", kind0, now_fn)


class Control(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        k = self.path.rsplit("/", 1)[-1]
        MODE["kind"] = k
        tt.BEHAVIOUR["127.0.0.1"] = k
        b = ("mode %s\n" % k).encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(b)))
        self.end_headers()
        self.wfile.write(b)

    def log_message(self, fmt, *a):
        pass


srv = http.server.ThreadingHTTPServer(("127.0.0.1", 8080), Control)
threading.Thread(target=srv.serve_forever, daemon=True).start()
time.sleep(0.3)
rc = subprocess.call(cmd)
srv.shutdown()
sys.exit(rc)

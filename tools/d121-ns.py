#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The PC's side of tools/d121-test.sh (DESIGN D121, docs/d121-time.md 8): in a user and network namespace (run under
unshare --map-root-user --map-auto -nm, as tools/wget-ns.py: no root, nothing leaves the PC) an SNTP server on :123
(tools/host/tls-test.py's) whose answers a control page switches (http://127.0.0.1:8080/mode/KIND: good, silent,
liar-near (an hour ahead), ...), starting as KIND0, then COMMAND (the FS-UAE run, which reaches them as 10.0.2.2).
A DNS server on the namespace's 127.0.0.1:53 (its /etc/resolv.conf bound to one naming it, so slirp's 10.0.2.3, the
name server DHCP gives the Amiga, asks it) answers every NAME.zenix.test = 10.0.2.2: /etc/sntp may name the server as
the real A1200's names one (a sync started before the network must wait for it: a name not looked up before, as lwIP
keeps the answers it had).

  d121-ns.py DIR KIND0 -- COMMAND...

DIR gets sntp.log: one line "KIND UNIXTIME" per request answered or not. Exits with the command's status."""
import http.server
import socket
import struct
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
with open(os.path.join(D, "resolv.conf"), "w") as f:
    f.write("nameserver 127.0.0.1\n")
subprocess.run(["mount", "--bind", os.path.join(D, "resolv.conf"), "/etc/resolv.conf"], check=True)
dnslog = open(os.path.join(D, "dns.log"), "a", buffering=1)


def resolver():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 53))
    while True:
        q, a = s.recvfrom(512)
        try:
            i, labels = 12, []
            while q[i]:
                labels.append(q[i + 1:i + 1 + q[i]].decode())
                i += 1 + q[i]
            name = ".".join(labels).lower()
        except (IndexError, UnicodeDecodeError):
            continue
        dnslog.write("%s %d\n" % (name, int(time.time())))
        head = struct.pack("!H", struct.unpack("!H", q[:2])[0])
        if name.endswith(".zenix.test"):
            r = head + struct.pack("!HHHHH", 0x8180, 1, 1, 0, 0) + q[12:i + 5] + b"\xc0\x0c" + \
                struct.pack("!HHIH", 1, 1, 60, 4) + socket.inet_aton("10.0.2.2")
        else:
            r = head + struct.pack("!HHHHH", 0x8183, 1, 0, 0, 0) + q[12:i + 5]
        s.sendto(r, a)


threading.Thread(target=resolver, daemon=True).start()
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

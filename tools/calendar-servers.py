#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The PC's side of tools/calendar-test.sh (DESIGN D80, docs/d80-calendar.md 12): tools/host/caldav-fake.py over TLS
on a free port of 127.0.0.1 (FS-UAE's slirp reaches it as 10.0.2.2), with rsa.test's certificate from a test CA made
at this run (tools/host/tls-test.py's make_pki: its keys only in DIR, never in git), in its auto mode (the first event
the Amiga sends makes changes on the server); no namespace, no root. The port goes into DIR/port, then COMMAND runs;
the server ends with it.

  calendar-servers.py DIR -- COMMAND...

DIR gets tls/ (test.anchors), caldav.log (every request) and cal/ (the server's events)."""
import importlib.util
import os
import socket
import ssl
import subprocess
import sys

D = os.path.abspath(sys.argv[1])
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


tt = load("tlstest", os.path.join(here, "host", "tls-test.py"))
fake = load("fake", os.path.join(here, "host", "caldav-fake.py"))
tls = os.path.join(D, "tls")
os.makedirs(tls, exist_ok=True)
sites, anchors, now = tt.make_pki(tls)
if tt.fails:
    sys.exit("calendar-servers: the test CA could not be made")
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.minimum_version = ssl.TLSVersion.TLSv1_2
ctx.maximum_version = ssl.TLSVersion.TLSv1_2
ctx.load_cert_chain(*sites["rsa.test"][0])
s = socket.socket()
s.bind(("127.0.0.1", 0))
port = s.getsockname()[1]
s.close()
srv = fake.serve("127.0.0.1", port, D, ctx)
srv.st.auto = True
open(os.path.join(D, "port"), "w").write("%d\n" % port)
sys.exit(subprocess.call(cmd))

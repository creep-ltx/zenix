#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The PC's side of tools/zmail-test.sh (DESIGN D77 7): tools/host/mail-fake.py's IMAP over TLS and SMTP with STARTTLS
on two free ports of 127.0.0.1 (FS-UAE's slirp reaches them as 10.0.2.2), with rsa.test's certificate from a test CA
made at this run (tools/host/tls-test.py's make_pki: its keys only in DIR, never in git); no namespace, no root. The
ports go into DIR/ports ("IMAP SMTP"), then COMMAND runs; the servers end with it.

  zmail-servers.py DIR -- COMMAND...

DIR gets tls/ (test.anchors), mail.log (every line both ways) and smtp/ (each message and its envelope)."""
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


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


tt = load("tlstest", os.path.join(here, "host", "tls-test.py"))
fake = load("fake", os.path.join(here, "host", "mail-fake.py"))
tls = os.path.join(D, "tls")
os.makedirs(tls, exist_ok=True)
smtp = os.path.join(D, "smtp")
os.makedirs(smtp, exist_ok=True)
sites, anchors, now = tt.make_pki(tls)
if tt.fails:
    sys.exit("zmail-servers: the test CA could not be made")
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.minimum_version = ssl.TLSVersion.TLSv1_2
ctx.maximum_version = ssl.TLSVersion.TLSv1_2
ctx.load_cert_chain(*sites["rsa.test"][0])
log = os.path.join(D, "mail.log")
ip, sp = free_port(), free_port()
fake.serve("imap", "127.0.0.1", ip, log, smtp, ctx, True)
fake.serve("smtp", "127.0.0.1", sp, log, smtp, ctx, False)
open(os.path.join(D, "ports"), "w").write("%d %d\n" % (ip, sp))
sys.exit(subprocess.call(cmd))

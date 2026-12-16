#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The PC's side of tools/transfer-test.sh (DESIGN D79 8): no namespace, no root, on free ports of 127.0.0.1 (FS-UAE's
slirp reaches them as 10.0.2.2):
  - a private OpenSSH sshd run as the user who runs the test: its own host key, public key only (the Amiga's key made
    here), `internal-sftp -d DIR/sftproot` (the start folder), no PAM, every file in DIR;
  - tools/host/ftp-fake.py (FTP, and FTPS with rsa.test's certificate from a test CA made at this run:
    tools/host/tls-test.py's make_pki) with a made-up user and password, its root DIR/ftproot.
Writes DIR/ports ("SSHPORT FTPPORT USER"), then runs COMMAND; the servers end with it. Keys and certificates only in
DIR, never in git.

  transfer-servers.py DIR -- COMMAND..."""
import getpass
import importlib.util
import os
import socket
import subprocess
import sys

D = os.path.abspath(sys.argv[1])
cmd = sys.argv[sys.argv.index("--") + 1:]
here = os.path.dirname(os.path.abspath(__file__))
FTP_USER, FTP_PW = "tester", "made-up-pw-7"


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
fake = load("ftpfake", os.path.join(here, "host", "ftp-fake.py"))
for d in ("tls", "ssh", "sftproot", "ftproot"):
    os.makedirs(os.path.join(D, d), exist_ok=True)
sites, anchors, now = tt.make_pki(os.path.join(D, "tls"))
if tt.fails:
    sys.exit("transfer-servers: the test CA could not be made")
import ssl  # noqa: E402
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.minimum_version = ssl.TLSVersion.TLSv1_2
ctx.maximum_version = ssl.TLSVersion.TLSv1_2
ctx.load_cert_chain(*sites["rsa.test"][0])
fp = fake.serve(os.path.join(D, "ftproot"), FTP_USER, FTP_PW, "127.0.0.1", 0, os.path.join(D, "ftp.log"), ctx)

S = os.path.join(D, "ssh")
for k in ("hostkey", "amiga_key"):
    if os.path.exists(os.path.join(S, k)):
        os.remove(os.path.join(S, k))
        os.remove(os.path.join(S, k + ".pub"))
    subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", "zenix-test", "-f", os.path.join(S, k)], check=True)
os.chmod(os.path.join(S, "hostkey"), 0o600)
open(os.path.join(S, "authorized_keys"), "w").write(open(os.path.join(S, "amiga_key.pub")).read())
sp = free_port()
cfg = os.path.join(S, "sshd_config")
open(cfg, "w").write("\n".join([
    "Port %d" % sp, "ListenAddress 127.0.0.1", "HostKey %s/hostkey" % S, "PidFile %s/sshd.pid" % S,
    "AuthorizedKeysFile %s/authorized_keys" % S, "UsePAM no", "StrictModes no", "PasswordAuthentication no",
    "KbdInteractiveAuthentication no", "PubkeyAuthentication yes", "PerSourcePenalties no", "LoginGraceTime 900", "LogLevel VERBOSE",
    "Subsystem sftp internal-sftp -d %s/sftproot" % D, ""]))
sshd = subprocess.Popen(["/usr/bin/sshd", "-D", "-e", "-f", cfg], stdout=open(os.path.join(S, "sshd.log"), "w"),
                        stderr=subprocess.STDOUT)
open(os.path.join(D, "ports"), "w").write("%d %d %s\n" % (sp, fp, getpass.getuser()))
try:
    r = subprocess.call(cmd)
finally:
    sshd.terminate()
    sshd.wait()
sys.exit(r)

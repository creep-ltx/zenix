#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A small FTP server for the file-transfer tests (DESIGN D79 8): tools/host/fx-test.sh (the core on the PC) and
tools/transfer-test.sh (sftp, ftp and zenith-transfer in FS-UAE). Passive mode only (EPSV and PASV), MLSD and LIST,
RETR/STOR, SIZE, MKD/RMD/DELE, RNFR/RNTO, CWD/CDUP/PWD, FEAT; explicit TLS (AUTH TLS, PBSZ, PROT P: the data
connections in TLS too) when a certificate is given. One user with a made-up password; ROOT is its whole world (no
path leaves it). Every command is logged (PASS hidden).

  ftp-fake.py ROOT USER PASS [--port N] [--portfile F] [--log F] [--cert CERT KEY] [--host ADDR]

As a module: serve(root, user, pw, host, port, log, ctx) starts it in a thread."""
import os
import socket
import ssl
import sys
import threading
import time


def safe(root, cwd, arg):
    p = os.path.normpath(os.path.join(cwd, arg)) if not arg.startswith("/") else os.path.normpath(arg)
    if not p.startswith("/"):
        p = "/" + p
    full = os.path.normpath(root + p)
    if not (full == root or full.startswith(root + os.sep)):
        return None, None
    return p, full


class Session(threading.Thread):
    def __init__(self, conn, root, user, pw, log, ctx, host):
        super().__init__(daemon=True)
        self.c, self.root, self.user, self.pw, self.log, self.ctx, self.host = conn, root, user, pw, log, ctx, host
        self.cwd, self.ok, self.prot, self.pasv, self.rnfr, self.who = "/", False, False, None, None, None

    def say(self, s):
        self.lg("< " + s)
        self.c.sendall((s + "\r\n").encode())

    def lg(self, s):
        if self.log:
            with open(self.log, "a") as f:
                f.write(s + "\n")

    def data(self):
        if not self.pasv:
            return None
        self.pasv.settimeout(20)
        try:
            d, _ = self.pasv.accept()
        except OSError:
            return None
        finally:
            self.pasv.close()
            self.pasv = None
        return d

    def wrap(self, d):
        if self.prot:
            d.settimeout(120)
            return self.ctx.wrap_socket(d, server_side=True)
        return d

    def run(self):
        f = self.c.makefile("rb")
        self.say("220-Test FTP server\r\n220 ready")
        while True:
            line = f.readline()
            if not line:
                break
            line = line.decode("utf-8", "replace").rstrip("\r\n")
            cmd, _, arg = line.partition(" ")
            cmd = cmd.upper()
            self.lg("> " + (line if cmd != "PASS" else "PASS ****"))
            try:
                if not self.handle(cmd, arg, f):
                    break
            except Exception as e:   # (a test server: say it and go on)
                self.lg("! %r" % e)
                self.say("451 internal error")
        self.c.close()

    def handle(self, cmd, arg, f):
        if cmd == "AUTH" and arg.upper() == "TLS" and self.ctx:
            self.say("234 AUTH TLS ok")
            self.c = self.ctx.wrap_socket(self.c, server_side=True)
            self.run_tls()              # (the rest of the session read from the TLS socket)
            return False
        if cmd == "USER":
            self.who = arg
            self.say("331 password please")
            return True
        if cmd == "PASS":
            if self.who == self.user and arg == self.pw:
                self.ok = True
                self.say("230 logged in")
            else:
                time.sleep(0.2)
                self.say("530 login incorrect")
            return True
        if cmd == "QUIT":
            self.say("221 bye")
            return False
        if cmd == "FEAT":
            self.say("211-Features:\r\n MLSD\r\n SIZE\r\n EPSV\r\n UTF8\r\n" + (" AUTH TLS\r\n PBSZ\r\n PROT\r\n" if self.ctx else "") + "211 End")
            return True
        if cmd in ("NOOP", "OPTS"):
            self.say("200 ok")
            return True
        if not self.ok:
            self.say("530 log in first")
            return True
        if cmd == "PBSZ":
            self.say("200 PBSZ=0")
        elif cmd == "PROT":
            self.prot = arg.upper() == "P"
            self.say("200 PROT " + arg.upper())
        elif cmd == "SYST":
            self.say("215 UNIX Type: L8")
        elif cmd == "TYPE":
            self.say("200 type set")
        elif cmd == "PWD":
            self.say('257 "%s" is the current folder' % self.cwd.replace('"', '""'))
        elif cmd in ("CWD", "CDUP"):
            p, full = safe(self.root, self.cwd, ".." if cmd == "CDUP" else arg)
            if full and os.path.isdir(full):
                self.cwd = p
                self.say("250 ok")
            else:
                self.say("550 no such folder")
        elif cmd in ("EPSV", "PASV"):
            s = socket.socket()
            s.bind((self.host, 0))
            s.listen(1)
            self.pasv = s
            port = s.getsockname()[1]
            if cmd == "EPSV":
                self.say("229 Entering Extended Passive Mode (|||%d|)" % port)
            else:
                self.say("227 Entering Passive Mode (10,9,8,7,%d,%d)" % (port >> 8, port & 255))   # (a wrong address: never used)
        elif cmd in ("LIST", "MLSD", "NLST"):
            p, full = safe(self.root, self.cwd, arg if arg and not arg.startswith("-") else ".")
            d = self.data()
            if not d:
                self.say("425 no data connection")
                return True
            if not full or not os.path.isdir(full):
                d.close()
                self.say("550 no such folder")
                return True
            self.say("150 here it comes")
            d = self.wrap(d)
            out = []
            for n in sorted(os.listdir(full)):
                st = os.lstat(os.path.join(full, n))
                isdir = os.path.isdir(os.path.join(full, n))
                if cmd == "MLSD":
                    out.append("type=%s;size=%d;modify=%s;UNIX.mode=0%o; %s" % ("dir" if isdir else "file", st.st_size,
                               time.strftime("%Y%m%d%H%M%S", time.gmtime(st.st_mtime)), st.st_mode & 0o777, n))
                elif cmd == "NLST":
                    out.append(n)
                else:
                    out.append("%s%s 1 user group %d %s %s" % ("d" if isdir else "-", "rwxr-xr-x" if isdir else "rw-r--r--",
                               st.st_size, time.strftime("%b %d %H:%M", time.gmtime(st.st_mtime)), n))
            d.sendall(("".join(l + "\r\n" for l in out)).encode())
            self.close_data(d)
            self.say("226 done")
        elif cmd == "RETR":
            p, full = safe(self.root, self.cwd, arg)
            d = self.data()
            if not d:
                self.say("425 no data connection")
                return True
            if not full or not os.path.isfile(full):
                d.close()
                self.say("550 no such file")
                return True
            self.say("150 opening BINARY mode data connection")
            d = self.wrap(d)
            with open(full, "rb") as fh:
                while True:
                    b = fh.read(65536)
                    if not b:
                        break
                    d.sendall(b)
            self.close_data(d)
            self.say("226 transfer complete")
        elif cmd == "STOR":
            p, full = safe(self.root, self.cwd, arg)
            d = self.data()
            if not d:
                self.say("425 no data connection")
                return True
            if not full or os.path.isdir(full):
                d.close()
                self.say("553 not allowed")
                return True
            self.say("150 ok to send data")
            d = self.wrap(d)
            with open(full, "wb") as fh:
                while True:
                    b = d.recv(65536)
                    if not b:
                        break
                    fh.write(b)
            self.close_data(d)
            self.say("226 stored")
        elif cmd == "SIZE":
            p, full = safe(self.root, self.cwd, arg)
            if full and os.path.isfile(full):
                self.say("213 %d" % os.path.getsize(full))
            else:
                self.say("550 no such file")
        elif cmd in ("MKD", "RMD", "DELE"):
            p, full = safe(self.root, self.cwd, arg)
            try:
                if not full or full == self.root:
                    raise OSError
                (os.mkdir if cmd == "MKD" else os.rmdir if cmd == "RMD" else os.remove)(full)
                self.say('257 "%s" created' % p if cmd == "MKD" else "250 ok")
            except OSError:
                self.say("550 refused")
        elif cmd == "RNFR":
            p, full = safe(self.root, self.cwd, arg)
            if full and os.path.exists(full):
                self.rnfr = full
                self.say("350 ready for RNTO")
            else:
                self.say("550 no such file")
        elif cmd == "RNTO":
            p, full = safe(self.root, self.cwd, arg)
            if self.rnfr and full:
                os.rename(self.rnfr, full)
                self.rnfr = None
                self.say("250 renamed")
            else:
                self.say("503 RNFR first")
        else:
            self.say("502 not implemented")
        return True

    def close_data(self, d):
        try:
            if isinstance(d, ssl.SSLSocket):
                d = d.unwrap()
        except (OSError, ssl.SSLError):
            pass
        try:
            d.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        d.close()

    def run_tls(self):
        f = self.c.makefile("rb")
        while True:
            line = f.readline()
            if not line:
                break
            line = line.decode("utf-8", "replace").rstrip("\r\n")
            cmd, _, arg = line.partition(" ")
            cmd = cmd.upper()
            self.lg("> " + (line if cmd != "PASS" else "PASS ****") + " (TLS)")
            try:
                if not self.handle(cmd, arg, f):
                    break
            except Exception as e:
                self.lg("! %r" % e)
                self.say("451 internal error")


def serve(root, user, pw, host, port, log, ctx):
    root = os.path.realpath(root)
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind((host, port))
    s.listen(8)

    def loop():
        while True:
            c, _ = s.accept()
            Session(c, root, user, pw, log, ctx, host).start()
    threading.Thread(target=loop, daemon=True).start()
    return s.getsockname()[1]


if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) < 3:
        sys.exit(__doc__)
    root, user, pw = a[0], a[1], a[2]
    opt = {"--port": "0", "--portfile": None, "--log": None, "--host": "127.0.0.1"}
    ctx = None
    i = 3
    while i < len(a):
        if a[i] == "--cert":
            ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            ctx.minimum_version = ssl.TLSVersion.TLSv1_2
            ctx.maximum_version = ssl.TLSVersion.TLSv1_2
            ctx.load_cert_chain(a[i + 1], a[i + 2])
            i += 3
        else:
            opt[a[i]] = a[i + 1]
            i += 2
    port = serve(root, user, pw, opt["--host"], int(opt["--port"]), opt["--log"], ctx)
    if opt["--portfile"]:
        open(opt["--portfile"], "w").write("%d\n" % port)
    print("ftp-fake: port %d" % port, flush=True)
    while True:
        time.sleep(3600)

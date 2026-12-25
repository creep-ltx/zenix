#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Detached Ed25519 signatures for update bundles and zpkg's package list (DESIGN D21 6, docs/d21-crypto-ssh-https.md;
the format is frozen once shipped, section 12). The signing is the PC's OpenSSL (openssl pkeyutl -rawin, Ed25519
since 1.1.1); the key never enters the build or the repository.

  zsign.py sign [--key KEY] [--passin SRC] [--kind bundle|index] FILE    FILE.sig, 80 bytes
  zsign.py verify --pub PUB [--pub PUB]... [--kind K] FILE [SIG]  checked with OpenSSL against the given keys
  zsign.py keyid PUB                                            the key id (8 bytes, hex) the .sig names
  zsign.py testkey                                              the TEST key pair, made when missing (below)
  zsign.py handover [--key KEY] [--passin SRC] LIST PUB...      a record added to the key list file LIST (made when
                                                                missing): the new list of trusted keys is PUB...
                                                                (1-4, the first one hands over next time), signed
                                                                by KEY, the first key of the list before (D21
                                                                amendment 1)
  zsign.py keys LIST [--pub PUB]...                             the key list file shown; with --pub (a program's
                                                                built-in keys, the first one first) every record
                                                                checked as zenixboot and zpkg check it
  zsign.py cheader OUT [--release [DIR]]                        the built-in keys of zpkg and zenixboot as a C
                                                                header (D21 6.3): the TEST public key (made when
                                                                missing), or with --release every
                                                                zenix-release-*.pub of DIR (default tools/keys)

KEY: a PKCS#8 PEM Ed25519 private key; by default ~/.config/zenix-signing/zenix-release.key (D15: mode 600, outside
every repository, with an offline backup). A key file that its group or others can read is refused. A key with a
passphrase (an encrypted PKCS#8 file, docs/key-protection.md) is asked for it on the terminal, once a run; --passin
env:NAME or file:PATH gives it without a terminal (for the tests: a passphrase kept in a file beside the key protects
nothing). PUB: the public half (SubjectPublicKeyInfo PEM), as in tools/keys/ and
by zsign.py testkey (the TEST pair, below). A new release key: openssl genpkey -algorithm ed25519 -out KEY && chmod 600 KEY, and the
public half with openssl pkey -in KEY -pubout -out PUB.

The kind: a file starting with "ZUP1" is a bundle, anything else needs --kind. What is signed (6.1) is the label, a
NUL and the 32-byte SHA-256 the verifier computes itself:
  bundle  "Zenix bundle signature v1": SHA-256 over the header's bytes 0-63 and the table of contents (the value the
          header holds in bytes 64-95; the bundle is checked first, as zup and zenixboot check it)
  index   "Zenix package index v1": SHA-256 of the whole file
The .sig (6.2): "ZSG1", format 1, algorithm 1 (Ed25519), two zero bytes, the key id (the first 8 bytes of SHA-256 of
the 32-byte public key), the 64-byte signature.

The TEST key pair (6.3) is never in the repository: it is made at build or test time, when missing, as
TESTDIR/zenix-test.key (mode 600) and TESTDIR/zenix-test.pub; TESTDIR is $ZSIGN_TEST_DIR, else build/sign-test in the
repository. Test builds trust that public half, so a test bundle made in one build tree verifies in that tree.
Channels (decided 2026-10-27): test bundles carry the channel "test"; "testing" and "stable" are release channels,
and a release bundle is never signed with the test key; nor is a package list ("zpkgindex", D22 5.1) whose header
names a release channel (a "zpkgindex" list without a channel line is refused).
"""
import hashlib
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mkzup  # noqa: E402  (the bundle checks, shared with the bundle builder)

LABELS = {"bundle": b"Zenix bundle signature v1", "index": b"Zenix package index v1"}
RELEASE_CHANNELS = ("stable", "testing")
TEST_DIR = os.environ.get("ZSIGN_TEST_DIR") or os.path.join(os.path.dirname(HERE), "build", "sign-test")
TEST_KEY = os.path.join(TEST_DIR, "zenix-test.key")
TEST_PUB = os.path.join(TEST_DIR, "zenix-test.pub")
DEFAULT_KEY = os.path.join(os.path.expanduser("~"), ".config", "zenix-signing", "zenix-release.key")
ED25519_SPKI = bytes.fromhex("302a300506032b6570032100")      # the DER prefix of an Ed25519 public key
KEYS_LABEL = b"Zenix key list v1"         # the key list (D21 amendment 1): records of KEYS_BODY signed bytes and a .sig
KEYS_BODY, KEYS_REC, KEYS_MAX, KEYS_MAXREC = 140, 220, 4, 16
PASSIN = None                             # --passin SRC
_pass = {}                                # key file -> its passphrase (bytes), asked once a run


def die(msg):
    sys.stderr.write("zsign: %s\n" % msg)
    sys.exit(1)


def openssl(*args, data=None):
    r = subprocess.run(["openssl"] + list(args), input=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    return r.returncode, r.stdout, r.stderr.decode(errors="replace")


def key_pass(key):
    """the checks of a private key file, and what openssl needs to read it: (arguments, its standard input)"""
    if key not in _pass:
        try:
            mode, text = os.stat(key).st_mode, open(key, "rb").read()
        except OSError:
            die("no signing key %s (D15: kept outside every repository)" % key)
        if mode & 0o077:
            die("%s can be read by others (mode %o): refused. Make it yours alone: chmod 600 %s" % (key, mode & 0o777, key))
        pw = None
        if b"ENCRYPTED" in text:
            if PASSIN is None:
                if not sys.stdin.isatty():
                    die("%s has a passphrase and this is not a terminal: signing is a step a person starts "
                        "(docs/key-protection.md)" % key)
                import getpass
                pw = getpass.getpass("zsign: the passphrase of %s: " % key).encode()
            elif PASSIN.startswith("env:") and PASSIN[4:] in os.environ:
                pw = os.environ[PASSIN[4:]].encode()
            elif PASSIN.startswith("file:") and os.path.isfile(PASSIN[5:]):
                pw = open(PASSIN[5:], "rb").read().split(b"\n")[0]
            else:
                die("--passin %s: env:NAME (a set variable) or file:PATH" % PASSIN)
        _pass[key] = pw
    pw = _pass[key]
    return (["-passin", "stdin"], pw + b"\n") if pw is not None else ([], None)


def raw_public(pem_path, private=False):
    """the 32 raw bytes of an Ed25519 key's public half"""
    a, data = ["pkey", "-pubin", "-in", pem_path, "-outform", "DER"], None
    if private:
        pa, data = key_pass(pem_path)
        a = ["pkey", "-in", pem_path, "-pubout", "-outform", "DER"] + pa
    rc, out, err = openssl(*a, data=data)
    if rc != 0 or len(out) != 44 or not out.startswith(ED25519_SPKI):
        die("%s: %s (%s)" % (pem_path, "a wrong passphrase, or not an Ed25519 private key" if data else
                             "not an Ed25519 %s key" % ("private" if private else "public"), err.strip()[-200:]))
    return out[12:]


def testkey():
    """the TEST pair in TEST_DIR, made when missing; returns (key, pub)"""
    if not (os.path.exists(TEST_KEY) and os.path.exists(TEST_PUB)):
        os.makedirs(TEST_DIR, exist_ok=True)
        tmp = TEST_KEY + ".part"
        old = os.umask(0o077)
        try:
            rc, _, err = openssl("genpkey", "-algorithm", "ed25519", "-out", tmp)
        finally:
            os.umask(old)
        if rc != 0:
            die("openssl genpkey: %s" % err.strip()[-200:])
        os.chmod(tmp, 0o600)
        rc, _, err = openssl("pkey", "-in", tmp, "-pubout", "-out", TEST_PUB + ".part")
        if rc != 0:
            die("openssl pkey: %s" % err.strip()[-200:])
        os.replace(tmp, TEST_KEY)
        os.replace(TEST_PUB + ".part", TEST_PUB)
    return TEST_KEY, TEST_PUB


def cheader(out, release, keydir=None):
    """the trusted keys of zpkg and zenixboot (D21 6.3: release builds the release keys, test builds the test key),
    rewritten only when they change"""
    if release:
        kd = keydir or os.path.join(HERE, "keys")
        pubs = sorted(os.path.join(kd, f) for f in (os.listdir(kd) if os.path.isdir(kd) else [])
                      if f.startswith("zenix-release-") and f.endswith(".pub"))
        if not pubs:
            die("a release build needs %s/zenix-release-*.pub (the public halves)" % kd)
    else:
        pubs = [testkey()[1]]
    raw = [raw_public(p) for p in pubs[:4]]
    if len(pubs) > 4:
        die("more than 4 release keys in %s (D21 6.3: current and next)" % kd)
    text = "/* made by tools/zsign.py cheader: the built-in public keys of zpkg and zenixboot (DESIGN D21 6.3) */\n"
    text += "#define ZPKG_KEYCLASS %d                 /* ZP_KEY_%s */\n" % (2 if release else 1, "RELEASE" if release else "TEST")
    text += "#define ZPKG_NKEYS %d\n" % len(raw)
    text += "static const unsigned char zpkg_keys[ZPKG_NKEYS][32] = {\n"
    for r in raw:
        text += "    { " + ", ".join("0x%02x" % b for b in r) + " },\n"
    text += "};\n"
    if not (os.path.exists(out) and open(out).read() == text):
        open(out + ".new", "w").write(text)
        os.replace(out + ".new", out)


def keyid(pub):
    return hashlib.sha256(pub).digest()[:8]


def digest(path, kind):
    data = open(path, "rb").read()
    if kind is None:
        kind = "bundle" if data[:4] == b"ZUP1" else None
    if kind is None:
        die("%s: not a bundle; say --kind index (or another kind D21 6.1 lists)" % path)
    if kind not in LABELS:
        die("unknown kind %r (D21 6.1: bundle, index)" % kind)
    if kind == "bundle":
        try:
            hdr, parts = mkzup.read_bundle(data)
        except ValueError as e:
            die("%s: %s" % (path, e))
        ntoc = len(parts)
        d = hashlib.sha256(data[:64] + data[mkzup.HDR:mkzup.HDR + mkzup.TOCE * ntoc]).digest()
        assert d == data[64:96]          # (read_bundle compared it)
        return kind, d, hdr["channel"]
    return kind, hashlib.sha256(data).digest(), index_channels(data)


def index_channels(data):
    """the channel(s) a zpkg package list names in its header (D22 3.3: the lines before the first "pkg"); a file
    that is not a "zpkgindex" list names none"""
    lines = data.split(b"\n")
    if not lines[0].startswith(b"zpkgindex "):
        return None
    chans = []
    for ln in lines[1:]:
        if ln.startswith(b"pkg ") or ln == b"pkg":
            break
        if ln.startswith(b"channel "):
            chans.append(ln[8:].decode(errors="replace"))
    if not chans:
        die("a zpkgindex list without a channel line (D22 3.3)")
    return chans


def message(kind, d):
    return LABELS[kind] + b"\0" + d


def sig_blob(key, pub, msg):
    """the 80-byte .sig of msg (label, NUL, digest) by the private key file key, whose public half is pub"""
    pa, data = key_pass(key)
    with tempfile.TemporaryDirectory(prefix="zsign.") as t:
        m = os.path.join(t, "msg")
        open(m, "wb").write(msg)
        rc, sig, err = openssl("pkeyutl", "-sign", "-inkey", key, "-rawin", "-in", m, *pa, data=data)
    if rc != 0 or len(sig) != 64:
        die("openssl could not sign%s: %s" % (" (a wrong passphrase?)" if pa else "", err.strip()[-300:]))
    blob = b"ZSG1" + bytes([1, 1, 0, 0]) + keyid(pub) + sig
    assert len(blob) == 80
    return blob


def raw_verify(pub, msg, sig):
    """msg's 64-byte Ed25519 signature against the raw public key pub, by OpenSSL"""
    with tempfile.TemporaryDirectory(prefix="zsign.") as t:
        m, sg, k = os.path.join(t, "msg"), os.path.join(t, "sig"), os.path.join(t, "pub")
        open(m, "wb").write(msg)
        open(sg, "wb").write(sig)
        open(k, "wb").write(ED25519_SPKI + pub)
        return openssl("pkeyutl", "-verify", "-pubin", "-inkey", k, "-keyform", "DER", "-rawin", "-in", m,
                       "-sigfile", sg)[0] == 0


def keys_records(data, name):
    """a key list file's records as lists of raw keys, its form checked (D21 amendment 1)"""
    if not data or len(data) % KEYS_REC or len(data) > KEYS_REC * KEYS_MAXREC:
        die("%s: not a key list (1-%d records of %d bytes)" % (name, KEYS_MAXREC, KEYS_REC))
    recs = []
    for i in range(len(data) // KEYS_REC):
        r = data[i * KEYS_REC:(i + 1) * KEYS_REC]
        k = r[5]
        if r[:5] != b"ZKL1\x01" or not 1 <= k <= KEYS_MAX or r[6:8] != b"\0\0" or int.from_bytes(r[8:12], "big") != i + 1 \
                or any(r[12 + 32 * k:KEYS_BODY]) or r[KEYS_BODY:KEYS_BODY + 8] != b"ZSG1" + bytes([1, 1, 0, 0]):
            die("%s: record %d is not a key list record" % (name, i + 1))
        recs.append([r[12 + 32 * j:44 + 32 * j] for j in range(k)])
    return recs


def keys_walk(data, builtin, name="the key list"):
    """the list of trusted raw keys after the file's records, from the built-in ones, as zc_keys_walk (crypto/zc/
    zc_keys.c); returns (keys, records applied) or dies with the reason"""
    cur, applied = list(builtin), 0
    for i, new in enumerate(keys_records(data, name)):
        r = data[i * KEYS_REC:(i + 1) * KEYS_REC]
        msg = KEYS_LABEL + b"\0" + hashlib.sha256(r[:KEYS_BODY]).digest()
        if r[KEYS_BODY + 8:KEYS_BODY + 16] != keyid(cur[0]):
            if not applied:
                continue
            die("%s: record %d is signed by key %s, not by the first key of the list before it (%s)"
                % (name, i + 1, r[KEYS_BODY + 8:KEYS_BODY + 16].hex(), keyid(cur[0]).hex()))
        if not raw_verify(cur[0], msg, r[KEYS_BODY + 16:]):
            die("%s: record %d: BAD signature" % (name, i + 1))
        cur, applied = new, applied + 1
    return cur, applied


def handover(path, key, pubs):
    new = [raw_public(p) for p in pubs]
    if not 1 <= len(new) <= KEYS_MAX:
        die("a key list has 1 to %d keys (never none: nobody could sign a release)" % KEYS_MAX)
    if len(set(new)) != len(new):
        die("the same key twice")
    old = open(path, "rb").read() if os.path.exists(path) else b""
    recs = keys_records(old, path) if old else []
    if len(recs) == KEYS_MAXREC:
        die("%s is full (%d records): the next change is a new zenixboot and new built-in keys" % (path, KEYS_MAXREC))
    pub = raw_public(key, private=True)
    if recs and recs[-1][0] != pub:
        die("%s: its list is handed over by key %s (the first one), and %s is key %s" %
            (path, keyid(recs[-1][0]).hex(), key, keyid(pub).hex()))
    if recs and recs[-1] == new:
        die("%s: that is the list it has" % path)
    body = b"ZKL1" + bytes([1, len(new), 0, 0]) + (len(recs) + 1).to_bytes(4, "big") + b"".join(new)
    body += bytes(KEYS_BODY - len(body))
    rec = body + sig_blob(key, pub, KEYS_LABEL + b"\0" + hashlib.sha256(body).digest())
    keys_walk(old + rec, recs[-1] if recs else [pub], path)       # what is written must be what the machines take
    with open(path + ".part", "wb") as f:
        f.write(old + rec)
        f.flush()
        os.fsync(f.fileno())
    os.replace(path + ".part", path)
    print("%s: record %d, signed by key %s; the list now: %s (the first one hands over)" %
          (path, len(recs) + 1, keyid(pub).hex(), " ".join(keyid(k).hex() for k in new)))
    if pub not in new:
        print("zsign: key %s is retired by this record: what it signed is refused once a machine has the list" % keyid(pub).hex())


def keys_show(path, pubs):
    data = open(path, "rb").read()
    for i, r in enumerate(keys_records(data, path)):
        print("record %d: %s, signed by key %s" % (i + 1, " ".join(keyid(k).hex() for k in r),
                                                  data[i * KEYS_REC + KEYS_BODY + 8:i * KEYS_REC + KEYS_BODY + 16].hex()))
    if pubs:
        cur, n = keys_walk(data, [raw_public(p) for p in pubs], path)
        print("%s: good; %d record%s applied from the given keys; trusted now: %s" %
              (path, n, "" if n == 1 else "s", " ".join(keyid(k).hex() for k in cur)))


def sign(path, key, kind):
    kind, d, channel = digest(path, kind)
    pub = raw_public(key, private=True)
    chans = channel if isinstance(channel, list) else [channel]
    for c in chans:
        if c in RELEASE_CHANNELS and os.path.exists(TEST_PUB) and pub == raw_public(TEST_PUB):
            die("%s is a release %s (channel %s): refusing to sign it with the test key" % (path, kind, c))
    blob = sig_blob(key, pub, message(kind, d))
    with open(path + ".sig.part", "wb") as f:
        f.write(blob)
    os.replace(path + ".sig.part", path + ".sig")
    print("%s.sig: %s, key %s" % (path, kind, keyid(pub).hex()))


def verify(path, sigpath, pubs, kind):
    kind, d, _ = digest(path, kind)
    s = open(sigpath, "rb").read()
    if len(s) != 80 or s[:4] != b"ZSG1" or s[4:8] != bytes([1, 1, 0, 0]):
        die("%s: not a ZSG1 format 1 Ed25519 signature file" % sigpath)
    tried = False
    for p in pubs:                       # a public key file, or 32 raw bytes (a key list's)
        raw = p if isinstance(p, bytes) else raw_public(p)
        if keyid(raw) != s[8:16]:
            continue
        tried = True
        if raw_verify(raw, message(kind, d), s[16:]):
            print("%s: good signature (%s) by %s, key %s" % (path, kind, "a key of the key list" if isinstance(p, bytes) else p, s[8:16].hex()))
            return 0
    die("%s: %s" % (path, "BAD signature" if tried else "signed by key %s, which is not among the given ones" % s[8:16].hex()))


def main(a):
    global PASSIN
    if not a:
        sys.exit(__doc__)
    cmd, rest, key, kind, pubs = a[0], [], DEFAULT_KEY, None, []
    i = 1
    while i < len(a):
        if a[i] in ("--key", "--kind", "--pub", "--passin") and i + 1 < len(a):
            if a[i] == "--key":
                key = a[i + 1]
            elif a[i] == "--kind":
                kind = a[i + 1]
            elif a[i] == "--passin":
                PASSIN = a[i + 1]
            else:
                pubs.append(a[i + 1])
            i += 2
        else:
            rest.append(a[i])
            i += 1
    if cmd == "sign" and len(rest) == 1:
        sign(rest[0], key, kind)
    elif cmd == "verify" and len(rest) in (1, 2) and pubs:
        sys.exit(verify(rest[0], rest[1] if len(rest) == 2 else rest[0] + ".sig", pubs, kind))
    elif cmd == "testkey" and not rest:
        k, p = testkey()
        print("%s %s (key %s)" % (k, p, keyid(raw_public(p)).hex()))
    elif cmd == "cheader" and len(rest) in (1, 2, 3) and (len(rest) == 1 or rest[1] == "--release"):
        cheader(rest[0], len(rest) >= 2, rest[2] if len(rest) == 3 else None)
    elif cmd == "handover" and len(rest) >= 2:
        handover(rest[0], key, rest[1:])
    elif cmd == "keys" and len(rest) == 1:
        keys_show(rest[0], pubs)
    elif cmd == "keyid" and len(rest) == 1:
        print(keyid(raw_public(rest[0])).hex())
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])

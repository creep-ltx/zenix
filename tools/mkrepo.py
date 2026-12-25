#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""zpkg's package repository on the PC (DESIGN D22, docs/d22-zpkg.md 3 and 6): plain files for a static web server.

  mkrepo.py add REPO CHANNEL BUILD [OPTIONS]     the packages of a build into a channel: versions only for what
                                                 changed (3.4), the pool files, a new list, everything signed
  mkrepo.py promote REPO FROM TO [OPTIONS]       a new TO list naming exactly FROM's pool files (testing -> stable)
  mkrepo.py resign REPO CHANNEL [OPTIONS]        the same files under a new serial, date and expiry (the weekly run)
  mkrepo.py snapshot REPO CHANNEL NAME [--key K] snapshots/NAME/: the channel's current list with "snapshot NAME"
                                                 added, signed, and its latest (amendment 1: the name is signed)
  mkrepo.py keys REPO CHANNEL FILE               the key list FILE (tools/zsign.py handover; DESIGN D21 amendment 1)
                                                 published as CHANNEL/keys: it must continue the one there. Every
                                                 list made afterwards names it ("keys N"); run resign next
  mkrepo.py prune REPO                           the pool down to what a list or snapshot names plus the previous
                                                 version of every package; each channel's lists but the last two
  mkrepo.py check REPO [--pub PUB]... [--test-pub PUB]... [--today YYYYMMDD]
                                                 every list, signature, size, SHA-256 and bundle as zpkg would check
                                                 them; exit 1 with every problem said
  mkrepo.py installdb REPO CHANNEL OUTDIR        the channel's manifests (the repository's versions) for an image's
                                                 package database (3.4; tools/mkzup.py installdb takes OUTDIR as PKGDIR)
  mkrepo.py nextsys REPO CHANNEL                 the string the channel's next system has (DESIGN D86): a release
                                                 builds with ZVSTR= that (the kernel carries it)

BUILD is a build directory: BUILD/kernel.bin and BUILD/pkg/ (tools/mkzup.py packages: NAME.manifest, NAME.tgz and
the list). OPTIONS: --key KEY (default tools/zsign.py's release key), --date YYYYMMDD (the signing day; default
today), --expires-days N (default 60, owner question 3), --max-date-gap DAYS (default 400: a list's date may not be
before the previous list's nor more than this after it, a PC with a wrong clock). The test channel is signed with
the TEST key (tools/zsign.py testkey); a release channel (testing, stable) never is.

The layout (3.2): pool/NAME-VNUM.zup and .sig (a package bundle: one package, no kernel), pool/zenix-VNUM.zup and
.sig (the system bundle: the kernel and the base group only), CHANNEL/latest ("zpkglatest 1 SERIAL", written last),
CHANNEL/index-SERIAL and .sig (the list, 3.3). Every published file but latest is immutable: a pool file that exists
with other bytes is refused, never replaced.

Versions (3.4): a package is changed when its manifest differs in anything but its own version line and the versions
of its "depends" lines (the repository gives those); the base group is changed when the kernel differs with its ZVER record masked or any
base-group package changed, and then the system and every base-group package get the build's version. A changed
package gets the build's version; its "depends base" line and its bundle header's minimum become the oldest system
in the pool whose interface level (the kernel's "ZABI", DESIGN D76) is at least the build's, never newer than the
channel's current base version (a kernel without "ZABI": the channel's current base version) (a bootstrap package of tools/mkzup.py BOOTSTRAP keeps the older base it names: D22 4.5 as
built), and its other dependencies the versions the new list gives them; the change rule ignores every dependency's
version. An unchanged package keeps its pool file. A dependency the new list does not have is refused.

Version strings (DESIGN D86, docs/d86-package-versions.md): x.y.z. A package whose build string is a series x.y
(tools/mkzup.py) gets x.y.0 when it is new to the channel, the listed x.y.z with z + 1 when it changed, x.y.0 when its
listed series is another (republished even when unchanged), and once, when its listed string is not x.y.z at all (the
lists before D86), x.y.N with N its versions in the channel's lists less one, plus one if it changed (republished even
when unchanged). The system is counted the same way over system releases, its string fixed before the build (nextsys,
the kernel's ZVER); a new system's string must be nextsys's on a release channel (and whenever it is x.y.z), and is
written into its base-group manifests. A build string that is not a series (a test's) is published as it is.
"""
import datetime
import hashlib
import os
import re
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mkzup  # noqa: E402
import zsign  # noqa: E402

CHANNELS = ("test", "testing", "stable")
RELEASE = ("testing", "stable")
SYSNAME = "zenix"
SYSZNAME = "zenixz"
INDEX_MAX = 256 * 1024                    # zpkg refuses a bigger list (3.3)
LATEST_MAX = 64
SIG_SIZE = 80
MAXDEP = 8                                # zup's manifest limit (user/zup.c MAXDEP)
MAXTAKES = 8
NAME_RE = re.compile(r'^[a-z0-9][a-z0-9.+-]{0,23}$')
VSTR_RE = re.compile(r'^[\x21-\x7e]{1,15}$')
SHA_RE = re.compile(r'^[0-9a-f]{64}$')
NUM_RE = re.compile(r'^[0-9]{1,10}$')
XYZ_RE = re.compile(r'^([0-9]{1,5})\.([0-9]{1,5})\.([0-9]{1,5})$')      # D86: a release's string
XY_RE = re.compile(r'^([0-9]{1,5})\.([0-9]{1,5})(\.[0-9]{1,5})?$')        # a build's series (x.y, or x.y.z: its x.y)
SNAP_RE = re.compile(r'^(?!.*\.part\Z)[A-Za-z0-9][A-Za-z0-9._-]{0,31}\Z')    # NAME.part: a cut run's folder


def die(msg):
    sys.stderr.write("mkrepo: %s\n" % msg)
    sys.exit(1)


class Bad(Exception):
    pass


# ---- dates ----
def ymd(n):
    """YYYYMMDD -> date, or Bad"""
    try:
        if n // 10000 < 1970:
            raise ValueError
        return datetime.date(n // 10000, n // 100 % 100, n % 100)
    except ValueError:
        raise Bad("%d is not a date" % n)


def num(s, what):
    if not NUM_RE.match(s) or int(s) > 0xFFFFFFFF:
        raise Bad("%s: %r is not a number" % (what, s))
    return int(s)


# ---- the list (3.3) ----
def parse_latest(data):
    if len(data) > LATEST_MAX:
        raise Bad("latest is longer than %d bytes" % LATEST_MAX)
    t = data.decode("ascii", errors="replace")
    if t.endswith("\n"):
        t = t[:-1]
    w = t.split(" ")
    if len(w) != 3 or w[0] != "zpkglatest" or w[1] != "1":
        raise Bad("latest is not a \"zpkglatest 1 SERIAL\" line")
    return num(w[2], "latest")


def latest_text(serial):
    return ("zpkglatest 1 %d\n" % serial).encode()


def parse_index(data):
    """the list's grammar, as zpkg's parser (user/zpkg/index.c) takes it -> dict; Bad with the reason"""
    if len(data) > INDEX_MAX:
        raise Bad("the list is longer than %d bytes" % INDEX_MAX)
    if any(b != 10 and not 32 <= b < 127 for b in data):
        raise Bad("the list has a byte that is not printable ASCII")
    lines = data.decode("ascii").split("\n")
    if lines[0] != "zpkgindex 1":
        raise Bad("not a \"zpkgindex 1\" list")
    ix = {"pkgs": {}, "order": []}
    cur = None
    for no, ln in enumerate(lines[1:], 2):
        if not ln:
            continue
        w = ln.split(" ")
        if "" in w and w[0] != "desc":
            raise Bad("line %d: an empty word" % no)
        k, a = w[0], w[1:]
        where = "line %d (%s)" % (no, k)
        if k == "pkg":
            if len(a) != 1 or not NAME_RE.match(a[0]):
                raise Bad("%s: a bad package name" % where)
            if a[0] in ix["pkgs"]:
                raise Bad("%s: %s twice" % (where, a[0]))
            cur = {"name": a[0], "deps": [], "takes": [], "group": None, "file": None, "desc": None}
            ix["pkgs"][a[0]] = cur
            ix["order"].append(a[0])
            continue
        if cur is None:
            if k in ("channel", "snapshot", "serial", "date", "expires", "system", "systemz", "keys") and k in ix:
                raise Bad("%s: twice" % where)
            if k == "channel":
                if len(a) != 1:
                    raise Bad(where)
                ix["channel"] = a[0]
            elif k == "snapshot":                      # amendment 1: the snapshot this list is
                if len(a) != 1 or not SNAP_RE.match(a[0]):
                    raise Bad(where)
                ix["snapshot"] = a[0]
            elif k in ("serial", "date", "expires"):
                if len(a) != 1:
                    raise Bad(where)
                ix[k] = num(a[0], where)
                if k != "serial":
                    ymd(ix[k])
            elif k == "keys":                          # D21 amendment 1: the records of CHANNEL/keys
                if len(a) != 1:
                    raise Bad(where)
                ix[k] = num(a[0], where)
                if not 1 <= ix[k] <= zsign.KEYS_MAXREC:
                    raise Bad(where)
            elif k in ("system", "systemz"):           # systemz: the same system with the kernel for a ZenixFS root (DESIGN D34)
                if len(a) != 7 or a[5] != "min":
                    raise Bad("%s: %s VNUM VSTR FILE SIZE SHA256 min MIN" % (where, k))
                v = num(a[0], where)
                if not VSTR_RE.match(a[1]) or a[2] != "%s-%d.zup" % (SYSNAME if k == "system" else SYSZNAME, v) or not SHA_RE.match(a[4]):
                    raise Bad(where)
                ix[k] = {"vnum": v, "vstr": a[1], "file": a[2], "fsize": num(a[3], where), "sha": a[4],
                         "min": num(a[6], where)}
                if not 96 < ix[k]["fsize"] <= mkzup.MAXSIZE:
                    raise Bad("%s: a bad size" % where)
            continue                                   # other header words: a later list's (growth), ignored
        if k == "version":
            if len(a) != 2 or "vnum" in cur or not VSTR_RE.match(a[1]):
                raise Bad(where)
            cur["vnum"], cur["vstr"] = num(a[0], where), a[1]
        elif k == "group":
            if len(a) != 1 or a[0] != "base" or cur["group"]:
                raise Bad("%s: only \"group base\", once" % where)
            cur["group"] = a[0]
        elif k == "file":
            if len(a) != 3 or cur["file"] or not SHA_RE.match(a[2]):
                raise Bad(where)
            cur["file"] = {"name": a[0], "fsize": num(a[1], where), "sha": a[2]}
            if not 96 < cur["file"]["fsize"] <= mkzup.MAXSIZE:
                raise Bad("%s: a bad size" % where)
        elif k == "size":
            if len(a) != 1 or "size" in cur:
                raise Bad(where)
            cur["size"] = num(a[0], where)
        elif k == "depends":
            if len(a) != 2 or not NAME_RE.match(a[0]) or len(cur["deps"]) == MAXDEP:
                raise Bad("%s: NAME VERSION, at most %d" % (where, MAXDEP))
            cur["deps"].append((a[0], num(a[1], where)))
        elif k == "takes":
            if len(a) != 1 or not NAME_RE.match(a[0]) or len(cur["takes"]) == MAXTAKES:
                raise Bad("%s: NAME, at most %d" % (where, MAXTAKES))
            cur["takes"].append(a[0])
        elif k == "desc":
            d = ln[5:]
            if cur["desc"] is not None or not 1 <= len(d) <= 72:
                raise Bad("%s: 1-72 characters" % where)
            cur["desc"] = d
        # other words in a block: growth, ignored
    for k in ("channel", "serial", "date", "expires", "system"):
        if k not in ix:
            raise Bad("the list has no %s line" % k)
    if ix["expires"] < ix["date"]:
        raise Bad("the list expires before its date")
    for n, p in ix["pkgs"].items():
        if "vnum" not in p or "size" not in p:
            raise Bad("package %s: no version or size line" % n)
        if p["file"] is None and p["group"] != "base":
            raise Bad("package %s: no file line" % n)
        if p["file"] is not None and p["file"]["name"] != "%s-%d.zup" % (n, p["vnum"]):
            raise Bad("package %s: its file is not %s-%d.zup" % (n, n, p["vnum"]))
    return ix


def index_text(ix):
    s = ix["system"]
    out = ["zpkgindex 1", "channel %s" % ix["channel"]] + \
        (["snapshot %s" % ix["snapshot"]] if ix.get("snapshot") else []) + \
        ["serial %d" % ix["serial"], "date %d" % ix["date"], "expires %d" % ix["expires"]] + \
        (["keys %d" % ix["keys"]] if ix.get("keys") else []) + \
        ["system %d %s %s %d %s min %d" % (s["vnum"], s["vstr"], s["file"], s["fsize"], s["sha"], s["min"])]
    if ix.get("systemz"):
        s = ix["systemz"]
        out.append("systemz %d %s %s %d %s min %d" % (s["vnum"], s["vstr"], s["file"], s["fsize"], s["sha"], s["min"]))
    for n in sorted(ix["pkgs"]):
        p = ix["pkgs"][n]
        out.append("pkg %s" % n)
        out.append("version %d %s" % (p["vnum"], p["vstr"]))
        if p["group"]:
            out.append("group %s" % p["group"])
        if p["file"]:
            out.append("file %s %d %s" % (p["file"]["name"], p["file"]["fsize"], p["file"]["sha"]))
        out.append("size %d" % p["size"])
        out += ["depends %s %d" % d for d in p["deps"]]
        out += ["takes %s" % t for t in p["takes"]]
        if p["desc"]:
            out.append("desc %s" % p["desc"])
    data = ("\n".join(out) + "\n").encode()
    if len(data) > INDEX_MAX:
        die("the list would be %d bytes, more than zpkg takes (%d)" % (len(data), INDEX_MAX))
    return data


# ---- the repository's state ----
def chdir_of(repo, channel):
    if channel not in CHANNELS:
        die("unknown channel %r (%s)" % (channel, ", ".join(CHANNELS)))
    return os.path.join(repo, channel)


def current(repo, channel, d=None):
    """(serial, index dict) of a channel's current list, or (0, None)"""
    d = d or chdir_of(repo, channel)
    lp = os.path.join(d, "latest")
    if not os.path.exists(lp):
        return 0, None
    try:
        serial = parse_latest(open(lp, "rb").read())
        ix = parse_index(open(os.path.join(d, "index-%d" % serial), "rb").read())
    except (Bad, OSError) as e:
        die("%s: the current list cannot be read: %s" % (d, e))
    if ix["serial"] != serial:
        die("%s: latest says %d, its list says %d" % (d, serial, ix["serial"]))
    return serial, ix


def pool_bundle(repo, fname):
    data = open(os.path.join(repo, "pool", fname), "rb").read()
    try:
        hdr, parts = mkzup.read_bundle(data)
    except ValueError as e:
        die("pool/%s: %s" % (fname, e))
    return hdr, dict(parts)


def pool_levels(repo):
    """{system version: interface level} of every system bundle in the pool (zenix-V.zup, zenixz-V.zup; DESIGN D76),
    a kernel without a "ZABI" record level 0"""
    out = {}
    pool = os.path.join(repo, "pool")
    for f in sorted(os.listdir(pool)) if os.path.isdir(pool) else []:
        m = re.match(r'^(%s|%s)-([0-9]+)\.zup$' % (SYSNAME, SYSZNAME), f)
        if not m:
            continue
        k = pool_bundle(repo, f)[1].get("boot/zenix")
        if k is not None:
            v = int(m.group(2))
            out[v] = max(out.get(v, 0), mkzup.kernel_abi(k))
    return out


def base_floor(levels, level, sysv):
    """the oldest system a changed package of interface level LEVEL runs on: the oldest in the pool of at least that
    level, never newer than the channel's system SYSV; level 0 (a kernel without "ZABI") is the channel's system"""
    if not level:
        return sysv
    ok = [v for v, lv in levels.items() if lv >= level and v <= sysv]
    return min(ok) if ok else sysv


def write_new(path, data):
    """an immutable file: written once; the same bytes again is fine, other bytes are refused"""
    if os.path.exists(path):
        if open(path, "rb").read() != data:
            die("%s exists with other content: a published file is never changed" % path)
        return False
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".part", "wb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    os.replace(path + ".part", path)
    return True


def sign(path, key, kind):
    zsign.sign(path, key, kind)


def check_key(channel, key):
    if not os.path.exists(key):
        die("no signing key %s" % key)
    if channel in RELEASE and os.path.exists(zsign.TEST_PUB) and \
            zsign.raw_public(key, private=True) == zsign.raw_public(zsign.TEST_PUB):
        die("%s is a release channel: refusing to sign it with the test key (D22 5.1)" % channel)


def keys_records(d):
    """the records of DIR/keys (the key list, D21 amendment 1), 0 when there is none"""
    kf = os.path.join(d, "keys")
    return len(zsign.keys_records(open(kf, "rb").read(), kf)) if os.path.exists(kf) else 0


def put_keys(repo, channel, path):
    new = open(path, "rb").read()
    zsign.keys_records(new, path)
    d = chdir_of(repo, channel)
    kf = os.path.join(d, "keys")
    old = open(kf, "rb").read() if os.path.exists(kf) else b""
    if len(new) <= len(old) or new[:len(old)] != old:
        die("%s does not continue %s (the same list, an older one, or another): a published key list only grows" % (path, kf))
    os.makedirs(d, exist_ok=True)
    with open(kf + ".part", "wb") as f:
        f.write(new)
        f.flush()
        os.fsync(f.fileno())
    os.replace(kf + ".part", kf)
    print("%s/keys: %d records. The machines hear of it from the next list: mkrepo.py resign %s %s" %
          (channel, len(new) // zsign.KEYS_REC, repo, channel))


def publish(repo, channel, ix, prev, opts):
    """write CHANNEL/index-SERIAL, its .sig, then latest; ix holds channel, system and pkgs"""
    date = opts["date"]
    if prev is not None:
        if date < prev["date"]:
            die("the date %d is before the previous list's (%d): check the PC's clock" % (date, prev["date"]))
        if (ymd(date) - ymd(prev["date"])).days > opts["gap"]:
            die("the date %d is more than %d days after the previous list's (%d): check the PC's clock "
                "(--max-date-gap)" % (date, opts["gap"], prev["date"]))
    named = [ix["system"]["vnum"]] + [p["vnum"] for p in ix["pkgs"].values()]
    d = chdir_of(repo, channel)
    os.makedirs(d, exist_ok=True)
    # above every list in the directory, also one a cut run wrote but never named in latest (never published)
    serial = max([date * 100, max(named)] + [s + 1 for s in serials(d)] + ([prev["serial"] + 1] if prev else []))
    if serial > date * 100 + 99:
        die("no serial left for %d (the previous is %d, the newest version named %d): a list's serial is at most "
            "its date x 100 + 99" % (date, prev["serial"] if prev else 0, max(named)))
    ix["serial"], ix["date"] = serial, date
    ix["expires"] = int((ymd(date) + datetime.timedelta(days=opts["expires"])).strftime("%Y%m%d"))
    ix["keys"] = keys_records(d)                        # the list names the channel's key list (D21 amendment 1)
    data = index_text(ix)
    parse_index(data)                                   # what is written must be what zpkg reads
    p = os.path.join(d, "index-%d" % serial)
    write_new(p, data)
    sign(p, opts["key"], "index")
    with open(os.path.join(d, "latest.part"), "wb") as f:
        f.write(latest_text(serial))
        f.flush()
        os.fsync(f.fileno())
    os.replace(os.path.join(d, "latest.part"), os.path.join(d, "latest"))
    print("%s/latest: %d (%d packages, system %d, expires %d)" % (channel, serial, len(ix["pkgs"]),
                                                                  ix["system"]["vnum"], ix["expires"]))
    return serial


# ---- add (3.4) ----
def masked_manifest(text, is_base, base_names):
    """the manifest without what the repository gives: its own version, and every dependency's version (3.4; the
    published versions are written in by rewrite_deps)"""
    out = []
    for ln in text.decode().split("\n"):
        w = ln.split(" ")
        if w[0] == "version":
            continue
        if w[0] == "depends" and len(w) == 3:
            out.append("depends %s *" % w[1])
            continue
        out.append(ln)
    return "\n".join(out)


def masked_kernel(img):
    i = img.find(b"ZVER")
    while i >= 0 and i + 24 > len(img):
        i = img.find(b"ZVER", i + 1)
    if i < 0:
        die("the kernel has no ZVER record")
    if img[-8:-4] == b"ZSUM":           # (mkzexe.py --delta: the file's sum, the version's bytes in it)
        img = img[:-8]
    return img[:i + 4] + bytes(20) + img[i + 24:]


def installed_size(m):
    return sum(e[5] for e in m["entries"] if e[0] in "fc")


def add_dep(text, name, vnum):
    """a "depends NAME VNUM" line after the last depends line (or the version line)"""
    lines = text.decode().split("\n")
    if any(ln.split(" ")[:2] == ["depends", name] for ln in lines):
        return text
    at = max(i for i, ln in enumerate(lines) if ln.startswith("depends ") or ln.startswith("version ") or ln.startswith("group "))
    return "\n".join(lines[:at + 1] + ["depends %s %d" % (name, vnum)] + lines[at + 1:]).encode()


def rewrite_deps(text, base, vers, keep_base=False):
    """"depends base" to the channel's base (unless keep_base: a package pinned to an older base, mkzup.BOOTSTRAP), and
    every other "depends X" to X's version in the new list (the build's own number otherwise names a version the
    repository may not give: choice 2 of D22's steps 2-3)"""
    out = []
    for ln in text.decode().split("\n"):
        w = ln.split(" ")
        if w[0] == "depends" and len(w) == 3:
            if w[1] == "base":
                if not keep_base:
                    ln = "depends base %d" % base
            elif w[1] in vers:
                ln = "depends %s %d" % (w[1], vers[w[1]])
        out.append(ln)
    return "\n".join(out).encode()


def block_of(m, fname=None, blob=None):
    return {"name": m["name"], "vnum": m["vnum"], "vstr": m["vstr"], "group": m["group"],
            "file": {"name": fname, "fsize": len(blob), "sha": hashlib.sha256(blob).hexdigest()} if fname else None,
            "size": installed_size(m), "deps": list(m["deps"]), "takes": list(m["takes"]), "desc": m["desc"]}


# ---- version strings (DESIGN D86) ----
def series_of(s):
    """x.y of a build's string, None if it is not one (a test's own string, published as it is)"""
    m = XY_RE.match(s or "")
    return "%s.%s" % (int(m.group(1)), int(m.group(2))) if m else None


def same_series(s, series):
    """is S a release string x.y.z of SERIES?"""
    m = XYZ_RE.match(s or "")
    return bool(m) and "%s.%s" % (int(m.group(1)), int(m.group(2))) == series


_hist = {}


def history(repo, channel):
    """(the system versions, {package: its versions}) every list of the channel ever named (the one-time move)"""
    if (repo, channel) not in _hist:
        d = chdir_of(repo, channel)
        sysv, pk = set(), {}
        for f in sorted(os.listdir(d)) if os.path.isdir(d) else []:
            if not re.match(r'^index-[0-9]+$', f):
                continue
            try:
                ix = parse_index(open(os.path.join(d, f), "rb").read())
            except (Bad, OSError):
                continue
            sysv.add(ix["system"]["vnum"])
            for n, p in ix["pkgs"].items():
                pk.setdefault(n, set()).add(p["vnum"])
        _hist[(repo, channel)] = (sysv, pk)
    return _hist[(repo, channel)]


def next_string(series, old, changed, count):
    """the string a package of SERIES gets, listed as OLD (None: new to the channel), CHANGED or not; COUNT() the
    versions the channel listed of it. -> (string, republish even if unchanged)"""
    if old is None:
        s, forced = series + ".0", False
    elif same_series(old, series):
        s, forced = ("%s.%d" % (series, int(XYZ_RE.match(old).group(3)) + 1) if changed else old), False
    elif XYZ_RE.match(old):
        s, forced = series + ".0", True                       # another series: decided on purpose
    else:                                                      # before D86 ("0.2"): its history, once
        s, forced = "%s.%d" % (series, max(count() - 1, 0) + (1 if changed else 0)), True
    if not VSTR_RE.match(s):
        die("the version string %r is longer than 15 characters" % s)
    return s, forced


def next_system(repo, channel, series, old):
    """the string of the channel's next system (OLD: the channel's current list, or None)"""
    return next_string(series, old["system"]["vstr"] if old else None, True,
                       lambda: len(history(repo, channel)[0]))[0]


def set_vstr(text, vstr):
    """the manifest with its version line's string VSTR"""
    out = []
    for ln in text.decode().split("\n"):
        w = ln.split(" ")
        if w[0] == "version" and len(w) == 3:
            ln = "version %s %s" % (w[1], vstr)
        out.append(ln)
    return "\n".join(out).encode()


def add(repo, channel, build, opts):
    check_key(channel, opts["key"])
    pkgdir = os.path.join(build, "pkg")
    try:
        names = open(os.path.join(pkgdir, "list")).read().split()
        kimg = open(os.path.join(build, "kernel.bin"), "rb").read()
    except OSError as e:
        die("%s: not a build (%s)" % (build, e))
    bv, bvstr = mkzup.kernel_version(kimg)
    if bv is None:
        die("the kernel has no ZVER record")
    blevel = mkzup.kernel_abi(kimg)
    if blevel:                                               # DESIGN D76: the tree's level must be honest
        import abi
        why = abi.check()
        if why:
            die(why)
    man, tgz, m = {}, {}, {}
    for n in names:
        man[n] = open(os.path.join(pkgdir, n + ".manifest"), "rb").read()
        if n in mkzup.BOOTSTRAP_DEP and mkzup.BOOTSTRAP_DEP[n] in names:      # D22 4.5's bootstrap (mkzup.py)
            man[n] = add_dep(man[n], mkzup.BOOTSTRAP_DEP[n], bv)
        tgz[n] = open(os.path.join(pkgdir, n + ".tgz"), "rb").read()
        m[n] = mkzup.parse_manifest(man[n])
        if m[n]["name"] != n or m[n]["vnum"] != bv:
            die("%s: the manifest says %s %d, the build is %d" % (n, m[n]["name"], m[n]["vnum"], bv))
        if n in (SYSNAME, SYSZNAME):
            die("a package may not be called %s (a system bundle's pool name)" % n)
    base_names = [n for n in names if m[n]["group"] == mkzup.BASE_GROUP]
    if not base_names:
        die("the build has no base-group package")
    serial, old = current(repo, channel)
    os.makedirs(os.path.join(repo, "pool"), exist_ok=True)

    # the base group: changed?
    base_changed = old is None
    old_sys = None
    if old is not None:
        _, old_sys = pool_bundle(repo, old["system"]["file"])
        oldk = old_sys.get("boot/zenix")
        old_base = sorted(k[4:-9] for k in old_sys if k.endswith(".manifest"))
        if oldk is None or masked_kernel(oldk) != masked_kernel(kimg) or old_base != sorted(base_names):
            base_changed = True
        kz0 = os.path.join(build, "kernel-zfs.bin")
        if os.path.exists(kz0):                               # DESIGN D34: a change only in the ZenixFS kernel is a new system too
            if old.get("systemz") is None:
                base_changed = True
            else:
                _, oz = pool_bundle(repo, old["systemz"]["file"])
                if masked_kernel(oz["boot/zenix"]) != masked_kernel(open(kz0, "rb").read()):
                    base_changed = True
        elif old.get("systemz"):
            print("mkrepo: NOTE: the channel had a ZenixFS system (systemz), this build has no kernel-zfs.bin: the new list has none; ZenixFS roots are told so")
        for n in base_names:                                  # always (it was the else above: hidden while every
            if masked_manifest(old_sys["pkg/%s.manifest" % n], True, base_names) != \
                    masked_manifest(man[n], True, base_names):   # release's kernel differed, D86 section 7)
                base_changed = True
    # D86: the system's string; a system listed with a string of another series or before D86 is republished
    sys_series = series_of(bvstr) if XYZ_RE.match(bvstr) else None
    if sys_series and old is not None and not same_series(old["system"]["vstr"], sys_series):
        base_changed = True
    if base_changed:
        if sys_series:
            want = next_system(repo, channel, sys_series, old)
            if bvstr != want:
                die("the build's system string is %s, the channel's next system is %s: build with "
                    "ZVSTR=$(tools/mkrepo.py nextsys REPO %s) (DESIGN D86)" % (bvstr, want, channel))
            for n in base_names:                              # the base group carries the system's string
                man[n] = set_vstr(man[n], bvstr)
                m[n] = mkzup.parse_manifest(man[n])
        elif channel in RELEASE:
            die("the build's system string %r is not x.y.z: a release builds with "
                "ZVSTR=$(tools/mkrepo.py nextsys REPO %s) (DESIGN D86)" % (bvstr, channel))
    # D86: each other package's string: forced = republished though unchanged (another series, or before D86)
    pseries, forced = {}, set()
    for n in names:
        if n in base_names:
            continue
        pseries[n] = series_of(m[n]["vstr"])
        ob = old["pkgs"].get(n) if old else None
        if pseries[n] and ob is not None and not same_series(ob["vstr"], pseries[n]):
            forced.add(n)
    # moved paths (D22 amendment 3), before anything is written: what machines install now against the history
    will = set(base_names) if base_changed else set()
    for n in names:
        ob = old["pkgs"].get(n) if old else None
        if n in base_names:
            continue
        if ob is not None and ob["group"] is None and ob["file"]:
            _, op = pool_bundle(repo, ob["file"]["name"])
            if masked_manifest(op["pkg/%s.manifest" % n], False, base_names) == masked_manifest(man[n], False, base_names) \
                    and n not in forced:
                continue
        will.add(n)
    new_m = ("zup" in tgz and RULE_M in tar_member(tgz["zup"], "sbin/zup")) if base_changed else zup_has_rule_m(old_sys)
    check_moves(repo, chdir_of(repo, channel), {n: m[n] for n in names}, will, new_m)
    pkgs = {}
    levels = pool_levels(repo)
    if base_changed:
        below = [lv for v, lv in levels.items() if v < bv]
        if below and blevel < max(below):
            die("the system interface level went down (%d, the pool has a system of level %d): never lowered" %
                (blevel, max(below)))
        if old is not None and bv <= old["system"]["vnum"]:
            die("the base group changed, but the build's version %d is not above the channel's system %d" %
                (bv, old["system"]["vnum"]))
        sysv = bv
        parts = [(b"boot/zenix", kimg)]
        for n in base_names:
            parts += [(("pkg/%s.manifest" % n).encode(), man[n]), (("pkg/%s.tgz" % n).encode(), tgz[n])]
        blob = mkzup.bundle_bytes(parts, bv, bvstr, bv // 100, 0, channel)
        fname = "%s-%d.zup" % (SYSNAME, bv)
        if write_new(os.path.join(repo, "pool", fname), blob) or not os.path.exists(os.path.join(repo, "pool", fname + ".sig")):
            sign(os.path.join(repo, "pool", fname), opts["key"], "bundle")
        system = {"vnum": bv, "vstr": bvstr, "file": fname, "fsize": len(blob),
                  "sha": hashlib.sha256(blob).hexdigest(), "min": 0}
        levels[bv] = max(levels.get(bv, 0), blevel)
        for n in base_names:
            pkgs[n] = block_of(m[n])
        systemz = None
        kz = os.path.join(build, "kernel-zfs.bin")
        if os.path.exists(kz):                                # DESIGN D34: the same bundle with the kernel for a ZenixFS root
            zimg = open(kz, "rb").read()
            if mkzup.kernel_version(zimg)[0] != bv:
                die("kernel-zfs.bin is not version %d" % bv)
            blobz = mkzup.bundle_bytes([(b"boot/zenix", zimg)] + parts[1:], bv, bvstr, bv // 100, 0, channel)
            fz = "%s-%d.zup" % (SYSZNAME, bv)
            if write_new(os.path.join(repo, "pool", fz), blobz) or not os.path.exists(os.path.join(repo, "pool", fz + ".sig")):
                sign(os.path.join(repo, "pool", fz), opts["key"], "bundle")
            systemz = {"vnum": bv, "vstr": bvstr, "file": fz, "fsize": len(blobz),
                       "sha": hashlib.sha256(blobz).hexdigest(), "min": 0}
    else:
        systemz = old.get("systemz")
        system = dict(old["system"])
        sysv = system["vnum"]
        for n in base_names:
            pkgs[n] = dict(old["pkgs"][n]) if n in old["pkgs"] else block_of(mkzup.parse_manifest(old_sys["pkg/%s.manifest" % n]))

    # the other packages: first which changed (their versions), then each changed one with its dependencies' versions
    changed, vstrs = [], {}
    for n in names:
        if n in base_names:
            continue
        ob = old["pkgs"].get(n) if old else None
        same = False
        if ob is not None and ob["group"] is None and ob["file"]:
            _, op = pool_bundle(repo, ob["file"]["name"])
            same = masked_manifest(op["pkg/%s.manifest" % n], False, base_names) == masked_manifest(man[n], False, base_names)
            if same and n not in forced:
                pkgs[n] = dict(ob)
                continue
            if bv <= ob["vnum"]:
                die("%s changed, but the build's version %d is not above the channel's %d" % (n, bv, ob["vnum"]))
        vstrs[n] = m[n]["vstr"] if not pseries[n] else \
            next_string(pseries[n], ob["vstr"] if ob else None, not same, lambda: len(history(repo, channel)[1].get(n, ())))[0]
        changed.append(n)
    vers = {n: (bv if n in changed else pkgs[n]["vnum"]) for n in names if n not in base_names}
    floor = base_floor(levels, blevel, sysv)                 # D76: the oldest system these packages run on
    for n in changed:
        pin = mkzup.BOOTSTRAP.get(n)
        if pin is not None and dict(m[n]["deps"]).get("base") != pin:
            die("%s: a bootstrap package must say depends base %d (tools/mkzup.py BOOTSTRAP)" % (n, pin))
        text = set_vstr(rewrite_deps(man[n], floor, vers, keep_base=pin is not None), vstrs[n])
        mm = mkzup.parse_manifest(text)
        parts = [(("pkg/%s.manifest" % n).encode(), text), (("pkg/%s.tgz" % n).encode(), tgz[n])]
        blob = mkzup.bundle_bytes(parts, bv, mm["vstr"], bv // 100, floor if pin is None else pin, channel)
        fname = "%s-%d.zup" % (n, bv)
        if write_new(os.path.join(repo, "pool", fname), blob) or not os.path.exists(os.path.join(repo, "pool", fname + ".sig")):
            sign(os.path.join(repo, "pool", fname), opts["key"], "bundle")
        pkgs[n] = block_of(mm, fname, blob)

    # every dependency must be met by the new list
    for n, p in pkgs.items():
        for d, v in p["deps"]:
            if d not in pkgs or pkgs[d]["vnum"] < v:
                die("%s needs %s %d, and the list would have %s: the build's other dependencies name versions the "
                    "repository did not give (D22 3.4 rewrites only \"depends base\")" %
                    (n, d, v, ("%s %d" % (d, pkgs[d]["vnum"])) if d in pkgs else "none"))
    gone = sorted(set(old["pkgs"]) - set(pkgs)) if old else []
    if old is not None and not base_changed and not changed and not gone:
        print("%s: nothing changed; the list stays %d" % (channel, serial))
        return
    print("%s: system %s %s%s; changed: %s%s" % (channel, sysv, system["vstr"], " (new)" if base_changed else "",
                                                " ".join("%s %s" % (n, pkgs[n]["vstr"]) for n in changed) or "none",
                                                "; gone: " + " ".join(gone) if gone else ""))
    publish(repo, channel, {"channel": channel, "system": system, "systemz": systemz, "pkgs": pkgs}, old, opts)


# ---- moved files (D22 amendment 3): every path's owner against the channel's history ----
RULE_M = b"zupset 1"                    # in a system's /sbin/zup: it knows rule M (user/zup.c)
_bundles = {}


def _pool(repo, fname):
    if fname not in _bundles:
        p = os.path.join(repo, "pool", fname)
        _bundles[fname] = pool_bundle(repo, fname)[1] if os.path.exists(p) else None
    return _bundles[fname]


def tar_member(tgzdata, tail):
    """the bytes of the member of a package's tgz whose name ends in tail, or b\"\" """
    import gzip
    import io
    import tarfile
    try:
        tar = tarfile.open(fileobj=io.BytesIO(gzip.decompress(tgzdata)))
        for mem in tar.getmembers():
            if mem.name.rstrip("/").endswith(tail):
                return tar.extractfile(mem).read()
    except (OSError, tarfile.TarError, EOFError):
        pass
    return b""


def zup_has_rule_m(sysparts):
    """the system bundle's zup package holds a /sbin/zup that knows rule M"""
    return bool(sysparts) and "pkg/zup.tgz" in sysparts and RULE_M in tar_member(sysparts["pkg/zup.tgz"], "sbin/zup")


def owners(manifests):
    """{path: package} of manifests {name: parsed}; the paths two packages list -> (owners, [(path, a, b)])"""
    own, dup = {}, []
    for n in sorted(manifests):
        for e in manifests[n]["entries"]:
            if e[0] == "d":
                continue
            if e[6] in own and own[e[6]] != n:
                dup.append((e[6], own[e[6]], n))
            own[e[6]] = n
    return own, dup


def list_state(repo, ix):
    """one earlier list: (owners, base-group names, its system's zup knows rule M); pruned files are left out"""
    ms, base = {}, set()
    sysb = _pool(repo, ix["system"]["file"])
    for k, v in (sysb or {}).items():
        if k.startswith("pkg/") and k.endswith(".manifest"):
            m = mkzup.parse_manifest(v)
            ms[m["name"]] = m
            base.add(m["name"])
    for n, p in ix["pkgs"].items():
        if p["file"] and n not in ms:
            b = _pool(repo, p["file"]["name"])
            if b and "pkg/%s.manifest" % n in b:
                ms[n] = mkzup.parse_manifest(b["pkg/%s.manifest" % n])
    return owners(ms)[0], base, zup_has_rule_m(sysb)


def check_moves(repo, d, new, changed, new_m):
    """refuse a release whose moved paths zup could not apply (D22 amendment 3). d: the channel's folder (its earlier
    lists are the history), new: {name: parsed manifest} of the new release, changed: the names whose new version
    machines will install, new_m: the zup that installs them (the new list's system's) knows rule M"""
    own, dup = owners(new)
    if dup:
        die("%s is in two packages (%s and %s): one path, one package" % dup[0])
    seen = set()
    for s in (serials(d) if os.path.isdir(d) else []):
        try:
            ix = parse_index(open(os.path.join(d, "index-%d" % s), "rb").read())
        except (Bad, OSError):
            continue
        old_own, old_base, old_m = list_state(repo, ix)
        for p, k in own.items():
            o = old_own.get(p)
            if o is None or o == k or k not in changed or (p, o, k, old_m) in seen:
                continue
            seen.add((p, o, k, old_m))
            kbase = new[k]["group"] == mkzup.BASE_GROUP
            if o not in new:
                if o in old_base:
                    die("%s moves to %s from %s, a base-group package the release no longer has: zup cannot apply it" % (p, k, o))
                if o not in new[k]["takes"]:
                    die("%s moves to %s from %s, which the release no longer has: give %s \"takes %s\" (tools/mkzup.py "
                        "FAMILY_TAKES)" % (p, k, o, k, o))
            elif kbase and o not in old_base:
                if not old_m:
                    die("%s moves into the base group (%s) from %s, and the system of list %d has a zup without rule M "
                        "(D22 amendment 3): its restart would refuse the system" % (p, k, o, s))
            elif not new_m and (kbase or o not in new[k]["takes"]):
                die("%s moves from %s to %s, and the zup that installs it has no rule M (D22 amendment 3): give %s "
                    "\"takes %s\", or publish it with a new system" % (p, o, k, k, o))


def promote(repo, src, dst, opts):
    check_key(dst, opts["key"])
    if (src in RELEASE) != (dst in RELEASE):
        die("%s and %s are of different key classes" % (src, dst))
    _, ix = current(repo, src)
    if ix is None:
        die("%s has no list" % src)
    _, old = current(repo, dst)
    new_m = list_state(repo, ix)[2]
    ms = {}                                             # the promoted list's manifests, against the target's history
    sysb = _pool(repo, ix["system"]["file"]) or {}
    for k, v in sysb.items():
        if k.startswith("pkg/") and k.endswith(".manifest"):
            mm = mkzup.parse_manifest(v)
            ms[mm["name"]] = mm
    for n, p in ix["pkgs"].items():
        b = _pool(repo, p["file"]["name"]) if p["file"] else None
        if b and "pkg/%s.manifest" % n in b:
            ms[n] = mkzup.parse_manifest(b["pkg/%s.manifest" % n])
    changed = {n for n, p in ix["pkgs"].items() if old is None or n not in old["pkgs"] or old["pkgs"][n]["vnum"] != p["vnum"]}
    check_moves(repo, chdir_of(repo, dst), ms, changed, new_m)
    publish(repo, dst, {"channel": dst, "system": ix["system"], "systemz": ix.get("systemz"), "pkgs": ix["pkgs"]}, old, opts)


def resign(repo, channel, opts):
    check_key(channel, opts["key"])
    _, ix = current(repo, channel)
    if ix is None:
        die("%s has no list" % channel)
    publish(repo, channel, {"channel": channel, "system": ix["system"], "systemz": ix.get("systemz"), "pkgs": ix["pkgs"]}, ix, opts)


def snapshot(repo, channel, name, opts):
    """amendment 1 (audit 2026-10-28 O1): the snapshot's list is the channel's current list with "snapshot NAME" after
    its channel line, everything else as it is (serial, date, expiry, every block), signed anew; so a list fetched
    for --snapshot NAME is that snapshot's and no other signed list (an older channel list, another snapshot)"""
    if not SNAP_RE.match(name):
        die("bad snapshot name %r" % name)
    if channel not in RELEASE:
        die("a snapshot is of a release channel (%s), not %r" % (", ".join(RELEASE), channel))
    check_key(channel, opts["key"])
    serial, ix = current(repo, channel)
    if ix is None:
        die("%s has no list" % channel)
    d = os.path.join(repo, "snapshots", name)
    if os.path.exists(d):
        die("snapshots/%s exists: a snapshot's name is never used again" % name)
    ix["snapshot"] = name
    data = index_text(ix)
    back = parse_index(data)                            # what is written must be what zpkg reads, the same list
    if back.get("snapshot") != name or {k: v for k, v in back.items() if k != "snapshot"} != \
            {k: v for k, v in ix.items() if k != "snapshot"}:
        die("the snapshot's list does not read back as the channel's list")
    shutil.rmtree(d + ".part", ignore_errors=True)
    os.makedirs(d + ".part")
    p = os.path.join(d + ".part", "index-%d" % serial)
    write_new(p, data)
    sign(p, opts["key"], "index")
    with open(os.path.join(d + ".part", "latest"), "wb") as f:
        f.write(latest_text(serial))
    if ix.get("keys"):                                  # the key list its list names, as it is today
        shutil.copyfile(os.path.join(chdir_of(repo, channel), "keys"), os.path.join(d + ".part", "keys"))
    os.rename(d + ".part", d)
    print("snapshots/%s: %s's list %d, signed with its name" % (name, channel, serial))


def lists(repo):
    """every list prune and check consider: (where, dir, is_snapshot)"""
    out = [(c, os.path.join(repo, c), False) for c in CHANNELS if os.path.isdir(os.path.join(repo, c))]
    sd = os.path.join(repo, "snapshots")
    if os.path.isdir(sd):
        out += [("snapshots/" + s, os.path.join(sd, s), True) for s in sorted(os.listdir(sd)) if not s.endswith(".part")]
    return out


def serials(d):
    return sorted(int(f[6:]) for f in os.listdir(d) if re.match(r'^index-[0-9]+$', f))


def prune(repo):
    keep = set()
    current_pkgs = []
    for where, d, snap in lists(repo):
        ss = serials(d)
        cur, _ = current(repo, None, d) if not snap else (parse_latest(open(os.path.join(d, "latest"), "rb").read()), None)
        mine = [s for s in ss if s <= cur][-2:] if not snap else [cur]
        for s in mine:
            ix = parse_index(open(os.path.join(d, "index-%d" % s), "rb").read())
            keep.add(ix["system"]["file"])
            if ix.get("systemz"):
                keep.add(ix["systemz"]["file"])
            keep.update(p["file"]["name"] for p in ix["pkgs"].values() if p["file"])
            if s == cur and not snap:
                current_pkgs.append(ix)
        if not snap:
            for s in ss:
                if s not in mine and s < cur:
                    for f in ("index-%d" % s, "index-%d.sig" % s):
                        if os.path.exists(os.path.join(d, f)):
                            os.unlink(os.path.join(d, f))
                            print("pruned %s/%s" % (where, f))
    pool = os.path.join(repo, "pool")
    files = [f for f in os.listdir(pool) if f.endswith(".zup")] if os.path.isdir(pool) else []
    vers = {}
    for f in files:
        mt = re.match(r'^(.+)-([0-9]+)\.zup$', f)
        if mt:
            vers.setdefault(mt.group(1), []).append(int(mt.group(2)))
    for ix in current_pkgs:                             # the previous version of every package (and the system)
        named = [(SYSNAME, ix["system"]["vnum"])] + ([(SYSZNAME, ix["systemz"]["vnum"])] if ix.get("systemz") else []) + \
            [(n, p["vnum"]) for n, p in ix["pkgs"].items() if p["file"]]
        for n, v in named:
            older = [x for x in vers.get(n, []) if x < v]
            if older:
                keep.add("%s-%d.zup" % (n, max(older)))
    for f in sorted(files):
        if f not in keep:
            for g in (f, f + ".sig"):
                if os.path.exists(os.path.join(pool, g)):
                    os.unlink(os.path.join(pool, g))
            print("pruned pool/%s" % f)


# ---- check: as zpkg would ----
def sig_ok(path, kind, pubs):
    import contextlib
    import io
    if not os.path.exists(path + ".sig") or os.path.getsize(path + ".sig") != SIG_SIZE:
        return "no 80-byte .sig"
    if not pubs:
        return "no key of this class given"
    buf = io.StringIO()
    try:
        with contextlib.redirect_stdout(buf), contextlib.redirect_stderr(buf):
            zsign.verify(path, path + ".sig", pubs, kind)
        return None
    except SystemExit:
        return buf.getvalue().strip().replace("zsign: ", "")


def check(repo, pubs, tpubs, today):
    probs = []
    say = lambda m: probs.append(m)
    pool = os.path.join(repo, "pool")
    seen = {}
    sd = os.path.join(repo, "snapshots")
    for s in sorted(os.listdir(sd)) if os.path.isdir(sd) else []:
        if s.endswith(".part"):
            say("snapshots/%s: a cut snapshot run's folder (remove it, or run snapshot again)" % s)
    for where, d, snap in lists(repo):
        chan = os.path.basename(d) if not snap else None
        try:
            serial = parse_latest(open(os.path.join(d, "latest"), "rb").read())
            data = open(os.path.join(d, "index-%d" % serial), "rb").read()
        except (OSError, Bad) as e:
            say("%s: %s" % (where, e))
            continue
        lp = os.path.join(d, "index-%d" % serial)
        # the signature first, before a line is parsed (as zpkg, 5.1): by the key class the directory says (a
        # snapshot: a copy of a release channel's list)
        keys = tpubs if chan == "test" else pubs
        nkl = 0
        if keys and os.path.exists(os.path.join(d, "keys")):    # the given keys are the built-in ones: the key list's
            import contextlib                                   # hand-overs first, as zpkg and zenixboot (D21 amendment 1)
            import io
            buf = io.StringIO()
            try:
                with contextlib.redirect_stderr(buf):
                    kd = open(os.path.join(d, "keys"), "rb").read()
                    keys, _ = zsign.keys_walk(kd, [zsign.raw_public(p) for p in keys], where + "/keys")
                    nkl = len(kd) // zsign.KEYS_REC
            except SystemExit:
                say(buf.getvalue().strip().replace("zsign: ", ""))
                continue
        e = sig_ok(lp, "index", keys)
        if e:
            say("%s/index-%d: signature: %s" % (where, serial, e))
            continue
        try:
            ix = parse_index(data)
        except Bad as e:
            say("%s/index-%d: %s" % (where, serial, e))
            continue
        if ix.get("keys", 0) != nkl and keys:
            say("%s: the list names key list %d, %s/keys has %d records (mkrepo.py resign)" % (where, ix.get("keys", 0), where, nkl))
        release = ix["channel"] in RELEASE
        if ix["channel"] not in CHANNELS or (chan is None and not release):
            say("%s: channel %s" % (where, ix["channel"]))
        if chan is not None and ix["channel"] != chan:
            say("%s: the list says channel %s" % (where, ix["channel"]))
        # amendment 1: a snapshot's list names its own directory; a channel's list names no snapshot
        if snap and ix.get("snapshot") != os.path.basename(d):
            say("%s: the list says snapshot %s" % (where, ix.get("snapshot", "(none)")))
        if not snap and "snapshot" in ix:
            say("%s: a channel's list says snapshot %s" % (where, ix["snapshot"]))
        if ix["serial"] != serial:
            say("%s: latest says %d, the list %d" % (where, serial, ix["serial"]))
        if ix["serial"] > ix["date"] * 100 + 99:
            say("%s: the serial %d is above its date's" % (where, ix["serial"]))
        named = [ix["system"]["vnum"]] + [p["vnum"] for p in ix["pkgs"].values()]
        if ix["serial"] < max(named):
            say("%s: the serial is below a version the list names" % where)
        if not snap and today > ix["expires"]:
            say("%s: expired on %d" % (where, ix["expires"]))
        files = [(SYSNAME, ix["system"], True)] + ([(SYSZNAME, ix["systemz"], True)] if ix.get("systemz") else []) + \
            [(n, p, False) for n, p in ix["pkgs"].items() if p["file"]]
        for n, ent, is_sys in files:
            fe = ent if is_sys else ent["file"]
            fname = fe["file"] if is_sys else fe["name"]
            fp = os.path.join(pool, fname)
            if not os.path.exists(fp):
                say("%s: pool/%s is missing" % (where, fname))
                continue
            blob = open(fp, "rb").read()
            if len(blob) != fe["fsize"] or hashlib.sha256(blob).hexdigest() != fe["sha"]:
                say("%s: pool/%s: size or SHA-256 is not the list's" % (where, fname))
                continue
            try:
                hdr, parts = mkzup.read_bundle(blob)
            except ValueError as ex:
                say("pool/%s: %s" % (fname, ex))
                continue
            parts = dict(parts)
            if hdr["vnum"] != ent["vnum"]:
                say("pool/%s: the header's version %d is not the list's" % (fname, hdr["vnum"]))
            if (hdr["channel"] in RELEASE) != release or hdr["channel"] not in CHANNELS:
                say("pool/%s: channel %s is not of the list's key class" % (fname, hdr["channel"]))
            sk = (fname, tuple(keys))                   # (per key set: a key list may have retired its signer)
            if sk not in seen:
                seen[sk] = sig_ok(fp, "bundle", keys)
            if seen[sk]:
                say("pool/%s: signature: %s" % (fname, seen[sk]))
            if is_sys:
                k = parts.get("boot/zenix")
                if k is None or mkzup.kernel_version(k)[0] != ent["vnum"]:
                    say("pool/%s: no kernel of version %d" % (fname, ent["vnum"]))
                for pn in (x[4:-9] for x in parts if x.endswith(".manifest")):
                    mm = mkzup.parse_manifest(parts["pkg/%s.manifest" % pn])
                    if mm["group"] != mkzup.BASE_GROUP:
                        say("pool/%s: %s is not in the base group" % (fname, pn))
                    lb = ix["pkgs"].get(pn)
                    if lb is None or lb["vnum"] != mm["vnum"] or lb["group"] != mkzup.BASE_GROUP:
                        say("%s: the system's %s is not listed as base-group %d" % (where, pn, mm["vnum"]))
            else:
                if "boot/zenix" in parts or sorted(parts) != ["pkg/%s.manifest" % n, "pkg/%s.tgz" % n]:
                    say("pool/%s: not a package bundle of %s alone" % (fname, n))
                    continue
                mm = mkzup.parse_manifest(parts["pkg/%s.manifest" % n])
                if mm["name"] != n or mm["vnum"] != ent["vnum"] or mm["vstr"] != ent["vstr"]:
                    say("pool/%s: its manifest is %s %d" % (fname, mm.get("name"), mm.get("vnum", 0)))
                if sorted(mm["deps"]) != sorted(ent["deps"]) or mm["takes"] != ent["takes"] or \
                        (mm["group"] or None) != ent["group"]:
                    say("pool/%s: its manifest's dependencies, takes or group are not the list's" % fname)
                if hdr["min"] != dict(mm["deps"]).get("base", hdr["min"]):
                    say("pool/%s: its minimum base %d is not its depends base" % (fname, hdr["min"]))
                if installed_size(mm) != ent["size"]:
                    say("%s: %s's size is not its files'" % (where, n))
        for n, p in ix["pkgs"].items():
            for dn, dv in p["deps"]:
                if dn not in ix["pkgs"] or ix["pkgs"][dn]["vnum"] < dv:
                    say("%s: %s needs %s %d, which the list does not have" % (where, n, dn, dv))
    for p in probs:
        print("check: %s" % p)
    print("check: %s" % ("%d problems" % len(probs) if probs else "ok (%d lists)" % len(lists(repo))))
    return 1 if probs else 0


def installdb(repo, channel, out):
    _, ix = current(repo, channel)
    if ix is None:
        die("%s has no list" % channel)
    os.makedirs(out, exist_ok=True)
    _, sysparts = pool_bundle(repo, ix["system"]["file"])
    for n, p in sorted(ix["pkgs"].items()):
        if p["file"]:
            _, parts = pool_bundle(repo, p["file"]["name"])
        else:
            parts = sysparts
        text = parts["pkg/%s.manifest" % n]
        if n in mkzup.BOOTSTRAP_DEP:            # (an image has no zpkg-new: its database must not name it, D22 A2)
            text = b"".join(ln for ln in text.splitlines(True)
                            if ln.split(b" ")[:2] != [b"depends", mkzup.BOOTSTRAP_DEP[n].encode()])
        open(os.path.join(out, n + ".manifest"), "wb").write(text)
    print("%s: %d manifests of %s's list %d" % (out, len(ix["pkgs"]), channel, ix["serial"]))


def main(a):
    opts = {"key": zsign.DEFAULT_KEY, "date": int(datetime.date.today().strftime("%Y%m%d")), "expires": 60,
            "gap": 400}
    pubs, tpubs, rest, today = [], [], [], None
    i = 0
    while i < len(a):
        o = a[i]
        if o in ("--key", "--date", "--expires-days", "--max-date-gap", "--pub", "--test-pub", "--today"):
            if i + 1 >= len(a):
                die("%s needs a value" % o)
            v = a[i + 1]
            if o == "--key":
                opts["key"] = v
            elif o == "--pub":
                pubs.append(v)
            elif o == "--test-pub":
                tpubs.append(v)
            else:
                try:
                    n = int(v)
                    if o in ("--date", "--today"):
                        ymd(n)
                except (ValueError, Bad):
                    die("%s: %r" % (o, v))
                if o == "--date":
                    opts["date"] = n
                elif o == "--today":
                    today = n
                elif o == "--expires-days":
                    opts["expires"] = n
                else:
                    opts["gap"] = n
            i += 2
        else:
            rest.append(o)
            i += 1
    if opts["expires"] < 1 or opts["gap"] < 0:
        die("--expires-days must be at least 1, --max-date-gap not negative")
    c = rest[0] if rest else ""
    if c == "add" and len(rest) == 4:
        add(rest[1], rest[2], rest[3], opts)
    elif c == "promote" and len(rest) == 4:
        chdir_of(rest[1], rest[2])
        promote(rest[1], rest[2], rest[3], opts)
    elif c == "resign" and len(rest) == 3:
        resign(rest[1], rest[2], opts)
    elif c == "snapshot" and len(rest) == 4:
        snapshot(rest[1], rest[2], rest[3], opts)
    elif c == "keys" and len(rest) == 4:
        put_keys(rest[1], rest[2], rest[3])
    elif c == "prune" and len(rest) == 2:
        prune(rest[1])
    elif c == "check" and len(rest) == 2:
        sys.exit(check(rest[1], pubs, tpubs, today or opts["date"]))
    elif c == "installdb" and len(rest) == 4:
        installdb(rest[1], rest[2], rest[3])
    elif c == "nextsys" and len(rest) == 3:
        chdir_of(rest[1], rest[2])
        print(next_system(rest[1], rest[2], mkzup.series(), current(rest[1], rest[2])[1]))
    else:
        sys.stderr.write(__doc__)
        sys.exit(2)


if __name__ == "__main__":
    main(sys.argv[1:])

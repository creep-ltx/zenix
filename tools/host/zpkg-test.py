#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""zpkg's PC-side tests (DESIGN D22 8.1), run by tools/host/zpkg-test.sh:

  zpkg-test.py repo OUT CORETEST           tools/mkrepo.py and tools/mkzup.py's D22 additions on synthetic builds:
                                           3.4's version rules, serials, latest, promote, snapshot, prune, check,
                                           installdb, the test key refused for release channels, two runs byte for
                                           byte; every list also through the C parser (CORETEST index)
  zpkg-test.py differential OUT CORETEST N the C list parser against mkrepo's Python one on N damaged lists
  zpkg-test.py boot OUT CORETEST           the boot partition writer (user/zpkg/bootfs.c) on tools/mkffs.py images
                                           (DOS\\1, DOS\\3): new files, power cuts, in-place writes, refusals
  zpkg-test.py net OUT CLIENT              (inside unshare -rnm, lo up) the HTTP core and the -Sy/-Sw order against
                                           tools/host/http-test-server.py: needs OUT/repo from the repo part
Work files in OUT. Every check prints PASS or FAIL; the exit status is the number of FAILs (capped at 100).
"""
import hashlib
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.dirname(HERE)
sys.path.insert(0, TOOLS)
fails = 0


def ok(name, cond, detail=""):
    global fails
    if cond:
        print("PASS zpkg-test.py: %s" % name)
    else:
        fails += 1
        print("FAIL zpkg-test.py: %s%s" % (name, (": " + str(detail)[-600:]) if detail else ""))


def run(*a, env=None, cwd=None):
    r = subprocess.run([str(x) for x in a], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, cwd=cwd)
    return r.returncode, r.stdout.decode(errors="replace")


def py(tool, *a, env=None):
    return run(sys.executable, "-I", os.path.join(TOOLS, tool), *a, env=env)


# ---- synthetic builds ----
def mkbuild(d, vnum, kernel=b"kernel one", files=None, extra=(), abi=None, vstr="0.3", pstr="0.3", pstrs=None):
    """a build directory as the Makefile leaves it: kernel.bin (with its ZVER record) and pkg/ from tools/mkzup.py.
    files: package -> content of its one program; extra: (name, mkzup pkg arguments) added after man; vstr: the
    kernel's string (a release's: x.y.z, DESIGN D86), pstr: the packages' (mkzup: the series)"""
    files = dict({"zup": b"zup 1", "base": b"init 1", "awk": b"awk 1", "man": b"page 1"}, **(files or {}))
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(os.path.join(d, "src"))
    open(os.path.join(d, "kernel.bin"), "wb").write(
        b"\x60\x00" + kernel + b"\0" * 6 + b"ZVER" + struct.pack(">I", vnum) + vstr.encode().ljust(16, b"\0") +
        (b"ZSRV" + struct.pack(">I", 1) + b"ZABI" + struct.pack(">I", abi) if abi is not None else b"") + b"tail" * 40)
    for n, c in files.items():
        open(os.path.join(d, "src", n), "wb").write(c)
    p = os.path.join(d, "pkg")
    s = lambda n: os.path.join(d, "src", n)
    v = str(vnum)
    calls = [["zup", "--group", "base", "f:755:0:0:%s:/sbin/zup" % s("zup")],
             ["base", "--group", "base", "--dep", "zup:" + v, "d:755:0:0:/bin", "f:755:0:0:%s:/bin/init" % s("base")],
             ["awk", "--dep", "base:" + v, "--desc", "pattern scanning and text processing (awk)",
              "f:755:0:0:%s:/bin/awk" % s("awk")],
             ["man", "f:644:0:0:%s:/usr/man/awk.txt" % s("man")]]
    names = [c[0] for c in calls]
    for n, args in extra:
        open(os.path.join(d, "src", n), "wb").write(files.get(n, n.encode()))
        calls.append([n] + [x.replace("@", s(n)).replace("VNUM", v) for x in args])
        names.append(n)
    for c in calls:
        rc, out = py("mkzup.py", "pkg", p, c[0], v, (pstrs or {}).get(c[0], pstr), *c[1:])
        if rc:
            raise SystemExit("mkbuild: %s" % out)
    open(os.path.join(p, "list"), "w").write(" ".join(names) + "\n")
    return d


def tree(d):
    out = {}
    for root, _, fs in os.walk(d):
        for f in fs:
            p = os.path.join(root, f)
            out[os.path.relpath(p, d)] = open(p, "rb").read()
    return out


def latest(repo, ch):
    return int(open(os.path.join(repo, ch, "latest")).read().split()[2])


def index(repo, ch):
    import mkrepo
    return mkrepo.parse_index(open(os.path.join(repo, ch, "index-%d" % latest(repo, ch)), "rb").read())


def part_repo(out, core):
    import mkzup
    keys = os.path.join(out, "sign-test")
    env = dict(os.environ, ZSIGN_TEST_DIR=keys)
    rc, msg = py("zsign.py", "testkey", env=env)
    ok("zsign.py testkey makes the TEST pair in the work folder (never in git)", rc == 0, msg)
    tkey, tpub = os.path.join(keys, "zenix-test.key"), os.path.join(keys, "zenix-test.pub")
    rkey, rpub = os.path.join(out, "release.key"), os.path.join(out, "release.pub")
    if not os.path.exists(rkey):
        subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519", "-out", rkey], check=True, stderr=subprocess.PIPE)
        os.chmod(rkey, 0o600)
        subprocess.run(["openssl", "pkey", "-in", rkey, "-pubout", "-out", rpub], check=True)

    def mr(*a, key=tkey):
        return py("mkrepo.py", *(list(a) + ["--key", key]), env=env)

    def check(repo, *extra):
        return py("mkrepo.py", "check", repo, "--test-pub", tpub, "--pub", rpub, *extra, env=env)

    b = os.path.join(out, "builds")
    repo = os.path.join(out, "repo")
    shutil.rmtree(repo, ignore_errors=True)
    B1, B2, B3, B4, B5 = 2026102600, 2026102700, 2026102800, 2026102900, 2026103000
    mkbuild(b + "/1", B1)
    rc, msg = mr("add", repo, "test", b + "/1", "--date", "20261026")
    ix = index(repo, "test") if rc == 0 else None
    ok("add: a first build into the test channel", rc == 0 and ix["serial"] == 2026102600 and ix["system"]["vnum"] == B1
       and all(p["vnum"] == B1 for p in ix["pkgs"].values()), msg)
    if not ix:
        return
    ok("the list: channel, date, expires 60 days later, system zenix-VNUM.zup min 0",
       ix["channel"] == "test" and ix["date"] == 20261026 and ix["expires"] == 20261225 and
       ix["system"]["file"] == "zenix-%d.zup" % B1 and ix["system"]["min"] == 0)
    ok("latest is the note's 24-byte line", open(os.path.join(repo, "test", "latest"), "rb").read() ==
       b"zpkglatest 1 2026102600\n")
    pool = sorted(os.listdir(os.path.join(repo, "pool")))
    ok("the pool: one package bundle per non-base package and the system bundle, each with an 80-byte .sig",
       pool == ["awk-%d.zup" % B1, "awk-%d.zup.sig" % B1, "man-%d.zup" % B1, "man-%d.zup.sig" % B1,
                "zenix-%d.zup" % B1, "zenix-%d.zup.sig" % B1] and
       all(os.path.getsize(os.path.join(repo, "pool", f)) == 80 for f in pool if f.endswith(".sig")), pool)
    hdr, parts = mkzup.read_bundle(open(os.path.join(repo, "pool", "awk-%d.zup" % B1), "rb").read())
    ok("a package bundle: no kernel, exactly its manifest and tgz, version = the package's, min = its base",
       [n for n, _ in parts] == ["pkg/awk.manifest", "pkg/awk.tgz"] and hdr["vnum"] == B1 and hdr["min"] == B1 and
       hdr["channel"] == "test")
    hdr, parts = mkzup.read_bundle(open(os.path.join(repo, "pool", "zenix-%d.zup" % B1), "rb").read())
    ok("the system bundle carries the kernel and the base group only (zup, base)",
       [n for n, _ in parts] == ["boot/zenix", "pkg/zup.manifest", "pkg/zup.tgz", "pkg/base.manifest", "pkg/base.tgz"])
    ok("base-group blocks are listed (group base, no file), the others with file lines",
       ix["pkgs"]["base"]["group"] == "base" and ix["pkgs"]["base"]["file"] is None and
       ix["pkgs"]["awk"]["file"]["name"] == "awk-%d.zup" % B1 and
       ix["pkgs"]["awk"]["desc"] == "pattern scanning and text processing (awk)")
    rc, msg = check(repo, "--today", "20261026")
    ok("check: the new repository is sound (signatures by the test key, sizes, SHA-256s, bundles)", rc == 0, msg)

    # an unchanged rebuild (a new build number, the same contents): no new versions, no system update
    mkbuild(b + "/2", B2)
    before = tree(repo)
    rc, msg = mr("add", repo, "test", b + "/2", "--date", "20261027")
    ok("an unchanged rebuild (new number, ZVER masked): nothing changed, nothing written",
       rc == 0 and "nothing changed" in msg and tree(repo) == before, msg)

    # only awk changed: awk gets B3, its depends base and minimum the channel's base (B1)
    mkbuild(b + "/3", B3, files={"awk": b"awk 2"})
    rc, msg = mr("add", repo, "test", b + "/3", "--date", "20261028")
    ix = index(repo, "test")
    hdr, parts = mkzup.read_bundle(open(os.path.join(repo, "pool", "awk-%d.zup" % B3), "rb").read())
    man = mkzup.parse_manifest(dict(parts)["pkg/awk.manifest"])
    ok("a changed package: the build's version, depends base and header minimum rewritten to the base (3.4)",
       rc == 0 and ix["pkgs"]["awk"]["vnum"] == B3 and ix["pkgs"]["awk"]["deps"] == [("base", B1)] and
       hdr["min"] == B1 and man["vnum"] == B3 and man["deps"] == [("base", B1)], msg)
    ok("... the system and the unchanged packages keep their versions and pool files",
       ix["system"]["vnum"] == B1 and ix["pkgs"]["man"]["vnum"] == B1 and ix["pkgs"]["base"]["vnum"] == B1 and
       ix["serial"] == 2026102800)

    # the kernel changed (beyond ZVER): a system update; base-group packages carry B4; awk keeps B3
    mkbuild(b + "/4", B4, kernel=b"kernel two", files={"awk": b"awk 2"})
    rc, msg = mr("add", repo, "test", b + "/4", "--date", "20261029")
    ix = index(repo, "test")
    ok("a changed kernel: the system and every base-group package get the build's version",
       rc == 0 and ix["system"]["vnum"] == B4 and ix["pkgs"]["base"]["vnum"] == B4 and ix["pkgs"]["zup"]["vnum"] == B4
       and ix["pkgs"]["awk"]["vnum"] == B3 and ix["pkgs"]["awk"]["deps"] == [("base", B1)], msg)
    mkbuild(b + "/5", B5, kernel=b"kernel two", files={"awk": b"awk 3"})
    rc, msg = mr("add", repo, "test", b + "/5", "--date", "20261030")
    ix = index(repo, "test")
    ok("a package changed after a system update depends on the new base", rc == 0 and
       ix["pkgs"]["awk"]["deps"] == [("base", B4)] and ix["system"]["vnum"] == B4, msg)
    # only base's own files changed: the system again
    mkbuild(b + "/6", 2026103001, kernel=b"kernel two", files={"awk": b"awk 3", "base": b"init 2"})
    rc, msg = mr("add", repo, "test", b + "/6", "--date", "20261030")
    ix = index(repo, "test")
    ok("a changed base-group package alone is a system update; a second list the same day: serial + 1",
       rc == 0 and ix["system"]["vnum"] == 2026103001 and ix["serial"] == 2026103001 and
       ix["pkgs"]["awk"]["vnum"] == B5, msg)
    rc, msg = check(repo, "--today", "20261030")
    ok("check after six builds", rc == 0, msg)

    # D76: the interface level ("ZABI"): a changed package depends on the oldest system of at least the build's level
    ra = os.path.join(out, "repo-abi")
    shutil.rmtree(ra, ignore_errors=True)
    lvl = int(subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "abi.py"), "level"], stdout=subprocess.PIPE).stdout)
    A1, A2, A3, A4, A5 = 2026120100, 2026120200, 2026120300, 2026120400, 2026120500

    def awk_base(r):
        x = index(r, "test")
        return x["pkgs"]["awk"]["deps"], x["system"]["vnum"], x["pkgs"]["awk"]["vnum"]
    mkbuild(b + "/a1", A1, kernel=b"kernel one")
    rc1, m1 = mr("add", ra, "test", b + "/a1", "--date", "20261201")
    mkbuild(b + "/a2", A2, kernel=b"kernel abi", files={"awk": b"awk 2"}, abi=lvl)
    rc2, m2 = mr("add", ra, "test", b + "/a2", "--date", "20261202")
    ok("D76: the first system with a level after one without: its changed packages depend on it (wait once)",
       rc1 == 0 and rc2 == 0 and awk_base(ra) == ([("base", A2)], A2, A2), m1 + m2)
    mkbuild(b + "/a3", A3, kernel=b"kernel abi 2", files={"awk": b"awk 3"}, abi=lvl)
    rc, msg = mr("add", ra, "test", b + "/a3", "--date", "20261203")
    hdr, parts = mkzup.read_bundle(open(os.path.join(ra, "pool", "awk-%d.zup" % A3), "rb").read())
    ok("D76: a new kernel of the same level: the changed package depends on the older system (installs live), "
       "its bundle's minimum too", rc == 0 and awk_base(ra) == ([("base", A2)], A3, A3) and hdr["min"] == A2, msg)
    mkbuild(b + "/a4", A4, kernel=b"kernel abi 3", files={"awk": b"awk 4"}, abi=lvl + 1)
    rc, msg = mr("add", ra, "test", b + "/a4", "--date", "20261204")
    ok("D76: a raised level: the changed package waits for the new system",
       rc == 0 and awk_base(ra) == ([("base", A4)], A4, A4), msg)
    mkbuild(b + "/a5", A5, kernel=b"kernel abi 4", files={"awk": b"awk 5"}, abi=lvl)
    before = tree(ra)
    rc, msg = mr("add", ra, "test", b + "/a5", "--date", "20261205")
    ok("D76: a system of a lower level than an older one is refused, nothing written",
       rc != 0 and "went down" in msg and tree(ra) == before, msg)
    rc, msg = check(ra, "--today", "20261205")
    ok("D76: check of the repository with levels", rc == 0, msg)
    rc, msg = py("abi.py", "check")
    ok("D76: the tree's interface headers are as kernel/abi.sum records for ZENIX_ABI (tools/abi.py check)", rc == 0, msg)

    part_versions(out, b, mr, check)

    # the C parser reads every list mkrepo wrote, with the same answers
    good = True
    for f in sorted(os.listdir(os.path.join(repo, "test"))):
        if f.startswith("index-") and not f.endswith(".sig"):
            import mkrepo
            pix = mkrepo.parse_index(open(os.path.join(repo, "test", f), "rb").read())
            rc, o = run(core, "index", os.path.join(repo, "test", f))
            good &= o.strip() == "ok test %d %d -" % (pix["serial"], len(pix["pkgs"]))
    ok("every list mkrepo wrote parses in C with the same serial and package count", good)
    rc, o = run(core, "latest", os.path.join(repo, "test", "latest"))
    ok("latest parses in C", o.strip() == "ok %d" % latest(repo, "test"), o)

    # two runs of the same builds give the same bytes
    repo2 = os.path.join(out, "repo2")
    shutil.rmtree(repo2, ignore_errors=True)
    for i, dt in ((1, "20261026"), (2, "20261027"), (3, "20261028"), (4, "20261029"), (5, "20261030"), (6, "20261030")):
        mr("add", repo2, "test", b + "/%d" % i, "--date", dt)
    ok("two repositories built from the same builds are byte for byte the same", tree(repo) == tree(repo2))

    # dates and serials
    rc, msg = mr("resign", repo, "test", "--date", "20261029")
    ok("a date before the previous list's is refused (a PC with a wrong clock)", rc != 0 and "before" in msg, msg)
    rc, msg = mr("resign", repo, "test", "--date", "20271231")
    ok("a date more than 400 days after the previous list's is refused", rc != 0 and "max-date-gap" in msg, msg)
    rc, msg = mr("resign", repo, "test", "--date", "20271231", "--max-date-gap", "500")
    ok("... unless --max-date-gap allows it", rc == 0, msg)
    shutil.rmtree(repo2)
    for i, dt in ((1, "20261026"), (2, "20261027"), (3, "20261028")):
        mr("add", repo2, "test", b + "/%d" % i, "--date", dt)
    rc, msg = mr("resign", repo2, "test", "--date", "20261029", "--expires-days", "30")
    ix = index(repo2, "test")
    ok("resign: the same files under a new serial, date and expiry (--expires-days 30)",
       rc == 0 and ix["serial"] == 2026102900 and ix["expires"] == 20261128 and ix["pkgs"]["awk"]["vnum"] == B3, msg)
    # a cut run: a list written, latest not; the next one goes above it and leaves it alone
    leftover = os.path.join(repo2, "test", "index-2026102901")
    open(leftover, "wb").write(b"never published\n")
    rc, msg = mr("resign", repo2, "test", "--date", "20261029")
    ok("a list a cut run left unpublished is never overwritten: the next serial is above it",
       rc == 0 and latest(repo2, "test") == 2026102902 and open(leftover, "rb").read() == b"never published\n", msg)
    os.unlink(leftover)
    n = 0
    while n < 101:
        rc, msg = mr("resign", repo2, "test", "--date", "20261029")
        if rc:
            break
        n += 1
    ok("at most 100 lists a day: the serial never exceeds date x 100 + 99",
       rc != 0 and "no serial left" in msg and latest(repo2, "test") == 2026102999, (n, msg))
    ok("every list's .sig sits beside it before latest names it",
       all(os.path.exists(os.path.join(repo2, "test", f + ".sig")) for f in os.listdir(os.path.join(repo2, "test"))
           if f.startswith("index-") and not f.endswith(".sig")))

    # release channels: the test key refused; the pool is shared, promote names the same files
    rel = os.path.join(out, "release-repo")
    shutil.rmtree(rel, ignore_errors=True)
    mkbuild(b + "/r1", B1, vstr="0.3.0")
    mkbuild(b + "/r3", B3, files={"awk": b"awk 2"}, vstr="0.3.0")
    rc, msg = mr("add", rel, "testing", b + "/r1", "--date", "20261026")
    ok("add to testing with the test key is refused, nothing written", rc != 0 and "test key" in msg and
       not os.path.exists(os.path.join(rel, "pool")), msg)
    rc, msg = mr("add", rel, "testing", b + "/1", "--date", "20261026", key=rkey)
    ok("D86: a release channel refuses a new system whose string is not x.y.z (the release script's ZVSTR)",
       rc != 0 and "not x.y.z" in msg and not os.path.exists(os.path.join(rel, "testing", "latest")), msg)
    rc, msg = mr("add", rel, "testing", b + "/r1", "--date", "20261026", key=rkey)
    rc2, msg2 = mr("add", rel, "testing", b + "/r3", "--date", "20261028", key=rkey)
    tix = index(rel, "testing") if rc == 0 else None
    ok("add to testing with the release key", rc == 0 and rc2 == 0 and tix["channel"] == "testing", msg + msg2)
    rc, msg = mr("promote", rel, "testing", "stable", "--date", "20261101", key=rkey)
    six = index(rel, "stable") if rc == 0 else None
    ok("promote testing -> stable: a stable list of its own serial naming exactly testing's pool files",
       rc == 0 and six["channel"] == "stable" and six["serial"] == 2026110100 and six["system"] == tix["system"] and
       six["pkgs"] == tix["pkgs"], msg)
    rc, msg = mr("promote", rel, "testing", "stable", "--date", "20261101")
    ok("promote with the test key is refused", rc != 0 and "test key" in msg, msg)
    rc, msg = mr("promote", rel, "testing", "test", "--date", "20261101", key=rkey)
    ok("promote across key classes (testing -> test) is refused", rc != 0, msg)
    rc, msg = check(rel, "--today", "20261101")
    ok("check: a stable list naming files whose header says testing is sound (the class rule)", rc == 0, msg)
    rc, msg = mr("snapshot", rel, "stable", "2026.11")
    ok("snapshot with the test key is refused (a release channel)", rc != 0 and "test key" in msg, msg)
    rc, msg = mr("snapshot", rel, "test", "2026.11", key=rkey)
    ok("a snapshot of the test channel is refused", rc != 0 and "release channel" in msg, msg)
    rc, msg = mr("snapshot", rel, "stable", "2026.11", key=rkey)
    sd = os.path.join(rel, "snapshots", "2026.11")
    snapdata = open(os.path.join(sd, "index-%d" % six["serial"]), "rb").read() if rc == 0 else b""
    stabledata = open(os.path.join(rel, "stable", "index-%d" % six["serial"]), "rb").read()
    ok("snapshot (amendment 1): stable's list with \"snapshot 2026.11\" after its channel line, signed, and latest",
       rc == 0 and sorted(os.listdir(sd)) == sorted(["latest", "index-%d" % six["serial"], "index-%d.sig" % six["serial"]])
       and snapdata == stabledata.replace(b"\nchannel stable\n", b"\nchannel stable\nsnapshot 2026.11\n", 1) and
       open(os.path.join(sd, "latest"), "rb").read() == open(os.path.join(rel, "stable", "latest"), "rb").read(), msg)
    rc2, out2 = run(core, "index", os.path.join(sd, "index-%d" % six["serial"]))
    ok("the C parser reads the snapshot's name", rc2 == 0 and out2.strip() == "ok stable %d %d 2026.11" %
       (six["serial"], len(six["pkgs"])), out2)
    rc, msg = mr("snapshot", rel, "stable", "2026.11", key=rkey)
    ok("a snapshot name is never reused", rc != 0, msg)
    sw = os.path.join(out, "snapswap")
    for what, fn, want in (
            ("a snapshot holding the channel's list (the old copy)", lambda: (
                shutil.copy(os.path.join(rel, "stable", "index-%d" % six["serial"]), os.path.join(sw, "snapshots",
                            "2026.11", "index-%d" % six["serial"])),
                shutil.copy(os.path.join(rel, "stable", "index-%d.sig" % six["serial"]), os.path.join(sw, "snapshots",
                            "2026.11", "index-%d.sig" % six["serial"]))), "says snapshot (none)"),
            ("a snapshot under another name", lambda: os.rename(os.path.join(sw, "snapshots", "2026.11"),
                                                                os.path.join(sw, "snapshots", "2026.10")),
             "says snapshot 2026.11"),
            ("a cut snapshot run's folder", lambda: os.makedirs(os.path.join(sw, "snapshots", "2026.12.part")),
             "a cut snapshot run"),
            ("a channel holding a snapshot's list", lambda: [shutil.copy(os.path.join(sd, f), os.path.join(sw, "stable", f))
                                                             for f in os.listdir(sd)], "a channel's list says snapshot")):
        shutil.rmtree(sw, ignore_errors=True)
        shutil.copytree(rel, sw)
        fn()
        rc, msg = check(sw, "--today", "20261101")
        ok("check finds %s" % what, rc != 0 and want in msg, msg)
    shutil.rmtree(sw, ignore_errors=True)
    # the key list (DESIGN D21 amendment 1), on a copy: a second release key handed over to, then the first retired
    kr = os.path.join(out, "keyrot")
    shutil.rmtree(kr, ignore_errors=True)
    shutil.copytree(rel, kr)
    rkey2, rpub2, kl = os.path.join(out, "release2.key"), os.path.join(out, "release2.pub"), os.path.join(out, "keys.list")
    if os.path.exists(kl):
        os.unlink(kl)
    if not os.path.exists(rkey2):
        subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519", "-out", rkey2], check=True, stderr=subprocess.PIPE)
        os.chmod(rkey2, 0o600)
        subprocess.run(["openssl", "pkey", "-in", rkey2, "-pubout", "-out", rpub2], check=True)
    rc, msg = mr("resign", kr, "stable", "--date", "20261102", key=rkey2)
    rc2, msg2 = check(kr, "--today", "20261102")
    ok("keys: a list signed by a second key nobody handed over to is found by check", rc == 0 and rc2 != 0 and "stable/index" in msg2, msg + msg2)
    rc, msg = py("zsign.py", "handover", "--key", rkey, kl, rpub, rpub2, env=env)
    rc2, msg2 = py("mkrepo.py", "keys", kr, "stable", kl, env=env)
    ok("keys: zsign.py handover, mkrepo.py keys publishes it as stable/keys", rc == 0 and rc2 == 0 and
       open(os.path.join(kr, "stable", "keys"), "rb").read() == open(kl, "rb").read(), msg + msg2)
    rc, msg = py("mkrepo.py", "keys", kr, "stable", kl, env=env)
    ok("keys: the same key list again is refused (a published one only grows)", rc != 0 and "only grows" in msg, msg)
    rc, msg = check(kr, "--today", "20261102")
    ok("keys: check says the list does not name the key list yet", rc != 0 and "names key list 0" in msg, msg)
    rc, msg = mr("resign", kr, "stable", "--date", "20261103", key=rkey2)
    kix = index(kr, "stable") if rc == 0 else {}
    rc2, msg2 = check(kr, "--today", "20261103")
    ok("keys: resign with the second key: the list says keys 1, and check follows the hand-over from the first key",
       rc == 0 and kix.get("keys") == 1 and rc2 == 0, msg + msg2)
    rc2, out2 = run(core, "index", os.path.join(kr, "stable", "index-%d" % kix.get("serial", 0)))
    ok("keys: the C parser reads that list", rc2 == 0 and out2.startswith("ok stable"), out2)
    rc, msg = mr("snapshot", kr, "stable", "2026.12", key=rkey2)
    ok("keys: a snapshot takes the key list along", rc == 0 and
       open(os.path.join(kr, "snapshots", "2026.12", "keys"), "rb").read() == open(kl, "rb").read(), msg)
    rc, msg = py("zsign.py", "handover", "--key", rkey, kl, rpub2, env=env)
    rc2, msg2 = py("mkrepo.py", "keys", kr, "stable", kl, env=env)
    rc3, msg3 = mr("resign", kr, "stable", "--date", "20261104", key=rkey2)
    rc4, msg4 = check(kr, "--today", "20261104")
    ok("keys: the first key retired: check names the pool files it signed (to be signed again)",
       rc == 0 and rc2 == 0 and rc3 == 0 and index(kr, "stable").get("keys") == 2 and rc4 != 0 and
       "pool/" in msg4 and "signature" in msg4 and "stable/index" not in msg4, msg + msg2 + msg3 + msg4)
    rc, msg = mr("resign", kr, "stable", "--date", "20261105", key=rkey)
    rc2, msg2 = check(kr, "--today", "20261105")
    ok("keys: a list signed by the retired key is found by check", rc == 0 and rc2 != 0 and "stable/index" in msg2, msg + msg2)
    shutil.rmtree(kr, ignore_errors=True)
    rc, msg = check(rel, "--today", "20270601")
    ok("check: expired channel lists are named; a snapshot's expiry is not checked",
       rc != 0 and "testing: expired" in msg and "stable: expired" in msg and "snapshots/2026.11: expired" not in msg, msg)
    # the same build in test and testing of one root: the pool names clash, refused
    rc, msg = mr("add", rel, "test", b + "/1", "--date", "20261102")
    ok("a pool file that exists with other bytes is never replaced (test and testing in one root)",
       rc != 0 and "never changed" in msg, msg)

    # prune
    pr = os.path.join(out, "prune-repo")
    shutil.rmtree(pr, ignore_errors=True)
    for i, dt in ((1, "20261026"), (3, "20261028"), (5, "20261030")):
        mr("add", pr, "test", b + "/%d" % i, "--date", dt)
    for i in range(4):
        mr("resign", pr, "test", "--date", "20261031")
    mr("add", pr, "test", b + "/6", "--date", "20261031")
    rc, msg = py("mkrepo.py", "prune", pr, env=env)
    left = sorted(f for f in os.listdir(os.path.join(pr, "pool")) if f.endswith(".zup"))
    lists = sorted(f for f in os.listdir(os.path.join(pr, "test")) if f.startswith("index-") and not f.endswith(".sig"))
    ok("prune keeps what the last two lists name plus every package's previous version, and the last two lists",
       rc == 0 and left == ["awk-2026102800.zup", "awk-2026103000.zup", "man-2026102600.zup", "zenix-2026103000.zup",
                            "zenix-2026103001.zup"] and len(lists) == 2, (left, lists, msg))
    rc, msg = check(pr, "--today", "20261031")
    ok("check after prune", rc == 0, msg)

    # check finds damage
    dmg = os.path.join(out, "damage")

    def damaged(fn):
        shutil.rmtree(dmg, ignore_errors=True)
        shutil.copytree(repo, dmg)
        fn(dmg)
        return check(dmg, "--today", "20261030")

    def flip(path, at=None):
        d = bytearray(open(path, "rb").read())
        d[len(d) // 2 if at is None else at] ^= 1
        open(path, "wb").write(bytes(d))
    cur = "index-%d" % latest(repo, "test")
    for what, fn, want in (
            ("a changed pool file", lambda d: flip(os.path.join(d, "pool", "awk-%d.zup" % B5)), "SHA-256"),
            ("a missing pool file", lambda d: os.unlink(os.path.join(d, "pool", "man-%d.zup" % B1)), "missing"),
            ("a missing .sig", lambda d: os.unlink(os.path.join(d, "pool", "man-%d.zup.sig" % B1)), "80-byte"),
            ("a changed list", lambda d: flip(os.path.join(d, "test", cur), 30), "signature"),
            ("a list signed by an unknown key", lambda d: subprocess.run(
                [sys.executable, "-I", os.path.join(TOOLS, "zsign.py"), "sign", "--key", rkey, "--kind", "index",
                 os.path.join(d, "test", cur)], stdout=subprocess.PIPE, env=env), "signature"),
            ("latest naming a missing list", lambda d: open(os.path.join(d, "test", "latest"), "w").write(
                "zpkglatest 1 2026103099\n"), "No such file"),
            ("a bad latest", lambda d: open(os.path.join(d, "test", "latest"), "w").write("zpkglatest 2 1\n"), "latest")):
        rc, msg = damaged(fn)
        ok("check finds %s" % what, rc != 0 and want in msg, msg)
    rc, msg = check(repo, "--today", "20290101")
    ok("check finds an expired list", rc != 0 and "expired" in msg, msg)

    # mkzup's D22 additions
    pk = os.path.join(out, "pk")
    shutil.rmtree(pk, ignore_errors=True)
    rc, msg = py("mkzup.py", "bundle", os.path.join(pk, "x.zup"), "--no-kernel", os.path.join(b, "6", "pkg"), "awk",
                 "--channel", "testing")
    os.makedirs(pk, exist_ok=True)
    rc, msg = py("mkzup.py", "bundle", os.path.join(pk, "x.zup"), "--no-kernel", "--channel", "testing",
                 os.path.join(b, "6", "pkg"), "awk")
    rc2, msg2 = py("mkzup.py", "list", os.path.join(pk, "x.zup"))
    ok("mkzup bundle --no-kernel: one package, its version, channel, minimum its depends base",
       rc == 0 and rc2 == 0 and "for base 2026103001 or newer" in msg2 and "channel testing" in msg2 and
       "boot/zenix" not in msg2 and msg2.count("pkg/") == 2, msg + msg2)
    rc, msg = py("mkzup.py", "bundle", os.path.join(pk, "y.zup"), "--no-kernel", os.path.join(b, "6", "pkg"), "awk", "man")
    ok("mkzup bundle --no-kernel refuses two packages", rc != 0 and "exactly one" in msg, msg)
    rc, msg = py("mkzup.py", "bundle", os.path.join(pk, "z.zup"), "--kernel", os.path.join(b, "6", "kernel.bin"),
                 "--base-only", os.path.join(b, "6", "pkg"), "zup", "base", "awk")
    ok("mkzup bundle --base-only refuses a non-base package in a system bundle", rc != 0 and "base group only" in msg, msg)
    rc, msg = py("mkzup.py", "bundle", os.path.join(pk, "z.zup"), "--kernel", os.path.join(b, "6", "kernel.bin"),
                 "--base-only", os.path.join(b, "6", "pkg"), "zup", "base")
    ok("... and takes the base group", rc == 0, msg)
    rc, msg = py("mkzup.py", "pkg", pk, "fam", "1", "x", "--desc", "x" * 73, "f:755:0:0:%s:/bin/x" % os.path.join(b, "6", "src", "awk"))
    ok("a desc over 72 characters is refused", rc != 0 and "desc" in msg, msg)
    rc, msg = py("mkzup.py", "pkg", pk, "fam", "1", "x", "--group", "base", "--takes", "utils",
                 "f:755:0:0:%s:/bin/x" % os.path.join(b, "6", "src", "awk"))
    ok("a base-group package never takes another's files", rc != 0 and "takes" in msg, msg)
    rc, msg = py("mkzup.py", "pkg", pk, "fam", "1", "x", "--desc", "the family", "--takes", "utils", "--takes", "man",
                 "f:755:0:0:%s:/bin/x" % os.path.join(b, "6", "src", "awk"))
    m = mkzup.parse_manifest(open(os.path.join(pk, "fam.manifest"), "rb").read()) if rc == 0 else {}
    ok("desc and takes lines are written and read back", rc == 0 and m["desc"] == "the family" and
       m["takes"] == ["utils", "man"], msg)
    rc, msg = py("mkzup.py", "repack", pk, "fam", "/bin/y=%s" % os.path.join(b, "6", "src", "man"))
    m = mkzup.parse_manifest(open(os.path.join(pk, "fam.manifest"), "rb").read())
    ok("repack keeps desc and takes", rc == 0 and m["desc"] == "the family" and m["takes"] == ["utils", "man"], msg)

    # another dependency at the build's number on a package the repository keeps at an older version: rewritten to
    # that version (choice 2 of steps 2-3, built 2026-10-31), the change rule ignoring dependency versions
    mkbuild(b + "/7", 2026103100, kernel=b"kernel two", files={"awk": b"awk 3", "base": b"init 2"},
            extra=[("tool", ["--dep", "base:VNUM", "--dep", "awk:VNUM", "f:755:0:0:@:/bin/tool"])])
    r3 = os.path.join(out, "repo3")
    shutil.rmtree(r3, ignore_errors=True)
    shutil.copytree(repo, r3)
    rc, msg = mr("add", r3, "test", b + "/7", "--date", "20271231")
    ix3 = index(r3, "test") if rc == 0 else {"pkgs": {}}
    tl, aw = ix3["pkgs"].get("tool"), ix3["pkgs"].get("awk")
    ok("a dependency on an unchanged package at the build's number: written as that package's version in the list",
       rc == 0 and tl and aw and dict(tl["deps"]).get("awk") == aw["vnum"] and aw["vnum"] < 2026103100, (msg, tl, aw))

    # the bootstrap (D22 4.5 as built 2026-10-31): zpkg-new keeps the older base it names when the base changes, and
    # sysutils depends on it in the repository only (never in the build: an image's database must not name it)
    mkbuild(b + "/8", 2026103200, kernel=b"kernel three", files={"base": b"init 3"},
            extra=[("sysutils", ["--dep", "base:VNUM", "f:755:0:0:@:/bin/reboot"]),
                   ("zpkg-new", ["--dep", "base:2026103000", "f:755:0:0:@:/bin/zpkg-new"])])
    r4 = os.path.join(out, "repo4")
    shutil.rmtree(r4, ignore_errors=True)
    shutil.copytree(repo, r4)
    rc, msg = mr("add", r4, "test", b + "/8", "--date", "20271231")
    ix4 = index(r4, "test") if rc == 0 else {"pkgs": {}, "system": {}}
    zn, su = ix4["pkgs"].get("zpkg-new"), ix4["pkgs"].get("sysutils")
    hdrmin = struct.unpack(">I", open(os.path.join(r4, "pool", zn["file"]["name"]), "rb").read()[36:40])[0] if zn else 0
    ok("bootstrap: zpkg-new keeps depends base 2026103000 and that minimum in its header while the system moves on",
       rc == 0 and zn and dict(zn["deps"]).get("base") == 2026103000 and hdrmin == 2026103000 and
       ix4["system"].get("vnum") == 2026103200, (msg, zn, hdrmin))
    ok("bootstrap: sysutils depends on zpkg-new in the list, not in the build",
       su and dict(su["deps"]).get("zpkg-new") == zn["vnum"] and
       b"zpkg-new" not in open(os.path.join(b, "8", "pkg", "sysutils.manifest"), "rb").read(), su)
    rc2, msg2 = mr("add", r4, "test", b + "/8", "--date", "20271231")
    ok("bootstrap: the same build again changes nothing (the added dependency is not a change)",
       rc2 == 0 and "nothing changed" in msg2, msg2)

    # installdb: the repository's manifests for an image
    db = os.path.join(out, "installdb")
    shutil.rmtree(db, ignore_errors=True)
    rc, msg = py("mkrepo.py", "installdb", repo, "test", db, env=env)
    stage = os.path.join(out, "stage")
    shutil.rmtree(stage, ignore_errors=True)
    for path, src in (("/sbin/zup", "6/src/zup"), ("/bin/init", "6/src/base"), ("/bin/awk", "6/src/awk"),
                      ("/usr/man/awk.txt", "6/src/man")):
        os.makedirs(os.path.dirname(stage + path), exist_ok=True)
        shutil.copy(os.path.join(b, src), stage + path)
    rc2, msg2 = py("mkzup.py", "installdb", stage, db, os.path.join(out, "stage-db"))
    am = mkzup.parse_manifest(open(os.path.join(db, "awk.manifest"), "rb").read()) if rc == 0 else {}
    ok("installdb: the repository's manifests (its versions) for an image; mkzup installdb takes them",
       rc == 0 and rc2 == 0 and am["vnum"] == B5 and am["deps"] == [("base", B4)] and
       "awk base man zup" in msg2.replace("package database: ", ""), msg + msg2)

    # moved paths (D22 amendment 3): mkrepo checks every path's owner against the channel's history and refuses what
    # zup could not apply; a refusal writes nothing
    def mv(tag, n, v, zup=b"zup 1", kernel=b"kernel one", pk=(), base_x=False):
        """a build with live packages pk: (name, [paths], [takes]); base_x: /bin/x in base"""
        extra = []
        for name, paths, tk in pk:
            a = ["--dep", "base:VNUM"] + sum([["--takes", t] for t in tk], [])
            extra.append((name, a + ["f:755:0:0:@:%s" % p for p in paths]))
        d = mkbuild("%s/m%s%d" % (b, tag, n), v, kernel=kernel, files={"zup": zup}, extra=extra)
        if base_x:
            src = os.path.join(d, "src", "base")
            py("mkzup.py", "pkg", os.path.join(d, "pkg"), "base", str(v), "0.3", "--group", "base", "--dep", "zup:%d" % v,
               "d:755:0:0:/bin", "f:755:0:0:%s:/bin/init" % src, "f:755:0:0:%s:/bin/x" % src)
        return d
    M1, M2, M3 = 2026110100, 2026110200, 2026110300
    MARK = b"zup 2 zupset 1"
    def mrepo(name, *builds):
        r = os.path.join(out, "mv-" + name)
        shutil.rmtree(r, ignore_errors=True)
        rc, msg = 0, ""
        for i, bd in enumerate(builds):
            rc, msg = mr("add", r, "test", bd, "--date", "2026110%d" % (i + 1))
            if rc:
                break
        return r, rc, msg
    def nofiles(r, v):
        return not any(str(v) in f for f in os.listdir(os.path.join(r, "pool")))
    old = [("aa", ["/bin/aa"], []), ("bb", ["/bin/bb", "/bin/x"], [])]
    moved = [("aa", ["/bin/aa", "/bin/x"], []), ("bb", ["/bin/bb"], [])]
    r, rc, msg = mrepo("sys", mv("s", 1, M1, pk=old), mv("s", 2, M2, zup=MARK, pk=moved))
    ok("moves: a path from bb to aa with a new system whose zup knows rule M is published", rc == 0, msg)
    r, rc, msg = mrepo("live", mv("l", 1, M1, pk=old), mv("l", 2, M2, pk=moved))
    ok("moves: the same move with no new system and a zup without rule M is refused, nothing written",
       rc != 0 and "has no rule M" in msg and nofiles(r, M2), msg)
    r, rc, msg = mrepo("livet", mv("t", 1, M1, pk=old), mv("t", 2, M2, pk=[("aa", ["/bin/aa", "/bin/x"], ["bb"]), ("bb", ["/bin/bb"], [])]))
    ok("moves: ... and published when aa takes bb (an old zup applies takes in any order)", rc == 0, msg)
    r, rc, msg = mrepo("livem", mv("u", 1, M1, zup=MARK, pk=old), mv("u", 2, M2, zup=MARK, pk=moved))
    ok("moves: with no new system and the system's zup knowing rule M, published", rc == 0, msg)
    r, rc, msg = mrepo("dup", mv("d", 1, M1, pk=old), mv("d", 2, M2, zup=MARK, pk=[("aa", ["/bin/aa", "/bin/x"], []), ("bb", ["/bin/bb", "/bin/x"], [])]))
    ok("moves: a path two packages list is refused", rc != 0 and "is in two packages" in msg and nofiles(r, M2), msg)
    r, rc, msg = mrepo("gone", mv("g", 1, M1, pk=old), mv("g", 2, M2, zup=MARK, pk=[("aa", ["/bin/aa", "/bin/x", "/bin/bb"], [])]))
    ok("moves: from a package the release no longer has, without takes: refused",
       rc != 0 and "no longer has" in msg and "takes bb" in msg, msg)
    r, rc, msg = mrepo("gonet", mv("h", 1, M1, pk=old), mv("h", 2, M2, zup=MARK, pk=[("aa", ["/bin/aa", "/bin/x", "/bin/bb"], ["bb"])]))
    ok("moves: ... and published with takes bb", rc == 0, msg)
    r, rc, msg = mrepo("intobase", mv("i", 1, M1, pk=old), mv("i", 2, M2, zup=MARK, pk=[("aa", ["/bin/aa"], []), ("bb", ["/bin/bb"], [])], base_x=True))
    ok("moves: from a live package into the base group, the earlier system's zup without rule M: refused",
       rc != 0 and "into the base group" in msg, msg)
    r, rc, msg = mrepo("intobasem", mv("j", 1, M1, zup=MARK, pk=old), mv("j", 2, M2, zup=MARK + b"2", pk=[("aa", ["/bin/aa"], []), ("bb", ["/bin/bb"], [])], base_x=True))
    ok("moves: ... and published when that zup knows rule M", rc == 0, msg)
    hist2 = [("aa", ["/bin/aa", "/bin/x"], ["bb"]), ("bb", ["/bin/bb"], []), ("cc", ["/bin/cc"], [])]
    r, rc, msg = mrepo("hist", mv("k", 1, M1, pk=old + [("cc", ["/bin/cc"], [])]), mv("k", 2, M2, pk=hist2),
                       mv("k", 3, M3, pk=[("aa", ["/bin/aa"], ["bb"]), ("bb", ["/bin/bb"], []), ("cc", ["/bin/cc", "/bin/x"], ["aa"])]))
    ok("moves: the history counts, not only the previous list: cc takes aa, but a machine two lists behind has bb own it: refused",
       rc != 0 and "from bb to cc" in msg and nofiles(r, M3), msg)

    # the optional package openmui (D57, docs/d57-zine-guest.md 17.2): made by mkzup's openmui_package from
    # tools/openmui-build.sh --package's folder (a fake one here), then listed and signed by add like any other
    om = os.path.join(out, "omfake")
    shutil.rmtree(om, ignore_errors=True)
    os.makedirs(os.path.join(om, "Libs", "OpenMUI"))
    for f, c in (("Libs/muimaster.library", b"lib"), ("Libs/OpenMUI/List.mui", b"cls"), ("LICENSE", b"APL"),
                 ("LEGAL", b"legal"), ("VERSION", b"1.1b4"), (".openmui-build", b"commit")):
        open(os.path.join(om, f), "wb").write(c)
    bo = mkbuild(b + "/om", B5)
    mkzup.openmui_package(os.path.join(bo, "pkg"), om, B5, "0.3")
    man = mkzup.parse_manifest(open(os.path.join(bo, "pkg", "openmui.manifest"), "rb").read())
    ok("openmui: its library, class files and licence under /lib/zine/openmui, depends base and zine",
       man["deps"] == [("base", B5), ("zine", B5)] and "/lib/zine/openmui/Libs/OpenMUI/List.mui" in
       [e[6] for e in man["entries"]] and "/usr/share/licenses/openmui" in [e[6] for e in man["entries"]], man)
    names = open(os.path.join(bo, "pkg", "list")).read().split()
    open(os.path.join(bo, "pkg", "list"), "w").write(" ".join(names + ["zine", "openmui"]) + "\n")
    rc0, _ = py("mkzup.py", "pkg", os.path.join(bo, "pkg"), "zine", str(B5), "0.3", "--dep", "base:%d" % B5,
                "f:755:0:0:%s:/bin/zine" % os.path.join(bo, "kernel.bin"))
    orepo = os.path.join(out, "repo-om")
    shutil.rmtree(orepo, ignore_errors=True)
    rc, msg = mr("add", orepo, "test", bo, "--date", "20261030")
    ix = index(orepo, "test") if rc == 0 else None
    ok("openmui: listed and signed by add like any other package (its pool file and .sig)",
       rc0 == 0 and ix and ix["pkgs"]["openmui"]["file"]["name"] == "openmui-%d.zup" % B5 and
       os.path.getsize(os.path.join(orepo, "pool", "openmui-%d.zup.sig" % B5)) == 80 and
       check(orepo, "--today", "20261030")[0] == 0, msg)

# ---- the C parser against the Python one ----
def part_versions(out, b, mr, check):
    """DESIGN D86: version strings x.y.z, z counted by mkrepo add from the channel's list"""
    import mkzup
    rv = os.path.join(out, "repo-ver")
    shutil.rmtree(rv, ignore_errors=True)

    def strs(r):
        x = index(r, "test")
        return dict([("system", x["system"]["vstr"])] + [(n, p["vstr"]) for n, p in x["pkgs"].items()])

    def nextsys(r):
        return py("mkrepo.py", "nextsys", r, "test")[1].strip()

    def pkg_bundle(r, n):
        x = index(r, "test")
        hdr, parts = mkzup.read_bundle(open(os.path.join(r, "pool", x["pkgs"][n]["file"]["name"]), "rb").read())
        return hdr, mkzup.parse_manifest(dict(parts)["pkg/%s.manifest" % n])
    ok("D86: nextsys of an empty channel is the series' x.y.0", nextsys(rv) == mkzup.series() + ".0", nextsys(rv))
    mkbuild(b + "/v1", 2026120601, vstr="0.3.0")
    rc, msg = mr("add", rv, "test", b + "/v1", "--date", "20261206")
    s = strs(rv) if rc == 0 else {}
    ok("D86: a first release: the system and every package x.y.0, the base group the system's string",
       rc == 0 and s == {"system": "0.3.0", "zup": "0.3.0", "base": "0.3.0", "awk": "0.3.0", "man": "0.3.0"}, msg)
    x = index(rv, "test")
    _, parts = mkzup.read_bundle(open(os.path.join(rv, "pool", x["system"]["file"]), "rb").read())
    ok("D86: ... the system bundle's base manifests say the system's string (from the build's series)",
       all(mkzup.parse_manifest(dict(parts)["pkg/%s.manifest" % n])["vstr"] == "0.3.0" for n in ("zup", "base")))
    awk1 = x["pkgs"]["awk"]["file"]["name"]
    mkbuild(b + "/v2", 2026120602, vstr="0.3.1", files={"awk": b"awk 2"})
    rc, msg = mr("add", rv, "test", b + "/v2", "--date", "20261206")
    s, x = (strs(rv), index(rv, "test")) if rc == 0 else ({}, None)
    ok("D86: two releases, only awk changed: only awk's third part rises (0.3.1); man and the system keep theirs",
       rc == 0 and s == {"system": "0.3.0", "zup": "0.3.0", "base": "0.3.0", "awk": "0.3.1", "man": "0.3.0"} and
       x["pkgs"]["man"]["vnum"] == 2026120601 and x["pkgs"]["awk"]["vnum"] == 2026120602, msg)
    hdr, mm = pkg_bundle(rv, "awk")
    ok("D86: ... the package bundle's header and manifest carry the package's string",
       hdr["vstr"] == "0.3.1" and mm["vstr"] == "0.3.1" and mm["vnum"] == 2026120602, (hdr, mm))
    import mkrepo
    ns = mkrepo.next_system(rv, "test", "0.3", index(rv, "test"))
    ok("D86: nextsys: the channel's system string with z + 1 (its series; another series: x.y.0)",
       ns == "0.3.1" and nextsys(rv) == (mkzup.series() + ".0" if mkzup.series() != "0.3" else "0.3.1"), ns)
    mkbuild(b + "/v3", 2026120603, vstr="0.3.1", files={"awk": b"awk 2", "man": b"page 2"})
    rc, msg = mr("add", rv, "test", b + "/v3", "--date", "20261206")
    s = strs(rv) if rc == 0 else {}
    ok("D86: then only man changed: man 0.3.1, awk stays 0.3.1", rc == 0 and s["man"] == "0.3.1" and
       s["awk"] == "0.3.1" and s["system"] == "0.3.0", msg)
    before = tree(rv)
    mkbuild(b + "/v4x", 2026120604, kernel=b"kernel two", vstr="0.3.5", files={"awk": b"awk 2", "man": b"page 2"})
    rc, msg = mr("add", rv, "test", b + "/v4x", "--date", "20261206")
    ok("D86: a new system whose x.y.z string is not nextsys's is refused, nothing written",
       rc != 0 and "next system is 0.3.1" in msg and tree(rv) == before, msg)
    mkbuild(b + "/v4", 2026120604, kernel=b"kernel two", vstr="0.3.1", files={"awk": b"awk 2", "man": b"page 2"})
    rc, msg = mr("add", rv, "test", b + "/v4", "--date", "20261206")
    s = strs(rv) if rc == 0 else {}
    ok("D86: a changed kernel: the system and the base group 0.3.1; awk and man keep theirs",
       rc == 0 and s == {"system": "0.3.1", "zup": "0.3.1", "base": "0.3.1", "awk": "0.3.1", "man": "0.3.1"}, msg)
    mkbuild(b + "/v5", 2026120605, vstr="0.3.2", files={"awk": b"awk 2", "man": b"page 2"}, kernel=b"kernel two",
            pstrs={"awk": "0.4"}, extra=[("zed", ["--dep", "base:VNUM", "f:755:0:0:@:/bin/zed"])])
    rc, msg = mr("add", rv, "test", b + "/v5", "--date", "20261206")
    s, x = (strs(rv), index(rv, "test")) if rc == 0 else ({}, None)
    ok("D86: a series decided on purpose (awk 0.4, tools/pkgseries): 0.4.0 though its files are the same; a new "
       "package x.y.0; man untouched", rc == 0 and s["awk"] == "0.4.0" and s["zed"] == "0.3.0" and
       s["man"] == "0.3.1" and x["pkgs"]["awk"]["vnum"] == 2026120605 and x["pkgs"]["man"]["vnum"] == 2026120603, msg)
    rc, msg = check(rv, "--today", "20261206")
    ok("D86: check of the repository with x.y.z strings", rc == 0, msg)
    # with a ZenixFS kernel (kernel-zfs.bin, as every release has): a change in base-group files alone is a new system
    # (the comparison once ran only without one, hidden while every release's kernel differed)
    rz = os.path.join(out, "repo-zfs")
    shutil.rmtree(rz, ignore_errors=True)
    rcs = []
    for i, base in enumerate((b"init 1", b"init 1", b"init 2")):
        d = mkbuild(b + "/z%d" % i, 2026121000 + i, vstr="0.3.%d" % min(i, 1), files={"base": base})
        shutil.copy(os.path.join(d, "kernel.bin"), os.path.join(d, "kernel-zfs.bin"))
        rcs.append(mr("add", rz, "test", d, "--date", "20261210"))
    x = index(rz, "test")
    ok("D86: with kernel-zfs.bin: an unchanged rebuild is nothing, base's files alone a new system (0.3.1)",
       all(r == 0 for r, _ in rcs) and "nothing changed" in rcs[1][1] and x["system"]["vnum"] == 2026121002 and
       x["system"]["vstr"] == "0.3.1" and x["systemz"]["vnum"] == 2026121002 and x["pkgs"]["base"]["vstr"] == "0.3.1",
       rcs)

    # the one-time move: lists from before D86 (strings that are not x.y.z), then the first x.y.z release
    rl = os.path.join(out, "repo-legacy")
    shutil.rmtree(rl, ignore_errors=True)
    rcs = []
    for i, (kern, awk) in enumerate([(b"kernel one", b"awk 1"), (b"kernel one", b"awk 2"), (b"kernel two", b"awk 3")]):
        mkbuild(b + "/l%d" % i, 2026120700 + i, kernel=kern, files={"awk": awk}, pstr="old")
        rcs.append(mr("add", rl, "test", b + "/l%d" % i, "--date", "20261207"))
    s = strs(rl)
    ok("D86: three releases before D86 (strings published as they are)", all(r == 0 for r, _ in rcs) and
       s["awk"] == "old" and s["system"] == "0.3", rcs)
    ok("D86: nextsys after them: x.y.(the systems the lists named: 2)", nextsys(rl) == mkzup.series() + ".2", nextsys(rl))
    mkbuild(b + "/l3", 2026120800, kernel=b"kernel two", files={"awk": b"awk 3"}, vstr="0.3.2")
    rc, msg = mr("add", rl, "test", b + "/l3", "--date", "20261208")
    s, x = (strs(rl), index(rl, "test")) if rc == 0 else ({}, None)
    ok("D86: the move: nothing changed, yet the system (2 systems: 0.3.2) and every package are republished with "
       "the history's count less one (awk 3 versions: 0.3.2, man 1: 0.3.0)",
       rc == 0 and s == {"system": "0.3.2", "zup": "0.3.2", "base": "0.3.2", "awk": "0.3.2", "man": "0.3.0"} and
       all(p["vnum"] == 2026120800 for p in x["pkgs"].values()) and x["system"]["vnum"] == 2026120800, msg)
    mkbuild(b + "/l4", 2026120801, kernel=b"kernel two", files={"awk": b"awk 4"}, vstr="0.3.3")
    rc, msg = mr("add", rl, "test", b + "/l4", "--date", "20261208")
    s, x = (strs(rl), index(rl, "test")) if rc == 0 else ({}, None)
    ok("D86: after the move, a release where only awk changed: awk 0.3.3, the rest as they were",
       rc == 0 and s == {"system": "0.3.2", "zup": "0.3.2", "base": "0.3.2", "awk": "0.3.3", "man": "0.3.0"} and
       x["pkgs"]["man"]["vnum"] == 2026120800, msg)
    mkbuild(b + "/l5", 2026120900, kernel=b"kernel two", files={"awk": b"awk 9"}, pstr="old")
    rc, msg = mr("add", rl, "test", b + "/l5", "--date", "20261209")
    ok("D86: a build string that is no series (a test's own) is published as it is", rc == 0 and
       strs(rl)["awk"] == "old", msg)
    rc, msg = check(rl, "--today", "20261209")
    ok("D86: check after the move", rc == 0, msg)


def part_differential(out, core, n):
    import mkrepo
    repo = os.path.join(out, "repo")
    seeds = [open(os.path.join(repo, "test", f), "rb").read() for f in sorted(os.listdir(os.path.join(repo, "test")))
             if f.startswith("index-") and not f.endswith(".sig")]
    snaps = os.path.join(out, "release-repo", "snapshots")      # a snapshot's list (amendment 1), when there is one
    for sn in sorted(os.listdir(snaps)) if os.path.isdir(snaps) else []:
        seeds += [open(os.path.join(snaps, sn, f), "rb").read() for f in sorted(os.listdir(os.path.join(snaps, sn)))
                  if f.startswith("index-") and not f.endswith(".sig")]
    if not seeds:
        ok("differential: lists from the repo part", False, "run the repo part first")
        return
    rnd = random.Random(22)
    words = [b"pkg", b"version", b"file", b"size", b"depends", b"takes", b"desc", b"group", b"base", b"system",
             b"channel", b"serial", b"date", b"expires", b"min", b" ", b"  ", b"\n", b"\r", b"\0", b"0", b"9999999999",
             b"4294967296", b"zenix-1.zup", b"-", b"zpkgindex 1", b"20260229", b"a" * 73, b"\xff",
             b"snapshot", b"snapshot 2026.11\n", b"\nsnapshot ", b".", b"_", b"A" * 33]
    path = os.path.join(out, "diff.index")
    bad = []
    accepted = 0
    for i in range(n):
        d = bytearray(rnd.choice(seeds))
        for _ in range(rnd.randint(1, 4)):
            k = rnd.randrange(len(d) + 1)
            r = rnd.random()
            if r < 0.3:
                d[k:k + rnd.randint(1, 8)] = b""
            elif r < 0.6:
                d[k:k] = rnd.choice(words)
            elif r < 0.8 and k < len(d):
                d[k] = rnd.randrange(256)
            else:
                lines = bytes(d).split(b"\n")
                a, c = rnd.randrange(len(lines)), rnd.randrange(len(lines))
                lines[a], lines[c] = lines[c], lines[a]
                d = bytearray(b"\n".join(lines))
        data = bytes(d)
        open(path, "wb").write(data)
        try:
            p = mkrepo.parse_index(data)
            want = "ok %s %d %d %s" % (p["channel"], p["serial"], len(p["pkgs"]), p.get("snapshot", "-"))
        except mkrepo.Bad:
            want = "refused"
        rc, o = run(core, "index", path)
        got = o.strip() if o.startswith("ok") else "refused" if o.startswith("refused") else o.strip()
        if want.startswith("ok"):
            accepted += 1
        if got != want:
            bad.append((i, want, got[:100]))
            shutil.copy(path, os.path.join(out, "diff-%d.index" % i))
    ok("differential: the C and Python list parsers agree on %d damaged lists (%d accepted by both)" % (n, accepted),
       not bad, bad[:5])


# ---- the boot partition ----
BS = 512


def lget(img, blk, i):
    return struct.unpack(">I", img[blk * BS + 4 * i:blk * BS + 4 * i + 4])[0]


def lset(img, blk, i, v, fix=5):
    img[blk * BS + 4 * i:blk * BS + 4 * i + 4] = struct.pack(">I", v & 0xFFFFFFFF)
    if fix is not None:                        # the checksum long (5 for headers, 0 for bitmap blocks)
        img[blk * BS + 4 * fix:blk * BS + 4 * fix + 4] = b"\0" * 4
        s = sum(struct.unpack(">128I", bytes(img[blk * BS:(blk + 1) * BS])))
        img[blk * BS + 4 * fix:blk * BS + 4 * fix + 4] = struct.pack(">I", (-s) & 0xFFFFFFFF)


def ffs_hash(name, intl):
    h = len(name)
    for c in name.encode("latin-1"):
        u = c - 32 if (97 <= c <= 122 or (intl and 224 <= c <= 254 and c != 247)) else c
        h = (h * 13 + u) & 0x7FF
    return h % 72


class Judge:
    """tools/ffsread.py's check: an FFS reader of its own (not bootfs.c's code). check() -> (problems, leaks, files)"""
    def __init__(self, data, intl):
        self.d = bytes(data)

    def check(self):
        import ffsread
        return ffsread.check_volume(self.d)


def xdfscan_ok(img, leaks_ok=False):
    """amitools' validator agrees; with leaks_ok, its only complaints may be bitmap words with fewer free blocks than
    it expects (a leak: in use, named by nothing), never one with a block free that a file holds"""
    if not shutil.which("xdfscan"):
        return True                                       # (amitools not installed: only the judge above)
    h = img + ".hdf"
    shutil.copy(img, h)
    rc, o = run("xdfscan", "-v", h)
    os.unlink(h)
    if rc == 0 and " ok " in o.split("\n")[0]:
        return True
    errs = [ln for ln in o.split("\n")[1:] if "ERROR" in ln or "WARN" in ln]
    if not leaks_ok or not errs:
        return False
    for ln in errs:
        m = re.search(r"Invalid bitmap allocation .* got=([0-9a-f]{8}) expect=([0-9a-f]{8})", ln)
        if not m or int(m.group(1), 16) & ~int(m.group(2), 16):
            return False
    return True


def part_boot(out, core):
    d = os.path.join(out, "boot")
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    BUN, SIG = "zenix-update.zup", "zenix-update.zup.sig"
    env = dict(os.environ, SOURCE_DATE_EPOCH="1761600000")
    for intl in (False, True):
        dt = "DOS3" if intl else "DOS1"
        h = ffs_hash(BUN, intl)
        same = [nm for nm in ("f%d" % i for i in range(5000)) if ffs_hash(nm, intl) == h][:2]
        files, src = [], {}
        for nm, size, path in (("ss", 14, "S/Startup-Sequence"), ("low", 3000, "Zenix/" + same[0]),
                               ("filler", 60000, "Zenix/filler"), ("high", 2000, "Zenix/" + same[1]),
                               ("kern", 30000, "Zenix/zenix")):
            p = os.path.join(d, nm)
            src[path] = os.urandom(size)
            open(p, "wb").write(src[path])
            files.append("%s=%s" % (p, path))
        img = os.path.join(d, "boot-%s.img" % dt)
        rc, msg = run(sys.executable, os.path.join(TOOLS, "mkffs.py"), img, "2M", "BOOT", *(["--intl"] if intl else []),
                      *files, env=env)
        if rc:
            ok("mkffs.py %s" % dt, False, msg)
            continue
        # filler deleted (as AmigaOS would: unlinked, its blocks free), the bundle's chain sorted (low, high) as FFS
        # keeps it: the new header then lands in filler's blocks, between the two
        m = bytearray(open(img, "rb").read())
        J = Judge(m, intl)
        nb = len(m) // BS
        root = (2 + nb - 1) // 2
        zdir = lget(m, root, 6 + ffs_hash("Zenix", intl))
        while bytes(m[zdir * BS + 433:zdir * BS + 433 + m[zdir * BS + 432]]).decode() != "Zenix":
            zdir = lget(m, zdir, 124)
        _, _, fl = J.check()
        fh = fl["Zenix/filler"][0]
        lo, hi = fl["Zenix/" + same[0]][0], fl["Zenix/" + same[1]][0]
        fchain = ffs_hash("filler", intl)
        x, prev = lget(m, zdir, 6 + fchain), None
        while x != fh:
            prev, x = x, lget(m, x, 124)
        if prev:
            lset(m, prev, 124, lget(m, fh, 124))
        else:
            lset(m, zdir, 6 + fchain, lget(m, fh, 124))
        fblocks = [fh] + [lget(m, fh, 77 - i) for i in range(lget(m, fh, 2))]
        x = lget(m, fh, 126)
        while x:
            fblocks += [x] + [lget(m, x, 77 - i) for i in range(lget(m, x, 2))]
            x = lget(m, x, 126)
        bm0 = lget(m, root, 79)
        for b in fblocks:
            k = b - 2
            lset(m, bm0, 1 + k // 32, lget(m, bm0, 1 + k // 32) | (1 << (k % 32)), fix=0)
        lset(m, zdir, 6 + h, lo)
        lset(m, lo, 124, hi)
        lset(m, hi, 124, 0)
        open(img, "wb").write(m)
        prob, leaks, fl = Judge(m, intl).check()
        ok("%s: the test volume is valid (filler deleted, the chain in block order)" % dt,
           not prob and not leaks and "Zenix/filler" not in fl and xdfscan_ok(img), (prob, leaks))
        rc, o = run(core, "boot", img, dt)
        ok("%s: the walk accepts it (free blocks counted, no leak)" % dt, rc == 0 and o.split()[2] == "0", o)
        orig = open(img, "rb").read()
        # a 128 MB boot partition (the PiStorm card's BOOT, 2026-11-04): 65 bitmap blocks, so one bitmap extension block
        big = os.path.join(d, "big-%s.img" % dt)
        rc, msg = run(sys.executable, os.path.join(TOOLS, "mkffs.py"), big, "128M", "BOOT", *(["--intl"] if intl else []),
                      "%s=Zenix/zenix" % os.path.join(d, "kern"), env=env)
        bm = bytearray(open(big, "rb").read()) if not rc else bytearray()
        broot = (2 + len(bm) // BS - 1) // 2 if bm else 0
        ok("%s: mkffs.py makes a 128 MB volume with a bitmap extension block" % dt, not rc and lget(bm, broot, 104) != 0, msg)
        rc, o = run(core, "boot", big, dt)
        ok("%s: 128 MB: the walk accepts it" % dt, rc == 0, o)
        bdata = os.urandom(70000)
        open(os.path.join(d, "bigbun"), "wb").write(bdata)
        rc, o = run(core, "bootcreate", big, dt, BUN, os.path.join(d, "bigbun"))
        bm = bytearray(open(big, "rb").read())
        prob, leaks, bfl = Judge(bm, intl).check()
        ok("%s: 128 MB: a new file written, the volume valid (AmigaOS's rules, xdftool)" % dt,
           rc == 0 and not prob and not leaks and "Zenix/" + BUN in bfl and xdfscan_ok(big), (o, prob, leaks))
        os.remove(big)

        bundle, sig = os.urandom(45000), os.urandom(80)       # 88 data blocks: a header and an extension block
        open(os.path.join(d, "bundle"), "wb").write(bundle)
        open(os.path.join(d, "sig"), "wb").write(sig)
        log = os.path.join(d, "wlog")
        if os.path.exists(log):
            os.unlink(log)
        rc1, o1 = run(core, "bootcreate", img, dt, SIG, os.path.join(d, "sig"), env=dict(os.environ, ZP_WLOG=log))
        rc2, o2 = run(core, "bootcreate", img, dt, BUN, os.path.join(d, "bundle"), env=dict(os.environ, ZP_WLOG=log))
        new = open(img, "rb").read()
        prob, leaks, fl = Judge(new, intl).check()
        ok("%s: the .sig and the bundle written as new files of Zenix/" % dt, rc1 == 0 and rc2 == 0, (o1, o2))
        ok("%s: the volume after it: every check of the judge, no leak, xdfscan (amitools) ok" % dt,
           not prob and not leaks and xdfscan_ok(img), (prob, leaks))
        ok("%s: both read back byte for byte (the judge, tools/ffsread.py)" % dt,
           fl.get("Zenix/" + BUN, (0, b""))[1] == bundle and fl.get("Zenix/" + SIG, (0, b""))[1] == sig and
           run(sys.executable, os.path.join(TOOLS, "ffsread.py"), img, "get", "Zenix/" + BUN, os.path.join(d, "rb"))[0] == 0
           and open(os.path.join(d, "rb"), "rb").read() == bundle)
        ok("%s: every other file is as it was" % dt,
           all(fl.get(p, (0, None))[1] == c for p, c in src.items() if p != "Zenix/filler"))
        nh = fl["Zenix/" + BUN][0]
        ok("%s: the new header sits in the chain in block order (between the two names of its chain)" % dt,
           lo < nh < hi and lget(new, lo, 124) == nh and lget(new, nh, 124) == hi, (lo, nh, hi))
        changed = {i for i in range(nb) if orig[i * BS:(i + 1) * BS] != new[i * BS:(i + 1) * BS]}
        newblocks = set()
        for p in ("Zenix/" + BUN, "Zenix/" + SIG):
            b = fl[p][0]
            newblocks.add(b)
            x, first = b, True
            while x:
                if not first:
                    newblocks.add(x)
                newblocks.update(lget(new, x, 77 - i) for i in range(lget(new, x, 2)))
                x, first = lget(new, x, 126), False
        sh = fl["Zenix/" + SIG][0]
        links = {zdir if ffs_hash(SIG, intl) != h else lo, lo}
        ok("%s: only the new files' blocks, the bitmap and the link blocks changed" % dt,
           changed - newblocks <= {bm0} | links and bm0 in changed, sorted(changed - newblocks))
        w = open(log).read().split("\n")
        seq = [ln for ln in w if ln]
        # per file: W... (its blocks) F, W bitmap F, W link F
        groups, cur = [], []
        for ln in seq:
            if ln == "F":
                groups.append(cur)
                cur = []
            else:
                cur.append(int(ln[2:]))
        order_ok = len(groups) == 6 and not cur
        for k in range(0, len(groups) - 2, 3) if order_ok else ():
            order_ok &= set(groups[k]) <= newblocks and set(groups[k + 1]) == {bm0} and len(groups[k + 2]) == 1 and \
                groups[k + 2][0] in links
        ok("%s: the order: the file's blocks, flush; the bitmap, flush; one link write, flush (each file)" % dt, order_ok, seq[-12:])
        # the sig overwritten in place: its one data block only
        before = new
        sig2 = os.urandom(80)
        open(os.path.join(d, "sig2"), "wb").write(sig2)
        rc, o = run(core, "bootwrite", img, dt, SIG, "0", os.path.join(d, "sig2"))
        new = open(img, "rb").read()
        changed = {i for i in range(nb) if before[i * BS:(i + 1) * BS] != new[i * BS:(i + 1) * BS]}
        ok("%s: an in-place write changes only the file's data block" % dt,
           rc == 0 and changed == {lget(new, sh, 77)} and Judge(new, intl).check()[2]["Zenix/" + SIG][1] == sig2, (o, changed))
        rc, o = run(core, "bootcreate", img, dt, BUN, os.path.join(d, "bundle"))
        ok("%s: a file that is there already is not made again (nothing changed)" % dt,
           rc != 0 and "-17" in o and open(img, "rb").read() == new, o)
        rc, o = run(core, "bootcreate", img, dt, BUN.upper(), os.path.join(d, "bundle"))
        ok("%s: ... nor under another case (AmigaDOS names have none)" % dt, rc != 0 and open(img, "rb").read() == new, o)

        # power cuts: before every block write of a create, then the next run (which makes it again, or finds it)
        small = os.urandom(40000)                         # 79 data blocks, one extension block
        open(os.path.join(d, "small"), "wb").write(small)
        total = None
        bad_cuts = []
        for cut in range(1, 200):
            c = os.path.join(d, "cut.img")
            shutil.copyfile(img, c)
            rc, o = run(core, "bootcreate", c, dt, "cutfile", os.path.join(d, "small"), str(cut))
            if rc == 0:
                total = cut - 1
                break
            prob, leaks, fl = Judge(open(c, "rb").read(), intl).check()
            got = fl.get("Zenix/cutfile")
            if prob or (got is not None and got[1] != small) or rc != 3:
                bad_cuts.append((cut, prob[:2], got is not None, o))
                continue
            rc2, o2 = run(core, "bootcreate", c, dt, "cutfile", os.path.join(d, "small"))
            prob, leaks2, fl = Judge(open(c, "rb").read(), intl).check()
            if (rc2 != 0 and got is None) or prob or fl.get("Zenix/cutfile", (0, None))[1] != small or \
                    (rc2 == 0 and leaks2):
                bad_cuts.append((cut, "again", o2, prob[:2]))
            if cut in (1, 40, 81, 82, 83):
                if not xdfscan_ok(c, leaks_ok=True):
                    bad_cuts.append((cut, "xdfscan"))
        ok("%s: a cut before each of the %s block writes leaves a valid volume: the file whole or absent, at worst "
           "leaked blocks; the next run finishes and gives the leaked blocks back" % (dt, total), total is not None and total > 80 and not bad_cuts,
           bad_cuts[:4])

        # refusals, each on a damaged copy; the image is never written
        base = bytearray(open(img, "rb").read())
        J = Judge(base, intl)
        _, _, fl = J.check()
        kh = fl["Zenix/zenix"][0]
        bh = fl["Zenix/" + BUN][0]
        ext1 = lget(base, bh, 126)
        kblocks = [lget(base, kh, 77 - i) for i in range(lget(base, kh, 2))]

        def bit_free(img_, blk):
            k = blk - 2
            lset(img_, bm0, 1 + k // 32, lget(img_, bm0, 1 + k // 32) | (1 << (k % 32)), fix=0)
        cases = [
            ("a device that cannot flush", None, ["noflush"], "flush"),
            ("1024-byte blocks", None, ["1024", "2"], "512-byte"),
            ("4 reserved blocks", None, ["512", "4"], "reserved"),
            ("the bitmap not valid", lambda q: lset(q, root, 78, 0), [], "valid"),
            ("a bitmap extension block", lambda q: lset(q, root, 104, 7), [], "extension"),
            ("a damaged root checksum", lambda q: lset(q, root, 20, 1, fix=None), [], "root"),
            ("a damaged bitmap checksum", lambda q: lset(q, bm0, 5, 1, fix=None), [], "bitmap"),
            ("a file's block marked free in the bitmap", lambda q: bit_free(q, kblocks[3]), [], "free"),
            ("a block of two files", lambda q: lset(q, kh, 70, lget(q, bh, 77)), [], "twice"),
            ("a damaged file header checksum", lambda q: lset(q, kh, 81, 1, fix=None), [], "damaged"),
            ("a damaged extension block", lambda q: lset(q, ext1, 30, 1, fix=None), [], "damaged"),
            ("an extension block with another parent", lambda q: lset(q, ext1, 125, root), [], "damaged"),
            ("a data pointer outside the partition", lambda q: lset(q, kh, 70, nb + 5), [], "outside"),
            ("a data pointer to the root", lambda q: lset(q, kh, 70, root), [], "twice"),
            ("a data pointer to a bitmap block", lambda q: lset(q, kh, 70, bm0), [], "twice"),
            ("a data pointer to a header", lambda q: lset(q, kh, 70, bh), [], "twice"),
            ("a byte size that does not match the blocks", lambda q: lset(q, kh, 81, 100000), [], "count"),
            ("the first data block not the first pointer", lambda q: lset(q, kh, 4, kblocks[5]), [], "first"),
            ("the boot block's dostype not the partition's", lambda q: q.__setitem__(slice(0, 4), b"DOS\x07"), [], "dostype"),
            ("an entry of an unknown kind", lambda q: lset(q, kh, 127, 7), [], "unknown"),
            ("a header in the wrong directory (its parent)", lambda q: lset(q, kh, 125, root), [], "damaged"),
            ("a hash chain that goes round", lambda q: lset(q, hi, 124, lo), [], "twice"),
        ]
        for what, fn, extra, want in cases:
            q = bytearray(base)
            if fn:
                fn(q)
            p = os.path.join(d, "case.img")
            open(p, "wb").write(bytes(q))
            rc, o = run(core, "boot", p, dt, *extra)
            rc2, o2 = run(core, "bootcreate", p, dt, "x", os.path.join(d, "sig")) if not extra else (1, "refused")
            ok("%s: refused: %s" % (dt, what), rc != 0 and o.startswith("refused") and want in o and rc2 != 0 and
               open(p, "rb").read() == bytes(q), o)
        rc, o = run(core, "boot", img, "DOS0")
        ok("%s: OFS (DOS\\0) is refused" % dt, rc != 0 and "DOS" in o, o)
        # a leak (a block marked in use that nothing names) is not damage: counted, the walk goes on
        q = bytearray(base)
        free_blk = next(b for b in range(root + 30, nb) if lget(q, bm0, 1 + (b - 2) // 32) >> ((b - 2) % 32) & 1)
        k = free_blk - 2
        lset(q, bm0, 1 + k // 32, lget(q, bm0, 1 + k // 32) & ~(1 << (k % 32)), fix=0)
        p = os.path.join(d, "case.img")
        open(p, "wb").write(bytes(q))
        rc, o = run(core, "boot", p, dt)
        ok("%s: a leaked block is counted, not refused" % dt, rc == 0 and o.split()[2] == "1", o)
        rc, o = run(core, "bootcreate", p, dt, "another", os.path.join(d, "sig"))
        prob, leaks, fl = Judge(open(p, "rb").read(), intl).check()
        ok("%s: ... and given back by the next file's bitmap write" % dt, rc == 0 and not prob and not leaks and
           "Zenix/another" in fl and xdfscan_ok(p), (o, prob, leaks))
        # an entry in another name's hash chain: refused (zp_boot_find looks only in the name's own chain)
        q = bytearray(base)
        kb = ffs_hash("zenix", intl)
        other_h = next(x for x in range(72) if lget(q, zdir, 6 + x) == 0 and x != kb)
        x, prev = lget(q, zdir, 6 + kb), None
        while x != kh:
            prev, x = x, lget(q, x, 124)
        if prev:
            lset(q, prev, 124, lget(q, kh, 124))
        else:
            lset(q, zdir, 6 + kb, lget(q, kh, 124))
        lset(q, kh, 124, 0)
        lset(q, zdir, 6 + other_h, kh)
        p2 = os.path.join(d, "case2.img")
        open(p2, "wb").write(bytes(q))
        rc, o = run(core, "boot", p2, dt)
        ok("%s: refused: an entry in another name's hash chain" % dt, rc != 0 and "hash chain" in o, o)
        # a soft link and a hard link on the volume are walked (header only)
        rc, o = run(core, "bootfind", img, dt, "zenix")
        ok("%s: bootfind reads a file's blocks" % dt, rc == 0 and o.split()[1] == "30000", o)
        rc, o = run(core, "bootfind", img, dt, "nothere")
        ok("%s: a file that is not there" % dt, rc != 0 and o.startswith("absent"), o)
    # no Zenix directory; Zenix a file; a full volume
    p = os.path.join(d, "nodir.img")
    run(sys.executable, os.path.join(TOOLS, "mkffs.py"), p, "64K", "B", "%s=S/x" % os.path.join(d, "sig"))
    rc, o = run(core, "bootcreate", p, "DOS1", BUN, os.path.join(d, "sig"))
    ok("no Zenix directory: refused", rc != 0 and "no Zenix directory" in o, o)
    p = os.path.join(d, "zfile.img")
    run(sys.executable, os.path.join(TOOLS, "mkffs.py"), p, "64K", "B", "%s=Zenix" % os.path.join(d, "sig"))
    rc, o = run(core, "bootcreate", p, "DOS1", BUN, os.path.join(d, "sig"))
    ok("Zenix a file, not a directory: refused", rc != 0 and "no Zenix directory" in o, o)
    p = os.path.join(d, "full.img")
    run(sys.executable, os.path.join(TOOLS, "mkffs.py"), p, "64K", "B", "%s=Zenix/zenix" % os.path.join(d, "sig"))
    before = open(p, "rb").read()
    open(os.path.join(d, "big"), "wb").write(os.urandom(70000))
    rc, o = run(core, "bootcreate", p, "DOS1", BUN, os.path.join(d, "big"))
    ok("not enough space: refused, nothing written", rc != 0 and "-28" in o and open(p, "rb").read() == before, o)
    part_boot_keep(d, core)


def part_boot_keep(d, core):
    """zinstall's kept start-up partition (DESIGN D35 3b): a directory made, files in the root, a file replaced in place
    of its header, files deleted; each judged by the reader of the test's own and xdfscan; a cut before every write"""
    env = dict(os.environ, SOURCE_DATE_EPOCH="1761600000")
    for intl in (False, True):
        dt = "DOS3" if intl else "DOS1"
        src = {"S/Startup-Sequence": b"SYS:bootmenu\n", "S/BootMenu.conf": b"timeout 5\nZenix = run SYS:zenixboot\n",
               "zenixboot": os.urandom(40000), "Zenix/zenix": os.urandom(100000), "Zenix/state": b"zenixboot-state 1\nend\n",
               "Zenix/zenix.old": os.urandom(90000), "Zenix/zenix-update.zup": os.urandom(5000), "Work/keep": os.urandom(3000)}
        files = []
        for i, (path, data) in enumerate(src.items()):
            fp = os.path.join(d, "k%d" % i)
            open(fp, "wb").write(data)
            files.append("%s=%s" % (fp, path))
        img = os.path.join(d, "keep-%s.img" % dt)
        rc, msg = run(sys.executable, os.path.join(TOOLS, "mkffs.py"), img, "128M", "BOOT", *(["--intl"] if intl else []), *files, env=env)
        if rc:
            ok("keep %s: mkffs.py" % dt, False, msg)
            continue
        nzb, nk = os.urandom(53000), os.urandom(172000)
        open(os.path.join(d, "nzb"), "wb").write(nzb)
        open(os.path.join(d, "nk"), "wb").write(nk)
        before = open(img, "rb").read()
        rc1, o1 = run(core, "bootput", img, dt, "-", "zenixboot", os.path.join(d, "nzb"))
        rc2, o2 = run(core, "bootput", img, dt, "Zenix", "zenix", os.path.join(d, "nk"))
        outs = [run(core, "bootdel", img, dt, "Zenix", n) for n in ("state", "zenix.old", "zenix-update.zup")]
        new = open(img, "rb").read()
        prob, leaks, fl = Judge(new, intl).check()
        ok("keep %s: zenixboot (in the root) and Zenix/zenix replaced, three files deleted" % dt,
           rc1 == 0 and rc2 == 0 and all(r == 0 for r, _ in outs), (o1, o2, outs))
        ok("keep %s: the volume after it: the judge, no leak, xdfscan" % dt, not prob and not leaks and xdfscan_ok(img), (prob, leaks))
        ok("keep %s: the new files read back, the deleted are gone, the rest as it was" % dt,
           fl.get("zenixboot", (0, None))[1] == nzb and fl.get("Zenix/zenix", (0, None))[1] == nk and
           not any(("Zenix/" + n) in fl for n in ("state", "zenix.old", "zenix-update.zup")) and
           all(fl.get(p_, (0, None))[1] == c for p_, c in src.items() if p_ in ("S/Startup-Sequence", "S/BootMenu.conf", "Work/keep")))
        _, _, fb = Judge(before, intl).check()
        ok("keep %s: a replaced file keeps its header block (the one write that makes it the new one)" % dt,
           fb["zenixboot"][0] == fl["zenixboot"][0] and fb["Zenix/zenix"][0] == fl["Zenix/zenix"][0])
        rc, o = run(core, "bootdel", img, dt, "Zenix", "state")
        ok("keep %s: deleting a file that is not there: ENOENT, nothing written" % dt, rc != 0 and "-2:" in o and open(img, "rb").read() == new, o)
        rc, o = run(core, "bootmkdir", img, dt, "Zenix")
        ok("keep %s: a directory that is there: EEXIST" % dt, rc != 0 and "-17" in o, o)
        rc, o = run(core, "bootmkdir", img, dt, "zenixboot")
        ok("keep %s: a directory where a file is: refused, nothing written" % dt, rc != 0 and open(img, "rb").read() == new, o)
        # no Zenix folder yet: made, then the kernel created in it
        img2 = os.path.join(d, "nodir-%s.img" % dt)
        run(sys.executable, os.path.join(TOOLS, "mkffs.py"), img2, "2M", "BOOT", *(["--intl"] if intl else []), files[0], files[1], env=env)
        rc1, o1 = run(core, "bootmkdir", img2, dt, "Zenix")
        rc2, o2 = run(core, "bootput", img2, dt, "Zenix", "zenix", os.path.join(d, "nk"))
        rc3, o3 = run(core, "bootput", img2, dt, "-", "zenixboot", os.path.join(d, "nzb"))
        prob, leaks, fl = Judge(open(img2, "rb").read(), intl).check()
        ok("keep %s: Zenix/ made in a volume without one, the kernel in it, zenixboot in the root" % dt,
           rc1 == 0 and rc2 == 0 and rc3 == 0 and not prob and not leaks and fl.get("Zenix/zenix", (0, None))[1] == nk and
           fl.get("zenixboot", (0, None))[1] == nzb and xdfscan_ok(img2), (o1, o2, o3, prob, leaks))
        # a cut before every write: the old file or the new one, whole; a valid volume; the next run finishes, leaks given back
        for what, args in (("replace", ["bootput", dt, "Zenix", "zenix", os.path.join(d, "nk")]),
                           ("delete", ["bootdel", dt, "Zenix", "zenix.old"]), ("mkdir", ["bootmkdir", dt, "Fresh"])):
            bad, total = [], None
            for cut in range(1, 400):
                c = os.path.join(d, "kcut.img")
                open(c, "wb").write(before)
                rc, o = run(core, args[0], c, *args[1:], str(cut))
                if rc == 0:
                    total = cut - 1
                    break
                prob, leaks, fl = Judge(open(c, "rb").read(), intl).check()
                if what == "replace":
                    good = fl.get("Zenix/zenix", (0, None))[1] in (src["Zenix/zenix"], nk)
                elif what == "delete":
                    good = fl.get("Zenix/zenix.old", (0, None))[1] in (src["Zenix/zenix.old"], None)
                else:
                    good = True
                if rc != 3 or prob or not good:
                    bad.append((cut, o, prob[:2], good))
                    continue
                rc2, o2 = run(core, args[0], c, *args[1:])
                prob, leaks2, fl = Judge(open(c, "rb").read(), intl).check()
                done = (fl.get("Zenix/zenix", (0, None))[1] == nk if what == "replace" else
                        "Zenix/zenix.old" not in fl if what == "delete" else rc2 == 0 or "-17" in o2)
                if prob or not done or (rc2 == 0 and leaks2 and what != "delete"):
                    bad.append((cut, "again", o2, prob[:2], leaks2))
            ok("keep %s: %s: a cut before each of the %s writes leaves a valid volume with the old or the new file; the next "
               "run finishes" % (dt, what, total), total is not None and total >= (2 if what == "delete" else 3) and not bad, bad[:3])


# ---- the network part (inside a namespace) ----
def part_net(out, client):
    repo = os.path.join(out, "repo")
    if not os.path.exists(os.path.join(repo, "test", "latest")):
        ok("net: the repository from the repo part", False, "run the repo part first")
        return
    root = os.path.join(out, "www")
    shutil.rmtree(root, ignore_errors=True)
    os.makedirs(root)
    shutil.copytree(repo, os.path.join(root, "m1"))
    # an older mirror: the repository as it was after build 3 (repo2's first three adds)
    older = os.path.join(root, "old")
    shutil.copytree(repo, older)
    ser_now = latest(repo, "test")
    oldser = sorted(int(f[6:]) for f in os.listdir(os.path.join(older, "test"))
                    if f.startswith("index-") and not f.endswith(".sig"))[0]
    open(os.path.join(older, "test", "latest"), "w").write("zpkglatest 1 %d\n" % oldser)
    # a mirror whose list was changed on the way
    shutil.copytree(repo, os.path.join(root, "bad"))
    p = os.path.join(root, "bad", "test", "index-%d" % ser_now)
    dd = bytearray(open(p, "rb").read())
    dd[dd.index(b"expires ") + 8] ^= 1
    open(p, "wb").write(bytes(dd))
    big = os.path.join(root, "big.bin")
    blob = os.urandom(300 * 1024)
    open(big, "wb").write(blob)
    bigsha = hashlib.sha256(blob).hexdigest()
    small = os.path.join(root, "small.bin")
    open(small, "wb").write(b"0123456789" * 3)
    pf = os.path.join(out, "port")
    for f in (pf, pf + ".conns"):
        if os.path.exists(f):
            os.unlink(f)
    srv = subprocess.Popen([sys.executable, "-I", os.path.join(HERE, "http-test-server.py"), root, pf],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        for _ in range(100):
            if os.path.exists(pf):
                break
            time.sleep(0.05)
        port = int(open(pf).read())
        U = "http://127.0.0.1:%d" % port
        dl = os.path.join(out, "dl")
        shutil.rmtree(dl, ignore_errors=True)
        os.makedirs(dl)

        def get(path, *opts, name="f"):
            o = os.path.join(dl, name)
            rc, msg = run(client, "get", *opts, U + path, o)
            return rc, msg.strip(), o

        rc, msg, o = get("/big.bin", "--repeat", "3")
        ok("keep-alive: the same file three times over one connection", rc == 0 and "conns=1" in msg and
           msg.endswith(bigsha), msg)
        rc, msg, o = get("/chunked/big.bin")
        ok("chunked, random chunk sizes", rc == 0 and msg.endswith(bigsha), msg)
        rc, msg, o = get("/hugechunk")
        ok("a chunk size of 16 hex digits is refused", rc != 0 and "more than expected" in msg, msg)
        rc, msg, o = get("/endless", "--limit", "100000")
        ok("an endless body is cut off at the limit", rc != 0 and "more than expected" in msg, msg)
        rc, msg, o = get("/endless-chunked", "--limit", "100000")
        ok("endless chunks are cut off at the limit", rc != 0 and "more than expected" in msg, msg)
        rc, msg, o = get("/big.bin", "--limit", "1000")
        ok("a Content-Length over the limit is refused", rc != 0 and "more than expected" in msg, msg)
        rc, msg, o = get("/bighdr")
        ok("a header over 4 KB is refused", rc != 0, msg)
        rc, msg, o = get("/loop")
        ok("a redirect loop stops after 3", rc != 0 and "more than 3 redirects" in msg, msg)
        rc, msg, o = get("/redir/3/small.bin")
        ok("3 redirects are followed", rc == 0 and msg.startswith("ok 30 "), msg)
        rc, msg, o = get("/redir/4/small.bin")
        ok("4 redirects are not", rc != 0 and "more than 3" in msg, msg)
        rc, msg, o = get("/nothere")
        ok("404", rc != 0 and "not found" in msg, msg)
        rc, msg, o = get("/short/big.bin", name="short")
        ok("a body shorter than announced (then closed) is an error", rc != 0 and "ended before" in msg, msg)
        rc, msg, o = get("/long/small.bin", name="long")
        ok("a body longer than announced: exactly Content-Length bytes are taken", rc == 0 and msg.startswith("ok 30 ") and
           open(o, "rb").read() == b"0123456789" * 3, msg)
        rc, msg, o = get("/stall", "--idle-ms", "500")
        ok("a stalled server times out", rc != 0 and "stalled" in msg, msg)
        rc, msg, o = get("/drip/small.bin", "--file-ms", "1500")
        ok("a slow drip is stopped by the total time per file", rc != 0 and "total time" in msg, msg)
        # resume: a cut download, then the rest by Range
        rc, msg, o = get("/cut/big.bin", "--total", str(len(blob)), name="cut")
        ok("a cut connection leaves the .part", rc != 0 and os.path.getsize(o + ".part") == len(blob) // 2, msg)
        rc, msg, o = get("/cut/big.bin", "--total", str(len(blob)), name="cut")
        ok("... and the next run asks for the rest (206) and appends", rc == 0 and "resumed" in msg and msg.endswith(bigsha), msg)
        open(os.path.join(dl, "nr.part"), "wb").write(blob[:1000])
        rc, msg, o = get("/norange/big.bin", "--total", str(len(blob)), name="nr")
        ok("a server that ignores Range (200): the file again from the start", rc == 0 and "restarted" in msg and
           msg.endswith(bigsha), msg)
        open(os.path.join(dl, "br.part"), "wb").write(blob[:1000])
        rc, msg, o = get("/badrange/big.bin", "--total", str(len(blob)), name="br")
        ok("a wrong Content-Range is refused", rc != 0 and "Content-Range" in msg, msg)
        rc, msg, o = get("/tohttps/small.bin")
        ok("a redirect to https (this test client has no TLS) is not followed silently", rc != 0, msg)

        # -Sy and -Sw (4.3, 5.1)
        pub = subprocess.run(["openssl", "pkey", "-pubin", "-in", os.path.join(out, "sign-test", "zenix-test.pub"),
                              "-outform", "DER"], stdout=subprocess.PIPE, check=True).stdout[12:].hex()
        rpub = subprocess.run(["openssl", "pkey", "-pubin", "-in", os.path.join(out, "release.pub"), "-outform", "DER"],
                              stdout=subprocess.PIPE, check=True).stdout[12:].hex()
        st = os.path.join(out, "state")
        shutil.rmtree(st, ignore_errors=True)
        today = str(ser_now // 100)

        def sync(*mirrors, opts=(), names=(), cls="test", keys=None, state=st):
            a = ["sync", "--clock", today, "--clockfloor", "20261026"] + list(opts) + \
                [state, "test", cls, keys or pub] + [U + "/" + m for m in mirrors]
            if names:
                a += ["--"] + list(names)
            rc, msg = run(client, *a)
            return rc, msg.strip()

        rc, msg = sync("m1")
        ok("-Sy on a fresh machine: the list, its signature (zc_sig_verify, test key), stored",
           rc == 0 and msg == "new %d" % ser_now and os.path.exists(os.path.join(st, "sync", "test.index")) and
           os.path.getsize(os.path.join(st, "sync", "test.index.sig")) == 80, msg)
        rc, msg = sync("m1")
        ok("-Sy again: latest is the stored serial, the stored list is used", rc == 0 and msg == "same %d" % ser_now, msg)
        rc, msg = sync("old", "m1")
        ok("a mirror that is behind is passed over", rc == 0 and "mirror 1: this mirror is behind" in msg and
           "same %d" % ser_now in msg, msg)
        rc, msg = sync("old")
        ok("only a mirror that is behind: nothing usable", rc != 0 and "behind" in msg, msg)
        rc, msg = sync("m1", opts=("--clock", "20990101"))
        ok("the clock ahead: the stored list is refused at use as expired", rc != 0 and "expired" in msg, msg)
        rc, msg = sync("m1", opts=("--clock", "20990101", "--ignore-expiry"))
        ok("... --ignore-expiry goes on", rc == 0 and "same" in msg, msg)
        st2 = os.path.join(out, "state2")
        shutil.rmtree(st2, ignore_errors=True)
        rc, msg = sync("bad", "m1", state=st2)
        ok("a list changed on the way: its signature fails, the next mirror is used",
           rc == 0 and "mirror 1: the list's signature does not verify" in msg and "new %d" % ser_now in msg, msg)
        shutil.rmtree(st2)
        rc, msg = sync("m1", keys=rpub, state=st2)
        ok("a list signed by a key not among zpkg's is refused", rc != 0 and "does not verify" in msg, msg)
        shutil.rmtree(st2, ignore_errors=True)
        rc, msg = sync("m1", cls="release", state=st2)
        ok("a test-channel list taken by a release build (class) is refused", rc != 0 and "does not fit" in msg, msg)
        shutil.rmtree(st2, ignore_errors=True)
        rc, msg = sync("m1", opts=("--floor", "%d" % (ser_now + 100)), state=st2)
        ok("a fresh machine refuses a list older than its floor", rc != 0 and "older package list" in msg, msg)
        shutil.rmtree(st2, ignore_errors=True)
        rc, msg = sync("m1", opts=("--clock", str(int(today) - 3)), state=st2)
        ok("a clock behind the list's date by more than a day is said", rc == 0 and "the clock is behind" in msg, msg)
        # a replayed older list: the stored one is newer; the old mirror's list is refused by the serial even when
        # its latest were made to look new (a list with an old serial under a new latest)
        shutil.rmtree(st2, ignore_errors=True)
        rp = os.path.join(root, "replay")
        shutil.copytree(older, rp)
        open(os.path.join(rp, "test", "latest"), "w").write("zpkglatest 1 %d\n" % (ser_now + 1))
        shutil.copy(os.path.join(rp, "test", "index-%d" % oldser), os.path.join(rp, "test", "index-%d" % (ser_now + 1)))
        shutil.copy(os.path.join(rp, "test", "index-%d.sig" % oldser),
                    os.path.join(rp, "test", "index-%d.sig" % (ser_now + 1)))
        rc, msg = sync("replay")
        ok("a replayed older signed list under a new name is refused (its own serial is not latest's)",
           rc != 0 and "not latest's" in msg, msg)

        ix = index(repo, "test")
        awk = ix["pkgs"]["awk"]["file"]["name"]
        rc, msg = sync("m1", names=("awk", "man", "system"))
        ok("-Sw: package and system bundles fetched, size and SHA-256 against the list, the header checked, .sig beside",
           rc == 0 and "%s: ok" % awk in msg and "%s: ok" % ix["system"]["file"] in msg and
           os.path.getsize(os.path.join(st, "cache", awk + ".sig")) == 80, msg)
        rc, msg = sync("m1", names=("awk",))
        ok("a cached file is checked again and used", rc == 0 and "%s: cached" % awk in msg, msg)
        os.unlink(os.path.join(st, "cache", awk))
        rc, msg = sync("damaged/m1", "m1", names=("awk",))
        ok("a mirror serving a damaged file: refused by its SHA-256, the next mirror", rc == 0 and
           "size or SHA-256 is not the list's" in msg and "%s: fetched whole" % awk in msg, msg)
        os.unlink(os.path.join(st, "cache", awk))
        whole = open(os.path.join(repo, "pool", awk), "rb").read()
        open(os.path.join(st, "cache", awk + ".part"), "wb").write(whole[:100])
        rc, msg = sync("m1", names=("awk",))
        ok("a cut download resumes (Range) and is checked whole", rc == 0 and "fetched resumed" in msg, msg)
        os.unlink(os.path.join(st, "cache", awk))
        open(os.path.join(st, "cache", awk + ".part"), "wb").write(b"\x55" * 100)
        rc, msg = sync("m1", names=("awk",))
        ok("a wrong prefix: found at the end, deleted, fetched once from the start",
           rc == 0 and "after a resume" in msg and "fetched whole" in msg, msg)
        rc, msg = sync("m1", names=("nothere", "base"))
        ok("names the list does not have as files are refused (base comes only with the system)",
           rc != 0 and "nothere: not a package file" in msg and "base: not a package file" in msg, msg)
        # a file whose header is of another class than the key (a test build's bundle in a list a test key signed is
        # fine; make the list name a release-channel file: the release repo's awk, re-listed and re-signed here)
        lie = os.path.join(root, "lie")
        shutil.copytree(repo, lie)
        rel = os.path.join(out, "release-repo")
        rix = index(rel, "testing")
        rf = rix["pkgs"]["awk"]["file"]["name"]
        shutil.copy(os.path.join(rel, "pool", rf), os.path.join(lie, "pool", rf))
        import mkrepo
        lix = index(lie, "test")
        lix["pkgs"]["awk"] = dict(rix["pkgs"]["awk"])
        lix["serial"] += 1
        data = mkrepo.index_text(lix)
        lp = os.path.join(lie, "test", "index-%d" % lix["serial"])
        open(lp, "wb").write(data)
        subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "zsign.py"), "sign", "--key",
                        os.path.join(out, "sign-test", "zenix-test.key"), "--kind", "index", lp], stdout=subprocess.PIPE,
                       env=dict(os.environ, ZSIGN_TEST_DIR=os.path.join(out, "sign-test")))
        open(os.path.join(lie, "test", "latest"), "w").write("zpkglatest 1 %d\n" % lix["serial"])
        shutil.rmtree(st2, ignore_errors=True)
        rc, msg = sync("lie", names=("awk",), state=st2)
        ok("a downloaded bundle whose header channel is not of the key's class is refused",
           rc != 0 and "channel does not fit" in msg, msg)
        # a snapshot: the stable channel of the release repository, its expiry not checked
        shutil.copytree(rel, os.path.join(root, "rel"))
        st3 = os.path.join(out, "state3")
        shutil.rmtree(st3, ignore_errors=True)
        rc, msg = run(client, "sync", "--clock", "20990101", "--snapshot", "2026.11", st3, "stable", "release", rpub,
                      U + "/rel")
        ok("--snapshot: the class is checked, serial and expiry are not (said), stored apart",
           rc == 0 and "a snapshot" in msg and os.path.exists(os.path.join(st3, "sync", "snapshot-2026.11.index")), msg)
        rc, msg = run(client, "sync", "--clock", "20990101", "--snapshot", "2026.11", st3, "stable", "release", rpub,
                      U + "/rel")
        ok("--snapshot again: the stored snapshot's serial, taken", rc == 0 and "a snapshot" in msg, msg)
        rc, msg = run(client, "sync", "--snapshot", "../stable", st3, "stable", "release", rpub, U + "/rel")
        ok("--snapshot with a name that is a path is refused before any URL or path", rc == 2, msg)
        sp = os.path.join(st3, "sync", "snapshot-2026.11.index")
        keep = open(sp, "rb").read()
        shutil.copy(os.path.join(rel, "stable", "index-%d" % latest(rel, "stable")), sp)
        rc, msg = run(client, "sync", "--clock", "20990101", "--snapshot", "2026.11", st3, "stable", "release", rpub,
                      U + "/rel")
        ok("a stored snapshot file that is not the snapshot's is ignored, not a lock-out",
           rc == 0 and "ignored" in msg and open(sp, "rb").read() == keep, msg)
        # audit 2026-10-28 O1 (amendment 1): someone between the machine and the mirror answers --snapshot with an
        # older signed list, or another snapshot's; and a snapshot's list as the channel's
        sdir = os.path.join(root, "rel", "snapshots", "2026.11")
        oldest = min(int(f[6:]) for f in os.listdir(os.path.join(rel, "testing")) if re.match(r"^index-[0-9]+$", f))
        for f in os.listdir(sdir):
            os.unlink(os.path.join(sdir, f))
        shutil.copy(os.path.join(rel, "testing", "index-%d" % oldest), os.path.join(sdir, "index-%d" % oldest))
        shutil.copy(os.path.join(rel, "testing", "index-%d.sig" % oldest), os.path.join(sdir, "index-%d.sig" % oldest))
        open(os.path.join(sdir, "latest"), "w").write("zpkglatest 1 %d\n" % oldest)
        st4 = os.path.join(out, "state4")
        shutil.rmtree(st4, ignore_errors=True)
        rc, msg = run(client, "sync", "--clock", "20990101", "--snapshot", "2026.11", st4, "stable", "release", rpub,
                      U + "/rel")
        ok("--snapshot: an older signed channel list swapped in is refused (O1)",
           rc != 0 and "not the snapshot asked for" in msg and
           not os.path.exists(os.path.join(st4, "sync", "snapshot-2026.11.index")), msg)
        shutil.rmtree(sdir)
        shutil.copytree(os.path.join(rel, "snapshots", "2026.11"), os.path.join(root, "rel", "snapshots", "2026.10"))
        shutil.rmtree(st4, ignore_errors=True)
        rc, msg = run(client, "sync", "--clock", "20990101", "--snapshot", "2026.10", st4, "stable", "release", rpub,
                      U + "/rel")
        ok("--snapshot: another snapshot's signed list is refused", rc != 0 and "not the snapshot asked for" in msg, msg)
        sd = os.path.join(root, "rel", "stable")
        for f in os.listdir(os.path.join(rel, "snapshots", "2026.11")):
            shutil.copy(os.path.join(rel, "snapshots", "2026.11", f), os.path.join(sd, f))
        shutil.rmtree(st4, ignore_errors=True)
        rc, msg = run(client, "sync", "--clock", "20261101", st4, "stable", "release", rpub, U + "/rel")
        ok("a snapshot's signed list served as the channel's is refused",
           rc != 0 and "a snapshot's, not the channel's" in msg, msg)
        shutil.rmtree(st4, ignore_errors=True)
    finally:
        srv.kill()
        srv.wait()


def main(a):
    if len(a) == 3 and a[0] == "repo":
        part_repo(a[1], a[2])
    elif len(a) == 4 and a[0] == "differential":
        part_differential(a[1], a[2], int(a[3]))
    elif len(a) == 3 and a[0] == "boot":
        part_boot(a[1], a[2])
    elif len(a) == 3 and a[0] == "net":
        part_net(a[1], a[2])
    else:
        sys.exit(__doc__)
    sys.exit(min(fails, 100))


if __name__ == "__main__":
    main(sys.argv[1:])

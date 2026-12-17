#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Copies of the sites Zenith Web must show (docs/d82-browser.md section 14), fetched at a test's run into its own
folder and never kept in the repository (the partner's sites are the partner's code; Aminet's pages are Aminet's).

    browser-sites.py fetch DEST     the pages and their same-site files into DEST/HOST/PATH (a path ending in / is
                                    PATH/index.html; a query is left out of the name); DEST/ok when all came
    browser-sites.py files DEST     DEST/files/HOST/...: the same with root-absolute links ("/assets/x") made relative
                                    and .php pages named .html, for the PC's test (file:// pages)

Fetched (GET only: nothing is logged in to or sent): aminet.net's front page, a search and a readme, with the front
page's pictures; droppoint.se's login page with its scripts and style sheets; bytebandit.xyz/salary/ and
bytebandit.xyz/lastguide/ with theirs. A page that cannot be fetched is said on stderr; the exit status is 1 then (the
tests say SKIP for the sites: the PC may have no internet)."""
import os
import re
import sys
import urllib.parse
import urllib.request

UA = "Mozilla/5.0 (compatible; zenix-browser-test)"
PAGES = [
    "https://aminet.net/",
    "https://aminet.net/search?query=lha",
    "https://aminet.net/package/util/arc/lha",
    "https://droppoint.se/login.php",
    "https://bytebandit.xyz/salary/",
    "https://bytebandit.xyz/lastguide/",
]
ASSET = re.compile(r'''<(?:script|img|link)\b[^>]*?\b(?:src|href)\s*=\s*["']([^"'#]+)["'][^>]*>''', re.I)


def local(dest, url):
    u = urllib.parse.urlsplit(url)
    path = u.path if not u.path.endswith("/") else u.path + "index.html"
    return os.path.join(dest, u.hostname, path.lstrip("/"))


def get(url):
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.read()


def fetch(dest):
    ok, seen = True, set()
    for page in PAGES:
        try:
            body = get(page)
        except Exception as e:                  # noqa: BLE001 (any failure: said, the rest goes on)
            print("browser-sites: %s: %s" % (page, e), file=sys.stderr)
            ok = False
            continue
        os.makedirs(os.path.dirname(local(dest, page)), exist_ok=True)
        open(local(dest, page), "wb").write(body)
        host = urllib.parse.urlsplit(page).hostname
        for ref in ASSET.findall(body.decode("utf-8", "replace")):
            if ref.startswith("data:") or "<" in ref:
                continue
            a = urllib.parse.urljoin(page, ref)
            if urllib.parse.urlsplit(a).hostname != host or a in seen:
                continue
            tag = ref.lower()
            if host == "aminet.net" and not tag.endswith((".png", ".gif", ".css")):
                continue                        # (Aminet: its pictures and style only, not every link)
            if not re.search(r"\.(js|mjs|css|png|gif|jpg|svg|ico|webmanifest)(\?|$)", tag):
                continue
            seen.add(a)
            try:
                data = get(a)
            except Exception as e:              # noqa: BLE001
                print("browser-sites: %s: %s" % (a, e), file=sys.stderr)
                ok = False
                continue
            os.makedirs(os.path.dirname(local(dest, a)), exist_ok=True)
            open(local(dest, a), "wb").write(data)
    if ok:
        open(os.path.join(dest, "ok"), "w").write("ok\n")
    return ok


def files(dest):
    """the PC's copies: root-absolute links relative to the site's folder, .php pages as .html"""
    out = os.path.join(dest, "files")
    for root, _, names in os.walk(dest):
        if root.startswith(out) or root == dest:
            continue
        host = os.path.relpath(root, dest).split(os.sep)[0]
        for n in names:
            src = os.path.join(root, n)
            rel = os.path.relpath(src, os.path.join(dest, host))
            depth = rel.count(os.sep)
            up = "../" * depth if depth else "./"
            data = open(src, "rb").read()
            if n.endswith((".html", ".php", ".css")) or "." not in n:
                t = data.decode("utf-8", "replace")
                t = re.sub(r'''((?:src|href)\s*=\s*["'])/(?!/)''', lambda m: m.group(1) + up, t)
                t = re.sub(r'''(url\(\s*["']?)/(?!/)''', lambda m: m.group(1) + up, t)
                t = re.sub(r'''(href=["'][^"'?]*)\.php''', r"\1.html", t)
                data = t.encode()
            if n.endswith(".php") or ("." not in n):
                rel = rel[:-4] + ".html" if n.endswith(".php") else rel + ".html"
            dst = os.path.join(out, host, rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            open(dst, "wb").write(data)


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("fetch", "files"):
        sys.exit("usage: browser-sites.py fetch|files DEST")
    if sys.argv[1] == "fetch":
        sys.exit(0 if fetch(sys.argv[2]) else 1)
    files(sys.argv[2])

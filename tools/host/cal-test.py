#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""calsync's sync on the PC (DESIGN D80, docs/d80-calendar.md 12, tools/cal-host-test.sh's `sessions`): net/cal/sync.c
built into tools/host/cal-client.c, against tools/host/caldav-fake.py on a free port of 127.0.0.1 (plain HTTP).
Made-up names and passwords only.

    cal-test.py WORKDIR CLIENT
"""
import importlib.util
import os
import re
import shutil
import socket
import subprocess
import sys
import urllib.request

W, CLIENT = os.path.abspath(sys.argv[1]), sys.argv[2]
here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("fake", os.path.join(here, "caldav-fake.py"))
fake = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fake)
fails = 0


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


s = socket.socket()
s.bind(("127.0.0.1", 0))
PORT = s.getsockname()[1]
s.close()
SRV = os.path.join(W, "srv")
STORE = os.path.join(W, "store")
for d in (SRV, STORE):
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
srv = fake.serve("127.0.0.1", PORT, SRV)
ACC = os.path.join(W, "accounts")
open(ACC, "w").write("# test\npast 365\naccount cloud\n    url http://127.0.0.1:%d/\n    user alice\n    insecure yes\n"
                     "subscription holidays\n    url http://127.0.0.1:%d/feeds/holidays.ics\n    name Holidays\n" % (PORT, PORT))
LOG = os.path.join(SRV, "caldav.log")


def run(pw=fake.PASSWORD, names=(), only=None):
    env = dict(os.environ, CAL_V="1")
    if pw is not None:
        env["CAL_PW"] = pw
    if only:
        env["CAL_ONLY"] = only
    open(LOG, "a").write("--- run\n")
    p = subprocess.run([CLIENT, STORE, ACC] + list(names), env=env, capture_output=True, text=True, timeout=120)
    out = p.stdout + p.stderr
    open(os.path.join(W, "runs.log"), "a").write(out + "\n")
    return p.returncode, out


def requests_of_last_run():
    t = open(LOG).read().split("--- run\n")[-1]
    return [l for l in t.split("\n") if l]


def ctl(what):
    urllib.request.urlopen("http://127.0.0.1:%d/_ctl/%s" % (PORT, what)).read()


def f(*p):
    return os.path.join(STORE, *p)


def result(out, name):
    m = re.search(r"^result %s (-?\d+) in (\d+) out (\d+) gone (\d+) conflicts (\d+) failed (\d+) auth (\d+): (.*)$" % name, out, re.M)
    return tuple(int(x) for x in m.groups()[:7]) + (m.group(8),) if m else None


# 1. the first sync: the calendars found, the events fetched, the VTODO calendar left out
rc, out = run()
r = result(out, "cloud")
check(rc == 0 and r and r[0] == 0, "first sync: no error (%s)" % (r,))
check(os.path.isfile(f("cloud-personal", "dentist.ics")) and os.path.isfile(f("cloud-personal", "standup.ics")) and
      os.path.isfile(f("cloud-work", "review.ics")) and os.path.isfile(f("cloud-work", "trip.ics")),
      "the events of personal and work fetched")
check(not os.path.exists(f("cloud-personal", "old.ics")), "an event before the 365 days left out at the first sync")
check(not os.path.exists(f("cloud-chores")), "a calendar of tasks only (VTODO) is not made a folder")
check(open(f("cloud-personal", "displayname")).read() == "Personal" and open(f("cloud-work", "displayname")).read() == "Work & play"
      and open(f("cloud-work", "color")).read() == "#D53A3A", "display names (entities read) and colours")
st = open(f("cloud-personal", ".caldav")).read()
check("account cloud" in st and re.search(r"^token http://fake\.test/sync/1-\d+$", st, re.M) and
      re.search(r'^i /dav/calendars/alice/personal/dentist\.ics "[0-9a-f]{16}" dentist\.ics \d+ \d+$', st, re.M),
      "the state: account, sync-token, an item line")
check(open(f(".acct-cloud")).read().startswith("home http://127.0.0.1:%d/dav/calendars/alice/" % PORT),
      "the calendar home kept (found through /.well-known/caldav and the principal)")
req = requests_of_last_run()
check(any(l.startswith("PROPFIND /.well-known/caldav 301") for l in req) and any("calendar-multiget" in l for l in req),
      "discovery through the well-known address; the events by calendar-multiget")
h = result(out, "holidays")
check(h and h[0] == 0 and "Christmas Day" in open(f("holidays", "feed.ics")).read(), "the subscription fetched")

# 2. nothing changed: the home's tokens and ctags say so (one request for the account, a 304 for the subscription)
rc, out = run()
req = requests_of_last_run()
check(rc == 0 and len(req) == 2 and req[0] == "PROPFIND /dav/calendars/alice/ 207" and
      req[1].startswith('GET /feeds/holidays.ics 304 If-None-Match "f1"'),
      "no changes: one PROPFIND of the home and a 304 (%s)" % req)

# 3. changes here: a new event, a changed one, a deleted one
new = ("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nUID:new@zenix\r\nDTSTART:20261220T100000Z\r\n"
       "DTEND:20261220T110000Z\r\nSUMMARY:Made here\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n")
open(f("cloud-personal", "new@zenix.ics"), "w", newline="").write(new)
t = open(f("cloud-personal", "dentist.ics"), newline="").read().replace("SUMMARY:Dentist", "SUMMARY:Dentist, bring the card")
open(f("cloud-personal", "dentist.ics"), "w", newline="").write(t)
os.unlink(f("cloud-work", "trip.ics"))
rc, out = run(names=["cloud"])
req = requests_of_last_run()
r = result(out, "cloud")
check(rc == 0 and r[2] == 3, "three changes sent (%s)" % (r,))
check(any(l.startswith("PUT /dav/calendars/alice/personal/new@zenix.ics 201 If-None-Match *") for l in req),
      "a new event: PUT with If-None-Match: *")
check(any(re.match(r'PUT /dav/calendars/alice/personal/dentist\.ics 204 If-Match "[0-9a-f]{16}"', l) for l in req),
      "a changed event: PUT with If-Match")
check(any(re.match(r'DELETE /dav/calendars/alice/work/trip\.ics 204 If-Match "[0-9a-f]{16}"', l) for l in req),
      "a deleted event: DELETE with If-Match")
check(open(os.path.join(SRV, "cal", "personal", "dentist.ics"), newline="").read() == t and
      not os.path.exists(os.path.join(SRV, "cal", "work", "trip.ics")), "the server has them")
st = open(f("cloud-work", ".caldav")).read()
check(re.search(r"^i /dav/calendars/alice/work/review\.ics", st, re.M) and "trip.ics" not in st, "work's state follows")

# 4. a sync after our own changes fetches nothing it already has (ETags known); work's PUT had no ETag: fetched once
rc, out = run(names=["cloud"])
req = requests_of_last_run()
mg = [l for l in req if "calendar-multiget" in l]
check(rc == 0 and len(mg) <= 1, "our own changes are not fetched back (personal's ETags kept) (%s)" % req)

# 5. changes on the server: fetched by the sync-token (personal) and by the ctag and a full listing (work)
ctl("change")
ctl("add")
ctl("delete")
rc, out = run(names=["cloud"])
req = requests_of_last_run()
r = result(out, "cloud")
check(rc == 0 and "Dentist (moved)" in open(f("cloud-personal", "dentist.ics")).read() and
      "room 2" in open(f("cloud-work", "review.ics")).read() and os.path.isfile(f("cloud-personal", "party.ics")),
      "server changes fetched: a changed event in each calendar, a new one")
check(not os.path.exists(f("cloud-personal", "standup.ics")), "an event removed on the server is removed here")
check(any("sync-collection" in l and "/personal/" in l for l in req) and any("calendar-query" in l and "/work/" in l for l in req),
      "personal by its sync-token, work (no tokens) by a full listing")

# 6. a conflict: changed here and on the server: the server's kept, ours in .conflicts
t = open(f("cloud-personal", "party.ics"), newline="").read().replace("SUMMARY:Party", "SUMMARY:Party (ours)")
open(f("cloud-personal", "party.ics"), "w", newline="").write(t)
ctl("touch-party.ics")
rc, out = run(names=["cloud"])
r = result(out, "cloud")
check(r and r[4] == 1 and "Server: Party" in open(f("cloud-personal", "party.ics")).read() and
      "Party (ours)" in open(f("cloud-personal", ".conflicts", "party.ics")).read(), "a conflict: the server wins, ours kept")

# 7. a refused sync-token: a full listing, nothing lost or fetched twice
ctl("epoch")
before = sorted(os.listdir(f("cloud-personal")))
ctl("add")                              # (the party set again: changed on the server)
rc, out = run(names=["cloud"])
req = requests_of_last_run()
check(rc == 0 and any(re.match(r"REPORT /dav/calendars/alice/personal/ 403 sync-collection", l) for l in req) and
      any("calendar-query" in l and "/personal/" in l for l in req) and sorted(os.listdir(f("cloud-personal"))) == before and
      "SUMMARY:Party\r" in open(f("cloud-personal", "party.ics"), newline="").read(),
      "a refused sync-token: a full listing follows, the change fetched")
rc, out = run(names=["cloud"])
req = requests_of_last_run()
check(req == ["PROPFIND /dav/calendars/alice/ 207"], "after it the new token is kept (%s)" % req)

# 8. the subscription changes: fetched again (200 after the 304s)
ctl("feed")
rc, out = run(names=["holidays"])
check("New Year's Day" in open(f("holidays", "feed.ics")).read(), "a changed subscription fetched again")

# 9. a wrong password: said, nothing changed
rc, out = run(pw="wrong", names=["cloud"])
r = result(out, "cloud")
check(rc != 0 and r and r[6] == 1 and "refused" in r[7], "a wrong password: refused, said (%s)" % (r,))

# 10. only one calendar (the window's sync after an edit)
open(f("cloud-work", "w2.ics"), "w", newline="").write(new.replace("new@zenix", "w2@zenix"))
rc, out = run(names=["cloud"], only="cloud-work")
req = requests_of_last_run()
check(rc == 0 and any("PUT /dav/calendars/alice/work/w2.ics 201" in l for l in req) and
      not any("/personal/" in l for l in req), "one calendar only: work's new event sent, personal not touched")

# 11. the home gone (moved on the server): found again through the principal
open(f(".acct-cloud"), "w").write("home http://127.0.0.1:%d/dav/elsewhere/\n" % PORT)
rc, out = run(names=["cloud"])
check(rc == 0 and open(f(".acct-cloud")).read().startswith("home http://127.0.0.1:%d/dav/calendars/alice/" % PORT),
      "a stale calendar home: found again")

srv.shutdown()
print("cal-test: sessions %s" % ("passed" if not fails else "%d failed" % fails))
sys.exit(1 if fails else 0)

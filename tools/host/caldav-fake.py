#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A small CalDAV server for calsync's tests (DESIGN D80, docs/d80-calendar.md 12): tools/host/cal-test.py (plain
HTTP on the PC) and tools/calendar-test.sh (over TLS, reached from FS-UAE through slirp). Made-up names and passwords
only; nothing beyond 127.0.0.1.

It answers what calsync asks: /.well-known/caldav (a 301 to /dav/), the principal and the calendar home (on another
path), PROPFIND Depth 0/1, REPORT calendar-query (a time-range start), sync-collection (tokens per calendar; an "epoch"
that makes every old token invalid), calendar-multiget, GET/PUT/DELETE with ETags, If-Match and If-None-Match, Basic
authorisation; a subscription file with ETag and 304. Calendars: personal (sync-token), work (ctag only, no ETag on
PUT), chores (VTODO only: not a calendar of events). The events are placed around today (the PC's date, UTC, or CAL_TODAY=YYYY-MM-DD): the
dentist yesterday, a review the day after tomorrow, a trip in twelve days. They live in DIR/cal/NAME/*.ics (the checks
read them). With auto (tools/calendar-servers.py), the first event PUT into personal makes /_ctl/change and /_ctl/add
happen on their own (the FS-UAE test then syncs again and finds them).
Control paths without a password (the tests' own): /_ctl/change, /_ctl/delete, /_ctl/add, /_ctl/epoch, /_ctl/feed.
Every request is logged to DIR/caldav.log as "METHOD PATH STATUS [If-Match ...]".
"""
import base64
import datetime
import hashlib
import os
import re
import socketserver
import sys
import threading

USER, PASSWORD = "alice", "fake-cal-pass-1"
HOME = "/dav/calendars/alice/"
PRINCIPAL = "/dav/principals/alice/"

EV = ("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Fake//CalDAV//EN\r\nBEGIN:VEVENT\r\nUID:%(uid)s\r\n"
      "DTSTAMP:20261201T120000Z\r\nDTSTART:%(start)s\r\nDTEND:%(end)s\r\nSUMMARY:%(sum)s\r\n%(more)s"
      "END:VEVENT\r\nEND:VCALENDAR\r\n")


TODAY = (datetime.date.fromisoformat(os.environ["CAL_TODAY"]) if os.environ.get("CAL_TODAY") else  # (calendar-test.sh's day)
         datetime.datetime.now(datetime.timezone.utc).date())


def day(n, hh=None, mm=0):
    """today + n days as an iCalendar date (hh None) or a UTC time"""
    d = TODAY + datetime.timedelta(days=n)
    return d.strftime("%Y%m%d") if hh is None else d.strftime("%Y%m%d") + "T%02d%02d00Z" % (hh, mm)


def event(uid, start, end, summ, more=""):
    return EV % {"uid": uid, "start": start, "end": end, "sum": summ, "more": more}


class Cal:
    def __init__(self, root, name, display, color, comps="VEVENT", tokens=True, put_etag=True):
        self.name, self.display, self.color, self.comps = name, display, color, comps
        self.tokens, self.put_etag = tokens, put_etag
        self.dir = os.path.join(root, "cal", name)
        os.makedirs(self.dir, exist_ok=True)
        self.ver, self.epoch, self.log = 1, 1, []   # log: (ver, name, deleted)
        self.items = {}

    def path(self):
        return HOME + self.name + "/"

    def etag(self, name):
        return '"%s"' % hashlib.sha1(self.items[name].encode()).hexdigest()[:16]

    def set(self, name, text):
        self.items[name] = text
        self.ver += 1
        self.log.append((self.ver, name, False))
        open(os.path.join(self.dir, name), "w", newline="").write(text)

    def delete(self, name):
        if name in self.items:
            del self.items[name]
            self.ver += 1
            self.log.append((self.ver, name, True))
            os.unlink(os.path.join(self.dir, name))

    def token(self):
        return "http://fake.test/sync/%d-%d" % (self.epoch, self.ver)

    def ctag(self):
        return '"c%d"' % self.ver


class State:
    def __init__(self, root):
        self.root = root
        self.lock = threading.Lock()
        p = Cal(root, "personal", "Personal", "#3A7BD5FF")
        w = Cal(root, "work", "Work & play", "#D53A3AFF", tokens=False, put_etag=False)
        t = Cal(root, "chores", "Chores", "#20A020FF", comps="VTODO")
        self.cals = {c.name: c for c in (p, w, t)}
        self.auto, self.auto_done = False, False
        p.set("dentist.ics", event("dentist@fake", day(-1, 6), day(-1, 7), "Dentist"))
        p.set("standup.ics", event("standup@fake", day(-9, 8), day(-9, 8, 15), "Stand-up",
                                   "RRULE:FREQ=WEEKLY;BYDAY=MO,WE,FR\r\n"))
        p.set("old.ics", event("old@fake", day(-2600, 9), day(-2600, 10), "Long ago"))
        w.set("review.ics", event("review@fake", day(2, 13), day(2, 14), "Review, Q4"))
        w.set("trip.ics", "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nUID:trip@fake\r\nDTSTART;VALUE=DATE:%s\r\n"
              "DTEND;VALUE=DATE:%s\r\nSUMMARY:Trip\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n" % (day(12), day(15)))
        t.set("todo.ics", "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VTODO\r\nUID:todo@fake\r\nSUMMARY:Laundry\r\n"
              "END:VTODO\r\nEND:VCALENDAR\r\n")
        self.feed = ("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nUID:xmas@fake\r\nDTSTART;VALUE=DATE:%s\r\n"
                     "SUMMARY:Christmas Day\r\nRRULE:FREQ=YEARLY\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n" % day(3))
        self.feed_ver = 1


def ms(responses, token=None):
    out = ['<?xml version="1.0" encoding="utf-8"?>\n<d:multistatus xmlns:d="DAV:" '
           'xmlns:cal="urn:ietf:params:xml:ns:caldav" xmlns:cs="http://calendarserver.org/ns/" '
           'xmlns:x1="http://apple.com/ns/ical/">']
    out += responses
    if token:
        out.append("<d:sync-token>%s</d:sync-token>" % token)
    out.append("</d:multistatus>\n")
    return "".join(out)


def resp(href, props, missing=(), status=None):
    r = "<d:response><d:href>%s</d:href>" % href
    if status:
        return r + "<d:status>HTTP/1.1 %s</d:status></d:response>" % status
    if props:
        r += "<d:propstat><d:prop>%s</d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat>" % "".join(props)
    if missing:
        r += "<d:propstat><d:prop>%s</d:prop><d:status>HTTP/1.1 404 Not Found</d:status></d:propstat>" % "".join(missing)
    return r + "</d:response>"


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


class Handler(socketserver.StreamRequestHandler):
    def setup(self):
        if hasattr(self.request, "do_handshake"):     # (TLS: the handshake in this connection's thread, not accept's)
            self.request.settimeout(600)
            self.request.do_handshake()
        super().setup()

    def log_line(self, s):
        with open(os.path.join(self.server.st.root, "caldav.log"), "a") as f:
            f.write(s + "\n")

    def handle(self):
        while True:
            line = self.rfile.readline(8192)
            if not line:
                return
            line = line.decode("latin-1").rstrip("\r\n")
            if not line:
                continue
            parts = line.split(" ")
            if len(parts) != 3:
                return
            method, path, _ = parts
            hdr = {}
            while True:
                h = self.rfile.readline(8192).decode("latin-1").rstrip("\r\n")
                if not h:
                    break
                k, _, v = h.partition(":")
                hdr[k.strip().lower()] = v.strip()
            body = self.rfile.read(int(hdr.get("content-length", "0"))) if "content-length" in hdr else b""
            with self.server.st.lock:
                st, h2, out = self.answer(method, path, hdr, body.decode("utf-8", "replace"))
            extra = ""
            if "if-match" in hdr:
                extra += " If-Match " + hdr["if-match"]
            if "if-none-match" in hdr:
                extra += " If-None-Match " + hdr["if-none-match"]
            if method in ("REPORT",):
                m = re.search(r"<(?:\w+:)?(calendar-query|sync-collection|calendar-multiget)", body.decode("utf-8", "replace"))
                extra += " " + (m.group(1) if m else "?")
            self.log_line("%s %s %d%s" % (method, path, st, extra))
            data = out.encode() if isinstance(out, str) else out
            reason = {200: "OK", 201: "Created", 204: "No Content", 207: "Multi-Status", 301: "Moved", 304: "Not Modified",
                      401: "Unauthorized", 403: "Forbidden", 404: "Not Found", 412: "Precondition Failed"}.get(st, "X")
            head = "HTTP/1.1 %d %s\r\n" % (st, reason)
            for k, v in h2.items():
                head += "%s: %s\r\n" % (k, v)
            head += "Content-Length: %d\r\n\r\n" % len(data)
            self.wfile.write(head.encode() + data)
            self.wfile.flush()

    def answer(self, method, path, hdr, body):
        S = self.server.st
        if path.startswith("/_ctl/"):
            return self.control(path[6:])
        if path == "/feeds/holidays.ics":
            etag = '"f%d"' % S.feed_ver
            if hdr.get("if-none-match") == etag:
                return 304, {"ETag": etag}, ""
            return 200, {"ETag": etag, "Content-Type": "text/calendar"}, S.feed
        if path == "/.well-known/caldav":
            return 301, {"Location": "/dav/"}, ""
        auth = hdr.get("authorization", "")
        good = "Basic " + base64.b64encode(("%s:%s" % (USER, PASSWORD)).encode()).decode()
        if auth != good:
            return 401, {"WWW-Authenticate": 'Basic realm="fake"'}, ""
        depth = hdr.get("depth", "0")
        xml = {"Content-Type": "application/xml; charset=utf-8"}
        if method == "PROPFIND" and path in ("/dav/", PRINCIPAL):
            props = ["<d:current-user-principal><d:href>%s</d:href></d:current-user-principal>" % PRINCIPAL]
            if path == PRINCIPAL:
                props.append("<cal:calendar-home-set><d:href>%s</d:href></cal:calendar-home-set>" % HOME)
            return 207, xml, ms([resp(path, props, ["<cal:calendar-home-set/>"] if path != PRINCIPAL else [])])
        if method == "PROPFIND" and path == HOME:
            rs = [resp(HOME, ["<d:resourcetype><d:collection/></d:resourcetype>"])]
            if depth == "1":
                for c in S.cals.values():
                    p = ["<d:resourcetype><d:collection/><cal:calendar/></d:resourcetype>",
                         "<d:displayname>%s</d:displayname>" % esc(c.display),
                         "<x1:calendar-color>%s</x1:calendar-color>" % c.color,
                         '<cal:supported-calendar-component-set><cal:comp name="%s"/></cal:supported-calendar-component-set>' % c.comps,
                         "<d:current-user-privilege-set><d:privilege><d:read/></d:privilege><d:privilege><d:write/></d:privilege>"
                         "</d:current-user-privilege-set>",
                         "<cs:getctag>%s</cs:getctag>" % c.ctag()]
                    miss = []
                    if c.tokens:
                        p.append("<d:sync-token>%s</d:sync-token>" % c.token())
                    else:
                        miss.append("<d:sync-token/>")
                    rs.append(resp(c.path(), p, miss))
            return 207, xml, ms(rs)
        m = re.match(r"^%s([a-z]+)/(.*)$" % re.escape(HOME), path)
        if not m or m.group(1) not in S.cals:
            return 404, {}, ""
        c, name = S.cals[m.group(1)], m.group(2)
        if not name:
            if method == "PROPFIND":
                rs = [resp(c.path(), ["<d:resourcetype><d:collection/><cal:calendar/></d:resourcetype>"])]
                if depth == "1":
                    for n in sorted(c.items):
                        rs.append(resp(c.path() + n, ["<d:getetag>%s</d:getetag>" % esc(c.etag(n)),
                                                      "<d:resourcetype/>"]))
                return 207, xml, ms(rs)
            if method == "REPORT" and "sync-collection" in body:
                if not c.tokens:
                    return 403, xml, '<d:error xmlns:d="DAV:"><d:valid-sync-token/></d:error>'
                t = re.search(r"<(?:\w+:)?sync-token>([^<]*)<", body)
                mt = re.match(r"http://fake\.test/sync/(\d+)-(\d+)$", t.group(1) if t else "")
                if not mt or int(mt.group(1)) != c.epoch or int(mt.group(2)) > c.ver:
                    return 403, xml, '<d:error xmlns:d="DAV:"><d:valid-sync-token/></d:error>'
                since, last = int(mt.group(2)), {}
                for v, n, dele in c.log:
                    if v > since:
                        last[n] = dele
                rs = []
                for n, dele in sorted(last.items()):
                    if dele or n not in c.items:
                        rs.append(resp(c.path() + n, None, status="404 Not Found"))
                    else:
                        rs.append(resp(c.path() + n, ["<d:getetag>%s</d:getetag>" % esc(c.etag(n))]))
                return 207, xml, ms(rs, c.token())
            if method == "REPORT" and "calendar-query" in body:
                t = re.search(r'time-range start="(\d{8})', body)
                start = int(t.group(1)) if t else 0
                rs = []
                for n in sorted(c.items):
                    txt = c.items[n]
                    d = re.search(r"DTSTART[^:\r\n]*:(\d{8})", txt)
                    if "BEGIN:VEVENT" not in txt or not ("RRULE" in txt or (d and int(d.group(1)) >= start)):
                        continue
                    rs.append(resp(c.path() + n, ["<d:getetag>%s</d:getetag>" % esc(c.etag(n))]))
                return 207, xml, ms(rs)
            if method == "REPORT" and "calendar-multiget" in body:
                rs = []
                for h in re.findall(r"<(?:\w+:)?href>([^<]*)<", body):
                    h = h.replace("&amp;", "&")
                    n = h[len(c.path()):] if h.startswith(c.path()) else None
                    if n is None or n not in c.items:
                        rs.append(resp(h, None, status="404 Not Found"))
                        continue
                    rs.append(resp(h, ["<d:getetag>%s</d:getetag>" % esc(c.etag(n)),
                                       "<cal:calendar-data><![CDATA[%s]]></cal:calendar-data>" % c.items[n]]))
                return 207, xml, ms(rs)
            return 405, {}, ""
        if method == "GET":
            if name not in c.items:
                return 404, {}, ""
            return 200, {"ETag": c.etag(name), "Content-Type": "text/calendar"}, c.items[name]
        if method == "PUT":
            if c.comps != "VEVENT":
                return 403, {}, ""
            if hdr.get("if-none-match") == "*" and name in c.items:
                return 412, {}, ""
            if "if-match" in hdr and (name not in c.items or c.etag(name) != hdr["if-match"]):
                return 412, {}, ""
            new = name not in c.items
            c.set(name, body)
            h = {"ETag": c.etag(name)} if c.put_etag else {}
            if S.auto and not S.auto_done and c.name == "personal" and new:
                S.auto_done = True
                self.control("change")
                self.control("add")
            return (201 if new else 204), h, ""
        if method == "DELETE":
            if name not in c.items:
                return 404, {}, ""
            if "if-match" in hdr and c.etag(name) != hdr["if-match"]:
                return 412, {}, ""
            c.delete(name)
            return 204, {}, ""
        return 405, {}, ""

    def control(self, what):
        S = self.server.st
        p, w = S.cals["personal"], S.cals["work"]
        if what == "change":            # the dentist moves an hour, the review gets a new title
            p.set("dentist.ics", event("dentist@fake", day(-1, 7), day(-1, 8), "Dentist (moved)"))
            w.set("review.ics", event("review@fake", day(2, 13), day(2, 14), "Review, Q4 (room 2)"))
        elif what == "delete":
            p.delete("standup.ics")
        elif what == "add":
            p.set("party.ics", event("party@fake", day(2, 17), day(2, 22), "Party"))
        elif what == "epoch":           # every old token refused
            p.epoch += 1
        elif what == "feed":
            S.feed = S.feed.replace("END:VCALENDAR", "BEGIN:VEVENT\r\nUID:ny@fake\r\nDTSTART;VALUE=DATE:%s\r\n"
                                    "SUMMARY:New Year's Day\r\nEND:VEVENT\r\nEND:VCALENDAR" % day(4))
            S.feed_ver += 1
        elif what.startswith("touch-"):  # a server-side edit of one of personal's events (a conflict)
            n = what[6:]
            if n in p.items:
                p.set(n, p.items[n].replace("SUMMARY:", "SUMMARY:Server: ", 1))
        else:
            return 404, {}, ""
        return 200, {"Content-Type": "text/plain"}, "ok\n"


class Server(socketserver.ThreadingMixIn, socketserver.TCPServer):
    daemon_threads = True
    allow_reuse_address = True


def serve(host, port, root, ctx=None):
    st = State(root)
    srv = Server((host, port), Handler)
    srv.st = st
    if ctx is not None:
        srv.socket = ctx.wrap_socket(srv.socket, server_side=True, do_handshake_on_connect=False)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("usage: caldav-fake.py DIR PORT   (plain HTTP on 127.0.0.1, until killed)")
    s = serve("127.0.0.1", int(sys.argv[2]), sys.argv[1])
    threading.Event().wait()

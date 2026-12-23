#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# The render tests' web server (tools/render-host-test.sh, tools/render-test.sh): a folder served as python's
# http.server serves it, and /slow.bin: 1 MB of a known pattern sent as an attachment in 16 pieces over about 3 s,
# so a download is followed while Firefox is still writing it (DESIGN D124, docs/d124-remote-full.md section 4).
# usage: render-www.py PORT DIR
import http.server, sys, time, functools

def pattern(n):
    return bytes((i * 7 + (i >> 8)) & 255 for i in range(n))

class H(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        if self.path.startswith('/slow.bin'):
            body = pattern(1 << 20)
            self.send_response(200)
            self.send_header('Content-Type', 'application/octet-stream')
            self.send_header('Content-Disposition', 'attachment; filename="slow.bin"')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            for i in range(16):
                self.wfile.write(body[i * 65536:(i + 1) * 65536])
                self.wfile.flush()
                time.sleep(0.2)
            return
        return super().do_GET()

    def guess_type(self, path):
        if path.endswith('.bin'):
            return 'application/octet-stream'
        return super().guess_type(path)

port, root = int(sys.argv[1]), sys.argv[2]
http.server.ThreadingHTTPServer(('127.0.0.1', port), functools.partial(H, directory=root)).serve_forever()

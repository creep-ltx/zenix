/* SPDX-License-Identifier: GPL-2.0-only */
/* The modern-web test corpus's harness (docs/d90-modern-web.md): written in ES5 so that it runs wherever a page's own
 * checks may not parse. A page calls T.test(NAME, FN) for each check (FN returns true, or a promise of true), or
 * T.seq(NAME, FN) for a step that starts when the step before it has answered, or
 * T.syntax(NAME, SOURCE) for syntax (the source compiled with new Function and run: a parse error fails that check
 * only), then T.end(). When every check has answered (or 4 s after T.end), the title becomes
 *   "PASS name P/N" or "FAIL name P/N: first failing; second ..."
 * (?trace in the address: each check's name in the title while it runs, for a slow machine's -v log)
 * and the same in <pre id="result">, one failing check a line, and the page's background green (#30c030; the <html>
 * element's data-ok or ?ok=RRGGBB in the address: that colour, so that a test waiting for it is not answered by the
 * page before's green) or red. tools/browser-host-test.sh counts a page's checks as
 * the T.test(, T.seq( and T.syntax( calls in its file, so a page whose script dies scores 0 of them. */
(function () {
    var name = document.documentElement.getAttribute('data-test') || 'test';
    var n = 0, pass = 0, fails = [], pending = 0, ended = false, written = false, chain = Promise.resolve(), nseq = 0;
    /* the time limits stretched by ?slow=N in the page's address (a slow machine: the FS-UAE 68020) */
    var slow = /[?&]slow=(\d+)/.exec(location.search), k = slow ? +slow[1] : 1, trace = /[?&]trace/.test(location.search);
    var okc = /[?&]ok=([0-9a-fA-F]{6})/.exec(location.search),
        okbg = okc ? '#' + okc[1] : document.documentElement.getAttribute('data-ok') || '#30c030';
    function result() {
        if (written) return;
        written = true;
        var head = (fails.length ? 'FAIL ' : 'PASS ') + name + ' ' + pass + '/' + n;
        document.title = head + (fails.length ? ': ' + fails.join('; ') : '');
        var pre = document.getElementById('result');
        if (!pre) {
            pre = document.createElement('pre');
            pre.id = 'result';
            document.body.appendChild(pre);
        }
        pre.textContent = head + (fails.length ? '\n' + fails.join('\n') : '');
        /* (the page's colour says it too: green all passed, red not; tools/browser-test.sh waits for it) */
        try { document.body.style.background = fails.length ? '#e03030' : okbg; } catch (e) {}
    }
    function record(what, ok, why) {
        if (written) return;
        n++;
        if (ok) pass++;
        else fails.push(what + (why ? ' (' + why + ')' : ''));
        if (ended && !pending && !running) result();
    }
    function why(e) {
        var s = e && e.name ? e.name + ': ' + e.message : String(e);
        return s.length > 60 ? s.slice(0, 60) : s;
    }
    /* the checks run one a task (setTimeout 0 between them): a slow machine's script time limit (10 s a run in
     * zenith-web-js) meets one check, not the page */
    var queue = [], running = false;
    function next() {
        if (!queue.length) { running = false; if (ended && !pending) result(); return; }
        running = true;
        var job = queue.shift();
        if (trace) document.title = name + ' running ' + job.what;     /* (?trace: each check in the title, -v) */
        job();
        setTimeout(next, 0);
    }
    function later(job) {
        queue.push(job);
        if (!running) { running = true; setTimeout(next, 0); }
    }
    var T = {
        test: function (what, fn) {
            pending++;
            var job = function () { pending--; T.now(what, fn); };
            job.what = what;
            later(job);
        },
        now: function (what, fn) {
            var v;
            try {
                v = fn();
            } catch (e) {
                record(what, false, why(e));
                return;
            }
            if (v && typeof v.then === 'function') {
                pending++;
                var settled = false;
                var settle = function (ok, w) {
                    if (settled) return;
                    settled = true;
                    pending--;
                    record(what, ok, w);
                };
                v.then(function (x) { settle(x === true, x === true ? '' : 'got ' + String(x).slice(0, 40)); },
                       function (e) { settle(false, why(e)); });
                setTimeout(function () { settle(false, 'timeout'); }, 3500 * k);
            } else {
                record(what, v === true, v === true ? '' : 'got ' + String(v).slice(0, 40));
            }
        },
        /* a check that starts when the one before it (T.seq) has answered: steps of one story */
        seq: function (what, fn) {
            var settled = false;
            pending++;
            nseq++;
            var settle = function (ok, w) {
                if (settled) return;
                settled = true;
                pending--;
                record(what, ok, w);
            };
            var p = chain.then(function () {
                setTimeout(function () { settle(false, 'timeout'); }, 3500 * k);
                return fn();
            });
            chain = p.then(function () {}, function () {});
            p.then(function (x) { settle(x === true, x === true ? '' : 'got ' + String(x).slice(0, 40)); },
                   function (e) { settle(false, why(e)); });
        },
        syntax: function (what, src) {
            T.test(what, function () { return new Function(src)(); });
        },
        /* a promise kept after ms (timers) */
        sleep: function (ms) {
            return new Promise(function (r) { setTimeout(r, ms); });
        },
        end: function () {
            ended = true;
            if (!pending && !running) result();
            var guard = function () {   /* (counted from when the last queued check started) */
                if (written) return;
                if (queue.length || running) { setTimeout(guard, 1000); return; }
                setTimeout(function () {
                    if (!written) { fails.push(pending + ' check(s) never answered'); result(); }
                }, (4000 + 3500 * nseq) * k);
            };
            setTimeout(guard, 1000);
        }
    };
    window.T = T;
    window.onerror = function (msg) {
        if (!written) fails.push('uncaught: ' + String(msg).slice(0, 60));
    };
})();

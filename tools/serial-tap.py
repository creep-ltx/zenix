#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Create a PTY, symlink its slave end at argv[1] for FS-UAE's serial_port,
and append everything received on the master end to the log file argv[2].

Optional argv[3]: a keystroke script driven while logging. Lines:
    sleep <seconds>
    send <text>        (\\r \\n \\t escapes recognized)
    wait <regex> [timeout]
                       wait until the serial output received since the last
                       `send` (or since the start) matches the Python regular
                       expression (carriage returns, ESC[K and the colour
                       codes ESC[...m removed first). After a `send` that
                       ends a line (its text holds \r or \n), only the output
                       after the echo of that line counts: from the first
                       line feed that arrives after the tap typed the last
                       \r or \n of the text. The shell's line editor redraws
                       the prompt with each key, so the echo holds the prompt
                       and the typed text, and a wait for either would match
                       at once (audit 2026-10-26 F1). After a `send` without
                       a line end (a key, a half-typed line) the echo counts.
                       The last word is the timeout in seconds if it is a
                       number (default 60). A timeout is a failure (audit
                       2026-10-26 F7): the script goes on, the tap prints
                       "FAIL: serial-tap: wait timed out after N s: <regex>"
                       on its output and, with ZENIX_TIMEOUTS=FILE set (make
                       check sets it for every job), adds that line to FILE;
                       tools/run-test.sh then exits 3 and make check fails the
                       test. The run ending (the tap stopped) while a wait is
                       still waiting is the same failure ("the run ended
                       during a wait"). With ZENIX_TAP_TRACE=FILE set, each
                       wait that matched writes how long it took to FILE.
    waitopt <regex> [timeout]
                       as `wait`, but the text may never come: a test where
                       it not coming is a correct result (a machine that
                       refuses to start, a login that runs out of memory).
                       A timeout says "serial-tap: optional wait timed out
                       (allowed): <regex>" and is no failure; the test itself
                       checks what happened instead.
    waitecho <regex> [timeout]
                       as `wait`, but the echo of the line counts too (the
                       old rule): for a test that checks what was echoed.
    burst <text>       as `send`, but every byte at once, as a script or a noisy line sends them
    stop               end the emulator now, as a power cut would (tools/run-test.sh
                       kills FS-UAE when the tap leaves <serial port>.stop); also
                       to end a run as soon as its script is done
    shot <name>        (under tools/shot.py) take a screenshot now: shot.py saves
                       it as <prefix>-<name>.png; the script goes on when it
                       is saved (at most 30 s). Without shot.py: nothing.

After every boot the tap sends one harmless byte pair, 0x1D 0x1E (the kernel's
test hook with a byte that is no command), half a second after the kernel's
"clock: ... tick latch" line (at a line start), when its receive interrupt is
on. The second byte is one every reader ignores if it arrives alone (the tty's
cooked mode and the shell's line editor drop control bytes they do not know):
if two arrive while the receive interrupt cannot run, Paula keeps only the newer,
and a lost 0x1D left the old pair's '.' in front of the script's first command
(".ps", ".sh": two fast-mode runs, 2026-12-20; the most likely cause, not caught). The kernel's serial copy
of the console waits for the port only once it has received something since
boot (else it drops what does not fit, to keep the screen fast); this makes
the log complete even before the script types anything.

The tap holds its own slave fd open so the master never enters the EIO
"no slave" state between emulator sessions."""
import os
import pty
import re
import select
import signal
import sys
import termios
import threading
import time
import tty

link, log = sys.argv[1], sys.argv[2]
script = sys.argv[3] if len(sys.argv) > 3 else None
master, slave = pty.openpty()
tty.setraw(slave, termios.TCSANOW)      # no echo/canonical processing
os.open(os.ttyname(slave), os.O_RDONLY | os.O_NOCTTY)  # keepalive slave fd
try:
    os.unlink(link)
except FileNotFoundError:
    pass
os.symlink(os.ttyname(slave), link)
print(f"serial tap: {link} -> {os.ttyname(slave)}, logging to {log}", flush=True)


received = bytearray()          # everything logged, for `wait`
mark = 0                        # where the output since the last `send` starts
eol_at = None                   # the last `send` ended a line: where the output was when its last \r/\n was typed
cond = threading.Condition()


SGR = re.compile(rb"\x1b\[[0-9;:]*[mK]")   # colour codes and erase-to-end-of-line: not part of the text waited for
KSTACK_LINE = re.compile(rb"kernel stack: pid \d+ \([^)\n]*\) used about \d+ of \d+ bytes: over three quarters")
kstack_said = False


def wait_start(echo):
    """Where the output a `wait` searches starts (cond held): None while the echo of the typed line has not ended."""
    if echo or eol_at is None:
        return mark
    lf = received.find(b"\n", eol_at)
    return None if lf < 0 else lf + 1


# A typed character every 20 ms, as a person types. In fast mode (ZENIX_FAST=1, FS-UAE's warp mode, tools/fsuae_conf.py)
# the emulated time runs about 6-13 times ahead of the PC's, so the tap types every 2 ms: about as fast as at stock speed
# in the Amiga's own time (a line typed ahead while a command runs, a program that must outlive the typing of a line).
CHAR_S = 0.002 if os.environ.get("ZENIX_FAST", "") not in ("", "0") else 0.02

TRACE = os.environ.get("ZENIX_TAP_TRACE")      # a file: each wait's time and where its search started go there


TIMEOUTS = os.environ.get("ZENIX_TIMEOUTS")   # a file: every unexpected timeout is added there (make check reads it)
pending = None                  # the wait the script is in: (regex, optional), for a run that ends during it


def fail_wait(text):
    line = f"FAIL: serial-tap: {text}"
    print(line, flush=True)
    if TIMEOUTS:
        with open(TIMEOUTS, "a") as f:
            f.write(line + "\n")


def wait_for(pattern, timeout, echo=False, optional=False):
    global pending
    try:
        rx = re.compile(pattern.encode("latin1"))
    except re.error as e:               # (said: the script ended there without a word, and its test ran out its time)
        fail_wait(f"not a regular expression ({e}): {pattern}")
        return False
    t0 = time.time()
    end = t0 + timeout
    pending = (pattern, optional)
    try:
        return wait_loop(rx, pattern, t0, end, timeout, echo, optional)
    finally:
        pending = None


# Each search covers only what is new, plus WINDOW bytes before it from a line start (no test waits for a match
# longer than that). Searching everything since the wait began on every read, and copying the whole log for the
# greeting's search, cost time that grows with the log: on a trace build's megabytes the reader fell behind and the
# lines FS-UAE wrote to the full pty were lost (zine round 11, measured: tools/tap-test.sh's last case).
WINDOW = 256 << 10


def wait_loop(rx, pattern, t0, end, timeout, echo, optional):
    done = None                 # where the log ended at the last search (it starts once and stays)
    with cond:
        while True:
            start = wait_start(echo)
            frm = start
            if start is not None and done is not None and done - WINDOW > start:
                lf = received.rfind(b"\n", start, done - WINDOW)
                frm = start if lf < 0 else lf + 1
            text = b"" if start is None else SGR.sub(b"", bytes(received[frm:]).replace(b"\r", b""))
            done = None if start is None else len(received)
            if start is not None and rx.search(text):
                if TRACE:
                    with open(TRACE, "a") as f:
                        f.write(f"wait {pattern!r}: matched after {time.time() - t0:.1f} s, searching from byte {start}\n")
                return True
            left = end - time.time()
            if left <= 0:
                if optional:
                    print(f"serial-tap: optional wait timed out (allowed): {pattern}", flush=True)
                else:
                    fail_wait(f"wait timed out after {timeout:g} s: {pattern}")
                return False
            cond.wait(min(left, 0.5))


TICK_LINE = re.compile(rb"(?:^|\n)clock: [^\n]*tick latch")
send_lock = threading.Lock()    # a `send` line and the greeting never interleave (0x1D takes the next byte)


def greet():
    """0x1D 0x1E after each boot's "tick latch" line: the kernel then knows someone listens (kernel/serial.c)."""
    seen = scan = 0
    while True:
        with cond:
            while True:
                # at a line start: the previous boot's lines, replayed early in the next boot (before its receive
                # interrupt is on), hold the same text after "> ". Only the new part (and 256 bytes before it) is
                # searched, in place (WINDOW above)
                m = TICK_LINE.search(received, max(seen, scan - 256))
                if m:
                    seen = scan = m.end()
                    break
                scan = len(received)
                cond.wait(1)
        time.sleep(0.5)
        with send_lock:
            os.write(master, b"\x1d\x1e")


SHOT_REQ = os.environ.get("ZENIX_SHOT_REQ")     # set by shot.py: screenshot requests go there, one name a line


def shot(name):
    if not SHOT_REQ:
        return
    with open(SHOT_REQ, "a") as f:
        f.write(name + "\n")
    end = time.time() + 30
    while not os.path.exists(f"{SHOT_REQ}.{name}") and time.time() < end:
        time.sleep(0.2)


def run_script(path):
    global mark, eol_at
    for line in open(path):
        line = line.rstrip("\n")
        if line.strip() == "stop":
            open(link + ".stop", "w").close()
            return
        if line.startswith("shot "):
            shot(line[5:].strip())
        elif line.startswith("sleep "):
            time.sleep(float(line[6:]))
        elif line.startswith(("wait ", "waitecho ", "waitopt ")):
            cmd, arg = line.split(" ", 1)
            words = arg.rsplit(" ", 1)
            if len(words) == 2 and re.fullmatch(r"[0-9]+(\.[0-9]*)?", words[1]):
                arg, secs = words[0], float(words[1])
            else:
                secs = 60.0
            wait_for(arg, secs, cmd == "waitecho", cmd == "waitopt")
        elif line.startswith(("send ", "burst ")):
            burst = line[0] == "b"
            text = line.split(" ", 1)[1].encode().decode("unicode_escape").encode("latin1")
            last_eol = max(text.rfind(b"\r"), text.rfind(b"\n"))
            with cond:
                mark = len(received)
                eol_at = None
            with send_lock:
                if burst:
                    if last_eol >= 0:
                        with cond:
                            eol_at = len(received)
                    os.write(master, text)
                    text = b""
                for i, ch in enumerate(text):       # trickle like a human types
                    if i == last_eol:
                        with cond:
                            eol_at = len(received)   # its echo's line feed comes after this
                    os.write(master, bytes([ch]))
                    time.sleep(CHAR_S)
    if SHOT_REQ:
        with open(SHOT_REQ, "a") as f:
            f.write("END\n")                # the script is done: shot.py may end the run


def drop_link():
    """The serial port's link goes with the tap (no /tmp leftovers), unless a newer tap has put its own there."""
    try:
        if os.readlink(link) == os.ttyname(slave):
            os.unlink(link)
    except OSError:
        pass


def on_term(signum, frame):
    """Stopped (the run is over): a wait still waiting never saw its text, which is the same failure as a timeout."""
    p = pending
    if p is not None:
        if p[1]:
            print(f"serial-tap: the run ended during an optional wait (allowed): {p[0]}", flush=True)
        else:
            fail_wait(f"the run ended during a wait: {p[0]}")
    drop_link()
    os._exit(0)


for sig in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
    signal.signal(sig, on_term)
threading.Thread(target=greet, daemon=True).start()
if script:
    threading.Thread(target=run_script, args=(script,), daemon=True).start()

with open(log, "wb", 0) as f:
    while True:
        r, _, _ = select.select([master], [], [], 1)
        if master in r:
            try:
                data = os.read(master, 4096)
            except OSError:
                continue
            if not data:
                continue
            f.write(data)
            with cond:
                received.extend(data)
                cond.notify_all()
            # audit 2026-12-24 K-07: the kernel says when a process used over three quarters of its 4 KB kernel stack
            # (kernel/proc.c kstack_used); in any test that is a failure, whatever the test checks
            if not kstack_said:
                m = KSTACK_LINE.search(received, max(0, len(received) - len(data) - 200))
                if m:
                    kstack_said = True
                    fail_wait("the kernel's stack budget: " + m.group(0).decode("latin1"))

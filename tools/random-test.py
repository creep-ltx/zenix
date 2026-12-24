#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The random devices' first boot (DESIGN D19 9.3), parts f and m of tools/random-test.sh: boot a fresh image in FS-UAE inside
the headless cage rig (as kbd-test.py), run the serial script given, and when the Amiga prints "type-now" press keys on
the emulated keyboard with wtype (spaces, then Return): a fresh image's pool is seeded only by somebody at the machine
(key presses and releases, 1 bit each; the mouse), so /dev/random must wait until then.

With "mouse" (D126) no key is pressed. At "type-now" the emulated mouse (the config's joystick_port_0 = mouse) is moved a few
counts to and fro for 150 s, longer than the pool needs at the most the mouse can earn (2 bits a second): that must
earn nothing. At "move-now" it is moved as a hand moves it, reaches of random length and time, until "got-random".

usage: random-test.py config.fs-uae serial-link script.txt log seconds [mouse]"""
import math
import os
import random
import re
import socket
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fsuae_conf  # noqa: E402
Cage = fsuae_conf.load_cage()



class Pointer:
    """A mouse for the private session: the wlroots protocol virtual-pointer-unstable-v1 spoken on its socket."""
    def __init__(self, env):
        self.s = socket.socket(socket.AF_UNIX)
        self.s.connect(os.path.join(env["XDG_RUNTIME_DIR"], env["WAYLAND_DISPLAY"]))
        self.send(1, 1, struct.pack("=I", 2))                           # wl_display.get_registry
        self.send(1, 0, struct.pack("=I", 3))                           # wl_display.sync: its answer ends the globals
        buf, name = b"", None
        while True:
            buf += self.s.recv(65536)
            done = False
            while len(buf) >= 8 and len(buf) >= struct.unpack_from("=I", buf, 4)[0] >> 16:
                obj, w = struct.unpack_from("=II", buf)
                body, buf = buf[8:w >> 16], buf[w >> 16:]
                if obj == 2 and not w & 0xFFFF:
                    num, n = struct.unpack_from("=II", body)
                    if body[8:8 + n - 1] == b"zwlr_virtual_pointer_manager_v1":
                        name = num
                done |= obj == 3
            if done:
                break
        if name is None:
            raise RuntimeError("the session has no virtual pointer")
        i = b"zwlr_virtual_pointer_manager_v1\0"
        self.send(2, 0, struct.pack("=II", name, len(i)) + i + struct.pack("=II", 1, 4))    # wl_registry.bind
        self.send(4, 0, struct.pack("=II", 0, 5))                       # create_virtual_pointer

    def send(self, obj, op, body):
        self.s.sendall(struct.pack("=II", obj, (8 + len(body)) << 16 | op) + body)

    def move(self, dx, dy):
        self.send(5, 0, struct.pack("=Iii", int(time.time() * 1000) & 0xFFFFFFFF, round(dx * 256), round(dy * 256)))
        self.send(5, 4, b"")

    def click(self):
        for st in (1, 0):
            self.send(5, 2, struct.pack("=III", int(time.time() * 1000) & 0xFFFFFFFF, 0x110, st))
            self.send(5, 4, b"")
            time.sleep(0.1)


mouse = sys.argv[6:] == ["mouse"]
conf, link, script, log, secs = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5])
here = os.path.dirname(os.path.abspath(__file__))
slot = fsuae_conf.emulator_slot()
tap = subprocess.Popen([sys.executable, os.path.join(here, "serial-tap.py"), link, log, script],
                       stdout=open(log + ".tap", "w"), stderr=subprocess.STDOUT)
time.sleep(1)
t0 = time.time()
stop = link + ".stop"
try:
    # the mouse needs SDL's relative movement: the session's own Xwayland has it, its Wayland side does not (cage has no
    # pointer constraints). DISPLAY empty: cage sets its own, and without one FS-UAE must fail, never open on the desktop
    with Cage(["fs-uae", conf], env={"SDL_VIDEODRIVER": "x11", "SDL_VIDEO_DRIVER": "x11", "DISPLAY": "",
                                     "SDL_MOUSE_RELATIVE_MODE_WARP": "1"} if mouse else None) as cage:
        env = cage._env()

        def seen(rx):
            try:
                return re.search(rx, open(log, "rb").read().decode("latin-1").replace("\r", ""), re.M)
            except OSError:
                return None
        while time.time() - t0 < secs and not seen(r"^type-now"):
            time.sleep(0.5)
        if mouse:
            p = Pointer(env)
            p.click()                                                    # FS-UAE takes the mouse at a click in it
            for i in range(150 * 50):
                p.move(4 if i & 1 else -4, 0)
                time.sleep(0.02)
            while time.time() - t0 < secs and not seen(r"^move-now"):
                time.sleep(0.5)
            t1 = time.time()
            while time.time() - t0 < secs and not seen(r"got-random"):
                lx, ly, n = random.gauss(0, 200), random.gauss(0, 200), random.randint(25, 85)
                o = 0
                for i in range(1, n + 1):
                    u = i / n
                    s = u ** 3 * (10 - 15 * u + 6 * u * u)
                    p.move(lx * (s - o), ly * (s - o))
                    o = s
                    time.sleep(0.01)
            print("moved for %d s" % math.ceil(time.time() - t1))
        else:
            subprocess.run(["wtype", "-k", "x"], env=env, check=False)  # warm-up: the first key is lost
            time.sleep(0.5)
            subprocess.run(["wtype", "-k", "BackSpace"], env=env, check=False)
            for _ in range(4):                                           # 4 x 60 spaces: 480 events, 480 bits
                subprocess.run(["wtype", "-d", "40", " " * 60], env=env, check=False)
                time.sleep(0.3)
            subprocess.run(["wtype", "-k", "Return"], env=env, check=False)
        while time.time() - t0 < secs and not os.path.exists(stop) and tap.poll() is None:
            time.sleep(0.5)
finally:
    tap.terminate()
    tap.wait()
    slot.close()
    if os.path.exists(stop):
        os.unlink(stop)

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Text art for zenith-term's test (DESIGN D70 stage 11, docs/d70-zenith.md 27), made here from shapes and numbers:
nobody else's art. tools/zterm-test.sh shows them and compares the card's pixels with the cells written here.

  mkansi.py DIR    art.ans    an 80 x 25 board screen as telnet's PC mode gives it in a window: OSC 7730 (the console
                              rules: wrap at once, ESC[2J homes, bold is bright, the CGA palette), ESC[2J, then UTF-8:
                              a ZENIX logo in full and half blocks with shaded edges, a double-line frame, light and
                              heavy box lines, a colour bar of the 16 colours, text
                   art.json   each cell of it: [row, column, the code point, foreground, background] (palette numbers)
                   art-small.ans, art-small.json   its first 21 rows and 76 columns (the 640 x 256 screen's)
                   amiga.ans, amiga.json   an Amiga board's 40 x 4 in Latin-1 bytes with the 8-bit rule
                   shell.txt  a coloured listing as a shell session shows it (the theme's colours)
                   lines.txt  2,000 numbered lines (the scrolling's measure)
"""
import json
import os
import sys

W, H = 80, 25
ESC = "\033"


def write_art(d, name, cells, w, h):
    """the stream: the rules first (as telnet sends them in a window), the screen cleared, then each cell of the first
    h rows and w columns; bright colours as SGR 1 (the rule's bright), backgrounds 40-47"""
    rules = 2 | 4 | 8 | 32              # CONR_WRAPNOW, CONR_CLRHOME, CONR_BRIGHT, CONR_CGAPAL
    out = [ESC + "]7730;%d;%d\a" % (rules, 255), ESC + "[0m" + ESC + "[2J"]
    cur = None
    for r in range(h):
        out.append(ESC + "[%d;1H" % (r + 1))
        for c in range(w):
            ch, fg, bg = cells[r][c]
            if (fg, bg) != cur:
                out.append(ESC + "[0;%s3%d;4%dm" % ("1;" if fg >= 8 else "", fg & 7, bg))
                cur = (fg, bg)
            if r == h - 1 and c == w - 1:
                break                   # (the last cell is not written: with wrap at once it would scroll)
            out.append(ch)
    out.append(ESC + "[0m")
    with open(os.path.join(d, name + ".ans"), "wb") as f:
        f.write("".join(out).encode("utf-8"))
    with open(os.path.join(d, name + ".json"), "w") as f:
        json.dump([[r, c, ord(cells[r][c][0]), cells[r][c][1], cells[r][c][2]] for r in range(h) for c in range(w)
                   if not (r == h - 1 and c == w - 1)], f)


def main(d):
    os.makedirs(d, exist_ok=True)
    cells = [[[" ", 7, 0] for _ in range(W)] for _ in range(H)]

    def put(r, c, ch, fg, bg=0):
        if 0 <= r < H and 0 <= c < W:
            cells[r][c] = [ch, fg, bg]

    # the frame: a double line around the screen's top part, its title in it
    top, bot = 0, 13
    put(top, 0, "╔", 9, 0)
    put(top, W - 1, "╗", 9, 0)
    put(bot, 0, "╚", 9, 0)
    put(bot, W - 1, "╝", 9, 0)
    for c in range(1, W - 1):
        put(top, c, "═", 9, 0)
        put(bot, c, "═", 9, 0)
    for r in range(top + 1, bot):
        put(r, 0, "║", 9, 0)
        put(r, W - 1, "║", 9, 0)
    t = " zenith-term "
    for i, ch in enumerate(t):
        put(top, 4 + i, ch, 15, 1)
    # the logo: Z E N I X in 5 x 7 cells of full blocks, a half block on each letter's top and bottom edge
    font = {
        "Z": ["#####", "    #", "   # ", "  #  ", " #   ", "#    ", "#####"],
        "E": ["#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#####"],
        "N": ["#   #", "##  #", "# # #", "#  ##", "#   #", "#   #", "#   #"],
        "I": ["#####", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "#####"],
        "X": ["#   #", "#   #", " # # ", "  #  ", " # # ", "#   #", "#   #"],
    }
    colours = [14, 11, 13, 12, 10]
    x0, y0 = 12, 3
    for k, letter in enumerate("ZENIX"):
        g = font[letter]
        for r in range(7):
            for c in range(5):
                if g[r][c] == "#":
                    put(y0 + r, x0 + k * 12 + c * 2, "█", colours[k], 0)
                    put(y0 + r, x0 + k * 12 + c * 2 + 1, "█", colours[k], 0)
        # a shadow to the right: the three shades
        for r in range(7):
            put(y0 + r, x0 + k * 12 + 10, "░▒▓"[r % 3], 8, 0)
    # half blocks: a line of upper and lower halves under the logo
    for c in range(2, W - 2):
        put(11, c, "▀" if c % 2 else "▄", 4 + c % 4, 0)
    # light and heavy box lines: a small table
    tb = 15
    put(tb, 2, "┌", 7, 0)
    put(tb, 30, "┐", 7, 0)
    put(tb + 4, 2, "└", 7, 0)
    put(tb + 4, 30, "┘", 7, 0)
    for c in range(3, 30):
        put(tb, c, "─", 7, 0)
        put(tb + 2, c, "━", 3, 0)
        put(tb + 4, c, "─", 7, 0)
    for r in (tb + 1, tb + 3):
        put(r, 2, "│", 7, 0)
        put(r, 30, "│", 7, 0)
        put(r, 16, "┃", 3, 0)
    put(tb + 2, 2, "├", 7, 0)
    put(tb + 2, 30, "┤", 7, 0)
    put(tb + 2, 16, "╋", 3, 0)
    for i, ch in enumerate("Boards"):
        put(tb + 1, 4 + i, ch, 15, 0)
    for i, ch in enumerate("Art"):
        put(tb + 1, 18 + i, ch, 15, 0)
    for i, ch in enumerate("Amiga"):
        put(tb + 3, 4 + i, ch, 10, 0)
    for i, ch in enumerate("ANSI"):
        put(tb + 3, 18 + i, ch, 12, 0)
    # the 16 colours as a bar of full blocks, two cells each, and their background beside
    for i in range(16):
        put(21, 34 + i * 2, "█", i, 0)
        put(21, 35 + i * 2, "█", i, 0)
        put(22, 34 + i * 2, " ", 7, i % 8)
        put(22, 35 + i * 2, " ", 7, i % 8)
    msg = "No row spacing: the rows of blocks touch."
    for i, ch in enumerate(msg):
        put(24, 2 + i, ch, 7, 0)
    write_art(d, "art", cells, W, H)
    write_art(d, "art-small", cells, 76, 21)    # (the 640 x 256 screen's: what fits under the panel in the 8 x 8)
    # an Amiga board's screen (telnet's Amiga mode): the rules with 8-bit text (CONR_8BIT), Latin-1 bytes as they are;
    # the pair 0xC3 0xA5 is two cells there (as UTF-8 it would be one: the test sees the difference)
    am = [[[" ", 7, 0] for _ in range(40)] for _ in range(8)]
    def aput(r, c, s, fg):
        for i, ch in enumerate(s):
            am[r][c + i] = [ch, fg, 0]
    aput(0, 2, "\u00b8\u00af\u00af\u00af\u00af\u00af\u00af\u00af\u00af\u00af\u00af\u00af\u00af\u00af\u00b8", 14)
    aput(1, 2, "|  Amiga \u00b7 \u00e5\u00e4\u00f6  |", 15)
    aput(2, 2, "|  \u00c3\u00a5 \u00a4 \u00bb\u00ab \u00b0  |", 11)
    aput(3, 2, "`_____________'", 13)
    rules8 = 2 | 4 | 8 | 32 | 128       # and CONR_8BIT
    out = [ESC + "]7730;%d;%d\a" % (rules8, 255), ESC + "[0m" + ESC + "[2J"]
    for r in range(4):
        out.append(ESC + "[%d;1H" % (r + 1))
        for c in range(40):
            ch, fg, bg = am[r][c]
            out.append(ESC + "[0;%s3%d;4%dm" % ("1;" if fg >= 8 else "", fg & 7, bg))
            out.append(ch)
    out.append(ESC + "[0m")
    with open(os.path.join(d, "amiga.ans"), "wb") as f:
        f.write("".join(out).encode("latin-1"))
    with open(os.path.join(d, "amiga.json"), "w") as f:
        json.dump([[r, c, ord(am[r][c][0]), am[r][c][1], 0] for r in range(4) for c in range(40)], f)
    # a shell session's look: a prompt, a coloured listing, a few words in each colour
    s = []
    s.append(ESC + "[32mroot@zenix" + ESC + "[0m:" + ESC + "[34m/root" + ESC + "[0m# ls --color /\n")
    for name, col in (("bin", 34), ("dev", 33), ("etc", 34), ("home", 34), ("lib", 34), ("root", 34), ("sbin", 34),
                      ("tmp", 42), ("usr", 34), ("var", 34), ("zenix.adf", 31), ("start.sh", 32)):
        s.append(ESC + "[%dm%s" % (col, name) + ESC + "[0m  ")
    s.append("\n")
    for i, w in enumerate(("black", "red", "green", "yellow", "blue", "magenta", "cyan", "white")):
        s.append(ESC + "[3%dm%-8s" % (i, w) + ESC + "[1m%-8s" % w + ESC + "[0m")
        if i % 4 == 3:
            s.append("\n")
    s.append(ESC + "[7m reverse " + ESC + "[0m " + ESC + "[4munderline" + ESC + "[0m " + ESC + "[1mbold" + ESC + "[0m\n")
    s.append("┌── box lines ──┐  ░▒▓█ shades\n")
    s.append("└─────────────┘  "
             "Latin-1: åäö ÅÄÖ éè ß ©\n")
    with open(os.path.join(d, "shell.txt"), "wb") as f:
        f.write("".join(s).encode("utf-8"))
    with open(os.path.join(d, "lines.txt"), "w") as f:
        for i in range(2000):
            f.write("%05d the quick brown fox jumps over the lazy dog, line after line, scrolling up %05d\n" % (i, i))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.stderr.write(__doc__)
        sys.exit(2)
    main(sys.argv[1])

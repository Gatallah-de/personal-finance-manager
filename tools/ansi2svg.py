#!/usr/bin/env python3
"""Converts a terminal screen with ANSI colours (as written by the hidden test
`finance_tests "[.screenshot]"`) into an SVG image for the README.

Usage: python tools/ansi2svg.py docs/screenshot-reports.ansi docs/screenshot-reports.svg

Handles the SGR codes FTXUI emits: reset, bold, dim, inverse, and 16/256/true-colour
foreground and background. Uses only the standard library.
"""

import html
import re
import sys

CELL_W = 8.4  # px per column at font-size 14 (typical monospace advance)
CELL_H = 18
PAD = 16
FONT = "ui-monospace, 'Cascadia Mono', 'DejaVu Sans Mono', Menlo, Consolas, monospace"

BG = "#1e1f29"
FG = "#e6e6e6"
# One Dark-like palette for the 16 standard colours.
PALETTE = [
    "#3b3f4c", "#e06c75", "#98c379", "#e5c07b", "#61afef", "#c678dd", "#56b6c2", "#dcdfe4",
    "#5c6370", "#ff7b86", "#b5e890", "#ffd68a", "#7cc4ff", "#de9bf0", "#7fd4df", "#ffffff",
]

FULL_BLOCK = "█"
# Left blocks: the share of the cell they fill.
BLOCKS = {FULL_BLOCK: 1.0, "▉": 7 / 8, "▊": 6 / 8, "▋": 5 / 8, "▌": 4 / 8,
          "▍": 3 / 8, "▎": 2 / 8, "▏": 1 / 8}

SGR = re.compile(r"\x1b\[([0-9;]*)m")


def xterm256(n):
    if n < 16:
        return PALETTE[n]
    if n < 232:
        n -= 16
        steps = [0, 95, 135, 175, 215, 255]
        return "#%02x%02x%02x" % (steps[n // 36], steps[(n // 6) % 6], steps[n % 6])
    level = 8 + (n - 232) * 10
    return "#%02x%02x%02x" % (level, level, level)


class Style:
    def __init__(self):
        self.fg = None
        self.bg = None
        self.bold = False
        self.dim = False
        self.inverse = False

    def copy(self):
        s = Style()
        s.__dict__.update(self.__dict__)
        return s

    def apply(self, params):
        codes = [int(p) if p else 0 for p in params.split(";")] if params else [0]
        i = 0
        while i < len(codes):
            c = codes[i]
            if c == 0:
                self.__init__()
            elif c == 1:
                self.bold = True
            elif c == 2:
                self.dim = True
            elif c == 22:
                self.bold = self.dim = False
            elif c == 7:
                self.inverse = True
            elif c == 27:
                self.inverse = False
            elif 30 <= c <= 37:
                self.fg = PALETTE[c - 30]
            elif 90 <= c <= 97:
                self.fg = PALETTE[c - 90 + 8]
            elif c == 39:
                self.fg = None
            elif 40 <= c <= 47:
                self.bg = PALETTE[c - 40]
            elif 100 <= c <= 107:
                self.bg = PALETTE[c - 100 + 8]
            elif c == 49:
                self.bg = None
            elif c in (38, 48) and i + 1 < len(codes):
                if codes[i + 1] == 5 and i + 2 < len(codes):
                    colour = xterm256(codes[i + 2])
                    i += 2
                elif codes[i + 1] == 2 and i + 4 < len(codes):
                    colour = "#%02x%02x%02x" % tuple(codes[i + 2:i + 5])
                    i += 4
                else:
                    colour = None
                if c == 38:
                    self.fg = colour
                else:
                    self.bg = colour
            i += 1

    def colours(self):
        fg, bg = self.fg or FG, self.bg
        if self.inverse:
            fg, bg = (self.bg or BG), (self.fg or FG)
        return fg, bg

    def key(self):
        return (self.colours(), self.bold, self.dim)


def parse(text):
    """Returns rows of (char, style) cells."""
    rows = []
    for line in text.replace("\r\n", "\n").split("\n"):
        style = Style()
        cells = []
        pos = 0
        for match in SGR.finditer(line):
            cells.extend((ch, style.copy()) for ch in line[pos:match.start()])
            style.apply(match.group(1))
            pos = match.end()
        cells.extend((ch, style.copy()) for ch in line[pos:])
        rows.append(cells)
    while rows and not rows[-1]:
        rows.pop()
    return rows


def render(rows):
    columns = max(len(r) for r in rows)
    width = PAD * 2 + columns * CELL_W
    height = PAD * 2 + 28 + len(rows) * CELL_H
    out = [
        '<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d">'
        % (width, height, width, height),
        '<rect width="100%%" height="100%%" rx="8" fill="%s"/>' % BG,
        # Window buttons, for a terminal look.
        '<circle cx="%d" cy="%d" r="6" fill="#ff5f57"/>' % (PAD + 6, PAD + 4),
        '<circle cx="%d" cy="%d" r="6" fill="#febc2e"/>' % (PAD + 26, PAD + 4),
        '<circle cx="%d" cy="%d" r="6" fill="#28c840"/>' % (PAD + 46, PAD + 4),
        '<g font-family="%s" font-size="14" xml:space="preserve">' % html.escape(FONT, quote=True),
    ]
    top = PAD + 28
    for y, row in enumerate(rows):
        base = top + y * CELL_H
        # Backgrounds.
        x = 0
        while x < len(row):
            bg = row[x][1].colours()[1]
            start = x
            while x < len(row) and row[x][1].colours()[1] == bg:
                x += 1
            if bg:
                out.append('<rect x="%.1f" y="%d" width="%.1f" height="%d" fill="%s"/>'
                           % (PAD + start * CELL_W, base, (x - start) * CELL_W, CELL_H, bg))
        # Block characters (bar charts) become rectangles, so bars have no seams.
        x = 0
        while x < len(row):
            ch, style = row[x]
            if ch not in BLOCKS:
                x += 1
                continue
            fg = style.colours()[0]
            start = x
            while x < len(row) and row[x][0] == FULL_BLOCK and row[x][1].colours()[0] == fg:
                x += 1
            cells = float(x - start)
            # A partial block ends the bar (it may also be the whole bar).
            if (x < len(row) and row[x][0] in BLOCKS and row[x][0] != FULL_BLOCK
                    and row[x][1].colours()[0] == fg):
                cells += BLOCKS[row[x][0]]
                x += 1
            out.append('<rect x="%.1f" y="%d" width="%.1f" height="%d" fill="%s"%s/>'
                       % (PAD + start * CELL_W, base + 2, cells * CELL_W, CELL_H - 4, fg,
                          ' opacity="0.6"' if style.dim else ""))
        # Text: each word positioned by its column, so the grid matches the terminal.
        x = 0
        while x < len(row):
            ch, style = row[x]
            if ch == " " or ch in BLOCKS:
                x += 1
                continue
            start = x
            while (x < len(row) and row[x][0] != " " and row[x][0] not in BLOCKS
                   and row[x][1].key() == style.key()):
                x += 1
            word = "".join(c for c, _ in row[start:x])
            fg = style.colours()[0]
            attrs = ' fill="%s"' % fg
            if style.bold:
                attrs += ' font-weight="bold"'
            if style.dim:
                attrs += ' opacity="0.6"'
            out.append('<text x="%.1f" y="%d" textLength="%.1f" lengthAdjust="spacingAndGlyphs"%s>%s</text>'
                       % (PAD + start * CELL_W, base + 14, (x - start) * CELL_W, attrs,
                          html.escape(word)))
    out.append("</g></svg>")
    return "\n".join(out) + "\n"


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    with open(sys.argv[1], encoding="utf-8") as f:
        rows = parse(f.read())
    with open(sys.argv[2], "w", encoding="utf-8", newline="\n") as f:
        f.write(render(rows))


if __name__ == "__main__":
    main()

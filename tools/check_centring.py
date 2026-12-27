#!/usr/bin/env python3
"""Checks that the panel's insides are centred, on a picture of the start screen.

Measured by what the Vita draws (its ink), not by boxes: every pixel more than
4 levels brighter than the glass behind it. Shadows never count (pixels darker
than the glass behind them are left out). On the Vita's whole pixels, the two
gaps either side of a piece in its holder must be the same number of pixels:
a 1-pixel difference fails, even though it is only half a pixel off centre.

  * The music widget (cover, title, bar, buttons) in the glass: the gaps on
    the left and right, and above and below.
  * The buttons: the gap between previous and play, and between play and next.
  * The button row starts where the volume bar's track starts (as in Sony's
    Quick Menu, where the row spans the track).
  * The button row's offset from the glass's centre is the kept one in
    tests/centring/baseline.json (Sony's Quick Menu layout, see there), give
    or take 0.75 px, so it can't drift.
  * Shuffle and repeat (Start Screen Plus), when the picture has them. There a
    piece is what is well lit, not its last soft pixels: the plates' and the
    pictures' fade differently. Shuffle begins on the small speaker's (and the
    cover's) left edge and repeat ends on the big speaker's right one, 0 px off;
    the four gaps between the five buttons are the same whole number of pixels;
    each picture is on the arrows' line, half a pixel at most off it; and repeat
    one's 1 stays inside the content, 7 empty pixels inside the glass. The row
    is then no longer the bar's: play's place from the bar's middle is the kept
    one in baseline.json.
  * The same and what no picture shows, from the numbers in src/main.cpp: each
    picture in the middle of its button (what a finger presses and the glow
    fills), and both buttons inside the content, clear of previous and next.
  * The notification panel's rows (Start Screen Plus), each whole row: the
    lines between them 66 px apart; the app's icon in the middle of its row
    and at its place across; the words' capitals in the middle of the row,
    starting at their place and never past their right margin. Give or take
    0.75 px: the row is the home screen panel's at 64 / 90, so its pieces
    aren't whole pixels. A row cut by scrolling is left out.
  * The time on each of those rows ("5 Minutes Ago"): there, ending at its
    place from the right, its capitals at their height and as far under the
    words as in the home screen's panel, clear of the words, of the scroll bar
    when one shows and of the row's end. A title with a line under it: each at
    its own height there.
  * Nothing of the rows drawn outside the notifications' glass. The Vita cuts
    a list by the 32 x 32 tiles its content touches, so what runs over the
    glass ends in a straight cut at the next tile's edge: that cut is looked
    for, whatever the wallpaper is.

  check_centring.py PICTURE...   measure screenshots (960 x 544, or 960 x 512
                                 with the status bar cropped); pictures without
                                 the panel are skipped. Exit 1 if one is off.
  check_centring.py --battery    the release picture must pass, and every
                                 kept miss in tests/centring/misses.json must
                                 still be caught. Runs with every make.

No Pillow needed: PNGs are read here (8-bit, any colour type, not interlaced).
"""
import json, math, os, re, struct, sys, zlib

TOLERANCE = 0.75
INK = 4          # more than this many levels brighter is ink
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


def read_png(path):
    """Rows of brightness (the brightest channel, 0..255)."""
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    pos, idat, palette = 8, [], None
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", body)
        elif kind == b"PLTE":
            palette = [max(body[i:i + 3]) for i in range(0, len(body), 3)]
        elif kind == b"IDAT":
            idat.append(body)
        pos += 12 + n
    if depth != 8 or interlace:
        raise ValueError("only 8-bit, not interlaced PNGs")
    bpp = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    raw = zlib.decompress(b"".join(idat))
    stride = w * bpp
    rows, prev = [], bytearray(stride)
    for y in range(h):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        if ctype == 3: rows.append([palette[v] for v in line])
        elif ctype in (0, 4): rows.append(list(line[::bpp]))
        else: rows.append([max(line[i], line[i + 1], line[i + 2]) for i in range(0, stride, bpp)])
    if w != 960 or h not in (512, 544):
        raise ValueError("not a Vita screen (%d x %d)" % (w, h))
    return rows[32:] if h == 544 else rows   # status bar off: y as in the README picture


# The glass's box (its outermost rim pixels) in each of the panel's places, as
# the plugin draws them (placePanel, kGlass*): 1.1.5's top left and bottom
# left (the release picture's and the kept misses'), then Start Screen Plus's
# slots (notify_panel.h, 26 Dec 2026): glasses 386 x 212, columns at x 46 and
# 439, rows at y 40 and 260. A slot with the lines between notifications isn't
# the music's.
PLACES = {"top left": (52, 40, 437, 265), "bottom left": (52, 247, 437, 472),
          "top right slot": (439, 40, 824, 251), "top left slot": (46, 40, 431, 251),
          "bottom right slot": (439, 260, 824, 471), "bottom left slot": (46, 260, 431, 471)}


# The notification panel (src/notify_panel.cpp): its glass in the left column (the right one is
# 393 further, RIGHT, and is measured as if it was there),
# at the top or the bottom, 72, 142 or 212 high for 1, 2 or 3 and more rows: each
# notification a panel of its own, as Sony's, all 68 high between
# the 2 px border and the 2 px lines they share, which meet the border on both sides.
# A row's content is 8 in from the glass's sides, 64 high in the middle of its 68. Its insides are the home screen panel's, laid out in
# 90ths of its height (kIconX, kWordsLeft, kWordsRight).
ROWS_X, ROWS_W, ROW_H, PITCH = 54, 370, 64, 70
BORDER, LINE, DOWN = 2, 2, 2                     # DOWN: from a line (or the border) to the content
RIGHT = 439 - 46
UNIT = ROW_H / 90
ICON_W = 64 * UNIT                               # 45.5
ICON_X = ROWS_X + (12 + 32) * UNIT               # the icon's middle: 85.3
WORDS_L = ROWS_X + 85 * UNIT                     # 114.4
WORDS_R = ROWS_X + ROWS_W - 91 * UNIT            # 359.3
BEARING = 3                                      # a letter's own room before its ink, at most
# Where the home screen's own panel has them, measured on its screenshots (27 Dec 2026, 00:47:28 and
# 00:48:12; its rows 90 high, each from the light line at its top) by the straight strokes of its
# capitals and digits, the partly lit pixels at their ends counted as parts:
#   the words' "1" 35.00 to 55.01, the time's "M" 66.74 to 80.00, 28.4 under the words;
#   with two lines, the title's "k" 21.00 to 41.00 and the "h" under it 54.73 to 68.00.
TIME_R = ROWS_X + ROWS_W - 24 * UNIT             # 406.9 (its box; the home panel's ink ends 0 to 3 before it)
TIME_W = 210 * UNIT                              # 149.3, its box
TIME_MID = 73.37 * UNIT                          # 52.2 from the row's top
TIME_UNDER = (73.37 - 45.01) * UNIT              # 20.2 from the words' middle to the time's
TITLE_MID = 31.00 * UNIT                         # 22.0, the first of two lines
UNDER_MID = 61.37 * UNIT                         # 43.6, the second
TIME_TOP = 45                                    # the time is below this: tails of the words end at 43
TIME_SPACE = 10                                  # the widest gap inside a time (its spaces are 7)
ONE_LINE = 22                                    # words higher than this are more than one line
CLEAR = 2                                        # empty pixels round the time, at least
CUT, CUT_MIN = 40, 4   # how sharp a cut past the glass is, and how many pixels of it count
ROW_INK = 12     # on the wallpaper seen through the glass, whose own texture isn't ink


def row_lines(px, t, b):
    """The first pixel row of each line between notifications inside a glass from t to b:
    brighter than what is above and below it, right across the content (the music panel's
    volume bar is 278 of the 370)."""
    found = [y for y in range(t + 6, b - 5)
             if sum(px[y][x] - max(px[y - 3][x], px[y + 3][x]) > INK
                    for x in range(ROWS_X, ROWS_X + ROWS_W)) >= 0.9 * ROWS_W]
    return [y for y in found if y - 1 not in found]


def reach(px, y):
    """How far short of the frame's border a line stops, on the left and on the right."""
    def lit(x):
        return px[y][x] - max(px[y - 3][x], px[y + 3][x]) > INK
    left = next((x for x in range(46 + BORDER, 240) if lit(x)), 240) - 46 - BORDER
    right = 431 - BORDER - next((x for x in range(431 - BORDER, 240, -1) if lit(x)), 240)
    return left, right


def measure_rows(px):
    """The notification panel's rows, or None when the picture has none."""
    return rows_of_column(px) or rows_of_column([line[RIGHT:] for line in px])


def rows_of_column(px):
    def edge(line, at):
        """A 1 px or wider rim starting within 1 px of `at` (its outside is at line[0])."""
        return any(line[i] - line[0] > 20 for i in (at - 1, at, at + 1))
    for t in (40, 260):
        for n in (3, 2, 1):
            b = t + n * PITCH - LINE + 2 * BORDER - 1
            lines = row_lines(px, t, b)
            if n > 1 and not lines:
                continue
            ys = [y for y in range(t + 12, b - 11, 4)]
            xs = [x for x in range(150, 330, 10)]
            sides = (sum(edge(px[y][40:52], 6) for y in ys) / len(ys),
                     sum(edge([px[y][x] for y in range(t - 6, t + 6)], 6) for x in xs) / len(xs),
                     sum(edge([px[y][x] for y in range(b + 6, b - 6, -1)], 6) for x in xs) / len(xs))
            if min(sides) >= 0.7:
                bar = bar_in(px, t, b)
                return {"glass": (46, t, 431, b), "count": n, "lines": lines, "bar": bar, "reach": [reach(px, y) for y in lines], "rows": rows_in(px, t, b, n, lines, bar)}
    return None


def bar_in(px, t, b):
    """(first, last) column of the list's scroll bar, or None: columns near the right edge unlike
    the glass beside them most of the way down (a row's time is only in a part of it)."""
    ys = range(t + 24, b - 24)
    cols = [x for x in range(402, ROWS_X + ROWS_W)
            if sum(abs(px[y][x] - px[y][ROWS_X + ROWS_W - 1]) > 4 for y in ys) >= 0.6 * len(ys)]
    return (cols[0], cols[-1]) if cols else None


def rows_in(px, t, b, n, lines, bar):
    """(top, icon, lines, past, time) of each whole row: the icon's ink box, those of the words' lines
    and of the time (down to the line they stand on, then their lowest), and how many of the words'
    pixels are past their right margin."""
    top, bottom = t + BORDER + DOWN, b + 1 - BORDER - DOWN  # the content, bottom not included
    # At rest the first row is at the content's top; scrolled, the lines say where rows start.
    first = (lines[0] + LINE + DOWN) if lines and n == 3 else top + PITCH
    while first - PITCH >= top - 1:
        first -= PITCH
    tops = [y for y in range(first, bottom, PITCH) if top - 1 <= y and y + ROW_H <= bottom + 1]
    out = []
    for r in tops:
        def ink(x0, x1, y0, y1):
            """Ink: brighter than the glass read above and below it in the row (the wallpaper's
            shading across) and than the row's own middle brightness (its shading down)."""
            got = []
            for y in range(r + y0, r + y1):
                k = (y - r - 3) / (ROW_H - 4)
                level = sorted(px[y][ROWS_X:ROWS_X + ROWS_W])[ROWS_W // 2]
                for x in range(x0, x1):
                    if px[y][x] - max(level, px[r + 3][x] * (1 - k) + px[r + ROW_H - 1][x] * k) > ROW_INK:
                        got.append((x, y))
            return got
        def box(got):
            return (min(x for x, _ in got), min(y for _, y in got),
                    max(x for x, _ in got), max(y for _, y in got)) if got else None
        gap = int(ICON_X + ICON_W / 2 + 3)       # between the icon and the words
        end = bar[0] if bar else ROWS_X + ROWS_W
        icon, got = box(ink(ROWS_X, gap, 5, ROW_H - 5)), ink(gap, end, 5, ROW_H - 1)
        # The time: from the right, low in the row, up to a gap wider than its spaces (a second
        # line of words can stand beside it).
        left = None
        for x in sorted({x for x, y in got if y >= r + TIME_TOP}, reverse=True):
            if left is not None and left - x - 1 > TIME_SPACE: break
            left = x
        late = [(x, y) for x, y in got if left is not None and x >= left and y >= r + TIME_TOP]
        words = sorted(set(got) - set(late))
        past = sum(x + 1 > WORDS_R + TOLERANCE for x, _ in words)
        lines, last = [], None                   # the words' lines: ink with empty rows between
        for y in sorted({y for _, y in words}):
            if last is None or y - last > 2: lines.append([])
            lines[-1] += [p for p in words if p[1] == y]; last = y
        lines = [g for g in lines if max(y for _, y in g) - min(y for _, y in g) >= 3]
        def standing(got):
            """(left, top, right, foot, lowest): the capitals, from their top to the line the words
            stand on, the last row with a third as much ink as the fullest one. Tails (p, g,
            commas) hang under it."""
            if not got: return None
            many = {}
            for _, y in got: many[y] = many.get(y, 0) + 1
            l, u, e, low = box(got)
            return l, u, e, max(y for y in many if many[y] * 3 >= max(many.values())), low
        out.append((r, icon, [standing(g) for g in lines], past, standing(late)))
    return out


def outside_checks(px, m):
    """(name, what was measured, ok): the straight cut at the edge of the tiles round the
    glass's content that something drawn past the glass leaves, on each side it can."""
    _, t, _, b = m["glass"]
    top, bottom = (t + 8) // 32 * 32, (b - 7 + 31) // 32 * 32
    right = (ROWS_X + ROWS_W + 31) // 32 * 32
    out = []
    def side(name, cut):
        out.append(("nothing past the " + name, "%d px cut" % cut if cut >= CUT_MIN else "clean", cut < CUT_MIN))
    if right > 432:
        side("right", sum(abs(px[y][right - 1] - px[y][right]) > CUT for y in range(t, b + 1)))
    if bottom > b + 1:
        side("bottom", sum(abs(px[bottom - 1][x] - px[bottom][x]) > CUT for x in range(ROWS_X, right)))
    if top < t:                                  # (2 px either side: the screen's own frame is at 32)
        side("top", sum(abs(px[top + 2][x] - px[top - 2][x]) > CUT for x in range(ROWS_X, right)))
    return out


def time_checks(name, r, words, time, bar):
    """(name, what was measured, ok) for the time on the row whose top is r."""
    if not time:
        return [(name + "time", "none", False)]
    off = time[2] + 1 - TIME_R
    out = [(name + "time end", "%+.1f px" % off, -BEARING - TOLERANCE <= off <= TOLERANCE)]
    mid = (time[1] + time[3] + 1) / 2
    out.append((name + "time down", "%+.1f px" % (mid - r - TIME_MID), abs(mid - r - TIME_MID) <= TOLERANCE))
    wide = time[2] + 1 - time[0]
    if wide > TIME_W + TOLERANCE:
        out.append((name + "time beside the words", "%d px wide: they run into it" % wide, False))
    if len(words) == 1:
        off, gap = mid - (words[0][1] + words[0][3] + 1) / 2 - TIME_UNDER, time[1] - words[0][4] - 1
        out.append((name + "time under the words", "%+.1f px, %d clear" % (off, gap), abs(off) <= TOLERANCE and gap >= CLEAR))
    elif words:
        gap = time[1] - words[0][4] - 1
        out.append((name + "time under the title", "%d clear" % gap, gap >= CLEAR))
    if bar:
        gap = bar[0] - time[2] - 1
        out.append((name + "time to the bar", "%d px" % gap, gap >= CLEAR))
    gap = r + ROW_H - 1 - time[4]
    out.append((name + "time over the row's end", "%d px" % gap, gap >= 1))
    return out


def row_checks(m):
    """(name, what was measured, ok) for every whole row."""
    out = []
    _, t, _, _ = m["glass"]
    steps = [b - a for a, b in zip(m["lines"], m["lines"][1:])]
    if steps:
        out.append(("row lines apart", " ".join(map(str, steps)), all(s == PITCH for s in steps)))
    if m["lines"]:                               # the panels, from border or line to line or border
        ends = [m["glass"][1] + BORDER - LINE] + m["lines"] + [m["glass"][3] + 1 - BORDER]
        high = [b - a - LINE for a, b in zip(ends, ends[1:])]
        out.append(("panels the same height", " ".join(map(str, high)), len(set(high)) == 1))
        short = max(max(a, b) for a, b in m["reach"])
        out.append(("lines to the border", "%d px short" % short if short else "both sides", not short))
    if m["count"] == 2:                          # everything fits: nothing may have moved
        off = m["lines"][0] - (t + BORDER + ROW_H + 2 * DOWN)
        out.append(("rows at their place", "%+d px" % off, off == 0))
    for i, (r, icon, words, past, time) in enumerate(m["rows"], 1):
        name = "row %d " % i
        mid = r + ROW_H / 2
        if icon and icon[2] - icon[0] + 1 >= ICON_W * 0.6 and icon[3] - icon[1] + 1 >= ICON_W * 0.6:
            up, down = icon[1] - r, r + ROW_H - 1 - icon[3]
            out.append((name + "icon gaps down", "%d | %d" % (up, down), abs(up - down) / 2 <= TOLERANCE))
            off = (icon[0] + icon[2] + 1) / 2 - ICON_X
            out.append((name + "icon across", "%+.1f px" % off, abs(off) <= TOLERANCE))
        else:
            out.append((name + "icon", "not measured: too dark or missing", True))
        out += time_checks(name, r, words, time, m["bar"])
        if not words:
            out.append((name + "words", "not measured: none seen", True))
            continue
        high = [w[4] - w[1] + 1 for w in words]
        if len(words) > 2 or max(high) > ONE_LINE:
            out.append((name + "words' lines", "%s px high: not one or two lines" % " ".join(map(str, high)), False))
        for w, at, line in zip(words, (TITLE_MID, UNDER_MID) if len(words) > 1 else (ROW_H / 2,), ("words down", "second line down")):
            off = (w[1] + w[3] + 1) / 2 - r - at
            out.append((name + line, "%+.1f px%s" % (off, " (two lines)" if len(words) > 1 else ""), abs(off) <= TOLERANCE))
        # Words sliding along start wherever they are; still ones fill less than their room.
        start = min(w[0] for w in words) - WORDS_L
        sliding = max(w[2] for w in words) + 1 > WORDS_R - 8
        good = -TOLERANCE <= start and (sliding or start <= BEARING + TOLERANCE)
        out.append((name + "words start", "%+.1f px%s" % (start, " (sliding)" if sliding else ""), good))
        out.append((name + "words end", "%d px past" % past if past else "inside", past < 4))
    return out


def find_glass(px):
    """The glass box, each edge found within 6 px of where it should be."""
    for name, (l, t, r, b) in PLACES.items():
        if name.endswith("slot") and row_lines([line[l - 46:] for line in px], t, b):
            continue                             # three or more notifications: as big as the music's
        mid_y, mid_x = t + 130, l + 126          # a row and a column with nothing near the edges
        def edge(values, start, step):
            # outermost pixel of the rim: the first one at least 20 brighter than outside it
            outside = values[start]
            for i in range(start, start + step * 12, step):
                if values[i] - outside > 20:
                    return i
            return None
        row = px[mid_y]
        col = [px[y][mid_x] for y in range(len(px))]
        L = edge(row, l - 6, 1)
        R = edge(row, r + 6, -1)
        T = edge(col, t - 6, 1)
        B = edge(col, b + 6, -1)
        if None not in (L, R, T, B) and abs(L - l) <= 6 and abs(R - r) <= 6 and abs(T - t) <= 6 and abs(B - b) <= 6:
            return name, (L, T, R, B)
    return None, None


def measure(px):
    """Everything the checks need, or None when the picture has no panel."""
    place, box = find_glass(px)
    if not box:
        return None
    L, T, R, B = box
    plus = B - T + 1 == 212               # one of Start Screen Plus's slots
    # Away from the rounded corners, where two edges fade together; and there, above the
    # buttons' rows, as shuffle and repeat go further out than the widget (modes below).
    ys = range(T + 20, B - (42 if plus else 19))
    xs = range(L + 20, R - 19)

    def first_ink(values):
        """Going in from the glass's edge, the first pixel brighter than all before it by more than INK.
        The edge's glow only ever fades going in, so anything brighter is something drawn on the glass."""
        low = values[0]
        for i, v in enumerate(values):
            if v - low > INK:
                return i
            low = min(low, v)
        return None

    def inks(lines, reach):
        found = [first_ink(line[:reach]) for line in lines]
        return [f for f in found if f is not None]

    ink_l = [L + 1 + i for i in inks([px[y][L + 1:] for y in ys], 40)]
    ink_r = [R - 1 - i for i in inks([px[y][R - 1::-1] for y in ys], 40)]
    ink_t = [T + 1 + i for i in inks([[px[y][x] for y in range(T + 1, T + 41)] for x in xs], 40)]
    ink_b = [B - 1 - i for i in inks([[px[y][x] for y in range(B - 1, B - 41, -1)] for x in xs], 40)]
    if not (ink_l and ink_r and ink_t and ink_b):
        return None
    content = (min(ink_l), min(ink_t), max(ink_r), max(ink_b))
    # The buttons: ink in their rows against the glass behind them, read in the gaps around
    # them (before the first, between them, after the last) and drawn straight across in
    # between, so the wallpaper's own shading counts for nothing and both sides of each
    # button are judged alike.
    y0, y1 = B - 42, B - 6
    gaps = (L + 53, L + 146, L + 237, L + 329) if plus else (L + 35, L + 139, L + 239, R - 41)
    def glass_at(x, y):
        for g0, g1 in zip(gaps, gaps[1:]):
            if x <= g1:
                t = (x - g0) / (g1 - g0)
                return px[y][g0] * (1 - t) + px[y][g1] * t
        return px[y][gaps[-1]]
    ink = [any(px[y][x] - glass_at(x, y) > INK for y in range(y0, y1)) for x in range(L + 30, R - 30)]
    runs, start = [], None
    for i, on in enumerate(ink + [False]):
        if on and start is None: start = i
        if not on and start is not None:
            if runs and start - runs[-1][1] <= 1: runs[-1][1] = i - 1
            else: runs.append([start, i - 1])
            start = None
    # The three widest runs are the buttons' bodies, which this plugin places. A loose
    # pixel beside one (Sony's button art draws a faint line 4 px right of the play
    # button's body) is Sony's own drawing, used as it is, not ours to centre.
    runs = sorted(sorted(runs, key=lambda r: r[1] - r[0])[-3:])
    buttons = [(a + L + 30, b + L + 30) for a, b in runs]
    # Where the volume bar's track starts: its first ink going right, past the left speaker.
    # Read on 1.1.5's rows (152-157 below the glass's top, against the empty glass on row
    # 130) and columns (30-89 from its left). In Start Screen Plus's slots (a glass 212
    # high) the widget is the same one scaled evenly to 342 / 370 of 1.1.5's, 22 in from
    # the glass's left and 9 down instead of 8 and 8, so the same
    # rows and columns of it are found at that scale.
    k, left, top = (342 / 370, 22, 9) if plus else (1, 8, 8)
    row = lambda y: T + top + int(round((y - 8) * k))
    col = lambda x: L + left + int(round((x - 8) * k))
    track = None
    for y in range(row(152), row(158)):
        for x in range(col(30), col(90)):
            if px[y][x] - px[row(130)][x] > INK:
                track = x if track is None else min(track, x)
                break
    return {"place": place, "glass": box, "content": content, "buttons": buttons, "track": track,
            "modes": measure_modes(px, box) if plus else None}   # (None: a panel from before the two)


# Start Screen Plus's button row in its glass (386 x 212): the panel's left edge and top in
# it, how big it is drawn, and the content, 8 from the glass's first and last pixel.
PANEL_X, PANEL_Y, PANEL_SCALE, CONTENT = 22, 9, 342 / 504, 8
LINE_OFF = 0.5  # as near as whole pixels come


def measure_modes(px, box):
    """The row's five pieces, well lit, the speakers' ends, shuffle's and repeat's rows and the
    volume bar's middle. None without the two."""
    L, T, R, B = box
    at = (L + 11, L + 53, L + 146, L + 237, L + 329, R - 9)   # the glass, read beside and between them
    def over_glass(x, y, at=at):
        for g0, g1 in zip(at, at[1:]):
            if x <= g1 or g1 == at[-1]:
                t = (x - g0) / (g1 - g0)
                return px[y][x] - px[y][g0] * (1 - t) - px[y][g1] * t
    rows = range(T + 174, T + 200)
    def columns(x0, x1, ys, share, least, at=at):
        """Runs of columns lit in ys: over share of the brightest one's light."""
        v = {x: max(over_glass(x, y, at) for y in ys) for x in range(x0, x1)}
        top = max(v.values())
        runs = []
        for x in range(x0, x1):
            if top < least or v[x] <= share * top: continue
            if runs and x - runs[-1][1] == 1: runs[-1][1] = x
            else: runs.append([x, x])
        return runs
    share = 0.42   # a picture's or a speaker's edge: nearly half its light (off is dimmed)
    left = columns(L + 3, L + PANEL_X + 38, rows, share, 30)
    right = columns(L + PANEL_X + 302, R - 2, rows, share, 30)
    if not left and not right: return None
    # The plates: 65 brighter than dark glass, less where there's less room above it.
    glass = max(px[y][at[1]] for y in rows)
    v = [max(over_glass(x, y) for y in rows) > 65 * (255 - glass) / 230 for x in range(L + PANEL_X + 38, L + PANEL_X + 302)]
    plates = []
    for i, on in enumerate(v):
        x = L + PANEL_X + 38 + i
        if on and plates and x - plates[-1][1] == 1: plates[-1][1] = x
        elif on: plates.append([x, x])
    plates = [r for r in plates if r[1] - r[0] > 40]
    wide = [[r for r in side if r[1] - r[0] >= 14] for side in (left, right)]
    m = {"runs": [tuple(r) for r in wide[0] + plates + wide[1]], "found": (len(wide[0]), len(plates), len(wide[1])),
         "ends": (left[0][0] if left else L, right[-1][1] if right else R)}
    if m["found"] != (1, 3, 1): return m
    bar = range(T + 128, T + 162)
    beside = (L + 12, R - 9)
    m["speakers"] = (columns(L + 12, L + PANEL_X + 18, bar, share, 30, beside)[0][0],
                     columns(L + PANEL_X + 312, R - 9, bar, share, 30, beside)[-1][1])
    m["lines"] = []
    for a, b in (m["runs"][0], m["runs"][4]):
        # Its top and bottom, a row that is partly lit counted by how much.
        v = [max(over_glass(x, y) for x in range(a, b + 1)) for y in range(T + 174, T + 202)]
        full = 0.9 * sorted(v)[-4]
        lit_rows = [i for i, w in enumerate(v) if w >= full]
        t, u = lit_rows[0], lit_rows[-1]
        part = lambda i: max(0.0, v[i] / full) if 0 <= i < len(v) and v[i] > INK else 0.0
        m["lines"].append(T + 174 + (t - part(t - 1) - part(t - 2) + u + 1 + part(u + 1)) / 2)
    # The bar's track, 258 long: from the end the knob isn't on (a knob is brighter, and taller).
    y0 = T + PANEL_Y + int(200 * PANEL_SCALE)
    track = [x for x in range(L + PANEL_X + 19, L + PANEL_X + 312)
             if max(px[y][x] - px[T + 120][x] for y in range(y0 - 3, y0 + 4)) > INK]
    knob = [x for x in range(L + PANEL_X + 19, L + PANEL_X + 312) if px[y0 - 14][x] - px[T + 120][x] > 60]
    if not track or not knob: return m
    m["bar"] = track[-1] + 1 - 129 if sum(knob) / len(knob) < L + PANEL_X + 169 else track[0] + 129
    return m


def mode_checks(m, kept):
    L, T, R, B = m["glass"]
    modes = m["modes"]
    if modes["found"] != (1, 3, 1):
        return [("shuffle, the three and repeat found", "%d, %d and %d" % modes["found"], False)]
    runs = modes["runs"]
    gaps = [b[0] - a[1] - 1 for a, b in zip(runs, runs[1:])]
    line = T + PANEL_Y + 262 * PANEL_SCALE
    small, big = modes["speakers"]
    out = [("shuffle on the cover's line", "%d | %d" % (runs[0][0], small), runs[0][0] == small == L + PANEL_X),
           ("repeat on the speaker's line", "%d | %d" % (runs[4][1], big), runs[4][1] == big),
           ("gaps between the five", " | ".join(map(str, gaps)), len(set(gaps)) == 1),
           ("the 1 inside the content", "%d to spare" % (R - CONTENT - modes["ends"][1]), modes["ends"][1] <= R - CONTENT)]
    for name, y in zip(("shuffle", "repeat"), modes["lines"]):
        out.append((name + " on the arrows' line", "%+.1f px" % (y - line), abs(y - line) <= LINE_OFF))
    if "bar" in modes:
        off = (runs[2][0] + runs[2][1] + 1) / 2 - modes["bar"]
        k = kept.get("play from the bar's middle", 0.0)
        out.append(("play from the bar's middle", "%+.1f px (kept %+.1f)" % (off, k), abs(off - k) <= TOLERANCE))
    return out


def source_modes(source):
    """The same from src/main.cpp's numbers, and each picture in its button."""
    def numbers(name):
        found = re.search(r"\b%s\[\w+\] = \{([^}]*)\}" % name, source)
        return [float(v.replace("/ kPanelScale", "").strip().rstrip("f")) for v in found.group(1).split(",")] if found else []
    picture, button, width, arrows = (numbers(n) for n in ("kModePictureX", "kModeButtonX", "kModeButtonW", "kButtonX"))
    if [len(v) for v in (picture, button, width, arrows)] != [2, 2, 2, 3]:
        return [("shuffle's and repeat's numbers", "not found in src/main.cpp", False)]
    # The pixels whose middles are in it, from how far its edges are from the middle of its
    # texture: well lit, measured on Sony's pictures drawn at this size over dark glass.
    span = lambda x, a, b: (math.ceil(x + a - 0.5), math.ceil(x + b - 0.5) - 1)
    lit = [span(picture[0], -10.9, 11.4)] + [span(x, -34, 34) for x in arrows] + [span(picture[1], -14.3, 8.3)]
    one = span(picture[1], -14.3, 17.4)
    plates = [span(x, -53 * PANEL_SCALE, 53 * PANEL_SCALE) for x in (arrows[0], arrows[2])]
    presses = [span(x, -w / 2, w / 2) for x, w in zip(button, width)]
    gaps = [b[0] - a[1] - 1 for a, b in zip(lit, lit[1:])]
    left, right = CONTENT - PANEL_X, 386 - CONTENT - PANEL_X - 1    # the content, from the panel's left edge
    begins, ends = 0, 340                                           # the cover and the small speaker; the big one
    out = [("numbers: on the two lines", "%d | %d" % (lit[0][0] - begins, lit[4][1] - ends), (lit[0][0], lit[4][1]) == (begins, ends)),
           ("numbers: gaps between the five", " | ".join(map(str, gaps)), len(set(gaps)) == 1),
           ("numbers: all inside the content", "%d to %d in %d to %d" % (min(lit[0][0], presses[0][0]), max(one[1], presses[1][1]), left, right),
            min(lit[0][0], presses[0][0]) >= left and max(one[1], presses[1][1]) <= right),
           ("numbers: clear of the arrows", "%d | %d" % (plates[0][0] - presses[0][1] - 1, presses[1][0] - plates[1][1] - 1),
            plates[0][0] - presses[0][1] - 1 == presses[1][0] - plates[1][1] - 1 > 0)]
    for name, p, b in (("shuffle", lit[0], presses[0]), ("repeat", lit[4], presses[1])):
        out.append(("numbers: %s in its button" % name, "%d | %d" % (p[0] - b[0], b[1] - p[1]), p[0] - b[0] == b[1] - p[1]))
    return out


# What source_modes must keep catching: (the number, its first value there, a wrong one, the check).
SOURCE_MISSES = [
    ("kModePictureX", "10.6f, 332.55f", "5.6f, 335.55f", "on the two lines"),            # 25 px gaps, 5 px out of the cover's line
    ("kModePictureX", "10.6f, 332.55f", "11.6f, 332.55f", "gaps between the five"),
    ("kButtonX", "79 / kPanelScale, 170 / kPanelScale, 261 / kPanelScale", "76 / kPanelScale, 169 / kPanelScale, 262 / kPanelScale",
     "gaps between the five"),                                                             # the three where they were before
    ("kModePictureX", "10.6f, 332.55f", "10.6f, 329.5f", "repeat in its button"),        # the middle of Sony's picture, not of its arrow
    ("kModeButtonX", "11, 329.5f", "12, 329.5f", "shuffle in its button"),
    ("kModeButtonX", "11, 329.5f", "7, 329.5f", "all inside the content"),
    ("kModeButtonW", "44, 45", "44, 47", "clear of the arrows"),
]


def source_battery():
    good = True
    source = open(os.path.join(ROOT, "src", "main.cpp"), encoding="utf-8").read()
    for n, what, ok in source_modes(source):
        print("  %-36s %-22s %s" % (n, what, "ok" if ok else "OFF"))
        good &= ok
    for name, right, wrong, check in SOURCE_MISSES:
        bad = source.replace("] = {%s}" % right, "] = {%s}" % wrong)
        if bad == source and good:
            print("centring check: %s isn't {%s} any more: its kept miss needs the new numbers" % (name, right))
            good = False
        elif bad != source and {n: ok for n, _, ok in source_modes(bad)}.get("numbers: " + check, True):
            print("centring check no longer catches %s = {%s}: %s" % (name, wrong, check))
            good = False
        elif bad != source:
            print("still caught: %s = {%s}, %s" % (name, wrong, check))
    return good


def checks(m, kept):
    """(name, what was measured, ok) for every check."""
    L, T, R, B = m["glass"]
    cl, ct, cr, cb = m["content"]
    pairs = [("widget gaps across", cl - L, R - cr), ("widget gaps down", ct - T, B - cb)]
    out = []
    if len(m["buttons"]) == 3:
        (pl, pr), (al, ar), (nl, nr) = m["buttons"]
        pairs.append(("button gaps", al - pr - 1, nl - ar - 1))
        if m["track"] is not None:
            if not m["modes"]: pairs.append(("button row starts at the bar", pl, m["track"]))
        off = (pl + nr) / 2 - (L + R) / 2
        k = kept.get("button row across", 0.0)
        if not m["modes"]: out.append(("button row across", "%+.1f px (kept %+.1f)" % (off, k), abs(off - k) <= TOLERANCE))
    else:
        out.append(("buttons found", "%d of 3" % len(m["buttons"]), False))
    if m["modes"]: out += mode_checks(m, kept)
    return [(n, "%d | %d" % (a, b), a == b) for n, a, b in pairs] + out


def kept_offsets():
    base = json.load(open(os.path.join(ROOT, "tests", "centring", "baseline.json")))
    return {k["check"]: k["offset"] for k in base["kept"]}


def report(path, kept, quiet=False):
    """True if it passes (or has no panel); prints a line per check."""
    try:
        px = read_png(path)
        m, rows = measure(px), measure_rows(px)
    except (ValueError, KeyError, zlib.error, IndexError) as e:
        print("%s: not measured (%s)" % (os.path.basename(path), e))
        return True, None
    if not m and not rows:
        if not quiet: print("%s: no panel, skipped" % os.path.basename(path))
        return True, None
    res = (checks(m, kept) if m else []) + (row_checks(rows) + outside_checks(px, rows) if rows else [])
    ok = all(r[2] for r in res)
    if not quiet:
        what = ["%s, glass %s, widget %s" % (m["place"], m["glass"], m["content"])] if m else []
        if rows: what.append("notifications, glass %s, %d whole" % (rows["glass"], len(rows["rows"])))
        print("%s: %s (%s)" % (os.path.basename(path), "centred" if ok else "OFF CENTRE", "; ".join(what)))
        for n, what, good in res:
            print("  %-30s %-22s %s" % (n, what, "ok" if good else "OFF"))
    return ok, res


def battery():
    kept = kept_offsets()
    good = source_battery()
    ok, _ = report(os.path.join(ROOT, "images", "start_screen.png"), kept)
    if not ok:
        good = False
    misses = json.load(open(os.path.join(ROOT, "tests", "centring", "misses.json")))
    for miss in misses:
        path = os.path.join(ROOT, "tests", "centring", miss["file"])
        px = read_png(path)
        m, rows = measure(px), measure_rows(px)
        res = {n: g for n, _, g in (checks(m, kept) if m else []) + (row_checks(rows) + outside_checks(px, rows) if rows else [])}
        for name in miss["must_fail"]:
            if res.get(name, True):
                print("centring check no longer catches %s: %s (%s)" % (miss["file"], name, miss["why"]))
                good = False
            else:
                print("still caught: %s, %s" % (miss["file"], name))
        for name in miss.get("must_pass", []):   # what is right in it, so nothing right is failed
            if not res.get(name, False):
                print("centring check fails what is right in %s: %s" % (miss["file"], name))
                good = False
    print("centring: " + ("all centred" if good else "FAILED"))
    return good


if __name__ == "__main__":
    args = sys.argv[1:]
    if args == ["--battery"]:
        sys.exit(0 if battery() else 1)
    if not args:
        print(__doc__)
        sys.exit(2)
    kept = kept_offsets()
    sys.exit(0 if all([report(p, kept)[0] for p in args]) else 1)

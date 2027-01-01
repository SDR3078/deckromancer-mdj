#!/usr/bin/env python3
"""screens_faults.py — the picture book's test tested, for tests/screens.py (FINDINGS Addenda 103 and 104): faults painted into finished pictures.

Each fault is one a DJ would see: a wrong number, a mark that is missing or off, a message over a row. "The picture" has to find every one
of them, and "the second look" every one that changes a value, and to name it. A colour alone changes no value: that is the picture's."""
import screens_pic as pic
import screens_read as read
from screens_pic import W, rgb565

GROUND, BAR, DARK, LIT = rgb565(6, 6, 10), rgb565(24, 24, 34), rgb565(0, 0, 0), rgb565(255, 255, 255)
QUIET, MESSAGE = rgb565(160, 160, 180), rgb565(255, 220, 80)


class Paint:
    """a copy of a picture that can be painted over"""

    def __init__(self, pixels):
        self.pixels = list(pixels)

    def fill(self, x, y, w, h, colour):
        for row in range(y, y + h):
            self.pixels[row * W + x:row * W + x + w] = [colour] * w

    def text(self, font, x, y, text, ink, ground):
        """a text in the player's own letters, its cells cleared first"""
        self.fill(x, y, len(text) * font.w, font.h, ground)
        for i, letter in enumerate(text):
            for row, bits in enumerate(font.shapes[letter]):
                for column in range(font.w):
                    if bits >> font.w - 1 - column & 1:
                        self.pixels[(y + row) * W + x + i * font.w + column] = ink

    def move(self, x, y, w, h, dx, dy):
        """a piece of the picture copied to another place"""
        rows = [self.pixels[(y + r) * W + x:(y + r) * W + x + w] for r in range(h)]
        for r, row in enumerate(rows):
            self.pixels[(y + dy + r) * W + x + dx:(y + dy + r) * W + x + dx + w] = row

    def recolour(self, old, new):
        self.pixels = [new if p == old else p for p in self.pixels]


def mark_column(picture):
    """the column of hot cue D's mark in the big waveform"""
    colour = rgb565(*read.stick.RED)
    return next(x for x in range(W) if all(picture.pixels[y * W + x] == colour for y in range(60, 140)))


def without_mark(p):
    x = mark_column(p)
    p.move(x + 6, 46, 10, 104, -10, 0)


def mark_moved(p):
    x = mark_column(p)
    p.move(x - 5, 46, 11, 104, 2, 0)
    p.move(x - 9, 46, 2, 104, 4, 0)


def playhead_moved(p):
    p.move(W // 2 - 2, 46, 4, 104, 2, 0)


def slip_column(picture):
    """the first column of the white mark in the small waveform: where the track is behind a slip"""
    return next(x for x in range(W) if all(picture.pixels[y * W + x] == LIT for y in range(160, 200)))


def rows_swapped(p):
    p.move(0, 45, W, 14, 0, 14)
    p.move(0, 31, W, 14, 0, 14)


def message_over_row(p):
    p.fill(0, 24, W, 16, DARK)
    p.text(read.MEDIUM, 6, 24, "MY SETTINGS LOADED", MESSAGE, DARK)


def lamp_moved(p):
    """the lit lamp and the one after it change places"""
    lit = next(i for i in range(4) if p.pixels[262 * W + 255 + 13 * i] == rgb565(255, 80, 80))
    p.fill(250 + 13 * lit, 260, 11, 6, rgb565(50, 50, 60))
    p.fill(250 + 13 * ((lit + 1) % 4), 260, 11, 6, rgb565(255, 80, 80))


# (the fault, the screen it is painted into, the painting, what the second look has to name; None: the picture's alone)
FAULTS = [
    ("one pixel", "playing", lambda p: p.fill(200, 250, 1, 1, LIT), None),
    ("the BPM halved", "playing", lambda p: p.text(read.BIG, 378, 0, " 62.00", LIT, GROUND), "the BPM"),
    ("another key", "playing", lambda p: p.text(read.SMALL, 372, 33, "BPM   Em   +0.00%", QUIET, GROUND), "the key"),
    ("the time a second behind", "playing", lambda p: p.text(read.BIG, 6, 236, "01:15", LIT, GROUND), "the time in ms"),
    ("REMAIN for ELAPSED", "playing", lambda p: p.text(read.SMALL, 6, 222, "REMAIN ", QUIET, GROUND), "the word over the time"),
    ("a cue mark missing", "playing", without_mark, "hot cue D in the big waveform"),
    ("a cue mark two pixels off", "playing", mark_moved, "hot cue D in the big waveform"),
    ("another letter on a cue mark", "playing", lambda p: p.text(read.SMALL, mark_column(p) - 2, 46, "E", DARK, rgb565(*read.stick.RED)), "the letter on hot cue D"),
    ("the playhead two pixels off", "playing", playhead_moved, "the playhead's columns"),
    ("no big waveform", "playing", lambda p: p.fill(0, 46, W, 104, rgb565(8, 8, 12)), "the big waveform"),
    ("the title cut", "loaded", lambda p: p.fill(114, 3, 100, 16, GROUND), "the title"),
    ("another hot cue's colour", "loaded", lambda p: p.move(334, 238, 24, 18, -56, 0), "hot cue B in the row"),
    ("the beat lamp one on", "loop", lamp_moved, "the beat lamp"),
    ("the first beat's lamp before it", "loaded", lamp_moved, "the beat lamp"),
    ("the track's mark of a slip missing", "slip_pause", lambda p: p.move(300, 160, 4, 40, slip_column(p) - 301, 0), "SLIP's mark for the track"),
    ("PAUSE for END", "track_over", lambda p: p.text(read.SMALL, 250, 206, "PAUSE", rgb565(255, 120, 80), GROUND), "PLAY, PAUSE or END"),
    ("the loop's length", "loop", lambda p: p.text(read.SMALL, 280, 220, "8", rgb565(255, 140, 0), GROUND), "the loop"),
    ("NO USB missing", "stick_removed", lambda p: p.fill(440, 220, 36, 12, GROUND), "NO USB"),
    ("two rows swapped", "usb_playlist", rows_swapped, "row 3 of the list"),
    ("a message over a row", "usb_tracks", message_over_row, "row 1 of the list"),
    ("a message missing", "link_top", lambda p: p.fill(0, 0, W, 16, BAR), "the message over the top bar"),
    ("the bright row one on", "link_tracks", lambda p: p.move(300, 17, 90, 14, 0, 14), "the selected rows"),
    ("LINK LOST in grey", "link_lost", lambda p: p.recolour(rgb565(255, 90, 90), rgb565(200, 200, 220)), None),
    ("a number for a BPM that is not there", "plain_half", lambda p: p.text(read.BIG, 378, 0, "  0.00".replace(" ", "-"), LIT, GROUND), "the BPM"),
    ("no playhead without an analysis", "plain_half", lambda p: p.fill(W // 2 - 1, 160, 480 - W // 2, 40, rgb565(12, 12, 16)), "the playhead in the small strip"),
    ("a waveform made up", "plain_half", lambda p: p.fill(60, 80, 100, 30, rgb565(255, 160, 40)), "the columns of the big strip"),
    ("Ä after the Z", "list_accents", lambda p: p.move(0, 45, W, 14, 0, -14), "row 2 of the list"),
    ("a question mark for a Russian letter", "title_russian", lambda p: p.text(read.MEDIUM, 90, 3, "?", LIT, GROUND), "the title"),
    ("a cue's name cut", "title_greek", lambda p: p.fill(368, 47, 60, 12, rgb565(8, 8, 12)), "the name of the memory cue"),
]


def run(drawn):
    """each fault in its picture; the lines for the report: (right?, the fault, what found it, why not)"""
    lines = []
    for name, screen, paint, value in FAULTS:
        one, painted = drawn[screen], Paint(drawn[screen].pixels)
        paint(painted)
        different = pic.changed_box(one.pixels, painted.pixels) is not None
        wrong = read.second_look(screen, painted.pixels, one.moment).wrong
        named = [w for w in wrong if value and w.startswith(value)]
        right = different and (bool(named) if value else not wrong)
        found = 'the picture, and the second look: "%s"' % named[0] if named else "the picture alone, as it should be"
        why = "the picture %s; the second look says %s" % ("differs" if different else "is the same", "; ".join(wrong) or "nothing")
        lines.append((right, "a fault, %s (%s)" % (name, screen), found, why))
    return lines

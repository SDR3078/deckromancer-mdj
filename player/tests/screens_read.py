#!/usr/bin/env python3
"""screens_read.py — the second look at a picture, for tests/screens.py (FINDINGS Addendum 103): it does not know the approved pictures.

It reads what is drawn at its place, the texts by the player's own letters, the marks and lines by their colour and column, and compares
each with what the player knew at that moment (screens_sim.Moment) and with what is on the stick (screens_stick). So a wrong number is
found on a new picture too. Where a mark or a line has to stand is worked out here, from times and lengths, with a pixel to spare."""
import math
import os
import re
import sys
import unicodedata
from collections import Counter
from dataclasses import replace

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import screens_stick as stick                               # noqa: E402
from screens_pic import H, W, rgb565, rgb888                # noqa: E402
from text_order import places                               # noqa: E402 (the order of the lists)

BEAT_ROOM = 0.6                                             # the count to the next cue is in whole beats
BIG_WAVE, SMALL_WAVE = (46, 150), (160, 200)                # the rows of the two waveforms
PART_NAME, ZOOM = 56, 432                                   # over the big waveform: the tune's part up to here, the zoom from here
WAVE_MIDDLE, WAVE_ROOM = 98, 51                             # the big waveform's middle row, and how high its loudest column is
HEIGHT_READ = 46                                            # heights are read as far as the bar of a loop at the bottom
UNREADABLE = "\ufffd"
TITLE_BYTES, ARTIST_BYTES = 95, 47                          # what the player keeps of a title and an artist (mdj_library.h)
NO_BPM = "---.--"                                           # what stands there for a track without one
ONE_DRAWING = str.maketrans("ȘșȚț", "ŞşŢţ")                 # Romanian's comma and Turkish's cedilla
CATEGORIES = ["TRACK", "PLAYLIST"]
LIST_ROWS = 18


# ---- the letters ----
class Font:
    """one of the player's fonts: the pixels of a letter -> the letter"""

    def __init__(self, text, name):
        self.w, self.h = (int(n) for n in name.split("x"))
        table = re.search(r"font_%s\[\d+\]\[\d+\] = \{\n(.*?)\n\};" % name, text, re.S).group(1)
        size = (self.w + 7) // 8
        self.letters, self.shapes = {}, {}
        for row in table.splitlines():
            numbers, label = re.fullmatch(r"  \{(.*)\}, /\* (.+) \*/", row).groups()
            letter = label if len(label) == 1 else chr(int(label[2:], 16))
            data = bytes(int(b, 16) for b in numbers.split(","))
            shape = tuple(int.from_bytes(data[i:i + size], "big") >> size * 8 - self.w for i in range(0, len(data), size))
            self.shapes[letter] = shape
            self.letters.setdefault(shape, letter)
        blank = (0,) * self.h                                   # (the big font has no space of its own: nothing is drawn for one)
        self.shapes.setdefault(" ", blank)
        self.letters.setdefault(blank, " ")

    def drawn(self, text):
        """a text as this font shows it: "?" for a letter it does not have, one name for two letters that look the same"""
        text = unicodedata.normalize("NFC", text).translate(ONE_DRAWING)
        return "".join(self.letters[self.shapes.get(c, self.shapes["?"])] for c in text)


def load_fonts():
    with open(os.path.join(HERE, "..", "src", "common", "mdj_fonts.h"), encoding="utf-8") as f:
        text = f.read()
    return Font(text, "6x12"), Font(text, "8x16"), Font(text, "16x32")


SMALL, MEDIUM, BIG = load_fonts()


# ---- a picture that can be read ----
class Screen:
    def __init__(self, pixels):
        self.pixels = pixels

    def at(self, x, y):
        return self.pixels[y * W + x]

    def text(self, font, x, y, cells, ink=None):
        """the text in a row of cells from (x, y): everything that is not the ground, or only what is of the colour ink. A row of
        pixels that is all one colour is empty, whatever the colour"""
        cells = min(cells, (W - x) // font.w)
        rows = [self.pixels[(y + i) * W + x:(y + i) * W + x + cells * font.w] for i in range(font.h)]
        ground = Counter(p for r in rows for p in r).most_common(1)[0][0]
        lit = [[p == ink if ink is not None else p != ground for p in r] if len(set(r)) > 1 else [False] * len(r) for r in rows]
        out = ""
        for c in range(cells):
            lines = tuple(int("".join("1" if b else "0" for b in r[c * font.w:(c + 1) * font.w]), 2) for r in lit)
            out += font.letters.get(lines, UNREADABLE)
        return out.rstrip()

    def text_right(self, font, right, y, cells):
        """a text that ends at the column right"""
        return self.text(font, right - cells * font.w, y, cells).strip()

    def uprights(self, x0, x1, rows):
        """the columns from x0 to x1 that are one colour over all the rows: the marks and lines of a waveform; {column: colour}"""
        out = {}
        for x in range(max(0, x0), min(W, x1 + 1)):
            column = {self.at(x, y) for y in range(*rows)}
            if len(column) == 1:
                out[x] = column.pop()
        return out

    def ground(self, x, y, w, h):
        return Counter(self.at(i, j) for j in range(y, y + h) for i in range(x, x + w)).most_common(1)[0][0]


# ---- the comparison ----
class Look:
    """collects what was read and what the player knows; the wrong ones become the sentences of a failure"""

    def __init__(self):
        self.count = 0
        self.wrong = []
        self.seen = {}                                      # what each value reads on this picture

    def same(self, what, screen, known):
        self.true(what, screen == known, screen, known)

    def near(self, what, screen, known, room):
        """a number on the screen and the true one, with the room its last digit or its pixel needs"""
        self.true(what, screen is not None and abs(screen - known) <= room, screen, round(known, 3))

    def true(self, what, right, screen, known):
        self.count += 1
        self.seen[what] = shown(screen)
        if not right:
            self.wrong.append("%s: the screen has %s, the player knows %s" % (what, shown(screen), shown(known)))


def shown(value):
    """a value in the words of a failure"""
    if value in (None, ""):
        return "nothing"
    if isinstance(value, str):
        unreadable = value.count(UNREADABLE) > len(value.replace(" ", "")) / 3
        return "no text that can be read" if unreadable else '"%s"' % value
    return str(value)


def number(pattern, text):
    """the number a text holds at the pattern's group, None without one"""
    m = re.search(pattern, text)
    return float(m.group(1)) if m else None


def cut(text, size):
    """a text as the player keeps it: that many bytes, whole letters"""
    return text.encode("utf-8")[:size].decode("utf-8", "ignore")


# ---- the deck ----
def read_deck(screen, now, look):
    read_head(screen, now, look)
    read_time(screen, now, look)
    read_state(screen, now, look)
    read_pads(screen, now, look)
    if now.track.analysed:
        read_big_wave(screen, now, look)
        read_small_wave(screen, now, look)
        read_beat(screen, now, look)
        read_next_cue(screen, now, look)
    else:
        read_no_waves(screen, now, look)


def read_head(screen, now, look):
    """title, artist, BPM, key and tempo"""
    track = now.track
    pitch = now.deck["pitch"] / 65536
    title = MEDIUM.drawn(cut(track.title, TITLE_BYTES))
    if len(title) * MEDIUM.w <= 286:
        look.same("the title", screen.text(MEDIUM, 50, 3, 35), title)
    else:
        parts = [screen.text(MEDIUM, 50 + shift, 3, 34) for shift in range(MEDIUM.w)]
        look.true("the title that scrolls", any(len(p) > 20 and p in title for p in parts), max(parts, key=lambda p: -p.count(UNREADABLE)), title)
    look.same("the artist", screen.text(SMALL, 50, 21, 47), SMALL.drawn(cut(track.artist, ARTIST_BYTES)).rstrip())
    bpm = screen.text_right(BIG, 474, 0, 6)
    if track.bpm100:
        look.near("the BPM", number(r"^(\d+\.\d\d)$", bpm), track.bpm100 * pitch / 100, 0.0101)
    else:
        look.same("the BPM", bpm, NO_BPM)
    line = screen.text_right(SMALL, 474, 33, 26)
    key = re.search(r"^BPM   (\S+)   [+-]", line)
    look.same("the key", key.group(1) if key else line, sounding_key(track.key, now.deck["key"]))
    look.near("the tempo in percent", number(r"([+-]\d+\.\d\d)%$", line), (pitch - 1) * 100, 0.0101)


def sounding_key(key, shift):
    """the key as the deck shows it: the track's, and with KEY SHIFT the one that sounds"""
    minors = ["Cm", "C#m", "Dm", "Ebm", "Em", "Fm", "F#m", "Gm", "Abm", "Am", "Bbm", "Bm"]
    if not key:
        return "--"
    return key + (">" + minors[(minors.index(key) + shift) % 12] if shift else "")


def read_time(screen, now, look):
    """the time and its word, ELAPSED or REMAIN"""
    look.same("the word over the time", screen.text(SMALL, 6, 222, 7), "ELAPSED" if now.elapsed else "REMAIN")
    text = screen.text(BIG, 6, 236, 10)
    m = re.fullmatch(r"(-?)(\d\d):(\d\d)\.(\d\d\d)", text)
    frames = now.heard if now.elapsed else stick.sound_frames() - now.heard
    ms = None if not m else (int(m.group(2)) * 60 + int(m.group(3))) * 1000 + int(m.group(4))
    look.near("the time in ms", ms, frames * 1000 / stick.RATE, 1)
    look.same("the sign of the time", text[:1] == "-", not now.elapsed)


def read_state(screen, now, look):
    """the words of the deck's state, each at its own place"""
    deck = now.deck
    over = deck["pos"] >= stick.sound_frames() - 2                               # (no session's DJ has paused a deck there)
    look.same("PLAY, PAUSE or END", screen.text(SMALL, 250, 206, 5), "PLAY" if deck["playing"] else "END" if over else "PAUSE")
    look.same("MASTER TEMPO", screen.text(SMALL, 300, 206, 12), "MASTER TEMPO" if now.master_tempo else "")
    look.same("SLIP", screen.text(SMALL, 400, 206, 4), "SLIP" if deck["slip"] else "")
    state = "MASTER" if deck["master"] else "BPM SYNC" if now.nudged else "SYNC" if deck["sync"] else ""
    left, cells = (428, 8) if now.nudged else (436, 6)
    look.same("MASTER, SYNC or BPM SYNC", screen.text(SMALL, left, 206, cells).strip(), state)
    look.same("QUANTIZE", screen.text(SMALL, 380, 220, 8), "QUANTIZE" if now.quantize else "")
    look.same("NO USB", screen.text(SMALL, 440, 220, 6), "" if now.stick_in else "NO USB")
    look.same("the loop", screen.text(SMALL, 250, 220, 18), loop_words(now))
    if now.message:
        look.same("the message", screen.text(SMALL, 6, 207, 39), now.message)
    else:
        look.same("the LINK line", screen.text(SMALL, 100, 206, 23), link_words(now))


def link_words(now):
    if now.remote:
        return "FROM MDJ sim"
    return "LINK MDJ sim" if now.link_heard and not now.deck["master"] and not now.deck["sync"] else ""


def loop_words(now):
    deck = now.deck
    if not deck["loop"]:
        return "RELOOP" if deck["loop_out"] != 0xFFFFFFFF else "LOOP  --"
    beats = round((deck["loop_out"] - deck["loop_in"]) * now.track.bpm100 / (6000 * stick.RATE))
    return "LOOP %d beat%s" % (beats, "" if beats == 1 else "s")


def cue_rgb(cue, now):
    """the colour of a cue; with rekordbox's HOT CUE COLOR off the hot cues are green and the loops orange"""
    if not cue.hot:
        return stick.MEMORY_LOOP_RGB if cue.loop else stick.MEMORY_RGB
    return cue.rgb if now.cue_colours else stick.ORANGE if cue.loop else stick.GREEN


def read_pads(screen, now, look):
    """the row of the eight hot cues: each one's colour, the four the buttons drive bright, with a line under them"""
    cues = {c.hot - 1: c for c in now.track.cues if c.hot}
    for i in range(8):
        name = "ABCDEFGH"[i]
        live = i // 4 == now.bank
        box = screen.ground(250 + 28 * i, 238, 24, 18)
        if i in cues:
            r, g, b = cue_rgb(cues[i], now)
            known = rgb565(r, g, b) if live else rgb565(r // 3, g // 3, b // 3)
            look.same("hot cue %s in the row, its colour" % name, rgb888(box), rgb888(known))
        else:
            dim_grey = max(rgb888(box)) < 50
            look.true("hot cue %s in the row, its colour" % name, dim_grey, rgb888(box), "no such cue")
        look.same("the line under hot cue %s" % name, screen.at(260 + 28 * i, 257) == rgb565(255, 255, 255), live)


# ---- the two waveforms ----
def big_x(now, frame):
    """the column of a frame in the big waveform: the playhead stands in the middle"""
    return W / 2 + (frame - now.heard) * W * 1000 / (now.zoom_ms * stick.RATE)


def small_x(frame):
    return frame * W / stick.sound_frames()


def marks(now):
    """every line a cue has in a waveform: (its name, its frame, its colour)"""
    track = now.track
    out = []
    for cue in track.cues:
        colour = rgb565(*cue_rgb(cue, now))
        name = "hot cue " + "ABCDEFGH"[cue.hot - 1] if cue.hot else "the memory cue %s" % (cue.name or "at beat %d" % cue.beat)
        out.append((name, track.beat_frame(cue.beat), colour))
        if cue.loop:
            out.append(("the end of the loop of " + name, track.beat_frame(cue.beat + cue.loop), colour))
    return out


def nearest(columns, x):
    return min(columns, key=lambda c: abs(c - x), default=None)


def read_marks(screen, now, look, where, place, rows):
    """each cue's line at its place, the ones off the edge or on it left out; {the mark's name: its column}"""
    columns = {}
    for name, frame, colour in marks(now):
        x = place(frame)
        if 2 <= x <= W - 3:
            lines = screen.uprights(int(x) - 12, int(x) + 12, rows)
            found = [c for c, seen in lines.items() if seen == colour]
            columns[name] = nearest(found, x)
            look.near("%s in the %s waveform, its column" % (name, where), columns[name], x, 1)
    return columns


def read_letters(screen, look, columns):
    """the letter in the box on top of each hot cue's line; not where the part's name (CHORUS) or the zoom's lies over it"""
    for name, x in columns.items():
        if name.startswith("hot cue") and x is not None and PART_NAME + 4 < x < ZOOM - 5:
            look.same("the letter on " + name, screen.text(SMALL, x - 2, BIG_WAVE[0], 1, ink=0), name[-1])


def read_cue_names(screen, now, look, columns):
    """the name beside each memory cue's line, in the line's colour, 12 letters at most; not where another line or the zoom's words come into it"""
    for cue in now.track.cues:
        x = columns.get("the memory cue " + cue.name) if cue.name else None
        if x is None:
            continue
        shown_name = SMALL.drawn(cue.name)[:12].rstrip()
        end = x + 6 + len(shown_name) * SMALL.w
        if end < ZOOM and not [c for name, c in columns.items() if c is not None and x < c - 4 <= end]:
            look.same("the name of the memory cue " + cue.name, screen.text(SMALL, x + 6, BIG_WAVE[0] + 1, len(shown_name), ink=rgb565(*cue_rgb(cue, now))), shown_name)


def is_red(colour):
    """the playhead's red, also through the colour of a loop"""
    return colour >> 11 >= 25 and (colour >> 5 & 63) <= 27 and (colour & 31) <= 13


def read_big_wave(screen, now, look):
    look.same("the zoom", screen.text(SMALL, 474 - 7 * SMALL.w, 48, 7, ink=rgb565(120, 120, 140)), "ZOOM %gs" % (now.zoom_ms / 1000))
    rows = (BIG_WAVE[0] + 12, BIG_WAVE[1] - 5)
    lines = screen.uprights(W // 2 - 12, W // 2 + 13, rows)
    others = [big_x(now, frame) for _, frame, _ in marks(now)]
    red = [x for x, c in lines.items() if is_red(c) and all(abs(x - o) > 1 for o in others)]
    look.same("the playhead's columns", red, [W // 2, W // 2 + 1])
    columns = read_marks(screen, now, look, "big", lambda frame: big_x(now, frame), rows)
    read_letters(screen, look, columns)
    read_cue_names(screen, now, look, columns)
    read_heights(screen, now, look)


def read_heights(screen, now, look):
    """the big waveform is this track's at this place: its height below the middle, column by column, against the analysis on the stick"""
    shape = now.track.shape()
    free = free_columns(now)
    right = sum(drawn_height(screen, x) == known_height(now, shape, x) for x in free)
    enough = len(free) > 150 and right >= len(free) * 0.95
    look.true("the big waveform, columns as high as in the track's analysis", enough, "%d of %d" % (right, len(free)), "all of them")


def free_columns(now):
    """the columns of the big waveform with nothing over them: no mark, no playhead, no first beat of a bar, no loop"""
    lines = [W / 2]
    lines += [big_x(now, frame) for _, frame, _ in marks(now)]
    lines += [big_x(now, now.track.beat_frame(beat)) for beat in range(0, stick.BEATS, 4)]
    free = [x for x in range(W) if all(abs(x - line) >= 7 for line in lines)]
    if now.deck["loop"]:
        first = big_x(now, now.deck["loop_in"]) - 3
        last = big_x(now, now.deck["loop_out"]) + 3
        free = [x for x in free if not first <= x <= last]
    return free


def drawn_height(screen, x):
    """how far the waveform reaches below the middle in a column; -1: not even there"""
    height = -1
    while height < HEIGHT_READ and screen.at(x, WAVE_MIDDLE + height + 1) != rgb565(8, 8, 12):
        height += 1
    return height


def known_height(now, shape, x):
    """the same from the analysis: the loudest of the steps that fall in the column; nothing before the track and behind it"""
    width = now.zoom_ms * stick.STEPS / 1000 / W
    start = now.heard * stick.STEPS / stick.RATE + (x - W // 2) * width
    first = max(0, math.floor(start))
    last = max(0, math.floor(start + width))
    steps = shape[first:last]
    if not steps:
        return -1
    loudest = max(max(step) for step in steps)
    height = loudest * 4 * WAVE_ROOM // 127 if now.bands else loudest * WAVE_ROOM // 31
    return min(height, HEIGHT_READ)


def read_small_wave(screen, now, look):
    rows = (SMALL_WAVE[0] + 6, SMALL_WAVE[1] - 4)
    x = small_x(now.heard)
    if now.deck["slip"]:
        read_slip_marks(screen, now, look)
        return
    read_marks(screen, now, look, "small", small_x, rows)
    bright = [c for c, seen in screen.uprights(int(x) - 12, int(x) + 12, rows).items() if seen == rgb565(255, 255, 255)]
    if all(abs(small_x(f) - x) > 1.5 for _, f, _ in marks(now)):                # a mark on the same column hides it
        look.near("the playhead in the small waveform, its column", nearest(bright, x), x, 1)


def read_slip_marks(screen, now, look):
    """SLIP is on: where the music is, a yellow mark, and in a slip a white one where the track is behind it, each two columns wide. They lie
    over the cues' marks; those that stand clear of them are read as ever"""
    places = {"music": now.heard}
    if now.deck["slipping"]:
        places["track"] = min(now.deck["shadow"], stick.sound_frames() - 2)
    lines = screen.uprights(0, W - 1, SMALL_WAVE)
    columns = {}
    for name, ink in (("music", rgb565(255, 255, 0)), ("track", rgb565(255, 255, 255))):
        columns[name] = [c for c, seen in lines.items() if seen == ink]
        known = [min(int(small_x(places[name])), W - 2) + i for i in (0, 1)] if name in places else []
        look.same("SLIP's mark for the %s in the small waveform, its columns" % name, columns[name], known)
    covered = [c for found in columns.values() for c in found]
    clear = replace(now, track=replace(now.track, cues=[c for c in now.track.cues if all(abs(small_x(now.track.beat_frame(b)) - x) > 4
                                                                                        for b in (c.beat, c.beat + c.loop) for x in covered)]))
    read_marks(screen, clear, look, "small", small_x, (SMALL_WAVE[0] + 6, SMALL_WAVE[1] - 4))


# ---- the same two places for a track without an analysis ----
def read_no_waves(screen, now, look):
    """where the track is, in both strips, and that no waveform is made up for it"""
    rows = (BIG_WAVE[0] + 13, BIG_WAVE[1] - 20)
    columns = screen.uprights(0, W - 1, rows)
    look.same("the playhead's columns", [x for x, c in columns.items() if is_red(c)], [W // 2, W // 2 + 1])
    look.same("the columns of the big strip with anything else in them", W - len([c for c in columns.values() if c == rgb565(8, 8, 12) or is_red(c)]), 0)
    why = "NO WAVEFORM" if now.track.bpm100 else "NO REKORDBOX ANALYSIS"     # a track with a BPM was analysed: only its waveform is missing
    look.same("the words in the big strip", screen.text_right(SMALL, 474, 134, 25), why)
    x = small_x(now.heard)
    lines = screen.uprights(0, W - 1, (SMALL_WAVE[0] + 1, SMALL_WAVE[1] - 1))
    look.near("the playhead in the small strip, its column", next((c for c, seen in lines.items() if seen == rgb565(255, 255, 255)), None), x, 1)
    bar = [screen.at(c, (SMALL_WAVE[0] + SMALL_WAVE[1]) // 2) for c in range(W)]
    played, to_come = rgb565(40, 40, 54), rgb565(110, 110, 135)
    look.near("the bar's played part, how long", bar.count(played), x, 2)
    look.near("the bar's part to come, how long", bar.count(to_come), W - x, 2)
    minutes = [c for c in range(W) if screen.at(c, 153) in (rgb565(90, 90, 110), rgb565(200, 200, 220))]
    look.same("the minutes' marks", minutes, [int(small_x(m * 60 * stick.RATE)) for m in range(math.ceil(stick.sound_frames() / (60 * stick.RATE)))])


# ---- the beats ----
def beat_at(now):
    """the beat the DJ hears, with its part"""
    return (now.heard * 1000 / stick.RATE - stick.FIRST_BEAT_MS) * now.track.bpm100 / 6000000


def read_beat(screen, now, look):
    """the four lamps: the one of this beat. Before the first beat, which is a 1, the 4 is lit all the while, as on a CDJ; behind the last
    one of the analysis that one's"""
    beat = beat_at(now)
    if not 0.05 < beat % 1 < 0.95:
        return
    lit = [i + 1 for i in range(4) if screen.at(255 + 13 * i, 262) == rgb565(255, 80, 80)]
    look.same("the beat lamp", lit, [4 if beat < 0 else min(int(beat), stick.BEATS - 1) % 4 + 1])


def read_next_cue(screen, now, look):
    """NEXT CUE: bars and beats to the next memory cue"""
    ahead = [c.beat - beat_at(now) for c in now.track.cues if not c.hot and now.track.beat_frame(c.beat) > now.heard]
    text = screen.text(SMALL, 100, 222, 15)
    m = re.fullmatch(r"NEXT CUE  (\d+)\.(\d)", text)
    if ahead:
        look.near("the beats to the next memory cue", int(m.group(1)) * 4 + int(m.group(2)) if m else None, min(ahead), BEAT_ROOM)
    else:
        look.same("NEXT CUE", text, "")


# ---- the browser ----
def library_of(now):
    """the tracks and the playlists of the source the browser shows, from the stick itself"""
    tracks, lists = stick.STICKS["link" if now.browser["browser"] == "LINK" else now.stick]
    return tracks(), lists


def list_of(now):
    """the rows the browser has, from the stick itself: (tracks or playlists, the bar's words)"""
    tracks, lists = library_of(now)
    level = now.browser["level"]
    if level == "tracks":
        return sorted(tracks, key=lambda t: (places(t.title), t.id)), "BROWSE  TITLE"
    if level == "playlists":
        return level_of(lists, now.browser["playlist"])
    name, ids = stick.tree_of(lists)[now.browser["playlist"] - 1][3:]
    by_id = {t.id: t for t in tracks}
    return [by_id[i] for i in ids], "PLAYLIST  " + SMALL.drawn(name)


def level_of(lists, folder):
    """what is in a folder of the playlists, by its number, or at the top (0), and the bar's words"""
    rows = stick.tree_of(lists)
    here = [(name, holds) for _, parent, _, name, holds in rows if parent == folder]
    return here, "PLAYLISTS" + ("  " + SMALL.drawn(rows[folder - 1][3]) if folder else "")


def list_row(name, holds):
    """a row of the playlists: a folder's mark, its name, how much is in it"""
    if isinstance(holds, list):
        return ["[+] " + SMALL.drawn(name), "%d item%s" % (len(holds), "" if len(holds) == 1 else "s")]
    return ["    " + SMALL.drawn(name), "%d tracks" % len(holds)]


def track_row(track):
    """a track's row, each column as much as fits in it"""
    bpm = "%d.%02d" % divmod(track.bpm100, 100) if track.bpm100 else NO_BPM
    return [SMALL.drawn(track.title)[:38].rstrip(), SMALL.drawn(track.artist)[:24].rstrip(), track.key, bpm]


def read_track_row(screen, y, cover):
    title = screen.text(SMALL, 22, y, 36) if cover else screen.text(SMALL, 6, y, 38)
    return [title, screen.text(SMALL, 246, y, 24), screen.text(SMALL, 399, y, 5), screen.text_right(SMALL, 474, y, 7)]


def read_browser(screen, now, look):
    state = now.browser
    link = "LINK MDJ sim" if state["browser"] == "LINK" else ""
    if not state["library"]:
        read_no_library(screen, now, look, link)
    elif state["info"]:
        read_info(screen, now, look, link)
    elif state["level"] == "top":
        read_bar(screen, now, look, link or "USB", "%d/2" % (state["sel"] + 1))
        for i, word in enumerate(CATEGORIES):
            look.same("row %d of the first level" % (i + 1), screen.text(MEDIUM, 12, 18 + 20 * i, 12), word)
            look.same("row %d of the first level selected" % (i + 1), is_selected(screen, 18 + 20 * i), i == state["sel"])
    else:
        read_list(screen, now, look, link)


def is_selected(screen, y):
    return screen.ground(300, y, 60, 10) == rgb565(0, 70, 140)


def read_bar(screen, now, look, words, count=None):
    """the top bar: which list it is and the row's number; or the message that lies over it"""
    if now.message:
        look.same("the message over the top bar", screen.text(MEDIUM, 6, 0, 58), now.message)
        return
    look.same("the top bar", screen.text(SMALL, 6, 2, 60), words)
    if count:
        look.same("the row's number", screen.text_right(SMALL, 474, 2, 9), count)


def read_list(screen, now, look, link):
    """the rows of a list: the ones around the selected row, in the stick's own order"""
    rows, words = list_of(now)
    read_bar(screen, now, look, (link + "  " if link else "") + words, "%d/%d" % (now.browser["sel"] + 1, len(rows)))
    selected = [r for r in range(LIST_ROWS) if is_selected(screen, 18 + 14 * r)]
    look.same("the selected rows", len(selected), 1)
    top = now.browser["sel"] - (selected[0] if selected else 0)
    for r in range(LIST_ROWS):
        y, known = 18 + 14 * r, rows[top + r] if 0 <= top + r < len(rows) else None
        if known is None:
            seen = [screen.text(SMALL, 6, y, 70)]
            known = [""]
        elif now.browser["level"] == "playlists":
            seen = [screen.text(SMALL, 6, y, 44), screen.text_right(SMALL, 474, y, 10)]
            known = list_row(*known)
        else:
            cover = known.cover and r in selected
            seen, known = read_track_row(screen, y, cover), track_row(known)
        look.same("row %d of the list" % (r + 1), " | ".join(seen), " | ".join(known))


def read_info(screen, now, look, link):
    """the source's info: how much is on the stick, and since when"""
    tracks, lists = library_of(now)
    known = ["TRACKS      %d" % len(tracks), "PLAYLISTS   %d" % len(stick.tree_of(lists)), "UPDATED     2026-07-01"] + (["PLAYER      MDJ sim"] if link else [])
    read_bar(screen, now, look, (link or "USB") + "  INFO")
    for i, line in enumerate(known):
        look.same("line %d of the info" % (i + 1), screen.text(MEDIUM, 24, 40 + 26 * i, 40), line)


def read_no_library(screen, now, look, link):
    """a source with nothing to show, and why"""
    read_bar(screen, now, look, link or "USB")
    why = "LINK LOST" if now.browser["lost"] else "LIBRARY FILE DAMAGED: NO TRACK LEFT" if now.stick in stick.CUT else "INSERT A USB STICK"
    look.same("the reason in the middle", screen.text(MEDIUM, (W - len(why) * MEDIUM.w) // 2, 124, len(why)), why)


def read_empty(screen, now, look):
    """the deck screen without a track"""
    look.same("what to do now", screen.text(MEDIUM, 6, 6, 55), "Turn BROWSE to pick a track" if now.browser["library"] else "Insert a rekordbox USB stick")
    look.same("the message", screen.text(MEDIUM, 6, 206, 58), now.message)


def second_look(name, pixels, now):
    """everything read off one picture"""
    screen = Screen(pixels)
    look = Look()
    if name == "loading":
        look.same("the word in the middle", screen.text(MEDIUM, (W - 7 * MEDIUM.w) // 2, H // 2 - 8, 7), "LOADING")
    elif now.browser["screen"] == "browse":
        read_browser(screen, now, look)
    elif now.track:
        read_deck(screen, now, look)
    else:
        read_empty(screen, now, look)
    return look

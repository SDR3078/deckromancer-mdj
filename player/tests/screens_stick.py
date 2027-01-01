#!/usr/bin/env python3
"""screens_stick.py — the sticks the pictures of the screens are drawn from (tests/screens.py; FINDINGS Addenda 103 and 104).

Nothing here is of anyone's library: the names are made up, the sound is testdata's synthetic track repeated, the analysis and
the cover are worked out below. Whole numbers only, so every machine writes the same bytes. What a track holds (its cues, beats,
waveform, key) is kept in Track, and the test compares the screen with that, not with what the player says of itself.

    python3 -I -B tests/screens_stick.py OUT_DIR      the sticks, to look at them: OUT_DIR/own, OUT_DIR/link and OUT_DIR/letters"""
import os
import struct
import sys
import unicodedata
from dataclasses import dataclass, field

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bigpdb                                   # noqa: E402 (the export's pages)
import synth_stick                              # noqa: E402 (the export's rows)

RATE = 44100
STEPS = 150                                     # the waveform's steps a second, rekordbox's
ROUNDS = 15                                     # the synthetic sound's 12 s, that many times: three minutes
SOUND = "/Contents/SYNTH/synth.mp3"
BROKEN = "/Contents/SYNTH/broken.flac"
EXPORT_DATE = 1782907200                        # 2026-07-01 12:00 UTC: the info screen shows the export's date
FIRST_BEAT_MS = 60

GREEN, ORANGE = (0x1A, 0xFF, 0x00), (0xFF, 0x8C, 0x00)      # rekordbox's own colours of a hot cue and of a loop
BLUE, RED, YELLOW = (0x30, 0x5A, 0xFF), (0xFF, 0x12, 0x7B), (0xE0, 0xC8, 0x00)
MEMORY_RGB, MEMORY_LOOP_RGB = (255, 70, 50), (255, 140, 0)  # the marks of the memory cues, a CDJ's look

# the parts of the made-up tune: (rekordbox's phrase kind, its name, beats, kick, hat, pad), loudness 0-31
PARTS = [(1, "INTRO", 64, 24, 8, 4), (2, "UP", 32, 24, 14, 12), (5, "CHORUS", 64, 31, 18, 16), (3, "DOWN", 48, 0, 6, 20),
         (2, "UP", 32, 18, 14, 14), (5, "CHORUS", 64, 31, 18, 16), (6, "OUTRO", 64, 22, 10, 3)]
BEATS = sum(p[2] for p in PARTS)


@dataclass
class Cue:
    """a hot cue (hot: 1 for A to 8 for H) or a memory cue (hot: 0) on a beat; a loop when it has a length"""
    hot: int
    beat: int
    loop: int = 0
    rgb: tuple = None
    name: str = ""
    ms: tuple = None                                        # a loop that is not on its beats: where it begins and ends, in ms


@dataclass
class Track:
    """a row of the export and, with analysed, the analysis beside it"""
    id: int
    title: str
    artist: str
    key: str
    bpm100: int
    cover: bool = False
    analysed: bool = False
    cues: list = field(default_factory=list)
    apart: bool = False                                     # its title with each accent apart from its letter, as a Mac writes a file's name
    broken: bool = False                                    # its sound file is a FLAC of zeros
    too_big: bool = False                                   # its analysis files are there, each a byte longer than the player takes

    def beat_ms(self, beat):
        return FIRST_BEAT_MS + beat * 6000000 // self.bpm100

    def beat_frame(self, beat):
        """the frame of a beat: the analysis has whole milliseconds, the player turns them into frames"""
        return self.beat_ms(beat) * RATE // 1000

    def shape(self):
        """the made-up sound, STEPS a second: the kick on the beat, the hat between, the pad under them; each 0-31"""
        out = []
        noise = 1
        total = sound_frames() * STEPS // RATE
        for i in range(total):
            q = max(0, (i * 1000 // STEPS - FIRST_BEAT_MS) * self.bpm100 * 1024 // 6000000)
            beat, phase = divmod(q, 1024)
            kick, hat, pad = part_of(beat)[3:]
            noise = noise * 1103515245 + 12345 & 0x7FFFFFFF
            swing = abs(i % 1000 - 500)
            low = kick * (1024 - phase) ** 2 >> 20
            high = hat * (1024 - (phase + 512) % 1024) ** 2 >> 20
            mid = pad * (600 + swing) // 1100
            out.append((min(31, low + (noise >> 16) % 2), min(31, mid + (noise >> 18) % 3), min(31, high + (noise >> 20) % 2)))
        return out


def part_of(beat):
    """the part of the tune a beat is in; the last one past the end"""
    for part in PARTS:
        if beat < part[2]:
            return part
        beat -= part[2]
    return PARTS[-1]


# ---- the tracks ----
MARKED = [Cue(1, 0, rgb=GREEN), Cue(2, 64, rgb=BLUE), Cue(3, 152, loop=4, rgb=ORANGE), Cue(4, 160, rgb=RED), Cue(5, 240, rgb=YELLOW),
          Cue(0, 32), Cue(0, 158, name="DROP"), Cue(0, 300, loop=8)]
LONG_TITLE = "SYNTH TRACK 02 WITH A TITLE MUCH TOO LONG FOR THE SCREEN (EXTENDED TEST VERSION)"
LONG_ARTIST = "SYNTH ARTIST B, SYNTH ARTIST C, SYNTH ARTIST D AND ALL THE OTHERS OF THE TEST"
KEYS = ["Am", "Em", "F#m", "C", "Bb", "Dm", "G", "8A"]


def plain(number, word):
    """one of the tracks that only fill the list; number 22 has a cover"""
    title, artist = "SYNTH %s %02d" % (word, number), "SYNTH ARTIST %s" % "ABCD"[number % 4]
    return Track(number, title, artist, KEYS[number * 5 % len(KEYS)], 9800 + number * 337, cover=number == 22)


def own_tracks():
    special = [Track(1, "SYNTH TRACK 01", "SYNTH ARTIST A", "Am", 12400, cover=True, analysed=True, cues=MARKED),
               Track(2, LONG_TITLE, LONG_ARTIST, "F#m", 12850, analysed=True, cues=MARKED[:2]),
               Track(3, "SYNTH TRÄCK 03 éèêñçø", "SYNTH ÅRTIST Ü", "C", 12600),
               Track(4, "SYNTH ТРЕК 04", "SYNTH ARTIST C", "Bb", 13000),
               Track(5, "SYNTH TRACK 05 NOT ANALYSED", "SYNTH ARTIST D", "", 0)]
    return special + [plain(n, "TRACK") for n in range(6, 25)]


def link_tracks():
    first = Track(1, "SYNTH LINK 01", "SYNTH ARTIST E", "Em", 12600, cover=True, analysed=True, cues=[Cue(1, 0, rgb=GREEN), Cue(2, 96, rgb=RED)])
    return [first] + [plain(n, "LINK") for n in range(2, 13)]


OWN_LISTS = [("SYNTH LIST A", (1, 2, 9, 3, 7, 4, 20)), ("SYNTH LIST B", (14, 6, 8)), ("SYNTH LIST C", tuple(range(10, 22))),
             ("SYNTH FOLDER", [("SYNTH LIST D", (5, 12)), ("SYNTH FOLDER 2", [("SYNTH LIST E", (3, 4, 6))])])]
LINK_LISTS = [("SYNTH LINK LIST", (1, 5, 3, 8))]

# ---- names in Latin, Greek and Cyrillic letters: Polish, Czech and Turkish without an analysis, Russian and Greek with one; then short ones that show the order ----
ORDER = """Synth Ala|Synth Äle|Synth Ali|Synth Ålo|Synth Cha|Synth Čhe|Synth Çhi|Synth Ela|Synth Éle|Synth Ęli|Synth Ola|Synth Øle|Synth Őli|Synth Strassa|Synth Straße|
Synth Strassi|Synth Țale|Synth Þola|Synth Ūle|Synth Zala|Synth Žale|Συνθ Άλα|Συνθ Ζάλα|Синт Ґала|Синт Ела|Синт Ёле|Синт Ели|Синт Жала|Синт Їла|Синт Йола|Синт Њила"""
LETTER_ARTISTS = ["Synth Zespół Ż", "Synth Sbor Č", "Synth Grup Ş", "Синт Хор Ю", "Συνθ Χορός Ω"]
LETTER_LISTS = [("Synth Wieczór świąt", (1, 6, 7)), ("Синт Вечер", (4, 29)), ("Συνθ Βράδυ", (5, 27)), ("Synth Půlnoc", (2,)), ("Synth Gece yarısı", (3, 8, 9))]


def letter_tracks():
    special = [Track(1, "Synth Łąka i źdźbło", LETTER_ARTISTS[0], "", 0), Track(2, "Synth Žluťoučký kůň", LETTER_ARTISTS[1], "", 0),
               Track(3, "Synth Şişede ağaç ışığı", LETTER_ARTISTS[2], "", 0),
               Track(4, "Синт Съешь щётку, дядя", LETTER_ARTISTS[3], "Am", 12400, analysed=True, cues=[Cue(1, 0, rgb=GREEN), Cue(0, 36, name="ДРОП вниз")]),
               Track(5, "Συνθ Ψυχρή ώρα", LETTER_ARTISTS[4], "Em", 12600, analysed=True, cues=[Cue(1, 0, rgb=GREEN), Cue(0, 36, name="ΠΤΩΣΗ")])]
    names = ORDER.replace("\n", "").split("|")
    plain_ones = [Track(n, name, LETTER_ARTISTS[n % 5], KEYS[n * 5 % len(KEYS)], 9800 + n * 173, apart=n in (9, 14, 27, 34)) for n, name in enumerate(names, 6)]
    return special + plain_ones


def trouble_tracks():
    return own_tracks()[:1] + [Track(2, "SYNTH TRACK 02 DAMAGED", "SYNTH ARTIST B", "Em", 12850, broken=True),
                               Track(3, "SYNTH TRACK 03 TOO BIG", "SYNTH ARTIST C", "C", 12600, too_big=True)]


# the sticks by their name in testdata/screens.txt: their tracks and their playlists
STICKS = {"own": (own_tracks, OWN_LISTS), "link": (link_tracks, LINK_LISTS), "letters": (letter_tracks, LETTER_LISTS), "trouble": (trouble_tracks, []),
          "parts": (own_tracks, OWN_LISTS), "wreck": (list, [])}
# the exports that a copy cut short, and how many of their pages came over: the tracks' and the artists', or the first alone
CUT = {"parts": 0.75, "wreck": 0}
DAT_MAX, EXT_MAX = 1 << 20, 8 << 20                         # what the player reads of a .DAT and an .EXT (mdj_parts.h)


# ---- the sound, the analysis, the cover ----
def sound_unit():
    with open(os.path.join(HERE, "testdata", "synth_caseA.mp3"), "rb") as f:
        return f.read()


def sound_frames():
    """the frames the player finds in the sound: 461 MP3 frames of 1152 a round (testdata/README.md)"""
    return 461 * 1152 * ROUNDS


def tag(kind, head, body):
    """one part of an analysis file: its name, the length of its head, its whole length"""
    return kind + struct.pack(">II", 12 + len(head), 12 + len(head) + len(body)) + head + body


def analysis_file(*tags):
    body = b"".join(tags)
    return b"PMAI" + struct.pack(">II", 28, 28 + len(body)) + bytes(16) + body


def beat_tag(track):
    beats = [struct.pack(">HHI", b % 4 + 1, track.bpm100, track.beat_ms(b)) for b in range(BEATS)]
    return tag(b"PQTZ", struct.pack(">III", 0, 0x00800000, BEATS), b"".join(beats))


def wave_tag(kind, size, steps):
    return tag(kind, struct.pack(">III", size, len(steps), 0x00960000), b"".join(steps))


def cue_entry(track, cue):
    """one cue as rekordbox writes it (mdj_cues.h: PCP2)"""
    text = cue.name.encode("utf-16-be") + b"\0\0" if cue.name else b""
    start, end = cue.ms or (track.beat_ms(cue.beat), track.beat_ms(cue.beat + cue.loop) if cue.loop else 0xFFFFFFFF)
    body = struct.pack(">IBBH", cue.hot, 2 if cue.loop else 1, 0, 1000) + struct.pack(">II", start, end) + bytes([0, 1]) + bytes(6)
    body += struct.pack(">HHI", cue.loop, 1 if cue.loop else 0, len(text)) + text + bytes([0x16]) + bytes(cue.rgb or (0, 0, 0))
    size = 88 + len(text)
    return b"PCP2" + struct.pack(">II", 16, size) + body + bytes(size - 12 - len(body))


def cue_tag(track, hot):
    entries = [cue_entry(track, c) for c in track.cues if (c.hot > 0) == hot]
    return tag(b"PCO2", struct.pack(">IHH", int(hot), len(entries), 0), b"".join(entries))


def phrase_tag():
    """the parts of the tune, masked as rekordbox 6 masks them (mdj_anlz.h: PSSI)"""
    mask = bytes.fromhex("cbe1eefae5eeadeee9d2e9ebe1e9f3e8e9f4e1")
    plain_text = struct.pack(">H", 1) + bytes(12)
    beat = 1
    for i, part in enumerate(PARTS):
        plain_text += struct.pack(">HHH", i + 1, beat, part[0]) + bytes(18)
        beat += part[2]
    masked = bytes(b ^ (mask[i % 19] + len(PARTS) & 255) for i, b in enumerate(plain_text))
    return tag(b"PSSI", struct.pack(">IH", 24, len(PARTS)) + masked[:14], masked[14:])


def analysis(track):
    """the three analysis files of a track: name -> bytes"""
    shape = track.shape()
    mono = [bytes([max(s) | s[2] * 7 // 31 << 5]) for s in shape]
    colour = [struct.pack(">H", s[0] * 7 // 31 << 13 | s[1] * 7 // 31 << 10 | s[2] * 7 // 31 << 7 | max(s) << 2) for s in shape]
    bands = [bytes(v * 4 for v in s) for s in shape]
    return {"ANLZ0000.DAT": analysis_file(beat_tag(track), wave_tag(b"PWV3", 1, mono)),
            "ANLZ0000.EXT": analysis_file(wave_tag(b"PWV5", 2, colour), cue_tag(track, True), cue_tag(track, False), phrase_tag()),
            "ANLZ0000.2EX": analysis_file(wave_tag(b"PWV7", 3, bands))}


class Bits:
    """a JPEG's bits: whole bytes, a zero after every 0xFF"""
    def __init__(self):
        self.text = ""

    def put(self, value, size):
        self.text += format(value, "0%db" % size) if size else ""

    def bytes(self):
        text = self.text + "1" * (-len(self.text) % 8)
        return b"".join(bytes([int(text[i:i + 8], 2)]) for i in range(0, len(text), 8)).replace(b"\xff", b"\xff\x00")


def cover():
    """an 80x80 cover of flat squares, a JPEG as plain as they come: every 8x8 block one colour, so each is one number"""
    def segment(mark, body):
        return bytes([0xFF, mark]) + struct.pack(">H", len(body) + 2) + body

    def number(bits, value):
        size = abs(value).bit_length()
        bits.put(size, 4)
        bits.put(value if value >= 0 else value + (1 << size) - 1, size)

    bits, last = Bits(), [0, 0, 0]
    for y in range(10):
        for x in range(10):
            ring = max(abs(2 * x - 9), abs(2 * y - 9)) // 2
            block = [(200, -60, 60), (90, 70, 40), (170, 20, -70), (60, 40, 60), (120, -40, -50)][ring]
            for i in range(3):
                now = block[i] - 128 if i == 0 else block[i]
                number(bits, now - last[i])
                bits.put(0, 1)
                last[i] = now
    sizes = bytes([0, 0, 0, 9] + [0] * 12) + bytes(range(9))        # the table of the squares' numbers: nine codes of four bits
    ends = bytes([1] + [0] * 15) + bytes(1)                          # the other table: "nothing more in this block", one bit
    return (b"\xff\xd8" + segment(0xDB, bytes([0, 8]) + bytes([1] * 63))
            + segment(0xC0, struct.pack(">BHHB", 8, 80, 80, 3) + bytes([1, 0x11, 0, 2, 0x11, 0, 3, 0x11, 0]))
            + segment(0xC4, bytes([0x00]) + sizes) + segment(0xC4, bytes([0x10]) + ends)
            + segment(0xDA, bytes([3, 1, 0, 2, 0, 3, 0, 0, 63, 0])) + bits.bytes() + b"\xff\xd9")


# ---- the sticks ----
def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def tree_of(lists):
    """the playlists as rekordbox keeps them: (its number, the folder it is in, its place there, its name, what it holds). A list with a list of
    lists in it, not tracks, is a folder"""
    rows = []

    def put(level, parent):
        for place, (name, holds) in enumerate(level):
            number = len(rows) + 1
            rows.append((number, parent, place, name, holds))
            if isinstance(holds, list):
                put(holds, number)

    put(lists, 0)
    return rows


def export(path, tracks, lists):
    """export.pdb: the tracks, their artists, one album, the keys, the playlists and the covers' table"""
    artists = sorted({t.artist for t in tracks})
    keys = sorted({t.key for t in tracks if t.key})
    rows = []
    for t in tracks:
        key = keys.index(t.key) + 1 if t.key else 0
        title = unicodedata.normalize("NFD", t.title) if t.apart else t.title
        row = bytearray(synth_stick.track_row(t.id, title, artists.index(t.artist) + 1, 1, key, t.bpm100, 181, sound_of(t), folder(t) + "/ANLZ0000.DAT"))
        struct.pack_into("<I", row, 0x1C, 1 if t.cover else 0)
        rows.append(bytes(row))
    name = synth_stick.dstr
    tree = tree_of(lists)
    tables = [(0, rows),
              (2, [struct.pack("<HHIBB", 0x60, 0, i + 1, 3, 10) + name(a) for i, a in enumerate(artists)]),
              (3, [struct.pack("<HHIIIIBB", 0x80, 0, 0, 1, 1, 0, 3, 22) + name("SYNTH ALBUM")]),
              (5, [struct.pack("<II", i + 1, i + 1) + name(k) for i, k in enumerate(keys)]),
              (7, [struct.pack("<IIIII", parent, 0, place, i, isinstance(holds, list)) + name(n) for i, parent, place, n, holds in tree]),
              (8, [struct.pack("<III", k + 1, t, i) for i, _, _, _, holds in tree if isinstance(holds, tuple) for k, t in enumerate(holds)]),
              (13, [struct.pack("<I", 1) + name("/PIONEER/Artwork/00001/a1.jpg")])]
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bigpdb.write_tables(path, tables)
    os.utime(path, (EXPORT_DATE, EXPORT_DATE))


def sound_of(track):
    return BROKEN if track.broken else SOUND


def cut_short(path, part):
    """the export as a copy that broke off leaves it: a part of its pages, the first one at least"""
    size = os.path.getsize(path) // synth_stick.PAGE
    os.truncate(path, max(1, int(size * part)) * synth_stick.PAGE)
    os.utime(path, (EXPORT_DATE, EXPORT_DATE))


def folder(track):
    return "/PIONEER/USBANLZ/P%03X/%08X" % (track.id, 0xA000 + track.id)


def build(root, tracks, lists):
    """one stick"""
    write(root + SOUND, sound_unit() * ROUNDS)
    write(root + "/PIONEER/Artwork/00001/a1.jpg", cover())
    for t in tracks:
        for name, data in (analysis(t) if t.analysed else {}).items():
            write(root + folder(t) + "/" + name, data)
        if t.too_big:
            write(root + folder(t) + "/ANLZ0000.DAT", analysis_file(bytes(DAT_MAX - 27)))
            write(root + folder(t) + "/ANLZ0000.EXT", analysis_file(bytes(EXT_MAX - 27)))
        if t.broken:
            write(root + BROKEN, b"fLaC" + bytes(100000))
    export(root + "/PIONEER/rekordbox/export.pdb", tracks, lists)


def build_all(root):
    """every stick, in a folder of its name"""
    for name, (tracks, lists) in STICKS.items():
        build(os.path.join(root, name), tracks(), lists)
        if name in CUT:
            cut_short(os.path.join(root, name, "PIONEER/rekordbox/export.pdb"), CUT[name])


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    build_all(sys.argv[1])

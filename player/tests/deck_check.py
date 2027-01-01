#!/usr/bin/env python3
"""deck_check.py — the deck as the DJ meets it (release A64, FINDINGS Addendum 105): the faults that writing the manual for DJs turned up, and what
its owner decided about the deck (DECISIONS Q299 to Q305).

    python3 -I -B tests/deck_check.py WORK_DIR PLAYER...                every part, on this player: ./mdj_player, or qemu-arm-static ./mdj_player.armv5
    python3 -I -B tests/deck_check.py WORK_DIR --part NAME PLAYER...    one part, or some: "beats,names"

The player runs in its simulator as an MDJ-900. The buttons are pressed by the panel's own readings; what came of it is read off the screen, letter by
letter (tests/screens_read.py), off the lights, the settings file and the simulator's trace. The sticks are made up (tests/screens_stick.py).
A line a check. Each part knows how many it makes, so that none goes missing. The exit code is the number of failures.
The parts that end in _link run the simulator's other player, over the network ports of this machine alone."""
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import time

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import screens_stick                                        # noqa: E402
from screens_pic import read_ppm, rgb565, rgb888            # noqa: E402
from screens_read import MEDIUM, SMALL, BIG, Screen         # noqa: E402
from screens_stick import Cue, Track                        # noqa: E402

UNIT = "0x0d"                                               # the MDJ-900
LIMIT_S = 300                                               # a run that takes longer has hung
RATE = 44100

# the buttons, by the reading of their ladder: (bank, reading, SHIFT held) (src/common/mdj_keymap.h)
CUE, PLAY, SEARCH, NEXT_TRACK, TRACK_BEFORE = (0, 8, 0), (2, 2, 0), (2, 279, 0), (2, 537, 0), (0, 545, 0)
KEYLOCK, VINYL, SLIP, REV, SEARCH_BACK = (0, 2345, 0), (0, 2095, 0), (2, 2595, 0), (0, 820, 0), (0, 279, 0)
SHIFT_CUE, WAVE, RANGE = (0, 8, 1), (0, 820, 1), (0, 2587, 1)
LOOP_2, LOOP_4, LOOP_8, LOOP_EIGHTH, LOOP_HALF = (2, 1584, 0), (2, 1837, 0), (2, 2091, 0), (2, 1584, 1), (2, 2091, 1)
LOOP_IN, LOOP_OUT, HOT_A, HOT_B, HOT_C = (2, 805, 0), (2, 1065, 0), (0, 1835, 0), (0, 1585, 0), (0, 1315, 0)
RELOOP, LOOP_ROLL, LOOP_HALVED = (2, 1315, 0), (2, 1315, 1), (2, 805, 1)
PUSH, BACK = (1, 531, 0), (1, 1308, 0)

# the lights, by their bit (src/common/mdj_lights.h)
PLAY_LIGHT, CUE_LIGHT = 0, 2
LOOP_IN_LIGHT, LOOP_OUT_LIGHT, HOT_A_LIGHT, HOT_B_LIGHT, LOOP_2_LIGHT, LOOP_4_LIGHT, SLIP_LIGHT = 4, 5, 9, 10, 16, 17, 21


# ---- the made-up sticks ----
OLDEST = 315532800                                          # 1980: what a stick writes for the unit, which has no clock
EXPORTED = 1790000000                                       # when rekordbox wrote the stick
MY_SETTINGS = os.path.join(HERE, "testdata", "mysetting", "PIONEER")
MEMORY = Cue(0, 60, name="SYNTH BREAK")
TRACKS = [Track(1, "SYNTH DELTA", "SYNTH ARTIST A", "Am", 12400, analysed=True, cues=[Cue(1, 0), Cue(2, 64), MEMORY]),
          Track(2, "SYNTH ALPHA", "SYNTH ARTIST B", "Em", 9000),
          Track(3, "SYNTH BRAVO", "SYNTH ARTIST A", "Dm", 0),
          Track(4, "SYNTH CHARLIE", "SYNTH ARTIST C", "C", 17400),
          Track(5, "SYNTH ECHO", "SYNTH ARTIST C", "G", 12000, analysed=True)]
NO_BANDS = 5                                                # the analysed track whose three-band waveform is not on the stick
LISTS = [("SYNTH LIST A", (4, 1)), ("SYNTH FOLDER", [("SYNTH LIST B", (2, 3, 5)), ("SYNTH DEEPER", [("SYNTH LIST C", (3, 1, 4))]), ("SYNTH EMPTY", [])]),
         ("SYNTH LIST D", (5,))]                            # a list of lists is a folder


def build_library(root):
    """the library the sticks share"""
    screens_stick.build(root, TRACKS, LISTS)
    lone = next(t for t in TRACKS if t.id == NO_BANDS)
    os.remove(root + screens_stick.folder(lone) + "/ANLZ0000.2EX")


def crc16(data):
    """the sum at the end of a My Settings file (CRC-16/XMODEM)"""
    c = 0
    for byte in data:
        c ^= byte << 8
        for _ in range(8):
            c = (c << 1 ^ 0x1021 if c & 0x8000 else c << 1) & 0xFFFF
    return c


def my_settings(remain, version=b"0.001"):
    """rekordbox's MYSETTING.DAT, with the time REMAIN or ELAPSED; KEYLOCK is off in it"""
    with open(os.path.join(MY_SETTINGS, "MYSETTING.DAT"), "rb") as f:
        data = bytearray(f.read())
    data[68:100] = version.ljust(32, b"\0")
    data[104 + 32] = 0x81 if remain else 0x80
    struct.pack_into("<H", data, 144, crc16(data[104:144]))
    return bytes(data)


class Stick:
    """a stick of its own: the shared library through links, My Settings and the player's settings as they are put on it"""

    def __init__(self, root, library):
        self.root = root
        os.makedirs(self.path("PIONEER"))
        os.symlink(os.path.join(library, "Contents"), self.path("Contents"))
        for name in ("rekordbox", "USBANLZ", "Artwork"):
            os.symlink(os.path.join(library, "PIONEER", name), self.path("PIONEER", name))

    def path(self, *names):
        return os.path.join(self.root, *names)

    def write(self, name, data, date=None):
        path = self.path(name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        if date:
            os.utime(path, (date, date))

    def put_my_settings(self, data, date=EXPORTED):
        """My Settings as rekordbox writes them: three files"""
        self.write("PIONEER/MYSETTING.DAT", data, date)
        for name in ("MYSETTING2.DAT", "DEVSETTING.DAT"):
            with open(os.path.join(MY_SETTINGS, name), "rb") as f:
                self.write("PIONEER/" + name, f.read(), date)

    def put_settings(self, text, date):
        self.write("MDJ/mdj_settings.txt", text.encode(), date)

    def settings(self):
        """the player's settings file as it stands: name -> value"""
        try:
            with open(self.path("MDJ", "mdj_settings.txt")) as f:
                return dict(line.strip().split("=") for line in f if "=" in line)
        except OSError:
            return {}

    def date_as_the_unit(self):
        path = self.path("MDJ", "mdj_settings.txt")
        if os.path.isfile(path):
            os.utime(path, (OLDEST, OLDEST))


# ---- a run of the player ----
class RunFailed(Exception):
    """a run that did not come to its end: the reason in words"""


def press(ms, button, held=30):
    """a button down for so many ms, which pass at once; -1: it is down from here on while the deck plays on, and 0 lets it go"""
    bank, reading, shift = button
    return ms, "LADDER %d %d %d %d" % (bank, reading, held, shift)


def shift_tap(ms):
    """SHIFT alone, down and up: the other four hot cues"""
    return [(ms, "BUTTONS 0 0 20"), (ms + 100, "BUTTONS 1 0 120"), (ms + 250, "BUTTONS 0 0 10")]


class Seen:
    """what a run left: its log and its pictures"""

    def __init__(self, folder, log):
        self.folder = folder
        self.log = log
        self.messages = re.findall(r"^toast: (.*)$", log, re.M)
        self.lights = [(int(lit, 16), int(blinking, 16)) for lit, blinking in re.findall(r"^sim: leds 0x(\w+) blinking 0x(\w+)$", log, re.M)]

    def screen(self, name):
        return Screen(read_ppm(os.path.join(self.folder, name + ".ppm")))

    def deck(self, ms):
        """the deck after the last event at that time: pos, playing, loop, loop_in, loop_out, cue ..."""
        lines = re.findall(r"^sim: ev %d .* -> (.*)$" % ms, self.log, re.M)
        if not lines:
            raise RunFailed("the log has no trace at %d ms" % ms)
        words = lines[-1].replace("[", "loop_in ").replace(",", " loop_out ").replace(")", "").split()
        return {word: int(value) for word, value in zip(words[::2], words[1::2])}


def put_in(slot, stick):
    """a step of a run: that stick in the slot, in place of the one before"""
    def change():
        if os.path.islink(slot):
            os.remove(slot)
        os.symlink(stick.root, slot)
    return change


class Test:
    """the work folder, the player and the count of what was checked"""

    def __init__(self, work, player):
        self.work = work
        self.player = player
        self.runs = 0
        self.checks = 0
        self.failures = 0
        self.library = os.path.join(work, "library")
        shutil.rmtree(work, ignore_errors=True)
        build_library(self.library)

    def true(self, what, right, seen=""):
        """one check, and what was seen where it is wrong"""
        self.checks += 1
        self.failures += not right
        print("  ok   " + what if right else "  FAIL %s: %s" % (what, seen or "not so"), flush=True)

    def same(self, what, seen, known):
        self.true(what, seen == known, "%r, not %r" % (seen, known))

    def stick(self, name):
        return Stick(os.path.join(self.work, "stick_" + name), self.library)

    def run(self, stick, steps, link=False, **settings):
        """the player from its start to its end on that stick (one, or a path). A step is (ms, the simulator's event), or something to do to the
        stick once the events before it have happened"""
        self.runs += 1
        folder = os.path.join(self.work, "run_%d" % self.runs)
        os.makedirs(folder)
        root = stick.root if isinstance(stick, Stick) else stick
        command = self.player + ["--sim", "/dev/null", "/dev/stdin", "--shots", folder, "--unit", UNIT, "--stick", root]
        if link:
            port = str(free_port())
            command += ["--link-serve", self.library if link is True else link, port, "--link-peer", port]
        path = os.path.join(folder, "log.txt")
        with open(path, "wb") as log:
            process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=log, stderr=log, env=dict(os.environ, MDJ_SIM_TRACE="1", **settings))
            try:
                tell(process, steps, path)
                code = process.wait(LIMIT_S)
            except (BrokenPipeError, subprocess.TimeoutExpired):
                process.kill()
                code = process.wait()
        if code:
            raise RunFailed("the player ended with %d (its log: %s)" % (code, path))
        with open(path, encoding="utf-8", errors="replace") as f:
            return Seen(folder, f.read())


def free_port():
    with socket.create_server(("127.0.0.1", 0)) as s:
        return s.getsockname()[1]


def tell(process, steps, log):
    """the events to the player, one after the other; what is to be done in between once it has come that far"""
    last = 0
    for i, step in enumerate(steps):
        if callable(step):
            mark = "step:%d" % i
            process.stdin.write(b"%d RAM %s\n" % (last, mark.encode()))
            process.stdin.flush()
            wait_for(process, log, "ram: %s:" % mark)
            step()
        else:
            last, event = step
            process.stdin.write(b"%d %s\n" % (last, event.encode()))
    process.stdin.write(b"%d END\n" % (last + 100))
    process.stdin.close()


def wait_for(process, path, text):
    end = time.monotonic() + LIMIT_S
    while time.monotonic() < end and process.poll() is None:
        with open(path, encoding="utf-8", errors="replace") as f:
            if text in f.read():
                return
        time.sleep(0.02)
    raise RunFailed("the player never came to %r (its log: %s)" % (text, path))


# ---- what stands on the deck's screen ----
def time_word(screen):
    return screen.text(SMALL, 6, 222, 7)


def keylock_word(screen):
    return screen.text(SMALL, 300, 206, 16)


def message(screen):
    return screen.text(SMALL, 6, 207, 39)


def loop_words(screen):
    return screen.text(SMALL, 250, 220, 18)


def zoom_words(screen):
    return screen.text(SMALL, 432, 48, 7, ink=ZOOM_COLOUR)


def drawn_in_bands(screen):
    """the big waveform in three bands: their three colours side by side in it, and no other but the ground's and the marks'"""
    low, mid, high = rgb565(40, 90, 255), rgb565(255, 160, 40), rgb565(255, 255, 255)
    seen = {screen.at(x, y) for x in range(250, 420) for y in range(62, 140)}
    return {low, mid, high} <= seen


def bpm(screen):
    return screen.text_right(BIG, 474, 0, 6)


def live_cues(screen):
    """the hot cues the four buttons drive: the ones with a line under them"""
    return "".join("ABCDEFGH"[i] for i in range(8) if screen.at(260 + 28 * i, 257) == rgb565(255, 255, 255))


# ---- the parts ----
PARTS = {}


def part(name, checks):
    """a part of the test, and how many checks it makes"""
    def keep(function):
        PARTS[name] = (function, checks)
        return function
    return keep


LOOK = [(300, "SHOT start.ppm"), (3000, "LOAD 1"), (3300, "SHOT deck.ppm")]         # the start's message first, then the deck
TAKEN = "MY SETTINGS LOADED"


def start(test, stick, more=()):
    """the player started on that stick as if it had just been switched on, a track loaded: what the screen says"""
    seen = test.run(stick, LOOK + list(more))
    if isinstance(stick, Stick):
        stick.date_as_the_unit()
    deck = seen.screen("deck")
    return {"time": time_word(deck), "keylock": keylock_word(deck) != "", "taken": TAKEN in seen.messages}


REMAIN_AND_KEYLOCK = {"time": "REMAIN", "keylock": True, "taken": False}            # My Settings from an earlier start, and the button pressed since
KEYLOCK_ON = [press(3500, KEYLOCK)]


@part("mysettings", 20)
def my_settings_by_content(test):
    """My Settings are taken when they are others than last time. The unit has no clock: by the dates they won at every start"""
    stick = test.stick("home")
    stick.put_my_settings(my_settings(remain=True))
    test.same("My Settings on a stick the player has not seen: taken at its start, and a message says so", start(test, stick, KEYLOCK_ON), {"time": "REMAIN", "keylock": False, "taken": True})
    test.same("KEYLOCK was pressed after that: it is on at the next start, the rest as My Settings had it, no message", start(test, stick), REMAIN_AND_KEYLOCK)
    test.same("... and at the one after", start(test, stick), REMAIN_AND_KEYLOCK)
    stick.put_my_settings(my_settings(remain=True, version=b"0.002"), EXPORTED + 86400)
    test.same("rekordbox wrote the same My Settings again: nothing is taken back", start(test, stick), REMAIN_AND_KEYLOCK)
    by_hand = test.run(stick, LOOK + [(3400, "MYSETTINGS"), (3500, "SHOT asked.ppm")])
    test.same("asked for by hand, they are taken though they are known", keylock_word(by_hand.screen("asked")), "")
    stick.date_as_the_unit()
    stick.put_my_settings(my_settings(remain=False))
    test.same("other My Settings: taken once", [start(test, stick, KEYLOCK_ON), start(test, stick)],
              [{"time": "ELAPSED", "keylock": False, "taken": True}, {"time": "ELAPSED", "keylock": True, "taken": False}])
    stick.put_my_settings(my_settings(remain=True))
    stick.put_settings(settings_with(stick, rb_settings=0), OLDEST)
    test.same("rb_settings=0: other My Settings are left alone", start(test, stick), {"time": "ELAPSED", "keylock": True, "taken": False})
    settings_files(test)
    sticks_that_keep_nothing(test)
    two_sticks(test)


def settings_with(stick, **change):
    """the stick's settings file with lines changed; None takes a line out"""
    lines = dict(stick.settings(), **{name: value for name, value in change.items()})
    return "# MDJ player settings\n" + "".join("%s=%s\n" % line for line in lines.items() if line[1] is not None)


def settings_files(test):
    """a settings file that knows of no My Settings, or is damaged"""
    stick = test.stick("update")
    stick.put_my_settings(my_settings(remain=True))
    start(test, stick, KEYLOCK_ON)
    whole = settings_with(stick)
    stick.put_settings(settings_with(stick, rb_taken=None), OLDEST)
    test.same("the settings of release A63, dated by the unit: My Settings are taken once more, and then no more", [start(test, stick, KEYLOCK_ON), start(test, stick)],
              [{"time": "REMAIN", "keylock": False, "taken": True}, REMAIN_AND_KEYLOCK])
    stick.put_settings("master_tempo=1\nelapsed=1\n", EXPORTED + 86400)
    test.same("a settings file made on a computer after My Settings: it counts, as before", start(test, stick), {"time": "ELAPSED", "keylock": True, "taken": False})
    stick.put_settings(whole.split("rb_taken")[0], OLDEST)
    test.same("a settings file cut short: My Settings are taken, and it is whole again", [start(test, stick)["taken"], "rb_taken" in stick.settings()], [True, True])
    stick.put_settings(whole.replace("rb_taken=", "rb_taken=-9x"), OLDEST)
    test.same("a settings file with a damaged last line: My Settings are taken, once", [start(test, stick)["taken"], start(test, stick)["taken"]], [True, False])
    broken = bytearray(my_settings(remain=False))
    broken[120] ^= 1
    stick.write("PIONEER/MYSETTING.DAT", bytes(broken), EXPORTED)
    test.same("one of the My Settings files damaged: what the other two say is taken, once; the time stays", [start(test, stick), start(test, stick)["taken"]],
              [{"time": "REMAIN", "keylock": False, "taken": True}, False])
    stick.write("PIONEER/MYSETTING2.DAT", bytes(5000), EXPORTED)
    test.same("one of them far too long: damaged as well, and what is left is taken, once", [start(test, stick)["taken"], start(test, stick)["taken"]], [True, False])
    worn = test.stick("worn")
    worn.put_my_settings(my_settings(remain=False))
    unread = worn.path("PIONEER", "MYSETTING2.DAT")
    os.remove(unread)
    os.symlink("MYSETTING2.DAT", unread)                                             # a link to itself: it is there, and cannot be opened
    first = start(test, worn)["taken"]
    os.remove(unread)
    worn.put_my_settings(my_settings(remain=False))
    test.same("one that the stick does not read: none are taken, but at the start that reads them all, once", [first, start(test, worn)["taken"], start(test, worn)["taken"]], [False, True, False])


OUT_AND_IN = [press(3500, KEYLOCK), (3700, "USB 0"), (4000, "USB 1"), (4500, "SHOT back.ppm")]


def sticks_that_keep_nothing(test):
    """MDJ_READONLY, and a stick that cannot be written: the settings stand in the player's memory"""
    kept = test.stick("readonly")
    kept.put_my_settings(my_settings(remain=True))
    kept.write("MDJ_READONLY", b"")
    seen = test.run(kept, LOOK + OUT_AND_IN)
    test.same("MDJ_READONLY, the stick pulled out and put back in the middle of a set: KEYLOCK stays on", keylock_word(seen.screen("back")) != "", True)
    test.same("... My Settings were taken once, and nothing was written to it", [seen.messages.count(TAKEN), os.path.exists(kept.path("MDJ"))], [1, False])
    full = test.stick("full")
    full.put_my_settings(my_settings(remain=True))
    full.write("MDJ", b"a file where the player's folder goes")
    seen = test.run(full, LOOK + OUT_AND_IN)
    test.same("a stick the settings cannot be written to, out and in: the same", [keylock_word(seen.screen("back")) != "", seen.messages.count(TAKEN)], [True, 1])


def two_sticks(test):
    """each stick has its own settings, and its own My Settings"""
    first, second = test.stick("one"), test.stick("two")
    first.put_my_settings(my_settings(remain=True))
    second.put_my_settings(my_settings(remain=False))
    for stick in (first, second):
        start(test, stick, KEYLOCK_ON)
    second.put_settings(settings_with(second, zoom=2), OLDEST)
    slot = os.path.join(test.work, "slot")
    put_in(slot, first)()
    seen = test.run(slot, LOOK + [(3700, "USB 0"), put_in(slot, second), (4000, "USB 1"), (4500, "SHOT second.ppm"),
                                  (4700, "USB 0"), put_in(slot, first), (5000, "USB 1"), (5500, "SHOT first.ppm")])
    screens = [seen.screen(name) for name in ("deck", "second", "first")]
    test.same("two sticks with other My Settings, changed for each other and back: each brings its own time", [time_word(s) for s in screens], ["REMAIN", "ELAPSED", "REMAIN"])
    test.same("... and its own zoom, and My Settings are not taken again", [[zoom_words(s) for s in screens], seen.messages.count(TAKEN)], [["ZOOM 6s", "ZOOM 4s", "ZOOM 6s"], 0])
    third, fourth = test.stick("three"), test.stick("four")                         # with the first one's My Settings
    for stick, settings in ((third, "zoom=2\n"), (fourth, "")):
        stick.put_my_settings(my_settings(remain=True))
        stick.put_settings(settings, EXPORTED - 86400)
    put_in(slot, first)()
    counts = []
    for stick in (third, fourth):
        more = test.run(slot, LOOK + [(3700, "USB 0"), put_in(slot, stick), (4000, "USB 1")])
        counts.append(more.messages.count(TAKEN))
        put_in(slot, first)()
    test.same("a stick with the same My Settings, put in after it: taken where its older settings file knows of none, not where that file is empty", counts, [1, 0])


# ---- the list's order ----
def list_head(screen):
    """the top bar of the browser and the titles of its first five rows"""
    return [screen.text(SMALL, 6, 2, 60)] + [screen.text(SMALL, 6, 18 + 14 * row, 30) for row in range(5)]


BY_BPM = ["BROWSE  BPM"] + [t.title for t in sorted(TRACKS, key=lambda t: t.bpm100)]
BY_KEY = ["BROWSE  KEY"] + [t.title for t in sorted(TRACKS, key=lambda t: t.key.lower())]
OPEN_LIST = [(3600, "TRACKS"), (3700, "SHOT list.ppm")]


@part("order", 3)
def order_of_the_list(test):
    """browse_sort: the list's order, kept on the stick. It counted only once USB was pressed, and any setting's button wrote it back to 0"""
    stick = test.stick("order")
    stick.put_settings("browse_sort=2\n", EXPORTED)
    seen = test.run(stick, LOOK + [press(3500, KEYLOCK)] + OPEN_LIST)
    test.same("browse_sort=2: the list opens in the order of the BPM", list_head(seen.screen("list")), BY_BPM)
    test.same("... and KEYLOCK, pressed before the list was opened, leaves it so on the stick", stick.settings().get("browse_sort"), "2")
    test.run(stick, LOOK + OPEN_LIST + [(3800, "SORT")])
    again = test.run(stick, LOOK + OPEN_LIST)
    test.same("SORT is what changes it: by the key now, kept, and so at the next start", [stick.settings().get("browse_sort")] + list_head(again.screen("list")), ["3"] + BY_KEY)


@part("order_link", 1)
def order_beside_the_other_player(test):
    """browse_sort of a stick that is put in while the browser shows the other player's list"""
    stick = test.stick("order_link")
    stick.put_settings("browse_sort=2\n", EXPORTED)
    slot = os.path.join(test.work, "slot_of_order")                                  # (empty at the start: no stick is in)
    test.run(slot, [(200, "LINK"), (2500, "SHOT link.ppm"), put_in(slot, stick), (2600, "USB 1")] + LOOK[1:] + [press(3500, KEYLOCK)], link=True)
    test.same("KEYLOCK pressed there leaves the stick its own order", stick.settings().get("browse_sort"), "2")


# ---- loops ----
def loop_after(test, track, button, ms=1000):
    """a loop set by its button on a playing track: its words on the screen and its length in frames"""
    seen = test.run(test.stick("loop_%d_%d_%d" % (track, button[1], button[2])), [(0, "LOAD %d" % track), (100, "PLAY"), press(ms, button), (ms + 500, "SHOT loop.ppm")])
    deck = seen.deck(ms + 500)
    return loop_words(seen.screen("loop")), deck["loop_out"] - deck["loop_in"]


@part("beats", 3)
def beats_without_analysis(test):
    """the loops of a track that rekordbox has not analysed: by the BPM on the screen. They were those of 128 BPM"""
    test.same("90.00 BPM on the screen and no analysis: AUTO LOOP 4 is four of its beats long", loop_after(test, 2, LOOP_4), ("LOOP 4 beats", 4 * RATE * 60 // 90))
    test.same("... and SHIFT + AUTO LOOP 8 half a beat", loop_after(test, 2, LOOP_HALF), ("LOOP 1/2", RATE * 60 // 90 // 2))
    test.same("no BPM on the screen either: as at 128, as before", loop_after(test, 3, LOOP_4), ("LOOP 4 beats", 4 * (RATE * 60 // 128)))


@part("eighths", 3)
def shortest_loop(test):
    """SHIFT + AUTO LOOP 2, 1/8 beat, with QUANTIZE on: from 5/16 to 8/16 after a beat it was dropped at once"""
    track = TRACKS[0]
    beat, steps, times = 60000 / 124, [], []
    for place in range(16):
        load = 3000 * place
        times.append(round(load + 100 + track.beat_ms(4) + (place + 0.5) / 16 * beat))         # in the middle of each sixteenth after the fourth beat
        steps += [(load, "LOAD 1"), (load + 100, "PLAY"), (times[-1], "TRACE"), press(times[-1] + 1, LOOP_EIGHTH), (times[-1] + 400, "SHOT at_%d.ppm" % place)]
    seen = test.run(test.stick("eighths"), steps)
    after_the_beat = [(seen.deck(ms)["pos"] - track.beat_frame(4)) * 16 * 124 // (60 * RATE) for ms in times]
    test.same("pressed once in every sixteenth of a beat", after_the_beat, list(range(16)))
    test.same("... it runs 400 ms later, by the screen", [loop_words(seen.screen("at_%d" % place)) for place in range(16)], ["LOOP 1/8"] * 16)
    decks = [seen.deck(ms + 400) for ms in times]
    test.same("... and the track is inside it", [d["loop"] == 1 and d["loop_in"] <= d["pos"] < d["loop_out"] for d in decks], [True] * 16)


A_BEAT = RATE * 60 // 128


@part("loop_out", 7)
def loop_out_beside_its_in_point(test):
    """LOOP OUT where the in-point stands beside its beat: it gave a loop of a few frames without a sound, a hum, or one that slipped with every pass. In a loop
    it is pressed on a paused deck: while that plays, LOOP OUT takes the loop's end in hand (release A65)"""
    track = Track(1, "SYNTH DELTA", "SYNTH ARTIST A", "Am", 12800, analysed=True)
    a_hair_before = (track.beat_ms(64) - 1, track.beat_ms(68) - 1)
    of_two_ms = (track.beat_ms(96), track.beat_ms(96) + 2)
    ten_ms_before = (track.beat_ms(128) - 10, track.beat_ms(132) - 10)
    track.cues = [Cue(1, 64, loop=4, ms=a_hair_before), Cue(2, 96, loop=1, ms=of_two_ms), Cue(3, 128, loop=4, ms=ten_ms_before)]
    library = os.path.join(test.work, "short_loops")
    screens_stick.build(library, [track], [])

    def length(seen, ms):
        deck = seen.deck(ms)
        return deck["loop"] and deck["loop_out"] - deck["loop_in"]

    def analysis():
        folder = library + screens_stick.folder(track)
        return [open(os.path.join(folder, name), "rb").read() for name in sorted(os.listdir(folder))]

    of_rekordbox = analysis()

    def paused_loop_out(ms):
        """paused there, LOOP OUT, and on a beat later"""
        return [press(ms, PLAY), press(ms + 100, LOOP_OUT), press(ms + round(60000 / 128), PLAY)]

    seen = test.run(Stick(os.path.join(test.work, "stick_hot_loops"), library), [
        (0, "LOAD 1"), press(100, PLAY), press(3000, HOT_A), *paused_loop_out(3150), (3600, "SHOT loop.ppm"), (3700, "TRACE"), press(4000, HOT_B), (6000, "TRACE")])
    test.same("a hot loop of rekordbox's a millisecond before its beat, paused 150 ms into it, LOOP OUT: a loop of one beat", [loop_words(seen.screen("loop")), length(seen, 3700)], ["LOOP 1 beat", A_BEAT])
    test.same("one of two milliseconds: played at a CDJ's shortest length, 294 frames", length(seen, 6000), 294)
    round_once = 3000 + 4 * 60000 // 128
    seen = test.run(Stick(os.path.join(test.work, "stick_ten_ms"), library), [
        (0, "LOAD 1"), press(100, PLAY), press(3000, HOT_C), *paused_loop_out(round_once + 2 * 60000 // 128 + 130), (round_once + 1500, "SHOT two.ppm"), (round_once + 1600, "TRACE"),
        press(round_once + 5000, HOT_C), *paused_loop_out(2 * round_once + 2000 + 130), (2 * round_once + 3000, "SHOT one.ppm"), (2 * round_once + 3100, "TRACE")])
    both = [(loop_words(seen.screen(name)), length(seen, ms)) for name, ms in (("two", round_once + 1600), ("one", 2 * round_once + 3100))]
    two_beats = track.beat_frame(130) - track.beat_frame(128)
    test.same("one ten milliseconds before its beat, paused in it: LOOP OUT 130 ms after its third beat, a loop of two beats to the frame; 130 ms after it came round, one of a beat", both,
              [("LOOP 2 beats", two_beats), ("LOOP 1 beat", A_BEAT)])
    seen = test.run(Stick(os.path.join(test.work, "stick_its_end"), library), [
        (0, "LOAD 1"), press(100, PLAY), press(3000, HOT_A), (3400, "TRACE"), press(3500, LOOP_OUT), (3700, "LEDS"), press(3800, SEARCH), press(4000, SEARCH), press(4200, LOOP_OUT), (4400, "LEDS"), (4500, "TRACE")])
    test.same("LOOP OUT while it runs, and SEARCH forward twice: its end two steps of 1/150 s on", length(seen, 4500), length(seen, 3400) + 2 * 294)
    test.same("... LOOP OUT's light blinks meanwhile, and LOOP IN's is dark; both are lit after LOOP OUT again", lights_of(seen, LOOP_IN_LIGHT, LOOP_OUT_LIGHT), [("dark", "blinks"), ("lit", "lit")])
    test.true("... and on the stick all three are as rekordbox made them", analysis() == of_rekordbox, "its analysis has changed")
    lengths = []
    for value in range(4):
        stick = Stick(os.path.join(test.work, "stick_beat_value_%d" % value), library)
        stick.put_settings("quantize_beat=%d\n" % value, EXPORTED)
        steps, asked = [(0, "LOAD 1"), (100, "PLAY")], []
        for i, beat in enumerate(range(20, 28)):
            begin = 1200 * (i + 1)
            steps += [(begin, "SEEK %d" % (track.beat_ms(beat) - 500)), press(begin + 480, LOOP_IN, 5), press(begin + 510, LOOP_OUT, 5), (begin + 1100, "TRACE"), (begin + 1110, "LOOP_EXIT")]
            asked.append(begin + 1100)
        seen = test.run(stick, steps)
        lengths.append([length(seen, ms) for ms in asked])
    test.same("LOOP IN 20 ms before a beat and LOOP OUT 10 ms after it, at every QUANTIZE BEAT VALUE: a beat long each time", lengths, [[A_BEAT] * 8] * 4)


# ---- a memory cue's name and the zoom's words ----
ZOOM_COLOUR = rgb565(120, 120, 140)                         # of "ZOOM 6s", at 432 to 474, 48 to 60
MEMORY_COLOUR = rgb565(*screens_stick.MEMORY_RGB)


def in_the_zoom(screen, cue_x, first=432):
    """the columns of the zoom's words, from the first on, with the memory cue's colour in them; the cue's own line apart"""
    y0, height = 48, 12
    return [x for x in range(first, 474) if abs(x - cue_x) > 3 and any(screen.at(x, y) == MEMORY_COLOUR for y in range(y0, y0 + height))]


@part("names", 4)
def names_beside_the_zoom(test):
    """a memory cue's name ran through the words ZOOM 6s, at the right end of the big waveform"""
    at = screens_stick.Track.beat_ms(TRACKS[0], MEMORY.beat)
    steps, ahead = [(0, "LOAD 1")], range(1000, 3000, 100)                            # how long before the cue the track stands, in ms
    for i, ms in enumerate(ahead):
        steps += [(200 + 100 * i, "SEEK %d" % (at - ms)), (250 + 100 * i, "SHOT ahead_%d.ppm" % ms)]
    steps += [(2300, "SEEK %d" % (at - 1000)), (2350, "ZOOM"), (2360, "ZOOM"), (2400, "SHOT closest.ppm")]
    seen = test.run(test.stick("names"), steps)
    screens = {ms: seen.screen("ahead_%d" % ms) for ms in ahead}
    crossed = [ms for ms, screen in screens.items() if in_the_zoom(screen, 240 + ms * 80 / 1000)]
    test.same("the zoom's words are free of the name, wherever the cue stands", crossed, [])
    closest = seen.screen("closest")
    test.same("... ZOOM 3.2s too, which is longer", [closest.text(SMALL, 420, 48, 9, ink=ZOOM_COLOUR), in_the_zoom(closest, 240 + 1000 * 150 / 1000, 420)], ["ZOOM 3.2s", []])
    test.same("... and can be read", {zoom_words(s) for ms, s in screens.items() if abs(240 + ms * 80 / 1000 - 453) > 26}, {"ZOOM 6s"})
    x = 240 + 1000 * 80 // 1000 + 6
    test.same("where there is room the whole name stands beside its cue", screens[1000].text(SMALL, x, 47, len(MEMORY.name), ink=MEMORY_COLOUR), MEMORY.name)


# ---- the bottom of the 100 % range ----
@part("bottom", 2)
def standing_at_the_bottom(test):
    """the 100 % range, the fader fully down and KEYLOCK on: the track crept on under a BPM of 0.00"""
    steps = [(0, "LOAD 1"), (100, "PLAY"), press(300, RANGE), press(500, RANGE), press(700, KEYLOCK), (2000, "PITCH -100"), (4000, "TRACE"), (9000, "SHOT down.ppm")]
    seen = test.run(test.stick("bottom"), steps)
    test.same("the screen says 0.00 BPM, with KEYLOCK on", [bpm(seen.screen("down")), keylock_word(seen.screen("down")) != ""], ["0.00", True])
    test.same("... and the track stands: the same frame five seconds later", seen.deck(9000)["pos"], seen.deck(4000)["pos"])


# ---- the fader in the simulator ----
@part("fader", 3)
def fader_stays_where_it_is(test):
    """PITCH moves the simulator's fader, and what comes after it finds it there, as on the unit: a button, a load, TEMPO RANGE"""
    steps = [(0, "LOAD 1"), (100, "PITCH 5"), press(300, SLIP), (500, "TRACE"), (600, "LOAD 2"), (900, "TRACE"), press(1000, RANGE), (1200, "TRACE")]
    seen = test.run(test.stick("fader"), steps)
    button, load, wider = [round(100 * seen.deck(ms)["pitch"] / 65536 - 100, 2) for ms in (500, 900, 1200)]
    test.same("at +5 % the session's first button is pressed: still +5 %", button, 5.0)
    test.same("... another track is loaded: still +5 %", load, 5.0)
    test.same("... TEMPO RANGE goes from 10 to 16 %: the fader, half way up, is +8 % now", wider, 8.0)


# ---- what the owner decided: DECISIONS Q299 to Q304 ----
def list_rows(screen):
    """the rows of a list of playlists: a folder's mark, the name, how much is in it"""
    rows = ["%s | %s" % (screen.text(SMALL, 6, 18 + 14 * r, 40), screen.text_right(SMALL, 474, 18 + 14 * r, 10)) for r in range(18)]
    return [row for row in rows if row != " | "]


def lights_of(seen, *which):
    """each LEDS event's PLAY and CUE lights, or those asked for: "lit", "blinks" or "dark\""""
    def word(bit, lit, blinking):
        return "blinks" if blinking >> bit & 1 else "lit" if lit >> bit & 1 else "dark"
    return [tuple(word(bit, *both) for bit in which or (PLAY_LIGHT, CUE_LIGHT)) for both in seen.lights]


@part("cue_light", 14)
def cue_light(test):
    """the lights of PLAY and CUE in each state of the deck, as on a CDJ-2000NXS2"""
    steps = [(0, "LOAD 1"), (200, "LEDS"), press(300, PLAY), (1500, "LEDS"), press(1600, PLAY), (3000, "LEDS"), press(3100, CUE), (3500, "LEDS"),
             (3600, "LADDER 0 8 -1"), (4000, "LEDS"), (4100, "LADDER 0 0 0"), (4300, "LEDS"), press(4400, SEARCH), (5000, "LEDS"), press(5100, CUE), (5500, "LEDS"),
             press(5600, VINYL), press(5700, SEARCH), (6000, "LEDS")]
    seen = test.run(test.stick("lights"), steps)
    loaded, playing, paused, on_the_cue, held, let_go, searched, set_again, searched_cdj = lights_of(seen)
    test.same("a track was loaded and stands on its cue point: PLAY blinks, CUE is lit", loaded, ("blinks", "lit"))
    test.same("it plays: both are lit", playing, ("lit", "lit"))
    test.same("paused somewhere else in the track: both blink, a new cue point can be set", paused, ("blinks", "blinks"))
    test.same("a new cue point set there with CUE: PLAY blinks, CUE is lit", on_the_cue, ("blinks", "lit"))
    test.same("CUE held, the track heard from it: as while it plays", held, ("lit", "lit"))
    test.same("CUE let go: back on the cue point", let_go, ("blinks", "lit"))
    test.same("SEARCH moves the paused track off its cue point: both blink", searched, ("blinks", "blinks"))
    test.same("CUE sets it there: PLAY blinks, CUE is lit", set_again, ("blinks", "lit"))
    test.same("VINYL off and SEARCH on the cue point, which starts the pause's sound there: both blink", searched_cdj, ("blinks", "blinks"))
    by_hand = [(0, "LOAD 1")] + [(200 + 5 * i, "JOG 60 1") for i in range(60)] + [(505, "TOUCH 0"), (1000, "LEDS")]
    test.same("the track moved off its cue point by hand, in VINYL mode: both blink", lights_of(test.run(test.stick("by_hand"), by_hand)), [("blinks", "blinks")])
    back = [(0, "LOAD 1"), press(100, PLAY), press(6000, PLAY), press(7000, TRACK_BEFORE), (7500, "LEDS")]
    test.same("TRACK SEARCH back in pause: it stands on its cue point again, as after its load, and CUE is lit", lights_of(test.run(test.stick("restart"), back)), [("blinks", "lit")])
    no_cue = test.stick("restart_no_cue")
    no_cue.put_settings("auto_cue=0\n", EXPORTED)
    test.same("... with AUTO CUE off there is no cue point to stand on: paused at the start, both blink", lights_of(test.run(no_cue, [back[0]] + back[2:])), [("blinks", "blinks")])
    test.same("... in SLIP PAUSE, where the track runs on behind it, both blink as well", lights_of(test.run(test.stick("restart_slip"), [back[0], press(50, SLIP)] + back[1:])), [("blinks", "blinks")])
    elsewhere = [(0, "LOAD 1"), press(50, VINYL), press(200, PLAY), press(2200, PLAY), press(2400, CUE), press(2600, PLAY), press(7000, PLAY), press(7500, TRACK_BEFORE), (7900, "TRACE")]
    turned = [(8000 + 5 * i, "JOG 60 0") for i in range(60)] + [(8500, "TRACE")]
    seen = test.run(test.stick("restart_elsewhere"), elsewhere + turned)
    before, after = seen.deck(7900), seen.deck(8500)
    test.true("... with the cue point set elsewhere and VINYL off: it is paused at the start, where the jog moves it, as it does not on a cue point", before["pos"] < 1000 < before["cue"] and after["pos"] != before["pos"],
              "it stood at %d, its cue point at %d, then at %d" % (before["pos"], before["cue"], after["pos"]))


# ---- QUANTIZE: what waits for the beat ----
def beats_sent(seen):
    """the beats that went out to the other players: when (ms), which of the bar, from which frame"""
    asked = re.findall(r"^sim: beat (-?\d+) \((\d)/4\) due (-?\d+) us.*, frame (\d+)$", seen.log, re.M)
    known = {(number, due): (int(due) / 1000, int(of_the_bar), int(frame)) for number, of_the_bar, due, frame in asked}
    return sorted(known[beat] for beat in set(re.findall(r"^sim: beat (-?\d+) sent \(due (-?\d+) us\)$", seen.log, re.M)) if beat in known)


@part("waits", 40)
def waits_for_the_beat(test):
    """QUANTIZE on: a hot cue and RELOOP come with the beat, and a halved loop plays its beat out, as on a CDJ-2000NXS2 (release A65; DECISIONS Q309, Q310)"""
    track = TRACKS[0]
    beat = 60000 / 124
    began = [(0, "LOAD 1"), (100, "PLAY")]

    def at(place):
        """when the track, played on from its start, is at that place, in beats"""
        return round(100 + track.beat_ms(0) + place * beat)

    def plays(seen, ms, place, since):
        """does the deck at `ms` play what comes after that beat, as far on as the time since `since`? (To two of the simulator's blocks and a millisecond)"""
        deck = seen.deck(ms)
        return deck["playing"] == 1 and abs(deck["pos"] - track.beat_frame(place) - (ms - since) * RATE / 1000) < 512 + RATE / 1000

    def even(seen, first, last, landing, place):
        """from beat `first` to `last` our beats go out one beat apart, to 2 ms, each once; from `landing` on they are those from beat `place` on"""
        beats = [b for b in beats_sent(seen) if at(first - 0.5) < b[0] < at(last + 0.5)]
        apart = [round(b[0] - a[0], 1) for a, b in zip(beats, beats[1:])]
        landed = [b[1:] for b in beats if at(landing - 0.5) < b[0] < at(landing + 0.5)]
        good = len(beats) == last - first + 1 and all(abs(gap - beat) < 2 for gap in apart)
        return good and len(landed) == 1 and landed[0][0] == place % 4 + 1 and abs(landed[0][1] - track.beat_frame(place)) < 90, "beats %r apart, %r at the landing" % (apart, landed)

    seen = test.run(test.stick("hot_waits"), began + [
        (at(8.3), "LEDS"), press(at(8.4), HOT_B), (at(8.5), "LEDS"), (at(9) - 15, "TRACE"), (at(9) + 100, "TRACE"), (at(9) + 101, "LEDS")])
    test.true("hot cue B pressed at 0.4 of a beat: the music plays on to the next beat", plays(seen, at(9) - 15, 8, at(8)), "the deck: %r" % seen.deck(at(9) - 15))
    test.true("... and from there it is the cue's, on its first beat", plays(seen, at(9) + 100, 64, at(9)), "the deck: %r" % seen.deck(at(9) + 100))
    test.same("... the hot cues' lights do not change for it: before, while it waits, after", lights_of(seen, HOT_A_LIGHT, HOT_B_LIGHT), [("lit", "lit")] * 3)
    seen = test.run(test.stick("hot_beats"), began + [press(at(8.4), HOT_B), (at(14), "TRACE")])
    test.true("... and the beats we send to the other players run on through it, the cue's from its first on", *even(seen, 4, 12, 9, 64))
    seen = test.run(test.stick("hot_late"), began + [press(at(8) + 30, HOT_B), (at(8) + 60, "TRACE")])
    test.true("pressed 30 ms after a beat: at once, and as much further on in the cue", plays(seen, at(8) + 60, 64, at(8)), "the deck: %r" % seen.deck(at(8) + 60))
    seen = test.run(test.stick("hot_first"), began + [press(at(8.4), HOT_B), press(at(8.5), PLAY), press(at(8.7), CUE), (at(10), "TRACE"), press(at(10.4), PLAY), (at(12), "TRACE")])
    test.true("PLAY/PAUSE and CUE before it comes: they do nothing, and it comes", plays(seen, at(10), 65, at(10)), "the deck: %r" % seen.deck(at(10)))
    test.same("... and after it PLAY/PAUSE pauses again", seen.deck(at(12))["playing"], 0)
    down, up = press(at(8.4), HOT_B, held=-1), press(at(10.6), HOT_B, held=0)
    seen = test.run(test.stick("hot_slip"), began + [press(1000, SLIP), down, (at(10.4), "TRACE"), up, (at(11) - 15, "TRACE"), (at(11) + 100, "TRACE"), (at(17), "TRACE")])
    test.same("SLIP, hot cue B held from 0.4 to 2.6 beats on: it plays from beat 9 to beat 11", [plays(seen, ms, 65, at(10)) for ms in (at(10.4), at(11) - 15)], [True, True])
    test.true("... and there the track is back where it would have been", plays(seen, at(11) + 100, 11, at(11)) and not seen.deck(at(11) + 100)["slipping"], "the deck: %r" % seen.deck(at(11) + 100))
    test.true("... and our beats run on through both", *even(seen, 5, 15, 11, 11))
    at_once = test.stick("hot_at_once")
    at_once.put_settings("quantize=0\n", EXPORTED)
    seen = test.run(at_once, began + [press(at(8.4), HOT_B), (at(8.4) + 30, "TRACE")])
    test.true("with QUANTIZE off: at once, from its first frame, as before", plays(seen, at(8.4) + 30, 64, at(8.4)), "the deck: %r" % seen.deck(at(8.4) + 30))
    left = began + [press(at(8.1), LOOP_4), press(at(10.3), RELOOP), (at(20.3), "LEDS"), (at(20.3) + 1, "SHOT before.ppm"), press(at(20.4), RELOOP), (at(20.7), "LEDS"),
                    (at(20.7) + 1, "SHOT waits.ppm"), (at(21) - 15, "TRACE")]
    seen = test.run(test.stick("reloop_waits"), left + [(at(21) + 100, "TRACE"), (at(21) + 101, "LEDS")])
    test.true("a loop of AUTO LOOP 4 left long ago, RELOOP at 0.4 of a beat: the music plays on to the next beat", plays(seen, at(21) - 15, 20, at(20)), "the deck: %r" % seen.deck(at(21) - 15))
    test.true("... and from there the loop's, which runs", plays(seen, at(21) + 100, 8, at(21)) and seen.deck(at(21) + 100)["loop"] == 1, "the deck: %r" % seen.deck(at(21) + 100))
    test.same("... the lights show the loop as running from the button on: LOOP IN, LOOP OUT, AUTO LOOP 4", lights_of(seen, LOOP_IN_LIGHT, LOOP_OUT_LIGHT, LOOP_4_LIGHT),
              [("lit", "lit", "dark"), ("lit", "lit", "lit"), ("lit", "lit", "lit")])
    test.same("... and so does the screen", [loop_words(seen.screen(name)) for name in ("before", "waits")], ["RELOOP", "LOOP 4 beats"])
    seen = test.run(test.stick("reloop_beats"), left + [(at(27), "TRACE")])
    test.true("... and our beats run on through it", *even(seen, 14, 24, 21, 8))
    seen = test.run(test.stick("reloop_again"), left[:-1] + [press(at(20.8), RELOOP), (at(20.9), "LEDS"), (at(21) + 100, "TRACE")])
    test.true("RELOOP again before it comes: that does nothing, and it comes", plays(seen, at(21) + 100, 8, at(21)) and seen.deck(at(21) + 100)["loop"] == 1, "the deck: %r" % seen.deck(at(21) + 100))
    test.same("... and AUTO LOOP 4 stays lit", lights_of(seen, LOOP_4_LIGHT), [("dark",), ("lit",), ("lit",)])
    paused = began + [press(at(8.1), LOOP_4), press(at(10.3), RELOOP), press(at(14.3), PLAY), press(at(16), RELOOP), (at(18), "TRACE"), (at(18) + 1, "LEDS"), press(at(18.5), PLAY), (at(23.5), "TRACE")]
    seen = test.run(test.stick("reloop_paused"), paused)
    deck = seen.deck(at(18))
    test.same("RELOOP on a paused deck, VINYL mode: it goes to the loop's first frame and stays paused there, the loop's lights and PLAY's as ever", [(deck["pos"], deck["playing"], deck["loop"])] + lights_of(seen, PLAY_LIGHT, LOOP_4_LIGHT),
              [(track.beat_frame(8), 0, 1), ("blinks", "lit")])
    deck = seen.deck(at(23.5))
    test.true("... and PLAY plays the loop", deck["playing"] == 1 and deck["loop"] == 1 and plays(seen, at(23.5), 8, at(22.5)), "the deck: %r" % deck)
    seen = test.run(test.stick("reloop_starts"), [began[0], press(50, VINYL)] + paused[1:-3] + [(at(18), "TRACE"), (at(18) + 1, "LEDS")])
    deck = seen.deck(at(18))
    test.true("... in CDJ mode: it starts there, and the loop runs", deck["loop"] == 1 and plays(seen, at(18), 10, at(18)), "the deck: %r" % deck)
    test.same("... PLAY's light and LOOP IN's as on any deck that plays a loop", lights_of(seen, PLAY_LIGHT, LOOP_IN_LIGHT), [("lit", "lit")])
    seen = test.run(test.stick("halved"), began + [press(at(8.1), LOOP_4), press(at(11.3), LOOP_HALVED), (at(12) - 15, "TRACE"), (at(12) + 100, "TRACE"), (at(14) + 100, "TRACE")])
    deck = seen.deck(at(12) - 15)
    test.true("a loop of 4 beats halved at 3.3 of it: the music plays the fourth beat out", plays(seen, at(12) - 15, 11, at(11)), "the deck: %r" % deck)
    whole_beat = RATE * 60 // 124
    test.same("... the loop is two beats long from the button on", deck["loop_out"] - deck["loop_in"], 2 * whole_beat)
    test.same("... and begins at its start with the next beat, and two beats later again", [plays(seen, at(n) + 100, 8, at(n)) for n in (12, 14)], [True, True])
    seen = test.run(test.stick("halved_beats"), began + [press(at(8.1), LOOP_4), press(at(11.3), LOOP_HALVED), (at(18), "TRACE")])
    test.true("... and our beats run on through it", *even(seen, 9, 16, 12, 8))
    seen = test.run(test.stick("halved_beats_early"), began + [press(at(8.1), LOOP_4), press(at(10.3), LOOP_HALVED), (at(18), "TRACE")])
    test.true("... halved at 2.3 of it too: the beat that is heard as the loop begins is its first", *even(seen, 9, 16, 11, 8))
    seen = test.run(test.stick("smaller"), began + [
        press(at(8.1), LOOP_4), press(at(11.3), LOOP_2), (at(12) - 15, "TRACE"), (at(12) + 100, "TRACE"), (at(12) + 101, "LEDS"), (at(12) + 102, "SHOT two.ppm"), press(at(15.4), LOOP_2), (at(17) + 100, "TRACE")])
    deck = seen.deck(at(12) + 100)
    test.true("AUTO LOOP 2 at 3.3 of a loop of 4 beats: the fourth beat is played out, then that loop begins at its start, two beats long",
              plays(seen, at(12) - 15, 11, at(11)) and plays(seen, at(12) + 100, 8, at(12)) and (deck["loop_in"], deck["loop_out"] - deck["loop_in"]) == (track.beat_frame(8), 2 * whole_beat), "the deck: %r" % deck)
    test.same("... the screen says so, and AUTO LOOP 2 is lit, no longer 4", [loop_words(seen.screen("two"))] + lights_of(seen, LOOP_2_LIGHT, LOOP_4_LIGHT), ["LOOP 2 beats", ("lit", "dark")])
    deck = seen.deck(at(17) + 100)
    test.true("... and AUTO LOOP 2 again ends it", deck["loop"] == 0 and plays(seen, at(17) + 100, 11, at(17)), "the deck: %r" % deck)
    seen = test.run(test.stick("smaller_by_hand"), began + [
        press(at(8.1), LOOP_IN), press(at(12.1), LOOP_OUT), press(at(15.3), LOOP_2), (at(16) + 100, "TRACE"), (at(16) + 101, "LEDS"), press(at(17.4), LOOP_2), (at(19) + 100, "TRACE")])
    test.true("... the same in a loop set by hand: that button is lit then, and ends it", plays(seen, at(16) + 100, 8, at(16)) and lights_of(seen, LOOP_2_LIGHT) == [("lit",)] and seen.deck(at(19) + 100)["loop"] == 0,
              "the lights: %r, the deck: %r" % (lights_of(seen, LOOP_2_LIGHT), seen.deck(at(19) + 100)))
    seen = test.run(test.stick("loop_keys_wait"), began + [
        (at(8.2), "LEDS"), press(at(8.3), HOT_B), press(at(8.45), LOOP_4), press(at(8.55), LOOP_IN), press(at(8.65), LOOP_OUT), press(at(8.75), LOOP_ROLL, held=-1), (at(8.9), "LEDS"), (at(9) + 100, "TRACE"),
        press(at(9.4), LOOP_ROLL, held=0), (at(9.6), "LEDS"), (at(14) + 100, "TRACE")])
    deck = seen.deck(at(14) + 100)
    test.true("AUTO LOOP 4, LOOP IN, LOOP OUT and LOOP ROLL while hot cue B waits: they do nothing, as on a CDJ; it comes with the beat and plays on", plays(seen, at(9) + 100, 64, at(9)) and plays(seen, at(14) + 100, 69, at(14)) and
              (deck["loop"], deck["slipping"]) == (0, 0), "the deck: %r" % deck)
    lights = lights_of(seen, LOOP_IN_LIGHT, LOOP_OUT_LIGHT, LOOP_2_LIGHT, LOOP_4_LIGHT, SLIP_LIGHT)
    test.same("... and their lights stay as they were", lights, [lights[0]] * 3)
    seen = test.run(test.stick("roll_waits"), left[:-3] + [
        press(at(20.6), LOOP_2), press(at(20.7), LOOP_ROLL, held=-1), press(at(21.5), LOOP_ROLL, held=0), (at(23) + 100, "TRACE"), (at(23) + 101, "LEDS")])
    deck = seen.deck(at(23) + 100)
    test.true("AUTO LOOP 2 and LOOP ROLL pressed while RELOOP waits, the roll let go after: the loop that comes is the one that was left, and runs on, with its own button lit",
              plays(seen, at(23) + 100, 10, at(23)) and deck["loop"] == 1 and deck["loop_out"] - deck["loop_in"] == 4 * whole_beat and lights_of(seen, LOOP_2_LIGHT, LOOP_4_LIGHT)[-1] == ("dark", "lit"),
              "the deck: %r, the lights: %r" % (deck, lights_of(seen, LOOP_2_LIGHT, LOOP_4_LIGHT)))
    seen = test.run(test.stick("bigger"), began + [
        press(at(8.1), LOOP_2), press(at(9.3), LOOP_4), (at(11) + 100, "TRACE"), (at(11) + 101, "LEDS"), (at(11) + 102, "SHOT four.ppm"), (at(12) + 100, "TRACE"), (at(17), "TRACE")])
    deck = seen.deck(at(12) + 100)
    test.true("AUTO LOOP 4 at 1.3 of a loop of 2 beats: the music plays on to the fourth beat's end, and then begins at the loop's start", plays(seen, at(11) + 100, 11, at(11)) and plays(seen, at(12) + 100, 8, at(12)) and
              (deck["loop_in"], deck["loop_out"] - deck["loop_in"]) == (track.beat_frame(8), 4 * whole_beat), "the deck: %r" % deck)
    test.same("... the screen says so, and AUTO LOOP 4 is lit, no longer 2", [loop_words(seen.screen("four"))] + lights_of(seen, LOOP_2_LIGHT, LOOP_4_LIGHT), ["LOOP 4 beats", ("dark", "lit")])
    test.true("... and our beats run on through it", *even(seen, 5, 15, 12, 8))
    free = test.stick("sizes_at_once")
    free.put_settings("quantize=0\n", EXPORTED)
    seen = test.run(free, began + [press(at(8), LOOP_4), press(at(9.3), LOOP_2), (at(9.3) + 200, "TRACE"), (at(9.3) + 201, "LEDS"), press(at(10.8), LOOP_8), (at(10.8) + 200, "TRACE"), (at(17.3), "TRACE")])
    decks = [(seen.deck(ms), ms - since) for ms, since in ((at(9.3) + 200, at(9.3)), (at(10.8) + 200, at(10.8)), (at(17.3), at(10.8)))]
    test.true("QUANTIZE off: AUTO LOOP 2 at 1.3 of a loop of 4 beats, AUTO LOOP 8 at 1.5 of that: back to the loop's start at once each time, and the new size runs",
              all(abs(deck["pos"] - deck["loop_in"] - gone * RATE / 1000) < 600 for deck, gone in decks) and [(deck["loop_out"] - deck["loop_in"]) // whole_beat for deck, gone in decks] == [2, 8, 8] and
              lights_of(seen, LOOP_2_LIGHT) == [("lit",)], "the decks: %r" % decks)
    seen = test.run(test.stick("roll_in_a_loop"), began + [press(at(8.1), LOOP_8), press(at(13.2), LOOP_ROLL, held=-1), (at(13.8), "TRACE")])
    deck = seen.deck(at(13.8))
    test.same("LOOP ROLL of 4 beats in a loop of 8: it rolls where the music is", (deck["loop"], deck["loop_in"], deck["loop_out"] - deck["loop_in"]), (1, track.beat_frame(13), 4 * whole_beat))
    test.same("... and his CUE point stays, at the start of the loop of 8", deck["cue"], track.beat_frame(8))


@part("folder", 11)
def folder_of_playlists(test):
    """a folder of playlists opens, as on a CDJ: in with BROWSE's push, out with BACK, the lists in rekordbox's order"""
    walk_the_folders(test, "usb", [(100, "PLAYLISTS")], "")
    tracks_from_a_folder(test)
    damaged_folders(test)


@part("folder_link", 6)
def folder_of_the_other_player(test):
    """the same on the other player's stick"""
    walk_the_folders(test, "link", [(50, "LINK"), (2700, "PLAYLISTS")], "LINK MDJ sim  ", link=True)


def bar_and_rows(screen):
    return screen.text(SMALL, 6, 2, 60), screen.text_right(SMALL, 474, 2, 9), list_rows(screen)


TOP = ["    SYNTH LIST A | 2 tracks", "[+] SYNTH FOLDER | 3 items", "    SYNTH LIST D | 1 tracks"]
IN_FOLDER = ["    SYNTH LIST B | 3 tracks", "[+] SYNTH DEEPER | 1 item", "[+] SYNTH EMPTY | 0 items"]
IN_DEEPER = ["    SYNTH LIST C | 3 tracks"]


def walk_the_folders(test, name, first, source, link=False):
    """down into every folder by the buttons and up again, on the own stick or the other player's"""
    at = first[-1][0]
    shot = lambda ms, what: (at + ms, "SHOT %s.ppm" % what)                                # noqa: E731
    down = [shot(100, "top"), (at + 200, "ROTARY 1"), press(at + 300, PUSH), shot(500, "folder"), (at + 600, "ROTARY 1"), press(at + 700, PUSH), shot(900, "deeper"),
            press(at + 1000, PUSH), shot(1200, "list")]
    up = [press(at + 1300, BACK), shot(1500, "up_1"), press(at + 1600, BACK), shot(1800, "up_2"), (at + 1900, "ROTARY 1"), press(at + 2000, PUSH), shot(2200, "empty"),
          press(at + 2300, PUSH), shot(2500, "still"), press(at + 2600, BACK), shot(2800, "up_3"), press(at + 2900, BACK), shot(3100, "up_4"), press(at + 3200, BACK), shot(3400, "up_5")]
    seen = test.run(test.stick("folder_" + name), first + down + up, link=link)
    look = {what: bar_and_rows(seen.screen(what)) for what in ("top", "folder", "deeper", "empty", "still", "up_1", "up_2", "up_3", "up_4")}
    where = " (%s)" % name
    test.same("the first level: the lists and the folder, with how much is in each" + where, look["top"], (source + "PLAYLISTS", "1/3", TOP))
    test.same("the push on a folder opens it: its name, its lists, a folder in it" + where, look["folder"], (source + "PLAYLISTS  SYNTH FOLDER", "1/3", IN_FOLDER))
    test.same("that one opens too, and a list in it" + where, [look["deeper"], seen.screen("list").text(SMALL, 6, 2, 60)],
              [(source + "PLAYLISTS  SYNTH DEEPER", "1/1", IN_DEEPER), source + "PLAYLIST  SYNTH LIST C"])
    test.same("BACK, level by level, each time on the row it came from" + where, [look["up_1"], look["up_2"]], [look["deeper"], (source + "PLAYLISTS  SYNTH FOLDER", "2/3", IN_FOLDER)])
    test.same("an empty folder opens, empty, and the push does nothing in it" + where, [look["empty"], look["still"]], [(source + "PLAYLISTS  SYNTH EMPTY", "0/0", [])] * 2)
    test.same("BACK from it, from the folder, and from the first level" + where, [look["up_3"], look["up_4"], seen.screen("up_5").text(MEDIUM, 12, 38, 10)],
              [(source + "PLAYLISTS  SYNTH FOLDER", "3/3", IN_FOLDER), (source + "PLAYLISTS", "2/3", TOP), "PLAYLIST"])


def tracks_from_a_folder(test):
    """TRACK SEARCH and CONTINUE go on in the list the track was picked from: C has the tracks 3, 1 and 4"""
    into_c = [(100, "PLAYLISTS"), (200, "ROTARY 1"), press(300, PUSH), (400, "ROTARY 1"), press(500, PUSH), press(600, PUSH), press(700, PUSH)]
    seen = test.run(test.stick("folder_search"), into_c + [(1000, "SHOT picked.ppm"), press(1100, NEXT_TRACK), (1500, "SHOT next.ppm"), (1600, "PLAY"),
                                                          (1700, "SEEK 179500"), (5000, "SHOT on.ppm")])
    titles = [seen.screen(name).text(MEDIUM, 50, 3, 20) for name in ("picked", "next", "on")]
    test.same("a track picked in a list inside two folders; TRACK SEARCH forward: the next of that list", titles[:2], ["SYNTH BRAVO", "SYNTH DELTA"])
    test.same("... and at its end CONTINUE goes on in that list", titles[2], "SYNTH CHARLIE")


def damaged_folders(test):
    """a library whose folders lead nowhere, or round in a ring: every list can still be reached"""
    def changed(name, parents):
        stick = test.stick("folder_" + name)
        library = stick.path("PIONEER", "rekordbox")
        os.remove(library)
        shutil.copytree(os.path.join(test.library, "PIONEER", "rekordbox"), library)
        with open(library + "/export.pdb", "r+b") as f:
            data = f.read()
            for number, parent, place, title, holds in screens_stick.tree_of(LISTS):
                row = struct.pack("<IIII", 0, place, number, isinstance(holds, list))
                if title in parents:
                    f.seek(data.index(struct.pack("<I", parent) + row))
                    f.write(struct.pack("<I", parents[title]))
        seen = test.run(stick, [(100, "PLAYLISTS"), (200, "SHOT top.ppm")])
        return list_rows(seen.screen("top"))

    test.same("a list whose folder is not in the library stands on the first level", changed("lost", {"SYNTH LIST C": 99}), TOP + IN_DEEPER)
    test.same("one whose folder is a playlist too", changed("wrong", {"SYNTH LIST C": 1}), TOP + IN_DEEPER)
    in_a_ring = sorted(row.split(" | ")[0] for row in changed("ring", {"SYNTH FOLDER": 4}))
    test.same("two folders inside each other: they, and all that is in them", in_a_ring, sorted(row.split(" | ")[0] for row in TOP + IN_FOLDER + IN_DEEPER))


@part("keylock_word", 1)
def keylock_on_the_screen(test):
    """what the screen calls KEYLOCK: MASTER TEMPO, as a CDJ (he was asked, and chose it)"""
    seen = test.run(test.stick("word"), [(0, "LOAD 1"), press(200, KEYLOCK), (400, "SHOT on.ppm")])
    test.same("KEYLOCK pressed: the screen says", keylock_word(seen.screen("on")), "MASTER TEMPO")


@part("wave_button", 8)
def wave_without_bands(test):
    """WAVE (SHIFT + REV) on a track without a three-band waveform"""
    seen = test.run(test.stick("wave"), [(0, "LOAD %d" % NO_BANDS), (3000, "SHOT before.ppm"), press(3100, WAVE), (3300, "SHOT after.ppm"), press(3400, WAVE),
                                         (3600, "SHOT again.ppm"), press(3700, WAVE), (7000, "LOAD 1"), (10000, "SHOT next.ppm"), press(10100, WAVE), (10300, "SHOT rgb.ppm")])
    before, after = seen.screen("before"), seen.screen("after")
    test.true("the waveform stays as it was", all(before.at(x, y) == after.at(x, y) for x in range(480) for y in range(46, 200)))
    test.same("and a message says why", message(after), "NO 3-BAND WAVEFORM ON THIS TRACK")
    test.same("WAVE again: what it did", message(seen.screen("again")), "3-BAND WAVEFORM OFF")
    test.true("the next track, which has one, is drawn in three bands", drawn_in_bands(seen.screen("next")))
    test.true("WAVE there changes the waveform", not drawn_in_bands(seen.screen("rgb")))
    test.same("... without a word", message(seen.screen("rgb")), message(seen.screen("next")))
    blue = test.stick("wave_blue")
    blue.put_settings("wave=2\n", EXPORTED)
    seen = test.run(blue, [(0, "LOAD %d" % NO_BANDS), (3000, "SHOT blue.ppm"), press(3100, WAVE), (3300, "SHOT rgb.ppm")])
    before, after = seen.screen("blue"), seen.screen("rgb")
    test.true("from My Settings' blue WAVE goes to RGB, which shows", any(before.at(x, y) != after.at(x, y) for x in range(480) for y in range(46, 200)))
    test.same("... so nothing is said", message(after), "")


@part("hot_cue_bank", 4)
def bank_after_a_load(test):
    """which hot cues the four buttons drive once another track is loaded"""
    steps = [(0, "LOAD 1")] + shift_tap(200) + [(600, "SHOT tapped.ppm"), (3000, "LOAD 5"), (3300, "SHOT loaded.ppm")]
    seen = test.run(test.stick("bank"), steps)
    test.same("SHIFT was tapped: E to H", live_cues(seen.screen("tapped")), "EFGH")
    test.same("another track is loaded: A to D again", live_cues(seen.screen("loaded")), "ABCD")
    ends = [(0, "LOAD 1"), press(100, PLAY)] + shift_tap(200) + [(600, "SEEK 179500"), (4000, "SHOT next.ppm")]
    test.same("CONTINUE's next track too", live_cues(test.run(test.stick("bank_next"), ends).screen("next")), "ABCD")
    locked = test.stick("bank_locked")
    locked.put_settings("load_lock=1\n", EXPORTED)
    seen = test.run(locked, [(0, "LOAD 1"), press(100, PLAY)] + shift_tap(200) + [(1000, "LOAD 5"), (1300, "SHOT refused.ppm")])
    test.same("a load that LOAD LOCK refuses: the buttons stay as they are", live_cues(seen.screen("refused")), "EFGH")


@part("shift_cue", 4)
def shift_and_cue(test):
    """CUE pressed while SHIFT is held"""
    steps = [(0, "LOAD 1"), press(200, PLAY), (3000, "TRACE"), press(3100, SHIFT_CUE), (3600, "TRACE"), press(3700, PLAY), (4500, "TRACE"), press(4600, SHIFT_CUE), (4800, "TRACE"),
             (5000, "LADDER 0 8 -1"), (5500, "TRACE"), (5600, "LADDER 0 0 0 1"), (6000, "TRACE")]
    seen = test.run(test.stick("shift_cue"), steps)
    before, after = seen.deck(3000), seen.deck(3600)
    test.same("on a playing track: the music goes on", [before["playing"], after["playing"]], [1, 1])
    on = after["pos"] - before["pos"]
    test.true("... without a jump", abs(on - RATE * 600 // 1000) < 300, "%d frames in 0.6 s" % on)
    paused, pressed = seen.deck(4500), seen.deck(4800)
    test.same("on a paused track: it stands where it stood, its cue point too", [pressed["playing"], pressed["pos"], pressed["cue"]], [0, paused["pos"], paused["cue"]])
    held, let_go = seen.deck(5500), seen.deck(6000)
    test.same("CUE held alone, and SHIFT pressed before it is let go: the preview ends as ever", [held["playing"], let_go["playing"], let_go["pos"]], [1, 0, let_go["cue"]])


# ---- a track that cannot be played, in the list that TRACK SEARCH and CONTINUE go along (Q305) ----
# P plays; a: an AAC; g: its file is gone; w: a WAV with a damaged header; r: one at 384 kHz; m: an MP3 without a frame in it, known only once it loads;
# x: not a row of the library at all; =: the track before it once more
BAD_FILES = {"a": "aac01.m4a", "g": "gone1.mp3", "w": "bad01.wav", "r": "big01.wav", "m": "bad01.mp3"}      # as long as the good one's name: it is written over it
ROWS = ["PaP", "PagwrmP", "PPagw", "agP", "PPma", "PxP", "P" + "a" * 60 + "P", "PmP", "PPaw", "PmmP", "Pa" + "=" * 59 + "P", "P" + "a" * 60]
NONE_LEFT = "NO MORE TRACKS THAT CAN BE PLAYED"


def skipped(n):
    return "%d TRACK%s SKIPPED: CANNOT BE PLAYED" % (n, "" if n == 1 else "S")


def wav_head(rate, kind=1):
    return b"RIFF" + struct.pack("<I", 100036) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, kind, 2, rate, rate * 4, 4, 16) + b"data" + struct.pack("<I", 100000)


def build_bad_library(root):
    """a library with a playlist for each of ROWS, its tracks named by the list and their place in it: SYNTH 2.03 is the third of the second"""
    tracks, lists, files = [], [], {}
    for n, row in enumerate(ROWS, 1):
        ids = []
        for place, kind in enumerate(row, 1):
            ids.append(9999 if kind == "x" else ids[-1] if kind == "=" else len(tracks) + 1)
            if kind not in "x=":
                tracks.append(Track(ids[-1], "SYNTH %d.%02d" % (n, place), "SYNTH ARTIST A", "Am", 12000))
                files[tracks[-1].title] = BAD_FILES.get(kind)
        lists.append(("SYNTH ROW %d" % n, tuple(ids)))
    screens_stick.build(root, tracks, lists)
    good = os.path.basename(screens_stick.SOUND).encode()
    with open(root + "/PIONEER/rekordbox/export.pdb", "r+b") as f:
        data = bytearray(f.read())
        for title, name in files.items():
            if name:
                at = data.index(good, data.index(title.encode()))
                data[at:at + len(good)] = name.encode()
        f.seek(0)
        f.write(data)
    folder = os.path.dirname(root + screens_stick.SOUND)
    for name, body in (("bad01.wav", wav_head(44100, 2) + bytes(1000)), ("big01.wav", wav_head(384000) + bytes(100000)), ("bad01.mp3", bytes(range(1, 200)) * 600)):
        with open(os.path.join(folder, name), "wb") as f:
            f.write(body)


def picked(row, place, ms=100):
    """the steps that open a playlist and load one of its tracks"""
    return [(ms, "PLAYLISTS"), (ms + 50, "ROTARY %d" % (row - 1)), press(ms + 100, PUSH), (ms + 200, "ROTARY %d" % (place - 1)), press(ms + 300, PUSH)]


def bad_session(test, steps, at, link=False, settings=""):
    """a session on a stick with the bad tracks, and what stands on its deck at the end"""
    stick = Stick(os.path.join(test.work, "stick_bad_%d" % test.runs), os.path.join(test.work, "bad"))
    if settings:
        stick.put_settings(settings, EXPORTED)
    return test.run(stick, steps + [(at, "SHOT end.ppm"), (at + 50, "TRACE")], link=link)


def deck_after(test, steps, at, link=False, settings=""):
    """the title on the deck at the end of such a session, whether it plays, and the message; on an empty deck its two lines"""
    seen = bad_session(test, steps, at, link, settings)
    screen = seen.screen("end")
    title = screen.text(MEDIUM, 50, 3, 20)
    if not title.startswith("SYNTH"):
        return screen.text(MEDIUM, 6, 6, 40), None, screen.text(MEDIUM, 6, 206, 40)
    return title, seen.deck(at + 50)["playing"], message(screen)


@part("bad_tracks", 29)
def tracks_that_cannot_be_played(test):
    """TRACK SEARCH and CONTINUE pass over a track that cannot be played, and say so; one picked in the browser is refused as before"""
    build_bad_library(os.path.join(test.work, "bad"))

    def look(what, steps, at, known, settings=""):
        test.same(what, deck_after(test, steps, at, settings=settings), known)

    plays, forward, back = [press(1000, PLAY)], [press(2000, NEXT_TRACK)], [press(2000, TRACK_BEFORE)]
    look("TRACK SEARCH on a playing track, the next one an AAC: the one after it plays, and the screen says that one was skipped", picked(1, 1) + plays + forward, 3000, ("SYNTH 1.03", 1, skipped(1)))
    look("... on a paused one: the one after it stands", picked(1, 1) + forward, 3000, ("SYNTH 1.03", 0, skipped(1)))
    look("an AAC, a file that is gone, a damaged WAV, one at 384 kHz and a broken MP3 in a row", picked(2, 1) + plays + forward, 4000, ("SYNTH 2.07", 1, skipped(5)))
    look("TRACK SEARCH back over the same five", picked(2, 7) + plays + back, 4000, ("SYNTH 2.01", 1, skipped(5)))
    look("nothing after it plays: the track that plays goes on, and the screen says so", picked(3, 2) + plays + forward, 3000, ("SYNTH 3.02", 1, NONE_LEFT))
    look("TRACK SEARCH back, nothing before it plays: to the start of this one", picked(4, 3) + plays + back, 3000, ("SYNTH 4.03", 1, NONE_LEFT))
    place = bad_session(test, picked(4, 3) + plays + back, 3000).deck(3050)["pos"]
    test.true("... by its place", abs(place - RATE) < RATE // 4, "%d frames a second after the button" % place)
    look("a broken MP3 and an AAC at the end of the list: the first took the old track off the deck, so it is empty", picked(5, 2) + plays + forward, 3500, ("Turn BROWSE to pick a track", None, NONE_LEFT))
    ends = plays + [(1500, "SEEK 180000")]
    look("CONTINUE: at the end of a track the next that plays, not the AAC", picked(1, 1) + ends, 4000, ("SYNTH 1.03", 1, skipped(1)))
    look("... over all five", picked(2, 1) + ends, 4500, ("SYNTH 2.07", 1, skipped(5)))
    look("... and none left: the old track stands at its end", picked(3, 2) + ends, 4000, ("SYNTH 3.02", 0, NONE_LEFT))
    look("a playlist with a track that the library does not have", picked(6, 1) + plays + forward, 3000, ("SYNTH 6.03", 1, skipped(1)))
    look("sixty bad ones in a row: it stops at fifty, and the old track plays on", picked(7, 1) + plays + forward, 3500, ("SYNTH 7.01", 1, "50 TRACKS IN A ROW CANNOT BE PLAYED"))
    look("all tracks of the library, in the order of their titles", [(100, "LOAD 1")] + plays + forward, 3000, ("SYNTH 1.03", 1, skipped(1)))
    look("an AAC picked in the browser: refused, the track in place plays on, as before", picked(1, 1) + plays + picked(1, 2, 1500), 2500, ("SYNTH 1.01", 1, "AAC NOT SUPPORTED"))
    look("a broken MP3 picked there: the deck is empty, as before", picked(1, 1) + plays + picked(8, 2, 1500), 2500, ("Turn BROWSE to pick a track", None, "CANNOT LOAD THIS TRACK"))
    look("AUTO CUE off and the track paused, a broken MP3 next: the one after it stands, though the deck was empty in between", picked(8, 1) + plays + forward, 3500, ("SYNTH 8.03", 0, skipped(1)),
         settings="auto_cue=0\n")
    lock = [(50, "LOADLOCK 1")]
    look("LOAD LOCK on: TRACK SEARCH on a playing track is refused, nothing is skipped", lock + picked(1, 1) + plays + forward, 3000, ("SYNTH 1.01", 1, "LOAD LOCK: PAUSE FIRST"))
    look("... CONTINUE is not asked, as before", lock + picked(1, 1) + ends, 4000, ("SYNTH 1.03", 1, skipped(1)))
    look("... and LOAD LOCK is still on after it", lock + picked(1, 1) + ends + [press(4000, TRACK_BEFORE)], 4500, ("SYNTH 1.03", 1, "LOAD LOCK: PAUSE FIRST"))
    look("AUTO CUE off and the track on its cue point, two broken MP3s next: the one after them starts at once, as it would without them", picked(10, 1) + [press(1500, CUE)] + forward, 4000,
         ("SYNTH 10.04", 1, skipped(2)), settings="auto_cue=0\n")
    sixty_bad_ones(test, look, plays + forward)


def sixty_bad_ones(test, look, search):
    """a walk that gave up after fifty of them"""
    on = search + [press(3500, NEXT_TRACK)]
    look("sixty bad ones in a row, TRACK SEARCH pressed again: it goes on where it had stopped", picked(7, 1) + on, 5000, ("SYNTH 7.62", 1, skipped(10)))
    look("... one bad track sixty times over in a playlist: the same", picked(11, 1) + on, 5000, ("SYNTH 11.62", 1, skipped(10)))
    first_of_them = sum(len(row) - row.count("x") for row in ROWS[:6]) + 1
    look("... in the list of all tracks as well", [(100, "LOAD %d" % first_of_them)] + on, 5000, ("SYNTH 7.62", 1, skipped(10)))
    look("... another track picked meanwhile: TRACK SEARCH goes on from that one", picked(7, 1) + search + picked(1, 1, 3000) + [press(4500, NEXT_TRACK)], 5500, ("SYNTH 1.03", 0, skipped(1)))
    look("CONTINUE gave up after fifty, and TRACK SEARCH is pressed then: it goes on, and what it finds plays, as nobody stopped the music", picked(7, 1) + [press(1000, PLAY), (1500, "SEEK 180000"), press(4500, NEXT_TRACK)], 6000,
         ("SYNTH 7.62", 1, skipped(10)))
    gave_up = "50 TRACKS IN A ROW CANNOT BE PLAYED"
    thrice = bad_session(test, picked(12, 1) + on + [press(5000, NEXT_TRACK)], 6500)
    test.same("... none of the sixty is followed by a good one: the third press begins at the track that plays again", [m for m in thrice.messages if m in (gave_up, NONE_LEFT)], [gave_up, NONE_LEFT, gave_up])
    twice = bad_session(test, picked(3, 2) + on, 5000)
    test.same("... a list that ends after three: so does the second", [m for m in twice.messages if m in (gave_up, NONE_LEFT)], [NONE_LEFT, NONE_LEFT])
    back = bad_session(test, picked(7, 1) + search + [press(3500, TRACK_BEFORE)], 4500)
    test.same("... TRACK SEARCH back: to the start of the track that plays, which is not looked for from there", [back.log.count("\nloaded "), back.deck(4550)["pos"] < 2 * RATE], [1, True])


@part("bad_tracks_link", 3)
def bad_tracks_of_the_other_player(test):
    """TRACK SEARCH past the tracks that cannot be played on the other player's stick"""
    bad = os.path.join(test.work, "bad")
    build_bad_library(bad)

    def look(what, row, place, at, known):
        steps = [(50, "LINK")] + picked(row, place, 2700) + [press(3600, PLAY), press(4600, NEXT_TRACK)]
        test.same(what, deck_after(test, steps, at, link=bad), known)

    look("over all five", 2, 1, 6500, ("SYNTH 2.07", 1, skipped(5)))
    look("none left, an AAC and a damaged WAV: the old track plays on", 9, 2, 5600, ("SYNTH 9.02", 1, NONE_LEFT))
    look("... an MP3 that is gone among them, which there is known only as it loads: the deck is empty", 3, 2, 5600, ("Turn BROWSE to pick a track", None, NONE_LEFT))


# ---- the track's end ----
WHITE, YELLOW, RED = rgb565(255, 255, 255), rgb565(255, 255, 0), rgb565(255, 80, 80)
ENDS = screens_stick.sound_frames() - 2                     # the frame on which the deck stops


def slip_marks(screen):
    """the small waveform's two marks for SLIP: the columns of the yellow one, where the music is, and of the white one, where the track is"""
    lines = screen.uprights(0, 479, (160, 200))
    return [x for x, c in lines.items() if c == YELLOW], [x for x, c in lines.items() if c == WHITE]


def mark_at(frame):
    """the columns of a mark at that frame: two of the 480, at the track's end the last two"""
    x = min(frame * 480 // (ENDS + 2), 478)
    return [x, x + 1]


def brightness(screen, *columns):
    """how bright the small waveform is in these columns, 0 to 255: what is played is drawn half as bright"""
    return [max(rgb888(screen.at(x, 180))) for x in columns]


def slip_word_red(screen):
    return any(screen.at(x, y) == RED for x in range(400, 424) for y in range(206, 218))


def drawn_left_of_the_needle(screen):
    """how many of the big waveform's 200 columns left of the middle have more than the ground in them"""
    return sum(screen.at(x, 98) != rgb565(8, 8, 12) for x in range(30, 230))


@part("track_end", 10)
def at_the_tracks_end(test):
    """a slip whose track ends behind it, and a loop longer than what is left, as on a CDJ-2000NXS2 (release A65, FINDINGS Addendum 107 §3g)"""
    steps = [(0, "PLAYMODE 1"), (0, "LOAD 1"), (100, "SEEK 175000"), press(150, SLIP), press(200, PLAY), (900, "LEDS"), (950, "SHOT on.ppm"), press(1000, PLAY),
             (3000, "LEDS"), (3050, "SHOT away.ppm"), (9000, "LEDS"), (9050, "SHOT over.ppm"), press(9200, PLAY), (9600, "LEDS"), (9650, "SHOT back.ppm")]
    seen = test.run(test.stick("slip_end"), steps)
    decks = {name: seen.deck(ms) for name, ms in (("on", 950), ("away", 3050), ("over", 9050), ("back", 9650))}
    screens = {name: seen.screen(name) for name in decks}
    marks = {name: slip_marks(screen) for name, screen in screens.items()}
    red = [slip_word_red(screen) for screen in screens.values()]
    test.same("SLIP is on and the music on its track: one mark in the small waveform, yellow", marks["on"], (mark_at(decks["on"]["pos"]), []))
    test.same("SLIP PAUSE: it stands where the music is, and a white one goes on with the track", marks["away"], (mark_at(decks["away"]["pos"]), mark_at(decks["away"]["shadow"])))
    test.same("... as the track has ended the white one stands in the last columns", marks["over"], (mark_at(decks["away"]["pos"]), mark_at(ENDS)))
    between, ahead = brightness(screens["over"], 471, 473, 475), brightness(screens["away"], 476, 478)
    test.true("... and all that lies before it is as dark as what was played", max(between) < 140 < 200 < min(ahead), "%r between the marks, %r ahead of both" % (between, ahead))
    test.same("SLIP's light: lit; it blinks while the track runs on behind the pause; lit again once that has ended, and after PLAY", lights_of(seen, SLIP_LIGHT), [("lit",), ("blinks",), ("lit",), ("lit",)])
    test.same("... and the word SLIP is red just as long", red, [False, True, False, False])
    stands = (decks["back"]["pos"], decks["back"]["playing"], marks["back"])
    test.same("PLAY then: the deck stands on the track's last frame, with one mark", stands, (ENDS, 0, (mark_at(ENDS), [])))
    test.true("... and left of the needle is the end of the track", drawn_left_of_the_needle(screens["back"]) > 190, "%d of 200 columns" % drawn_left_of_the_needle(screens["back"]))
    steps = [(0, "PLAYMODE 1"), (0, "LOAD 1"), (100, "SEEK 179400"), press(200, PLAY), press(300, LOOP_4), (2900, "SHOT cut.ppm"), press(3000, LOOP_HALVED), (3500, "SHOT half.ppm")]
    seen = test.run(test.stick("loop_end"), steps)
    cut, half = seen.deck(2900), seen.deck(3500)
    test.same("AUTO LOOP 4 with a second left: it ends with the track, goes round there, and the screen says 4", (cut["playing"], cut["loop"], cut["loop_out"], loop_words(seen.screen("cut"))), (1, 1, ENDS, "LOOP 4 beats"))
    test.same("LOOP 1/2X: it says 2", (half["playing"], half["loop"], loop_words(seen.screen("half"))), (1, 1, "LOOP 2 beats"))


def word_of_the_deck(screen):
    """PLAY, PAUSE or END, and how bright it is"""
    lit = [max(rgb888(screen.at(x, y))) for x in range(250, 280) for y in range(206, 218)]
    return screen.text(SMALL, 250, 206, 5), max(lit)


@part("at_its_end", 11)
def deck_at_its_end(test):
    """a deck that has played its track through, as on a CDJ-2000NXS2 (release A65, FINDINGS Addendum 107 §3h): its lights, its word, CUE and SEARCH; and with CONTINUE"""
    began = [(0, "PLAYMODE 1"), (0, "LOAD 1"), (100, "SEEK 178600"), press(200, PLAY), (3000, "LEDS"), (3010, "SHOT bright.ppm"), (3260, "SHOT dark.ppm")]
    seen = test.run(test.stick("end_cue"), began + [press(3500, PLAY), (3900, "TRACE"), press(4000, CUE), (4500, "TRACE"), (4510, "SHOT cue.ppm")])
    test.same("the lights of PLAY and CUE: lit, as while it plays", lights_of(seen), [("lit", "lit")])
    (word, bright), (same_word, dark) = (word_of_the_deck(seen.screen(name)) for name in ("bright", "dark"))
    test.true("the screen says END, and that blinks", (word, same_word) == ("END", "END") and bright > 2 * dark, "%r at %d, %r at %d" % (word, bright, same_word, dark))
    over, back = seen.deck(3900), seen.deck(4500)
    test.same("PLAY does nothing; CUE goes back to the cue point, which stays where it was", (over["pos"], over["playing"], back["pos"], back["playing"], back["cue"], word_of_the_deck(seen.screen("cue"))[0]),
              (ENDS, 0, over["cue"], 0, over["cue"], "PAUSE"))
    seen = test.run(test.stick("end_search"), began + [press(3500, SEARCH_BACK, -1), (4000, "TRACE"), press(4001, SEARCH_BACK, 0), (4500, "TRACE"), (4510, "SHOT on.ppm")])
    held, on = seen.deck(4000), seen.deck(4500)
    test.true("SEARCH back held for half a second: the deck goes back two, and plays on by itself", abs(ENDS - held["pos"] - 2 * RATE) < 4000 and on["playing"] == 1 and word_of_the_deck(seen.screen("on"))[0] == "PLAY",
              "it stood %d frames before the end, then: %r" % (ENDS - held["pos"], on))
    build_bad_library(os.path.join(test.work, "bad"))
    ends = picked(3, 2) + [press(1000, PLAY), (1500, "SEEK 180000")]
    test.same("CONTINUE, and no track that can be played comes after it: the deck stands at its end; SEARCH back, and it plays on", deck_after(test, ends + [press(4000, SEARCH_BACK, -1), press(4600, SEARCH_BACK, 0)], 5000)[:2],
              ("SYNTH 3.02", 1))
    seen = bad_session(test, ends + [press(4000, SEARCH_BACK, -1), press(4300, SEARCH_BACK, 0)], 8000)
    test.same("... and at its next end it looks for one again, once", [seen.messages.count(NONE_LEFT), seen.deck(8050)["playing"], seen.deck(8050)["pos"]], [2, 0, ENDS])
    seen = bad_session(test, ends + [(4000 + 5 * i, "JOG 0 1") for i in range(60)] + [(4300 + 5 * i, "JOG 40 1") for i in range(60)] + [(4700, "TOUCH 0")], 5500)
    test.same("... a hand that lies on the platter there, and pushes it on: nothing", [seen.messages.count(NONE_LEFT), seen.deck(5550)["playing"], seen.deck(5550)["pos"]], [1, 0, ENDS])
    # with CONTINUE, a slip whose track has ended leads to the next one
    ways = {"SLIP PAUSE, and PLAY": [press(1000, PLAY), press(5000, PLAY)], "a loop, and EXIT": [press(1000, LOOP_2), press(5000, RELOOP)], "a hot cue, let go": [press(3000, HOT_B, -1), press(4500, HOT_B, 0)],
            "REV, over by itself": [press(1000, REV)]}
    for n, (what, keys) in enumerate(ways.items()):
        seen = test.run(test.stick("continue_%d" % n), [(0, "LOAD 1"), press(50, SLIP), (100, "SEEK 177000"), press(200, PLAY)] + keys + [(6500, "SHOT next.ppm"), (6510, "TRACE")])
        deck = seen.deck(6510)
        test.true("CONTINUE, the track over behind a slip (%s): the next one plays, from its beginning" % what, seen.screen("next").text(MEDIUM, 50, 3, 20) == "SYNTH ECHO" and deck["playing"] == 1 and deck["pos"] < 2 * RATE,
                  "%r, %r" % (seen.screen("next").text(MEDIUM, 50, 3, 20), deck))


def main(args):
    names = list(PARTS)
    if args[1:2] == ["--part"]:
        names = args[2].split(",") if args[2:] else [""]
        args[1:3] = []
    if len(args) < 2 or not set(names) <= set(PARTS):
        print(__doc__ + "\nThe parts: " + ", ".join(PARTS))
        return 2
    test = Test(os.path.abspath(args[0]), args[1:])
    for name in names:
        function, count = PARTS[name]
        print("[%s] %s" % (name, " ".join(function.__doc__.split())), flush=True)
        made = test.checks
        try:
            function(test)
            made = test.checks - made
            if made != count:
                test.true("the part %s makes %d checks" % (name, count), False, "it made %d" % made)
        except RunFailed as why:
            test.true("the part %s runs to its end" % name, False, str(why))
    print("%s: %d failure(s)" % ("FAILED" if test.failures else "PASSED", test.failures))
    return min(test.failures, 99)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

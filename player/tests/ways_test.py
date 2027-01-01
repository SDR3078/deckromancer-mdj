#!/usr/bin/env python3
"""ways_test.py — the ways into the player's real main, through its loop and out again, on a pretend unit: each has to end so that the unit finds its way
back to the stock app (docs/SAFETY.md B3, D2). FINDINGS Addendum 108 §10.

    python3 -I -B tests/ways_test.py WORK_DIR [--part WAY,WAY] [--jobs N] PLAYER...    from player/. PLAYER: the player linked with tests/ways_unit.c,
                                                                                       or qemu-arm-static and that
    python3 -I -B tests/ways_test.py --asks PLAYER.o UNIT.o                            does the player ask the C library for anything that could reach
                                                                                       a device past the pretend unit?

mdj_checker.sh goes by the player's exit code and its note: 42, or a note, is the stock app; 43 the next candidate; 0 a stop that somebody asked for. No
other test has the real main come to its loop: the simulator has an end of its own, and in tests/devstart_test.py the unit has no sound card.
Each way is a start of the program with the buttons, the screen, the sound card, the stick and the threads as WAYS says, below. All that it asks of them
is written down in its order (tests/ways_unit.c), and nothing real is touched. The hatch takes its 3 s, so several ways run at once. A line for each
check; the exit code is the number of failures."""
import concurrent.futures
import filecmp
import os
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time
from typing import Callable, NamedTuple, Optional

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from deck_check import HOT_A, HOT_B, KEYLOCK                # noqa: E402

DEVICES = {"keyb": 0, "vfd": 0, "fb0": 0x3fc00, "fbuf": 0x40000, "pcm": 0, "tty0": 0}    # (as files, of these sizes)
OPTIONS = {"--keyb": "keyb", "--vfd": "vfd", "--fb": "fb0", "--tty0": "tty0", "--pcm": "pcm", "--stick": "stick"}
DISK, PARTITION, NUMBER = "sdzz", "sdzz1", "8:17\n"         # the stick as /sys/block has it (tests/ways_unit.c has its node)
LIMIT_S = 60                                                # a run that takes longer has hung
# what the main thread asks for, as tests/ways_unit.c writes it down
MUTE, PASS, NOTE, LOCK, BEAT = "ioctl keyb 0x4004e600 1", "usleep 2000", "open note", "mlockall 3", "open heartbeat to write -> ok"
STICK = ("mount ", "umount ", "open stick")
PANEL = ("open fbuf", "ioctl fb0", "ioctl fbuf")
# what it may write: the stick, its files in /tmp, the heartbeat and the note, the stick's node, and the devices
ITS_OWN = re.compile(r"(stick|nodes|/tmp)(/.*)?|heartbeat|note|(/dev/)?fbuf|keyb|vfd|fb0|tty0|pcm")
# what the note says
HATCH, MARKER = "SHIFT+EJECT held 3 s", "MDJ_STOCK on the stick"


# ---- a run on the pretend unit ----
class Unit:
    """a folder that stands for the unit, and the player in it"""

    def __init__(self, folder, player, way):
        self.folder, self.process = folder, None
        for name in ("tmp", "sys", "nodes", "stick", "on_the_stick"):
            os.makedirs(self.path(name), exist_ok=True)
        for name, size in DEVICES.items():
            with open(self.path(name), "wb") as f:
                f.truncate(size)
        for name in way.stick or ():
            self.lay(name)
        self.buttons()
        self.plug(way.stick is not None)
        self.settings = {name: value for name, value in os.environ.items() if not name.startswith(("MDJ_", "UNIT_", "LD_"))}
        self.settings.update(UNIT_DIR=folder, MDJ_SYSBLOCK=self.path("sys"), MDJ_NODEDIR=self.path("nodes"),
                             MDJ_HEARTBEAT=self.path("heartbeat"), MDJ_HANDOVER=self.path(way.note_in), **way.unit)
        devices = [] if way.call == PING else [word for option, name in OPTIONS.items() for word in (option, self.path(name))]
        self.command = [*player, *devices] + [self.path(word) if word.startswith("stick/") else word for word in way.call]

    def path(self, name):
        return os.path.join(self.folder, name)

    def lay(self, name):
        """a file comes onto the stick, or the whole library of tests/synth_stick.py"""
        if name == "library":
            shutil.copytree(self.path("../library"), self.path("on_the_stick"), dirs_exist_ok=True)
        elif name == "old lists":
            old_lists(self.path("on_the_" + os.path.dirname(TRACK[2])))
        else:
            with open(self.path("on_the_stick/" + name), "w"):
                pass

    def plug(self, on):
        """the stick in its socket, or out of it"""
        shutil.rmtree(self.path("sys/" + DISK), ignore_errors=True)
        if on:
            os.makedirs(self.path("sys/%s/%s" % (DISK, PARTITION)))
            with open(self.path("sys/%s/%s/dev" % (DISK, PARTITION)), "w") as f:
                f.write(NUMBER)

    def buttons(self, key=None, shift=False, eject=False):
        """what /dev/keyb gives until the next call: the driver's record with these buttons pressed
        (src/common/mdj_input.h). It returns once the player has read it"""
        record = bytearray(b"\xff" * 12 + bytes(31))
        if key:
            bank, reading, _shift = key
            record[4 * bank:4 * bank + 4] = (reading | bank << 16).to_bytes(4, "little")
        record[30], record[32] = int(not eject), int(not shift)
        before = self.read_so_far()
        with open(self.path("record.new"), "wb") as f:
            f.write(record)
        os.replace(self.path("record.new"), self.path("record"))
        self.until(lambda: self.read_so_far() > before)

    def read_so_far(self):
        """how many new records of /dev/keyb the player has read, whichever thread did"""
        return sum(line.endswith(" read keyb: a new record") for line in self.written())

    def press(self, key):
        for down in key, None:
            self.buttons(down)
            time.sleep(0.12)

    def written(self):
        """all that was asked for so far"""
        return (self.has("calls") or b"").decode("utf-8", "replace").split("\n")

    def calls(self):
        """... by the main thread"""
        return [line[2:] for line in self.written() if line.startswith("0 ")]

    def everyone(self):
        """... by all of them: the stick is written to by a thread of its own (src/dj/app_save.h)"""
        return [line.partition(" ")[2] for line in self.written()]

    def until(self, so):
        """waits until it is so, while the program runs"""
        while self.process and self.process.poll() is None and time.monotonic() < self.end and not so():
            time.sleep(0.02)

    def passes(self, more):
        """waits for so many passes of the main loop"""
        before = self.calls().count(PASS)
        self.until(lambda: self.calls().count(PASS) >= before + more)

    def until_it_says(self, text):
        """waits until this stands in its log"""
        self.until(lambda: text in self.log())

    def stop(self, how=signal.SIGTERM):
        self.process.send_signal(how)

    def open_elsewhere(self):
        """what the program has open that does not lie in the folder"""
        fds, own = "/proc/%d/fd/" % self.process.pid, (self.folder + "/", "socket:", "pipe:", "anon_inode:")

        def name_of(fd):
            try:
                return os.readlink(fds + fd)
            except OSError:                                 # (closed meanwhile)
                return "/dev/null"
        try:
            names = [name_of(fd) for fd in os.listdir(fds)]
        except OSError:                                     # (the program has ended)
            names = []
        return [name for name in names if name != "/dev/null" and not name.startswith(own)]

    def go(self, then):
        """the program from its start to its end, with what happens to the unit meanwhile"""
        self.elsewhere, self.end = [], time.monotonic() + LIMIT_S
        with open(self.path("log.txt"), "wb") as log:
            self.process = subprocess.Popen(self.command, stdin=subprocess.DEVNULL, stdout=log, stderr=log, env=self.settings, cwd=self.folder)
        if then:
            self.passes(100)
            if self.process.poll() is None:
                self.elsewhere = self.open_elsewhere()
            then(self)
        try:
            self.code = self.process.wait(max(1, self.end - time.monotonic()))
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
            self.code = "nothing within %d s" % LIMIT_S

    def has(self, name):
        """what is in this file; None: there is none"""
        try:
            with open(self.path(name), "rb") as f:
                return f.read()
        except OSError:
            return None

    def log(self):
        return (self.has("log.txt") or b"").decode("utf-8", "replace")


# ---- what happens to the unit once the loop runs ----
def stopped(unit):
    unit.stop()


def interrupted(unit):
    unit.stop(signal.SIGINT)


def hatch(unit, seconds=3.8):
    """SHIFT and EJECT held for so long, and let go"""
    unit.buttons(shift=True, eject=True)
    time.sleep(seconds)
    unit.screen = unit.has("fb0")
    unit.buttons()


def hatch_early(unit):
    hatch(unit, 1.5)
    unit.passes(100)
    unit.stop()


def beats_and_stop(unit):
    """once the loop has made the heartbeat's file twice again"""
    unit.until(lambda: unit.calls().count(BEAT) >= 3)
    unit.stop()


def pulled(unit):
    unit.plug(False)
    unit.until_it_says(" removed (track ")


def pulled_and_stopped(unit):
    pulled(unit)
    unit.passes(100)
    unit.stop()


def another_stick(unit):
    """one with MDJ_STOCK, which Notepad made MDJ_STOCK.TXT"""
    if os.path.isdir(unit.path("sys/" + DISK)):
        pulled(unit)
    unit.lay("MDJ_STOCK.TXT")
    unit.plug(True)


def changes(unit):
    """a setting and two hot cues, on the track that the call has loaded"""
    unit.until_it_says("\nloaded ")
    for key in KEYLOCK, HOT_A, HOT_B:
        unit.press(key)


def loaded_and_stopped(unit):
    unit.until_it_says("\nloaded ")
    unit.stop()


def changes_and_stop(unit):
    changes(unit)
    unit.stop()


def changes_pulled_and_stopped(unit):
    changes(unit)
    pulled_and_stopped(unit)


def changes_and_hatch(unit):
    changes(unit)
    hatch(unit)


# ---- what can be seen of a way when it is over ----
def first(calls, *words):
    """where the first of these stands; behind all: there is none"""
    return next((at for at, call in enumerate(calls) if call.startswith(words)), len(calls))


def last(calls, *words):
    """where the last of these stands; -1: there is none"""
    return max((at for at, call in enumerate(calls) if call.startswith(words)), default=-1)


def written_elsewhere(unit):
    """what the player, any of its threads, wanted to write, make, move or remove that is none of the things in ITS_OWN"""
    found = []
    for line in unit.written():
        words = line.split(" -> ")[0].split()[1:]
        verb = words[0] if words else ""
        names = words[1:3] if verb == "rename" else words[1:2] if verb in ("mkdir", "unlink", "mknod") or words[-2:] == ["to", "write"] else []
        found += [" ".join(words) for name in names if not ITS_OWN.fullmatch(name)]
    return found


def the_log_says(text):
    def check(unit):
        return text in unit.log()
    check.__doc__ = "the log says: " + text
    return check


def who_reads(unit):
    """the threads that have read a new record of the buttons; 0 is the main loop"""
    return {line.split()[0] for line in unit.written() if line.endswith(" read keyb: a new record")}


def said_on_the_screen(unit):
    """the last frame on the panel is a new one, with the message STARTING STOCK FIRMWARE"""
    return "\ntoast: STARTING STOCK FIRMWARE" in unit.log() and unit.has("fb0") != unit.screen


def reader_reads(unit):
    """the buttons are read by a thread of their own"""
    return "0" not in who_reads(unit)


def main_loop_reads(unit):
    """the main loop reads the buttons itself"""
    return who_reads(unit) == {"0"}


def heartbeat_back(unit):
    """the heartbeat's file is made again: every second in the loop, and on the way out before the stick is seen to and behind it"""
    calls = unit.calls()
    out = last(calls, PASS)
    # (nothing is to be saved here. How it goes on while a save is waited for: tests/savejob_test.c)
    return calls[:out].count(BEAT) >= 3 and calls[out:].count(BEAT) == 2


def report_first(unit):
    """MDJ_DIAG is answered before the player gives up"""
    return -1 < unit.log().find("diag: ") < unit.log().find("exit 43")


def old_mount_first(unit):
    """the mount that a crash has left behind is let go before the stick is mounted"""
    return first(unit.calls(), "umount stick") < first(unit.calls(), "mount ")


def goes_on(unit):
    """the player went on without it"""
    return unit.calls().count(PASS) >= 100


def nothing_tried(unit):
    """nothing is saved where the stick was: that would go into the unit's RAM"""
    calls = unit.everyone()
    return last(calls, "remount", "rename") < last(calls, "umount stick") and not os.listdir(unit.path("stick"))


def fb0_on_show(unit):
    """the panel driver's buffer is let go at the end, with fb0 on show"""
    calls = unit.calls()
    flips = sum(call.startswith("ioctl fbuf") for call in calls)
    # (the start's flip leaves fb0 on show, and each one after it the other buffer: src/common/mdj_fb.h, mdj_fbuf_open)
    return flips > 1 and flips % 2 == 1 and max(last(calls, PASS), last(calls, "ioctl fbuf")) < first(calls, "close fbuf") < len(calls)


def saved(unit):
    """both files of the track's cue points, and the setting, are on the stick"""
    top, changed = unit.path("on_the_stick/PIONEER/USBANLZ"), 0
    for at, _folders, files in os.walk(top):
        for name in files:
            path = os.path.relpath(os.path.join(at, name), unit.folder)
            changed += unit.has(path) != unit.has(path.replace("on_the_stick", "../library", 1))
    return changed == 2 and b"\nmaster_tempo=1\n" in (unit.has("on_the_stick/MDJ/mdj_settings.txt") or b"")


def by_a_job(unit):
    """a thread of its own has written them, and the main loop nothing to the stick"""
    writers = {line.split()[0] for line in unit.written() if line.partition(" ")[2].startswith(("remount ", "rename "))}
    return len(writers) > 0 and "0" not in writers


def old_lists(folder):
    """a memory cue at 1 s in a track's two files, as releases up to A64 left it: without links, which a CDJ does not find. (The two of
    tests/synth_stick.py have no cue points, and no place for them)"""
    none = struct.pack(">I", 0xffffffff)
    old = [b"PCOB" + struct.pack(">4I", 24, 24, hot, 0) + none for hot in (1, 0)]
    cue = struct.pack(">4B2I", 1, 0, 3, 0xe8, 1000, 0xffffffff)
    entry = b"PCPT" + struct.pack(">6I", 28, 56, 0, 0, 0x10000, 0xffffffff) + cue + bytes(16)
    newer = b"PCP2" + struct.pack(">3I", 16, 88, 0) + cue + b"\0\1" + bytes(58)
    runs = {
        "ANLZ0000.DAT": old[0] + b"PCOB" + struct.pack(">4I", 24, 24 + 56, 0, 1) + none + entry,
        "ANLZ0000.EXT": old[0] + old[1] + b"PCO2" + struct.pack(">4I", 20, 20, 1, 0) + b"PCO2" + struct.pack(">4I", 20, 20 + 88, 0, 1 << 16) + newer}
    for name, run in runs.items():
        with open(os.path.join(folder, name), "rb") as f:
            whole = f.read() + run
        with open(os.path.join(folder, name), "wb") as f:
            f.write(whole[:8] + struct.pack(">I", len(whole)) + whole[12:])


def untouched(unit):
    """the track's two files are as they were laid"""
    laid = tempfile.mkdtemp(dir=unit.folder)
    for name in "ANLZ0000.DAT", "ANLZ0000.EXT":
        shutil.copy(unit.path("../library" + os.path.dirname(TRACK[2])[5:] + "/" + name), laid)
    old_lists(laid)
    return all(filecmp.cmp(os.path.join(laid, name), unit.path("on_the_" + os.path.dirname(TRACK[2]) + "/" + name), False)
               for name in os.listdir(laid))


# ---- the ways ----
class Way(NamedTuple):
    name: str
    what: str
    code: int                                               # what the program has to end with
    note: Optional[str] = None                              # ... and to say in its note; None: it writes none
    then: Optional[Callable] = None                         # what happens once the loop runs; None: it never gets there
    stick: Optional[tuple] = ()                             # what lies on the stick; None: there is no stick
    unit: dict = {}                                         # how the unit is, where it is not as it should be (tests/ways_unit.c)
    call: tuple = ()                                        # more on the call
    sees: tuple = ()                                        # what else has to be so
    note_in: str = "note"                                   # where the note goes


def broken(**how):
    return {"UNIT_" + name: value for name, value in how.items()}


NO_NODE, BUSY = "2", "16"                                   # (ENOENT, EBUSY)
PING = ("--ping",)                                          # this alone, as the checker tries a player from the stick
STOCK, LIBRARY = ("MDJ_STOCK",), ("library",)
TRACK = ("--track", "stick/Contents/SYNTH/synth01.mp3", "stick/PIONEER/USBANLZ/P001/0000A001/ANLZ0000.DAT",
         "stick/PIONEER/USBANLZ/P001/0000A001/ANLZ0000.EXT")
WAYS = [
    Way("ping", "the checker tries the player: --ping", 0, call=PING),
    Way("stop", "the checker asks it to end: SIGTERM", 0, then=stopped, sees=(the_log_says("exit 0: SIGTERM/SIGINT: clean stop"),)),
    Way("interrupt", "... SIGINT", 0, then=interrupted, sees=(the_log_says("exit 0: SIGTERM/SIGINT: clean stop"),)),
    Way("heartbeat", "the checker takes the heartbeat's file away, again and again; then a stop", 0, then=beats_and_stop, unit=broken(TAKEN="1"),
        sees=(heartbeat_back,)),
    Way("hatch", "SHIFT and EJECT held for more than 3 s", 42, HATCH, hatch, sees=(reader_reads, said_on_the_screen)),
    Way("hatch_main_loop", "... where the 1 ms reader could not start", 42, HATCH, hatch, unit=broken(NO_THREAD="3"), sees=(main_loop_reads,)),
    Way("hatch_two_buffers", "... with the panel driver's buffer in use", 42, HATCH, hatch, unit=broken(FBUF="1"), sees=(fb0_on_show,)),
    Way("hatch_early", "... let go before that, and then a stop", 0, then=hatch_early),
    Way("stock", "MDJ_STOCK on the stick as the player starts", 42, MARKER, stick=STOCK),
    Way("stock_no_note", "... and the note cannot be written: a folder is in its place", 42, stick=STOCK, note_in="nodes"),
    Way("stock_no_buttons", "... and /dev/keyb is busy", 42, MARKER, stick=STOCK, unit=broken(ERR_keyb=BUSY)),
    Way("stock_no_screen", "... and there is no fb0", 42, MARKER, stick=STOCK, unit=broken(ERR_fb0=NO_NODE)),
    Way("stock_two_buffers", "... and the panel driver's buffer is there", 42, MARKER, stick=STOCK, unit=broken(FBUF="1")),
    Way("stock_later", "a stick with MDJ_STOCK.TXT takes the first one's place", 42, MARKER, another_stick),
    Way("stock_first", "... or is the first there is", 42, MARKER, another_stick, stick=None),
    Way("no_buttons", "no /dev/keyb", 43, unit=broken(ERR_keyb=NO_NODE), sees=(the_log_says("cannot drive this hardware: no control/input device"),)),
    Way("no_screen", "no fb0", 43, unit=broken(ERR_fb0=NO_NODE), sees=(the_log_says("cannot drive this hardware: no framebuffer"),)),
    Way("no_sound_card", "no sound card", 43, unit=broken(ERR_pcm=NO_NODE), sees=(the_log_says("cannot drive this hardware: no audio device"),)),
    Way("no_sound", "a sound card that takes no format", 43, unit=broken(NO_SOUND="1"), sees=(the_log_says("cannot drive this hardware: no audio device"),)),
    Way("no_audio_thread", "the audio thread is refused", 43, unit=broken(NO_THREAD="1"), sees=(the_log_says("cannot drive this hardware: no audio thread"),)),
    Way("diag_no_sound_card", "MDJ_DIAG on the stick, and no sound card", 43, stick=("MDJ_DIAG",), unit=broken(ERR_pcm=NO_NODE), sees=(report_first,)),
    Way("no_lock", "memory cannot be locked; then a stop", 0, then=stopped, unit=broken(NO_LOCK="1"), sees=(goes_on, the_log_says("mlockall: "))),
    Way("old_mount", "the run before has left its mount behind; then a stop", 0, then=stopped, unit=broken(MOUNTED="1"), sees=(old_mount_first,)),
    Way("two_buffers", "the panel driver's buffer in use; then a stop", 0, then=stopped, unit=broken(FBUF="1"), sees=(fb0_on_show,)),
    Way("pulled", "the stick is pulled; then a stop", 0, then=pulled_and_stopped, sees=(goes_on,)),
    Way("pulled_unsaved", "... with a setting and two hot cues just changed", 0, then=changes_pulled_and_stopped, stick=LIBRARY, call=TRACK,
        sees=(goes_on, nothing_tried)),
    Way("saved", "a setting and two hot cues changed just before a stop", 0, then=changes_and_stop, stick=LIBRARY, call=TRACK,
        sees=(saved, by_a_job)),
    Way("saved_hatch", "... or before the hatch", 42, HATCH, changes_and_hatch, stick=LIBRARY, call=TRACK, sees=(saved, by_a_job)),
    Way("old_lists", "a track whose old cue lists the player is to put right, just before a stop: they are left for its next load", 0,
        then=loaded_and_stopped, stick=("library", "old lists"), call=TRACK, sees=(the_log_says("its lists are to be put right"), untouched)),
]


def checker_wants():
    """the player's answer, as boot/mdj_checker.sh compares it"""
    with open(os.path.join(HERE, os.pardir, "boot", "mdj_checker.sh"), encoding="utf-8") as f:
        return re.search(r'\[ "\$ans" = "(.+)" \]', f.read()).group(1)


def judged(way, unit):
    """(is it so, what): what has to hold for each way, and then for this one"""
    calls, buttons = unit.calls(), "UNIT_ERR_keyb" not in way.unit
    if way.call == PING:
        yield (unit.code, unit.log()) == (way.code, checker_wants() + "\n"), "it ends with %s, and says what the checker wants to hear" % unit.code
        yield unit.has("calls") is None, "nothing is touched by that"
        return
    note = (unit.has("note") or b"").decode().strip() or None
    yield (unit.code, note) == (way.code, way.note), "it ends with %s and %s" % (unit.code, "the note \"%s\"" % note if note else "no note")
    yield first(calls, "open heartbeat") < first(calls, "open keyb", *STICK), "the heartbeat is there before a device or the stick is touched"
    yield unit.has("heartbeat") is None and calls[-1:] == ["_exit %d" % way.code], "... and gone at the end"
    every = unit.everyone()
    yield last(every, "umount stick") >= last(every, "mount ", "remount "), "the stick is let go"
    yield last(every, "mount rw") < 0 and last(every, "remount ro") >= last(every, "remount rw"), "... read-only: it was mounted so, and is so again behind each write"
    elsewhere = written_elsewhere(unit)
    yield not elsewhere, "nothing is written but the stick, /tmp and the devices" + "".join(": " + what for what in elsewhere)
    if buttons:
        yield first(calls, MUTE) < first(calls, *STICK), "muted before the stick is touched"
        yield last(calls, MUTE) > max(last(calls, PASS), last(calls, "mount ")), "... and again on the way out"
    if note and buttons:
        yield first(calls, NOTE) < last(calls, MUTE), "the note is written before that, for what comes then could hang"
    if way.code == 42 and not way.then:
        yield first(calls, *PANEL) == len(calls) and not any(unit.has("fb0")), "the panel is left to the stock app as it was"
    if way.then:
        yield first(calls, LOCK) < first(calls, PASS), "the memory is locked before the first pass"
        yield not unit.elsewhere, "nothing is open that is not the pretend unit's" + "".join(": " + name for name in unit.elsewhere)
    for check in way.sees:
        yield check(unit), check.__doc__


def go(way, work, player):
    """this way gone: its lines, and how many of them are failures. What a failure needs to be understood stays in its folder"""
    folder = os.path.join(work, way.name)
    shutil.rmtree(folder, ignore_errors=True)               # (of a run before this one)
    unit = Unit(folder, player, way)
    unit.go(way.then)
    lines, failures = ["[%s] %s" % (way.name, way.what)], 0
    for right, what in judged(way, unit):
        failures += not right
        lines.append("  %s %s" % ("ok  " if right else "FAIL", what if right else "%s: %s" % (way.name, what)))
    if not failures:
        shutil.rmtree(folder)
    return lines, failures


# ---- what the player asks the C library for ----
# past the pretend unit, and why that reaches no device
HARMLESS = {
    "memory, words and numbers": """calloc free malloc realloc memchr memcmp memcpy memmove memset strchr strcmp strerror strlen strncasecmp strncmp strncpy
        strrchr strstr snprintf vsnprintf qsort strtol sscanf __ctype_b_loc __ctype_tolower_loc""",
    "a file that is open already": """fclose fcntl fdopen feof ferror fflush fgets fileno fopencookie fprintf fputc fputs fread fseeko ftello ftruncate
        fwrite getc isatty fscanf lseek mmap munmap perror pipe pread puts readdir closedir rewind setvbuf stderr stdout ungetc vfprintf""",
    "a name, and nothing of what stands behind it": "readlink realpath uname",
    "a socket, which the pretend unit has made": "accept getsockopt listen recvfrom recvmsg select poll send setsockopt",
    "the clock, and waiting": "clock_getres clock_gettime clock_nanosleep gmtime_r nanosleep",
    "this program and its threads": """__assert_fail __errno_location __stack_chk_fail _GLOBAL_OFFSET_TABLE_ getenv getpriority getrusage raise sigaction
        sigaltstack sigemptyset signal pthread_attr_destroy pthread_attr_init pthread_attr_setstacksize pthread_getschedparam pthread_join
        pthread_mutex_init pthread_mutex_lock pthread_mutex_trylock pthread_mutex_unlock pthread_mutexattr_destroy pthread_mutexattr_init
        pthread_mutexattr_setprotocol pthread_self""",
    "SYS_gettid, and no other: firmware/brick_audit.py, R5": "syscall",
}


def names_in(file, which):
    """the names that an object file asks others for (-u), or has (--defined-only)"""
    out = subprocess.run(["nm", which, file], check=True, capture_output=True, text=True).stdout
    return {re.sub(r"^__isoc\d+_", "", line.split()[-1]) for line in out.splitlines()}     # (sscanf as the C standard of this year has it)


def asks(player, unit):
    """how many things the player asks for of which nobody has said why they reach no device"""
    wanted, here = names_in(player, "-u"), names_in(unit, "--defined-only")
    known = {name for names in HARMLESS.values() for name in names.split()}
    unknown = sorted(name for name in wanted - here - known if not name.startswith("mad_"))    # (the MP3 decoder is not the C library)
    print("  %s the player asks for %d things, %d of the pretend unit; the others reach no device%s"
          % ("FAIL" if unknown else "ok  ", len(wanted), len(wanted & here), "".join(", but what of %s?" % name for name in unknown)))
    return len(unknown)


def main(args):
    if args[:1] == ["--asks"] and len(args) == 3:
        return min(asks(*args[1:]), 99)
    options = {"--part": ",".join(way.name for way in WAYS), "--jobs": "6"}
    work, args = args[:1], args[1:]
    while args and args[0] in options:
        options[args[0]], args = args[1], args[2:]
    wanted = options["--part"].split(",")
    if not work or not args or not set(wanted) <= {way.name for way in WAYS}:
        print(__doc__ + "\n\n" + "\n".join("%-20s %s" % way[:2] for way in WAYS))
        return 2
    work = os.path.abspath(work[0])
    os.makedirs(work, exist_ok=True)
    synth = os.path.join(HERE, "synth_stick.py")
    subprocess.run([sys.executable, "-I", "-B", synth, os.path.join(work, "library"), "--tracks", "2"], check=True, stdout=subprocess.DEVNULL)
    player = [os.path.abspath(word) if os.path.exists(word) else word for word in args]
    one_at_a_time = threading.Lock()

    def told(way):
        lines, failures = go(way, work, player)
        with one_at_a_time:
            print("\n".join(lines), flush=True)
        return failures

    with concurrent.futures.ThreadPoolExecutor(int(options["--jobs"])) as pool:
        failures = sum(pool.map(told, [way for way in WAYS if way.name in wanted]))
    print("%s: %d failure(s)" % ("FAILED" if failures else "PASSED", failures))
    return min(failures, 99)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

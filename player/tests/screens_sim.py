#!/usr/bin/env python3
"""screens_sim.py — runs the sessions of testdata/screens.txt on the player's simulator, for tests/screens.py (FINDINGS Addendum 103).

Out of a run come the pictures and, for each, a Moment: what the player knew when it drew it. That is read from the player's own log (its
trace of each event, the frame it plays, the browser's state, its messages) and from the stick the test made, never from
the picture. The simulator's clock is the sound it has rendered, so whatever blinks or scrolls is drawn at the same moment every time."""
import os
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time
from dataclasses import dataclass, field, replace

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import screens_stick                                        # noqa: E402

SET = os.path.join(HERE, "testdata", "screens.txt")
MY_SETTINGS = os.path.join(HERE, "testdata", "mysetting", "PIONEER")
UNIT = "0x0d"                                               # the MDJ-900, both of the owner's units
OUT_RATE = 44100
MESSAGE_MS = 2500                                           # how long a message stays (app_toast)
LIMIT_S = 300                                               # a run that takes longer has hung
ALONE_MS = 20                                               # nothing else happens this long after a SHOT


class RunFailed(Exception):
    """a session that did not run to its end: the reason in words"""


# ---- the set ----
@dataclass
class Shot:
    name: str
    caption: str = ""


@dataclass
class Session:
    name: str
    options: dict
    title: str = ""                                         # the chapter its pictures stand in
    events: list = field(default_factory=list)              # (ms, event, the words after it)
    shots: list = field(default_factory=list)


def picture_of(event, words):
    """the picture an event draws: a SHOT's, by its name, or a load's LOADING screen"""
    if event == "SHOT":
        return Shot(words[0][:-len(".ppm")])
    if event == "LOAD":
        return Shot("loading")
    return None


def read_set(path=SET):
    """the sessions; a comment of five spaces is a caption: of the SHOT above it, of the LOAD whose LOADING screen is a picture too, or
    of the session, its chapter's title"""
    sessions, last = [], None
    with open(path, encoding="utf-8") as f:
        lines = f.read().splitlines()
    for line in lines:
        if line.startswith("== "):
            words = line[3:].split()
            last = Session(words[0], dict(w.split("=") for w in words[1:]))
            sessions.append(last)
        elif line.startswith("#     ") and isinstance(last, Session):
            last.title = line[1:].strip()
        elif line.startswith("#     ") and last is not None:
            last.caption = (last.caption + " " + line[1:].strip()).strip()
            if last not in sessions[-1].shots:
                sessions[-1].shots.append(last)
        elif line.startswith("#") or not line.strip():
            last = None
        else:
            ms, event, *words = line.split()
            sessions[-1].events.append((int(ms), event, words))
            last = picture_of(event, words)
            if event == "SHOT":
                sessions[-1].shots.append(last)
    proof_read(sessions)
    return sessions


def proof_read(sessions):
    """each picture once, with a caption, and alone for a moment: what the player knew is then of the same moment"""
    names = [shot.name for session in sessions for shot in session.shots]
    for session in sessions:
        for shot in session.shots:
            if names.count(shot.name) > 1 or not shot.caption:
                raise RunFailed("testdata/screens.txt: %s stands there twice, or without a caption" % shot.name)
        for (ms, event, _), (after, _, _) in zip(session.events, session.events[1:]):
            if event == "SHOT" and after < ms + ALONE_MS:
                raise RunFailed("testdata/screens.txt, session %s: an event right after the SHOT at %d ms" % (session.name, ms))


# ---- what the player knew ----
class Words(dict):
    """a line of the log as its words and their values: "pos 265 playing 0 ..." """

    def __init__(self, text=""):
        super().__init__()
        words = text.split()
        for word, value in zip(words[::2], words[1::2]):
            is_number = value.lstrip("-").isdigit()
            self[word] = int(value) if is_number else value

    def __missing__(self, word):
        raise RunFailed("the player's log no longer says %r, which screens_sim.py reads" % word)


@dataclass
class Moment:
    """what the player knew at one picture"""
    ms: int = 0
    stick: str = "own"                                      # the player's own stick, by its name in screens_stick.STICKS
    track: object = None                                    # the loaded one (screens_stick.Track), and whose stick it is on
    remote: bool = False
    heard: int = 0                                          # the frame the DJ hears
    deck: Words = field(default_factory=Words)              # the trace's: pos, playing, loop, loop_in, loop_out, pitch, key, sync ...
    browser: Words = field(default_factory=Words)           # browser (USB or LINK), screen, level, sel, info, lost, library, playlist
    message: str = ""
    elapsed: bool = True
    zoom_ms: int = 6000
    bands: bool = False                                     # the waveform in three bands
    cue_colours: bool = True                                # each hot cue in its own colour (rekordbox's HOT CUE COLOR)
    quantize: bool = True
    master_tempo: bool = False
    bank: int = 0                                           # 0: the buttons drive A to D, 1: E to H
    stick_in: bool = True
    link_heard: bool = False                                # another player on the LINK port
    nudged: bool = False                                    # in SYNC, and off the beat by the DJ's own timing: BPM SYNC


ZOOMS = (8000, 6000, 4000, 3200)


class Log:
    """follows a session's log line by line and keeps the state of the moment"""

    def __init__(self, session):
        self.events = session.events
        own = session.options["stick"]
        there = own != "none"
        sticks = {False: own if there else "own", True: "link"}
        self.tracks = {remote: {t.id: t for t in screens_stick.STICKS[name][0]()} for remote, name in sticks.items()}
        self.now = Moment(stick=sticks[False], link_heard=session.options.get("peer") == "sim", stick_in=there)
        self.said_ms = 0                                    # when the last message was said
        self.moments = {}
        self.waiting = None                                 # a picture whose sound comes with the next block

    def read(self, text):
        for line in text.splitlines():
            for start, take in self.LINES:
                if line.startswith(start):
                    take(self, line)
        return self.moments

    def event(self, line):
        """the marker before each event: at:N, the event's place in the session"""
        self.at = int(line.split()[1][3:-1])
        name = self.events[self.at][1]
        if name == "TIME":
            self.now.elapsed = not self.now.elapsed
        elif name == "ZOOM":
            self.now.zoom_ms = ZOOMS[(ZOOMS.index(self.now.zoom_ms) + 1) % len(ZOOMS)]
        elif name == "WAVE":
            self.now.bands = not self.now.bands
        elif name == "QUANT":
            self.now.quantize = self.events[self.at][2] == ["1"]
        elif name == "MT":
            self.now.master_tempo = self.events[self.at][2] == ["1"]

    def block(self, line):
        """a block of sound: where the DJ hears the track, and the time"""
        words = line.split()
        if self.waiting:
            self.waiting.heard = int(words[4])
            self.weigh(self.waiting)
            self.waiting = None
        self.now.ms = (int(words[2]) + int(words[6])) * 1000 // OUT_RATE

    def weigh(self, now):
        """the measure itself measured: the trace and the sound name the same frame, unless MASTER TEMPO or KEY SHIFT holds the sound back"""
        if now.track and not now.master_tempo and not now.deck["key"] and now.heard != now.deck["pos"]:
            raise RunFailed("the log contradicts itself: the trace is at frame %d, the sound at %d" % (now.deck["pos"], now.heard))

    def trace(self, line):
        """the deck after an event: "... -> pos 265 playing 0 loop 1 [in,out) slip 0 ..." """
        words = line.partition(" -> ")[2]
        self.now.deck = Words(words.replace("[", "loop_in ").replace(",", " loop_out ").replace(")", ""))

    def browser(self, line):
        """the browser's line comes right after each SHOT: the picture's moment is complete but for its sound"""
        self.now.browser = Words(line[len("sim: "):])
        still = self.now.message if self.now.ms - self.said_ms < MESSAGE_MS else ""
        self.waiting = replace(self.now, message=still)
        self.moments[self.events[self.at][2][0][:-len(".ppm")]] = self.waiting

    def message(self, line):
        self.now.message = line[len("toast: "):]
        self.said_ms = self.now.ms

    def load(self, line):
        if line.endswith(": ok"):
            self.now.remote = " from the LINK player" in line
            self.now.track = self.tracks[self.now.remote][int(line.split()[2])]

    def settings(self, line):
        """My Settings as the player took them"""
        self.now.elapsed = " ELAPSED " in line
        self.now.bands = " wave 1 " in line
        self.now.cue_colours = " colours 1 " in line
        self.now.quantize = " quantize 1/" in line
        self.now.master_tempo = " mt 1 " in line

    def bank(self, line):
        self.now.bank = int(line.endswith("E-H"))

    def sync(self, line):
        """the DJ's own timing of a synced deck, a nudge or a jump off the beat, stands until he presses SYNC or the deck is MASTER (DECISIONS Q311)"""
        if ": BPM SYNC" in line:
            self.now.nudged = True
        elif line.startswith(("sync: SYNC", "sync: master")):
            self.now.nudged = False

    def stick_out(self, line):
        if " removed (" in line:
            self.now.stick_in = False

    LINES = (("ram: at:", event), ("sim: block ", block), ("sim: ev ", trace), ("sim: browser ", browser), ("toast: ", message), ("sim: LOAD ", load),
             ("my settings: loaded", settings), ("hot cue bank: ", bank), ("usb: ", stick_out), ("sync: ", sync))


# ---- the other player of the session "lost" ----
class LeavingPlayer(threading.Thread):
    """a player on the LINK port that is heard once and gives its library; from then on it is silent and takes no connection.
    The address is this process's own on the loopback, the port and the words are mdj_link.h's"""
    LIBRARY = "PIONEER/rekordbox/export.pdb"
    PORT = 7011

    def __init__(self, stick):
        super().__init__(daemon=True)
        pid = os.getpid()
        self.address = "127.%d.%d.%d" % (64 + pid % 64, pid >> 8 & 255, 1 + pid % 250)
        self.library = os.path.join(stick, self.LIBRARY)
        self.listener = socket.create_server((self.address, self.PORT))

    def say_hello(self, port):
        """the one beacon: "I am an MDJ, I serve my stick, my name is MDJ sim\""""
        beacon = b"MDJB" + bytes([2, 1, 0, 0xFF]) + struct.pack("<I", 0x4D444A32) + bytes(32) + b"MDJ sim".ljust(16, b"\0") + bytes(12)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.bind((self.address, 0))
            s.sendto(beacon, ("127.0.0.1", port))

    def run(self):
        listener = self.listener
        while self.listener:
            try:
                connection, _ = listener.accept()
            except OSError:
                return
            with connection, connection.makefile("rwb") as f:
                self.answer(f)

    def answer(self, f):
        """one connection: STAT, or OPEN and its READs; the library opened once, nobody else is let in"""
        size = os.path.getsize(self.library)
        date = int(os.path.getmtime(self.library))
        for line in f:
            verb, _, rest = line.decode("utf-8", "replace").strip().partition(" ")
            if verb == "STAT" and rest == self.LIBRARY:
                f.write(b"OK %d %d\n" % (size, date))
            elif verb == "OPEN" and rest == self.LIBRARY:
                self.leave()
                f.write(b"OK %d\n" % size)
            elif verb == "READ" and not self.listener:
                offset, length = (int(w) for w in rest.split())
                with open(self.library, "rb") as library:
                    library.seek(offset)
                    data = library.read(min(length, size))
                f.write(b"DATA %d\n" % len(data) + data)
            else:
                f.write(b"ERR\n")
            f.flush()

    def leave(self):
        listener = self.listener
        self.listener = None
        if listener:
            listener.shutdown(socket.SHUT_RDWR)
            listener.close()


# ---- a run ----
def free_port():
    with socket.create_server(("127.0.0.1", 0)) as s:
        return s.getsockname()[1]


def stick_of(session, sticks, folder):
    """the session's own stick: the shared one through links, so that what the player writes to it stays in this session"""
    root = os.path.join(folder, "stick")
    if session.options["stick"] == "none":
        return root
    shared = os.path.join(sticks, session.options["stick"])
    os.makedirs(os.path.join(root, "PIONEER"))
    os.symlink(os.path.join(shared, "Contents"), os.path.join(root, "Contents"))
    for name in ("rekordbox", "USBANLZ", "Artwork"):
        os.symlink(os.path.join(shared, "PIONEER", name), os.path.join(root, "PIONEER", name))
    if session.options.get("settings") == "my":
        for name in ("MYSETTING.DAT", "MYSETTING2.DAT", "DEVSETTING.DAT"):
            shutil.copy(os.path.join(MY_SETTINGS, name), os.path.join(root, "PIONEER", name))
    return root


def script_of(session):
    """the simulator's script: before each event a marker for the log, after each picture the browser's state"""
    out = []
    for i, (ms, event, words) in enumerate(session.events):
        out += ["%d RAM at:%d" % (ms, i), " ".join([str(ms), event] + words)]
        if event == "SHOT":
            out.append("%d BROWSER" % ms)
    return "\n".join(out) + "\n"


def udp_port(pid):
    """the port the system gave the player's LINK socket"""
    own = set()
    for fd in os.listdir("/proc/%d/fd" % pid):
        try:
            own.add(os.readlink("/proc/%d/fd/%s" % (pid, fd)))
        except OSError:
            continue
    with open("/proc/%d/net/udp" % pid) as f:
        rows = [line.split() for line in f.readlines()[1:]]
    ports = [int(r[1].split(":")[1], 16) for r in rows if "socket:[%s]" % r[9] in own]
    if len(ports) != 1:
        raise RunFailed("the player has %d UDP sockets, not one: no beacon sent" % len(ports))
    return ports[0]


def open_when_read(path, process):
    """the script as a pipe, once the player has opened it: until then it stands at its start, its sockets open"""
    end = time.monotonic() + 60
    while time.monotonic() < end and process.poll() is None:
        try:
            return os.fdopen(os.open(path, os.O_WRONLY | os.O_NONBLOCK), "w")
        except OSError:
            time.sleep(0.01)
    raise RunFailed("the player did not open its script")


def run_session(session, player, sticks, folder):
    """one session on the player (a list: the program, or qemu-arm-static and the program); its log. The pictures are in the folder"""
    os.makedirs(folder)
    script = os.path.join(folder, "script.txt")
    log = os.path.join(folder, "log.txt")
    command = player + ["--sim", "/dev/null", script, "--shots", folder, "--unit", UNIT, "--stick", stick_of(session, sticks, folder)]
    peer = session.options.get("peer")
    other = None                                            # the player of the session "lost"
    port = str(free_port())
    if peer == "sim":
        command += ["--link-serve", os.path.join(sticks, "link"), port, "--link-peer", port]
    elif peer == "leaves":
        command += ["--link-serve", os.path.join(sticks, "own"), port]
        other = LeavingPlayer(os.path.join(sticks, "link"))
        other.start()
        os.mkfifo(script)
    if not other:
        with open(script, "w") as f:
            f.write(script_of(session))
    with open(log, "wb") as out:
        process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=out, stderr=out, env=dict(os.environ, MDJ_SIM_TRACE="1", MDJ_SIM_BLOCKS="1"))
        try:
            if other:
                with open_when_read(script, process) as f:
                    other.say_hello(udp_port(process.pid))
                    f.write(script_of(session))
            code = process.wait(LIMIT_S)
        except subprocess.TimeoutExpired:
            raise RunFailed("session %s: still running after %d s, stopped (its log: %s)" % (session.name, LIMIT_S, log))
        finally:
            if process.poll() is None:
                process.send_signal(signal.SIGKILL)
                process.wait()
            if other:
                other.leave()
    if code:
        raise RunFailed("session %s: the player ended with %d (its log: %s)" % (session.name, code, log))
    with open(log, encoding="utf-8", errors="replace") as f:
        return f.read()


def moments_of(session, text):
    """name -> Moment for the pictures of a session"""
    return Log(session).read(text)

#!/usr/bin/env python3
"""odd_tracks.py PLAYER... — tracks that are not the usual ones, loaded by the whole player in its simulator (FINDINGS Addendum 104 §9).

PLAYER is the player built for this machine, or "qemu-arm-static mdj_player.armv5". The stick is made here; every name on it is made up.
  1. Long paths: folders and names in Latin, Russian, Greek and Japanese letters, and one path of 3,600 bytes. Each track loads, from the own stick and from the
     other player's over LINK, and so does its analysis, whose own path may be a long one too. It is found again when its stick was out while it played.
  2. An analysis that is there in part: what the big strip says where the waveform is missing.
  3. A tempo of -100 %: a track with a BPM shows 0.00 then, and a track without one no number.
What the screen says is read from the picture (tests/screens_read.py), what was loaded from the player's log.

Prints a line a check, then "PASSED: 0 failure(s)" and exits 0, or the reasons and exits 1."""
import os
import shutil
import struct
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bigpdb                                                   # noqa: E402 (an export's pages, and its rows)
from screens_pic import read_ppm                                # noqa: E402
from screens_read import BIG, NO_BPM, SMALL, Screen             # noqa: E402
from screens_sim import free_port                               # noqa: E402

SOUND = os.path.join(HERE, "testdata", "synth_caseD_lame.mp3")
ANALYSIS = os.path.join(HERE, "testdata", "synth_caseD")        # (.DAT: a beat grid, .EXT: a waveform)
USUAL = "/PIONEER/USBANLZ/P001/%08X/ANLZ0000.DAT"
RUSSIAN = "Синтетический оркестр Заречья"
GREEK = "Συνθετική Ορχήστρα Βραδιού"
JAPANESE = "東京の夜の合成音楽"
LATIN = "Synthetic Evening Orchestra of the Riverside"
PATHS = [
    "/Contents/Synth/Synth.mp3",
    "/Contents/%s/Songs of the Evening City, Part Two (Deluxe)/07 %s - Over the Quiet River (Extended Mix).mp3" % (LATIN, LATIN),
    "/Contents/%s/Песни вечернего города, часть вторая/07 %s - Над тихой рекой (Extended Mix).mp3" % (RUSSIAN, RUSSIAN),
    "/Contents/%s/Τραγούδια της πόλης, δεύτερο μέρος/03 %s - Πάνω από το ποτάμι (Extended Mix).mp3" % (GREEK, GREEK),
    "/Contents/%s/%s (デラックス)/12 %s (Extended Mix).mp3" % (JAPANESE * 4, JAPANESE * 3, JAPANESE * 5),
    "/Contents/" + "/".join([RUSSIAN * 4] * 16) + "/Synth.mp3",
    "/Contents/Synth/Its analysis has a long path.mp3"]
LONG_ANALYSIS = "/PIONEER/USBANLZ/%s/%s/ANLZ0000.DAT" % (RUSSIAN, RUSSIAN)
# what there is of a track's analysis: (its name, the BPM in the library times 100, the bytes of its .DAT and of its .EXT: None for no file; what the strip says
# where it has no waveform, and the BPM). The .DAT's beats are at 128 BPM
WHOLE = 1 << 30
PARTS = [
    ("nothing", 0, None, None, "NO REKORDBOX ANALYSIS", NO_BPM),
    ("a BPM alone", 12800, None, None, "NO WAVEFORM", "128.00"),
    ("two empty files", 12800, 0, 0, "NO WAVEFORM", "128.00"),
    ("beats alone", 0, WHOLE, None, "NO WAVEFORM", "128.00"),
    ("beats, a waveform cut short", 12800, WHOLE, 200, "NO WAVEFORM", "128.00"),
    ("everything", 12800, WHOLE, WHOLE, "", "128.00")]

fails = []


def check(right, what, why):
    print("  %s %s%s" % (("ok  ", what, "") if right else ("FAIL", what, ": %s" % (why,))))
    if not right:
        fails.append("%s: %s" % (what, why))


# ---- the stick ----
def make_stick(root):
    """the tracks of PATHS, then those of PARTS, numbered from 1"""
    rows = []
    for number, path in enumerate(PATHS, 1):
        analysis = LONG_ANALYSIS if number == len(PATHS) else USUAL % number
        add_track(rows, root, number, "Synth path %d" % number, 12800, path, analysis, WHOLE, WHOLE)
    for number, (name, bpm, dat, ext, _, _) in enumerate(PARTS, len(PATHS) + 1):
        add_track(rows, root, number, "Synth " + name, bpm, "/Contents/Synth/%s.mp3" % name, USUAL % number, dat, ext)
    os.makedirs(root + "/PIONEER/rekordbox")
    bigpdb.write_tables(root + "/PIONEER/rekordbox/export.pdb", [(0, rows), (5, [struct.pack("<II", 1, 1) + bigpdb.S.dstr("Am")])])


def add_track(rows, root, number, title, bpm, path, analysis, dat, ext):
    os.makedirs(root + os.path.dirname(path), exist_ok=True)
    shutil.copy(SOUND, root + path)
    for size, ending in ((dat, ".DAT"), (ext, ".EXT")):
        if size is not None:
            os.makedirs(root + os.path.dirname(analysis), exist_ok=True)
            with open(ANALYSIS + ending, "rb") as whole, open(root + analysis[:-4] + ending, "wb") as out:
                out.write(whole.read(size))
    rows.append(bigpdb.S.track_row(number, title, 1, 1, 1, bpm, 12, path, analysis))


# ---- the player ----
def play(player, stick, work, events, link=False):
    """one session of the simulator, its log; with link the same stick is in the other player too, and LINK is chosen first"""
    folder = tempfile.mkdtemp(dir=work)
    script = os.path.join(folder, "script.txt")
    with open(script, "w") as f:
        f.write("\n".join(["0 LINK"] * link + events) + "\n")
    command = player + ["--sim", "/dev/null", script, "--shots", folder, "--unit", "0x0d", "--stick", stick]
    if link:
        port = str(free_port())
        command += ["--link-serve", stick, port, "--link-peer", port]
    run = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300)
    log = run.stdout.decode("utf-8", "replace")
    if run.returncode:
        fails.append("the player ended with %d: %s" % (run.returncode, log[-600:]))
    return log, folder


def check_paths(player, stick, work, link):
    """each track of PATHS picked in turn: the file it names is opened, and its beats and its waveform come with it"""
    where, root = ("over LINK", "/@link") if link else ("from the own stick", stick)
    events = ["%d LOAD %d" % (400 + 200 * i, i + 1) for i in range(len(PATHS))] + ["%d END" % (600 + 200 * len(PATHS))]
    log, _ = play(player, stick, work, events, link)
    for number, path in enumerate(PATHS, 1):
        line = next((words for words in log.split("\n") if words.startswith("loaded %s%s: " % (root, path))), "")
        whole = line and " 0 beats" not in line and " 0 wave entries" not in line
        check(whole, "a path of %d letters, %d bytes, loads %s, its analysis with it" % (len(path), len(path.encode()), where),
              line[-120:] or [words[-160:] for words in log.split("\n") if words.startswith(("load: cannot open", "sim: LOAD %d " % number))])


def check_back(player, stick, work):
    """the stick out and in again while the track with the longest path plays: its file is opened once more, by the path the loader kept"""
    number = 1 + max(range(len(PATHS)), key=lambda i: len(PATHS[i].encode()))
    log, _ = play(player, stick, work, ["0 LOAD %d" % number, "100 PLAY", "500 USB 0", "900 USB 1", "2000 END"])
    said = [words[:160] for words in log.split("\n") if words.startswith("usb: ")]
    check("usb: track reopened, decoding resumes" in said, "the stick out and in again: a track with the longest path is found again and goes on", said)


def screen_of(folder, name):
    return Screen(read_ppm(os.path.join(folder, name + ".ppm")))


def check_parts(player, stick, work):
    """each track of PARTS as it stands loaded, and at a tempo of -100 %"""
    events = ["0 PITCHRANGE 3"]
    for i in range(len(PARTS)):
        at = 500 * i + 100
        events += ["%d PITCH 0" % at, "%d LOAD %d" % (at + 20, len(PATHS) + 1 + i), "%d SHOT %d.ppm" % (at + 200, i), "%d PITCH -100" % (at + 300), "%d SHOT %d_still.ppm" % (at + 400, i)]
    _, folder = play(player, stick, work, events + ["%d END" % (500 * len(PARTS) + 100)])
    for i, (name, _, _, _, words, bpm) in enumerate(PARTS):
        loaded, still = screen_of(folder, "%d" % i), screen_of(folder, "%d_still" % i)
        said = loaded.text_right(SMALL, 474, 134, len(words)) if words else ""               # (a waveform stands in that place)
        shown = [picture.text_right(BIG, 474, 0, 6) for picture in (loaded, still)]
        want = [bpm, "0.00" if bpm != NO_BPM else NO_BPM]
        check((said, shown) == (words, want), "of the analysis: %s. The big strip says %s, the BPM is %s, and %s at -100 %%" % (name, words or "nothing", *want), (said, shown))


def main(player):
    if player[0] != "qemu-arm-static":
        player[0] = os.path.abspath(player[0])
    with tempfile.TemporaryDirectory() as work:
        stick = os.path.join(work, "stick")
        make_stick(stick)
        check_paths(player, stick, work, link=False)
        check_paths(player, stick, work, link=True)
        check_back(player, stick, work)
        check_parts(player, stick, work)
    for why in fails[:3]:                                                                   # (once more at the end: the gate shows the last five lines)
        print("because: " + why[:600])
    print("%s: %d failure(s)" % ("FAILED" if fails else "PASSED", len(fails)))
    return 1 if fails else 0


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1:]))

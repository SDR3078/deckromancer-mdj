#!/usr/bin/env python3
"""screens.py — the picture book of the player's screens: drawn by the player, compared with what Sander approved, and read
(FINDINGS Addendum 103; DECISIONS W65).

    python3 -I -B tests/screens.py check   --player PROGRAM --run DIR [NAME ...]     the test, of every screen or of the ones named
    python3 -I -B tests/screens.py page    --player PROGRAM --run DIR [--notes FILE] draw the set and write DIR/screens.html for Sander; with --why FILE
                                                                                     (a line "NAME: text" each) what changed on a screen in plain words
    python3 -I -B tests/screens.py approve --run DIR --code CODE --said "HIS WORDS" NAME ...
                                                                                     what he saw on that page and approved (all: all of it). CODE stands on the page, and
                                                                                     is made from its pictures: with other pictures in DIR it is another
    python3 -I -B tests/screens.py unseen                                            the pictures that count as approved and that he has not seen yet
    python3 -I -B tests/screens.py list                                              the screens and their captions
    python3 -I -B tests/screens.py faults  --player PROGRAM --run DIR                the test tested, with faults painted into the pictures

PROGRAM is the player built for this machine, or "qemu-arm-static mdj_player.armv5". DIR is new or an earlier run's: everything is written there.

DIR/drawn keeps what the player wrote (its shots, its log, its sticks) when something fails.

Each screen has two checks. "the picture": it is, pixel for pixel, the approved one in tests/screens/. "the second look": the time, the BPM,
the key, the cue marks, the playhead and the other values read off the picture are what the player knows, whatever picture is approved.
A picture that differs is left as DIR/differences/NAME.png: approved, new, and the difference lit up, side by side."""
import argparse
import array
import contextlib
import datetime
import hashlib
import os
import shlex
import shutil
import sys
from dataclasses import dataclass

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import screens_faults                                       # noqa: E402
import screens_page                                         # noqa: E402
import screens_pic as pic                                   # noqa: E402
import screens_sim as sim                                   # noqa: E402
from screens_read import second_look                        # noqa: E402

APPROVED = os.path.join(HERE, "screens")
REGISTER = os.path.join(APPROVED, "approved.txt")
REGISTER_HEAD = """# The approved pictures of the player's screens: name, sha256 of NAME.png, date (UTC), in whose words.
# Written by "tests/screens.py approve" alone, with what Sander said to it. One that says "not seen by Sander" counts as approved until he says otherwise, and
# every run of verify.sh names it (FINDINGS Addenda 103 and 102 §12).
"""
NOT_SEEN = "not seen by Sander"                             # how his words begin where there are none yet

# where a difference is, in words: (the place, left, top, right, bottom)
DECK_PLACES = [("the cover", 0, 0, 48, 46), ("the title", 48, 0, 340, 20), ("the artist", 48, 20, 340, 46), ("the player number", 340, 0, 368, 32),
               ("the BPM", 368, 0, 480, 32), ("the line with key and tempo", 340, 32, 480, 46), ("the big waveform", 0, 46, 480, 150),
               ("the phrase bar", 0, 150, 480, 160), ("the small waveform", 0, 160, 480, 200), ("the message line", 0, 200, 248, 220),
               ("the word over the time", 0, 220, 98, 235), ("NEXT CUE", 98, 220, 248, 235), ("the time", 0, 235, 248, 272),
               ("the line with PLAY", 248, 200, 480, 219), ("the line with the loop", 248, 219, 480, 236), ("the hot cue row", 248, 236, 480, 260),
               ("the beat lamps", 248, 260, 480, 272)]
LIST_PLACES = [("the top bar", 0, 0, 480, 17)] + [("row %d" % (r + 1), 0, 17 + 14 * r, 480, 31 + 14 * r) for r in range(18)]
OTHER_PLACES = [("the top bar", 0, 0, 480, 17), ("the middle of the screen", 0, 17, 480, 200), ("the lower part of the screen", 0, 200, 480, 272)]


# ---- drawing ----
@dataclass
class Drawn:
    """a screen as the player drew it in this run"""
    shot: sim.Shot
    session: sim.Session
    pixels: list
    moment: sim.Moment                                      # what the player knew then; None for LOADING


def draw(player, run, names):
    """the sessions that have the named screens (all without names); name -> Drawn, in the set's order"""
    sessions = sim.read_set()
    known = [s.name for one in sessions for s in one.shots]
    for name in names:
        if name not in known:
            sys.exit("no screen is called %s: tests/screens.py list" % name)
    work = os.path.join(run, "drawn")
    sticks = os.path.join(work, "sticks")
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    sim.screens_stick.build_all(sticks)
    out = {}
    for session in sessions:
        shots = [s for s in session.shots if not names or s.name in names]
        if not shots:
            continue
        folder = os.path.join(work, session.name)
        log = sim.run_session(session, shlex.split(player), sticks, folder)
        moments = sim.moments_of(session, log)
        for shot in shots:
            pixels = pic.read_ppm(os.path.join(folder, shot.name + ".ppm"))
            out[shot.name] = Drawn(shot, session, pixels, moments.get(shot.name))
    return out


# ---- the approved pictures ----
def read_register():
    """name -> (sha256, date, words)"""
    out = {}
    if os.path.exists(REGISTER):
        with open(REGISTER, encoding="utf-8") as f:
            for line in f:
                if line.strip() and not line.startswith("#"):
                    name, mark, date, words = line.rstrip("\n").split("  ", 3)
                    out[name] = mark, date, words
    return out


def write_register(register):
    rows = ["  ".join((name,) + register[name]) for name in sorted(register)]
    with open(REGISTER, "w", encoding="utf-8") as f:
        f.write(REGISTER_HEAD + "\n".join(rows) + "\n")


def picture_file(name):
    return os.path.join(APPROVED, name + ".png")


def sha256_of(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def approved_picture(name, register):
    """the approved picture of a screen, or None, and why there is none"""
    if name not in register or not os.path.exists(picture_file(name)):
        return None, "no approved picture: Sander has not seen this screen yet"
    if sha256_of(picture_file(name)) != register[name][0]:
        return None, "tests/screens/%s.png is not the picture that was approved (tests/screens/approved.txt)" % name
    return pic.read_png(picture_file(name)), ""


def unseen(register):
    """the screens that count as approved without him"""
    return [name for name in sorted(register) if register[name][2].startswith(NOT_SEEN)]


# ---- the page he sees ----
def page_pictures(run):
    """the pictures of the page made in this run: name -> pixels"""
    fresh = os.path.join(run, "new")
    names = [f[:-len(".png")] for f in os.listdir(fresh) if f.endswith(".png")] if os.path.isdir(fresh) else []
    return {name: pic.read_png(os.path.join(fresh, name + ".png")) for name in names}


def code_of(pictures):
    """the code that stands on a page: six letters and numbers made from its pictures and their names, none that looks like another"""
    mark = hashlib.sha256()
    for name in sorted(pictures):
        mark.update(name.encode() + b"\0" + array.array("H", pictures[name]).tobytes())
    letters, number, code = "23456789ABCDEFGHJKMNPQRSTUVWXYZ", int.from_bytes(mark.digest()[:8], "big"), ""
    for _ in range(6):
        number, one = divmod(number, len(letters))
        code += letters[one]
    return code[:3] + "-" + code[3:]


# ---- the two checks ----
def places_of(drawn):
    """the names of the places on this kind of screen"""
    now = drawn.moment
    if now and now.browser["screen"] == "browse" and now.browser["library"] and not now.browser["info"]:
        return LIST_PLACES
    return DECK_PLACES if now and now.track and now.browser["screen"] == "deck" else OTHER_PLACES


def where(old, new, places):
    """the places that differ, the most changed first, each with its number of pixels"""
    count = {}
    for i, (a, b) in enumerate(zip(old, new)):
        if a != b:
            x, y = i % pic.W, i // pic.W
            place = next((n for n, x0, y0, x1, y1 in places if x0 <= x < x1 and y0 <= y < y1), "elsewhere")
            count[place] = count.get(place, 0) + 1
    return ["%s (%d pixels)" % (n, count[n]) for n in sorted(count, key=lambda n: -count[n])]


def in_words(old, new):
    """the values that read differently on the two pictures"""
    return ["%s was %s, now %s" % (what, old.seen[what], new.seen[what]) for what in new.seen if what in old.seen and old.seen[what] != new.seen[what]]


def compare(name, drawn, approved, folder):
    """(the same?, the sentence that says where not); the three pictures side by side are left in the folder"""
    if approved == drawn.pixels:
        return True, ""
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, name + ".png")
    pic.write_png(path, *pic.side_by_side(approved, drawn.pixels))
    said = "it differs from the approved one in " + ", ".join(where(approved, drawn.pixels, places_of(drawn)))
    words = in_words(second_look(name, approved, drawn.moment), second_look(name, drawn.pixels, drawn.moment))
    return False, said + ("; " + "; ".join(words[:6]) if words else "") + "; approved, new and difference side by side: " + path


def check(player, run, names):
    """the test; the number of failures"""
    drawn = draw(player, run, names)
    register = read_register()
    lines = []
    differences = os.path.join(run, "differences")
    shutil.rmtree(differences, ignore_errors=True)
    for name, one in drawn.items():
        approved, why = approved_picture(name, register)
        same, why = compare(name, one, approved, differences) if approved else (False, why)
        lines.append((same, name + ", the picture", "the approved one", why))
        look = second_look(name, one.pixels, one.moment)
        lines.append((not look.wrong, name + ", the second look", "%d value(s) read, all as the player knows them" % look.count, "; ".join(look.wrong[:6])))
    if not names:
        files = {f[:-len(".png")] for f in os.listdir(APPROVED) if f.endswith(".png")}
        extra = sorted((files | set(register)) - set(drawn))
        lines.append((not extra, "the folder of approved pictures", "nothing in it but the set's %d screens" % len(drawn),
                      "no screen is called %s any more: its picture and its line in approved.txt have to go" % ", ".join(extra)))
    return report(run, lines, "to see it: python3 -I -B tests/screens.py page --player PROGRAM --run DIR writes one page, old and new beside each other")


def faults(player, run):
    """the test tested: the number of faults it let through"""
    lines = screens_faults.run(draw(player, run, [])) + refusals(run)
    return report(run, lines, "tests/screens_faults.py has the faults, and what the second look has to name in each")


@contextlib.contextmanager
def another_book(folder):
    """the approved pictures of a test, in a folder of their own: tests/screens/ stays as it is"""
    global APPROVED, REGISTER
    were = APPROVED, REGISTER
    os.makedirs(folder)
    APPROVED, REGISTER = folder, os.path.join(folder, "approved.txt")
    try:
        yield
    finally:
        APPROVED, REGISTER = were


def refused(run, code, said, names):
    """why approve does not take it, or "" when it does"""
    try:
        approve(run, code, said, names)
        return ""
    except SystemExit as e:
        return str(e)


def page_codes(run):
    """his words belong to the page he saw: a page of two made-up pictures, approved with its code and in the ways that must not work"""
    work = os.path.join(run, "a page")
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(os.path.join(work, "new"))
    pictures = {"one": [0] * (pic.W * pic.H), "two": [31] * (pic.W * pic.H)}
    for name, pixels in pictures.items():
        pic.write_png(os.path.join(work, "new", name + ".png"), pixels)
    code = code_of(pictures)
    lines = []
    with another_book(os.path.join(work, "book")):
        lines.append(("an approval without the page's code", refused(work, "", "yes", ["all"])))
        pic.write_png(os.path.join(work, "new", "two.png"), [31] * (pic.W * pic.H - 1) + [0])
        lines.append(("his words for a page whose pictures were changed after it, by one pixel", refused(work, code, "yes", ["all"])))
        pic.write_png(os.path.join(work, "new", "two.png"), pictures["two"])
        first = refused(work, code.lower(), "they are right", ["all"])
        register = read_register()
        register["one"] = register["one"][:2] + (NOT_SEEN + " yet: a test",)
        write_register(register)
        named = unseen(read_register())
        second = refused(work, code, "and this one too", ["all"])
        words = {name: row[2] for name, row in read_register().items()}
    shutil.rmtree(work)
    kept = not first and not second and named == ["one"] and words == {"one": "and this one too", "two": "they are right"}
    results = [(bool(why), what, "refused: " + why, "taken for approved") for what, why in lines]
    return results + [(kept, "his words for a picture that was in already", "written down where he had not seen it, the others' left as they were",
                       "%s %s; named as not seen: %s; %s" % (first, second, named, words))]


def refusals(run):
    """only what Sander approved counts: the ways round that, each refused"""
    by_hand = approved_picture("playing", {"playing": ("0" * 64, "", "")})
    unseen = approved_picture("playing", {})
    no_page = refused(os.path.join(run, "no page"), "ABC-DEF", "yes", ["all"])
    tries = [("a picture changed by hand", by_hand[0] is None, by_hand[1]), ("a screen nobody has seen", unseen[0] is None, unseen[1]),
             ("an approval without a page", bool(no_page), no_page)]
    return [(right, what, "refused: " + why, "taken for approved") for what, right, why in tries] + page_codes(run)


def tidy(run):
    """nothing failed: what the player wrote is not needed any more (23 MB)"""
    shutil.rmtree(os.path.join(run, "drawn"))


def report(run, lines, advice):
    """a line a check; at the end the first reasons once more and what to do, since the gate shows the last five lines"""
    bad = ["%s: %s" % (what, why) for right, what, _, why in lines if not right]
    for right, what, good, why in lines:
        print("  ok   %s: %s" % (what, good) if right else "  FAIL %s: %s" % (what, why))
    for text in bad[:3]:
        print("because: " + text)
    if bad:
        print(advice)
    else:
        tidy(run)
    print("%s: %d failure(s)" % ("FAILED" if bad else "PASSED", len(bad)))
    return len(bad)


# ---- for Sander ----
def page(player, run, notes, why):
    """draws the set again and writes one page: old and new beside each other where they differ, then the rest"""
    drawn = draw(player, run, [])
    register = read_register()
    reasons = screens_page.read_notes(why)
    entries = []
    fresh = os.path.join(run, "new")
    shutil.rmtree(fresh, ignore_errors=True)
    os.makedirs(fresh)
    for name, one in drawn.items():
        approved, _ = approved_picture(name, register)
        pic.write_png(os.path.join(fresh, name + ".png"), one.pixels)
        look = second_look(name, one.pixels, one.moment)
        entry = screens_page.Entry(name, one.shot.caption, one.session.title, approved, one.pixels, look.wrong, why=reasons.get(name, ""))
        if approved and approved != one.pixels:
            entry.where = where(approved, one.pixels, places_of(one))
            entry.words = in_words(second_look(name, approved, one.moment), look)
        entries.append(entry)
    path = os.path.join(run, "screens.html")
    code = code_of(page_pictures(run))
    screens_page.write(path, entries, screens_page.read_notes(notes), code)
    tidy(run)
    changed = [e.name for e in entries if e.old != e.new]
    print("%s: %d screens, its code %s, %s" % (path, len(entries), code, "%d to approve: %s" % (len(changed), " ".join(changed)) if changed else "all as approved"))
    return 0


def approve(run, code, said, names):
    """takes over from the page's run what he approved, and his words. They belong to the page he saw: its code has to be the one of the pictures that are there now.
    Where a picture was in already and he had not seen it, his words take the place of that remark"""
    register = read_register()
    pictures = page_pictures(run)
    seen = sorted(pictures)
    if not seen:
        sys.exit("%s has no page of tests/screens.py: nothing to approve" % run)
    if code.strip().upper() != code_of(pictures):
        sys.exit("--code: not the code of the pictures that are in %s now. It stands on the page he saw; another code is another page" % run)
    if not said.strip() or "\n" in said:
        sys.exit("--said: his words, in one line")
    names = seen if names == ["all"] else names
    missing = [n for n in names if n not in seen]
    if missing or not names:
        sys.exit("not on that page: %s" % (" ".join(missing) or "name the screens, or all"))
    os.makedirs(APPROVED, exist_ok=True)
    today = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d")
    taken, kept = [], []
    not_seen = unseen(register)
    for name in names:
        if approved_picture(name, register)[0] != pictures[name]:
            pic.write_png(picture_file(name), pictures[name])
            taken.append(name)
        elif name in not_seen:
            kept.append(name)
        else:
            continue
        register[name] = sha256_of(picture_file(name)), today, said.strip()
    write_register(register)
    print("%d picture(s) taken over: %s" % (len(taken), " ".join(taken) or "all were approved already"))
    if kept:
        print("%d that were in already have his words now: %s" % (len(kept), " ".join(kept)))
    return 0


def show_unseen():
    """one line, or none when he has seen them all"""
    names = unseen(read_register())
    if names:
        print("%d pictures count as approved and Sander has not seen them yet: %s" % (len(names), " ".join(names)))
    return 0


def show_list():
    for session in sim.read_set():
        for shot in session.shots:
            print("%-18s %s" % (shot.name, shot.caption))
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("what", choices=["check", "page", "approve", "faults", "list", "unseen"])
    parser.add_argument("names", nargs="*")
    parser.add_argument("--player")
    parser.add_argument("--run")
    parser.add_argument("--code", default="")
    parser.add_argument("--said", default="")
    parser.add_argument("--notes")
    parser.add_argument("--why")
    given = parser.parse_intermixed_args()
    if given.what in ("list", "unseen"):
        return show_list() if given.what == "list" else show_unseen()
    if not given.run or (given.what != "approve" and not given.player):
        parser.error("%s needs --run%s" % (given.what, "" if given.what == "approve" else " and --player"))
    run = os.path.abspath(given.run)
    try:
        if given.what == "check":
            return min(check(given.player, run, given.names), 99)
        if given.what == "faults":
            return faults(given.player, run)
        return page(given.player, run, given.notes, given.why) if given.what == "page" else approve(run, given.code, given.said, given.names)
    except (sim.RunFailed, pic.BadPicture) as e:
        print("because: %s\nFAILED: 1 failure(s)" % e)
        return 1


if __name__ == "__main__":
    sys.exit(main())

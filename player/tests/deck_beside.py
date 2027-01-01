#!/usr/bin/env python3
"""deck_beside.py — two versions of the deck side by side: the same random play on both, and what is not the same is said by its name. After every
action of the play (tests/deckplay_test.c) all that they know, answer and give out must be the same: for a change of the code that is to change nothing.

    python3 -I -B tests/deck_beside.py WORK OLD NEW              from player/. OLD and NEW are two trees, or their player/ folders
    python3 -I -B tests/deck_beside.py WORK --faults [NAME...]   does it notice the planted faults that sit in the deck's own files? (all, or these)
    python3 -I -B tests/deck_beside.py WORK --without FUNCTION...    ... or that a statement of these functions is gone, or a condition: each by itself (or
                                                                 FUNCTION:LINE, that one)
    python3 -I -B tests/deck_beside.py WORK --few                some of the faults, for the gate

    plays=N      so many plays (4000; of a fault 1500). A play is a track and 150 actions
    first=N      from this one on (1)
    kind=KIND    built for this computer (host), with the sanitizers (san), as 32-bit code (x32), or for the unit and run under qemu-arm (arm)
    jobs=N       so many at a time (2)
    was=NEW:OLD  a function that this test asks for has another name in OLD
    after=blocks compared after each block of sound alone, and not after each key too: a key can leave something for the next block to take away

What is not the same is said by its name: the first action of a play after which something differs, what was done before it, and what each of the
two has there. The exit code is the number of plays that differ, or of the faults that were not noticed, 99 at most.
The planted faults stand in tests/testdata/sync_faults.txt and deck_faults.txt. FINDINGS Addendum 108 §8."""
import os
import resource
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import csrc                                                 # noqa: E402
import sync_faults                                          # noqa: E402

PLAYER = os.path.dirname(HERE)
PLAY = ("deckplay_test.c", "deck_fields.h", "deck_rules.h", "check.h")
LISTS = ("sync_faults.txt", "deck_faults.txt")
OF_THE_DECK = ("dj/mdj_deck", "dj/mdj_engine.h", "dj/mdj_keylock.h", "dj/mdj_nudge.h", "dj/mdj_cues.h")
FEW = ["H1", "H12", "G4", "G5", "J9", "J33", "P12", "A5"]     # seen by an answer, a field, the sound, or what the window is told
ARM = [sys.executable, "-m", "ziglang", "cc", "-target", "arm-linux-musleabi", "-mcpu=arm926ej_s", "-Os", "-static"]


# --- one version --------------------------------------------------------------------------------------------------------

class Version:
    """the random play, built with the deck of one folder src/"""
    play = ""                                               # where the random play's own files are

    @staticmethod
    def with_play_in(work):
        """a copy of them for this run: they can be worked on meanwhile"""
        Version.play = os.path.join(work, "play")
        os.makedirs(Version.play, exist_ok=True)
        for file in PLAY:
            shutil.copy(os.path.join(HERE, file), Version.play)

    def __init__(self, src, kind, exe, names=()):
        """built as verify.sh builds the tests. wrong: why it was not, or None"""
        line = sync_faults.build_line("host" if kind == "arm" else kind, "deckplay_test", exe)
        if kind == "arm":
            line = ARM + line[2:] + [os.path.join(src, "atomics_mt.c")]
        here = {"-Isrc": "-I" + src, "tests/deckplay_test.c": os.path.join(Version.play, "deckplay_test.c")}
        made = subprocess.run([here.get(x, x) for x in line] + ["-D" + x.replace(":", "=") for x in names], capture_output=True, text=True)
        self.wrong = next((x for x in made.stderr.split("\n") if "error" in x), "it does not build")[:200] if made.returncode else None
        self.start = (["qemu-arm-static"] if kind == "arm" else []) + [exe]

    def record(self, how):
        """a line for each action: its play, its number, and the numbers of all there was up to then"""
        what = "--blocks" if how["after"] == "blocks" else "--record"
        run = subprocess.Popen(self.start + [what, str(how["first"]), str(how["plays"])], stdout=subprocess.PIPE, text=True)
        try:
            yield from (line for line in run.stdout if line[0] != " ")
        finally:
            run.kill()
            run.stdout.close()
            run.wait()
        yield f"it ended with {run.returncode}\n"

    def look(self, play, action):
        """(what was done up to this action, {what there is by its name: its value})"""
        said = subprocess.run(self.start + ["--look", play, action], capture_output=True, text=True).stdout.split("\n")
        done = [x for x in said if x[:1] == " " and x[:3] != "   "]
        return done, dict(x[2:].split(" ", 1) if ": " not in x else x[2:].rsplit(": ", 1) for x in said if x[:2] == "= ")


def first_differences(old, new):
    """[(play, action)] where two records part, once for each play; `old` can be a list that is used again"""
    parted = None
    for a, b in zip(old, new):
        if a != b and a.split(" ", 1)[0] != parted:
            parted, action = (a.split() + ["0"])[:2]
            yield parted, action


def told(old, new, play, action):
    """what differs there, by its name"""
    done, had = old.look(play, action)
    _done, has = new.look(play, action)
    print(f"  play {play}, action {action}:")
    print("\n".join("      " + x[:150] for x in done[-8:]))
    for name in had:
        if had[name] != has.get(name):
            print(f"    {name}: {had[name][:100]} | {has.get(name, 'not there')[:100]}")


# --- two versions -------------------------------------------------------------------------------------------------------

def sources_of(tree):
    for src in (os.path.join(tree, "player", "src"), os.path.join(tree, "src")):
        if os.path.exists(os.path.join(src, "mdj_player.c")):
            return os.path.abspath(src)
    sys.exit(f"there is no player in {tree}")


def beside(work, trees, how):
    old = Version(sources_of(trees[0]), how["kind"], os.path.join(work, "old"), how["was"])
    new = Version(sources_of(trees[1]), how["kind"], os.path.join(work, "new"))
    for v, tree in zip((old, new), trees):
        if v.wrong:
            sys.exit(f"{tree}: {v.wrong}")
    parts = 0
    for play, action in first_differences(old.record(how), new.record(how)):
        parts += 1
        if parts <= 5:
            told(old, new, play, action)
    print(f"{how['plays']} plays of 150 actions ({how['kind']}): " + (f"{parts} differ" if parts else "the same after every action"))
    return parts


# --- faults --------------------------------------------------------------------------------------------------------------

def planted(names, source):
    """[(name, what it is, its changes)] of the two lists' faults that sit in the deck's own files"""
    out = []
    for f in (f for x in LISTS for f in sync_faults.read_faults(os.path.join(HERE, "testdata", x))):
        files = {file for c in f["changes"] for file, _at in source.places(c.function, c.old)}
        if all(file.startswith(OF_THE_DECK) for file in files) and (not names or any(sync_faults.named(f["name"], n) for n in names)):
            out.append((f["name"], f["what"], lambda s, f=f: csrc.make(s, f["changes"])))
    return out


def gone(functions, source):
    """[(name, what it is, its change)]: each statement of these functions gone, and each condition always true, and never. FUNCTION:LINE is one"""
    out = []
    for function, line in (f.split(":") if ":" in f else (f, "") for f in functions):
        for file in source.that_hold([function]):
            for i, s in enumerate(source.of(file)):
                if s.function != function or line not in ("", str(s.line)) or s.text in ("{", "}", "else", "else{"):
                    continue
                if s.text.endswith("){") and not s.text.startswith("if("):
                    continue
                for new in (("if(1)", "if(0)") if s.text.startswith("if(") else (";",)):
                    new += "{" * s.text.endswith("{")
                    out.append((f"{function}:{s.line}", f"{s.text}  ->  {new}", lambda c, file=file, i=i, new=new: put(c, file, i, new)))
    return out


def put(source, file, number, new):
    s = source.of(file)[number]
    text = source.texts[file]
    source.put(file, text[:s.start] + new + text[s.end:])


def noticed(work, source, faults, how):
    """how many of these faults the random play does not notice; a line for each"""
    src = os.path.join(work, "src")                         # (as it is now: the tree can be worked on meanwhile)
    shutil.rmtree(src, ignore_errors=True)
    shutil.copytree(source.src, src, ignore=shutil.ignore_patterns("mp3", "dr_flac.h"))
    right = Version(src, how["kind"], os.path.join(work, "right"))
    if right.wrong:
        sys.exit(right.wrong)
    record = list(right.record(how))

    def tried(job):
        n, (name, what, change) = job
        there = os.path.join(work, f"fault{n}")
        shutil.rmtree(there, ignore_errors=True)
        shutil.copytree(src, os.path.join(there, "src"))
        source = csrc.Source(os.path.join(there, "src"))
        change(source)
        source.save()
        v = Version(os.path.join(there, "src"), how["kind"], os.path.join(there, "bin"))
        at = None if v.wrong else next(first_differences(record, v.record(how)), None)
        shutil.rmtree(there, ignore_errors=True)
        said = v.wrong or (f"play {at[0]}, action {at[1]}" if at else "NOT NOTICED")
        print(f"  {'-' if v.wrong else 'seen' if at else 'MISSED':6} {name:28} {what[:110]}: {said}", flush=True)
        return None if v.wrong else bool(at)

    with ThreadPoolExecutor(how["jobs"]) as pool:
        out = list(pool.map(tried, enumerate(faults)))
    missed = [f[0] for f, seen in zip(faults, out) if seen is False]
    print(f"{len(out)} faults, {out.count(True)} noticed in {how['plays']} plays" + (f", {out.count(None)} that do not build" if None in out else "") +
          "".join("; missed: " + x for x in missed))
    return len(missed)


def settings(given, plays):
    """what was given as NAME=VALUE, and what holds without it; None: that is not one of them"""
    how = {"plays": plays, "first": 1, "jobs": 2, "kind": "host", "after": "", "was": []}
    for name, value in (a.split("=", 1) for a in given):
        if name not in how or name == "kind" and value not in ("host", "san", "x32", "arm") or name == "after" and value != "blocks":
            return None
        how[name] = how[name] + [value] if name == "was" else value if name in ("kind", "after") else int(value)
    return how


def main():
    args = [a for a in sys.argv[1:] if "=" not in a]
    how = settings([a for a in sys.argv[1:] if "=" in a], 4000 if args[1:2] and args[1][:2] != "--" else 1500)
    if len(args) < 2 or not how:
        print(__doc__)
        return 2
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))        # (a planted fault can end in a crash: no core of it here)
    work, what = os.path.abspath(args[0]), args[1]
    os.makedirs(work, exist_ok=True)
    Version.with_play_in(work)
    if what[:2] != "--":
        return min(beside(work, args[1:3], how), 99)
    source = csrc.Source(os.path.join(PLAYER, "src"))
    faults = gone(args[2:], source) if what == "--without" else planted(FEW if what == "--few" else args[2:], source)
    return min(noticed(work, source, faults, how), 99)


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""files_check.py — where the player's files lie, and who may include whom (release A65, FINDINGS Addendum 108 §5). Run in player/.

  files_check.py                   holds src/ against the rules below; the last line says how many files each folder has and the
                                   parts of the program in their order, which verify.sh pins
  files_check.py --selftest WORK   plants a mistake against each rule in a copy of src/; each must be told in the rule's words

  1. src/common/ is what a program without a deck could use as well: a file in it includes nothing but its neighbours, and
     nothing in it knows the player's state (app_t).
  2. src/dj/ is the player, but for its beginning: src/mdj_player.c. Beside that one lie only what is borrowed (mp3/,
     dr_flac.h) and the two files that the images' builders name (atomics.c, atomics_mt.c). There is no other folder.
  3. The program's own parts are src/dj/app_*.h. They alone, and mdj_player.c, know app_t. Each is included once: by
     mdj_player.c, or by the part that lists it; by no test and no other program.
  4. An include leads to a file that is there. No file is empty, and none is there that nobody includes."""
import os
import re
import shutil
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import csrc  # noqa: E402

BESIDE = {"mdj_player.c", "dr_flac.h", "atomics.c", "atomics_mt.c", "COPYING.soundtouch", "LICENSE.spleen"}
FOLDERS = ("common", "dj", "mp3")
NOT_INCLUDED = {"mdj_player.c", "atomics.c", "atomics_mt.c",
                "dj/mdj_sinc_table.h"}                               # (tests/sinc_table_test.c holds the player's half of it against this one)
OTHERS = ("onbox", "tests", "bench")
PART = re.compile(r"dj/app_\w+\.h")
STATE = re.compile(r"\bapp_t\b")


def included(source, file):
    """[a file that this one includes, by its path from src/ where it lies there]; in <...> only what lies there: a build looks for that in src/mp3 first"""
    out = []
    for m in filter(None, (re.match(r'#include ?([<"])\s*([^>"]+?)\s*[>"]', s.text) for s in source.of(file))):
        place = os.path.normpath(os.path.join(os.path.dirname(file) if m[1] == '"' else "mp3", m[2].replace(" ", "")))
        if place in source.texts or m[1] == '"':
            out.append(place if place in source.texts else os.path.normpath(m[2]))
    return out


def by_others(player):
    """[(a file of the tests, the benches and the on-box tools, a part of the program that it includes)]"""
    out = []
    for folder in OTHERS:
        for file in sorted(os.listdir(os.path.join(player, folder))) if os.path.isdir(os.path.join(player, folder)) else []:
            if file.endswith((".c", ".h")):
                with open(os.path.join(player, folder, file), encoding="utf-8") as f:
                    out += [(f"{folder}/{file}", name) for name in re.findall(r'(?m)^\s*#\s*include\s*[<"]([^>"]*app_\w+\.h)[>"]', f.read())]
    return out


def program(source, file, takes):
    """the parts below a file, in their order: "app_sync (app_pads app_keys) app_audio" """
    parts = [(os.path.basename(p)[:-2], program(source, p, takes)) for p in takes[file] if PART.fullmatch(p)]
    return " ".join(name + (f" ({below})" if below else "") for name, below in parts)


def judge(player):
    """(what is not as the rules say, the last line of a tree that is right)"""
    src = os.path.join(player, "src")
    everything = sorted(os.path.relpath(os.path.join(at, f), src) for at, _folders, files in os.walk(src) for f in files)
    wrong = [f"src/{f}: it lies in none of the folders of src/ ({', '.join(FOLDERS)})" for f in everything
             if f not in BESIDE and (f.count("/") != 1 or f.split("/")[0] not in FOLDERS)]
    source = csrc.Source(src)
    ours = csrc.ours(source.texts)
    wrong += [f"src/{f}: it is empty" for f in ours if not source.texts[f].strip()]
    all_c = [f for f in source.texts if csrc.is_c(f)]                # (what is borrowed may know nothing of the program either)
    takes = {f: included(source, f) for f in all_c}
    for f in all_c:
        if f != "mdj_player.c" and not PART.fullmatch(f) and any(STATE.search(s.text) for s in source.of(f)):
            wrong.append(f"src/{f}: it knows app_t, the player's state, and is no part of the program (dj/app_*.h)")
    for f in ours:
        wrong += [f"src/{f}: it includes {name}, and that is not there" for name in takes[f] if name not in source.texts]
        if f.startswith("common/"):
            wrong += [f"src/{f}: common takes {name}, which lies outside it" for name in takes[f] if not name.startswith("common/")]
    users = {}
    for f in all_c:
        for name in takes[f]:
            users.setdefault(name, []).append(f)
    for f in ours:
        n = len(users.get(f, []))
        if n == 0 and f not in NOT_INCLUDED:
            wrong.append(f"src/{f}: nobody includes it")
        if PART.fullmatch(f) and n > 1:
            wrong.append(f"src/{f}: a part of the program is included once, not {n} times ({', '.join(users[f])})")
        if PART.fullmatch(f):
            wrong += [f"src/{f}: a part of the program is no matter of {user}" for user in users.get(f, []) if user != "mdj_player.c" and not PART.fullmatch(user)]
    wrong += [f"{file}: it includes {name}, a part of the program" for file, name in by_others(player)]
    count = {folder: sum(f.startswith(folder + "/") for f in ours) for folder in ("common", "dj")}
    return wrong, f"FILES RIGHT: {count['common']} in common, {count['dj']} in dj; the program's parts: {program(source, 'mdj_player.c', takes)}"


# --- the selftest -------------------------------------------------------------------------------------------------------

def behind(text):
    return lambda old: old + text


def swapped(old):
    """the first two parts in the other order"""
    a, b = re.findall(r'(?m)^#include "dj/app_\w+\.h".*$', old)[:2]
    return old.replace(a, "(first)").replace(b, a).replace("(first)", b)


# (what is planted, the file, its new text, the words that must tell it; None: the last line is another one)
PLANTS = [
    ("common takes the deck", "src/common/mdj_text.h", behind('#include "../dj/mdj_deck.h"\n'), "src/common/mdj_text.h: common takes dj/mdj_deck.h"),
    ("common takes the program", "src/common/mdj_job.h", behind('#include "../mdj_player.c"\n'), "src/common/mdj_job.h: common takes mdj_player.c"),
    ("common knows the player's state", "src/common/mdj_job.h", behind("struct planted;\ntypedef struct app app_t;\n"), "src/common/mdj_job.h: it knows app_t"),
    ("the deck knows the player's state", "src/dj/mdj_deck.h", behind("static int planted(app_t *a);\n"), "src/dj/mdj_deck.h: it knows app_t"),
    ("the MP3 decoder knows it", "src/mp3/bit.c", behind("static int planted(app_t *a);\n"), "src/mp3/bit.c: it knows app_t"),
    ("... and a comment that names it is no matter", "src/dj/mdj_deck.h", behind("/* (app_t has the deck) */\n"), ""),
    ("a file beside the player", "src/mdj_new.h", behind("extern int planted;\n"), "src/mdj_new.h: it lies in none of the folders"),
    ("a new folder", "src/lib/mdj_new.h", behind("extern int planted;\n"), "src/lib/mdj_new.h: it lies in none of the folders"),
    ("a file that nobody includes", "src/dj/mdj_new.h", behind("extern int planted;\n"), "src/dj/mdj_new.h: nobody includes it"),
    ("an empty one", "src/dj/mdj_nudge.h", lambda old: "\n", "src/dj/mdj_nudge.h: it is empty"),
    ("an include that leads nowhere", "src/dj/mdj_deck.h", behind('#include "mdj_new.h"\n'), "src/dj/mdj_deck.h: it includes mdj_new.h, and that is not there"),
    ("a part taken twice", "src/dj/app_sync.h", behind('#include "app_audio.h"\n'), "src/dj/app_audio.h: a part of the program is included once, not 2 times"),
    ("a part that the deck takes", "src/dj/mdj_deck.h", behind('#include "app_audio.h"\n'), "src/dj/app_audio.h: a part of the program is no matter of dj/mdj_deck.h"),
    ("a part that a test takes", "tests/planted_test.c", behind('#include "dj/app_audio.h"\n'), "tests/planted_test.c: it includes dj/app_audio.h"),
    ("two parts in the other order", "src/mdj_player.c", swapped, None),
]


def selftest(work):
    good, right = 0, judge(".")
    for what, path, change, words in PLANTS:
        shutil.rmtree(work, ignore_errors=True)
        shutil.copytree("src", os.path.join(work, "src"))
        os.makedirs(os.path.join(work, "tests"))
        full = os.path.join(work, path)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        old = ""
        if os.path.exists(full):
            with open(full, encoding="utf-8") as f:
                old = f.read()
        with open(full, "w", encoding="utf-8") as f:
            f.write(change(old))
        wrong, last = judge(work)
        found = [w for w in wrong if words and words in w]
        holds = last != right[1] and not wrong if words is None else bool(found) if words else not wrong
        good += holds
        print(f"  {'ok  ' if holds else 'FAIL'}  {what}: {found[0] if found else last if words is None else 'nothing is told'}")
    shutil.rmtree(work, ignore_errors=True)
    print(f"FILES SELFTEST {'PASSED' if good == len(PLANTS) else 'FAILED'}: {good} of {len(PLANTS)}")
    return 0 if good == len(PLANTS) else 1


def main(arguments):
    if len(arguments) == 2 and arguments[0] == "--selftest":
        return selftest(os.path.abspath(arguments[1]))
    if arguments:
        print(__doc__)
        return 64
    wrong, last = judge(".")
    print("\n".join("  FAIL  " + w for w in wrong) if wrong else last)
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

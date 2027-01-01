#!/usr/bin/env python3
"""audit_reach.py — does the brick audit read all the C that goes into the unit's five programs? (SAFETY C; the check brick.reach)

  audit_reach.py [TREE]            asks the images' compiler which files it takes for each program that release/build_images.sh builds, with the line that
                                   stands there, and holds them against the files that firmware/brick_audit.py reads
  audit_reach.py --selftest WORK   one mistake at a time in a copy of the tree; each must be told (brick.reach_self)

The audit walks through player/src and player/onbox. What a program takes in from anywhere else, or by a name that is no C's, it does not read, and it
does not know: it would pass with a file less. Here such a file is told by its name. Left out are the four tables of numbers of the borrowed MP3 decoder
(NUMBERS), and a table that no program takes in any more is told too.
The last line is constant, so that verify.sh can pin it; how many files each program takes in stands above it."""
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
TREE = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
PROGRAMS = {"mdj_player", "mdj_probe", "mdj_netd", "mdj_input_test", "mdj_output_test"}
NUMBERS = {f"player/src/mp3/{table}.dat" for table in ("D", "imdct_s", "qc_table", "sf_table")}


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def builds(tree):
    """[(a program, the compiler with its flags, its C files)]: the lines of release/build_images.sh, their words worked out"""
    text = read(tree + "/release/build_images.sh")
    words = dict(re.findall(r'(?m)^(ZIG|ARM|PLAYER_ARM|MAD)="([^"]*)"', text))
    in_full = lambda line: re.sub(r"\$(\w+)", lambda m: in_full(words[m[1]]), line)
    out = []
    for line in re.findall(r"(?m)^\$(?:PLAYER_)?ARM .*$", text):
        written = re.search(r'-o "\$OUT/(\w+)\.\w+"', line)
        them = in_full(line.replace(written[0], "")).split()
        files = [word for word in them if word.endswith(".c")]
        out.append((written[1], [word for word in them if word not in files and not word.startswith(("-l", "-Wl,"))], files))
    return out


def taken(tree, compiler, file, work):
    """the files that the compiler reads for one C file, but for the system's, by their paths in the tree"""
    player, told = tree + "/player", work + "/taken.d"
    r = subprocess.run(compiler + ["-E", "-MMD", "-MF", told, "-o", work + "/taken.i", file], cwd=player, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode:
        raise SystemExit(f"{file} does not go through the preprocessor:\n{r.stdout[:600]}")
    names = read(told).replace("\\\n", " ").split(": ", 1)[1].split()
    return {os.path.relpath(os.path.normpath(os.path.join(player, name)), tree) for name in names}


def judge(tree, work):
    """(what is wrong, how many files each program takes in)"""
    spec = importlib.util.spec_from_file_location("brick_audit", tree + "/firmware/brick_audit.py")
    audit = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(audit)
    looked_at, files, wrong = set(audit.scope(tree)), {}, []
    for program, compiler, sources in builds(tree):
        for source in sources:
            them = taken(tree, compiler, source, work)
            files.setdefault(program, set()).update(them)
            # (does it tell what it takes? What a file includes by name has to be among it)
            here = os.path.dirname(f"player/{source}")
            named = {os.path.normpath(f"{here}/{name}") for name in re.findall(r'(?m)^#include "([^"]+)"', read(f"{tree}/player/{source}"))}
            left = sorted(name for name in named | {f"player/{source}"} if os.path.exists(f"{tree}/{name}") and name not in them)
            wrong += [f"the compiler does not tell {name}, which player/{source} includes" for name in left if source == "src/mdj_player.c" or name == f"player/{source}"]
    if set(files) != PROGRAMS:
        wrong.append(f"release/build_images.sh builds {', '.join(sorted(files))}: not the five programs that this check knows")
    for program in sorted(files):
        wrong += [f"{name} goes into {program}, and the brick audit does not read it" for name in sorted(files[program] - looked_at - NUMBERS)]
    wrong += [f"{name} is left out here, and no program takes it in" for name in sorted(NUMBERS - set().union(*files.values()))]
    return wrong, ", ".join(f"{program} {len(files[program])}" for program in sorted(files))


# --- the selftest -------------------------------------------------------------------------------------------------------

def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)


def instead(path, old, new):
    text = read(path)
    if text.count(old) != 1:
        raise SystemExit(f"{path}: {text.count(old)} times, not once: {old}")
    write(path, text.replace(old, new))


def moved_out(tree):
    """a header of common/ in a folder beside src/, and every include led there"""
    text = read(tree + "/player/src/common/mdj_text.h")
    write(tree + "/player/lib/mdj_text.h", re.sub(r'(?m)^#include "', '#include "../src/common/', text))
    os.remove(tree + "/player/src/common/mdj_text.h")
    for at, _folders, files in os.walk(tree + "/player/src"):
        for file in files:
            path = os.path.join(at, file)
            if file.endswith((".c", ".h")) and "mdj_text.h" in read(path):
                way = os.path.relpath(tree + "/player/lib/mdj_text.h", at)
                write(path, re.sub(r'(?m)^(#include ")[^"]*mdj_text\.h', lambda m: m[1] + way, read(path)))


def no_c_by_its_name(tree):
    write(tree + "/player/src/dj/planted.inc", "static const int planted = 1;\n")
    write(tree + "/player/src/mdj_player.c", read(tree + "/player/src/mdj_player.c") + '#include "dj/planted.inc"\n')


def out_of_the_tests(tree):
    write(tree + "/player/tests/planted.h", "static const int planted = 1;\n")
    write(tree + "/player/onbox/mdj_netd.c", read(tree + "/player/onbox/mdj_netd.c") + '#include "../tests/planted.h"\n')


def a_link(tree):
    os.rename(tree + "/player/src/common", tree + "/player/elsewhere")
    os.symlink("../elsewhere", tree + "/player/src/common")


def a_table_less(tree):
    os.rename(tree + "/player/src/mp3/D.dat", tree + "/player/src/mp3/D.h")
    instead(tree + "/player/src/mp3/synth.c", '"D.dat"', '"D.h"')


# (what is planted, how, the words that must tell it)
PLANTS = [
    ("a header in a folder that the audit does not read", moved_out, "player/lib/mdj_text.h goes into mdj_player, and the brick audit does not read it"),
    ("a file that is no C by its name", no_c_by_its_name, "player/src/dj/planted.inc goes into mdj_player, and the brick audit does not read it"),
    ("a header of the tests in the LAN daemon", out_of_the_tests, "player/tests/planted.h goes into mdj_netd, and the brick audit does not read it"),
    ("a folder that is a link", a_link, "player/src/common/mdj_fb.h goes into mdj_player, and the brick audit does not read it"),
    ("an audit that looks into a folder less", lambda tree: instead(tree + "/firmware/brick_audit.py", 'for d in ("player/src", "player/onbox"):', 'for d in ("player/src",):'),
     "player/onbox/mdj_probe.c goes into mdj_probe, and the brick audit does not read it"),
    ("a program more in the images' builder", lambda tree: instead(tree + "/release/build_images.sh", '$ARM -o "$OUT/mdj_probe.armv5" ', '$ARM -o "$OUT/mdj_new.armv5" src/atomics.c\n$ARM -o "$OUT/mdj_probe.armv5" '),
     "not the five programs that this check knows"),
    ("a table of numbers that no program takes in any more", a_table_less, "player/src/mp3/D.dat is left out here, and no program takes it in"),
]


def selftest(work):
    good = 0
    for what, change, words in PLANTS:
        copy = work + "/copy"
        shutil.rmtree(copy, ignore_errors=True)
        for folder in ("player/src", "player/onbox", "player/boot", "firmware/instrument", "firmware/addon"):
            shutil.copytree(f"{TREE}/{folder}", f"{copy}/{folder}")
        for file in ("firmware/brick_audit.py", "release/build_images.sh"):
            write(f"{copy}/{file}", read(f"{TREE}/{file}"))
        change(copy)
        told = [line for line in judge(copy, work)[0] if words in line]
        good += bool(told)
        print(f"  {'ok  ' if told else 'FAIL'}  {what}: {told[0] if told else 'nothing is told'}")
    shutil.rmtree(work, ignore_errors=True)
    print(f"AUDIT REACH SELFTEST {'PASSED' if good == len(PLANTS) else 'FAILED'}: {good} of {len(PLANTS)}")
    return 0 if good == len(PLANTS) else 1


def main(arguments):
    if len(arguments) == 2 and arguments[0] == "--selftest":
        os.makedirs(arguments[1], exist_ok=True)
        return selftest(os.path.abspath(arguments[1]))
    if len(arguments) > 1 or arguments and arguments[0].startswith("-"):
        print(__doc__)
        return 64
    with tempfile.TemporaryDirectory(prefix="reach.") as work:
        wrong, sizes = judge(os.path.abspath(arguments[0]) if arguments else TREE, work)
    print("\n".join("  FAIL  " + line for line in wrong) + "\n" * bool(wrong) + "files: " + sizes)
    print("AUDIT REACH WRONG" if wrong else "AUDIT REACH RIGHT: the brick audit reads all the C of the unit's 5 programs, but for 4 tables of numbers of libmad's")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

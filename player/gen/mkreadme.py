#!/usr/bin/env python3
"""mkreadme.py — the list of the player's files in player/README.md: a line for each, taken from the file's own first words. Run in player/.

  mkreadme.py           writes the list anew
  mkreadme.py --check   says which file is not on the page, or not in the words that it has for itself, and which one says nothing at its beginning
                        (the check docs.player_files)

A file says what it holds in the first sentence of the comment at its head, behind its name: `/* mdj_now.h — the player's one clock.` What stands in
brackets there and only leads to the record does not come along, and a sentence of more than 170 characters is cut at a colon, a semicolon or a
comma, or else between two words: it ends in … then. What cannot speak for itself is told here: a table of numbers, a licence, what is borrowed, and
what lies in the images as it stands (AGENTS.md)."""
import os
import re
import sys

PAGE = "README.md"
BEGIN, END = "<!-- the list: gen/mkreadme.py makes it -->", "<!-- the end of the list -->"
FOLDERS = [
    ("src", "where the player begins, and what is borrowed or stands beside it for the images' builders"),
    ("src/common", "what a program without a deck could use as well: sound, threads, files, the screen, the buttons and lights"),
    ("src/dj", "the player: the program's parts (`app_*.h`), the deck, the tracks, the sync and LINK"),
    ("boot", "what init runs in a player image: the checker and its wrapper"),
    ("onbox", "the other programs in the images"),
    ("tests", "the tests, what they are made of, and the gate's checkers of this folder; what each proves: `../docs/gate-checks.md`"),
    ("bench", "what the player costs on the ARM926, counted instruction by instruction under qemu-arm"),
    ("gen", "the generators of the tables and letters in `src/`"),
]
TOLD_HERE = {
    "src/atomics.c": "the `__sync_*` helpers of the on-box tools, whose threads share nothing through them: not atomic; and `memcpy`, `memmove`, `memset` by the word",
    "src/atomics_mt.c": "the same for the player and the probe, atomic: by the kernel's own compare-and-swap",
    "src/COPYING.soundtouch": "the licence of SoundTouch, whose TDStretch `src/dj/mdj_keylock.h` is a port of",
    "src/LICENSE.spleen": "the licence of Spleen, the letters in `src/common/mdj_fonts.h`",
    "src/dr_flac.h": "dr_flac 0.13.4, the FLAC decoder (borrowed; what was changed in it says so there)",
    "src/mp3/": "libmad 0.15.1b, the MP3 decoder (borrowed; what was changed in it says so there)",
    "boot/checker_wrapper.sh": "what inittab runs, as `/usr/bin/cdmp_next_checker.sh`: the checker, and should that ever end, the stock app from there on",
    "boot/mdj_checker.sh": "what decides at boot between the stock app and our player, by the marker on the stick, and watches the player",
    "onbox/mdj_input_test.c": "a bring-up tool: what the buttons, the jog and the knobs say (`/dev/keyb`), and which key a press means",
    "onbox/mdj_netd.c": "the LAN debug daemon: a shell, the log as it comes, files, a new player without a flash; off unless `MDJ_NET` is on the stick",
    "onbox/mdj_output_test.c": "a bring-up tool: every light, one after the other, and the jog's display",
    "onbox/mdj_probe.c": "the pre-flight of the instrumentation image: does a program of our toolchain run on the unit, and does its kernel do what the player needs",
    "tests/crc_tables.dat": "the CRC tables as dr_flac and libmad ship them, for `tests/crc_table_test.c`",
    "tests/screens/": "the pictures of the screens that Sander approved, and their list (`tests/screens.py`)",
    "tests/testdata/": "what the tests read: made-up tracks, sticks and sessions, and the lists of facts and planted mistakes (its own `README.md`)",
}
LONG = 170
# brackets that only lead to the record: `(FINDINGS Addendum 82 §3; test player 6c's report)`
POINTER = re.compile(r"\s*\((?:[^()]|\([^()]*\))*?(?:Addend(?:um|a)|DECISIONS|FINDINGS|SAFETY|release A\d|[Tt]est player \d)(?:[^()]|\([^()]*\))*\)")
CODE = re.compile(r"(?<![\w/.*-])([\w/.*-]*(?:\w_\w|\w\.(?:h|c|py|sh|txt|dat|DAT|EXT|pdb)\b|_\*)[\w/.*-]*)")
SENTENCE = re.compile(r"(?<!e\.g)(?<!i\.e)(?<!\bvs)(?<! \d)[.?](?= |$)")


def files_of(folder):
    """the files of a folder of player/, without those of the folders in it"""
    return sorted(f"{folder}/{f}" for f in os.listdir(folder) if os.path.isfile(f"{folder}/{f}") and not f.startswith("."))


def elsewhere():
    """the files of player/ that lie in a folder which this list does not know: a folder told as a whole apart"""
    whole = tuple(p for p in TOLD_HERE if p.endswith("/"))
    them = [os.path.relpath(os.path.join(at, f), ".").replace(os.sep, "/") for at, _folders, files in os.walk(".") for f in files if not f.endswith(".pyc")]
    return sorted(p for p in them if os.path.dirname(p) not in dict(FOLDERS) and not p.startswith(whole) and p != PAGE)


def head_of(path):
    """the comment at the beginning of a file, as one line: the first one that begins with the file's name, or the first"""
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read(20000)
    if path.endswith((".c", ".h")):
        them = [re.sub(r"(?m)^\s*\*(?: |$)", "", m) for m in re.findall(r"/\*(.*?)\*/", text, re.S)]
    elif path.endswith(".py"):
        them = re.findall(r'"""(.*?)"""', text, re.S)[:1]
    else:
        lines = re.sub(r"\A#!.*\n", "", text).split("\n")
        n = next((n for n, line in enumerate(lines) if not line.startswith("#")), len(lines))
        them = ["\n".join(line.lstrip("#") for line in lines[:n])]
    them = [" ".join(comment.split()) for comment in them]
    name = os.path.basename(path)
    return next((c for c in them if c.startswith((name, name.rsplit(".", 1)[0] + " "))), them[0] if them else "")


def says(path):
    """what a file says that it holds, in one line"""
    if path in TOLD_HERE:
        return TOLD_HERE[path]
    text = head_of(path)
    name = os.path.basename(path)
    named = re.match(rf"(?:[\w/]*/)?(?:{re.escape(name)}|{re.escape(name.rsplit('.', 1)[0])})\b", text)
    if named:                                        # (behind the name can stand how it is called: `soak.py OUT [--seed N] — a long session`)
        text = re.sub(r"^.{0,200}? — |^: ", "", text[named.end():], count=1).strip()
    text = POINTER.sub("", text)
    end = SENTENCE.search(text)
    text = text[:end.start() + (end.group() == "?")] if end else text
    if len(text) > LONG:
        cut = max(text.rfind(mark, 40, LONG) for mark in (": ", "; ", ", ", " — "))
        text = text[:cut] if cut > 0 else text[:text.rfind(" ", 0, LONG)]
        while text.count("(") > text.count(")"):     # (never in the middle of brackets)
            text = text[:text.rindex("(")]
        text = text.rstrip(" .:;,")
        text += " …" if text else ""                 # (nothing is left of it: the file says nothing)
    pieces = text.split("`")                         # (what stands in backticks stays as it is)
    pieces[::2] = [CODE.sub(r"`\1`", piece) for piece in pieces[::2]]
    return "`".join(pieces).strip(" .:;,").replace("|", "\\|")


def the_list():
    """(the list as the page should have it, {a file: its line}, the files that say nothing)"""
    out, lines, silent = [BEGIN], {}, []
    for folder, what in FOLDERS:
        out += ["", f"### `{folder}/`: {what}", "", "| file | what it holds |", "|---|---|"]
        for path in files_of(folder) + [p for p in TOLD_HERE if p.endswith("/") and os.path.dirname(p[:-1]) == folder]:
            said = says(path)
            if not said:
                silent.append(path)
            lines[path] = f"| `{path}` | {said} |"
            out.append(lines[path])
    return "\n".join(out + ["", END]), lines, silent


def main(arguments):
    if arguments not in ([], ["--check"]):
        print(__doc__)
        return 64
    with open(PAGE, encoding="utf-8") as f:
        page = f.read()
    if page.count(BEGIN) != 1 or page.count(END) != 1:
        print(f"{PAGE} has no place for the list: a line {BEGIN}, and one {END}")
        return 1
    before, old, behind = page[:page.index(BEGIN)], page[page.index(BEGIN):page.index(END) + len(END)], page[page.index(END) + len(END):]
    new, lines, silent = the_list()
    if not arguments:
        with open(PAGE, "w", encoding="utf-8") as f:
            f.write(before + new + behind)
        print(f"{len(lines)} files are on the page")
        return 0
    there = {m[1]: m[0] for m in re.finditer(r"(?m)^\| `([^`]+)` \|.*$", old)}
    wrong = [("not in player/README.md", sorted([p for p in lines if p not in there] + elsewhere())), ("not in player/README.md as the file says it", [p for p in lines if p in there and there[p] != lines[p]]),
             ("not in the player's folders, but on its page", [p for p in there if p not in lines]), ("not in its own first words what it holds", silent)]
    wrong = [f"{what}: {' '.join(them)}" for what, them in wrong if them]
    if not wrong and old != new:
        wrong = ["the list's headings or its order are not as gen/mkreadme.py writes them"]
    print("\n".join(wrong) or f"PAGE RIGHT: {len(lines)} files, each in its own words")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

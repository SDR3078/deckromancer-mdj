#!/usr/bin/env python3
"""filesize_check.py SRC_DIR [--self-test | --cut SAID] — no `long` for a size or a place in a file (release A64; FINDINGS Addendum 102 §2).

On the unit a long has 32 bits. A length near 2^32 out of a damaged file, kept in one, was a small number or a negative one, and a walk over
the file's parts never ended (Addendum 99 §5.1). So the player's readers count in 64 bits, unsigned, and this looks at their text:
  - in the files that read or write what a stick or the other player holds (READERS): no plain long, in no form but `long long`;
  - in every file of the player: no fseek and no ftell, whose place is a long (fseeko and ftello take an off_t, 64 bits in musl).
Comments and strings are left out. --self-test: the same look at planted lines, each of which must be found. --cut: SAID is what the compiler
said of the player with -Wshorten-64-to-32, and no line of it may be of a reader: there a 64-bit size would be cut to 32 bits.
Exit 0, or 1 with each line that breaks the rule, or 2 on a usage error."""
import os
import re
import sys

READERS = ("mdj_parts.h", "mdj_fopen.h", "mdj_src.h", "mdj_src_pcm.h", "mdj_src_flac.h", "mdj_src_open.h", "mdj_mp3.h", "mdj_anlz.h", "mdj_anlz_write.h",
           "mdj_cues.h", "mdj_wave.h", "mdj_library.h", "mdj_library_read.h", "mdj_library_browse.h", "mdj_jpeg.h", "mdj_art.h", "mdj_mysetting.h",
           "mdj_link.h", "mdj_net.h", "mdj_diag.h", "app_load.h", "app_save.h", "app_loadjob.h", "app_loader.h", "app_walk.h", "app_link.h", "app_stick.h")
NOT_OURS = ("dr_flac.h",)                      # (no fseek in it as it is built: DR_FLAC_NO_STDIO)


def code(text):
    """the text without its comments and strings, each line where it was"""
    blank = lambda m: re.sub(r"[^\n]", " ", m.group(0))
    text = re.sub(r'"(?:\\.|[^"\\\n])*"|/\*.*?\*/|//[^\n]*', blank, text, flags=re.S)
    return text


def look(name, text):
    """the lines of one file that break the rule"""
    found = []
    for i, line in enumerate(code(text).split("\n"), 1):
        if re.search(r"\b(fseek|ftell)\s*\(", line):
            found.append((i, "fseek or ftell"))
        if name in READERS and re.search(r"\blong\b", re.sub(r"\blong\s+long\b", "", line)):
            found.append((i, "a plain long"))
    return found


def is_cut(line):
    """one of the compiler's lines: is a size cut in a reader? (the file's path there is how it was included: "src/dj/../common/mdj_parts.h")"""
    file = re.match(r"src/(?:[\w.]+/)*(\w+\.h):\d+:", line)
    return bool(file) and file.group(1) in READERS and "shorten-64-to-32" in line


def self_test():
    planted = [("mdj_src.h", "  long off=12;", 1), ("mdj_src.h", "  off+=8+(long)cl;", 1), ("mdj_link.h", "unsigned long n;", 1),
               ("mdj_ui.h", "  fseek(f,0,SEEK_END);", 1), ("mdj_mp3.h", "  n=ftell(f);", 1),
               ("mdj_src.h", "  long long n=0; /* a long */ x(\"long\");", 0), ("mdj_audio.h", "  long q=-1;", 0), ("mdj_mp3.h", "  fseeko(f,0,SEEK_END); n=ftello(f);", 0),
               ("mdj_src.h", "/* a comment\n   with a long in it */", 0)]
    bad = [p for p in planted if len(look(p[0], p[1])) != p[2]]
    for name, line, want in bad:
        print("self-test: %s: %r: %d found, %d expected" % (name, line, len(look(name, line)), want))
    warned = ":12:3: warning: implicit conversion loses integer precision: 'uint64_t' to 'uint32_t' [-Wshorten-64-to-32]"
    said = [("src/dj/mdj_src.h" + warned, 1), ("src/dj/../common/mdj_parts.h" + warned, 1), ("src/dj/app_load.h" + warned, 1), ("src/dj/mdj_deck.h" + warned, 0),
            ("src/dj/mdj_src.h:12:3: warning: unused variable 'n' [-Wunused-variable]", 0), ("In file included from src/dj/mdj_src.h:12:", 0)]
    bad += [s for s in said if is_cut(s[0]) != bool(s[1])]
    for line, want in [s for s in said if s in bad]:
        print("self-test: %r: %s" % (line, "not found" if want else "found"))
    planted += said
    print("self-test: %d planted lines, %d wrong" % (len(planted), len(bad)))
    return 1 if bad else 0


def main(argv):
    if len(argv) == 3 and argv[2] == "--self-test":
        return self_test()
    if len(argv) == 4 and argv[2] == "--cut":
        with open(argv[3], encoding="utf-8", errors="replace") as f:
            cut = [line.strip() for line in f if is_cut(line)]
        print("\n".join(cut) or "no size is cut in a reader")
        return 1 if cut else 0
    if len(argv) != 2:
        print(__doc__.split("\n")[0], file=sys.stderr)
        return 2
    files = sorted(os.path.join(at, f) for at, _folders, names in os.walk(argv[1]) for f in names if f.endswith((".c", ".h")) and os.path.basename(at) != "mp3")
    names = [os.path.basename(p) for p in files]
    missing = [n for n in READERS if n not in names]
    if missing:
        print("not there: %s" % ", ".join(missing), file=sys.stderr)
        return 1
    broken = 0
    for path, name in zip(files, names):
        if name in NOT_OURS:
            continue
        with open(path, encoding="utf-8") as f:
            for line, what in look(name, f.read()):
                print("%s:%d: %s" % (path, line, what))
                broken += 1
    print("%d files, %d of them readers: %s" % (len(files), len(READERS), "%d line(s) break the rule" % broken if broken else "no long for a size or a place in a file"))
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

#!/usr/bin/env python3
"""principles_check.py — the principles of AGENTS.md that a count over the player's source can hold (DECISIONS W66). Run in player/.

  principles_check.py              each rule's words, counted in the code of src/ (comments and strings left out), against the
                                   number that the rule has for each file: more is a failure, and fewer too, until the number
                                   here is brought down
  principles_check.py --selftest   plants one more of each; each must be found by its own rule
  principles_check.py --limits     prints the counts as they are now, to bring the numbers down by

A number may only fall. It is raised for one reason: the new use is right, and the line says why. The last line has each rule's
sum, which verify.sh pins, so that a raised number shows there. This reads the source as text, the last resort: no test and no
warning sees these, because the code they stand in works until the day it does not (a size of 2 GB, a clock that jumps, a word
that two threads tear). FINDINGS Addendum 101."""
import collections, os, re, sys

NOT_CODE = re.compile(r"/\*.*?\*/|//[^\n]*|\"(?:[^\"\\\n]|\\.)*\"|'(?:[^'\\\n]|\\.)*'", re.S)
# (what holds, what its words are called in the last line, the words counted, the number in each file; in every other file: none)
RULES = [
    ("a size or a place that comes from a file or the network is never a `long`, signed or not, which has 32 bits on the unit", "long",
     r"(?<!\blong )\blong\b(?! long\b)",
     {"common/mdj_keymap.h": 5, "dj/mdj_jogrec.h": 5, "dj/mdj_framerec.h": 4,
      "mdj_player.c": 3, "dj/app_report.h": 2, "dj/mdj_reader.h": 2,
      "dj/mdj_plnet.h": 1, "dj/app_input.h": 1,
      "common/mdj_audio.h": 14, "dj/app_audio.h": 2, "common/mdj_lights.h": 7,     # (these three: frames in the sound driver's queue, an ioctl's words)
      "dr_flac.h": 2}),                                           # (the borrowed decoder, in code for another compiler)
    ("time is read in one place, mdj_now_us (mdj_now.h)", "clock",
     r"\b(?:clock_gettime|gettimeofday)\b|\b(?:time|times|clock|ftime)\s*\(",
     {"common/mdj_now.h": 1, "dj/mdj_plnet.h": 1}),               # (mdj_plnet.h: the kernel's receive stamps are of the other clock)
    ("a word that threads share is read and written with MDJ_LOAD and MDJ_STORE (mdj_thread.h)", "atomic",
     r"\b__(?:atomic|sync)_\w+\s*\(",
     {"common/mdj_thread.h": 2,                                   # (the two themselves; the others exchange a word, or order one by another)
      "common/mdj_aulog.h": 6, "dj/mdj_plnet.h": 4, "dj/app_audio.h": 2, "dj/app_input.h": 2, "common/mdj_outclock.h": 2,
      "dj/app_report.h": 1, "dj/mdj_pcm.h": 1, "mdj_player.c": 1}),
]

def counted(words, texts):
    """how often the words stand in the code of each file"""
    out = collections.Counter()
    for f, text in texts.items():
        n = len(re.findall(words, NOT_CODE.sub(" ", text)))
        if n: out[f] = n
    return out

def source():
    """{a file of src/ by its path from there: its text}, but for the borrowed MP3 decoder"""
    texts = {}
    for at, _folders, files in sorted(os.walk("src")):
        for f in sorted(files):
            path = os.path.relpath(os.path.join(at, f), "src")
            if not f.endswith((".c", ".h")) or path.startswith("mp3" + os.sep): continue
            with open(os.path.join("src", path), encoding="utf-8") as h: texts[path] = h.read()
    return texts

def judge(texts):
    """what is not as the rules' numbers say"""
    wrong = []
    for what, _name, words, numbers in RULES:
        found = counted(words, texts)
        for f in sorted(set(found) | set(numbers)):
            n, number = found[f], numbers.get(f, 0)
            if n > number: wrong.append(f"src/{f}: {n}, and {number} may stand there: {what}")
            if n < number: wrong.append(f"src/{f}: {n}, and this list still allows {number}: bring it down to {n} ({what})")
    return wrong

def sizes(): return ", ".join(f"{sum(numbers.values())} {name}" for _what, name, _words, numbers in RULES)

# (the file, what is planted there, the name of the rule that must find it)
PLANTS = [("dj/mdj_anlz.h", "static long planted(const char*p);", "long"), ("common/mdj_new.h", "static int planted(FILE*f){ long n=ftell(f); return n>0; }", "long"),
          ("dj/mdj_anlz.h", "static unsigned long planted(const struct stat*st){ return st->st_size; }", "long"),
          ("dj/app_syncstep.h", "static int64_t planted(void){ struct timespec t; clock_gettime(CLOCK_REALTIME,&t); return t.tv_sec; }", "clock"),
          ("dj/app_sync.h", "static int64_t planted(void){ return time(0); }", "clock"),
          ("dj/mdj_deck_render.h", "static int planted(int*w){ return __atomic_load_n(w,__ATOMIC_ACQUIRE); }", "atomic")]

def selftest():
    bad = 0
    meant = {name: what for what, name, _words, _numbers in RULES}
    for f, code, name in PLANTS:
        texts = source()
        texts[f] = texts.get(f, "") + "\n" + code + "\n"
        found = [w for w in judge(texts) if w.startswith(f"src/{f}:") and meant[name] in w]
        print(f"  {'ok  ' if found else 'FAIL'}  {code[:60]} ... in {f}: {found[0] if found else 'not found by its rule'}")
        bad += not found
    # one of each taken away: a number that stands too high is found as well
    for what, name, words, _numbers in RULES:
        texts = source()
        f = max(counted(words, texts), key=counted(words, texts).get)
        texts[f] = re.sub(words, "gone (", texts[f])
        found = [w for w in judge(texts) if "bring it down" in w and what in w]
        print(f"  {'ok  ' if found else 'FAIL'}  fewer {name} in {f}: {found[0][:90] if found else 'not found by its rule'}")
        bad += not found
    good = not judge({f: "/* " + t.replace("*/", "") + " long long long time( */\n" + t for f, t in source().items()})
    print(f"  {'ok  ' if good else 'FAIL'}  the same words in comments count for nothing")
    bad += not good
    cases = len(PLANTS) + len(RULES) + 1
    print(f"PRINCIPLES SELFTEST {'FAILED' if bad else 'PASSED'}: {cases - bad} of {cases}")
    return 1 if bad else 0

def show_limits():
    for what, _name, words, _numbers in RULES:
        found = sorted(counted(words, source()).items(), key=lambda x: (-x[1], x[0]))
        print(f"{what}\n    {{" + ", ".join(f'"{f}": {n}' for f, n in found) + "}")
    return 0

def main(arguments):
    if arguments == ["--selftest"]: return selftest()
    if arguments == ["--limits"]: return show_limits()
    if arguments:
        print(__doc__)
        return 64
    wrong = judge(source())
    print("\n".join("  FAIL  " + w for w in wrong))
    print(f"PRINCIPLES {'BROKEN' if wrong else 'HOLD'}: {sizes()}")
    return 1 if wrong else 0

if __name__ == "__main__": sys.exit(main(sys.argv[1:]))

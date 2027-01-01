#!/usr/bin/env python3
"""clang_check.py — rules about the player's source that the compiler holds: clang (zig's) judges every path through it, run by a
test or not. Nothing is built.

  clang_check.py RULE WORK           RULE is one of
      deck_lock      the deck's pointer is read, written and handed on, and the deck behind it touched, only with the deck lock
                     held; a function that needs the lock is called with it, one that takes it without it; no way out of a
                     function leaves it held (-Wthread-safety, the marks of src/common/mdj_marks.h)
      audio_thread   the audio thread and all it calls allocate nothing, print nothing and ask the system only for what
                     tests/marks_calls.h lists; the render takes no lock either (-Wfunction-effects, the same marks; SAFETY D5)
      warnings       the plain warnings, those for a 64-bit value cut short among them
  clang_check.py --selftest WORK     plants mistakes in a copy of the source; each must be found, and in the words of the rule it
                                     breaks: at least one for each flag below, so none can be taken off without a failure

Run in player/. What a rule finds is compared with ACCEPTED: each entry has its reason and its count, and one that is not found
any more is a failure too, so the list stays short and true. The last line has the lists' sizes, which verify.sh pins: a list
that grew fails there. Each judged file holds one mistake of its own (CANARY), which must be found: so a compiler that did not
judge at all cannot pass.

And nothing gets out of a rule unseen. The player is read as the preprocessor hands it on, with the marks as they are judged and
without them as the unit's program is built: both must hold the same code; every function that some word takes out of the deck
lock's rule must stand on a list, however that word is written; and no pragma may switch a warning off.

What it does not see: a copy of the deck's pointer that is made under the lock and used after it was let go (tests/source_words.py
has that, the check source.deck_past_lock); a deck reached by reckoning with addresses; a call through a pointer that is not marked; the reader's own lock (src/dj/mdj_reader.h tries it); and
whether a mark is true: a function marked MDJ_NEEDS_DECK_LOCK is judged as if its caller held the lock, and so is each caller.
FINDINGS Addendum 101."""
import os, re, shutil, subprocess, sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import csrc

ZIG = [sys.executable, "-m", "ziglang", "cc", "-target", "arm-linux-musleabi", "-mcpu=arm926ej_s", "-Os", "-std=gnu11", "-fwrapv",
       "-DHAVE_CONFIG_H", "-ferror-limit=0"]
FLAGS = {
    "deck_lock": ["-DMDJ_MARKS", "-Wthread-safety", "-Wthread-safety-pointer"],
    # (clang holds its own opinion of a vsnprintf it knows as a builtin; the list has what musl's does)
    "audio_thread": ["-DMDJ_MARKS", "-D_GNU_SOURCE", "-fno-builtin-vsnprintf", "-Wfunction-effects", "-include", "tests/marks_calls.h"],
    # (-Wimplicit-int-conversion holds -Wshorten-64-to-32 too: a 64-bit value cut to 32)
    "warnings": ["-Wall", "-Wextra", "-Wshadow", "-Wimplicit-int-conversion", "-Wconditional-uninitialized", "-Wcomma", "-Wassign-enum",
                 "-Wformat-type-confusion", "-Wvla", "-Wstrict-prototypes", "-Wmissing-prototypes", "-Wfloat-equal", "-Wdouble-promotion", "-Wpointer-arith", "-Wundef"],
}
# clang asks these of the main file alone, and the player is made of included ones: so it is judged once more in one piece
IN_ONE_PIECE = {"warnings": ["-Wunreachable-code"]}
CANARY = {
    "deck_lock": "static void canary(app_t *a) { a->dk.deck->cue = 0; }",
    "audio_thread": "MDJ_REAL_TIME static void canary(void) { free(malloc(1)); }",
    "warnings": "static int canary(int64_t n) { int cut = n; return cut; n++; }",
}
# (the file, words of the finding, how often, why it is right)
ACCEPTED = {
    "deck_lock": [],
    "audio_thread": [
        ("src/dj/app_audio.h", "'vfprintf'", 1, "app_au_say prints only for another thread; on the audio thread the line goes into the ring"),
        ("src/mdj_player.c", "'app_mx_unlock_say'", 1, "app_mx_unlock prints the lines said under the lock, and the audio thread says none there"),
        ("src/common/mdj_lights.h", "'mdj_out_t::ioctl_fn'", 1, "a test's stand-in for ioctl; on the unit the pointer is 0"),
        ("src/common/mdj_audio.h", "'write_fn'", 1, "mdj_alsa_settle is given mdj_alsa_write_frames, which is marked itself"),
        ("src/common/mdj_audio.h", "'at_hp'", 1, "mdj_alsa_settle is given audio_hp_on, which is marked itself"),
        ("src/dj/mdj_engine.h", "static local variables", 1, "a table of constants: nothing is set up as the function runs"),
    ],
    "warnings": [
        ("src/dr_flac.h", "loses integer precision: 'int' to 'drflac_uint16'", 3, "the borrowed FLAC decoder: a CRC and a block size, both within 16 bits"),
        ("src/dj/mdj_sync.h", "loses integer precision: 'int' to 'uint8_t'", 2, "0 or 1"),
        ("src/dj/mdj_plnet.h", "comparison of integers", 1, "a signed and an unsigned one in the C library's CMSG_NXTHDR"),
        ("src/common/mdj_audio.h", "code will never be executed", 1, "the C library's isdigit is a macro that holds a call of itself behind a `0 ?`"),
    ],
}
# the functions whose own bodies the deck lock's rule does not judge, because their mark says so, and why each may
NOT_JUDGED = {
    "app_mx_lock": "takes the lock, and keeps who holds it",
    "app_mx_trylock": "tries it, and keeps who holds it",
    "app_mx_unlock": "lets it go",
    "app_has_deck": "the main loop's question whether there is a deck; tests/reach_check.py holds that nobody else asks it",
}
FINDING = re.compile(r"^(\S+?):(\d+):(\d+): (?:warning|error|fatal error): (.*)$")
BECAUSE = re.compile(r": note: .* because it calls non-'\w+' function '([^']+)'")

# how a word of the compiler takes a function out of the deck lock's rule, or lets it say itself that it takes, gives or has the lock
OUT = re.compile(r"\b_*(?:no_thread_safety_analysis|assert_(?:shared_)?capability|(?:try_)?acquire_(?:shared_)?capability"
                 r"|release_(?:shared_|generic_)?capability|assert_(?:exclusive|shared)_lock|(?:exclusive|shared)_(?:try)?lock_function"
                 r"|unlock_function|lock_returned|scoped_lockable)_*\b")
EFFECTS = re.compile(r"\b_*(?:nonblocking|nonallocating)_*\b")
# what the marks put into the text, which is nothing in the unit's program (in a line without its blanks)
OURS = re.compile(r"__attribute__\(\((?:(?:requires_capability|locks_excluded|guarded_by|pt_guarded_by|acquire_capability|try_acquire_capability"
                  r"|release_capability|no_thread_safety_analysis|nonallocating|nonblocking|capability)(?:\([^()]*\))?,?)+\)\)")
ATTRIBUTE = re.compile(r"__attribute__\s*\(\s*\((?:[^()]|\((?:[^()]|\([^()]*\))*\))*\)\s*\)")
DECLARES = re.compile(r"(?:static[\w*]+\([\w*,().\[\]]*\);)+")           # (functions named and not written, without their blanks)
FROM = re.compile(r'# (\d+) "([^"\n]*)"(.*)$')
# the borrowed FLAC decoder switches two warnings off for itself, none of the flags above
PRAGMAS = {("src/dr_flac.h", "#pragma GCC diagnostic " + x) for x in ("push", "pop", 'ignored "-Wlong-long"', 'ignored "-Wc++11-long-long"')}

def clang(arguments):
    return subprocess.run(ZIG + arguments, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace").stdout

def places(said, folder):
    """(file, line, finding) for each place that clang names, once; the file's name from folder on"""
    out, last = {}, None
    for line in said.split("\n"):
        m = FINDING.match(line)
        because = BECAUSE.search(line)
        if because and last in out: out[last][3].append(because.group(1))
        # (zig looks for an object that -fsyntax-only does not make: that is no finding)
        if m and "failed to rename" not in line:
            last = None if m.groups() in out else m.groups()
            out.setdefault(m.groups(), (os.path.relpath(m.group(1), folder), int(m.group(2)), m.group(4), []))
    return [(file, line, text + (f" -> {' -> '.join(way)}" if way else "")) for file, line, text, way in out.values()]

def one_piece(path):
    """the preprocessed player as one file: its line marks say where a line came from, and no more that it was included"""
    if not os.path.exists(path): return False
    with open(path, encoding="utf-8", errors="replace") as f: text = f.read()
    with open(path, "w", encoding="utf-8") as f: f.write(re.sub(r'(?m)^# (\d+) ("[^"\n]*").*$', r"#line \1 \2", text))
    return True

def judged(rule, work, folder="."):
    """what clang says of the player in folder under a rule: (its findings, those of the file's own mistake, clang's words)"""
    folder = os.path.abspath(folder)
    source, piece = os.path.join(work, "judged.c"), os.path.join(work, "judged_in_one_piece.c")
    with open(source, "w") as f: f.write('#include "%s/src/mdj_player.c"\n%s\n' % (folder, CANARY[rule]))
    paths = ["-I" + os.path.join(folder, "src"), "-I" + os.path.join(folder, "src", "mp3")]
    flags = [os.path.abspath(x) if x.startswith("tests/") else x for x in FLAGS[rule]]
    if os.path.exists(piece): os.remove(piece)
    says = [clang(["-fsyntax-only"] + paths + flags + [source])]
    if rule in IN_ONE_PIECE:
        said = clang(["-E", "-o", piece] + paths + [source])
        says.append(clang(["-fsyntax-only", "-Wno-everything"] + IN_ONE_PIECE[rule] + [piece]) if one_piece(piece) else said)
    found, canaries = [], []
    for said in says:
        here = places(said, folder)
        own = [x for x in here if x[0].endswith("judged.c")]
        found += [x for x in here if x not in own and x not in found]
        canaries.append(own)
    # (each time it was asked, clang must have found the file's own mistake)
    return found, canaries if all(canaries) else [], "\n".join(says)

def compared(rule, found):
    """the findings that are not accepted, and the accepted ones that are not there as often as the list says"""
    left = list(found)
    wrong = []
    for file, words, times, _why in ACCEPTED[rule]:
        hits = [x for x in left if x[0] == file and words in x[2]]
        if len(hits) != times: wrong.append(f"{file}: \"{words}\" is accepted {times} time(s) and found {len(hits)}: read them, then set the list right")
        left = [x for x in left if x not in hits]
    return [f"{file}:{line}: {text}" for file, line, text in left] + wrong

# --- what gets out of a rule ------------------------------------------------------------------------------------------

def view(work, folder, marks):
    """the player as the preprocessor hands it on: ([(file, line, text)], the player's files that are taken for the system's)"""
    folder, path = os.path.abspath(folder), os.path.join(work, "view.txt")
    if os.path.exists(path): os.remove(path)
    said = clang(["-E", "-o", path, "-I" + os.path.join(folder, "src"), "-I" + os.path.join(folder, "src", "mp3")]
                 + ["-DMDJ_MARKS"] * marks + [os.path.join(folder, "src", "mdj_player.c")])
    if not os.path.exists(path): raise SystemExit("  FAIL  the player does not go through the preprocessor\n" + said[-1500:])
    lines, system, file, n = [], set(), "", 0
    with open(path, encoding="utf-8", errors="replace") as f:
        for text in f:
            m = FROM.match(text)
            if m:
                file, n = os.path.relpath(m.group(2), folder), int(m.group(1))
                if "3" in m.group(3).split() and file.startswith("src/"): system.add(file)
                continue
            if text.strip(): lines.append((file, n, text.strip()))
            n += 1
    return lines, system

def hidden(judged_view, unit):
    """where the two views differ in more than the marks' own words: code that only the unit's program has, or only these rules"""
    def by_line(lines):
        out = {}
        for file, n, text in lines: out[file, n] = out.get((file, n), "") + OURS.sub("", re.sub(r"\s+", "", text))
        return {place: text for place, text in out.items() if text}
    here, there = by_line(judged_view), by_line(unit)
    alone, last = [], None                           # what only these rules see: lines that follow each other are one text, for a declaration can take several
    for (file, n), text in here.items():
        if (file, n) in there or file == "src/common/mdj_marks.h": continue
        if last == (file, n - 1): alone[-1][2] += text
        else: alone.append([file, n, text])
        last = (file, n)
    return [f"{file}:{n}: the unit's program has this, and these rules do not see it: {text[:80]}" for (file, n), text in there.items() if here.get((file, n)) != text] + \
           [f"{file}:{n}: only these rules see this, the unit's program has it not: {text[:80]}" for file, n, text in alone if not DECLARES.fullmatch(text)]

def switched_off(lines, system):
    """a pragma that can switch a warning off for a part of the source, and a file whose warnings the compiler keeps to itself"""
    return [f"{file}:{n}: {text}: no pragma may switch a warning of these rules off" for file, n, text in lines
            if text.startswith("#pragma") and file.startswith("src/") and (file, " ".join(text.split())) not in PRAGMAS] + \
           [f"{file} is taken for one of the system's files, whose warnings nobody sees" for file in sorted(system)]

def functions_with(word, lines):
    """the functions in whose head or declaration such a word stands, by a mark or without one"""
    text, names = "\n".join(text for _file, _n, text in lines if not text.startswith("#")), set()
    for m in word.finditer(text):
        begin, end = (max(text.rfind(c, 0, m.start()) for c in ";{}") + 1, min(i for i in (text.find(c, m.end()) for c in ";{") if i >= 0))
        name = re.search(r"(\w+)\s*\(", ATTRIBUTE.sub(" ", text[begin:end]))
        names.add(name.group(1) if name else " ".join(text[begin:end].split())[:80])
    return names, text

def taken_out(lines):
    """the functions that are out of the deck lock's rule, or speak for the lock themselves, against the list"""
    named = functions_with(OUT, lines)[0]
    return [f"{n} is not judged, and not on the list of those that need not be" for n in sorted(named - set(NOT_JUDGED))] + \
           [f"{n} is on the list of what is not judged, and no mark says so" for n in sorted(set(NOT_JUDGED) - named)]

def from_outside(lines):
    """the functions marked for the audio thread that the player does not write: what it may call of others stands in tests/marks_calls.h"""
    named, text = functions_with(EFFECTS, lines)
    return [f"{n} is marked for the audio thread, and the player does not write it: tests/marks_calls.h has what it may call of others"
            for n in sorted(named) if not re.search(r"\b%s\([^;{}]*\)\s*\{" % re.escape(n), text)]

def left_out(rule, work, folder):
    """what the unit's program has and this rule would not judge"""
    (marked, system), (unit, _) = view(work, folder, True), view(work, folder, False)
    return switched_off(marked, system) + hidden(marked, unit) + (taken_out(marked) if rule == "deck_lock" else from_outside(marked) if rule == "audio_thread" else [])

# --- a rule's verdict --------------------------------------------------------------------------------------------------

def wrong_of(rule, work, folder="."):
    """(what is wrong under this rule, how many findings there are)"""
    found, canaries, said = judged(rule, work, folder)
    wrong = compared(rule, found) + left_out(rule, work, folder)
    if not canaries: wrong.append("the mistake planted in the judged file was not found: the compiler did not judge the source\n" + said[-2000:])
    return wrong, len(found)

def sizes(rule):
    """how long the lists of a rule are, in the words that verify.sh pins"""
    accepted = f"{sum(times for _f, _w, times, _y in ACCEPTED[rule])} finding(s) accepted"
    if rule == "deck_lock": return f"{accepted}, {len(NOT_JUDGED)} functions not judged"
    if rule == "audio_thread":
        with open("tests/marks_calls.h") as f: return f"{accepted}, {len(re.findall(r'MAY_CALL;', f.read()))} calls allowed"
    return accepted

def judge(rule, work):
    wrong, n = wrong_of(rule, work)
    print("\n".join("  FAIL  " + w for w in wrong))
    print(f"CLANG {rule} {'WRONG' if wrong else 'RIGHT'}: " + (f"{n} finding(s), " if wrong else "") + sizes(rule))
    return 1 if wrong else 0

# --- the selftest -----------------------------------------------------------------------------------------------------

# each a change of the player's source (csrc.Source): in the words of the program, so that a new layout is nothing to them
def behind(file, code):
    return lambda source: source.put(file, source.texts[file] + "\n" + code + "\n")

def first_in_body(function, code):
    return lambda source: csrc.put_first(source, function, code)

def instead(function, old, *new):
    """in this function, or outside every one (""), these statements in the place of that one"""
    return lambda source: csrc.make(source, [csrc.Change(function, [csrc.same_words(old)], [csrc.same_words(x) for x in new])])

def without(function, *taken):
    """in the function's body, each of these statements taken away where it stands first"""
    def change(source):
        for statement in taken:
            file, at = source.places(function, [csrc.same_words(statement)])[0]
            s, text = source.of(file)[at], source.texts[file]
            source.put(file, text[:s.start] + text[s.end:])
    return change

def both(first, second):
    def change(source):
        first(source)
        second(source)
    return change

# a function that touches the deck without the lock, as a mark or a word before or behind its head may excuse it
def excused(before="", behind_it=""): return behind("dj/app_stick.h", f"{before}static void planted(app_t*a){behind_it}{{ a->dk.deck->cue=0; }}")
LOCK, UNLOCK = "pthread_mutex_lock(&a->dk.mx);", "pthread_mutex_unlock(&a->dk.mx);"
NEEDS, EXCUSE = "requires holding mutex 'mdj_deck_lock'", "__attribute__((no_thread_safety_analysis))"
UNJUDGED = "planted is not judged, and not on the list"
RENDER, THREAD = "function with 'nonblocking' attribute must not call", "function with 'nonallocating' attribute must not call"
# (the rule, what is planted, words that one finding must hold, all of them, the change)
PLANTS = [
    ("deck_lock", "a new function without a mark reads the deck", ["reading the value pointed to by 'deck' " + NEEDS],
     behind("dj/app_stick.h", "static int planted(app_t*a){ return a->dk.deck->cue_gen!=0; }")),
    ("deck_lock", "the deck handed on to a function of its own", ["passing pointer 'deck' " + NEEDS, "[-Wthread-safety-pointer]"],
     behind("dj/app_stick.h", "static void planted(app_t*a){ mdj_play_pause(a->dk.deck); }")),
    ("deck_lock", "the deck kept in a name and changed", ["reading variable 'deck' " + NEEDS],
     behind("dj/app_stick.h", "static void planted(app_t*a){ mdj_deck_t*d=a->dk.deck; if(d) d->cue=0; }")),
    ("deck_lock", "the deck taken away", ["writing variable 'deck' " + NEEDS],
     behind("dj/app_stick.h", "static void planted(app_t*a){ a->dk.deck=0; }")),
    ("deck_lock", "a function that needs the lock is called without it", ["calling function 'app_led_state' " + NEEDS],
     behind("dj/app_stick.h", "static void planted(app_t*a){ app_led_state(a); }")),
    ("deck_lock", "a way out with the lock held", ["is not held on every path through here"],
     behind("dj/app_stick.h", "static void planted(app_t*a){ %s if(!a->dk.deck) return; %s }" % (LOCK, UNLOCK))),
    ("deck_lock", "a function that takes the lock is called with it held", ["cannot call function 'app_unload' while mutex 'mdj_deck_lock' is held"],
     behind("dj/app_stick.h", "static void planted(app_t*a){ %s app_unload(a); %s }" % (LOCK, UNLOCK))),
    ("deck_lock", "the LEDs' state worked out without the lock, which is neither taken nor let go", ["calling function 'app_led_state' " + NEEDS],
     without("app_leds", LOCK, UNLOCK)),
    ("deck_lock", "the audio thread's render without the lock, neither taken nor let go", ["src/dj/app_auperiod.h", "calling function 'app_au_deck_frames' " + NEEDS],
     without("app_au_render", LOCK, UNLOCK)),
    ("deck_lock", "a function that a mark takes out of the rule", [UNJUDGED], excused("MDJ_ONE_THREAD\n")),
    ("deck_lock", "the same mark in the middle of a line", [UNJUDGED], behind("dj/app_stick.h", "static MDJ_MAIN_LOOP_ASKS void planted(app_t*a){ a->dk.deck->cue=0; }")),
    ("deck_lock", "the same mark on a declaration alone", [UNJUDGED], excused("static void planted(app_t*a) MDJ_ONE_THREAD;\n")),
    ("deck_lock", "the same mark by another name", [UNJUDGED], excused("#define PLANTED MDJ_ONE_THREAD\nPLANTED ")),
    ("deck_lock", "the compiler's word without a mark, in its other spelling", [UNJUDGED], excused("__attribute__((__no_thread_safety_analysis__)) ")),
    ("deck_lock", "one more mark in mdj_marks.h", [UNJUDGED],
     both(instead("", "#define MDJ_ONE_THREAD " + EXCUSE, "#define MDJ_PLANTED " + EXCUSE, "#define MDJ_ONE_THREAD " + EXCUSE), excused("MDJ_PLANTED\n"))),
    ("deck_lock", "a function that says it has the lock", ["planted_says is not judged, and not on the list"],
     behind("dj/app_stick.h", "static void planted_says(void) __attribute__((assert_capability(mdj_deck_lock)));\nstatic void planted_says(void){}\nstatic void planted(app_t*a){ planted_says(); a->dk.deck->cue=0; }")),
    ("deck_lock", "code that is left out where the marks are on", ["the unit's program has this, and these rules do not see it: staticvoidplanted("],
     behind("dj/app_stick.h", "#ifndef MDJ_MARKS\nstatic void planted(app_t*a){ a->dk.deck->cue=0; }\n#endif")),
    ("deck_lock", "code that is there only where the marks are on, behind a declaration, over two lines", ["only these rules see this, the unit's program has it not: staticvoidplanted("],
     behind("dj/app_stick.h", "#ifdef MDJ_MARKS\nstatic void planted(app_t*a);\nstatic void planted(app_t*a){\n  (void)a; }\n#endif")),
    ("deck_lock", "a pragma that switches the warning off for a few lines", ['#pragma clang diagnostic ignored "-Wthread-safety"'],
     behind("dj/app_stick.h", '#pragma clang diagnostic push\n#pragma clang diagnostic ignored "-Wthread-safety"\nstatic void planted(app_t*a){ a->dk.deck->cue=0; }\n#pragma clang diagnostic pop')),
    ("deck_lock", "a file that calls itself the system's", ["src/dj/app_stick.h is taken for one of the system's files"], excused("#pragma GCC system_header\n")),
    ("audio_thread", "a malloc in a function that the render calls", [RENDER, "-> mdj_stut_loop -> free"],
     first_in_body("mdj_stut_loop", "free(malloc(4));")),
    ("audio_thread", "a print in a function that the render calls", [RENDER, "-> mdj_stut_loop -> fputs"],
     first_in_body("mdj_stut_loop", 'fputs("planted",stderr);')),
    ("audio_thread", "a lock in a function that the render calls", [RENDER, "-> mdj_stut_loop -> pthread_mutex_lock"],
     first_in_body("mdj_stut_loop", "extern pthread_mutex_t planted; (pthread_mutex_lock)(&planted);")),
    ("audio_thread", "a system call that is not on the list, on the thread itself", [THREAD, "function 'sched_yield'"],
     first_in_body("audio_thread", "sched_yield();")),
    ("audio_thread", "a malloc that is left out where the marks are on", ["the unit's program has this, and these rules do not see it: free(malloc(4));"],
     first_in_body("audio_thread", "\n#ifndef MDJ_MARKS\nfree(malloc(4));\n#endif\n")),
    ("audio_thread", "a function of the C library that calls itself fit for it", ["system is marked for the audio thread, and the player does not write it"],
     behind("dj/app_stick.h", "MDJ_REAL_TIME int system(const char*);")),
]
# one mistake for each flag of the warnings, all planted at once: (the flag that must find it, or the one it stands for, the mistake)
WARNED = [
    ("-Wunused-variable", "static int planted_1(int n){ int unused; return n; }"),                   # (-Wall)
    ("-Wsign-compare", "static int planted_2(int a,unsigned b){ return a<b; }"),                       # (-Wextra)
    ("-Wshadow", "static int planted_3(int n){ if(n){ int n=2; return n; } return n; }"),
    ("-Wshorten-64-to-32", "static uint32_t planted_4(const struct stat*st){ int64_t n=st->st_size; return n; }"),
    ("-Wimplicit-int-conversion", "static uint8_t planted_5(int n){ return n; }"),
    ("-Wconditional-uninitialized", "static int planted_6(int n){ int x; if(n) x=1; if(n>2) return x; return 0; }"),
    ("-Wcomma", "static int planted_7(int n){ return n=1,n+1; }"),
    ("-Wassign-enum", "enum planted_e { PLANTED_A }; static enum planted_e planted_8(void){ enum planted_e e=7; return e; }"),
    ("-Wformat-type-confusion", 'static void planted_9(_Bool b){ printf("%hd",b); }'),
    ("-Wvla", "static int planted_10(int n){ int a[n]; a[0]=n; return a[0]; }"),
    ("-Wstrict-prototypes", "static int planted_11(){ return 1; }"),
    ("-Wmissing-prototypes", "int planted_12(void){ return 1; }"),
    ("-Wfloat-equal", "static int planted_13(double x,double y){ return x==y; }"),
    ("-Wdouble-promotion", "static double planted_14(float x){ return x; }"),
    ("-Wgnu-pointer-arith", "static void* planted_15(void*p){ return p+1; }"),                      # (-Wpointer-arith)
    ("-Wunreachable-code", "static int planted_16(int n){ return n; n++; }"),
    ("-Wundef", "#if PLANTED_17\n#endif"),
]

def planted(work, change):
    """a copy of the source with the change made, or None when it could not be planted"""
    folder = os.path.join(work, "planted")
    shutil.rmtree(folder, ignore_errors=True)
    shutil.copytree("src", os.path.join(folder, "src"))
    source = csrc.Source(os.path.join(folder, "src"))
    try:
        change(source)
        source.save()
    except (csrc.Unreadable, KeyError, IndexError):     # (no such file, function or statement)
        return None
    return folder

def told(holds, rule, what, found):
    print(f"  {'ok  ' if holds else 'FAIL'}  {rule}: {what}: {found}")
    return holds

def one_by_one(work):
    """each of PLANTS in a copy of its own: how many are found in the words they must be found in"""
    good = 0
    for rule, what, words, change in PLANTS:
        folder = planted(work, change)
        new = [w for w in wrong_of(rule, work, folder)[0] if "is accepted" not in w] if folder else []
        right = [w for w in new if all(x in w for x in words)]
        found = right[0] if right else f"not found; it says {new[:2]}" if folder else "could not be planted"
        good += told(bool(right) and not any(" error: " in w for w in new), rule, what, found)
    return good

def all_at_once(work):
    """WARNED in one copy: how many are found at their own line, by the flag that each is for"""
    with open("src/dj/app_stick.h", encoding="utf-8") as f: line = f.read().count("\n") + 2
    folder = planted(work, behind("dj/app_stick.h", "\n".join(code for _flag, code in WARNED)))
    found, good = judged("warnings", work, folder)[0], 0
    for flag, code in WARNED:
        right = [text for file, n, text in found if file == "src/dj/app_stick.h" and n == line and f"[{flag}]" in text]
        good += told(bool(right), "warnings", code.split("\n")[0], right[0] if right else f"not found by {flag}")
        line += code.count("\n") + 1
    return good

def other_blanks(source):
    """the marks as a formatter may write them"""
    marks = source.texts["common/mdj_marks.h"].replace("__attribute__((", "__attribute__ (( ").replace("),", ") , ")
    source.put("common/mdj_marks.h", re.sub(r"\)\)$", ") )", marks, flags=re.M))

def the_same_marks(work):
    """does each rule say of the marks with other blanks what it says of them as they are?"""
    folder, good = planted(work, other_blanks), True
    for rule in FLAGS:
        as_it_is = wrong_of(rule, work)[0]
        more = [w for w in wrong_of(rule, work, folder)[0] if w not in as_it_is]
        good = told(not more, rule, "the marks with other blanks", more[:2] or "the same") and good
    return good

def selftest(work):
    planted_ones = len(PLANTS) + len(WARNED)
    found, same = one_by_one(work) + all_at_once(work), the_same_marks(work)
    shutil.rmtree(os.path.join(work, "planted"), ignore_errors=True)
    good = found == planted_ones and same
    print(f"CLANG SELFTEST {'PASSED' if good else 'FAILED'}: {found} of {planted_ones} planted mistakes found by their own rule, "
          f"{'none' if same else 'and some'} with other blanks in the marks")
    return 0 if good else 1

def main(arguments):
    if len(arguments) != 2 or arguments[0] not in list(FLAGS) + ["--selftest"]:
        print(__doc__)
        return 64
    os.makedirs(arguments[1], exist_ok=True)
    return selftest(arguments[1]) if arguments[0] == "--selftest" else judge(*arguments)

if __name__ == "__main__": sys.exit(main(sys.argv[1:]))

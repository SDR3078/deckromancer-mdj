#!/usr/bin/env python3
"""gate_checks.py — the checks of verify.sh: their names, what each needs, and whether names, texts and tests are in step.

  gate_checks.py --list [WORD ...]        the checks whose name or title holds every WORD, and what each needs to run
  gate_checks.py --with-needs NAME ...    those checks (NAME may hold a *) and every check that builds what they need, in the
                                          order of verify.sh, one name a line; exit 1 for a name that is no check's
  gate_checks.py --about NAME ... < LINES of the lines that verify.sh's `need` and `pskip` say, those that speak for one of
                                          these checks
  gate_checks.py --names                  every name of --list, one a line
  gate_checks.py --account RAN CANNOT     a whole run's end: every check of --list is in the file RAN, or a line of the file
                                          CANNOT, of what `need` and `pskip` said, names it (exit 3: one is not)
  gate_checks.py --log OUTPUT             release/finish_release.sh: that output of a whole run has a PASS line for every check
                                          of --list, so none was cut out
  gate_checks.py --check                  gate.names: each name is used once and has its text in docs/gate-checks.md, no text
                                          is without a check, no check reads a file of the work folder before one has made it
                                          (and what it needs can be read, or is said in a comment), and none takes the
                                          name of another's file for its own; every command is a function of the script, a word of
                                          the shell or a known program,
                                          and no current document or comment calls a check by a line number, or by a name
                                          that is none's; what a program says into a pipe is kept for a failure to show;
                                          a check stands where the script says whether it runs: by itself, under an `if`, whose
                                          other branch then has a `need` or `pskip` line that names it, or in a `for` over
                                          plain words; and its last step can fail
  gate_checks.py --tests                  tests.all_run: every file of player/tests is run by something the gate runs, and so is
                                          every test elsewhere
  gate_checks.py --release                docs.current_release: the pages name the release that docs/RELEASES.md has as cleared
  gate_checks.py --record                 docs.record: every addendum has its file in docs/record/ and its line in docs/FINDINGS.md

The last line of --check and of --tests has the sizes of their lists of exceptions, which verify.sh pins.
It reads verify.sh as text and runs nothing (tools/gate_shell.py finds its commands). What a check needs comes from the files
its command names below $W: the nearest check above it that makes such a file is needed too. Where a command does not name what
it needs, a comment "# needs: NAME ..." above the check does. A need that was missed shows as a check that fails with --only; it
cannot change a whole run. What the computer must have (root, qemu, the owner's files) comes from the conditions a check stands under, or
from a comment "# has to have: root" above it. check.sh leaves out by these words what cannot run where it is."""
import ast, collections, fnmatch, functools, os, re, sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gate_shell

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir))

def text_of(path):
    with open(os.path.join(ROOT, path), encoding="utf-8", errors="replace") as f: return f.read()

# --- reading verify.sh ------------------------------------------------------------------------------------------------

class Check:
    def __init__(self, name, title, command, line, section, under, given, machine):
        self.name, self.title, self.command, self.line = name, title, command, line
        self.section, self.under, self.given = section, under, given     # its conditions, and its "# needs:" names
        self.machine = machine                                           # its "# has to have:" words: what the computer must have

FUNCTION = re.compile(r"(?m)^(\w+)\(\) \{(?:([^\n]*) \}$|([^\n]*\n[\s\S]*?)^\})")           # on one line, or up to a } that begins its line

@functools.lru_cache(maxsize=None)
def script():
    """(verify.sh, every command between the heading of its checks and that of its end)"""
    text = text_of("verify.sh")
    end = text.index("\n# --- the end ---")
    return text, [c for c in gate_shell.commands(text, text.index("\n# --- the checks ---")) if c.at < end]

def words_behind(command, n):
    """the first n words behind a command, without their quotes"""
    words = gate_shell.arguments(script()[0], command, n)[0]
    return [w[1:-1] if w[0] == '"' == w[-1] else w for w in words]

@functools.lru_cache(maxsize=None)
def verify():
    """(the checks in order, a loop's written out; {function: its body}, of the functions that a check may use)"""
    text, found = script()
    functions = {m.group(1): m.group(2) or m.group(3) for m in FUNCTION.finditer(text, text.index("# --- what several checks use"))}
    out, section = [], ""
    for c in found:
        if c.word == "section": section = re.sub(r"\\\n", "", words_behind(c, 1)[0])
        if c.word != "chk" or len(words_behind(c, 3)) < 3: continue
        name, title, body = words_behind(c, 3)
        for values in every_turn(c.under):
            out.append(Check(filled(name, values), filled(title, values), filled(body, values), c.line, section, conditions(c.under, values),
                             tuple(said_above(c.line, "# needs:").split()), tuple(re.findall(r"[^\s,][^,]*", said_above(c.line, "# has to have:")))))
    return out, functions

def said_above(line, mark):
    """what the comments right above a check say behind this mark: "# needs: NAME ..." names checks, "# has to have: root" what the computer
    must have where no condition of the script asks for it"""
    lines = script()[0].split("\n")
    said = []
    for above in reversed(lines[:line - 1]):
        if not above.strip().startswith("#"): break
        if above.strip().startswith(mark): said.insert(0, above.strip()[len(mark):])
    return " ".join(said)

def every_turn(under):
    """the values of the loops' variables at each turn, one empty set outside a loop"""
    turns = [{}]
    for kind, words in under:
        if kind != "for": continue
        name, _in, values = words.partition(" in ")
        turns = [dict(t, **{name: v}) for t in turns for v in values.split()]
    return turns

def conditions(under, values):
    """what a check stands under at one turn of its loops, without a condition that this turn meets by itself: [ host != arm ] || ..."""
    met = lambda u: any(a != b for a, b in re.findall(r"^\[ (\w+) != (\w+) \] \|\| ", u))
    said = [filled(words, values) if kind == "if" else "not: " + filled(words, values) for kind, words in under if kind in ("if", "else")]
    return tuple(u for u in said if not met(u))

def filled(text, values):
    for name, value in values.items():
        text = text.replace("${%s%%_test}" % name, re.sub(r"_test$", "", value))
        text = re.sub(r"\$%s\b|\$\{%s\}" % (name, name), lambda _m: value, text)
    return text

# --- what a check needs -----------------------------------------------------------------------------------------------

LOOP = re.compile(r"for (\w+) in ([^;$\\]*);\s*do\s((?:(?!\bfor \w+ in ).)*?)\bdone\b", re.S)       # the innermost one, over plain words
ONLY_WHERE = re.compile(r"\\?\$\(\[ [^\]]* \] && echo ([\w. -]+)\)")          # in a loop's list, a word that stands there only where a test holds

def one_turn(body, name, word):
    """a loop's body with its variable filled in, and with what the body cuts out of it: k=${b%%:*}; p=${b#*:}"""
    for cut, value in (("%%:*", word.split(":")[0]), ("#*:", word.split(":", 1)[-1]), ("", word)):
        body = body.replace("${" + name + cut + "}", value)
    for other, value in re.findall(r"\b(\w+)=([\w.-]+);", body): body = body.replace("${" + other + "}", value)
    return body

def loops_written_out(command):
    """each loop over plain words of a command, once for each word: so the file names it puts together can be read"""
    command = ONLY_WHERE.sub(r"\1", command)
    command = re.sub(r"\\?\$(\w+)", r"${\1}", command).replace("\\${", "${")      # (in $b$r each keeps its own name when the other is filled in)
    while True:
        m = LOOP.search(command)
        if not m: return re.sub(r"\$\{(\w+)\}", r"$\1", command)
        turns = [one_turn(m.group(3), m.group(1), word) for word in m.group(2).replace("'", " ").split()]
        command = command[:m.start()] + " ".join(turns) + command[m.end():]

WORDS = r"(?: +(?:'[^']*'|\"[^\"]*\"|[^\s;&|()'\"]+))*"

def as_called(body, words):
    """a function's body with the words of a call in it: $1, ${@:2}, and what it names after them (local t=$2 d="$W/x/$2.$1")"""
    for i, word in enumerate(words, 1): body = re.sub(r"\$%d(?!\d)" % i, lambda _m: word, body)
    body = re.sub(r"\$\{@:(\d)\}", lambda m: " ".join(words[int(m.group(1)) - 1:]), body)
    named = " ".join(re.findall(r"(?m)^ *local (.*)$", body))
    for name, value in re.findall(r'(?:^|(?<= ))(\w+)=("[^"]*"|[^\s"]+)', named):
        body = re.sub(r"\$%s\b|\$\{%s\}" % (name, name), lambda _m: value.strip('"'), body)
    return body

def with_functions(text, deep=3, functions=None):
    """a command, and below it each function of verify.sh that it calls, as it is called; and those that these call"""
    functions = verify()[1] if functions is None else functions
    for m in re.finditer(r"(?:^|(?<=[\s;&|(]))([a-z]\w*)(" + WORDS + ")", text):
        if m.group(1) not in functions or not deep: continue
        words = ["".join(w) for w in re.findall(r"'([^']*)'|\"([^\"]*)\"|(\S+)", m.group(2))]
        text += "\n" + with_functions(as_called(functions[m.group(1)], words), deep - 1, functions)
    return text

def whole_command(command):
    """a check's command with its loops written out, and with the functions that it calls"""
    return re.sub(r"[\"'\\]", "", with_functions(loops_written_out(command)))

PATH = r"\$W/([\w.+-]+(?:/[\w.+-]+)*)"
COPIES = r"\b(?:cp|mv|ln)(?: -\w+)* [^&|;]*? " + PATH + r"(?=\s*(?:&&|\|\||;|$|\)))"             # (it makes the last path it names)
MAKES = [r"(?<!\w)-o " + PATH, r">>? ?" + PATH, r"mkdir (?:-p )?((?:" + PATH + r"\s*)+)", r"--sim " + PATH, r"--extract " + PATH,
         r"-D " + PATH, r"--(?:make|out|json|jog|settings) " + PATH, COPIES]

WIPES = r"\brm -\w+ (?:" + PATH + r"\s*)+"              # what a check deletes first it makes itself, whoever used the name before

MADE_BY_THE_RUN = {"tree.before"}                       # what the script itself writes before the first check: nobody has to make it

# what stands for the owner's files and the unpacked rootfs in a command
STANDS_FOR = {"stock.image": r"\$ORIG\b", "stock.export": r"\$(?:PDB|EXT|DAT|LIB_TRACKS|[AB]_(?:TITLE|ARTIST|FILE)|R[ABCL])\b|\$\{?MDJ_REAL",
              "stock.unpack": r"\$BBROOT\b|\$W/stockroot\b"}

def places(command, patterns):
    """(a path of the work folder, where it stands) for each that these patterns find in the command"""
    out = []
    for rx in patterns:
        for m in re.finditer(rx, command):
            found = [(p.group(1), m.start() + p.start()) for p in re.finditer(PATH, m.group(0))]
            out += found[-1:] if rx == COPIES else found
    return out

def maker_of(path, command, makers, namers):
    """the check above that the path comes from; None where the command makes it itself, or no check above knows it"""
    first = re.search(re.escape("$W/" + path) + r"(?![\w.+-])", command).start()
    deleted = any((path == p or path.startswith(p + "/")) and at <= first for p, at in places(command, [WIPES]))
    own = first in [at for _p, at in places(command, MAKES)]
    if deleted or (own and not is_folder(path, namers)): return None
    return nearest(path, makers) or (namers[path][0] if namers[path] and not own else None)

@functools.lru_cache(maxsize=None)
def needs():
    """{check: the names of the checks above it that make what it uses}"""
    out = {}
    makers, namers = collections.defaultdict(list), collections.defaultdict(list)       # path -> the checks that make it, that name it
    for c in verify()[0]:
        command = whole_command(c.command)
        found = [n for n, rx in STANDS_FOR.items() if n != c.name and re.search(rx, command)] + list(c.given)
        for path in dict.fromkeys(re.findall(PATH, command)):
            if path in MADE_BY_THE_RUN: continue
            maker = maker_of(path, command, makers, namers)
            if maker and maker != c.name: found.append(maker)
            namers[path].append(c.name)
        for path in {p for p, _at in places(command, MAKES)}: makers[path].append(c.name)
        out[c.name] = list(dict.fromkeys(found))
    return out

def nearest(path, makers):
    """the last check that made this file, a folder it lies in, or a file in it when it is a folder"""
    parts = path.split("/")
    for n in range(len(parts), 0, -1):
        if makers.get("/".join(parts[:n])): return makers["/".join(parts[:n])][-1]
    inside = [m for p, m in makers.items() if p.startswith(path + "/")]
    return inside[-1][-1] if inside else None

def is_folder(path, namers): return any(p.startswith(path + "/") for p in namers)

def with_needs(names):
    """the names and all they need, in the order of verify.sh"""
    wanted, left = set(), list(names)
    while left:
        n = left.pop()
        if n in wanted: continue
        wanted.add(n)
        left += needs().get(n, [])
    return [c.name for c in verify()[0] if c.name in wanted]

# --- the list ---------------------------------------------------------------------------------------------------------

HAS_TO_HAVE = (("qemu", r"QEMU_OK|binfmt_misc"), ("root", r"id -u|binfmt_misc"), ("the owner's tracks", r"MDJ_REAL|\bRL\b|\bRB\b"),
               ("network namespaces", r"unshare"), ("Deep Symmetry's captures", r"prolink|pl_packets"), ("ffmpeg", r"ffmpeg"),
               ("the Spleen fonts", r"SPLEEN"), ("clang-format", r"CLANG_FORMAT"), ("Pillow", r"scale\.jpg"), ("real-time priority", r"beat_priority"),
               ("a nice value of 9 at most", r"nice_room"), ("another BusyBox (CK_BUSYBOX_ROOT)", r"CK_BUSYBOX_ROOT"))

def needed_to_run(name, checks):
    """in words: what must be there to run this check by itself"""
    out = []
    for n in with_needs([name]):
        c = checks[n]
        if n == "stock.image": out.append("Gemini's file")
        if n == "stock.export": out.append("the export")
        conditions = " ".join(u for u in c.under if not u.startswith("not: ") or "QEMU_OK" in u)
        out += [word for word, rx in HAS_TO_HAVE if re.search(rx, conditions)] + list(c.machine)
    return list(dict.fromkeys(out))

def plain(title): return re.sub(r'\\(["$`\\])', r"\1", title)

def show_list(words_wanted):
    checks = {c.name: c for c in verify()[0]}
    section = None
    for c in checks.values():
        if not all(w.lower() in (c.name + " " + c.title).lower() for w in words_wanted): continue
        if c.section != section: section = c.section; print(f"\n{section}")
        need = ", ".join(needed_to_run(c.name, checks))
        print(f"  {c.name:28s} {plain(c.title)}" + (f"  [{need}]" if need else ""))

def no_place_here(name):
    """whether this call leaves the check out rightly (NO_WORD_NEEDED): a pattern does not ask for it then"""
    root = os.getuid() == 0
    another_busybox = bool(os.environ.get("CK_BUSYBOX_ROOT")) and os.environ.get("MDJ_DEV") != "1"
    return {"stock.busybox": not another_busybox, "cuewrite.full_stick": not root, "cuewrite.size_limit": root}.get(name, False)

def names_like(asked):
    """the checks a name or a pattern means; a name that is no check's ends the program"""
    names = [c.name for c in verify()[0]]
    found = [n for n in names if fnmatch.fnmatchcase(n, asked)]
    out = [n for n in found if not no_place_here(n)] or found
    if out: return out
    near = [n for n in names if n.startswith(asked + ".")] or [n for n in names if asked in n]
    sys.exit(f"no check is called {asked!r}" + (f"; there is {', '.join(near[:8])}" if near else " (./verify.sh --list)"))

# --- what became of every check ---------------------------------------------------------------------------------------

def account(ran_file, cannot_file):
    """every check of --list ran in this run, or was refused by name, or has no place in it (NO_WORD_NEEDED)"""
    lines = lambda path: [l for l in open(path, encoding="utf-8").read().split("\n") if l]
    names, ran = [c.name for c in verify()[0]], lines(ran_file)
    refused = {n for line in lines(cannot_file) for n in spoken_for(line)} - set(ran)
    left = [n for n in names if n not in ran and n not in refused]
    no_place = [n for n in left if (INSTEAD[n] in ran if n in INSTEAD else no_place_here(n))]
    wrong = [f"{n}: it is on the list, and this run neither ran it nor gave a reason" for n in left if n not in no_place]
    wrong += [f"{n}: it ran, and --list does not know it" for n in ran if n not in names]
    wrong += [f"{n}: it ran {k} times" for n, k in collections.Counter(ran).items() if k > 1]
    print("\n".join(wrong + [f"== {len(names)} checks on the list: {len(ran)} ran, {len(refused)} refused, {len(no_place)} without a place in this run"
                             + (f" ({', '.join(no_place)})" if no_place else "") + " =="]))
    return 3 if wrong else 0

ACCOUNT = re.compile(r"(?m)^== (\d+) checks on the list: (\d+) ran, 0 refused, \d+ without a place in this run(?: \(([\w., ]+)\))? ==$")

def whole_log(path):
    """a release run's output holds a PASS line for every check of --list, but for those that had no place in it"""
    with open(path, encoding="utf-8", errors="replace") as f: text = f.read()
    names, wrong = [c.name for c in verify()[0]], []
    passed = re.findall(r"(?m)^  PASS  (?:([a-z0-9_]+\.[a-z0-9_]+): )?", text)
    told = ACCOUNT.findall(text)
    if len(told) != 1: wrong.append("it has no line, or more than one, that says every check on the list ran and none was refused")
    total, ran, without = told[0] if told else (0, 0, "")
    without = without.split(", ") if without else []
    if told and (int(total), int(ran)) != (len(names), len(passed)): wrong.append(f"it speaks of {total} checks on the list and {ran} that ran; the list has {len(names)}, and {len(passed)} lines say PASS")
    wrong += [f"{n} had no place in the run, and it always has one" for n in without if n not in NO_WORD_NEEDED]
    wrong += [f"{n}: {passed.count(n)} PASS lines" for n in names if passed.count(n) != (n not in without)]
    wrong += [f"{n or 'a result without a name'}: a PASS line, and the list has no such check" for n in dict.fromkeys(passed) if n not in names]
    print("\n".join("  " + w for w in wrong[:20] + [f"... and {len(wrong) - 20} more"] * (len(wrong) > 20)))
    print(f"THE LOG {'IS NOT WHOLE' if wrong else 'HOLDS EVERY CHECK'}: {len(passed)} PASS lines, {len(names)} checks on the list")
    return 1 if wrong else 0

# --- gate.names -------------------------------------------------------------------------------------------------------

# the current documents, scripts and headers; the record (docs/record/, docs/DECISIONS.md, logs/) and the checks' old
# texts (docs/gate-checks.md) keep their numbers
CURRENT = ("verify.sh", "check.sh", "setup.sh", "README.md", "STATUS.md", "HANDOVER.md", "AGENTS.md", "CONTRIBUTING.md", "docs/SAFETY.md",
           "docs/BRINGUP.md", "docs/MANUAL.md", "docs/RELEASES.md", "docs/HARDWARE-ABI.md", "docs/DEVELOPING.md", "docs/FINDINGS.md", "player", "tools",
           "release", "firmware", "maint")
NUMBER = re.compile(r"\b[Ll]egs?\s\(?\d{2,4}\b(?!,\d)|\bl\.\s?\d{2,4}\b|\bverify\.sh:\d+")
# not touched for a number: the logger's rules (a change there is a boot-path review); docs/gate-checks.md has the names
NUMBERS_LEFT = {"firmware/instrument/static_rules.py": 2}

# a check's name in a document stands between backquotes, in the checks' own texts it stands bare; in a comment of C or of a script it
# ends with one of the usual variants
TEXTS = "docs/gate-checks.md"
IN_DOCUMENT = re.compile(r"`([a-z][a-z0-9_]*)\.([a-z*][a-z0-9_*]*)`")
IN_TEXTS = re.compile(r"(?<![\w./$>'\"-])([a-z][a-z0-9_]*)\.([a-z][a-z0-9_]*)(?![\w/(*$-]|\.\w)")
IN_COMMENT = re.compile(r"(?<![\w./$>-])([a-z][a-z0-9_]*)\.(host|asan|tsan|x32|arm|sim|sim_x32|sim_arm|real|self)\b(?![\w/(-]|\.\w)")
FILE_ENDINGS = ("c", "h", "py", "sh", "md", "txt", "dat", "gci", "sha256")

def unknown_names(path, text, names):
    """the names in this text that look like a check's (its subject is one, no file ends so) and are none's"""
    rx = IN_TEXTS if path == TEXTS else IN_DOCUMENT if path.endswith(".md") else IN_COMMENT if path.endswith((".c", ".h", ".sh")) and path != "verify.sh" else None
    if not rx: return []
    subjects = {n.split(".")[0] for n in names}
    found = dict.fromkeys(m.group(1) + "." + m.group(2) for m in rx.finditer(text)
                          if (m.group(1) in subjects or not path.endswith(".md")) and m.group(2) not in FILE_ENDINGS)
    return [f for f in found if not any(fnmatch.fnmatchcase(n, f) for n in names)]

def current_files():
    for top in CURRENT:
        path = os.path.join(ROOT, top)
        if os.path.isfile(path): yield top
        for folder, folders, files in os.walk(path):
            folders[:] = sorted(d for d in folders if d not in ("__pycache__", ".git", "mp3", "imgverify", "patches"))
            for f in sorted(files):
                if f.endswith((".md", ".sh", ".py", ".c", ".h", ".txt")): yield os.path.relpath(os.path.join(folder, f), ROOT)

def check_names():
    wrong = []
    checks = verify()[0]
    names = [c.name for c in checks]
    wrong += [f"{n}: used by {k} checks" for n, k in collections.Counter(names).items() if k > 1]
    wrong += [f"{n}: a name is SUBJECT.VARIANT, in small letters, digits and _" for n in names if not re.fullmatch(r"[a-z0-9_]+\.[a-z0-9_]+", n)]
    texts = dict(re.findall(r"(?ms)^### (\S+)\n(.*?)(?=^#{1,3} |\Z)", text_of(TEXTS)))
    loop = lambda c: next((t for t in texts if "$" in t and fnmatch.fnmatchcase(c.name, re.sub(r"\$\{\w+%_test\}|\$\w+", "*", t))), None)
    found = {c.name: c.name if c.name in texts else loop(c) for c in checks}
    wrong += [f"{n}: no text in {TEXTS}" for n, t in found.items() if not t or not texts[t].strip()]
    wrong += [f"{TEXTS}: {t} is no check's name" for t in texts if t not in found.values()]
    known = set(names)
    wrong += [f"{c.name}: '# needs: {n}' is no check's name" for c in checks for n in c.given if n not in known]
    words = [word for word, _rx in HAS_TO_HAVE]
    wrong += [f"{c.name}: '# has to have: {w}' is none of the words of HAS_TO_HAVE" for c in checks for w in c.machine if w not in words]
    wrong += [f"{name}: it reads $W/{path}, which no check above it makes" for name, path in read_too_early()]
    wrong += [f"{name}: it takes the name $W/{path} for its own, and {maker} makes a file of that name: in a whole run one of the two fails"
              for name, path, maker in names_taken_twice()]
    wrong += [f"{where}: it calls {word}, which is no function of verify.sh and no program that the gate may call (PROGRAMS)" for where, word in called_and_nowhere()]
    wrong += [f"{c.name}: what a program says is lost when the check fails, and so is its exit code: write PROGRAM > FILE && grep ... FILE (or PROGRAM | kept | {m.group(1)})"
              for c in checks for m in [LOST_IN_A_PIPE.search(re.sub(r"\s*\n\s*", " ", c.command))] if m]
    wrong += [f"{c.name}: it uses $W/{m.group(1)}..., a name that --only cannot follow: say above it what it needs (# needs: NAME)"
              for c in checks for m in [re.search(r"\$W/(\$\{?\w+)", whole_command(c.command))] if m and not c.given]
    wrong += left_out_silently() + out_of_place() + thrown_away()
    wrong += [f"{TEXTS}: it calls a check {name}, and none has that name" for name in unknown_names(TEXTS, text_of(TEXTS), names)]
    for f in current_files():
        wrong += [f"{f}: it calls a check {name}, and none has that name" for name in unknown_names(f, text_of(f), names)]
        hits = [n for n, l in enumerate(text_of(f).split("\n"), 1) if NUMBER.search(l)]
        if len(hits) != NUMBERS_LEFT.get(f, 0): wrong.append(f"{f}: a check or a line called by a number, on line {', '.join(map(str, hits[:8])) or '-'}")
    print("\n".join("  FAIL  " + w for w in wrong))
    print(f"{len(checks)} checks, {len(texts)} texts, {len(wrong)} wrong")
    print(f"GATE NAMES {'WRONG' if wrong else 'RIGHT'}: {len(NO_WORD_NEEDED)} checks may be left out without a word, {sum(NUMBERS_LEFT.values())} line numbers stay")
    return 1 if wrong else 0

# left out without a word, and why that is right
NO_WORD_NEEDED = {"stock.busybox": "it runs only where CK_BUSYBOX_ROOT brings another BusyBox than the stock file's own, and not in a development run",
                  "cuewrite.full_stick": "it needs root; without it cuewrite.size_limit shows the same", "cuewrite.size_limit": "the other way round"}

INSTEAD = {"cuewrite.full_stick": "cuewrite.size_limit", "cuewrite.size_limit": "cuewrite.full_stick"}         # (one of the two runs, always)

def spoken_for(line):
    """the checks that a `need` or `pskip` line names at its beginning: "NAME, NAME: ..." or "NAME to NAME (4 checks): ..." """
    names = [c.name for c in verify()[0]]
    m = re.match(r"([a-z0-9_.*, ]+?)(?: to ([a-z0-9_.]+) \(\d+ checks\))?: ", line)
    if not m: return set()
    who, last = m.groups()
    if not last: return {n for pattern in who.split(", ") for n in fnmatch.filter(names, pattern)}
    return set(names[names.index(who):names.index(last) + 1]) if who in names and last in names else set()

def left_out_silently():
    """the checks that a condition can leave out while no `need` or `pskip` line names them"""
    told = {n for c in script()[1] if c.word in ("need", "pskip") for words in words_behind(c, 1) for n in spoken_for(words)}
    return [f"{c.name}: it stands under a condition, and no `need` or `pskip` line names it where it is left out"
            for c in verify()[0] if c.under and c.name not in told and c.name not in NO_WORD_NEEDED]

def out_of_place():
    """the checks that stand where nobody can say from the script whether they run, and the results that are not a check's"""
    text, out = script()[0], []
    for c in script()[1]:
        words = words_behind(c, 3)
        what = words[0] if words else "?"
        begin = text.rfind("\n", 0, c.at) + 1
        if c.word in ("pass", "skip") and not any(kind == "function" for kind, _w in c.under):
            out.append(f"line {c.line} of verify.sh says `{c.word}` by itself: a result is a check's, with a name")
        if c.word != "chk": continue
        if len(words) < 3: out.append(f"line {c.line} of verify.sh holds a check without a name, of the form up to release A63: {what[:80]}")
        if text[begin:c.at].strip() or c.after in ("&&", "||", "|", "&", "!"): out.append(f"{what}: a check begins its line, and nothing before it decides whether it runs")
        plain = lambda kind, words: kind in ("if", "else") or (kind == "for" and not re.search(r"[$`*?]", words.partition(" in ")[2]))
        odd = [kind for kind, words in c.under if not plain(kind, words)]
        if odd: out.append(f"{what}: it stands in a {' in a '.join(odd)} whose turns only the run knows: a check stands by itself, under an `if`, or in a `for` over plain words")
    return out

def as_run(command):
    """a check's command as bash is given it, the escapes of the double quotes undone"""
    return re.sub(r'\\(["$`\\])', r"\1", command)

def thrown_away():
    """the checks whose last step cannot fail: what the steps before it found is lost (`...; echo done`, `... || true`)"""
    out = []
    for c in verify()[0]:
        steps = [s for s in gate_shell.commands(as_run(c.command)) if not any(kind == "function" for kind, _w in s.under)]
        last = steps[-1]
        if len(steps) > 1 and last.word in ("true", ":", "echo", "printf") and last.after in (";", "||", "\n"): out.append(f"{c.name}: its last step, `{last.word}`, cannot fail: what the steps before it found is lost")
    return out

# a program whose words go straight into a reader of lines
LOST_IN_A_PIPE = re.compile(r"(?:^|&& |\|\| |; |\b(?:do|then|else) |[{!(] ?)(?:\w+=\S* )*(?:timeout \d+ )?(?:qemu-arm-static |python3 |bash |sh |'?\$W/)[^|;&]*(?:&\d[^|;&]*)?"
                            r" \| ((?:grep|tail|head|sed|awk)\b[^|;&]{0,30})")

# a program run from the work folder: where a command begins, behind its settings (NAME=value) and what it is run by
RUNS = re.compile(r"(?:^|(?:&&|\|\||;|\||\bdo|\bthen|\{) |\$\()(?:! )?(?:\w+=[^\s($]* )*(?:timeout \d+ |qemu-arm-static )?" + PATH + r"(?= |$)")

def read_too_early():
    """(check, file) for a file that a check tests or reads and that nothing before made: only what is certain, a program run from $W"""
    made, out = set(), []
    for c in verify()[0]:
        command = whole_command(c.command)
        for m in RUNS.finditer(command):
            path = m.group(1)
            if re.search(r"-o " + re.escape("$W/" + path) + r"(?![\w.+-])", command): continue
            if path not in made: out.append((c.name, path))
        for rx in MAKES[:1]: made |= set(re.findall(rx, command))
    return out

VARIABLE = r"(?<![\w-])\w+=" + PATH + r"(?![\w./*?+-])"
# given another check's files in variables, to read them: it compares what the image holds with what was built
GIVEN_FILES = {"image.fresh_members"}

def names_taken_twice():
    """(check, name, who makes a file of that name) where a check uses the name of another's file as a folder, or puts it into a
    variable as one does with a name of one's own. By itself such a check passes; in a whole run it meets the other's file"""
    makers, takers = collections.defaultdict(list), collections.defaultdict(list)
    for c in verify()[0]:
        command = whole_command(c.command)
        for rx in MAKES[:2]:
            for m in re.finditer(rx + r"(?![\w./+-])", command): makers[m.group(1)].append(c.name)
        for m in re.finditer(VARIABLE, command): takers[m.group(1)].append(c.name)
        for m in re.finditer(PATH + "(/?)", command):
            parts = m.group(1).split("/") + [""] * len(m.group(2))
            for i in range(1, len(parts)): takers["/".join(parts[:i])].append(c.name)
    return [(name, path, makers[path][0]) for path in makers for name in dict.fromkeys(takers[path])
            if name not in makers[path] and name not in GIVEN_FILES]

# what the checks may call beside the functions of verify.sh: the shell's own words, and programs. A new program goes on this list
SHELL = set("""[ alias bg break cd command continue declare echo eval exec exit export false hash kill local mapfile printf pwd read return
    set shift source test time trap true type ulimit umask unset wait do done if then else elif fi for while until case esac in function select""".split())
PROGRAMS = set("""awk basename bash cat chmod cmp cp cut date df diff dirname du env ffmpeg file find flock gcc grep gzip head id ln ls mkdir mount
    mv nm nproc nsenter python3 readlink rm sed seq setarch sh sha256sum sleep sort stat tail taskset tee timeout touch tr umount uniq unshare wc xargs""".split())

def called_and_nowhere():
    """(where, word) for each command that is no function of verify.sh, no word of the shell and no known program: a function that is gone,
    or one whose name another part has changed. The checks that call it fail in every run, and in no look at the script"""
    text, commands = script()
    known = SHELL | PROGRAMS | set(re.findall(r"(?m)^(\w+)\(\) \{", text))
    within = lambda c: next((words for kind, words in c.under if kind == "function"), None)
    said = [(f"line {c.line} of verify.sh" + (f", in {within(c)}()" if within(c) else ""), c.word) for c in commands]
    said += [(c.name, step.word) for c in verify()[0] for step in gate_shell.commands(as_run(c.command))]
    plain = [(where, re.sub(r"[\"'\\]", "", word)) for where, word in said]
    return [(where, word) for where, word in dict.fromkeys(plain) if re.fullmatch(r"[a-z][a-z0-9_]*", word) and word not in known]

# --- tests.all_run ----------------------------------------------------------------------------------------------------

# run by hand, and why
BY_HAND = {
    "player/tests/real_dir.py": "lays out MDJ_REAL from the owner's tracks (HANDOVER.md §5)",
    "player/tests/soak_seeds.py": "searches seeds for the soak, for hours",
    "player/tests/testdata/sim_cpu.txt": "the session that measures the player's CPU time on a unit",
    "player/tests/testdata/sim_gallery_myset.txt": "the documents' pictures of the screens",
    "player/tests/testdata/sim_mdj500_lib.txt": "the same, for the MDJ-500",
    "tools/oldkernel/clockreal_test.c": "the player's true time on an emulated old kernel (tools/oldkernel/README.md); the gate builds it",
}

def without_comments(path, text):
    """a source without its comments and docstrings, so that a file which is only mentioned does not count as run"""
    if path.endswith((".c", ".h")): return re.sub(r"/\*.*?\*/|//[^\n]*", " ", text, flags=re.S)
    if path.endswith(".sh"): return re.sub(r"(?m)^\s*#.*$", "", text)
    if path.endswith(".py"):
        tree = ast.parse(text)
        docs = {id(n.body[0].value) for n in ast.walk(tree) if isinstance(n, (ast.Module, ast.FunctionDef, ast.ClassDef))
                and n.body and isinstance(n.body[0], ast.Expr) and isinstance(n.body[0].value, ast.Constant)}
        return "\n".join([n.value for n in ast.walk(tree) if isinstance(n, ast.Constant) and isinstance(n.value, str) and id(n) not in docs]
                         + [a.name for n in ast.walk(tree) if isinstance(n, (ast.Import, ast.ImportFrom)) for a in n.names]
                         + [n.module or "" for n in ast.walk(tree) if isinstance(n, ast.ImportFrom)])
    return text

def without_what_it_prints(command):
    """a check's command without what it only prints: a test that is named there is not run"""
    text, out, done = as_run(command), "", 0
    for c in gate_shell.commands(text):
        if c.word not in ("echo", "printf") or c.at < done: continue
        out += text[done:c.at] + c.word
        done = gate_shell.arguments(text, c, 1000)[1]
    return out + text[done:]

BUILT = re.compile(r"[^;&|\n]*? -o (\S+)[^;&|\n]*")

def built_only(ran):
    """{a source in player/tests: the files made of it} for those of which nothing that the gate runs names one again"""
    made = {}
    for m in BUILT.finditer(ran):
        for source in re.findall(r"(?<![\w./-])tests/([\w/.-]+\.c)\b", m.group(0)): made.setdefault(source, set()).add(m.group(1))
    used = set(re.findall(r"(?<!-o )(\$W/[\w./+-]+)", ran))
    return {source: files for source, files in made.items() if not any("$" in f.replace("$W/", "", 1) or f in used or f == "/dev/null" for f in files)}

# where else a test can lie: there a file is one when its name says so
ELSEWHERE = ("tools", "release", "firmware", "maint")

def tests_elsewhere():
    for top in ELSEWHERE:
        for folder, folders, files in os.walk(os.path.join(ROOT, top)):
            folders[:] = sorted(d for d in folders if d != "__pycache__")
            for f in sorted(files):
                if re.search(r"^test_.*\.(?:py|sh)$|_test\.(?:py|sh|c)$", f): yield os.path.relpath(os.path.join(folder, f), ROOT)

def check_tests():
    folder = os.path.join(ROOT, "player", "tests")
    files = sorted(os.path.relpath(os.path.join(d, f), folder) for d, dirs, fs in os.walk(folder) if "__pycache__" not in d for f in fs
                   if not f.endswith(".md"))
    of_tests = sorted({f.split("/")[0] for f in files if "/" in f} - {"testdata"})
    checks, functions = verify()
    ran = "\n".join([whole_command(without_what_it_prints(c.command)) for c in checks] + [re.sub(r"[\"'\\]", "", t) for t in list(functions.values()) + outside_checks()])
    reached, left, scripts = set(), [("verify.sh", ran)], ""                   # (scripts: the words of the tests that build others themselves)
    while left:
        path, text = left.pop()
        folders = [w.rstrip("/") for w in re.findall(r"(?<![\w.-])testdata/[\w./*-]+", text)]
        folders += [d for d in of_tests if re.search(r"(?m)^%s$" % re.escape(d), text)]       # (a folder that a Python file joins to its own)
        for f in files:
            if f not in reached and any(fnmatch.fnmatchcase(f, w) or f.startswith(w + "/") for w in folders): reached.add(f)
            stem = os.path.basename(f)
            word = stem[:-3] if path.endswith(".py") and stem.endswith(".py") and re.search(r"(?m)^%s$" % re.escape(stem[:-3]), text) else stem
            if f in reached or not re.search(r"(?<![\w.-])%s(?![\w-])" % re.escape(word), text): continue
            reached.add(f)
            if f.endswith((".c", ".h", ".py", ".sh", ".txt")): left.append((f, without_comments(f, text_of("player/tests/" + f))))
            if f.endswith((".py", ".sh")): scripts += left[-1][1] + "\n"
    wrong = [f"player/tests/{f}: nothing the gate runs runs or reads it" for f in files if f not in reached and "player/tests/" + f not in BY_HAND]
    wrong += [f"{f}: on the list of what is run by hand, and not there" for f in BY_HAND if not os.path.exists(os.path.join(ROOT, f))]
    wrong += [f"player/tests/{f}: it is built, and nothing runs it ({', '.join(sorted(made))})" for f, made in built_only(ran).items()
              if f in files and not re.search(r"(?<![\w.-])" + re.escape(os.path.basename(f)) + r"(?![\w-])", scripts)]
    wrong += [f"{f}: its name says that it is a test, and no check runs it" for f in tests_elsewhere() if f not in BY_HAND and not re.search(r"(?<![\w-])" + re.escape(f) + r"(?![\w-])", ran)]
    print("\n".join(["  FAIL  " + w for w in wrong] + [f"  note  {f} is run by the gate now: take it off the list of what is run by hand"
                                                for f in BY_HAND if f.replace("player/tests/", "") in reached]))
    print(f"{len(files)} files, {len(reached)} run or read by the gate")
    print(f"TESTS {'LEFT OUT' if wrong else 'ALL RUN'}: {len(BY_HAND)} files are for hand work")
    return 1 if wrong else 0

def outside_checks():
    """the lines of verify.sh outside the checks that set what a command uses (T3, the build lines)"""
    return [l for l in text_of("verify.sh").split("\n") if re.match(r"\s*(?:\w+=|eval |\[ -z )", l)]

# --- docs.current_release ---------------------------------------------------------------------------------------------

def pages_with_the_release():
    """[(page, how it names the release, what that says)]: the front page, which is the exporter's in the main tree and README.md in the public
    copy; the guide; the manual for DJs; and in the main tree the page that says where the project stands"""
    main_tree = os.path.isdir(os.path.join(ROOT, "maint"))
    pages = [("maint/github/overlay/README.md" if main_tree else "README.md", r"Release (A\d+) \([^)]*\) is the current release", "says which release is the current one"),
             ("docs/DEVELOPING.md", r"of room left \(release (A\d+)", "says how much room the current release left"),
             ("docs/MANUAL.md", r"with release (A\d+) of the player", "says which release it describes")]
    if main_tree: pages.append(("STATUS.md", r"\*\*release (A\d+)\*\*", "says which release the add-on is"))
    return pages

def check_release():
    wrong = []
    cleared = re.findall(r"(?m)^\| `mdj_addon\.gci` \| `[0-9a-f]{64}` \| \*\*CLEARED\*\*[^|]*\| Release (A\d+)\b", text_of("docs/RELEASES.md"))
    if len(cleared) != 1: wrong.append(f"docs/RELEASES.md: {len(cleared)} cleared add-on rows that begin with their release, 1 expected")
    for page, words, what in pages_with_the_release():
        text = text_of(page) if os.path.isfile(os.path.join(ROOT, page)) else ""
        named = re.findall(words, re.sub(r"\s+", " ", text))
        if len(named) != 1: wrong.append(f"{page}: {what} {len(named)} times, once expected")
        elif len(cleared) == 1 and named != cleared: wrong.append(f"{page}: {what}: {named[0]}, and docs/RELEASES.md has {cleared[0]} as cleared")
    print("\n".join("  FAIL  " + w for w in wrong))
    print(f"CURRENT RELEASE {'WRONG' if wrong else 'RIGHT'}: {', '.join(cleared) or 'none'}")
    return 1 if wrong else 0

# --- docs.record ------------------------------------------------------------------------------------------------------

ADDENDUM = re.compile(r"A(\d{3,})\.md")
ITS_HEADING = re.compile(r"# Addendum(?: (\d+))? [^\n]*\n")                        # (the first one has no number)
# the record's other texts: what stood before the first addendum of each of the three files that it was until release A65, and how five
# working documents came about
OTHER_TEXTS = ("before-A001.md", "before-A058.md", "before-A090.md", "safety-history.md", "bringup-history.md", "readme-history.md", "developing-history.md",
               "player-readme-history.md")
# | [76](record/A076.md) | its date | what it is about | what became of it |
INDEX_LINE = re.compile(r"(?m)^\| \[(\d+)\]\(record/A(\d{3,})\.md\) \| [^|\n]*\d{4}-\d{2}-\d{2} \| [^|\n]*\w[^|\n]* \| [^|\n]*\w[^|\n]* \|$")

def not_the_record_s(tree):
    """what stands in docs/record/ and is none of its texts. All of that folder goes into the public copy but private/, which the main tree alone has"""
    folder = os.path.join(tree, "docs", "record")
    private = ["private"] if os.path.isdir(os.path.join(tree, "maint")) else []
    return sorted(name for name in os.listdir(folder) if not ADDENDUM.fullmatch(name) and name not in OTHER_TEXTS and name not in private)

def record_wrong(tree):
    """what is wrong with the texts themselves: a stranger, one that is missing or empty, an addendum that is not the one its name says"""
    folder = os.path.join(tree, "docs", "record")
    def text(name):
        path = os.path.join(folder, name)
        return text_of(path) if os.path.isfile(path) else ""
    wrong = [f"docs/record/{name}: not one of the record's texts, and it would go into the public copy (docs/record/private/ is for what must not)"
             for name in not_the_record_s(tree)]
    wrong += [f"docs/record/{name}: missing or empty" for name in OTHER_TEXTS if not text(name).strip()]
    for name in sorted(n for n in os.listdir(folder) if ADDENDUM.fullmatch(n)):
        heading = ITS_HEADING.match(text(name))
        number = int(ADDENDUM.fullmatch(name).group(1))
        if not heading or int(heading.group(1) or 1) != number: wrong.append(f"docs/record/{name}: it does not begin with the heading of Addendum {number}")
        elif not text(name)[heading.end():].strip(): wrong.append(f"docs/record/{name}: nothing stands below its heading")
    return wrong

def index_wrong(tree):
    """what the index says otherwise than docs/record/ has it, and how many addenda there are"""
    names = [ADDENDUM.fullmatch(name) for name in os.listdir(os.path.join(tree, "docs", "record"))]
    addenda = sorted(int(m.group(1)) for m in names if m)
    with open(os.path.join(tree, "docs", "FINDINGS.md"), encoding="utf-8") as f: index = f.read()
    lines = [(int(shown), int(linked)) for shown, linked in INDEX_LINE.findall(index)]
    listed = [shown for shown, _linked in lines]
    told = lambda n: re.search(r"(?m)^Addendum %d\b" % n, index)                # (one without a file: a paragraph that begins with it says where it is)
    wrong = [f"the line of {shown} leads to A{linked:03d}.md" for shown, linked in lines if shown != linked]
    wrong += [f"no line for Addendum {n} (| [{n}](record/A{n:03d}.md) | its date | what it is about | what became of it |)" for n in addenda if n not in listed]
    wrong += [f"Addendum {n} has a line and no file" for n in listed if n not in addenda]
    wrong += [f"Addendum {n} has no file, and no word on where it is" for n in range(1, max(addenda, default=0)) if n not in addenda + listed and not told(n)]
    if listed != sorted(set(listed)): wrong.append("a number stands twice or out of its order")
    if not addenda: wrong.append("docs/record/ has no addendum at all")
    return [f"docs/FINDINGS.md: {w}" for w in wrong], len(addenda)

def check_record():
    wrong, count = index_wrong(ROOT)
    wrong = record_wrong(ROOT) + wrong
    print("\n".join("  FAIL  " + w for w in wrong))
    print(f"THE RECORD {'WRONG' if wrong else 'RIGHT'}: {count} addenda")
    return 1 if wrong else 0

def main(arguments):
    mode, rest = (arguments or [""])[0], arguments[1:]
    if mode == "--list": show_list(rest); return 0
    if mode == "--with-needs" and rest:
        print("\n".join(with_needs(list(dict.fromkeys(n for a in rest for n in names_like(a))))))
        return 0
    if mode == "--names":
        print("\n".join(c.name for c in verify()[0]))
        return 0
    if mode == "--account" and len(rest) == 2: return account(*rest)
    if mode == "--log" and len(rest) == 1: return whole_log(*rest)
    if mode == "--about":
        print("\n".join(line for line in sys.stdin.read().split("\n") if spoken_for(line) & set(rest)))
        return 0
    if mode == "--check": return check_names()
    if mode == "--tests": return check_tests()
    if mode == "--release": return check_release()
    if mode == "--record": return check_record()
    print(__doc__)
    return 64

if __name__ == "__main__": sys.exit(main(sys.argv[1:]))

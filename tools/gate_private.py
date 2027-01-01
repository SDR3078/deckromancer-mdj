#!/usr/bin/env python3
"""gate_private.py — nothing of the owner's library leaves a run's own folder (DECISIONS Q85, W66): two checks of verify.sh, and
the filter for what gate_why.py prints.

  gate_private.py --outside EXPORT.pdb BEGAN [FOLDER ...]   private.outside: no file made in FOLDER (/tmp, /var/tmp) since the
                                                            file BEGAN was, and left there, names anything of the library, in
                                                            its name or text
  gate_private.py --selftest EXPORT.pdb                     private.self: the names are known, a file with one is found, and
                                                            neither is printed; and the planted fixed names are found
  gate_private.py --fixed-names                             private.fixed_names: no test or tool of ours gives a file in /tmp or
                                                            /var/tmp a fixed name; it takes the folder from the run's TMPDIR, or
                                                            has a name made (mkstemp, mkdtemp)

A file with the library in it was left in /tmp once by a reader that nothing asked to write (release A63). The first check looks
at what a run did leave, whoever wrote it; the second at every string of the source, also one a variable holds or snprintf puts
together, so that such a file is found before a run. player/tests/libscan.py knows the names; nothing here prints one."""
import ast, contextlib, io, os, re, sys, tempfile, time

sys.dont_write_bytecode = True
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir))
sys.path.insert(0, os.path.join(ROOT, "player", "tests"))

class Library:
    """says whether a text names something of the owner's library; without an export there is nothing to name"""
    def __init__(self, export):
        self.names = self.allowed = None
        self.unknown = False
        if not export: return
        try:
            import libscan
            self.names, self.allowed = libscan.Library(export), libscan.ALLOW_TERMS
        except Exception: self.unknown = True        # another export than the pinned one: its names cannot be told apart
    def named_in(self, text, public=""):
        """a name, or the library's size; an everyday word that libscan.py allows is none, nor is one that stands in the public text too"""
        if self.unknown: return True
        if not self.names: return False
        found = [w for w in self.names.find(text) if w in self.names.strict or self.names.term_pin(w) not in self.allowed]
        known = set(self.names.find(public)) if found and public else ()
        return self.names.sized(text) or any(w not in known for w in found)

# --- private.outside --------------------------------------------------------------------------------------------------

BIG = 16 << 20
PATIENCE = 30       # seconds: another program of this machine may have such a file for a moment (a compiler's text in /tmp)

def left_since(began, folders):
    """the files made in these folders since `began`, the runs' own folders (gate.*) left out. By the time of the last change of
    the file's entry, not of its text: a copy that keeps the times of what it was made of (cp -a) is new all the same"""
    for top in folders:
        for folder, inside, files in os.walk(top):
            if folder == top: inside[:] = [d for d in inside if not d.startswith("gate.")]
            for f in files:
                path = os.path.join(folder, f)
                try: s = os.lstat(path)
                except OSError: continue
                if s.st_ctime_ns >= began and not os.path.islink(path) and os.path.isfile(path) and s.st_uid == os.getuid(): yield path, s.st_size

def with_a_name(library, began, folders):
    """(how many files came into these folders since then, [(path, size)] of those that name something of the library)"""
    import libscan
    looked, found = 0, []
    for path, size in left_since(began, folders):
        looked += 1
        try:
            with open(path, "rb") as f: raw = f.read(BIG)
        except OSError: continue
        try: texts = [raw.decode("utf-8")]
        except UnicodeDecodeError: texts = list(libscan.decodings(raw))
        if any(library.named_in(line) for t in texts for line in t.split("\n")) or library.named_in(path): found.append((path, size))
    return looked, found

def outside(export, began, folders, patience=PATIENCE, wait=time.sleep):
    library = Library(export)
    if library.unknown or not library.names: print("  FAIL  the export is not the pinned one: its names are not known"); return 1
    since, end = os.lstat(began).st_mtime_ns, time.monotonic() + patience
    looked, found = with_a_name(library, since, folders)
    seen = {path for path, _size in found}
    # (what goes by itself was not left; but the folders are read again each time: another file may stand in its place)
    while found and time.monotonic() < end:
        wait(min(0.5, patience))
        if any(os.path.lexists(path) for path, _size in found) and time.monotonic() < end: continue
        looked, found = with_a_name(library, since, folders)
        seen |= {path for path, _size in found}
    for path, size in found:
        shown = "/".join("(a name of the library)" if library.named_in(p) else p for p in path.split("/"))
        print(f"  FAIL  {shown} ({size} bytes) names something of the owner's library: delete it, and make its program write into the run's folder")
    print(f"PRIVATE OUTSIDE {'FOUND' if found else 'NOTHING'}: {looked} new file(s) in {', '.join(folders)}, {len(found)} with a name of the library"
          + (f", {len(seen) - len(found)} more that went by themselves" if len(seen) > len(found) else ""))
    return 1 if found else 0

def selftest(export):
    """with names taken from the export itself; what fails is told by its kind, never by the name"""
    wrong, cases = [], 0
    def case(holds, what):
        nonlocal cases
        cases += 1
        if not holds: wrong.append(what)
        print(f"  {'ok  ' if holds else 'FAIL'}  {what}")
    library = Library(export)
    case(library.names is not None, "the export is the pinned one")
    if wrong: return 1
    names = [n for kind in library.names.terms.values() for w, n in kind.items() if library.names.term_pin(w) not in library.allowed]
    case(all(library.named_in(f"LOAD 1 -> '{n}'") for n in names[::20]), "a line with a name is known as one")
    case(library.named_in(f"parsed {library.names.size} tracks"), "and one with the library's size")
    case(not library.named_in("  FAIL the platter's mean bend: 17, not 18 (tests/nudge_test.c)"), "a line without one is not")
    case(not library.named_in(f"grep -q '{names[0]}' log", f"grep -q '{names[0]}' '$W/log'"), "a step's word that the check itself holds is no secret")
    case(library.named_in(f"grep -q '{names[1]}' {names[0]}", f"grep -q '$A_TITLE' {names[0]}"), "a name that a variable held is one")
    with tempfile.TemporaryDirectory() as t:
        earlier = os.path.join(t, "earlier")
        os.mkdir(earlier)
        with open(os.path.join(earlier, "tracks.txt"), "w", encoding="utf-8") as f: f.write(names[0])
        time.sleep(0.05)                             # (the file system's clock goes in steps)
        began = os.path.join(t, "began")
        open(began, "w").close()
        def looked(folder, patience=0.1, meanwhile=None):
            """`meanwhile` happens once, behind the first look, where it waits: by a clock it could come before that look on a busy machine"""
            said, still = io.StringIO(), [meanwhile] if meanwhile else []
            def wait(seconds): still.pop()() if still else time.sleep(seconds)
            with contextlib.redirect_stdout(said): code = outside(export, began, [folder], patience, wait)
            return code, said.getvalue()
        shared, own = os.path.join(t, "shared"), os.path.join(t, "shared", "gate.x")
        os.makedirs(own)
        with open(os.path.join(own, "tracks.txt"), "w", encoding="utf-8") as f: f.write(names[0])
        case(looked(shared)[0] == 0, "a run's own folder may hold names")
        with open(os.path.join(shared, "library.json"), "w", encoding="utf-8") as f: f.write('[{"title": "%s"}]' % names[0])
        code, said = looked(shared)
        case(code == 1 and "library.json" in said and names[0] not in said, "a file with a name left in the shared folder is found, the name not printed")
        os.utime(os.path.join(shared, "library.json"), (1, 1))
        case(looked(shared)[0] == 1, "also a copy that keeps the times of what it was made of")
        case(looked(earlier)[0] == 0, "one from before the run is not this run's")
        passing = os.path.join(t, "passing")
        os.mkdir(passing)
        with open(os.path.join(passing, "cc.s"), "w", encoding="utf-8") as f: f.write(names[0])
        code, said = looked(passing, 20, lambda: os.remove(os.path.join(passing, "cc.s")))
        case(code == 0 and "1 more that went by themselves" in said, "one that goes by itself a moment later was not left, and is told")
        def replaced():
            with open(os.path.join(passing, "cc.o"), "w", encoding="utf-8") as f: f.write(names[0])
            os.remove(os.path.join(passing, "cc.s"))
        with open(os.path.join(passing, "cc.s"), "w", encoding="utf-8") as f: f.write(names[0])
        code, said = looked(passing, 1, replaced)
        case(code == 1 and "cc.o" in said and "cc.s" not in said, "one that another file with a name takes the place of: that one is found")
        with open(os.path.join(passing, "stays.txt"), "w", encoding="utf-8") as f: f.write(names[0])
        code, said = looked(passing, 1)
        case(code == 1 and "stays.txt" in said and "2 with a name" in said, "what is still there at the end was left, all of it")
    for path, text, wanted in PLANTED_NAMES:
        case(bool(fixed_in(path, text)[0]) == wanted, f"a fixed name in {path}: {text.strip()[:70]!r} {'is found' if wanted else 'is none'}")
    print(f"PRIVATE SELFTEST {'FAILED' if wrong else 'PASSED'}: {cases} cases")
    return 1 if wrong else 0

# --- private.fixed_names ----------------------------------------------------------------------------------------------

FOLDERS = ("player/tests", "player/bench", "player/gen")         # where a leftover was found; the rest is private.outside's
SHARED = re.compile(r"(?<![\w./~-])(?:/var)?/tmp(?=/|$)")          # the folder itself, not a name that ends in it
NAME_MADE = re.compile(r"TMPDIR|mkdtemp|mkstemp|XXXXXX")           # beside the folder alone: it is where TMPDIR would be, or a name is made in it
C_STRING = re.compile(r'/\*.*?\*/|//[^\n]*|"((?:[^"\\\n]|\\.)*)"|\'(?:[^\'\\\n]|\\.)*\'', re.S)
SH_WORD = re.compile(r"(?m)^\s*#.*$|((?:/var)?/tmp(?:/[^\s\"';)]*)?)")
# the file, the words of the string, why it may stand there
ALLOWED = [
    ("player/tests/netd_test.py", r"/tmp/", "the daemon's PUT is confined to /tmp/: what is asked of it, inside a folder that mkdtemp made"),
    ("player/tests/syscall_audit.py", r"/tmp/", "lines of a planted trace: text, no file"),
    ("player/tests/checker_test.sh", r"/tmp/(0/|mdj_hold)", "the unit's own paths, inside the emulator"),
    ("player/tests/single_open_test.sh", r"^/tmp$", "it steps into the folder to open a device by a way round: no file is made there"),
]

def strings_of(path, text):
    """(line, string) for each string of a source; a comment and a docstring are none"""
    if path.endswith((".c", ".h")):
        for m in C_STRING.finditer(text):
            if m.group(1) is not None: yield text.count("\n", 0, m.start()) + 1, m.group(1)
    elif path.endswith(".py"):
        tree = ast.parse(text)
        docs = {id(n.value) for n in ast.walk(tree) if isinstance(n, ast.Expr) and isinstance(n.value, ast.Constant)}
        for n in ast.walk(tree):
            if isinstance(n, ast.Constant) and isinstance(n.value, str) and id(n) not in docs: yield n.lineno, n.value
    elif path.endswith(".sh"):
        for m in SH_WORD.finditer(text):
            if m.group(1): yield text.count("\n", 0, m.start()) + 1, m.group(1)

def made_there(lines, line):
    """does this line say that a name is made there, or does the folder stand there for want of a TMPDIR that a line above it asked for?"""
    here = lines[line - 1]
    asked = re.findall(r'(\w+)\s*=\s*getenv\("TMPDIR"\)', "\n".join(lines[max(0, line - 6):line - 1]))
    return NAME_MADE.search(here) or any(re.search(rf"\b{name}\s*\?.*:", here) for name in asked)

def fixed_in(path, text):
    """(the fixed names in this source, the entries of ALLOWED that it needs). The shared folder by itself is one too, unless its line
    says that a name is made there: it is joined to a name somewhere, os.path.join("/tmp", "x"), "%s/x", T=/tmp"""
    lines, found, used = text.split("\n"), [], set()
    for line, s in strings_of(path, text):
        if not SHARED.search(s) or s.endswith("XXXXXX"): continue
        if SHARED.fullmatch(s.rstrip("/")) and made_there(lines, line): continue
        why = next((i for i, (where, words, _why) in enumerate(ALLOWED) if path.startswith(where) and re.search(words, s)), None)
        if why is None: found.append(f"{path}:{line}: \"{s[:80]}\"")
        else: used.add(why)
    return found, used

# (a source, its text, whether it holds a fixed name)
PLANTED_NAMES = [
    ("planted.c", 'FILE*f=fopen("/tmp/planted.txt","w");', True), ("planted.c", 'snprintf(p,sizeof p,"%s/planted","/tmp");', True),
    ("planted.py", 'open(os.path.join("/tmp", "planted.json"), "w")', True), ("planted.py", 'open("/var/tmp/planted.json", "w")', True),
    ("planted.sh", "T=/tmp\necho x > $T/planted\n", True), ("planted.sh", "echo x > /var/tmp/planted\n", True),
    ("planted.c", 'char t[]="/tmp/planted.XXXXXX"; mkstemp(t); /* not /tmp/planted */', False),
    ("planted.py", 'T = os.environ.get("TMPDIR", "/tmp")\nU = tempfile.mkdtemp(dir="/tmp")', False),
    ("planted.sh", 'T="${TMPDIR:-/tmp}"\n# not /tmp/planted\n', False),
    ("planted.c", 'const char *td = getenv("TMPDIR");\nchar p[99];\nsnprintf(p, sizeof p, "%s/x", td && *td ? td : "/tmp");', False),
    ("planted.c", 'const char *td = getenv("TMPDIR");\n(void)td;\nsnprintf(p, sizeof p, "%s/planted", "/tmp");', True)]

def fixed_names():
    found, used = [], set()
    for folder in FOLDERS:
        for f in sorted(os.listdir(os.path.join(ROOT, folder))):
            path = folder + "/" + f
            if not f.endswith((".c", ".h", ".py", ".sh")): continue
            with open(os.path.join(ROOT, path), encoding="utf-8") as h: here = fixed_in(path, h.read())
            found += here[0]
            used |= here[1]
    found += [f"the list allows {ALLOWED[i][0]} {ALLOWED[i][1]!r}, and nothing there needs it any more" for i in range(len(ALLOWED)) if i not in used]
    print("\n".join("  FAIL  " + x for x in found))
    print(f"FIXED NAMES {'FOUND' if found else 'NONE'}: {len(ALLOWED)} allowed, each with its reason")
    return 1 if found else 0

def main(arguments):
    if arguments[:1] == ["--outside"] and len(arguments) >= 3: return outside(arguments[1], arguments[2], arguments[3:] or ["/tmp", "/var/tmp"])
    if arguments[:1] == ["--selftest"] and len(arguments) == 2: return selftest(arguments[1])
    if arguments == ["--fixed-names"]: return fixed_names()
    print(__doc__)
    return 64

if __name__ == "__main__": sys.exit(main(sys.argv[1:]))

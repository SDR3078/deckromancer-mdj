#!/usr/bin/env python3
"""test_gate.py — verify.sh itself, and check.sh, tried on planted checks (the check gate.self): a check that fails says why and keeps its
files, one check runs by itself, no way of running clears an image that a whole run would not, and check.sh overlooks no failure. And the step
of setup.sh that is for check.sh alone.

  test_gate.py WORK        each case one line, then "GATE TESTS PASSED: N cases" (exit 0), or the number that failed (exit 1)

Each case runs a verify.sh made of this tree's own: its head, its functions, its first two checks and its end, with planted
checks between them, in a small tree with tools/gate_checks.py, gate_shell.py, gate_why.py and gate_private.py. The gate VM's lock and its
check are stand-ins there, and the stock file is a small one whose sum is put in its place. Nothing real is built, run or
looked at. FINDINGS Addendum 101."""
import hashlib, os, re, shutil, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
TREE = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir))
sys.path.insert(0, os.path.join(TREE, "tools"))
import gate_checks                                  # (only for its list of what is run by hand)

PINNED = 176
done, wrong = [0], []

def case(holds, what, said=""):
    done[0] += 1
    print(f"  {'ok  ' if holds else 'FAIL'}  {what}")
    if not holds:
        wrong.append(what)
        print("\n".join("        " + l for l in str(said)[-1800:].split("\n")))

class Gate:
    """a small tree with a verify.sh of planted checks"""
    def __init__(self, work, checks, texts=""):
        self.tree = os.path.join(work, "tree")
        shutil.rmtree(self.tree, ignore_errors=True)
        for d in ("tools", "docs", "logs", "player", "tmp", "bin"): os.makedirs(os.path.join(self.tree, d))
        for f in ("gate_checks.py", "gate_shell.py", "gate_why.py", "gate_private.py"): shutil.copy(os.path.join(TREE, "tools", f), os.path.join(self.tree, "tools"))
        os.symlink(os.path.join(TREE, "player", "tests"), os.path.join(self.tree, "player", "tests"))
        self.put("tools/vm_quiet_check.py", "import sys\nsys.exit(0)\n")
        self.room(9000)
        self.put("loadavg", "0.02 0.01 0.00 1/99 7\n")
        self.put("docs/gate-checks.md", texts)
        self.stock = self.put("stock.gci", "a stand-in\n")
        self.export = self.put("export.pdb", "no export: its names are not known\n")
        with open(os.path.join(TREE, "verify.sh"), encoding="utf-8") as f: text = f.read()
        top = text.index("# --- the checks ---")
        planted = text.index("# the lock's own checks come after the stock file's")
        end = text.index("# --- the end ---")
        head = text[:planted]
        for old, new in (("VM_LOCK=/var/lib/mdj-vm/lock VM_WHO=/var/lib/mdj-vm/who", f"VM_LOCK={self.tree}/no-lock VM_WHO={self.tree}/who"),
                         ("LOADAVG=/proc/loadavg", f"LOADAVG={self.tree}/loadavg"),
                         (re.search(r"(?m)^STOCK_SHA=\w+", text).group(0), "STOCK_SHA=" + hashlib.sha256(b"a stand-in\n").hexdigest())):
            assert head.count(old) == 1, old
            head = head.replace(old, new)
        self.verify = self.put("verify.sh", head + checks + "\n" + text[end:])
        assert top < planted < end
    def put(self, path, text):
        path = os.path.join(self.tree, path)
        with open(path, "w", encoding="utf-8") as f: f.write(text)
        return path
    def room(self, megabytes):
        """a stand-in for df: so much is free, whatever this machine has"""
        self.put("bin/df", f"#!/bin/sh\nprintf 'Filesystem 1048576-blocks Used Available Capacity Mounted\\nx 9000 1 {megabytes} 99%% /\\n'\n")
        os.chmod(os.path.join(self.tree, "bin/df"), 0o755)
    def run(self, *options, inputs=True, env=None):
        """(exit code, what it printed, the work folders it left)"""
        given = [self.stock] + [self.export] * 3 if inputs else []
        # (what a caller's shell may hold: other settings, and names that the script uses itself)
        around = {"PATH": os.path.join(self.tree, "bin") + ":" + os.environ["PATH"], "HOME": os.environ.get("HOME", "/"), "TMPDIR": os.path.join(self.tree, "tmp"), "LANG": "en_US.UTF-8",
                  "LC_COLLATE": "en_US.UTF-8", "ASAN_OPTIONS": "exitcode=0", "ONLY": "x", "KEEP": "1", "WANTED": "x", "AT_ONCE": "9", "fails": "0"}
        r = subprocess.run(["bash", self.verify, *options, *given], env=dict(around, **(env or {})), stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True, timeout=300)
        return r.returncode, r.stdout, [d for d in sorted(os.listdir(os.path.join(self.tree, "tmp"))) if d.startswith("gate.")]

GOOD = '''chk one.host "the first" "true"
chk two.host "the second" \\
  "printf 'made\\n' > '$W/made.txt' &&
   grep -q made '$W/made.txt'"
chk three.host "the third" "[ -s '$W/made.txt' ]"
'''

def whole_runs(work):
    g = Gate(work, GOOD)
    code, out, left = g.run()
    case(code == 0 and out.rstrip().split("\n")[-1].startswith("== done: 0 failure(s), 0 skip(s) — no check skipped"), "a run without a failure exits 0", out)
    case(re.search(r"(?m)^  PASS  two\.host: the second \(\d+\.\d s\)$", out), "a check is told by its name, its line and its seconds", out)
    case("the slowest of 5 checks" in out and re.search(r"(?m)^ +\d+\.\d  one\.host$", out), "the slowest checks are told at the end", out)
    case(not left, "the work folder goes after a run without a failure", left)
    case("== 5 checks on the list: 5 ran, 0 refused, 0 without a place in this run ==" in out, "its end holds what ran against --list", out)
    log = g.put("run.txt", out)
    looked = lambda: subprocess.run([sys.executable, "-I", "-B", "tools/gate_checks.py", "--log", log], cwd=g.tree, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    case(looked().returncode == 0, "the log of a whole run holds every check", looked().stdout)
    for what, new, words in (("a PASS line cut out", re.sub(r"(?m)^  PASS  two\.host: .*\n", "", out), "two.host: 0 PASS lines"),
                             ("the line of the account cut out", re.sub(r"(?m)^== \d+ checks on the list: .*\n", "", out), "it has no line, or more than one"),
                             ("a PASS line put in twice", re.sub(r"(?m)^(  PASS  two\.host: .*\n)", r"\1\1", out), "two.host: 2 PASS lines"),
                             ("a check of another script", re.sub(r"(?m)^  PASS  two\.host: ", "  PASS  ten.host: ", out), "ten.host: a PASS line, and the list has no such check")):
        g.put("run.txt", new)
        r = looked()
        case(r.returncode == 1 and words in r.stdout, f"not whole: {what}", r.stdout)
    code, out, left = g.run("--keep")
    case(code == 0 and len(left) == 1 and left[0] in out, "--keep: it stays, and its path is told", out)
    code, out, left = g.run(env={"MDJ_DEV": "1"})
    case(code == 99 and "DEVELOPMENT RUN (MDJ_DEV=1): clears nothing" in out, "a development run never exits 0", out)
    g = Gate(work, GOOD + LOST)
    code, out, _left = g.run()
    case(code == 2 and "  FAIL  lost.host: it is on the list, and this run neither ran it nor gave a reason" in out and "7 checks on the list: 5 ran, 1 refused" in out,
         "a check that neither ran nor was refused by name is a failure of the run", out)
    g = Gate(work, 'chk leaves.behind "a child that holds the pipe" "{ (sleep 30 & ); echo PASSED; } | kept | grep -q PASSED"\n')
    began = time.time()
    code, out, _left = g.run("--only", "leaves.behind", inputs=False)
    case(code == 99 and time.time() - began < 20, "a pipe ends with its reader, also when the program left a child that holds it open", (time.time() - began, out))

# one that a line names, and one whose line stands where nobody comes
LOST = '''if false; then
  chk absent.host "it cannot run" "true"
else need "absent.host: no such machine"; fi
if false; then
  chk lost.host "it cannot run either" "true"
elif false; then need "lost.host: no such machine"; fi
'''

FAILING = '''chk chain.host "a chain" \\
  "true &&
   [ 17 = 18 ] &&
   echo never"
chk quiet.host "a condition that prints nothing" \\
  "echo there > '$W/q.txt' &&
   grep -q absent '$W/q.txt' && true"
chk said.host "a program that says it in a file" \\
  "printf '  ok   one\\n  FAIL the second thing (3, not 4)\\n' > '$W/said.txt'; false"
chk leaves.host "an exit" "exit 7"
chk missing.host "a program that is not there" "'$W/no-such-program' 2>&1 | grep -q never-there"
chk piped.host "a program that says it into a pipe" \
  "printf '  ok   one\n  FAIL the third thing (5, not 6)\n' | kept | grep -q 'ALL PASSED'"
chk refuses.host "a builder that must refuse" \\
  "echo there > '$W/r.txt' &&
   ! grep there '$W/r.txt'"
chk nothing.host "a word that must not be said" "! echo 'DATA RACE here' | kept | grep -q 'DATA RACE'"
chk pinned.host "a checker's last line" "printf 'one\nLIST RIGHT: 3 allowed\n' > '$W/p.txt' && says '$W/p.txt' 'LIST RIGHT: 2 allowed'"
chk after.host "one behind them" "true"
'''

def failures(work):
    g = Gate(work, FAILING)
    code, out, left = g.run()
    # (without an export, whose names would have to be known before a line is shown: own_settings has that case)
    told = dict(re.findall(r"(?ms)^  FAIL  (\w+)\.host: .*?$\n(.*?)(?=^  \w|^$)", g.run("--only", "*.host", inputs=False)[1]))
    case(code == 9 and "== done: 9 failure(s), 0 skip(s) — clears nothing ==" in out, "the exit code is the number of failures", out)
    case("[ 17 = 18 ]" in told.get("chain", "").replace("'", "") and "never" not in told.get("chain", ""), "of a chain the condition that failed is named, its values filled in", told)
    case("grep -q absent $W/q.txt" in told.get("quiet", ""), "also one that prints nothing", told)
    from_file = told.get("said", "").split("in $W/said.txt:")[-1]
    case("FAIL the second thing (3, not 4)" in from_file and "ok   one" not in from_file, "what a program wrote into a file is shown, the lines that say what is wrong", told)
    case("exit code 7" in told.get("leaves", "") and "PASS  after.host" in out, "an exit in a check ends that check, not the run", out)
    case("$W/no-such-program" in told.get("missing", ""), "a program whose words went into a pipe is named", told)
    steps, _, said = told.get("piped", "").partition("the program before the pipe said:\n")
    case("grep -q 'ALL PASSED'" in steps and "tee " not in steps and "FAIL the third thing (5, not 6)" in said and "ok   one" not in said,
         "what a program said into a pipe is shown", told)
    case("grep there $W/r.txt\n              ^ this step had to fail, and it did not" in told.get("refuses", ""), "a step that had to fail is said to be one", told)
    # (the shell tells the two ends of a pipe in either order)
    case(re.search(r"(?:grep -q|echo) 'DATA RACE.*'\n              \^ this pipe had to fail, and it did not", told.get("nothing", "")) and told.get("chain", "").count("had to fail") == 0, "at the end of a pipe too, and no other step is", told)
    case("it ends with:  LIST RIGHT: 3 allowed" in told.get("pinned", "") and "pinned here:   LIST RIGHT: 2 allowed" in told.get("pinned", ""), "a list that grew: what the checker says, and what is pinned", told)
    # (this run had an export that is not the pinned one)
    case("grep -q absent '$W/q.txt'   (its values are not shown)" in out and "the export is not the pinned one, so nobody can tell which" in out and "in $W/said.txt:" not in out,
         "with an export whose names nobody knows the reason stays, in the script's own words", out)
    case(len(left) == 1 and f"the work folder stays: {g.tree}/tmp/{left[0]}" in out, "after a failure the work folder stays, and its path is told", out)
    folder = os.path.join(g.tree, "tmp", left[0]) if left else ""
    case(all(os.path.exists(os.path.join(folder, p)) for p in ("said.txt", "checks/said.host/steps.txt", "checks/said.host/out.txt", "checks/chain.host/code")), "with what the check wrote and its steps", left)
    g = Gate(work, 'chk long.host "many steps" "for i in \\$(seq 90000); do : a step that says nothing and is told all the same; done; [ 17 = 18 ]"\n')
    case("[ 17 = 18 ]" in g.run("--only", "long.host", inputs=False)[1].replace("'", ""), "after thousands of steps the last ones are still the ones shown", "")
    g = Gate(work, """chk lost.host "one whose result is gone" "rm -r '$W/checks/lost.host'"\n""")
    code, out, _left = g.run("--only", "lost.host", inputs=False)
    case(code == 1 and re.search(r"(?m)^  FAIL  lost\.host: one whose result is gone: its result could not be written into \S+, which has \d+ MB free$", out),
         "a check whose result cannot be written down fails, and says that", out)
    many = "".join(f'chk many.n{i} "one" "false"\n' for i in range(256))
    g = Gate(work, many.replace('"false"', '"exit 1"'))
    g.put("tools/gate_why.py", "")
    code, out, _left = g.run()
    case(code == 98 and "== done: 256 failure(s)" in out, "256 failures do not read as exit code 0", (code, out[-300:]))

ALONE = '''chk made.build "it builds" "echo x > '$W/made.txt'"
chk bad.host "it fails" "false"
section "another section"
chk user.host "it uses what was built" "grep -qx x '$W/made.txt'"
for t in ear eye_test; do
  chk "${t%_test}.loop" "one of a loop: $t" "echo $t > '$W/$t.loop'"
done
chk reads.host "it reads a loop's file" "[ -s '$W/eye_test.loop' ]"
chk cut.host "a loop that cuts its words" "for b in 1:ear 2:eye_test; do k=\\${b%%:*}; p=\\${b#*:}; cp '$W/'\\$p.loop '$W/cut'\\$k\\$p; done; [ -s '$W/cut2eye_test' ]"
chk loops.host "it reads them in a loop" "for f in ear \\$([ 1 = 1 ] && echo eye_test); do [ -s '$W/'\\$f.loop ] || exit 1; done"
chk folder.host "a folder with something in it" "mkdir -p '$W/folder' && echo x > '$W/folder/x'"
chk wiped.host "the same name, made anew" "rm -rf '$W/folder' && mkdir -p '$W/folder' && ls '$W/folder'"
chk partly.host "a part of it made anew" "rm -rf '$W/folder/y' && grep -q x '$W/folder/x'"
# needs: made.build
chk told.host "it says what it needs" "ls '$W'/ma*"
twice() {   # FILE NAME: a function of two checks
  cp "$1" "$W/twice_$2.txt"
}
chk twice.host "a function of its own" "twice '$W/made.txt' host"
chk twice.x32 "the same with other words" "twice '$W/ear.loop' x32"
once() {   # KIND TEST: what the function below made
  local d="$W/$2.$1"
  build "$1" "$2" || {
    return 1
  }
  [ -s "$d/copy" ]
}
build() {   # KIND TEST: it names its words
  local kind=$1 test=$2 d="$W/$2.$1"
  mkdir -p "$d" && cp "$W/$test.loop" "$d/copy"
}
chk once.arm "a function that calls another" "once arm ear"
odd() {   # shapes that a reader of the script has to get past: after them a check stands by itself again
  case $1 in
    a|b) echo one ;;
    *) echo two ;;
  esac || return 1
  while read -r x; do echo "$x"; done <<'WORDS'
case in here; do not read me
WORDS
  for ((i = 0; i < 2; i++)); do [ "${1//a/b}" = b ] && { return 0; }; done
}
chk odd.host "behind a function of odd shapes" "odd a | kept | grep -q one"
if [ -n "${CK_BUSYBOX_ROOT:-}" ]; then
  chk stock.busybox "only with another BusyBox" "true"
fi
if false; then
  chk absent.arm "it cannot run" "true"
else need "absent.arm: no such machine"; fi
if false; then
  chk other.arm "nobody asked for it" "true"
else need "other.arm: another machine"; fi
'''

def by_name(work):
    g = Gate(work, ALONE)
    ran = lambda out: re.findall(r"(?m)^  (?:PASS|FAIL)  ([\w.]+):", out)
    code, out, left = g.run("--only", "user.host", inputs=False)
    case(ran(out) == ["made.build", "user.host"], "--only runs the check and what it needs built, without the inputs", out)
    case(code == 99, "it never exits 0", (code, out))
    case(not re.search(r"(?m)^== done: 0 failure\(s\), 0 skip\(s\)", out) and "clears nothing" in out.rstrip().split("\n")[-1], "its last line is not that of a run that release/finish_release.sh accepts", out)
    case("== another section ==" in out and "== 0." in out and not left, "only the sections it runs in are told", out)
    case(ran(g.run("--only", "reads.host", inputs=False)[1]) == ["eye.loop", "reads.host"], "a file whose name a loop makes is found", "")
    case(ran(g.run("--only", "cut.host", inputs=False)[1]) == ["ear.loop", "eye.loop", "cut.host"], "files whose names a loop cuts out of its words and joins", "")
    case(ran(g.run("--only", "loops.host", inputs=False)[1]) == ["ear.loop", "eye.loop", "loops.host"], "files that a loop puts together, one of them behind a test", "")
    case(ran(g.run("--only", "wiped.host", inputs=False)[1]) == ["wiped.host"], "what a check deletes first is no need of its", "")
    case(ran(g.run("--only", "partly.host", inputs=False)[1]) == ["folder.host", "partly.host"], "the folder is one, when only a part of it is deleted", "")
    case(ran(g.run("--only", "told.host", inputs=False)[1]) == ["made.build", "told.host"], "a need that a comment names", "")
    case(ran(g.run("--only", "twice.x32", inputs=False)[1]) == ["ear.loop", "twice.x32"], "what a function that it calls needs, and not what another call of it needs", "")
    case(ran(g.run("--only", "once.arm", inputs=False)[1]) == ["ear.loop", "once.arm"], "what a function needs that another one calls, by the names it gives its words", "")
    case(ran(g.run("--only", "odd.host", inputs=False)[1]) == ["odd.host"], "a check behind a function with a case, a here-document and a counting loop is seen and runs", "")
    case(ran(g.run("--only", "*.loop", "--only", "made.build", inputs=False)[1]) == ["made.build", "ear.loop", "eye.loop"], "several names, and a pattern", "")
    code, out, _left = g.run("--only", "stock.*")
    case(code == 99 and ran(out) == ["stock.image", "stock.export"], "a pattern does not ask for a check that has no place in this call", out)
    code, out, left = g.run("--only", "bad.host", inputs=False)
    case(code == 1 and len(left) == 1, "a failure counts there too, and keeps its files", (code, out))
    code, out, _left = g.run("--only", "absent.arm", inputs=False)
    case(code == 1 and "FAIL  absent.arm: asked for or needed, and it did not run" in out and "absent.arm: no such machine" in out and "another machine" not in out,
         "one that cannot run here is a failure, with its own reason and no other's", out)
    case("skip" not in out.split("==")[0] and "no such machine" not in g.run("--only", "user.host", inputs=False)[1], "what was not asked for says nothing", out)
    for options, words in ((["--only", "nobody"], "no check is called"), (["--only"], "takes the name"), (["--fast"], "no option --fast")):
        code, out, _left = g.run(*options, inputs=False)
        case(code == 75 and words in out and out.rstrip().split("\n")[-1].startswith("== refused: ") and not ran(out), f"{' '.join(options)}: refused, no check ran", out)
    for behind, words in ((["--only", "user.host"], "--only stands behind the inputs"), (["a fifth"], "5 inputs, and a run takes four")):
        r = subprocess.run(["bash", g.verify, g.stock, g.export, g.export, g.export, *behind], env={"PATH": os.environ["PATH"], "TMPDIR": os.path.join(g.tree, "tmp")},
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
        case(r.returncode == 75 and words in r.stdout and not ran(r.stdout), f"the four inputs, then {' '.join(behind)}: refused, not overlooked", r.stdout[-300:])
    code, out, _left = g.run("--list", inputs=False, env={"MDJ_CLEAR": "player"})
    case(code == 99 and all(n in out for n in ("made.build", "eye.loop", "it uses what was built", "another section")), "--list tells the checks", out)
    case(re.findall(r"(?m)^  ([\w.]+) ", g.run("--list", "uses", inputs=False)[1]) == ["user.host"], "--list WORD those with the word", "")

MACHINE = '''# has to have: root, qemu
chk made.host "it makes device nodes" "echo x > '$W/made.txt'"
chk uses.host "it uses what was made" "grep -q x '$W/made.txt'"
if [ "$(beat_priority)" = granted ]; then
  chk prio.host "it asks the kernel for a priority" "true"
else need "prio.host: this kernel gives none"; fi
chk whole.host "the tree is as it was" "cmp '$W/tree.before' '$W/tree.after'"
'''

def by_machine(work):
    """what --list says that the computer must have: check.sh leaves out by these words what cannot run where it is"""
    out = Gate(work, MACHINE).run("--list", inputs=False)[1]
    needs = dict(re.findall(r"(?m)^  (\w+)\.host .*?(?:  \[([^\]]*)\])?$", out))
    case(needs.get("made") == "root, qemu", "--list has what a comment above a check says that the computer must have", out)
    case(needs.get("uses") == "root, qemu", "also for a check that needs that one", out)
    case(needs.get("prio") == "real-time priority", "and what the condition asks for that a check stands under", out)
    case(needs.get("whole") == "", "a file that the script itself writes before the first check is no other check's", out)

# for check.sh, which tells the checks of its quick part by name
ONE_COMMAND = '''chk good.host "one that passes" "true"
chk unsteady.host "one that fails the first time" "[ -e '$W/../seen' ] || { : > '$W/../seen'; false; }"
chk theirs.host "one that takes the export" "[ -s '$PDB' ]"
chk image.host "one that takes Gemini's file" "[ -s '$ORIG' ]"
chk slow.host "one that took long in the last release run" "true"
chk good.x32 "the first one in another build" "true"
chk screens.pc "one that is in the quick part though it is slow" "true"
chk deck_check.host "another" "true"
chk lockalloc.calls "one that needs a slow one" "true"
chk settings.host "a third" "true"
chk lockalloc.pause "another" "true"
'''
LAST_RUN = "  PASS  slow.host: x (31.4 s)\n  PASS  good.host: x (0.0 s)\n  PASS  screens.pc: x (9.0 s)\n"

def one_command(work):
    """check.sh: what can run here runs, what fails is told, and the rest is named with its reason"""
    def small_tree(checks):
        g = Gate(work, checks)
        g.put("logs/verify_addon.txt", LAST_RUN)
        os.chmod(g.verify, 0o755)
        with open(os.path.join(TREE, "check.sh"), encoding="utf-8") as f: g.verify = g.put("check.sh", f.read())      # (what run() starts)
        return g
    left = lambda g: [d for d in os.listdir(os.path.join(g.tree, "tmp")) if d.startswith("check.")]
    ran = lambda out: re.findall(r"(?m)^  (?:PASS|FAIL)  ([\w.]+):", out)
    g = small_tree(ONE_COMMAND)
    code, out, _left = g.run(inputs=False)
    case(code == 0 and "== check.sh: 9 checks ran, 0 failed, 1 failed first and passed alone ==" in out and "failed first and passed by itself: unsteady.host" in out,
         "check.sh: one that fails and then passes by itself is told, and no failure", out)
    case("theirs.host" not in ran(out) and "image.host" not in ran(out) and "     2  need the export\n" in out and "     2  need Gemini's file\n" in out and "This clears nothing" in out,
         "what nobody else can run is left out with its reason, and it says that it clears nothing", out)
    case(not left(g), "its folder goes", left(g))
    code, out, _left = g.run("--list", inputs=False)
    case(code == 0 and not ran(out) and "good.host" in out.split("left out")[0] and "theirs.host" in out.split("left out")[1], "--list names both kinds and runs nothing", out)
    code, out, _left = g.run("--quick", inputs=False)
    case(sorted(set(ran(out))) == ["deck_check.host", "good.host", "screens.pc", "unsteady.host"], "--quick: the quick ones, each in one build, and the two that it names", out)
    g = small_tree(ONE_COMMAND + 'chk bad.host "one that fails" "false"\n')
    code, out, _left = g.run(inputs=False)
    case(code == 1 and "10 checks ran, 1 failed, 1 failed first and passed alone ==" in out and "\n  failed: bad.host\n" in out and len(left(g)) == 1 and left(g)[0] in out, "a failure is told by its name, with exit code 1, and its files stay", out)
    g = small_tree(ONE_COMMAND + 'fail "something of the gate itself"\n')
    code, out, _left = g.run(inputs=False)
    case(code == 1 and "0 failed, 1 failed first and passed alone, and the gate counts a failure that is no check's ==" in out and len(left(g)) == 1,
         "a failure that the gate counts and tells without a check's name is one here too", out)
    g = small_tree(ONE_COMMAND + 'chk bad.host "one that fails" "false"\n')
    # (a list that breaks off behind the five that the quick part names)
    path = os.path.join(g.tree, "tools", "gate_checks.py")
    with open(path, encoding="utf-8") as f: text = f.read()
    said = '        print(f"  {c.name:28s} {plain(c.title)}" + (f"  [{need}]" if need else ""))\n'
    assert text.count(said) == 1
    g.put("tools/gate_checks.py", text.replace(said, said + '        if c.name == "lockalloc.pause": raise RuntimeError("no further")\n'))
    code, out, _left = g.run(inputs=False)
    case(code == 2 and out.rstrip().split("\n")[-1].startswith("check.sh: verify.sh --list broke off") and not ran(out), "a list that breaks off on the way: nothing runs", out)
    g = small_tree(ONE_COMMAND)
    # (a df that has too little room as soon as the first run has left its folder)
    g.put("bin/df", """#!/bin/sh
[ "$(ls -d "$(dirname "$2")"/gate.* | wc -l)" -gt 1 ] && free=999 || free=9000
printf 'Filesystem 1048576-blocks Used Available Capacity Mounted\\nx 9000 1 %s 99%% /\\n' $free
""")
    code, out, _left = g.run(inputs=False)
    case(code == 1 and "== refused: 999 MB are free" in out and "the first result stands" in out and "\n  failed: unsteady.host\n" in out,
         "a second round that the gate refuses takes no failure away", out)
    g.room(9000)
    g.put("tools/vm_quiet_check.py", "import sys\nsys.exit(75)\n")
    code, out, _left = g.run(inputs=False)
    case(code == 2 and "== refused" in out and out.rstrip().split("\n")[-1].startswith("check.sh: the run broke off"), "a first one that it refuses is no pass", out)
    g.room(1500)
    before = left(g)
    code, out, _left = g.run("--quick", inputs=False)
    case(code == 2 and re.search(r"check\.sh: 1500 MB are free in \S+, and this run needs \d+ ", out) and not ran(out) and left(g) == before,
         "without the room for both rounds nothing runs", out)
    for options, words in ((["--fast"], "no option --fast"), (["nowhere.gci"], "nowhere.gci is not there"), (["--quick", g.stock], "--quick takes no file")):
        code, out, _left = g.run(*options, inputs=False)
        case(code == 2 and words in out and not ran(out), f"check.sh {' '.join(os.path.basename(o) for o in options)}: nothing runs", out)
    g = small_tree(ONE_COMMAND.replace("chk screens.pc", "chk screens.of_old"))
    code, out, _left = g.run("--quick", inputs=False)
    case(code == 2 and "the quick part names screens.pc" in out, "a check of the quick part that has another name now is no silent gap", out)

def fonts_at_home(work):
    """setup.sh's last step, its lines alone: the fonts and clang-format into the home of whoever called sudo, where check.sh looks for them"""
    with open(os.path.join(TREE, "setup.sh"), encoding="utf-8") as f: text = f.read()
    step = text[text.index("# ... and in the home of whoever called sudo"):text.index('echo "toolchain ready')]
    who = os.getuid() or 65534                      # (root's own home is not meant: as root the test takes nobody's number)
    home, cache, fonts, tools = (os.path.join(work, d) for d in ("home", "home/.cache", "fonts", "bin"))
    for folder in (fonts, tools): shutil.rmtree(folder, ignore_errors=True)
    both = ("spleen-2.1.0/a.bdf", "clang-format-22.1.8/clang-format")
    for file in both:
        os.makedirs(os.path.dirname(os.path.join(fonts, file)))
        with open(os.path.join(fonts, file), "w") as f: f.write("x\n")
    os.mkdir(tools)
    with open(os.path.join(tools, "getent"), "w") as f: f.write(f"#!/bin/sh\necho 'x:x:1:1::{home}:/bin/sh'\n")
    os.chmod(os.path.join(tools, "getent"), 0o755)
    def after(mode):
        """the mode of ~/.cache after the step, whose the fonts' folder is, and whether they are there; in a home whose ~/.cache had that mode, None: that had none"""
        shutil.rmtree(home, ignore_errors=True); os.mkdir(home)
        if mode is not None: os.mkdir(cache); os.chmod(cache, mode)
        r = subprocess.run(["bash", "-e", "-c", step], env={"PATH": tools + ":" + os.environ["PATH"], "SUDO_USER": str(who), "C": fonts}, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode or r.stdout: return r.stdout
        return os.stat(cache).st_mode & 0o777, os.stat(cache + "/mdj").st_uid, all(os.path.isfile(f"{cache}/mdj/{file}") for file in both)
    said = after(None)
    case(said == (0o700, who, True), "setup.sh: a home without ~/.cache gets one that is private, with the fonts and clang-format in it", said)
    said = [after(mode) for mode in (0o700, 0o750, 0o755)]
    case(said == [(mode, who, True) for mode in (0o700, 0o750, 0o755)], "one that is there keeps its mode", said)
    for folder in (home, fonts, tools): shutil.rmtree(folder)

CANNOT = '''need "a.arm: what SAFETY relies on"
pskip "b.real: a player check"
chk c.host "one" "true"
'''

def refusals(work):
    g = Gate(work, CANNOT)
    code, out, _left = g.run()
    case(code == 1 and "FAIL  a.arm" in out and "skip  b.real" in out, "what SAFETY relies on and cannot run fails a release run; a player check is skipped", out)
    code, out, _left = g.run(env={"MDJ_CLEAR": "player"})
    case(code == 2 and "FAIL  b.real" in out, "with MDJ_CLEAR=player it fails too", out)
    code, out, _left = g.run(env={"MDJ_DEV": "1", "MDJ_CLEAR": "player"})
    case(code == 99 and out.count("  skip  ") == 2, "a development run skips both", out)
    g = Gate(work, GOOD)
    g.room(999)
    for options in ([], ["--only", "one.host"]):
        code, out, left = g.run(*options)
        case(code == 75 and re.search(r"== refused: 999 MB are free in \S+, and this run needs \d+ .*: no check ran ==$", out.rstrip()) and not left,
             f"no room for the work folder{' of ' + options[1] if options else ''}: refused, no check ran", out)
    g.room(1001)
    case(g.run("--only", "one.host")[0] == 99, "one check needs less room than a whole run", "")
    g.room(9000)
    for name, words in (("stock", "is not Gemini's stock 6.10 file: stopping here"), ("export", "is missing: stopping here")):
        keep = getattr(g, name)
        setattr(g, name, os.path.join(g.tree, "not-there"))
        code, out, left = g.run()
        case(code == 1 and words in out.rstrip().split("\n")[-1] and "one.host" not in out and not left, f"a missing {name} ends the run at once with exit code 1", out)
        code, out, _left = g.run(env={"MDJ_DEV": "1"})
        case(code == 1, "in a development run too", out)
        setattr(g, name, keep)

SIDE = '''chk before.host "before" "true"
side_by_side 1
chk slow.host "the slow one" "date +%s%N > '$W/slow.began'; sleep 1; date +%s%N > '$W/slow.ended'"
chk bad.host "the bad one" "false"
chk quick.host "the quick one" "date +%s%N > '$W/quick.began'"
one_by_one
chk after.host "after" "[ -s '$W/slow.ended' ] && [ \\$(cat '$W/quick.began') -lt \\$(cat '$W/slow.ended') ]"
'''

def side_by_side(work):
    g = Gate(work, SIDE)
    code, out, _left = g.run()
    names = re.findall(r"(?m)^  (PASS|FAIL)  (\w+)\.host:", out)
    last = "FAIL" if len(os.sched_getaffinity(0)) == 1 else "PASS"              # (on one processor nothing runs side by side, and that is seen)
    case(names == [("PASS", "before"), ("PASS", "slow"), ("FAIL", "bad"), ("PASS", "quick"), (last, "after")], "checks side by side are told in their order, a failure among them", out)
    case(code == 1 + (last == "FAIL"), "the failure among them counts", (code, out))
    g = Gate(work, SIDE.split("one_by_one")[0])
    code, out, _left = g.run()
    case(code == 1 and "FAIL  bad.host" in out and "PASS  quick.host" in out and "== done: 1 failure(s)" in out, "a group that nobody closed is told and counted all the same", out)
    g = Gate(work, SIDE.replace("side_by_side 1", "side_by_side 99999999").replace("-lt", "-gt"))
    code, out, _left = g.run()
    case(re.search(r"PASS  after\.host", out), "without the memory for two they run one after the other", out)

PORT = '''chk port.host "a port for two seconds" "python3 -I -c 'import socket, time; s = socket.create_server((\\"127.0.0.1\\", 45617)); time.sleep(2)'"
'''

def beside_others(work):
    """another run on the same machine, and a machine that has much else to do"""
    own = subprocess.run(["unshare", "--net", "true"], stderr=subprocess.DEVNULL).returncode == 0
    with ThreadPoolExecutor(2) as pool: both = list(pool.map(lambda i: Gate(os.path.join(work, i), PORT).run(), ("a", "b")))
    case(not own or [code for code, _out, _left in both] == [0, 0], "two runs at once open the same port, each in a network of its own (without root: not asked)", both)
    g = Gate(work, 'chk late.host "late" "false"\n')
    case("this machine was busy" not in g.run()[1], "a check fails on a quiet machine: no word of that")
    g.put("loadavg", "99999.31 1.00 1.00 9/999 7\n")
    out = g.run()[1]
    case("this machine was busy: a load of 99999.31 on " in out and "(--only late.host)" in out, "on a busy one it is said, and how to ask that check again by itself", out)

SETTINGS = '''chk own.locale "the C locale" "[ \\"\\$LC_ALL\\" = C ] && [ \\"\\$(printf 'b\\na\\nB\\n' | sort | tr -d '\\n')\\" = Bab ]"
chk own.folder "a temporary folder inside the run's" "case \\"\\$(mktemp)\\" in '$W/tmp/'*) ;; *) false ;; esac"
chk own.options "no sanitizer option" "[ -z \\"\\${ASAN_OPTIONS+x}\\" ]"
chk own.signals "SIGPIPE and SIGXFSZ as the unit has them" "[ \\$((0x\\$(sed -n 's/^SigIgn:[^0-9a-f]*//p' /proc/self/status) & 0x1001000)) = 0 ]"
measured() { figure "17 things"; [ 17 -le 20 ]; }
chk own.figure "a measured one" "measured"
chk own.private "a line that may name the library" "cat '$PDB'; false"
'''

def own_settings(work):
    g = Gate(work, SETTINGS)
    code, out, _left = g.run()
    for name, what in (("locale", "the run has its own locale, whatever the caller's"), ("folder", "what a program calls the temporary folder lies in the run's own"), ("options", "no sanitizer option of the caller's gets in"),
                       ("signals", "a program is ended by a connection that the other side has closed, as on the unit: the step into the run's own network leaves no signal ignored")):
        case(f"PASS  own.{name}" in out, what, out)
    case(re.search(r"PASS  own\.figure: a measured one: 17 things \(", out), "a measured figure stands in the line", out)
    case("no export: its names" not in out and "1 line(s) of out.txt are not shown" in out and "cat '$PDB'   (its values are not shown)" in out, "with an export whose names are not known no line of a program is shown, only counted", out)

TURNS = '''for k in host arm; do
  if [ $k != arm ] || [ $QEMU_OK = 1 ]; then
    chk "turn.$k" "one of a loop ($k)" "true"
  else
    need "turn.arm: no such machine"
  fi
done
'''

NAMES = {
    "a name used twice": (lambda c, t: (c + 'chk one.host "again" "true"\n', t), "one.host: used by 2 checks"),
    "a check without a text": (lambda c, t: (c, t.replace("### two.host\nit does\n", "")), "two.host: no text"),
    "a text without a check": (lambda c, t: (c, t + "### gone.host\nit was\n"), "gone.host is no check's name"),
    "a text that calls a check by a name of before": (lambda c, t: (c, t.replace("### two.host\nit does\n", "### two.host\nit does what one.sim and x/one.txt do, one.host too\n")),
        "docs/gate-checks.md: it calls a check one.sim, and none has that name"),
    "a name of another form": (lambda c, t: (c + 'chk Four "x" "true"\n', t + "### Four\nx\n"), "Four: a name is SUBJECT.VARIANT"),
    "a program run before it is built": (lambda c, t: (c.replace('chk one.host "the first" "true"', 'chk one.host "the first" "\'$W/prog\' x"') + 'chk p.build "b" "gcc -o \'$W/prog\' a.c"\n', t + "### p.build\nx\n"), "one.host: it reads $W/prog"),
    "a check that takes the name of another's file for its folder": (lambda c, t: (c + 'own() {\n  local how=$1 dir="$W/$1.txt"\n  python3 x.py "$dir"\n}\nchk four.host "x" "own made"\n', t + "### four.host\nx\n"),
        "four.host: it takes the name $W/made.txt for its own, and two.host makes a file of that name"),
    "and one that uses it as a folder outright": (lambda c, t: (c + 'chk four.host "x" "ls \'$W/made.txt/a\'"\n', t + "### four.host\nx\n"), "four.host: it takes the name $W/made.txt for its own"),
    "a check that calls a function which is gone": (lambda c, t: (c + 'chk four.host "x" "gone64 $W/made.txt 3"\n', t + "### four.host\nx\n"), "four.host: it calls gone64, which is no function of verify.sh"),
    "and a function that calls one": (lambda c, t: (c + 'own() {\n  cat "$1" > /dev/null\n  gone64 "$1"\n}\nchk four.host "x" "own $W/made.txt"\n', t + "### four.host\nx\n"),
        ", in own(): it calls gone64, which is no function of verify.sh"),
    "a file whose name nobody can follow": (lambda c, t: (c.replace('"the third" "', '"the third" "for f in \\$(cat list); do [ -s \'$W/\'\\$f ]; done && '), t), "three.host: it uses $W/$f..., a name that --only cannot follow"),
    "a program whose words are lost in a pipe": (lambda c, t: (c.replace('"the third" "', '"the third" "python3 -I x.py | grep -q y && '), t), "three.host: what a program says is lost"),
    "a check that a condition leaves out without a word": (lambda c, t: (c + 'if [ -d /nowhere ]; then\n  chk four.host "it may be missing" "true"\nfi\n', t + "### four.host\nx\n"),
        "four.host: it stands under a condition, and no `need` or `pskip` line names it"),
    "a check in an arm of a case": (lambda c, t: (c + 'case x in\n  y)\n    chk four.host "x" "true"\n    ;;\nesac\n', t + "### four.host\nx\n"), "four.host: it stands in a case"),
    "a check in a while loop": (lambda c, t: (c + 'while read -r x; do\n  chk four.host "x" "true"\ndone < /dev/null\n', t + "### four.host\nx\n"), "four.host: it stands in a while"),
    "a check in a function": (lambda c, t: (c + 'more() {\n  chk four.host "x" "true"\n}\n', t + "### four.host\nx\n"), "four.host: it stands in a function"),
    "a check in a loop over what only the run knows": (lambda c, t: (c + 'for x in $NOTHING; do\n  chk four.host "x" "true"\ndone\n', t + "### four.host\nx\n"), "four.host: it stands in a for whose turns"),
    "a check behind the && of the line before": (lambda c, t: (c + '[ -d /nowhere ] && \\\nchk four.host "x" "true"\n', t + "### four.host\nx\n"), "four.host: a check begins its line, and nothing before it decides"),
    "a check in the braces of a condition": (lambda c, t: (c + '[ -d /nowhere ] && {\n  chk four.host "x" "true"\n}\n', t + "### four.host\nx\n"), "four.host: it stands in a {"),
    "a check that is text of a here-document": (lambda c, t: (c + 'cat > /dev/null <<XX\nchk four.host "x" "true"\nXX\n', t + "### four.host\nx\n"), "four.host is no check's name"),
    "a need that is a comment": (lambda c, t: (c + 'if [ -d /nowhere ]; then\n  chk four.host "x" "true"\nfi   # need "four.host: gone"\n', t + "### four.host\nx\n"), "four.host: it stands under a condition"),
    "a check of the form up to release A63": (lambda c, t: (c + '[ -d / ] && chk "a long title" "false"\n', t), "holds a check without a name"),
    "a verdict that is not a check's": (lambda c, t: (c + 'pass "by hand"\n', t), "says `pass` by itself"),
    "a check whose last step cannot fail": (lambda c, t: (c + 'chk four.host "x" "false || true"\n', t + "### four.host\nx\n"), "four.host: its last step, `true`, cannot fail"),
    "a turn of a loop that is left out without a word": (lambda c, t: (c + TURNS.replace("turn.arm:", "one:"), t + "### turn.$k\nx\n"),
        "turn.arm: it stands under a condition, and no `need` or `pskip` line names it"),
    "a check behind a condition on its own line": (lambda c, t: (c + '[ -d /nowhere ] && chk four.host "it may be missing" "true"\n', t), "four.host: a check begins its line"),
    "a need that is no check's name": (lambda c, t: ("# needs: nobody.host\n" + c, t), "'# needs: nobody.host' is no check's name"),
    "a word for the computer that nobody knows": (lambda c, t: ("# has to have: rot\n" + c, t), "one.host: '# has to have: rot' is none of the words"),
}

def names(work):
    texts = "".join(f"### {n}\nit does\n" for n in ("stock.image", "stock.export", "one.host", "two.host", "three.host"))
    def said(checks, t):
        g = Gate(work, checks, t)
        os.remove(os.path.join(g.tree, "player", "tests"))
        r = subprocess.run([sys.executable, "-I", "-B", "tools/gate_checks.py", "--check"], cwd=g.tree, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        return r.returncode, r.stdout, g
    code, out, g = said(GOOD, texts)
    case(code == 0 and "5 checks, 5 texts, 0 wrong\nGATE NAMES RIGHT: 3 checks may be left out without a word, 2 line numbers stay" in out, "names and texts in step pass", out)
    code, out, g = said(GOOD + TURNS, texts + "### turn.$k\nx\n")
    case(code == 0 and "7 checks, 6 texts, 0 wrong" in out, "a loop of which one turn may be left out, and says so: right", out)
    for what, (change, words) in NAMES.items():
        code, out, _g = said(*change(GOOD, texts))
        case(code == 1 and words in out, f"found: {what}", out)
    g = said(GOOD, texts)[2]
    for path, line in (("README.md", "as leg %d shows" % 118), ("player/x.c", "/* verify.sh's l.%d */" % 157)):   # (whole they would be found here)
        g.put(path, line + "\n")
        r = subprocess.run([sys.executable, "-I", "-B", "tools/gate_checks.py", "--check"], cwd=g.tree, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        case(r.returncode == 1 and f"{path}: a check or a line called by a number" in r.stdout, f"found: a line number for a name in {path}", r.stdout)
        os.remove(os.path.join(g.tree, path))
    for path, line, found in (("README.md", "as `one.sim` shows", "one.sim"), ("player/x.c", "/* the check nobody.arm */", "nobody.arm"), ("README.md", "`one.host`, `t*.host`, `one.txt`", "")):
        g.put(path, line + "\n")
        r = subprocess.run([sys.executable, "-I", "-B", "tools/gate_checks.py", "--check"], cwd=g.tree, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        case(r.returncode == bool(found) and (not found or f"{path}: it calls a check {found}, and none has that name" in r.stdout),
             f"found: a name that is no check's in {path}" if found else "names that are, a pattern and a file's name pass", r.stdout)
        os.remove(os.path.join(g.tree, path))

def tests_and_release(work):
    def said(g, mode):
        r = subprocess.run([sys.executable, "-I", "-B", "tools/gate_checks.py", mode], cwd=g.tree, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        return r.returncode, r.stdout
    g = Gate(work, GOOD + 'chk run.host "a test" "gcc -o \'$W/a\' tests/a_test.c && \'$W/a\' tests/testdata/some/*.txt"\n')
    os.remove(os.path.join(g.tree, "player", "tests"))
    os.makedirs(os.path.join(g.tree, "player/tests/testdata/some"))
    g.put("player/tests/a_test.c", '/* like b_test.c */\n#include "a_part.h"\n')
    g.put("player/tests/a_part.h", "")
    g.put("player/tests/testdata/some/one.txt", "")
    for f in gate_checks.BY_HAND:
        os.makedirs(os.path.dirname(os.path.join(g.tree, f)), exist_ok=True)
        g.put(f, "")
    code, out = said(g, "--tests")
    case(code == 0, "every test run, its part and its folder of data named: right", out)
    g.put("player/tests/b_test.c", "int main(void){ return 0; }\n")
    code, out = said(g, "--tests")
    case(code == 1 and "player/tests/b_test.c: nothing the gate runs" in out and out.count("FAIL") == 1, "found: a test that is only mentioned in a comment", out)
    for what, check in (("a test that is built and never run", "gcc -o '$W/b' tests/b_test.c"), ("a test that is only named in an echo", "echo b_test.c > '$W/list'")):
        text = open(g.verify).read()
        g.put("verify.sh", text.replace("\n# --- the end ---", f'\nchk b.host "b" "{check}"\n# --- the end ---'))
        code, out = said(g, "--tests")
        case(code == 1 and "player/tests/b_test.c: " in out and out.count("FAIL") == 1, f"found: {what}", out)
        g.put("verify.sh", text)
    g.put("tools/test_other.py", "")
    code, out = said(g, "--tests")
    case(code == 1 and "tools/test_other.py: its name says that it is a test, and no check runs it" in out, "found: a test in another folder that nothing runs", out)
    os.remove(os.path.join(g.tree, "tools/test_other.py"))
    os.makedirs(os.path.join(g.tree, "player/tests/pics"))
    g.put("player/tests/pics/one.png", "")
    g.put("player/tests/b_test.c", '#include "a_part.h"\n')
    g.put("player/tests/c_check.py", 'import os\nPICS = os.path.join(os.path.dirname(__file__), "pics")\n')
    text = open(g.verify).read()
    g.put("verify.sh", text.replace("\n# --- the end ---", '\nboth() {\n  python3 -I tests/$1_check.py tests/b_test.c\n}\nchk both.host "two" "both c"\n# --- the end ---'))
    code, out = said(g, "--tests")
    case(code == 0, "a test that a function of the script runs, and the folder of pictures it opens: right", out)
    g.put("player/tests/d_test.c", "")
    g.put("player/tests/testdata/right.txt", "")
    text = open(g.verify).read()
    g.put("verify.sh", text.replace("\n# --- the end ---", """
runs() {   # KIND TEST: built, run, compared
  local kind=$1 t=$2
  [ -n "$kind" ] || {
    return 1
  }
  gcc -o "$W/$t" tests/$t.c && "$W/$t" | cmp - tests/testdata/right.txt
}
chk runs.host "three" "runs host d_test"
# --- the end ---"""))
    code, out = said(g, "--tests")
    case(code == 0, "a test whose name a function is given, and the file it reads after an inner }: right", out)
    row = "| `mdj_addon.gci` | `%s` | **CLEARED** (BRINGUP) | Release A7 (an addendum) |\n" % ("0" * 64)
    g.put("docs/RELEASES.md", row)
    page, guide = "- **Release A7 (December) is the current release** (x).\n", "about 49 KB of room\nleft (release A7, x)\n"
    manual = "For the MDJ-900 with release\nA7 of the player.\n"
    g.put("README.md", page)
    g.put("docs/DEVELOPING.md", guide)
    g.put("docs/MANUAL.md", manual)
    code, out = said(g, "--release")
    case(code == 0 and "RIGHT: A7" in out, "the public copy's pages name the cleared release: right", out)
    for what, path, text in (("an older release on the front page", "README.md", page.replace("A7", "A6")), ("no release on the front page", "README.md", "nothing\n"),
                             ("an older one in the guide", "docs/DEVELOPING.md", guide.replace("A7", "A6")),
                             ("an older one in the manual for DJs", "docs/MANUAL.md", manual.replace("A7", "A6"))):
        keep = open(os.path.join(g.tree, path)).read()
        g.put(path, text)
        code, out = said(g, "--release")
        case(code == 1 and path in out, f"found: {what}", out)
        g.put(path, keep)
    front = "maint/github/overlay/README.md"
    status = "| `mdj_addon.gci` | x | **CLEARED** for BRINGUP: **release A7**, x |\n"
    os.makedirs(os.path.dirname(os.path.join(g.tree, front)))
    g.put(front, page)
    g.put("README.md", "the main tree's own\n")
    g.put("STATUS.md", status)
    code, out = said(g, "--release")
    case(code == 0 and "RIGHT: A7" in out, "the main tree's three pages name the cleared release: right", out)
    for what, path, text in (("an older release where the project stands", "STATUS.md", status.replace("A7", "A6")), ("nothing there", "STATUS.md", "x\n"),
                             ("an older one on the exporter's front page", front, page.replace("A7", "A6"))):
        keep = open(os.path.join(g.tree, path)).read()
        g.put(path, text)
        code, out = said(g, "--release")
        case(code == 1 and path in out, f"found: {what}", out)
        g.put(path, keep)
    os.remove(os.path.join(g.tree, "STATUS.md"))
    code, out = said(g, "--release")
    case(code == 1 and "STATUS.md" in out, "found: no such page at all", out)

def the_record(work):
    """an addendum a file, and a line of the index for each"""
    print("== the record and its index")
    g = Gate(work, "record", "")
    os.makedirs(os.path.join(g.tree, "docs/record"))
    line = "| [%d](record/A%03d.md) | %s | what it is about | what became of it |\n"
    right = '"FINDINGS Addendum 3" is a file.\n\nAddendum 2 stands elsewhere.\n\n' + line % (1, 1, "before 2026-10-11") + line % (3, 3, "2026-12-23") + line % (4, 4, "2026-12-24")
    texts = {f"docs/record/A{n:03d}.md": f"# Addendum {n} — something (2026)\n\nIt was so.\n" for n in (3, 4)}
    texts["docs/record/A001.md"] = "# Addendum — the first, without a number\n\nIt was so.\n"
    for name in ("before-A001", "before-A058", "before-A090", "safety-history", "bringup-history", "readme-history", "developing-history", "player-readme-history"):
        texts[f"docs/record/{name}.md"] = "how it was\n"
    for path, text in texts.items(): g.put(path, text)
    def says(index):
        g.put("docs/FINDINGS.md", index)
        r = subprocess.run([sys.executable, "-I", "-B", os.path.join(g.tree, "tools/gate_checks.py"), "--record"], stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, universal_newlines=True)
        return r.returncode, r.stdout
    code, out = says(right)
    case(code == 0 and out.endswith("THE RECORD RIGHT: 3 addenda\n"), "each with its file and its line, one said to stand elsewhere: right", out)
    for what, index, words in (("an addendum without a line", right.replace(line % (3, 3, "2026-12-23"), ""), "no line for Addendum 3 "),
                               ("a line without what became of it", right.replace("what became of it |\n| [4]", " |\n| [4]"), "no line for Addendum 3 "),
                               ("a line that leads to another's file", right.replace("record/A003.md", "record/A004.md"), "the line of 3 leads to A004.md"),
                               ("a line without a file", right + line % (5, 5, "2026-12-25"), "Addendum 5 has a line and no file"),
                               ("a number that nobody explains", right.replace("Addendum 2 ", "One "), "Addendum 2 has no file"),
                               ("a number that is only an example", right.replace("Addendum 2 stands", "As in Addendum 2, one stands"), "Addendum 2 has no file"),
                               ("a number twice", right + line % (4, 4, "2026-12-24"), "twice or out of its order")):
        code, out = says(index)
        case(code == 1 and words in out, f"found: {what}", out)
    def with_text(path, text):
        """the check's word when this file has another text, or is not there"""
        if text is None: os.remove(os.path.join(g.tree, path))
        else: g.put(path, text)
        code, out = says(right)
        if path in texts: g.put(path, texts[path])
        else: os.remove(os.path.join(g.tree, path))
        return code, out
    for what, path, text, words in (
            ("a text that is none of the record's", "docs/record/status-2026.md", "where he lives\n", "docs/record/status-2026.md: not one of the record's"),
            ("... whatever its name", "docs/record/A004-notes.md", "x\n", "docs/record/A004-notes.md: not one of the record's"),
            ("an addendum without a word", "docs/record/A003.md", "", "docs/record/A003.md: it does not begin with the heading"),
            ("an addendum that is its heading alone", "docs/record/A003.md", "# Addendum 3 — something (2026)\n\n", "docs/record/A003.md: nothing stands below"),
            ("another addendum's text", "docs/record/A003.md", texts["docs/record/A004.md"], "docs/record/A003.md: it does not begin with the heading"),
            ("what came before the first, gone", "docs/record/before-A058.md", None, "docs/record/before-A058.md: missing or empty"),
            ("a history without a word", "docs/record/safety-history.md", "\n", "docs/record/safety-history.md: missing or empty")):
        code, out = with_text(path, text)
        case(code == 1 and words in out, f"found: {what}", out)
    os.makedirs(os.path.join(g.tree, "docs/record/private"))
    code, out = says(right)
    case(code == 1 and "docs/record/private: not one of the record's" in out, "found: the private part in a tree that is the public copy", out)
    os.makedirs(os.path.join(g.tree, "maint"))
    code, out = says(right)
    case(code == 0, "the main tree has a private part: right", out)
    for path in texts:
        if re.search(r"/A\d+\.md$", path): os.remove(os.path.join(g.tree, path))
    code, out = says("nothing\n")
    case(code == 1 and "no addendum at all" in out, "found: an empty record", out)

def player_files(work):
    """verify.sh's look at the page of the player's files, its lines alone, on a small tree: the page as the script makes it, and then something else changes"""
    print("== a line for each file of the player")
    with open(os.path.join(TREE, "verify.sh"), encoding="utf-8") as f: text = f.read()
    begin = text.index("docs_player_files() {")
    look = text[begin:text.index("\n}\n", begin) + 3]
    player = os.path.join(work, "files", "player")
    before = {f"{folder}/a.h": f"/* a.h — what {folder} has. And more */\n" for folder in ("src", "src/common", "src/dj", "boot", "onbox", "tests", "bench")}

    def put(files):
        for file, words in files.items():
            os.makedirs(os.path.dirname(os.path.join(player, file)), exist_ok=True)
            with open(os.path.join(player, file), "w") as f: f.write(words)

    def says(change=None, gone=""):
        """what it says when the page was made and then these files changed, or one went"""
        shutil.rmtree(os.path.dirname(player), ignore_errors=True)
        put({**before, "src/mp3/bit.c": "int a;\n", "tests/testdata/x.txt": "x\n", "README.md": "# x\n<!-- the list: gen/mkreadme.py makes it -->\n<!-- the end of the list -->\n"})
        os.makedirs(os.path.join(player, "gen"))
        shutil.copy(os.path.join(TREE, "player/gen/mkreadme.py"), os.path.join(player, "gen"))
        subprocess.run([sys.executable, "-I", "-B", "gen/mkreadme.py"], cwd=player, stdout=subprocess.DEVNULL, check=True)
        put(change or {})
        if gone: os.remove(os.path.join(player, gone))
        r = subprocess.run(["bash", "-c", look + "docs_player_files"], cwd=os.path.dirname(player), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        return r.returncode, r.stdout.strip()
    said = says()
    case(said[0] == 0 and said[1].startswith("PAGE RIGHT: "), "each in its own words: right", said)
    new = "/* b.h — a new one */\n"
    for what, change, gone, words in (("a new file in a folder of src/", {"src/common/b.h": new}, "", "not in player/README.md: src/common/b.h"),
                                      ("... in a new folder", {"src/lib/b.h": new}, "", "not in player/README.md: src/lib/b.h"),
                                      ("a file that went", {}, "src/dj/a.h", "not in the player's folders, but on its page: src/dj/a.h"),
                                      ("a file that says something else now", {"tests/a.h": "/* a.h — other words */\n"}, "", "not in player/README.md as the file says it: tests/a.h"),
                                      ("a file that says nothing", {"bench/b.c": "int a;\n"}, "", "not in its own first words what it holds: bench/b.c"),
                                      ("... nothing but a bracket too long for the page", {"bench/b.c": f"/* b.c — ({'one more word ' * 15}) */\n"}, "", "not in its own first words what it holds: bench/b.c")):
        said = says(change, gone)
        case(said[0] == 1 and words in said[1].split("\n"), f"found: {what}", said)
    shutil.rmtree(os.path.dirname(player))

def main():
    if len(sys.argv) != 2: print(__doc__); return 64
    work = os.path.abspath(sys.argv[1])
    os.makedirs(work, exist_ok=True)
    for part in (whole_runs, failures, by_name, by_machine, one_command, fonts_at_home, refusals, side_by_side, beside_others, own_settings, names, tests_and_release, the_record, player_files): part(work)
    shutil.rmtree(work, ignore_errors=True)
    if done[0] != PINNED: wrong.append("the number of cases"); print(f"  FAIL  {done[0]} cases ran, {PINNED} are pinned")
    print(f"GATE TESTS {'FAILED: ' + str(len(wrong)) + ' of' if wrong else 'PASSED:'} {done[0]} cases")
    return 1 if wrong else 0

if __name__ == "__main__": sys.exit(main())

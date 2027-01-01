#!/usr/bin/env python3
"""gate_why.py WORK NAME [EXPORT.pdb] — why the check NAME of verify.sh failed; verify.sh prints it below the FAIL line:

  - the step the check ended at, as the shell ran it, its values filled in: in a chain A && B && C the one that failed, also
    when it printed nothing itself (`[ 17 = 18 ]`, `grep -q`), with the two steps before it. A step behind a `!` had to fail:
    the shell leaves the `!` out of what it ran, so it is said here;
  - from what the check printed, from what a program said into the pipe it ended at (`PROGRAM | kept | grep -q WORDS`), and from
    the text files it wrote below WORK: the lines that say what is wrong; where there is no such line, the end.

WORK is the run's work folder; verify.sh left WORK/checks/NAME/ there: steps.txt (the shell's trace), out.txt, said.TIME (what
went into a pipe), code. All of it stays after a failure.

No line that names something of the owner's library is printed: such a line may stand in a run's own folder only (DECISIONS
Q85), so it is counted and its file is named; a step with such a value is shown as verify.sh has it, no value filled in. An
everyday word can be a title too: one that the check's own command holds is public already, and hides no step. With an export
that is not the pinned one nobody can tell which lines name something: then no line of a program is shown, and that is said."""
import os, re, sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gate_checks, gate_private, gate_shell

WRONG = re.compile(r"FAIL|MISSED|WRONG|NOT |[Ee]rror|ERROR|Sanitizer|[Aa]ssert|refused|denied|[Nn]o such|cannot|not found|Traceback|differ|"
                   r"Segmentation|Killed|timed out|undefined reference|warning:")
STEPS = 3           # the last steps that are shown
LINES = 8           # the lines shown of one file, those of details apart
DETAILS = 2         # the lines below one that says what is wrong, indented deeper: its details
FILES = 4           # the files shown
WIDTH = 240         # the characters shown of a line
BIG = 4 << 20       # of a larger file only so much is read

def lines_of(path):
    with open(path, encoding="utf-8", errors="replace") as f: return f.read(BIG).split("\n")

def last_lines_of(path):
    with open(path, "rb") as f:
        f.seek(max(0, os.fstat(f.fileno()).st_size - BIG))
        return f.read().decode("utf-8", "replace").split("\n")

def cut(line):
    line = line.rstrip()
    return line if len(line) <= WIDTH else line[:WIDTH] + " ..."

def steps_of(path):
    """the shell's steps without the check's own text, which the first line repeats whole"""
    steps, entry = [], ""
    for line in last_lines_of(path):
        if re.match(r"\++ ", line):
            steps.append(entry)
            entry = line
        elif line: entry += "\n" + line
    steps.append(entry)
    return [re.sub(r"^\++ ", "", s) for s in steps if s and not s.startswith("+ eval ")]

KEEPING = re.compile(r"kept$|tee \S*/(said\.[\d.]+)$")          # verify.sh's kept(), as the shell shows it

def last_steps(steps): return [s for s in steps if not KEEPING.match(s)][-STEPS:]

def said_into_the_pipe(steps):
    """the name of the file with what a program said into the pipe that the check ended at, or None"""
    names = [m.group(1) for s in steps[-2 * STEPS:] for m in [KEEPING.match(s)] if m and m.group(1)]
    return names[-1] if names else None

def is_text(path):
    """whether it is a program's output: by its name, as a picture or a mutated analysis file can begin like a text"""
    if os.path.splitext(path)[1] not in (".txt", ".out", ".log", ".err", ".chk", ".strace", ""): return False
    try:
        if os.path.islink(path) or not 0 < os.path.getsize(path) <= BIG: return False
        with open(path, "rb") as f: return b"\0" not in f.read(4096)
    except OSError: return False

def written_since(work, since):
    """the text files below work that are not older than since, the newest first; the checks' own folders left out"""
    found = []
    for folder, folders, files in os.walk(work):
        if folder == work: folders[:] = [d for d in folders if d != "checks"]
        for f in files:
            path = os.path.join(folder, f)
            try: made = os.lstat(path).st_mtime_ns
            except OSError: continue
            if made >= since: found.append((made, path))
    return [p for _made, p in sorted(found, reverse=True) if is_text(p)]

def indent(line): return len(line) - len(line.lstrip())

def wrong(lines):
    """the lines that say what is wrong, each with the lines below it that are indented deeper"""
    out, told, deep, left = [], 0, 0, 0
    for l in lines:
        if WRONG.search(l) and not re.match(r"\s*(?:ok|PASS)\b", l):
            if told == LINES: break
            told, deep, left = told + 1, indent(l), DETAILS
        elif left and l.strip() and indent(l) > deep: left -= 1
        else:
            left = 0
            continue
        out.append(l)
    return out

def end(lines): return [l for l in lines if l.strip()][-LINES:]

class Shown:
    """what may be printed: a line that names something of the owner's library is counted instead (gate_private.py)"""
    def __init__(self, export): self.library, self.kept_back = gate_private.Library(export), {}
    def may(self, line, where):
        if not self.library.named_in(line): return True
        self.kept_back[where] = self.kept_back.get(where, 0) + 1
        return False

def command_of(name):
    """the check's command as verify.sh has it, no value filled in, and below it the functions it calls"""
    try:
        command = next(gate_checks.as_run(c.command) for c in gate_checks.verify()[0] if c.name == name)
        functions = {m.group(1): m.group(2) or m.group(3) for m in gate_checks.FUNCTION.finditer(gate_checks.script()[0])}
        return gate_checks.with_functions(command, functions=functions)
    except Exception: return ""                 # (a script that cannot be read: then every word of a step has to be no name)

VALUE = re.compile(r"\$\{[^}]*\}|\$\(.*?\)|\$[\w@*#?!]|\$\w+")

def looks_like(words):
    """what a command of the script looks like once the shell has run it: its own words, anything where a value stood"""
    plain = re.sub(r"[\"'\\]", "", " ".join(words))
    parts = VALUE.split(re.sub(r"\$(\w+)", r"${\1}", plain))
    return re.compile(".*".join(re.escape(p) for p in parts), re.S)

def commands_of(text):
    """(what it looks like, its own words, what had to fail: "", "step" or "pipe") for each command of the script's text"""
    out, denied = [], ""
    try: found = list(gate_shell.commands(text))
    except (IndexError, ValueError): return out
    for c, behind in zip(found, found[1:] + [None]):
        words, end = gate_shell.arguments(text, c, 200)
        if words and words[-1].isdigit() and text[end:end + 1] in "<>": words.pop()          # (2> FILE)
        if c.after == "!": denied = "pipe" if behind and behind.after == "|" else "step"
        elif c.after != "|": denied = ""                                                       # (a `!` holds for the whole pipe)
        out.append((looks_like([c.word] + words), " ".join([c.word] + words), denied))
    return out

def told_steps(steps, commands, private):
    """the lines for the last steps: one whose values may not be shown in the script's own words, one that had to fail with a word"""
    out = []
    for i, step in enumerate(steps):
        same = [c for c in commands if c[0].fullmatch(re.sub(r"[\"'\\]", "", step))]
        line = step
        if same and "$" not in same[0][1]: pass                      # (no value stands in it: it is the script's own text)
        elif any(private(part) for part in step.split("\n")): line = (same[0][1] if same else "a step") + "   (its values are not shown)"
        ends_it = i == len(steps) - 1 or (i == len(steps) - 2 and re.match(r"(?:exit|return)\b|false$", steps[-1]))
        if same and all(c[2] for c in same) and ends_it: line += f"\n    ^ this {same[0][2]} had to fail, and it did not"
        out.append(line)
    return out

def main(arguments):
    if len(arguments) not in (2, 3): print(__doc__); return 64
    work, name = arguments[:2]
    shown = Shown(arguments[2] if len(arguments) == 3 else "")
    here = os.path.join(work, "checks", name)
    def show(heading, lines, where):
        lines = [part for l in lines for part in l.split("\n") if shown.may(part, where)]
        if lines: print("\n".join([heading] + ["  " + cut(l.replace(work, "$W")) for l in lines]))
    with open(os.path.join(here, "code")) as f: code = f.read().strip()
    print(f"it ended with exit code {code} at the last of these steps:")
    steps, command = steps_of(os.path.join(here, "steps.txt")), command_of(name)
    for line in told_steps(last_steps(steps), commands_of(command), lambda part: shown.library.named_in(part, command)):
        print("\n".join("  " + cut(part.replace(work, "$W")) for part in line.split("\n")))
    for name, words in (("out.txt", "it printed:"), (said_into_the_pipe(steps), "the program before the pipe said:")):
        said = lines_of(os.path.join(here, name)) if name and os.path.exists(os.path.join(here, name)) else []
        show(words, wrong(said) or end(said), name)
    files = written_since(work, os.lstat(os.path.join(here, "began")).st_mtime_ns)
    told = [(path, lines) for path in files for lines in [wrong(lines_of(path))] if lines][:FILES]
    if not told and files: told = [(files[0], end(lines_of(files[0])))]
    for path, lines in told:
        name = os.path.relpath(path, work)
        if f"$W/{name}" not in command.replace("'", "") and shown.library.named_in(name): name = "a file whose name is not shown"
        show(f"in $W/{name}:", lines, name)
    why = "the export is not the pinned one, so nobody can tell which of them name something of its library" if shown.library.unknown else \
          "they name something of the owner's library"
    for where, n in shown.kept_back.items(): print(f"({n} line(s) of {where} are not shown: {why})")
    print(f"(all of it: {here}/ and the files of $W, {work}/)")
    return 0

if __name__ == "__main__": sys.exit(main(sys.argv[1:]))

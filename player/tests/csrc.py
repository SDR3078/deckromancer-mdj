#!/usr/bin/env python3
"""csrc.py — the player's C source as its words: one statement a line, each with the function it stands in. Comments, blanks and line ends of the
source are not in it. So whoever reads the source through this file does not see a new layout, a note in other words, or a function that has
moved to another file; and sees each word that the compiler sees. FINDINGS Addendum 108 §3.

  csrc.py [NAME ...]          the player's source so, all of it or these functions alone: FILE:LINE: FUNCTION | STATEMENT
  csrc.py --diff OLD NEW      what differs between two versions of a file, in the words of the lists of planted faults (testdata/sync_faults.txt)
  csrc.py --selftest WORK     odd C (testdata/odd_c.txt), each piece read right or refused; every file of the player with other blanks, line ends
                              and comments between its words reads the same; and the player written down as its statements is the same program
                              to the preprocessor

A statement goes up to its semicolon; `if(...)`, `for(...)`, `while(...)`, `switch(...)`, `else` and `do` stand by themselves, with the `{` where one
follows; so do a `case` or another label, a closing `}`, and a line of the preprocessor. What stands between the braces of a table or an enum
stays on its line. Between two words is a blank only where C needs one; words with other blanks between them are the same words (same_words).
How far a statement is set in says how deep it stands: two blanks for each brace around it, for each `if`, `else` or loop without a brace, and
for each #if inside the function.

What it cannot read it refuses (Unreadable), and the check that asked then fails: braces that do not close, a character that is no C, a word that
a backslash cuts in two, a comment of one line with a backslash and a blank at its end, branches of an #if that leave different braces open, a line
of the preprocessor in the middle of a statement. Of a file that is no C by its name, as libmad's tables, it reads the names alone. It does not
work out an #if: all its branches are read, one behind the other. And it knows no types and no values: whether two ways to write a thing do the
same, it cannot say."""
import bisect, copy, difflib, os, random, re, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.normpath(os.path.join(HERE, os.pardir, "src"))
BORROWED = ("mp3" + os.sep, "dr_flac.h")             # libmad and dr_flac: they are read as well, but how they are written is not ours to say
LICENCES = ("COPYING", "LICENSE", "CREDITS")         # (what is no part of the program)


class Unreadable(Exception):
    """this is not C as this file reads it, or not a place that can be found"""


# --- words ------------------------------------------------------------------------------------------------------------

WORD = re.compile(r"""
    (?P<comment>  /\*.*?\*/ | //(?!(?:\\\r?\n|[^\n])*?\\[ \t\r\f\v]+\n)(?:\\\r?\n|[^\n])* )
  | (?P<refused>  /\* | // | <% | %> | <: | :> | %: )
  | (?P<string>   (?:L|u8|u|U)?(?:"(?:[^"\\\n]|\\[^\r\n])*"|'(?:[^'\\\n]|\\[^\r\n])*') )
  | (?P<end>      \n )
  | (?P<blank>    (?:[ \t\r\f\v]|\\\r?\n)+ )
  | (?P<name>     [A-Za-z_]\w* )
  | (?P<number>   \.?\d(?:[eEpP][+-]|[\w.])* )
  | (?P<sign>     \.\.\. | <<= | >>= | -> | \+\+ | -- | << | >> | && | \|\| | \#\# | [-+*/%&|^=!<>]= | [][(){}<>=;:,.?!~+*/%&|^\#-] )
""", re.X | re.S)
LINES_JOINED = re.compile(r"(?:\\\r?\n)+")              # (C joins what stands on both sides of a backslash at a line's end)


class Word:
    """one word of C, and where it stands in the text"""
    __slots__ = ("kind", "text", "start", "end")

    def __init__(self, kind, text, start):
        self.kind, self.text, self.start, self.end = kind, text, start, start + len(text)


def line_of(text, place):
    return text.count("\n", 0, place) + 1


def words_of(text, file="the text"):
    """the words of a text without its comments and blanks; a line's end is one of them (its kind is "end")"""
    out, at = [], 0
    while at < len(text):
        m = WORD.match(text, at)
        if not m or m.lastgroup == "refused":
            raise Unreadable(f"{file}:{line_of(text, at)}: this is no C: {text[at:at + 40]!r}")
        if m.lastgroup not in ("comment", "blank"):
            if out and LINES_JOINED.fullmatch(text, out[-1].end, at) and need_a_blank(out[-1].text, m.group(0)):
                raise Unreadable(f"{file}:{line_of(text, at)}: a word that a backslash cuts in two: {out[-1].text} and {m.group(0)}")
            out.append(Word(m.lastgroup, m.group(0), at))
        at = m.end()
    return out


def pieces(text, file="the text"):
    """the words of a text without its line ends: those of a line of the preprocessor as one list, every other word by itself"""
    out, line, begins = [], None, True
    for w in words_of(text, file):
        if w.kind == "end":
            line, begins = None, True
        elif line is not None:
            line.append(w)
        elif begins and w.text == "#":
            line = [w]
            out.append(line)
        else:
            out.append(w)
            begins = False
    return out


BECOME_OTHERS = re.compile(r"""\w[\w"']|\+\+|--|&&|\|\||<<|>>|[-+*/%&|^=!<>]=|->|/\*|//|\#\#|\.[.\d]""")


def need_a_blank(before, behind):
    """would these two words become others if nothing stood between them?"""
    return bool(BECOME_OTHERS.match(before[-1] + behind[0])) or (before[0].isdigit() and behind[0] == ".")


def joined(texts):
    """these words as one line, with a blank only where C needs one"""
    out = []
    for t in texts:
        if out and need_a_blank(out[-1], t):
            out.append(" ")
        out.append(t)
    return "".join(out)


def same_words(line):
    """a statement or a part of one, as this file writes it"""
    out = [directive(line, p) if isinstance(p, list) else p.text for p in pieces(line)]
    return joined(out)


# --- lines of the preprocessor ----------------------------------------------------------------------------------------

AS_IT_STANDS = ("include", "error", "warning", "pragma")


def directive(text, words):
    """a line of the preprocessor: `#define NAME WORDS`. `#define F(x)` and `#define F (x)` are two things, and stay two"""
    what = words[1].text if len(words) > 1 else ""
    if what in AS_IT_STANDS:
        rest = re.sub(r"/\*.*?\*/|//[^\n]*|\\\r?\n", " ", text[words[1].end:words[-1].end], flags=re.S)
        return " ".join(["#" + what] + rest.split())
    rest, head = words[2:], []
    if what == "define":
        head = rest[:1]
        if len(rest) > 1 and rest[1].text == "(" and rest[1].start == rest[0].end:
            head = rest[:1 + next(i for i, w in enumerate(rest) if w.text == ")")]
    parts = ["#" + what, joined(w.text for w in head), joined(w.text for w in rest[len(head):])]
    return " ".join(p for p in parts if p)


# --- statements -------------------------------------------------------------------------------------------------------

class Statement:
    """a statement, the function it stands in ("" outside every function), how deep, and its place in its file"""
    __slots__ = ("file", "function", "depth", "text", "start", "end", "line")

    def __init__(self, file, function, depth, text, start, end, line):
        self.file, self.function, self.depth, self.text, self.start, self.end, self.line = file, function, depth, text, start, end, line


CONTROL = ("if", "for", "while", "switch")
NO_FUNCTION = ("__attribute__", "__typeof__", "_Static_assert", "_Alignas")


class Reader:
    """one file taken apart: words go in one by one, statements come out"""

    def __init__(self, text, file):
        self.text, self.file = text, file
        self.ends = [m.start() for m in re.finditer("\n", text)]
        self.out = []
        self.now = []                                # the words of the statement that is being read
        self.open = []                               # what each open brace holds: "function", "block", "do", "type", "list"; "outside": extern "C"
        self.round = 0                               # round and square brackets that are open
        self.function = ""
        self.depth = 0                               # how deep the next statement stands: a brace counts, and so does an `if(...)` without one
        self.around = []                             # for each open brace but a list's: (how deep its statement stands, the ifs as they were then)
        self.ifs = []                                # how deep the ifs stand that the next `else` can belong to, the innermost last
        self.branches = []                           # for each open #if: what was open in front of it, and at the end of each of its branches
        self.outside = 0                             # how many #ifs stood open where the function began: a header's own, as a rule

    def read(self):
        given = pieces(self.text, self.file)
        for p, following in zip(given, given[1:] + [None]):
            if isinstance(p, list):
                self.take_directive(p)
            else:
                self.take(p, following.text if isinstance(following, Word) else "")
        if self.open or self.round or self.now or self.branches:
            raise Unreadable(f"{self.file}: it ends in the middle of something: {(self.open or [w.text for w in self.now] or ['an #if'])[:8]}")
        return self.out

    def take(self, w, following):
        if w.text == "{":
            self.open_brace(w)
        elif w.text == "}":
            self.close_brace(w)
        else:
            self.now.append(w)
            if self.in_list():
                return
            self.round += (w.text in ("(", "[")) - (w.text in (")", "]"))
            if self.round < 0:
                self.refuse(w, "a bracket too many")
            if self.round == 0 and self.is_whole(w, following):
                self.finish()

    def is_whole(self, w, following):
        """does the statement end with this word?"""
        first = self.now[0].text
        if w.text == ";":
            return True
        if w.text == ":":
            return self.is_label()
        if len(self.now) == 1 and first == "else":
            return following not in ("{", "if")
        if len(self.now) == 1 and first == "do":
            return following != "{"
        return first in CONTROL + ("else",) and w.text == ")" and following not in ("{", ";")

    def is_label(self):
        """a case, or the target of a goto: not the second half of a ?:, nor the width of a field"""
        if self.now[0].text in ("case", "default"):
            return not any(x.text == "?" for x in self.now)
        return len(self.now) == 2 and self.now[0].kind == "name" and self.in_function()

    # braces

    def in_list(self): return bool(self.open) and self.open[-1] == "list"

    def in_function(self): return "function" in self.open

    def open_brace(self, w):
        kind = self.kind_of_brace(w)
        self.now.append(w)
        self.open.append(kind)
        if kind == "function":
            self.function, self.outside = self.name_of_function(), len(self.branches)
        if kind != "list":
            deep = self.finish()
            self.around.append((deep, self.ifs))
            self.depth, self.ifs = deep + 1, []

    def kind_of_brace(self, w):
        """what the brace that comes now holds, by the words in front of it"""
        words = [x.text for x in self.now]
        if self.in_list() or self.round:
            return "list"
        if self.in_function():
            if words == ["do"]:
                return "do"
            return "block" if not words or words[0] in CONTROL + ("else",) else "list"
        if words == ["extern", '"C"']:
            return "outside"
        if "=" in words:
            return "list"
        if self.name_of_function():
            return "function"
        if "enum" in words:
            return "list"
        if "struct" in words or "union" in words:
            return "type"
        return self.refuse(w, "a brace that belongs to nothing known")

    def name_of_function(self):
        """the name in front of the last round brackets that are no attribute's: a mark with an argument stands in front of the head"""
        name, depth, before = "", 0, None
        for x in self.now:
            if x.text == "(" and depth == 0 and before is not None and before.kind == "name" and before.text not in NO_FUNCTION:
                name = before.text
            depth += (x.text == "(") - (x.text == ")")
            before = x
        return name

    def close_brace(self, w):
        if not self.open or (self.round and not self.in_list()):
            self.refuse(w, "a closing brace too many")
        kind = self.open.pop()
        if kind != "list":
            self.finish()                            # (what stood there without a semicolon: a macro)
            self.depth, self.ifs = self.around.pop()
        self.now.append(w)
        if kind not in ("list", "do", "type"):
            self.finish()                            # (behind a do comes its `while(...);`, behind a type its name: they belong to it)
        if kind == "function":
            self.function = ""

    # lines of the preprocessor. The branches of an #if begin with the same braces open, and must leave the same behind

    def take_directive(self, words):
        if self.now and not self.in_list() and not self.file.startswith(BORROWED):
            self.refuse(words[0], "a line of the preprocessor in the middle of a statement")
        self.finish()                                # (a table goes on behind it as another statement; what libmad and dr_flac cut so too)
        self.keep(directive(self.text, words), words[0].start, words[-1].end, 0)
        what = words[1].text if len(words) > 1 else ""
        state = (tuple(self.open), self.round, self.function)
        deep = (self.depth, list(self.around), self.ifs)
        if what in ("if", "ifdef", "ifndef"):
            self.branches.append([(state, deep)])
        if what in ("else", "elif", "endif"):
            if not self.branches:
                self.refuse(words[0], f"an #{what} without its #if")
            self.branches[-1].append((state, deep))
        if what in ("else", "elif"):
            before, deep = self.branches[-1][0]
            self.open, self.round, self.function = list(before[0]), before[1], before[2]
            self.depth, self.around, self.ifs = deep[0], list(deep[1]), deep[2]
        if what == "endif":
            if len({state for state, _deep in self.branches.pop()[1:]}) > 1:
                self.refuse(words[0], "the branches of this #if leave different braces open")
            self.outside = min(self.outside, len(self.branches))       # (a function that began in one of them goes on behind it)

    # statements out

    def finish(self):
        """what was read since the last statement is one: how deep it stands, its #ifs left out"""
        if not self.now:
            return 0
        words = [x.text for x in self.now]
        level = self.around[-1][0] + 1 if self.around else 0        # how deep the statements of this block itself stand
        if words[0] == "else":
            if not self.ifs:
                self.refuse(self.now[0], "an else without its if")
            self.depth, self.ifs = self.ifs[-1], self.ifs[:-1]
        elif self.depth == level and words[0] != "}":
            self.ifs = []
        deep = self.depth
        self.keep(joined(words), self.now[0].start, self.now[-1].end, deep + (len(self.branches) - self.outside if self.function else 0))
        if words[0] == "if" or words[:2] == ["else", "if"]:
            self.ifs = self.ifs + [self.depth]
        if words[0] in CONTROL + ("else", "do") and words[-1] not in ("{", "}", ";", ":"):
            self.depth += 1                          # (what comes is its body, without a brace)
        elif words[-1] != ":":
            self.depth = level
        self.now = []
        return deep

    def keep(self, text, start, end, depth):
        self.out.append(Statement(self.file, self.function, depth, text, start, end, bisect.bisect_left(self.ends, start) + 1))

    def refuse(self, w, why):
        raise Unreadable(f"{self.file}:{line_of(self.text, w.start)}: {why}")


def statements(text, file="the text"):
    """a file's text as its statements"""
    return Reader(text, file).read()


def listed(s):
    """a statement as this file shows it: behind its function's name, set in by its depth"""
    return f"{s.function or '-'} | {'  ' * s.depth}{s.text}"


# --- the player's files -----------------------------------------------------------------------------------------------

def files_of(src=SRC):
    """every file below src/ but the licences, by its path from there: also one that is no C by its name, as libmad's tables, can be included"""
    out = [os.path.relpath(os.path.join(folder, f), src) for folder, _folders, files in os.walk(src) for f in files if not f.startswith(LICENCES)]
    if "mdj_player.c" not in out:
        raise Unreadable(f"the player is not in {src}")
    return sorted(out)


def is_c(file):
    return file.endswith((".c", ".h"))


def ours(files):
    return [f for f in files if is_c(f) and not f.startswith(BORROWED)]


def its_names(text, file):
    """a file that is no C by its name: the names and numbers in it, as one statement"""
    return [Statement(file, "", 0, " ".join(re.findall(r"\w+", text)), 0, len(text), 1)]


def text_words(words):
    """the words of a pattern: "mdj_fb_due(" are two"""
    return [w.text for p in pieces(words) for w in (p if isinstance(p, list) else [p])]


class Source:
    """the player's source. A file is taken apart when a question needs it: one whose text does not hold a word needs not be"""

    def __init__(self, src=SRC):
        self.src, self.texts, self.taken_apart, self.changed = src, {}, {}, set()
        for f in files_of(src):
            with open(os.path.join(src, f), encoding="utf-8") as h:
                self.texts[f] = h.read()

    def again(self):
        """the same source once more, to be changed without this one"""
        new = copy.copy(self)
        new.texts, new.taken_apart, new.changed = dict(self.texts), dict(self.taken_apart), set()
        return new

    def of(self, file):
        """this file's statements"""
        if file not in self.taken_apart:
            self.taken_apart[file] = (statements if is_c(file) else its_names)(self.texts[file], file)
        return self.taken_apart[file]

    def put(self, file, text):
        """this file with another text"""
        self.texts[file] = text
        self.taken_apart.pop(file, None)
        self.changed.add(file)

    def save(self):
        """what was changed written back where it was read: into a copy, never into the source that this file belongs to"""
        if os.path.realpath(self.src) == os.path.realpath(SRC):
            raise Unreadable(f"{self.src} is the player's source itself: a mistake is planted in a copy")
        for file in sorted(self.changed):
            with open(os.path.join(self.src, file), "w", encoding="utf-8") as h:
                h.write(self.texts[file])

    def that_hold(self, lines):
        """the files in which all these lines can stand: their text has every name and number of them"""
        words = set(re.findall(r"\w+", " ".join(lines)))
        return [f for f, text in self.texts.items() if all(w in text for w in words)]

    def functions(self, begins):
        """the names of the functions that begin so"""
        return {s.function for f in self.that_hold([begins]) for s in self.of(f) if s.function.startswith(begins)}

    def head(self, function):
        """[(file, number)] of the statement that begins this function"""
        return [(f, i) for f in self.that_hold([function]) for i, s in enumerate(self.of(f))
                if s.function == function and s.text.endswith("{") and (i == 0 or self.of(f)[i - 1].function != function)]

    def places(self, function, group):
        """[(file, number)]: where these statements stand in a function ("": outside every one), each directly behind the one before"""
        out = []
        for f in self.that_hold(group):
            here = self.of(f)
            out += [(f, i) for i in range(len(here) - len(group) + 1)
                    if here[i].text == group[0] and all(s.function == function and s.text == x for s, x in zip(here[i:], group))]
        return out

    def times(self, words, function=None):
        """[(file, number)] of the statements that hold these words one behind the other, each as often as it does. `name*`, `*name` and `*name*`
        are every name that begins so, ends so or has it within"""
        name = NAMES_LIKE.fullmatch(words)
        like = name and re.compile(words.replace("*", r"\w*"))
        how_often = (lambda line: sum(bool(like.fullmatch(w)) for w in text_words(line))) if name else (lambda line: times_in(want, line))
        want, out = text_words(words), []
        for f in self.that_hold([name.group(1)] if name else want):
            for i, s in enumerate(self.of(f)):
                if function in (None, s.function):
                    out += [(f, i)] * how_often(s.text)
        return out

    def said(self, place):
        """a place in words: "dj/app_sync.h:123, in act_key" """
        s = self.of(place[0])[place[1]]
        return f"{s.file}:{s.line}" + (f", in {s.function}" if s.function else "")


NAMES_LIKE = re.compile(r"(?=.*\*)\*?(\w+)\*?")


def times_in(want, line):
    if any(w not in line for w in want):
        return 0
    have = text_words(line)
    return sum(have[i:i + len(want)] == want for i in range(len(have) - len(want) + 1))


# --- a change, said in words ------------------------------------------------------------------------------------------

NOWHERE = "no function"                              # how the lists call what stands outside every function


class Change:
    """in this function these statements go, and those come in their place"""

    def __init__(self, function, old, new):
        self.function, self.old, self.new = function, old, new

    def lines(self):
        return [f"in {self.function or NOWHERE}"] + ["- " + x for x in self.old] + ["+ " + x for x in self.new]


def changes_from(lines):
    """the changes that a list's lines say: `in FUNCTION`, then `- STATEMENT` and `+ STATEMENT`"""
    out = []
    for line in lines:
        if line.startswith("in "):
            name = line[3:].strip()
            out.append(Change("" if name == NOWHERE else name, [], []))
        elif out and line.startswith("- ") and not out[-1].new:
            out[-1].old.append(same_words(line[2:]))
        elif out and line.startswith("+ "):
            out[-1].new.append(same_words(line[2:]))
        else:
            raise Unreadable(f"no line of a change: {line!r} (they are `in FUNCTION`, then `- STATEMENT`, then `+ STATEMENT`)")
    if not out or any(not c.old or c.old == c.new for c in out):
        raise Unreadable("a change takes out one statement at least, and puts in other words: what is new alone stands behind one that goes out and comes back")
    return out


def make(source, changes):
    """these changes made in the source. Each has one place in the source as it was, and no more"""
    where = []
    for c in changes:
        found = source.places(c.function, c.old)
        if len(found) != 1:
            raise Unreadable(f"{len(found) or 'no'} place{'s' * (len(found) > 1)} in {c.function or NOWHERE} for: {' '.join(c.old)[:150]}")
        where.append((*found[0], c))
    where.sort(key=lambda x: x[:2])
    for (file, at, c), (behind, next_at, _c) in zip(where, where[1:]):
        if file == behind and at + len(c.old) > next_at:
            raise Unreadable(f"two changes at one place in {c.function or NOWHERE}: {' '.join(c.old)[:150]}")
    for file, at, c in reversed(where):
        here, text = source.of(file), source.texts[file]
        first, last = here[at], here[at + len(c.old) - 1]
        source.texts[file] = "\n".join([text[:first.start], *c.new, text[last.end:]])
    for file in {f for f, _at, _c in where}:
        source.put(file, source.texts[file])


def differences(source, file, text):
    """the changes that make this text of a file of the source, each with as much around it as makes its place the only one"""
    a, b = ([(s.function, s.text) for s in x] for x in (source.of(file), statements(text, file)))
    spans = []
    for what, i1, i2, j1, j2 in difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes():
        if what == "equal":
            continue
        span = widened(source, a, i1, i2, j1, j2)
        while spans and span[0] < spans[-1][1]:      # (two that touch become one)
            i1, i2, j1, j2 = (pick(x, y) for pick, x, y in zip((min, max, min, max), spans.pop(), span))
            span = widened(source, a, i1, i2, j1, j2)
        spans.append(span)
    return [Change(a[i1][0], [x for _f, x in a[i1:i2]], [x for _f, x in b[j1:j2]]) for i1, i2, j1, j2 in spans]


def widened(source, a, i1, i2, j1, j2):
    """a span of changed statements with those around it that it needs: something that goes out, and one place"""
    if i1 == i2:                                     # (something new: with the statement in front of it, or behind it where it is the first)
        i1, i2, j1, j2 = (i1 - 1, i2, j1 - 1, j2) if i1 else (0, 1, 0, j2 + 1)
    function = a[i1][0]
    while len(source.places(function, [x for _f, x in a[i1:i2]])) != 1:
        if i1 and a[i1 - 1][0] == function:
            i1, j1 = i1 - 1, j1 - 1
        elif i2 < len(a) and a[i2][0] == function:
            i2, j2 = i2 + 1, j2 + 1
        else:
            raise Unreadable(f"no words make this place the only one in {function or NOWHERE}: {a[i1][1][:80]}")
    return i1, i2, j1, j2


def put_first(source, function, code):
    """this code put in as the first of a function"""
    found = source.head(function)
    if len(found) != 1:
        raise Unreadable(f"{len(found) or 'no'} function{'s' * (len(found) != 1)} of the name {function}")
    file, at = found[0]
    end = source.of(file)[at].end
    source.put(file, source.texts[file][:end] + "\n" + code + "\n" + source.texts[file][end:])


# --- the selftest -----------------------------------------------------------------------------------------------------

# (what is asked, the C, the change in a list's lines, the whole text that must come out in words, or a word of the refusal)
CHANGED = [
    ("a statement that stands there once", "void f(void){ a(); b(); }", ["in f", "- a( );", "+ c();"], "void f(void){c();b();}"),
    ("one that stands there twice", "void f(void){ a(); b(); a(); }", ["in f", "- a();", "+ c();"], "2 places"),
    ("the same, told apart by the one behind it", "void f(void){ a(); b(); a(); }", ["in f", "- a();", "- b();", "+ b();"], "void f(void){b();a();}"),
    ("the same words in another function", "void f(void){ a(); } void g(void){ a(); }", ["in g", "- a();", "+ b();"], "void f(void){a();}void g(void){b();}"),
    ("a function that is only called there", "void f(void){ a(); }", ["in a", "- a();", "+ b();"], "no place"),
    ("two statements with a function between them", "int a; void f(void){} int b;", ["in no function", "- int a;", "- int b;", "+ int c;"], "no place"),
    ("two changes, the second one's words brought in by the first", "void f(void){ a(); b(); }", ["in f", "- a();", "+ b();", "in f", "- b();", "+ c();"], "void f(void){b();c();}"),
    ("two that overlap", "void f(void){ a(); b(); c(); }", ["in f", "- a();", "- b();", "+ d();", "in f", "- b();", "- c();", "+ d();"], "at one place"),
    ("one that changes nothing", "void f(void){ a(); }", ["in f", "- a();", "+ a( );"], "other words"),
    ("something new alone", "void f(void){ a(); }", ["in f", "+ b();"], "one statement at least"),
    ("a line of the preprocessor", "#define N 1\nint a;", ["in no function", "- #define  N  1", "+ #define N 2"], "#define N 2\nint a;"),
]


def told(good, what, found=""):
    print(f"  {'ok  ' if good else 'FAIL'}  {what}" + ("" if good else f": {found}"))
    return good


def reads_odd_c():
    """(how many of testdata/odd_c.txt come out right, how many there are)"""
    with open(os.path.join(HERE, "testdata", "odd_c.txt"), encoding="utf-8") as f:
        cases = [x.strip("\n") for x in f.read().split("\n== ")[1:]]
    good = 0
    for case in cases:
        what, text, refused, want = re.fullmatch(r"(.*?)\n(.*?)\n->(?: refused: (.*)|\n(.*))", case, re.S).groups()
        try:
            out = "\n".join(listed(s) for s in statements(text, BORROWED[-1] if what.startswith("in borrowed code") else "the text"))
        except Unreadable as why:
            out = f"refused: {why}"
        good += told(out == want if want else out.startswith("refused") and refused in out, what, out)
    return good, len(cases)


class Given(Source):
    """a source of one file, given as text"""

    def __init__(self, text):
        self.src, self.texts, self.taken_apart, self.changed = "", {"given.c": text}, {}, set()


def makes_changes():
    good = 0
    for what, text, lines, want in CHANGED:
        source = Given(text)
        try:
            make(source, changes_from(lines))
            out = [s.text for s in source.of("given.c")]
        except Unreadable as why:
            out = str(why)
        good += told(out == [s.text for s in statements(want)] if isinstance(out, list) else want in out, f"a change: {what}", out)
    return good, len(CHANGED)


def dealt_anew(text, deal):
    """the same words with other blanks, line ends and comments between them"""
    between = [" ", "\n", "\n\n    ", "\t", " /* other words; } */ ", " // and { more\n"]
    out, before = [], ""
    for p in pieces(text):
        if isinstance(p, list):                      # (it keeps to one line, and what touched may be a macro and its parameters)
            gaps = ["" if w.start == v.end else deal.choice([" ", "\t  ", " \\\n ", " /* } */ "]) for v, w in zip(p, p[1:])]
            out += ["\n", *(w.text + g for w, g in zip(p, gaps + [""])), "\n"]
            before = ""
            continue
        needed = before and need_a_blank(before, p.text)
        out += [deal.choice(between if needed else between + ["", "", ""]), p.text]
        before = p.text
    return "".join(out) + "\n"


def reads_the_player(work):
    """every file reads the same in two other layouts; and the player as its statements is the same program to the preprocessor"""
    source, deal, bad = Source(), random.Random(65), []
    in_words = lambda here: [(s.function, s.depth, s.text) for s in here]
    for f in ours(source.texts):
        if any(in_words(statements(dealt_anew(source.texts[f], deal), f)) != in_words(source.of(f)) for _turn in range(2)):
            bad.append(f)
    good = told(not bad, f"{len(ours(source.texts))} files, each in two other layouts, read the same", bad[:5])
    good += told(not not_read(source), "every file that the source includes by its name is one that is read here", not_read(source))
    more = source.again()
    more.put("mp3" + os.sep + "planted.inc", "@ no C { by its name\n pthread_create(&t,0,f,0);\n")
    more.put("common/mdj_fsync.h", more.texts["common/mdj_fsync.h"] + '\n#include "../mp3/planted.inc"\n')
    good += told(len(more.times("pthread_create")) == len(source.times("pthread_create")) + 1 and not_read(more) == ["../mp3/planted.inc"],
                 "a name is found in a file that is no C by its name, too, and our C may not be in one")
    copy = os.path.join(work, "words", "src")
    shutil.rmtree(copy, ignore_errors=True)
    shutil.copytree(SRC, copy)
    for f in ours(source.texts):
        with open(os.path.join(copy, f), "w", encoding="utf-8") as h:
            h.write("\n".join("  " * s.depth + s.text for s in source.of(f)) + "\n")
    here, there = (behind_the_preprocessor(os.path.dirname(src)) for src in (SRC, copy))
    return good + told(here == there and len(here) > 100000, "the player written down as its statements is the same program behind the preprocessor", len(there)), 4


def not_read(source):
    """the files that our source includes by name (`#include "NAME"`) and that nobody would look into: they have another ending, or lie elsewhere"""
    read = {os.path.basename(f) for f in source.texts if is_c(f)}
    included = [s.text.split('"')[1] for f in ours(source.texts) for s in source.of(f) if s.text.startswith('#include "')]
    return sorted({name for name in included if os.path.basename(name) not in read})


def behind_the_preprocessor(player):
    """the words of the whole player with its macros worked out; player is the folder that src/ is in"""
    r = subprocess.run(["gcc", "-E", "-P", "-std=gnu11", "-DHAVE_CONFIG_H", "-Isrc/mp3", "src/mdj_player.c"], cwd=player,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if r.returncode:
        raise SystemExit(f"  FAIL  the player does not go through the preprocessor\n{r.stderr[-1500:]}")
    return [w.text for w in words_of(r.stdout) if w.kind != "end"]


def selftest(work):
    good, all_of_them = (sum(x) for x in zip(reads_odd_c(), makes_changes(), reads_the_player(work)))
    print(f"CSRC SELFTEST {'PASSED' if good == all_of_them else 'FAILED'}: {good} of {all_of_them}")
    return 0 if good == all_of_them else 1


# --- the call ---------------------------------------------------------------------------------------------------------

def show(names):
    source = Source()
    for name in names:
        if not source.head(name):
            raise Unreadable(f"the player has no function {name}")
    for f in ours(source.texts):
        for s in source.of(f):
            if not names or s.function in names:
                print(f"{s.file}:{s.line}: {listed(s)}")
    return 0


def show_difference(old, new):
    texts = []
    for path in (old, new):
        with open(path, encoding="utf-8") as f:
            texts.append(f.read())
    print("\n".join(line for c in differences(Given(texts[0]), "given.c", texts[1]) for line in c.lines()))
    return 0


def main(arguments):
    if arguments[:1] == ["--selftest"] and len(arguments) == 2:
        return selftest(arguments[1])
    if arguments[:1] == ["--diff"] and len(arguments) == 3:
        return show_difference(*arguments[1:])
    if arguments and arguments[0].startswith("-"):
        print(__doc__)
        return 64
    return show(arguments)


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except Unreadable as why:
        sys.exit(f"  FAIL  {why}")

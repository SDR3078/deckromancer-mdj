#!/usr/bin/env python3
"""source_words.py — what must stand in the player's source, and what may not. The checks of the gate that can see a thing in no better way ask
here. They ask for words (tests/csrc.py): a new layout, a note in other words and a function that moved to another file are nothing to them.

  source_words.py NAME            does all hold that testdata/source_words.txt has under this name? What does not is told, and where to look
  source_words.py --selftest      every fact of that list, with the source changed in each way that it must not bear: a statement gone, changed
                                  or with another in front of it; the same once more, in another function, under an `if`, in another order;
                                  words once more or once less, a name that is forbidden called otherwise; a lock let go while a name still
                                  has what it guards

Such a check is the last resort (AGENTS.md): it sees that the words stand there, not that they do what they should. The list's head says how it is
written. The last line has the number of facts, which verify.sh pins, so that none goes without a word. FINDINGS Addendum 108 §3."""
import itertools, os, re, sys

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import csrc
from csrc import NOWHERE, Statement, Unreadable, same_words

LIST = os.path.join(HERE, "testdata", "source_words.txt")
OTHERS = "..."
OWN = re.compile(r"\b(?:mdj|app|MDJ|g)_\w+(?!\w*\*)")            # the player's own names


class Wrong(Exception):
    """a fact that does not hold, in words"""


# --- the kinds of fact ------------------------------------------------------------------------------------------------

def in_one_place(source, function):
    """a function whose words are asked for is there once: a second one would answer for it, a stale copy that nobody builds among them"""
    heads = source.head(function) if function else [None]
    if len(heads) != 1:
        raise Wrong(f"there are {len(heads)} functions {function}: {', '.join(source.said(p) for p in heads)}" if heads else f"there is no function {function}")


def with_another(source, function):
    """the source with a second function of that name, in a file that nobody includes"""
    for file, at in source.head(function) if function else ():
        yield f"{function} there twice", source_with(source, "atomics.c", source.of("atomics.c") + [source.of(file)[at], like(source.of(file)[at], text="}")])


class Stands:
    """these statements stand in this function, each run of them directly one behind the other, and the runs in this order. A run stands at as
    many places as it is written down here, which is one as a rule"""

    def __init__(self, function):
        self.function = function
        self.runs = [[]]                             # each: [(how deep, the statement)]

    def places(self, source):
        """[(file, number)] of the runs; Wrong where they are not as they should be"""
        in_one_place(source, self.function)
        out, all_words = [], [[text for _depth, text in run] for run in self.runs]
        for n, words in enumerate(all_words):
            same = [m for m, others in enumerate(all_words) if others == words]
            found = source.places(self.function, words)
            if not found:
                raise Wrong(self.nowhere(source, words))
            if len(found) != len(same):
                raise Wrong(f"{self.here()}: {len(found)} times, not {len(same)}: {' '.join(words)[:150]} ({', '.join(source.said(p) for p in found[:4])})")
            out.append(found[same.index(n)])
        self.judge_depth(source, out)
        self.judge_order(source, out)
        return out

    def here(self):
        return f"in {self.function or NOWHERE}"

    def judge_depth(self, source, places):
        for run, (file, at) in zip(self.runs, places):
            for (depth, text), s in zip(run, source.of(file)[at:]):
                if s.depth != depth:
                    raise Wrong(f"{self.here()}: `{text[:100]}` ({s.file}:{s.line}) stands {s.depth} deep, not {depth}: under other conditions than it was")

    def judge_order(self, source, places):
        for (before, a), (behind, b) in pairs(list(zip(self.runs, places))):
            if a[0] != b[0] or a[1] + len(before) > b[1]:
                raise Wrong(f"{self.here()}: `{behind[0][1][:100]}` ({source.said(b)}) does not stand behind `{before[-1][1][:100]}` ({source.said(a)})")

    def nowhere(self, source, words):
        """what is missing, and what helps to find out why: how far the function has it, or who has it instead"""
        said = f"{self.here()}: not there: {' '.join(words)[:200]}"
        for n in range(len(words) - 1, 0, -1):
            begun = source.places(self.function, words[:n])
            if begun:
                file, at = begun[0]
                following = [s.text for s in source.of(file)[at + n:at + n + 1]]
                return said + f" ({source.said((file, at))}, has it up to `{words[n - 1][:100]}`; behind that stands `{''.join(following)[:100]}`)"
        elsewhere = [p for p in source.times(words[0]) if source.of(p[0])[p[1]].text == words[0]]
        return said + (f" (its first statement stands at {', '.join(source.said(p) for p in elsewhere[:3])})" if elsewhere else "")

    def broken(self, source):
        """every way in which the source could stop holding this: (what happened, the source then)"""
        places = self.places(source)
        for run, (file, at) in zip(self.runs, places):
            here, end = source.of(file), at + len(run)
            front, stand, behind = here[:at], here[at:end], here[end:]
            for i, s in enumerate(stand):
                yield f"`{s.text[:60]}` gone", source_with(source, file, front + stand[:i] + stand[i + 1:] + behind)
                if re.search(r"[A-Za-z_]", s.text):
                    yield f"`{s.text[:60]}` changed", source_with(source, file, front + stand[:i] + [like(s, text=one_name_changed(s.text))] + stand[i + 1:] + behind)
                if i:
                    yield f"something put in front of `{s.text[:60]}`", source_with(source, file, front + stand[:i] + [like(s, text="planted();")] + stand[i:] + behind)
            what = f"`{stand[0].text[:60]}`" + (" and the run behind it" if len(run) > 1 else "")
            yield what + " once more", source_with(source, file, front + stand + stand + behind)
            yield what + " in another function", source_with(source, file, front + [like(s, function="planted") for s in stand] + behind)
            yield what + " under an if", source_with(source, file, front + [like(s, depth=s.depth + 1) for s in stand] + behind)
        for (before, (file, a)), (behind, (_file, b)) in pairs(list(zip(self.runs, places))):
            here, a_end, b_end = source.of(file), a + len(before), b + len(behind)
            if before != behind:
                yield (f"`{behind[0][1][:60]}` in front of `{before[0][1][:60]}`",
                       source_with(source, file, here[:a] + here[b:b_end] + here[a_end:b] + here[a:a_end] + here[b_end:]))
        yield from with_another(source, self.function)


class Times:
    """these words stand so many times, one behind the other within a statement: in all of src/, or in one function"""

    def __init__(self, number, function, words):
        self.number, self.function, self.words = number, function, words

    def places(self, source):
        in_one_place(source, self.function)
        found = source.times(self.words, self.function)
        gone = [name for name in OWN.findall(self.words) if self.number == 0 and not source.times(name)]
        if gone:
            raise Wrong(f"{gone[0]} stands nowhere in the source: is it called otherwise now? So nothing is forbidden by: never {self.words}")
        if len(found) != self.number:
            at = ", ".join(dict.fromkeys(source.said(p) for p in found[:8]))
            raise Wrong(f"{len(found)} times{' in ' + self.function if self.function else ''}, not {self.number}: {self.words}" + (f" ({at})" if at else ""))
        return found

    def broken(self, source):
        words = self.words.replace("*", "planted") if csrc.NAMES_LIKE.fullmatch(self.words) else same_words(self.words)
        planted = like(source.of("mdj_player.c")[0], function=self.function or "main", text=words)
        files = [source.head(self.function)[0][0]] if self.function else ["mdj_player.c", "mp3" + os.sep + "bit.c"]
        for file in files:
            yield f"`{self.words}` once more, in {file}", source_with(source, file, source.of(file) + [planted])
        for file, at in self.places(source)[:1]:
            here = source.of(file)
            yield f"`{self.words}` once less", source_with(source, file, here[:at] + here[at + 1:])
        for name in OWN.findall(self.words) if self.number == 0 else ():
            then = source
            for file in source.that_hold([name]):
                then = source_with(then, file, [like(s, text=re.sub(rf"\b{name}\b", name + "_x", s.text)) for s in source.of(file)])
            yield f"{name} called otherwise everywhere", then
        yield from with_another(source, self.function)


class PastLock:
    """A name that was given a pointer is not used once the pointer's lock was let go, not even with the lock taken again: who has it by then?
    (clang's -Wthread-safety follows the pointer itself, not its names.) The functions named may, in so many statements, for the reason beside them"""

    def __init__(self, pointer, unlock):
        self.pointer, self.unlock, self.may = re.escape(pointer), unlock, {}

    def places(self, source):
        """{function: {the statement that uses one so: its name}}"""
        found, first = {function: {} for function in self.may}, {}
        files = [source.of(file) for file in source.that_hold([re.split(r"\W", self.pointer)[0]])]
        for s in (s for here in files for s in here if self.unlock.split("_unlock")[1] in s.text):
            first.setdefault(s.function, s.text)     # (who begins with the unlock lets it go for its caller: a call of it does so too)
        lets_go = "|".join(re.escape(x) for x in [self.unlock] + [f + "(" for f, text in first.items() if self.unlock in text])
        for here in files:
            for at, s in enumerate(here):
                if re.search(rf"(?:^return |[.>\]]\w*=)[^;,(=!|&]*\b{self.pointer};", s.text):
                    found.setdefault(s.function, {})[s] = "that of whoever is given it here"
                for name in given(s.text, rf"\b{self.pointer}") + re.findall(rf"\b{self.pointer}=([a-z_]\w*);", s.text):
                    lives = itertools.takewhile(lambda t: t.function == s.function and (t.text.startswith("#") or t.depth >= (s.depth if "*" in s.text else 0)), here[at + 1:])
                    walk(list(lives), name, False, lets_go, found.setdefault(s.function, {}))
        for function, them in found.items():
            if len(them) != self.may.get(function, 0):
                raise Wrong(f"in {function}: {len(them)} statement(s), not {self.may.get(function, 0)}, use the pointer by another name once {self.unlock} was said: "
                            + ", ".join(f"{s.file}:{s.line} `{name}`" for s, name in list(them.items())[:5]))
        return found

    def broken(self, source):
        used = {(s.file, s.start) for them in self.places(source).values() for s in them}
        for file in source.that_hold([self.pointer]):
            here = source.of(file)
            for at, s in enumerate(here):
                if re.search(rf"\*\w+=.*{self.pointer};", s.text):
                    yield f"the lock let go behind `{s.text}` in {s.function}", source_with(source, file, here[:at + 1] + [like(s, text=self.unlock + ";")] + here[at + 1:])
                if (file, s.start) in used:
                    yield f"`{s.text[:60]}` once more in {s.function}", source_with(source, file, here[:at] + [like(s)] + here[at:])
                    yield f"`{s.text[:60]}` gone from {s.function}, which may use it so", source_with(source, file, here[:at] + here[at + 1:])

    # (how many statements must be told, what somebody may write): U lets the lock go, L takes it, `p` is a deck that the function was given
    WAYS = [
        (3, "mdj_deck_t*d=a->dk.deck; d->cue=0; U d->cue=1; L d->cue=2; if(a->n>d->cue) a->n=0; d=a->dk.deck; d->cue=0; U L if((d=a->dk.deck)!=0) d->cue=0; U"),
        (1, "mdj_deck_t*d=a->dk.deck; if(!d){ U return; } if(a->x){ U L } else d->cue=0; d->cue=1; U"),
        (1, "mdj_deck_t*d=a->dk.deck; switch(a->x){ case 1: U L break; case 2: d->cue=0; } d->cue=1; U"),
        (1, "mdj_deck_t*d=a->dk.deck;\n#ifdef PLANTED\n#endif\n while(a->x){ d->cue=1; U L }"),
        (1, "mdj_deck_t*d=a->dk.deck; app_track_search(a,1); d->cue=1; U"),
        (2, "mdj_clock_t*c=&a->dk.deck->clk; mdj_deck_t*d; d=a->x?a->dk.deck:0; mdj_deck_t*e=d; U c->playing=1; e->cue=1;"),
        (2, "mdj_deck_t*d=(mdj_deck_t*)(a->dk.deck); int n=mdj_pos(a->dk.deck); mdj_deck_t*e=MDJ_LOAD(a->dk.deck); U d->cue=1; a->n=n; e->cue=1;"),
        (1, "p->cue=0; U L p->cue=1;"),
        (1, "mdj_deck_t*d=a->ldr.dk; d->cue=0; a->dk.deck=d; U d->cue=1;"),
        (1, "a->last=a->dk.deck; a->n=a->dk.deck->cue;"),
        (2, "mdj_deck_t*d=a->dk.deck; a->last=d; if(a->x) return d; return a->dk.deck!=0;"),
        (0, 'int n=a->dk.deck&&a->dk.deck!=p; U if(n){ L mdj_deck_t*d=a->dk.deck; d->cue=0; U } int d=n; say("%d",d);'),
    ]

    def tells_ways(self, source):
        """how many of them it tells otherwise"""
        wrong = 0
        for must, text in self.WAYS:
            for sign, call in ("U", self.unlock), ("L", self.unlock.replace("_unlock", "_lock")):
                text = re.sub(rf"\b{sign}\b", call + ";", text)
            planted = csrc.statements("static void planted(app_t*a,mdj_deck_t*p){" + text + "}", "dj/app_load.h")
            told = re.match(r"in planted: (\d+)|", wrong_with(self, source_with(source, "dj/app_load.h", source.of("dj/app_load.h") + planted)))[1]
            if int(told or 0) != must:
                wrong += 1
                print(f"  FAIL  {told or 0} statement(s) told, not {must}: {text}")
        return wrong


def given(text, pointer):
    """the names that a statement gives a pointer or a place in what it points to, in brackets, by a cast or by MDJ_LOAD too, but not what a function
    makes of it; the head of a function gives one to its parameter"""
    up_to = r"(?:[^;,(=!|&]|(?<!\w)\(|(?<=MDJ_LOAD)\()*"
    return ["".join(m) for m in re.findall(rf"(\w+)=(?:&[^;,(=]*{pointer}->|&?{up_to}{pointer}[;:,)])|mdj_deck_t\*(\w+)[,)]", text)]


def walk(body, name, gone, lets_go, used):
    """was the lock let go behind these statements, since the name was set? In front of them it was `gone`; `used` takes those that use the name so, or
    hand it out. A loop is gone through twice, an `else` begins as its `if` did, a `case` as its switch, and behind a `return` stands nothing"""
    first, before, earlier, itself = gone, gone, False, rf"(?<![\w.])(?<!->){name}"
    while body:
        s, inside = body[0], list(itertools.takewhile(lambda t: t.depth > body[0].depth, body[1:]))
        body, text, other = body[1 + len(inside):], re.sub(r'"(?:[^"\\]|\\.)*"', "", s.text), s.text.startswith(("else", "#el"))
        if re.match(r"case\b|default:", text):
            earlier, gone = earlier or gone, first
        now = before if other else gone
        for _round in range(2 if re.match(r"(?:for|while)\(|do\b", text) else 1):
            rest, set_anew = re.subn(rf"{itself}=(?!=)", "", text)
            if re.search(rf"{itself}\b" if now else rf"(?:^return |[.>\]]\w*=){name};", rest):
                used[s] = name
            now = now and not set_anew or bool(re.search(lets_go, text))
            then, now = now, walk(inside, name, now, lets_go, used) or now
        for new in given(text, itself):
            walk(inside + body, new, False, lets_go, used)
        gone = (now or other and gone) and not text.startswith("return")
        before = before if other or text == "}" else then
    return gone or earlier


def pairs(them):
    return list(zip(them, them[1:]))


def like(s, **new):
    """this statement, with something else about it"""
    return Statement(**{**{x: getattr(s, x) for x in Statement.__slots__}, **new})


def one_name_changed(text):
    longest = max(re.findall(r"\b[A-Za-z_]\w*", text), key=len)
    return re.sub(r"\b%s\b" % longest, longest + "_x", text, count=1)


def source_with(source, file, statements):
    """the source with other statements in one file"""
    new = source.again()
    new.texts[file], new.taken_apart[file] = " ".join(s.text for s in statements), statements
    return new


# --- the list ---------------------------------------------------------------------------------------------------------

COUNT = re.compile(r"(?:(never)|(once)|(\d+) times)(?: in (\w+):)? (.+)")
NO_NAME, MAY = re.compile(r"no name for (\S+) behind (\S+_unlock\(\S+\))"), re.compile(r"but (?:once|(\d+) times) in (\w+): \w.+")
CAUGHT = re.compile(r"caught in (\w+): (.+)")


class Block:
    """what stands in the list under one name"""

    def __init__(self):
        self.facts, self.parts, self.planted = [], [], []


def read_list(text):
    """{name: its Block}"""
    out, block = {}, None
    for number, line in enumerate(text.split("\n"), 1):
        line = line.rstrip()
        try:
            if line.startswith("== "):
                if line[3:] in out:
                    raise Unreadable("this name stands here already")
                block = out[line[3:]] = Block()
            elif block and line and not re.match("# |#$", line):
                take_line(block, line)
        except Unreadable as why:
            raise Unreadable(f"{os.path.basename(LIST)}:{number}: {why}: {line[:80]}")
    for name, b in out.items():
        if not b.facts or any(p not in out for p in b.parts) or any(isinstance(f, Stands) and not all(f.runs) for f in b.facts):
            raise Unreadable(f"{os.path.basename(LIST)}: {name}: it has no fact, or one without a statement, or names a part that is not there")
    return out


def take_line(block, line):
    last, count = block.facts[-1] if block.facts else None, COUNT.fullmatch(line)
    if line.startswith("with "):
        block.parts.append(line[5:])
    elif re.fullmatch(rf"in (\w+|{NOWHERE})", line):
        block.facts.append(Stands("" if line[3:] == NOWHERE else line[3:]))
    elif line.startswith("= ") and isinstance(last, Stands):
        last.runs[-1].append(statement_of(line[2:]))
    elif line == OTHERS and isinstance(last, Stands):
        last.runs.append([])
    elif CAUGHT.fullmatch(line):
        function, statement = CAUGHT.fullmatch(line).groups()
        block.planted.append((function, same_words(statement)))
    elif NO_NAME.fullmatch(line):
        block.facts.append(PastLock(*NO_NAME.fullmatch(line).groups()))
    elif MAY.fullmatch(line) and isinstance(last, PastLock):
        number, function = MAY.fullmatch(line).groups()
        last.may[function] = int(number or 1)
    elif count:
        never, once, number, function, words = count.groups()
        if words.startswith("in "):
            raise Unreadable("behind the function stands a colon")
        block.facts.append(Times(0 if never else 1 if once else int(number), function, words))
    else:
        raise Unreadable("this is no line of the list (its head says which there are)")


def statement_of(line):
    """(how deep, the statement) as the list writes it: two blanks for each step"""
    blanks = len(line) - len(line.lstrip(" "))
    if blanks % 2:
        raise Unreadable("a statement is set in by two blanks for each step")
    return blanks // 2, same_words(line)


def the_list():
    with open(LIST, encoding="utf-8") as f:
        return read_list(f.read())


def facts_of(blocks, name):
    """the facts under a name, and those of the parts that it takes in"""
    if name not in blocks:
        raise Unreadable(f"{os.path.basename(LIST)} has nothing under the name {name}")
    return blocks[name].facts + [f for p in blocks[name].parts for f in facts_of(blocks, p)]


# --- the call ---------------------------------------------------------------------------------------------------------

def wrong_with(fact, source):
    """why this fact does not hold; "" when it does"""
    try:
        fact.places(source)
    except Wrong as why:
        return str(why)
    return ""


def check(name):
    source, facts = csrc.Source(), facts_of(the_list(), name)
    wrong = [w for w in (wrong_with(f, source) for f in facts) if w]
    print("\n".join("  FAIL  " + w for w in wrong))
    print(f"SOURCE WORDS {'WRONG' if wrong else 'RIGHT'}: {len(facts)} fact(s)")
    return 1 if wrong else 0


# (what is wrong with it, a list)
NO_LISTS = [
    ("a line that is none", "== a\nin f\n= x();\n- y();"),
    ("a fact without a statement", "== a\nin f\nonce x("),
    ("nothing between two runs", "== a\nin f\n= x();\n...\n...\n= y();"),
    ("a statement without its function", "== a\n= x();"),
    ("a statement set in by one blank", "== a\nin f\n=  x();"),
    ("a name twice", "== a\nonce x\n== a\nonce y"),
    ("a part that is not there", "== a\nonce x\nwith b"),
    ("a name without a fact", "== a\n== b\nonce x"),
    ("a number that is none", "== a\nsome times x("),
    ("a function without its colon", "== a\nnever in f x("),
    ("a function that may, and not why", "== a\nno name for x behind y_unlock(z)\nbut once in f"),
]


def takes_no_wrong_list():
    """how many of NO_LISTS are taken all the same"""
    taken = 0
    for what, text in NO_LISTS:
        try:
            read_list(text)
            taken += 1
            print(f"  FAIL  a list is taken that has {what}")
        except Unreadable:
            pass
    return taken


def slips_through(source, blocks, name):
    """the mistakes planted for this check that none of its facts sees, or that cannot be planted"""
    for function, statement in blocks[name].planted:
        for file, at in source.head(function)[:1] or [("", 0)]:
            here = source.of(file) if file else []
            then = file and source_with(source, file, here[:at + 1] + [like(here[at], text=statement, depth=1)] + here[at + 1:])
            if not file or not any(wrong_with(f, then) for f in facts_of(blocks, name)):
                yield f"in {function}: {statement}"


def selftest():
    source, blocks = csrc.Source(), the_list()
    for file in source.texts:                        # (once here, and not again for each changed copy)
        source.of(file)
    facts, ways, missed = 0, 0, takes_no_wrong_list()
    for name, block in blocks.items():
        ways += len(block.planted)
        for what in slips_through(source, blocks, name):
            missed += 1
            print(f"  FAIL  {name}: planted and not noticed: {what}")
        for fact in block.facts:
            facts += 1
            if wrong_with(fact, source):
                missed += 1
                print(f"  FAIL  {name}: it does not hold as the source is: {wrong_with(fact, source)}")
                continue
            if isinstance(fact, PastLock):
                ways, missed = ways + len(fact.WAYS), missed + fact.tells_ways(source)
            for what, then in fact.broken(source):
                ways += 1
                if not wrong_with(fact, then):
                    missed += 1
                    print(f"  FAIL  {name}: not noticed: {what}")
    print(f"SOURCE WORDS SELFTEST {'FAILED' if missed else 'PASSED'}: {facts} facts, broken in {ways} ways; {len(NO_LISTS)} wrong lists refused")
    return 1 if missed else 0


def main(arguments):
    if arguments == ["--selftest"]:
        return selftest()
    if len(arguments) != 1 or arguments[0].startswith("-"):
        print(__doc__)
        return 64
    return check(arguments[0])


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except Unreadable as why:
        sys.exit(f"  FAIL  {why}")

#!/usr/bin/env python3
"""objdiff.py — two builds of the unit's player compared piece by piece: which functions and which data are not the same.

  objdiff.py OLD NEW            each an object (.o), or a tree or its player/ folder: that one's player is compiled first, by verify.sh's own line
                                for it (PLAYER_ARM_C). Names each piece that changed, went or came, with its size
  objdiff.py --selftest WORK    two small programs that differ in known pieces

For a clean-up that should change nothing, or one function alone. In such an object every function and every table is a piece of its own; two are
the same when their bytes are, and when they point at the same things: another piece by its name, a string by its text. So a piece that has only
moved is the same. The exit code is 1 when something differs. FINDINGS Addendum 108 §3."""
import collections, os, re, struct, subprocess, sys, tempfile

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir))
Section = collections.namedtuple("Section", "name kind flags address offset size link info align entry")
Symbol = collections.namedtuple("Symbol", "name value size kind section")
BYTES, SYMBOLS, EMPTY, POINTERS = 1, 2, 8, 9                    # kinds of section: SHT_PROGBITS, SYMTAB, NOBITS, REL
HOLDS_ITS_ADDEND = (2, 3)                                       # R_ARM_ABS32 and REL32: what is added stands in the place itself
OF_A_SECTION = 3                                                # STT_SECTION
PIECES = (".text.", ".rodata.", ".data.", ".bss.")


class Object:
    """an object file for a 32-bit processor (ELF), as the compiler leaves it for the linker"""

    def __init__(self, path):
        with open(path, "rb") as f:
            self.bytes = f.read()
        if self.bytes[:5] != b"\x7fELF\x01":
            sys.exit(f"{path} is no object for the unit")
        table, = struct.unpack_from("<I", self.bytes, 0x20)
        entry, count, names = struct.unpack_from("<HHH", self.bytes, 0x2E)
        self.sections = [Section(*struct.unpack_from("<10I", self.bytes, table + n * entry)) for n in range(count)]
        self.sections = [s._replace(name=self.text(self.sections[names], s.name)) for s in self.sections]
        self.symbols = self.read_symbols()
        self.pointers = self.read_pointers()

    def text(self, section, at):
        start = section.offset + at
        return self.bytes[start:self.bytes.index(b"\0", start)].decode("latin-1")

    def data(self, section):
        return b"" if section.kind == EMPTY else self.bytes[section.offset:section.offset + section.size]

    def read_symbols(self):
        table = next(s for s in self.sections if s.kind == SYMBOLS)
        out = []
        for n in range(table.size // 16):
            name, value, size, info, _other, section = struct.unpack_from("<IIIBBH", self.bytes, table.offset + 16 * n)
            out.append(Symbol(self.text(self.sections[table.link], name), value, size, info & 15, section))
        return out

    def read_pointers(self):
        """{the number of a section: [(the place in it, the kind, the symbol)]}"""
        out = collections.defaultdict(list)
        for s in self.sections:
            if s.kind == POINTERS:
                for n in range(s.size // s.entry):
                    place, info = struct.unpack_from("<II", self.bytes, s.offset + n * s.entry)
                    out[s.info].append((place, info & 255, self.symbols[info >> 8]))
        return out

    def named(self, symbol, added):
        """what a pointer points at, by its name; a string by its text"""
        if symbol.name and not symbol.name.startswith(".L"):
            return f"{symbol.name}+{added}"
        if symbol.section >= len(self.sections):
            return f"?{symbol.section}+{added}"
        section = self.sections[symbol.section]
        at = added if symbol.kind == OF_A_SECTION else symbol.value + added
        return "string " + self.text(section, at) if ".str" in section.name else f"{section.name}+{at}"

    def pieces(self):
        """{the name of a function's or a table's section: its size, its bytes, and what they point at}"""
        out = {}
        for n, s in enumerate(self.sections):
            if s.kind not in (BYTES, EMPTY) or not (s.name + ".").startswith(PIECES) or ".str" in s.name or (s.name + "." in PIECES and not s.size):
                continue                             # (all of .text is one piece where a function has no section of its own)
            data, points_at = bytearray(self.data(s)), []
            for place, kind, symbol in sorted(self.pointers.get(n, []), key=lambda x: x[:2]):
                added = 0
                if kind in HOLDS_ITS_ADDEND:
                    added, = struct.unpack_from("<I", data, place)
                    struct.pack_into("<I", data, place, 0)
                points_at.append((place, kind, self.named(symbol, added)))
            out[s.name] = (s.size, bytes(data), points_at)
        return out


def compared(old, new):
    """the lines that say what is not the same, the largest first"""
    both = [n for n in old if n in new]
    changed = sorted((n for n in both if old[n] != new[n]), key=lambda n: -new[n][0])
    out = [f"{len(old)} pieces in the old, {len(new)} in the new: {len(both) - len(changed)} the same, {len(changed)} changed, "
           f"{len(old) - len(both)} gone, {len(new) - len(both)} new"]
    for n in changed:
        why = "" if old[n][:2] != new[n][:2] else "   (the same bytes; it points at something else)"
        out.append(f"  changed  {n:48s} {old[n][0]:6d} -> {new[n][0]:6d} bytes{why}")
    out += [f"  gone     {n:48s} {old[n][0]:6d} bytes" for n in sorted(old) if n not in new]
    out += [f"  new      {n:48s} {new[n][0]:6d} bytes" for n in sorted(new) if n not in old]
    return out + ([] if old and new else ["  nothing  there is no function and no table in one of them"])


def build_line():
    """verify.sh's line for the unit's player as an object"""
    with open(os.path.join(ROOT, "verify.sh"), encoding="utf-8") as f:
        values = dict(re.findall(r'(?m)^(ZIG|ARM|PLAYER_ARM_C)="([^"]*)"', f.read()))
    line = values["PLAYER_ARM_C"]
    while "$" in line:
        line = re.sub(r"\$(\w+)", lambda m: values[m.group(1)], line)
    return line.split()


def compiled(line, folder, out):
    r = subprocess.run(build_line() + line + ["-c", "-o", out], cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode:
        sys.exit(f"{folder}: it does not compile\n{r.stdout[-1500:]}")
    return out


def object_of(what, work, name):
    """the object at this path; a tree's player compiled"""
    if os.path.isfile(what):
        return Object(what)
    player = next((p for p in (what, os.path.join(what, "player")) if os.path.isfile(os.path.join(p, "src", "mdj_player.c"))), None)
    if not player:
        sys.exit(f"{what} is no object, and no tree with a player")
    return Object(compiled(["-DHAVE_CONFIG_H", "-Isrc/mp3", "src/mdj_player.c"], player, os.path.join(work, name + ".o")))


# two small programs, and what must be said of them
OLD = """__attribute__((noinline)) static int moved(int n){ return n*3; }
int same(int n){ return moved(n)+1; }
int changed(int n){ return n+1; }
const char*says(void){ return "one"; }
const char*says_the_same(void){ return "always"; }
int gone(void){ return 7; }
int table[2]={1,2};
int room[4];
"""
NEW = """const char*says_the_same(void){ return "always"; }
const char*says(void){ return "two"; }
int changed(int n){ return n+2; }
__attribute__((noinline)) static int moved(int n){ return n*3; }
int same(int n){ return moved(n)+1; }
int came(void){ return 9; }
int table[2]={1,3};
int room[5];
"""
SAID = {"changed": {".text.changed", ".text.says", ".data.table", ".bss.room"}, "gone": {".text.gone"}, "new": {".text.came"}}


def selftest(work):
    os.makedirs(work, exist_ok=True)
    pieces = []
    for name, code in (("old", OLD), ("new", NEW)):
        with open(os.path.join(work, name + ".c"), "w", encoding="utf-8") as f:
            f.write(code)
        pieces.append(Object(compiled([name + ".c"], work, os.path.join(work, name + ".o"))).pieces())
    said = {}
    for line in compared(*pieces)[1:]:
        what, piece, *_rest = line.split()
        said.setdefault(what, set()).add(piece)
    alike, nothing = compared(pieces[0], pieces[0])[1:], compared({}, {})[1:]
    print("\n".join(compared(*pieces)))
    good = said == SAID and not alike and nothing and {".text.moved", ".text.same", ".text.says_the_same"} <= set(pieces[0])
    print("OBJDIFF SELFTEST " + ("PASSED: 6 pieces of two programs differ, and none of one with itself" if good else f"FAILED: {said}, and with itself {alike}"))
    return 0 if good else 1


def main(arguments):
    if len(arguments) == 2 and arguments[0] == "--selftest":
        return selftest(os.path.abspath(arguments[1]))
    if len(arguments) != 2 or any(a.startswith("-") for a in arguments):
        print(__doc__)
        return 64
    with tempfile.TemporaryDirectory(prefix="objdiff.") as work:
        old, new = (object_of(os.path.abspath(a), work, n).pieces() for a, n in zip(arguments, ("old", "new")))
    lines = compared(old, new)
    print("\n".join(lines))
    return 1 if len(lines) > 1 else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

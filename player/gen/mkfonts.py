#!/usr/bin/env python3
"""mkfonts.py — generate mdj_fonts.h, the player's letters, from Spleen 2.1.0's BDF files and gen/letters.txt (FINDINGS Addendum 104).

Usage: mkfonts.py <spleen-dir> <out.h>

The two text sizes, 6x12 and 8x16, have the same letters (RANGES): the Latin ones of Europe's languages, Greek and Cyrillic. A letter's drawing
comes from the first of these that has it:
  1. gen/letters.txt's own drawing for that size;
  2. Spleen;
  3. the letter it looks like (gen/letters.txt's "same" lines: a Greek capital alpha is an A);
  4. its plain letter with its mark laid over it, as Unicode takes it apart (a macron over an a). A capital gives up one row for a mark above.
A letter none of them has stops the generator, so a gap cannot reach the screen.

The big font, 16x32, has only the characters the player draws in it (BIG_HAS: the BPM, the time, "DIAGNOSTICS", and '?').

Beside the drawings, what mdj_text.h needs to know of the letters: which one a plain letter and a mark are together (font_joined), where each stands
in a list sorted by name (font_place), and the plain letter drawn for a Latin letter outside RANGES (font_rare: Vietnamese, for one)."""
import os
import re
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
TEXT_SIZES = [("6x12", 6, 12), ("8x16", 8, 16)]
SMALL_TOP = {"6x12": 3, "8x16": 5}                              # the row a small letter without a stem begins at
RANGES = [(0x20, 0x7E), (0xA0, 0x17F), (0x386, 0x3CE), (0x400, 0x45F), (0x490, 0x491)]
ASCII = 95                                                      # the letters of the first range
BIG_HAS = "-.0123456789:?ACDGINOST"
RARE = [(0x180, 0x24F), (0x1E00, 0x1EFF)]                       # Latin letters outside RANGES

# the marks, by their combining character: their number in font_joined and their name in gen/letters.txt
MARKS = {0x300: (1, "grave"), 0x301: (2, "acute"), 0x302: (3, "circumflex"), 0x303: (4, "tilde"), 0x304: (5, "macron"), 0x306: (6, "breve"),
         0x307: (7, "dot"), 0x308: (8, "diaeresis"), 0x30A: (9, "ring"), 0x30B: (10, "double"), 0x30C: (11, "caron"), 0x326: (12, "cedilla"),
         0x327: (12, "cedilla"), 0x328: (13, "ogonek")}

# for sorting: what counts as two letters, what goes beside a plain letter without being made from it, and the Slavic alphabets'
# letters in one order that keeps each language's own (Russian, Ukrainian, Belarusian, Bulgarian, Serbian, Macedonian)
TWO_LETTERS = {"æ": "ae", "œ": "oe", "þ": "th", "ĳ": "ij", "ß": "ss"}
SECONDS = "ehjs"
STANDS_WITH = {"ð": "d", "đ": "d", "ħ": "h", "ı": "i", "ĸ": "k", "ŀ": "l", "ł": "l", "ŉ": "n", "ŋ": "n", "ø": "o", "ŧ": "t", "ſ": "s", "ς": "σ",
               "ª": "a", "º": "o", "¹": "1", "²": "2", "³": "3", "µ": "μ", "×": "x", "\u00a0": " ", "¡": "!", "¿": "?", "«": '"', "»": '"',
               "¨": '"', "´": "'", "·": ".", "\u0387": "."}
CYRILLIC = "абвгґдђѓеєжзѕиіїйјклљмнњопрстћќуўфхцчџшщъыьэюя"
CYRILLIC_WITH = {"ё": "е", "ѐ": "е", "ѝ": "и"}


# ---- the sources ----
def read_bdf(path):
    """Spleen's letters: code point -> its rows, each a number of the font's width in bits"""
    glyphs = {}
    code = width = rows = None
    with open(path, encoding="latin1") as f:
        for line in f:
            words = line.split()
            if not words:
                continue
            if words[0] == "ENCODING":
                code = int(words[1])
            elif words[0] == "BBX":
                width = int(words[1])
            elif words[0] == "BITMAP":
                rows = []
            elif words[0] == "ENDCHAR":
                glyphs[code] = rows
                rows = None
            elif rows is not None:
                rows.append(int(words[0], 16) >> 4 * len(words[0]) - width)
    return glyphs


def read_letters(path):
    """gen/letters.txt: ({size: {letter or mark: its rows}}, {letter: the one it looks like}); its first lines say how it is written"""
    drawn = {name: {} for name, _, _ in TEXT_SIZES}
    same = {}
    block = None                                                # the block being read: (its size's name, its height, its names, their first columns)
    with open(path, encoding="utf-8") as f:
        for line in f.read().split("\n"):
            head = re.match(r"(\d+x\d+)  ", line)
            if line.startswith("#"):
                continue
            if head:
                names = list(re.finditer(r"\S+", line[head.end():]))
                name, _, height = next(s for s in TEXT_SIZES if s[0] == head.group(1))
                block = name, height, [m.group() for m in names], [head.end() + m.start() for m in names]
                for n in block[2]:
                    if n in drawn[name]:
                        sys.exit("gen/letters.txt draws %s twice in %s" % (n, name))
                    drawn[name][n] = []
            elif not line.strip():
                block = None
            elif block:
                take_row(line, block, drawn[block[0]])
            elif line.startswith("same "):
                same.update((pair[0], pair[1]) for pair in line.split()[1:])
            else:
                sys.exit("gen/letters.txt: what is this line? %r" % line)
    for name, _, height in TEXT_SIZES:
        for rows in drawn[name].values():
            rows += [0] * (height - len(rows))                  # the rows left out below a drawing are empty
    return drawn, same


def take_row(line, block, drawn):
    """one row of the drawings that stand side by side"""
    name, height, names, columns = block
    width = int(name.split("x")[0])
    for n, x in zip(names, columns):
        cells = line[x:x + width]
        if not re.fullmatch("[.#]{%d}" % width, cells) or len(drawn[n]) == height:
            sys.exit("gen/letters.txt, %s, %s: a row that is not %d of . and #, or one too many" % (name, n, width))
        drawn[n].append(int(cells.replace(".", "0").replace("#", "1"), 2))


# ---- a letter's drawing ----
def make_room(rows):
    """a capital one row lower: one of its longest run of equal rows goes, as Spleen's own capitals with an accent do it"""
    best = at = 0
    for i in range(len(rows)):
        n = 1
        while rows[i] and i + n < len(rows) and rows[i + n] == rows[i]:
            n += 1
        if n > best:
            best, at = n, i
    return [0] + rows[:at] + rows[at + 1:]


def with_marks(plain, marks, size, drawn):
    """a letter's rows with the drawings of its marks laid over them"""
    rows = list(drawing(plain, size, drawn))
    for mark in marks:
        name = MARKS[ord(mark)][1]
        over = drawn["own"][size].get(name.upper() if plain.isupper() else name) or drawn["own"][size][name]
        if any(over[:SMALL_TOP[size]]):
            rows = make_room(rows) if plain.isupper() else [0] * SMALL_TOP[size] + rows[SMALL_TOP[size]:]     # (without the dot of an i)
        rows = [a | b for a, b in zip(rows, over)]
    return rows


def drawing(letter, size, drawn):
    """a letter's rows in a size, from the first source that has it (this file's head)"""
    if letter in drawn["own"][size]:
        return drawn["own"][size][letter]
    if ord(letter) in drawn["spleen"][size]:
        return drawn["spleen"][size][ord(letter)]
    if letter in drawn["same"]:
        return drawing(drawn["same"][letter], size, drawn)
    if unicodedata.category(letter) == "Cn":                    # a hole in a range: no such letter
        return drawing("?", size, drawn)
    apart = unicodedata.normalize("NFD", letter)
    if apart == letter:
        sys.exit("U+%04X %s has no drawing in %s: gen/letters.txt" % (ord(letter), letter, size))
    return with_marks(apart[0], apart[1:], size, drawn)


# ---- what mdj_text.h knows of a letter ----
def joined(codes):
    """font_joined: for each letter that is a plain one with a mark, the two as one number (the letter in the low 11 bits, its mark's number above
    them) and the letter they are together; in the order of those numbers"""
    out = {}
    for code in codes:
        apart = unicodedata.normalize("NFD", chr(code))
        if len(apart) > 1:
            base = unicodedata.normalize("NFC", apart[:-1])     # (an iota with dots and an acute is an iota with dots, and an acute)
            out[ord(base) | MARKS[ord(apart[-1])][0] << 11] = code
    return sorted(out.items())


def place_of(letter):
    """what font_place holds for a letter: in the low 11 bits the code of the plain small letter it goes with, the position in CYRILLIC, or for a sign its
    own code; above them, for a letter that stands as two, the second one's number in SECONDS, from 1"""
    small = letter.lower()
    if small in TWO_LETTERS:
        first, second = TWO_LETTERS[small]
        return ord(first) | 1 + SECONDS.index(second) << 11
    if 0x400 <= ord(letter) < 0x500:
        return 0x400 + CYRILLIC.index(CYRILLIC_WITH.get(small, small))
    plain = unicodedata.normalize("NFD", STANDS_WITH.get(small, small))[0]
    return ord(plain)


def rare_of(code):
    """font_rare's entry: the Latin-1 letter drawn for a Latin letter the fonts do not have, by Unicode's own name of it; 0: none"""
    m = re.fullmatch(r"LATIN (CAPITAL|SMALL) LETTER (SHARP S|AE|O WITH STROKE|[A-Z])( WITH .*| AND ACUTE)?", unicodedata.name(chr(code), ""))
    if not m or "WITH SMALL LETTER" in m.group():
        return 0
    letter = {"SHARP S": "ß", "AE": "æ", "O WITH STROKE": "ø"}.get(m.group(2), m.group(2).lower())
    return ord(letter if m.group(1) == "SMALL" or letter == "ß" else letter.upper())


# ---- the header ----
def label(code):
    return chr(code) if 0x20 <= code < 0x7F else "U+%04X" % code


def table(name, w, h, codes, rows_of):
    """a font's drawings, a line a letter: its rows, each in whole bytes, the leftmost pixel first"""
    size = (w + 7) // 8
    out = ["#define FONT_%s_%s %d" % (name.upper(), what, n) for what, n in (("W", w), ("H", h), ("BPR", size))]
    out.append("static const uint8_t font_%s[%d][%d] = {" % (name, len(codes), h * size))
    for code in codes:
        data = b"".join((row << size * 8 - w).to_bytes(size, "big") for row in rows_of(code))
        out.append("  {%s}, /* %s */" % (",".join("0x%02X" % b for b in data), label(code)))
    return out + ["};"]


def numbers(kind, name, values, per_line, form):
    lines = [",".join(form % v for v in values[i:i + per_line]) for i in range(0, len(values), per_line)]
    return ["static const %s %s[%d] = {" % (kind, name, len(values))] + ["  %s," % line for line in lines] + ["};"]


def main(spleen, out):
    codes = [c for first, last in RANGES for c in range(first, last + 1)]
    drawn = {"spleen": {name: read_bdf(os.path.join(spleen, "spleen-%s.bdf" % name)) for name, _, _ in TEXT_SIZES}}
    drawn["own"], drawn["same"] = read_letters(os.path.join(HERE, "letters.txt"))
    big = read_bdf(os.path.join(spleen, "spleen-16x32.bdf"))
    at = [sum(b - a + 1 for a, b in RANGES[:i]) for i in range(len(RANGES))]
    o = ["/* mdj_fonts.h — bitmap fonts for the MDJ player UI. Generated by mkfonts.py from Spleen 2.1.0 BDFs and gen/letters.txt.",
         " * Spleen is (c) 2018-2024 Frederic Cambus, BSD-2-Clause (LICENSE.spleen).",
         " * What the tables hold is told where they are made, gen/mkfonts.py, and used in mdj_text.h and mdj_fb.h. */",
         "#ifndef MDJ_FONTS_H", "#define MDJ_FONTS_H", "#include <stdint.h>",
         "#define FONT_NGLYPHS %d" % len(codes), "#define FONT_ASCII %d" % ASCII,
         "/* the letters of the two text sizes: from, to, the number of the first one's drawing */",
         "static const struct { uint16_t first, last, at; } font_ranges[%d] = {%s};" % (
             len(RANGES), ",".join("{0x%04X,0x%04X,%d}" % (a, b, n) for (a, b), n in zip(RANGES, at)))]
    for name, w, h in TEXT_SIZES:
        o += table(name, w, h, codes, lambda code: drawing(chr(code), name, drawn))
        print("%s: %d letters, %d of them Spleen's, %d drawn for the player" % (
            name, len(codes), sum(c in drawn["spleen"][name] and chr(c) not in drawn["own"][name] for c in codes),
            sum(chr(c) in drawn["own"][name] for c in codes)))
    o += ["/* the big font: only these, the player draws nothing else in it */", "#define FONT_BIG_HAS \"%s\"" % BIG_HAS]
    o += table("16x32", 16, 32, [ord(c) for c in BIG_HAS], lambda code: big[code])
    pairs = joined(codes)
    o += ["/* which letter two are together: a plain one (the low 11 bits) with a mark (its number, font_marks, above them), and the letter; in order */",
          "static const struct { uint16_t apart, letter; } font_joined[%d] = {" % len(pairs)]
    o += ["  %s," % ",".join("{0x%04X,0x%04X}" % pair for pair in pairs[i:i + 8]) for i in range(0, len(pairs), 8)] + ["};"]
    after = [chr(c) for c in codes[ASCII:]]
    o += ["/* where each letter after ASCII stands in a list sorted by name: a number in the low 11 bits; above them, for a letter that stands as two, which of font_second's",
          " * is the second one (from 1) */", "static const char font_second[] = \"%s\";" % SECONDS]
    o += numbers("uint16_t", "font_place", [place_of(c) for c in after], 16, "0x%04X")
    o += ["/* the combining marks from U+0300 on: each one's number, 0 for a mark no letter here has */"]
    o += numbers("uint8_t", "font_marks", [MARKS.get(c, (0,))[0] for c in range(0x300, max(MARKS) + 1)], 41, "%d")
    o += ["/* the Latin letters the fonts do not have, U+%04X to U+%04X and U+%04X to U+%04X: the letter drawn instead, 0 for none */" % (RARE[0] + RARE[1])]
    o += numbers("uint8_t", "font_rare", [rare_of(c) for a, b in RARE for c in range(a, b + 1)], 32, "%d")
    o.append("#endif")
    with open(out, "w", encoding="utf-8") as f:
        f.write("\n".join(o) + "\n")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])

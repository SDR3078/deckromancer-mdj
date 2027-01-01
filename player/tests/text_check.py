#!/usr/bin/env python3
"""text_check.py PROGRAM... — a name from the export to the screen and into its place in the lists; and the deck of a track without an analysis
(FINDINGS Addendum 104).

PROGRAM is tests/text_test.c built for this machine, or "qemu-arm-static text_test.armv5": the player's own functions, which answer a question a line. What
is right is worked out from elsewhere: Unicode's tables as Python has them, the alphabets of the languages written out below, and lengths and times.
Nothing here reads the player's tables of letters, but for the drawings themselves (tests/screens_read.py's reader of mdj_fonts.h).

Every name is made up. Prints a line a check, "PASSED: 0 failure(s)" and exits 0, or the reasons and exits 1."""
import os
import random
import struct
import subprocess
import sys
import tempfile
import unicodedata

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bigpdb                                                   # noqa: E402 (an export's pages, and its rows)
from screens_read import BIG, MEDIUM, ONE_DRAWING, SMALL        # noqa: E402 (the player's fonts, read from src/common/mdj_fonts.h)
from text_order import CYRILLIC, places                         # noqa: E402

LATIN = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
# what each language writes beside those: the capitals, and small letters without one
LATIN_LANGUAGES = {
    "Polish": "ĄĆĘŁŃÓŚŹŻ", "Czech": "ÁČĎÉĚÍŇÓŘŠŤÚŮÝŽ", "Slovak": "ÁÄČĎÉÍĹĽŇÓÔŔŠŤÚÝŽ", "Hungarian": "ÁÉÍÓÖŐÚÜŰ", "Romanian": "ĂÂÎȘȚ", "Turkish": "ÇĞİÖŞÜÂÎÛı",
    "Croatian": "ČĆĐŠŽ", "Slovene": "ČŠŽ", "Lithuanian": "ĄČĘĖĮŠŲŪŽ", "Latvian": "ĀČĒĢĪĶĻŅŌŖŠŪŽ", "Estonian": "ÄÕÖÜŠŽ", "Swedish and Finnish": "ÅÄÖŠŽ",
    "Danish and Norwegian": "ÆØÅ", "Icelandic": "ÁÐÉÍÓÚÝÞÆÖ", "Faroese": "ÁÐÍÓÚÝÆØ", "Northern Sami": "ÁČĐŊŠŦŽ", "German": "ÄÖÜß", "Dutch": "ÉËÏĲ",
    "French": "ÀÂÆÇÉÈÊËÎÏÔŒÙÛÜŸ", "Spanish": "ÁÉÍÑÓÚÜ", "Catalan": "ÀÇÈÉÍÏĿÒÓÚÜ", "Portuguese": "ÁÂÃÀÇÉÊÍÓÔÕÚ", "Albanian": "ÇË", "Maltese": "ĊĠĦŻ",
    "Welsh": "ÂÊÎÔÛŴŶ", "Irish": "ÁÉÍÓÚ", "Esperanto": "ĈĜĤĴŜŬ"}
# the alphabets that are not Latin, each in its own order, as its schoolbooks have it
ALPHABETS = {
    "Greek": "ΑΒΓΔΕΖΗΘΙΚΛΜΝΞΟΠΡΣΤΥΦΧΨΩ", "Russian": "АБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ", "Ukrainian": "АБВГҐДЕЄЖЗИІЇЙКЛМНОПРСТУФХЦЧШЩЬЮЯ",
    "Belarusian": "АБВГДЕЖЗІЙКЛМНОПРСТУЎФХЦЧШЫЬЭЮЯ", "Bulgarian": "АБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЬЮЯ", "Serbian": "АБВГДЂЕЖЗИЈКЛЉМНЊОПРСТЋУФХЦЧЏШ",
    "Macedonian": "АБВГДЃЕЖЗЅИЈКЛЉМНЊОПРСТЌУФХЦЧЏШ"}
# ... and the letters with accents that stand with a plain one there
WITH_ACCENTS = {"Greek": "ΆΈΉΊΌΎΏΪΫςΐΰ", "Russian": "Ё", "Belarusian": "Ё", "Bulgarian": "Ѝ", "Macedonian": "ЀЍ"}
FONTS = (("6x12", SMALL), ("8x16", MEDIUM))
# the letters of one language that are a single pixel apart in 6x12, where an accent has two rows; most of them are Spleen's own
ONE_PIXEL_APART = [set(pair) for pair in "ıi ií àâ èê êë îï ùû ûü éě ÉĚ ćč ĆČ ĹĽ".split()]
CJK = "東京夜"                                                    # letters the player does not have

fails = []
count = 0


def check(right, what, why=""):
    """a line of the report"""
    global count
    count += 1
    if right:
        print("  ok   " + what)
    else:
        fails.append("%s%s" % (what, ": " + str(why)[:600] if why else ""))
        print("  FAIL " + fails[-1])


# ---- asking the player ----
class Player:
    """collects questions, asks them all in one run, and hands out the answers in the same order"""

    def __init__(self, program):
        self.program = program

    def ask(self, questions):
        run = subprocess.run(self.program, input="\n".join(questions) + "\n", stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True)
        answers = run.stdout.split("\n")[:-1]
        if run.returncode or len(answers) != len(questions):
            print(run.stderr[-3000:])
            asked = questions[len(answers)] if len(answers) < len(questions) else "(all answered)"
            sys.exit("FAILED: 1 failure(s): the program ended with %d after %d of %d answers; the next question: %s" % (
                run.returncode, len(answers), len(questions), asked[:300]))
        return answers


def h(text, coding="utf-8"):
    """a text, or bytes, as a question has it"""
    data = text if isinstance(text, bytes) else text.encode(coding)
    return data.hex() or "-"


def told(answer):
    """an answer's text"""
    return "" if answer == "-" else bytes.fromhex(answer).decode("utf-8", "surrogateescape")


def codes(answer):
    """the letters of a "letters" answer"""
    return "".join(chr(int(word.split(":")[0], 16)) for word in answer.split("|")[0].split())


# ---- the letters ----
def of_language(name):
    """a language's letters, capitals and small ones"""
    capitals = LATIN + LATIN_LANGUAGES[name] if name in LATIN_LANGUAGES else ALPHABETS[name] + WITH_ACCENTS.get(name, "")
    small = "".join(c.lower() for c in capitals if len(c.lower()) == 1)                       # (the small letter of İ is an i, and there)
    return "".join(dict.fromkeys(capitals + small))


def check_letters(player):
    languages = list(LATIN_LANGUAGES) + list(ALPHABETS)
    every = "".join(dict.fromkeys("".join(of_language(n) for n in languages)))
    answers = dict(zip(every, player.ask(["letters " + h(c) for c in every])))
    question = SMALL.shapes["?"], MEDIUM.shapes["?"]
    twin = {"Ș": "Ş", "ș": "ş", "Ț": "Ţ", "ț": "ţ"}                                          # (Romanian's comma: Spleen draws a cedilla as one)
    bad = [c for c in every if codes(answers[c]) != twin.get(c, c)]
    check(not bad, "every letter of %d languages, %d in all, is drawn as itself and not as a question mark" % (len(languages), len(every)), "".join(bad))
    no = [c for c in every for _, font in FONTS if font.shapes.get(twin.get(c, c)) in question + (None, (0,) * font.h)]
    check(not no, "each has a drawing in both text sizes", "".join(no))
    alike = ["%s and %s (%s, %s)" % (a, b, name, size) for name in languages for size, font in FONTS for a, b in too_alike(of_language(name), font, twin)
             if size != "6x12" or {a, b} not in ONE_PIXEL_APART]
    alike += ["%s: the same drawing" % " and ".join(sorted(pair)) for pair in ONE_PIXEL_APART if len({SMALL.shapes[c] for c in pair}) == 1]
    check(not alike, "in no language do two letters look the same: 2 pixels apart or more, but for %d pairs in 6x12 that have 1 (é and ě)" % len(ONE_PIXEL_APART), "; ".join(alike[:8]))
    return every


def too_alike(letters, font, twin):
    """the pairs of a language's letters that are hard to tell apart: less than two pixels between them"""
    shapes = [(c, font.shapes[twin.get(c, c)]) for c in letters]
    for i, (a, one) in enumerate(shapes):
        for b, other in shapes[i + 1:]:
            if sum(bin(p ^ q).count("1") for p, q in zip(one, other)) < 2:
                yield a, b


# ---- from the export ----
def words(rnd, letters, most=60):
    """a made-up name of letters, now and then with a space"""
    return "".join(rnd.choice(letters) if rnd.random() < 0.85 else " " for _ in range(rnd.randint(1, most))).strip() or letters[0]


def check_export(player, every, rnd):
    names = [words(rnd, of_language(n), 40) for n in list(LATIN_LANGUAGES) + list(ALPHABETS) for _ in range(6)]
    whole = player.ask(["string 90 400 " + h(n, "utf-16-le") for n in names])
    check([told(a) for a in whole] == names, "%d names in every language's letters come out of the export's UTF-16 letter for letter" % len(names),
          [n for n, a in zip(names, whole) if told(a) != n][:3])
    plain = ["Synth plain name number %d" % i for i in range(9)]
    short = player.ask(["string %s 96 %s" % (kind, h(n)) for n in plain for kind in ("1", "40")])
    check([told(a) for a in short] == [n for n in plain for _ in range(2)], "and out of both of its kinds of ASCII", short)
    # accents that stand apart from their letters, as a Mac writes them in a file's name
    apart = [unicodedata.normalize("NFD", n) for n in names]
    answers = player.ask(["letters " + h(told(a)) for a in player.ask(["string 90 400 " + h(n, "utf-16-le") for n in apart])])
    want = [n.translate(ONE_DRAWING) for n in names]
    check([codes(a) for a in answers] == want, "the same names with every accent apart from its letter are drawn as the same letters",
          [(w, codes(a)) for w, a in zip(want, answers) if codes(a) != w][:3])
    pairs = [c for c in every if len(unicodedata.normalize("NFD", c)) > 1 and c not in "ȘșȚț"]
    answers = player.ask(["letters " + h(unicodedata.normalize("NFD", c)) for c in pairs])
    check([codes(a) for a in answers] == pairs, "each of the %d letters with an accent is put together from its two or three parts" % len(pairs),
          "".join(c for c, a in zip(pairs, answers) if codes(a) != c))
    twice = player.ask(["join " + h(n) for n in apart])
    check([told(a) for a in twice] == want, "such a name, its accents put to their letters as the library loads, is byte for byte the one written with joined letters",
          [(w, told(a)) for w, a in zip(want, twice) if told(a) != w][:3])
    odd = [("x\u0301y", "xy"), ("\u0301abc", "abc"), ("e\u0323\u0301", "é"), ("\u0301", ""), ("a\u0361b", "ab"), ("東\u0301", "東"), ("и\u0306\u0301", "й")]
    answers = player.ask(["letters " + h(t) for t, _ in odd])
    check([codes(a) for a in answers] == [w for _, w in odd], "an accent no letter here has, or with no letter before it, leaves the rest as it is", answers)


def check_broken(player, rnd):
    lone, other = b"\x3d\xd8", b"\xa9\xdc"                                                    # the two halves of a letter past U+FFFF
    a, b = "ж".encode("utf-16-le"), "Б".encode("utf-16-le")
    cases = [(a + lone + b, "ж\ufffdБ"), (a + other + b, "ж\ufffdБ"), (a + other + lone + b, "ж\ufffd\ufffdБ"), (a + lone, "ж\ufffd"), (lone + lone + other + b, "\ufffd\U0001f4a9Б"),
             (a + lone + other + b, "ж\U0001f4a9Б"), (a + b[:1], "ж"), (b"", ""), (a + b"\0\0" + b, "ж")]
    answers = [told(x) for x in player.ask(["string 90 96 " + h(data) for data, _ in cases])]
    check(answers == [want for _, want in cases], "half of a letter in the export's UTF-16 is one question mark, and the letter after it stays", answers)
    texts = [bytes(rnd.choice((rnd.randint(1, 255), rnd.randint(0xC0, 0xF7), rnd.randint(0x80, 0xBF), 0xCC, 0x41)) for _ in range(rnd.randint(0, 12))) for _ in range(3000)]
    texts += [t[:n] for t in ("Щ東é\U0001f4a9и\u0306".encode(),) for n in range(len(t) + 1)] + [b"\xc0\x80", b"\xe0\x80\x80", b"\xf0\x80\x80\x80", b"\xff\xff"]
    answers = player.ask(["letters " + h(t) for t in texts])
    want = [" | %d letters, %d bytes read" % (len(letters_of(t)), len(t)) for t in texts]
    bad = [(t.hex(), a) for t, a, w in zip(texts, answers, want) if a.split("|")[1] != w.split("|")[1]]
    check(not bad, "%d broken texts are read to their end and never past it, each letter once" % len(texts), bad[:3])
    joined = [told(a).encode("utf-8", "surrogateescape") for a in player.ask(["join " + h(t) for t in texts])]
    bad = [(t.hex(), j.hex()) for t, j in zip(texts, joined) if len(j) > len(t) or places(text_of(j)) != places(text_of(t))]
    check(not bad, "putting accents to their letters makes none of them longer, and changes no letter of it", bad[:3])
    answers = player.ask(["draw 6x12 " + h(t) for t in texts[:400]])
    check(not [a for a in answers if a.startswith("the width")], "and drawn as wide as they are measured", answers[:2])
    pairs = [(t[:k] + a, t[:k] + b) for t, a, b in zip(texts, texts[1:], texts[2:]) for k in range(len(t) + 1)]
    pairs = [(a, b) for a, b in pairs if all(map(at_home, text_of(a) + text_of(b)))][:6000]
    answers = player.ask(["order %s %s" % (h(a), h(b)) for a, b in pairs])
    bad = [(a.hex(), b.hex(), x) for (a, b), x in zip(pairs, answers) if int(x) != sign(places(text_of(a)), places(text_of(b)))]
    check(not bad, "and %d pairs of them that begin alike stand in the lists by those same letters" % len(pairs), bad[:3])


def text_of(data):
    """a broken text as the player takes it: UTF-8 where it is, each other byte by itself, as Latin-1 has it"""
    out, i = "", 0
    while i < len(data):
        size = 1 if data[i] < 0xC0 else 2 if data[i] < 0xE0 else 3 if data[i] < 0xF0 else 4
        part = data[i:i + size]
        if len(part) < size or any(b & 0xC0 != 0x80 for b in part[1:]):
            part = data[i:i + 1]
        code = part[0]
        if len(part) > 1:
            code = part[0] & 0x3F >> size - 1
            for b in part[1:]:
                code = code << 6 | b & 0x3F
        out += chr(code) if 0 < code < 0x110000 and not 0xD800 <= code < 0xE000 else "\ufffd"
        i += len(part)
    return out


def at_home(c):
    """a letter whose place text_order.py knows: not one drawn as another (check_stand_ins has those), nor a code that is no letter"""
    return c < "\u0180" or any(first <= c <= last for first, last in ("\u0300\u03ce", "\u0400\u045f", "\u3000\u9fff", "\U00010000\U0010ffff"))


def letters_of(data):
    """its letters, without the marks on them"""
    return [c for c in text_of(data) if not 0x300 <= ord(c) < 0x370]


def check_library(player):
    """a whole export, written as rekordbox writes it, through the player's own loader"""
    names = ["Synth " + "".join(of_language(n)[-9:]) for n in LATIN_LANGUAGES] + ["Синт " + ALPHABETS[n][-9:] for n in ALPHABETS]
    names += [("СИНТ" * 12)[:46], "СИНТ" * 15, "Synth Şişede"]
    apart = [unicodedata.normalize("NFD" if i % 3 else "NFC", n) for i, n in enumerate(names)]                 # (most of them as a Mac writes them)
    apart[-3:-1] = names[-3:-1]
    keys = ["Am", "F#m", "8A"]
    folder = "/PIONEER/USBANLZ/P%03X/%08X/ANLZ0000.DAT"
    row, text = bigpdb.S.track_row, bigpdb.S.dstr
    tables = [(0, [row(i, n, i, 1, 1 + i % 3, 12000, 180, "/Contents/SYNTH/synth.mp3", folder % (i, i)) for i, n in enumerate(apart, 1)]),
              (2, [struct.pack("<HHIBB", 0x60, 0, i, 3, 10) + text("Synth & " + n) for i, n in enumerate(apart, 1)]),
              (5, [struct.pack("<II", i, i) + text(k) for i, k in enumerate(keys, 1)]),
              (7, [struct.pack("<IIIII", 0, 0, i, i, 0) + text(n) for i, n in enumerate(apart, 1)])]
    with tempfile.TemporaryDirectory() as work:
        path = os.path.join(work, "export.pdb")
        bigpdb.write_tables(path, tables)
        answer = [told(word).translate(ONE_DRAWING) for word in player.ask(["library " + path])[0].split()]
    want = [w for i, n in enumerate(names, 1) for w in (kept(n, 96), kept("Synth & " + n, 48), keys[i % 3], folder % (i, i))] + [kept(n, 48) for n in apart]
    want = [w.translate(ONE_DRAWING) for w in want]                                                          # (Romanian's comma is put on as a cedilla)
    check(answer == want, "an export of %d tracks and playlists in 34 languages loads with every title and artist as it was written, its accents joined, every key, playlist and "
          "analysis path as it is, and a title of 46 Russian letters whole" % len(names), [p for p in zip(answer, want) if p[0] != p[1]][:4])


def path_of(word, size):
    """a made-up path of that many bytes, or up to three less, in the letters of a word"""
    out = "/Contents/"
    for i in range(size):
        letter = "/" if i % 40 == 39 else word[i % len(word)]
        if len((out + letter).encode()) > size:
            break
        out += letter
    return out


def check_paths(player, rnd):
    """a path that is cut opens nothing: each one whole as a load asks for it, after the loader and a sort, whatever its letters and its length"""
    texts = ["Synth Evening ", "Синтетический оркестр ", "Συνθετική Ορχήστρα ", "東京の夜", "\U0001f4a9"]
    usual = "/PIONEER/USBANLZ/P%03X/%08X/ANLZ0000.DAT"
    rows = [(path_of(w, size), usual) for w in texts for size in [60, *range(184, 200), *range(248, 260), 1000, 3000]]
    rows += [(path_of(w, size), "/PIONEER/USBANLZ/" + path_of(w, more)[10:]) for w in texts for size, more in [(60, n) for n in range(54, 72)] + [(300, 120), (1200, 700)]]
    rows = [(i, path, anlz % (i, i) if anlz == usual else anlz) for i, (path, anlz) in enumerate(rows, 1)]
    row = bigpdb.S.track_row
    exports = {"long": [row(i, texts[rnd.randrange(4)][rnd.randrange(8):], 1, 1, 1, 12000, 180, path, anlz) for i, path, anlz in rows],
               "usual": [row(i, "Synth %d" % i, 1, 1, 1, 12000, 180, "/Contents/SYNTH/synth%05d.mp3" % i, usual % (i, i)) for i in range(1, 101)],
               "hostile": [row(i, "Synth %d" % i, 1, 1, 1, 12000, 180, path_of(texts[0], 3800), usual % (i, i)) for i in range(1, 101)]}
    answers = {}
    with tempfile.TemporaryDirectory() as work:
        for name, tracks in exports.items():
            bigpdb.write_tables(os.path.join(work, name), [(0, tracks)])
            answers[name] = player.ask(["paths %s 0" % os.path.join(work, name)])[0]
    said, _, room = answers["long"].partition(" left ")
    said = said.split()
    got = {int(i): (told(path), told(anlz)) for i, path, anlz in zip(said[::3], said[1::3], said[2::3])}
    bad = [(i, path, got.get(i)) for i, path, anlz in rows if got.get(i) != (path, anlz)]
    check(not bad, "%d tracks whose paths have up to 3,000 bytes, in Latin, Russian, Greek and Japanese letters, are found by their whole path and their whole analysis path once "
          "the library is sorted" % len(rows), bad[:2])
    pieces = sum(-(-(rest_of(path, 192) + rest_of(anlz, 64) + 2) // 64) for _, path, anlz in rows if rest_of(path, 192) + rest_of(anlz, 64))
    check(room == "0, %d of %d pieces" % (pieces, pieces) and answers["usual"].endswith("left 0, 0 of 0 pieces"),
          "what does not fit a row takes pieces of 64 bytes, no more than it needs, and a library without such paths none", (room, pieces, answers["usual"][-30:]))
    each = -(-(rest_of(path_of(texts[0], 3800), 192) + 2) // 64)
    fit = 4096 // each
    check(answers["hostile"].endswith("left %d, %d of %d pieces" % (100 - fit, fit * each, fit * each)) and answers["hostile"].count(" ") == 3 * fit + 5,
          "of 100 tracks with paths of 3,800 bytes 256 KB are kept, and the %d tracks past that are counted as missing" % (100 - fit), answers["hostile"][-60:])


def rest_of(text, size):
    """the bytes of a path that do not fit its field: ASCII fills it, any other text stops where a letter of four bytes might not fit"""
    whole = len(text.encode())
    return whole - min(whole, size - 1) if text.isascii() else whole - len(kept(text, size).encode())


def kept(name, size):
    """what a field of that many bytes keeps of a name in UTF-16: whole letters, while one of four bytes would still fit"""
    out = ""
    for c in name:
        if len(out.encode()) >= size - 4:
            break
        out += c
    return out


def check_fields(player):
    russian, latin = "СИНТ" * 20, "Synth " * 20
    asked = ["string 90 96 " + h(russian, "utf-16-le"), "string 90 48 " + h(russian, "utf-16-le"), "string 1 96 " + h(latin), "copy 28 " + h(russian),
             "copy 28 " + h("e\u0301" * 20), "copy 28 " + h("short"), "copy 28 " + h("a" * 27), "copy 28 " + h("a" * 26 + "é"), "copy 1 " + h("é")]
    title, artist, ascii_title, name, marks, short, full, cut, none = [told(a) for a in player.ask(asked)]
    check(title == russian[:46] and artist == russian[:22] and ascii_title == latin[:95],
          "a title keeps 46 letters of two bytes, an artist 22, and a title 95 of ASCII, each cut after a whole letter", (len(title), len(artist), len(ascii_title)))
    check(name == russian[:13] and marks == "e\u0301" * 9 and short == "short" and full == "a" * 27 and cut == "a" * 26 and none == "",
          "a text into a smaller field ends after a whole letter", (name, marks, short, full, cut, none))
    cues = ["Синт дроп вниз", "СИНТЕТИЧЕСКИЙ", "Συνθ πτώση", "Spadek żółć", "DROP", "Synth cue name that is far too long"]
    answers = [told(a) for a in player.ask(["cue " + h(c, "utf-16-be") for c in cues])]
    check(all(c.startswith(a) and len(a) >= min(len(c), 12) for c, a in zip(cues, answers)),
          "a memory cue's name reaches the deck with the 12 letters its mark has room for", answers)


def check_stand_ins(player):
    quotes = [("‘a’ ‚b′", "'a' 'b'"), ("“a” „b″", '"a" "b"'), ("a–b—c‐d−e", "a-b-c-d-e"), ("a…", "a."), ("№5", "N5"), ("Əə", "Ee"), ("ȘșȚț", "ŞşŢţ")]
    answers = player.ask(["letters " + h(t) for t, _ in quotes])
    check([codes(a) for a in answers] == [w for _, w in quotes], "printers' quotes, dashes and dots are drawn as ASCII's, a number sign as N", answers)
    far = [chr(c) for a, b in ((0x180, 0x24F), (0x1E00, 0x1EFF)) for c in range(a, b + 1)]
    far = [c for c in far if unicodedata.normalize("NFD", c)[0] in LATIN + LATIN.lower() and c not in "ȘșȚț" and len(unicodedata.normalize("NFD", c)) > 1]
    answers = player.ask(["letters " + h(c) for c in far])
    check([codes(a) for a in answers] == [unicodedata.normalize("NFD", c)[0] for c in far],
          "%d rarer Latin letters, Vietnamese's among them, are drawn without their accents" % len(far), answers[:4])
    answers = player.ask(["letters " + h(CJK), "letters " + h("\U0001f4a9")])
    check([a.split("|")[0] for a in answers] == ["".join("%x:31 " % ord(c) for c in CJK), "1f4a9:31 "], "a letter the player does not have is one question mark", answers)


# ---- the lists ----
def sign(a, b):
    return (a > b) - (a < b)


def check_order(player, rnd):
    kept = [n for n, letters in ALPHABETS.items() if n != "Greek" and [c for c in CYRILLIC if c in letters.lower()] != list(letters.lower())]
    check(not kept, "the one order of the Cyrillic letters used here keeps the order of every alphabet", kept)
    rows = [(n, a, b) for n, letters in ALPHABETS.items() for a, b in zip(letters, letters[1:])]
    answers = player.ask(["order %s %s" % (h(a + "яωz"), h(b.lower())) for _, a, b in rows])
    check(answers == ["-1"] * len(rows), "Greek and the %d Cyrillic alphabets each stand in their own order, capital or not" % (len(ALPHABETS) - 1),
          [r for r, a in zip(rows, answers) if a != "-1"][:5])
    letters = "".join(dict.fromkeys("".join(of_language(n) for n in LATIN_LANGUAGES)))
    pairs = [("Synth " + c + "n", "Synth " + "".join(chr(p) for _, p in places(c)) + "N") for c in letters if c not in LATIN + LATIN.lower()]
    pairs += [("Straße", "STRASSE"), ("Ærø", "aero"), ("Þór", "thor"), ("cœur", "COEUR"), ("Élan", "elan"), ("e\u0301lan", "ÉLAN"), ("Ёлка", "елка"), ("ЕЛКА", "ёлка"), ("Άνεμος", "ανεμοσ"),
              ("“Synth”", '"synth"'), ("it’s", "IT'S")]
    answers = player.ask(["order %s %s" % (h(a), h(b)) for a, b in pairs])
    check(answers == ["0"] * len(pairs), "%d names with an accent, a ß or an æ stand exactly where the plain spelling stands, capital or not" % len(pairs),
          [p for p, a in zip(pairs, answers) if a != "0"][:6])
    row = ["", " ", "!a", "'a", "(a", "0", "10", "2", "9", "?", "Ablun", "Äbrol", "Ąbrum", "Achto", "Æzur", "Azur", "Azz", "b", "Çevru", "Čevur", "Éfrul", "Efrum", "Łatrin", "Lbtrin", "Øblim",
           "Obmil", "ßz", "Straßa", "Strassb", "sz", "Ülmo", "Z", "Žąbak", "Zz", "~", "Ωmega", "Ёжрин", "Жабур", "Їжорин", "Йотрин", "Яблун", "\u6769", "\u676a", "東京", "\U0001f4a9", "\U0001f4aa"]
    pairs = [(i, j) for i in range(len(row)) for j in range(len(row)) if i != j]
    answers = player.ask(["order %s %s" % (h(row[i]), h(row[j])) for i, j in pairs])
    bad = [(row[i], row[j], a) for (i, j), a in zip(pairs, answers) if int(a) != sign(i, j)]
    check(not bad, "%d names from an empty one to a sign past Unicode's first plane stand in the order they are written in here" % len(row), bad[:6])
    ascii_names = ["".join(chr(rnd.randint(0x20, 0x7E)) for _ in range(rnd.randint(0, 9))) for _ in range(1500)]
    answers = player.ask(["order %s %s" % (h(a), h(b)) for a, b in zip(ascii_names, ascii_names[1:])])
    check([int(a) for a in answers] == [sign(a.lower(), b.lower()) for a, b in zip(ascii_names, ascii_names[1:])], "names in ASCII alone stand in the order they had before", "")
    names = [near(rnd) for _ in range(6000)]
    answers = player.ask(["order %s %s" % (h(a), h(b)) for a, b in zip(names, names[1:])])
    bad = [(a, b, x) for a, b, x in zip(names, names[1:], answers) if int(x) != sign(places(a), places(b))]
    check(not bad, "%d pairs of names close to each other, in the three alphabets, with accents joined and apart, compare as worked out here" % len(answers), bad[:4])


def near(rnd):
    """a name from a few letters that are easily mixed up, so that two of them often begin alike"""
    text = "".join(rnd.choice(("e", "é", "E", "è", "s", "ß", "ss", "ae", "æ", "и", "й", "И", "ї", "і", "α", "ά", "Σ", "ς", "z", "東", "ѓ", "г", "ґ", " ", "ŋ", "x\u0301")) for _ in range(rnd.randint(0, 5)))
    return unicodedata.normalize(rnd.choice(("NFC", "NFD")), text)


def check_sort(player, rnd):
    letters = "aáäbcčdeéfoøuüzżαάβωавгґдеёжиїйяAÁBEOZΑΩАВЯ"
    tracks = [(i, rnd.choice((0, 9000, 12400, 12800, 17450)), words(rnd, letters, 5), words(rnd, letters, 3), rnd.choice(("", "Am", "8A", "F#m", "Bb"))) for i in rnd.sample(range(1, 1 << 32), 1200)]
    orders = {"TITLE": lambda t: (places(t[2]), t[0]), "ARTIST": lambda t: (places(t[3]), places(t[2]), t[0]), "BPM": lambda t: (t[1], places(t[2]), t[0]),
              "KEY": lambda t: (places(t[4]), places(t[2]), t[0])}
    asked = ["track %d %d %s %s %s" % (i, bpm, h(title), h(artist), h(key)) for i, bpm, title, artist, key in tracks]
    rows = {}
    for mode, (name, order) in enumerate(orders.items()):
        rows[mode] = sorted(tracks, key=order)
        asked.append("sort %d" % mode)
        if name in ("TITLE", "ARTIST"):
            asked += ["jump %d %d %d" % (mode, row, way) for row in range(0, 1200, 7) for way in (1, -1)]
    answers = player.ask(asked)[len(tracks):]
    for mode, name in enumerate(orders):
        got, want = [int(i) for i in answers.pop(0).split()], [t[0] for t in rows[mode]]
        check(got == want, "1,200 names sorted by %s: the order worked out here, and names that are the same in a fixed one, by their numbers" % name,
              [(g, w) for g, w in zip(got, want) if g != w][:4])
        if name in ("TITLE", "ARTIST"):
            firsts = [places(t[2 + mode])[:1] for t in rows[mode]]
            jumps = [jump(firsts, row, way) for row in range(0, 1200, 7) for way in (1, -1)]
            got = [int(answers.pop(0)) for _ in jumps]
            check(got == jumps, "SHIFT with BROWSE goes from letter to letter there, an accented one being no letter of its own", [x for x in zip(got, jumps) if x[0] != x[1]][:4])


def jump(firsts, row, way):
    """the row SHIFT with BROWSE goes to: the next first letter, or the first row of the letter before"""
    if way > 0:
        return next((i for i in range(row, len(firsts)) if firsts[i] != firsts[row]), len(firsts) - 1)
    at = firsts.index(firsts[row])
    return firsts.index(firsts[at - 1]) if at else 0


# ---- the screen ----
def picture(answer, w):
    """a "draw" answer as rows of bits, w pixels wide"""
    return [format(int(row, 16), "0%db" % (len(row) * 4))[:w] if row else "" for row in answer.split(" ")]


def read_picture(rows, font, first=0):
    """the letters in a picture of text whose first cell begins at the column first"""
    cells = range(first, len(rows[0]) - font.w + 1, font.w)
    return [font.letters.get(tuple(int(r[x:x + font.w], 2) for r in rows)) for x in cells]


def text_in(rows, font):
    """the text in a picture of it, without the blanks before and after"""
    return "".join(letter or "\ufffd" for letter in read_picture(rows, font)).strip()


def check_drawing(player, every):
    texts = [every[i:i + 40] for i in range(0, len(every), 40)]
    asked = [(size, font, form, t) for size, font in FONTS for t in texts for form in ("NFC", "NFD")]
    answers = player.ask(["draw %s %s" % (size, h(unicodedata.normalize(form, t))) for size, _, form, t in asked])
    twin = str.maketrans("ȘșȚț", "ŞşŢţ")
    bad = [t for (size, font, form, t), a in zip(asked, answers) if read_picture(picture(a, len(t) * font.w), font) != [font.letters[font.shapes[c]] for c in t.translate(twin)]]
    check(not bad, "all %d letters are on the frame in both sizes as mdj_fonts.h has them, with their accents joined and apart" % len(every), bad[:2])
    spots = [("%s %d %d %s" % (size, x, y, h(t))) for size, _ in FONTS for t in texts[:4] + texts[-3:] for x, y in ((3, 5), (-9, 100), (300, -5), (440, 262), (0, 0))]
    answers = player.ask(["ways " + s for s in spots])
    check(answers == ["same"] * len(spots), "the same pixels upright, turned for the MDJ-900's panel and through a tint window, on the frame and over its edges", answers)


def check_title(player):
    title = "Synth Żółta gęś, Съешь щётку, Άλφα и ещё немного Šíření"
    shown = [MEDIUM.letters[MEDIUM.shapes[c]] for c in title]
    over = len(title) * 8 - 288
    moments = [0, 1499, 1500, 1660, 1500 + 20 * 100, 1500 + 20 * over, 3000 + 20 * over, 3000 + 20 * over + 20 * 57, 2999 + 40 * over]
    answers = player.ask(["title %d %s" % (ms, h(unicodedata.normalize(form, title))) for ms in moments for form in ("NFC", "NFD")])
    bad = []
    for i, ms in enumerate(moments):
        joined, apart = answers[2 * i], answers[2 * i + 1]
        t = ms % (over * 40 + 3000)
        shift = 0 if t < 1500 else min(over, (t - 1500) // 20) if t < 3000 + 20 * over else over - (t - 3000 - 20 * over) // 20
        first = -(-shift // 8)                                                                # the first letter that is whole in the window
        seen = read_picture(picture(joined, 288), MEDIUM, first * 8 - shift)
        if joined != apart or seen != shown[first:first + len(seen)] or len(seen) < 35:
            bad.append((ms, "".join(c or "\ufffd" for c in seen)))
    check(not bad, "a long title in four languages scrolls letter by letter to its end and back, its accents joined or apart", bad[:3])


def check_bpm(player):
    numbers = [(0, 0), (0, 12800), (12800, 0), (1, 1), (99, 99), (12400, 12400), (12405, 12405), (17450, 17450), (99999, 99999)]
    want = ["---.--", "---.--", "0.00", "0.01", "0.99", "124.00", "124.05", "174.50", "999.99"]
    answers = player.ask(["bpm %d %d" % n for n in numbers])
    check(answers == want and all(c in BIG.shapes for c in "".join(want)), "a track without a BPM has no number, one with a BPM always has, and the big font can draw what stands there", answers)
    decks = [((12800, 65536, 0), "128.00"), ((12800, 62915, 0), "122.88"), ((12800, 0, 0), "0.00"), ((0, 65536, 0), "---.--"), ((0, 0, 0), "---.--"), ((12800, 65536, 12600), "126.00")]
    seen = [text_in(picture(answer, 7 * BIG.w), BIG) for answer in player.ask(["header %d %d %d" % deck for deck, _ in decks])]
    check(seen == [bpm for _, bpm in decks], "on the deck: a track's BPM at its pitch, 0.00 at -100 %, the master's in SYNC, and dashes only for a track that has none", seen)


NOT_ANALYSED = "NO REKORDBOX ANALYSIS"


def strips(answer):
    """a "deck" answer with the words of the big strip as they are read from it"""
    seen, _, rows = answer.partition(" says ")
    return seen + ", says " + text_in(picture(rows, 25 * SMALL.w), SMALL)


def check_deck(player):
    """the two strips of a track without an analysis, at places all along it"""
    lengths = [44100 * 60 * 5 + 12345, 44100 * 75, 7966080, 0x7FFFFFFF]
    spots = [(int(total * share), total) for total in lengths for share in (0, 0.0003, 0.01, 0.25, 0.4999, 0.7531, 0.999)] + [(t - 2, t) for t in lengths]
    answers = player.ask(["deck %d %d 0 0 0" % s for s in spots])
    bad = []
    for (pos, total), answer in zip(spots, answers):
        x = pos * 480 // total
        dark, bright = ("0 %d" % (x - 1) if x else "-1 -1"), ("%d 479" % (x + 1) if x < 479 else "-1 -1")
        minutes = list(dict.fromkeys(m * 44100 * 60 * 480 // total for m in range((total - 1) // (44100 * 60) + 1)))
        want = "big 240 241 small %d dark %s bright %s minutes %s loop, says " % (x, dark, bright, " ".join(map(str, minutes))) + NOT_ANALYSED
        if strips(answer) != want:
            bad.append("at %d of %d: %s; it should be: %s" % (pos, total, strips(answer)[:200], want[:200]))
    check(not bad, "at %d places in tracks from 75 seconds to 13 hours long the playhead stands in both strips where the track is, what was played is dark, what is to come "
          "bright, and each minute is marked" % len(spots), bad[:2])
    total = 44100 * 300
    asked = ["deck %d %d %d %d 0" % (total // 2, total, total // 4, total // 2 - 44100 * 5)] + ["deck %d %d 0 0 %d" % (total // 2, total, w) for w in (1, 2, 3, 4)]
    looped, silent, left, with_bpm, with_beats = [strips(answer) for answer in player.ask(asked)]
    check(looped.endswith("loop 120 %d, says " % ((total // 2 - 44100 * 5) * 480 // total) + NOT_ANALYSED), "a loop's two ends stand in the small strip there too", looped)
    check(left.startswith("big 120 121 small 240 ") and left.endswith(NOT_ANALYSED), "with the big strip's playhead set to the left it stands there, clear of the words", left)
    check(silent == "big 240 241 small 240 dark -1 -1 bright -1 -1 minutes loop, says ", "a track with a waveform has none of that: no bar, no minutes, no line", silent)
    check([seen.partition(", says ")[2] for seen in (with_bpm, with_beats)] == ["NO WAVEFORM"] * 2, "where rekordbox has analysed the track and only the waveform is missing, the strip says "
          "that: with a BPM in the library, and with beats alone", (with_bpm, with_beats))


def main(program):
    player = Player(program)
    rnd = random.Random(104)                                                                  # (the same made-up names in every run)
    every = check_letters(player)
    check_export(player, every, rnd)
    check_broken(player, rnd)
    check_library(player)
    check_paths(player, rnd)
    check_fields(player)
    check_stand_ins(player)
    check_order(player, rnd)
    check_sort(player, rnd)
    check_drawing(player, every)
    check_title(player)
    check_bpm(player)
    check_deck(player)
    for why in fails[:3]:                                                                     # (once more at the end: the gate shows the last five lines)
        print("because: " + why)
    print("%s: %d failure(s) of %d checks" % ("FAILED" if fails else "PASSED", len(fails), count))
    return 1 if fails else 0


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1:]))

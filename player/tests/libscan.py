#!/usr/bin/env python3
"""libscan.py — the gate's own files name nothing of Sander's library (DECISIONS Q85, Sander's decision of 2026-11-15: "the gate's
own checks get neutral wording in the next add-on release"; FINDINGS Addendum 82 §17 took the names out, §22 adds this scan, so that
a name that comes back fails the gate).

The terms are read at run time from the export verify.sh takes (its second argument), never written here: every track's title and
file name (the row's path and its filename field, each with and without its extension), every artist, album and playlist name
(tests/pdb_read.py's row reader; the tables as crate-digger lays them out), and the library's size (tests/libpin.py's pinned track
count). A term of fewer than 4 letters and digits is left out (initials, a word of three letters: too short to tell from the gate's
own text), unless it is one of the rows the gate uses (below). The export must be the pinned one (libpin.py), and the number of terms
of each kind is pinned too (COUNTS), so a reader that stopped reading a kind fails.

The gate's files: verify.sh and its checks' texts (docs/gate-checks.md, which held them itself until release A64), setup.sh,
release/, tools/ (the gate VM's lock tools in tools/gatevm/ among them: they were a folder
of their own, maint/gatevm/, before release A60), firmware/ (its vendored code too), player/tests/, player/bench/ and player/gen/:
every file in them but the .git and __pycache__ folders; a folder or file of these missing from the tree fails.
A term is found as its words in a row, in any case, with or without accents, and with any punctuation, spaces or underscores between
them (its words: its runs of letters and digits), or as one word with nothing between them when that is 5 characters or more; the
library's size as a number standing alone (not within a longer number or word, nor after a point or a comma, nor before a point
or a comma and a digit). A file that is not UTF-8 is searched for the terms (not the size) as UTF-8 with its bad bytes replaced, as
Latin-1, and as UTF-16 in both byte orders from either of its first two bytes. Each file's path in the tree (its folders' names and
its own) is searched for the terms too, as a line is (since Fable's second opinion on A59, its F3: a file
named after a track, or a folder after an artist, was not seen): a path that holds a term not allowed is reported once, at the
folder above the first of its names that holds it, and that file is not read further (its lines would be named by that path).
Since release A60's third step (FINDINGS Addendum 87 §13; the public export's independent check, its H1 and M2), also:
  - a term whose words span a line break (a hard-wrapped line split it): a file's lines are read as one too, and such a term is a
    hit at its first and last line ("path:N-M"), unless it is allowed; the size the same way (its groups wrapped at their space);
  - a term in another spelling: '&' written 'and' and 'and' written '&' (no word), 'feat.', 'ft.' and 'featuring' each written as
    another, its apostrophes left out; each spelling found as the term itself (its allowance is the term's);
  - a line, a path and a file that is not text read with its %-escapes, HTML entities and \\u, \\U and \\x escapes decoded too;
  - the size also next to an underscore (x_N, a file's N_x: an underscore is no part of a word for the size), with its digits in
    groups of three separated by a comma, a point, a space, a no-break, narrow or thin space, an apostrophe or an underscore
    (above five digits the Indian grouping too), not within a longer grouped number; and in a path (each of its names), reported
    as a term in a path is.
Since its fourth step (FINDINGS Addendum 87 §16-§18; the export's second independent check, its C2-M2 and C2-L1-L5), also:
  - a credit's connectors: '&' written 'x' or 'vs', and a connector inside a name ('and', 'x', 'vs', 'vs.' and its long form:
    CONN_RX) written as another of them or as '&'; an apostrophe added to a name that has none;
  - every line, path and file also read in its other writings (views()): its markup and a written \\n, \\r or \\t as a space or as
    nothing (a name with markup around, between or inside its words, a display's two lines as a C string writes them), C's octal
    escapes of UTF-8 decoded with the others, double encoding repaired (UTF-8 read as cp1252), NFKC's plain forms (fullwidth digits),
    the long form of 'vs.' as 'vs'; each also with what may stand inside a word left out (joined(): an apostrophe, the soft hyphen, the
    zero-width characters); a word hyphenated over a line break joined (a hit at its two lines), and a name split inside markup there;
  - the size also in hex after 0x, with an ordinal's or a C literal's letters after it, its groups with a figure or punctuation space,
    a middle dot or two spaces between them, and wrapped after its separator;
  - a term over two or more of a path's names reported at the folder above the first of them (before: above its last, which held its
    first words);
  - the readers' own folder holding no file named after a module of Python's standard library (shadowing(): one could stand in for
    a module libpin.py, pdb_read.py or real_tracks.py import; json and shlex are imported before this folder leads the path), or
    every run refuses.

Allowed, each by a keyed sha256 (libpin.py's key: sha256 over a fixed prefix and the export's bytes, so nothing here gives a term
away, and only the private export can make or check one):
  ALLOW_TERMS  terms that are words of the gate's own text: an everyday English word or phrase, a year, a software's name;
               allowed wherever they stand. Never a term of the rows the gate uses (tests/real_tracks.py's three tracks
               and the rows of tests/libpin.py's values: their titles, file names, artists, composers, remixers and albums, and the
               values themselves): an allowance that is one fails the scan.
  ALLOW_LINES  single lines, by file and text: the private inputs' manifests in release/inputs/ (the release run checks the inputs
               by these names; the public export's step leaves them out or redacts them, maint/github/PUBLISH.md step 3), the two
               shot names of player/tests/testdata/sim_gallery.txt (the documents' gallery shares them; the gate does not run it),
               and a vendored file's credit line.
Every allowance must be used: one that matches nothing fails, so the lists hold what the tree needs and no more, and a scan that
stopped finding would fail on them. A term allowance counts in a path as in a line; a line allowance is a file's line, never a path.
The scan prints the file and line of a hit, and a named path's folder, never the term.

The public copy (release A60, FINDINGS Addendum 87 §8; DECISIONS Q227: the gate passes on the public copy itself): the copy that
maint/github/export_public.py makes redacts the lines ALLOW_LINES allows in the private inputs' manifests and the documents' gallery
(PRIVATE_LINES: the manifests' names by its library step, the gallery's two shot names rewritten whole). A tree is taken for that
copy by release/check_pins.py's marks alone: no STATUS.md, no HANDOVER.md, no docs/DECISIONS.md, no maint/, and a THIRD-PARTY.md at
its top (since release A65; the guide docs/DEVELOPING.md, the mark until then, is in both trees now). There the line
allowances of PRIVATE_LINES are withdrawn, not excused: a term or the size on any line of those files is a hit, and every other
allowance (the 19 terms, the vendored credit line) must still be used. Every other tree is the full tree, with every allowance and
the same output as before: the marks can only take allowances away, so a full tree taken for the public copy fails on its own lines.
Not pinned: what else a tree with these marks holds (it is the public copy for this scan, as for check_pins.py).

  libscan.py EXPORT.pdb TREE           the scan: its last line "LIBSCAN CLEAN (K term and L line allowances, each used; F files)"
                                       ("LIBSCAN CLEAN (the public copy: K term and L line allowances, each used; W line allowances
                                       withdrawn, of the files the export redacts; F files)" there), exit 0; or each hit as "  path:line" ("  path: (not text)"; a named path as
                                       "  folder/: (a file or folder name)"), each unused allowance, and "LIBSCAN FAILED (...)",
                                       exit 1
  libscan.py --selftest EXPORT.pdb     plants each kind of term, chosen from the export by rule, in a scratch tree outside this one,
                                       one in each of the gate's folders and more, three of them in a path (a file's name, a
                                       folder's, the size in a file's name), eleven for the rules of release A60's third step (two
                                       names over a line break, the size next to an underscore and in a path, four spellings,
                                       three escapes; each chosen so that only its rule finds it), seven for its fourth step's ('&'
                                       written 'x', a soft hyphen inside a word, a word hyphenated over a line break, markup inside a
                                       word, C's octal escapes, double encoding, the size in hex), and checks the rules above (since
                                       the fourth step five more, on a made-up library: the connectors and an added apostrophe; the
                                       other writings and splits; the size's new forms; a path over two folders; the standard modules):
                                       "LIBSCAN SELFTEST PASSED (36 plants, 23 checks)", 59 cases (verify.sh pins both counts)
  libscan.py --make EXPORT.pdb TREE    for a maintainer: COUNTS' pin, and each hit's file:line with its line's and its terms' keyed
                                       sha256 (a term of a row the gate uses marked: allow its line instead), never the term
One of the gate's own checkers (HANDOVER.md §7, since release A59), with its selftest's 59 cases (36 plants, 23 checks; 47, 29 and
18 until release A60's fourth step; 34, 18 and 16 until its third) and the scan's 19 term and 17 line allowances pinned (19 and 1 on the
public copy). Not pinned: a name in a spelling other than those above (a transliteration of a letter NFKD keeps, a credit left out or
another connector, a name cut short or its names in another order, a hyphen inside a word on one line, a name run together and glued
to another word, a name over two numbered log lines), the size in other forms (glued to a word, rounded, in words), and a term of
fewer than 4 letters and digits outside the rows the gate uses.
"""
import hashlib, html, os, re, shutil, struct, sys, tempfile, unicodedata, urllib.parse
import json, shlex   # (release A60's fourth step, the export's second check's C2-L4: libpin.py, pdb_read.py and real_tracks.py import these;
                     # imported here first, before this folder leads the path, a file here named after one cannot stand in for it)

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import libpin, pdb_read, real_tracks

ROOTS = ("verify.sh", "docs/gate-checks.md", "setup.sh", "release", "tools", "firmware", "player/tests", "player/bench", "player/gen")
SKIP_DIRS = (".git", "__pycache__")
MIN_LEN = 4                      # a term's letters and digits (a term of the rows the gate uses: any number)
SQUASH_MIN = 5                   # a term's words run together, to be found as one word
WORD = re.compile(r"[^\W_]+")
KINDS = ("title", "artist", "album", "playlist", "file")
SEPS = (",", ".", " ", "\u00a0", "\u202f", "\u2009", "\u2007", "\u2008", "'", "\u2019", "_", "\u00b7", "  ")   # a number's group
        # separators: comma, point, space, no-break, narrow no-break, thin, figure and punctuation spaces, apostrophes, underscore, middle dot
        # (the four last but the apostrophes since release A60's fourth step), two spaces
APOS = re.compile("['\u2019\u2018\u02bc`\u00b4]")   # the apostrophes a name's spelling may leave out
FEAT = ("feat", "ft", "featuring")     # a credit's word, each written as another
ESC = re.compile(r"%[0-9A-Fa-f]{2}|&(?:#[0-9]{1,7}|#[xX][0-9A-Fa-f]{1,6}|[A-Za-z][A-Za-z0-9]{1,31});?|"
                 r"\\(?:u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8}|x[0-9A-Fa-f]{2}|[0-3][0-7]{2})")
CONN = ("and", "x", "vs")             # a credit's connectors, each written as another or as '&' (no word); 'vs.' is 'vs', and so is its long
                                       # form (VS_LONG; since release A60's fourth step, the export's second check's C2-M2: before, 'and' and '&')
CONN_RX = re.compile(r"(?:and|x|v(?:ersu)?s)$")                       # a word of a name that is one of them
VS_LONG = re.compile(r"(?i)(?<![^\W_])v(?:ersu)s(?![^\W_])")          # the long form, made 'vs' in a view
# release A60's fourth step (the export's second check's C2-L1, C2-L2): a name written with something inside it or around it
JOIN = re.compile("(?<=[^\\W_])(?:['\u2019\u2018\u02bc`\u00b4]|[\u00ad\u200b\u200c\u200d\u2060\ufeff]+|[-\u00ad]\r?\n)(?=[^\\W_])")
MARK = re.compile(r"<[^<>\n]{0,200}>|\\[nrt](?=[^\W_])")
MOJI = re.compile("[\u00c2-\u00f4][\u0080-\u00bf\u0152\u0153\u0160\u0161\u0178\u017d\u017e\u0192\u02c6\u02dc\u2013\u2014"
                  "\u2018-\u201a\u201c-\u201e\u2020-\u2022\u2026\u2030\u2039\u203a\u20ac\u2122]{1,3}")


def size_regex(size):
    """the library's size as a number standing alone: its digits, or its groups of three (above five digits also the Indian
    grouping) with one of SEPS between them. Not within a longer number or word (an underscore is not part of a word here: x_N,
    a file's N_x), nor after a point or a comma, nor before a point or a comma and a digit; a grouped form not after a digit and its
    separator, nor before its separator and a digit (a longer grouped number). Since release A60's fourth step (the export's second
    check's C2-L3) also in hex after 0x (any case, leading zeros), and with an ordinal's letters (st, nd, rd, th) or a C literal's
    (u, l, ul, ll, ull, lu, llu) after it"""
    n, groupings = len(size), set()
    if n > 3:
        i = n % 3 or 3; groupings.add(tuple([size[:i]] + [size[j:j + 3] for j in range(i, n, 3)]))
    if n > 5:
        head = size[:-3]; i = len(head) % 2 or 2
        groupings.add(tuple([head[:i]] + [head[j:j + 2] for j in range(i, len(head), 2)] + [size[-3:]]))
    alts = [re.escape(size)]
    for g in sorted(groupings):
        for s in SEPS:
            e = re.escape(s); alts.append(f"(?<!\\d{e}){e.join(re.escape(x) for x in g)}(?!{e}\\d)")
    alts.append("0[xX]0*" + "".join(f"[{c}{c.upper()}]" if c.isalpha() else c for c in format(int(size), "x")) + "(?![0-9A-Fa-f])")
    return re.compile(r"(?<![^\W_])(?<![.,])(?:" + "|".join(alts) + r")(?:st|nd|rd|th|[uU][lL]{0,2}|[lL]{1,2}[uU]?)?(?![^\W_])(?![.,]\d)")

def unescaped(text):
    """text with its %-escapes, HTML entities and \\u, \\U and \\x escapes decoded (a name written in them), and since release A60's
    fourth step (the export's second check's C2-L2) C's octal escapes (\\303\\244, UTF-8's bytes), or None when it holds none or
    decoding changes nothing"""
    if not ESC.search(text): return None
    t = html.unescape(urllib.parse.unquote(text, errors="replace"))
    def uni(m):
        c = int(m.group(1) or m.group(2), 16)
        return chr(c) if c <= 0x10FFFF else m.group()
    t = re.sub(r"\\U([0-9A-Fa-f]{8})|\\u([0-9A-Fa-f]{4})", uni, t)
    t = re.sub(r"(?:\\x[0-9A-Fa-f]{2})+", lambda m: bytes.fromhex(m.group().replace("\\x", "")).decode("utf-8", "replace"), t)
    t = re.sub(r"(?:\\[0-3][0-7]{2})+", lambda m: bytes(int(x, 8) for x in re.findall("[0-7]{3}", m.group())).decode("utf-8", "replace"), t)
    return t if t != text else None

def mapped(text, rx, repl):
    """(text with each match of rx made repl, the index in text of each of its characters: a replacement's first at its match's start,
    its others at its match's last character, so that a span over it maps back over the whole match), or None when rx matches nothing"""
    if not rx.search(text): return None
    out, idx, pos = [], [], 0
    for m in rx.finditer(text):
        out.append(text[pos:m.start()]); idx.extend(range(pos, m.start()))
        if repl: out.append(repl); idx.extend([m.start()] + [m.end() - 1] * (len(repl) - 1))
        pos = m.end()
    out.append(text[pos:]); idx.extend(range(pos, len(text)))
    return "".join(out), idx

def joined(text):
    """(release A60's fourth step, the export's second check's C2-L1 and C2-M2) text with what may stand inside a word of a name left out
    between two letters or digits — an apostrophe (one added to a name that has none: "Don't" for a name "Dont"), the soft hyphen, the
    zero-width characters, and a hyphen at a line's end with its line break (a word hyphenated over a line break) — with the index in
    text of each of its characters; None when there is none"""
    return mapped(text, JOIN, "")

def spaced(text, repl=" "):
    """(the same step) text with its markup tags and a written \\n, \\r or \\t before a letter each made one space (a name with markup
    around it or between its words, a display's two lines as a C string writes them; with repl "", markup inside a word), with the index
    map; None when there is none"""
    return mapped(text, MARK, repl)

def demojibake(text):
    """(the same step, C2-L2) text with its runs of UTF-8 read as Latin-1 or cp1252 repaired ("DrÃ¤venta" for "Dräventa"), or None"""
    if not MOJI.search(text): return None
    def fix(m):
        for enc in ("cp1252", "latin-1"):
            try: return m.group().encode(enc).decode("utf-8")
            except (UnicodeEncodeError, UnicodeDecodeError): pass
        return m.group()
    t = MOJI.sub(fix, text)
    return t if t != text else None

def views(text, spellings=True):
    """the writings of text a name or the size is looked for in: as written, its escapes decoded, its markup as spaces (or as nothing),
    its double encoding repaired, its compatibility forms (fullwidth digits, ...) made plain (NFKC); with spellings, also the long form of
    'vs.' made 'vs' and each of those with its words' joiners left out (joined; the export's Names.occurrences() makes those two itself);
    every one once"""
    out = [text]
    for v in (unescaped(text), (spaced(text) or (None,))[0], (spaced(text, "") or (None,))[0], demojibake(text),
              None if text.isascii() else unicodedata.normalize("NFKC", text), VS_LONG.sub("vs", text) if spellings else None):
        if v is not None and v not in out: out.append(v)
    if spellings:
        for v in list(out):
            j = joined(v)
            if j is not None and j[0] not in out: out.append(j[0])
    return out

def split_sizes(lines, size_re):
    """[(first line, last line)]: the size's matches that span a line break (a grouped form wrapped at its space; since release A60's
    fourth step, the export's second check's C2-L3, also wrapped after its separator: "12,\\n345"), lines from 1"""
    if len(lines) < 2: return []
    out = []
    for after_sep in (False, True):
        parts, ends, pos = [], [], 0
        for k, l in enumerate(lines):
            if k: glue = "" if after_sep and lines[k - 1][-1:] in SEPS and lines[k - 1][-1:] != " " else " "; parts.append(glue); pos += len(glue)
            parts.append(l); pos += len(l); ends.append(pos)               # ends[i]: where line i+1 ends in the joined text
        joined_text = "".join(parts)
        for m in size_re.finditer(joined_text):
            a = sum(e <= m.start() for e in ends[:-1]); b = sum(e < m.end() for e in ends[:-1])
            if b > a and (a + 1, b + 1) not in out: out.append((a + 1, b + 1))
    return out

COUNTS = "6444b384731a9bc76bbed42081d7efa17504988c719ea7c428dda1c0bb878ccd"   # the export's terms by kind (--make)
ALLOW_TERMS = {   # every one checked by hand against the lines it matches (FINDINGS Addendum 82 §22)
    "3a1da39a564112a436577b2ab0fd4c1c6116b0b1b11988509bf50d824d0d7b87": "an everyday English word (a title)",
    "7fb06ddd520bb724258ff15c4702c15f8698a914d72f394785364265d8a886ac": "an everyday English word (a playlist's name)",
    "bb49c4d09c9a8274d23dba35e3275e881786d7c916a0fc8ffe379a8cd025495e": "an everyday English word (an artist's name)",
    "3f522bb734dc0cff50323b09a6e2251e44b984e13d5b6a56977696618f00065f": "the name of the software that made the export (an artist's name)",
    "1581bb2681eaa5095e00de2a0cfbb797f9b6600d4a48652ec8f1ea0bb180e232": "an everyday English word (a title)",
    "76066571b784a2036cc664550e4abf5d799331a6256586269c3a0d2b72b342f3": "an everyday English word (a title)",
    "ad9fee1d137cf815d5351cd6716b39f3d36860a06e7d8ce6f22ed0c2b3c9d439": "an everyday English word (a title)",
    "c522146e600ad2756d1a4e8ab2f3b6fbf18736f6c7bc13f5ba874c24bf18cf8d": "an everyday English word (a title)",
    "9393586e85c40914d952341c1f5cd3b6f616685777863aa373254567a6913b78": "an everyday English word (an artist's name)",
    "c46ddd2a621d97731b52d6be74186e56ec8254fe7e07bf35a171866fd3f8728d": "an everyday English word (a title)",
    "6374d9e9f4af2da2f40de3795569df562d5858dea5e2a03b337ee6634cb35e47": "an everyday English word (an artist's name)",
    "f79ebe11192cbdba61776527be85f58d7fea307a73add3c4947e347a2049fbf3": "an everyday English phrase (a title, and an album's name)",
    "bfbd5f8892d56e530c65b6e213221319834c10e6f456bd77a49da65f5ac3d5ac": "an everyday English phrase (a title)",
    "193344a99d90367f7e3435fa986026fa42c563ef1e72d2fbc14a38d5fa14378e": "an everyday English word (a title)",
    "b6523b74ff935597c1b1a24129b7bcc121dbdf9c4c030a83100f863af20faa73": "an everyday English word (a title)",
    "3d654ac02814987299f024df669840cc12459568fbd684f89f67fc453cf01212": "a year (an album's name)",
    "050d084818deea93c220d9b3bbf9ac25415ab4467d1e3cb01c956e172a004144": "an everyday English phrase (a title)",
    "e51877133ce2a3d33ba72dcb08bbc117dbba35aef9e5ec02351d5f9cc6d1a65d": "an everyday English phrase (an album's name)",
    "39a2527323a0085d59f2eeebac3193eca2bcc17f77e4e5b7cc9ff79fa8e2f811": "an everyday English word (an album's name)",
}
ALLOW_LINES = {   # file: (why, its lines' pins)
    "release/inputs/corpus.sha256": ("the real-track corpus's files by name (HANDOVER §5): the release run checks the private inputs by "
        "these names; the public export leaves them out or redacts them (maint/github/PUBLISH.md step 3)", {
        "f78259b22299550184f6702d8c5eec4c258dfecde72e96f33537d4c0f7ce7d12", "e34138984c4478a01d6a967bae5fd459b44b791135a1319e523294c04e7aae3b",
        "a72ab4b6e649243ba407e8d938e4b3dd14741a65145605d829520437f05f3e10", "f3236258b02612976cee6ccdc6ef6d851af51ff75fd5e8dbd31584e9ebb442e3",
        "16cc1578ca99b5f0fee21680ed16fd1fa3dafebec70102a763773057b3898965", "d724ae9f0e1ff68cf009c304ece334cf9596fde6bc32ff074fb41b22bbe12df6",
        "1fa5157bcc2a1831fabfd5cc3695ed508e4efd3ceb172435dc1eba68a4262a8a"}),
    "release/inputs/mdj_real.sha256": ("MDJ_REAL's files by name, the stick's paths the export's own folders and names: the release run "
        "checks them by these names; the public export leaves them out or redacts them (maint/github/PUBLISH.md step 3)", {
        "1bf0334e5375c3f85de29d472fe72c3c22f5d5d11ca4b000c58498f5c1b84dfb", "79acd163491c5c7111ff3f554ed2f364a371c7662808fd4335264488ffcca3e9",
        "774fa077c36994c447754e911916eabf6b2a3ecd219f1af70d390c1fe2d6aee8", "713f1a34459cfdbc29ddaa035cfc5136884487c466d35d097c1891233ecd92e6",
        "9907e8ec1f081c427cc23eddc3676992aaf13547b0fec13e24539cbc8d11d82a", "1380f1f8fe0d7078afc6afcf3674825ae077cc7be4ab395df330f978004b60ec",
        "7d887aaca962b56251209bbdf3633c243824f8b22bbf218d00470e455df9cca8"}),
    "player/tests/testdata/sim_gallery.txt": ("the documents' gallery's two shot names, which its images share (the gate does not run it): "
        "left to the public export with the documents (maint/github/PUBLISH.md step 3)", {
        "225d8cc656068e9df610888db5962cb75686182d4eb8df2352b97d37e455a84d", "f237d7b2f1d1a975a8398dd17a18dbaea8d932715c2523e9399c3c4244f2eaff"}),
    "firmware/imgverify/vendor/linux-2.6.31/lib/zlib_inflate/inffast.c": ("a credit line of Linux 2.6.31's zlib, vendored as it is", {
        "1d601ed4afde8404524cb7689c384c19d753d626a8e99a197ec5b4467e7a41e0"}),
}
# the files whose allowed lines the public export redacts: on the public copy their line allowances are withdrawn (public_copy())
PRIVATE_LINES = ("release/inputs/corpus.sha256", "release/inputs/mdj_real.sha256", "player/tests/testdata/sim_gallery.txt")


def fold(s):
    """s in lower case without accents (NFKD's combining marks dropped)"""
    if s.isascii(): return s.lower()
    return "".join(c for c in unicodedata.normalize("NFKD", s).casefold() if not unicodedata.combining(c))

def words(s):
    return tuple(WORD.findall(fold(s)))


class Library:
    """the export's terms: TERMS (kind -> {words: as written}), STRICT (the words of the rows the gate uses), SIZE (libpin.py's
    pinned count; ValueError when the export is not the pinned one)"""
    def __init__(self, pdb, blob=None):
        d = self.blob = open(pdb, "rb").read() if blob is None else blob
        self.size = libpin.value(pdb, "tracks", d)
        self.key = libpin._key(d)
        tables = libpin._tables(d)
        def rows(t):
            seen = set()
            for rp, _pt in pdb_read.walk_table(d, tables.get(t)):
                if rp not in seen: seen.add(rp); yield rp
        def name(rp, near, far, sub):
            o = struct.unpack_from("<H", d, rp + far)[0] if struct.unpack_from("<H", d, rp)[0] == sub else d[rp + near]
            return pdb_read.dsql_string(d, rp + o)
        u32 = lambda o: struct.unpack_from("<I", d, o)[0]
        self.terms = {k: {} for k in KINDS}; self.strict = set(); self.used = {}
        def add(kind, s, strict=False):
            s = (s or "").strip(); w = words(s)
            if not w or (len("".join(w)) < MIN_LEN and not strict): return
            self.terms[kind].setdefault(w, s)
            if strict: self.strict.add(w)
        artists, albums = {}, {}
        for rp in rows(2):
            try: n = name(rp, 9, 0x0a, 0x64)
            except (IndexError, struct.error): continue
            artists.setdefault(u32(rp + 4), n); add("artist", n)
        for rp in rows(3):
            try: n = name(rp, 0x15, 0x16, 0x84)
            except (IndexError, struct.error): continue
            albums.setdefault(u32(rp + 0x0c), n); add("album", n)
        for rp in rows(7):
            try: add("playlist", pdb_read.dsql_string(d, rp + 0x14))
            except (IndexError, struct.error): continue
        gate_rows = set(real_tracks.ROWS.values()) | {r[1] for _w, r, _p in libpin.VALUES.values() if len(r) > 1}
        for rp in rows(0):
            try: t = pdb_read.parse_track_row(d, rp)
            except Exception: continue
            if not t["id"]: continue
            strict = t["id"] in gate_rows
            files = [f for f in (t["file_path"].rsplit("/", 1)[-1], t["filename"]) if f]
            info = {"title": t["title"], "file": files[0] if files else "", "stem": files[0].rsplit(".", 1)[0] if files else ""}
            add("title", t["title"], strict)
            for f in files:
                add("file", f, strict); add("file", f.rsplit(".", 1)[0] if "." in f else f, strict)
            if strict:   # the row's artist (0x44), composer (0x0c), original artist (0x24), remixer (0x2c) and album (0x40)
                for o in (0x44, 0x0c, 0x24, 0x2c): add("artist", artists.get(u32(rp + o), ""), True)
                add("album", albums.get(u32(rp + 0x40), ""), True)
                info.update(artist=artists.get(u32(rp + 0x44), ""), album=albums.get(u32(rp + 0x40), ""))
                self.used.setdefault(t["id"], info)
        for n in libpin.VALUES:
            if n != "tracks": add("file" if n.endswith(".file") else "title", libpin.value(pdb, n, d), True)
        self.counts = " ".join(f"{k}={len(self.terms[k])}" for k in KINDS) + f" strict={len(self.strict)}"
        self.index()

    def variants(self, w, s):
        """the other spellings of the term w (written s) a text may use (release A60's third step, the export's check's M2): '&'
        written 'and' and 'and' written '&' (no word), 'feat.', 'ft.' and 'featuring' each written as another, and its apostrophes
        left out; since its fourth step (the export's second check's C2-M2) also '&' written 'x' or 'vs', and a connector inside the
        name (CONN_RX: 'and', 'x', 'vs' or 'vs.' and its long form) written as another of CONN or as '&' (a text's long form: views(); an
        added apostrophe: joined()); each as its words, of MIN_LEN letters and digits at least (a term of the rows the gate uses: any
        number)"""
        forms = {w}
        for t in (s.replace("&", " and "), APOS.sub("", s), APOS.sub("", s).replace("&", " and ")):
            forms.add(words(t))
        if "&" in s:
            for c in CONN[1:]:
                for t in (s, APOS.sub("", s)): forms.add(words(t.replace("&", f" {c} ")))
        for _round in range(2):
            more = set()
            for f in forms:
                if "and" in f: more.add(tuple(x for x in f if x != "and"))
                for i, x in enumerate(f):
                    if x in FEAT: more |= {f[:i] + (y,) + f[i + 1:] for y in FEAT if y != x}
                    if CONN_RX.match(x) and 0 < i < len(f) - 1: more |= {f[:i] + (y,) + f[i + 1:] for y in CONN if y != x} | {f[:i] + f[i + 1:]}
            forms |= more
        return {f for f in forms if f and f != w and (len("".join(f)) >= MIN_LEN or w in self.strict)}

    def index(self):
        """the terms' index: all (every term), size_re, first (a term's first word -> [(the words a text holds, the term)], its
        spellings included) and squashed (the words run together -> [terms])"""
        self.all = set().union(*self.terms.values())
        self.size_re = size_regex(self.size)
        self.first, self.squashed = {}, {}
        written = {}
        for k in KINDS:
            for w, s in self.terms[k].items(): written.setdefault(w, s)
        for w in sorted(self.all):
            for f in [w] + sorted(self.variants(w, written[w])):
                self.first.setdefault(f[0], []).append((f, w))
                s = "".join(f)
                if len(s) >= SQUASH_MIN and w not in self.squashed.get(s, ()): self.squashed.setdefault(s, []).append(w)

    def pin(self, name, val):      # libpin.pin's construction, its key made once
        return hashlib.sha256(self.key + name.encode() + b"\0" + val.encode("utf-8")).hexdigest()
    def term_pin(self, w): return self.pin("libscan.term", " ".join(w))
    def line_pin(self, rel, line): return self.pin("libscan.line", rel + "\0" + line)
    def counts_pin(self): return self.pin("libscan.counts", self.counts)

    def find(self, text):
        """the terms (their words) in text, as written and with its escapes decoded (unescaped()); since release A60's fourth step in
        every one of its views() (markup as spaces, double encoding repaired, NFKC, a word's joiners left out)"""
        out = set()
        for t in views(text):
            ws = WORD.findall(fold(t))
            for i, x in enumerate(ws):
                for f, w in self.first.get(x, ()):
                    if tuple(ws[i:i + len(f)]) == f: out.add(w)
                out.update(self.squashed.get(x, ()))
        return out

    def sized(self, text):
        """whether text holds the size (as written or in any of its views(): its escapes decoded, NFKC's plain digits, ...)"""
        return any(self.size_re.search(t) is not None for t in views(text))

    def split(self, lines):
        """[(first line, last line, term)]: the terms whose words span a line break (a hard-wrapped name), lines from 1; and the
        size's that do, with None as the term. Since release A60's fourth step (the export's second check's C2-L1) also in the lines'
        view with their markup as spaces and a word's joiners left out, where a word hyphenated at a line's end is one word with the
        next line's first"""
        out = []
        for view in (None, " ", ""):                         # as written; markup as a space, as nothing
            ws, hy = [], False                                # (word, its first line, its last line); the line before ends hyphenated
            for n, l in enumerate(lines, 1):
                if view is not None:
                    v = spaced(l, view); l = v[0] if v else l; j = joined(l); l = j[0] if j else l
                x = WORD.findall(fold(l))
                if view is not None and x and ws and hy and re.match(r"[^\W_]", l): w0, a0, _b0 = ws.pop(); ws.append((w0 + x[0], a0, n)); x = x[1:]
                ws += [(y, n, n) for y in x]
                hy = view is not None and re.search(r"[^\W_][-\u00ad]\r?$", l) is not None
            words_ = [y for y, _a, _b in ws]
            for i, x in enumerate(words_):
                for f, w in self.first.get(x, ()):
                    j = i + len(f) - 1
                    if j < len(ws) and ws[j][2] != ws[i][1] and tuple(words_[i:j + 1]) == f and (ws[i][1], ws[j][2], w) not in out:
                        out.append((ws[i][1], ws[j][2], w))
        return out + [(a, b, None) for a, b in split_sizes(lines, self.size_re)]


def shadowing(folder):
    """(release A60's fourth step, the export's second check's C2-L4) the entries of folder named after a module of Python's standard library
    (html.py, a json/ folder, ...): beside the readers, one would stand in for a module they import; main() refuses to run while this script's
    own folder holds one"""
    names = set(getattr(sys, "stdlib_module_names", ()))
    return sorted(e for e in os.listdir(folder) if e.split(".")[0] in names
                  and (os.path.isdir(os.path.join(folder, e)) or e.endswith((".py", ".pyc", ".pyo", ".so", ".pyd"))))

def public_copy(tree):
    """whether tree is the public copy, by release/check_pins.py's marks: none of the maintainer's four, and a THIRD-PARTY.md at its top"""
    there = lambda p: os.path.lexists(os.path.join(tree, p))
    return (not any(there(p) for p in ("STATUS.md", "HANDOVER.md", "docs/DECISIONS.md", "maint"))
            and os.path.isfile(os.path.join(tree, "THIRD-PARTY.md")))

def line_allowances(tree, allow_lines):
    """the line allowances that hold in tree: all of them in the full tree; on the public copy those of PRIVATE_LINES withdrawn"""
    if not public_copy(tree): return allow_lines
    return {rel: v for rel, v in allow_lines.items() if rel not in PRIVATE_LINES}

def gate_files(tree):
    out = []
    for root in ROOTS:
        p = os.path.join(tree, root)
        if os.path.isfile(p): out.append(p); continue
        if not os.path.isdir(p): raise ValueError(f"{root} is not in {tree}: a folder or file of the gate's that the scan covers")
        for dp, dn, fn in os.walk(p):
            dn[:] = sorted(x for x in dn if x not in SKIP_DIRS)
            out += [os.path.join(dp, f) for f in sorted(fn)]
    return out

def decodings(raw):
    yield raw.decode("utf-8", "replace"); yield raw.decode("latin-1")
    for enc in ("utf-16-le", "utf-16-be"):
        for o in (0, 1): yield raw[o:].decode(enc, "replace")

def named_at(lib, rel, allow_terms):
    """where a file's path names the library (Fable's second opinion on A59, F3): None when no name in rel (a folder's
    or the file's) holds a term that is not allowed, nor (since release A60's third step) the size; else the folder above the first
    name that does ("." for the tree's own top), which is shown in the path's place, so that the report never names a term. Since its
    fourth step (the export's second check's C2-L5) a term over two or more of the path's names is shown at the folder above the first
    of them: before, at the folder above its last, which held its first words"""
    parts = rel.split("/")
    for i in range(1, len(parts) + 1):
        terms = {w for w in lib.find("/".join(parts[:i])) if w in lib.strict or lib.term_pin(w) not in allow_terms}
        if lib.sized(parts[i - 1]) or terms:
            held = {x for w in terms for x in w} | {"".join(w) for w in terms}   # the names that hold a word of such a term from the first
            k = next((k for k in range(1, i) if held & {x for v in views(parts[k - 1]) for x in WORD.findall(fold(v))}), i)
            return "/".join(parts[:k - 1]) or "."
    return None

def scan(tree, lib, allow_terms, allow_lines):
    """{hits: ["path:line", "folder/: (a file or folder name)", ...], unused: [what, ...], clash: n, files: n}"""
    hits, used_t, used_l = [], set(), set()
    clash = sum(lib.term_pin(w) in allow_terms for w in lib.strict)
    def allowed(found):
        ok = True
        for w in found:
            p = lib.term_pin(w)
            if w in lib.strict or p not in allow_terms: ok = False
            else: used_t.add(p)
        return ok
    files = gate_files(tree)
    for path in files:
        rel = os.path.relpath(path, tree).replace(os.sep, "/")
        at = named_at(lib, rel, allow_terms)       # the path itself, as a line: its folders' names and its own
        if at is not None: hits.append(f"{at}/: (a file or folder name)"); continue
        allowed(lib.find(rel))                     # (only allowed terms are left in it: each counts as used)
        with open(path, "rb") as f: raw = f.read()
        try: text = raw.decode("utf-8")
        except UnicodeDecodeError: text = None
        if text is None:
            found = set()
            for t in decodings(raw): found |= lib.find(t)
            if not allowed(found): hits.append(f"{rel}: (not text)")
            continue
        mine = allow_lines.get(rel, ("", ()))[1]
        lines = text.split("\n")
        for ln, line in enumerate(lines, 1):
            found = lib.find(line); sized = lib.sized(line)
            if not found and not sized: continue
            p = lib.line_pin(rel, line)
            if p in mine: used_l.add((rel, p)); continue
            if not allowed(found) or sized: hits.append(f"{rel}:{ln}")
        for a, b, w in lib.split(lines):           # a name, or the size, over a line break: its first and last line
            if (w is None or not allowed({w})) and f"{rel}:{a}-{b}" not in hits: hits.append(f"{rel}:{a}-{b}")
    unused = [f"the term allowance {i} ({allow_terms[p]})" for i, p in enumerate(allow_terms, 1) if p not in used_t]
    unused += [f"an allowed line of {rel}" for rel, (_why, ps) in allow_lines.items() for p in sorted(ps) if (rel, p) not in used_l]
    return {"hits": hits, "unused": unused, "clash": clash, "files": len(files)}

def report(res, allow_terms, allow_lines, withdrawn=None):
    """the scan's lines, the last its result; withdrawn: on the public copy, the number of line allowances withdrawn there"""
    out = [f"  {h}" for h in res["hits"]]
    out += [f"  an allowance that matches nothing: {u}" for u in res["unused"]]
    if res["clash"]: out.append(f"  {res['clash']} term allowance(s) of a row the gate uses (allow its lines instead)")
    nl = sum(len(ps) for _why, ps in allow_lines.values())
    if res["hits"] or res["unused"] or res["clash"]:
        out.append(f"LIBSCAN FAILED ({len(res['hits'])} hit(s) of the library's names or size; {len(res['unused'])} allowance(s) "
                   f"unused; {res['clash']} of a row the gate uses)")
    elif withdrawn is None:
        out.append(f"LIBSCAN CLEAN ({len(allow_terms)} term and {nl} line allowances, each used; {res['files']} files)")
    else:
        out.append(f"LIBSCAN CLEAN (the public copy: {len(allow_terms)} term and {nl} line allowances, each used; {withdrawn} line "
                   f"allowances withdrawn, of the files the export redacts; {res['files']} files)")
    return out


def run(pdb, tree):
    try: lib = Library(pdb)
    except (OSError, ValueError, struct.error) as e:
        print(f"  libscan.py: {type(e).__name__}"); print("LIBSCAN FAILED (the export is not the pinned one: nothing to scan with)")
        return 1
    if lib.counts_pin() != COUNTS:
        print("  the export's terms by kind are not COUNTS' (tests/pdb_read.py or this reader changed? --make gives the pin)")
        print("LIBSCAN FAILED (the terms are not the pinned ones)"); return 1
    allow_lines = line_allowances(tree, ALLOW_LINES)   # every one, but on the public copy
    gone = sum(len(ps) for rel, (_why, ps) in ALLOW_LINES.items() if rel not in allow_lines)
    try: res = scan(tree, lib, ALLOW_TERMS, allow_lines)
    except (OSError, ValueError) as e: print(f"  libscan.py: {type(e).__name__}"); print("LIBSCAN FAILED (the tree is not the gate's)"); return 1
    out = report(res, ALLOW_TERMS, allow_lines, gone if allow_lines is not ALLOW_LINES else None)
    print("\n".join(out))
    return 0 if out[-1].startswith("LIBSCAN CLEAN") else 1

def make(pdb, tree):
    lib = Library(pdb)
    print(f"COUNTS = \"{lib.counts_pin()}\"")
    mark = lambda w: ((" (a row the gate uses: allow its line instead)" if w in lib.strict else "") +
                      (" (allowed)" if lib.term_pin(w) in ALLOW_TERMS else ""))
    for path in gate_files(tree):
        rel = os.path.relpath(path, tree).replace(os.sep, "/")
        at = named_at(lib, rel, ALLOW_TERMS); found = lib.find(rel)
        if found or at is not None:                # the path's own names: shown by the folder above the first named one
            print(f"{at if at is not None else os.path.dirname(rel) or '.'}/: a file or folder name in it"
                  + ("" if at is not None else " (allowed)"))
            if any(lib.sized(x) for x in rel.split("/")): print("    the library's size")
            for w in sorted(found): print(f"    term {lib.term_pin(w)}{mark(w)}")
            if at is not None: continue
        with open(path, "rb") as f: raw = f.read()
        try: lines = raw.decode("utf-8").split("\n")
        except UnicodeDecodeError:
            found = set()
            for t in decodings(raw): found |= lib.find(t)
            if found: print(f"{rel}: (not text)")
            for w in sorted(found): print(f"    term {lib.term_pin(w)}{mark(w)}")
            continue
        mine = line_allowances(tree, ALLOW_LINES).get(rel, ("", ()))[1]
        for ln, line in enumerate(lines, 1):
            found = lib.find(line); sized = lib.sized(line)
            if not found and not sized: continue
            lp = lib.line_pin(rel, line)
            print(f"{rel}:{ln}: line {lp}{' (allowed)' if lp in mine else ''}")
            if sized: print("    the library's size")
            for w in sorted(found): print(f"    term {lib.term_pin(w)}{mark(w)}")
        for a, b, w in lib.split(lines):
            print(f"{rel}:{a}-{b}: over a line break (rewrap the text)")
            print("    the library's size" if w is None else f"    term {lib.term_pin(w)}{mark(w)}")
    return 0


def selftest(pdb):
    blob = open(pdb, "rb").read(); lib = Library(pdb, blob)
    good, bad, outs = 0, 0, []
    def check(cond, what):
        nonlocal good, bad
        print(f"  {'ok  ' if cond else 'FAIL'}  {what}"); good += bool(cond); bad += not cond
    # the terms planted, chosen from the export by rule (none is written in the tree)
    A, B, C = (lib.used[real_tracks.ROWS[k]] for k in "ABC")
    album = next(r["album"] for r in (A, B, C) if len(r["album"].strip()) >= MIN_LEN)
    solo = lambda w: lib.find(" ".join(w)) == {w}          # a term that holds no other term
    pick = lambda kind: max((s for w, s in lib.terms[kind].items() if w not in lib.strict and solo(w)), key=lambda s: (len(s), s))
    playlist, artist, other_album = pick("playlist"), pick("artist"), pick("album")
    prefix = libpin.value(pdb, "580.prefix", blob)
    texts = [x for k in KINDS for x in lib.terms[k].values()]
    bare = lambda x: "".join(c for c in unicodedata.normalize("NFKD", x) if not unicodedata.combining(c))
    accented = max((x for x in texts if not x.isascii() and bare(x) != x and bare(x).isascii()), key=lambda x: (len(x), x))
    plain = bare(accented)
    wide = max((x for x in texts if any(ord(c) > 0xff and c.isalnum() for c in x)), key=lambda x: (len(x), x))
    squash = "".join(words(B["title"])); caps = "_".join(x.upper() for x in words(A["title"]))
    T = lambda s: ("#\n\n" + s + "\n").encode("utf-8")     # the plant on line 3; lines 1 and 2 hold no word
    path_file = f"player/tests/testdata/{A['file']}"                         # paths whose names name the library (F3): a file's
    path_folder = f"release/{B['artist'].replace('/', ' ')}/x.txt"              # name, and a folder's
    plants = [   # (path, bytes, what): one in each of the gate's folders
        ("verify.sh", T(f"chk \"x\" \"grep -q \\\"LOAD 134 -> '{A['title']}' / '{A['artist']}'\\\" out\""),
         "track A's title and artist in a leg's pattern, as the second step's verify.sh held them (verify.sh)"),
        ("setup.sh", T(f"echo '{lib.size} tracks'"), "the library's size, a number on its own (setup.sh)"),
        ("release/x.sh", T(f"# {B['artist']}"), "track B's artist in a comment (release/)"),
        ("tools/x.py", T(f"f = {C['file']!r}"), "track C's file name with its extension (tools/)"),
        ("firmware/x.py", T(f"stem = '{A['stem']}'"), "track A's file name without its extension (firmware/)"),
        ("player/tests/testdata/sim_x.txt", T(f"10 SHOT shot_{squash}.ppm"),
         "track B's title run together into one word, in a file name (player/tests/testdata/)"),
        ("player/bench/x.c", T(f"/* {album} */"), "the album of the first of tracks A, B and C that has one (player/bench/)"),
        ("player/gen/x.py", T(f"T = '{caps}'"), "track A's title in capitals, underscores between its words (player/gen/)"),
        ("tools/gatevm/x.sh", T(f"# {playlist}"), "a playlist's name (tools/gatevm/, the gate VM's lock tools)"),
        ("player/tests/x.py", T(f"want = '{prefix}'"),
         "the first 14 characters of row 580's title, as the button checker held them (player/tests/)"),
        ("release/inputs/x.txt", T(f"0  {artist}/x.mp3"), "an artist of a row the gate does not use (release/inputs/)"),
        ("firmware/imgverify/vendor/x.c", T(f" * {other_album}"),
         "an album of a row the gate does not use, in vendored code (firmware/imgverify/vendor/)"),
        (path_file, T(f"# {B['title']}"), "track A's file name, with its extension, as a file's name, the file holding track B's "
         "title too (Fable's second opinion on A59, F3): reported once, at the folder above it (player/tests/testdata/), "
         "never by its path, and its lines not read (they would be named by its path)"),
        (path_folder, T("1"), "track B's artist as a folder's name, the file in it and its lines naming nothing (F3): reported at "
         "the folder above it (release/), never by its path"),
        ("player/tests/testdata/x.bin", b"\xff\xfe\x00" + B["title"].encode("utf-8") + b"\x00\xff",
         "track B's title in a file that is not text (UTF-8 among other bytes)"),
        ("player/tests/testdata/x.DAT", b"PMAI\x00\x00\x01" + C["file"].encode("utf-16-be") + b"\x00\x00\xff",
         "track C's file name in UTF-16 from an odd byte, as a rekordbox analysis file holds its path (a file that is not text)"),
        ("player/tests/y.py", T(f"# {plain}"), "the longest term with an accented letter, written without its accents (player/tests/)"),
        ("player/tests/testdata/y.DAT", b"PMAI\x00\x00\x01" + wide.encode("utf-16-be") + b"\x00\x00\xff",
         "the longest term with a letter beyond Latin-1, in UTF-16 from an odd byte (a file that is not text: no other reading "
         "holds that letter)"),
    ]
    # since release A60's third step (the public export's check, its H1 and M2): a name over a line break, the size next to an
    # underscore and in a path, a name's other spellings and its escapes; each chosen so that only the new rule can find it
    def own(text, w):                                       # the term's own words in a row, or run together, in text
        ws = WORD.findall(fold(text)); j = "".join(w)
        return any(tuple(ws[i:i + len(w)]) == w for i in range(len(ws))) or (len(j) >= SQUASH_MIN and j in ws)
    def wrapped(w):                                         # its first word alone, the rest on the next line, neither a term
        return len(w) >= 2 and not lib.find(w[0]) and not lib.find(" ".join(w[1:])) and solo(w)
    gate_split = max((w for w in lib.strict if wrapped(w)), key=lambda w: (len(" ".join(w)), w))
    other_split = max((w for w in lib.all if w not in lib.strict and lib.term_pin(w) not in ALLOW_TERMS and wrapped(w)),
                      key=lambda w: (len(" ".join(w)), w))
    def spelt(make):                                        # the longest term (written s) whose other spelling make(s, w) holds it
        best = None                                         # alone, and not its own words
        for k in KINDS:
            for w, s in lib.terms[k].items():
                t = make(s, w)
                if t and not own(t, w) and lib.find(t) == {w} and (best is None or (len(t), t) > (len(best), best)): best = t
        return best
    amp_as_and = spelt(lambda s, w: s.replace("&", " and ") if "&" in s else None)
    and_as_amp = spelt(lambda s, w: " ".join("&" if x == "and" else x for x in w) if "and" in w[1:-1] else None)
    feat_as_ft = spelt(lambda s, w: " ".join({"feat": "ft.", "ft": "feat.", "featuring": "ft."}.get(x, x) for x in w)
                       if any(x in FEAT for x in w) else None)
    no_apos = spelt(lambda s, w: APOS.sub("", s) if APOS.search(s) else None)
    amp_as_and, and_as_amp, feat_as_ft, no_apos = (x or "zz qx" for x in (amp_as_and, and_as_amp, feat_as_ft, no_apos))  # (none: FAIL)
    a_album = A["album"] if len(A["album"].strip()) >= MIN_LEN else A["title"]
    pct = "".join(f"%{b:02X}" for b in B["title"].encode("utf-8"))
    ent = "".join(f"&#x{ord(c):x};" for c in C["title"])
    uni = "".join(f"\\u{ord(c):04x}" if ord(c) <= 0xffff else f"\\U{ord(c):08x}" for c in a_album)
    T2 = lambda a, b: ("#\n\n" + a + "\n" + b + "\n").encode("utf-8")      # a plant over lines 3 and 4
    path_size = f"player/bench/x_{lib.size}.txt"
    plants += [
        ("release/split.txt", T2(f"the track {gate_split[0]}", " ".join(gate_split[1:]) + " again"),
         "a name of the rows the gate uses split over a line break (its first word at the end of line 3, the rest on line 4, "
         "neither a term alone): reported at its first and last line (release/)"),
        ("tools/split.py", T2(f"# from {other_split[0]}", "# " + " ".join(other_split[1:])),
         "a name of a row the gate does not use split over a line break, in comments (tools/)"),
        ("tools/y.py", T(f"n_{lib.size} = 1"), "the library's size next to an underscore, in an identifier (tools/)"),
        (path_size, T("1"), "the library's size in a file's name (player/bench/x_N.txt): reported at the folder above it "
         "(player/bench/), never by its path"),
        ("firmware/amp.txt", T(amp_as_and), "the longest name with an '&', written with 'and' (firmware/)"),
        ("player/gen/amp.txt", T(and_as_amp), "the longest name with the word 'and' inside, written with '&' (player/gen/)"),
        ("player/tests/feat.txt", T(feat_as_ft), "the longest name with 'feat.', 'ft.' or 'featuring', written with another of "
         "them (player/tests/)"),
        ("release/apos.txt", T(no_apos), "the longest name with an apostrophe, written without it (release/)"),
        ("tools/url.txt", T(f"GET /t/{pct}.mp3"), "track B's title with every byte %-escaped, as in a URL (tools/)"),
        ("player/tests/testdata/ent.html", T(f"<td>{ent}</td>"), "track C's title with every letter an HTML entity "
         "(player/tests/testdata/)"),
        ("player/bench/esc.py", T(f"s = '{uni}'"), "the album of track A (its title when it has none) with every letter a \\u "
         "escape (player/bench/)"),
    ]
    # since release A60's fourth step (the export's second check's C2-M2, C2-L1-L3): '&' written 'x', a soft hyphen inside a word, a
    # word hyphenated over a line break, markup inside a word, C's octal escapes, double encoding, the size in hex; each only its new rule finds
    amp_as_x = spelt(lambda s, w: s.replace("&", " x ") if "&" in s else None) or "zz qx"
    def cut(s):                                             # where to cut s inside its longest word (both parts non-empty), or None
        m = max(WORD.finditer(s), key=lambda m: (len(m.group()), -m.start()), default=None)
        return m.start() + len(m.group()) // 2 if m is not None and len(m.group()) >= 2 else None
    def inside(s, ins):                                     # s with ins inside its longest word
        k = cut(s); return "zz qx" if k is None else s[:k] + ins + s[k:]
    soft, tagged = inside(A["title"], "\u00ad"), inside(B["artist"], "<b></b>")
    kb = cut(B["title"]) or 0; hy3, hy4 = f"the track {B['title'][:kb]}-", f"{B['title'][kb:]} came"
    octal = "".join(f"\\{b:03o}" for b in C["title"].encode("utf-8"))
    try: moji = accented.encode("utf-8").decode("cp1252")
    except UnicodeDecodeError: moji = accented.encode("utf-8").decode("latin-1")
    plants += [
        ("player/gen/ampx.txt", T(amp_as_x), "the longest name with an '&', written with 'x' (player/gen/)"),
        ("release/shy.txt", T(f"the track {soft}"), "track A's title with a soft hyphen inside its longest word, invisible when shown "
         "(release/)"),
        ("tools/hyph.txt", T2(hy3, hy4), "track B's title hyphenated over a line break inside its longest word: reported at its "
         "two lines (tools/)"),
        ("firmware/tag.html", T(f"<td>{tagged}</td>"), "track B's artist with an empty markup pair inside its longest word "
         "(firmware/)"),
        ("player/tests/oct.c", T(f'const char*t="{octal}";'), "track C's title with every byte a C octal escape, in a C string "
         "(player/tests/)"),
        ("tools/moji.txt", T(f"title {moji}"), "the longest term with an accented letter, double-encoded (its UTF-8 read as cp1252) "
         "(tools/)"),
        ("player/bench/hex.c", T(f"#define N 0x{int(lib.size):x}"), "the library's size in hex (player/bench/)"),
    ]
    planted = [A["title"], A["artist"], B["artist"], C["file"], A["stem"], squash, album, caps, playlist, prefix, artist,
               other_album, B["title"], accented, plain, wide, A["file"], " ".join(gate_split), " ".join(other_split), amp_as_and,
               and_as_amp, feat_as_ft, no_apos, C["title"], a_album, amp_as_x]
    by_name = {path_file: "player/tests/testdata/: (a file or folder name)", path_folder: "release/: (a file or folder name)",
               path_size: "player/bench/: (a file or folder name)", "release/split.txt": "release/split.txt:3-4",
               "tools/split.py": "tools/split.py:3-4", "tools/hyph.txt": "tools/hyph.txt:3-4"}
    where = lambda p, d: by_name.get(p) or (f"{p}: (not text)" if b"\xff" in d else f"{p}:3")
    def put(t, rel, data):
        p = os.path.join(t, rel); os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f: f.write(data)
    def go(files, allow_terms={}, allow_lines={}, roots=ROOTS):
        t = tempfile.mkdtemp(prefix="libscan_")
        try:
            for r in roots: put(t, r if r.endswith(".sh") else r + "/filler.txt", b"#\n\n1\n")
            for rel, data in files: put(t, rel, data)
            lines_here = line_allowances(t, allow_lines)         # run()'s choice: all of them, but on the public copy
            res = scan(t, lib, allow_terms, lines_here)
            gone = sum(len(ps) for rel, (_why, ps) in allow_lines.items() if rel not in lines_here)
            outs.extend(report(res, allow_terms, lines_here, None if lines_here is allow_lines else gone))
        except ValueError as e: res = {"error": str(e)}
        finally: shutil.rmtree(t)
        return res
    # the plants, all in one tree: each reported at its file and line
    res = go([(p, d) for p, d, _w in plants])
    for p, d, what in plants: check(res["hits"].count(where(p, d)) == 1, f"plant: {what}")
    only = sorted(res["hits"]) == sorted(where(p, d) for p, d, _w in plants) and not res["unused"]
    # the rules
    res = go([])
    check(only and res["hits"] == [] and not res["unused"] and res["files"] == len(ROOTS),
          "the plants' tree reported its plants and nothing else; a tree of the gate's folders holding no term and no number "
          "reports nothing, every file read")
    every = b"".join(d for _p, d, _w in plants if b"\xff" not in d)
    res = go([(f"{r}/x.md", every) for r in ("docs", "player/src", "player/boot", "maint/github", "re")] +
             [("README.md", every), ("HANDOVER.md", every), ("player/src/x.bin", plants[-2][1])])
    check(res["hits"] == [], "the scope: every plant in files outside the gate's (docs/, player/src/, player/boot/, maint/github/, re/, "
          "README.md, HANDOVER.md) is not reported (the documents are the public export's to redact: PUBLISH.md step 3)")
    n = lib.size
    res = go([("verify.sh", T(f"x = 1{n} {n}0 {n}.5 0x{n} v{n} {n}b 1,{n} 2.{n}"))])
    check(res["hits"] == [], "the size's digits within a longer number or a word, or after a decimal point or a comma, are not the size")
    w_p = words(playlist)
    res = go([("tools/x.py", T(f"# {playlist}")), ("verify.sh", T(f"# {playlist.upper()}"))], {lib.term_pin(w_p): "a test"})
    check(w_p not in lib.strict and res["hits"] == [] and not res["unused"],
          "a term allowed by its pin (the playlist's name) passes in two files, in capitals too, and counts as used")
    res = go([("tools/x.py", T(f"# {A['title']}"))], {lib.term_pin(words(A["title"])): "a test"})
    check(res["clash"] == 1 and res["hits"] == ["tools/x.py:3"],
          "a term allowance of a row the gate uses (track A's title) fails the scan and allows nothing")
    line = f"0  stick/{A['file']}"; rel = "release/inputs/x.sha256"
    allow = {rel: ("a test", {lib.line_pin(rel, line)})}
    res = go([(rel, T(line))], {}, allow)
    check(res["hits"] == [] and not res["unused"],
          "a line allowed by its pin (track A's file, as a manifest names it) passes in its own file, and counts as used")
    res = go([(rel, T(line)), ("release/inputs/y.sha256", T(line))], {}, allow)
    check(res["hits"] == ["release/inputs/y.sha256:3"], "the same line in another file is reported (its file is part of its pin)")
    res = go([(rel, T(line + " "))], {}, allow)
    check(res["hits"] == [f"{rel}:3"] and len(res["unused"]) == 1,
          "the allowed line with one character more is reported, and its allowance is unused")
    res = go([], {lib.term_pin(w_p): "a test"}, allow)
    check(res["hits"] == [] and len(res["unused"]) == 2, "an allowance that matches nothing fails the scan (a term's and a line's)")
    # the rules of release A60's third step: the size's forms (on made-up sizes), a name over a line break
    rx, rx6 = size_regex("12345"), size_regex("123456")
    yes = ["12345", "12,345", "12.345", "12 345", "12\u00a0345", "12\u202f345", "12\u2009345", "12'345", "12\u2019345", "12_345",
           "x_12345", "12345_x", "notes_12345.md", "(12,345)", "12,345."]
    no = ["112345", "123456", "12345.6", "1.12345", "0x12345", "v12345", "12345b", "112,345", "12,345,678", "12 345 678", "12.345.6",
          "1,12,345", "12,3456", "12;345"]
    check(all(rx.search(y) for y in yes) and not any(rx.search(x) for x in no) and rx6.search("1,23,456") is not None
          and rx6.search("123 456") is not None and rx6.search("11,23,456") is None
          and split_sizes(["a 12", "345 b"], rx) == [(1, 2)] and split_sizes(["a 12,345", "b"], rx) == [],
          "the size's rule on a made-up size of five digits (and of six): its groups of three with a comma, a point, a space, a no-break, "
          "narrow or thin space, an apostrophe or an underscore between them (six digits: the Indian grouping too), next to an "
          "underscore, in a file's name and over a line break are the size; within a longer number or grouped number, after a decimal "
          "point, in hex or in a word they are not")
    res = go([("tools/x.py", T2(f"# from {other_split[0]}", "# zzqx " + " ".join(other_split[1:])))])
    res2 = go([("tools/x.py", T2(f"# from {other_split[0]}", "# " + " ".join(other_split[1:])))], {lib.term_pin(other_split): "a test"})
    check(res["hits"] == [] and res2["hits"] == [] and not res2["unused"],
          "a name's words on two lines with another word between them are not a hit; a name allowed by its pin passes split over a "
          "line break too, and counts as used")
    # the rules of release A60's fourth step (the export's second check's C2-M2, C2-L1-L5) on a made-up library (none of the owner's names)
    class Synth(Library):
        def __init__(self, names, size):
            self.blob, self.size, self.key, self.used, self.strict = b"", size, b"made up" * 5, {}, set()
            self.terms = {k: {} for k in KINDS}
            for kind, items in names.items():
                for x in items: self.terms[kind].setdefault(words(x), x)
            self.counts = "made up"; self.index()
    mu = Synth({"title": ["Gorvanel Trisspar Oddmere", "Skarnholt", "Fennimars Ottow Quell", "Pelloquin Dr\u00e4venta"],
                "artist": ["Ysmeral & Corvath Ambrell", "Lissom vs. Tavish", "Wrenfold x Kesmarch Velby", "Hollowmere and Quinmark Ashby"]}, "12345")
    t1, t2, t3, t4 = (words(x) for x in ("Gorvanel Trisspar Oddmere", "Skarnholt", "Fennimars Ottow Quell", "Pelloquin Dr\u00e4venta"))
    a1, a2, a3, a4 = (words(x) for x in ("Ysmeral & Corvath Ambrell", "Lissom vs. Tavish", "Wrenfold x Kesmarch Velby", "Hollowmere and Quinmark Ashby"))
    vs_long = "v" "ersu" "s"                                # (the long form of 'vs.', as VS_LONG spells it)
    found = lambda pairs: all(w in mu.find(x) for x, w in pairs)
    check(found([("Ysmeral x Corvath Ambrell", a1), ("Ysmeral vs Corvath Ambrell", a1), ("Lissom & Tavish", a2), ("Lissom x Tavish", a2),
                 ("Lissom and Tavish", a2), (f"Lissom {vs_long} Tavish", a2), (f"LISSOM {vs_long.upper()} TAVISH", a2),
                 ("Wrenfold & Kesmarch Velby", a3), ("Wrenfold vs. Kesmarch Velby", a3), ("Hollowmere x Quinmark Ashby", a4), ("Fennimar's Ottow Quell", t3)])
          and not any(mu.find(x) for x in ("Ysmeral Corvath", "Lissom the Tavish", "the x and vs words", "Fennimar Ottow", "Ottow Quell's")),
          "a credit's connectors on made-up names: '&' written 'x' or 'vs', 'vs.' written '&', 'x', 'and' or in its long form (any case), 'x' "
          "written '&' or 'vs.', an inner 'and' written 'x', and an apostrophe added to a name that has none: each found as the name; a word "
          "left out, another word between, the connectors alone and a name cut short not")
    moji4 = "Pelloquin Dr\u00e4venta".encode("utf-8").decode("cp1252")
    sp_ok = lambda lines, want: sorted({(a, b) for a, b, _w in mu.split(lines)}) == want
    check(found([("Skarn\u00adholt", t2), ("Skarn\u200bholt", t2), ("<b>Gorvanel Trisspar</b> <i>Oddmere</i>", t1),
                 ("Gorvanel Trisspar<br>Oddmere", t1), ("Skarn<i>holt</i>", t2), ('"Gorvanel Trisspar\\nOddmere"', t1),
                 ('"Pelloquin Dr\\303\\244venta"', t4), (f"title {moji4}", t4)])
          and not mu.find("Skarn holt") and not mu.find("Skarn-holt")
          and sp_ok(["the title Gorvanel Tris-", "spar Oddmere came"], [(1, 2)]) and sp_ok(["the track Skarn-", "holt came"], [(1, 2)])
          and sp_ok(["<b>Gorvanel Trisspar</b>", "<b>Oddmere</b>"], [(1, 2)]) and sp_ok(["the end -", "holt x"], []),
          "a name written with something inside it or around it, on made-up names: a soft hyphen or a zero-width space inside a word, "
          "markup around or between its words or inside a word, a written \\n between two words (a C string's), C's octal escapes of "
          "UTF-8, its UTF-8 read as cp1252: each found; a word hyphenated over a line break (a one-word and a three-word name) and a name "
          "split inside markup over two lines: at their two lines; a space or a hyphen inside a one-word name, a hyphen at a line's end "
          "before a word that is not the rest: not")
    rx = size_regex("12345"); mz = Synth({}, "12345")
    yes4 = ["0x3039", "0X3039", "0x0003039", "12345th", "12345u", "12345UL", "12345ull", "12\u2007345", "12\u2008345", "12\u00b7345", "12  345"]
    no4 = ["0x30391", "0x3039a", "12345b", "12345ms", "12345.5", "0x12345", "123,45", "12 3 45"]
    check(all(rx.search(y) for y in yes4) and not any(rx.search(x) for x in no4) and mz.sized("\uff11\uff12\uff13\uff14\uff15")
          and split_sizes(["a 12,", "345 b"], rx) == [(1, 2)] and split_sizes(["a 12.", "345 b"], rx) == [(1, 2)],
          "the size's rule on a made-up size (12345, 0x3039): also in hex after 0x (any case, leading zeros), with an ordinal's or a C "
          "literal's letters after it, its groups with a figure or punctuation space, a middle dot or two spaces between them, in fullwidth "
          "digits (NFKC), wrapped after its separator: the size; a longer hex number, a word or a decimal after it, the decimal digits after "
          "0x, other groupings: not")
    t = tempfile.mkdtemp(prefix="libscan_")
    try:
        for r in ROOTS: put(t, r if r.endswith(".sh") else r + "/filler.txt", b"#\n\n1\n")
        put(t, "tools/Gorvanel Trisspar/Oddmere.txt", b"1\n"); put(t, "tools/x/Skarnholt.txt", b"1\n")
        rp = scan(t, mu, {}, {})
    finally: shutil.rmtree(t)
    check(sorted(rp["hits"]) == ["tools/: (a file or folder name)", "tools/x/: (a file or folder name)"]
          and named_at(mu, "docs/Gorvanel/Trisspar Oddmere/x.md", {}) == "docs",
          "a made-up name over two folders of a path reported at the folder above the first of them (before: above its last, which held "
          "its first words); one within a name at the folder above it, as before")
    here = os.path.dirname(os.path.abspath(__file__)); t = tempfile.mkdtemp(prefix="libscan_")
    try:
        for e in ("html.py", "json", "libpin.py", "testdata", "x.pyc"): put(t, e + ("/__init__.py" if e in ("json", "testdata") else ""), b"#\n")
        sh = shadowing(t)
    finally: shutil.rmtree(t)
    check(sh == ["html.py", "json"] and not shadowing(here) and all(os.path.dirname(os.path.abspath(getattr(sys.modules[m], "__file__", None) or "/")) != here
          for m in ("html", "json", "shlex", "struct", "tempfile", "unicodedata", "urllib.parse")),   # (a built-in one has no file)
          "the readers beside this script import the standard library's modules, never a file here named after one (the export's second "
          "check's C2-L4: a player/tests/html.py stood in for html): this folder holds none, and a folder holding html.py and a json/ is "
          "told (shadowing(): each one refuses every run)")
    # the public copy (release A60): its marks, and there the line allowances of the files the export redacts withdrawn
    man, keep = "release/inputs/corpus.sha256", "firmware/imgverify/vendor/y.c"
    mline, kline = f"0  stick/{A['file']}", f" * {other_album}"
    allow2 = {man: ("a test", {lib.line_pin(man, mline)}), keep: ("a test", {lib.line_pin(keep, kline)})}
    both = [(man, T(mline)), (keep, T(kline)), ("docs/DEVELOPING.md", b"the guide\n")]; its_own = ("THIRD-PARTY.md", b"the licences\n")
    full, pub = go(both, {}, allow2), go(both + [its_own], {}, allow2)
    check(man in PRIVATE_LINES and keep not in PRIVATE_LINES and full["hits"] == [] and not full["unused"]
          and pub["hits"] == [f"{man}:3"] and not pub["unused"],
          "the public copy (no STATUS.md, HANDOVER.md, docs/DECISIONS.md or maint/, and a THIRD-PARTY.md at its top): the line allowances "
          "of the files the export redacts are withdrawn there (track A's file, as a manifest names it: allowed in the full tree, a hit "
          "there, its allowance not reported unused); another file's line allowance still passes and counts as used")
    marks = [("STATUS.md", T("x")), ("HANDOVER.md", T("x")), ("docs/DECISIONS.md", T("x")), ("maint/README.md", T("x"))]
    each = [go(both + [its_own, m], {}, allow2) for m in marks] + [go(both + [("THIRD-PARTY.md/x.md", T("x"))], {}, allow2)]
    check(all(r["hits"] == [] and not r["unused"] for r in each),
          "a tree that misses one of the public copy's marks (STATUS.md, HANDOVER.md, docs/DECISIONS.md or maint/ there, or THIRD-PARTY.md "
          "not a file) is the full tree: every allowance holds (the marks only ever take allowances away)")
    res = go([], roots=[r for r in ROOTS if r != "player/gen"])
    check("error" in res, "a folder of the gate's missing from the tree (player/gen/) fails the scan")
    other = bytearray(blob); other[len(other) // 2] ^= 1
    try: Library(pdb, bytes(other)); refused = False
    except ValueError: refused = True
    check(refused, "the export with one byte changed is refused before any scan (libpin.py's pin of the track count)")
    check(lib.counts_pin() == COUNTS, "the export's terms by kind are COUNTS' (titles, artists, albums, playlists, file names, and "
          "those of the rows the gate uses)")
    check(lib.pin("libscan.x", "y") == libpin.pin(blob, "libscan.x", "y"), "the pins are libpin.py's construction, its key")
    ow = WORD.findall(fold("\n".join(outs))); ows = set(ow)
    named = [s for s in planted if "".join(words(s)) in ows or
             any(tuple(ow[i:i + len(words(s))]) == words(s) for i in range(len(ow)))]
    sized = re.search(r"(?<![\w.,:])" + re.escape(n) + r"(?![\w])", "\n".join(outs)) is not None
    check(not named and not sized and len(outs) > 20,
          f"the scans' {len(outs)} output lines name no planted term, in any case or run together, and not the size")
    print(f"LIBSCAN SELFTEST {'PASSED' if not bad else 'FAILED'} ({len(plants)} plants, {good + bad - len(plants)} checks"
          f"{'' if not bad else f', {bad} failure(s)'})")
    return 1 if bad else 0


def main(a):
    """an exception is shown by its type alone: its message could carry a term"""
    sh = shadowing(os.path.dirname(os.path.abspath(__file__)))
    if sh: print(f"  libscan.py: beside it, named after a standard module: {', '.join(sh)}"); print("LIBSCAN FAILED (a file of the readers' "
                 "folder could stand in for a module they import)"); return 1
    if len(a) == 2 and a[0] == "--selftest": what, go = "SELFTEST FAILED (it stopped", lambda: selftest(a[1])
    elif len(a) == 3 and a[0] == "--make": what, go = "MAKE FAILED (it stopped", lambda: make(a[1], a[2])
    elif len(a) == 2 and not a[0].startswith("-"): what, go = "FAILED (the scan stopped", lambda: run(a[0], a[1])
    else: print(__doc__, file=sys.stderr); return 2
    try: return go()
    except Exception as e: print(f"LIBSCAN {what}: {type(e).__name__})"); return 1

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

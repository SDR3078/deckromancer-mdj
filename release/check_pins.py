#!/usr/bin/env python3
"""check_pins.py — the image hashes pinned in verify.sh (STOCK_SHA, V2_SHA, V3_SHA) against every document that repeats
them, so a release can't leave one place naming the old image:
  docs/RELEASES.md  one STOCK row for Gemini's file, exactly one CLEARED row for mdj_instrument_v2.gci and one for
                    mdj_addon.gci, with the pinned hashes; every other row of those two files WITHDRAWN or NEVER FLASH;
  verify.sh         its PASS texts quote the pins ("sha256 xxxxxxxx...");
  README.md         `xxxxxxxx…` for both images;  docs/SAFETY.md §4: `xxxxxxxx…yyyy` for both;
  docs/BRINGUP.md   the full hash of both;   STATUS.md: the full hash of both (its table; HANDOVER.md had it until release A65);
  and in those, HANDOVER.md, AGENTS.md and docs/DEVELOPING.md: every full hash and every `xxxxxxxx…` / `xxxxxxxx...` prefix is
                    a row of docs/RELEASES.md, and a WITHDRAWN or NEVER FLASH hash — its first 8 hex digits in any case, as a
                    prefix of any length or in full — appears only on a line that says so (withdrawn / never flash / don't flash /
                    not cleared);
  STATUS.md, HANDOVER.md: the lines that name a pinned image also say CLEARED.
A row's status is its cell's first word: **STOCK**, **CLEARED**, WITHDRAWN, **NEVER FLASH** (so "NOT CLEARED" is no CLEARED).
The public copy (release A60, FINDINGS Addendum 87 §3; maint/github/PUBLISH.md, its export in the private tree) leaves out the
maintainer's files: STATUS.md, HANDOVER.md, docs/DECISIONS.md and maint/ always, the agent files AGENTS.md, CLAUDE.md and
release/REVIEW_PROMPT.md by default. A tree is taken for that copy only when all of this holds: no STATUS.md, no HANDOVER.md, no
docs/DECISIONS.md, no maint/, and a THIRD-PARTY.md at its top, which only the copy has there (the main tree keeps it in maint/, so
one that lost its private files is not taken for the copy). There every check above is made but those of STATUS.md and HANDOVER.md
(not in the copy), and AGENTS.md's only when it is in the copy. Any other tree without STATUS.md, HANDOVER.md or AGENTS.md is
refused: a missing maintainer file is never skipped there, so the full tree loses no check. player/tests/libscan.py and verify.sh's
public_copy() tell the copy by the same marks.
usage: python3 -I release/check_pins.py [ROOT]   -> "PINS CONSISTENT" (exit 0) or the problems (exit 1)
tests: release/check_pins_test.py (synthetic trees, full and public; verify.sh pins its count)"""
import os, re, sys

ROOT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
def read(p):
    with open(os.path.join(ROOT, p), encoding="utf-8") as f: return f.read()
def there(p): return os.path.lexists(os.path.join(ROOT, p))
problems = []
PRIVATE = ("STATUS.md", "HANDOVER.md", "docs/DECISIONS.md", "maint")          # never in the public copy
ITS_OWN = "THIRD-PARTY.md"                                                    # at the top of the public copy alone
PUBLIC = not any(there(p) for p in PRIVATE) and os.path.isfile(os.path.join(ROOT, ITS_OWN))
if not PUBLIC:
    gone = [p for p in ("STATUS.md", "HANDOVER.md", "AGENTS.md") if not os.path.isfile(os.path.join(ROOT, p))]
    if gone:
        why = [f"{p} is there" for p in PRIVATE if there(p)]
        if not os.path.isfile(os.path.join(ROOT, ITS_OWN)): why.append(f"{ITS_OWN} is not")
        print("PINS INCONSISTENT:")
        print(f"  {' and '.join(gone)}: missing, and this tree is not the public copy, the only one that may leave them out "
              f"({'; '.join(why)})")
        sys.exit(1)
if not os.path.isfile(os.path.join(ROOT, "docs/DEVELOPING.md")):
    print("PINS INCONSISTENT:\n  docs/DEVELOPING.md: missing"); sys.exit(1)
vs = read("verify.sh")
pins = {}
for var in ("STOCK_SHA", "V2_SHA", "V3_SHA"):
    m = re.search(rf"^{var}=([0-9a-f]{{64}})\b", vs, re.M)
    if not m: problems.append(f"verify.sh: no {var}=<sha256> line"); continue
    pins[var] = m.group(1)
if len(pins) < 3:
    print("\n".join(problems)); sys.exit(1)
STOCK, V2, V3 = pins["STOCK_SHA"], pins["V2_SHA"], pins["V3_SHA"]

# docs/RELEASES.md: | `file` (note) | `hash` or `prefix…` | status | ...
rel = read("docs/RELEASES.md")
rows = []
for line in rel.splitlines():
    m = re.match(r"^\| `([^`]+)`[^|]*\| (.*?) \| ([^|]+) \|", line)
    if not m: continue
    hashes = re.findall(r"`([0-9a-f]{8,64})(?:…|\.\.\.)?`", m.group(2))
    rows.append((m.group(1), hashes, m.group(3).strip()))
def status(h):
    """the status of the RELEASES row a full hash or an 8+ hex prefix belongs to (None: no row)"""
    for name, hs, st in rows:
        for r in hs:
            if (len(h) == 64 and (r == h or (len(r) < 64 and h.startswith(r)))) or (len(h) < 64 and r.startswith(h)):
                return st
    return None
def is_(st, word): return re.match(rf"\**{word}\**(\s|$)", st) is not None
def cleared(name, pin):
    hit = [hs for n, hs, st in rows if n == name and is_(st, "CLEARED")]
    if len(hit) != 1: problems.append(f"docs/RELEASES.md: {len(hit)} CLEARED rows for {name} (exactly one expected)")
    elif hit[0] != [pin]: problems.append(f"docs/RELEASES.md: the CLEARED {name} row has {hit[0]}, verify.sh pins {pin[:8]}...")
    for n, hs, st in rows:
        if n == name and not (is_(st, "CLEARED") or is_(st, "WITHDRAWN") or is_(st, "NEVER FLASH")):
            problems.append(f"docs/RELEASES.md: a {name} row is '{st}' (CLEARED, WITHDRAWN or NEVER FLASH expected)")
cleared("mdj_instrument_v2.gci", V2); cleared("mdj_addon.gci", V3)
if not any(n == "cdmpnext_update_6.10.gci" and hs == [STOCK] and is_(st, "STOCK") for n, hs, st in rows):
    problems.append("docs/RELEASES.md: no STOCK row for cdmpnext_update_6.10.gci with STOCK_SHA")

need = {"verify.sh": [f"sha256 {V2[:8]}...", f"sha256 {V3[:8]}..."],
        "README.md": [f"`{V2[:8]}…`", f"`{V3[:8]}…`"],
        "docs/SAFETY.md": [f"`{V2[:8]}…{V2[-4:]}`", f"`{V3[:8]}…{V3[-4:]}`"],
        "docs/BRINGUP.md": [V2, V3],
        "docs/DEVELOPING.md": [],
        "STATUS.md": [V2, V3],
        "HANDOVER.md": [],
        "AGENTS.md": []}
if PUBLIC:                         # the public copy (above): no STATUS.md, no HANDOVER.md, AGENTS.md maybe
    del need["STATUS.md"], need["HANDOVER.md"]
    if not os.path.isfile(os.path.join(ROOT, "AGENTS.md")): del need["AGENTS.md"]
SAYS_SO = re.compile(r"withdrawn|never flash|don.t flash|not cleared", re.I)
for path, strings in need.items():
    text = read(path)
    for s in strings:
        if s not in text: problems.append(f"{path}: does not quote the pinned image as {s!r}")
    for no, line in enumerate(text.splitlines(), 1):
        for h in re.findall(r"(?<![0-9a-f])([0-9a-f]{64}|[0-9a-f]{8}(?=…|\.\.\.))", line):
            st = status(h)
            if st is None: problems.append(f"{path}:{no}: {h[:16]}... is no row of docs/RELEASES.md")
            elif (is_(st, "WITHDRAWN") or is_(st, "NEVER FLASH")) and not SAYS_SO.search(line):
                problems.append(f"{path}:{no}: {h[:8]}... is {st} in docs/RELEASES.md, and this line doesn't say so")
# every hash of a WITHDRAWN or NEVER FLASH row, however it is written (case, length, with or without an ellipsis)
stale = {r[:8] for n, hs, st in rows if is_(st, "WITHDRAWN") or is_(st, "NEVER FLASH") for r in hs if len(r) >= 8}
for path in need:
    for no, line in enumerate(read(path).splitlines(), 1):
        low = line.lower()
        for p8 in sorted(stale):
            if p8 in low and not SAYS_SO.search(line):
                problems.append(f"{path}:{no}: names {p8}..., a WITHDRAWN or NEVER FLASH image, and this line doesn't say so")
for path in [p for p in ("STATUS.md", "HANDOVER.md") if p in need]:
    for no, line in enumerate(read(path).splitlines(), 1):
        if (V2 in line or V3 in line) and "CLEARED" not in line:
            problems.append(f"{path}:{no}: names a pinned image without saying CLEARED")
problems = list(dict.fromkeys(problems))
if problems:
    print("PINS INCONSISTENT:"); print("\n".join("  " + p for p in problems)); sys.exit(1)
read_too = ", ".join(["verify.sh", "docs/RELEASES.md"] + [p for p in need if p != "verify.sh"])
left_out = f"; the public copy: STATUS.md, HANDOVER.md {'and AGENTS.md ' * ('AGENTS.md' not in need)}are not in it" if PUBLIC else ""
print(f"PINS CONSISTENT: stock {STOCK[:8]}..., mdj_instrument_v2.gci {V2[:8]}..., mdj_addon.gci {V3[:8]}... ({read_too}{left_out})")

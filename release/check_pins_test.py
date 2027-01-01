#!/usr/bin/env python3
"""check_pins_test.py — release/check_pins.py on synthetic trees (release A60, FINDINGS Addendum 87 §3): the full tree and the
public copy (maint/github/PUBLISH.md in the private tree: STATUS.md, HANDOVER.md, docs/DECISIONS.md and maint/ left out, and the
agent files AGENTS.md, CLAUDE.md and release/REVIEW_PROMPT.md by default; a THIRD-PARTY.md at its top), each consistent and with one
fault planted at a time. Every case runs the check_pins.py beside this file as a program (python3 -I -B check_pins.py ROOT) and
wants its exit code and a phrase of its output:
  - the full tree: consistent; a maintainer file missing (AGENTS.md, HANDOVER.md, STATUS.md, all three) refused, also where the tree
    lacks only some of what the public copy leaves out (docs/DECISIONS.md or maint/ still there), or all of it and has no
    THIRD-PARTY.md at its top (a main tree that lost its private files, with and without AGENTS.md), and a public copy with
    HANDOVER.md or STATUS.md put back; a tree of either kind without the guide refused; the checks of AGENTS.md, HANDOVER.md, STATUS.md and the guide still made (a
    WITHDRAWN hash on a line of each that does not say so, a pinned hash on a line of STATUS.md or HANDOVER.md without CLEARED, the
    full hash of either image gone from STATUS.md);
  - the public copy: consistent, without the agent files and with AGENTS.md kept (then read as in the full tree, a fault in it
    found); every other document's checks still made: a stale pin in README.md, docs/SAFETY.md's or docs/BRINGUP.md's quote
    gone, verify.sh's PASS text or its V3_SHA line gone, two CLEARED add-on rows, a CLEARED row with another hash, a row NOT
    CLEARED, no STOCK row, a WITHDRAWN hash in upper case without an ellipsis in README.md; and the guide read as AGENTS.md is (a
    hash that is no row, a NEVER FLASH hash on a line that does not say so).
The trees hold stand-in hashes (sha256 of a label), never the real pins, so the test passes in the full tree and in the public
copy alike, whatever is pinned. Nothing is written outside WORK_DIR.
usage: python3 -I -B release/check_pins_test.py [WORK_DIR]   (WORK_DIR: new, removed after; default: a temporary one)
  -> one line per case, then "CHECK_PINS TESTS PASSED: 36 cases" (exit 0), or the failures and a count (exit 1)"""
import hashlib, os, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "check_pins.py")
def H(label): return hashlib.sha256(label.encode()).hexdigest()
STOCK, V2, V3, OLD3, NF, NOROW = H("stock"), H("v2"), H("v3"), H("v3 before"), H("a test image"), H("no row")
FULL = {
    "verify.sh": f"V2_SHA={V2}\nV3_SHA={V3}   # the add-on image\nSTOCK_SHA={STOCK}\n"
                 f'chk "the instrumentation image (sha256 {V2[:8]}...)" true\nchk "the add-on image (sha256 {V3[:8]}...)" true\n',
    "docs/RELEASES.md": "| file | sha256 | status | why |\n|---|---|---|---|\n"
                        f"| `cdmpnext_update_6.10.gci` (Gemini's) | `{STOCK}` | **STOCK** | the way back |\n"
                        f"| `mdj_instrument_v2.gci` | `{V2}` | **CLEARED** | a release run |\n"
                        f"| `mdj_addon.gci` | `{V3}` | **CLEARED** | a release run |\n"
                        f"| `mdj_addon.gci` (the one before) | `{OLD3[:8]}…` | WITHDRAWN | replaced by the one above |\n"
                        f"| `player_test.gci` | `{NF[:8]}…` | **NEVER FLASH** | a test image |\n",
    "README.md": f"This tree gives `{V2[:8]}…` and `{V3[:8]}…`, the cleared images.\n",
    "docs/SAFETY.md": f"The order of flashes: `{V2[:8]}…{V2[-4:]}`, then `{V3[:8]}…{V3[-4:]}`.\n",
    "docs/BRINGUP.md": f"The instrumentation image: {V2}\nThe add-on: {V3}\n",
    "docs/DEVELOPING.md": "The developer guide: the toolchain, the gate, the release process.\n",
    "STATUS.md": f"| the instrumentation image | {V2} | CLEARED |\n| the add-on | {V3} | CLEARED |\n"
                 f"The add-on before it, `{OLD3[:8]}…`, is withdrawn.\n",
    "HANDOVER.md": "The people, the machines, the open items.\n",
    "AGENTS.md": "The working rules.\n",
    "CLAUDE.md": "@AGENTS.md\n",
    "release/REVIEW_PROMPT.md": "The independent review's prompt.\n",
    "docs/DECISIONS.md": "| Q1 | a question | an answer |\n",
    "maint/README.md": "The maintainer's tools.\n",
}
LEFT_OUT = ["STATUS.md", "HANDOVER.md", "AGENTS.md", "CLAUDE.md", "release/REVIEW_PROMPT.md", "docs/DECISIONS.md", "maint"]

def public(**more):
    """the public copy: the full tree less what the export leaves out, with the list of licences at its top"""
    t = {k: v for k, v in FULL.items() if not any(k == p or k.startswith(p + "/") for p in LEFT_OUT)}
    t["THIRD-PARTY.md"] = "The vendored code and its licences.\n"
    t.update(more); return t
def without(t, *paths): return {k: v for k, v in t.items() if not any(k == p or k.startswith(p + "/") for p in paths)}
def edit(t, path, old, new):
    assert t[path].count(old) == 1, (path, old)
    return dict(t, **{path: t[path].replace(old, new)})

CASES = [  # (name, tree, exit code, a phrase its output must hold)
    ("the full tree, consistent", FULL, 0, "(verify.sh, docs/RELEASES.md, README.md, docs/SAFETY.md, docs/BRINGUP.md, docs/DEVELOPING.md, STATUS.md, HANDOVER.md, AGENTS.md)"),
    ("the full tree without AGENTS.md: refused", without(FULL, "AGENTS.md"), 1,
     "AGENTS.md: missing, and this tree is not the public copy"),
    ("the full tree without HANDOVER.md: refused", without(FULL, "HANDOVER.md"), 1,
     "HANDOVER.md: missing, and this tree is not the public copy"),
    ("the full tree without STATUS.md: refused", without(FULL, "STATUS.md"), 1,
     "STATUS.md: missing, and this tree is not the public copy"),
    ("the full tree without the three: refused (docs/DECISIONS.md, maint/ there)",
     without(FULL, "STATUS.md", "HANDOVER.md", "AGENTS.md"), 1, "STATUS.md and HANDOVER.md and AGENTS.md: missing, and this tree is not the public copy, the only one that may leave them out (docs/DECISIONS.md is there; maint is there; THIRD-PARTY.md is not)"),
    ("the full tree without the guide: refused", without(FULL, "docs/DEVELOPING.md"), 1, "docs/DEVELOPING.md: missing"),
    ("all the copy leaves out gone but docs/DECISIONS.md: refused",
     dict(public(), **{"docs/DECISIONS.md": FULL["docs/DECISIONS.md"]}), 1, "(docs/DECISIONS.md is there)"),
    ("all the copy leaves out gone but maint/: refused", dict(public(), **{"maint/README.md": FULL["maint/README.md"]}), 1,
     "(maint is there)"),
    ("all the copy leaves out gone, but no THIRD-PARTY.md at the top: refused", without(public(), "THIRD-PARTY.md"), 1,
     "(THIRD-PARTY.md is not)"),
    ("the full tree that lost its private files (STATUS.md, HANDOVER.md, docs/DECISIONS.md, maint/): refused, not taken for the copy",
     without(FULL, "STATUS.md", "HANDOVER.md", "docs/DECISIONS.md", "maint"), 1,
     "STATUS.md and HANDOVER.md: missing, and this tree is not the public copy, the only one that may leave them out (THIRD-PARTY.md is not)"),
    ("the public copy without the guide: refused", without(public(), "docs/DEVELOPING.md"), 1, "docs/DEVELOPING.md: missing"),
    ("the full tree with a THIRD-PARTY.md at its top: read as the full tree", dict(FULL, **{"THIRD-PARTY.md": "x\n"}), 0,
     "docs/DEVELOPING.md, STATUS.md, HANDOVER.md, AGENTS.md)"),
    ("the public copy with HANDOVER.md put back: a full tree, AGENTS.md refused", dict(public(), **{"HANDOVER.md": FULL["HANDOVER.md"]}),
     1, "AGENTS.md: missing, and this tree is not the public copy, the only one that may leave them out (HANDOVER.md is there)"),
    ("the public copy with STATUS.md in it: refused", dict(public(), **{"STATUS.md": FULL["STATUS.md"]}),
     1, "AGENTS.md: missing, and this tree is not the public copy, the only one that may leave them out (STATUS.md is there)"),
    ("the full tree: AGENTS.md names the WITHDRAWN add-on on a line that does not say so",
     edit(FULL, "AGENTS.md", "The working rules.", f"The working rules; the add-on `{OLD3[:8]}…`."), 1,
     f"AGENTS.md:1: {OLD3[:8]}... is WITHDRAWN in docs/RELEASES.md, and this line doesn't say so"),
    ("the full tree: the guide names the WITHDRAWN add-on on a line that does not say so",
     edit(FULL, "docs/DEVELOPING.md", "The developer guide:", f"The developer guide, for the add-on `{OLD3[:8]}…`:"), 1,
     f"docs/DEVELOPING.md:1: {OLD3[:8]}... is WITHDRAWN in docs/RELEASES.md, and this line doesn't say so"),
    ("the full tree: HANDOVER.md names the pinned add-on without CLEARED",
     edit(FULL, "HANDOVER.md", "the open items.", f"the open items, and the add-on {V3}."), 1,
     "HANDOVER.md:1: names a pinned image without saying CLEARED"),
    ("the full tree: STATUS.md names the pinned add-on without CLEARED",
     edit(FULL, "STATUS.md", f"| the add-on | {V3} | CLEARED |", f"| the add-on | {V3} | the newest |"), 1,
     "STATUS.md:2: names a pinned image without saying CLEARED"),
    ("the full tree: STATUS.md without the add-on's full hash",
     edit(FULL, "STATUS.md", f"| the add-on | {V3} | CLEARED |", f"| the add-on | `{V3[:8]}…` | CLEARED |"), 1,
     f"STATUS.md: does not quote the pinned image as '{V3}'"),
    ("the full tree: STATUS.md without the instrumentation image's full hash",
     edit(FULL, "STATUS.md", f"| the instrumentation image | {V2} | CLEARED |", f"| the instrumentation image | `{V2[:8]}…` | CLEARED |"), 1,
     f"STATUS.md: does not quote the pinned image as '{V2}'"),
    ("the public copy, consistent", public(), 0,
     "(verify.sh, docs/RELEASES.md, README.md, docs/SAFETY.md, docs/BRINGUP.md, docs/DEVELOPING.md; the public copy: STATUS.md, HANDOVER.md and AGENTS.md are not in it)"),
    ("the public copy with the agent files kept: AGENTS.md read", public(**{"AGENTS.md": FULL["AGENTS.md"], "CLAUDE.md": FULL["CLAUDE.md"],
     "release/REVIEW_PROMPT.md": FULL["release/REVIEW_PROMPT.md"]}), 0,
     "(verify.sh, docs/RELEASES.md, README.md, docs/SAFETY.md, docs/BRINGUP.md, docs/DEVELOPING.md, AGENTS.md; the public copy: STATUS.md, HANDOVER.md are not in it)"),
    ("the public copy with AGENTS.md kept: the WITHDRAWN add-on on a line of it that does not say so",
     public(**{"AGENTS.md": f"The working rules; the add-on `{OLD3[:8]}…`.\n"}), 1,
     f"AGENTS.md:1: {OLD3[:8]}... is WITHDRAWN in docs/RELEASES.md, and this line doesn't say so"),
    ("the public copy: README.md quotes the add-on before the pinned one",
     edit(public(), "README.md", f"`{V3[:8]}…`", f"`{OLD3[:8]}…`"), 1, f"README.md: does not quote the pinned image as '`{V3[:8]}…`'"),
    ("the public copy: docs/SAFETY.md without the add-on's quote",
     edit(public(), "docs/SAFETY.md", f"`{V3[:8]}…{V3[-4:]}`", "the add-on"), 1,
     f"docs/SAFETY.md: does not quote the pinned image as '`{V3[:8]}…{V3[-4:]}`'"),
    ("the public copy: docs/BRINGUP.md without the instrumentation image's full hash",
     edit(public(), "docs/BRINGUP.md", f"The instrumentation image: {V2}", "The instrumentation image: see RELEASES"), 1,
     f"docs/BRINGUP.md: does not quote the pinned image as '{V2}'"),
    ("the public copy: verify.sh's PASS text for the add-on gone",
     edit(public(), "verify.sh", f"(sha256 {V3[:8]}...)", "(the pinned hash)"), 1,
     f"verify.sh: does not quote the pinned image as 'sha256 {V3[:8]}...'"),
    ("the public copy: verify.sh without its V3_SHA line", edit(public(), "verify.sh", f"V3_SHA={V3}   # the add-on image\n", ""), 1,
     "verify.sh: no V3_SHA=<sha256> line"),
    ("the public copy: two CLEARED add-on rows",
     edit(public(), "docs/RELEASES.md", f"| `{OLD3[:8]}…` | WITHDRAWN |", f"| `{OLD3[:8]}…` | **CLEARED** |"), 1,
     "docs/RELEASES.md: 2 CLEARED rows for mdj_addon.gci (exactly one expected)"),
    ("the public copy: the CLEARED add-on row names another hash",
     edit(public(), "docs/RELEASES.md", f"| `{V3}` | **CLEARED** |", f"| `{OLD3}` | **CLEARED** |"), 1,
     f"docs/RELEASES.md: the CLEARED mdj_addon.gci row has ['{OLD3}'], verify.sh pins {V3[:8]}..."),
    ("the public copy: an add-on row NOT CLEARED",
     edit(public(), "docs/RELEASES.md", f"| `{OLD3[:8]}…` | WITHDRAWN |", f"| `{OLD3[:8]}…` | NOT CLEARED |"), 1,
     "docs/RELEASES.md: a mdj_addon.gci row is 'NOT CLEARED' (CLEARED, WITHDRAWN or NEVER FLASH expected)"),
    ("the public copy: no STOCK row", edit(public(), "docs/RELEASES.md", "| **STOCK** |", "| **CLEARED** |"), 1,
     "docs/RELEASES.md: no STOCK row for cdmpnext_update_6.10.gci with STOCK_SHA"),
    ("the public copy: README.md names the WITHDRAWN add-on in upper case, without an ellipsis",
     edit(public(), "README.md", "the cleared images.", f"the cleared images; before them {OLD3[:12].upper()}."), 1,
     f"README.md:1: names {OLD3[:8]}..., a WITHDRAWN or NEVER FLASH image, and this line doesn't say so"),
    ("the public copy: the guide names a hash that is no row of docs/RELEASES.md",
     public(**{"docs/DEVELOPING.md": f"The developer guide; an image `{NOROW[:8]}…`.\n"}), 1,
     f"docs/DEVELOPING.md:1: {NOROW[:8]}... is no row of docs/RELEASES.md"),
    ("the public copy: the guide names the NEVER FLASH image on a line that does not say so",
     public(**{"docs/DEVELOPING.md": f"The developer guide; the test image {NF}.\n"}), 1,
     f"docs/DEVELOPING.md:1: {NF[:8]}... is **NEVER FLASH** in docs/RELEASES.md, and this line doesn't say so"),
    ("the public copy: the guide names it on a line that says never flash", public(**{"docs/DEVELOPING.md":
     f"The developer guide; the test image {NF} (never flash it).\n"}), 0, "the public copy: STATUS.md, HANDOVER.md and AGENTS.md are not in it"),
]

def main():
    work = sys.argv[1] if len(sys.argv) > 1 else tempfile.mkdtemp(prefix="check_pins_test.")
    if len(sys.argv) > 1:
        if os.path.lexists(work): print(f"{work} exists: give a new WORK_DIR"); return 2
        os.makedirs(work)
    bad = 0
    try:
        for i, (name, tree, want_rc, want) in enumerate(CASES):
            root = os.path.join(work, f"t{i:02d}")
            for rel, text in tree.items():
                p = os.path.join(root, rel); os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, "w", encoding="utf-8") as f: f.write(text)
            r = subprocess.run([sys.executable, "-I", "-B", SCRIPT, root], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               universal_newlines=True)
            if r.returncode == want_rc and want in r.stdout: print(f"  ok   {name}")
            else:
                bad += 1; print(f"  FAIL {name}: exit {r.returncode} (want {want_rc}), wanted {want!r} in:")
                print("\n".join("        " + l for l in r.stdout.rstrip().splitlines()[-6:]))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    if bad: print(f"CHECK_PINS TESTS: {bad} of {len(CASES)} cases failed"); return 1
    print(f"CHECK_PINS TESTS PASSED: {len(CASES)} cases"); return 0

if __name__ == "__main__":
    sys.exit(main())

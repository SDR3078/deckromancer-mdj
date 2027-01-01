#!/usr/bin/env python3
"""replace_order.py — the order in which the player replaces a file on the stick, read from a qemu-arm -strace of the ARM player
(Addendum 58 review findings F2, F3). On the unit's 2.6.31 vfat a rename only marks the moved inode dirty, and the replaced file's
clusters are freed when its last user lets go (player/src/common/mdj_fsync.h). So for every rename(TMP, PATH) this requires:
  - TMP written and fsync'd before the rename (the new bytes on the stick), written since its previous rename (an earlier
    replace's write of that name is not this one's: Addendum 58 seventh review's fix-up);
  - PATH open (the old file held: its clusters stay allocated) across the rename; or, for a first save, the player's open of PATH
    failed with ENOENT after TMP was written and before the rename (no old file, nothing to hold: Addendum 58's third review,
    a settings save on a stick without MDJ/), and nothing opened or made PATH between that lookup and the rename (its fourth
    review, boot4-7);
  - after the rename: an fsync of TMP's folder (its entry gone), then PATH opened again and fsync'd (the new entry), in
    that order, both before the old file is let go;
  - then the old file closed, and PATH's folder fsync'd (the FAT with its clusters free);
and, across the trace:
  - the cue write-back's two temp files (MDJ/mdj_cues_dat.tmp and mdj_cues_ext.tmp) both written and fsync'd before either is
    renamed (a write that fails leaves both files as they were), each pair on its own: a temp's write before its previous rename
    is an earlier pair's (Addendum 58 seventh review's fix-up);
  - no sync() or syncfs() (brick_audit.py R8: a sync commits the stock app's UBIFS too);
  - with --mdj-new (a stick without MDJ/ at the mount): MDJ/ made, and after its mkdir, before anything is opened in it, a fsync of
    the stick's PIONEER/ (the FAT first, MDJ/'s cluster taken) and then of the stick root (MDJ/'s entry and its own block: on 2.6.31
    vfat a folder made in the mount keeps its blocks on its parent's buffer list, so an fsync of MDJ/ itself writes none of them,
    and a temp's deleted entry stayed in RAM beside the renamed file's new one: Addendum 58 second review S1).
  - with --diag (a first-boot diagnostics session, MDJ/diag/<n>/ made, perhaps nested on a fresh stick): the folder rules
    below. The MDJ_DIAG flag's own rename (MDJ_DIAG -> .../MDJ_DIAG.done) is a flag consumed, not an atomic replace, so it is left
    out of the replace checks above.
And, with --mdj-new or --diag, the folder rules (Addendum 58 sixth and seventh reviews' stick-1, the generalisation of --mdj-new to
nested folders). Each level durable before anything is made in it: for every folder F made in the trace (a successful mkdir), after
its mkdir a fsync of the stick's own PIONEER/ (a clean folder of the stick, beside the MDJ/ that F is in: the FAT with F's cluster
taken; a PIONEER/ elsewhere, / 's or one inside MDJ/, does not count) and then one of F's parent (F's entry and its own cluster, off
the parent's buffer list), both before the first mkdir, create (open with O_CREAT, creat) or rename in F. A folder made outside any
MDJ/ fails: its stick root is not known. (With --mdj-new, MDJ/'s own PIONEER/ fsync is judged by the rule above, which asks the
same of the same file.) Otherwise a named folder is
left on the stick over whatever bytes its reused cluster held, until the kernel's writeback or the read-only remount: a directory
of stale entries a PC would follow into other files' chains (S1's damage class). With the new levels made first and one chain
after them (app_diag in the sixth round), the fsync of a new folder's parent wrote that folder's entry while the parent's own
cluster was still in RAM (the seventh review's stick-1), and a PIONEER/ fsync before the mkdirs commits a FAT without the new
clusters (its gate-4). And, for a new folder a file is created or renamed in, app_fsync_chain's walk: the parent of the folder and
of each of its new ancestors fsync'd bottom-up (the deepest first, up to the stick root), after the top-most one's mkdir and before
that first create/rename (the sixth review's rule). app_diag before the sixth round fsync'd only the stick root and MDJ/diag/<n>
after the rename, so MDJ/diag/<n> was named over its old cluster.
usage: replace_order.py STRACE [--expect N] [--mdj-new] [--diag]   (N: the number of renames the trace must hold). Exit 0 = every
rule held. "replace_order.py --selftest" runs the checker on planted bad traces, each of which it must catch, and on good traces,
each of which it must pass, and prints both counts. What the counts pin, and what they do not, is in selftest()'s docstring; the check's
text in docs/gate-checks.md says the same, and no more than the eighth review's fix round and its fix-up round measured by
dropping each rule of check() and applying both loosening lists in turn -- the fix round's 100 and the review's gate reviewer's 101.
A line "replace order: K first save(s)" follows the summary when the trace holds any."""
import os, re, sys

CALL = re.compile(r'^\d+ ([a-z_0-9]+)\((.*)\) = (-?\d+)(.*)$')

def strs(a): return re.findall(r'"((?:[^"\\]|\\.)*)"', a)

def check(text, expect=None, mdj_new=False, diag=False):
    """parse an strace text and return (bad, n_renames, n_cue, first_saves). bad is the list of violations ([] = every rule held)."""
    ev = []; enoent = set()                              # ev: (index, name, args, ret); enoent: the indices of calls that failed with ENOENT
    for ln in text.split("\n"):
        m = CALL.match(ln)
        if m:
            if int(m.group(3)) < 0 and re.search(r"errno=2\b|ENOENT|No such file", m.group(4)): enoent.add(len(ev))
            ev.append((len(ev), m.group(1), m.group(2), int(m.group(3))))

    # replay the file descriptors: every open's path, while it is open
    fdpath = {}; opened = []                             # opened: (index, fd, path, flags, closed_at)
    for i, name, a, ret in ev:
        if name in ("open", "openat") and ret >= 0:
            s = strs(a); p = s[0] if s else "?"
            r = [i, ret, p, a, None]; fdpath[ret] = r; opened.append(r)
        elif name == "close" and a.strip().isdigit():
            r = fdpath.pop(int(a), None)
            if r: r[4] = i
    END = len(ev)
    def live(r, i): return r[0] < i and (r[4] is None or r[4] > i)
    def fsyncs_of(path, lo, hi):                          # indices of fsync(fd) with fd open on path, lo < index < hi
        out = []
        for i, name, a, ret in ev[lo + 1:hi]:
            if name == "fsync" and a.strip().isdigit():
                fd = int(a)
                for r in opened:
                    if r[1] == fd and r[2] == path and live(r, i): out.append((i, r)); break
        return out

    bad = []; renames = [(i, strs(a)) for i, name, a, ret in ev if name == "rename" and ret == 0]; first_saves = 0
    if diag: renames = [r for r in renames if os.path.basename(r[1][0]) != "MDJ_DIAG"]   # the MDJ_DIAG flag consumed, not an atomic replace
    for i, (tmp, path) in renames:
        d_tmp, d_path = os.path.dirname(tmp), os.path.dirname(path)
        gone = max((j for j, (s, _) in renames if s == tmp and j < i), default=-1)       # TMP's previous rename: its write is not this one's
        w = [r for r in opened if r[2] == tmp and "O_WRONLY" in r[3] and gone < r[0] < i]
        if not w or not fsyncs_of(tmp, w[-1][0], i): bad.append(f"rename {tmp} -> {path}: the temp file was not written and fsync'd first"); continue
        held = [r for r in opened if r[2] == path and "O_RDONLY" in r[3] and live(r, i)]
        if not held:
            looked = [j for j, name, a, ret in ev[w[-1][0] + 1:i] if name in ("open", "openat") and j in enoent and strs(a)[:1] == [path]]
            if not looked: bad.append(f"rename -> {path}: the old file was not held open across the rename"); continue
            made = [j for j, name, a, ret in ev[looked[-1] + 1:i] if ret >= 0 and (name in ("open", "openat", "creat", "mknod", "mknodat") and strs(a)[:1] == [path]
                    or name in ("link", "linkat", "symlink", "symlinkat", "rename", "renameat") and strs(a)[-1:] == [path])]
            if made: bad.append(f"rename -> {path} (a first save): PATH opened or made after the lookup that found none, before the rename (the fourth review's boot4-7)"); continue
            fd_dir = fsyncs_of(d_tmp, i, END)              # a first save: no old file; the folder, the renamed file, its folder, in order
            fd_new = [(j, r) for j, r in fsyncs_of(path, fd_dir[0][0], END) if r[0] > i] if fd_dir else []
            if not fd_dir: bad.append(f"rename -> {path} (a first save): no fsync of the temp file's folder {d_tmp} after the rename"); continue
            if not fd_new: bad.append(f"rename -> {path} (a first save): the renamed file was not opened and fsync'd after the folder fsync"); continue
            if not fsyncs_of(d_path, fd_new[0][0], END): bad.append(f"rename -> {path} (a first save): its folder {d_path} is not fsync'd after the renamed file"); continue
            first_saves += 1; continue
        old = held[-1]; let_go = old[4] if old[4] is not None else END
        fd_dir = fsyncs_of(d_tmp, i, let_go)
        if not fd_dir: bad.append(f"rename -> {path}: no fsync of the temp file's folder {d_tmp} before the old file is let go"); continue
        fd_new = [(j, r) for j, r in fsyncs_of(path, fd_dir[0][0], let_go) if r[0] > i]
        if not fd_new: bad.append(f"rename -> {path}: the renamed file was not opened and fsync'd after the folder fsync, before the old file is let go"); continue
        if old[4] is None: bad.append(f"rename -> {path}: the old file is never closed"); continue
        if not fsyncs_of(d_path, old[4], END): bad.append(f"rename -> {path}: its folder {d_path} is not fsync'd after the old file is closed"); continue
    cue = [(i, t) for i, (t, p) in renames if os.path.basename(t) in ("mdj_cues_dat.tmp", "mdj_cues_ext.tmp")]
    for k in range(0, len(cue), 2):                      # the pair: both temps fsync'd before the first of the two renames
        first = cue[k][0]
        for t in ("mdj_cues_dat.tmp", "mdj_cues_ext.tmp"):
            tp = os.path.join(os.path.dirname(cue[k][1]), t)
            gone = max((j for j, (s, _) in renames if s == tp and j < first), default=-1)   # that temp's last rename before: an earlier pair's
            w = [r for r in opened if r[2] == tp and "O_WRONLY" in r[3] and gone < r[0] < first]   # write is not this one's (seventh review fix-up)
            if not w or not fsyncs_of(tp, w[-1][0], first): bad.append(f"the cue pair: {t} not written and fsync'd before the first rename of the pair")
    if mdj_new:                                          # (second review S1: MDJ/ made in this mount)
        mk = [(i, strs(a)[0]) for i, name, a, ret in ev if name in ("mkdir", "mkdirat") and ret == 0 and strs(a) and os.path.basename(strs(a)[0]) == "MDJ"]
        if not mk: bad.append("--mdj-new: no mkdir of MDJ/ in the trace")
        for i, mdj in mk:
            root = os.path.dirname(mdj)
            first_in = next((r[0] for r in opened if r[0] > i and r[2].startswith(mdj + "/")), END)
            f_root = fsyncs_of(root, i, first_in)
            f_pio = fsyncs_of(os.path.join(root, "PIONEER"), i, f_root[0][0] if f_root else first_in)
            if not f_root: bad.append(f"mkdir {mdj}: the stick root {root} is not fsync'd before anything is opened in MDJ/ (second review S1)")
            elif not f_pio: bad.append(f"mkdir {mdj}: PIONEER/ is not fsync'd before the stick root (the FAT with MDJ/'s cluster first)")
    if mdj_new or diag:                                  # the folder rules (the sixth and seventh reviews' stick-1, gate-4)
        mkdir_idx = {}
        for i, name, a, ret in ev:
            if name in ("mkdir", "mkdirat") and ret == 0 and strs(a): mkdir_idx[strs(a)[0].rstrip("/")] = i
        newdirs = set(mkdir_idx)
        creates = [(r[0], os.path.dirname(r[2])) for r in opened if "O_CREAT" in r[3]]
        creates += [(i, os.path.dirname(strs(a)[-1])) for i, name, a, ret in ev if strs(a) and (name in ("rename", "renameat") and ret == 0
                    or name == "creat" and ret >= 0)]                                   # (creat returns a descriptor: `ret == 0` never held)
        made_in = creates + [(i, os.path.dirname(d)) for d, i in mkdir_idx.items()]   # anything made in a folder: a file created or renamed in, a folder
        judged_mdj = {mdj for _, mdj in mk} if mdj_new else set()   # MDJ/ with --mdj-new: its PIONEER/ is the rule above's (the same file, the same window)
        def stick_root(f):                               # the stick root: the folder that holds the MDJ/ f is in (the last MDJ on its path), else None
            p = f.split("/")
            return ("/".join(p[:max(k for k, x in enumerate(p) if x == "MDJ")]) or "/") if "MDJ" in p else None
        for folder in sorted(newdirs):                   # each level durable before anything is made in it (seventh review stick-1, gate-4)
            mk = mkdir_idx[folder]; par = os.path.dirname(folder); root = stick_root(folder)
            first = min((c for c, d in made_in if d == folder and c > mk), default=END)
            if root is None: bad.append(f"folder {folder}: not in a MDJ/ folder, so the stick root and its PIONEER/ are not known (the player makes its folders in MDJ/)"); continue
            fs = fsyncs_of(par, mk, first)
            if not fs: bad.append(f"folder {folder}: its parent {par} is not fsync'd after its mkdir, before the first mkdir, create or rename in it (seventh review stick-1)"); continue
            if folder in judged_mdj: continue
            # the stick's own PIONEER/, not any folder of that name (the seventh review's fix-up)
            if not fsyncs_of(os.path.join(root, "PIONEER"), mk, fs[0][0]):
                bad.append(f"folder {folder}: the stick's PIONEER/ ({os.path.join(root, 'PIONEER')}) is not fsync'd for the FAT after its mkdir, before {par} (seventh review gate-4)")
        judged = 0
        for folder in sorted(newdirs):                   # and, for a folder written in, app_fsync_chain's walk over its new ancestors (sixth review stick-1)
            fin = min((c for c, d in creates if d == folder), default=None)   # first file created or renamed into the folder
            if fin is None: continue                                          # only sub-folders made in it: the deepest folder's check covers the chain
            judged += 1
            chain = [folder]; p = os.path.dirname(folder)
            while p in newdirs: chain.append(p); p = os.path.dirname(p)        # the new ancestors, up to the first pre-existing one
            prev = mkdir_idx[chain[-1]]
            for member in chain:                                              # bottom-up: the deepest new folder's parent first
                par = os.path.dirname(member)
                fs = [j for j, _ in fsyncs_of(par, prev, fin)]
                if not fs: bad.append(f"folder {folder}: {par} (the parent of {member}) is not fsync'd, bottom-up, before the first create/rename into {folder} (sixth review stick-1)"); break
                prev = fs[0]
        # a diagnostics session makes MDJ/diag/<n> and writes in it: a trace without that (empty, truncated) passed
        if diag and not judged:
            bad.append("--diag: no new folder with a file created or renamed into it is in the trace: nothing was judged")
    syncs = [ln for ln in ev if ln[1] in ("sync", "syncfs")]
    if syncs: bad.append(f"{len(syncs)} sync()/syncfs() call(s)")
    if expect is not None and len(renames) != expect: bad.append(f"{len(renames)} rename(s) in the trace, expected {expect}")
    return bad, renames, cue, first_saves

def selftest():
    """each planted trace is one the checker must catch (its bad list is non-empty, and when the plant carries a fourth element, by
    a message holding it), each good trace one it must pass (the orders the player uses, its descriptor numbers reused as the
    player's are); the gate leg pins both counts. A plant that raises is counted as missed and named on a RAISED line, so a dropped
    rule whose next line uses the value it guards gives a FAIL line and a lower count, not a traceback (the eighth review's gate-2).
    Measured by the eighth review's fix round and its fix-up round, which dropped each of the 21 rules of check() in turn (its
    controlling `if` made False, so the objection and the `continue` or `break` with it) and applied 201 loosenings of a window
    bound, an index, a flag test, a call list or the descriptor replay: the 100 the fix round listed (the seventh review's fix
    round's 94, its second check's 3 and gate-1's 3) and, added by the fix-up round, every one of the eighth review's gate
    reviewer's own 101 (work/review58h/gate/muts_ro.py), which the fix round had not run -- that omission was the adversarial
    checker's G-chk1-4, and 18 of the reviewer's edits were unseen by the counts when it found it.
      - each of these 14 rules has a plant only it catches, so dropping it fails the selftest: :88, :95, :100, :106, :108, :116,
        :119, :125, :126, :145, :149, :165, :167, :168. :98 (a first save's temp-folder fsync) has no plant of its own and is
        pinned by its plant's message alone, since the rule after it refuses the same trace: `fd_new` is `... if fd_dir else []`,
        so an empty `fd_dir` makes :99 fire, and no plant can be exclusive to :98 while that holds.
      - these 6 are caught only as a plant that raises, because the line after each uses the value the rule guards against -- an
        index out of an empty list (:92, :99, :104, :161) or a None where a number or a path is wanted (:107, :143). The selftest
        prints a RAISED line and a lower count for them; the leg fails on either.
      - 182 of the 201 loosenings lower a count or fail a good trace. The 19 rows that do not are 13 distinct edits (the two lists
        name 6 of them each), and this is every one of them:
        - met by another rule (3): a hold closed before the rename (no folder fsync then fits before its let-go); a replace's
          temp-folder fsync allowed after the let-go (the renamed file's window is then empty); a cue temp's write open at any
          time (that temp's own replace rule bounds it).
        - stricter, so it cannot let a bad trace through (4): an openat() lookup not counted as a first save's lookup; the boot4-7
          window taken from the first lookup; a mkdirat() of MDJ/ not counted under --mdj-new; the first-made window without its
          `c > mk` (it differs only if something is made in a folder before that folder's own mkdir).
        - differs only on a trace the player cannot make (2): the hold taken as the first live one, not the last -- two holds of
          PATH live at the rename, one order each way; the kernel frees at the last close, the player holds once. And the chain
          walk begun at the deepest mkdir instead of the top-most: NOT stricter, as an earlier version of this list said. Because
          mkdir_idx keeps a path's LAST mkdir, a folder removed and made again gives that edit an earlier window start, so it
          credits a fsync from before the remake: on such a trace it accepts what check() refuses with stick-1's own complaint
          (measured, work/fix8/G-check2/ff/h4_bad.txt; the eighth fix round's recheck, G-chk2-1). The player has no rmdir
          anywhere, so it cannot make that trace; it changes the verdict on three of this selftest's own planted traces and on
          none of the real straces the gate feeds this checker.
        - unreachable, and measured so (4): a descriptor counted live at the index it is opened at, or at the index it is closed at
          (no two calls share an index, so live() is never asked about either); and fsyncs_of()'s window widened by one call at its
          lower or its upper bound (the call at either bound is never an fsync of the path asked for). Over the 84 plants, the 14
          good traces and the 10 real straces the gate's legs feed this checker, each of those four cases arose 0 times
          (work/fix8/G2/ff/ro_neutral.txt).
    An earlier version of this text said none of eight loosenings let a bad trace through; the fix round's second check found three
    that did, the eighth review's gate-1 three more, and G-chk1-4 six of the gate reviewer's own (the temp's write-open window
    ending at END, --mdj-new's root-fsync window starting at 0, a failed mkdir counted as a new folder, the first mkdir of a path
    kept instead of the last, a failed rename judged as a replace, and the MDJ_DIAG carve-out keyed on the rename's target as well
    as its source): all twelve are pinned now."""
    R, P = "/s/MDJ", "/s/MDJ"                                               # a stick root and its MDJ/ folder, for short lines
    plants = []
    # 1. a sync()
    plants.append(("sync()", dict(), f'1 sync() = 0\n'))
    # 2. a syncfs()
    plants.append(("syncfs()", dict(), f'1 syncfs(4) = 0\n'))
    # 3. a replace in which the renamed file is never opened and fsync'd after the folder fsync
    plants.append(("renamed file not fsync'd", dict(),
        f'1 open("{P}/x.tmp", O_WRONLY|O_CREAT) = 5\n2 fsync(5) = 0\n3 close(5) = 0\n'
        f'4 open("{P}/x", O_RDONLY) = 6\n5 rename("{P}/x.tmp", "{P}/x") = 0\n'
        f'6 open("{P}", O_RDONLY|O_DIRECTORY) = 7\n7 fsync(7) = 0\n8 close(6) = 0\n'
        f'9 open("{P}", O_RDONLY|O_DIRECTORY) = 8\n10 fsync(8) = 0\n'))
    # 4. the old file let go (closed) before the renamed file is fsync'd
    plants.append(("old file let go before the renamed file's fsync", dict(),
        f'1 open("{P}/x.tmp", O_WRONLY|O_CREAT) = 5\n2 fsync(5) = 0\n3 close(5) = 0\n'
        f'4 open("{P}/x", O_RDONLY) = 6\n5 rename("{P}/x.tmp", "{P}/x") = 0\n'
        f'6 open("{P}", O_RDONLY|O_DIRECTORY) = 7\n7 fsync(7) = 0\n8 close(6) = 0\n'
        f'9 open("{P}/x", O_RDONLY) = 8\n10 fsync(8) = 0\n11 close(8) = 0\n'
        f'12 open("{P}", O_RDONLY|O_DIRECTORY) = 9\n13 fsync(9) = 0\n'))
    # 5. a replace whose old file is neither held open nor a first save (no ENOENT lookup)
    plants.append(("old file not held open across the rename", dict(),
        f'1 open("{P}/x.tmp", O_WRONLY|O_CREAT) = 5\n2 fsync(5) = 0\n3 close(5) = 0\n4 rename("{P}/x.tmp", "{P}/x") = 0\n'))
    # 6. a first save with an open of PATH between its ENOENT lookup and the rename (boot4-7)
    plants.append(("open of PATH between a first save's ENOENT lookup and its rename", dict(),
        f'1 open("{P}/s.tmp", O_WRONLY|O_CREAT) = 5\n2 fsync(5) = 0\n3 close(5) = 0\n'
        f'4 open("{P}/s", O_RDONLY) = -1 errno=2 (No such file or directory)\n'
        f'5 open("{P}/s", O_WRONLY|O_CREAT) = 6\n6 close(6) = 0\n7 rename("{P}/s.tmp", "{P}/s") = 0\n'
        f'8 open("{P}", O_RDONLY|O_DIRECTORY) = 7\n9 fsync(7) = 0\n10 open("{P}/s", O_RDONLY) = 8\n11 fsync(8) = 0\n'
        f'12 close(8) = 0\n13 open("{P}", O_RDONLY|O_DIRECTORY) = 9\n14 fsync(9) = 0\n'))
    # 7. a file created inside a new folder before its parent's fsync (the stick-1 rule)
    plants.append(("a create inside a new folder before its parent's fsync", dict(diag=True),
        f'1 mkdir("{R}", 0755) = 0\n2 mkdir("{R}/diag", 0755) = 0\n3 mkdir("{R}/diag/0", 0755) = 0\n'
        f'4 open("{R}/diag/0/report.txt", O_WRONLY|O_CREAT) = 5\n'))
    # 8. a diagnostics trace with nothing to judge (an empty or truncated strace): --diag must not pass it as ok
    plants.append(("a diagnostics trace in which no new folder is written into", dict(diag=True), ''))
    # -- Addendum 58 seventh review (gate-2, stick-1, gate-4): a plant for each rule the eight above leave unpinned, the diag orders
    #    stick-1 and gate-4 found, and the loosenings gate-2's verifier showed; then the good traces. S: a stick root.
    S, ST, A = "/s", "/s/MDJ/mdj_settings.txt", "/s/PIONEER/USBANLZ/P001/0001"
    def T(*parts):                                       # an strace text from lists of calls, numbered
        return "".join(f"{k} {c}\n" for k, c in enumerate((c for p in parts for c in p), 1))
    def fsd(path, fd=4): return [f'open("{path}", O_RDONLY|O_DIRECTORY) = {fd}', f"fsync({fd}) = 0", f"close({fd}) = 0"]   # a folder fsync'd
    def wr(tmp, fd, sync=True): return [f'open("{tmp}", O_WRONLY|O_CREAT|O_TRUNC, 0644) = {fd}'] + [f"fsync({fd}) = 0"] * sync + [f"close({fd}) = 0"]
    def steps(st, skip, order):                          # the steps' calls in `order` (their keys), less those in skip
        d = dict(st); return [c for k in order.split() if k not in skip for c in d[k]]
    # a replace with the old file held, in the checker's order (skip: steps left out; order: the step keys in another order). The keys
    # after "pdir" are only for `order` (the seventh review's fix-up): the temp opened for writing ("wo") and fsync'd and closed ("wc")
    # apart, opened for writing again and closed unsynced ("w2"), opened read-only and fsync'd, never written ("wro"); the held
    # descriptor fsync'd ("hsync")
    def held(tmp, path, fd, skip=(), mode="O_RDONLY", order=None):
        return steps([("w", wr(tmp, fd, "wsync" not in skip)), ("hold", [f'open("{path}", {mode}) = {fd+1}']), ("mv", [f'rename("{tmp}", "{path}") = 0']),
                      ("tdir", fsd(os.path.dirname(tmp), fd+2)), ("new", [f'open("{path}", O_RDONLY) = {fd+3}', f"fsync({fd+3}) = 0", f"close({fd+3}) = 0"]),
                      ("let", [f"close({fd+1}) = 0"]), ("pdir", fsd(os.path.dirname(path), fd+4)),
                      ("wo", [f'open("{tmp}", O_WRONLY|O_CREAT|O_TRUNC, 0644) = {fd}']), ("wc", [f"fsync({fd}) = 0", f"close({fd}) = 0"]),
                      ("w2", [f'open("{tmp}", O_WRONLY|O_TRUNC) = {fd+5}', f"close({fd+5}) = 0"]),
                      ("wro", [f'open("{tmp}", O_RDONLY) = {fd}', f"fsync({fd}) = 0", f"close({fd}) = 0"]), ("hsync", [f"fsync({fd+1}) = 0"])],
                     skip, order or "w hold mv tdir new let pdir")
    # a first save (the lookup fails ENOENT: no old file); extra: calls after the lookup. Only for `order`: PATH opened for writing and
    # unlinked before the lookup ("pre"), that descriptor fsync'd ("psync")
    def first(tmp=ST + ".tmp", path=ST, fd=5, skip=(), extra=(), order=None):
        return steps([("w", wr(tmp, fd)), ("look", [f'open("{path}", O_RDONLY) = -1 errno=2 (No such file or directory)']), ("x", list(extra)),
                      ("mv", [f'rename("{tmp}", "{path}") = 0']), ("tdir", fsd(os.path.dirname(tmp), fd+1)),
                      ("new", [f'open("{path}", O_RDONLY) = {fd+2}', f"fsync({fd+2}) = 0", f"close({fd+2}) = 0"]), ("pdir", fsd(os.path.dirname(path), fd+3)),
                      ("pre", [f'open("{path}", O_WRONLY) = {fd+4}', f'unlink("{path}") = 0']), ("psync", [f"fsync({fd+4}) = 0"])],
                     skip, order or "w look x mv tdir new pdir")
    def md(path, ret=0): return [f'mkdir("{path}", 0755) = {ret}' + (" errno=17 (File exists)" if ret else "")]
    PIO = fsd(f"{S}/PIONEER", 3); M, D = f"{S}/MDJ", f"{S}/MDJ/diag"
    def chain(d, pfd=3):                                 # app_fsync_chain(d): PIONEER/ (on descriptor pfd), then each level's parent up to the stick root
        out = fsd(f"{S}/PIONEER", pfd)
        while d != S: d = os.path.dirname(d); out += fsd(d)
        return out
    def tail(n):                                         # the MDJ_DIAG rename into MDJ/diag/<n>, the two folders fsync'd, a file written in it
        return [f'rename("{S}/MDJ_DIAG", "{n}/MDJ_DIAG.done") = 0'] + fsd(S, 6) + fsd(n, 6) + [f'open("{n}/version.txt", O_WRONLY|O_CREAT|O_TRUNC, 0644) = 7', "close(7) = 0"]
    # the cue pair, the DAT's rename first. bad: True, the EXT temp written after the DAT's rename; "late": opened before it, fsync'd only
    # after it; "rew": written and fsync'd, then opened for writing again before it and fsync'd only after it; "ro": opened read-only and
    # fsync'd before it, written only after it; "extfirst": the EXT renamed first, the DAT temp written only after that; "twice": a good
    # pair, then the first (True) one
    def cue(bad):
        dat = held(f"{M}/mdj_cues_dat.tmp", f"{A}/ANLZ0000.DAT", 10); ext_w = wr(f"{M}/mdj_cues_ext.tmp", 20)
        ext = held(f"{M}/mdj_cues_ext.tmp", f"{A}/ANLZ0000.EXT", 30, skip=("w",))
        if bad == "late": return T(dat[:3], ext_w[:1], dat[3:], ext_w[1:], ext)
        if bad == "rew": return T(dat[:3], ext_w, [f'open("{M}/mdj_cues_ext.tmp", O_WRONLY|O_TRUNC) = 21'], dat[3:], ["fsync(21) = 0", "close(21) = 0"], ext)
        if bad == "ro": return T(dat[:3], [f'open("{M}/mdj_cues_ext.tmp", O_RDONLY) = 20', "fsync(20) = 0", "close(20) = 0"], dat[3:], ext_w, ext)
        if bad == "extfirst": return T(held(f"{M}/mdj_cues_ext.tmp", f"{A}/ANLZ0000.EXT", 30), held(f"{M}/mdj_cues_dat.tmp", f"{A}/ANLZ0000.DAT", 10))
        if bad == "twice": return T(dat[:3], ext_w, dat[3:], ext, dat, ext_w, ext)
        return T(dat, ext_w, ext) if bad else T(dat[:3], ext_w, dat[3:], ext)
    N0, N1 = f"{D}/0", f"{D}/1"; DN = dict(diag=True); MN = dict(mdj_new=True)
    plants += [
        # 9-21. one per rule the first eight leave unpinned (gate-2), each caught by that rule alone
        ("the temp file renamed without its fsync", dict(), T(held(ST + ".tmp", ST, 5, skip=("wsync",)))),
        # (a fourth element: the message this plant must be caught by. The rule after this one refuses the same trace -- fd_new is
        #  `... if fd_dir else []`, so an empty fd_dir makes it fire -- so only its message pins this rule: the eighth review's gate-2)
        ("a first save: no fsync of the temp's folder after the rename", dict(), T(first(skip=("tdir", "pdir"))), "no fsync of the temp file's folder"),
        ("a first save: the renamed file not opened and fsync'd after the folder", dict(), T(first(skip=("new",)))),
        ("a first save: its folder not fsync'd after the renamed file", dict(), T(first(skip=("pdir",)))),
        ("the temp's folder not fsync'd before the old file is let go", dict(), T(held(ST + ".tmp", ST, 5, skip=("tdir",)))),
        ("the old file never closed", dict(), T(held(ST + ".tmp", ST, 5, skip=("let",)))),
        ("the folder not fsync'd after the old file is closed", dict(), T(held(ST + ".tmp", ST, 5, skip=("pdir",)))),
        ("the cue pair: the EXT temp written after the DAT's rename", dict(), cue(True)),
        ("--mdj-new: no mkdir of MDJ/", MN, T(PIO, fsd(S), first())),
        ("--mdj-new: the stick root fsync'd after an open in MDJ/", MN, T(md(M), PIO, [f'open("{ST}", O_RDONLY) = 9', "close(9) = 0"], fsd(S), first())),
        ("--mdj-new: a PIONEER/ fsync'd that is not the stick's (/PIONEER, another filesystem)", MN, T(md(M), fsd("/PIONEER", 3), fsd(S), first())),
        ("a PIONEER/ fsync before the new folder's mkdir (gate-4)", DN, T(PIO, md(N1), chain(N1)[3:], tail(N1))),
        ("--expect 2, one rename", dict(expect=2), T(held(ST + ".tmp", ST, 5))),
        # 22-28. the diag orders (stick-1, gate-4)
        ("the sixth round's diag order, MDJ/ there: the mkdirs, then one chain", DN, T(md(M, -1), md(D), md(N0), chain(N0), tail(N0))),
        ("the sixth round's diag order on a fresh stick", DN, T(md(M), md(D), md(N0), chain(N0), tail(N0))),
        ("the PIONEER/ fsync moved before the mkdirs (gate-4)", DN, T(PIO, md(M), md(D), md(N0), chain(N0)[3:], tail(N0))),
        ("the deepest parent fsync'd before the deepest mkdir (a traceback, not a FAIL line, before)", DN, T(md(M), md(D), fsd(D), md(N0), PIO, fsd(M), fsd(S), tail(N0))),
        ("the PIONEER/ of another tree fsync'd", DN, T(md(N1), fsd("/t/PIONEER", 3), chain(N1)[3:], tail(N1))),
        ("each level durable, the last one's chain walked top-down", DN, T(md(M), chain(M), md(D), chain(D), md(N0), PIO, fsd(S), fsd(M), fsd(D), tail(N0))),
        ("each level durable, the last one's chain finished only after the rename into it", DN, T(md(M), chain(M), md(D), chain(D), md(N0), chain(N0)[:-3], tail(N0))),
        # 29-35. the loosenings (gate-2's verifier), gate-4's --mdj-new shape, the FAT after the first parent fsync, a hold for writing
        ("a first save whose ENOENT lookup came before the temp was written", dict(), T([f'open("{ST}", O_RDONLY) = -1 errno=2 (No such file or directory)'], first(skip=("look",)))),
        ("a first save with a creat() of PATH between its lookup and its rename", dict(), T(first(extra=[f'creat("{ST}", 0644) = 8', "close(8) = 0"]))),
        ("a first save with a link() onto PATH between its lookup and its rename", dict(), T(first(extra=[f'link("{M}/other", "{ST}") = 0']))),
        ("a truncated diag trace: a new folder made durable, nothing written in it", DN, T(md(N1), chain(N1))),
        ("--mdj-new: the PIONEER/ fsync before the mkdir of MDJ/ (gate-4)", MN, T(PIO, md(M), fsd(S), first())),
        ("the new folder's parent fsync'd before the PIONEER/ fsync (its entry ahead of the FAT), then again", DN, T(md(N1), fsd(D), chain(N1), tail(N1))),
        ("the old file opened for writing (O_TRUNC), not held read-only, across the rename", dict(), T(held(ST + ".tmp", ST, 5, mode="O_WRONLY|O_TRUNC"))),
        # 36-76. the seventh review's fix-up. Its checker found eight loosenings the 35 above let pass, and that a PIONEER/ in any folder
        #    holding F counted: a plant for each window bound, index, flag test, call list and descriptor-replay step a loosening could
        #    relax, the stick's own PIONEER/, and three gaps found on the way (a second cue pair's or replace's temp taken as written by
        #    the first one's write; a creat() in a new folder never seen: `ret == 0`)
        ("a replace whose temp file is fsync'd only after its rename (the bytes after the name: F2's own rule)", dict(), T(held(ST + ".tmp", ST, 5, order="wo hold mv wc tdir new let pdir"))),
        ("a replace whose temp file is opened for writing again after its fsync, renamed unsynced", dict(), T(held(ST + ".tmp", ST, 5, order="w w2 hold mv tdir new let pdir"))),
        ("a replace whose temp file is only opened read-only (and fsync'd), never written", dict(), T(held(ST + ".tmp", ST, 5, order="wro hold mv tdir new let pdir"))),
        ("a replace whose renamed file is opened and fsync'd before the temp's folder", dict(), T(held(ST + ".tmp", ST, 5, order="w hold mv new tdir let pdir"))),
        ("a replace that fsyncs the held old file's descriptor, not the renamed file opened again", dict(), T(held(ST + ".tmp", ST, 5, order="w hold mv tdir hsync let pdir"))),
        ("a first save whose temp's folder is fsync'd only before the rename (and after the renamed file)", dict(), T(first(order="w tdir look mv new pdir"))),
        ("a first save whose renamed file is fsync'd before the temp's folder", dict(), T(first(order="w look mv new tdir pdir"))),
        ("a first save that fsyncs a descriptor of PATH opened (and PATH unlinked) before the lookup, not the renamed file", dict(), T(first(order="pre w look mv tdir psync pdir"))),
        ("the cue pair: the EXT temp opened before the DAT's rename, fsync'd only after it", dict(), cue("late")),
        ("the cue pair: the EXT temp opened for writing again before the DAT's rename, fsync'd only after it", dict(), cue("rew")),
        ("the cue pair: the EXT temp only opened read-only before the DAT's rename, written after it", dict(), cue("ro")),
        ("the cue pair renamed EXT first: the DAT temp written only after the EXT's rename", dict(), cue("extfirst")),
        ("two cue writes, the second's EXT temp written only after its DAT's rename (the first pair's write is not its)", dict(), cue("twice")),
        ("a first save whose lookup failed with EACCES, not ENOENT (PATH may be there, its clusters unheld)", dict(),
         T(first(skip=("look",), extra=[f'open("{ST}", O_RDONLY) = -1 errno=13 (Permission denied)']))),
        ("--expect 1, two renames", dict(expect=1), T(held(ST + ".tmp", ST, 5), held(ST + ".tmp", ST, 15))),
        ("--diag: a bad replace in a diagnostics trace (only the MDJ_DIAG flag's own rename is left out of the replace rules)", DN,
         T(md(M, -1), chain(M), md(D, -1), chain(D), md(N1), chain(N1), tail(N1), held(ST + ".tmp", ST, 20, skip=("wsync",)))),
        ("--diag on a fresh stick: MDJ/ made durable first (app_mdj_dir), then MDJ/diag and MDJ/diag/0 made and one chain", DN, T(md(M), chain(M), md(D), md(N0), chain(N0), tail(N0))),
        ("--diag on a fresh stick: MDJ/'s own PIONEER/ fsync left out, its parent fsync'd", DN, T(md(M), fsd(S), md(D), chain(D), md(N0), chain(N0), tail(N0))),
        ("--diag: the PIONEER/ fsync'd is /PIONEER (its folder, /, holds every path), not the stick's", DN, T(md(N1), fsd("/PIONEER", 3), chain(N1)[3:], tail(N1))),
        ("--diag: a PIONEER/ inside MDJ/ fsync'd, not the stick's", DN, T(md(N1), fsd(f"{M}/PIONEER", 3), chain(N1)[3:], tail(N1))),
        ("--diag: a folder made outside any MDJ/ (its stick root not known)", DN, T(md(f"{S}/x"), PIO, fsd(S), [f'open("{S}/x/f", O_WRONLY|O_CREAT|O_TRUNC, 0644) = 7', "close(7) = 0"])),
        ("each level durable, the last one's PIONEER/ fsync replaced by one of the folder itself, on the number PIONEER/ had above (the player reuses its descriptors)", DN,
         T(md(M), chain(M, 4), md(D), chain(D, 4), md(N0), fsd(N0), chain(N0, 4)[3:], tail(N0))),
        ("the folder itself fsync'd where PIONEER/ belongs, PIONEER/ opened on that descriptor number only after the parent's fsync", DN, T(md(N1), fsd(N1), fsd(D), fsd(f"{S}/PIONEER"), fsd(M), fsd(S), tail(N1))),
        ("--mdj-new: PIONEER/ fsync'd only after the stick root (MDJ/'s entry ahead of the FAT)", MN, T(md(M), fsd(S), PIO, first())),
        ("a first save with another first save's rename onto PATH between its lookup and its rename (both finished after it)", dict(),
         T(wr(ST + ".tmp", 5), wr(f"{M}/other", 9), [f'open("{ST}", O_RDONLY) = -1 errno=2 (No such file or directory)', f'rename("{M}/other", "{ST}") = 0',
           f'rename("{ST}.tmp", "{ST}") = 0'], fsd(M, 6), [f'open("{ST}", O_RDONLY) = 7', "fsync(7) = 0", "close(7) = 0"], fsd(M, 8))),
        *[(f"a first save with PATH made by {x[0].split('(')[0]}() between its lookup and its rename (boot4-7)", dict(), T(first(extra=x))) for x in (
            [f'openat(AT_FDCWD, "{ST}", O_RDONLY) = 8', "close(8) = 0"], [f'mknod("{ST}", S_IFREG|0644, 0) = 0'], [f'mknodat(AT_FDCWD, "{ST}", S_IFREG|0644, 0) = 0'],
            [f'linkat(AT_FDCWD, "{M}/other", AT_FDCWD, "{ST}", 0) = 0'], [f'symlink("{M}/other", "{ST}") = 0'], [f'symlinkat("{M}/other", AT_FDCWD, "{ST}") = 0'],
            [f'renameat(AT_FDCWD, "{M}/other", AT_FDCWD, "{ST}") = 0'])],
        *[(f"a {w} in a new folder before its parent's fsync, the rest in order", DN, T(md(N1), x, chain(N1), tail(N1))) for w, x in (
            ("file created (open with O_CREAT)", [f'open("{N1}/a", O_WRONLY|O_CREAT|O_TRUNC, 0644) = 7', "close(7) = 0"]),
            ("file created with openat()", [f'openat(AT_FDCWD, "{N1}/a", O_WRONLY|O_CREAT|O_TRUNC, 0644) = 7', "close(7) = 0"]),
            ("file made with creat() (it returns a descriptor)", [f'creat("{N1}/a", 0644) = 7', "close(7) = 0"]),
            ("file renamed in with renameat()", [f'renameat(AT_FDCWD, "{S}/a", AT_FDCWD, "{N1}/a") = 0']))],
        ("MDJ/ (and its MDJ/diag) removed and made again, each level durable, the last one's chain skipping MDJ/: the old MDJ/diag's fsync"
         " before the top-most mkdir is not the walk's", DN, T(fsd(D), [f'rmdir("{D}") = 0', f'rmdir("{M}") = 0'], md(M), chain(M), md(D), chain(D), md(N0),
                                                               PIO, fsd(D), fsd(S), tail(N0))),
        ("a replace whose temp's folder is fsync'd only before the rename (and after the old file is let go)", dict(), T(held(ST + ".tmp", ST, 5, order="w tdir hold mv new let pdir"))),
        ("a second replace of the same temp name, its temp made by creat() (not an open): the first replace's write is not its", dict(),
         T(held(ST + ".tmp", ST, 5), [f'creat("{ST}.tmp", 0644) = 9', "close(9) = 0"], held(ST + ".tmp", ST, 15, skip=("w",)))),
        ("a file created in the new folder before its chain, the level above's chain having fsync'd that level itself (the walk is met by it)", DN,
         T(md(M), chain(M), md(D), PIO, fsd(D), fsd(M), fsd(S), md(N0), [f'open("{N0}/report.txt", O_WRONLY|O_CREAT|O_TRUNC, 0644) = 7', "close(7) = 0"], chain(N0), tail(N0))),
        ("a folder made with mkdirat() in a new folder and a file created in it before its parent's fsync", DN,
         T(md(N0), chain(N0), tail(N0), [f'mkdirat(AT_FDCWD, "{N0}/x", 0755) = 0', f'open("{N0}/x/f", O_WRONLY|O_CREAT|O_TRUNC, 0644) = 8', "close(8) = 0"])),
        # (the seventh review's fix round, its second check) --mdj-new: the per-level rule for MDJ/ and its sub-folders
        ("--mdj-new: the root fsync'd before MDJ/'s mkdir, MDJ/diag made in MDJ/ before MDJ/'s root fsync (stick-1's class), then its chain", MN,
         T(fsd(S), md(M), PIO, md(D), chain(D))),
        ("--mdj-new: MDJ/ made durable, then MDJ/x made and only its parent fsync'd (no PIONEER/ for its cluster), a first save in it", MN,
         T(md(M), chain(M), md(M + "/x"), fsd(M), fsd(S), first(tmp=M + "/x/s.tmp", path=M + "/x/s"))),
        ("--diag: a folder made outside any MDJ/, /PIONEER fsync'd", DN, T(md(f"{S}/x"), fsd("/PIONEER", 3), fsd(S), [f'open("{S}/x/f", O_WRONLY|O_CREAT|O_TRUNC, 0644) = 7', "close(7) = 0"])),
        # (the eighth review's gate-1) three loosenings the 79 plants above left unpinned, one plant each
        ("a first save whose ENOENT lookup sits between two write opens of the temp (the window starts at the last write, not the first)", dict(),
         T(wr(ST + ".tmp", 5), [f'open("{ST}", O_RDONLY) = -1 errno=2 (No such file or directory)'], first(skip=("look",)))),
        ("--mdj-new: the mkdir of MDJ/ failed with EEXIST, PIONEER/ and the root fsync'd after it (MDJ/ was not made in this mount)", MN,
         T(md(M, -1), PIO, fsd(S), first())),
        ("--diag: a new folder made durable, nothing written in it, the only create in a pre-existing folder (nothing was judged)", DN,
         T(md(N1), chain(N1), [f'open("{M}/f", O_WRONLY|O_CREAT|O_TRUNC, 0644) = 7', "close(7) = 0"])),
        # (the eighth review's fix-up round, G-chk1-4) two more of the gate reviewer's loosenings that no plant saw: a folder's mkdir
        #    taken from the first of two, and the MDJ_DIAG carve-out keyed on the rename's target as well as its source
        ("a new folder made durable, then removed and made again, nothing fsync'd after the second mkdir (its cluster may be another's now)", DN,
         T(md(N1), chain(N1), [f'rmdir("{N1}") = 0'], md(N1), tail(N1))),
        ("--diag: a bad replace onto a name that holds MDJ_DIAG (only the flag's own rename, by its source, is left out of the replace rules)", DN,
         T(md(N1), chain(N1), tail(N1), held(f"{M}/MDJ_DIAG.done.tmp", f"{M}/MDJ_DIAG.done", 20, skip=("wsync",)))),
    ]
    goods = [("a replace, the old file held", dict(expect=1), T(held(ST + ".tmp", ST, 5))), ("a first save", dict(), T(first())), ("the cue pair", dict(), cue(False)),
             ("--mdj-new: MDJ/ made, PIONEER/ and the root fsync'd, a first save", MN, T(md(M), chain(M), first())),
             ("the diag on a fresh stick, each level durable before anything is made in it", DN, T(md(M), chain(M), md(D), chain(D), md(N0), chain(N0), tail(N0))),
             ("the same with MDJ/ there", DN, T(md(M, -1), chain(M), md(D), chain(D), md(N0), chain(N0), tail(N0))),
             ("the same with MDJ/diag/0 there", DN, T(md(M, -1), chain(M), md(D, -1), chain(D), md(N1), chain(N1), tail(N1))),
             ("the diag on a fresh stick, every folder on one descriptor number (as the player opens them)", DN, T(md(M), chain(M, 4), md(D), chain(D, 4), md(N0), chain(N0, 4), tail(N0))),
             ("--mdj-new: PIONEER/ and the root on one descriptor number, a first save", MN, T(md(M), chain(M, 4), first())),
             ("the diag on a stick mounted in a folder named MDJ (/m/MDJ/s: the stick root is the one beside the last MDJ/)", DN,
              T(*[[c.replace('"/s', '"/m/MDJ/s') for c in cs] for cs in (md(M), chain(M), md(D), chain(D), md(N0), chain(N0), tail(N0))])),
             # (the eighth review's fix-up round, G-chk1-4) four more of the gate reviewer's loosenings that no plant saw, each a window
             #    bound or a `ret == 0` the checker would stretch over a trace the player does make
             ("two replaces of the same file, one after the other (the second's write of the temp is after the first's rename)", dict(expect=2),
              T(held(ST + ".tmp", ST, 5), held(ST + ".tmp", ST, 15))),
             ("--mdj-new: the stick root fsync'd before MDJ/'s mkdir as well as after it (an earlier save's fsync: the window starts at the mkdir)", MN,
              T(fsd(S), md(M), chain(M), first())),
             ("--diag on a stick where MDJ/ and MDJ/diag are there already: only MDJ/diag/1 is new, so only its level and its chain are asked for", DN,
              T(md(M, -1), md(D, -1), md(N1), chain(N1), tail(N1))),
             ("a rename that failed (ENOENT): nothing moved, so it is neither a replace nor counted by --expect", dict(expect=1),
              T(held(ST + ".tmp", ST, 5), [f'rename("{ST}.tmp", "{ST}") = -1 errno=2 (No such file or directory)']))]
    caught = 0
    for title, kw, text, *rule in plants:                                   # rule (optional): the message the plant must be caught by
        try: bad, _, _, _ = check(text, **kw)
        except Exception as e: print(f"  RAISED: {title}: {type(e).__name__}: {e}"); continue   # (a rule dropped: the line after it takes its index)
        if not bad: print(f"  NOT CAUGHT: {title}")
        elif rule and rule[0] not in bad[0]: print(f"  CAUGHT BY ANOTHER RULE: {title}: {bad[0]}")
        else: caught += 1
    passed = 0
    for title, kw, text in goods:
        try: bad, _, _, _ = check(text, **kw)
        except Exception as e: print(f"  RAISED on a good trace: {title}: {type(e).__name__}: {e}"); continue
        if not bad: passed += 1
        else: print(f"  GOOD TRACE FAILED: {title}: {bad[0]}")
    print(f"replace_order selftest: caught {caught} planted traces")
    print(f"replace_order selftest: passed {passed} good traces")
    return 0 if caught == len(plants) and passed == len(goods) else 1

args = sys.argv[1:]
if "--selftest" in args: sys.exit(selftest())
expect = None; mdj_new = "--mdj-new" in args; diag = "--diag" in args
for f in ("--mdj-new", "--diag"):
    if f in args: args.remove(f)
if "--expect" in args:
    i = args.index("--expect"); expect = int(args[i + 1]); del args[i:i + 2]
bad, renames, cue, first_saves = check(open(args[0], "rb").read().decode("latin-1"), expect, mdj_new, diag)
for b in bad: print("  FAIL " + b)
print(f"replace order: {len(renames)} rename(s) checked, {len(cue)} of them the cue pair's: " + ("ok" if not bad else f"{len(bad)} FAILED"))
if first_saves: print(f"replace order: {first_saves} first save(s)")
sys.exit(1 if bad else 0)

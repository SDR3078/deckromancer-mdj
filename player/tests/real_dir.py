#!/usr/bin/env python3
"""real_dir.py — lays out verify.sh's MDJ_REAL directory (FINDINGS Addendum 46) from the real-track corpus
(mdj900-real-tracks/: tracks/, rekordbox_sidecars/, cover_art/) and the stick's export.pdb:
  OUT/STEM.{mp3,DAT,EXT,2EX} for each of the three tracks, OUT/a46[_m].jpg, OUT/a179[_m].jpg, and OUT/stick/ laid out as the USB
  stick holds them: PIONEER/rekordbox/export.pdb, each track's ANLZ0000.DAT/.EXT/.2EX at the analyze path of its pdb row, its audio
  at the row's file path under Contents/, and the artwork the rows point to under PIONEER/Artwork/ (a46 for track A, a179 for
  track B; track C has none).
The tracks are the export's rows 134 (A), 522 (B) and 78 (C) (tests/real_tracks.py), each found in the corpus by what it is, never by
name (DECISIONS Q85; FINDINGS Addendum 82 §17): its sidecars are the rekordbox_sidecars/STEM.DAT/.EXT/.2EX whose .DAT's PPTH tag is the
row's file path (STEM, the corpus's own name for them, names the files in OUT), and its audio the one tracks/*.mp3 whose size is the
row's file size. Each must be found exactly once.
Everything is copied, never linked: a test that writes into its copy of the stick can't reach the corpus.
With --prolink DYSENTERY (Addendum 55): OUT/prolink/ gets Deep Symmetry's hardware captures from a checkout of the dysentery project
(github.com/Deep-Symmetry/dysentery, EPL-1.0; its LICENSE as LICENSE.dysentery): doc/assets/*.pcapng and doc/assets/captures/NAME/run.pcap[ng]
as NAME.pcap[ng]. verify.sh replays them (tests/pcap_extract.py -> prolink_test, sync_test); the project ships none of them.
usage: real_dir.py CORPUS_DIR EXPORT.pdb OUT_DIR [--prolink DYSENTERY_DIR]      (OUT_DIR must not exist)"""
import os, shutil, struct, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pdb_read, real_tracks

ARTWORK = {"a46": "00003", "a179": "00009"}                                                # the pdb's artwork rows

def rows(pdb):
    d = open(pdb, "rb").read()
    _, _, ntab = struct.unpack_from("<III", d, 0); off = 0x1c; first = None
    for _ in range(ntab):
        t, _e, f, _l = struct.unpack_from("<4I", d, off); off += 16
        if t == 0: first = f
    out = {}
    for rp, _pt in pdb_read.walk_table(d, first):
        try: r = pdb_read.parse_track_row(d, rp)
        except Exception: continue
        out.setdefault(r["id"], r)
    return out

def main(corpus, pdb, out):
    if os.path.lexists(out): raise SystemExit(f"{out} exists: give a new directory")
    tracks = sorted(t for t in os.listdir(os.path.join(corpus, "tracks")) if t.lower().endswith(".mp3"))
    sides = os.path.join(corpus, "rekordbox_sidecars")
    by_ppth = {}
    for f in sorted(os.listdir(sides)):
        if f.endswith(".DAT"): by_ppth.setdefault(real_tracks.ppth(os.path.join(sides, f)), []).append(f[:-4])
    by_id = rows(pdb); sizes = real_tracks.rows(pdb)
    os.makedirs(os.path.join(out, "stick", "PIONEER", "rekordbox"))
    shutil.copyfile(pdb, os.path.join(out, "stick", "PIONEER", "rekordbox", "export.pdb"))
    for track, tid in real_tracks.ROWS.items():
        r = by_id.get(tid)
        if not r or not r["analyze_path"].endswith("/ANLZ0000.DAT") or not r["file_path"].startswith("/Contents/"):
            raise SystemExit(f"track {track}: pdb row {tid} missing or unexpected")
        stems = by_ppth.get(r["file_path"], [])
        if len(stems) != 1: raise SystemExit(f"track {track} (row {tid}): {len(stems)} sidecar .DAT name its file path (one wanted)")
        name = stems[0]
        hits = [t for t in tracks if os.path.getsize(os.path.join(corpus, "tracks", t)) == sizes[tid][1]]
        if len(hits) != 1: raise SystemExit(f"track {track} (row {tid}): {len(hits)} tracks/*.mp3 of the row's file size (one wanted)")
        shutil.copyfile(os.path.join(corpus, "tracks", hits[0]), os.path.join(out, f"{name}.mp3"))
        anlz = os.path.join(out, "stick", os.path.dirname(r["analyze_path"]).lstrip("/"))
        os.makedirs(anlz)
        for x in ("DAT", "EXT", "2EX"):
            src = os.path.join(corpus, "rekordbox_sidecars", f"{name}.{x}")
            shutil.copyfile(src, os.path.join(out, f"{name}.{x}")); shutil.copyfile(src, os.path.join(anlz, f"ANLZ0000.{x}"))
        audio = os.path.join(out, "stick", r["file_path"].lstrip("/"))
        os.makedirs(os.path.dirname(audio), exist_ok=True); shutil.copyfile(os.path.join(out, f"{name}.mp3"), audio)
        print(f"track {track}: pdb row {tid} -> {name}.mp3/.DAT/.EXT/.2EX, and the stick's copies at the row's file and analyze paths")
    for art, folder in ARTWORK.items():
        d = os.path.join(out, "stick", "PIONEER", "Artwork", folder); os.makedirs(d, exist_ok=True)
        for f in (f"{art}.jpg", f"{art}_m.jpg"):
            shutil.copyfile(os.path.join(corpus, "cover_art", f), os.path.join(out, f)); shutil.copyfile(os.path.join(corpus, "cover_art", f), os.path.join(d, f))
    print(f"MDJ_REAL ready: {out}")

def prolink(dys, out):
    d = os.path.join(out, "prolink"); os.makedirs(d); n = 0
    assets = os.path.join(dys, "doc", "assets")
    for f in sorted(os.listdir(assets)):
        if f.endswith(".pcapng") and os.path.isfile(os.path.join(assets, f)):
            shutil.copyfile(os.path.join(assets, f), os.path.join(d, f)); n += 1
    caps = os.path.join(assets, "captures")
    for name in sorted(os.listdir(caps)):
        for ext in ("pcap", "pcapng"):
            src = os.path.join(caps, name, "run." + ext)
            if os.path.isfile(src):
                shutil.copyfile(src, os.path.join(d, f"{name}.{ext}")); n += 1
    shutil.copyfile(os.path.join(dys, "LICENSE"), os.path.join(d, "LICENSE.dysentery"))
    print(f"prolink: {n} captures from {dys} (EPL-1.0) -> {d}")

if __name__ == "__main__":
    a = sys.argv[1:]; dys = None
    if "--prolink" in a:
        i = a.index("--prolink"); dys = a[i + 1]; del a[i:i + 2]
    if len(a) != 3: print(__doc__); sys.exit(2)
    main(*a)
    if dys: prolink(dys, a[2])

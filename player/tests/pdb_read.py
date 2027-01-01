#!/usr/bin/env python3
"""
pdb_read.py — parse a rekordbox DeviceSQL export.pdb and extract the library.
Gives, per track: id, tempo(BPM), duration, title, artist, file_path (audio on stick),
and analyze_path (the PIONEER/USBANLZ/.../ANLZ0000.DAT for that track).

This is the SOURCE-side library reader (host-tested here; ports to C for on-device use).
Format per Deep Symmetry crate-digger (rekordbox_pdb). Usage: pdb_read.py export.pdb [--json OUT.json]
It writes no file but the one --json names (the track rows): until release A63 it left them in /tmp/library.json, a private library's titles, which
nothing read. verify.sh's legs that run it fail if it opens any file to write.
"""
import struct, sys, json

PAGE = 0x1000

def dsql_string(buf, pos):
    """rekordbox DeviceSQL string (crate-digger device_sql_string): odd first byte = short ASCII;
    0x40 = long ASCII, 0x90 = long UTF-16LE; both long forms: u16 LE total length @+1, text @+4."""
    b = buf[pos]
    if b & 1:                                   # short ASCII
        ln = (b >> 1) - 1
        return buf[pos+1:pos+1+ln].decode('latin1', 'replace')
    ln = struct.unpack_from('<H', buf, pos+1)[0] - 4
    if ln < 0: ln = 0
    if b == 0x40:                               # long ASCII
        return buf[pos+4:pos+4+ln].decode('latin1','replace')
    if b == 0x90:                               # long UTF-16LE
        return buf[pos+4:pos+4+ln].decode('utf-16-le', 'replace').rstrip('\x00')
    return ""                                   # unknown/empty

# track_row fixed-field + string-offset layout (crate-digger)
TEMPO_OFF, ID_OFF, DUR_OFF, KEY_OFF, ART_OFF = 0x38, 0x48, 0x54, 0x20, 0x44
STRTAB_OFF, NSTR = 0x5e, 21
S_ANALYZE, S_TITLE, S_FILENAME, S_FILEPATH = 14, 17, 19, 20

def parse_track_row(d, rp):
    tempo = struct.unpack_from('<I', d, rp+TEMPO_OFF)[0]
    tid   = struct.unpack_from('<I', d, rp+ID_OFF)[0]
    dur   = struct.unpack_from('<H', d, rp+DUR_OFF)[0]
    artid = struct.unpack_from('<I', d, rp+ART_OFF)[0]
    offs  = [struct.unpack_from('<H', d, rp+STRTAB_OFF+2*k)[0] for k in range(NSTR)]
    def s(k):
        o = offs[k]
        return dsql_string(d, rp+o) if 0 < o < PAGE else ""
    return dict(id=tid, bpm=tempo/100.0, duration=dur, artist_id=artid,
                analyze_path=s(S_ANALYZE), title=s(S_TITLE),
                filename=s(S_FILENAME), file_path=s(S_FILEPATH))

def page_rows(d, pi):
    """Yield heap offsets of present rows on page pi, via the end-of-page row index."""
    base = pi*PAGE
    if base+0x28 > len(d): return
    ptype   = struct.unpack_from('<I', d, base+0x08)[0]
    if d[base+0x1b] & 0x40: return                             # an index page (page_flags 0x64): no rows
    # the row slots to walk: the low 13 bits of the little-endian bytes 0x18-0x1a (crate-digger num_row_offsets; the
    # high 11 bits count the rows present). The old rule took the u16 at 0x22 when it exceeded the byte at 0x18: on the export's
    # 284-slot pages it read 283 (the last slot lost, five pages) or 175 (109 slots lost, one page): 114 entries (Addendum 57).
    num_rows = (d[base+0x18] | d[base+0x19] << 8 | d[base+0x1a] << 16) & 0x1fff
    heap = base + 0x28
    ngroups = (num_rows + 15)//16
    for g in range(ngroups):
        gend = base + PAGE - g*0x24                            # group g ends here (crate-digger row_group)
        if gend - 0x24 < heap: break                           # a count past what the page holds (a corrupt page)
        flags = struct.unpack_from('<H', d, gend-4)[0]         # presence bitmask
        for r in range(16):
            idx = g*16 + r
            if idx >= num_rows: break
            if not (flags & (1 << r)): continue
            ofs = struct.unpack_from('<H', d, gend-6-2*r)[0]   # offsets run backwards from the end
            yield heap + ofs, ptype

def walk_table(d, first_page):
    """Follow the next_page chain from first_page, yielding (rowpos, ptype)."""
    seen=set(); pi=first_page
    while pi and pi not in seen and pi*PAGE < len(d):
        seen.add(pi)
        nextp = struct.unpack_from('<I', d, pi*PAGE+0x0c)[0]
        for rp,pt in page_rows(d, pi): yield rp, pt
        pi = nextp

def main(path, out=None):
    d = open(path, 'rb').read()
    _,lenpage,numtab = struct.unpack_from('<III', d, 0)
    # table directory @0x1c: (type,empty,first,last) x numtab
    first_tracks=None; first_entries=None
    off=0x1c
    for _ in range(numtab):
        ttype,_e,first,last = struct.unpack_from('<4I', d, off); off+=16
        if ttype==0: first_tracks=first
        if ttype==8: first_entries=first                       # playlist_entries: entry_index, track_id, playlist_id (u32 each)
    if first_tracks is None:
        print("no tracks table"); return
    entries = 0
    if first_entries is not None:
        for rp,pt in walk_table(d, first_entries):
            if rp + 12 <= (rp // PAGE + 1) * PAGE: entries += 1
    tracks=[]
    for rp,pt in walk_table(d, first_tracks):
        try:
            t=parse_track_row(d, rp)
            if t['id'] and (t['file_path'] or t['title']) and 0 < t['bpm'] < 1000:
                tracks.append(t)
        except Exception:
            pass
    # de-dup by id
    seen={}; 
    for t in tracks: seen.setdefault(t['id'], t)
    tracks=list(seen.values())
    print(f"parsed {len(tracks)} tracks, {entries} playlist entries")
    for t in sorted(tracks, key=lambda x:x['id'])[:12]:
        print(f"  id={t['id']:>5}  bpm={t['bpm']:6.2f}  dur={t['duration']:>4}s  "
              f"title={t['title']!r}")
        print(f"         audio: {t['file_path']}")
        print(f"         anlz : {t['analyze_path']}")
    if out:
        with open(out, 'w') as f: json.dump(tracks, f, indent=1)

if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) == 3 and a[1] == "--json": main(a[0], a[2])
    elif len(a) == 1: main(a[0])
    else: sys.exit("usage: pdb_read.py export.pdb [--json OUT.json]")

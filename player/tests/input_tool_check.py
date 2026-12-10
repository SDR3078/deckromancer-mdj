#!/usr/bin/env python3
"""input_tool_check.py — mdj_input_test (onbox/mdj_input_test.c, the bring-up tool BRINGUP §6a step 3a asks the owner to run and
send) fed a file of 43-byte /dev/keyb records instead of the device; it opens any path and stops at a short read.
Addendum 58 review F23: the tool printed a "down" line on every change of a held button's word (the driver re-latches the
reading every 30 ms) and the whole record for every read while anything was held (the driver's read never sleeps). Now it
prints one line per press, one at its release with the lowest and highest reading, and the record only when it changes, or
carries a jog or browse delta (each one printed, so the printed jog= values sum to the motion: step 4's JOG= count).

    python3 -I tests/input_tool_check.py WORKDIR TOOL [TOOL ARGS...]      e.g.  ... /tmp/w qemu-arm-static mdj_input_test.armv5

Writes WORKDIR/input_records.bin, runs TOOL ... FILE (and with -u 0x15), prints a line per check; exit code = failures.
The scenario, in records (the driver's layout: three ladder words, the fader, the browse delta, EJECT/SHIFT/touch levels at
30/32/34, the knobs at 36-39, the jog delta at 41; 18-29 and 40 are never written by the driver, so they are filled with
changing garbage here, and the knobs jitter: neither may print anything)."""
import os, random, re, struct, subprocess, sys

NONE = 0xFFFFFFFF
random.seed(58)
recs = []          # (bytes, note)

def rec(w=(NONE, NONE, NONE), pitch=0, rot=0, eject=1, shift=1, touch=0, jog=0):
    b = bytearray(43)
    b[0:12] = struct.pack('<III', *w)
    b[12:16] = struct.pack('<i', pitch)
    b[16:18] = struct.pack('<h', rot)
    b[18:30] = bytes(random.randrange(256) for _ in range(12))          # never written by the driver: kernel-stack garbage
    b[30:32] = struct.pack('<H', eject); b[32:34] = struct.pack('<H', shift); b[34:36] = struct.pack('<H', touch)
    k = 100 + random.randrange(2)                                       # the knobs jitter by a count
    b[36] = k; b[37] = k; b[38] = 50; b[39] = k
    b[40] = random.randrange(256)
    b[41:43] = struct.pack('<h', jog)
    recs.append(bytes(b))

expect_raw = 0     # record lines the scenario must produce, segment by segment
# 1. idle: only the first record is printed
for _ in range(50): rec()
expect_raw += 1
# 2. HOT1 (bank 0 at 1835) held for 300 reads, the driver re-latching every 30 with the newest sample (+-3 counts)
vals = [1835 + random.randint(-3, 3) for _ in range(10)]
for v in vals:
    for _ in range(30): rec(((0 << 16) | v, NONE, NONE))
expect_raw += 1 + sum(1 for a, b in zip(vals, vals[1:]) if a != b) + 1   # the press, each re-latch that changed the word, the release
for _ in range(50): rec()
# 3. bank 2 at 400 (no default names it) and bank 2 at 805 (LOOP IN on the MDJ-900, nothing on the MDJ-500), 100 reads each
for adc in (400, 805):
    for _ in range(100): rec((NONE, NONE, (2 << 16) | adc))
    for _ in range(20): rec()
    expect_raw += 2
# 4. the jog turned: deltas on some reads, zeros between, two equal deltas in a row among them
jog = [0, 1, 0, 0, 1, 1, 0, 2, 0, -1, 0, 0, 3, 3, 0, 1] * 12
for j in jog: rec(jog=j)
for _ in range(10): rec()
jog_sum = sum(jog); jog_nonzero = sum(1 for j in jog if j)
expect_raw += jog_nonzero
# 5. SHIFT held for 100 reads (level 0): its press and its release, not 100 lines
for _ in range(100): rec(shift=0)
for _ in range(10): rec()
expect_raw += 2
# 6. the fader moved one step every 10 reads from 0 to +7, then left there (PITCH= needs the resting value)
for p in range(1, 8):
    for _ in range(10): rec(pitch=p)
for _ in range(100): rec(pitch=7)
expect_raw += 7
# 7. a word in bank 1's place tagged bank 0: one line saying so
for _ in range(20): rec((NONE, 0x0000072B, NONE), pitch=7)
for _ in range(10): rec(pitch=7)
expect_raw += 2
# 8. bank 1 at 540 still held when the file ends
for _ in range(30): rec((NONE, (1 << 16) | 540, NONE), pitch=7)
expect_raw += 1

def main():
    if len(sys.argv) < 3:
        print(__doc__); return 2
    work, tool = sys.argv[1], sys.argv[2:]
    path = os.path.join(work, 'input_records.bin')
    with open(path, 'wb') as f:
        f.write(b''.join(recs))
    fails = 0
    def check(ok, what):
        nonlocal fails
        print(('  ok   ' if ok else '  FAIL ') + what)
        fails += 0 if ok else 1
    runs = {}
    for unit in (None, '0x15'):
        args = tool + ([path] if unit is None else ['-u', unit, path])
        p = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
        runs[unit] = (p.returncode, p.stdout.decode('utf-8', 'replace').splitlines())
    rc, out = runs[None]
    check(rc == 0 and out and out[-1] == 'records: %d' % len(recs), 'every record read, then "records: %d" (rc %d, last line %r)' % (len(recs), rc, out[-1] if out else ''))
    downs = [l for l in out if ' ladder: ' in l and ' down (' in l]
    rels = [l for l in out if ' ladder: ' in l and ' released ' in l]
    raw = [l for l in out if ' keys=' in l and ' raw=' in l]
    hot1 = [l for l in downs if 'bank 0 adc ' in l]
    check(len(hot1) == 1 and hot1[0].endswith('down (HOT1)') and ('adc %d ' % vals[0]) in hot1[0],
          'HOT1 held through 10 re-latches: one "down" line, with the first reading (%d lines: %s)' % (len(hot1), hot1[:3]))
    r0 = [l for l in rels if 'bank 0 released' in l]
    check(len(r0) == 1 and r0[0].endswith('released (adc %d..%d while down)' % (min(vals), max(vals))),
          'its release: one line with the lowest and highest reading, %d..%d (%s)' % (min(vals), max(vals), r0))
    b2 = [l for l in downs if 'bank 2 adc ' in l]
    check(len(b2) == 2 and b2[0].endswith('bank 2 adc 400 down (not mapped: NAME=B2:400 in MDJ_KEYMAP.txt)') and b2[1].endswith('bank 2 adc 805 down (LOOP_IN)'),
          'bank 2 at 400: "not mapped" with the line to write; at 805: LOOP_IN, the MDJ-900 default (%s)' % b2)
    check(sum(1 for l in rels if 'bank 2 released (adc 400..400 while down)' in l or 'bank 2 released (adc 805..805 while down)' in l) == 2,
          'each of those released once')
    jl = [l for l in raw if not re.search(r' jog=\+0 ', l)]
    js = sum(int(re.search(r' jog=([+-]\d+) ', l).group(1)) for l in raw)
    check(len(jl) == jog_nonzero and js == jog_sum,
          'every read with a jog delta printed, equal ones in a row too: %d lines summing to %+d (got %d, %+d)' % (jog_nonzero, jog_sum, len(jl), js))
    sh = [l for l in raw if ' shift=0 ' in l]
    check(len(sh) == 1, 'SHIFT held for 100 reads: one record at the press (and one at the release), not one a read (%d)' % len(sh))
    pl = [int(re.search(r' pitch=([+-]\d+) ', l).group(1)) for l in raw]
    steps = [v for a, v in zip([0] + pl, pl) if v != a]
    check(steps == [1, 2, 3, 4, 5, 6, 7], 'the fader: each of its 7 steps printed, +7, the resting value, last (%s)' % steps)
    tag = [l for l in out if 'word 0000072b (not bank<<16|adc)' in l]
    check(len(tag) == 1 and 'bank 1 word' in tag[0], 'a word with another bank\'s tag: one line saying so (%d)' % len(tag))
    check(any(l == 'ladder: bank 1 still down at the end (adc 540..540)' for l in out), 'a press still down at the end of the file is said so')
    check(len(downs) == 4 and len(rels) == 3, 'four presses, four "down" lines; three released (%d, %d)' % (len(downs), len(rels)))
    check(len(raw) == expect_raw, 'records printed: %d, each one a change or a delta, none for the garbage bytes 18-29/40 or the jittering knobs (got %d)' % (expect_raw, len(raw)))
    check(not any(l.startswith('[') and ' ladder: ' not in l and ' keys=' not in l for l in out), 'no other kind of line')
    # a roll: HOT1 (bank 0 at 1835) straight to HOT2 (1585), no idle record between (the latched word just changes): two presses,
    # each with its own down and release lines and readings (second review S12: one press "adc 1585..1835 while down", whose middle
    # BRINGUP's calibration would have taken as a centre that is no button)
    roll = []
    for w, n in ((NONE, 5), ((0 << 16) | 1835, 40), ((0 << 16) | 1585, 40), (NONE, 10)):
        for _ in range(n): b = bytearray(43); b[0:12] = struct.pack('<III', w, NONE, NONE); b[30:32] = b[32:34] = struct.pack('<H', 1); roll.append(bytes(b))
    rpath = os.path.join(work, 'input_roll.bin')
    with open(rpath, 'wb') as f: f.write(b''.join(roll))
    pr = subprocess.run(tool + [rpath], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120); ro = pr.stdout.decode('utf-8', 'replace').splitlines()
    rd = [l for l in ro if ' ladder: ' in l and ' down (' in l]; rr = [l for l in ro if ' ladder: ' in l and ' released ' in l]
    check(pr.returncode == 0 and len(rd) == 2 and rd[0].endswith('bank 0 adc 1835 down (HOT1)') and rd[1].endswith('bank 0 adc 1585 down (HOT2)')
          and len(rr) == 2 and rr[0].endswith('released (adc 1835..1835 while down)') and rr[1].endswith('released (adc 1585..1585 while down)'),
          'a roll from HOT1 to HOT2 with no idle record between: two presses, two releases, each with its own reading (%s, %s)' % (rd, rr))
    os.remove(rpath)
    # one press whose first latched reading is 49 counts off the settled one (the driver's agreement band: §1.8): still one press,
    # one down line at the first reading, one release with the whole range (the third review: a split at 49 printed it as two)
    edge = []
    for w, n in ((NONE, 5), ((0 << 16) | 1786, 1), ((0 << 16) | 1833, 20), ((0 << 16) | 1838, 20), (NONE, 10)):
        for _ in range(n): b = bytearray(43); b[0:12] = struct.pack('<III', w, NONE, NONE); b[30:32] = b[32:34] = struct.pack('<H', 1); edge.append(bytes(b))
    epath = os.path.join(work, 'input_edge.bin')
    with open(epath, 'wb') as f: f.write(b''.join(edge))
    pe = subprocess.run(tool + [epath], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120); eo = pe.stdout.decode('utf-8', 'replace').splitlines()
    ed = [l for l in eo if ' ladder: ' in l and ' down (' in l]; er = [l for l in eo if ' ladder: ' in l and ' released ' in l]
    check(pe.returncode == 0 and len(ed) == 1 and ed[0].endswith('bank 0 adc 1786 down (not mapped: NAME=B0:1786 in MDJ_KEYMAP.txt)')
          and len(er) == 1 and er[0].endswith('released (adc 1786..1838 while down)'),
          'a first reading 49 counts off the settled one: one press, its release with the whole range (%s, %s)' % (ed, er))
    os.remove(epath)
    rc5, out5 = runs['0x15']
    d5 = [l for l in out5 if ' down (' in l]
    check(rc5 == 0 and len(d5) == 4 and any(l.endswith('bank 2 adc 805 down (not mapped: NAME=B2:805 in MDJ_KEYMAP.txt)') for l in d5) and any(l.endswith('down (HOT1)') for l in d5),
          '-u 0x15 (the MDJ-500): bank 2 at 805 is not mapped there, HOT1 is')
    os.remove(path)
    print('%s: %d failure(s)' % ('PASSED' if not fails else 'FAILED', fails))
    return fails

if __name__ == '__main__':
    sys.exit(main())

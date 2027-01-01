#!/usr/bin/env python3
"""mdj_framerec.py — read the per-frame record's file (test player 6f; player/src/dj/mdj_framerec.h; FINDINGS Addendum 85; DECISIONS Q200, Q203).

On the unit, `: > /tmp/mdj_framerec` starts a recording and removing the file stops it; the player then writes /tmp/mdj_framerec.bin (RAM),
which `tools/mdj_net.py get /tmp/mdj_framerec.bin` fetches. This prints the file's header, the frames under each urgency rule (and the window's
underruns under each: the dropouts a rule's smoother screen may have cost, test player 6f's check, low 3), and for each
far jump — the deck's jump counter moving with a re-centre of the window within the next 0.5 s (a pre-roll copied into the window is one) —
its rule, whether the pre-roll was copied, the frames in its first 2 s and its first 6 s, the frames over 50, 100 and 200 ms (a frame's
time: from the start of the frame before it to its own start), the longest, and for each slow frame (over 50 ms) what overlapped it: the
decoder urgent at its start and its end, the decoder's steps, their time and the part spent reading the stick, its last step's kind, the
audio thread's renders and its longest, the window's underruns, the seconds decoded ahead and behind, the platter touched or coasting, the
clock's rate, keylock; and its checkpoints (the detail waveform, the overview and the drawing done, from the frame's start; and its first
store to its flip). Since test player 6f2 (DECISIONS Q215, Q217) a frame also counts the renders the silent stop held silent (backwards at the
window's edge), shown under each rule and in a slow frame; and the once-a-second counts also hold the 1 ms reader's and the audio thread's own
(each flagged when its thread runs; a file of 6f's has neither). --csv writes every frame record as a line, --seconds lists the threads'
once-a-second counts.
Control data only (no audio, no names).
  usage: mdj_framerec.py FILE [--csv OUT.csv] [--seconds]
Exit 0, or 1 when the file is not one (its magic, sizes or length wrong); 2 for a usage error. Reads the file only; writes only the --csv
file it is given."""
import struct, sys

HDR, REC = 64, 64
STEP = {0: "idle", 1: "a forward decode", 2: "a back-fill", 3: "a re-centre", 4: "a pre-roll copied into the window", 5: "a pre-roll from its point",
        6: "a piece of a pre-roll's 4 s before its point", 7: "a pre-roll's 4 s before its point copied from the window", 8: "the slip shadow's pre-roll"}
FIELDS = ("t", "kind", "flags", "rule", "step", "since", "flip", "detail", "overview", "drawn", "steps", "renders", "dec_us", "io_us",
          "render_max_us", "ahead_cs", "behind_cs", "underruns", "recentres", "jump", "rate", "copies", "stops")
NONE = 0xffffffff

def read(path):
    """(header dict, frames, seconds): the records as dicts in the file's order (oldest first); ValueError when it is not the recorder's"""
    with open(path, "rb") as f: b = f.read()
    if len(b) < HDR or b[:8] != b"MDJFRAM1": raise ValueError("not a frame recording (no MDJFRAM1 header)")
    hsize, rsize, n, flags, lost, cap, unit = struct.unpack_from("<IIIIIII", b, 8)
    t0, = struct.unpack_from("<q", b, 40)
    if hsize != HDR or rsize != REC or len(b) != HDR + REC * n: raise ValueError("sizes do not add up (%d records in %d bytes)" % (n, len(b)))
    h = dict(records=n, wrapped=bool(flags & 1), lost=lost, cap=cap, unit=unit, t0_us=t0)
    frames, seconds = [], []
    for i in range(n):
        v = struct.unpack_from("<IBBBBIIIIIHHIIIHHHHIiHH", b, HDR + REC * i)
        r = dict(zip(FIELDS, v))
        if r["kind"] == 0: frames.append(r)
        elif r["kind"] == 1:
            w = struct.unpack_from("<IBB2x14I", b, HDR + REC * i)   # (the record's words from 8 on)
            seconds.append(dict(t=w[0], flags=w[2], main_nivcsw=w[3], main_nvcsw=w[4], main_cpu_ms=w[5], dec_nivcsw=w[6], dec_nvcsw=w[7], dec_cpu_ms=w[9],
                                rd_nivcsw=w[10], rd_nvcsw=w[11], rd_cpu_ms=w[12], au_nivcsw=w[13], au_nvcsw=w[14], au_cpu_ms=w[15]))
        else: raise ValueError("record %d is of an unknown kind (%d)" % (i, r["kind"]))
    return h, frames, seconds

def rule(r): return chr(r["rule"]) if 32 < r["rule"] < 127 else "?"
def ms(us): return us / 1000.0
def far_jumps(frames):
    """each far jump: the index of the first frame drawn after the deck's jump counter moved, when the window's re-centre counter moves by the
    frames drawn up to 0.5 s after it; with whether a pre-roll was copied (its copy counter moved then too)"""
    out = []
    for i in range(1, len(frames)):
        a, b = frames[i - 1], frames[i]
        if not (b["flags"] & 64 and a["flags"] & 64) or b["jump"] == a["jump"]: continue
        rc, cp = a["recentres"], a["copies"]
        for j in range(i, len(frames)):
            if frames[j]["t"] - b["t"] > 500000: break
            if frames[j]["recentres"] != rc:
                out.append((i, frames[j]["copies"] != cp)); break
    return out

def slow_text(r):
    f = r["flags"]
    urg = {0: "not urgent", 1: "urgent at its start", 2: "urgent at its end", 3: "urgent at its start and end"}[f & 3]
    deck = "playing" if f & 32 else "paused"
    if f & 4: deck += ", the platter touched"
    if f & 8: deck += ", the platter coasting"
    if f & 16: deck += ", keylock"
    ck = "; drawn: detail %s, overview %s, done %.1f ms, first store to flip %.1f ms" % (
        "-" if r["detail"] == NONE else "%.1f ms" % ms(r["detail"]), "-" if r["overview"] == NONE else "%.1f ms" % ms(r["overview"]), ms(r["drawn"]), ms(r["flip"]))
    return ("decoder %s, %d steps (%.1f ms, %.1f ms reading the stick), the last %s, %.2f s ahead and %.2f s behind; %d renders (the longest %.1f ms), "
            "%d underruns%s; %s, rate %+.2fx%s" % (urg, r["steps"], ms(r["dec_us"]), ms(r["io_us"]), STEP.get(r["step"], "kind %d" % r["step"]),
                                                  r["ahead_cs"] / 100.0, r["behind_cs"] / 100.0, r["renders"], ms(r["render_max_us"]), r["underruns"],
                                                  ", %d held by the silent stop" % r["stops"] if r["stops"] else "", deck, r["rate"] / 65536.0, ck))

def summary(h, frames, seconds):
    out = ["file: unit type 0x%02x, %d records (%d frames, %d once-a-second), a ring of %d%s" %
           (h["unit"], h["records"], len(frames), len(seconds), h["cap"], ", FULL: the oldest %d overwritten" % h["lost"] if h["wrapped"] else "")]
    if len(frames) > 1:
        dur = (frames[-1]["t"] - frames[0]["t"]) / 1e6
        out.append("frames: %d over %.3f s, %.1f a second; the longest %.1f ms" % (len(frames), dur, (len(frames) - 1) / dur if dur > 0 else 0.0,
                                                                                 ms(max(r["since"] for r in frames[1:]))))
    for rl in sorted(set(rule(r) for r in frames)):
        fs = [r for r in frames if rule(r) == rl]
        uf = sum(1 for r in fs if r["underruns"]); sf = sum(1 for r in fs if r["stops"])
        out.append("rule %s: %d frames, over 50/100/200 ms: %d/%d/%d; the window's underruns %d, in %d frame%s; renders held by the silent stop %d, in %d frame%s" % (
                   rl, len(fs), sum(r["since"] > 50000 for r in fs), sum(r["since"] > 100000 for r in fs), sum(r["since"] > 200000 for r in fs),
                   sum(r["underruns"] for r in fs), uf, "" if uf == 1 else "s", sum(r["stops"] for r in fs), sf, "" if sf == 1 else "s"))
    for k, (i, copied) in enumerate(far_jumps(frames), 1):
        t0 = frames[i]["t"]; w2 = [r for r in frames[i:] if r["t"] - t0 < 2000000]; w6 = [r for r in frames[i:] if r["t"] - t0 < 6000000]
        longest = max(w6, key=lambda r: r["since"])
        out.append("far jump %d at %.3f s (rule %s; %s): the first 2 s %d frames, the first 6 s %d; over 50/100/200 ms: %d/%d/%d; the longest %.1f ms at %.3f s" %
                   (k, t0 / 1e6, rule(frames[i]), "the pre-roll copied" if copied else "a re-centre", len(w2), len(w6), sum(r["since"] > 50000 for r in w6),
                    sum(r["since"] > 100000 for r in w6), sum(r["since"] > 200000 for r in w6), ms(longest["since"]), longest["t"] / 1e6))
        for r in w6:
            if r["since"] > 50000: out.append("  slow frame at %.3f s, %.1f ms: %s" % (r["t"] / 1e6, ms(r["since"]), slow_text(r)))
    return out

def main(argv):
    if len(argv) < 2 or argv[1].startswith("-"): print("usage: mdj_framerec.py FILE [--csv OUT.csv] [--seconds]"); return 2
    try: h, frames, seconds = read(argv[1])
    except (OSError, ValueError) as e: print("mdj_framerec: %s: %s" % (argv[1], e)); return 1
    for l in summary(h, frames, seconds): print(l)
    if "--seconds" in argv:
        for a, b in zip(seconds, seconds[1:]):
            dt = (b["t"] - a["t"]) / 1e6 or 1.0
            if b["dec_cpu_ms"] < a["dec_cpu_ms"] or b["dec_nvcsw"] < a["dec_nvcsw"]: dec = "the decoder's thread new (a track loaded): its counts from 0"
            else: dec = "the decoder %d and %d, %.0f %%" % (b["dec_nivcsw"] - a["dec_nivcsw"], b["dec_nvcsw"] - a["dec_nvcsw"], (b["dec_cpu_ms"] - a["dec_cpu_ms"]) / 10.0 / dt)
            more = ""   # (test player 6f2: the 1 ms reader's and the audio thread's own, when the thread runs)
            for f, k, who in ((1, "rd", "the 1 ms reader"), (2, "au", "the audio thread")):
                if not a["flags"] & b["flags"] & f: continue
                if b[k + "_cpu_ms"] < a[k + "_cpu_ms"] or b[k + "_nvcsw"] < a[k + "_nvcsw"]: more += "; %s's thread new: its counts from 0" % who
                else: more += "; %s %d and %d, %.0f %%" % (who, b[k + "_nivcsw"] - a[k + "_nivcsw"], b[k + "_nvcsw"] - a[k + "_nvcsw"], (b[k + "_cpu_ms"] - a[k + "_cpu_ms"]) / 10.0 / dt)
            print("second at %.3f s: the main loop %d involuntary and %d voluntary switches, %.0f %% of the CPU; %s%s" %
                  (b["t"] / 1e6, b["main_nivcsw"] - a["main_nivcsw"], b["main_nvcsw"] - a["main_nvcsw"], (b["main_cpu_ms"] - a["main_cpu_ms"]) / 10.0 / dt, dec, more))
    if "--csv" in argv:
        i = argv.index("--csv")
        if i + 1 >= len(argv): print("usage: mdj_framerec.py FILE [--csv OUT.csv] [--seconds]"); return 2
        try:
            with open(argv[i + 1], "w") as o:
                o.write(",".join(FIELDS) + "\n")   # (since test player 6f2 the silent stop's count last)
                for r in frames: o.write(",".join(str(r[k]) for k in FIELDS) + "\n")
        except OSError as e: print("mdj_framerec: %s: %s" % (argv[i + 1], e)); return 1
    return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv))

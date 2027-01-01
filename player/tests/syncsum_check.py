#!/usr/bin/env python3
"""syncsum_check.py — the line that says every ten seconds how well we follow the master (src/dj/mdj_syncsum.h; FINDINGS Addendum 100 §8).

It reads the log of tests/testdata/sim_syncsum.txt as verify.sh runs it: BEAT SYNC to the sim's player 2 (130.00 BPM, master), its beat packets up to
6 ms late (PEERJITTER) until 19 s and on time after, our track 128.00 BPM on a synthetic stick (tests/synth_stick.py --tracks 9 --long 40).

CHANGED ON PURPOSE by test player 6l, with the line itself, for a review of its own. Until then the line gave each packet's lateness against a straight
line through them (test player 6k, FINDINGS Addenda 98 §5 and 99); now it gives them against the beat clock the deck follows, and says how long the
master's beats really are. Changed once more after its review (Addendum 100 §16, L2): two packets of one beat are one witness, here as in the player.

The sim says of each beat it sends how late it is ("sim: peer: beat N sent X us late"). This checker puts those beats through its own version of the
beat clock (the rules of src/dj/mdj_beatclk.h, written again in Python) and wants the same figures in the line. Checks:
  * three lines, one every 10 s from SYNC (1 s) to the end (33 s), each nothing but its fixed words, the master's player number and name (the sim's PEER
    CDJ) and figures: no library information;
  * the first (SYNC pressed): the deck skips onto the beat (release A65, DECISIONS Q309), so our beat is within 5 ms of the clock from the first pass on that
    counts, and the correction is the hold's (1.5 % at most);
  * the second (the packets up to 6 ms late): 20 to 24 packets, none missed, our beat within 2.5 ms of the clock;
  * its lateness by classes, the earliest and the latest, the length, the moves, the jumps and the roughness: those of the beats as sent, replayed;
  * its correction: never over 0.25 % (A62's law answered such packets with up to 1.5 %), the match +1.56 %, the master a rough one;
  * the third (the packets on time): replayed as the second; not one late; our beat within 1 ms rms, the correction within 0.1 %.
    python3 -I tests/syncsum_check.py SIM_LOG        prints a line per check; exit code = failures
"""
import re
import sys

NUMBER = r"([-+]?\d+(?:\.\d+)?)"
LINE = re.compile(
    r"^sync: following player 2 \(PEER CDJ\), 10 s: " + NUMBER + " packets, " + NUMBER + r" beat\(s\) missed; "
    "against our clock of its beat " + NUMBER + " over 0.5 ms early, " + NUMBER + " within 0.5, " + NUMBER + " to 1, " + NUMBER + " to 2, "
    + NUMBER + " to 5, " + NUMBER + r" later \(" + NUMBER + r"\.\." + NUMBER + r" ms\); "
    "its beats " + NUMBER + r" % off the stated length \(over " + NUMBER + r"\); "
    "the clock moved " + NUMBER + ", jumped " + NUMBER + r", the master (rough|punctual) \(" + NUMBER + r"\); "
    "our beat against the clock " + NUMBER + r"\.\." + NUMBER + " ms, rms " + NUMBER + "; "
    "the correction " + NUMBER + r"\.\." + NUMBER + " %, the match " + NUMBER + " %$")
FIELDS = ("packets missed early on to1 to2 to5 later earliest latest length over moved jumped kind rough least most rms corr_least corr_most match").split()
BEAT = re.compile(r"^sim: peer: beat (-?\d+) sent (\d+) us late$")
SPACING = 6000000000 // 13000                    # the sim's beats at 130.00 BPM, us
STATED = (6000000000 + 13000 // 2) // 13000      # a beat at 130.00 BPM as the player's clock has it


def toward_zero(a, b):
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b >= 0) else -q


class Clock:
    """The rules of src/dj/mdj_beatclk.h for one stated tempo, written from its comments."""

    def __init__(self):
        self.n = 0
        self.rough = 100
        self.before = []

    def packet(self, at):
        """what the packet did ('started', 'averaged', 'moved', 'doubted', 'jumped'; 'nothing': the beat of the packet before it once more), and how
        late it was"""
        if self.n == 0 or at - self.beat < -(STATED // 2) or at - self.beat > 32 * STATED:
            self.beat, self.n, self.before, self.jump, self.last = at, 1, [], None, at
            return 'started', 0
        self.beat += (at - self.beat + STATED // 2) // STATED * STATED
        late = at - self.beat
        near = 2000 if self.rough >= 40 else 1000
        gap = at - self.last
        if gap < STATED // 2:
            if abs(late) <= near:
                self.jump = None
            return 'nothing', late
        self.last = at
        maybe_older = late < -near and gap > STATED * 3 // 2 and self.n >= 4
        if abs(late) >= 25000 or maybe_older:
            return self.far(late), late
        self.jump = None
        if self.n < 4:
            self.n += 1
            self.move(late, late if late < 0 else late // self.n)
            return 'averaged', late
        return self.known(late), late

    def far(self, late):
        if self.jump is not None:
            apart = late - self.jump
            if apart > STATED // 2:
                apart -= STATED
            if apart < -(STATED // 2):
                apart += STATED
            if abs(apart) < 10000:
                self.beat += late if apart < 0 else late - apart
                self.n, self.before, self.jump = 2, [], None
                return 'jumped'
        self.jump, self.before = late, []
        return 'doubted'

    def known(self, late):
        rough = self.rough >= 40
        near = 2000 if rough else 1000
        self.n = min(self.n + 1, 8)
        by = toward_zero(max(-near, min(near, late)), self.n)
        did = 'averaged'
        if late < -near:
            by += late + near
            did = 'moved'
        elif late > near:
            did = 'doubted'
            others = self.before[:2 if rough else 1]
            least = min([late] + others) if len(others) == (2 if rough else 1) else 0
            if least > near:
                by += (least - near) // 2 if rough else least - near
                did = 'moved'
        if late <= 1500 and self.before and self.before[0] > 1500:
            self.rough = min(200, self.rough + 24)
        elif self.rough:
            self.rough -= 1
        self.move(late, by)
        return did

    def move(self, late, by):
        self.beat += by
        self.before = [late - by] + [x - by for x in self.before[:1]]


class Window:
    """What the line should say of the packets of its ten seconds. A packet goes on with the run of the one before it when it came one or more whole
    beats after it, give or take 25 ms; else it begins a run. (The sim sends one beat twice, where its jitter ends: the copy counts nowhere)"""

    def __init__(self):
        self.count = dict.fromkeys('packets missed early on to1 to2 to5 later moved jumped'.split(), 0)
        self.lates = []
        self.runs = []

    def packet(self, at, before, did, late):
        n = self.count
        n['packets'] += 1
        n['moved'] += did == 'moved'
        n['jumped'] += did == 'jumped'
        if did not in ('started', 'jumped'):
            self.lates.append(late)
            for name, most in (('early', -501), ('on', 500), ('to1', 1000), ('to2', 2000), ('to5', 5000), ('later', 10 ** 9)):
                if late <= most:
                    n[name] += 1
                    break
        beats = round((at - before) / STATED) if before is not None else 0
        fits = beats >= 1 and abs(at - before - beats * STATED) < 25000
        if fits:
            n['missed'] += beats - 1
        if fits and self.runs:
            k, u = self.runs[-1][-1]
            self.runs[-1].append((k + beats, u + at - before - beats * STATED))
        else:
            self.runs.append([(0, 0)])

    def length(self):
        """the least squares slope of the distances from the stated beats of the longest run's packets, in % of a beat; and that run's beats"""
        run = max(self.runs, key=len)
        n = len(run)
        mean_k = sum(k for k, _ in run) / n
        mean_u = sum(u for _, u in run) / n
        slope = sum((k - mean_k) * (u - mean_u) for k, u in run) / sum((k - mean_k) ** 2 for k, _ in run)
        return slope / STATED * 100, run[-1][0]


def windows(log):
    """the lines of the log as dicts (None: not the line's form), and beside each what the beats sent before it should give"""
    clock, window, before = Clock(), Window(), None
    said, wanted, texts = [], [], []
    for text in log:
        beat = BEAT.match(text)
        if beat:
            at = int(beat.group(1)) * SPACING + int(beat.group(2))
            did, late = clock.packet(at)
            if did != 'nothing':
                window.packet(at, before, did, late)
                before = at
        if not (text.startswith('sync: following ') and ', 10 s: ' in text):
            continue
        m = LINE.match(text)
        said.append(dict(zip(FIELDS, (x if x in ('rough', 'punctual') else float(x) for x in m.groups()))) if m else None)
        texts.append(text)
        want = dict(window.count)
        want['earliest'], want['latest'] = min(window.lates) / 1000, max(window.lates) / 1000
        want['length'], want['over'] = window.length()
        want['rough'] = clock.rough
        want['kind'] = 'rough' if clock.rough >= 40 else 'punctual'
        wanted.append(want)
        window = Window()
    return said, wanted, texts


def same(said, want):
    """the names of the figures that differ (a printed figure within half its last digit)"""
    digits = {'earliest': 0.0501, 'latest': 0.0501, 'length': 0.000501}
    return ['%s: said %s, sent %s' % (k, said[k], want[k]) for k in want
            if (said[k] != want[k] if isinstance(want[k], str) else abs(said[k] - want[k]) > digits.get(k, 0))]


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    log = open(sys.argv[1], encoding='utf-8', errors='replace').read().splitlines()
    fails = 0

    def check(ok, what):
        nonlocal fails
        print(('  ok   ' if ok else '  FAIL ') + what)
        fails += not ok

    said, wanted, texts = windows(log)
    whole = len(said) == 3 and all(said)
    check(whole, 'three lines while following, one every 10 s, each its fixed words, the master\'s number and name, and figures (%d lines%s)'
          % (len(said), ''.join('; not of the form: ' + t for t, s in zip(texts, said) if not s)))
    if not whole:
        print('FAILED: %d failure(s)' % (fails + 5))
        return fails + 5
    a, b, c = said
    check(-5 < a['least'] <= a['most'] < 5 and max(-a['corr_least'], a['corr_most']) <= 1.5,
          'the first (SYNC pressed, the skip): our beat %+.1f..%+.1f ms from the master\'s, the correction %+.2f..%+.2f %%' % (a['least'], a['most'], a['corr_least'], a['corr_most']))
    check(20 <= b['packets'] <= 24 and b['missed'] == 0 and max(-b['least'], b['most']) <= 2.5,
          'the second (the packets up to 6 ms late): %d of them, %d missed; our beat %+.1f..%+.1f ms from the clock' % (b['packets'], b['missed'], b['least'], b['most']))
    differ = same(b, wanted[1])
    check(not differ and b['latest'] - b['earliest'] >= 3,
          'its packets, %d/%d/%d/%d/%d/%d by lateness, %+.1f..%+.1f ms, the beats %+.3f %% off, moved %d, jumped %d, %s (%d): %s'
          % (b['early'], b['on'], b['to1'], b['to2'], b['to5'], b['later'], b['earliest'], b['latest'], b['length'], b['moved'], b['jumped'], b['kind'], b['rough'],
             'as the beats were sent' if not differ else '; '.join(differ)))
    check(-0.25 <= b['corr_least'] and b['corr_most'] <= 0.25 and b['corr_least'] < b['corr_most'] and abs(b['match'] - 1.56) < 0.011 and b['kind'] == 'rough',
          'its correction %+.2f..%+.2f %% (A62\'s law: up to 1.5 for such packets), the match %+.2f %%' % (b['corr_least'], b['corr_most'], b['match']))
    differ = same(c, wanted[2])
    check(not differ and c['to2'] + c['to5'] + c['later'] == 0 and c['rms'] <= 1 and -0.1 <= c['corr_least'] and c['corr_most'] <= 0.1,
          'the third (the packets on time): %d/%d/%d/%d/%d/%d, %+.1f..%+.1f ms, the beats %+.3f %% off: %s; our beat %.2f ms rms, the correction %+.2f..%+.2f %%'
          % (c['early'], c['on'], c['to1'], c['to2'], c['to5'], c['later'], c['earliest'], c['latest'], c['length'],
             'as the beats were sent' if not differ else '; '.join(differ), c['rms'], c['corr_least'], c['corr_most']))
    print('%s: %d failure(s)' % ('PASSED' if not fails else 'FAILED', fails))
    return fails


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""sync_faults.py — the sync's tests, tested: each part of the sync taken out by itself, and the test that must notice (test player 6l, FINDINGS
Addendum 100 §11).

    python3 -I tests/sync_faults.py WORK_DIR [NAME...]        from player/; all faults, or these: "D" (a kind), "E5", "C1_noprio"
    python3 -I tests/sync_faults.py WORK_DIR --few            one of each kind (what the gate runs)
    python3 -I tests/sync_faults.py WORK_DIR --kind x32 ...   built as 32-bit code (host: this machine's; san: with the sanitizers)
    python3 -I tests/sync_faults.py WORK_DIR --jobs 3 ...     so many at a time (2 without it)
    python3 -I tests/sync_faults.py WORK_DIR --fit ...        only: does each still have its place in the source? Nothing is built. For after an edit of the sync

The faults stand in tests/testdata/sync_faults.txt. For each one player/ is copied, the fault made in the copy (statements of one function taken out and
others put in, which tests/csrc.py looks up: they must stand there at one place), the test built and run. It counts as caught when a check of that test
failed, or a sanitizer stopped it: a test that did not run at all catches nothing.
Before the faults the same tests run on the tree as it is, and must pass. A line a fault, then those not caught; the exit code is their number.
plnet_test, beatwait_test, beatclaim_test and loadoff_test open network ports and live in this machine's own time. They come last, one by one, with nothing
of this script beside them. How punctual a beat is counts by the thread's own doing (tests/beat_thread.h), so a busy machine makes no failure here, and no
catch either. beatwait_test has one time by the wall's clock, and is asked for its logic only (--no-timing): the gate asks it whole by itself."""
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import csrc                                                 # noqa: E402

PLAYER = os.path.dirname(HERE)
MAD = ['src/mp3/%s.c' % x for x in 'bit fixed frame huffman layer12 layer3 stream synth timer version'.split()]
WITH_PLAYER = {'syncclock_test', 'syncdeck_test', 'syncnet_test', 'loadoff_test', 'beatplan_test'}      # these include the player's source, so they need libmad
WORK_DIR_FIRST = {'syncclock_test', 'syncdeck_test', 'syncnet_test'}    # usage: TEST WORK_DIR [PART]
ALONE = {'plnet_test', 'beatwait_test', 'beatclaim_test', 'loadoff_test'}               # network ports, and this machine's time: nothing beside them
UNTIMED = {'beatwait_test'}                                             # (it knows --no-timing)
# a test that is more than its program: how it is started, as a line of the shell with the work folder and the part. REAL is the program
STARTS = {}
SOURCES = {}                                                            # ... and what that is built from, where it is not tests/TEST.c
FEW = ['T3', 'A4', 'A10', 'B1', 'C1', 'C5', 'C19', 'C20', 'D2', 'D5', 'D25', 'E1', 'E11', 'E22', 'F1', 'F6', 'G1', 'G12', 'G14', 'G19', 'G28', 'H1', 'H7', 'N1', 'N3', 'N6', 'P2', 'P6', 'P7',
       'S1', 'S10', 'S15', 'S17', 'S20', 'S28', 'S45', 'S60', 'S66']


def read_faults(path):
    """a list of faults: dicts with name, test, part, san, what, changes (csrc.Change)"""
    with open(path, encoding='utf-8') as f:
        blocks = f.read().split('\n== ')[1:]
    return [one_fault(block.strip('\n').split('\n')) for block in blocks]


def one_fault(lines):
    head, what, *change = lines
    name, test, part, *san = head.split()
    if san not in ([], ['san']):
        sys.exit('%s: behind its part stands %s: a fault names no file any more, and is no sed script (the list says how it is written)' % (name, san[0]))
    try:
        changes = csrc.changes_from([line for line in change if line and not line.startswith('#')])
    except csrc.Unreadable as why:
        sys.exit('%s: %s' % (name, why))
    return dict(name=name, test=test, part=None if part == '-' else part, san=bool(san), what=what, changes=changes)


def faults():
    return read_faults(os.path.join(HERE, 'testdata', 'sync_faults.txt'))


def named(name, n):
    """is this fault meant by n: its kind's letter, its number, or its whole name"""
    return n in (name[0], name.split('_')[0], name)


def build_line(kind, test, exe):
    """how this kind of build is made (as verify.sh makes it), libmad with it where the player is in the test"""
    player = test in WITH_PLAYER
    inc = ['-DHAVE_CONFIG_H', '-Isrc', '-Isrc/mp3'] if player else ['-Isrc']
    src = SOURCES.get(test, ['tests/%s.c' % test]) + (MAD if player else [])
    cc = {'host': ['gcc', '-O2'],
          'san': ['gcc', '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all'],
          'x32': [sys.executable, '-m', 'ziglang', 'cc', '-target', 'x86-linux-musl', '-O2']}[kind]
    return cc + ['-std=gnu11', '-fwrapv', '-w'] + inc + ['-o', exe] + src + ['-lpthread', '-lm']


def build(player, kind, test, exe):
    """this test of this copy of player/ built: None, or why not. What is more than its program gets the script that starts it in its place"""
    real = exe + '.real' if test in STARTS else exe
    made = subprocess.run(build_line(kind, test, real), cwd=player, capture_output=True, text=True)
    if made.returncode:
        return 'it does not build: ' + next((l for l in made.stderr.split('\n') if 'error' in l), '?')[:160]
    if test in STARTS:
        with open(exe, 'w') as f:
            f.write('#!/bin/sh\n' + STARTS[test].replace('REAL', real) + '\n')
        os.chmod(exe, 0o755)
    return None


def run(player, exe, test, part, stick, work):
    """one part of a built test: (passed, its failed checks, what went wrong otherwise)"""
    args = [work] if test in WORK_DIR_FIRST else [stick, work] if test == 'loadoff_test' else ['--no-timing'] if test in UNTIMED else []
    line = [exe] + args + ([part] if part else [])
    try:
        done = subprocess.run(line, cwd=player, capture_output=True, text=True, timeout=600)
    except subprocess.TimeoutExpired:
        return False, [], 'it did not end in ten minutes'
    failed = [l[7:] for l in done.stdout.split('\n') if l.startswith('  FAIL ')]
    stopped = re.search(r'runtime error: .*|ERROR: AddressSanitizer: \S+', done.stderr)
    if stopped:
        failed.append(stopped.group(0))
    passed = done.returncode == 0 and not failed and '  ok   ' in done.stdout
    return passed, failed, '' if passed or failed else 'it made no check (exit %d)' % done.returncode


def copy_of_player(work):
    to = os.path.join(work, 'player')
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    for part in ('src', 'tests', 'boot'):
        shutil.copytree(os.path.join(PLAYER, part), os.path.join(to, part), ignore=shutil.ignore_patterns('__pycache__', 'screens'))
    return to


def make_fault(player, f):
    """the fault made in this copy: None, or what is wrong with it"""
    source = csrc.Source(os.path.join(player, 'src'))
    try:
        csrc.make(source, f['changes'])
        source.save()
    except csrc.Unreadable as why:
        return 'the list is out of date: %s' % why
    return None


def unfit(todo):
    """how many of these faults the source no longer fits, each with a line: what they take out stands at no place in it, or at more than one"""
    source, bad = csrc.Source(os.path.join(PLAYER, 'src')), 0
    for f in todo:
        try:
            csrc.make(source.again(), f['changes'])
        except csrc.Unreadable as why:
            bad += 1
            print('  %-20s %s: %s' % (f['name'], f['what'], why))
    print('%d faults, %d that no longer fit' % (len(todo), bad))
    return bad


def main():
    args = sys.argv[1:]
    kind = 'host'
    if '--kind' in args:
        i = args.index('--kind')
        kind = args[i + 1]
        del args[i:i + 2]
    jobs = 2
    if '--jobs' in args:
        i = args.index('--jobs')
        jobs = max(1, int(args[i + 1]))
        del args[i:i + 2]
    few = '--few' in args
    fit = '--fit' in args
    args = [a for a in args if a not in ('--few', '--fit')]
    if not args or kind not in ('host', 'san', 'x32'):
        print(__doc__)
        return 2
    top = os.path.abspath(args[0])
    names = args[1:]
    if few:
        names = FEW
    todo = [f for f in faults() if not names or any(named(f['name'], n) for n in names)]
    if not todo:
        print('no such fault')
        return 2
    stick = os.path.join(top, 'stick')
    os.makedirs(top, exist_ok=True)
    if fit:
        return unfit(todo)
    if any(f['test'] == 'loadoff_test' for f in todo) and not os.path.isdir(stick):
        subprocess.run([sys.executable, '-I', '-B', os.path.join(HERE, 'synth_stick.py'), stick, '--long', '120'], check=True, stdout=subprocess.DEVNULL)

    def clean(test):
        """a test's parts on the tree as it is: the lines to print, and whether all passed"""
        work = os.path.join(top, 'as_it_is.' + test)
        player, exe = copy_of_player(work), os.path.join(work, 'bin')
        wrong = build(player, kind, test, exe)
        lines, good = [], not wrong
        for part in sorted({f['part'] or '' for f in todo if f['test'] == test}):
            passed, failed, why = (False, [], wrong) if wrong else run(player, exe, test, part or None, stick, work)
            good &= passed
            lines.append('  %s %s %s %s' % ('passed' if passed else 'FAILED', test, part, '' if passed else (failed + [why])[0][:200]))
        shutil.rmtree(work, ignore_errors=True)
        return '\n'.join(lines), good

    def broken(f):
        """one fault: its line, and whether it was caught"""
        work = os.path.join(top, f['name'])
        player, exe = copy_of_player(work), os.path.join(work, 'bin')
        wrong = make_fault(player, f) or build(player, 'san' if f['san'] else kind, f['test'], exe)
        failed = []
        if not wrong:
            passed, failed, wrong = run(player, exe, f['test'], f['part'], stick, work)
        shutil.rmtree(work, ignore_errors=True)
        said = failed[0][:170] if failed else wrong or f['test'] + ' passed'
        print('  %s %-20s %s: %s' % ('caught' if failed else 'MISSED', f['name'], f['what'], said), flush=True)
        return bool(failed)

    def each(work, items, test_of):
        """work done for every item, so many at a time; then, one by one, for those whose test wants to be alone"""
        with ThreadPoolExecutor(jobs) as pool:
            together = list(pool.map(work, [i for i in items if test_of(i) not in ALONE]))
        return together + [work(i) for i in items if test_of(i) in ALONE]

    print('the tests on the tree as it is:', flush=True)
    as_it_is = each(clean, sorted({f['test'] for f in todo}), lambda test: test)
    print('\n'.join(lines for lines, _ in as_it_is), flush=True)
    if not all(good for _, good in as_it_is):
        return 99
    missed = [name for name, caught in each(lambda f: (f['name'], broken(f)), todo, lambda f: f['test']) if not caught]
    print('%d faults, %d caught%s' % (len(todo), len(todo) - len(missed), ''.join('; missed: ' + m for m in missed)))
    return len(missed)


if __name__ == '__main__':
    sys.exit(main())

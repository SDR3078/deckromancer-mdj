#!/usr/bin/env python3
"""judge.py LOG — whether every program of tests.txt passed in the emulated machine, by what it said (run.sh's LOG).

It asks for the passes, one for each run on the list, and does not rest on the failures: a failing program whose last line has no
end takes the line with its FAIL into that one, where nobody looks for it. Exit code 0: each run passed once, nothing failed, and
the machine came to its end.

  judge.py --selftest     logs made from tests.txt, right and spoiled: each must be judged right (verify.sh, oldkernel.judge)"""
import contextlib, io, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))

def runs():
    """the names of the runs on the list"""
    with open(os.path.join(HERE, "tests.txt"), encoding="utf-8") as f: lines = [l.split("|") for l in f]
    return [parts[0].strip() for parts in lines if len(parts) == 4 and not parts[0].startswith("#")]

def judge(log):
    names = runs()
    passed = re.findall(r"(?m)^=== RESULT (\S+) PASS\b", log)                # (init.sh begins a line with it)
    failed = re.findall(r"=== RESULT (\S+) FAIL\b", log)                      # (wherever it stands)
    wrong = [f"{n} failed: what it said stands above its FAIL in the log" for n in failed]
    wrong += [f"{n}: {passed.count(n)} times PASS, and it runs once" for n in names if passed.count(n) != 1 and n not in failed]
    wrong += [f"{n} is not on the list of tests.txt" for n in dict.fromkeys(passed) if n not in names]
    ends = len(re.findall(r"(?m)^=== DONE\s*$", log))
    if ends != 1:
        wrong.append("the machine did not come to its end; its last words:")
        wrong += ["    " + l for l in log.rstrip().split("\n")[-5:]]
    print("\n".join("  FAIL  " + w for w in wrong))
    print(f"OLD KERNEL {'FAILED' if wrong else 'PASSED'}: {len(set(passed) & set(names))} of {len(names)} runs passed")
    return 1 if wrong else 0

def selftest():
    names = runs()
    result = lambda name, word="PASS": f"=== RESULT {name} {word} (from second 12 to 15)\n"
    head, end = "=== KERNEL Linux version 2.6.32-5-versatile\n", "=== KERNEL SAYS:\n=== DONE\n"
    right = head + "".join(map(result, names)) + end
    one = names[len(names) // 2]
    fails = f"=== RESULT {one} FAIL (ended with 1, from second 12 to 15)\n"
    cases = [
        ("every run passed", right, 0, f"{len(names)} of {len(names)} runs passed"),
        ("one failed", right.replace(result(one), "  FAIL a check\n" + fails), 1, f"{one} failed"),
        ("one failed, and its last line has no end", right.replace(result(one), "Segmentation fault" + fails), 1, f"{one} failed"),
        ("one failed, and the kernel spoke in the middle of that line", right.replace(result(one), f"=== RESULT {one} FA[  61.2] eth0: up\nIL\n"), 1, f"{one}: 0 times PASS"),
        ("one did not run", right.replace(result(one), ""), 1, f"{one}: 0 times PASS"),
        ("one did not run, and another twice", right.replace(result(one), result(names[0])), 1, f"{one}: 0 times PASS"),
        ("a program only says of itself that it passed", right.replace(result(one), "  ok   " + result(one)), 1, f"{one}: 0 times PASS"),
        ("one that is not on the list", right.replace(result(one), result(one) + result("planted_test")), 1, "planted_test is not on the list"),
        ("the clock could not be made slow", right.replace(head, head + "=== RESULT slowclock FAIL\n"), 1, "slowclock failed"),
        ("the machine stopped behind the last program", right.replace("=== DONE\n", ""), 1, "did not come to its end"),
        ("nothing at all", "", 1, f"0 of {len(names)} runs passed"),
    ]
    good = 0
    for what, log, code, words in cases:
        said = io.StringIO()
        with contextlib.redirect_stdout(said): got = judge(log)
        holds = got == code and words in said.getvalue()
        good += holds
        print(f"  {'ok  ' if holds else 'FAIL'}  {what}" + ("" if holds else f": exit code {got}, it says {said.getvalue()[-300:]!r}"))
    print(f"OLD KERNEL JUDGE {'PASSED' if good == len(cases) else 'FAILED'}: {good} cases of {len(cases)}, {len(names)} runs on the list")
    return 0 if good == len(cases) else 1

def main(arguments):
    if arguments == ["--selftest"]: return selftest()
    if len(arguments) != 1: sys.exit(__doc__)
    with open(arguments[0], encoding="utf-8", errors="replace") as f: return judge(f.read().replace("\r", ""))

if __name__ == "__main__": sys.exit(main(sys.argv[1:]))

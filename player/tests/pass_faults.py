#!/usr/bin/env python3
"""pass_faults.py — the tests of the player's real main, tested: a line of its pass, of its start or of its end taken out or changed, and the test that must notice.

    python3 -I -B tests/pass_faults.py WORK_DIR [NAME...] [--few] [--jobs N] [--kind host|san|x32]      from player/; as tests/sync_faults.py

It is tests/sync_faults.py with a list of its own, tests/testdata/pass_faults.txt, for tests/pass_test.c, tests/ways_test.py and tests/savejob_test.c.
FINDINGS Addendum 108 §7, §10; Addendum 111."""
import os
import sys

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sync_faults as tool                                  # noqa: E402

LIST = os.path.join(HERE, "testdata", "pass_faults.txt")
FEW = ["U6", "U8", "F1", "K5", "K8", "P1", "P13", "P18", "S1", "S8", "S16", "R1", "D4", "W1", "W2", "W3", "W4", "J1", "J3", "J9", "J24", "J29"]


def faults():
    return tool.read_faults(LIST)


tool.faults, tool.FEW, tool.__doc__ = faults, FEW, __doc__
tool.STARTS["ways_test"] = 'exec %s -I -B tests/ways_test.py "$1/ways" ${2:+--part "$2"} REAL' % sys.executable
# (without the checked calls of a fortified build: those go past the pretend unit)
tool.SOURCES["ways_test"] = ["-U_FORTIFY_SOURCE", "src/mdj_player.c", "tests/ways_unit.c"]
tool.WITH_PLAYER |= {"pass_test", "ways_test", "savejob_test"}
tool.WORK_DIR_FIRST |= {"pass_test", "ways_test", "savejob_test"}

if __name__ == "__main__":
    sys.exit(tool.main())

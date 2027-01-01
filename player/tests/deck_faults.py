#!/usr/bin/env python3
"""deck_faults.py — the deck's tests, tested (release A64, FINDINGS Addendum 105 §7): each part of each fix taken out by itself, and the test that must notice.

    python3 -I -B tests/deck_faults.py WORK_DIR [NAME...] [--few] [--jobs N] [--kind host|san|x32]      from player/; as tests/sync_faults.py

It is tests/sync_faults.py with a list of its own, tests/testdata/deck_faults.txt, and with tests that one does not know: deck_check.py, which runs the player
itself, and walk_test, which wants a stick to write on (both open network ports on this machine: one of them runs at a time); rdmain_test and aurules_test."""
import os
import sys

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sync_faults as tool                                  # noqa: E402

LIST = os.path.join(HERE, "testdata", "deck_faults.txt")
FEW = ["S1", "O1", "L1", "B1", "H1", "N1", "K1", "C1", "F2", "V1", "E1", "U1", "W1", "W5", "J1", "A1", "P2", "R1", "T1", "I1", "X1", "Y1"]
STARTS = {"deck_check": 'exec %s -I -B tests/deck_check.py "$1/deck" ${2:+--part "$2"} REAL' % sys.executable,
          "walk_test": '%s -I -B tests/synth_stick.py "$1/stick" --long 120 > /dev/null && exec REAL "$1/stick" "$1"' % sys.executable}
WANTS_DATA = {"rdmain_test": 'exec REAL tests/testdata "$1"'}


def faults():
    return tool.read_faults(LIST)


tool.faults, tool.FEW, tool.__doc__ = faults, FEW, __doc__
tool.STARTS.update(STARTS)
tool.STARTS.update(WANTS_DATA)
tool.SOURCES["deck_check"] = ["src/mdj_player.c"]
WITH_DECODER = {"jumpwait_test", "farjump_test", "jumprace_test"}    # these include the decoder or the whole player, and want a folder to write in
tool.WITH_PLAYER |= set(STARTS) | set(WANTS_DATA) | WITH_DECODER | {"aurules_test"}
tool.WORK_DIR_FIRST |= set(STARTS) | set(WANTS_DATA) | WITH_DECODER
for alone in ("WITH_PORTS", "ALONE"):                       # (the tests that run one at a time, by either name)
    if hasattr(tool, alone):
        getattr(tool, alone).update(STARTS)

if __name__ == "__main__":
    sys.exit(tool.main())

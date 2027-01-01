#!/usr/bin/env python3
"""buttons.py: docs/buttons.md, the table of the MDJ-900's buttons, plain and with SHIFT.

    python3 -I -B tools/manual/buttons.py TREE            the page, printed
    python3 -I -B tools/manual/buttons.py TREE --write    ... written to TREE/docs/buttons.md
    python3 -I -B tools/manual/buttons.py TREE --check    whether TREE/docs/buttons.md is that page (verify.sh, the check docs.manual)

The player itself is asked, not its source text. A small C program is built around the tree's own player/src/common/mdj_keymap.h. It is
given every reading measured for every button of the panel (the table in docs/HARDWARE-ABI.md), once without SHIFT and once with
it, and says which key the player makes of it. Only the words are written here: WORDS, one line for each key.

It stops, and writes nothing, when
  - the keymap gives a key that has no words here (a new key: add its line to WORDS),
  - a key of the keymap is on no button of the panel,
  - two readings of one button give different keys,
  - the panel's table in HARDWARE-ABI.md does not have its 30 buttons.

It needs a C compiler (setup.sh). What a plain key does while SHIFT is held (a hot cue's button deletes it, CUE does nothing) is decided in
the player's act_key and not in its keymap. That is written here by hand (WITH_SHIFT_HELD), and so are the controls that are no keys
(OTHER_CONTROLS): the check does not see when the player changes there.
Exit 0: done, or the page is right. 1: one of the points above, or the page is another. 2: used wrongly."""
import difflib
import os
import re
import shutil
import subprocess
import sys
import tempfile

UNIT_TYPE = 0x0D          # the MDJ-900 with the ring of lights in the jog wheel (0x05, the glass one, has the same keymap)
BUTTONS_ON_THE_PANEL = 30

# What each key does, in the DJ's words.
WORDS = {
    "PLAY": "Play, pause",
    "CUE": "Playing: back to the cue point, and stop. Stopped: set the cue point; held on the cue point: listen from it",
    "SEARCH_BACK": "Held: fast backwards (4x). Tapped in pause: one tiny step back",
    "SEARCH_FWD": "Held: fast forwards (4x). Tapped in pause: one tiny step on",
    "TRACK_SEARCH_BACK": "To the start of the track; in its first 3 seconds: the previous track that can be played",
    "TRACK_SEARCH_FWD": "The next track that can be played",
    "DIR_REVERSE": "Play backwards; again: forwards (QUANTIZE on: on the next beat)",
    "HOT1": "Hot cue A (or E): empty, set it; set, jump there and play (QUANTIZE on: on the next beat)",
    "HOT2": "Hot cue B (or F)",
    "HOT3": "Hot cue C (or G)",
    "HOT4": "Hot cue D (or H)",
    "VINYL": "Jog wheel: VINYL mode or CDJ mode",
    "MASTER_TEMPO": "Keep the key when the tempo changes, on or off (the screen says MASTER TEMPO)",
    "PITCH_BEND_DOWN": "4 % slower while held",
    "PITCH_BEND_UP": "4 % faster while held",
    "BROWSE_PUSH": "Open the row (a folder too), load the track; on the deck screen: open the browser",
    "BACK": "One level up; held for a second: the deck screen; on the deck screen: the browser",
    "USB": "Browse the stick in this unit",
    "LINK": "Browse the stick in the other MDJ",
    "LOOP_IN": "The loop starts here; while a loop runs: the jog wheel moves its start",
    "LOOP_OUT": "The loop ends here, and runs; while a loop runs: the jog wheel moves its end",
    "RELOOP": "Leave the loop; again: back into it (QUANTIZE on: on the next beat)",
    "AUTO_LOOP_2": "Loop of 2 beats; again: leave it",
    "AUTO_LOOP_4": "Loop of 4 beats; again: leave it",
    "AUTO_LOOP_8": "Loop of 8 beats; again: leave it",
    "AUTO_LOOP_16": "Loop of 16 beats; again: leave it",
    "SLIP": "Slip, on or off",
    "SYNC": "SYNC, on or off: this deck follows the other one",
    "MASTER": "MASTER: this deck gives the tempo",
    "TIME_MODE": "Time played or time left",
    "WAVE": "Waveform colours: RGB or 3-band; a message where the track has no 3-band one",
    "QUANTIZE": "QUANTIZE, on or off",
    "AUTO_CUE": "AUTO CUE, on or off, from the next track on",
    "TEMPO_RANGE": "Tempo range: 6, 10, 16 or 100 %",
    "LOOP_HALF": "The loop half as long",
    "LOOP_DOUBLE": "The loop twice as long",
    "LOOP_ROLL": "Held: a loop of 4 beats; let go: on from where the track would have been",
    "AUTO_LOOP_1_8": "Loop of 1/8 beat; again: leave it",
    "AUTO_LOOP_1_4": "Loop of 1/4 beat; again: leave it",
    "AUTO_LOOP_1_2": "Loop of 1/2 beat; again: leave it",
    "AUTO_LOOP_1": "Loop of 1 beat; again: leave it",
}

SAME = "the same as without SHIFT"
NOTHING = "nothing"

# A plain key that does something else, or nothing, while SHIFT is held (act_key in player/src/dj/app_keys.h; the MDJ-900 has only these).
WITH_SHIFT_HELD = {
    "CUE": NOTHING,
    "HOT1": "Delete hot cue A (or E)",
    "HOT2": "Delete hot cue B (or F)",
    "HOT3": "Delete hot cue C (or G)",
    "HOT4": "Delete hot cue D (or H)",
}

# The order a DJ uses them in: labels as in HARDWARE-ABI.md. A label that is not here comes at the end.
ORDER = [
    "PLAY/PAUSE", "CUE",
    "BROWSE/SELECT, pushed", "BACK", "SOURCE SELECT USB", "LINK",
    "SEARCH (back)", "SEARCH (forward)", "TRACK SEARCH (back)", "TRACK SEARCH (forward)",
    "VINYL (JOG MODE)", "KEYLOCK", "PITCH BEND −", "PITCH BEND +", "REV (DIRECTION)", "SLIP",
    "HOT CUE 1", "HOT CUE 2", "HOT CUE 3", "HOT CUE 4",
    "LOOP IN", "LOOP OUT/ADJUST", "RELOOP/EXIT", "AUTO LOOP 2", "AUTO LOOP 4", "AUTO LOOP 8", "AUTO LOOP 16",
    "SETTINGS", "MIDI", "BPM TAP",
]

# The controls that are not in the keymap, by hand.
OTHER_CONTROLS = [
    ("SHIFT, tapped by itself", "HOT CUE 1-4 change between hot cues A-D and E-H; a new track starts with A-D"),
    ("SHIFT + EJECT, held 3 seconds, then let go", "Back to Gemini's software"),
    ("EJECT by itself", NOTHING),
    ("BROWSE knob, turned", "Through the list; on the deck screen: open the browser"),
    ("SHIFT + BROWSE knob, turned", "To the next or previous first letter (in a list of tracks)"),
    ("Jog wheel, a hand on top", "VINYL mode: stop the music, turn to scratch. CDJ mode: the same as the side"),
    ("Jog wheel, turned at the side", "A little faster or slower (in SYNC: your nudge stays); in pause: move the point where the track stands"),
    ("Tempo fader", "Up slower, down faster (in SYNC: nothing)"),
    ("START TIME, STOP TIME", "How long the music takes to start and to stop, in VINYL mode; fully left: at once"),
    ("JOG ADJUST knob", "How stiff the jog wheel turns; the player does not see it"),
    ("FILTER knob", NOTHING),
]

# Reads "bank low high" lines, one a button; answers "names without SHIFT|names with SHIFT", or MIXED where the readings disagree.
ASKER = r"""
#include "common/mdj_keymap.h"
static uint64_t keys_at(const mdj_keymap_t *map, int bank, int reading, int shift) {
  mdj_input_t in;
  uint64_t keys = 0;
  mdj_input_idle(&in);
  in.keys[bank] = ((uint32_t)bank << 16) | (uint32_t)reading;
  in.shift_down = (uint8_t)shift;
  for (int key = 0; key < K__N; key++)
    if (mdj_key_down(map, &in, key)) keys |= (uint64_t)1 << key;
  return keys;
}
static void print_keys(uint64_t keys) {
  for (int key = 0; key < K__N; key++)
    if (keys >> key & 1) printf("%s ", mdj_key_names[key]);
}
int main(int argc, char **argv) {
  mdj_keymap_t map;
  int bank, low, high;
  if (argc != 2) return 2;
  mdj_keymap_default(&map);
  mdj_keymap_unit(&map, (int)strtol(argv[1], 0, 0));
  while (scanf("%d %d %d", &bank, &low, &high) == 3) {
    for (int shift = 0; shift < 2; shift++) {
      uint64_t first = keys_at(&map, bank, low, shift);
      int mixed = 0;
      for (int reading = low; reading <= high; reading++) mixed |= keys_at(&map, bank, reading, shift) != first;
      if (mixed) printf("MIXED ");
      else print_keys(first);
      printf(shift ? "\n" : "|");
    }
  }
  for (int key = 0; key < K__N; key++)
    if (map.bank[key] >= 0) printf("%s ", mdj_key_names[key]);
  printf("\n");
  return 0;
}
"""


def stop(message):
    sys.exit("buttons.py: " + message)


def panel_buttons(tree):
    """The panel's buttons as measured: (label, bank, lowest reading, highest reading, the label SHIFT has on the panel or "")."""
    path = os.path.join(tree, "docs", "HARDWARE-ABI.md")
    row = re.compile(r"^\| ([^|]+) \| ([0-2]):(\d+)–(\d+) \| ([^|]+) \| [^|]* \|")
    buttons = []
    with open(path, encoding="utf-8") as lines:
        for line in lines:
            found = row.match(line)
            if not found:
                continue
            label, bank, low, high, shift_label = found.groups()
            shift_label = "" if shift_label.strip() == "—" else shift_label.strip()
            buttons.append((label.strip(), int(bank), int(low), int(high), shift_label))
    if len(buttons) != BUTTONS_ON_THE_PANEL:
        stop("%d buttons in the table of %s, not %d" % (len(buttons), path, BUTTONS_ON_THE_PANEL))
    return buttons


def ask_the_player(tree, buttons):
    """For each button the keys without and with SHIFT; and every key the keymap has on the panel."""
    compiler = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not compiler:
        stop("no C compiler here (setup.sh installs one)")
    source_folder = os.path.join(tree, "player", "src")
    with tempfile.TemporaryDirectory() as folder:
        source = os.path.join(folder, "asker.c")
        program = os.path.join(folder, "asker")
        with open(source, "w", encoding="utf-8") as out:
            out.write(ASKER)
        subprocess.run([compiler, "-std=gnu11", "-O1", "-w", "-I", source_folder, "-o", program, source], check=True)
        question = "".join("%d %d %d\n" % (bank, low, high) for _, bank, low, high, _ in buttons)
        answer = subprocess.run([program, hex(UNIT_TYPE)], input=question, capture_output=True, text=True, check=True).stdout
    lines = answer.split("\n")
    pairs = [tuple(half.split() for half in line.split("|")) for line in lines[:len(buttons)]]
    return pairs, set(lines[len(buttons)].split())


def words_for(label, plain, shifted):
    """The two cells of a button's row."""
    for key in plain + shifted:
        if key not in WORDS:
            stop("%s: the key %s has no words here" % (label, key))
    without = " / ".join(WORDS[key] for key in plain) or NOTHING
    if not shifted:
        return without, NOTHING
    if shifted == plain:
        changed = [WITH_SHIFT_HELD[key] for key in shifted if key in WITH_SHIFT_HELD]
        return without, " / ".join(changed) or SAME
    return without, " / ".join(WORDS[key] for key in shifted)


def table(rows, head):
    lines = ["| " + " | ".join(head) + " |", "|" + "---|" * len(head)]
    lines += ["| " + " | ".join(row) + " |" for row in rows]
    return "\n".join(lines) + "\n"


def page(tree):
    buttons = panel_buttons(tree)
    pairs, keys_of_the_map = ask_the_player(tree, buttons)
    for (label, *_), (plain, shifted) in zip(buttons, pairs):
        if "MIXED" in plain + shifted:
            stop("%s: its readings give different keys" % label)
    on_the_panel = {key for plain, shifted in pairs for key in plain + shifted}
    lost = keys_of_the_map - on_the_panel
    if lost:
        stop("on no button of the panel: " + ", ".join(sorted(lost)))
    rows = {}
    for (label, _, _, _, shift_label), (plain, shifted) in zip(buttons, pairs):
        without, with_shift = words_for(label, plain, shifted)
        rows[label] = (label, without, shift_label or "—", with_shift)
    order = [label for label in ORDER if label in rows] + [label for label in rows if label not in ORDER]
    text = "# The MDJ-900's buttons\n\n"
    text += "Made by `tools/manual/buttons.py` from the player's own keymap. Do not change this file by hand: make it again.\n\n"
    text += table([rows[label] for label in order], ("button", "what it does", "SHIFT label on the panel", "with SHIFT held"))
    text += "\n## The other controls\n\nNot in the keymap, so written by hand in `tools/manual/buttons.py`.\n\n"
    text += table(OTHER_CONTROLS, ("control", "what it does"))
    return text


def main():
    if len(sys.argv) not in (2, 3) or sys.argv[1].startswith("-") or sys.argv[2:] not in ([], ["--write"], ["--check"]):
        print(__doc__)
        return 2
    tree, mode = sys.argv[1], sys.argv[2:]
    text = page(tree)
    if not mode:
        sys.stdout.write(text)
        return 0
    path = os.path.join(tree, "docs", "buttons.md")
    if mode == ["--write"]:
        with open(path, "w", encoding="utf-8") as out:
            out.write(text)
        return 0
    with open(path, encoding="utf-8") as file:
        there = file.read()
    if there != text:
        print("docs/buttons.md is not what the keymap says; make it again (--write):")
        for line in difflib.unified_diff(there.splitlines(), text.splitlines(), "as it is", "as the player has it", lineterm="", n=0):
            print("  " + line)
        return 1
    print("BUTTONS RIGHT: %d buttons" % BUTTONS_ON_THE_PANEL)
    return 0


if __name__ == "__main__":
    sys.exit(main())

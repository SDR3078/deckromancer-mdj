# Helping with Deckromancer

Help is welcome. I try the player on my two MDJ-900s. What I miss most is what only other people have: other units, and
other players beside them.

## What helps most
Open an issue for each of these (the "Issues" tab at the top of this page on GitHub).
1. **A report from another model:** an MDJ-500, an MDJ-600 or an MDJ-1000. Nobody has tried one yet. Begin with the report
   that the unit writes about itself ([docs/BRINGUP.md](docs/BRINGUP.md) §1 to §4; it takes one flash, with a file that
   you build from Gemini's own, and one more before it if your unit has a version older than 6.10). Stop there, and tell me
   what `tools/mdj_report_check.py` says about it.
2. **A real CDJ or DJM beside an MDJ-900.** `docs/BRINGUP.md` §6b says what to try and what to look at.
3. **A fault,** with its log if it left one. Which release, which model, what you did, what you expected, what happened, and
   whether it happens again. `docs/BRINGUP.md` §5 says where the logs are.

**Before you flash anything,** read `docs/BRINGUP.md` §0. Flash only a file that [docs/RELEASES.md](docs/RELEASES.md) calls
STOCK or CLEARED, and only at its step. It is your unit, and you do it at your own risk.

**Never put a report's folder (`MDJ_DEBUG/`) on the internet:** it holds Gemini's firmware. Its `report.txt` and what the
checker says are enough. A log can name the tracks you played, so look through it first.

## How a change gets in
A program makes this repository out of my own working tree, which also holds what cannot be public, and every publication
is one new commit. So a pull request cannot be merged here as it stands. It is welcome all the same, and goes this way:
1. You open it here: small, about one thing, with the reason.
2. It is taken over by hand into my tree, and reviewed and tested there like every other change.
3. It comes back here with the next publication, and that commit names you, unless you would rather not be named.

## What a change needs
- **A test that fails without it.** The tests are in `player/tests/`; `player/README.md` says what each is for.
- **`./check.sh` passes.** It runs every test that needs nothing but this repository, in more than two hours;
  `./check.sh --quick` runs those that say most in under five minutes. The toolchain comes first, once:
  `sudo bash setup.sh`, on Ubuntu 24.04.
- **C is laid out by `tools/format.sh`,** one step a line. Run it on what you changed.
- `docs/DEVELOPING.md` §4 has the day-to-day work, and §5 the rules that every change keeps.

## What never gets in
- **Anything that writes to the unit outside the stick:** to its flash memory, its fuses or its boot bits. One mistake there
  can ruin a unit for good, and nobody should have to open one to save it. `docs/SAFETY.md` has the rules.
- Gemini's firmware, Pioneer DJ's software or any part of either (a listing of its code too), music, anybody's rekordbox
  library, and recordings of real players' network traffic.
- A test made weaker so that a change passes.

## The licence
What you send comes under this project's licence, the GNU General Public License, version 2 or any later version
(`LICENSE`). If a part of it is not your own work, say whose it is and under which licence.

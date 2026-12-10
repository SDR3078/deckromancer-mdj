# tools/gatevm/ — the gate VM's exclusive lock

Sander's decision of 2026-11-26 (`docs/DECISIONS.md` Q164, Q165): the gate VM also hosts the CDJ-2000NXS2 emulator
(`cdj-nxs2-qemu`, used to measure a real CDJ's nudge and to test Pro DJ Link), **never at the same time as a gate run**,
enforced, in the gate too. The gate's timed and RAM legs need the machine to themselves: a busy emulator could fail them
(a false failure, never a false pass).

These tools are part of the gate (`verify.sh` §0 runs `test_gatevm.py` and compares the installed lock with
`vm-exclusive.sh`), so they ship with it: until release A60 they lived in `maint/gatevm/`, the maintainer's folder that
the public copy leaves out (FINDINGS Addendum 87 §7).

## What is enforced
- **One lock, held by each side for the whole of its run.** `flock` on `/var/lib/mdj-vm/lock`. Whichever side comes
  second is refused (exit 75) and told who has it (`/var/lib/mdj-vm/who`). The kernel releases the lock when the last
  process holding it ends: a crash, a kill or a reboot included, and not before (a background child keeps it).
  - The gate: `verify.sh` takes it on its first lines and keeps it to its end: the one `vm-exclusive gate` hands down,
    or its own when started without it. A `release_run.sh` started through `vm-exclusive gate` holds it from its own
    start (its input check included).
  - The emulator: its four entry scripts (`setup.sh`, `build.sh`, `start.sh`, `scripts/run/rig.sh`) re-run themselves
    under `vm-exclusive cdj` unless they already hold the lock as cdj. Its build and its decks run as their children and
    hold it too, as long as nothing between them closes descriptor 9: a program started through Python's `subprocess`
    (which closes it unless told otherwise), `sudo` or `systemd-run` runs without a descriptor of the lock. (In the
    second review's simulation, decks started through Python ran without it; the gate's start check saw them by their
    program.)
  - An entry script that another starts through Python's `subprocess` (the emulator's launcher starts `rig.sh` that
    way, from `setup.sh` and `start.sh`) goes on without taking the lock again: `vm-exclusive --holds cdj` finds the
    nearest process it descends from that holds the lock, through an open file of its own whose flock is exclusive (as
    `/proc/PID/fdinfo` shows it); that process must have been started with `VM_EXCLUSIVE_HELD=cdj`, and the script
    must carry that label too. The variable alone, a descriptor of the lock that does not hold it, and an ancestor
    that holds it as the gate count for nothing. Such a script holds no reference of its own: the lock is its
    ancestor's, and lasts as long as that ancestor (and whatever shares its descriptor) runs. Should the ancestor end
    first, what it started runs on without the lock; a gate run's start (or end) check sees it only if its program
    or working folder lies in the emulator's folders (see "What is only procedure").
- **The gate checks the emulator's entry scripts, at its start and at its end.** Wherever `~/cdj/cdj-nxs2` exists in a
  home folder (`/home/*`, `/root`), each of its four entry scripts must carry the line below as its line 2, right after
  its shebang, and no other of its lines may name `vm-exclusive`; a script that is not a regular file is refused too (a
  symbolic link is not followed: the check runs as root). That is the test `patch_emulator.sh --check` makes. Otherwise
  `verify.sh` refuses to start (exit 75, no leg run) or its last leg fails, and the message names the script and why. A
  `git pull` that takes the line out of one script stops gate runs until the patch is run again.
- **The gate looks for the emulator, at its start and at its end.** `verify.sh` runs `tools/vm_quiet_check.py` right
  after taking the lock (refused, exit 75, no leg run) and again as its last leg (a FAIL). It refuses while a process of
  the emulator or its build runs: one whose program or working folder lies in `~/cdj`, `~/qemu-build*`, `~/c14gen`,
  `~/build/c6x` or `~/.local/share/CDJ-Emulator`, in any home folder (`/home/*`, `/root`): the folders the emulator was
  installed and built in on 2026-11-26 (every process of the build was recorded), and those its setup names for the
  decks' run (the deck run has not been recorded yet). It also checks that the run holds the lock (a descriptor holding
  it and the label; the variable `VM_EXCLUSIVE_HELD` alone exempts nothing) without taking it, so that a lock let go
  during the run is not held at its end, and refuses a machine where the lock is installed but its file is missing.
- **vm-exclusive looks for the other side** before it starts a command: a gate run (a shell running `verify.sh` or
  `release_run.sh`) for the emulator, a process in the emulator's folders for the gate.

## What is only procedure
Nothing enforces these; don't do them:
- starting a program of the emulator some other way than its entry scripts (so without the lock) while a gate run is
  going: the gate sees it only if it still runs when the run ends and its program or working folder lies in the
  emulator's folders (its last leg then fails). One run by the emulator's own Python (its venv's interpreter is
  `/usr/bin/python3.12`) from another folder, or a system tool started outside those folders, is never seen;
- copying a program of the emulator out of its folders and starting it from elsewhere: the gate never sees it;
- a second clone of the emulator anywhere but `~/cdj/cdj-nxs2`: its entry scripts are not checked;
- taking the line out of an entry script and putting it back during one gate run: the run checks the scripts at its
  start and its end only, so what the script started meanwhile is seen only if it still runs at the end and its
  program or working folder lies in the emulator's folders;
- an entry script started under an ancestor's lock that outlives that ancestor: it runs on without the lock, and
  only the gate's scan for the emulator's programs and folders, at a run's start and end, can see it;
- setting `VM_EXCLUSIVE_HELD` by hand. Inside the other side's session (a shell under `vm-exclusive cdj`, a tmux started
  there, or a gate run) it makes the lock handed down there count for this side: `VM_EXCLUSIVE_HELD=gate ./verify.sh`
  inside the emulator's session runs beside the emulator, and `VM_EXCLUSIVE_HELD=cdj ./start.sh` inside a gate run runs
  beside the run. Only `vm-exclusive` and `verify.sh` set it.

## Refusals that are safe but noisy
- A shell, editor or terminal sitting in one of the emulator's folders (an editor's window opened on `~/cdj/cdj-nxs2`
  included) **counts as the emulator**: the emulator's own scripts are shells too, so they cannot be told apart by
  program. A gate run refuses to start, or fails its last leg, while one sits there. The message gives their number and
  names the first four (pid, program, folder): leave the folder before a gate run, and stay out during one.
- A second gate run, of any tree, is refused while one runs: the lock is the machine's.
- Put `sudo` outside `vm-exclusive`, never inside it: `sudo vm-exclusive gate ...`. `vm-exclusive gate sudo ...` loses
  the handed-down lock (sudo closes it and drops the variable), and the run then refuses. A run that `verify.sh` refuses
  through `release_run.sh` still uses up its number (`verify_runN.txt` is written first): take the next one. A run that
  `vm-exclusive gate` itself refuses never started `release_run.sh`, and its number is not used up.
- An entry script that the emulator starts from another one through `sudo` (which drops the variable) or
  `systemd-run` (not a descendant) is refused (exit 75, naming the emulator itself as the holder) while its parent holds
  the lock. That stops the emulator; it never lets it run beside a gate run. (Through Python's `subprocess` it goes on,
  above; until that, the bring-up of 2026-11-26 found `setup.sh`'s DSP-module step and `start.sh` refused this way.)
- After the emulator is updated (a `git pull` in its clone can take the line out), run the patch again: until then
  `verify.sh` refuses, naming the script.

## Who holds the lock
`who` names the last side to take the lock, but every process that inherited its descriptor holds it too, until the
last of them ends. After a killed gate run, or with a tmux server or an editor started inside `vm-exclusive cdj`, such
children can hold it for hours while `who` names a process that has ended. To find them, and end them once you know
they may go:
```bash
sudo find /proc/[0-9]*/fd -lname /var/lib/mdj-vm/lock 2>/dev/null   # /proc/PID/fd/N: every process with the lock open
ps -o pid,ppid,etime,args -p PID                                     # what one of them is
sudo kill PID
```
`sudo fuser -v /var/lib/mdj-vm/lock` lists the same with their names, where psmisc is installed. `/proc/locks` does not
help: the pid it gives is that of the `flock` command that took the lock, which ended at once.

## Setting it up on the gate VM
In this order, from the tree (then once more after `vm-exclusive.sh` or `tools/vm_quiet_check.py` change: `verify.sh`
§0 fails while the installed copies differ from the tree's; and the last two after the emulator's clone is updated, or
after the line changes in `tools/vm_quiet_check.py`):
```bash
sudo sh tools/gatevm/install.sh                               # refuses while the lock is held; runs the tests first
sh tools/gatevm/patch_emulator.sh ~/cdj/cdj-nxs2              # as the emulator's owner, not root
sh tools/gatevm/patch_emulator.sh --check ~/cdj/cdj-nxs2      # exit 0: all four scripts carry the line
```

## Files
| file | what |
|---|---|
| `vm-exclusive.sh` | installed as `/usr/local/bin/vm-exclusive`. `vm-exclusive gate\|cdj COMMAND...` runs COMMAND holding the lock (exit: COMMAND's own; 64 usage; 69 not installed; 75 busy). `vm-exclusive --holds gate\|cdj` tells (0 or 1) whether the caller already holds it as that side: its descriptor 9 is the lock file, flock on it succeeds, and `VM_EXCLUSIVE_HELD` names that side; for cdj also when the nearest process it descends from that holds the lock was started as cdj (`tools/vm_quiet_check.py --ancestor-holds cdj`: an entry script started through Python's `subprocess`) |
| `install.sh` | `sudo sh tools/gatevm/install.sh`, once and after a change to `vm-exclusive.sh` or `tools/vm_quiet_check.py` (`verify.sh` §0 requires the installed copies of both to equal the tree's). Refuses (75) while the lock is held; runs the tests first (a failure installs nothing); then `/var/lib/mdj-vm` root:root 0755 with `lock` and `who` root:root 0666, the check's copy in `/usr/local/lib/mdj-vm`, `vm-exclusive`. An earlier install (the folder the user's) is moved to that state; the lock file is kept as it is |
| `patch_emulator.sh` | `sh tools/gatevm/patch_emulator.sh ~/cdj/cdj-nxs2` patches the emulator's four entry scripts: the line becomes line 2, and every other line that names `vm-exclusive` is taken out (run it as their owner, from the tree: it takes the line from `tools/vm_quiet_check.py`; running it again changes nothing); `--check` tells whether all four are patched (exit 0) or not (1), by the check's own test (`tools/vm_quiet_check.py --entry-check`, the one `verify.sh` makes); exit 66 a script missing or without a shebang, 69 no line from the check (nothing changed either way) |
| `test_gatevm.py` | `python3 -I tools/gatevm/test_gatevm.py`; `install.sh` and a `verify.sh` §0 leg run it; its cases: 76, counted as they run and pinned (70 when not root): vm-exclusive: usage 64 (6); not installed 69 (the lock, for both modes; the check); the command's exit code passes through (7 and 0); the command holds the lock (descriptor 9, VM_EXCLUSIVE_HELD); who names it; the second side is refused 75 and named, the same side too, and taken once free; a background child keeps the lock after the command ends, and frees it when it ends; --holds: 0 inside its own side (cdj, and gate), 1 inside the other, outside, for the variable alone, for a descriptor of the lock another holds and for another file on 9, and the lock still held after it; the other side's processes refused 75 (a gate run, an emulator build); a check that fails gives 69; as root, another user's emulator refused while root's gate run holds the lock. verify.sh end to end (a copy under a private name), its stock file a fifo that keeps it in its first leg: on its own it takes the lock, holds it while it runs (the emulator refused 75, who naming it) and frees it when it ends; inside vm-exclusive gate it goes on holding the lock handed down (who still vm-exclusive's); beside the emulator it refuses (75, its refusal line last, naming the holder); with the emulator's clone in its footprint, an entry script without the line, and one with the gate VM's commented first form left in, are refused (75, its refusal line last, the script named, no section begun). patch_emulator.sh, the line taken from tools/vm_quiet_check.py: --check fails before; the patch puts the line second, takes the first form out, keeps bodies and modes; --check passes after; a second patch changes nothing; a script that lost its line, one that still carries the first form alone, and a stray earlier line, are found by --check and patched; a missing script and one without a shebang give 66, nothing patched; usage 64; the scripts as the gate VM had them (their first three lines as recorded there, the commented first form on line 2), as its failed patch left them (that line on line 3), and a comment naming vm-exclusive: found by --check, and every other line naming vm-exclusive taken out; a patcher without the check, or given a line that does not name vm-exclusive, gives 69 in both modes, nothing changed; the line at work: the script re-runs itself holding the lock as cdj, is refused while the gate holds it (also with VM_EXCLUSIVE_HELD=cdj alone), runs as it is inside the emulator's own lock, is refused when started inside a gate run, and keeps its arguments across the re-run (one with a space, an empty one, a glob, an option); through a Python launcher's subprocess, which closes descriptor 9, an entry script started by another runs as cdj, holding the lock through the process it descends from (arguments kept), while a gate run is refused 75 naming the outer script, and ends 0 with the lock free after it; refused 75 instead: VM_EXCLUSIVE_HELD=cdj set after a Python hop inside a gate run, and an ancestor with the lock open but not holding it while the gate holds it; through a Python hop --holds gate gives 1 under the gate's lock and under the emulator's, --holds cdj 1 when the hop drops the variable and 0 under the emulator's lock. install.sh (as root): a fresh install (owners 0:0, modes, the copies); an earlier install moved (the folder and the lock file the user's, who a link): the lock file kept, the link replaced, its target untouched; refused 75 while the lock is held, nothing changed; nothing installed when the tests fail; refused when not root. Nothing left running. Not pinned: the real paths themselves (only the gate VM has them; each copy is made by replacing them, and a script that no longer names one fails here); the gate VM's scripts beyond their first three lines (their bodies here stand in for the rest); as a user, install.sh and another user's emulator. |

## The line the patch puts in each entry script
Right after the shebang, as line 2 (its one copy is `ENTRY_LINE` in `tools/vm_quiet_check.py`, which `--entry-line`
prints: the patch takes it from there, and `verify.sh` checks the scripts against it):
```bash
/usr/local/bin/vm-exclusive --holds cdj 2>/dev/null || exec /usr/local/bin/vm-exclusive cdj bash "$0" "$@"   # the gate VM lock: mdj maint/gatevm/patch_emulator.sh
```
Its closing comment names the patch's place when the line was made (`maint/gatevm/`, before release A60): the emulator's
entry scripts on the gate VM carry the line byte for byte and the check compares them exactly, so the line stayed as it
was when the tools moved here.
In words: if this script does not already hold the lock as the emulator, start it again through `vm-exclusive cdj`,
which takes the lock (or refuses, exit 75, while a gate run holds it) and runs the script once more, now holding it. A
script the emulator starts from another one (`start.sh` running `rig.sh`) inherits the lock and goes on; one started
through Python's `subprocess`, which closes descriptor 9, goes on while the process it descends from holds the lock as
cdj (above). Without the lock installed, the scripts refuse to run (exit 69, or 127
without `vm-exclusive`). The first form of this line (2026-11-26:
`[ "${VM_EXCLUSIVE_HELD:-}" = cdj ] || exec vm-exclusive cdj bash "$0" "$@"`, on the gate VM followed by a comment)
trusted the variable alone; the patch takes it out, with every other line that names `vm-exclusive`.

## Gate runs on the gate VM
```bash
sudo -n setsid nohup vm-exclusive gate bash -c "cd TREE && MDJ_DEV=1 MDJ_REAL=... ./verify.sh ... > LOG 2>&1" &
sudo vm-exclusive gate release/release_run.sh N WORK_DIR STOCK.gci EXPORT.pdb ANLZ.EXT ANLZ.DAT MDJ_REAL_DIR
```
`verify.sh` started without `vm-exclusive` takes the lock itself. Pioneer's firmware file stays in `~/cdj/firmware/`:
never in a repository, a backup or a release.
